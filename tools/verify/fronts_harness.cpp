// ---------------------------------------------------------------------------
// fronts_harness — BL-1427 (fronts; MILITARY.md § Fronts). No SDL/Lua.
// ---------------------------------------------------------------------------
// Requirement group `fronts`, rows R1-R4 (R5 is the UI lane's).
//
//   F1  DERIVATION on a real generated world: every nation with a land border has
//       fronts; every span tile is the nation's and borders the neighbour; spans
//       are contiguous, disjoint per neighbour, and cover the border; keys are
//       unique per nation and ordered (neighbour, key). Deterministic: twice, per
//       nation, and on a copy, the same answer. Its cost, measured.
//   F2  A RING AND A CUT on a hand-built cylinder: a border that wraps the body is
//       one closed front walked round; cut once it is one chain, cut twice it is
//       two fronts.
//   F3  THE VERBS refuse whole: every refusal leaves the world byte- and
//       hash-identical; the applied forms do what they say.
//   F4  HOLD: assigned units reach slots spaced evenly along the span; a killed
//       unit's gap is refilled; a retreated unit returns; a unit in a battle or
//       refitting is left alone.
//   F5  PUSH marches onto the neighbour's weakest adjacent TILE (empty weakest),
//       nearest the unit's slot, only while hostile; a held tile is an attack
//       (BL-1443, tile contact: re-pointed from the province grain).
//   F6  REANCHOR survives a tile flip, and drops a front that is gone.
//   F7  SAVE: assignments and orders round-trip by value; a v61 stream reads as
//       none; a row naming nothing is refused. (Offsets from the stream's end
//       step over v63's attacking-stack section, BL-1443.)
//   F8  RIVALS (real world): the scorer assigns only its own units to its own
//       fronts, never the player's; deterministic; ticks and a mid-run save/load
//       replay identically.
//
// Run: node tools/verify/build_harness.js fronts_harness --run
// ---------------------------------------------------------------------------

#include "harness_params.hpp"
#include "world/battle_system.hpp"
#include "world/campaign_settle.hpp" // BL-1452: k_campaign_settle_ticks
#include "world/components.hpp"
#include "world/corp_ai.hpp"
#include "world/corp_command.hpp"
#include "world/economy_system.hpp"
#include "world/fronts.hpp"
#include "world/hex_neighbors.hpp"
#include "world/logistics.hpp" // lay_road_edge (F10f)
#include "world/logistic_points.hpp" // BL-1843: lp_offroad_draw_steps (F13kk)
#include "world/nation_generation.hpp" // BL-1540: unit_tile_cover_permille
#include "world/province.hpp"
#include "world/recipe_registry.hpp"
#include "world/stance.hpp"
#include "world/state_industry.hpp"
#include "world/survey_system.hpp"
#include "world/unit_roster.hpp"
#include "world/world.hpp"
#include "world/war.hpp"
#include "world/world_save.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

// BL-1772 (MILITARY.md § Occupation): occupy @p tile for @p by as `occupy_on_entry` does -
// the ground passes through the cession's transfer, its rightful owner remembered - and
// free it again, the ground going home.
static void occupy(world& w, entity_id tile, entity_id by)
{
    const entity_id rightful = w.tile_legal_owner(tile);
    if (rightful != by)
        w.tile_rightful_owner[tile] = rightful;
    else
        w.tile_rightful_owner.erase(tile);
    transfer_tiles(w, w.tile_controller(tile), by, { tile });
    ++w.territory_generation;
}
[[maybe_unused]] static void free_ground(world& w, entity_id tile)
{
    const auto it = w.tile_rightful_owner.find(tile);
    if (it == w.tile_rightful_owner.end())
        return;
    const entity_id rightful = it->second;
    w.tile_rightful_owner.erase(it);
    transfer_tiles(w, w.tile_controller(tile), rightful, { tile });
    ++w.territory_generation;
}

namespace {

// BL-1642 (the tick is a month): a rival scores its fronts every QUARTER (Ben,
// 2026-11-09) - on the quarter's last month (is_quarter_tick). The rows' live tick is
// therefore the first quarter tick past the settle, not the settle tick itself.
constexpr int k_live_front_tick = k_campaign_settle_ticks
    + ((k_econ_ticks_per_quarter - 1 - k_campaign_settle_ticks % k_econ_ticks_per_quarter)
       + k_econ_ticks_per_quarter) % k_econ_ticks_per_quarter;
static_assert(k_live_front_tick >= k_campaign_settle_ticks, "a live tick");

int failures = 0, checks = 0;

void check(bool ok, const std::string& what)
{
    ++checks;
    if (!ok) ++failures;
    std::printf("  %s  %s\n", ok ? "PASS" : "FAIL", what.c_str());
}

std::string to_bytes(const world& w)
{
    std::ostringstream o(std::ios::binary);
    write_world_snapshot(w, o);
    return o.str();
}

bool from_bytes(const std::string& b, world& w)
{
    std::istringstream in(b, std::ios::binary);
    return read_world_snapshot(w, in);
}

int row_named(const char* name)
{
    const auto& t = unit_roster_table();
    for (std::size_t i = 0; i < t.size(); ++i)
        if (std::string(t[i].name) == name) return static_cast<int>(i);
    return -1;
}

recipe_registry make_registry()
{
    recipe_registry reg;
    military_capability_params mp = reg.military();
    // scripts/economy.lua's per-class march points (MILITARY.md § Marching).
    // BL-1445 (move by days): a class is authored as DAYS PER PLAINS TILE and the march
    // steps once a DAY. This fixture keeps the per-call speeds its rows were written
    // against (infantry 1.0 of traversal cost a call, cavalry 1.5, ranged 1.0, siege
    // 0.5), so one run_unit_march call - one day - moves a unit as one call always did:
    // days = 1 / those points, and a modern row by the cls it names. These rows are
    // about contact, battles and fronts, not speed; the authored speeds are measured in
    // move_by_days_harness.
    const float per_call[unit_class_count] = { 1.0f, 1.5f, 1.0f, 0.5f, 0.0f }; // inf, cav, ranged, siege, naval
    for (int k = 0; k < unit_class_count; ++k)
        mp.march_days_per_cls[static_cast<std::size_t>(k)] = per_call[k] > 0.0f ? 1.0f / per_call[k] : 0.0f;
    for (int c = 0; c < land_class_count; ++c)
        if (const int row = modern_row_for(static_cast<land_class>(c)); row >= 0)
            mp.march_days_per_land_class[static_cast<std::size_t>(c)] =
                mp.march_days_per_cls[static_cast<std::size_t>(unit_roster_table()[static_cast<std::size_t>(row)].cls)];
    reg.set_military(mp);
    return reg;
}

// --- an independent neighbour walk (not fronts.cpp's) -----------------------

struct grid_index
{
    std::map<entity_id, std::vector<entity_id>> raster;
    explicit grid_index(const world& w)
    {
        for (const auto& [bid, bc] : w.bodies)
            if (bc.grid_width > 0 && bc.grid_height > 0)
                raster[bid].assign(static_cast<std::size_t>(bc.grid_width * bc.grid_height), null_entity);
        for (const auto& [tid, tc] : w.tiles)
        {
            auto it = raster.find(tc.body);
            if (it == raster.end()) continue;
            const int gw = w.bodies.at(tc.body).grid_width;
            it->second[static_cast<std::size_t>(tc.grid_y * gw + tc.grid_x)] = tid;
        }
    }
    std::vector<entity_id> neighbours(const world& w, entity_id t) const
    {
        std::vector<entity_id> out;
        const tile_component& tc = w.tiles.at(t);
        const body_component& bc = w.bodies.at(tc.body);
        const auto& r = raster.at(tc.body);
        for (int s = 0; s < 6; ++s)
        {
            hex_neighbors::coord c = hex_neighbors::neighbour(tc.grid_x, tc.grid_y, s);
            if (c.gy < 0 || c.gy >= bc.grid_height) continue;
            c.gx = (c.gx % bc.grid_width + bc.grid_width) % bc.grid_width;
            const entity_id n = r[static_cast<std::size_t>(c.gy * bc.grid_width + c.gx)];
            if (n != null_entity) out.push_back(n);
        }
        return out;
    }
};

entity_id owner(const world& w, entity_id t)
{
    const auto it = w.tile_to_nation.find(t);
    return it != w.tile_to_nation.end() ? it->second : null_entity;
}

bool same_fronts(const std::vector<front>& a, const std::vector<front>& b)
{
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (a[i].nation != b[i].nation || a[i].neighbour != b[i].neighbour || a[i].key != b[i].key
            || a[i].span != b[i].span)
            return false;
    return true;
}

bool same_all(const std::map<entity_id, std::vector<front>>& a,
              const std::map<entity_id, std::vector<front>>& b)
{
    if (a.size() != b.size()) return false;
    for (const auto& [n, f] : a)
    {
        const auto it = b.find(n);
        if (it == b.end() || !same_fronts(f, it->second)) return false;
    }
    return true;
}

/// Is @p span connected through hex adjacency inside itself?
bool connected(const world& w, const grid_index& g, const std::vector<entity_id>& span)
{
    if (span.empty()) return false;
    const std::set<entity_id> in(span.begin(), span.end());
    std::set<entity_id> seen{ span.front() };
    std::deque<entity_id> q{ span.front() };
    while (!q.empty())
    {
        const entity_id u = q.front(); q.pop_front();
        for (const entity_id v : g.neighbours(w, u))
            if (in.count(v) && seen.insert(v).second) q.push_back(v);
    }
    return seen.size() == in.size();
}

bool adjacent(const world& w, const grid_index& g, entity_id a, entity_id b)
{
    const auto n = g.neighbours(w, a);
    return std::find(n.begin(), n.end(), b) != n.end();
}

// --- the cylinder fixture ----------------------------------------------------
//
// A 12 x 6 body of plains. Nation A holds rows 0-2, nation B rows 3-5; nation C
// starts with nothing. Every A tile is its own province (so a slot is a tile);
// B's ground is four provinces of three columns each. A's border toward B is row
// 2, which wraps the cylinder: one closed front.

constexpr int W = 12, H = 6;

struct fixture
{
    world     w;
    entity_id body = null_entity;
    entity_id A = null_entity, B = null_entity, C = null_entity;
    std::vector<entity_id> cell; // y * W + x
    entity_id at(int x, int y) const { return cell[static_cast<std::size_t>(y * W + x)]; }
    uint32_t  block(int k) const { return at(3 * k, 3); } // B's province k's id
};

void build(fixture& f)
{
    world& w = f.w;
    f.body = w.create_entity();
    body_component bc{};
    bc.name = "Cylinder"; bc.type = body_type::planet; bc.grid_width = W; bc.grid_height = H;
    w.bodies[f.body] = bc;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
        {
            const entity_id t = w.create_entity();
            tile_component tc{};
            tc.body = f.body; tc.grid_x = x; tc.grid_y = y;
            tc.substrate = terrain_substrate::rocky; tc.landform = terrain_landform::plains;
            w.tiles[t] = tc;
            f.cell.push_back(t);
        }
    const auto add_nation = [&](const char* name) {
        const entity_id n = w.create_entity();
        nation_component nc{};
        nc.name = name; nc.treasury = 1.0e6f;
        w.nations[n] = nc;
        return n;
    };
    f.A = add_nation("Aster");
    f.B = add_nation("Brael");
    f.C = add_nation("Corvan");
    w.player_entity = f.A;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            w.set_tile_nation(f.at(x, y), y < 3 ? f.A : f.B);

    // Provinces, ascending id: A's tiles one each, then B's four blocks.
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < W; ++x)
        {
            province p; p.id = f.at(x, y); p.body = f.body; p.tiles = { f.at(x, y) };
            w.provinces.provinces.push_back(p);
        }
    for (int k = 0; k < 4; ++k)
    {
        province p; p.id = f.block(k); p.body = f.body;
        for (int y = 3; y < H; ++y)
            for (int x = 3 * k; x < 3 * k + 3; ++x)
                p.tiles.push_back(f.at(x, y));
        std::sort(p.tiles.begin(), p.tiles.end());
        w.provinces.provinces.push_back(p);
    }
    for (const province& p : w.provinces.provinces)
        for (const entity_id t : p.tiles)
            w.provinces.tile_province[t] = p.id;
}

entity_id add_unit(fixture& f, entity_id owner_nation, entity_id tile, int count = 40)
{
    const entity_id u = f.w.create_entity();
    unit_component uc{};
    uc.position = tile; uc.owner = owner_nation; uc.count = count;
    uc.type = static_cast<uint16_t>(row_named("Rifle Infantry"));
    f.w.units[u] = uc;
    return u;
}

/// BL-1707 (MILITARY.md § Fronts, "A push stops where supply stops"): a push marches only onto
/// ground A's units would be fed on, so a fixture that tests the push itself gives A a network.
/// Two logistics hubs on A's ground, half the cylinder apart, cover B's rows.
void feed(fixture& f)
{
    for (const int x : { 2, 8 })
    {
        const entity_id b = f.w.create_entity();
        building_component bc{};
        bc.type = building_type::inland_logistics_hub;
        bc.tile = f.at(x, 2);
        f.w.buildings[b] = bc;
        // BL-1843 (LOGISTICS.md § A unit pays its haul from the nearest road): a unit is fed
        // within 6 tiles of a ROAD of its network, so the hub's tile carries one. Laid edge by
        // edge (`lay_road_edge` writes the neighbour's facing side too): a one-sided road
        // breaks the mirror invariant, and the reader refuses such a stream (F11i/n/o/r).
        for (int side = 0; side < 6; ++side)
            (void)lay_road_edge(f.w, f.at(x, 2), side, 1);
    }
}

corp_command_result cmd_assign(world& w, const recipe_registry& reg, entity_id actor, entity_id unit,
                               entity_id tile)
{
    corp_command c; c.corp = actor; c.as_nation = actor; c.verb = corp_verb::assign_front;
    c.subject = unit; c.tile = tile;
    return apply_corp_command(w, reg, c);
}

corp_command_result cmd_order(world& w, const recipe_registry& reg, entity_id actor, entity_id tile,
                              uint32_t order)
{
    corp_command c; c.corp = actor; c.as_nation = actor; c.verb = corp_verb::set_front_order;
    c.tile = tile; c.order = order;
    return apply_corp_command(w, reg, c);
}

/// One front step and one march pass, as the tick runs them (no battles here).
void step(world& w, const recipe_registry& reg, int n = 1)
{
    for (int i = 0; i < n; ++i)
    {
        advance_fronts(w, reg);
        (void)run_unit_march(w, reg);
        reanchor_fronts(w);
    }
}

const front* front_toward(const std::vector<front>& fs, entity_id neighbour)
{
    for (const front& f : fs)
        if (f.neighbour == neighbour) return &f;
    return nullptr;
}

std::vector<entity_id> expected_slots(const front& f, std::size_t n)
{
    std::vector<entity_id> s;
    for (std::size_t i = 0; i < n; ++i)
        s.push_back(f.span[((2 * i + 1) * f.span.size()) / (2 * n)]);
    return s;
}

double ms_since(std::chrono::steady_clock::time_point t0)
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

} // namespace

