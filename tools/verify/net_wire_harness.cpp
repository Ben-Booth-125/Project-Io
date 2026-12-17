// ---------------------------------------------------------------------------
// net_wire_harness — every netcode message is untrusted (BL-1902, R7)
// ---------------------------------------------------------------------------
// docs/multiplayer/MULTIPLAYER_PRINCIPLES.md § Host-ordered lockstep: "Every
// message is wire input, so the untrusted-boundary standing rule applies to every
// field: validate as the value that lands, reject the whole message on a
// violation, mutate nothing on a rejection. The host decides which nation each
// connection may command." This harness feeds net_session (no transport, no
// sockets: the session speaks bytes) malformed, truncated, oversized,
// out-of-domain, out-of-phase and forged-actor messages, on both the host's and
// the client's side, and asserts for each one:
//   - it is refused (the right refusal counted, or the client's decode false);
//   - nothing was queued (the host's pending set) or buffered (the client's);
//   - a refused handshake seats nobody and answers REFUSE + disconnect;
// (No per-row world-hash check: host_session and client_session hold no world,
// so such a row could never fail. apply_tick_set is the one call that takes a
// world, and its time-only row checks the hash.)
// Positive controls prove the gate is not a wall: a valid HELLO is welcomed and
// seated from the session table, a valid command and time command are queued,
// the closed set decodes on a client, and two time commands on one step apply
// in the host's order (NR-1376). A seeded fuzz pass throws 50,000 random messages
// at a welcomed connection: none may be queued.
// BL-1878 rows: a HELLO is admitted at any step and owed the snapshot of the
// host's boundary; the snapshot codec refuses every out-of-domain header field
// and every out-of-order, wrong-epoch or wrong-length piece; a client takes no
// set before its snapshot is whole; ACKs carry the epoch and the state_hash, and
// the host names the first step whose hashes disagree - whether the client's
// hash arrives before or after the host's own - and owes that client a resync
// under a new epoch, dropping ACKs from the old one.
// BL-1880 rows (a dropped seat): the unseat and reseat entries are kind + nation and
// refuse a null, a trailing byte and an unknown kind; a welcomed seat that disconnects
// without BYE is stamped UNSEAT into the next set closed (after its own last commands),
// never into one already closed; a BYE stamps nothing; a rejoin is offered the held
// nation first and stamped RESEAT (ahead of the set's commands) with no seat entry, and
// owed its snapshot; a drop and rejoin that never left the queue cancel; apply_tick_set
// hands the nation over and back on a world, refuses the first seat, a non-seat and a
// repeat, and a reseat restores the pre-drop hash with the layer's cooldown cleared.
// Review rows (2026-12-12): a refused connection cannot re-handshake; a nation whose seat left
// can be seated again; one sender at its per-step cap cannot block another; an
// out-of-domain command from the host's own seat is refused and nothing queued.
//
// Build: CMake target net_wire_harness (hand-declared: links net_session.cpp and
// agent_protocol.cpp beside io_world_obj), or
//   ./build_app.bat net_wire_harness   (then build/net_wire_harness.exe)
// Exit 0 when every row passes.

#include "core/net_session.hpp"
#include "world/components.hpp"
#include "world/corp_command.hpp"
#include "world/recipe_registry.hpp"
#include "world/world.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

using namespace net;

