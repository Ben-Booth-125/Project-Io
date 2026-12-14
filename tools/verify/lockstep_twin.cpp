// ---------------------------------------------------------------------------
// lockstep_twin — do two worlds fed ONE command stream stay identical?
// (BL-1875, MP_TWIN_SIM_HARNESS; needs Lua: build with
//  tools/verify/build_lua_harness.{sh,bat})
// ---------------------------------------------------------------------------
// MULTIPLAYER_PRINCIPLES.md § Host-ordered lockstep: every instance runs the
// identical simulation and exchanges only player commands stamped with the
// tick they apply on. A joining client is handed the host's tick-boundary
// SNAPSHOT (write_world_snapshot / read_world_snapshot) and replays the stamped
// commands after it. This harness is that model with the wire taken out: one
// process, the host's world A and its clients B, the same records applied to
// each at the same boundary, a digest compared after every tick.
//
// WHAT THIS DOES, per seed:
//   1. builds the seed in app order through harness_params.hpp
//      (`build_app_start_world`), runs the app's validation settle
//      (`run_app_validation_settle`) and seats the player
//      (`seat_player_corporation`) — the world a campaign opens on;
//   2. world A, the HOST, at thread cap 1 (world_threads.hpp: every threaded
//      world/* pass serial);
//   3. three clients, each at the machine's thread count, each made from A's
//      tick-boundary SNAPSHOT, never from a copy:
//        B  "join@0"     joins at boundary 0 and takes every command   (R1, R2)
//        L  "join@k"     joins at boundary k (--join-at, default ticks/2) and
//                        takes only the commands stamped k or later     (R3)
//        P  "perturbed"  joins at boundary 0; at boundary --perturb-at
//                        (default 4) it DROPS the first command A applied
//                        there. It MUST diverge, and at exactly that tick (R4);
//   4. per tick t (>= 24, --ticks), the app's played tick state: commands for
//      boundary t are generated READ-ONLY off A (a seeded generator, below),
//      stamped t, applied to A through `apply_corp_command`, recorded, and the
//      SAME records applied to every joined client in the same order; then each
//      world steps `run_settle_tick` as `run_app_live_window` does (advance_orbits
//      over the month, the day tick mirrored, spectating = false so the seat is
//      off the scorer and acts only through the stream); then every world is
//      digested with the BL-1031 D_settle recipe (world_digest.hpp: snapshot
//      bytes + state_hash) and compared with A's.
//
// A seed PASSES when: B and L agree with A at the join and after every tick,
// and every command returned the same result on them as on A; the stream
// APPLIED at least one command (R4: a stream that applies nothing proves
// nothing, so zero applied is a FAIL); and P first diverged at exactly the
// perturbed tick (a perturbation nobody detects, or one detected late, FAILS);
// and R2 was EXERCISED — world_threads.hpp's tallies show every threaded pass
// the host entered ran serial and at least one the clients entered ran
// threaded (seed 28, 2026-12-11: host 87 entries, 0 threaded; clients 186, 186
// threaded — the flood-field and attraction-field builds fire in played ticks).
// A divergence names its first tick.
//
// THE COMMAND STREAM. No scorer proposes without applying, and the seat is off
// the scorer in play, so the stream is a small SEEDED generator: per boundary,
// --cmds (default 6) draws from a splitmix64 keyed (seed, tick, i) — never a
// sequence carried across ticks — over verbs the player's nation may send as
// itself: set_tax_tier, set_trade_reserve, idle/resume of one of its own state
// buildings, queue_research / unqueue_research, set_embargo toward another
// nation, march_unit of one of its units onto another's tile, halt_unit. Every
// pick walks ascending ids off A, so the stream is a pure function of A's state
// and the seed. Rejected commands are recorded and replayed too (a refusal
// mutates nothing, and every client must refuse it alike); only APPLIED ones
// count toward the vacuity floor.
//
// WHAT A JOINING CLIENT GETS, and what it does not. `read_world_snapshot`
// zeroes the two tick counters ("the envelope carries the authoritative tick",
// world_save.cpp); the client takes them from A here, as src/core/save_game's
// envelope would carry them. NOTHING ELSE is restored: not the generation-time
// settlement record or carve index (landscape-search inputs, not tick inputs),
// not the decision ring (observability, cleared on load). If a live tick read
// any of those, a client would diverge and this harness would say so. The
// recipe registry is A's (a client builds the same one from the same Lua).
//
// ---------------------------------------------------------------------------
// THE THREADED-PASS AUDIT (R2) — every threaded pass in src/world, and why its
// RESULT cannot depend on the thread count (grep: std::thread / std::async /
// hardware_concurrency / execution policies; std::async appears in world/* only
// in comments about the app-side generation worker):
//
//   1. logistics.cpp, the batched flood-field build (rewarm_flood_fields' job
//      list). Jobs are listed in a fixed order (sorted want sets); worker t runs
//      jobs t, t+T, t+2T... and each writes ONLY its own job's `out` slot; the
//      fields are inserted into the world's maps afterwards on the calling
//      thread, in job order. A job a thread could not run is run serially after
//      the join. Each flood is a pure function of (world, body, anchor, domain).
//      So which thread ran which job, and in what order they finished, is
//      unobservable. Cap: world_thread_budget(min(hw, 8, jobs)).
//
//   2. market_clearing.cpp, the attraction field. Centres are dealt to T
//      per-thread PARTIAL fields by index; each partial is a per-cell minimum of
//      (attraction, owner id) over its own centres; the merge takes, cell by
//      cell, the LEXICOGRAPHIC minimum (attraction, then the lower id) over
//      partials. That minimum is associative and commutative, so the field is
//      the same for any partition of the centres — any T. Each centre's Dijkstra
//      is a pure function of the grid, keyed on (cost, tile id) for ties. The
//      kept per-centre costs (`keep`, the repair path) are stored by job index,
//      not by thread. The first exception rethrown is the first in part order.
//      Cap: world_thread_budget(max(1, min(room, jobs))).
//
//   3. landscape_search.cpp, the scored-ahead walk (generation only, before
//      play). Each candidate is scored into its own slot on its own world copy;
//      the serial walk is then REPLAYED over the stored scores in round order,
//      so the winner and path equal the serial walk's at any depth. T moves the
//      wave depth (how many proposals are scored ahead), never which are kept.
//      Cap: world_thread_budget(max(1, p.thread_count)). This pass runs while
//      the world is BUILT, before the twin forks, so this harness does not
//      exercise it under two caps (the copy/sweep harnesses cover its result).
//
// The cap is PROCESS state (world_threads.hpp): never on `world`, never saved,
// never hashed. That is the whole claim — two instances at different caps hold
// byte-identical worlds.
// ---------------------------------------------------------------------------
//
// ---------------------------------------------------------------------------
// THE SEAT SET (BL-1874, MP_N_SEATS; MULTIPLAYER_PRINCIPLES.md § Seats). By
// default the host world holds TWO seats (--seats, 1..6): after the draw seats
// the first, `add_seat` seats the lowest-id live major not yet seated, BEFORE
// the fork, so every client takes the set from the host's snapshot (the v113
// section) - and each seat sends its own command stream (the first seat's keys
// are exactly the one-seat run's; a later seat's are offset). Three more rows:
//   S1  no seated nation is ever auto-acted: every command the SCORER put
//       through `apply_corp_command` (`corp_command_watch_sink`, the harness's
//       own applications excluded) names a non-seated actor, and across every
//       `run_settle_tick` no seat's tax tier moved and no seat's research queue
//       grew (nation_ai writes those directly, not through the seam);
//   S2  rivals act as before: the scorer applied at least one command for a
//       non-seated nation;
//   S3  a smoke row: the host steps viewing the first seat and every client the
//       last. It cannot fail (no world code reads the viewer); R3 rests on
//       src/world never including core/viewer.hpp.
//   S1's control (cold review, sprint 79): on a copy with the last seat
//       UNSEATED the scorer must try to act for it within k_control_ticks, so
//       S1's zero is shown to be able to see a leak. S1 also counts a seat's
//       buildings' recipes (the reflexes write them outside the seam) and every
//       scorer ATTEMPT for a seat, refused or not.
// --seats 1 is the one-seat run, S1..S3 still checked.
//
// THE DROPPED SEAT (BL-1880, MP_DROPPED_SEAT_AI; § A dropped seat). With two or
// more seats, after the main run two more instances D1 (cap 1) and D2 (the
// clients' cap) are made from the host's final boundary snapshot and play
// k_drop_steps more steps of ONE session stream through the netcode's own codec
// and step boundary (encode_tick_set -> decode_tick_set -> apply_tick_set): an
// UNSEAT of the last seat at step k_drop_at and a RESEAT at step k_rejoin_at.
//   D1  the two hash alike after every step, and the last seat is held by the
//       rival layer exactly on steps [k_drop_at, k_rejoin_at);
//   D2  while held, the scorer tries to act for that nation (> 0 tries);
//   D3  before the drop and from the rejoin on, it tries nothing for it, and
//       nation_ai moves neither its tax tier nor its research queue after the
//       rejoin (the S1 audit, scoped to the rejoined seat).
// --seats 1 runs no drop row (the first seat never drops).
// ---------------------------------------------------------------------------
//
// USAGE (repo root):
//   ./build_gen/verify/lockstep_twin.exe --seeds 0,28,46,12
//   ... [--ticks N (>= 24)] [--join-at K] [--perturb-at P] [--cmds C]
//       [--threads-b N (default: the machine's count)] [--seats S (1..6, default 2)]
// Exit 0 when every seed passes, 1 when any fails, 2 on a usage error.