int main()
{
    std::printf("=== fronts (BL-1427) ===\n");
    const recipe_registry reg = make_registry();

    // -----------------------------------------------------------------------
    std::printf("\nF2 - a ring and a cut on the cylinder\n");
    {
        fixture f; build(f);
        const grid_index g(f.w);
        const std::vector<front> fa = derive_fronts(f.w, f.A);
        check(fa.size() == 1 && fa[0].neighbour == f.B && fa[0].span.size() == W,
              "F2a A's border wrapping the cylinder is ONE front of 12 tiles toward B");
        bool ring = fa.size() == 1;
        if (ring)
        {
            const auto& s = fa[0].span;
            for (std::size_t i = 0; i < s.size(); ++i)
                ring = ring && adjacent(f.w, g, s[i], s[(i + 1) % s.size()]);
            ring = ring && fa[0].key == f.at(0, 2);
        }
        check(ring, "F2b the closed front is walked round: every step adjacent, last back to first; key the lowest tile");
        const std::vector<front> fb = derive_fronts(f.w, f.B);
        check(fb.size() == 1 && fb[0].neighbour == f.A && fb[0].span.size() == W,
              "F2c and B's side of it is one front of 12 toward A");

        f.w.set_tile_nation(f.at(5, 2), f.C);
        const std::vector<front> f1 = derive_fronts(f.w, f.A);
        const front* tb1 = front_toward(f1, f.B);
        int toward_b = 0;
        for (const front& x : f1) toward_b += x.neighbour == f.B ? 1 : 0;
        bool chain = toward_b == 1 && tb1 != nullptr && tb1->span.size() == W - 1;
        if (chain)
            for (std::size_t i = 0; i + 1 < tb1->span.size(); ++i)
                chain = chain && adjacent(f.w, g, tb1->span[i], tb1->span[i + 1]);
        check(chain, "F2d cut once (one tile to C): one CHAIN of 11 toward B, walked end to end");

        f.w.set_tile_nation(f.at(0, 2), f.C);
        const std::vector<front> f2 = derive_fronts(f.w, f.A);
        std::vector<const front*> tb;
        for (const front& x : f2) if (x.neighbour == f.B) tb.push_back(&x);
        bool two = tb.size() == 2;
        if (two)
        {
            std::set<entity_id> s0(tb[0]->span.begin(), tb[0]->span.end());
            std::set<entity_id> s1(tb[1]->span.begin(), tb[1]->span.end());
            std::set<entity_id> e0, e1;
            for (int x = 1; x <= 4; ++x) e0.insert(f.at(x, 2));
            for (int x = 6; x <= 11; ++x) e1.insert(f.at(x, 2));
            two = s0 == e0 && s1 == e1 && tb[0]->key == f.at(1, 2) && tb[1]->key == f.at(6, 2);
        }
        check(two, "F2e cut twice: TWO fronts toward B (cols 1-4 keyed (1,2), cols 6-11 keyed (6,2)), in key order");
        bool toward_c = false;
        for (const front& x : f2) toward_c = toward_c || x.neighbour == f.C;
        check(toward_c, "F2f and the new neighbour C has fronts of its own (every neighbour has fronts)");
    }

    // -----------------------------------------------------------------------
    std::printf("\nF3 - the verbs: refusals mutate nothing\n");
    {
        fixture f; build(f);
        reanchor_fronts(f.w);
        const entity_id ua = add_unit(f, f.A, f.at(3, 0));
        const entity_id ub = add_unit(f, f.B, f.at(3, 5));
        const entity_id key = f.at(0, 2);
        const auto refused = [&](corp_command_result got, corp_command_result want, const char* what,
                                 const std::string& before, uint64_t hash_before) {
            check(got == want && to_bytes(f.w) == before && f.w.state_hash(9) == hash_before, what);
        };
        std::string b = to_bytes(f.w); uint64_t h = f.w.state_hash(9);
        refused(cmd_assign(f.w, reg, f.A, 0x7FFFFF00u, key), corp_command_result::rejected_invalid,
                "F3a assign: no such unit -> rejected_invalid, world identical", b, h);
        refused(cmd_assign(f.w, reg, f.A, ub, key), corp_command_result::rejected_not_owner,
                "F3b assign: another nation's unit -> rejected_not_owner, world identical", b, h);
        refused(cmd_assign(f.w, reg, f.A, ua, f.at(3, 1)), corp_command_result::rejected_invalid,
                "F3c assign: an interior tile (no front holds it) -> rejected_invalid, identical", b, h);
        refused(cmd_assign(f.w, reg, f.A, ua, f.at(3, 3)), corp_command_result::rejected_invalid,
                "F3d assign: a tile of the neighbour's (B's front, not A's) -> rejected_invalid, identical", b, h);
        refused(cmd_assign(f.w, reg, f.A, ua, null_entity), corp_command_result::rejected_state,
                "F3e unassign an unassigned unit -> rejected_state, identical", b, h);
        refused(cmd_order(f.w, reg, f.A, key, 2), corp_command_result::rejected_invalid,
                "F3f order: order 2 -> rejected_invalid, identical", b, h);
        refused(cmd_order(f.w, reg, f.A, null_entity, 1), corp_command_result::rejected_invalid,
                "F3g order: no tile -> rejected_invalid, identical", b, h);
        refused(cmd_order(f.w, reg, f.A, f.at(3, 1), 0), corp_command_result::rejected_invalid,
                "F3h order: no such front -> rejected_invalid, identical", b, h);
        refused(cmd_order(f.w, reg, f.A, key, 1), corp_command_result::rejected_state,
                "F3i order: push toward a neighbour A is not hostile to -> rejected_state, identical", b, h);
        refused(cmd_order(f.w, reg, f.A, key, 0), corp_command_result::rejected_state,
                "F3j order: hold on a front already holding -> rejected_state, identical", b, h);
        (void)declare_hostile(f.w, f.B, f.A); // B hostile to A is not A hostile to B
        b = to_bytes(f.w); h = f.w.state_hash(9);
        refused(cmd_order(f.w, reg, f.A, key, 1), corp_command_result::rejected_state,
                "F3k order: push when only the NEIGHBOUR declared -> rejected_state (directed), identical", b, h);

        // Applied forms.
        check(cmd_assign(f.w, reg, f.A, ua, f.at(7, 2)) == corp_command_result::applied
                  && f.w.units.at(ua).front == key,
              "F3l assign by any span tile stores the front's KEY");
        b = to_bytes(f.w); h = f.w.state_hash(9);
        refused(cmd_assign(f.w, reg, f.A, ua, key), corp_command_result::rejected_state,
                "F3m assign to the same front again -> rejected_state, identical", b, h);
        (void)declare_hostile(f.w, f.A, f.B);
        check(cmd_order(f.w, reg, f.A, f.at(9, 2), 1) == corp_command_result::applied
                  && f.w.front_orders.size() == 1 && f.w.front_orders[0].key == key
                  && front_order_of(f.w, f.A, key) == front_order::push,
              "F3n push toward a hostile neighbour applies, stored under the key");
        b = to_bytes(f.w); h = f.w.state_hash(9);
        refused(cmd_order(f.w, reg, f.A, key, 1), corp_command_result::rejected_state,
                "F3o push twice -> rejected_state, identical", b, h);
        check(cmd_order(f.w, reg, f.A, key, 0) == corp_command_result::applied && f.w.front_orders.empty(),
              "F3p hold erases the entry (hold is never stored)");
        check(cmd_assign(f.w, reg, f.A, ua, null_entity) == corp_command_result::applied
                  && f.w.units.at(ua).front == null_entity,
              "F3q a null tile unassigns");
    }

    // -----------------------------------------------------------------------
    std::printf("\nF4 - hold: even slots, gaps refilled, the busy left alone\n");
    {
        fixture f; build(f);
        reanchor_fronts(f.w);
        std::vector<entity_id> us;
        for (int x : { 2, 6, 10 })
            us.push_back(add_unit(f, f.A, f.at(x, 0)));
        for (const entity_id u : us)
            (void)cmd_assign(f.w, reg, f.A, u, f.at(0, 2));
        step(f.w, reg, 8);
        const front& fr = nation_fronts(f.w, f.A).front();
        const std::vector<entity_id> s3 = expected_slots(fr, 3);
        bool at3 = true;
        for (std::size_t i = 0; i < 3; ++i)
            at3 = at3 && f.w.units.at(us[i]).position == s3[i] && f.w.units.at(us[i]).order.dest == null_entity;
        check(at3, "F4a three assigned units stand on slots 2, 6 and 10 of the 12-tile walk (evenly spaced)");

        f.w.units.erase(us[1]); // killed
        step(f.w, reg, 8);
        const std::vector<entity_id> s2 = expected_slots(fr, 2);
        check(f.w.units.at(us[0]).position == s2[0] && f.w.units.at(us[2]).position == s2[1],
              "F4b one killed: the two left re-space to slots 3 and 9 (the gap refilled)");

        f.w.units.at(us[0]).position = f.at(0, 0); // retreated, deep inside
        step(f.w, reg, 8);
        check(f.w.units.at(us[0]).position == s2[0], "F4c a retreated unit marches back to its slot");

        // In a battle: left alone.
        f.w.units.at(us[2]).position = f.at(9, 0);
        active_battle ab{};
        ab.attacker = f.A; ab.attacker_units = { us[2] };
        f.w.battles.push_back(ab);
        advance_fronts(f.w, reg);
        check(f.w.units.at(us[2]).order.dest == null_entity, "F4d a unit in a battle is given no order");
        f.w.battles.clear();
        // Refitting: left alone.
        unit_component& r = f.w.units.at(us[2]);
        r.refit_type = static_cast<uint16_t>(row_named("Levy Spear")); r.refit_days = 90;
        advance_fronts(f.w, reg);
        check(f.w.units.at(us[2]).order.dest == null_entity, "F4e a refitting unit is given no order");
        r.refit_type = k_no_refit; r.refit_days = 0;
        advance_fronts(f.w, reg);
        check(f.w.units.at(us[2]).order.dest == s2[1],
              "F4f free again, it is sent to its slot TILE (a legal march_unit; every march goes to a tile)");
        // Unassigned: never moved by a front.
        const entity_id loose = add_unit(f, f.A, f.at(4, 0));
        step(f.w, reg, 3);
        check(f.w.units.at(loose).position == f.at(4, 0) && f.w.units.at(loose).order.dest == null_entity,
              "F4g a unit nobody assigned is never moved");
    }

    // -----------------------------------------------------------------------
    std::printf("\nF5 - push: the weakest adjacent tile, only while hostile\n");
    {
        fixture f; build(f); feed(f); // BL-1707: a push needs fed ground
        reanchor_fronts(f.w);
        // B holds every tile of row 3 — the tiles with a hex side onto A's span —
        // with 30 men, save (4,3) with 10 and (1,3) with 20: (4,3) is the weakest,
        // and NOT the lowest id, so the pick is the rule's and not a tie-break's.
        for (int x = 0; x < W; ++x)
            (void)add_unit(f, f.B, f.at(x, 3), x == 4 ? 10 : x == 1 ? 20 : 30);
        std::vector<entity_id> us;
        for (int x : { 2, 6, 10 })
            us.push_back(add_unit(f, f.A, f.at(x, 0)));
        for (const entity_id u : us)
            (void)cmd_assign(f.w, reg, f.A, u, f.at(0, 2));
        const front fr = nation_fronts(f.w, f.A).front();
        int64_t want_def = 0;
        for (const auto& [id, u] : f.w.units)
            if (u.owner == f.B && u.position == f.at(4, 3))
                want_def += unit_strength(f.w, u);
        int64_t def = -1;
        check(front_push_target(f.w, fr, &def) == f.at(4, 3) && def == want_def && want_def > 0,
              "F5a the push target is B's weakest adjacent tile (4,3) (10 men), with its defence");
        step(f.w, reg, 2);
        bool held = true;
        for (const entity_id u : us)
            held = held && owner(f.w, f.w.units.at(u).position) == f.A;
        check(held && f.w.battles.empty(), "F5b while it holds, nobody enters B's ground and nothing is attacked");
        (void)declare_hostile(f.w, f.A, f.B);
        check(cmd_order(f.w, reg, f.A, fr.key, 1) == corp_command_result::applied, "F5c push applies once hostile");
        step(f.w, reg, 8);
        // Every row-3 tile is held, so marching onto the weakest is an ATTACK: the
        // march stops short and a battle opens over (4,3), A attacking B.
        bool attacked = false;
        for (const active_battle& b : f.w.battles)
            attacked = attacked || (b.tile == f.at(4, 3) && b.attacker == f.A && b.defender == f.B
                                    && !b.attacking_units.empty());
        bool none_in = true;
        for (const entity_id u : us)
            none_in = none_in && owner(f.w, f.w.units.at(u).position) == f.A;
        check(attacked && none_in,
              "F5d the push ATTACKS the weakest tile: a battle over (4,3), A on B, no A unit stepped onto B's ground");
        f.w.battles.clear(); // the fight is battle_engagement's; release the units
        (void)return_to_neutral(f.w, f.A, f.B);
        step(f.w, reg, 10);
        const std::vector<entity_id> s3 = expected_slots(fr, 3);
        bool back = true;
        for (std::size_t i = 0; i < 3; ++i) back = back && f.w.units.at(us[i]).position == s3[i];
        check(back && front_order_of(f.w, f.A, fr.key) == front_order::push,
              "F5e hostility ended: the stored push holds, and the units walk back to their slots");
    }
    {
        // EMPTY IS WEAKEST, and the tie goes to the tile nearest the unit's slot.
        // One unit: its slot is span[6]. B holds row 3 save two empty tiles — the one
        // straight below the slot, and one five columns on. Both are empty (equal
        // strength), so the nearer wins; the unit marches onto it with no fight and
        // holds what it took.
        fixture f; build(f); feed(f); // BL-1707: a push needs fed ground
        reanchor_fronts(f.w);
        const entity_id u = add_unit(f, f.A, f.at(5, 0));
        (void)cmd_assign(f.w, reg, f.A, u, f.at(0, 2));
        const front fr = nation_fronts(f.w, f.A).front();
        const entity_id slot = expected_slots(fr, 1)[0];
        const int sx = f.w.tiles.at(slot).grid_x;
        const int far_x = (sx + 5) % W;
        for (int x = 0; x < W; ++x)
            if (x != sx && x != far_x)
                (void)add_unit(f, f.B, f.at(x, 3), 30);
        (void)declare_hostile(f.w, f.A, f.B);
        (void)cmd_order(f.w, reg, f.A, fr.key, 1);
        step(f.w, reg, 10);
        check(f.w.units.at(u).position == f.at(sx, 3) && f.w.battles.empty(),
              "F5f an EMPTY tile is weakest: the unit marched onto the empty tile nearest its slot, with no fight");
        step(f.w, reg, 3);
        check(f.w.units.at(u).position == f.at(sx, 3) && f.w.units.at(u).order.dest == null_entity,
              "F5g ...and holds what it took (no further order while it stands on B's ground)");
    }

    // -----------------------------------------------------------------------
    std::printf("\nF6 - reanchor across a tile flip\n");
    {
        fixture f; build(f);
        (void)declare_hostile(f.w, f.A, f.B);
        reanchor_fronts(f.w);
        const entity_id u = add_unit(f, f.A, f.at(4, 0));
        (void)cmd_assign(f.w, reg, f.A, u, f.at(0, 2));
        (void)cmd_order(f.w, reg, f.A, f.at(0, 2), 1);
        f.w.set_tile_nation(f.at(5, 2), f.C);
        reanchor_fronts(f.w);
        check(f.w.units.at(u).front == f.at(0, 2) && front_order_of(f.w, f.A, f.at(0, 2)) == front_order::push,
              "F6a the ring cut once keeps its key (0,2): assignment and order unmoved");
        f.w.set_tile_nation(f.at(0, 2), f.C);
        reanchor_fronts(f.w);
        check(f.w.units.at(u).front == f.at(1, 2) && f.w.front_orders.size() == 1
                  && f.w.front_orders[0].key == f.at(1, 2),
              "F6b the key tile lost: both move to the NEAREST front toward the same neighbour, keyed (1,2)");
        const std::vector<front>& now = nation_fronts(f.w, f.A);
        check(front_named(now, f.w.units.at(u).front) != nullptr
                  && front_named(now, f.w.units.at(u).front)->neighbour == f.B,
              "F6c the new key names a live front toward B");
        for (int y = 3; y < H; ++y)
            for (int x = 0; x < W; ++x)
                f.w.set_tile_nation(f.at(x, y), f.A);
        reanchor_fronts(f.w);
        check(f.w.units.at(u).front == null_entity && f.w.front_orders.empty(),
              "F6d B gone from the map: no front toward B remains, assignment and order dropped");
    }
    {
        // F6e (cold review, 2026-10-27): keys are claimed across neighbours, so a
        // span changing size can hand a front's key tile to the front toward ANOTHER
        // neighbour. The assignment and the push must stay facing the neighbour
        // they were set against. C takes one B tile under row 2 (a two-tile front
        // toward C, claimed before B's twelve), then nearly all of row 3, so the
        // front toward B shrinks and claims the shared tile first.
        fixture f; build(f);
        f.w.set_tile_nation(f.at(0, 3), f.C);
        (void)declare_hostile(f.w, f.A, f.C);
        reanchor_fronts(f.w);
        const front* fc = front_toward(nation_fronts(f.w, f.A), f.C);
        const entity_id old_key = fc != nullptr ? fc->key : null_entity;
        const entity_id u = add_unit(f, f.A, f.at(4, 0));
        (void)cmd_assign(f.w, reg, f.A, u, old_key);
        (void)cmd_order(f.w, reg, f.A, old_key, 1);
        for (int x = 1; x < W - 1; ++x)
            f.w.set_tile_nation(f.at(x, 3), f.C);
        reanchor_fronts(f.w);
        const std::vector<front>& now = nation_fronts(f.w, f.A);
        const front* fb = front_toward(now, f.B);
        check(old_key != null_entity && fb != nullptr && fb->key == old_key,
              "F6e the scenario holds: the front toward B now owns the old key tile");
        const front* uf = front_named(now, f.w.units.at(u).front);
        check(uf != nullptr && uf->neighbour == f.C,
              "F6e the assignment still faces C, not the front that took its key");
        bool push_on_c = false, push_on_b = false;
        for (const front_order_entry& e : f.w.front_orders)
            if (e.nation == f.A && e.order == front_order::push)
                if (const front* of = front_named(now, e.key))
                    (of->neighbour == f.C ? push_on_c : push_on_b) = true;
        check(push_on_c && !push_on_b, "F6e the push still faces C; no push toward B was made");
    }

    // -----------------------------------------------------------------------
    // F9 (BL-1441, front edge cases). (1) A one-tile salient T of A's touching both
    // B and C, and nothing else of A's touching either: T is the whole span toward B
    // AND the whole span toward C, so only one of the two can be keyed by T. The
    // other must still be a front ("Every neighbour has fronts"). (2) A rival never
    // assigns a unit to a front it cannot reach.
    std::printf("\nF9 - edge cases: a span never unnamed; a rival assigns only reachable fronts\n");
    {
        fixture f; build(f);
        world& w = f.w;
        const entity_id T = f.at(5, 2);
        for (int x = 0; x < W; ++x)
            if (x != 5)
            {
                w.tiles.at(f.at(x, 2)).substrate = terrain_substrate::ocean;
                w.set_tile_nation(f.at(x, 2), null_entity);
            }
        // T's row-3 neighbours: the first goes to C, the rest stay B's.
        const grid_index g9(w);
        std::vector<entity_id> below;
        for (const entity_id n : g9.neighbours(w, T))
            if (w.tiles.at(n).grid_y == 3) below.push_back(n);
        std::sort(below.begin(), below.end());
        const entity_id c_tile = below.front();
        w.set_tile_nation(c_tile, f.C);
        const std::vector<front> fs = derive_fronts(w, f.A);
        const front* fb = front_toward(fs, f.B);
        const front* fc = front_toward(fs, f.C);
        const bool scenario = fb != nullptr && fc != nullptr && fb->span == std::vector<entity_id>{ T }
                           && fc->span == std::vector<entity_id>{ T };
        std::printf("  [info] A has %zu fronts; toward B %s, toward C %s\n", fs.size(),
                    fb ? "present" : "MISSING", fc ? "present" : "MISSING");
        check(fs.size() == 2 && scenario,
              "F9a the salient T is the whole span toward B AND toward C: both are fronts");
        const bool keys_ok = scenario && fb->key != fc->key
                          && (fb->key == T || fc->key == T)
                          && (fb->key == T ? owner(w, fc->key) == f.C : owner(w, fb->key) == f.B);
        check(keys_ok, "F9b one is keyed by T, the other by a tile of its neighbour's ground across T");
        if (scenario)
        {
            const front* across = fb->key == T ? fc : fb;
            const entity_id u = add_unit(f, f.A, f.at(5, 0));
            check(cmd_assign(w, reg, f.A, u, across->key) == corp_command_result::applied
                      && w.units.at(u).front == across->key,
                  "F9c assign_front by the across key reaches that front, and stores its key");
            reanchor_fronts(w);
            step(w, reg, 6);
            check(w.units.at(u).front == across->key && w.units.at(u).position == T,
                  "F9d the unit holds the span's one tile, T; the assignment survives re-anchoring");
        }
    }
    {
        fixture f; build(f);
        world& w = f.w;
        w.player_entity = f.C; // A is a rival
        // A second body: one tile, A's, holding one A unit. No march leaves a body.
        const entity_id isle = w.create_entity();
        body_component bc{};
        bc.name = "Isle"; bc.type = body_type::planet; bc.grid_width = 1; bc.grid_height = 1;
        w.bodies[isle] = bc;
        const entity_id it = w.create_entity();
        tile_component tc{};
        tc.body = isle; tc.grid_x = 0; tc.grid_y = 0;
        tc.substrate = terrain_substrate::rocky; tc.landform = terrain_landform::plains;
        w.tiles[it] = tc;
        w.set_tile_nation(it, f.A);
        const entity_id stranded = add_unit(f, f.A, it);
        const entity_id home     = add_unit(f, f.A, f.at(5, 0));
        reanchor_fronts(w);
        check(!front_reachable(w, reg, stranded, nation_fronts(w, f.A).front())
                  && front_reachable(w, reg, home, nation_fronts(w, f.A).front()),
              "F9e front_reachable: the unit on the other body reaches no front; the one at home does");
        world twin = w;
        corp_ai_params p; p.cadence_k = 1;
        economy_report r1, r2;
        run_corp_strategic_step(w, reg, r1, k_live_front_tick, p);
        run_corp_strategic_step(twin, reg, r2, k_live_front_tick, p);
        check(w.units.at(stranded).front == null_entity && w.units.at(home).front != null_entity
                  && w.state_hash(2) == twin.state_hash(2),
              "F9f the rival assigns its home unit, never the stranded one (no refused march to re-issue); twins agree");
    }

    // F9g-F9j (BL-1441 fix round): a front NEVER ISSUES A MARCH THE GAME REFUSES, for
    // any unit (the player's too), at any slot - not just a lone unit's. Each case is a
    // two-unit front whose SECOND slot is refused; unit 2 carries a standing order
    // first, so "stands where it is" is observable: fixed, the order is halted and no
    // march_unit is refused; unfixed, a refused march every day while the old order
    // walks on.
    const auto two_unit_case = [&](fixture& f, const char* label, int u2x, int u2dest_x, const std::function<void(fixture&, entity_id)>& block) {
        world& w = f.w;
        const entity_id u1 = add_unit(f, f.A, f.at(2, 0));
        const entity_id u2 = add_unit(f, f.A, f.at(u2x, 0));
        reanchor_fronts(w);
        const front* fr = front_toward(nation_fronts(w, f.A), f.B);
        if (fr == nullptr) { check(false, std::string(label) + ": the front exists"); return; }
        const front fcopy = *fr;
        const std::vector<entity_id> slots = expected_slots(fcopy, 2);
        block(f, slots[1]);
        // Unit 2's standing order, to a tile in row 0 (never the slot, never blocked).
        corp_command go; go.corp = f.A; go.as_nation = f.A; go.verb = corp_verb::march_unit;
        go.subject = u2; go.tile = f.at(u2dest_x, 0);
        const bool ordered = apply_corp_command(w, reg, go) == corp_command_result::applied;
        const corp_command_result probe =
            march_check(w, f.A, u2, slots[1], null_entity, nullptr, &reg.military());
        (void)cmd_assign(w, reg, f.A, u1, fcopy.key);
        (void)cmd_assign(w, reg, f.A, u2, fcopy.key);
        int refused = 0, applied = 0;
        for (int d = 0; d < 4; ++d)
        {
            const front_step fs = advance_fronts(w, reg);
            refused += fs.marches_refused;
            applied += fs.marches_applied;
            (void)run_unit_march(w, reg);
            reanchor_fronts(w);
        }
        const tile_component& st = w.tiles.at(slots[1]);
        std::printf("  [info] %s: slot 2 at (%d,%d); march_check onto it %d; unit 2 ordered %d; 4 days: %d marches "
                    "applied, %d refused; unit 2 order %s\n", label, st.grid_x, st.grid_y, static_cast<int>(probe),
                    ordered ? 1 : 0, applied, refused,
                    w.units.at(u2).order.dest == null_entity ? "halted" : "standing");
        check(ordered && probe == corp_command_result::rejected_invalid,
              std::string(label) + ": the scenario holds - unit 2's slot is refused (rejected_invalid)");
        check(refused == 0 && w.units.at(u2).order.dest == null_entity,
              std::string(label) + ": no refused march is issued; unit 2 stands where it is, its order halted");
        check(w.units.at(u1).order.dest == slots[0] || w.units.at(u1).position == slots[0],
              std::string(label) + ": unit 1 still takes its own (reachable) slot");
    };
    {
        // SAME BODY, ANOTHER LANDMASS (BL-1466; MILITARY.md § Domains and traversal).
        // Columns 0 and 6 become ocean from pole to pole, splitting the cylinder into two
        // landmasses. A land unit west of column 6 is asked to march to (9,2), east of it.
        // A land class crosses coastal water only where owned and never open ocean, and
        // the march's PATH is solved around every tile the class may not stand on - not
        // only its destination - so the march is refused, with no path. (Before the fix
        // `march_check` accepted it: an 8-tile path with one water tile.) A march on the
        // unit's own landmass still applies, its path dry.
        fixture f; build(f);
        for (int y = 0; y < H; ++y)
            for (const int x : { 0, 6 })
                f.w.tiles.at(f.at(x, y)).substrate = terrain_substrate::ocean;
        const entity_id u = add_unit(f, f.A, f.at(4, 0));
        std::vector<entity_id> path;
        const corp_command_result r =
            march_check(f.w, f.A, u, f.at(9, 2), null_entity, &path, &reg.military());
        std::size_t wet = 0;
        for (const entity_id t : path) wet += is_water(f.w.tiles.at(t).substrate) ? 1 : 0;
        std::printf("  [info] F9g other landmass: march (4,0) -> (9,2) across the ocean column: "
                    "march_check %d, path %zu tiles, %zu of them water\n", static_cast<int>(r), path.size(), wet);
        check(r == corp_command_result::rejected_invalid && path.empty(),
              "F9g a land unit's march across an open-ocean column is refused (rejected_invalid), no path");
        std::vector<entity_id> dry;
        const corp_command_result r2 =
            march_check(f.w, f.A, u, f.at(2, 2), null_entity, &dry, &reg.military());
        std::size_t dry_wet = 0;
        for (const entity_id t : dry) dry_wet += is_water(f.w.tiles.at(t).substrate) ? 1 : 0;
        check(r2 == corp_command_result::applied && dry.size() >= 2 && dry_wet == 0,
              "F9g a march on the unit's own landmass still applies, its path crossing no water");
    }
    {
        // F9k-F9n (MILITARY.md § Domains and traversal; Ben, 2026-11-09): A LAND UNIT
        // MARCHES ON LAND. Column 0 is ocean pole to pole (no way round the cylinder) and
        // column 6 is a strait: rows 0-2 the test's water, rows 3-5 ocean. A land unit at
        // (4,1) marches to (9,1); the strait is the only crossing. Whoever owns the water,
        // a land class may not cross it; only a road does. Ownership is not read at all.
        enum class strait { own_coast, foreign_coast, own_ocean, foreign_bridge };
        const auto strait_case = [&](strait kind, std::size_t& wet_out, bool hostile_bridge = false) {
            fixture f; build(f);
            for (int y = 0; y < H; ++y)
                f.w.tiles.at(f.at(0, y)).substrate = terrain_substrate::ocean;
            for (int y = 3; y < H; ++y)
                f.w.tiles.at(f.at(6, y)).substrate = terrain_substrate::ocean;
            for (int y = 0; y < 3; ++y)
            {
                tile_component& t = f.w.tiles.at(f.at(6, y));
                t.substrate = (kind == strait::own_ocean) ? terrain_substrate::ocean : terrain_substrate::coast;
                if (kind == strait::foreign_coast || kind == strait::foreign_bridge)
                    f.w.set_tile_nation(f.at(6, y), f.C);
                if (kind == strait::foreign_bridge && hostile_bridge)
                    (void)declare_hostile(f.w, f.A, f.C);
                if (kind == strait::foreign_bridge)
                    t.road_edges = road_edges_on_every_side(1);
            }
            const entity_id u = add_unit(f, f.A, f.at(4, 1));
            std::vector<entity_id> path;
            const corp_command_result r =
                march_check(f.w, f.A, u, f.at(9, 1), null_entity, &path, &reg.military());
            wet_out = 0;
            for (const entity_id t : path) wet_out += is_water(f.w.tiles.at(t).substrate) ? 1 : 0;
            return r;
        };
        std::size_t wet = 0;
        const corp_command_result own = strait_case(strait::own_coast, wet);
        std::printf("  [info] F9k own strait: march_check %d, %zu water tile(s) on the path\n", static_cast<int>(own), wet);
        // A LAND UNIT MARCHES ON LAND (Ben, 2026-11-09): this row said the opposite, on the
        // owned-coast ruling that ruling overturned.
        check(own == corp_command_result::rejected_invalid && wet == 0,
              "F9k a land unit's march across its OWN nation's coastal strait is refused (rejected_invalid), no path");
        const corp_command_result foreign = strait_case(strait::foreign_coast, wet);
        check(foreign == corp_command_result::rejected_invalid,
              "F9l a march across ANOTHER nation's coastal water is refused (rejected_invalid)");
        const corp_command_result ocean = strait_case(strait::own_ocean, wet);
        check(ocean == corp_command_result::rejected_invalid,
              "F9m a march across open ocean is refused, whoever's tiles they are");
        // The bridge is C's: open to an enemy, shut to a stranger (Ben, 2026-12-22).
        check(strait_case(strait::foreign_bridge, wet) == corp_command_result::rejected_border,
              "F9o the only way is a stranger's bridge: the march is refused rejected_border");
        const corp_command_result bridge = strait_case(strait::foreign_bridge, wet, true);
        std::printf("  [info] F9n bridged foreign strait: march_check %d, %zu water tile(s) on the path\n", static_cast<int>(bridge), wet);
        check(bridge == corp_command_result::applied && wet > 0,
              "F9n a roaded crossing (a bridge is a road) over another nation's coastal water is crossed as land");
    }
    {
        // F9p-F9r (MILITARY.md § Marching; Ben, 2026-12-22): A MARCH GOES ROUND ANOTHER
        // NATION'S LAND. Column 0 is ocean; C holds (6,0)-(6,1), so A's way from (4,0) to
        // (9,0) is round through (6,2). With C holding (6,2) too, only B's ground is left.
        const auto run = [&](int c_rows, int stance, bool onto_c, std::size_t& strange, int& len) {
            fixture f; build(f);
            for (int y = 0; y < H; ++y)
                f.w.tiles.at(f.at(0, y)).substrate = terrain_substrate::ocean;
            for (int y = 0; y < c_rows; ++y)
                f.w.set_tile_nation(f.at(6, y), f.C);
            if (stance == 1) (void)declare_hostile(f.w, f.A, f.C);
            const entity_id u = add_unit(f, f.A, f.at(4, 0));
            std::vector<entity_id> path;
            const corp_command_result r = march_check(f.w, f.A, u, onto_c ? f.at(6, 0) : f.at(9, 0),
                                                      null_entity, &path, &reg.military());
            strange = 0;
            for (const entity_id t : path) strange += f.w.tile_controller(t) != f.A ? 1 : 0;
            len = static_cast<int>(path.size());
            return r;
        };
        std::size_t strange = 0; int len = 0;
        const corp_command_result round = run(2, 0, false, strange, len);
        check(round == corp_command_result::applied && strange == 0,
              "F9p a march goes round a stranger's land, on its own ground all the way");
        check(run(3, 0, false, strange, len) == corp_command_result::rejected_border && len == 0,
              "F9q with no way round, the march is refused rejected_border");
        const corp_command_result war = run(3, 1, false, strange, len);
        check(war == corp_command_result::applied && strange > 0,
              "F9r a nation it is hostile to is marched through");
        check(run(3, 0, true, strange, len) == corp_command_result::applied,
              "F9s a march ordered onto a stranger's own ground is still taken");
    }
    {
        // SAME LANDMASS, A RINGED SLOT: every neighbour of slot 2 holds a stack of C's
        // (not hostile to A), and a march path never crosses a foreign-held tile.
        fixture f; build(f);
        two_unit_case(f, "F9h ringed slot", 8, 9, [&](fixture& ff, entity_id slot) {
            const grid_index gi(ff.w);
            for (const entity_id n : gi.neighbours(ff.w, slot))
                (void)add_unit(ff, ff.C, n);
        });
    }

    // -----------------------------------------------------------------------
    std::printf("\nF7 - the save\n");
    {
        fixture f; build(f);
        (void)declare_hostile(f.w, f.A, f.B);
        reanchor_fronts(f.w);
        const entity_id u1 = add_unit(f, f.A, f.at(2, 0));
        const entity_id u2 = add_unit(f, f.A, f.at(8, 0));
        (void)add_unit(f, f.A, f.at(5, 0)); // unassigned
        (void)cmd_assign(f.w, reg, f.A, u1, f.at(0, 2));
        (void)cmd_assign(f.w, reg, f.A, u2, f.at(0, 2));
        (void)cmd_order(f.w, reg, f.A, f.at(0, 2), 1);
        const std::string bytes = to_bytes(f.w);
        world back;
        const bool ok = from_bytes(bytes, back);
        check(ok && back.units.at(u1).front == f.at(0, 2) && back.units.at(u2).front == f.at(0, 2)
                  && back.front_orders.size() == 1 && back.front_orders[0].order == front_order::push
                  && back.state_hash(5) == f.w.state_hash(5) && to_bytes(back) == bytes,
              "F7a assignments and the push round-trip by value (hash and bytes equal)");
        check(!back.fronts_cache.built, "F7b the front cache is not in the stream (a load rebuilds it)");

        std::string v61;
        {
            std::ostringstream o(std::ios::binary);
            write_world_snapshot_pre_fronts(f.w, o);
            v61 = o.str();
        }
        uint32_t stamped = 0;
        std::memcpy(&stamped, &v61[4], sizeof stamped);
        world old;
        bool none = from_bytes(v61, old) && stamped == k_world_save_version_pre_fronts && old.front_orders.empty();
        for (const auto& [id, uu] : old.units) none = none && uu.front == null_entity;
        // BL-1434 (v64): today's stream ends with the designs section, three empty counts (12 bytes).
        // BL-1449 (v65): and then the air section, six empty counts (24 bytes).
        // BL-1452 (v66): and then the carried-supplies section, one empty count (4 bytes).
        // BL-1453 (v67): and then the battle-carry section.
        check(none && v61.size() == bytes.size() - world_save_kit_goods_bytes(f.w) /* BL-1422 */ - (4 + 2 * 8 + 4 + 9) - 4 - 12 - 24 - 4
                                     - world_save_battle_carry_section_bytes(f.w)
                                     - world_save_alarm_section_bytes(f.w) // BL-1432 (v68)
                                     - world_save_war_section_bytes(f.w) // BL-1459 (v69)
                                     - world_save_embargo_section_bytes(f.w) - world_save_gen_capital_section_bytes(f.w) // BL-1418 (v70)
                                     - world_save_recruits_section_bytes(f.w) - world_save_sea_recruits_section_bytes(f.w) - world_save_refusals_section_bytes(f.w) /* BL-1480 (v75) */ - world_save_contributors_section_bytes(f.w) /* BL-1470 (v77) */ - world_save_occupation_section_bytes(f.w) /* BL-1502 (v78) */ - world_save_defend_section_bytes(f.w) - world_save_research_books_section_bytes(f.w) - world_save_ships_section_bytes(f.w) - world_save_growth_carry_section_bytes(f.w) - world_save_ended_section_bytes(f.w) - world_save_missile_section_bytes(f.w) - world_save_space_tail_bytes_after(80, f.w) /* the space merge: every space-line section */ /* BL-1431 (v89) */ /* BL-1504 (v79), last */,
              "F7c a v61 stream (the section's 33 bytes, v63's 4-byte stack count and v64's 12-byte designs section shorter) reads as no fronts");

        // A row naming nothing: the first assignment's key -> a ghost tile.
        std::string bad = bytes;
        const std::size_t tail = 4 + 12 + 24 + 4 // v63's attacking-stack section (a zero battle count), v64's empty designs section, v65's empty air section, v66's empty supplies section
                               + world_save_battle_carry_section_bytes(f.w) // BL-1453: v67's battle carry
                               + world_save_alarm_section_bytes(f.w)       // BL-1432: v68's Alarm, last
                               + world_save_war_section_bytes(f.w)          // BL-1459: v69's wars
                               + world_save_embargo_section_bytes(f.w) + world_save_gen_capital_section_bytes(f.w)     // BL-1418: v70's embargoes
                               + world_save_recruits_section_bytes(f.w) + world_save_sea_recruits_section_bytes(f.w) + world_save_refusals_section_bytes(f.w) /* BL-1480 (v75) */ + world_save_contributors_section_bytes(f.w) /* BL-1470 (v77) */ + world_save_occupation_section_bytes(f.w) /* BL-1502 (v78) */ + world_save_defend_section_bytes(f.w) + world_save_research_books_section_bytes(f.w) + world_save_ships_section_bytes(f.w) + world_save_growth_carry_section_bytes(f.w) + world_save_ended_section_bytes(f.w) + world_save_missile_section_bytes(f.w) + world_save_space_tail_bytes_after(80, f.w) /* the space merge: every space-line section */ /* BL-1431 (v89) */ /* BL-1504 (v79), last */;
        const std::size_t key0 = bytes.size() - tail - (4 + 9) - 2 * 8 + 4;
        const entity_id ghost = 0x7FFFFFF0u;
        std::memcpy(&bad[key0], &ghost, sizeof ghost);
        world s1;
        check(!from_bytes(bad, s1) && s1.units.empty(), "F7d an assignment naming no tile is REFUSED, destination untouched");
        // An order naming a nation that is not in the stream.
        std::string bad2 = bytes;
        std::memcpy(&bad2[bytes.size() - tail - 9], &ghost, sizeof ghost);
        world s2;
        check(!from_bytes(bad2, s2) && s2.units.empty(), "F7e an order naming no nation is REFUSED, destination untouched");
        // A stored hold (never written) is refused.
        std::string bad3 = bytes;
        bad3[bytes.size() - tail - 1] = 0;
        world s3;
        check(!from_bytes(bad3, s3) && s3.units.empty(), "F7f a stored HOLD is REFUSED (hold is never stored)");
    }

    // -----------------------------------------------------------------------
    std::printf("\nF1 - derivation on a generated world\n");
    world w = make_hard_coded_world(no_prehistory());
    init_survey_states(w);
    (void)fold_to_ground(w);
    const grid_index g(w);
    {
        // The border, independently: (nation, neighbour) -> its border tiles.
        std::map<std::pair<entity_id, entity_id>, std::set<entity_id>> border;
        std::vector<entity_id> owned;
        for (const auto& [t, n] : w.tile_to_nation) owned.push_back(t);
        std::sort(owned.begin(), owned.end());
        for (const entity_id t : owned)
            for (const entity_id n : g.neighbours(w, t))
            {
                // A front fits land tiles only, bridges excepted, on both sides of the
                // line (Ben, 2026-11-09).
                const tile_component& own_tile = w.tiles.at(t);
                if (is_water(own_tile.substrate) && !tile_has_road(own_tile))
                    continue;
                const tile_component& across_tile = w.tiles.at(n);
                if (is_water(across_tile.substrate) && !tile_has_road(across_tile))
                    continue;
                const entity_id a = owner(w, t), b = owner(w, n);
                if (a != null_entity && b != null_entity && a != b) border[{ a, b }].insert(t);
            }

        auto t0 = std::chrono::steady_clock::now();
        const auto all = derive_all_fronts(w);
        const double cold_ms = ms_since(t0);
        std::size_t nf = 0, ntiles = 0;
        for (const auto& [n, fs] : all) { nf += fs.size(); for (const front& f : fs) ntiles += f.span.size(); }
        std::set<entity_id> bordered;
        for (const auto& [k, s] : border) bordered.insert(k.first);
        std::printf("  [info] %zu nations with a land border, %zu with fronts; %zu fronts over %zu span tiles\n",
                    bordered.size(), all.size(), nf, ntiles);
        check(!all.empty() && all.size() == bordered.size(),
              "F1a every nation with a land border has fronts, and only those");

        bool owned_ok = true, borders_ok = true, conn_ok = true, keys_ok = true, order_ok = true;
        std::size_t uncovered = 0, covered = 0, steps = 0, adj_steps = 0;
        for (const auto& [n, fs] : all)
        {
            std::set<entity_id> keys;
            std::map<entity_id, std::set<entity_id>> seen; // neighbour -> span tiles
            for (std::size_t i = 0; i < fs.size(); ++i)
            {
                const front& f = fs[i];
                if (i > 0 && !(fs[i - 1].neighbour < f.neighbour
                               || (fs[i - 1].neighbour == f.neighbour && fs[i - 1].key < f.key)))
                    order_ok = false;
                // BL-1441: a key lies in its span, or (a span every tile of which an
                // earlier span claimed) on the neighbour's ground with a side onto it.
                bool key_across = false;
                if (owner(w, f.key) == f.neighbour)
                    for (const entity_id t : f.span) key_across = key_across || adjacent(w, g, t, f.key);
                keys_ok = keys_ok && f.nation == n && keys.insert(f.key).second
                       && (std::find(f.span.begin(), f.span.end(), f.key) != f.span.end() || key_across);
                for (const entity_id t : f.span)
                {
                    owned_ok = owned_ok && owner(w, t) == n;
                    bool touches = false;
                    for (const entity_id x : g.neighbours(w, t)) touches = touches || owner(w, x) == f.neighbour;
                    borders_ok = borders_ok && touches;
                    if (!seen[f.neighbour].insert(t).second) conn_ok = false; // two spans share a tile
                }
                conn_ok = conn_ok && connected(w, g, f.span);
                for (std::size_t k = 0; k + 1 < f.span.size(); ++k)
                {
                    ++steps;
                    adj_steps += adjacent(w, g, f.span[k], f.span[k + 1]) ? 1 : 0;
                }
            }
            for (const auto& [k, s] : border)
                if (k.first == n)
                    for (const entity_id t : s)
                        (seen[k.second].count(t) ? covered : uncovered) += 1;
        }
        check(owned_ok, "F1b every span tile is the nation's own");
        check(borders_ok, "F1c every span tile has a hex side onto the neighbour");
        check(conn_ok, "F1d every span is contiguous, and no two spans toward one neighbour share a tile");
        check(keys_ok, "F1e keys are unique per nation and each lies in its span (or across it, BL-1441)");
        check(order_ok, "F1f fronts are ordered by (neighbour, key)");
        std::printf("  [info] border tiles covered %zu, uncovered %zu (a span named across the border still covers its tiles; "
                    "a gap here is a span with no key)\n", covered, uncovered);
        check(uncovered == 0, "F1g every border tile lies in a front toward each neighbour it touches");
        std::printf("  [info] walk steps between adjacent tiles: %zu / %zu (%.1f%%; a span two tiles thick "
                    "steps sideways)\n", adj_steps, steps, steps ? 100.0 * adj_steps / steps : 100.0);

        const auto again = derive_all_fronts(w);
        bool per = true;
        for (const auto& [n, fs] : all) per = per && same_fronts(fs, derive_fronts(w, n));
        const world copy = w;
        check(same_all(all, again) && per && same_all(all, derive_all_fronts(copy)),
              "F1h deterministic: twice, per nation, and on a copy of the world, the same fronts");

        // Cost.
        t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 5; ++i) (void)derive_all_fronts(w);
        const double warm_ms = ms_since(t0) / 5.0;
        reanchor_fronts(w); // builds the cache
        t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 100; ++i) reanchor_fronts(w);
        const double fresh_us = ms_since(t0) * 10.0;
        std::printf("  [cost] derive_all_fronts: %.1f ms cold, %.1f ms warm raster; a current re-anchor "
                    "(no territory change): %.1f us\n", cold_ms, warm_ms, fresh_us);
    }

    // -----------------------------------------------------------------------
    std::printf("\nF8 - rival nations use fronts\n");
    {
        const entity_id player = player_nation(w);
        std::size_t units_total = 0;
        for (const auto& [id, u] : w.units) units_total += 1;
        std::printf("  [info] %zu units in the world; the player's nation %u\n", units_total,
                    static_cast<unsigned>(player));
        world wa = w, wb = w;
        corp_ai_params p; p.cadence_k = 1;
        {
            economy_report ra, rb;
            run_corp_strategic_step(wa, reg, ra, k_live_front_tick, p); // a live tick: the settle scores no fronts (BL-1452)
            run_corp_strategic_step(wb, reg, rb, k_live_front_tick, p); // a live tick: the settle scores no fronts (BL-1452)
        }
        std::size_t assigned = 0;
        bool own_only = true, never_player = true, capital_home = true;
        for (const auto& [id, u] : wa.units)
        {
            if (u.front == null_entity) continue;
            ++assigned;
            const std::vector<front> fs = current_fronts(wa, u.owner);
            const front* f = front_named(fs, u.front);
            own_only = own_only && f != nullptr && f->key == u.front && f->nation == u.owner;
            never_player = never_player && u.owner != player;
            const auto nit = wa.nations.find(u.owner);
            if (nit != wa.nations.end() && nit->second.capital_tile != null_entity
                && w.units.count(id) != 0)
                capital_home = capital_home
                    && wa.provinces.province_of(w.units.at(id).position)
                           != wa.provinces.province_of(nit->second.capital_tile);
        }
        for (const front_order_entry& e : wa.front_orders) never_player = never_player && e.nation != player;
        std::printf("  [info] after one evaluation: %zu units assigned, %zu fronts set to push\n",
                    assigned, wa.front_orders.size());
        check(assigned > 0, "F8a rivals assign units to fronts");
        check(own_only, "F8b every assignment is a unit's own nation's front, named by its key");
        check(never_player, "F8c the player's nation is never assigned or ordered (seated session)");
        check(capital_home, "F8d no unit standing in its nation's capital province is assigned");
        check(wa.state_hash(1) == wb.state_hash(1), "F8e the rival scoring is deterministic (twins hash alike)");
        {
            // BL-1452 (Ben, 2026-10-29): no unit is assigned to a front by default - a
            // settle tick (econ 0..11, under spectate) scores no fronts at all.
            world ws = w;
            corp_ai_params sp = p; sp.spectating = true;
            economy_report rs;
            run_corp_strategic_step(ws, reg, rs, 1, sp);
            std::size_t settle_assigned = 0;
            for (const auto& [id, u] : ws.units) settle_assigned += u.front != null_entity ? 1 : 0;
            check(settle_assigned == 0 && ws.front_orders.empty(),
                  "F8h a settle tick, spectating, assigns no unit to a front and sets no front order");
        }

        // Ticks: twins agree, and a mid-run save/load replays as the original.
        world wc = wa;
        const auto t0 = std::chrono::steady_clock::now();
        for (int t = 2; t <= 3; ++t)
        {
            wa.current_day_tick = wa.current_econ_tick = t; (void)run_economy_step(wa, reg);
            wc.current_day_tick = wc.current_econ_tick = t; (void)run_economy_step(wc, reg);
        }
        const double tick_ms = ms_since(t0) / 4.0;
        world wl;
        const bool loaded = from_bytes(to_bytes(wa), wl);
        for (int t = 4; t <= 6; ++t)
        {
            wa.current_day_tick = wa.current_econ_tick = t; (void)run_economy_step(wa, reg);
            wl.current_day_tick = wl.current_econ_tick = t; (void)run_economy_step(wl, reg);
            wc.current_day_tick = wc.current_econ_tick = t; (void)run_economy_step(wc, reg);
        }
        check(wa.state_hash(6) == wc.state_hash(6), "F8f five economy ticks: the twins hash alike");
        check(loaded && wa.state_hash(6) == wl.state_hash(6),
              "F8g saved and loaded at tick 3, the world replays ticks 4-6 to the same hash");
        std::size_t moving = 0, still_assigned = 0;
        for (const auto& [id, u] : wa.units)
            if (u.front != null_entity) { ++still_assigned; moving += u.order.dest != null_entity ? 1 : 0; }
        std::printf("  [info] at tick 6: %zu assigned, %zu of them marching; one economy tick %.0f ms\n",
                    still_assigned, moving, tick_ms);
        // The front step's own cost on this world.
        const auto t1 = std::chrono::steady_clock::now();
        for (int i = 0; i < 20; ++i) advance_fronts(wa, reg);
        std::printf("  [cost] advance_fronts on the generated world: %.2f ms a call\n", ms_since(t1) / 20.0);
    }

    std::printf("\nF8 - a rival's hold or push (the cylinder, C seated)\n");
    for (const int b_men : { 10, 200 })
    {
        fixture f; build(f); feed(f); // BL-1707: a push needs fed ground
        f.w.player_entity = f.C; // A and B are rivals
        (void)declare_hostile(f.w, f.A, f.B);
        // B stands on every tile of row 3 (the tiles with a side onto the span), so
        // the push target is a held tile: (4,3) with b_men, the rest with 200.
        for (int x = 0; x < W; ++x)
            (void)add_unit(f, f.B, f.at(x, 3), x == 4 ? b_men : 200);
        std::vector<entity_id> us;
        for (int x : { 2, 6, 10 })
            us.push_back(add_unit(f, f.A, f.at(x, 0)));
        const entity_id c_unit = add_unit(f, f.C, f.at(0, 0)); // the seat's, on A's ground
        reanchor_fronts(f.w);
        world twin = f.w;
        corp_ai_params p; p.cadence_k = 1;
        economy_report r1, r2;
        run_corp_strategic_step(f.w, reg, r1, k_live_front_tick, p); // a live tick: the settle scores no fronts (BL-1452)
        run_corp_strategic_step(twin, reg, r2, k_live_front_tick, p); // a live tick: the settle scores no fronts (BL-1452)
        const entity_id key = f.at(0, 2);
        bool all_a = true;
        for (const entity_id u : us) all_a = all_a && f.w.units.at(u).front == key;
        const bool want_push = b_men == 10; // 3 x 40 men against 10: past 3:2; against 200: not
        char what[200];
        std::snprintf(what, sizeof what,
                      "F8%s weakest tile %d men: A assigns its three units and sets %s; the seat's unit untouched; twins agree",
                      want_push ? "h" : "i", b_men, want_push ? "PUSH" : "HOLD");
        check(all_a && front_order_of(f.w, f.A, key) == (want_push ? front_order::push : front_order::hold)
                  && f.w.units.at(c_unit).front == null_entity && f.w.state_hash(2) == twin.state_hash(2),
              what);
    }

    // F16 - A RIVAL PUSHES IN WAVES (Ben, 2026-11-27; AI_OPPONENT.md § 11, the fronts grant):
    // F8h's front, which pushes when fresh. A line worn to 300 does not START a push; a
    // push already stored keeps going at 600 and stops at 300.
    std::printf("\nF16 - a rival pushes in waves: rested to start, worn to stop\n");
    {
        const auto run = [&](int readiness, bool stored_push) {
            fixture f; build(f); feed(f);
            f.w.player_entity = f.C;
            (void)declare_hostile(f.w, f.A, f.B);
            for (int x = 0; x < W; ++x)
                (void)add_unit(f, f.B, f.at(x, 3), x == 4 ? 10 : 200);
            std::vector<entity_id> us;
            for (int x : { 2, 6, 10 })
                us.push_back(add_unit(f, f.A, f.at(x, 0)));
            for (const entity_id u : us)
                f.w.units.at(u).readiness_permille = readiness;
            reanchor_fronts(f.w);
            const entity_id key = f.at(0, 2);
            if (stored_push)
            {
                for (const entity_id u : us) (void)cmd_assign(f.w, reg, f.A, u, key);
                (void)cmd_order(f.w, reg, f.A, key, 1);
            }
            corp_ai_params p; p.cadence_k = 1;
            economy_report r;
            rival_march_tally tally;
            rival_march_tally_sink() = &tally;
            run_corp_strategic_step(f.w, reg, r, k_live_front_tick, p);
            rival_march_tally_sink() = nullptr;
            return std::make_pair(front_order_of(f.w, f.A, key), tally.wave_rest);
        };
        const auto [fresh, fresh_rest]       = run(1000, false);
        const auto [worn, worn_rest]         = run(300, false);
        const auto [keep, keep_rest]         = run(600, true);
        const auto [spent, spent_rest]       = run(300, true);
        std::printf("        fresh %s, worn %s (rests %lld); pushing at 600 %s, at 300 %s (rests %lld)\n",
                    fresh == front_order::push ? "PUSH" : "HOLD", worn == front_order::push ? "PUSH" : "HOLD",
                    worn_rest, keep == front_order::push ? "PUSH" : "HOLD",
                    spent == front_order::push ? "PUSH" : "HOLD", spent_rest);
        check(fresh == front_order::push && fresh_rest == 0, "F16a a rested line pushes (F8h's front)");
        check(worn == front_order::hold && worn_rest > 0, "F16b a line worn to 300 does not start a push: it rests");
        check(keep == front_order::push && keep_rest == 0, "F16c a push under way keeps going at 600");
        check(spent == front_order::hold && spent_rest > 0, "F16d ...and stops once the line is worn under 400");
    }

    // -----------------------------------------------------------------------
    // F10 - BL-1503 (MILITARY.md § Fronts, Slots): a land unit on hold never takes a
    // water slot, bridges excepted. Ben, 2026-11-09: a front fits land tiles only, at the
    // span's own construction, and a land unit marches on land, its own shore included.
    std::printf("\nF10 - fronts fit land, land units march on it\n");
    {
        // Row 2 is A's border with B. Make it A's OWN shore water, save column 7 (land).
        // The span is that one land tile.
        fixture f; build(f);
        for (int x = 0; x < W; ++x)
            if (x != 7)
                f.w.tiles.at(f.at(x, 2)).substrate = terrain_substrate::coast;
        ++f.w.territory_generation; // a fixture's substrate edit: the cache keys on this
        reanchor_fronts(f.w);
        check(nation_fronts(f.w, f.A).size() == 1 && nation_fronts(f.w, f.A).front().span.size() == 1
                  && nation_fronts(f.w, f.A).front().span[0] == f.at(7, 2),
              "F10a0 the span holds the land tile and no shore water");
        const entity_id u = add_unit(f, f.A, f.at(7, 0));
        (void)cmd_assign(f.w, reg, f.A, u, f.at(7, 2));
        step(f.w, reg, 12);
        check(f.w.units.at(u).position == f.at(7, 2),
              "F10a one land tile on a shore span: the unit takes it, not the water slot in the middle");
        const entity_id v = add_unit(f, f.A, f.at(3, 0));
        corp_command m; m.corp = f.A; m.as_nation = f.A; m.verb = corp_verb::march_unit;
        m.subject = v; m.tile = f.at(3, 2);
        check(apply_corp_command(f.w, reg, m) == corp_command_result::rejected_invalid
                  && f.w.units.at(v).order.dest == null_entity,
              "F10b a land unit's march onto its own shore is refused (rejected_invalid), no order");
        // A unit already standing on water (an old save) walks off onto land; a march to
        // the next water tile is refused, whatever it stands on.
        const entity_id wet = add_unit(f, f.A, f.at(3, 2));
        m.subject = wet; m.tile = f.at(4, 2);
        check(apply_corp_command(f.w, reg, m) == corp_command_result::rejected_invalid,
              "F10b2 a land unit standing on water may not march to another water tile");
        m.tile = f.at(3, 1);
        check(apply_corp_command(f.w, reg, m) == corp_command_result::applied,
              "F10b3 a land unit standing on water may march off it onto land");
    }
    {
        // ALL WATER: the border is not a front at all, and no assignment can name it.
        fixture f; build(f);
        for (int x = 0; x < W; ++x)
            f.w.tiles.at(f.at(x, 2)).substrate = terrain_substrate::coast;
        ++f.w.territory_generation;
        reanchor_fronts(f.w);
        const entity_id u = add_unit(f, f.A, f.at(4, 0));
        check(front_toward(nation_fronts(f.w, f.A), f.B) == nullptr
                  && front_toward(nation_fronts(f.w, f.B), f.A) == nullptr,
              "F10c a border running only along water carries no front, on either side");
        check(cmd_assign(f.w, reg, f.A, u, f.at(0, 2)) == corp_command_result::rejected_invalid,
              "F10d an assignment naming it is refused");
        step(f.w, reg, 12);
        check(f.w.units.at(u).position == f.at(4, 0) && f.w.units.at(u).order.dest == null_entity,
              "F10d2 the unit stays where it stands, with no standing order");
        // A BRIDGE OPENED AFTER THE FRONTS WERE READ (the cache must see it): lay_road_edge
        // bumps the generation, so a run that never loads holds the span a loaded run does.
        check(lay_road_edge(f.w, f.at(4, 2), 0, 1), "F10f0 the bridge is laid");
        const front* bridged = front_toward(nation_fronts(f.w, f.A), f.B);
        check(bridged != nullptr && bridged->span.size() == 2,
              "F10f a bridge laid after the fronts were derived opens a two-tile span at once");
    }
    {
        // F10g A SAVE IN THE BRIDGE'S WINDOW. The road verb is instant and a save can land
        // before the next day's re-anchor. A bridge laid on lower-id water moves the span's
        // key, so a key still on the old front at the save would be dropped by the load,
        // which has no old fronts to remap it against. Saved and loaded right after the
        // write, the world must match the run that never loaded.
        fixture f; build(f);
        for (int x = 0; x < 3; ++x)
            f.w.tiles.at(f.at(x, 2)).substrate = terrain_substrate::coast;
        ++f.w.territory_generation;
        reanchor_fronts(f.w);
        (void)declare_hostile(f.w, f.A, f.B);
        const entity_id u = add_unit(f, f.A, f.at(4, 1));
        const entity_id old_key = front_toward(nation_fronts(f.w, f.A), f.B)->key;
        check(old_key == f.at(3, 2), "F10g0 the span opens at the first land tile");
        (void)cmd_assign(f.w, reg, f.A, u, old_key);
        (void)cmd_order(f.w, reg, f.A, old_key, 1);
        check(lay_road_edge(f.w, f.at(1, 2), 0, 1), "F10g1 the bridge is laid");
        const std::string saved = to_bytes(f.w); // the window: no day has run since the write
        world loaded;
        const bool ok = from_bytes(saved, loaded);
        reanchor_fronts(loaded);
        reanchor_fronts(f.w);
        check(f.w.units.at(u).front == f.at(1, 2), "F10g2 the unbroken run's key moved onto the bridge");
        check(ok && loaded.units.at(u).front == f.w.units.at(u).front,
              "F10g3 the loaded run keeps the unit's assignment, as the unbroken run does");
        check(ok && front_order_of(loaded, f.A, f.at(1, 2)) == front_order::push
                  && front_order_of(f.w, f.A, f.at(1, 2)) == front_order::push,
              "F10g4 the loaded run keeps the push order, as the unbroken run does");
        check(ok && to_bytes(loaded) == to_bytes(f.w) && loaded.state_hash(9) == f.w.state_hash(9),
              "F10g5 loaded and unbroken are byte-identical");
    }
    {
        // A BRIDGE IS A ROAD: every shore tile roaded, the slot in the middle is taken.
        fixture f; build(f);
        for (int x = 0; x < W; ++x)
        {
            tile_component& t = f.w.tiles.at(f.at(x, 2));
            t.substrate = terrain_substrate::coast;
            t.road_edges = road_edges_on_every_side(1);
        }
        reanchor_fronts(f.w);
        const entity_id u = add_unit(f, f.A, f.at(4, 0));
        (void)cmd_assign(f.w, reg, f.A, u, f.at(0, 2));
        const front fr = nation_fronts(f.w, f.A).front();
        const entity_id slot = expected_slots(fr, 1)[0];
        step(f.w, reg, 16);
        check(f.w.units.at(u).position == slot, "F10e a bridged water slot is taken: a bridge is a road");
    }
    // F10h (Ben, 2026-12-31: "military units can't cross bridges"): A PUSH CROSSES A BRIDGE. B's
    // whole first row is its own shore water, one tile of it bridged to A's row.
    for (const bool bridged : { true, false })
    {
        fixture f; build(f);
        for (int x = 0; x < W; ++x)
            f.w.tiles.at(f.at(x, 3)).substrate = terrain_substrate::coast;
        const entity_id deck = f.at(4, 3);
        for (int side = 0; side < 6; ++side)
            if (const entity_id n = road_edge_neighbour(f.w, deck, side);
                n != null_entity && !is_water(f.w.tiles.at(n).substrate) && (bridged || f.w.tile_to_nation.at(n) == f.B))
                (void)lay_road_edge(f.w, deck, side, 1);
        feed(f); // a push needs fed ground
        for (int x = 0; x < W; ++x) // the hubs' own roads reach over the water too: not under test
            if (f.at(x, 3) != deck || !bridged)
                f.w.tiles.at(f.at(x, 3)).road_edges = {};
        ++f.w.territory_generation;
        reanchor_fronts(f.w);
        war_record war;
        war.declarer = f.A; war.defender = f.B; war.declarer_goals = { f.block(1) };
        f.w.wars[{ f.A, f.B }] = war;
        (void)declare_hostile(f.w, f.A, f.B);
        (void)declare_hostile(f.w, f.B, f.A);
        const entity_id u = add_unit(f, f.A, f.at(4, 1));
        const front* fr = front_toward(nation_fronts(f.w, f.A), f.B);
        if (fr != nullptr)
        {
            (void)cmd_assign(f.w, reg, f.A, u, fr->key);
            (void)cmd_order(f.w, reg, f.A, fr->key, 1);
        }
        bool over = false; // onto B's land on the far shore
        for (int d = 0; d < 60; ++d)
        {
            step(f.w, reg, 1);
            over = over || f.w.tiles.at(f.w.units.at(u).position).grid_y >= 4;
        }
        check(over == bridged, bridged ? "F10h a push crosses the enemy's bridge" : "F10h2 and never the open water beside no bridge");
    }

    // -----------------------------------------------------------------------
    // F11 - BL-1502 (MILITARY.md § Occupation; Ben, 2026-11-05). At war, marching past a
    // front occupies ground and moves the front. Ownership moves only at a ceding peace.
    std::printf("\nF11 - occupation moves the front\n");
    const auto open_war = [](fixture& f) { // the record and both hostility rows
        war_record rec; rec.declarer = f.A; rec.defender = f.B; rec.declarer_goals = { f.block(1) };
        f.w.wars[{ f.A, f.B }] = rec;
        (void)declare_hostile(f.w, f.A, f.B);
        (void)declare_hostile(f.w, f.B, f.A);
    };
    {
        fixture f; build(f); feed(f); // BL-1707: a push needs fed ground
        reanchor_fronts(f.w);
        const entity_id u = add_unit(f, f.A, f.at(5, 0));
        (void)cmd_assign(f.w, reg, f.A, u, f.at(0, 2));
        const entity_id legal = owner(f.w, f.at(6, 3));
        // Bare hostility is the old rule: nothing is occupied (the ruling says "at war").
        (void)declare_hostile(f.w, f.A, f.B);
        (void)cmd_order(f.w, reg, f.A, nation_fronts(f.w, f.A).front().key, 1);
        step(f.w, reg, 10);
        check(f.w.tile_rightful_owner.empty() && owner(f.w, f.w.units.at(u).position) == f.B,
              "F11a a bare hostility takes no ground: the unit stands on B's tile, nothing occupied");
        // At war the push occupies and goes on, past the first tile.
        f.w.wars[{ f.A, f.B }] = [&] { war_record r; r.declarer = f.A; r.defender = f.B; r.declarer_goals = { f.block(1) }; return r; }();
        // The real sequence: the unit is ALREADY on B's ground when the war opens. No hand
        // on its position: the next day's push must take it on from where it stands.
        const entity_id stood_on = f.w.units.at(u).position;
        (void)declare_hostile(f.w, f.B, f.A);
        step(f.w, reg, 30);
        check(!f.w.tile_rightful_owner.empty(), "F11b at war, the push occupies the tiles it enters");
        check(owner(f.w, f.w.units.at(u).position) == f.A && f.w.tile_legal_owner(f.w.units.at(u).position) == f.B,
              "F11c taken ground is the occupier's (BL-1772): the unit stands on A's tile, B its rightful owner");
        check(f.w.tile_legal_owner(f.at(6, 3)) == legal, "F11d the ground's rightful owner is remembered");
        (void)stood_on;
        // The push kept going: it reached past B's first row.
        const int row = f.w.tiles.at(f.w.units.at(u).position).grid_y;
        check(row >= 4, "F11e the push went on past the first tile (the front moved with it)");
        // The front now runs through occupied ground, and B's front faces it.
        bool span_on_occupied = false;
        for (const front& fr : nation_fronts(f.w, f.A))
            for (const entity_id t : fr.span)
                span_on_occupied = span_on_occupied || f.w.tile_occupied(t);
        check(span_on_occupied, "F11f A's front runs along occupied ground (owner or occupier)");
        bool all_span_b = true;
        for (const front& fr : nation_fronts(f.w, f.B))
            for (const entity_id t : fr.span)
                all_span_b = all_span_b && f.w.tile_controller(t) == f.B;
        check(all_span_b, "F11g no front of B's holds a tile A occupies");
        check(f.w.units.at(u).front != null_entity, "F11h the unit's assignment followed the moving front");
        // Saved mid-occupation: by value, hash and bytes.
        const std::string b = to_bytes(f.w);
        world back;
        {
            world probe_back;
            const bool rd = from_bytes(b, probe_back);
            const std::string b2 = rd ? to_bytes(probe_back) : std::string();
            std::size_t first_diff = 0;
            while (first_diff < b.size() && first_diff < b2.size() && b[first_diff] == b2[first_diff]) ++first_diff;
            std::printf("  [info] F11i: read %d, rightful %d, bytes %zu vs %zu (first difference at %zu), hash %d\n",
                        rd ? 1 : 0, rd && probe_back.tile_rightful_owner == f.w.tile_rightful_owner ? 1 : 0,
                        b.size(), b2.size(), first_diff, rd && probe_back.state_hash(7) == f.w.state_hash(7) ? 1 : 0);
        }
        check(from_bytes(b, back) && back.tile_rightful_owner == f.w.tile_rightful_owner && to_bytes(back) == b
                  && back.state_hash(7) == f.w.state_hash(7),
              "F11i the layer round-trips by value, bytes and hash");
        world drop = f.w;
        drop.tile_rightful_owner.clear();
        check(drop.state_hash(7) != f.w.state_hash(7), "F11j state_hash reads the layer");
        // Ghost rows are refused whole.
        {
            const std::size_t at = b.size() - world_save_defend_section_bytes(f.w) - world_save_research_books_section_bytes(f.w) - world_save_ships_section_bytes(f.w) - world_save_growth_carry_section_bytes(f.w) - world_save_ended_section_bytes(f.w) - world_save_missile_section_bytes(f.w) - world_save_space_tail_bytes_after(80, f.w) /* the space merge: every space-line section */ /* BL-1431 (v89) */ - world_save_occupation_section_bytes(f.w) + 4;
            std::string ghost = b;
            const entity_id nobody = 0x7FFFFFF0u;
            std::memcpy(&ghost[at], &nobody, sizeof nobody);
            world s1; check(!from_bytes(ghost, s1) && s1.units.empty(), "F11k a row naming no tile is REFUSED");
            std::string ghost2 = b;
            std::memcpy(&ghost2[at + 4], &nobody, sizeof nobody);
            world s2; check(!from_bytes(ghost2, s2) && s2.units.empty(), "F11l a row naming no rightful owner is REFUSED");
            std::string own = b;
            const entity_id an = f.A; // the tile's holder, named as its own rightful owner
            std::memcpy(&own[at + 4], &an, sizeof an);
            world s3; check(!from_bytes(own, s3) && s3.units.empty(), "F11m a row naming the tile's holder as its rightful owner is REFUSED");
        }
        {
            // A real v77 world has no layer, so no key stands on occupied ground.
            world clean = f.w;
            clean.tile_rightful_owner.clear();
            clean.front_orders.clear();
            for (auto& [id, cu] : clean.units) cu.front = null_entity;
            std::ostringstream o(std::ios::binary);
            write_world_snapshot_pre_occupation(clean, o);
            const std::string v77 = o.str();
            world old;
            check(from_bytes(v77, old) && old.tile_rightful_owner.empty()
                      && v77.size() + world_save_occupation_section_bytes(clean) + world_save_defend_section_bytes(clean) + world_save_research_books_section_bytes(clean) + world_save_ships_section_bytes(clean) + world_save_growth_carry_section_bytes(clean) + world_save_ended_section_bytes(clean) + world_save_missile_section_bytes(clean) + world_save_space_tail_bytes_after(80, clean) /* the space merge: every space-line section */ /* BL-1431 (v89) */ + world_save_ship_hulls_bytes(clean) /* BL-1527 */ == to_bytes(clean).size(),
                  "F11n a v77 stream reads as nothing occupied; v78 is v77 plus the section");
        }
        {
            // BL-1772 (v104): a v103 stream held the occupier over the rightful owner's ground.
            // Read today, each such tile moves to its occupier, buildings and all.
            std::ostringstream o(std::ios::binary);
            write_world_snapshot_pre_occupier_owns(f.w, o);
            world old;
            const bool read = from_bytes(o.str(), old);
            bool same = read && old.tile_rightful_owner == f.w.tile_rightful_owner;
            for (const auto& [tt, rightful] : f.w.tile_rightful_owner)
                same = same && read && old.tile_to_nation.at(tt) == f.w.tile_to_nation.at(tt);
            for (const auto& [bid, bc] : f.w.buildings)
                same = same && read && owner_nation_of(old, bid) == owner_nation_of(f.w, bid);
            // The front assignments and orders carry over untouched (cold review, BL-1772).
            for (const auto& [uid, uc] : f.w.units)
                same = same && read && old.units.count(uid) != 0 && old.units.at(uid).front == uc.front;
            bool assigned = false;
            for (const auto& [uid, uc] : f.w.units)
                assigned = assigned || uc.front != null_entity;
            same = same && assigned && read && old.front_orders.size() == f.w.front_orders.size();
            std::printf("        v103 read %d, rightful %d\n", read ? 1 : 0, read && old.tile_rightful_owner == f.w.tile_rightful_owner ? 1 : 0);
            check(o.str() != b && same,
                  "F11r a v103 stream's occupation is moved to its occupier on read: owners, rightful owners, buildings, front keys and orders");
        }
        // A world saved on the day a tile fell replays as the unbroken one does.
        world replay;
        (void)from_bytes(b, replay);
        fixture twin_holder;
        twin_holder.w = f.w;
        step(replay, reg, 6);
        step(twin_holder.w, reg, 6);
        check(replay.state_hash(9) == twin_holder.w.state_hash(9),
              "F11o saved and loaded, six more days replay to the same hash as the unbroken run");
        // Peace clears it, and the ground goes home.
        clear_occupation_at_peace(f.w); // still at war: nothing clears
        const bool kept = !f.w.tile_rightful_owner.empty();
        std::vector<entity_id> taken;
        for (const auto& [tt, rightful] : f.w.tile_rightful_owner)
            if (rightful == f.B)
                taken.push_back(tt);
        f.w.wars.clear();
        clear_occupation_at_peace(f.w);
        bool went_home = !taken.empty();
        for (const entity_id tt : taken)
            went_home = went_home && owner(f.w, tt) == f.B;
        check(kept && f.w.tile_rightful_owner.empty() && went_home,
              "F11p occupation stands while the war does; at peace every taken tile goes home to B");
        bool home = true;
        for (const front& fr : nation_fronts(f.w, f.A))
            for (const entity_id t : fr.span)
                home = home && owner(f.w, t) == f.A;
        check(home, "F11q at peace A's fronts are back on A's own ground");
    }
    {
        // The advance occupies, the owner's entry liberates, and water is not taken.
        fixture f; build(f);
        open_war(f);
        reanchor_fronts(f.w);
        bool batch = false;
        const uint16_t rifle = static_cast<uint16_t>(row_named("Rifle Infantry"));
        const entity_id t = f.at(4, 3);
        check(occupy_on_entry(f.w, f.A, rifle, t, batch) && f.w.tile_controller(t) == f.A,
              "F11r entry occupies an empty enemy tile");
        check(!occupy_on_entry(f.w, f.A, rifle, t, batch), "F11s a second entry changes nothing");
        check(occupy_on_entry(f.w, f.B, rifle, t, batch) && !f.w.tile_occupied(t) && f.w.tile_controller(t) == f.B,
              "F11t the owner marching back on liberates it");
        f.w.tiles.at(f.at(5, 3)).substrate = terrain_substrate::coast;
        check(!occupy_on_entry(f.w, f.A, rifle, f.at(5, 3), batch), "F11u water is not ground");
        f.w.tiles.at(f.at(5, 3)).road_edges = road_edges_on_every_side(1);
        check(occupy_on_entry(f.w, f.A, rifle, f.at(5, 3), batch), "F11v a bridge is a road, and is taken");
        check(!occupy_on_entry(f.w, f.C, rifle, f.at(6, 3), batch), "F11w a third nation at war with nobody takes nothing");
        // A third party at war with the occupier only hands the tile home.
        war_record ca; ca.declarer = f.C; ca.defender = f.A; ca.declarer_goals = { f.block(1) };
        f.w.wars[{ f.C, f.A }] = ca;
        check(occupy_on_entry(f.w, f.A, rifle, f.at(7, 3), batch) && occupy_on_entry(f.w, f.C, rifle, f.at(7, 3), batch)
                  && f.w.tile_controller(f.at(7, 3)) == f.B,
              "F11x C drives A off B's tile, with no war on B: the tile goes home to B");
        reanchor_fronts(f.w);
        bool front_b = false;
        for (const front& fr : nation_fronts(f.w, f.A))
            front_b = front_b || std::find(fr.span.begin(), fr.span.end(), f.at(5, 3)) != fr.span.end();
        check(front_b, "F11y the occupied tile is in A's fronts");
    }

    // -----------------------------------------------------------------------
    // F12 - BL-1504 (MILITARY.md § Defend province; AI_OPPONENT.md § 11). A defending
    // unit reacts only inside its province, and goes home. No pursuit, no planner.
    std::printf("\nF12 - defend province\n");
    {
        // B's blocks are three columns by three rows. A unit of B's on block(1) (cols 3-5).
        fixture f; build(f);
        reanchor_fronts(f.w);
        const entity_id d = add_unit(f, f.B, f.at(4, 5));
        const uint32_t pv = f.block(1);
        const auto order = [&](world& w, entity_id actor, entity_id unit, uint32_t province) {
            corp_command c; c.corp = actor; c.as_nation = actor; c.verb = corp_verb::defend_province;
            c.subject = unit; c.province = province;
            return apply_corp_command(w, reg, c);
        };
        const auto refused = [&](corp_command_result want, entity_id actor, entity_id unit, uint32_t province, const char* what) {
            const std::string before = to_bytes(f.w);
            const uint64_t h = f.w.state_hash(3);
            check(order(f.w, actor, unit, province) == want && to_bytes(f.w) == before && f.w.state_hash(3) == h, what);
        };
        refused(corp_command_result::rejected_not_owner, f.A, d, pv, "F12a another nation's unit -> rejected_not_owner, identical");
        refused(corp_command_result::rejected_invalid, f.B, 0x7FFFFFF0u, pv, "F12b no such unit -> rejected_invalid, identical");
        refused(corp_command_result::rejected_invalid, f.B, d, 0x12345u, "F12c no such province -> rejected_invalid, identical");
        refused(corp_command_result::rejected_invalid, f.B, d, f.at(0, 0), "F12d a province with none of its ground -> rejected_invalid, identical");
        refused(corp_command_result::rejected_state, f.B, d, no_province, "F12e clearing no order -> rejected_state, identical");
        check(order(f.w, f.B, d, pv) == corp_command_result::applied && f.w.units.at(d).defend_province == pv
                  && f.w.units.at(d).defend_post == f.at(4, 5),
              "F12f the order stores the province, and the post it stands on");
        refused(corp_command_result::rejected_state, f.B, d, pv, "F12g the same order again -> rejected_state, identical");

        const auto day = [&](world& w, int n) {
            for (int i = 0; i < n; ++i)
            {
                advance_fronts(w, reg);
                advance_defenders(w, reg);
                (void)run_unit_march(w, reg);
                reanchor_fronts(w);
            }
        };
        check(!defenders_awake(f.w), "F12h at its post in a quiet province it keeps no day walking");
        day(f.w, 3);
        check(f.w.units.at(d).position == f.at(4, 5) && f.w.units.at(d).order.dest == null_entity,
              "F12i with nothing hostile it stands at its post");

        // A's stack lands in the province. Not hostile yet: nothing.
        const entity_id e = add_unit(f, f.A, f.at(3, 3), 10);
        day(f.w, 2);
        check(f.w.units.at(d).position == f.at(4, 5) && f.w.units.at(d).order.dest == null_entity,
              "F12j a stack it is not hostile to draws nothing (the trigger's own test)");
        (void)declare_hostile(f.w, f.B, f.A);
        check(defenders_awake(f.w), "F12k a hostile stack in the province wakes the day");
        advance_defenders(f.w, reg);
        check(f.w.units.at(d).order.dest == f.at(3, 3), "F12l it marches on the stack, a legal march");
        day(f.w, 6);
        bool fighting = false;
        for (const active_battle& b : f.w.battles)
            fighting = fighting || (b.tile == f.at(3, 3) && b.attacker == f.B);
        check(fighting, "F12m the march is an attack: a battle over the stack's tile");
        f.w.battles.clear(); // the fight is battle_engagement's; release the units

        // THE STACK MOVES OUT: no pursuit.
        f.w.units.at(e).position = f.at(1, 3); // block(0): next door
        day(f.w, 10);
        check(f.w.units.at(d).position == f.at(4, 5) && f.w.units.at(d).order.dest == null_entity,
              "F12n the stack gone next door: it does not pursue, and is back at its post");
        check(!defenders_awake(f.w), "F12o and the day sleeps again");

        // Save, by value and refused whole.
        const std::string b = to_bytes(f.w);
        world back;
        check(from_bytes(b, back) && back.units.at(d).defend_province == pv && back.units.at(d).defend_post == f.at(4, 5)
                  && to_bytes(back) == b && back.state_hash(4) == f.w.state_hash(4),
              "F12p the order round-trips by value, bytes and hash");
        world cleared = f.w;
        cleared.units.at(d).defend_province = no_province;
        cleared.units.at(d).defend_post = null_entity;
        check(cleared.state_hash(4) != f.w.state_hash(4), "F12q state_hash reads the order");
        {
            const std::size_t at = b.size() - world_save_defend_section_bytes(f.w) - world_save_research_books_section_bytes(f.w) - world_save_ships_section_bytes(f.w) - world_save_growth_carry_section_bytes(f.w) - world_save_ended_section_bytes(f.w) - world_save_missile_section_bytes(f.w) - world_save_space_tail_bytes_after(80, f.w) /* the space merge: every space-line section */ /* BL-1431 (v89) */ + 4;
            std::string bad = b;
            const entity_id nobody = 0x7FFFFFF0u;
            std::memcpy(&bad[at], &nobody, sizeof nobody);
            world s1; check(!from_bytes(bad, s1) && s1.units.empty(), "F12r a row naming no unit is REFUSED");
            std::string bad2 = b;
            std::memcpy(&bad2[at + 4], &nobody, sizeof nobody);
            world s2; check(!from_bytes(bad2, s2) && s2.units.empty(), "F12s a row naming no province is REFUSED");
            std::string bad3 = b;
            const entity_id off = f.at(0, 0);
            std::memcpy(&bad3[at + 8], &off, sizeof off);
            world s3; check(!from_bytes(bad3, s3) && s3.units.empty(), "F12t a post outside the province is REFUSED");
            std::ostringstream o(std::ios::binary);
            write_world_snapshot_pre_defend(f.w, o);
            world old;
            check(from_bytes(o.str(), old) && old.units.at(d).defend_province == no_province
                      && o.str().size() + world_save_defend_section_bytes(f.w) + world_save_research_books_section_bytes(f.w) + world_save_ships_section_bytes(f.w) + world_save_growth_carry_section_bytes(f.w) + world_save_ended_section_bytes(f.w) + world_save_missile_section_bytes(f.w) + world_save_space_tail_bytes_after(80, f.w) /* the space merge: every space-line section */ /* BL-1431 (v89) */ + world_save_ship_hulls_bytes(f.w) /* BL-1527 */ == b.size(),
                  "F12u a v78 stream reads as nobody defending; v79 is v78 plus the section");
        }

        // A front and a defend order exclude each other, and a hand clear stands.
        const entity_id g = add_unit(f, f.B, f.at(4, 4));
        (void)order(f.w, f.B, g, pv);
        reanchor_fronts(f.w);
        const entity_id bkey = nation_fronts(f.w, f.B).front().key;
        check(cmd_assign(f.w, reg, f.B, g, bkey) == corp_command_result::applied
                  && f.w.units.at(g).defend_province == no_province,
              "F12v assigning it to a front clears the order");
        check(order(f.w, f.B, g, pv) == corp_command_result::applied && f.w.units.at(g).front == null_entity,
              "F12w ordering it to defend leaves the front");
        check(order(f.w, f.B, g, no_province) == corp_command_result::applied && f.w.units.at(g).defend_province == no_province,
              "F12x a clear applies");
    }
    {
        // F12 through the game's own door: a whole run_military_day, not its parts.
        fixture f; build(f);
        reanchor_fronts(f.w);
        const entity_id d = add_unit(f, f.B, f.at(3, 5));
        corp_command c; c.corp = f.B; c.as_nation = f.B; c.verb = corp_verb::defend_province;
        c.subject = d; c.province = f.block(1);
        (void)apply_corp_command(f.w, reg, c);
        (void)add_unit(f, f.A, f.at(5, 3), 10);
        (void)declare_hostile(f.w, f.B, f.A);
        const entity_id post = f.w.units.at(d).defend_post;
        (void)run_military_day(f.w, reg, 1);
        check(f.w.units.at(d).position != post && f.w.units.at(d).defend_province == f.block(1),
              "F12aa run_military_day wakes the defender and walks it at the stack, on its order");
    }
    {
        // THE CHASE MEETS (MILITARY.md § Defend province): a defender closing on a stack
        // that is pushing through its province meets it. The pusher is the LOWER id, so
        // the visit order alone would step it first every day; the push prefers empty
        // tiles, so a defender aimed at the pusher's dawn tile would walk onto the tile it
        // just left, day after day, and never fight. At war, so the push goes on.
        fixture f; build(f); feed(f); // BL-1707: a push needs fed ground
        // One province for all of B's ground, so the push has room to run inside it.
        {
            auto& ps = f.w.provinces.provinces;
            province* whole = nullptr;
            for (province& p : ps) if (p.id == f.block(0)) whole = &p;
            for (int k = 1; k < 4; ++k)
                for (const province& p : ps)
                    if (p.id == f.block(k)) whole->tiles.insert(whole->tiles.end(), p.tiles.begin(), p.tiles.end());
            std::sort(whole->tiles.begin(), whole->tiles.end());
            for (const entity_id t : whole->tiles) f.w.provinces.tile_province[t] = f.block(0);
            const uint32_t keep = f.block(0);
            ps.erase(std::remove_if(ps.begin(), ps.end(), [&](const province& p) {
                return p.id != keep && p.id >= static_cast<uint32_t>(f.block(1)); }), ps.end());
        }
        war_record rec; rec.declarer = f.A; rec.defender = f.B; rec.declarer_goals = { f.block(1) };
        f.w.wars[{ f.A, f.B }] = rec;
        (void)declare_hostile(f.w, f.A, f.B);
        (void)declare_hostile(f.w, f.B, f.A);
        reanchor_fronts(f.w);
        const entity_id pusher = add_unit(f, f.A, f.at(0, 2), 40);
        const entity_id d      = add_unit(f, f.B, f.at(8, 5), 40);
        (void)cmd_assign(f.w, reg, f.A, pusher, f.at(0, 2));
        (void)cmd_order(f.w, reg, f.A, nation_fronts(f.w, f.A).front().key, 1);
        corp_command c; c.corp = f.B; c.as_nation = f.B; c.verb = corp_verb::defend_province;
        c.subject = d; c.province = f.block(0);
        const bool ordered = apply_corp_command(f.w, reg, c) == corp_command_result::applied;
        world twin = f.w;
        const auto met_by = [&](world& w) {
            for (int day = 0; day < 16; ++day) // 16 days: without the rule it chases all of them
            {
                for (const active_battle& b : w.battles)
                {
                    const bool has_d = std::find(b.attacker_units.begin(), b.attacker_units.end(), d) != b.attacker_units.end()
                                    || std::find(b.defender_units.begin(), b.defender_units.end(), d) != b.defender_units.end();
                    const bool has_p = std::find(b.attacker_units.begin(), b.attacker_units.end(), pusher) != b.attacker_units.end()
                                    || std::find(b.defender_units.begin(), b.defender_units.end(), pusher) != b.defender_units.end();
                    if (has_d && has_p)
                        return day;
                }
                advance_fronts(w, reg);
                advance_defenders(w, reg);
                (void)run_unit_march(w, reg);
                reanchor_fronts(w);
            }
            return -1;
        };
        const int met = met_by(f.w);
        std::printf("    chase: battle on day %d; pusher at (%d,%d), defender at (%d,%d), %zu battle(s)\n", met,
                    f.w.tiles.at(f.w.units.at(pusher).position).grid_x, f.w.tiles.at(f.w.units.at(pusher).position).grid_y,
                    f.w.tiles.at(f.w.units.at(d).position).grid_x, f.w.tiles.at(f.w.units.at(d).position).grid_y,
                    f.w.battles.size());
        check(ordered && pusher < d && met >= 0 && met <= 5 && f.w.units.at(d).defend_province == f.block(0),
              "F12ab a defender chasing a lower-id pushing stack meets it in battle within 5 days, its order kept");
        const int met_twin = met_by(twin);
        check(met_twin == met && twin.state_hash(5) == f.w.state_hash(5),
              "F12ac the chase replays: a twin meets on the same day, to the same hash");
    }
    {
        // THE START ORDER: a major's units in its capital province, and nobody else's.
        fixture f; build(f);
        f.w.nations.at(f.B).is_major = true;
        f.w.nations.at(f.B).capital_tile = f.at(4, 5);
        f.w.nations.at(f.A).capital_tile = f.at(4, 0); // not a major
        const entity_id cap_unit = add_unit(f, f.B, f.at(5, 4));
        const entity_id away     = add_unit(f, f.B, f.at(10, 4));
        const entity_id minor    = add_unit(f, f.A, f.at(4, 0));
        check(open_capital_defence(f.w) == 1 && f.w.units.at(cap_unit).defend_province == f.block(1)
                  && f.w.units.at(cap_unit).defend_post == f.at(5, 4) && f.w.units.at(cap_unit).front == null_entity
                  && f.w.units.at(away).defend_province == no_province && f.w.units.at(minor).defend_province == no_province,
              "F12y a major's unit in its capital province starts on it, assigning no front; others do not");
    }
    {
        // RIVALS: the scorer gives its capital's idle units the order, never the seat's.
        fixture f; build(f);
        f.w.nations.at(f.A).capital_tile = f.at(4, 1);
        f.w.nations.at(f.B).capital_tile = f.at(4, 5);
        f.w.player_entity = f.B;
        const entity_id ru = add_unit(f, f.A, f.at(4, 1));
        const entity_id pu = add_unit(f, f.B, f.at(4, 5));
        reanchor_fronts(f.w);
        world twin = f.w;
        corp_ai_params p; p.cadence_k = 1;
        economy_report r1, r2;
        run_corp_strategic_step(f.w, reg, r1, k_live_front_tick, p);
        run_corp_strategic_step(twin, reg, r2, k_live_front_tick, p);
        check(f.w.units.at(ru).defend_province == f.w.provinces.province_of(f.at(4, 1))
                  && f.w.units.at(pu).defend_province == no_province && f.w.units.at(ru).front == null_entity
                  && f.w.state_hash(2) == twin.state_hash(2),
              "F12z the rival's capital unit defends; the player's is untouched; twins agree");
    }

    // -----------------------------------------------------------------------
    // F13 - BL-1540, rival march supply (AI_OPPONENT.md § 11, "A rival's march may weigh supply",
    // Ben 2026-11-07): the scored term, on a cylinder wide enough to be past the 8-tile draw,
    // with one real hub. A (rows 0-2) is the rival; the seat holds nothing. Province ids are
    // each block's lowest tile. With @p two_neighbours the south is B to column 29 and C from 30,
    // two fronts; else it is all B, one closed front.
    std::printf("\nF13 - a rival's march weighs supply\n");
    {
        constexpr int WW = 60, HH = 6;
        struct wide
        {
            world w;
            entity_id body = null_entity, A = null_entity, B = null_entity, C = null_entity, seat = null_entity;
            std::vector<entity_id> cell;
            entity_id at(int x, int y) const { return cell[static_cast<std::size_t>(y * WW + x)]; }
        };
        const auto build_wide = [](wide& f, bool two_neighbours) {
            world& w = f.w;
            f.body = w.create_entity();
            body_component bc{};
            bc.name = "Wide"; bc.type = body_type::planet; bc.grid_width = WW; bc.grid_height = HH;
            w.bodies[f.body] = bc;
            for (int y = 0; y < HH; ++y)
                for (int x = 0; x < WW; ++x)
                {
                    const entity_id t = w.create_entity();
                    tile_component tc{};
                    tc.body = f.body; tc.grid_x = x; tc.grid_y = y;
                    tc.substrate = terrain_substrate::rocky; tc.landform = terrain_landform::plains;
                    w.tiles[t] = tc;
                    f.cell.push_back(t);
                }
            const auto add_nation = [&](const char* name) {
                const entity_id n = w.create_entity();
                nation_component nc{};
                nc.name = name; nc.treasury = 1.0e6f;
                w.nations[n] = nc;
                return n;
            };
            f.A = add_nation("Aster"); f.B = add_nation("Brael"); f.C = add_nation("Corvan");
            f.seat = add_nation("Seat");
            w.player_entity = f.seat;
            for (int y = 0; y < HH; ++y)
                for (int x = 0; x < WW; ++x)
                {
                    const entity_id holder = y < 3 ? f.A : (two_neighbours && x >= 30 ? f.C : f.B);
                    w.set_tile_nation(f.at(x, y), holder);
                    w.nations.at(holder).tiles.push_back(f.at(x, y));
                }
            // Provinces: A's ground one; the south, a block of ten columns each.
            province pa; pa.id = f.at(0, 0); pa.body = f.body;
            for (int y = 0; y < 3; ++y)
                for (int x = 0; x < WW; ++x)
                    pa.tiles.push_back(f.at(x, y));
            std::sort(pa.tiles.begin(), pa.tiles.end());
            w.provinces.provinces.push_back(pa);
            for (int k = 0; k < WW / 10; ++k)
            {
                province p; p.id = f.at(10 * k, 3); p.body = f.body;
                for (int y = 3; y < HH; ++y)
                    for (int x = 10 * k; x < 10 * k + 10; ++x)
                        p.tiles.push_back(f.at(x, y));
                std::sort(p.tiles.begin(), p.tiles.end());
                w.provinces.provinces.push_back(p);
            }
            for (const province& p : w.provinces.provinces)
                for (const entity_id t : p.tiles)
                    w.provinces.tile_province[t] = p.id;
            reanchor_fronts(w);
        };
        const auto add_hub = [](wide& f, entity_id tile) {
            const entity_id b = f.w.create_entity();
            building_component bc{};
            bc.type = building_type::inland_logistics_hub;
            bc.tile = tile;
            f.w.buildings[b] = bc;
            f.w.tiles.at(tile).road_edges = road_edges_on_every_side(1); // BL-1843: fed from a road
        };
        const auto add_wide_unit = [](wide& f, entity_id owner, entity_id tile, int men) {
            const entity_id u = f.w.create_entity();
            unit_component uc{};
            uc.position = tile; uc.owner = owner; uc.count = men;
            uc.type = static_cast<uint16_t>(row_named("Rifle Infantry"));
            f.w.units[u] = uc;
            return u;
        };
        const auto score_once = [&](world& w) {
            corp_ai_params p; p.cadence_k = 1;
            economy_report r;
            run_corp_strategic_step(w, reg, r, k_live_front_tick, p);
        };
        const auto cover_at = [](world& w, entity_id nation, entity_id t) {
            unit_draw_memo memo;
            return unit_tile_cover_permille(w, memo, nation, t);
        };
        // The column of the closed front's lone slot, and the column across the world from it.
        const auto far_column = [&reg](wide& f) {
            const std::vector<front> fs = current_fronts(f.w, f.A);
            unit_component probe{};
            probe.owner = f.A;
            probe.type = static_cast<uint16_t>(row_named("Rifle Infantry"));
            const entity_id slot = fs.empty() ? null_entity : front_hold_slot(f.w, reg, probe, fs.front(), 0, 1);
            return slot == null_entity ? 0 : (f.w.tiles.at(slot).grid_x + WW / 2) % WW;
        };

        // (a) Two peaceful fronts, tied on load: today's first choice is B's, whose slot the
        // network cannot feed; the hub stands under C's span.
        {
            wide f; build_wide(f, true);
            add_hub(f, f.at(45, 1));
            const entity_id u = add_wide_unit(f, f.A, f.at(45, 0), 40);
            world twin = f.w;
            score_once(f.w);
            score_once(twin);
            const std::vector<front> fs = current_fronts(f.w, f.A);
            const front* on = front_named(fs, f.w.units.at(u).front);
            std::printf("  [info] cover: post %d, the front it took %d\n", cover_at(f.w, f.A, f.at(45, 0)),
                        on != nullptr ? cover_at(f.w, f.A, f.w.units.at(u).position) : -1);
            check(on != nullptr && on->neighbour == f.C,
                  "F13a two peaceful fronts tied on load: the unit takes the one its network feeds");
            check(f.w.state_hash(2) == twin.state_hash(2), "F13b the term is deterministic (twins hash alike)");
        }
        // (b, c) One front, its slot past the draw. At peace the unit stays on its fed post; with
        // a nation at odds it marches all the same, either way round.
        {
            wide peace; build_wide(peace, false);
            const int col = far_column(peace);
            add_hub(peace, peace.at(col, 1));
            const entity_id u = add_wide_unit(peace, peace.A, peace.at(col, 0), 40);
            wide mine, theirs;
            build_wide(mine, false);
            build_wide(theirs, false);
            for (wide* v : { &mine, &theirs })
            {
                add_hub(*v, v->at(col, 1));
                (void)add_wide_unit(*v, v->A, v->at(col, 0), 40);
            }
            (void)declare_hostile(mine.w, mine.A, mine.B);
            (void)declare_hostile(theirs.w, theirs.B, theirs.A);
            score_once(peace.w);
            score_once(mine.w);
            score_once(theirs.w);
            std::printf("  [info] post column %d: cover at the post %d\n", col, cover_at(peace.w, peace.A, peace.at(col, 0)));
            check(cover_at(peace.w, peace.A, peace.at(col, 0)) == 1000 && peace.w.units.at(u).front == null_entity,
                  "F13c a peaceful front past the draw: the unit stands on its fed post, unassigned");
            bool marched_mine = false, marched_theirs = false;
            for (const auto& [id, un] : mine.w.units)
                marched_mine = marched_mine || (un.owner == mine.A && un.front != null_entity);
            for (const auto& [id, un] : theirs.w.units)
                marched_theirs = marched_theirs || (un.owner == theirs.A && un.front != null_entity);
            check(marched_mine && marched_theirs,
                  "F13d the same front toward a nation at odds, hostile either way: it marches, hunger and all");
        }
        const auto all_goals = [](wide& f) {
            std::vector<uint32_t> g;
            for (int k = 0; k < WW / 10; ++k)
                g.push_back(f.at(10 * k, 3));
            return g;
        };
        const auto stage_war = [](wide& f, std::vector<uint32_t> goals) {
            (void)declare_hostile(f.w, f.A, f.B);
            war_record war;
            war.declarer = f.A; war.defender = f.B;
            war.declarer_goals = std::move(goals);
            f.w.wars[{ f.A, f.B }] = war;
        };
        // BL-1707 (MILITARY.md § Fronts, "A push stops where supply stops"; Ben, 2026-11-19):
        // whatever the scorer decides, the step sends no unit onto ground it would not be fed
        // on. `last_unfed` records, for the world `pushing` last read, whether the day's front
        // step (run on a copy) sent any of A's units onto the neighbour's unfed ground. The
        // rows that priced a push INTO hunger read it: that march is no longer possible.
        bool last_unfed = false;
        const auto pushing = [&](wide& f) {
            const std::vector<front> fs = current_fronts(f.w, f.A);
            world copy = f.w;
            (void)advance_fronts(copy, reg);
            unit_draw_memo memo;
            last_unfed = false;
            for (const auto& [uid, u] : copy.units)
                if (u.owner == f.A && u.order.dest != null_entity && owner(copy, u.order.dest) != f.A
                    && !push_target_fed(copy, reg, memo, f.A, u.order.dest))
                    last_unfed = true;
            return !fs.empty() && front_order_of(f.w, f.A, fs.front().key) == front_order::push;
        };
        // (e, f) One hub's cover, three units spread round the ring onto ground it cannot feed:
        // plain ground is not worth a share-0 death; a war goal under each of them is.
        const auto push_case = [&](bool goal) {
            wide f; build_wide(f, false);
            const int col = far_column(f);
            add_hub(f, f.at(col, 1));
            for (int k = 0; k < 3; ++k)
                (void)add_wide_unit(f, f.A, f.at(col, 0), 40);
            stage_war(f, goal ? all_goals(f) : std::vector<uint32_t>{ f.at(col / 10 * 10, 3) });
            score_once(f.w);
            return pushing(f);
        };
        // A goal elsewhere keeps the war's reason alive and leaves these three on plain ground
        // unless their slot falls beside it, so the plain row's goal is the hub's own block.
        (void)push_case(false);
        check(!last_unfed, "F13e unfed plain ground: no unit is sent onto it (BL-1707: a push stops where supply stops)");
        // BL-1707 (Ben, 2026-11-19): a push stops where supply stops, for every nation, so the
        // prize no longer buys the hunger: there is no fed target, and the rival holds.
        (void)push_case(true);
        check(!last_unfed, "F13f the same ground is a war goal: still no unit is sent onto it (BL-1707)");
        // (g, g2, h) The battle's own read, at the target's cover 0. A full stock stands next to its
        // target: no man is lost by the fight, but the march brings on the hungry step, so the 3:2
        // reads 85%. An empty stock marching far has lost men by the time it fights. No hub: the
        // goals price nothing out, and these rows read the 3:2 alone. F13kk is the fed-tile case.
        const auto battle_case = [&](bool empty_stock, int margin_permille, bool& raw_passes) {
            wide f; build_wide(f, false);
            const std::vector<front> fs = current_fronts(f.w, f.A);
            unit_component probe{};
            probe.owner = f.A;
            probe.type = static_cast<uint16_t>(row_named("Rifle Infantry"));
            std::vector<entity_id> us;
            for (std::size_t k = 0; k < 3; ++k)
            {
                const entity_id slot = front_hold_slot(f.w, reg, probe, fs.front(), k, 3);
                const int x = f.w.tiles.at(slot).grid_x;
                us.push_back(add_wide_unit(f, f.A, f.at(empty_stock ? (x + WW / 2) % WW : x, 2), 40));
            }
            if (empty_stock)
                for (const entity_id u : us)
                    f.w.units.at(u).food_permille = 0;
            int64_t raw = 0;
            for (const entity_id u : us)
                raw += unit_strength(f.w, f.w.units.at(u));
            // Defenders on every tile just under the 3:2 of that share of the raw force.
            unit_component one{};
            one.count = 1;
            one.type = static_cast<uint16_t>(row_named("Rifle Infantry"));
            const int64_t per_man = std::max<int64_t>(1, unit_strength(f.w, one));
            const int men = static_cast<int>((raw * margin_permille / 1000 * 2 - 1) / 3 / per_man);
            for (int x = 0; x < WW; ++x)
                (void)add_wide_unit(f, f.B, f.at(x, 3), men);
            raw_passes = raw * 2 > static_cast<int64_t>(men) * per_man * 3;
            stage_war(f, all_goals(f));
            score_once(f.w);
            return pushing(f);
        };
        bool raw_full = false, raw_near = false, raw_empty = false;
        const bool full_pushes = battle_case(false, 850, raw_full);
        const bool near_pushes = battle_case(false, 1000, raw_near);
        const bool empty_pushes = battle_case(true, 1000, raw_empty);
        check(raw_full && !full_pushes, "F13g a full stock next to an unfed target: 85% clears the 3:2, but no target is fed, so it holds (BL-1707)");
        check(raw_near && !near_pushes, "F13g2 the same, its defence sized to the raw force: the hungry step the march brings fails the 3:2");
        check(raw_empty && !empty_pushes, "F13h an empty stock on share 0: the men it loses on the march fail the 3:2 it passed raw");
        // (i) A force on its front past its goals, starving: the goal is its own ground now and
        // nothing is occupied either way, so no prize and nothing held is ahead of it. It is
        // refused like a fed one, comes off and falls back.
        const auto past_goals = [&](wide& f, bool ceded) {
            build_wide(f, false);
            const entity_id goal_prov = f.at(0, 3);
            for (int y = 3; y < HH; ++y)
                for (int x = 0; x < 10; ++x)
                {
                    if (ceded)
                    {
                        f.w.set_tile_nation(f.at(x, y), f.A);
                        f.w.nations.at(f.A).tiles.push_back(f.at(x, y));
                    }
                    else
                        occupy(f.w, f.at(x, y), f.A);
                }
            ++f.w.territory_generation;
            stage_war(f, { goal_prov });
            reanchor_fronts(f.w);
            // The hub out of the draw of both this front's lone slot and the unit.
            const int slot_col = (far_column(f) + WW / 2) % WW;
            const auto apart = [](int a, int b) { const int d = std::abs(a - b); return std::min(d, WW - d); };
            int hub_col = 0;
            for (int c = 0; c < WW; ++c)
                if (apart(c, 5) > 12 && apart(c, slot_col) > 12)
                    hub_col = c;
            add_hub(f, f.at(hub_col, 1));
            const entity_id u = add_wide_unit(f, f.A, f.at(5, 3), 40);
            f.w.units.at(u).food_permille = 0;
            f.w.units.at(u).lp_share_permille = 0;
            const std::vector<front> fs = current_fronts(f.w, f.A);
            const front* on = nullptr;
            for (const front& fr : fs)
                if (fr.neighbour == f.B && on == nullptr)
                    on = &fr;
            (void)cmd_assign(f.w, reg, f.A, u, on != nullptr ? on->key : null_entity);
            return u;
        };
        {
            wide f;
            const entity_id u = past_goals(f, true);
            score_once(f.w);
            const unit_component& after = f.w.units.at(u);
            const int dest_cover = after.order.dest != null_entity ? cover_at(f.w, f.A, after.order.dest) : -1;
            std::printf("  [info] past its goals: front %u, marching to cover %d\n", static_cast<unsigned>(after.front), dest_cover);
            check(after.front == null_entity && dest_cover >= 667,
                  "F13i a starving force past its goals, the prize ceded and nothing held: refused, off the front, marching to fed ground");
        }
        // (q) Winning does not walk the army off its prize: the same goal taken by OCCUPYING it,
        // the war open. Hunger on a held prize is the prize's cost, until peace.
        {
            wide f;
            const entity_id u = past_goals(f, false);
            const entity_id was = f.w.units.at(u).front;
            score_once(f.w);
            check(was != null_entity && f.w.units.at(u).front == was,
                  "F13q every goal taken by occupation, the war open: it stays on its front, hungry");
        }
        // (r, r2) The other direction: A, defending, holds its one goal outright, and B still
        // occupies other land of A's. A does not leave the line. With nothing occupied, it does.
        {
            const auto defender = [&](bool occupied) {
                wide f; build_wide(f, false);
                const int col = far_column(f);
                const int slot = (col + WW / 2) % WW;
                add_hub(f, f.at(col, 1));
                if (occupied)
                {
                    occupy(f.w, f.at((slot + 15) % WW, 2), f.B);
                    ++f.w.territory_generation;
                    reanchor_fronts(f.w);
                }
                province gp; gp.id = f.at(col, 0); gp.body = f.body; gp.tiles = { f.at(col, 0) };
                f.w.provinces.provinces.push_back(gp);
                std::sort(f.w.provinces.provinces.begin(), f.w.provinces.provinces.end(),
                          [](const province& l, const province& r) { return l.id < r.id; });
                (void)declare_hostile(f.w, f.B, f.A);
                war_record war;
                war.declarer = f.B; war.defender = f.A;
                war.defender_goals = { gp.id };
                war.answered = true; // or the war scorer writes its own
                // BL-1642: scored on the quarter tick past the settle; the war keeps the age
                // it had when the row scored on the settle tick, so the peace scorer reads
                // the same war.
                war.opened_tick = k_live_front_tick - k_campaign_settle_ticks;
                f.w.wars[{ f.B, f.A }] = war;
                const std::vector<front> fs = current_fronts(f.w, f.A);
                const front* on = nullptr;
                for (const front& fr : fs)
                    if (fr.neighbour == f.B && on == nullptr)
                        on = &fr;
                const entity_id u = add_wide_unit(f, f.A, f.at(slot, 2), 40);
                (void)cmd_assign(f.w, reg, f.A, u, on != nullptr ? on->key : null_entity);
                const entity_id was = f.w.units.at(u).front;
                score_once(f.w);
                return was != null_entity && f.w.units.at(u).front == was;
            };
            check(defender(true), "F13r a defender holding its goal while the attacker still occupies its land: it stays on the line");
            check(!defender(false), "F13r2 the same defender with nothing occupied: its slot priced, it comes off");
        }
        // (s, t) A goal a third party holds, or that a merge removed, is not taken by this nation.
        {
            const auto not_taken = [&](bool third_party) {
                wide f; build_wide(f, true);
                add_hub(f, f.at(45, 1)); // under C's span; B's slot is past the draw
                std::vector<uint32_t> goals = { third_party ? f.at(40, 3) : 0x7FFFFF00u };
                (void)declare_hostile(f.w, f.A, f.B);
                war_record war;
                war.declarer = f.A; war.defender = f.B;
                war.declarer_goals = goals;
                f.w.wars[{ f.A, f.B }] = war;
                const std::vector<front> fs = current_fronts(f.w, f.A);
                const front* on = nullptr;
                for (const front& fr : fs)
                    if (fr.neighbour == f.B && on == nullptr)
                        on = &fr;
                unit_component probe{};
                probe.owner = f.A;
                probe.type = static_cast<uint16_t>(row_named("Rifle Infantry"));
                const entity_id slot = on != nullptr ? front_hold_slot(f.w, reg, probe, *on, 0, 1) : null_entity;
                if (slot == null_entity)
                    return false;
                const entity_id u = add_wide_unit(f, f.A, slot, 40);
                (void)cmd_assign(f.w, reg, f.A, u, on->key);
                const entity_id was = f.w.units.at(u).front;
                score_once(f.w);
                return was != null_entity && f.w.units.at(u).front == was;
            };
            check(not_taken(true), "F13s a goal a third party holds is not taken: the war keeps its reason");
            check(not_taken(false), "F13t a goal a merge removed is not taken: the war keeps its reason");
        }
        // (j, j2, j3) A unit that cannot stand fed. The nation's fed ground all holds hostile
        // stacks, so no march goes there; the unit stands by a road on a thin shelf (a price;
        // BL-1843 retired the road's fade), and the push's tile is past every road (a dearer one). It pays only what the march adds, and that
        // is under plain ground's worth; with the fed ground free it has no such credit.
        {
            const auto fading = [&](bool fed_free, bool hostile, int* here_cover, int* there_cover) {
                wide f; build_wide(f, false);
                const int col = far_column(f);
                const int slot = (col + WW / 2) % WW;
                add_hub(f, f.at(col, 0));
                for (int k = 0; k <= 11; ++k)
                    f.w.tiles.at(f.at((col + k) % WW, 0)).road_edges = road_edges_on_every_side(1);
                const entity_id u = add_wide_unit(f, f.A, f.at((col + 13) % WW, 0), 40);
                // BL-1843 (LP cost model): the road's cover no longer fades - within 6 of a road a
                // unit's cover is whole, past it 0. The PRICE between the two now comes from the
                // shelf (BL-1678: the cover a march is priced at is the lower of the road's and
                // the share of its rations the shelf last sold it): the unit stands 2 past the
                // road's end, on fed road ground, its shelf selling it a sixth of its rations
                // (166, the price the old fade gave it here: what the march adds is unchanged).
                f.w.units.at(u).food_bought_permille = 166;
                const entity_id foe = hostile ? f.B : f.C;
                if (!fed_free)
                    for (int y = 0; y < 3; ++y)
                        for (int x = 0; x < WW; ++x)
                            if (f.at(x, y) != f.w.units.at(u).position && cover_at(f.w, f.A, f.at(x, y)) >= 667)
                                (void)add_wide_unit(f, foe, f.at(x, y), 1);
                (void)declare_hostile(f.w, f.A, foe);
                const int bought = f.w.units.at(u).food_bought_permille;
                if (here_cover != nullptr)
                    *here_cover = std::min(cover_at(f.w, f.A, f.w.units.at(u).position), bought);
                if (there_cover != nullptr)
                    *there_cover = std::min(cover_at(f.w, f.A, f.at(slot, 3)), bought);
                score_once(f.w);
                return std::make_pair(pushing(f), f.w.units.at(u).front != null_entity);
            };
            int here = -1, there = -1;
            const auto stuck = fading(false, true, &here, &there);
            const auto freed = fading(true, true, nullptr, nullptr);
            const auto calm = fading(false, false, nullptr, nullptr);
            std::printf("  [info] cover where it stands %d, at the push's tile %d (road and shelf, the lower)\n", here, there);
            check(here > 0 && here < 667 && there < here && stuck.first,
                  "F13j no fed ground a march would take, here != there (its road whole, its shelf a sixth; the push "
                  "past every road): it pays only what the march adds, and pushes");
            (void)freed;
            (void)fading(true, true, nullptr, nullptr);
            check(!last_unfed, "F13j2 the same ground with fed ground free: no unit is sent onto the unfed tile (BL-1707)");
            check(!calm.second, "F13j3 at peace, the same stuck unit: a slot costlier than standing is refused");
        }
        // (k) Each unit prices its own tile: two of three stand to take fed ground, and the one
        // share-0 tile does not veto them. It is weighed, and outweighed.
        {
            wide f; build_wide(f, false);
            const std::vector<front> fs = current_fronts(f.w, f.A);
            unit_component probe{};
            probe.owner = f.A;
            probe.type = static_cast<uint16_t>(row_named("Rifle Infantry"));
            std::vector<int> cols;
            for (std::size_t i = 0; i < 3; ++i)
                cols.push_back(f.w.tiles.at(front_hold_slot(f.w, reg, probe, fs.front(), i, 3)).grid_x);
            add_hub(f, f.at(cols[0], 1));
            add_hub(f, f.at(cols[1], 1));
            for (int k = 0; k < 3; ++k)
                (void)add_wide_unit(f, f.A, f.at(cols[0], 0), 40);
            stage_war(f, { f.at(cols[0] / 10 * 10, 3) });
            score_once(f.w);
            std::printf("  [info] slots at columns %d, %d, %d; cover across from them %d, %d, %d\n", cols[0], cols[1], cols[2],
                        cover_at(f.w, f.A, f.at(cols[0], 3)), cover_at(f.w, f.A, f.at(cols[1], 3)), cover_at(f.w, f.A, f.at(cols[2], 3)));
            check(pushing(f), "F13k two units on fed ground, one on share 0: one bad tile does not veto the front");
        }
        // (l) The defender's stack on the goal's every front tile does not hide the prize: the
        // push spreads to the empty ground beside it, and that ground is weighed as the goal's.
        {
            const auto beside = [&](bool goal_here) {
                wide f; build_wide(f, false);
                const int col = far_column(f);
                const int slot = (col + WW / 2) % WW;
                add_hub(f, f.at(col, 1));
                (void)add_wide_unit(f, f.A, f.at(col, 0), 40);
                const int block = slot / 10 * 10;
                for (int x = block; x < block + 10; ++x)
                    (void)add_wide_unit(f, f.B, f.at(x, 3), 1);
                const int other = (block + 30) % WW;
                stage_war(f, { f.at(goal_here ? block : other, 3) });
                score_once(f.w);
                return pushing(f);
            };
            check(beside(true), "F13l every front tile of the goal under a stack: the prize still reads, and it pushes beside it");
            (void)beside(false);
            check(!last_unfed, "F13m the same ground with the goal across the world: no unit is sent onto unfed ground (BL-1707)");
        }
        // (n, o) Peace returns. A unit left on a slot past the draw comes off the front through
        // the existing verb and marches to fed ground; one on a fed slot stays where it is.
        {
            wide f; build_wide(f, false);
            const int col = far_column(f);
            const int slot = (col + WW / 2) % WW;
            add_hub(f, f.at(col, 1));
            const std::vector<front> fs = current_fronts(f.w, f.A);
            const entity_id u = add_wide_unit(f, f.A, f.at(slot, 2), 40);
            (void)cmd_assign(f.w, reg, f.A, u, fs.front().key);
            world twin = f.w;
            score_once(f.w);
            score_once(twin);
            const unit_component& after = f.w.units.at(u);
            const int dest_cover = after.order.dest != null_entity ? cover_at(f.w, f.A, after.order.dest) : -1;
            check(after.front == null_entity && dest_cover >= 667 && f.w.state_hash(2) == twin.state_hash(2),
                  "F13n peace with a unit on a slot past the draw: it comes off the front and marches to fed ground; twins agree");

            wide g; build_wide(g, false);
            const int gslot = (far_column(g) + WW / 2) % WW;
            add_hub(g, g.at(gslot, 1));
            const std::vector<front> gs = current_fronts(g.w, g.A);
            const entity_id v = add_wide_unit(g, g.A, g.at(gslot, 2), 40);
            (void)cmd_assign(g.w, reg, g.A, v, gs.front().key);
            score_once(g.w);
            check(g.w.units.at(v).front == gs.front().key, "F13o peace with a unit on a fed slot: it stays on its front");
        }
        // (u) Mixed slots at peace, four units with only the last slot fed. Three come off and the
        // sum alone would call them back: with the fed one respaced onto a priced lone slot, a
        // joiner's own priced slot adds nothing to the sum. Read per slot, they stay off.
        {
            wide f; build_wide(f, false);
            const std::vector<front> fs = current_fronts(f.w, f.A);
            unit_component probe{};
            probe.owner = f.A;
            probe.type = static_cast<uint16_t>(row_named("Rifle Infantry"));
            std::vector<entity_id> us;
            std::vector<int> cols;
            for (std::size_t k = 0; k < 4; ++k)
                cols.push_back(f.w.tiles.at(front_hold_slot(f.w, reg, probe, fs.front(), k, 4)).grid_x);
            add_hub(f, f.at(cols[3], 1));
            for (std::size_t k = 0; k < 4; ++k)
            {
                us.push_back(add_wide_unit(f, f.A, f.at(cols[k], 2), 40));
                (void)cmd_assign(f.w, reg, f.A, us.back(), fs.front().key);
            }
            world twin = f.w;
            score_once(f.w);
            score_once(twin);
            int off = 0;
            bool off_to_fed = true;
            for (std::size_t k = 0; k < 3; ++k)
            {
                const unit_component& un = f.w.units.at(us[k]);
                off += un.front == null_entity ? 1 : 0;
                off_to_fed = off_to_fed && un.order.dest != null_entity && cover_at(f.w, f.A, un.order.dest) >= 667;
            }
            std::printf("  [info] slots at columns %d, %d, %d, %d: %d of three off the front\n", cols[0], cols[1], cols[2], cols[3], off);
            check(off == 3 && off_to_fed && f.w.units.at(us[3]).front == fs.front().key && f.w.state_hash(2) == twin.state_hash(2),
                  "F13u peace, mixed slots, several units: the priced three stay off and march to fed ground, the fed one stays; twins agree");
        }
        // (v, w) A goal stays worth the hunger on the way to it: at 2-3 steps and at the stated
        // range, a cover-0 tile scores nothing against the goal and the war marches. One past
        // the range it is plain ground, and the hunger holds it.
        {
            const auto steps_case = [&](int want, int& got) {
                wide f; build_wide(f, false);
                const int col = far_column(f);
                const int slot = (col + WW / 2) % WW;
                add_hub(f, f.at(col, 1));
                (void)add_wide_unit(f, f.A, f.at(col, 0), 40);
                entity_id goal = null_entity;
                for (int x = 0; x < WW && goal == null_entity; ++x)
                    if (tile_hex_steps(f.w, f.at(slot, 3), f.at(x, 5)) == want)
                        goal = f.at(x, 5);
                got = goal != null_entity ? tile_hex_steps(f.w, f.at(slot, 3), goal) : -1;
                province gp; gp.id = goal; gp.body = f.body; gp.tiles = { goal };
                f.w.provinces.provinces.push_back(gp);
                std::sort(f.w.provinces.provinces.begin(), f.w.provinces.provinces.end(),
                          [](const province& l, const province& r) { return l.id < r.id; });
                stage_war(f, { goal });
                score_once(f.w);
                return pushing(f);
            };
            int a = 0, b = 0, c = 0, d = 0;
            const bool at2 = steps_case(2, a), at3 = steps_case(3, b), at8 = steps_case(8, c), at9 = steps_case(9, d);
            check(a == 2 && at2, "F13v a goal 2 steps past a cover-0 tile: the war marches");
            check(b == 3 && at3, "F13w a goal 3 steps past it: the war marches");
            check(c == 8 && at8, "F13x a goal at the stated range, 8 steps: the war marches");
            (void)at9;
            int d9 = 0;
            (void)steps_case(9, d9);
            check(d == 9 && d9 == 9 && !last_unfed, "F13y one past the range: no unit is sent onto unfed ground (BL-1707)");
        }
        // (z, aa) A nation with no front at all falls back too; and a fall back is never an
        // attack: with a hostile stack on the tile it would have gone to, it goes elsewhere.
        {
            const auto no_fronts = [&](entity_id stack_on, entity_id& dest, bool& none) {
                wide f; build_wide(f, false);
                for (int y = 3; y < HH; ++y)
                    for (int x = 0; x < WW; ++x)
                    {
                        f.w.set_tile_nation(f.at(x, y), f.A);
                        f.w.nations.at(f.A).tiles.push_back(f.at(x, y));
                    }
                ++f.w.territory_generation;
                reanchor_fronts(f.w);
                add_hub(f, f.at(0, 1));
                const entity_id u = add_wide_unit(f, f.A, f.at(30, 1), 40);
                if (stack_on != null_entity)
                {
                    (void)add_wide_unit(f, f.B, stack_on, 1);
                    (void)declare_hostile(f.w, f.B, f.A);
                }
                none = current_fronts(f.w, f.A).empty();
                score_once(f.w);
                dest = f.w.units.at(u).order.dest;
                return dest != null_entity ? cover_at(f.w, f.A, dest) : -1;
            };
            entity_id first = null_entity, second = null_entity;
            bool none = false, none2 = false;
            const int cover1 = no_fronts(null_entity, first, none);
            const int cover2 = no_fronts(first, second, none2);
            check(none && cover1 >= 667, "F13aa a nation with no front at all: an idle unit on priced ground marches to fed ground");
            check(cover2 >= 667 && second != first, "F13z a fall back is never an attack: a hostile stack's tile is not fed ground");
        }
        // (cc) A fall back takes fed ground outside the capital province first: arriving there
        // posts a unit home for good (`score_nation_defence`).
        {
            wide f; build_wide(f, false);
            for (int y = 3; y < HH; ++y)
                for (int x = 0; x < WW; ++x)
                {
                    f.w.set_tile_nation(f.at(x, y), f.A);
                    f.w.nations.at(f.A).tiles.push_back(f.at(x, y));
                }
            ++f.w.territory_generation;
            reanchor_fronts(f.w);
            f.w.nations.at(f.A).capital_tile = f.at(0, 0);
            add_hub(f, f.at(0, 0));
            const entity_id u = add_wide_unit(f, f.A, f.at(30, 1), 40);
            f.w.units.at(u).position = f.at(30, 3);
            score_once(f.w);
            const entity_id dest = f.w.units.at(u).order.dest;
            check(dest != null_entity && cover_at(f.w, f.A, dest) >= 667
                      && f.w.provinces.province_of(dest) != f.w.provinces.province_of(f.at(0, 0)),
                  "F13cc a fall back takes fed ground outside the capital province first");
        }
        // The class-wall world: armour cannot enter a mountain unroaded. All A's; no front.
        const auto wall_world = [&](wide& f, recipe_registry& rr) {
            military_capability_params mp = rr.military();
            mp.terrain.rows[static_cast<std::size_t>(land_class::artillery)][static_cast<std::size_t>(class_terrain::mountain)]
                .blocked_unless_roaded = true;
            rr.set_military(mp);
            build_wide(f, false);
            for (int y = 3; y < HH; ++y)
                for (int x = 0; x < WW; ++x)
                {
                    f.w.set_tile_nation(f.at(x, y), f.A);
                    f.w.nations.at(f.A).tiles.push_back(f.at(x, y));
                }
            ++f.w.territory_generation;
            reanchor_fronts(f.w);
        };
        const auto score_with = [&](world& w, const recipe_registry& rr) {
            corp_ai_params p; p.cadence_k = 1;
            economy_report r;
            run_corp_strategic_step(w, rr, r, k_live_front_tick, p);
        };
        const auto add_gun = [&](wide& f, entity_id tile) {
            const entity_id u = add_wide_unit(f, f.A, tile, 40);
            f.w.units.at(u).type = static_cast<uint16_t>(modern_row_for(land_class::artillery));
            return u;
        };
        // (dd) The capital has its own asks: every fed tile outside it is ringed by mountains, so
        // a march refuses them, and there are more than the eight asks of them.
        {
            wide f; recipe_registry rr = reg; wall_world(f, rr);
            f.w.nations.at(f.A).capital_tile = f.at(0, 0);
            add_hub(f, f.at(0, 0));
            // BL-1843 (LP cost model): fed ground is within 6 of a ROAD, so the capital's road
            // runs along its row (columns -4..4) to put more than eight fed tiles inside the ring
            // - and none outside it, the ring's wall standing at +-10.
            for (int x = -4; x <= 4; ++x)
                f.w.tiles.at(f.at((x + WW) % WW, 0)).road_edges = road_edges_on_every_side(1);
            const auto mountain = [&](int x, int y) { f.w.tiles.at(f.at((x + WW) % WW, y)).landform = terrain_landform::mountain; };
            for (int x = -10; x <= 10; ++x)
                mountain(x, 3);
            for (int y = 4; y < HH; ++y)
            {
                mountain(-10, y);
                mountain(10, y);
            }
            int ringed = 0;
            for (int y = 4; y < HH; ++y)
                for (int x = -9; x <= 9; ++x)
                    ringed += cover_at(f.w, f.A, f.at((x + WW) % WW, y)) >= 667 ? 1 : 0;
            const entity_id u = add_gun(f, f.at(30, 4));
            score_with(f.w, rr);
            const entity_id dest = f.w.units.at(u).order.dest;
            std::printf("  [info] %d ringed fed tiles outside the capital\n", ringed);
            check(ringed > 8 && dest != null_entity && f.w.provinces.province_of(dest) == f.w.provinces.province_of(f.at(0, 0))
                      && cover_at(f.w, f.A, dest) >= 667,
                  "F13dd eight refused fed tiles do not spend the capital's asks: the fall back lands in the capital");
        }
        // (ee) Walled tiles are filtered before the asks: the near side of the fed ground is all
        // mountain, more than eight tiles of it, and the far side is taken.
        {
            wide f; recipe_registry rr = reg; wall_world(f, rr);
            add_hub(f, f.at(0, 1));
            int walled = 0;
            for (int y = 0; y < HH; ++y)
                for (int x = 1; x <= 12; ++x)
                {
                    walled += cover_at(f.w, f.A, f.at(x, y)) >= 667 ? 1 : 0;
                    f.w.tiles.at(f.at(x, y)).landform = terrain_landform::mountain;
                }
            const entity_id u = add_gun(f, f.at(20, 1));
            score_with(f.w, rr);
            const entity_id dest = f.w.units.at(u).order.dest;
            check(walled > 8 && dest != null_entity && cover_at(f.w, f.A, dest) >= 667 && f.w.tiles.at(dest).landform != terrain_landform::mountain,
                  "F13ee walled fed tiles spend no ask: the march finds the fed ground past them");
        }
        // (ff) The fall back reads the unit's own body: A's fed ground on another body is none
        // of this unit's, so it cannot stand fed and stays, for all the nation's ground.
        {
            wide f; recipe_registry rr = reg; wall_world(f, rr); // no front to take it
            const entity_id other = f.w.create_entity();
            body_component bc{};
            bc.name = "Other"; bc.type = body_type::planet; bc.grid_width = 4; bc.grid_height = 4;
            f.w.bodies[other] = bc;
            std::vector<entity_id> away;
            for (int y = 0; y < 4; ++y)
                for (int x = 0; x < 4; ++x)
                {
                    const entity_id t = f.w.create_entity();
                    tile_component tc{};
                    tc.body = other; tc.grid_x = x; tc.grid_y = y;
                    tc.substrate = terrain_substrate::rocky; tc.landform = terrain_landform::plains;
                    f.w.tiles[t] = tc;
                    f.w.set_tile_nation(t, f.A);
                    f.w.nations.at(f.A).tiles.push_back(t);
                    away.push_back(t);
                }
            add_hub(f, away[5]);
            const entity_id u = add_wide_unit(f, f.A, f.at(30, 1), 40);
            const int away_cover = cover_at(f.w, f.A, away[0]);
            score_once(f.w);
            check(away_cover >= 667 && f.w.units.at(u).order.dest == null_entity,
                  "F13ff fed ground on another body: no fall back");
        }
        // (gg) ANY other nation's stack keeps a fall back off the tile, at peace too.
        {
            const auto with_stack = [&](entity_id stack_on, entity_id& dest) {
                wide f; build_wide(f, false);
                for (int y = 3; y < HH; ++y)
                    for (int x = 0; x < WW; ++x)
                    {
                        f.w.set_tile_nation(f.at(x, y), f.A);
                        f.w.nations.at(f.A).tiles.push_back(f.at(x, y));
                    }
                ++f.w.territory_generation;
                reanchor_fronts(f.w);
                add_hub(f, f.at(0, 1));
                const entity_id u = add_wide_unit(f, f.A, f.at(30, 1), 40);
                if (stack_on != null_entity)
                    (void)add_wide_unit(f, f.C, stack_on, 1);
                score_once(f.w);
                dest = f.w.units.at(u).order.dest;
                return dest != null_entity ? cover_at(f.w, f.A, dest) : -1;
            };
            entity_id first = null_entity, second = null_entity;
            (void)with_stack(null_entity, first);
            const int cover2 = with_stack(first, second);
            check(cover2 >= 667 && second != first, "F13gg a stack of a nation at peace: its tile is not fed ground either");
        }
        // (hh) A joiner refused on the sum alone: its own slot is fed, but one more unit respaces
        // the fed lone member onto a priced slot.
        {
            wide f; build_wide(f, false);
            const std::vector<front> fs = current_fronts(f.w, f.A);
            unit_component probe{};
            probe.owner = f.A;
            probe.type = static_cast<uint16_t>(row_named("Rifle Infantry"));
            const front& fr = fs.front();
            const entity_id lone = front_hold_slot(f.w, reg, probe, fr, 0, 1);
            const entity_id second = front_hold_slot(f.w, reg, probe, fr, 1, 2);
            const int lx = f.w.tiles.at(lone).grid_x, sx = f.w.tiles.at(second).grid_x;
            int d = sx - lx;
            if (d > WW / 2) d -= WW;
            if (d < -WW / 2) d += WW;
            const int hub_col = (lx + d / 2 + WW) % WW;
            add_hub(f, f.at(hub_col, 2));
            // BL-1843 (LP cost model): a unit is fed within 6 of a ROAD, not by a hub's fading
            // reach, so the road runs along row 2 from the lone slot's column to the second's:
            // both stand fed, and the slot the member is respaced onto lies past it.
            for (int k = 0; k <= std::abs(d); ++k)
                f.w.tiles.at(f.at((lx + (d < 0 ? -k : k) + WW) % WW, 2)).road_edges = road_edges_on_every_side(1);
            const entity_id a = add_wide_unit(f, f.A, lone, 40);
            (void)cmd_assign(f.w, reg, f.A, a, fr.key);
            const entity_id b = add_wide_unit(f, f.A, f.at(hub_col, 0), 40); // the higher id: slot 1 of 2
            const entity_id first = front_hold_slot(f.w, reg, probe, fr, 0, 2);
            const int c_second = cover_at(f.w, f.A, second), c_first = cover_at(f.w, f.A, first);
            const int c_lone = cover_at(f.w, f.A, lone);
            std::printf("  [info] joiner's own slot cover %d, the lone member's %d, the member respaced onto cover %d\n",
                        c_second, c_lone, c_first);
            score_once(f.w);
            check(c_second >= 667 && c_lone >= 667 && c_first < 667 && f.w.units.at(b).front == null_entity
                      && f.w.units.at(a).front == fr.key,
                  "F13hh its own slot fed, the member respaced onto priced ground: refused on the sum alone");
        }
        // (ii) No slot at all on a no-reason front: where it stands is priced, and it comes off.
        {
            // Every span tile a roadless mountain the gun cannot enter: water no longer enters
            // a span (Ben, 2026-11-09), so a class wall is how a front has no slot. The mutation
            // is wall_world's; its whole-world handover is not wanted here.
            wide f; recipe_registry rr = reg;
            {
                military_capability_params mp = rr.military();
                mp.terrain.rows[static_cast<std::size_t>(land_class::artillery)][static_cast<std::size_t>(class_terrain::mountain)]
                    .blocked_unless_roaded = true;
                // BL-1643 (missile silos): a gun reaching 2 tiles is a battery and stands
                // behind the line, off the mountains, so it would have a tile. A 1-tile gun is
                // a line unit, which is what this row is about: a front with no slot for it.
                mp.artillery.base_range = 1;
                rr.set_military(mp);
            }
            build_wide(f, false);
            for (int x = 0; x < WW; ++x)
                f.w.tiles.at(f.at(x, 2)).landform = terrain_landform::mountain;
            ++f.w.territory_generation;
            reanchor_fronts(f.w);
            add_hub(f, f.at(0, 0));
            const entity_id u = add_gun(f, f.at(30, 1));
            const front fr = nation_fronts(f.w, f.A).front();
            (void)cmd_assign(f.w, reg, f.A, u, fr.key);
            const entity_id was = f.w.units.at(u).front;
            score_with(f.w, rr);
            const entity_id dest = f.w.units.at(u).order.dest;
            check(was != null_entity && f.w.units.at(u).front == null_entity && dest != null_entity && cover_at(f.w, f.A, dest) >= 667,
                  "F13ii a no-reason front with no slot for the unit: priced where it stands, it comes off to fed ground");
        }
        // (kk) THE CLOCK (Ben, 2026-11-09): a nation not due this quarter still scores its
        // fronts, and nothing else. B has one unit in its capital province (the defence pass
        // would post it) and one away from it (the front pass would take it).
        {
            const auto clock_world = [&](wide& f, entity_id& home, entity_id& away) {
                build_wide(f, false);
                f.w.nations.at(f.B).capital_tile = f.at(0, 3);
                war_record rec; rec.declarer = f.A; rec.defender = f.B; rec.declarer_goals = { f.at(0, 3) };
                f.w.wars[{ f.A, f.B }] = rec;
                (void)declare_hostile(f.w, f.A, f.B);
                (void)declare_hostile(f.w, f.B, f.A);
                home = add_wide_unit(f, f.B, f.at(5, 4), 40);
                away = add_wide_unit(f, f.B, f.at(25, 3), 40);
            };
            corp_ai_params p; p.cadence_k = 1000;
            int not_due = -1, due = -1;
            {
                wide probe; entity_id h = null_entity, a = null_entity; clock_world(probe, h, a);
                // Quarter ticks only (BL-1642): fronts score on a quarter's last month.
                for (int t = k_live_front_tick; t < k_live_front_tick + 6000 && (not_due < 0 || due < 0);
                     t += k_econ_ticks_per_quarter)
                    (corp_strategic_eval_due(probe.w, probe.B, t, p) ? due : not_due) = t;
            }
            check(not_due >= 0 && due >= 0, "F13clock0 the fixture finds a due and a not-due quarter");
            wide nd; entity_id nh = null_entity, na = null_entity; clock_world(nd, nh, na);
            economy_report r1;
            run_corp_strategic_step(nd.w, reg, r1, not_due, p);
            const bool listed = std::find(r1.corps_evaluated.begin(), r1.corps_evaluated.end(), nd.B) != r1.corps_evaluated.end();
            check(!listed && nd.w.units.at(na).front != null_entity,
                  "F13clock a nation not due this quarter still scores its fronts: the idle unit is assigned");
            check(nd.w.units.at(nh).defend_province == no_province,
                  "F13clock2 and only its fronts: the defence pass did not post the capital's unit");
            wide dd; entity_id dh = null_entity, da = null_entity; clock_world(dd, dh, da);
            economy_report r2;
            run_corp_strategic_step(dd.w, reg, r2, due, p);
            check(dd.w.units.at(dh).defend_province != no_province,
                  "F13clock3 the same world on a due quarter does post it: the row can see the pass");
            // F13clock4 (BL-1642): "every quarter" on the monthly tick - a month that is not
            // a quarter's last scores no fronts, so the idle unit stays unassigned.
            wide nq; entity_id qh = null_entity, qa = null_entity; clock_world(nq, qh, qa);
            economy_report r3;
            run_corp_strategic_step(nq.w, reg, r3, not_due - 1, p);
            check(!is_quarter_tick(not_due - 1) && nq.w.units.at(qa).front == null_entity,
                  "F13clock4 a month that is not a quarter's last scores no fronts: the idle unit waits");
        }
        // (jj, jj2) A unit that cannot stand fed, already on a no-reason front: the joiner's test.
        // A slot costlier than standing takes it off; one no costlier leaves it there.
        {
            const auto member = [&](bool road_end) {
                wide f; build_wide(f, false);
                const int col = far_column(f);
                const int slot = (col + WW / 2) % WW;
                entity_id at = f.at(slot, 2);
                if (road_end)
                {
                    add_hub(f, f.at(col, 0));
                    for (int k = 0; k <= 11; ++k)
                        f.w.tiles.at(f.at((col + k) % WW, 0)).road_edges = road_edges_on_every_side(1);
                    at = f.at((col + 13) % WW, 0);
                    for (int y = 0; y < 3; ++y)
                        for (int x = 0; x < WW; ++x)
                            if (cover_at(f.w, f.A, f.at(x, y)) >= 667)
                                (void)add_wide_unit(f, f.C, f.at(x, y), 1);
                    (void)declare_hostile(f.w, f.A, f.C); // and no peace with them to read past
                }
                const std::vector<front> fs = current_fronts(f.w, f.A);
                const entity_id u = add_wide_unit(f, f.A, at, 40);
                (void)cmd_assign(f.w, reg, f.A, u, fs.front().key);
                const entity_id was = f.w.units.at(u).front;
                score_once(f.w);
                return std::make_pair(was != null_entity, f.w.units.at(u).front == was);
            };
            const auto off = member(true), stays = member(false);
            check(off.first && !off.second, "F13jj no fed ground to go to, a slot costlier than standing: it comes off a no-reason front");
            check(stays.first && stays.second, "F13jj2 no fed ground, a slot no costlier than standing: it stays");
        }
        // (kk, kk2) The 3:2 reads the target's cover, not the rationed share. A full stock on fed
        // ground, its target past the draw: the same men, the pool whole or empty, the same call;
        // and it takes the hungry step though its own share reads whole.
        {
            const auto fed_stand = [&](int share, int margin_permille, bool& valid) {
                wide f; build_wide(f, false);
                const int slot = (far_column(f) + WW / 2) % WW;
                const entity_id target = f.at(slot, 3);
                int hub_col = -1;
                // BL-1843 (LP cost model): a unit is fed within 6 of a road (the 8-tile draw is
                // retired), so the road stands just past 6 from the target and within 6 of the stand.
                for (int k = 1; k < 20 && hub_col < 0; ++k)
                    if (tile_hex_steps(f.w, target, f.at((slot + k) % WW, 1)) > lp_offroad_draw_steps)
                        hub_col = (slot + k) % WW;
                add_hub(f, f.at(hub_col, 1));
                const entity_id stand = f.at((slot + 1) % WW, 2);
                const entity_id u = add_wide_unit(f, f.A, stand, 40);
                f.w.units.at(u).lp_share_permille = share;
                const int64_t raw = unit_strength(f.w, f.w.units.at(u));
                unit_component one{};
                one.count = 1;
                one.type = static_cast<uint16_t>(row_named("Rifle Infantry"));
                const int64_t per_man = std::max<int64_t>(1, unit_strength(f.w, one));
                const int men = static_cast<int>((raw * margin_permille / 1000 * 2 - 1) / 3 / per_man);
                for (int x = 0; x < WW; ++x)
                    (void)add_wide_unit(f, f.B, f.at(x, 3), men);
                valid = cover_at(f.w, f.A, stand) >= 667 && cover_at(f.w, f.A, target) == 0;
                stage_war(f, all_goals(f));
                score_once(f.w);
                return pushing(f);
            };
            bool v1 = false, v2 = false, v3 = false;
            const bool whole = fed_stand(1000, 1000, v1), rationed = fed_stand(0, 1000, v2);
            const bool sized = fed_stand(1000, 850, v3);
            check(v1 && v2 && whole == rationed, "F13kk the same force and cover, its supply bill paid whole or not at all (share 1000 or 0): the same decision");
            bool vw = false, vs = false;
            (void)fed_stand(1000, 1000, vw);
            const bool unfed_whole = last_unfed;
            (void)fed_stand(1000, 850, vs);
            (void)whole; (void)sized;
            check(v1 && v3 && vw && vs && !unfed_whole && !last_unfed,
                  "F13kk2 a full stock on a fed tile, its target on cover 0: never sent onto it, at either margin (BL-1707)");
        }
        // (bb) A unit on the neighbour's ground under a bare hostility takes no ground, and pays
        // for where it stands. Alone, it is not worth a push.
        {
            wide f; build_wide(f, false);
            const int col = far_column(f);
            const int slot = (col + WW / 2) % WW;
            add_hub(f, f.at(col, 1));
            const std::vector<front> fs = current_fronts(f.w, f.A);
            const entity_id u = add_wide_unit(f, f.A, f.at(slot, 4), 40);
            (void)declare_hostile(f.w, f.A, f.B);
            (void)cmd_assign(f.w, reg, f.A, u, fs.front().key);
            f.w.units.at(u).order = {};
            f.w.units.at(u).position = f.at(slot, 4);
            score_once(f.w);
            check(!pushing(f), "F13bb on the neighbour's ground under a bare hostility: priced where it stands, and it holds");
        }
    }

    // -----------------------------------------------------------------------
    // F14 - BL-1707 (MILITARY.md § Fronts, "A push stops where supply stops"; Ben,
    // 2026-11-19). A push target must be ground the unit would be fed on; with none, the
    // unit holds its slot and the front is marked halted for the card. Every nation alike.
    std::printf("\nF14 - a push stops where supply stops\n");
    {
        const auto at_war_pushing = [&](fixture& f) {
            reanchor_fronts(f.w);
            std::vector<entity_id> us;
            for (int x : { 2, 6, 10 })
                us.push_back(add_unit(f, f.A, f.at(x, 0)));
            for (const entity_id u : us)
                (void)cmd_assign(f.w, reg, f.A, u, f.at(0, 2));
            war_record rec; rec.declarer = f.A; rec.defender = f.B; rec.declarer_goals = { f.block(1) };
            f.w.wars[{ f.A, f.B }] = rec;
            (void)declare_hostile(f.w, f.A, f.B);
            (void)declare_hostile(f.w, f.B, f.A);
            const entity_id key = nation_fronts(f.w, f.A).front().key;
            (void)cmd_order(f.w, reg, f.A, key, 1);
            step(f.w, reg, 10);
            bool crossed = false;
            for (const entity_id u : us)
                crossed = crossed || owner(f.w, f.w.units.at(u).position) == f.B || f.w.tile_occupied(f.w.units.at(u).position);
            return std::make_pair(crossed, key);
        };
        fixture bare; build(bare); // no network: nothing across is fed
        const auto [crossed_bare, key_bare] = at_war_pushing(bare);
        const bool still_push = front_order_of(bare.w, bare.A, key_bare) == front_order::push;
        check(!crossed_bare && bare.w.tile_rightful_owner.empty(),
              "F14a at war with push ordered and no fed ground across: no unit leaves its own ground");
        check(still_push, "F14b the front's order stays push: no halt is applied, each unit holds on its own");
        bool on_slots = true;
        for (const auto& [uid, u] : bare.w.units)
            if (u.owner == bare.A)
                on_slots = on_slots && owner(bare.w, u.position) == bare.A;
        check(on_slots, "F14c the units hold on their own side of the span");

        fixture fed; build(fed); feed(fed);
        const auto [crossed_fed, key_fed] = at_war_pushing(fed);
        check(crossed_fed && !fed.w.tile_rightful_owner.empty(), "F14d the same war with fed ground across: the push marches and occupies");
        {
            unit_draw_memo memo;
            int unfed_occupied = 0;
            for (const auto& [t, rightful] : fed.w.tile_rightful_owner)
                if (fed.w.tile_controller(t) == fed.A && !push_target_fed(fed.w, reg, memo, fed.A, t))
                    ++unfed_occupied;
            check(unfed_occupied == 0, "F14f every tile the push took is ground A's units are fed on");
        }
        fixture twin; build(twin); feed(twin);
        (void)at_war_pushing(twin);
        check(twin.w.state_hash(7) == fed.w.state_hash(7), "F14g the supplied push replays: twins hash alike");
        (void)key_bare; (void)key_fed;
    }

    std::printf("\nF15 - a push keeps its line: lanes and supported ground (Ben, 2026-11-27)\n");
    {
        const auto stage = [&](fixture& f) {
            war_record rec; rec.declarer = f.A; rec.defender = f.B; rec.declarer_goals = { f.block(1) };
            f.w.wars[{ f.A, f.B }] = rec;
            (void)declare_hostile(f.w, f.A, f.B);
            (void)declare_hostile(f.w, f.B, f.A);
        };
        const auto below = [&](const fixture& f, entity_id t) { // the row-3 tile under a row-2 tile
            const tile_component& tc = f.w.tiles.at(t);
            return f.at(tc.grid_x, 3);
        };

        // F15a-b LANES: two line units at their slots; every tile across held by 10 men
        // but one EMPTY tile in unit 0's lane. The old rule sent both to the empty tile.
        {
            fixture f; build(f); feed(f);
            reanchor_fronts(f.w);
            stage(f);
            const front fr = nation_fronts(f.w, f.A).front();
            const std::vector<entity_id> slots = expected_slots(fr, 2);
            std::vector<entity_id> us = { add_unit(f, f.A, slots[0]), add_unit(f, f.A, slots[1]) };
            std::sort(us.begin(), us.end());
            const entity_id empty = below(f, slots[0]);
            for (int x = 0; x < W; ++x)
                if (f.at(x, 3) != empty)
                    (void)add_unit(f, f.B, f.at(x, 3), 10);
            const std::vector<entity_id> tg = front_push_tiles(f.w, reg, fr, us);
            check(tg.size() == 2 && tg[0] == empty,
                  "F15a unit 0 takes the empty tile in its own lane");
            bool in_lane = tg.size() == 2 && tg[1] != null_entity && tg[1] != empty;
            if (in_lane)
                in_lane = tile_hex_steps(f.w, slots[1], tg[1]) <= tile_hex_steps(f.w, slots[0], tg[1]);
            check(in_lane, "F15b unit 1 does not leave its lane for it: its target is nearer its own slot");
        }

        // F15c-d SUPPORTED GROUND: A has taken one tile across (occupied); the rest of the
        // first row is held by 10 men a tile, so the EMPTY tiles beyond the tip are the
        // weakest. They touch only the tip, so no unit is sent onto them - the line widens.
        {
            fixture f; build(f); feed(f);
            reanchor_fronts(f.w);
            stage(f);
            const front fr0 = nation_fronts(f.w, f.A).front();
            const std::vector<entity_id> slots = expected_slots(fr0, 3);
            const entity_id tip = below(f, slots[1]);
            occupy(f.w, tip, f.A);
            ++f.w.territory_generation;
            reanchor_fronts(f.w);
            for (int x = 0; x < W; ++x)
                if (f.at(x, 3) != tip)
                    (void)add_unit(f, f.B, f.at(x, 3), 10);
            std::vector<entity_id> us;
            for (const entity_id s : slots) us.push_back(add_unit(f, f.A, s));
            std::sort(us.begin(), us.end());
            const front fr = nation_fronts(f.w, f.A).front();
            const std::vector<entity_id> tg = front_push_tiles(f.w, reg, fr, us);
            int beyond = 0, any = 0;
            for (const entity_id t : tg)
                if (t != null_entity)
                {
                    ++any;
                    if (f.w.tiles.at(t).grid_y > 3) ++beyond;
                }
            check(any > 0 && beyond == 0, "F15c no push target lies beyond the tip: every one is on the first row");
            const entity_id weakest = front_push_target(f.w, fr);
            check(weakest != null_entity && f.w.tiles.at(weakest).grid_y == 3,
                  "F15d the AI's push reading (the weakest tile) skips the unsupported ground too");
        }

        // F15e-f THE LINE MOVES TOGETHER: four units push at war for 20 days into empty
        // ground. Every unit standing across stands on a tile with at least 2 neighbours its
        // nation controls, and the push still takes ground.
        {
            fixture f; build(f); feed(f);
            reanchor_fronts(f.w);
            std::vector<entity_id> us;
            for (int x : { 1, 4, 7, 10 }) us.push_back(add_unit(f, f.A, f.at(x, 0)));
            for (const entity_id u : us) (void)cmd_assign(f.w, reg, f.A, u, f.at(0, 2));
            stage(f);
            (void)cmd_order(f.w, reg, f.A, nation_fronts(f.w, f.A).front().key, 1);
            const grid_index gi(f.w);
            int exposed = 0, deepest = 0;
            for (int d = 0; d < 20; ++d)
            {
                step(f.w, reg, 1);
                for (const entity_id u : us)
                {
                    const entity_id at = f.w.units.at(u).position;
                    if (f.w.tile_legal_owner(at) != f.B) continue; // BL-1772: across is B's rightful ground
                    deepest = std::max(deepest, f.w.tiles.at(at).grid_y);
                    int ours = 0;
                    for (const entity_id n : gi.neighbours(f.w, at))
                        if (f.w.tile_controller(n) == f.A) ++ours;
                    if (ours < 2) ++exposed;
                }
            }
            std::printf("        deepest row reached %d; unit-days on unsupported ground %d\n", deepest, exposed);
            check(exposed == 0, "F15e no unit ever stood on a tile with fewer than 2 controlled neighbours");
            check(deepest >= 4, "F15f the push still went on past the first row");
        }

        // F15g THROUGH A GAP: B holds the first row with 200 men a tile but for one empty
        // tile. The old rule poured the line through the gap into the empty ground behind;
        // now a unit takes the gap and none steps past it while its flanks are B's.
        {
            fixture f; build(f); feed(f);
            reanchor_fronts(f.w);
            std::vector<entity_id> us;
            for (int x : { 1, 4, 7, 10 }) us.push_back(add_unit(f, f.A, f.at(x, 0)));
            for (const entity_id u : us) (void)cmd_assign(f.w, reg, f.A, u, f.at(0, 2));
            for (int x = 0; x < W; ++x)
                if (x != 5)
                    (void)add_unit(f, f.B, f.at(x, 3), 200);
            stage(f);
            (void)cmd_order(f.w, reg, f.A, nation_fronts(f.w, f.A).front().key, 1);
            const grid_index gi(f.w);
            int exposed = 0, past = 0;
            for (int d = 0; d < 10; ++d)
            {
                step(f.w, reg, 1);
                for (const entity_id u : us)
                {
                    const entity_id at = f.w.units.at(u).position;
                    if (f.w.tiles.at(at).grid_y > 3) ++past;
                    if (f.w.tile_legal_owner(at) != f.B) continue; // BL-1772: across is B's rightful ground
                    int ours = 0;
                    for (const entity_id n : gi.neighbours(f.w, at))
                        if (f.w.tile_controller(n) == f.A) ++ours;
                    if (ours < 2) ++exposed;
                }
            }
            std::printf("        unit-days past the gap %d; on unsupported ground %d\n", past, exposed);
            check(past == 0 && exposed == 0, "F15g no unit runs through the gap into B's rear");
        }
    }

    std::printf("\n%d checks, %d failures\n", checks, failures);
    std::printf(failures == 0 ? "ALL PASS (0 failures)\n" : "FAILURES\n");
    return failures == 0 ? 0 : 1;
}