namespace
{

int g_pass = 0, g_fail = 0;

void check(bool ok, const std::string& what)
{
    if (ok) ++g_pass;
    else
    {
        ++g_fail;
        std::printf("  FAIL  %s\n", what.c_str());
    }
}

std::uint64_t splitmix64(std::uint64_t& s)
{
    std::uint64_t x = (s += 0x9E3779B97F4A7C15ull);
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

// Byte offsets inside a COMMAND message (byte 0 is the type).
constexpr std::size_t off_verb = 1, off_corp = 2, off_type = 14, off_target = 15,
                      off_workforce = 18, off_road_tier = 22, off_road_side = 23,
                      off_quantity = 26, off_floor = 30, off_as_nation = 46, off_air = 50;

void put32(bytes& b, std::size_t at, std::uint32_t v)
{
    for (int i = 0; i < 4; ++i) b[at + i] = static_cast<std::uint8_t>(v >> (8 * i));
}
void putf(bytes& b, std::size_t at, float f)
{
    std::uint32_t bits = 0;
    std::memcpy(&bits, &f, 4);
    put32(b, at, bits);
}

} // namespace

int main()
{
    std::printf("net_wire_harness (BL-1902, R7): every message untrusted\n");

    // --- a small world: three nations, A hosts ---
    world w;
    const entity_id A = w.create_entity();
    const entity_id B = w.create_entity();
    const entity_id C = w.create_entity();
    w.nations[A].name = "Aster";
    w.nations[B].name = "Brann";
    w.nations[C].name = "Cyrel";
    w.player_entity = A;
    const std::uint64_t h0 = w.state_hash(0);

    host_config cfg;
    cfg.id          = {0x1877ABCDEF012345ull, 112, 31};
    cfg.input_delay = 2;
    cfg.host_nation = A;
    cfg.seat_pool   = {A, B, C};
    host_session hs(cfg);

    const auto refused_reply = [](const std::vector<outgoing>& o, refusal r) {
        refusal got = refusal::none;
        return o.size() == 1 && o[0].then_disconnect
            && decode_refuse(o[0].data.data(), o[0].data.size(), got) && got == r;
    };

    // ===== 1. the handshake =====
    std::printf("-- handshake\n");
    const bytes good_hello = encode_hello(cfg.id);
    check(good_hello.size() == 31, "HELLO is 31 bytes (protocol 4: no world identity, the rejoin token last)");
    struct hrow { const char* name; bytes msg; refusal want; };
    std::vector<hrow> hrows;
    {
        bytes m = good_hello; put32(m, 1, 0xDEADBEEFu);         hrows.push_back({"bad magic", m, refusal::bad_magic});
        m = good_hello; m[5] = 1;                                hrows.push_back({"protocol 1 (the seed-building client)", m, refusal::protocol_version});
        hrows.push_back({"another build id", encode_hello({cfg.id.build_id ^ 1u, 112, 31}), refusal::build_id});
        hrows.push_back({"world save v111", encode_hello({cfg.id.build_id, 111, 31}), refusal::world_save_version});
        hrows.push_back({"save game v30", encode_hello({cfg.id.build_id, 112, 30}), refusal::save_game_version});
        m = good_hello; m.pop_back();                            hrows.push_back({"truncated hello (22 B)", m, refusal::malformed});
        m = good_hello; m.push_back(0);                          hrows.push_back({"oversized hello (24 B)", m, refusal::malformed});
        m = good_hello; m.resize(39, 0);                         hrows.push_back({"a protocol-1-sized hello (39 B)", m, refusal::malformed});
        m = bytes(1 << 20, 0x01);                                hrows.push_back({"1 MiB hello", m, refusal::malformed});
        hrows.push_back({"empty message", bytes{}, refusal::malformed});
        corp_command c; c.verb = corp_verb::set_tax_tier; c.corp = c.as_nation = B; c.order = 2;
        hrows.push_back({"command before hello", encode_command(c), refusal::out_of_phase});
        hrows.push_back({"ack before hello", encode_ack({1, 0, 0}), refusal::out_of_phase});
        hrows.push_back({"unknown type 0x77", bytes{0x77, 1, 2}, refusal::malformed});
    }
    conn_id next = 10;
    for (const hrow& r : hrows)
    {
        const conn_id c = next++;
        hs.on_connect(c);
        const std::uint64_t before = hs.refused(r.want);
        const auto out = hs.on_message(c, r.msg.data(), r.msg.size());
        const bool ok = refused_reply(out, r.want) && hs.refused(r.want) == before + 1
                     && !hs.seats().at(c).welcomed && hs.seats().at(c).left && hs.pending() == 0;
        check(ok, std::string("handshake refuses: ") + r.name + " (" + refusal_name(r.want) + ")");
    }

    // A good HELLO is welcomed and seated from the session table, never as the host's nation.
    hs.on_connect(100);
    auto out = hs.on_message(100, good_hello.data(), good_hello.size());
    welcome_msg wm;
    check(out.size() == 1 && !out[0].then_disconnect
              && decode_welcome(out[0].data.data(), out[0].data.size(), wm) && wm.nation == B
              && wm.input_delay == 2 && wm.first_step == 0,
          "control: a good HELLO is welcomed as the first pooled nation that is not the host's (B)");
    hs.on_connect(101);
    out = hs.on_message(101, good_hello.data(), good_hello.size());
    check(out.size() == 1 && decode_welcome(out[0].data.data(), out[0].data.size(), wm) && wm.nation == C,
          "control: a second client is seated as C");
    // BL-1899 x BL-1902: each welcome queues one seat entry for the step being
    // filled, so every instance seats that human at the same step.
    const std::size_t seats_q = hs.pending();
    check(seats_q == 2, "each welcome queues one seat entry (B, then C)");
    hs.on_connect(102);
    out = hs.on_message(102, good_hello.data(), good_hello.size());
    check(refused_reply(out, refusal::session_full), "a third client is refused: session_full");
    // BL-1878: both welcomed clients are owed the snapshot of the boundary (none
    // applied yet: the start world), and are not streamed sets until it is sent.
    {
        const std::vector<conn_id> req = hs.snapshot_requests();
        check(req.size() == 2 && req[0] == 100 && req[1] == 101 && !hs.streaming(100),
              "each welcome is owed a snapshot, and is not streamed sets before it");
        const snapshot_header s100 = hs.begin_snapshot(100);
        const snapshot_header s101 = hs.begin_snapshot(101);
        check(s100.epoch == 1 && s100.reason == snap_reason::join && s100.first_step == 0
                  && s100.diverged_step == 0 && s101.epoch == 1 && hs.snapshot_requests().empty()
                  && hs.streaming(100) && hs.streaming(101) && hs.seats().at(100).acked == -1,
              "begin_snapshot: epoch 1, a join from step 0, ack at the boundary; then streamed");
    }

    // ===== 2. commands from a welcomed connection (100 holds B) =====
    std::printf("-- commands\n");
    corp_command good;
    good.verb      = corp_verb::set_tax_tier;
    good.corp      = B;
    good.as_nation = B;
    good.order     = 3;
    const bytes good_cmd = encode_command(good);
    check(good_cmd.size() == 1 + k_command_record_bytes, "the command record is 81 bytes");

    struct mrow { std::string name; bytes msg; refusal want; };
    std::vector<mrow> mrows;
    for (std::size_t len = 1; len < good_cmd.size(); ++len)
        mrows.push_back({"command truncated to " + std::to_string(len) + " B",
                         bytes(good_cmd.begin(), good_cmd.begin() + static_cast<std::ptrdiff_t>(len)),
                         refusal::malformed});
    {
        bytes m = good_cmd; m.push_back(0);               mrows.push_back({"command + 1 trailing byte", m, refusal::malformed});
        m = good_cmd; m.resize(1 << 20, 0);               mrows.push_back({"command padded to 1 MiB", m, refusal::malformed});
        m = good_cmd; m[off_verb] = corp_verb_count;      mrows.push_back({"verb = corp_verb_count", m, refusal::malformed});
        m = good_cmd; m[off_verb] = 0xFF;                 mrows.push_back({"verb = 255", m, refusal::malformed});
        m = good_cmd; m[off_type] = building_type_count;  mrows.push_back({"type = building_type_count", m, refusal::malformed});
        m = good_cmd; m[off_target] = static_cast<std::uint8_t>(resource_count); mrows.push_back({"target = resource_count", m, refusal::malformed});
        m = good_cmd; put32(m, off_workforce, 201);       mrows.push_back({"workforce 201", m, refusal::malformed});
        m = good_cmd; put32(m, off_workforce, 0xFFFFFFFFu); mrows.push_back({"workforce 0xFFFFFFFF (a -1 int)", m, refusal::malformed});
        m = good_cmd; m[off_road_tier] = 0;               mrows.push_back({"road_tier 0", m, refusal::malformed});
        m = good_cmd; m[off_road_tier] = 4;               mrows.push_back({"road_tier 4", m, refusal::malformed});
        m = good_cmd; m[off_road_side] = 6;               mrows.push_back({"road_side 6", m, refusal::malformed});
        m = good_cmd; putf(m, off_quantity, std::numeric_limits<float>::quiet_NaN()); mrows.push_back({"quantity NaN", m, refusal::malformed});
        m = good_cmd; putf(m, off_quantity, std::numeric_limits<float>::infinity());  mrows.push_back({"quantity +inf", m, refusal::malformed});
        m = good_cmd; putf(m, off_quantity, -1.0f);       mrows.push_back({"quantity -1", m, refusal::malformed});
        m = good_cmd; putf(m, off_quantity, -0.0f);       mrows.push_back({"quantity -0.0", m, refusal::malformed});
        m = good_cmd; putf(m, off_floor, std::numeric_limits<float>::quiet_NaN()); mrows.push_back({"floor_price NaN", m, refusal::malformed});
        m = good_cmd; putf(m, off_floor, -std::numeric_limits<float>::infinity()); mrows.push_back({"floor_price -inf", m, refusal::malformed});
        m = good_cmd; put32(m, off_air + 4, 5u);          mrows.push_back({"air provinces with a hole", m, refusal::malformed});
        // forged actors
        m = good_cmd; put32(m, off_corp, A); put32(m, off_as_nation, A); mrows.push_back({"forged: acts as the host's nation", m, refusal::forged_actor});
        m = good_cmd; put32(m, off_corp, C); put32(m, off_as_nation, C); mrows.push_back({"forged: acts as another client's nation", m, refusal::forged_actor});
        m = good_cmd; put32(m, off_corp, A);              mrows.push_back({"forged: corp A for nation B", m, refusal::forged_actor});
        m = good_cmd; put32(m, off_as_nation, C);         mrows.push_back({"forged: as_nation C", m, refusal::forged_actor});
        m = good_cmd; put32(m, off_as_nation, null_entity); mrows.push_back({"forged: no as_nation", m, refusal::forged_actor});
        m = good_cmd; put32(m, off_corp, 0xFFFFFFF0u);    mrows.push_back({"forged: an id naming nothing", m, refusal::forged_actor});
        // verbs no nation may send on a wire
        m = good_cmd; m[off_verb] = static_cast<std::uint8_t>(corp_verb::take_seat);       mrows.push_back({"take_seat in play", m, refusal::verb_not_allowed});
        m = good_cmd; m[off_verb] = static_cast<std::uint8_t>(corp_verb::buy_corporation); mrows.push_back({"buy_corporation (retired)", m, refusal::verb_not_allowed});
        // time commands
        mrows.push_back({"time kind 3", bytes{5, 3, 0}, refusal::malformed});
        mrows.push_back({"time set_speed 0", bytes{5, 0, 0}, refusal::malformed});
        mrows.push_back({"time set_speed 6", bytes{5, 0, 6}, refusal::malformed});
        mrows.push_back({"time pause with a speed", bytes{5, 1, 1}, refusal::malformed});
        mrows.push_back({"time truncated", bytes{5, 0}, refusal::malformed});
        mrows.push_back({"time oversized", bytes{5, 0, 2, 0}, refusal::malformed});
        // acks
        mrows.push_back({"ack of a step never closed", encode_ack({1, 0, 0}), refusal::out_of_phase});
        mrows.push_back({"ack skipping ahead", encode_ack({1, 5, 0}), refusal::out_of_phase});
        mrows.push_back({"ack for an epoch never sent (2)", encode_ack({2, 0, 0}), refusal::out_of_phase});
        mrows.push_back({"ack with epoch 0", encode_ack({0, 0, 0}), refusal::malformed});
        mrows.push_back({"ack step past INT_MAX", encode_ack({1, 0x80000000u, 0}), refusal::malformed});
        mrows.push_back({"ack truncated", bytes{7, 0, 0}, refusal::malformed});
        { bytes a = encode_ack({1, 0, 0}); a.push_back(0); mrows.push_back({"ack + 1 trailing byte", a, refusal::malformed}); }
        mrows.push_back({"a protocol-1 ack (5 B)", bytes{7, 0, 0, 0, 0}, refusal::malformed});
        // phase and type
        mrows.push_back({"a second HELLO", good_hello, refusal::out_of_phase});
        mrows.push_back({"type 0", bytes{0}, refusal::malformed});
        mrows.push_back({"type 9 (SNAP_BEGIN) sent to the host", bytes{9, 0, 0, 0}, refusal::malformed});
        mrows.push_back({"type 10 (SNAP_PIECE) sent to the host", bytes{10, 1, 0, 0, 0, 7}, refusal::malformed});
        mrows.push_back({"type 11", bytes{11, 0}, refusal::malformed});
        mrows.push_back({"a WELCOME sent to the host", encode_welcome(B, 2, 0), refusal::malformed});
        mrows.push_back({"a TICK_SET sent to the host", encode_tick_set(tick_set{}), refusal::malformed});
        mrows.push_back({"BYE with a payload", bytes{8, 0}, refusal::malformed});
        mrows.push_back({"empty message", bytes{}, refusal::malformed});
    }
    int refused_rows = 0;
    for (const mrow& r : mrows)
    {
        const std::uint64_t before = hs.refused(r.want);
        const std::size_t   pend   = hs.pending();
        const auto o = hs.on_message(100, r.msg.data(), r.msg.size());
        const bool ok = o.empty() && hs.refused(r.want) == before + 1 && hs.pending() == pend
                     && hs.seats().at(100).welcomed && !hs.seats().at(100).left
                     && hs.seats().at(100).acked == -1;
        if (ok) ++refused_rows;
        check(ok, "refused whole, nothing queued: " + r.name + " ("
                      + refusal_name(r.want) + ")");
    }
    std::printf("   %d / %zu malformed, truncated, oversized, forged and out-of-phase messages refused\n",
                refused_rows, mrows.size());

    // The host's own seat goes through the same gate.
    {
        corp_command f = good; // B's command, submitted as the host (A)
        check(!hs.submit_local(f) && hs.pending() == seats_q, "the host's own seat cannot submit as another nation");
    }

    // ===== 3. the fuzz pass =====
    std::printf("-- fuzz\n");
    {
        std::uint64_t s = 0x1877F022ull;
        int           queued = 0, valid_by_chance = 0;
        for (int i = 0; i < 50000; ++i)
        {
            const std::size_t len = static_cast<std::size_t>(splitmix64(s) % 200u);
            bytes m(len);
            for (auto& b : m) b = static_cast<std::uint8_t>(splitmix64(s));
            if (len > 0 && (i & 1)) m[0] = static_cast<std::uint8_t>(1 + splitmix64(s) % 10u);
            if ((i % 7) == 0 && len > 0)
            {
                // Right length and B's own actor, so the gate passes and only the
                // field domain checks can refuse the random fields.
                m.resize(1 + k_command_record_bytes);
                m[0] = 4;
                put32(m, off_corp, B);
                put32(m, off_as_nation, B);
            }
            // Two short messages are VALID by construction and may turn up by
            // chance: a bare BYE (the connection would leave, and every row after
            // would be refused for the wrong reason) and a well-formed TIME (any
            // player may send one). Neither is an attack; skip them, and count.
            time_command tc_chance;
            if ((m.size() == 1 && m[0] == static_cast<std::uint8_t>(msg_type::bye))
                || decode_time(m.data(), m.size(), tc_chance))
            {
                ++valid_by_chance;
                continue;
            }
            const std::size_t before = hs.pending();
            (void)hs.on_message(100, m.data(), m.size());
            if (hs.pending() != before) ++queued;
            // Undo nothing: a queued fuzz message would be a failure, counted below.
        }
        std::printf("   %d valid-by-chance messages (a bare BYE or a well-formed TIME) skipped\n",
                    valid_by_chance);
        check(queued == 0, "50,000 random messages: none queued (queued " + std::to_string(queued) + ")");
        check(hs.seats().at(100).acked == -1 && !hs.seats().at(100).left,
              "the fuzz moved neither the connection's ack nor its seat");
    }

    // ===== 4. positive controls: queue, close, decode, ack =====
    std::printf("-- controls\n");
    out = hs.on_message(100, good_cmd.data(), good_cmd.size());
    check(out.empty() && hs.pending() == seats_q + 1, "control: a valid command from B is queued");
    const bytes good_time = encode_time({time_kind::set_speed, 3});
    out = hs.on_message(101, good_time.data(), good_time.size());
    check(out.empty() && hs.pending() == seats_q + 2, "control: a valid time command from C is queued");
    check(hs.submit_local_time({time_kind::set_speed, 5}) && hs.pending() == seats_q + 3,
          "control: the host's own time command is queued after it");
    corp_command mine = good;
    mine.corp = mine.as_nation = A;
    check(hs.submit_local(mine) && hs.pending() == seats_q + 4, "control: the host's own command is queued");
    const bytes set0 = hs.close_step(0);
    check(hs.pending() == 0 && hs.next_step_to_close() == 1, "close_step(0) empties the queue");
    tick_set ts;
    check(decode_tick_set(set0.data(), set0.size(), ts) && ts.step == 0 && ts.entries.size() == 6
              && ts.entries[0].what == set_entry::kind::seat && ts.entries[0].from == B
              && ts.entries[1].what == set_entry::kind::seat && ts.entries[1].from == C
              && ts.entries[2].from == B && ts.entries[3].from == C
              && ts.entries[3].tc.speed == 3 && ts.entries[4].tc.speed == 5 && ts.entries[5].from == A,
          "the closed set carries both seats, then all four entries, in arrival (host) order");
    {
        // A seat entry carries nothing past its nation: a trailing byte is refused.
        bytes padded = set0;
        padded.push_back(0);
        tick_set junk;
        check(!decode_tick_set(padded.data(), padded.size(), junk), "a set with a trailing byte is refused");
        tick_set only_seat;
        only_seat.step = 9;
        set_entry se;
        se.what = set_entry::kind::seat;
        se.from = C;
        only_seat.entries.push_back(se);
        const bytes enc = encode_tick_set(only_seat);
        tick_set back;
        check(enc.size() == 1 + 4 + 2 + 1 + 4 && decode_tick_set(enc.data(), enc.size(), back)
                  && back.entries.size() == 1 && back.entries[0].what == set_entry::kind::seat
                  && back.entries[0].from == C,
              "a seat entry is kind + nation (5 bytes) and round-trips");
        // BL-1880: kinds 3 (unseat) and 4 (reseat); 5 the clock, 6 a press (BL-1879), so 7 is the first unknown.
        bytes kind6 = enc;
        kind6[1 + 4 + 2] = 7;
        tick_set b6;
        check(!decode_tick_set(kind6.data(), kind6.size(), b6),
              "an unknown entry kind (7) is refused");

        // BL-1879: a press entry - a UI act the corp verbs do not carry.
        const auto press_set = [&](const net_press& p) {
            tick_set t;
            t.step = 9;
            set_entry e;
            e.what  = set_entry::kind::press;
            e.from  = B;
            e.press = p;
            t.entries.push_back(e);
            return encode_tick_set(t);
        };
        const auto press_back = [&](const net_press& p, net_press& out) {
            const bytes b = press_set(p);
            tick_set t;
            if (!decode_tick_set(b.data(), b.size(), t) || t.entries.size() != 1
                || t.entries[0].what != set_entry::kind::press || t.entries[0].from != B)
                return false;
            out = t.entries[0].press;
            return true;
        };
        net_press pb;
        pb.what = net_press::op::build; pb.tile = 77; pb.type = 1; pb.target = 2; pb.recipe = 3;
        net_press got;
        check(press_back(pb, got) && got.what == pb.what && got.tile == 77 && got.type == 1 && got.target == 2
                  && got.recipe == 3,
              "a build press round-trips (tile, type, target, recipe)");
        net_press pc;
        pc.what = net_press::op::cancel_queued; pc.index = 5; pc.tile = 77; pc.type = 1; pc.target = 2;
        check(press_back(pc, got) && got.index == 5 && got.tile == 77, "a cancel press round-trips its order");
        net_press pg;
        pg.what = net_press::op::army_group; pg.group_kind = 2; pg.subject = 40; pg.units = {11, 12, 19};
        check(press_back(pg, got) && got.group_kind == 2 && got.subject == 40 && got.units == pg.units,
              "an army-group merge press round-trips its target and units");
        net_press ps;
        ps.what = net_press::op::space; ps.space.verb = 2; ps.space.subject = 31; ps.space.name = "Kestrel";
        ps.space.layout.kinds = {1, 2, 3}; ps.space.amount = 12.5f;
        check(press_back(ps, got) && got.space.verb == 2 && got.space.subject == 31 && got.space.name == "Kestrel" && got.space.amount == 12.5f
                  && got.space.layout.kinds == ps.space.layout.kinds,
              "a space press round-trips its command, name and layout");
        struct prow { const char* name; net_press p; };
        std::vector<prow> prows;
        { net_press p = pb; p.tile = null_entity;              prows.push_back({"a build on no tile", p}); }
        { net_press p = pb; p.type = 0xFF;                     prows.push_back({"a build of no building type", p}); }
        { net_press p = pb; p.target = 0xFF;                   prows.push_back({"a build for no resource", p}); }
        { net_press p; p.what = net_press::op::demolish;       prows.push_back({"a demolition of nothing", p}); }
        { net_press p = pg; p.group_kind = 0;                  prows.push_back({"an army-group press of kind 0", p}); }
        { net_press p = pg; p.group_kind = 4; p.subject = null_entity; prows.push_back({"an army-group press of kind 4 with no target", p}); }
        { net_press p = pg; p.subject = null_entity;           prows.push_back({"a merge into no group", p}); }
        { net_press p = pg; p.group_kind = 1;                  prows.push_back({"a form press naming a target", p}); }
        { net_press p = pg; p.units = {12, 11};                prows.push_back({"units out of order", p}); }
        { net_press p = pg; p.units = {11, 11};                prows.push_back({"a unit twice", p}); }
        { net_press p = pg; p.units.clear();                   prows.push_back({"an army-group press with no units", p}); }
        { net_press p = ps; p.space.name.assign(k_max_press_name_bytes + 1, 'x'); prows.push_back({"a space name past the cap", p}); }
        { net_press p = ps; p.space.amount = std::nanf(""); prows.push_back({"a space amount that is not finite", p}); }
        for (const prow& r : prows)
        {
            const bytes b = press_set(r.p);
            tick_set t;
            check(!decode_tick_set(b.data(), b.size(), t), std::string("a press is refused whole: ") + r.name);
        }
        {
            bytes b = press_set(pb);
            b[1 + 4 + 2 + 1 + 4] = 7; // the op byte, past army_group
            tick_set t;
            check(!decode_tick_set(b.data(), b.size(), t), "a press of an unknown op (7) is refused");
        }
        {
            // Review 2: the op byte alone, nothing after it - refused by the op range
            // check itself, not by trailing bytes a deleted check would leave behind.
            net_press m;
            m.what = net_press::op::mothball;
            m.subject = 5;
            bytes b = press_set(m);
            b.resize(b.size() - 4); // drop the subject: the record is the op byte alone
            b[1 + 4 + 2 + 1 + 4] = 7;
            tick_set t;
            check(!decode_tick_set(b.data(), b.size(), t), "a press of op 7 with no fields after it is refused");
        }
        // BL-1879: the host's clock entry - kind + nation + a 64-bit sim tick.
        tick_set only_clock;
        only_clock.step = 9;
        set_entry ce;
        ce.what  = set_entry::kind::clock;
        ce.from  = C;
        ce.until = (std::uint64_t{1} << 40) + 7;
        only_clock.entries.push_back(ce);
        const bytes cenc = encode_tick_set(only_clock);
        tick_set cback;
        check(cenc.size() == 1 + 4 + 2 + 1 + 4 + 8 && decode_tick_set(cenc.data(), cenc.size(), cback)
                  && cback.entries.size() == 1 && cback.entries[0].what == set_entry::kind::clock
                  && cback.entries[0].until == ce.until,
              "a clock entry is kind + nation + tick (13 bytes) and round-trips");
        tick_set full_clock;
        full_clock.step = 9;
        full_clock.entries.resize(k_max_set_entries, se);
        full_clock.entries.push_back(ce);
        const bytes fenc = encode_tick_set(full_clock);
        tick_set fback;
        check(decode_tick_set(fenc.data(), fenc.size(), fback) && fback.entries.size() == k_max_set_entries + 1,
              "a full set plus the host's one clock entry is taken");
    }
    check(!hs.clients_caught_up(2) && hs.clients_caught_up(1), "pacing: step 2 waits for the clients' ack of 0");
    // BL-1878 (R10): an ACK carries the client's state_hash after the step. Here
    // the clients are AHEAD of the host (it has not applied step 0): B's hash
    // agrees, C's does not; both wait for the host's own, and the host's record
    // of step 0 names C's divergence at step 0.
    const std::uint64_t H0 = 0x0123456789ABCDEFull;
    const bytes ack0 = encode_ack({1, 0, H0});
    out = hs.on_message(100, ack0.data(), ack0.size());
    check(out.empty() && hs.seats().at(100).acked == 0, "control: ack 0 is taken once step 0 is closed");
    out = hs.on_message(100, ack0.data(), ack0.size());
    check(hs.seats().at(100).acked == 0, "a repeated ack 0 is refused");
    const bytes ack0_bad = encode_ack({1, 0, H0 ^ 1u});
    out = hs.on_message(101, ack0_bad.data(), ack0_bad.size());
    check(out.empty() && hs.seats().at(101).acked == 0 && hs.snapshot_requests().empty()
              && hs.seats().at(101).unverified.count(0) == 1,
          "a client ahead of the host: its hash waits for the host's own (nothing flagged yet)");
    hs.record_hash(0, H0);
    {
        const std::vector<conn_id> req = hs.snapshot_requests();
        check(req.size() == 1 && req[0] == 101 && hs.desyncs() == 1 && !hs.streaming(101) && hs.streaming(100),
              "record_hash(0) catches C's disagreement at step 0, and only C's (R10: caught at the step)");
    }

    // Two time commands on one step apply in the host's order: the last stands.
    {
        session_time clock;
        recipe_registry reg;
        tick_set only_time;
        only_time.step = 0;
        for (const set_entry& e : ts.entries)
            if (e.what == set_entry::kind::time) only_time.entries.push_back(e);
        set_entry p; p.what = set_entry::kind::time; p.from = B; p.tc = {time_kind::pause, 0};
        set_entry r; r.what = set_entry::kind::time; r.from = C; r.tc = {time_kind::resume, 0};
        only_time.entries.push_back(p);
        only_time.entries.push_back(r);
        (void)apply_tick_set(w, reg, only_time, clock);
        check(clock.speed == 5 && !clock.paused,
              "set_speed 3 then 5, pause then resume, on one step: speed 5, running (NR-1376)");
        check(w.state_hash(0) == h0, "time commands touch no world state");
        tick_set only_clock;
        only_clock.step = 1;
        set_entry ce;
        ce.what  = set_entry::kind::clock;
        ce.from  = B;
        ce.until = 4321;
        only_clock.entries.push_back(ce);
        session_time ct;
        (void)apply_tick_set(w, reg, only_clock, ct);
        check(ct.clock_stamped && ct.clock_until == 4321 && w.state_hash(0) == h0,
              "a clock entry stamps the session clock and touches no world state (BL-1879)");
    }
    {
        // BL-1879 review 2: a press through the host's own intake. The nation is the
        // connection's seat, never the wire's; the host's own press is the host's.
        // Its own host, so the main one's steps stay where later rows expect them.
        host_session hp(cfg);
        hp.on_connect(100);
        hp.on_connect(101);
        const bytes hh = encode_hello(cfg.id);
        welcome_msg wa, wb;
        const auto oa = hp.on_message(100, hh.data(), hh.size());
        const auto ob = hp.on_message(101, hh.data(), hh.size());
        check(oa.size() == 1 && decode_welcome(oa[0].data.data(), oa[0].data.size(), wa)
                  && ob.size() == 1 && decode_welcome(ob[0].data.data(), ob[0].data.size(), wb) && wa.nation != wb.nation,
              "control: a fresh host seats connections 100 and 101");
        (void)hp.close_step(hp.next_step_to_close()); // the seat entries
        host_session& hs2 = hp;
        net_press mp;
        mp.what = net_press::op::mothball;
        mp.subject = 9;
        const bytes wire = encode_press(mp);
        (void)hs2.on_message(100, wire.data(), wire.size());
        check(hs2.submit_local_press(mp), "control: the host's own press is queued");
        const bytes ps = hs2.close_step(hs2.next_step_to_close());
        tick_set pt;
        check(decode_tick_set(ps.data(), ps.size(), pt) && pt.entries.size() == 2
                  && pt.entries[0].what == set_entry::kind::press && pt.entries[0].from == wa.nation
                  && pt.entries[1].what == set_entry::kind::press && pt.entries[1].from == cfg.host_nation
                  && pt.entries[0].press.subject == 9,
              "a press from connection 100 is stamped as its seat's nation, the host's own as the host's");
        // The byte budget: full space presses from one sender fill k_max_sender_bytes
        // long before the 64-entry count cap.
        net_press big;
        big.what = net_press::op::space;
        big.space.verb = 2;
        big.space.name.assign(k_max_press_name_bytes, 'n');
        big.space.layout.kinds.assign(k_max_press_layout_bytes, 1);
        const bytes bw = encode_press(big);
        int queued_big = 0;
        for (int i = 0; i < 20; ++i)
        {
            const std::size_t before = hs2.pending();
            (void)hs2.on_message(100, bw.data(), bw.size());
            if (hs2.pending() != before) ++queued_big;
        }
        const std::size_t per = bw.size() + 16;
        check(queued_big == static_cast<int>(k_max_sender_bytes / per) && queued_big < 20,
              "20 full space presses from one sender: " + std::to_string(queued_big)
                  + " queued (" + std::to_string(per) + " B each, " + std::to_string(k_max_sender_bytes)
                  + " B a step), the rest refused");
        const bytes small = encode_press(mp);
        const std::size_t before_c = hs2.pending();
        (void)hs2.on_message(101, small.data(), small.size());
        check(hs2.pending() == before_c + 1, "another sender's press still queues on the same step");
        (void)hs2.close_step(hs2.next_step_to_close());
    }

    // ===== 5. the client side: the host's stream is untrusted too =====
    std::printf("-- client\n");
    if (ts.entries.size() != 6)
        check(false, "the client rows need the six-entry set from the controls; skipped");
    else
    {
        client_session refused_client(cfg.id);
        const bytes rf = encode_refuse(refusal::build_id);
        check(refused_client.on_message(rf.data(), rf.size())
                  && refused_client.state() == client_session::phase::refused
                  && refused_client.refused_because() == refusal::build_id,
              "control: a REFUSE before the welcome reports its reason");

        client_session cl(cfg.id);
        const bytes early = encode_tick_set(ts);
        check(!cl.on_message(early.data(), early.size()) && cl.buffered() == 0,
              "a TICK_SET before the welcome is refused");
        const bytes bad_welcome = encode_welcome(B, 0, 0);
        check(!cl.on_message(bad_welcome.data(), bad_welcome.size())
                  && cl.state() == client_session::phase::awaiting_welcome,
              "a WELCOME with input delay 0 is refused");
        const bytes null_welcome = encode_welcome(null_entity, 2, 0);
        check(!cl.on_message(null_welcome.data(), null_welcome.size()), "a WELCOME seating no nation is refused");
        const bytes wel = encode_welcome(B, 2, 0);
        check(cl.on_message(wel.data(), wel.size()) && cl.state() == client_session::phase::awaiting_snapshot
                  && cl.nation() == B,
              "control: a good WELCOME seats the client as B, awaiting the snapshot");
        check(!cl.on_message(set0.data(), set0.size()) && cl.buffered() == 0,
              "a TICK_SET before the snapshot is refused");

        // ----- BL-1878 (R9): the snapshot, framed in pieces -----
        bytes snap(2 * k_snap_piece_bytes + 777);
        {
            std::uint64_t ss = 0x5A4Bull;
            for (auto& b : snap) b = static_cast<std::uint8_t>(splitmix64(ss));
        }
        snapshot_header sh;
        sh.epoch = 1; sh.reason = snap_reason::join; sh.first_step = 0;
        sh.econ_tick = 81; sh.day_tick = 2430; sh.speed = 3; sh.paused = false; sh.session_econ = 0;
        sh.first_live = 81; sh.clock_sim_tick = 0; sh.state_hash = 0xFEEDu;
        const std::vector<bytes> framed = encode_snapshot(sh, snap);
        snapshot_header back;
        check(framed.size() == 4 && framed[0].size() == 68 && decode_snap_begin(framed[0].data(), framed[0].size(), back)
                  && back.total_bytes == snap.size() && back.piece_count == 3 && back.econ_tick == 81
                  && back.day_tick == 2430 && back.speed == 3 && back.state_hash == 0xFEEDu
                  && framed[3].size() == 5 + 777,
              "encode_snapshot: a 68-byte SNAP_BEGIN and three pieces, the last the remainder");
        check(encode_snapshot(sh, bytes{}).empty(), "an empty snapshot is not framed");

        // Each header field as the value that lands.
        struct srow { const char* name; snapshot_header h; bool raw_count; };
        std::vector<srow> srows;
        const auto with = [&](auto f) { snapshot_header h = back; f(h); return h; };
        srows.push_back({"epoch 0", with([](snapshot_header& h) { h.epoch = 0; }), false});
        srows.push_back({"speed 0", with([](snapshot_header& h) { h.speed = 0; }), false});
        srows.push_back({"speed 6", with([](snapshot_header& h) { h.speed = 6; }), false});
        srows.push_back({"econ_tick -1", with([](snapshot_header& h) { h.econ_tick = -1; }), false});
        srows.push_back({"day_tick -1", with([](snapshot_header& h) { h.day_tick = -1; }), false});
        srows.push_back({"first_live -1", with([](snapshot_header& h) { h.first_live = -1; }), false});
        srows.push_back({"first_step past INT_MAX", with([](snapshot_header& h) { h.first_step = 0x80000000u; }), false});
        srows.push_back({"session_econ past INT_MAX", with([](snapshot_header& h) { h.session_econ = 0x80000000u; }), false});
        srows.push_back({"total_bytes 0", with([](snapshot_header& h) { h.total_bytes = 0; h.piece_count = 0; }), false});
        srows.push_back({"total_bytes past the cap", with([](snapshot_header& h) {
                             h.total_bytes = static_cast<std::uint32_t>(k_max_snapshot_bytes + 1);
                             h.piece_count = static_cast<std::uint16_t>((k_max_snapshot_bytes + 1 + k_snap_piece_bytes - 1) / k_snap_piece_bytes); }), false});
        srows.push_back({"piece_count one short", with([](snapshot_header& h) { h.piece_count = 2; }), false});
        srows.push_back({"piece_count one over", with([](snapshot_header& h) { h.piece_count = 4; }), false});
        srows.push_back({"a join naming a divergence", with([](snapshot_header& h) { h.diverged_step = 3; }), false});
        srows.push_back({"a join carrying a hash", with([](snapshot_header& h) { h.host_hash = 1; }), false});
        for (const srow& r : srows)
        {
            const bytes m = encode_snap_begin(r.h);
            snapshot_header got;
            check(!decode_snap_begin(m.data(), m.size(), got), std::string("SNAP_BEGIN refused: ") + r.name);
        }
        {
            bytes m = framed[0]; m[3] = 2; // reason byte 2
            snapshot_header got;
            check(!decode_snap_begin(m.data(), m.size(), got), "SNAP_BEGIN refused: reason 2");
            m = framed[0]; m[m.size() - 31] = 2; // the paused byte (pieces 2, total 4, hash 8, sim 8, first_live 4, session 4 after it)
            check(!decode_snap_begin(m.data(), m.size(), got), "SNAP_BEGIN refused: paused 2");
            m = framed[0]; m.pop_back();
            check(!decode_snap_begin(m.data(), m.size(), got), "SNAP_BEGIN refused: truncated");
            m = framed[0]; m.push_back(0);
            check(!decode_snap_begin(m.data(), m.size(), got), "SNAP_BEGIN refused: a trailing byte");
        }

        // On the client: refused whole, nothing taken, still awaiting.
        const auto client_refuses = [&](const bytes& m, const char* name) {
            const std::uint64_t mal = cl.malformed();
            const std::size_t   buf = cl.buffered();
            const bool ok = !cl.on_message(m.data(), m.size()) && cl.malformed() == mal + 1
                         && !cl.snapshot_ready() && cl.buffered() == buf;
            check(ok, std::string("client refuses: ") + name);
        };
        client_refuses(framed[1], "a piece before any SNAP_BEGIN");
        {
            snapshot_header off = back; off.first_step = 4;
            client_refuses(encode_snapshot(off, snap)[0], "a join starting at another step than its WELCOME");
            snapshot_header rs = back; rs.reason = snap_reason::resync;
            client_refuses(encode_snapshot(rs, snap)[0], "a resync before the client has played");
        }
        check(cl.on_message(framed[0].data(), framed[0].size()) && !cl.snapshot_ready() && cl.epoch() == 1,
              "control: the SNAP_BEGIN is taken (epoch 1)");
        client_refuses(framed[0], "a second SNAP_BEGIN while pieces are arriving");
        client_refuses(set0, "a TICK_SET while pieces are arriving");
        client_refuses(framed[2], "piece 1 before piece 0");
        {
            bytes m = framed[1]; m[1] = 2; // epoch 2
            client_refuses(m, "a piece of another epoch");
            m = framed[1]; m.pop_back();
            client_refuses(m, "piece 0 one byte short");
            m = framed[1]; m.push_back(0);
            client_refuses(m, "piece 0 one byte long (past k_snap_piece_bytes)");
            m = bytes{10, 1, 0, 0, 0};
            client_refuses(m, "a piece with no payload");
        }
        check(cl.on_message(framed[1].data(), framed[1].size()) && cl.on_message(framed[2].data(), framed[2].size())
                  && !cl.snapshot_ready(),
              "control: pieces 0 and 1 are taken");
        {
            bytes m = framed[3]; m.push_back(0);
            client_refuses(m, "the last piece one byte past the promised total");
        }
        check(cl.on_message(framed[3].data(), framed[3].size()) && cl.snapshot_ready(),
              "control: the last piece completes the snapshot");
        {
            snapshot_header got_h;
            bytes           got_b;
            check(cl.take_snapshot(got_h, got_b) && got_b == snap && got_h.state_hash == 0xFEEDu
                      && got_h.econ_tick == 81 && cl.state() == client_session::phase::playing
                      && !cl.snapshot_ready(),
                  "take_snapshot hands over the very bytes and header; the client plays");
        }

        struct crow { const char* name; bytes msg; };
        std::vector<crow> crows;
        bytes m = set0; m.pop_back();          crows.push_back({"tick set truncated", m});
        m = set0; m.push_back(0);              crows.push_back({"tick set + trailing byte", m});
        tick_set s1 = ts; s1.step = 1;         crows.push_back({"tick set for step 1 when 0 is due", encode_tick_set(s1)});
        m = set0; m[5] = 0xFF; m[6] = 0xFF;    crows.push_back({"tick set count 65535", m});
        tick_set big; big.step = 0; big.entries.resize(k_max_set_entries + 1, ts.entries[3]);
        crows.push_back({"tick set over k_max_set_entries", encode_tick_set(big)});
        set_entry clk; clk.what = set_entry::kind::clock; clk.from = ts.entries[3].from; clk.until = 24;
        tick_set two_clocks = ts; two_clocks.entries.push_back(clk); two_clocks.entries.push_back(clk);
        crows.push_back({"tick set with two clock entries", encode_tick_set(two_clocks)});
        tick_set far_clock = ts; far_clock.entries.push_back(clk); far_clock.entries.back().until = k_max_clock_until + 1;
        crows.push_back({"tick set with a clock past k_max_clock_until", encode_tick_set(far_clock)});
        tick_set big_clock = big; big_clock.entries.push_back(clk);
        crows.push_back({"tick set over k_max_set_entries plus a clock", encode_tick_set(big_clock)});
        tick_set forged = ts; forged.entries[2].cmd.corp = C; forged.entries[2].cmd.as_nation = C;
        crows.push_back({"tick set carrying a command its sender could not send", encode_tick_set(forged)});
        tick_set nofrom = ts; nofrom.entries[3].from = null_entity;
        crows.push_back({"tick set entry from no nation", encode_tick_set(nofrom)});
        tick_set badtime = ts; badtime.entries[3].tc.speed = 9;
        crows.push_back({"tick set with set_speed 9", encode_tick_set(badtime)});
        tick_set firm = ts; firm.entries[2].cmd.verb = corp_verb::buy_corporation;
        crows.push_back({"tick set carrying a firm's verb", encode_tick_set(firm)});
        tick_set late; late.step = 0x80000000u; crows.push_back({"tick set step past INT_MAX", encode_tick_set(late)});
        m = set0; m[7] = 7;                    crows.push_back({"tick set entry kind 7 (3, 4: unseat, reseat - BL-1880; 5: clock, 6: press - BL-1879)", m});
        crows.push_back({"a COMMAND sent to a client", good_cmd});
        crows.push_back({"empty message", bytes{}});
        for (const crow& r : crows)
        {
            const std::uint64_t mal = cl.malformed();
            const bool ok = !cl.on_message(r.msg.data(), r.msg.size()) && cl.buffered() == 0
                         && cl.malformed() == mal + 1 && !cl.has_set(0)
                         && cl.state() == client_session::phase::playing;
            check(ok, std::string("client refuses, buffers nothing: ") + r.name);
        }
        check(cl.on_message(set0.data(), set0.size()) && cl.has_set(0), "control: the real set 0 is taken");
        check(!cl.on_message(set0.data(), set0.size()) && cl.buffered() == 1, "set 0 again is refused (order)");
        tick_set got;
        check(cl.take_set(0, got) && got.entries.size() == 6 && !cl.has_set(0), "control: take_set(0) hands it over");

        // ----- BL-1878 (R11): a resync while playing -----
        {
            tick_set s1; s1.step = 1;
            const bytes e1 = encode_tick_set(s1);
            check(cl.on_message(e1.data(), e1.size()) && cl.has_set(1), "control: set 1 is buffered");
            snapshot_header jn = back; jn.epoch = 2;
            client_refuses(encode_snapshot(jn, snap)[0], "a JOIN snapshot while playing");
            snapshot_header same = back; same.reason = snap_reason::resync; same.diverged_step = 1;
            client_refuses(encode_snapshot(same, snap)[0], "a resync that does not raise the epoch");
            snapshot_header jump = back;
            jump.epoch = 3; jump.reason = snap_reason::resync; jump.first_step = 1;
            client_refuses(encode_snapshot(jump, snap)[0], "a resync that skips an epoch (1 -> 3)");
            snapshot_header after = back;
            after.epoch = 2; after.reason = snap_reason::resync; after.first_step = 1; after.diverged_step = 1;
            client_refuses(encode_snapshot(after, snap)[0], "a resync whose diverged step is not before its first step");
            snapshot_header rs = back;
            rs.epoch = 2; rs.reason = snap_reason::resync; rs.first_step = 1; rs.diverged_step = 0;
            rs.host_hash = 5; rs.client_hash = 6;
            const std::vector<bytes> rf = encode_snapshot(rs, snap);
            check(cl.on_message(rf[0].data(), rf[0].size()) && cl.epoch() == 2 && cl.buffered() == 0,
                  "control: a resync's SNAP_BEGIN is taken (epoch 2) and drops the buffered sets");
            client_refuses(e1, "a set while the resync's pieces arrive");
            check(cl.on_message(rf[1].data(), rf[1].size()) && cl.on_message(rf[2].data(), rf[2].size())
                      && cl.on_message(rf[3].data(), rf[3].size()) && cl.snapshot_ready()
                      && cl.on_message(e1.data(), e1.size()) && cl.has_set(1),
                  "control: the resync completes, and set 1 is taken again after it");
            snapshot_header got_h;
            bytes           got_b;
            check(cl.take_snapshot(got_h, got_b) && got_h.reason == snap_reason::resync && got_h.first_step == 1
                      && got_h.diverged_step == 0 && got_h.host_hash == 5 && got_h.client_hash == 6,
                  "the resync header names the diverged step and both hashes");
        }
    }

    // ===== 6. review rows =====
    std::printf("-- review rows\n");
    {
        // A re-HELLO on a refused connection (conn 10 was refused bad_magic above).
        const std::uint64_t oop = hs.refused(refusal::out_of_phase);
        const auto o = hs.on_message(10, good_hello.data(), good_hello.size());
        check(o.empty() && !hs.seats().at(10).welcomed && hs.refused(refusal::out_of_phase) == oop + 1,
              "a good HELLO on a refused connection is dropped, never re-handshaken");

        // BL-1878 (R10/R11): C's resync. ACKs while it is owed are dropped, not
        // refused; begin_snapshot opens epoch 2 from the boundary and names the
        // step; ACKs of epoch 1 still in flight are then dropped too.
        {
            const std::uint64_t oop = hs.refused(refusal::out_of_phase);
            const bytes ack1 = encode_ack({1, 1, 0});
            (void)hs.on_message(101, ack1.data(), ack1.size());
            check(hs.seats().at(101).acked == 0 && hs.refused(refusal::out_of_phase) == oop,
                  "an ACK while a resync is owed is dropped, not refused");
            const snapshot_header r = hs.begin_snapshot(101);
            check(r.epoch == 2 && r.reason == snap_reason::resync && r.first_step == 1 && r.diverged_step == 0
                      && r.host_hash == H0 && r.client_hash == (H0 ^ 1u) && hs.streaming(101)
                      && hs.seats().at(101).acked == 0 && hs.seats().at(101).resyncs == 1,
                  "begin_snapshot: a resync, epoch 2, from step 1, naming step 0 and both hashes");
            (void)hs.on_message(101, ack1.data(), ack1.size());
            check(hs.seats().at(101).acked == 0 && hs.refused(refusal::out_of_phase) == oop,
                  "a stale epoch-1 ACK after the resync is dropped");
            const bytes ack1e2 = encode_ack({2, 1, 0});
            check(hs.on_message(101, ack1e2.data(), ack1e2.size()).empty() && hs.seats().at(101).acked == 0
                      && hs.refused(refusal::out_of_phase) == oop + 1,
                  "an epoch-2 ACK of step 1 is refused while step 1 is not closed");
        }

        // A seat that diverges again after k_max_resyncs is dropped, not healed
        // forever (review fix 2026-12-13): a recurring divergence is a bug.
        {
            host_session h5(cfg);
            for (std::uint32_t st = 0; st < 64; ++st) (void)h5.close_step(st);
            h5.on_connect(1);
            (void)h5.on_message(1, good_hello.data(), good_hello.size());
            std::uint16_t ep = h5.begin_snapshot(1).epoch;
            int healed = 0;
            bool dropped_early = false;
            for (std::uint32_t r = 0; r <= static_cast<std::uint32_t>(k_max_resyncs); ++r)
            {
                h5.record_hash(r, 1000u + r);
                const bytes bad_ack = encode_ack({ep, r, 5000u + r});
                (void)h5.on_message(1, bad_ack.data(), bad_ack.size());
                if (!h5.take_dropped().empty()) { dropped_early = r < static_cast<std::uint32_t>(k_max_resyncs); break; }
                if (h5.snapshot_requests().size() == 1) { ep = h5.begin_snapshot(1).epoch; ++healed; }
            }
            const bool still = h5.seats().count(1) == 1;
            check(!dropped_early && healed == k_max_resyncs && still && h5.seats().at(1).left
                      && h5.snapshot_requests().empty() && h5.desyncs() == static_cast<std::uint64_t>(k_max_resyncs + 1),
                  "k_max_resyncs resyncs heal; the next divergence drops the seat (no snapshot owed)");
        }

        // A late HELLO is welcomed at the host's boundary and owed its snapshot.
        {
            host_session h4(cfg);
            for (std::uint32_t st = 0; st < 2; ++st) (void)h4.close_step(st);
            for (std::uint32_t st = 0; st < 5; ++st)
            {
                (void)h4.close_step(st + 2);
                h4.record_hash(st, 100u + st);
            }
            h4.on_connect(200);
            const auto late = h4.on_message(200, good_hello.data(), good_hello.size());
            welcome_msg lw;
            const bool welcomed = late.size() == 1 && decode_welcome(late[0].data.data(), late[0].data.size(), lw)
                               && lw.first_step == 5 && lw.nation == B;
            const std::vector<conn_id> req = h4.snapshot_requests();
            check(welcomed && req.size() == 1 && req[0] == 200 && h4.seats().at(200).acked == 4
                      && h4.clients_caught_up(5) && !h4.streaming(200),
                  "a HELLO after step 4 is welcomed at boundary 5, owed a snapshot, and does not stall pacing");
            const snapshot_header lh = h4.begin_snapshot(200);
            check(lh.epoch == 1 && lh.reason == snap_reason::join && lh.first_step == 5 && h4.streaming(200),
                  "its snapshot is a join from step 5");
            // The host is AHEAD here: a disagreeing ACK of step 5 is caught on arrival.
            h4.record_hash(5, 777u);
            const bytes a5 = encode_ack({1, 5, 778u});
            (void)h4.on_message(200, a5.data(), a5.size());
            check(h4.snapshot_requests().size() == 1 && h4.desyncs() == 1 && h4.seats().at(200).diverged_step == 5,
                  "the host ahead: a disagreeing ACK of step 5 is caught on arrival, naming step 5");
        }

        // One sender at its cap cannot block another (hs: step 1 is filling).
        const std::size_t base = hs.pending();
        int taken = 0;
        for (std::size_t i = 0; i < k_max_sender_entries + 5; ++i)
        {
            const std::size_t before = hs.pending();
            (void)hs.on_message(100, good_cmd.data(), good_cmd.size());
            taken += hs.pending() > before ? 1 : 0;
        }
        const std::uint64_t full = hs.refused(refusal::set_full);
        const auto t1 = hs.on_message(100, good_time.data(), good_time.size());
        check(taken == static_cast<int>(k_max_sender_entries) && hs.refused(refusal::set_full) == full + 1
                  && t1.empty(),
              "B is capped at k_max_sender_entries a step, and a TIME counts toward it");
        corp_command cc = good;
        cc.corp = cc.as_nation = C;
        const bytes c_cmd = encode_command(cc);
        const std::size_t before_c = hs.pending();
        (void)hs.on_message(101, c_cmd.data(), c_cmd.size());
        check(hs.pending() == before_c + 1, "C's command is still queued while B sits at its cap");
        check(hs.submit_local(mine) && hs.pending() == before_c + 2, "the host's own seat is not blocked by B either");
        (void)hs.close_step(1);
        const std::size_t after_close = hs.pending();
        (void)hs.on_message(100, good_cmd.data(), good_cmd.size());
        check(base == 0 && after_close == 0 && hs.pending() == 1, "the cap is per step: B sends again after the close");

        // An out-of-domain command from the host's own seat.
        const std::size_t pend = hs.pending();
        const std::uint64_t mal = hs.refused(refusal::malformed);
        corp_command bad = mine;
        bad.workforce = 500;
        corp_command nan = mine;
        nan.quantity = std::numeric_limits<float>::quiet_NaN();
        corp_command badverb = mine;
        badverb.verb = static_cast<corp_verb>(corp_verb_count);
        check(!hs.submit_local(bad) && !hs.submit_local(nan) && !hs.submit_local(badverb)
                  && hs.pending() == pend && hs.refused(refusal::malformed) == mal + 3,
              "submit_local refuses workforce 500, a NaN quantity and an unknown verb; nothing queued");

        // A left seat's nation returns to the pool (a fresh session: before step 0).
        host_session h2(cfg);
        h2.on_connect(1);
        auto o1 = h2.on_message(1, good_hello.data(), good_hello.size());
        welcome_msg w1;
        const bool first = o1.size() == 1 && decode_welcome(o1[0].data.data(), o1[0].data.size(), w1) && w1.nation == B;
        const bytes bye = encode_bye();
        (void)h2.on_message(1, bye.data(), bye.size());
        h2.on_connect(2);
        auto o2 = h2.on_message(2, good_hello.data(), good_hello.size());
        welcome_msg w2;
        check(first && h2.seats().at(1).left && o2.size() == 1
                  && decode_welcome(o2[0].data.data(), o2[0].data.size(), w2) && w2.nation == B,
              "after B's seat says BYE, a new connection is seated as B");
        h2.on_disconnect(1);
        check(h2.seats().count(1) == 0, "a disconnected connection's row is erased (the table stays bounded)");

        // The table is bounded.
        host_session h3(cfg);
        for (conn_id c = 1; c <= k_max_connections + 3; ++c)
            h3.on_connect(c);
        const conn_id over = static_cast<conn_id>(k_max_connections + 2);
        const auto ov = h3.on_message(over, good_hello.data(), good_hello.size());
        check(h3.seats().size() == k_max_connections && refused_reply(ov, refusal::session_full)
                  && h3.seats().count(over) == 0,
              "connections past k_max_connections are refused and never stored");
    }

    // ===== BL-1880: a dropped seat =====
    std::printf("-- dropped seat (BL-1880)\n");
    {
        // The codec.
        tick_set hs_set;
        hs_set.step = 12;
        set_entry un, re;
        un.what = set_entry::kind::unseat;
        un.from = B;
        re.what = set_entry::kind::reseat;
        re.from = C;
        hs_set.entries = {un, re};
        const bytes enc = encode_tick_set(hs_set);
        tick_set back;
        check(enc.size() == 1 + 4 + 2 + 5 + 5 && decode_tick_set(enc.data(), enc.size(), back) && back.step == 12
                  && back.entries.size() == 2 && back.entries[0].what == set_entry::kind::unseat
                  && back.entries[0].from == B && back.entries[1].what == set_entry::kind::reseat
                  && back.entries[1].from == C,
              "unseat and reseat entries are kind + nation (5 bytes each) and round-trip");
        tick_set sentinel;
        sentinel.step = 77;
        bytes padded = enc;
        padded.push_back(0);
        bytes null_un = enc;
        put32(null_un, 1 + 4 + 2 + 1, 0);
        bytes null_re = enc;
        put32(null_re, 1 + 4 + 2 + 5 + 1, 0);
        bytes short_re = enc;
        short_re.pop_back();
        check(!decode_tick_set(padded.data(), padded.size(), sentinel)
                  && !decode_tick_set(null_un.data(), null_un.size(), sentinel)
                  && !decode_tick_set(null_re.data(), null_re.size(), sentinel)
                  && !decode_tick_set(short_re.data(), short_re.size(), sentinel)
                  && sentinel.step == 77 && sentinel.entries.empty(),
              "a trailing byte, a null unseat or reseat nation, or a short entry is refused whole; nothing written");

        // The host: pool {A, C, B} so the held-first offer is visible.
        host_config dc = cfg;
        dc.seat_pool = {A, C, B};
        host_session h(dc);
        const bytes hello = encode_hello(dc.id);
        h.on_connect(1);
        h.on_connect(3);
        welcome_msg w1, w3;
        auto o1 = h.on_message(1, hello.data(), hello.size());
        auto o3 = h.on_message(3, hello.data(), hello.size());
        check(o1.size() == 1 && decode_welcome(o1[0].data.data(), o1[0].data.size(), w1) && w1.nation == C
                  && o3.size() == 1 && decode_welcome(o3[0].data.data(), o3[0].data.size(), w3) && w3.nation == B,
              "control: connection 1 seated as C, connection 3 as B");
        const bytes s0 = h.close_step(0);
        // B sends one command, then its connection is lost with no BYE.
        corp_command bc = good; // B's set_tax_tier
        const bytes b_cmd = encode_command(bc);
        (void)h.on_message(3, b_cmd.data(), b_cmd.size());
        h.on_disconnect(3);
        check(h.rival_held().size() == 1 && h.rival_held().count(B) == 1 && h.owed() == 1 && h.pending() == 1,
              "a welcomed seat lost without BYE: B held by the rival layer, its unseat owed");
        tick_set t0;
        check(decode_tick_set(s0.data(), s0.size(), t0) && t0.entries.size() == 2
                  && count_entries(t0, set_entry::kind::unseat) == 0,
              "the set already closed carries no unseat");
        const bytes s1 = h.close_step(1);
        tick_set t1;
        check(decode_tick_set(s1.data(), s1.size(), t1) && t1.entries.size() == 2
                  && t1.entries[0].what == set_entry::kind::command && t1.entries[0].from == B
                  && t1.entries[1].what == set_entry::kind::unseat && t1.entries[1].from == B
                  && h.owed() == 0 && h.rival_held().count(B) == 1,
              "the unseat closes into the NEXT set, after B's own last command");
        const bytes s2 = h.close_step(2);
        tick_set t2;
        check(decode_tick_set(s2.data(), s2.size(), t2) && t2.entries.empty(), "the unseat is stamped once");

        // C leaves for good (BYE): widened (NR-1410), the rival layer holds C too.
        const bytes bye = encode_bye();
        (void)h.on_message(1, bye.data(), bye.size());
        h.on_disconnect(1);
        check(h.rival_held().count(C) == 1 && h.owed() == 1, "a BYE then disconnect hands C to the rival layer (NR-1410)");
        (void)h.close_step(h.next_step_to_close()); // C's unseat closes

        // NR-1410: a HELLO with no token, or another seat's, is offered no held nation.
        h.on_connect(6);
        const auto o6 = h.on_message(6, hello.data(), hello.size());
        refusal r6 = refusal::none;
        check(o6.size() == 1 && decode_refuse(o6[0].data.data(), o6[0].data.size(), r6) && r6 == refusal::session_full
                  && h.rival_held().size() == 2,
              "a HELLO with no token is offered neither held nation (the pool is spent): refused");
        h.on_connect(7);
        const bytes wrong = encode_hello(dc.id, w1.token ^ 0x5Au);
        const auto o7 = h.on_message(7, wrong.data(), wrong.size());
        check(o7.size() == 1 && decode_refuse(o7[0].data.data(), o7[0].data.size(), r6) && h.rival_held().size() == 2,
              "a HELLO with a wrong token is refused too");
        check(w1.token != 0 && w3.token != 0 && w1.token != w3.token, "each seat was given its own nonzero token");
        const bytes hello_b = encode_hello(dc.id, w3.token);

        // A rejoin with B's token: B, not C.
        h.on_connect(2);
        welcome_msg w2;
        auto o2 = h.on_message(2, hello_b.data(), hello_b.size());
        check(o2.size() == 1 && decode_welcome(o2[0].data.data(), o2[0].data.size(), w2) && w2.nation == B
                  && w2.token == w3.token && h.rival_held().count(B) == 0 && h.owed() == 1 && h.pending() == 0,
              "a HELLO carrying B's token takes B back with the same token: a reseat owed, no seat entry queued");
        const std::vector<conn_id> req = h.snapshot_requests();
        check(req.size() == 1 && req[0] == 2, "the rejoin is owed the snapshot, as a late joiner is");
        corp_command am = good;
        am.corp = am.as_nation = A;
        check(h.submit_local(am), "control: the host queues a command in the same step");
        const bytes s3 = h.close_step(h.next_step_to_close());
        tick_set t3;
        check(decode_tick_set(s3.data(), s3.size(), t3) && t3.entries.size() == 2
                  && t3.entries[0].what == set_entry::kind::reseat && t3.entries[0].from == B
                  && t3.entries[1].what == set_entry::kind::command && t3.entries[1].from == A
                  && h.owed() == 0,
              "the reseat closes AHEAD of the set's commands");

        // A drop and a rejoin that never leave the queue cancel.
        h.on_disconnect(2);
        check(h.owed() == 1 && h.rival_held().count(B) == 1, "B drops again: an unseat owed");
        h.on_connect(4);
        welcome_msg w4;
        auto o4 = h.on_message(4, hello_b.data(), hello_b.size());
        check(o4.size() == 1 && decode_welcome(o4[0].data.data(), o4[0].data.size(), w4) && w4.nation == B
                  && h.owed() == 0 && h.rival_held().count(B) == 0 && h.pending() == 0,
              "a rejoin before the unseat closed cancels it: nothing owed, nothing queued");
        tick_set t4;
        const bytes s4 = h.close_step(h.next_step_to_close());
        check(decode_tick_set(s4.data(), s4.size(), t4) && t4.entries.empty(),
              "the cancelled pair never reaches the stream");
        h.on_disconnect(4);
        (void)h.close_step(h.next_step_to_close()); // the unseat closes
        h.on_connect(5);
        (void)h.on_message(5, hello_b.data(), hello_b.size()); // a reseat owed
        h.on_disconnect(5);                                // dropped before it closed
        check(h.owed() == 0 && h.rival_held().count(B) == 1,
              "a drop before a queued reseat closed cancels the reseat: still held, nothing owed");
        // NR-1410: B's human comes back on a new connection while the old one still
        // looks live (a ghost the host has not seen go). The ghost is dropped first.
        h.on_connect(10);
        (void)h.on_message(10, hello_b.data(), hello_b.size());
        h.on_connect(11);
        const auto o11 = h.on_message(11, hello_b.data(), hello_b.size());
        welcome_msg w11;
        refusal r10 = refusal::none;
        const bool ghost_refused = o11.size() == 2 && o11[0].conn == 10 && o11[0].then_disconnect
                                && decode_refuse(o11[0].data.data(), o11[0].data.size(), r10);
        const bool b_back = o11.size() == 2 && o11[1].conn == 11
                       && decode_welcome(o11[1].data.data(), o11[1].data.size(), w11) && w11.nation == B;
        check(ghost_refused && b_back && h.seats().count(10) == 0 && h.owed() == 1 && h.rival_held().count(B) == 0,
              "a HELLO with B's token while B's old connection lives drops the ghost and takes B back");

        // A refused connection disconnecting stamps nothing.
        host_session hr(dc);
        hr.on_connect(9);
        const bytes bad_hello = encode_hello({dc.id.build_id ^ 1u, dc.id.world_save_version, dc.id.save_game_version});
        (void)hr.on_message(9, bad_hello.data(), bad_hello.size());
        hr.on_disconnect(9);
        check(hr.owed() == 0 && hr.rival_held().empty(), "a refused connection's disconnect stamps nothing");

        // The world side, through apply_tick_set.
        world wd;
        const entity_id dA = wd.create_entity();
        const entity_id dB = wd.create_entity();
        const entity_id dC = wd.create_entity();
        wd.nations[dA].name = "Aster";
        wd.nations[dB].name = "Brann";
        wd.nations[dC].name = "Cyrel";
        wd.player_entity = dA;
        wd.extra_seats   = {dB}; // a second seat, as add_seat would leave it
        const entity_id bb = wd.create_entity(); // one of B's buildings
        wd.buildings[bb];
        wd.nations[dB].state_assets.push_back(bb);
        const std::uint64_t hd0 = wd.state_hash(0);
        recipe_registry reg;
        session_time clock;
        const auto one = [](std::uint32_t step, set_entry::kind k, entity_id n) {
            tick_set t;
            t.step = step;
            set_entry e;
            e.what = k;
            e.from = n;
            t.entries.push_back(e);
            return t;
        };
        check(is_seated(wd, dB) && !is_rival_held(wd, dB), "control: B is seated, not held");
        (void)apply_tick_set(wd, reg, one(1, set_entry::kind::unseat, dB), clock);
        const std::uint64_t hd1 = wd.state_hash(0);
        check(is_rival_held(wd, dB) && !is_seated(wd, dB) && holds_seat(wd, dB) && seated_nations(wd).size() == 1
                  && hd1 != hd0,
              "an unseat entry: B held by the rival layer, not seated to the simulation, hashed apart");
        (void)apply_tick_set(wd, reg, one(2, set_entry::kind::unseat, dB), clock);
        (void)apply_tick_set(wd, reg, one(2, set_entry::kind::unseat, dA), clock);
        (void)apply_tick_set(wd, reg, one(2, set_entry::kind::unseat, dC), clock);
        check(wd.state_hash(0) == hd1 && wd.rival_held_seats.size() == 1 && is_seated(wd, dA),
              "an unseat of a held nation, of the first seat, or of a nation with no seat changes nothing");
        // The layer touched B's building while it held the nation.
        wd.buildings[bb].ai_cooldown = 3;
        wd.buildings[bb].loss_streak = 2;
        (void)apply_tick_set(wd, reg, one(3, set_entry::kind::reseat, dB), clock);
        check(!is_rival_held(wd, dB) && is_seated(wd, dB) && wd.buildings[bb].ai_cooldown == 0
                  && wd.buildings[bb].loss_streak == 0 && wd.state_hash(0) != hd1,
              "a reseat entry: B seated again, the layer's cooldown and loss streak cleared");
        check(wd.state_hash(0) == hd0, "the reseat restores the pre-drop hash (nothing the layer queued carries)");
        const std::uint64_t hd3 = wd.state_hash(0);
        (void)apply_tick_set(wd, reg, one(4, set_entry::kind::reseat, dB), clock);
        (void)apply_tick_set(wd, reg, one(4, set_entry::kind::reseat, dC), clock);
        check(wd.state_hash(0) == hd3 && wd.rival_held_seats.empty(),
              "a reseat of a nation not held changes nothing");

        // BL-1879: a press applies as its sender's nation, and only to what that nation owns.
        net_press mb;
        mb.what    = net_press::op::mothball;
        mb.subject = bb;
        check(!apply_net_press(wd, reg, dA, mb) && !wd.buildings[bb].decommissioned && wd.state_hash(0) == hd3,
              "a mothball press from another nation touches nothing (B's building, A's press)");
        check(apply_net_press(wd, reg, dB, mb) && wd.buildings[bb].decommissioned,
              "a mothball press from the owner mothballs its building");
        check(apply_net_press(wd, reg, dB, mb) && !wd.buildings[bb].decommissioned && wd.state_hash(0) == hd3,
              "a second mothball press reopens it, back to the same hash");
        net_press dm;
        dm.what    = net_press::op::demolish;
        dm.subject = bb;
        check(!apply_net_press(wd, reg, dA, dm) && wd.buildings.count(bb) == 1 && wd.state_hash(0) == hd3,
              "a demolition press from another nation touches nothing");
        {
            // Review 2: a cancel of a queued order applies only to the sender's own.
            world::queued_build q;
            q.nation = dB;
            q.tile   = wd.buildings[bb].tile;
            q.type   = building_type::extraction_site;
            q.target = resource_type::iron_ore;
            wd.build_queue.push_back(q);
            net_press cq;
            cq.what   = net_press::op::cancel_queued;
            cq.index  = static_cast<std::uint32_t>(wd.build_queue.size() - 1);
            cq.tile   = q.tile;
            cq.type   = static_cast<std::uint8_t>(q.type);
            cq.target = static_cast<std::uint8_t>(q.target);
            cq.recipe = q.recipe;
            const std::size_t n0 = wd.build_queue.size();
            check(!apply_net_press(wd, reg, dA, cq) && wd.build_queue.size() == n0,
                  "a cancel press from another nation leaves B's queued order");
            check(apply_net_press(wd, reg, dB, cq) && wd.build_queue.size() == n0 - 1,
                  "the owner's cancel press removes it");
        }
    }

    std::printf("\nnet_wire_harness: %d passed, %d failed -> %s\n", g_pass, g_fail, g_fail == 0 ? "PASS" : "FAIL");
    return g_fail == 0 ? 0 : 1;
}