#include "scripting/lua_state.hpp"
#include "core/net_session.hpp" // BL-1880: the stream's codec and step boundary
#include "core/viewer.hpp" // BL-1874: the app-side viewing nation (S3)
#include "harness_params.hpp"
#include "world_digest.hpp"
#include "world/corp_command.hpp"
#include "world/digitisation_tree_data.hpp"
#include "world/orbital_system.hpp"
#include "world/sea_combat.hpp" // BL-1882: V3s runs staged sea days
#include "world/spawn_seat.hpp"
#include "world/survey_system.hpp" // BL-1882: the V rows map for one seat and read the other's
#include "world/world.hpp"
#include "world/world_save.hpp"
#include "world/world_threads.hpp"

#include <tuple>
#include <algorithm>
#include <chrono>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

using clk = std::chrono::steady_clock;
double secs(clk::time_point a, clk::time_point b)
{
    return std::chrono::duration<double>(b - a).count();
}

// --- the seeded command generator -------------------------------------------

std::uint64_t splitmix64(std::uint64_t x)
{
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

/// One draw keyed (seed, tick, i, salt) — keyed, never sequenced.
std::uint64_t draw(std::uint32_t seed, int tick, int i, std::uint32_t salt)
{
    std::uint64_t k = splitmix64(0x1875u ^ (static_cast<std::uint64_t>(seed) << 32));
    k = splitmix64(k ^ static_cast<std::uint64_t>(static_cast<std::uint32_t>(tick)));
    k = splitmix64(k ^ (static_cast<std::uint64_t>(static_cast<std::uint32_t>(i)) << 20));
    return splitmix64(k ^ salt);
}

template <class M>
std::vector<entity_id> sorted_keys(const M& m)
{
    std::vector<entity_id> v;
    v.reserve(m.size());
    for (const auto& kv : m)
        v.push_back(kv.first);
    std::sort(v.begin(), v.end());
    return v;
}

struct command_record
{
    corp_command        cmd;
    corp_command_result on_host = corp_command_result::applied;
};

/// Propose @p count commands for boundary @p tick, READ-ONLY off @p w. Every
/// pick walks ascending ids, so the result is a function of the world and the
/// keys alone.
std::vector<corp_command> propose_commands(const world& w, std::uint32_t seed, int tick, int count,
                                          entity_id me, int key_offset)
{
    std::vector<corp_command> out;
    if (me == null_entity)
        return out;
    const auto nit = w.nations.find(me);
    if (nit == w.nations.end())
        return out;

    std::vector<entity_id> assets = nit->second.state_assets;
    std::sort(assets.begin(), assets.end());
    std::vector<entity_id> others;
    for (const entity_id n : sorted_keys(w.nations))
        if (n != me && !w.nations.at(n).ended)
            others.push_back(n);
    std::vector<entity_id> my_units;
    for (const entity_id u : sorted_keys(w.units))
        if (w.units.at(u).owner == me)
            my_units.push_back(u);

    for (int i = 0; i < count; ++i)
    {
        corp_command c;
        c.tick      = tick;
        c.corp      = me;
        c.as_nation = me;
        const std::uint64_t r = draw(seed, tick, i + key_offset, 0xA1u);
        const std::uint64_t a = draw(seed, tick, i + key_offset, 0xB2u);
        switch (r % 8)
        {
        case 0:
            c.verb  = corp_verb::set_tax_tier;
            c.order = 1u + static_cast<std::uint32_t>(a % 5u);
            break;
        case 1:
            c.verb     = corp_verb::set_trade_reserve;
            c.quantity = static_cast<float>(a % 9u);
            break;
        case 2:
        case 3:
        {
            if (assets.empty())
                continue;
            const entity_id b = assets[a % assets.size()];
            const auto bit = w.buildings.find(b);
            if (bit == w.buildings.end())
                continue;
            c.verb    = bit->second.decommissioned ? corp_verb::resume : corp_verb::idle;
            c.subject = b;
            break;
        }
        case 4:
            if (a % 4u == 0u)
            {
                c.verb  = corp_verb::unqueue_research;
                c.order = unqueue_last;
            }
            else
            {
                c.verb  = corp_verb::queue_research;
                c.order = static_cast<std::uint32_t>(a % static_cast<std::uint64_t>(io::dg::node_count));
            }
            break;
        case 5:
            if (others.empty())
                continue;
            c.verb         = corp_verb::set_embargo;
            c.counterparty = others[a % others.size()];
            c.order        = static_cast<std::uint32_t>((a >> 17) & 1u);
            break;
        case 6:
        {
            if (my_units.size() < 2)
                continue;
            const entity_id u  = my_units[a % my_units.size()];
            const entity_id to = my_units[(a >> 21) % my_units.size()];
            c.verb    = corp_verb::march_unit;
            c.subject = u;
            c.tile    = w.units.at(to).position;
            break;
        }
        default:
            if (my_units.empty())
                continue;
            c.verb    = corp_verb::halt_unit;
            c.subject = my_units[a % my_units.size()];
            break;
        }
        out.push_back(c);
    }
    return out;
}

// --- the seat audit (BL-1874) ------------------------------------------------------

/// Counts what the SCORER put through `apply_corp_command` on the host, split by
/// whether its actor holds a seat. The harness's own applications are excluded
/// (`harness_applying`). Only the host's world is watched (`watching`).
struct seat_watch
{
    const world* host = nullptr;
    bool         watching = false;
    bool         harness_applying = false;
    long long    seat_applied = 0;   ///< scorer commands TRIED for a seated actor, any result: must stay 0
    entity_id    control_target = null_entity; ///< control run: the unseated nation watched
    long long    control_hits = 0;   ///< control run: scorer commands tried for it
    long long    rival_applied = 0;  ///< scorer commands applied for anybody else
    std::string  first_seat_cmd;     ///< the first seat command seen, for the log
};

void on_command(void* ctx, const corp_command& cmd, corp_command_result r)
{
    seat_watch& sw = *static_cast<seat_watch*>(ctx);
    if (!sw.watching || sw.harness_applying || sw.host == nullptr)
        return;
    if (sw.control_target != null_entity)
    {
        if (cmd.corp == sw.control_target || cmd.as_nation == sw.control_target)
            ++sw.control_hits;
        return;
    }
    // Cold review (sprint 79): the scorer TRYING to act for a seat is the bug,
    // refused or not - so a seat attempt counts whatever its result.
    const bool seat = is_seated(*sw.host, cmd.corp) || is_seated(*sw.host, cmd.as_nation);
    if (!seat && r != corp_command_result::applied)
        return;
    if (seat)
    {
        if (sw.seat_applied++ == 0)
        {
            char buf[96];
            std::snprintf(buf, sizeof buf, "verb %u actor %u tick %d", static_cast<unsigned>(cmd.verb),
                          static_cast<unsigned>(cmd.corp), cmd.tick);
            sw.first_seat_cmd = buf;
        }
    }
    else
        ++sw.rival_applied;
}

/// BL-1880: the drop row's watch - every scorer try for the dropped nation, by
/// phase (0 before the drop, 1 held, 2 after the rejoin), any result.
struct drop_watch
{
    entity_id target = null_entity;
    int       phase  = 0;
    bool      watching = false;
    long long hits[3] = {};
};

void on_drop_command(void* ctx, const corp_command& cmd, corp_command_result)
{
    drop_watch& dw = *static_cast<drop_watch*>(ctx);
    if (dw.watching && (cmd.corp == dw.target || cmd.as_nation == dw.target))
        ++dw.hits[dw.phase];
}

constexpr int k_drop_steps = 16; ///< BL-1880: the drop row's steps after the main run
constexpr int k_drop_at    = 2;  ///< the unseat's step (of the drop row)
constexpr int k_rejoin_at  = 10; ///< the reseat's step: eight steps held

/// What nation_ai writes directly for a nation: its tax tier and its queues.
struct seat_books
{
    entity_id                  nation = null_entity;
    int                        tax_tier = 0;
    std::vector<std::uint16_t> queue, es_queue;
    /// Cold review (sprint 79): the economy reflexes re-recipe a nation's plants
    /// directly, outside the command seam. A seat's building's recipe moves only
    /// on a command, never inside a tick. (building id, recipe, active index)
    std::vector<std::tuple<entity_id, std::uint32_t, int>> recipes;
};

std::vector<seat_books> read_seat_books(const world& w)
{
    std::vector<seat_books> out;
    for (const entity_id s : seated_nations(w))
    {
        seat_books b;
        b.nation = s;
        if (const auto nit = w.nations.find(s); nit != w.nations.end())
            b.tax_tier = static_cast<int>(nit->second.tax_tier);
        if (const auto tit = w.nation_tech.find(s); tit != w.nation_tech.end())
        {
            b.queue    = tit->second.queue;
            b.es_queue = tit->second.es_queue;
        }
        for (const entity_id bid : sorted_keys(w.buildings))
            if (owner_nation_of(w, bid) == s)
            {
                const building_component& bc = w.buildings.at(bid);
                b.recipes.emplace_back(bid, static_cast<std::uint32_t>(bc.recipe), bc.active_recipe_index);
            }
        out.push_back(std::move(b));
    }
    return out;
}

bool is_suffix(const std::vector<std::uint16_t>& after, const std::vector<std::uint16_t>& before)
{
    return after.size() <= before.size()
        && std::equal(after.begin(), after.end(), before.end() - static_cast<std::ptrdiff_t>(after.size()));
}

// --- the worlds ----------------------------------------------------------------

/// A client's world from the host's tick-boundary snapshot — what a joining
/// client is sent — with the two tick counters the app envelope carries.
std::unique_ptr<world> join_from_snapshot(const world& host)
{
    auto w = std::make_unique<world>();
    std::stringstream ss(std::ios::in | std::ios::out | std::ios::binary);
    write_world_snapshot(host, ss);
    ss.seekg(0);
    if (!read_world_snapshot(*w, ss))
    {
        std::printf("FATAL: read_world_snapshot refused a snapshot it had just written\n");
        std::exit(1);
    }
    w->current_econ_tick = host.current_econ_tick;
    w->current_day_tick  = host.current_day_tick;
    return w;
}

/// One played economy tick, as `run_app_live_window` steps it.
constexpr int k_control_ticks = 6; ///< S1 control's ticks on the unseated copy

void step_world(world& w, const recipe_registry& reg, int t)
{
    const int day = (t + 1) * k_econ_tick_days;
    advance_orbits(w, static_cast<double>(k_econ_tick_days));
    w.current_day_tick = day;
    (void)run_settle_tick(w, reg, k_app_validation_ticks + t, day, /*spectating=*/false, nullptr);
}

// ---------------------------------------------------------------------------
// THE V ROWS (BL-1882, MP_PER_SEAT_VIEWS; MULTIPLAYER_PRINCIPLES.md § Preserve now 5
// and 6): after the twin run, on the host's own world (which played every tick with
// two seats), each seat's views must be its own.
//   V1  seat B maps a body: seat A's fog mirror (every body's) does not move, B's does;
//       then A maps one: B's mirror (every body's) does not move.
//   V2  a glimpse stamped for B lands in B's store only.
//   V3  every sea-map sighting is of another nation's ship, in each seat's own set.
//   V3s STAGED, on a snapshot copy: one ship each of A, B and a third major on one sea
//       tile, sea days run: A's map finds B's ship, B's finds A's, neither its own, and
//       the two sets differ (so neither is the other's store read twice).
//   V4  every exchange row naming a seat is that seat's alone (parties 1), and B's
//       nation has rows of its own.
//   V5  each seat's trade-flow window holds only its own passes, and B's is not empty.
//   V6  a save round trip keeps B's views and the hash; a v113 stream reads with none.
// V1, V2 and V6 run on a snapshot copy; V3-V5 read the host as the twin left it.
// ---------------------------------------------------------------------------
int check_seat_views(const world& host, const recipe_registry& reg, const std::vector<entity_id>& seats)
{
    int failed = 0;
    const auto row = [&](bool ok, const char* name, const std::string& what) {
        std::printf("  %-3s %s  %s\n", name, ok ? "PASS" : "FAIL", what.c_str());
        if (!ok)
            ++failed;
    };
    const entity_id A = seats.front();
    const entity_id B = seats.back();
    std::unique_ptr<world> cw = join_from_snapshot(host);
    world& c = *cw;
    const auto mirrors_of = [&](entity_id seat) {
        std::vector<std::tuple<entity_id, int, int, int, int>> out;
        for (const entity_id b : sorted_keys(c.bodies))
        {
            const survey_state s = seat_survey_of(c, seat, b);
            out.emplace_back(b, static_cast<int>(s.phase), s.regions_total, s.regions_done, s.ticks_remaining);
        }
        return out;
    };
    // A body the seat can map one more region of.
    const auto mappable = [&](entity_id seat, entity_id skip) {
        for (const entity_id b : sorted_keys(c.bodies))
        {
            if (b == skip || !survey_knowledge_applies(c, b))
                continue;
            const body_survey_knowledge* k = survey_knowledge_of(c, seat, b);
            const auto& bc = c.bodies.at(b);
            if (k == nullptr || k->regions_mapped < survey_region_count(bc.grid_width, bc.grid_height))
                return b;
        }
        return null_entity;
    };
    {
        const entity_id body = mappable(B, null_entity);
        const auto a0 = mirrors_of(A);
        const survey_state b0 = seat_survey_of(c, B, body);
        const int mapped = body == null_entity ? 0 : survey_map_regions(c, B, body, 1);
        const survey_state b1 = seat_survey_of(c, B, body);
        const bool a_still = mirrors_of(A) == a0;
        const bool b_moved = mapped == 1 && (b1.regions_done != b0.regions_done || b1.phase != b0.phase);
        row(body != null_entity && a_still && b_moved, "V1a",
            "seat " + std::to_string(B) + " maps body " + std::to_string(body) + ": its mirror "
                + std::to_string(b0.regions_done) + "->" + std::to_string(b1.regions_done) + "/"
                + std::to_string(b1.regions_total) + ", seat " + std::to_string(A) + "'s mirrors "
                + (a_still ? "unchanged" : "MOVED"));
        const entity_id body2 = mappable(A, null_entity);
        const auto bb0 = mirrors_of(B);
        const auto aa0 = mirrors_of(A);
        const int mapped2 = body2 == null_entity ? 0 : survey_map_regions(c, A, body2, 1);
        const bool b_still = mirrors_of(B) == bb0;
        const bool a_moved = mapped2 == 1 && mirrors_of(A) != aa0;
        row(body2 != null_entity && b_still && a_moved, "V1b",
            "seat " + std::to_string(A) + " maps body " + std::to_string(body2) + ": its mirror "
                + (a_moved ? "moved" : "DID NOT MOVE") + ", seat " + std::to_string(B) + "'s mirrors "
                + (b_still ? "unchanged" : "MOVED"));
    }
    {
        const std::map<entity_id, int> a0 = seat_glimpse_ticks(c, A);
        const std::size_t b0 = seat_glimpse_ticks(c, B).size();
        entity_id other = null_entity;
        for (const entity_id b : sorted_keys(c.bodies))
            if (b != c.home_body && b != c.star_body)
            {
                other = b;
                break;
            }
        // A corridor wide enough to take every body: the store, not the geometry, is under test.
        record_proximity_glimpses_for(c, B, c.home_body, other, c.current_day_tick + 1, 1.0e6f);
        const std::size_t b1 = seat_glimpse_ticks(c, B).size();
        const bool a_still = seat_glimpse_ticks(c, A) == a0;
        row(b1 > b0 && a_still, "V2",
            "a glimpse for seat " + std::to_string(B) + ": its stamps " + std::to_string(b0) + "->"
                + std::to_string(b1) + ", seat " + std::to_string(A) + "'s " + (a_still ? "unchanged" : "MOVED"));
    }
    {
        bool ok = true;
        std::size_t na = 0, nb = 0;
        for (const entity_id s : {A, B})
            for (const entity_id ship : seat_ships_found(host, s))
            {
                const auto it = host.ships.find(ship);
                if (it == host.ships.end() || it->second.owner == s)
                    ok = false;
                (s == A ? na : nb) += 1;
            }
        row(ok, "V3",
            "sea-map sightings: seat " + std::to_string(A) + " " + std::to_string(na) + ", seat "
                + std::to_string(B) + " " + std::to_string(nb) + " (each of another nation's ship)"
                + (na + nb == 0 ? " [no ship found on the last sea day: unexercised]" : ""));
    }
    {
        // V3s: the sea map exercised, not hoped for.
        std::unique_ptr<world> sw = join_from_snapshot(host);
        world& s = *sw;
        entity_id third = null_entity;
        for (const entity_id n : sorted_keys(s.nations))
            if (n != A && n != B && !s.nations.at(n).ended)
            {
                third = n;
                break;
            }
        entity_id water = null_entity;
        for (const entity_id t : sorted_keys(s.tiles))
        {
            const tile_component& tc = s.tiles.at(t);
            if (tc.body == s.home_body && is_water(tc.substrate) && s.provinces.province_of(t) != 0)
            {
                water = t;
                break;
            }
        }
        std::map<entity_id, entity_id> ship_of; // owner -> ship
        if (water != null_entity && third != null_entity)
            for (const entity_id owner : {A, B, third})
            {
                const entity_id id = s.create_entity();
                sea_ship sh;
                sh.owner = owner;
                sh.tile = water;
                s.ships.emplace(id, std::move(sh));
                ship_of[owner] = id;
            }
        bool a_finds_b = false, b_finds_a = false, own = false, differ = false;
        int days_run = 0;
        int a_days = 0, b_days = 0;
        for (int d = 0; d < 365 && !ship_of.empty() && !(a_finds_b && b_finds_a && differ); ++d)
        {
            (void)run_sea_day(s, reg, s.current_day_tick + d);
            ++days_run;
            const std::set<entity_id>& fa = seat_ships_found(s, A);
            const std::set<entity_id>& fb = seat_ships_found(s, B);
            a_days += fa.empty() ? 0 : 1;
            b_days += fb.empty() ? 0 : 1;
            a_finds_b = a_finds_b || fa.count(ship_of[B]) != 0;
            b_finds_a = b_finds_a || fb.count(ship_of[A]) != 0;
            own = own || fa.count(ship_of[A]) != 0 || fb.count(ship_of[B]) != 0;
            differ = differ || fa != fb;
        }
        row(!ship_of.empty() && a_finds_b && b_finds_a && !own && differ, "V3s",
            "staged sea tile " + std::to_string(water) + " (third nation " + std::to_string(third) + "), "
                + std::to_string(days_run) + " sea days: A finds B's ship " + (a_finds_b ? "yes" : "NO")
                + ", B finds A's " + (b_finds_a ? "yes" : "NO") + ", own ship on own map "
                + (own ? "YES" : "never") + ", the two sets " + (differ ? "differ" : "NEVER DIFFER")
                + " [days with sightings A " + std::to_string(a_days) + ", B " + std::to_string(b_days)
                + "; B an extra seat " + (is_extra_seat(s, B) ? "yes" : "NO") + "; ships left "
                + std::to_string(s.ships.size()) + "]");
    }
    {
        bool ok = true;
        std::size_t named_a = 0, named_b = 0, co_market = 0;
        std::map<std::tuple<int, entity_id, int, int>, int> seen; // (tick, market, good, side) -> seat bits
        for (const exchange_record& e : host.exchanges.entries)
        {
            const entity_id party = e.side == 0 ? e.seller : e.buyer;
            if (party == A || party == B)
            {
                if (e.parties != 1)
                    ok = false;
                (party == A ? named_a : named_b) += 1;
                int& bits = seen[{e.tick, e.market, static_cast<int>(e.resource), static_cast<int>(e.side)}];
                bits |= party == A ? 1 : 2;
                if (bits == 3)
                    ++co_market;
            }
        }
        row(ok && named_b > 0, "V4",
            "exchange rows named seat " + std::to_string(A) + " " + std::to_string(named_a) + ", seat "
                + std::to_string(B) + " " + std::to_string(named_b) + ", each a seat's own (parties 1); "
                + std::to_string(co_market) + " (tick, market, good, side) keys carry both seats' rows apart");
    }
    {
        bool ok = true;
        std::size_t pa = 0, pb = 0;
        for (const trade_flow_pass& p : seat_trade_flow(host, A))
        {
            ok = ok && p.corp == A;
            ++pa;
        }
        for (const trade_flow_pass& p : seat_trade_flow(host, B))
        {
            ok = ok && p.corp == B;
            ++pb;
        }
        row(ok && pb > 0, "V5",
            "trade-flow windows: seat " + std::to_string(A) + " " + std::to_string(pa) + " passes, seat "
                + std::to_string(B) + " " + std::to_string(pb) + ", each its own");
    }
    {
        std::stringstream ss(std::ios::in | std::ios::out | std::ios::binary);
        write_world_snapshot(c, ss);
        ss.seekg(0);
        world back;
        const bool ok = read_world_snapshot(back, ss);
        const auto bit = back.seat_views.find(B);
        const auto cit = c.seat_views.find(B);
        const bool kept = ok && bit != back.seat_views.end() && cit != c.seat_views.end()
                       && bit->second.survey.size() == cit->second.survey.size()
                       && bit->second.glimpse_tick == cit->second.glimpse_tick;
        bool same_survey = kept;
        if (kept)
            for (const auto& [b, s] : cit->second.survey)
            {
                const auto o = bit->second.survey.find(b);
                same_survey = same_survey && o != bit->second.survey.end() && o->second.phase == s.phase
                           && o->second.regions_done == s.regions_done && o->second.regions_total == s.regions_total
                           && o->second.ticks_remaining == s.ticks_remaining;
            }
        const bool hash_eq = ok && back.state_hash(7) == c.state_hash(7);
        std::stringstream s113(std::ios::in | std::ios::out | std::ios::binary);
        write_world_snapshot_pre_seat_views(c, s113);
        s113.seekg(0);
        world old;
        const bool ok113 = read_world_snapshot(old, s113);
        const bool none113 = ok113 && old.seat_views.empty() && old.extra_seats == c.extra_seats;
        row(same_survey && hash_eq && none113, "V6",
            std::string("save round trip keeps seat ") + std::to_string(B) + "'s views "
                + (same_survey ? "whole" : "NOT WHOLE") + ", hash " + (hash_eq ? "equal" : "DIFFERS")
                + "; a v113 stream reads " + (none113 ? "with no seat's own views" : "WRONGLY"));
    }
    return failed;
}

struct client
{
    const char*            name = "";
    int                    join_at = 0;      ///< boundary it joins at
    int                    perturb_at = -1;  ///< boundary it drops one command at, -1 none
    bool                   expect_divergence = false;
    std::unique_ptr<world> w;
    std::uint64_t          join_digest = 0;
    bool                   join_match = true;
    int                    ticks_compared = 0;
    int                    first_tick = -1;  ///< first divergent tick, -1 = none
    int                    result_mismatches = 0;
    int                    first_result_tick = -1;
    int                    commands_applied_here = 0; ///< records it received
    bool                   dropped = false;
    std::string            dropped_what;

    bool pass() const
    {
        if (expect_divergence)
            return join_match && dropped && first_tick == perturb_at;
        return join_match && first_tick < 0 && result_mismatches == 0;
    }
};

/// Attributes the world_threads tallies to whichever side holds the cap: 0 the
/// host (cap 1), 1 the clients (the machine's count), 2 outside the twin run.
/// R2 is only meaningful if the CLIENTS' threaded passes actually ran threaded.
struct thread_meter
{
    int                side = 2;
    unsigned long long w0 = 0, r0 = 0;
    unsigned long long wanted[3] = {}, ran[3] = {};
    void to(int next, unsigned cap)
    {
        const unsigned long long w = world_threaded_passes_wanted();
        const unsigned long long r = world_threaded_passes_ran();
        wanted[side] += w - w0;
        ran[side]    += r - r0;
        w0 = w;
        r0 = r;
        side = next;
        set_world_thread_cap(cap);
    }
};

struct seed_result
{
    std::uint32_t       seed = 0;
    int                 seats = 0;          ///< BL-1874: seats the host held
    int                 seats_wanted = 0;   ///< --seats: a seed that cannot seat them all FAILS
    long long           seat_auto = 0;      ///< S1: scorer commands applied for a seat
    int                 seat_books_moved = 0; ///< S1: ticks a seat's tax or queue moved in the tick
    std::string         seat_books_what;
    long long           rival_auto = 0;     ///< S2: scorer commands applied for a rival
    std::string         first_seat_cmd;
    long long           control_hits = 0;   ///< S1 control: scorer tries for the unseated copy
    bool                control_ran = false;
    // BL-1880: the drop-and-rejoin row (D1..D3).
    bool                drop_ran = false;
    entity_id           drop_nation = null_entity;
    int                 drop_first_diff = -1;   ///< D1: first step D1 and D2 disagreed, -1 none
    int                 drop_held_wrong = 0;    ///< D1: steps the held flag stood wrong
    long long           drop_hits[3] = {};      ///< scorer tries for it: before, held, after
    int                 drop_books_moved = 0;   ///< D3: ticks after the rejoin its tax/queue moved
    bool d_ok() const
    {
        return !drop_ran
            || (drop_first_diff < 0 && drop_held_wrong == 0 && drop_hits[1] > 0 && drop_hits[0] == 0
                && drop_hits[2] == 0 && drop_books_moved == 0);
    }
    bool s1() const { return seat_auto == 0 && seat_books_moved == 0 && (!control_ran || control_hits > 0); }
    /// BL-1882 (V rows): each seat's views are its own. Run when the host holds two seats.
    bool                views_ran = false;
    int                 views_failed = 0;
    bool v() const { return !views_ran || views_failed == 0; }
    bool s2() const { return rival_auto > 0; }
    int                 ticks = 0;
    int                 commands_total = 0;
    int                 commands_applied = 0;
    std::vector<client> clients;
    std::uint64_t       final_host = 0;
    thread_meter        meter;
    unsigned            threads_b = 1;
    /// R2 is not vacuous: the host's threaded passes all ran serial (cap 1) and
    /// at least one of the clients' ran threaded. With --threads-b 1 there is
    /// nothing to compare, and the seed cannot claim R2.
    bool r2_exercised() const
    {
        return threads_b > 1 && meter.ran[0] == 0 && meter.ran[1] > 0;
    }
    double              seconds = 0.0;
    bool pass() const
    {
        if (commands_applied <= 0)
            return false;
        if (!r2_exercised())
            return false;
        if (!s1() || !s2() || !v() || seats != seats_wanted || !d_ok())
            return false;
        for (const client& c : clients)
            if (!c.pass())
                return false;
        return true;
    }
};

const char* verb_name(corp_verb v)
{
    switch (v)
    {
    case corp_verb::set_tax_tier:      return "set_tax_tier";
    case corp_verb::set_trade_reserve: return "set_trade_reserve";
    case corp_verb::idle:              return "idle";
    case corp_verb::resume:            return "resume";
    case corp_verb::queue_research:    return "queue_research";
    case corp_verb::unqueue_research:  return "unqueue_research";
    case corp_verb::set_embargo:       return "set_embargo";
    case corp_verb::march_unit:        return "march_unit";
    case corp_verb::halt_unit:         return "halt_unit";
    default:                           return "?";
    }
}

seed_result run_seed(lua_state& lua, std::uint32_t seed, int ticks, int join_at, int perturb_at,
                     int cmds_per_tick, unsigned threads_b, int seats_wanted)
{
    seed_result res;
    res.seed  = seed;
    res.ticks = ticks;
    thread_meter& meter = res.meter;
    res.threads_b = threads_b;
    const clk::time_point t0 = clk::now();

    // The host builds, settles and seats at cap 1 (A's cap throughout).
    meter.to(2, 1); // the build, settle and seat: before the fork
    world_params p{};
    p.seed = seed;
    auto start = std::make_unique<app_start_world>();
    build_app_start_world(lua, p, *start);
    run_app_validation_settle(start->w, start->reg);
    const spawn_seat_result seat = seat_player_corporation(start->w, seed,
                                                           start->land.search.winner_score);
    world&                 host = start->w;
    const recipe_registry& reg  = start->reg;
    // BL-1874: the seats past the first, before the fork - the lowest-id live
    // majors not yet seated, through the one door a seat is taken by.
    for (const entity_id n : sorted_keys(host.nations))
    {
        if (static_cast<int>(seated_nations(host).size()) >= seats_wanted)
            break;
        if (is_major_nation(host, n) && !host.nations.at(n).ended && !is_seated(host, n))
            (void)add_seat(host, n);
    }
    const std::vector<entity_id> seats = seated_nations(host);
    res.seats        = static_cast<int>(seats.size());
    res.seats_wanted = seats_wanted;
    const clk::time_point  t_ready = clk::now();
    std::printf("\nseed %u  seat %u  (build+settle+seat %.1f s, host cap 1, clients cap %u)\n",
                seed, static_cast<unsigned>(seat.seated), secs(t0, t_ready), threads_b);
    std::printf("  seats (%d of %d wanted):", res.seats, seats_wanted);
    for (const entity_id s : seats)
        std::printf(" %u", static_cast<unsigned>(s));
    std::printf("\n");
    seat_watch sw;
    sw.host = &host;
    // Cold review (sprint 79): S1's detection power, shown rather than argued. On
    // a copy of the host with its last seat UNSEATED, the scorer must try to act
    // for that nation within k_control_ticks, or S1's zero proves nothing.
    if (seats.size() >= 2)
    {
        std::unique_ptr<world> ctl = join_from_snapshot(host);
        ctl->extra_seats.pop_back();
        seat_watch cw;
        cw.host           = ctl.get();
        cw.control_target = seats.back();
        cw.watching       = true;
        corp_command_watch_sink() = corp_command_watch{&on_command, &cw};
        meter.to(2, 0);
        for (int ct = 0; ct < k_control_ticks; ++ct)
            step_world(*ctl, reg, ct);
        corp_command_watch_sink() = corp_command_watch{};
        res.control_hits = cw.control_hits;
        res.control_ran  = true;
        std::printf("  S1 control: nation %u unseated on a copy -> scorer tried %lld commands for it in %d ticks -> %s\n",
                    static_cast<unsigned>(seats.back()), cw.control_hits, k_control_ticks,
                    cw.control_hits > 0 ? "PASS (S1 can see a leak)" : "FAIL (S1 would be blind)");
    }
    corp_command_watch_sink() = corp_command_watch{&on_command, &sw};
    const entity_id view_host   = seats.empty() ? null_entity : seats.front();
    const entity_id view_client = seats.empty() ? null_entity : seats.back();

    res.clients.resize(3);
    res.clients[0].name = "join@0";
    res.clients[0].join_at = 0;
    res.clients[1].name = "join@k";
    res.clients[1].join_at = join_at;
    res.clients[2].name = "perturbed";
    res.clients[2].join_at = 0;
    res.clients[2].perturb_at = perturb_at;
    res.clients[2].expect_divergence = true;

    std::vector<std::uint64_t> tick_digest_host;
    std::vector<std::vector<command_record>> stream(static_cast<std::size_t>(ticks));

    for (int t = 0; t < ticks; ++t)
    {
        // --- joins at this boundary, from the host's snapshot ---
        for (client& c : res.clients)
            if (c.join_at == t)
            {
                meter.to(1, threads_b);
                c.w = join_from_snapshot(host);
                meter.to(0, 1);
                c.join_digest = world_state_digest(*c.w);
                const std::uint64_t h = world_state_digest(host);
                c.join_match = c.join_digest == h;
                std::printf("  %-9s joins at boundary %2d: host %016" PRIX64 "  client %016" PRIX64
                            "  %s\n", c.name, t, h, c.join_digest, c.join_match ? "match" : "DIFFER");
            }

        // --- the host proposes and applies boundary t's commands (cap 1) ---
        meter.to(0, 1);
        std::vector<corp_command> proposed;
        for (std::size_t si = 0; si < seats.size(); ++si) // each seat sends its own stream
        {
            const std::vector<corp_command> mine =
                propose_commands(host, seed, t, cmds_per_tick, seats[si], static_cast<int>(si) * 1000);
            proposed.insert(proposed.end(), mine.begin(), mine.end());
        }
        std::vector<command_record>& recs = stream[static_cast<std::size_t>(t)];
        sw.harness_applying = true;
        for (const corp_command& c : proposed)
        {
            command_record r;
            r.cmd     = c;
            r.on_host = apply_corp_command(host, reg, c);
            ++res.commands_total;
            if (r.on_host == corp_command_result::applied)
                ++res.commands_applied;
            recs.push_back(r);
        }
        sw.harness_applying = false;

        // --- every joined client applies the SAME records (stamped t >= its join) ---
        meter.to(1, threads_b);
        for (client& c : res.clients)
        {
            if (!c.w || t < c.join_at)
                continue;
            bool drop_pending = (t == c.perturb_at);
            for (const command_record& r : recs)
            {
                if (drop_pending && r.on_host == corp_command_result::applied)
                {
                    drop_pending = false;
                    c.dropped = true;
                    char buf[96];
                    std::snprintf(buf, sizeof buf, "%s subject %u order %u", verb_name(r.cmd.verb),
                                  static_cast<unsigned>(r.cmd.subject), r.cmd.order);
                    c.dropped_what = buf;
                    continue;   // the perturbation: this client never sees it
                }
                const corp_command_result got = apply_corp_command(*c.w, reg, r.cmd);
                ++c.commands_applied_here;
                if (got != r.on_host && !c.expect_divergence)
                {
                    ++c.result_mismatches;
                    if (c.first_result_tick < 0)
                        c.first_result_tick = t;
                }
            }
        }

        // --- the tick, on every world ---
        meter.to(0, 1);
        set_viewing_nation(view_host); // S3: the host looks from the first seat
        const std::vector<seat_books> books_before = read_seat_books(host);
        sw.watching = true;
        step_world(host, reg, t);
        sw.watching = false;
        const std::vector<seat_books> books_after = read_seat_books(host);
        for (std::size_t si = 0; si < books_before.size() && si < books_after.size(); ++si)
        {
            const seat_books& b0 = books_before[si];
            const seat_books& b1 = books_after[si];
            // A recipe is compared only for buildings present on both sides (one
            // may finish or fall inside the tick without any AI act).
            bool recipe_moved = false;
            for (const auto& r1 : b1.recipes)
                for (const auto& r0 : b0.recipes)
                    if (std::get<0>(r0) == std::get<0>(r1) && r0 != r1)
                        recipe_moved = true;
            if (b0.tax_tier != b1.tax_tier || !is_suffix(b1.queue, b0.queue) || !is_suffix(b1.es_queue, b0.es_queue)
                || recipe_moved)
            {
                if (res.seat_books_moved++ == 0)
                    res.seat_books_what = "seat " + std::to_string(b0.nation) + " at tick " + std::to_string(t)
                                        + " (tax " + std::to_string(b0.tax_tier) + "->" + std::to_string(b1.tax_tier)
                                        + ", queue " + std::to_string(b0.queue.size()) + "->"
                                        + std::to_string(b1.queue.size()) + (recipe_moved ? ", a recipe moved" : "") + ")";
            }
        }
        meter.to(1, threads_b);
        set_viewing_nation(view_client); // S3: every client looks from the last seat
        for (client& c : res.clients)
            if (c.w && t >= c.join_at)
                step_world(*c.w, reg, t);
        set_viewing_nation(null_entity);

        // --- the digests ---
        const std::uint64_t dh = world_state_digest(host);
        tick_digest_host.push_back(dh);
        int applied_here = 0;
        for (const command_record& r : recs)
            if (r.on_host == corp_command_result::applied)
                ++applied_here;
        std::printf("  tick %2d  cmds %zu (applied %d)  host %016" PRIX64, t, recs.size(),
                    applied_here, dh);
        for (client& c : res.clients)
        {
            if (!c.w || t < c.join_at)
            {
                std::printf("  %s -", c.name);
                continue;
            }
            const std::uint64_t dc = world_state_digest(*c.w);
            ++c.ticks_compared;
            const bool same = dc == dh;
            if (!same && c.first_tick < 0)
                c.first_tick = t;
            std::printf("  %s %s", c.name, same ? "=" : "DIFFER");
        }
        std::printf("\n");
        std::fflush(stdout);
    }
    meter.to(2, 0);
    corp_command_watch_sink() = corp_command_watch{};
    res.seat_auto      = sw.seat_applied;
    res.rival_auto     = sw.rival_applied;
    res.first_seat_cmd = sw.first_seat_cmd;

    // --- BL-1880: the drop-and-rejoin row, from the host's final boundary ---
    if (seats.size() >= 2)
    {
        res.drop_ran    = true;
        res.drop_nation = seats.back();
        const entity_id held = seats.back();
        std::unique_ptr<world> d1 = join_from_snapshot(host);
        std::unique_ptr<world> d2 = join_from_snapshot(host);
        net::session_time c1, c2;
        drop_watch dw;
        dw.target = held;
        corp_command_watch_sink() = corp_command_watch{&on_drop_command, &dw};
        for (int i = 0; i < k_drop_steps; ++i)
        {
            net::tick_set set;
            set.step = static_cast<std::uint32_t>(ticks + i);
            if (i == k_drop_at || i == k_rejoin_at)
            {
                net::set_entry e;
                e.what = i == k_drop_at ? net::set_entry::kind::unseat : net::set_entry::kind::reseat;
                e.from = held;
                set.entries.push_back(e);
            }
            // Through the wire codec, as a client receives it.
            const net::bytes wire = net::encode_tick_set(set);
            net::tick_set got;
            if (!net::decode_tick_set(wire.data(), wire.size(), got))
            {
                std::printf("FATAL: the drop row's own set %d failed to decode\n", i);
                std::exit(1);
            }
            dw.phase = i < k_drop_at ? 0 : (i < k_rejoin_at ? 1 : 2);
            const std::vector<seat_books> b0 = read_seat_books(*d1);
            meter.to(0, 1);
            (void)net::apply_tick_set(*d1, reg, got, c1);
            dw.watching = true;
            step_world(*d1, reg, ticks + i);
            dw.watching = false;
            meter.to(1, threads_b);
            (void)net::apply_tick_set(*d2, reg, got, c2);
            step_world(*d2, reg, ticks + i);
            meter.to(2, 0);
            const std::vector<seat_books> b1 = read_seat_books(*d1);
            const bool want_held = i >= k_drop_at && i < k_rejoin_at;
            if (is_rival_held(*d1, held) != want_held || is_rival_held(*d2, held) != want_held)
                ++res.drop_held_wrong;
            if (i > k_rejoin_at) // the rejoin's own tick is where it is first measured from
                for (const seat_books& x0 : b0)
                    for (const seat_books& x1 : b1)
                        if (x0.nation == held && x1.nation == held
                            && (x0.tax_tier != x1.tax_tier || !is_suffix(x1.queue, x0.queue)
                                || !is_suffix(x1.es_queue, x0.es_queue)))
                            ++res.drop_books_moved;
            const std::uint64_t h1 = world_state_digest(*d1);
            const std::uint64_t h2 = world_state_digest(*d2);
            if (h1 != h2 && res.drop_first_diff < 0)
                res.drop_first_diff = i;
            std::printf("  drop step %2d%s  held %d  D1 %016" PRIX64 "  D2 %s\n", i,
                        i == k_drop_at ? " UNSEAT" : (i == k_rejoin_at ? " RESEAT" : "       "),
                        is_rival_held(*d1, held) ? 1 : 0, h1, h1 == h2 ? "=" : "DIFFER");
        }
        corp_command_watch_sink() = corp_command_watch{};
        for (int k = 0; k < 3; ++k)
            res.drop_hits[k] = dw.hits[k];
        std::printf("  D1..D3 (nation %u dropped at %d, rejoined at %d): first disagreement %s%d, held-flag wrong on %d "
                    "step(s); scorer tries before %lld / held %lld / after %lld; its tax/queue moved after the rejoin %d "
                    "-> %s\n",
                    static_cast<unsigned>(held), k_drop_at, k_rejoin_at, res.drop_first_diff < 0 ? "none " : "step ",
                    res.drop_first_diff < 0 ? 0 : res.drop_first_diff, res.drop_held_wrong, res.drop_hits[0],
                    res.drop_hits[1], res.drop_hits[2], res.drop_books_moved, res.d_ok() ? "PASS" : "FAIL");
    }

    res.final_host = tick_digest_host.empty() ? 0 : tick_digest_host.back();
    res.seconds    = secs(t0, clk::now());
    for (const client& c : res.clients)
    {
        std::printf("  %-9s join@%-2d compared %2d  records %3d  first-divergence %s%d  "
                    "result-mismatches %d%s -> %s\n",
                    c.name, c.join_at, c.ticks_compared, c.commands_applied_here,
                    c.first_tick < 0 ? "none " : "tick ", c.first_tick < 0 ? 0 : c.first_tick,
                    c.result_mismatches,
                    c.expect_divergence
                        ? (std::string("  [dropped at ") + std::to_string(c.perturb_at) + ": "
                           + (c.dropped ? c.dropped_what : std::string("NOTHING TO DROP")) + "]")
                              .c_str()
                        : "",
                    c.pass() ? "PASS" : "FAIL");
        if (!c.expect_divergence && c.first_tick >= 0)
            std::printf("  FIRST DIVERGENCE (%s): tick %d\n", c.name, c.first_tick);
    }
    std::printf("  threaded passes (world_threads tallies): host wanted %llu ran-threaded %llu | "
                "clients wanted %llu ran-threaded %llu | before the fork wanted %llu ran %llu\n",
                meter.wanted[0], meter.ran[0], meter.wanted[1], meter.ran[1], meter.wanted[2],
                meter.ran[2]);
    std::printf("  R2 (cap 1 vs cap %u): %s\n", threads_b,
                res.r2_exercised() ? "exercised -- the host ran every threaded pass serial, the clients ran them threaded"
                                   : "NOT EXERCISED -- no client pass ran threaded, or the host's did: FAIL");
    std::printf("  S1 (no seat auto-acted): scorer commands for a seat %lld, ticks a seat's tax/queue moved %d%s%s -> %s\n",
                res.seat_auto, res.seat_books_moved,
                res.first_seat_cmd.empty() ? "" : ("  [first: " + res.first_seat_cmd + "]").c_str(),
                res.seat_books_what.empty() ? "" : ("  [first: " + res.seat_books_what + "]").c_str(),
                res.s1() ? "PASS" : "FAIL");
    std::printf("  S2 (rivals act): scorer commands applied for rivals %lld -> %s\n", res.rival_auto,
                res.s2() ? "PASS" : "FAIL");
    if (seats.size() >= 2)
    {
        std::printf("  V (BL-1882, per-seat views):\n");
        res.views_ran    = true;
        res.views_failed = check_seat_views(host, reg, seats);
        std::printf("  V -> %s\n", res.v() ? "PASS" : "FAIL");
    }
    std::printf("  S3 (smoke: no world code reads the viewer, so this cannot fail - R3 rests on src/world never including core/viewer.hpp): host viewed %u, clients viewed %u\n",
                static_cast<unsigned>(view_host), static_cast<unsigned>(view_client));
    std::printf("  commands: %d issued, %d applied on the host  -> %s  (%.1f s)\n",
                res.commands_total, res.commands_applied, res.pass() ? "PASS" : "FAIL",
                res.seconds);
    std::fflush(stdout);
    return res;
}

std::vector<std::uint32_t> parse_seeds(const std::string& csv)
{
    std::vector<std::uint32_t> seeds;
    std::size_t at = 0;
    while (at <= csv.size())
    {
        std::size_t comma = csv.find(',', at);
        if (comma == std::string::npos)
            comma = csv.size();
        if (comma > at)
        {
            const std::string tok = csv.substr(at, comma - at);
            if (tok.find_first_not_of("0123456789") != std::string::npos)
            {
                std::printf("--seeds: '%s' is not a seed number\n", tok.c_str());
                std::exit(2);
            }
            seeds.push_back(static_cast<std::uint32_t>(std::strtoul(tok.c_str(), nullptr, 10)));
        }
        at = comma + 1;
    }
    return seeds;
}

} // namespace

