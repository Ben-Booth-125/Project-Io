#include "net_session.hpp"

#include "agent_protocol.hpp" // is_wire_nation_verb: one verb list for every wire
#include "sim_loop.hpp"       // sim_loop::max_speed (constants only; no SDL here)
#include "world/components.hpp"
#include "world/spawn_seat.hpp"   // add_seat: a seat entry seats its nation
#include "world/construction.hpp" // BL-1879: the press entry runs the app's own executors
#include "world/logistics.hpp"    // invalidate_logistics_caches (a mothball flips the anchor set)
#include "world/recipe_registry.hpp"
#include "world/world.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <utility>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace net
{
namespace
{

// --- little-endian writer / bounds-checked reader --------------------------------

struct writer
{
    bytes b;
    void u8(std::uint8_t v) { b.push_back(v); }
    void u16(std::uint16_t v)
    {
        for (int i = 0; i < 2; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    }
    void u32(std::uint32_t v)
    {
        for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    }
    void u64(std::uint64_t v)
    {
        for (int i = 0; i < 8; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    }
    void f32(float v)
    {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &v, sizeof bits);
        u32(bits);
    }
};

/// Every read checks the remaining length first; a short read fails the reader
/// for good, and the caller rejects the whole message.
struct reader
{
    const std::uint8_t* p  = nullptr;
    std::size_t         n  = 0;
    std::size_t         at = 0;
    bool                ok = true;

    bool need(std::size_t k)
    {
        if (!ok || n - at < k)
            ok = false;
        return ok;
    }
    std::uint8_t u8()
    {
        if (!need(1)) return 0;
        return p[at++];
    }
    std::uint16_t u16()
    {
        if (!need(2)) return 0;
        std::uint16_t v = 0;
        for (int i = 0; i < 2; ++i) v |= static_cast<std::uint16_t>(p[at++]) << (8 * i);
        return v;
    }
    std::uint32_t u32()
    {
        if (!need(4)) return 0;
        std::uint32_t v = 0;
        for (int i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(p[at++]) << (8 * i);
        return v;
    }
    std::uint64_t u64()
    {
        if (!need(8)) return 0;
        std::uint64_t v = 0;
        for (int i = 0; i < 8; ++i) v |= static_cast<std::uint64_t>(p[at++]) << (8 * i);
        return v;
    }
    float f32()
    {
        const std::uint32_t bits = u32();
        float v = 0.0f;
        std::memcpy(&v, &bits, sizeof v);
        return v;
    }
    bool done() const { return ok && at == n; }
};

void put_command_record(writer& w, const corp_command& c)
{
    w.u8(static_cast<std::uint8_t>(c.verb));
    w.u32(c.corp);
    w.u32(c.subject);
    w.u32(c.tile);
    w.u8(static_cast<std::uint8_t>(c.type));
    w.u8(static_cast<std::uint8_t>(c.target));
    w.u16(c.recipe);
    // workforce is an int whose domain is [0, 200]; a value outside it is not
    // encodable and goes out as an out-of-domain word the receiver refuses.
    w.u32(static_cast<std::uint32_t>(c.workforce));
    w.u8(c.road_tier);
    w.u8(c.road_side);
    w.u16(c.unit_type);
    w.f32(c.quantity);
    w.f32(c.floor_price);
    w.u32(c.order);
    w.u32(c.counterparty);
    w.u32(c.province);
    w.u32(c.as_nation);
    for (const std::uint32_t pv : c.air_provinces)
        w.u32(pv);
}

/// Read one command record and validate every field AS THE VALUE THAT LANDS,
/// the --serve COMMAND parse's domains (agent_protocol.cpp, BL-396) at binary
/// width. `out` is written only when every field passed.
bool get_command_record(reader& r, corp_command& out)
{
    const std::uint8_t  verb      = r.u8();
    const std::uint32_t corp      = r.u32();
    const std::uint32_t subject   = r.u32();
    const std::uint32_t tile      = r.u32();
    const std::uint8_t  type      = r.u8();
    const std::uint8_t  target    = r.u8();
    const std::uint16_t recipe    = r.u16();
    const std::uint32_t workforce = r.u32();
    const std::uint8_t  road_tier = r.u8();
    const std::uint8_t  road_side = r.u8();
    const std::uint16_t unit_type = r.u16();
    const float         quantity  = r.f32();
    const float         floor_pr  = r.f32();
    const std::uint32_t order     = r.u32();
    const std::uint32_t cp        = r.u32();
    const std::uint32_t province  = r.u32();
    const std::uint32_t as_nation = r.u32();
    std::array<std::uint32_t, k_air_mission_provinces_max> air{};
    for (auto& a : air)
        a = r.u32();
    if (!r.ok)
        return false;

    if (verb >= corp_verb_count) return false;                   // an enum the caller never named
    if (type >= building_type_count) return false;               // indexes per-type tables
    if (target >= static_cast<std::uint8_t>(resource_count)) return false;
    if (workforce > 200u) return false;                          // 0-200 internal (BL-1322); before the int cast
    if (road_tier < 1u || road_tier > 3u) return false;
    if (road_side > 5u && road_side != k_road_side_auto) return false;
    // Floats as the floats they are: NaN, an infinity or a negative is refused,
    // never replaced by a default (quantity 0 is NO CAP, floor 0 is "at market").
    if (!std::isfinite(quantity) || !std::isfinite(floor_pr)) return false;
    if (quantity < 0.0f || floor_pr < 0.0f) return false;
    if (std::signbit(quantity) || std::signbit(floor_pr)) return false; // -0.0 is not a canonical 0
    // air_provinces: packed ids first, no_province after - one canonical form.
    bool tail = false;
    for (const std::uint32_t a : air)
    {
        if (a == no_province) tail = true;
        else if (tail) return false;
    }

    corp_command c;
    c.verb         = static_cast<corp_verb>(verb);
    c.corp         = corp;
    c.subject      = subject;
    c.tile         = tile;
    c.type         = static_cast<building_type>(type);
    c.target       = static_cast<resource_type>(target);
    c.recipe       = recipe;
    c.workforce    = static_cast<int>(workforce);
    c.road_tier    = road_tier;
    c.road_side    = road_side;
    c.unit_type    = unit_type;
    c.quantity     = quantity;
    c.floor_price  = floor_pr;
    c.order        = order;
    c.counterparty = cp;
    c.province     = province;
    c.as_nation    = as_nation;
    c.air_provinces = air;
    out = c;
    return true;
}

// --- BL-1879: the press record ---------------------------------------------------

void put_press_record(writer& w, const net_press& p)
{
    w.u8(static_cast<std::uint8_t>(p.what));
    switch (p.what)
    {
        case net_press::op::build:
        case net_press::op::reduce:
            w.u32(p.tile);
            w.u8(p.type);
            w.u8(p.target);
            w.u16(p.recipe);
            break;
        case net_press::op::demolish:
        case net_press::op::mothball:
            w.u32(p.subject);
            break;
        case net_press::op::cancel_queued:
            w.u32(p.index);
            w.u32(p.tile);
            w.u8(p.type);
            w.u8(p.target);
            w.u16(p.recipe);
            break;
        case net_press::op::army_group:
            w.u8(p.group_kind);
            w.u32(p.subject);
            w.u8(static_cast<std::uint8_t>(std::min(p.units.size(), k_max_press_units + 1)));
            for (std::size_t i = 0; i < p.units.size() && i <= k_max_press_units; ++i)
                w.u32(p.units[i]);
            break;
        case net_press::op::space:
        {
            const space_command& c = p.space;
            w.u8(c.verb);
            w.u8(c.cls);
            w.u8(c.role);
            w.u32(c.node_body);
            w.u8(c.node_kind);
            w.u32(c.subject);
            w.u32(static_cast<std::uint32_t>(c.slot));
            w.u32(static_cast<std::uint32_t>(c.slot_to));
            w.u8(c.module);
            const std::size_t nn = std::min(c.name.size(), k_max_press_name_bytes + 1);
            w.u8(static_cast<std::uint8_t>(nn));
            for (std::size_t i = 0; i < nn; ++i)
                w.u8(static_cast<std::uint8_t>(c.name[i]));
            w.u8(c.layout.level);
            const std::size_t kn = std::min(c.layout.kinds.size(), k_max_press_layout_bytes + 1);
            w.u16(static_cast<std::uint16_t>(kn));
            for (std::size_t i = 0; i < kn; ++i)
                w.u8(c.layout.kinds[i]);
            for (const std::uint8_t d : c.design)
                w.u8(d);
            w.u32(c.target);
            w.u8(c.target_kind);
            w.u8(c.clear ? 1 : 0);
            w.u32(c.from_body);
            w.f32(c.amount);   // BL-1920: a standing rocket order's units a month
            break;
        }
    }
}

/// Read one press record, every field checked as the value that lands, the
/// space command's nation left null (the sender's, set at apply). `out` is
/// written only when every field passed.
bool get_press_record(reader& r, net_press& out)
{
    net_press p;
    const std::uint8_t op = r.u8();
    if (!r.ok || op > static_cast<std::uint8_t>(net_press::op::army_group))
        return false;
    p.what = static_cast<net_press::op>(op);
    switch (p.what)
    {
        case net_press::op::build:
        case net_press::op::reduce:
            p.tile   = r.u32();
            p.type   = r.u8();
            p.target = r.u8();
            p.recipe = r.u16();
            if (!r.ok || p.tile == null_entity || p.type >= building_type_count
                || p.target >= static_cast<std::uint8_t>(resource_count))
                return false;
            break;
        case net_press::op::demolish:
        case net_press::op::mothball:
            p.subject = r.u32();
            if (!r.ok || p.subject == null_entity)
                return false;
            break;
        case net_press::op::cancel_queued:
            p.index  = r.u32();
            p.tile   = r.u32();
            p.type   = r.u8();
            p.target = r.u8();
            p.recipe = r.u16();
            if (!r.ok || p.tile == null_entity || p.type >= building_type_count
                || p.target >= static_cast<std::uint8_t>(resource_count))
                return false;
            break;
        case net_press::op::army_group:
        {
            p.group_kind = r.u8();
            p.subject    = r.u32();
            const std::uint8_t n = r.u8();
            if (!r.ok || p.group_kind < 1 || p.group_kind > 3 || n == 0 || n > k_max_press_units
                || (p.group_kind == 2) != (p.subject != null_entity))
                return false;
            p.units.reserve(n);
            for (std::uint8_t i = 0; i < n; ++i)
            {
                const entity_id u = r.u32();
                if (!r.ok || u == null_entity || (!p.units.empty() && u <= p.units.back()))
                    return false; // ascending, so no unit twice
                p.units.push_back(u);
            }
            break;
        }
        case net_press::op::space:
        {
            space_command& c = p.space;
            c.verb      = r.u8();
            c.cls       = r.u8();
            c.role      = r.u8();
            c.node_body = r.u32();
            c.node_kind = r.u8();
            c.subject   = r.u32();
            c.slot      = static_cast<int32_t>(r.u32());
            c.slot_to   = static_cast<int32_t>(r.u32());
            c.module    = r.u8();
            const std::uint8_t nn = r.u8();
            if (!r.ok || nn > k_max_press_name_bytes)
                return false;
            c.name.reserve(nn);
            for (std::uint8_t i = 0; i < nn; ++i)
                c.name.push_back(static_cast<char>(r.u8()));
            c.layout.level = r.u8();
            const std::uint16_t kn = r.u16();
            if (!r.ok || kn > k_max_press_layout_bytes)
                return false;
            c.layout.kinds.reserve(kn);
            for (std::uint16_t i = 0; i < kn; ++i)
                c.layout.kinds.push_back(r.u8());
            for (std::uint8_t& d : c.design)
                d = r.u8();
            c.target      = r.u32();
            c.target_kind = r.u8();
            const std::uint8_t clear = r.u8();
            c.from_body   = r.u32();
            c.amount      = r.f32();
            if (!r.ok || clear > 1 || !std::isfinite(c.amount))
                return false;
            c.clear  = clear == 1;
            c.nation = null_entity; // the sender's, at apply - never the wire's
            break;
        }
    }
    out = std::move(p);
    return true;
}

bool valid_time(std::uint8_t kind, std::uint8_t speed, time_command& out)
{
    if (kind > static_cast<std::uint8_t>(time_kind::resume))
        return false;
    const time_kind k = static_cast<time_kind>(kind);
    if (k == time_kind::set_speed)
    {
        if (speed < 1u || speed > static_cast<unsigned>(sim_loop::max_speed))
            return false;
    }
    else if (speed != 0u)
        return false;
    out.kind  = k;
    out.speed = speed;
    return true;
}

bool type_is(const std::uint8_t* p, std::size_t n, msg_type t)
{
    return n >= 1 && p[0] == static_cast<std::uint8_t>(t);
}

constexpr std::size_t k_hello_bytes      = 31; // NR-1410: + the u64 rejoin token
constexpr std::size_t k_hello_bytes_v3   = 23; // read so an older build is told protocol_version
constexpr std::size_t k_welcome_bytes    = 21; // NR-1410: + the u64 rejoin token
constexpr std::size_t k_ack_bytes        = 15;
constexpr std::size_t k_snap_begin_bytes = 68;
constexpr std::size_t k_snap_piece_head  = 5; ///< type, epoch, index

/// Pieces a snapshot of @p total bytes is framed in.
std::size_t pieces_for(std::size_t total)
{
    return (total + k_snap_piece_bytes - 1) / k_snap_piece_bytes;
}

} // namespace

const char* refusal_name(refusal r)
{
    switch (r)
    {
        case refusal::none:               return "none";
        case refusal::malformed:          return "malformed";
        case refusal::bad_magic:          return "bad_magic";
        case refusal::protocol_version:   return "protocol_version";
        case refusal::build_id:           return "build_id";
        case refusal::world_save_version: return "world_save_version";
        case refusal::save_game_version:  return "save_game_version";
        case refusal::world_mismatch:     return "world_mismatch";
        case refusal::session_full:       return "session_full";
        case refusal::out_of_phase:       return "out_of_phase";
        case refusal::forged_actor:       return "forged_actor";
        case refusal::verb_not_allowed:   return "verb_not_allowed";
        case refusal::set_full:           return "set_full";
        default:                          return "?";
    }
}

std::uint64_t this_build_id()
{
    // FNV-1a over this executable's own image: two instances agree exactly when
    // they run the same binary (MULTIPLAYER_PRINCIPLES.md: "Same binary is the
    // guarantee"). A build stamp alone could match across Debug and Release, or
    // across two builds of one commit with different compilers.
    std::uint64_t h = 0xCBF29CE484222325ull;
    const auto mix = [&h](const unsigned char* p, std::size_t n) {
        for (std::size_t i = 0; i < n; ++i)
        {
            h ^= p[i];
            h *= 0x100000001B3ull;
        }
    };
    std::FILE* f = nullptr;
#ifdef _WIN32
    wchar_t path[4096];
    const DWORD len = GetModuleFileNameW(nullptr, path, 4096);
    if (len > 0 && len < 4096)
        f = _wfopen(path, L"rb");
#else
    f = std::fopen("/proc/self/exe", "rb");
#endif
    if (f)
    {
        unsigned char buf[1 << 16];
        std::size_t   got = 0;
        while ((got = std::fread(buf, 1, sizeof buf, f)) > 0)
            mix(buf, got);
        std::fclose(f);
        return h;
    }
    // No readable image: fall back to the compile stamp, and say so.
    std::fprintf(stderr, "[net] this_build_id: own image unreadable; using the compile stamp\n");
    const char stamp[] = __DATE__ " " __TIME__;
    mix(reinterpret_cast<const unsigned char*>(stamp), sizeof stamp);
    return h;
}

// --- encoders ---------------------------------------------------------------------

bytes encode_hello(const build_identity& id, std::uint64_t token)
{
    writer w;
    w.u8(static_cast<std::uint8_t>(msg_type::hello));
    w.u32(k_magic);
    w.u16(k_protocol_version);
    w.u64(id.build_id);
    w.u32(id.world_save_version);
    w.u32(id.save_game_version);
    w.u64(token);
    return std::move(w.b);
}

bytes encode_welcome(entity_id nation, std::uint16_t input_delay, std::uint32_t first_step, std::uint64_t token)
{
    writer w;
    w.u8(static_cast<std::uint8_t>(msg_type::welcome));
    w.u16(k_protocol_version);
    w.u32(nation);
    w.u16(input_delay);
    w.u32(first_step);
    w.u64(token);
    return std::move(w.b);
}

bytes encode_refuse(refusal r)
{
    writer w;
    w.u8(static_cast<std::uint8_t>(msg_type::refuse));
    w.u8(static_cast<std::uint8_t>(r));
    return std::move(w.b);
}

bytes encode_command(const corp_command& c)
{
    writer w;
    w.u8(static_cast<std::uint8_t>(msg_type::command));
    put_command_record(w, c);
    return std::move(w.b);
}

bytes encode_time(const time_command& t)
{
    writer w;
    w.u8(static_cast<std::uint8_t>(msg_type::time));
    w.u8(static_cast<std::uint8_t>(t.kind));
    w.u8(t.speed);
    return std::move(w.b);
}

bytes encode_press(const net_press& p)
{
    writer w;
    w.u8(static_cast<std::uint8_t>(msg_type::press));
    put_press_record(w, p);
    return std::move(w.b);
}

bool decode_press(const std::uint8_t* p, std::size_t n, net_press& out)
{
    if (!type_is(p, n, msg_type::press))
        return false;
    reader r{p, n, 1};
    net_press got;
    if (!get_press_record(r, got) || !r.done())
        return false;
    out = std::move(got);
    return true;
}

bytes encode_tick_set(const tick_set& s)
{
    writer w;
    w.u8(static_cast<std::uint8_t>(msg_type::tick_set));
    w.u32(s.step);
    w.u16(static_cast<std::uint16_t>(s.entries.size()));
    for (const set_entry& e : s.entries)
    {
        w.u8(static_cast<std::uint8_t>(e.what));
        w.u32(e.from);
        if (e.what == set_entry::kind::command)
            put_command_record(w, e.cmd);
        else if (e.what == set_entry::kind::seat || e.what == set_entry::kind::unseat
                 || e.what == set_entry::kind::reseat)
        {
            // no payload: the nation is `from`
        }
        else if (e.what == set_entry::kind::press)
            put_press_record(w, e.press);
        else if (e.what == set_entry::kind::clock)
        {
            w.u32(static_cast<std::uint32_t>(e.until >> 32));
            w.u32(static_cast<std::uint32_t>(e.until & 0xFFFFFFFFu));
        }
        else
        {
            w.u8(static_cast<std::uint8_t>(e.tc.kind));
            w.u8(e.tc.speed);
        }
    }
    return std::move(w.b);
}

bytes encode_ack(const ack_msg& a)
{
    writer w;
    w.u8(static_cast<std::uint8_t>(msg_type::ack));
    w.u16(a.epoch);
    w.u32(a.step);
    w.u64(a.state_hash);
    return std::move(w.b);
}

bytes encode_snap_begin(const snapshot_header& h)
{
    writer w;
    w.u8(static_cast<std::uint8_t>(msg_type::snap_begin));
    w.u16(h.epoch);
    w.u8(static_cast<std::uint8_t>(h.reason));
    w.u32(h.first_step);
    w.u32(h.diverged_step);
    w.u64(h.host_hash);
    w.u64(h.client_hash);
    w.u32(static_cast<std::uint32_t>(h.econ_tick));
    w.u32(static_cast<std::uint32_t>(h.day_tick));
    w.u8(h.speed);
    w.u8(h.paused ? 1u : 0u);
    w.u32(h.session_econ);
    w.u32(static_cast<std::uint32_t>(h.first_live));
    w.u64(h.clock_sim_tick);
    w.u64(h.state_hash);
    w.u32(h.total_bytes);
    w.u16(h.piece_count);
    return std::move(w.b);
}

bytes encode_snap_piece(std::uint16_t epoch, std::uint16_t index, const std::uint8_t* p, std::size_t n)
{
    writer w;
    w.b.reserve(k_snap_piece_head + n);
    w.u8(static_cast<std::uint8_t>(msg_type::snap_piece));
    w.u16(epoch);
    w.u16(index);
    w.b.insert(w.b.end(), p, p + n);
    return std::move(w.b);
}

std::vector<bytes> encode_snapshot(snapshot_header h, const bytes& snapshot)
{
    std::vector<bytes> out;
    if (snapshot.empty() || snapshot.size() > k_max_snapshot_bytes)
        return out;
    const std::size_t pieces = pieces_for(snapshot.size());
    h.total_bytes = static_cast<std::uint32_t>(snapshot.size());
    h.piece_count = static_cast<std::uint16_t>(pieces); // <= 1024 under the 256 MiB cap
    out.reserve(pieces + 1);
    out.push_back(encode_snap_begin(h));
    for (std::size_t i = 0; i < pieces; ++i)
    {
        const std::size_t at = i * k_snap_piece_bytes;
        const std::size_t n  = std::min(k_snap_piece_bytes, snapshot.size() - at);
        out.push_back(encode_snap_piece(h.epoch, static_cast<std::uint16_t>(i), snapshot.data() + at, n));
    }
    return out;
}

bytes encode_bye()
{
    return bytes{static_cast<std::uint8_t>(msg_type::bye)};
}

// --- decoders ---------------------------------------------------------------------

bool decode_hello(const std::uint8_t* p, std::size_t n, hello_msg& out)
{
    if (!type_is(p, n, msg_type::hello) || (n != k_hello_bytes && n != k_hello_bytes_v3))
        return false;
    reader r{p, n, 1};
    hello_msg h;
    h.magic                 = r.u32();
    h.protocol              = r.u16();
    h.id.build_id           = r.u64();
    h.id.world_save_version = r.u32();
    h.id.save_game_version  = r.u32();
    if (n == k_hello_bytes)
        h.token = r.u64();
    else if (h.protocol >= 4)
        return false; // a v4 HELLO carries its token
    if (!r.done())
        return false;
    out = h;
    return true;
}

bool decode_welcome(const std::uint8_t* p, std::size_t n, welcome_msg& out)
{
    if (!type_is(p, n, msg_type::welcome) || n != k_welcome_bytes)
        return false;
    reader r{p, n, 1};
    welcome_msg m;
    m.protocol    = r.u16();
    m.nation      = r.u32();
    m.input_delay = r.u16();
    m.first_step  = r.u32();
    m.token       = r.u64();
    if (!r.done())
        return false;
    if (m.token == 0 || m.nation == null_entity || m.input_delay < 1u || m.input_delay > k_max_input_delay
        || m.first_step > static_cast<std::uint32_t>(std::numeric_limits<int>::max()))
        return false;
    out = m;
    return true;
}

bool decode_refuse(const std::uint8_t* p, std::size_t n, refusal& out)
{
    if (!type_is(p, n, msg_type::refuse) || n != 2)
        return false;
    if (p[1] == 0 || p[1] >= static_cast<std::uint8_t>(refusal::count_))
        return false;
    out = static_cast<refusal>(p[1]);
    return true;
}

bool decode_command(const std::uint8_t* p, std::size_t n, corp_command& out)
{
    if (!type_is(p, n, msg_type::command) || n != 1 + k_command_record_bytes)
        return false;
    reader       r{p, n, 1};
    corp_command c;
    if (!get_command_record(r, c) || !r.done())
        return false;
    out = c;
    return true;
}

bool decode_time(const std::uint8_t* p, std::size_t n, time_command& out)
{
    if (!type_is(p, n, msg_type::time) || n != 3)
        return false;
    time_command t;
    if (!valid_time(p[1], p[2], t))
        return false;
    out = t;
    return true;
}

bool decode_tick_set(const std::uint8_t* p, std::size_t n, tick_set& out)
{
    if (!type_is(p, n, msg_type::tick_set))
        return false;
    reader r{p, n, 1};
    tick_set s;
    s.step = r.u32();
    const std::uint16_t count = r.u16();
    if (!r.ok || count > k_max_set_entries + 1 // + the host's one clock entry, checked below
        || s.step > static_cast<std::uint32_t>(std::numeric_limits<int>::max()))
        return false; // the step lands in corp_command::tick, an int
    s.entries.reserve(count);
    for (std::uint16_t i = 0; i < count; ++i)
    {
        set_entry e;
        const std::uint8_t kind = r.u8();
        e.from = r.u32();
        if (!r.ok || e.from == null_entity)
            return false;
        if (kind == static_cast<std::uint8_t>(set_entry::kind::command))
        {
            e.what = set_entry::kind::command;
            if (!get_command_record(r, e.cmd))
                return false;
            // Defence in depth: even the host's stream must carry only commands
            // its sender could legally send as itself.
            if (gate_command(e.cmd, e.from) != refusal::none)
                return false;
        }
        else if (kind == static_cast<std::uint8_t>(set_entry::kind::time))
        {
            e.what = set_entry::kind::time;
            const std::uint8_t k  = r.u8();
            const std::uint8_t sp = r.u8();
            if (!r.ok || !valid_time(k, sp, e.tc))
                return false;
        }
        else if (kind == static_cast<std::uint8_t>(set_entry::kind::seat))
            e.what = set_entry::kind::seat; // from already read and non-null
        else if (kind == static_cast<std::uint8_t>(set_entry::kind::unseat))
            e.what = set_entry::kind::unseat; // BL-1880: from already read and non-null
        else if (kind == static_cast<std::uint8_t>(set_entry::kind::reseat))
            e.what = set_entry::kind::reseat; // BL-1880
        else if (kind == static_cast<std::uint8_t>(set_entry::kind::press))
        {
            e.what = set_entry::kind::press;
            if (!get_press_record(r, e.press))
                return false;
        }
        else if (kind == static_cast<std::uint8_t>(set_entry::kind::clock))
        {
            e.what = set_entry::kind::clock;
            const std::uint64_t hi = r.u32();
            const std::uint64_t lo = r.u32();
            e.until = (hi << 32) | lo;
            if (!r.ok || e.until > k_max_clock_until)
                return false;
        }
        else
            return false;
        s.entries.push_back(e);
    }
    if (!r.done())
        return false;
    // At most one clock entry, and only it may take the slot past the cap.
    std::size_t clocks = 0;
    for (const set_entry& e : s.entries)
        if (e.what == set_entry::kind::clock)
            ++clocks;
    if (clocks > 1 || s.entries.size() - clocks > k_max_set_entries)
        return false;
    out = std::move(s);
    return true;
}

bool decode_ack(const std::uint8_t* p, std::size_t n, ack_msg& out)
{
    if (!type_is(p, n, msg_type::ack) || n != k_ack_bytes)
        return false;
    reader  r{p, n, 1};
    ack_msg a;
    a.epoch      = r.u16();
    a.step       = r.u32();
    a.state_hash = r.u64();
    if (!r.done() || a.epoch == 0
        || a.step > static_cast<std::uint32_t>(std::numeric_limits<int>::max()))
        return false; // epoch 0 answers no snapshot; the step is an int downstream
    out = a;
    return true;
}

bool decode_snap_begin(const std::uint8_t* p, std::size_t n, snapshot_header& out)
{
    if (!type_is(p, n, msg_type::snap_begin) || n != k_snap_begin_bytes)
        return false;
    reader          r{p, n, 1};
    snapshot_header h;
    h.epoch = r.u16();
    const std::uint8_t reason = r.u8();
    h.first_step    = r.u32();
    h.diverged_step = r.u32();
    h.host_hash     = r.u64();
    h.client_hash   = r.u64();
    const std::uint32_t econ = r.u32();
    const std::uint32_t day  = r.u32();
    h.speed = r.u8();
    const std::uint8_t paused = r.u8();
    h.session_econ = r.u32();
    const std::uint32_t first_live = r.u32();
    h.clock_sim_tick = r.u64();
    h.state_hash     = r.u64();
    h.total_bytes    = r.u32();
    h.piece_count    = r.u16();
    if (!r.done())
        return false;
    constexpr std::uint32_t int_max = static_cast<std::uint32_t>(std::numeric_limits<int>::max());
    // Each field as the value that lands: the ticks and steps are ints downstream
    // (never negative), the speed a tier, the flag a flag, and the counts must
    // frame exactly the bytes the header promises.
    if (h.epoch == 0 || reason > static_cast<std::uint8_t>(snap_reason::resync)
        || h.first_step > int_max || h.diverged_step > int_max || econ > int_max || day > int_max
        || h.session_econ > int_max || first_live > int_max
        || h.speed < 1u || h.speed > static_cast<unsigned>(sim_loop::max_speed) || paused > 1u
        || h.total_bytes == 0 || h.total_bytes > k_max_snapshot_bytes
        || h.piece_count != pieces_for(h.total_bytes))
        return false;
    if (reason == static_cast<std::uint8_t>(snap_reason::join)
        && (h.diverged_step != 0 || h.host_hash != 0 || h.client_hash != 0))
        return false; // a join names no divergence
    h.reason     = static_cast<snap_reason>(reason);
    h.econ_tick  = static_cast<std::int32_t>(econ);
    h.day_tick   = static_cast<std::int32_t>(day);
    h.paused     = paused == 1u;
    h.first_live = static_cast<std::int32_t>(first_live);
    out = h;
    return true;
}

bool decode_snap_piece(const std::uint8_t* p, std::size_t n, std::uint16_t& epoch, std::uint16_t& index,
                       const std::uint8_t*& data, std::size_t& len)
{
    if (!type_is(p, n, msg_type::snap_piece) || n <= k_snap_piece_head
        || n > k_snap_piece_head + k_snap_piece_bytes)
        return false;
    reader r{p, n, 1};
    const std::uint16_t e = r.u16();
    const std::uint16_t i = r.u16();
    if (!r.ok || e == 0)
        return false;
    epoch = e;
    index = i;
    data  = p + k_snap_piece_head;
    len   = n - k_snap_piece_head;
    return true;
}

refusal gate_command(const corp_command& c, entity_id nation)
{
    if (nation == null_entity)
        return refusal::forged_actor;
    if (!agent_protocol::is_wire_nation_verb(c.verb) || c.verb == corp_verb::take_seat)
        return refusal::verb_not_allowed;
    if (c.corp != nation || c.as_nation != nation)
        return refusal::forged_actor;
    return refusal::none;
}

// --- host ---------------------------------------------------------------------------

host_session::host_session(host_config cfg) : m_cfg(std::move(cfg)) {}

std::uint64_t host_session::next_token()
{
    // splitmix64 over the host's seed: unguessable when the seed is (the app draws
    // it from the OS), never 0, never world state.
    std::uint64_t z = (m_token_state += 0x9E3779B97F4A7C15ull) ^ m_cfg.token_seed;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return z == 0 ? 1 : z;
}

void host_session::on_connect(conn_id c)
{
    // Review fix (2026-12-12): the table is bounded. A connection past the cap is
    // never stored; on_message refuses it session_full.
    if (m_seats.size() < k_max_connections)
        m_seats.emplace(c, seat{});
}

void host_session::on_disconnect(conn_id c)
{
    // BL-1880 (§ A dropped seat): a welcomed seat whose connection has gone hands
    // its nation to the rival layer from the next set closed. Widened (Ben,
    // 2026-12-14, NR-1410): a BYE (a human leaving for good) and a seat dropped
    // after repeated desyncs count alike. A refused or never-welcomed connection
    // seated nothing. The host's nation never drops.
    if (const auto it = m_seats.find(c); it != m_seats.end())
    {
        const seat& s = it->second;
        if (s.welcomed && s.nation != null_entity && s.nation != m_cfg.host_nation
            && m_rival_held.count(s.nation) == 0)
        {
            const entity_id n = s.nation;
            m_rival_held.insert(n);
            // A reseat for this nation that never left the queue is cancelled
            // instead: the stream never named it, so the nation is still held.
            const auto r = std::find_if(m_owed_front.begin(), m_owed_front.end(),
                                        [n](const set_entry& e) { return e.from == n; });
            if (r != m_owed_front.end())
                m_owed_front.erase(r);
            else
            {
                set_entry e;
                e.what = set_entry::kind::unseat;
                e.from = n;
                m_owed_back.push_back(e);
            }
        }
    }
    // Gone for good (a conn id is never reused), so the row is erased: the table
    // cannot grow without bound, and its nation returns to the pool.
    m_seats.erase(c);
}

std::uint64_t host_session::refused_total() const
{
    std::uint64_t t = 0;
    for (std::size_t i = 1; i < static_cast<std::size_t>(refusal::count_); ++i)
        t += m_refused[i];
    return t;
}

refusal host_session::handshake(const hello_msg& h, entity_id& nation_out) const
{
    if (h.magic != k_magic) return refusal::bad_magic;
    if (h.protocol != k_protocol_version) return refusal::protocol_version;
    if (h.id.build_id != m_cfg.id.build_id) return refusal::build_id;
    if (h.id.world_save_version != m_cfg.id.world_save_version) return refusal::world_save_version;
    if (h.id.save_game_version != m_cfg.id.save_game_version) return refusal::save_game_version;
    // No world identity is compared: the client holds no world until the host's
    // snapshot arrives (BL-1878), so a join is admitted at any step.
    // BL-1880 + NR-1410: a nation the rival layer holds for a dropped human goes
    // back only to the HELLO carrying that nation's rejoin token.
    if (h.token != 0)
        for (const entity_id n : m_cfg.seat_pool)
            if (n != null_entity && n != m_cfg.host_nation && m_rival_held.count(n) != 0 && token_of(n) == h.token)
            {
                nation_out = n;
                return refusal::none;
            }
    // The session table: the first pooled nation no live connection holds. A seat
    // that left gives its nation back.
    for (const entity_id n : m_cfg.seat_pool)
    {
        if (n == null_entity || n == m_cfg.host_nation || m_rival_held.count(n) != 0) // held for its human
            continue;
        bool held = false;
        for (const auto& [id, s] : m_seats)
            if (s.welcomed && !s.left && s.nation == n)
                held = true;
        if (!held)
        {
            nation_out = n;
            return refusal::none;
        }
    }
    return refusal::session_full;
}

bool host_session::enqueue(const set_entry& e)
{
    // Review fix: each sender has its own share of the step, so one connection
    // (or the host's own seat) cannot fill the set and starve the others. TIME
    // counts toward it like a command.
    int& mine = m_pending_by[e.from];
    // BL-1879 review 2: and its share of the step's BYTES, so a few large press
    // records cannot fill the set the count cap would still admit.
    std::size_t cost = 16; // a time entry, and the entry header of any kind
    if (e.what == set_entry::kind::command)
        cost += k_command_record_bytes;
    else if (e.what == set_entry::kind::press)
        cost += encode_press(e.press).size();
    std::size_t& my_bytes = m_pending_bytes_by[e.from];
    if (m_pending.size() >= k_max_set_entries || mine >= static_cast<int>(k_max_sender_entries)
        || my_bytes + cost > k_max_sender_bytes)
    {
        count(refusal::set_full);
        return false;
    }
    ++mine;
    my_bytes += cost;
    m_pending.push_back(e);
    return true;
}

std::vector<outgoing> host_session::on_message(conn_id c, const std::uint8_t* p, std::size_t n)
{
    std::vector<outgoing> out;
    auto it = m_seats.find(c);
    if (it == m_seats.end())
    {
        if (m_seats.size() >= k_max_connections)
        {
            // Never stored: the table stays bounded.
            count(refusal::session_full);
            out.push_back({c, encode_refuse(refusal::session_full), true});
            return out;
        }
        it = m_seats.emplace(c, seat{}).first;
    }
    seat& s = it->second;
    if (s.left)
    {
        // A closed seat - refused, said BYE - is never re-handshaken; whatever it
        // sends is dropped.
        count(refusal::out_of_phase);
        return out;
    }

    if (!s.welcomed)
    {
        // Before the handshake only HELLO is admitted; anything else ends the
        // connection with the reason, and nothing is seated.
        hello_msg h;
        refusal   why = refusal::none;
        entity_id nation = null_entity;
        if (!type_is(p, n, msg_type::hello))
            why = (n >= 1 && p[0] >= 1 && p[0] <= 10) ? refusal::out_of_phase : refusal::malformed;
        else if (!decode_hello(p, n, h))
            why = refusal::malformed;
        else
        {
            // NR-1410: a HELLO carrying the token of a nation a live connection still
            // holds is that human back before the old connection was seen to go (a
            // ghost). The ghost is dropped first, so the nation is held and returns.
            if (h.token != 0 && h.protocol == k_protocol_version)
            {
                conn_id ghost = 0;
                for (const auto& [gc, gs] : m_seats)
                    if (gc != c && gs.welcomed && !gs.left && gs.nation != null_entity
                        && token_of(gs.nation) == h.token)
                        ghost = gc;
                if (ghost != 0)
                {
                    on_disconnect(ghost);
                    out.push_back({ghost, encode_refuse(refusal::session_full), true});
                }
            }
            why = handshake(h, nation);
        }
        if (why != refusal::none)
        {
            count(why);
            s.left = true; // review fix: closed; a second HELLO cannot try again
            out.push_back({c, encode_refuse(why), true});
            return out;
        }
        // BL-1899 x BL-1902: the seat is taken in the world through the stream,
        // at the step being filled, so every instance seats this human at the
        // same step. It is the nation's first entry, so only a full set (512)
        // can refuse it - and then the connection is not welcomed at all.
        if (m_rival_held.count(nation) != 0)
        {
            // BL-1880: a rejoin onto a nation the rival layer holds. The human
            // holds it again from the step its RESEAT closes into (ahead of every
            // command in that set); an unseat still queued is cancelled instead,
            // and the stream never names either. Owed, so never refused.
            m_rival_held.erase(nation);
            const auto u = std::find_if(m_owed_back.begin(), m_owed_back.end(),
                                        [nation](const set_entry& e) { return e.from == nation; });
            if (u != m_owed_back.end())
                m_owed_back.erase(u);
            else
            {
                set_entry re;
                re.what = set_entry::kind::reseat;
                re.from = nation;
                m_owed_front.push_back(re);
            }
        }
        else
        {
            set_entry seat_e;
            seat_e.what = set_entry::kind::seat;
            seat_e.from = nation;
            if (!enqueue(seat_e))
            {
                s.left = true;
                out.push_back({c, encode_refuse(refusal::session_full), true});
                return out;
            }
        }
        s.nation   = nation;
        s.welcomed = true;
        // BL-1878: owed the snapshot of the current boundary. Its ack stands at
        // that boundary from now, so the host's pacing does not wait on a client
        // that has not yet been sent a world.
        s.needs_snapshot = true;
        s.reason         = snap_reason::join;
        s.acked          = m_last_applied;
        // NR-1410: a rejoin keeps its token; a fresh seat is given a new one.
        std::uint64_t& tok = m_tokens[nation];
        if (tok == 0 || tok != h.token)
            tok = next_token();
        out.push_back({c, encode_welcome(nation, m_cfg.input_delay,
                                         static_cast<std::uint32_t>(m_last_applied + 1), tok), false});
        return out;
    }

    if (n == 0)
    {
        count(refusal::malformed);
        return out;
    }
    switch (static_cast<msg_type>(p[0]))
    {
        case msg_type::command:
        {
            corp_command cmd;
            if (!decode_command(p, n, cmd))
            {
                count(refusal::malformed);
                return out;
            }
            const refusal why = gate_command(cmd, s.nation);
            if (why != refusal::none)
            {
                count(why);
                return out;
            }
            set_entry e;
            e.what = set_entry::kind::command;
            e.from = s.nation;
            e.cmd  = cmd;
            (void)enqueue(e);
            return out;
        }
        case msg_type::press:
        {
            net_press pr;
            if (!decode_press(p, n, pr))
            {
                count(refusal::malformed);
                return out;
            }
            set_entry e;
            e.what  = set_entry::kind::press;
            e.from  = s.nation; // a press acts only as its sender's nation
            e.press = std::move(pr);
            (void)enqueue(e);
            return out;
        }
        case msg_type::time:
        {
            time_command tc;
            if (!decode_time(p, n, tc))
            {
                count(refusal::malformed);
                return out;
            }
            set_entry e;
            e.what = set_entry::kind::time;
            e.from = s.nation;
            e.tc   = tc;
            (void)enqueue(e);
            return out;
        }
        case msg_type::ack:
        {
            ack_msg a;
            if (!decode_ack(p, n, a))
            {
                count(refusal::malformed);
                return out;
            }
            // An ACK answering an older snapshot was sent before the client took
            // the newer one; it says nothing about the world it now holds. Dropped,
            // not refused: the client did nothing wrong. Likewise while a snapshot
            // is owed (a desync caught, its resync not yet sent).
            if (a.epoch < s.epoch || s.needs_snapshot)
                return out;
            // An epoch never sent is a lie; so is an ack of a set never sent, and a
            // skipped one is a gap.
            if (a.epoch != s.epoch || static_cast<std::int64_t>(a.step) != s.acked + 1
                || a.step >= m_next_close)
            {
                count(refusal::out_of_phase);
                return out;
            }
            s.acked = a.step;
            // BL-1878 (§ Desync): compare with the host's own hash for that step.
            // The client may be up to the input delay ahead; then its hash waits
            // for the host's (record_hash compares it).
            if (const auto h = m_hashes.find(a.step); h != m_hashes.end())
            {
                if (h->second != a.state_hash)
                    flag_desync(c, s, a.step, h->second, a.state_hash);
            }
            else if (static_cast<std::int64_t>(a.step) > m_last_applied)
                s.unverified[a.step] = a.state_hash;
            return out;
        }
        case msg_type::bye:
            if (n != 1)
            {
                count(refusal::malformed);
                return out;
            }
            s.left = true;
            return out;
        case msg_type::hello:
            count(refusal::out_of_phase);
            return out;
        default:
            count(refusal::malformed);
            return out;
    }
}

void host_session::flag_desync(conn_id c, seat& s, std::uint32_t step, std::uint64_t host_h,
                               std::uint64_t client_h)
{
    // The first disagreement names the step; one resync heals it, so a second
    // mismatch reported before that resync is sent adds nothing.
    if (s.needs_snapshot || s.left)
        return;
    ++m_desyncs;
    if (s.resyncs >= k_max_resyncs)
    {
        s.left = true;
        m_dropped.push_back(c);
        return;
    }
    s.needs_snapshot = true;
    s.reason         = snap_reason::resync;
    s.diverged_step  = step;
    s.host_hash      = host_h;
    s.client_hash    = client_h;
    ++s.resyncs;
}

std::vector<conn_id> host_session::take_dropped()
{
    std::vector<conn_id> out;
    out.swap(m_dropped);
    return out;
}

void host_session::record_hash(std::uint32_t step, std::uint64_t hash)
{
    m_hashes[step] = hash;
    m_last_applied = static_cast<std::int64_t>(step);
    while (m_hashes.size() > k_hash_window)
        m_hashes.erase(m_hashes.begin());
    for (auto& [id, s] : m_seats)
    {
        if (const auto u = s.unverified.find(step); u != s.unverified.end())
        {
            if (u->second != hash && !s.left)
                flag_desync(id, s, step, hash, u->second);
        }
        s.unverified.erase(s.unverified.begin(), s.unverified.upper_bound(step));
    }
}

std::vector<conn_id> host_session::snapshot_requests() const
{
    std::vector<conn_id> out;
    for (const auto& [id, s] : m_seats)
        if (s.welcomed && !s.left && s.needs_snapshot)
            out.push_back(id);
    return out;
}

snapshot_header host_session::begin_snapshot(conn_id c)
{
    snapshot_header h;
    const auto it = m_seats.find(c);
    if (it == m_seats.end())
        return h;
    seat& s = it->second;
    s.epoch = static_cast<std::uint16_t>(s.epoch + 1u); // a connection is never resynced 65535 times
    s.needs_snapshot = false;
    s.acked = m_last_applied;
    s.unverified.clear();
    h.epoch      = s.epoch;
    h.reason     = s.reason;
    h.first_step = static_cast<std::uint32_t>(m_last_applied + 1);
    if (s.reason == snap_reason::resync)
    {
        h.diverged_step = s.diverged_step;
        h.host_hash     = s.host_hash;
        h.client_hash   = s.client_hash;
    }
    return h;
}

bool host_session::streaming(conn_id c) const
{
    const auto it = m_seats.find(c);
    return it != m_seats.end() && it->second.welcomed && !it->second.left
        && !it->second.needs_snapshot && it->second.epoch > 0;
}

bool host_session::submit_local(const corp_command& cmd)
{
    // Review fix: the host's own command takes the wire's domain checks too - it
    // is encoded and decoded before it is queued - so a set that cannot decode
    // (and would end every client's session) is never broadcast.
    const bytes  wire = encode_command(cmd);
    corp_command checked;
    if (!decode_command(wire.data(), wire.size(), checked))
    {
        count(refusal::malformed);
        return false;
    }
    const refusal why = gate_command(checked, m_cfg.host_nation);
    if (why != refusal::none)
    {
        count(why);
        return false;
    }
    set_entry e;
    e.what = set_entry::kind::command;
    e.from = m_cfg.host_nation;
    e.cmd  = checked;
    return enqueue(e);
}

bool host_session::submit_local_press(const net_press& p)
{
    const bytes wire = encode_press(p);
    net_press checked;
    if (!decode_press(wire.data(), wire.size(), checked))
    {
        count(refusal::malformed);
        return false;
    }
    set_entry e;
    e.what  = set_entry::kind::press;
    e.from  = m_cfg.host_nation;
    e.press = std::move(checked);
    return enqueue(e);
}

bool host_session::submit_local_time(const time_command& tc)
{
    time_command checked;
    if (!valid_time(static_cast<std::uint8_t>(tc.kind), tc.speed, checked))
    {
        count(refusal::malformed);
        return false;
    }
    set_entry e;
    e.what = set_entry::kind::time;
    e.from = m_cfg.host_nation;
    e.tc   = checked;
    return enqueue(e);
}

bytes host_session::close_step(std::uint32_t step, std::uint64_t clock_until)
{
    if (clock_until > k_max_clock_until)
        clock_until = k_max_clock_until; // the host's own value: never past what a client accepts
    set_entry e;
    e.what  = set_entry::kind::clock;
    e.from  = m_cfg.host_nation;
    e.until = clock_until;
    return close_step_with(step, &e);
}

bytes host_session::close_step(std::uint32_t step)
{
    return close_step_with(step, nullptr);
}

bytes host_session::close_step_with(std::uint32_t step, const set_entry* clock)
{
    tick_set s;
    s.step = step;
    if (m_owed_front.empty() && m_owed_back.empty())
        s.entries = std::move(m_pending); // every session with no drop: exactly as before
    else
    {
        // BL-1880: reseats ahead of the queued entries, unseats after them, as
        // many as the set's cap leaves room for; the rest close into the next.
        std::size_t room = k_max_set_entries - std::min(k_max_set_entries, m_pending.size());
        const std::size_t f = std::min(room, m_owed_front.size());
        room -= f;
        const std::size_t b = std::min(room, m_owed_back.size());
        s.entries.reserve(f + m_pending.size() + b);
        s.entries.insert(s.entries.end(), m_owed_front.begin(), m_owed_front.begin() + static_cast<std::ptrdiff_t>(f));
        s.entries.insert(s.entries.end(), m_pending.begin(), m_pending.end());
        s.entries.insert(s.entries.end(), m_owed_back.begin(), m_owed_back.begin() + static_cast<std::ptrdiff_t>(b));
        m_owed_front.erase(m_owed_front.begin(), m_owed_front.begin() + static_cast<std::ptrdiff_t>(f));
        m_owed_back.erase(m_owed_back.begin(), m_owed_back.begin() + static_cast<std::ptrdiff_t>(b));
    }
    if (clock)
        s.entries.push_back(*clock); // last, past the cap on purpose: the host's one clock entry
    m_pending.clear();
    m_pending_by.clear();
    m_pending_bytes_by.clear();
    if (step == m_next_close)
        ++m_next_close;
    return encode_tick_set(s);
}

bool host_session::clients_caught_up(std::uint32_t step) const
{
    const std::int64_t need = static_cast<std::int64_t>(step) - m_cfg.input_delay;
    for (const auto& [id, s] : m_seats)
        if (s.welcomed && !s.left && s.acked < need)
            return false;
    return true;
}

bool host_session::any_client_welcomed() const
{
    for (const auto& [id, s] : m_seats)
        if (s.welcomed)
            return true;
    return false;
}

bool host_session::all_clients_left() const
{
    for (const auto& [id, s] : m_seats)
        if (s.welcomed && !s.left)
            return false;
    return true;
}

// --- client ---------------------------------------------------------------------------

bool client_session::on_message(const std::uint8_t* p, std::size_t n)
{
    // A refusal here changes nothing but the malformed counter: the caller, who
    // knows a client cannot play on without the host's stream, decides to end.
    if (m_phase == phase::awaiting_welcome)
    {
        welcome_msg wm;
        refusal     why = refusal::none;
        if (decode_welcome(p, n, wm) && wm.protocol == k_protocol_version)
        {
            m_nation     = wm.nation;
            m_token      = wm.token; // NR-1410
            m_delay      = wm.input_delay;
            m_first_step = wm.first_step;
            m_phase      = phase::awaiting_snapshot;
            return true;
        }
        if (decode_refuse(p, n, why))
        {
            m_refusal = why;
            m_phase   = phase::refused;
            return true;
        }
        ++m_malformed;
        return false;
    }
    if (m_phase != phase::playing && m_phase != phase::awaiting_snapshot)
    {
        ++m_malformed;
        return false;
    }
    if (type_is(p, n, msg_type::snap_begin))
    {
        // A new snapshot: a join's first, or a resync's. Its epoch must rise, a
        // join may come only before play and a resync only during it, and the
        // first must start where the welcome said.
        snapshot_header h;
        // The host opens exactly one epoch per snapshot it sends this client; a
        // resync names a step before the one it starts from.
        if (!decode_snap_begin(p, n, h) || h.epoch != m_epoch + 1u || m_receiving || m_snap_ready
            || (h.reason == snap_reason::resync && h.diverged_step >= h.first_step)
            || (m_phase == phase::awaiting_snapshot
                && (h.reason != snap_reason::join || h.first_step != m_first_step))
            || (m_phase == phase::playing && h.reason != snap_reason::resync))
        {
            ++m_malformed;
            return false;
        }
        m_epoch      = h.epoch;
        m_snap       = h;
        m_snap_bytes.clear(); // grown piece by piece: nothing is allocated before the bytes arrive
        m_next_piece = 0;
        m_receiving  = true;
        m_sets.clear();            // every set from first_step on is sent again after the pieces
        m_next_set = h.first_step;
        return true;
    }
    if (type_is(p, n, msg_type::snap_piece))
    {
        std::uint16_t       epoch = 0, index = 0;
        const std::uint8_t* data  = nullptr;
        std::size_t         len   = 0;
        const std::size_t   at    = static_cast<std::size_t>(m_next_piece) * k_snap_piece_bytes;
        const std::size_t   want  = m_receiving && at < m_snap.total_bytes
                                        ? std::min(k_snap_piece_bytes, m_snap.total_bytes - at)
                                        : 0;
        if (!decode_snap_piece(p, n, epoch, index, data, len) || !m_receiving || epoch != m_epoch
            || index != m_next_piece || len != want)
        {
            ++m_malformed;
            return false;
        }
        m_snap_bytes.insert(m_snap_bytes.end(), data, data + len);
        ++m_next_piece;
        if (m_next_piece == m_snap.piece_count)
        {
            m_receiving  = false;
            m_snap_ready = true;
        }
        return true;
    }
    if (type_is(p, n, msg_type::tick_set))
    {
        // No set before the snapshot it follows has fully arrived.
        tick_set s;
        if (m_receiving || (m_phase == phase::awaiting_snapshot && !m_snap_ready)
            || !decode_tick_set(p, n, s) || s.step != m_next_set)
        {
            ++m_malformed;
            return false;
        }
        const std::uint32_t step = s.step;
        m_sets.emplace(step, std::move(s));
        ++m_next_set;
        return true;
    }
    if (type_is(p, n, msg_type::bye) && n == 1)
        return true;
    ++m_malformed;
    return false;
}

bool client_session::take_snapshot(snapshot_header& h, bytes& snapshot)
{
    if (!m_snap_ready)
        return false;
    h          = m_snap;
    snapshot   = std::move(m_snap_bytes);
    m_snap_bytes.clear();
    m_snap_ready = false;
    m_phase    = phase::playing;
    return true;
}

bool client_session::take_set(std::uint32_t step, tick_set& out)
{
    const auto it = m_sets.find(step);
    if (it == m_sets.end())
        return false;
    out = std::move(it->second);
    m_sets.erase(it);
    return true;
}

// --- the step boundary ------------------------------------------------------------------

std::size_t count_entries(const tick_set& s, set_entry::kind k)
{
    std::size_t n = 0;
    for (const set_entry& e : s.entries)
        n += e.what == k ? 1u : 0u;
    return n;
}

bool apply_net_press(world& w, const recipe_registry& reg, entity_id nation, const net_press& p)
{
    if (w.nations.find(nation) == w.nations.end())
        return false;
    const auto owns = [&](entity_id building) {
        const auto& a = w.nations.at(nation).state_assets;
        return w.buildings.count(building) != 0 && std::find(a.begin(), a.end(), building) != a.end();
    };
    switch (p.what)
    {
        case net_press::op::build:
        case net_press::op::reduce:
        {
            const auto type   = static_cast<building_type>(p.type);
            const auto target = static_cast<resource_type>(p.target);
            if (w.tiles.find(p.tile) == w.tiles.end())
                return false;
            // As the build verb: a stated recipe names a processor the registry holds.
            if (p.recipe != no_recipe
                && (type != building_type::processing_facility || reg.get_recipe(p.recipe) == nullptr))
                return false;
            if (p.what == net_press::op::reduce)
                return reduce_on_tile(w, reg, nation, p.tile, type, target, p.recipe) != tile_reduce_result::none;
            entity_id built = null_entity;
            const construction_result r = construct_or_queue_nation(w, reg, nation, p.tile, type, target, p.recipe, built);
            return r == construction_result::placed || r == construction_result::queued;
        }
        case net_press::op::demolish:
            return owns(p.subject) && demolish_building(w, nation, p.subject);
        case net_press::op::mothball:
            if (!owns(p.subject))
                return false;
            w.buildings.at(p.subject).decommissioned = !w.buildings.at(p.subject).decommissioned;
            invalidate_logistics_caches(w);
            return true;
        case net_press::op::cancel_queued:
        {
            // The order the presser saw: at its index if it is still there, else the
            // first of the sender's own orders of that kind on that tile (the queue
            // may have moved between the press and its step).
            const auto is_it = [&](std::size_t i) {
                const world::queued_build& q = w.build_queue[i];
                return q.nation == nation && q.tile == p.tile && static_cast<std::uint8_t>(q.type) == p.type
                    && static_cast<std::uint8_t>(q.target) == p.target && q.recipe == p.recipe;
            };
            if (p.index < w.build_queue.size() && is_it(p.index))
                return cancel_queued_build(w, p.index);
            for (std::size_t i = 0; i < w.build_queue.size(); ++i)
                if (is_it(i))
                    return cancel_queued_build(w, i);
            return false;
        }
        case net_press::op::space:
        {
            space_command c = p.space;
            c.nation = nation;
            return apply_space_command(w, reg, c).result == space_command_result::applied;
        }
        case net_press::op::army_group:
        {
            // The app's Form group / Merge / Split off loop: the first unit into a new
            // group (or the merge target), the rest into the group it made.
            entity_id into = p.group_kind == 2 ? p.subject : null_entity;
            bool any = false;
            for (const entity_id unit : p.units)
            {
                corp_command cmd;
                cmd.corp         = nation;
                cmd.as_nation    = nation;
                cmd.verb         = corp_verb::set_army_group;
                cmd.subject      = unit;
                cmd.counterparty = into;
                cmd.order        = into == null_entity ? 1u : 0u;
                entity_id made = null_entity;
                if (apply_corp_command(w, reg, cmd, &made) == corp_command_result::applied)
                {
                    any = true;
                    if (into == null_entity)
                        into = made;
                }
            }
            return any;
        }
    }
    return false;
}

int apply_tick_set(world& w, const recipe_registry& reg, const tick_set& set, session_time& clock,
                   std::vector<corp_command_result>* results)
{
    int applied = 0;
    for (const set_entry& e : set.entries)
    {
        if (e.what == set_entry::kind::command)
        {
            corp_command c = e.cmd;
            c.tick = static_cast<int>(set.step); // decode refused any step past INT_MAX
            const corp_command_result r = apply_corp_command(w, reg, c);
            if (r == corp_command_result::applied)
                ++applied;
            if (results)
                results->push_back(r);
        }
        else if (e.what == set_entry::kind::seat)
        {
            // add_seat refuses (and mutates nothing) on a non-major, an already
            // seated nation or a full set - identically on every instance.
            (void)add_seat(w, e.from);
        }
        else if (e.what == set_entry::kind::press)
            (void)apply_net_press(w, reg, e.from, e.press);
        else if (e.what == set_entry::kind::clock)
        {
            clock.clock_until   = e.until;
            clock.clock_stamped = true;
        }
        else if (e.what == set_entry::kind::unseat)
        {
            // BL-1880: refuses (and mutates nothing) on a nation that is not an
            // extra seat or is already held - identically on every instance.
            (void)hand_seat_to_rival(w, e.from);
        }
        else if (e.what == set_entry::kind::reseat)
        {
            (void)return_seat_to_human(w, e.from); // BL-1880: refuses on a nation not held
        }
        else
        {
            switch (e.tc.kind)
            {
                case time_kind::set_speed: clock.speed  = e.tc.speed; break;
                case time_kind::pause:     clock.paused = true;       break;
                case time_kind::resume:    clock.paused = false;      break;
            }
        }
    }
    return applied;
}

} // namespace net
