// ---------------------------------------------------------------------------
// net_wire_harness — every netcode message is untrusted (BL-1877, R7)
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
// Review rows (2026-12-12): a HELLO after step 0 is refused (late join is
// BL-1878's); a refused connection cannot re-handshake; a nation whose seat left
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
    std::printf("net_wire_harness (BL-1877, R7): every message untrusted\n");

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
    cfg.wi          = {7u, 9u, h0};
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
    const bytes good_hello = encode_hello(cfg.id, cfg.wi);
    struct hrow { const char* name; bytes msg; refusal want; };
    std::vector<hrow> hrows;
    {
        bytes m = good_hello; put32(m, 1, 0xDEADBEEFu);         hrows.push_back({"bad magic", m, refusal::bad_magic});
        m = good_hello; m[5] = 2;                                hrows.push_back({"protocol 2", m, refusal::protocol_version});
        hrows.push_back({"another build id", encode_hello({cfg.id.build_id ^ 1u, 112, 31}, cfg.wi), refusal::build_id});
        hrows.push_back({"world save v111", encode_hello({cfg.id.build_id, 111, 31}, cfg.wi), refusal::world_save_version});
        hrows.push_back({"save game v30", encode_hello({cfg.id.build_id, 112, 30}, cfg.wi), refusal::save_game_version});
        hrows.push_back({"other world seed", encode_hello(cfg.id, {8u, 9u, h0}), refusal::world_mismatch});
        hrows.push_back({"other draw seed", encode_hello(cfg.id, {7u, 10u, h0}), refusal::world_mismatch});
        hrows.push_back({"other start hash", encode_hello(cfg.id, {7u, 9u, h0 ^ 1u}), refusal::world_mismatch});
        m = good_hello; m.pop_back();                            hrows.push_back({"truncated hello (38 B)", m, refusal::malformed});
        m = good_hello; m.push_back(0);                          hrows.push_back({"oversized hello (40 B)", m, refusal::malformed});
        m = bytes(1 << 20, 0x01);                                hrows.push_back({"1 MiB hello", m, refusal::malformed});
        hrows.push_back({"empty message", bytes{}, refusal::malformed});
        corp_command c; c.verb = corp_verb::set_tax_tier; c.corp = c.as_nation = B; c.order = 2;
        hrows.push_back({"command before hello", encode_command(c), refusal::out_of_phase});
        hrows.push_back({"ack before hello", encode_ack(0), refusal::out_of_phase});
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
    // BL-1874 x BL-1877: each welcome queues one seat entry for the step being
    // filled, so every instance seats that human at the same step.
    const std::size_t seats_q = hs.pending();
    check(seats_q == 2, "each welcome queues one seat entry (B, then C)");
    hs.on_connect(102);
    out = hs.on_message(102, good_hello.data(), good_hello.size());
    check(refused_reply(out, refusal::session_full), "a third client is refused: session_full");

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
        mrows.push_back({"ack of a step never closed", encode_ack(0), refusal::out_of_phase});
        mrows.push_back({"ack skipping ahead", encode_ack(5), refusal::out_of_phase});
        mrows.push_back({"ack truncated", bytes{7, 0, 0}, refusal::malformed});
        // phase and type
        mrows.push_back({"a second HELLO", good_hello, refusal::out_of_phase});
        mrows.push_back({"type 0", bytes{0}, refusal::malformed});
        mrows.push_back({"type 9", bytes{9, 0, 0, 0}, refusal::malformed});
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
            if (len > 0 && (i & 1)) m[0] = static_cast<std::uint8_t>(1 + splitmix64(s) % 8u);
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
        bytes kind3 = enc;
        kind3[1 + 4 + 2] = 3;
        tick_set b3;
        check(!decode_tick_set(kind3.data(), kind3.size(), b3),
              "an unknown entry kind (3) is refused");
    }
    check(!hs.clients_caught_up(2) && hs.clients_caught_up(1), "pacing: step 2 waits for the clients' ack of 0");
    const bytes ack0 = encode_ack(0);
    out = hs.on_message(100, ack0.data(), ack0.size());
    check(out.empty() && hs.seats().at(100).acked == 0, "control: ack 0 is taken once step 0 is closed");
    out = hs.on_message(100, ack0.data(), ack0.size());
    check(hs.seats().at(100).acked == 0, "a repeated ack 0 is refused");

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
    }

    // ===== 5. the client side: the host's stream is untrusted too =====
    std::printf("-- client\n");
    if (ts.entries.size() != 6)
        check(false, "the client rows need the six-entry set from the controls; skipped");
    else
    {
        client_session refused_client(cfg.id, cfg.wi);
        const bytes rf = encode_refuse(refusal::build_id);
        check(refused_client.on_message(rf.data(), rf.size())
                  && refused_client.state() == client_session::phase::refused
                  && refused_client.refused_because() == refusal::build_id,
              "control: a REFUSE before the welcome reports its reason");

        client_session cl(cfg.id, cfg.wi);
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
        check(cl.on_message(wel.data(), wel.size()) && cl.state() == client_session::phase::playing
                  && cl.nation() == B,
              "control: a good WELCOME seats the client as B");

        struct crow { const char* name; bytes msg; };
        std::vector<crow> crows;
        bytes m = set0; m.pop_back();          crows.push_back({"tick set truncated", m});
        m = set0; m.push_back(0);              crows.push_back({"tick set + trailing byte", m});
        tick_set s1 = ts; s1.step = 1;         crows.push_back({"tick set for step 1 when 0 is due", encode_tick_set(s1)});
        m = set0; m[5] = 0xFF; m[6] = 0xFF;    crows.push_back({"tick set count 65535", m});
        tick_set big; big.step = 0; big.entries.resize(k_max_set_entries + 1, ts.entries[3]);
        crows.push_back({"tick set over k_max_set_entries", encode_tick_set(big)});
        tick_set forged = ts; forged.entries[2].cmd.corp = C; forged.entries[2].cmd.as_nation = C;
        crows.push_back({"tick set carrying a command its sender could not send", encode_tick_set(forged)});
        tick_set nofrom = ts; nofrom.entries[3].from = null_entity;
        crows.push_back({"tick set entry from no nation", encode_tick_set(nofrom)});
        tick_set badtime = ts; badtime.entries[3].tc.speed = 9;
        crows.push_back({"tick set with set_speed 9", encode_tick_set(badtime)});
        tick_set firm = ts; firm.entries[2].cmd.verb = corp_verb::buy_corporation;
        crows.push_back({"tick set carrying a firm's verb", encode_tick_set(firm)});
        tick_set late; late.step = 0x80000000u; crows.push_back({"tick set step past INT_MAX", encode_tick_set(late)});
        m = set0; m[7] = 3;                    crows.push_back({"tick set entry kind 3", m});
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
    }

    // ===== 6. review rows =====
    std::printf("-- review rows\n");
    {
        // A re-HELLO on a refused connection (conn 10 was refused bad_magic above).
        const std::uint64_t oop = hs.refused(refusal::out_of_phase);
        const auto o = hs.on_message(10, good_hello.data(), good_hello.size());
        check(o.empty() && !hs.seats().at(10).welcomed && hs.refused(refusal::out_of_phase) == oop + 1,
              "a good HELLO on a refused connection is dropped, never re-handshaken");

        // A HELLO after step 0 has closed (hs closed step 0 in the controls).
        hs.on_connect(200);
        const auto late = hs.on_message(200, good_hello.data(), good_hello.size());
        check(refused_reply(late, refusal::out_of_phase) && !hs.seats().at(200).welcomed,
              "a HELLO after step 0 has closed is refused: out_of_phase");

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

    std::printf("\nnet_wire_harness: %d passed, %d failed -> %s\n", g_pass, g_fail, g_fail == 0 ? "PASS" : "FAIL");
    return g_fail == 0 ? 0 : 1;
}