// BL-1880: the netcode's two TUs, which the Lua builder's world superset leaves
// out (the precedent: railway_harness and state_industry_harness include
// agent_protocol.cpp the same way).
#include "../../src/core/agent_protocol.cpp"
#include "../../src/core/net_session.cpp"

int main(int argc, char** argv)
{
    std::vector<std::uint32_t> seeds;
    int      ticks      = 24;
    int      join_at    = -1;
    int      perturb_at = 4;
    int      cmds       = 6;
    unsigned threads_b  = std::max(1u, std::thread::hardware_concurrency());
    int      seats      = 2; // BL-1874: the two-seat run by default
    for (int a = 1; a < argc; ++a)
    {
        const std::string arg  = argv[a];
        const bool        more = a + 1 < argc;
        if ((arg == "--seed" || arg == "--seeds") && more)
            seeds = parse_seeds(argv[++a]);
        else if (arg == "--ticks" && more)
            ticks = std::atoi(argv[++a]);
        else if (arg == "--join-at" && more)
            join_at = std::atoi(argv[++a]);
        else if (arg == "--perturb-at" && more)
            perturb_at = std::atoi(argv[++a]);
        else if (arg == "--cmds" && more)
            cmds = std::atoi(argv[++a]);
        else if (arg == "--threads-b" && more)
            threads_b = static_cast<unsigned>(std::max(1, std::atoi(argv[++a])));
        else if (arg == "--seats" && more)
            seats = std::atoi(argv[++a]);
        else
        {
            std::printf("usage: %s --seeds a,b,c [--ticks N>=24] [--join-at K] [--perturb-at P] "
                        "[--cmds C] [--threads-b N] [--seats S]\n", argv[0]);
            return 2;
        }
    }
    if (join_at < 0)
        join_at = ticks / 2;
    if (seeds.empty() || ticks < 24 || join_at < 1 || join_at >= ticks || perturb_at < 0
        || perturb_at >= ticks || cmds < 1 || seats < 1 || seats > static_cast<int>(k_max_seats))
    {
        std::printf("need --seeds, --ticks >= 24, 1 <= --join-at < ticks, 0 <= --perturb-at < "
                    "ticks, --cmds >= 1, 1 <= --seats <= 6\n");
        return 2;
    }

    std::printf("lockstep_twin (BL-1875): %zu seed(s), %d ticks, join@k = %d, perturb at %d, "
                "%d cmds/boundary per seat, %d seat(s); host cap 1, clients cap %u (machine %u)\n",
                seeds.size(), ticks, join_at, perturb_at, cmds, seats, threads_b,
                std::thread::hardware_concurrency());

    const clk::time_point t0 = clk::now();
    lua_state lua;
    std::vector<seed_result> results;
    for (const std::uint32_t s : seeds)
        results.push_back(run_seed(lua, s, ticks, join_at, perturb_at, cmds, threads_b, seats));

    std::printf("\n seed  verdict  issued  applied  thr A/B      R1/R2 join@0  R3 join@%-2d  R4 perturbed@%-2d  "
                "seats  S1 seat-auto  S2 rival-auto  final host        seconds\n", join_at, perturb_at);
    int failed = 0;
    for (const seed_result& r : results)
    {
        const auto cell = [](const client& c) {
            char b[40];
            if (c.expect_divergence)
                std::snprintf(b, sizeof b, "%s (t%d)", c.pass() ? "DETECTED" : "MISSED",
                              c.first_tick);
            else if (c.first_tick >= 0)
                std::snprintf(b, sizeof b, "DIFFER t%d", c.first_tick);
            else
                std::snprintf(b, sizeof b, "%s", c.pass() ? "agree" : "RESULT-MISMATCH");
            return std::string(b);
        };
        std::printf(" %4u  %-7s  %6d  %7d  %5llu/%-5llu  %-12s  %-10s  %-15s  %5d  %4lld/%-6d  %13lld  %016" PRIX64 "  %7.1f\n", r.seed,
                    r.pass() ? "PASS" : "FAIL", r.commands_total, r.commands_applied,
                    r.meter.ran[0], r.meter.ran[1],
                    cell(r.clients[0]).c_str(), cell(r.clients[1]).c_str(),
                    cell(r.clients[2]).c_str(), r.seats, r.seat_auto, r.seat_books_moved, r.rival_auto,
                    r.final_host, r.seconds);
        if (!r.pass())
            ++failed;
    }
    std::printf("\n%zu seed(s): %zu pass, %d fail. Total %.1f s.\n", results.size(),
                results.size() - static_cast<std::size_t>(failed), failed, secs(t0, clk::now()));
    return failed == 0 ? 0 : 1;
}
