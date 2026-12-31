// ---------------------------------------------------------------------------
// BL-467 — battle state in world: the engagement trigger and the step. No SDL/Lua
// ---------------------------------------------------------------------------
// RE-POINTED 2026-10-27 (BL-1443, tile contact; MILITARY.md § Battles). The
// province co-presence trigger these rows were written against is gone: a battle
// now opens when a march tries to step onto a tile a hostile nation's units hold,
// and it is fought over that DEFENDED tile. So the fixture stands the two forces
// on ADJACENT tiles, not on one (two nations never share a tile), and a battle is
// opened by a march (B1) or by `open_tile_battle` directly (the rest — the march
// that makes the attack is tile_contact_harness's subject). Every row still
// asserts what it asserted; where it named the province key it names the tile.
//
//   B1  A FIGHT ACTUALLY HAPPENS: a march onto the defender's tile opens it, and
//       the real tick (run_economy_step) kills men.
//   B1c ...and a march toward a NON-hostile stack opens nothing.
//   B2  OPENING IS ORDER-INDEPENDENT: twin worlds produce identical battle sets.
//   B3  ONE BATTLE PER NATION PAIR PER TILE; mutual hostility does not open two.
//   B4  THE SEED FOLDS THE TILE, and role order still matters.
//   B5  PER-UNIT HITS CONSERVE: distributed losses equal the requested total.
//   B6  DETERMINISM BY IN-MEMORY REPLAY.
//   B7  THE GROUND IS THE DEFENDED TILE — not the defender's best tile nearby.
//   B8  WITHDRAWAL IS NAMED BY TILE, AND A REJECTED REQUEST MUTATES NOTHING.
//   B9  A UNIT IN CONTACT CANNOT MARCH.
//   B10-B14 the dispatch record and its text.
//   B15 BL-569: A DECISIVE CLOSE MOVES world::province_holder (the defended
//       tile's province) to the winner.
//   B16 NO ROUND CAP (Ben, 2026-10-29): a battle past the old six-round cap
//       fights on, ends only on a break or a withdrawal - never a stalemate -
//       and leaves the province holder untouched while it runs.
//   B17 open_tile_battle is ENTITY-ID-AGNOSTIC: it opens a battle with no stance
//       row (the capability the retired mercenary trigger used).
//   B18-B22 retreat, morale, recovery, a quiet world, a unit in two battles.
//
// Run: battle_engagement_harness
// ---------------------------------------------------------------------------

#include "core/battle_dispatch_text.cpp" // the builder compiles only src/world
#include "core/battle_dispatch_text.hpp" // BL-468: the phrase bank, testable because it is its own TU
#include "world/air_combat.hpp" // BL-1426: run_air_missions, the repair pass
#include "world/battle_system.hpp"
#include "world/corp_command.hpp"
#include "world/economy_system.hpp"
#include "world/logistics.hpp"
#include "world/province.hpp"
#include "world/recipe_registry.hpp"
#include "world/stance.hpp"
#include "world/terrain_combat.hpp"
#include "world/unit_roster.hpp" // unit_to_stack_entry -- B15/B16's hand-built battle state
#include "world/world.hpp"
#include "world/world_save.hpp" // the walked retreat's flag round-trips the save

#include <algorithm>
#include <cstdio>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

int failures = 0;
int checks   = 0;

void check(bool ok, const std::string& what)
{
    ++checks;
    if (!ok) ++failures;
    std::printf("  %s  %s\n", ok ? "PASS" : "FAIL", what.c_str());
}

constexpr uint32_t PARTITION_SEED = 0xB467u;
constexpr uint16_t ROW_INFANTRY   = 0;

entity_id make_grid_body(world& w, int gw, int gh)
{
    const entity_id body = w.create_entity();
    body_component bc{};
    bc.grid_width  = gw;
    bc.grid_height = gh;
    w.bodies[body] = bc;
    for (int r = 0; r < gh; ++r)
        for (int c = 0; c < gw; ++c)
        {
            const entity_id t = w.create_entity();
            tile_component tc{};
            tc.body          = body;
            tc.grid_x        = c;
            tc.grid_y        = r;
            tc.substrate     = terrain_substrate::sedimentary;
            tc.cover         = terrain_cover::grass;
            tc.cover_density = 150;
            tc.landform      = terrain_landform::plains;
            tc.habitability  = 0.5f;
            w.tiles[t]       = tc;
        }
    return body;
}

entity_id add_corp(world& w, const char* name)
{
    // BL-1407: every belligerent is a nation (the corporation retired).
    const entity_id c = w.create_entity();
    nation_component cc{};
    cc.name     = name;
    cc.treasury = 10000.0f;
    w.nations[c] = cc;
    return c;
}

entity_id add_unit(world& w, entity_id corp, entity_id tile, int count = 500)
{
    const entity_id u = w.create_entity();
    unit_component uc{};
    uc.owner    = corp;
    uc.position = tile;
    uc.count    = count;
    uc.type     = ROW_INFANTRY;
    w.units[u]  = uc;
    return u;
}

entity_id tile_at(world& w, entity_id body, int c, int r)
{
    const auto& g = body_tile_grid(w, body);
    const int   gw = w.bodies.at(body).grid_width;
    return g[static_cast<std::size_t>(r * gw + c)];
}

/// OWN GROUND, WALKED (Ben, 2026-11-27): a beaten unit falls back only onto ground its
/// nation controls, so a row about a retreat gives @p nation the tiles around @p tile
/// (and the tile itself), every one but @p skip.
void own_around(world& w, entity_id tile, entity_id nation, const std::set<entity_id>& skip)
{
    if (skip.count(tile) == 0)
        w.set_tile_nation(tile, nation);
    for (int side = 0; side < 6; ++side)
        if (const entity_id n = road_edge_neighbour(w, tile, side); n != null_entity && skip.count(n) == 0)
            w.set_tile_nation(n, nation);
}

/// A body with two nations' units on ADJACENT tiles: the attacker's at (2,2), the
/// defender's at (3,2) — a step a march takes. `tile` is the defended tile.
struct fixture
{
    world     w;
    entity_id body = null_entity;
    entity_id att = null_entity, def = null_entity;
    entity_id ua = null_entity, ub = null_entity;
    entity_id tile = null_entity;   ///< the defender's tile: the battle's identity and ground
    uint32_t  province = 0;         ///< the province that tile lies in
};

void build_fixture(fixture& f, bool declare = true)
{
    f.body = make_grid_body(f.w, 6, 6);
    build_province_partition(f.w, PARTITION_SEED);
    f.att = add_corp(f.w, "Attacker");
    f.def = add_corp(f.w, "Defender");
    f.ua   = add_unit(f.w, f.att, tile_at(f.w, f.body, 2, 2));
    f.tile = tile_at(f.w, f.body, 3, 2);
    f.ub   = add_unit(f.w, f.def, f.tile);
    f.province = f.w.provinces.province_of(f.tile);
    if (declare)
        declare_hostile(f.w, f.att, f.def);
}

/// Give the defender one tile of its own beside the defended one, out of its province where there is
/// one: a beaten unit with nowhere to fall back to fights on instead of breaking (Ben, 2026-12-31),
/// and the rows that call this are about a break.
void give_way_out(fixture& f)
{
    entity_id pick = null_entity;
    for (int side = 0; side < 6; ++side)
    {
        const entity_id n = road_edge_neighbour(f.w, f.tile, side);
        if (n == null_entity || n == f.w.units.at(f.ua).position)
            continue;
        if (pick == null_entity || (f.w.provinces.province_of(pick) == f.province && f.w.provinces.province_of(n) != f.province))
            pick = n;
    }
    if (pick != null_entity)
    {
        f.w.set_tile_nation(pick, f.def);
        (void)lay_road_edge(f.w, f.tile, road_side_between(f.w, f.tile, pick), 1); // a diagonal step needs a road
    }
}

/// Open the fixture's battle the way a march's attack does — `ua` attacking `tile`.
bool engage(fixture& f, int tick = 0)
{
    return open_tile_battle(f.w, tick, f.tile, f.att, f.def, { f.ua });
}

/// The authored per-class march points (scripts/economy.lua; MILITARY.md §
/// Marching) — a default registry carries zeros, which marches nothing.
recipe_registry make_registry()
{
    recipe_registry reg;
    military_capability_params mp = reg.military();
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

int total_men(const world& w)
{
    int n = 0;
    for (const auto& kv : w.units) n += std::max(0, kv.second.count);
    return n;
}

corp_command march_cmd(entity_id corp, entity_id unit, entity_id tile)
{
    corp_command cmd{};
    cmd.corp = corp; cmd.as_nation = corp;
    cmd.verb = corp_verb::march_unit; cmd.subject = unit; cmd.tile = tile;
    return cmd;
}

} // namespace

int main()
{
    std::printf("=== battle engagement (BL-467; tile contact, BL-1443) ===\n");
    const recipe_registry reg = make_registry();

    // -----------------------------------------------------------------------
    std::printf("\nB1 — a fight actually happens: a march onto the defender's tile, then the real tick\n");
    {
        fixture f;
        build_fixture(f);
        const int before = total_men(f.w);
        check(f.w.battles.empty(), "B1 setup: no battle exists before the march");
        check(apply_corp_command(f.w, reg, march_cmd(f.att, f.ua, f.tile)) == corp_command_result::applied,
              "B1 setup: the attacker is ordered onto the defender's tile");
        // The march pass with no Logistic Point resolve handed in (the fixture's
        // nations make none); the real tick then steps the battle it opened.
        const unit_march_tick mt = run_unit_march(f.w, reg);
        check(mt.attacks == 1 && mt.battles_opened == 1 && f.w.battles.size() == 1
                  && f.w.battles.front().tile == f.tile,
              "B1a THE TRIGGER FIRED — the step onto a hostile stack's tile opened a battle over it");
        check(f.w.units.at(f.ua).position == tile_at(f.w, f.body, 2, 2),
              "B1b ...and the attacker stopped on its own tile (two nations never share one)");
        run_economy_step(f.w, reg);
        const int after = total_men(f.w);
        std::printf("        men %d -> %d over one tick\n", before, after);
        check(after < before,
              "B1c MEN DIED. Losses reached unit_component::count through the tick, not a direct resolver call");
    }

    // -----------------------------------------------------------------------
    std::printf("\nB1d — and it does NOT fire without hostility\n");
    {
        fixture f;
        build_fixture(f, /*declare=*/false);
        const int before = total_men(f.w);
        (void)apply_corp_command(f.w, reg, march_cmd(f.att, f.ua, f.tile));
        const unit_march_tick mt = run_unit_march(f.w, reg);
        run_economy_step(f.w, reg);
        check(f.w.battles.empty() && total_men(f.w) == before && mt.attacks == 0 && mt.blocked == 1
                  && f.w.units.at(f.ua).position != f.tile,
              "B1d a march onto a NEUTRAL stack is blocked, not an attack (the trigger is stance, not contact)");
    }

    // -----------------------------------------------------------------------
    std::printf("\nB2 — opening is order-independent\n");
    {
        fixture a, b;
        build_fixture(a);
        build_fixture(b);
        engage(a); engage(b);
        run_economy_step(a.w, reg);
        run_economy_step(b.w, reg);
        bool same = a.w.battles.size() == b.w.battles.size();
        for (std::size_t i = 0; same && i < a.w.battles.size(); ++i)
            same = a.w.battles[i].tile == b.w.battles[i].tile
                && a.w.battles[i].attacker == b.w.battles[i].attacker
                && a.w.battles[i].defender == b.w.battles[i].defender;
        check(same, "B2  twin worlds produce the same battle set, in the same order");
    }

    // -----------------------------------------------------------------------
    std::printf("\nB3 — one battle per nation pair per tile\n");
    {
        fixture f;
        build_fixture(f);
        // A second unit for each side, and mutual hostility, must not open a second
        // battle over the tile — in either role order.
        const entity_id ua2 = add_unit(f.w, f.att, tile_at(f.w, f.body, 2, 2));
        add_unit(f.w, f.def, f.tile);
        declare_hostile(f.w, f.def, f.att); // now mutual
        check(engage(f), "B3 setup: the first attack opens");
        check(!open_tile_battle(f.w, 0, f.tile, f.att, f.def, { ua2 }) && f.w.battles.size() == 1,
              "B3a a second attack onto the same tile by the same pair does not reopen");
        check(!open_tile_battle(f.w, 0, f.tile, f.def, f.att, { ua2 }) && f.w.battles.size() == 1,
              "B3b ...nor does the reverse direction");
        const active_battle& b = f.w.battles.front();
        check(b.attacker_units.size() == 2 && b.defender_units.size() == 2,
              "B3c the stack on the tile defends whole, and the attacker's stack beside it joined");
    }

    // -----------------------------------------------------------------------
    std::printf("\nB4 — the seed folds the tile, and role order still matters\n");
    {
        campaign_battle_identity a; a.attacker = 7; a.defender = 9; a.tile = 11; a.tick = 3; a.world_seed = 5;
        campaign_battle_identity b = a; b.tile = 12;
        campaign_battle_identity c = a; std::swap(c.attacker, c.defender);
        check(campaign_battle_seed(a) != campaign_battle_seed(b),
              "B4a two battles differing only in TILE are different streams");
        check(campaign_battle_seed(a) != campaign_battle_seed(c),
              "B4b swapping attacker and defender is a different stream (role order preserved)");
    }

    // -----------------------------------------------------------------------
    std::printf("\nB5 — per-unit hits conserve\n");
    {
        fixture f;
        build_fixture(f);
        engage(f);
        int before = total_men(f.w);
        int reported = 0, drift = 0;
        for (int i = 0; i < 6; ++i)
        {
            const int pre = total_men(f.w);
            const battle_tick bt = run_battles(f.w, reg, i);
            const int post = total_men(f.w);
            reported += bt.losses;
            if ((pre - post) != bt.losses)
                ++drift;
        }
        const int after = total_men(f.w);
        std::printf("        men %d -> %d over six ticks; pass reported %d losses\n",
                    before, after, reported);
        check(after >= 0, "B5a no unit count went negative");
        check(drift == 0,
              "B5b EXACT CONSERVATION: every tick, men removed == losses the pass reported");
        check(before - after == reported,
              "B5c ...and the totals agree end to end — no men minted or leaked");
    }

    // -----------------------------------------------------------------------
    std::printf("\nB6 — determinism, by in-memory replay\n");
    {
        fixture a, b;
        build_fixture(a);
        build_fixture(b);
        engage(a); engage(b);
        for (int i = 0; i < 5; ++i) { run_economy_step(a.w, reg); run_economy_step(b.w, reg); }
        check(total_men(a.w) == total_men(b.w),
              "B6a same fixture, five ticks, twice: identical surviving strength");
        check(a.w.state_hash(5) == b.w.state_hash(5),
              "B6b ...and identical state_hash, which folds the battle list");
    }

    // -----------------------------------------------------------------------
    std::printf("\nB7 — the ground is the defended tile\n");
    {
        fixture f;
        build_fixture(f);
        // The defender also stands BESIDE the tile on far better ground. Under the
        // retired envelope the battle anchored on the defender's best tile; now it is
        // fought over the tile attacked, whatever lies next to it.
        const entity_id t_hard = tile_at(f.w, f.body, 4, 2);
        auto& hard = f.w.tiles.at(t_hard);
        hard.substrate = terrain_substrate::rocky;
        hard.cover = terrain_cover::forest; hard.cover_density = 205;
        hard.landform = terrain_landform::mountain;
        add_unit(f.w, f.def, t_hard);
        const tile_component& soft = f.w.tiles.at(f.tile);
        const int d_soft = terrain_defence(soft.substrate, soft.cover, soft.cover_density, soft.landform);
        const int d_hard = terrain_defence(hard.substrate, hard.cover, hard.cover_density, hard.landform);
        std::printf("        defence: defended tile %d, the defender's tile beside it %d\n", d_soft, d_hard);
        check(d_hard > d_soft, "B7a the tile beside really is better ground");

        terrain_substrate gs{}; terrain_cover gc{}; std::uint8_t gd{}; terrain_landform gl{};
        const bool got = battle_ground(f.w, f.tile, gs, gc, gd, gl);
        check(got && terrain_defence(gs, gc, gd, gl) == d_soft,
              "B7b battle_ground is the defended tile's own terrain");
        check(engage(f), "B7 setup: the attack opens");
        const active_battle& b = f.w.battles.front();
        check(b.ground_tile == f.tile && b.state.terrain_lf == soft.landform
                  && b.state.terrain_cov == soft.cover && b.state.terrain_sub == soft.substrate,
              "B7c THE BATTLE IS FOUGHT ON THE DEFENDED TILE, not on the better ground its joiner holds");
        check(!battle_ground(f.w, 0x7FFFFFF0u, gs, gc, gd, gl),
              "B7d a tile that does not exist has no ground");
    }

    // -----------------------------------------------------------------------
    std::printf("\nB8 — the priced withdrawal is retired: the verb is refused, mutating nothing\n");
    {
        // RETIRED (Ben, 2026-11-27): a battle is left by marching away, free (B27). The
        // verb keeps its wire number and is refused, whatever it names.
        fixture f;
        build_fixture(f);
        engage(f);
        run_battles(f.w, reg, 0);
        const uint64_t h_before = f.w.state_hash(1);
        corp_command c; c.corp = f.att; c.verb = corp_verb::withdraw_from_battle; c.tile = f.tile;
        check(apply_corp_command(f.w, reg, c) == corp_command_result::rejected_invalid
                  && f.w.state_hash(1) == h_before && !f.w.battles.empty()
                  && f.w.battles.front().state.end == campaign_battle_end::in_progress,
              "B8 withdraw_from_battle, naming the participant's own battle, is refused and the world is unchanged");
    }

    // -----------------------------------------------------------------------
    std::printf("\nB9 — a unit in contact marches only out of the fight\n");
    {
        // BREAKING OFF (Ben, 2026-11-27) overturned "a unit in contact cannot march": it may
        // march away, free (B27). What stays refused, mutating nothing, is a march that is
        // not a break-off - here a defender's onto ground its nation does not control.
        fixture f;
        build_fixture(f);
        engage(f);
        check(unit_in_battle(f.w, f.ua), "B9a the attacking unit reads as in-battle");
        const uint64_t h = f.w.state_hash(1);
        const auto r = apply_corp_command(f.w, reg, march_cmd(f.def, f.ub, tile_at(f.w, f.body, 5, 5)));
        check(r == corp_command_result::rejected_state && f.w.state_hash(1) == h && unit_in_battle(f.w, f.ub),
              "B9b a defender's march that does not start onto its own ground is refused, mutating nothing");
    }

    // -----------------------------------------------------------------------
    std::printf("\nB10 — the dispatch record (BL-468/BL-469)\n");
    {
        fixture f;
        build_fixture(f);
        engage(f);
        const battle_tick t1 = run_battles(f.w, reg, 0);
        check(!t1.dispatches.empty(),
              "B10a a battle that fought emits a dispatch record");
        if (!t1.dispatches.empty())
        {
            const battle_dispatch& d = t1.dispatches.front();
            check(d.tile == f.tile && d.province == f.province && d.attacker == f.att && d.defender == f.def,
                  "B10b the record names the fight (tile, attacker, defender) and the tile's province");
            check(d.rounds_this_tick > 0 && d.rounds_fought > 0,
                  "B10c it carries the rounds fought (a battle has no maximum, so no denominator)");
            check(d.stream_seed != 0,
                  "B10d it carries the battle's stream seed, so phrasing can vary per fight without a draw");
        }
    }

    // -----------------------------------------------------------------------
    std::printf("\nB11 — THE AFTERMATH SURVIVES THE ERASURE\n");
    {
        // The load-bearing property of making this a REPORT rather than a read.
        // A concluded battle is erased inside the pass, so a surface that read
        // world::battles would find nothing — and "who held the field and what it
        // cost" is the one line a player most needs.
        fixture f;
        build_fixture(f);
        engage(f);
        // ENTRENCHMENT (Ben, 2026-10-29): two fed infantry at parity dig in and hold, so
        // a row that needs an END starves the attacker (its ammunition at the floor, 200): its hits fall out of
        // the near-parity band and the defender breaks it - supply decides.
        f.w.units.at(f.ua).ammo_permille = 200; // BL-1452: at its ammunition floor (the round reads the carried stocks)
        bool saw_conclusion = false;
        for (int i = 0; i < 200 && !saw_conclusion; ++i) // a battle is weeks long (BL-1453)
        {
            const battle_tick t = run_battles(f.w, reg, i);
            for (const battle_dispatch& d : t.dispatches)
            {
                if (d.end == campaign_battle_end::in_progress)
                    continue;
                saw_conclusion = true;
                check(d.field_held_by == f.att || d.field_held_by == f.def,
                      "B11a the concluded dispatch names WHO HELD THE FIELD");
                check(f.w.battles.empty(),
                      "B11b ...and the battle record itself is already gone, so nothing else could have said it");
                check(d.phase == battle_phase::concluded || d.phase == battle_phase::broke_off,
                      "B11c its phase reads as an ending");
            }
        }
        check(saw_conclusion, "B11  a battle concluded within 200 days (the row was exercised)");
    }

    // -----------------------------------------------------------------------
    // B12 (the quoted withdrawal price) is RETIRED with the Withdraw press (Ben, 2026-11-27).

    // -----------------------------------------------------------------------
    std::printf("\nB13 — the dispatch layer cannot move the simulation\n");
    {
        // BL-468 requires the text be a PURE FUNCTION of the trace, with no extra
        // draws. Asserted structurally: two runs produce identical dispatches AND
        // identical world state, so nothing about reporting can perturb the sim.
        fixture a, b;
        build_fixture(a);
        build_fixture(b);
        engage(a); engage(b);
        std::vector<battle_dispatch> da, db;
        for (int i = 0; i < 5; ++i)
        {
            const battle_tick ta = run_battles(a.w, reg, i);
            const battle_tick tb = run_battles(b.w, reg, i);
            da.insert(da.end(), ta.dispatches.begin(), ta.dispatches.end());
            db.insert(db.end(), tb.dispatches.begin(), tb.dispatches.end());
        }
        bool same = da.size() == db.size();
        for (std::size_t i = 0; same && i < da.size(); ++i)
            same = da[i].tile == db[i].tile
                && da[i].phase == db[i].phase
                && da[i].rounds_fought == db[i].rounds_fought
                && da[i].attacker_men_lost == db[i].attacker_men_lost
                && da[i].stream_seed == db[i].stream_seed;
        check(same, "B13a twin worlds emit byte-identical dispatch sequences");
        check(a.w.state_hash(5) == b.w.state_hash(5),
              "B13b ...and the worlds themselves stayed identical, so reporting moved nothing");
        std::printf("        %zu dispatches over five ticks\n", da.size());
    }

    // -----------------------------------------------------------------------
    std::printf("\nB14 — the dispatch TEXT (BL-468)\n");
    {
        // Assertable at all only because the phrase bank lives in its own TU
        // rather than in session_history.cpp, which reaches <SDL3/SDL.h> and can
        // neither be syntax-checked nor linked headless. A dispatch line is
        // exactly the sort of thing that goes wrong silently — a phase with no
        // bank, a hole where a name should be, a line crediting the wrong side.
        fixture f;
        build_fixture(f);
        engage(f);
        std::vector<battle_dispatch> seen;
        for (int i = 0; i < 10; ++i)
        {
            const battle_tick t = run_battles(f.w, reg, i);
            seen.insert(seen.end(), t.dispatches.begin(), t.dispatches.end());
        }
        check(!seen.empty(), "B14 setup: dispatches were produced");

        bool all_named = true, all_nonempty = true, no_holes = true;
        for (const battle_dispatch& d : seen)
        {
            const std::string line = battle_dispatch_line(f.w, d);
            if (line.empty()) all_nonempty = false;
            // Every token must have been substituted. NOT "contains no %" — a
            // percentage sign is legitimate output ("89%"), and asserting its
            // absence failed on correct text. The real defect is a % followed by
            // a TOKEN LETTER, which is a bank with a typo reaching the player as
            // gibberish.
            for (std::size_t i = 0; i + 1 < line.size(); ++i)
                if (line[i] == '%' && std::string("ADPadrWF").find(line[i + 1]) != std::string::npos)
                    no_holes = false;
            // Both corps are named by the corp NAME, never by a raw id.
            if (line.find("Attacker") == std::string::npos
                && line.find("Defender") == std::string::npos
                && line.find("province") == std::string::npos)
                all_named = false;
        }
        check(all_nonempty, "B14a every phase produces a line — no bank has a hole in it");
        check(no_holes, "B14b every token substitutes — no unfilled %%TOKEN reaches the player");
        check(all_named, "B14c lines name the fight rather than printing raw ids");

        // PURE FUNCTION: the same record must always produce the same line, and
        // producing one must not touch the world.
        const uint64_t h_before = f.w.state_hash(99);
        const std::string a1 = battle_dispatch_line(f.w, seen.front());
        const std::string a2 = battle_dispatch_line(f.w, seen.front());
        check(a1 == a2, "B14d the same record always says the same thing");
        check(f.w.state_hash(99) == h_before,
              "B14e saying it changed nothing — the dispatch layer cannot move the sim");

        // And it VARIES: a bank that always picks index 0 is a bank that is not
        // being folded at all, which would pass every check above.
        std::set<std::string> distinct;
        for (const battle_dispatch& d : seen) distinct.insert(battle_dispatch_line(f.w, d));
        std::printf("        %zu dispatches -> %zu distinct lines\n", seen.size(), distinct.size());
        check(distinct.size() > 1 || seen.size() <= 1,
              "B14f wording actually varies across a fight (the seed fold is live)");

        const std::string sample = battle_dispatch_line(f.w, seen.front());
        std::printf("        e.g. \"%s\"\n", sample.c_str());
    }

    // -----------------------------------------------------------------------
    std::printf("\nB15 — BL-569: a decisive close moves the province holder\n");
    {
        fixture f;
        build_fixture(f, /*declare=*/false); // discovery stays off -- the battle below is hand-pushed
        seed_province_holders(f.w);
        check(f.w.province_holder.size() == f.w.provinces.provinces.size(),
              "B15 setup: province_holder is sized to the partition (no nations in this fixture -> all no_entity)");
        check(province_holder_for(f.w, f.province) == null_entity,
              "B15 setup: the fixture's province starts with no recorded holder");

        // Hand-built battle with the DEFENDER'S UNIT SPENT (BL-1421: readiness 0).
        // A side with no unit fighting at the start of a round deals nothing and
        // is broken by it, so defender_broken is guaranteed on round 1 whatever
        // the swing draws, and the fresh attacker cannot break. By construction,
        // not by luck.
        // It has one soldier and nowhere to fall back to, so it stands to the last: the
        // holder moves only when the beaten side has no unit left in the province, and one that
        // could retreat would still be walking out of it (Ben, 2026-12-31).
        f.w.units.at(f.ub).readiness_permille = 0;
        f.w.units.at(f.ub).count = 1;
        active_battle b;
        b.tile            = f.tile;
        b.province        = f.province;
        b.ground_tile     = f.tile;
        b.attacker        = f.att;
        b.defender        = f.def;
        b.attacker_units  = { f.ua };
        b.defender_units  = { f.ub };
        b.state.attacker_strength_permille = 1000;
        b.state.defender_strength_permille = 0;
        b.state.rounds_fought = 0;
        b.state.end           = campaign_battle_end::in_progress;
        b.state.stream_seed   = 0xB569D0u;
        b.state.rng_state     = b.state.stream_seed;
        f.w.battles.assign(1, b); // bypass discovery entirely

        battle_tick t = run_battles(f.w, reg, 0);
        for (int i = 1; i < 400 && !t.dispatches.empty()
                        && t.dispatches.front().end == campaign_battle_end::in_progress; ++i)
            t = run_battles(f.w, reg, i);
        check(!t.dispatches.empty(), "B15a the hand-seeded battle stepped and reported");
        if (!t.dispatches.empty())
        {
            const battle_dispatch& d = t.dispatches.front();
            check(d.end == campaign_battle_end::defender_broken,
                  "B15b the defender broke -- guaranteed by its spent unit, not the swing draw");
            check(d.field_held_by == f.att, "B15c the attacker held the field");
            check(province_holder_for(f.w, f.province) == f.att,
                  "B15d THE PROVINCE HOLDER MOVED to the winner (the defended tile's province)");
        }
    }
    {
        // B15e (Ben, 2026-10-27): a battle is one tile, so the holder moves only
        // when the beaten side has NO unit left in the province. Same hand-pushed
        // win as B15, with a second defender stack elsewhere in the province.
        fixture f;
        build_fixture(f, /*declare=*/false);
        seed_province_holders(f.w);
        entity_id other = null_entity;
        if (const province* pr = f.w.provinces.find(f.province))
            for (const entity_id t : pr->tiles)
                if (t != f.tile && t != f.w.units.at(f.ua).position)
                {
                    other = t;
                    break;
                }
        check(other != null_entity, "B15e setup: the province has a third tile for a second defender stack");
        if (other != null_entity)
        {
            add_unit(f.w, f.def, other);
            f.w.units.at(f.ub).readiness_permille = 0;
            give_way_out(f);
            active_battle b;
            b.tile = f.tile; b.province = f.province; b.ground_tile = f.tile;
            b.attacker = f.att; b.defender = f.def;
            b.attacker_units = { f.ua }; b.defender_units = { f.ub };
            b.state.attacker_strength_permille = 1000;
            b.state.defender_strength_permille = 0;
            b.state.end         = campaign_battle_end::in_progress;
            b.state.stream_seed = 0xB569D1u;
            b.state.rng_state   = b.state.stream_seed;
            f.w.battles.assign(1, b);
            const battle_tick t = run_battles(f.w, reg, 0);
            check(!t.dispatches.empty() && t.dispatches.front().field_held_by == f.att,
                  "B15e the attacker held the field");
            check(province_holder_for(f.w, f.province) == null_entity,
                  "B15e the holder did NOT move: a defender stack still stands in the province");
        }
    }

    // -----------------------------------------------------------------------
    std::printf("\nB16 — no round cap: a battle fights on past the old cap, and never ends a stalemate\n");
    {
        fixture f;
        build_fixture(f, /*declare=*/false);
        seed_province_holders(f.w);

        // Seed a KNOWN holder distinct from either combatant, so "unchanged"
        // is a real assertion rather than "still no_entity, coincidentally".
        const entity_id third = add_corp(f.w, "ThirdParty");
        const province*  pr   = f.w.provinces.find(f.province);
        check(pr != nullptr, "B16 setup: the fixture's province resolves in the partition");
        if (pr != nullptr)
        {
            const auto idx = static_cast<std::size_t>(pr - f.w.provinces.provinces.data());
            f.w.province_holder[idx] = third;
        }

        // Hand-built battle at round 5 - one short of the retired six-round cap -
        // both units fresh and equal. One round spends at most a few hundred
        // per-mille of either side's readiness, so neither can be spent by round 6:
        // under the old cap it concluded a stalemate; now it fights on.
        active_battle b;
        b.tile            = f.tile;
        b.province        = f.province;
        b.ground_tile     = f.tile;
        b.attacker        = f.att;
        b.defender        = f.def;
        b.attacker_units  = { f.ua };
        b.defender_units  = { f.ub };
        b.state.attacker_strength_permille = 900;
        b.state.defender_strength_permille = 900;
        b.state.rounds_fought = 5;
        b.state.end           = campaign_battle_end::in_progress;
        b.state.stream_seed   = 0xB569E0u;
        b.state.rng_state     = b.state.stream_seed;
        f.w.battles.assign(1, b);

        const battle_tick t = run_battles(f.w, reg, 0);
        check(!t.dispatches.empty(), "B16a the hand-seeded battle stepped and reported");
        if (!t.dispatches.empty())
        {
            const battle_dispatch& d = t.dispatches.front();
            check(d.end == campaign_battle_end::in_progress && f.w.battles.size() == 1,
                  "B16b round 6 fought with both sides standing: the battle is still live (no cap)");
            check(province_holder_for(f.w, f.province) == third,
                  "B16c THE PROVINCE HOLDER STAYED PUT while it runs");
        }
        // Fight it out: it ends on a break, never a stalemate. Fed and equal they would
        // hold (entrenched); starved, the attacker breaks.
        f.w.units.at(f.ua).ammo_permille = 200; // BL-1452: at its ammunition floor (the round reads the carried stocks)
        campaign_battle_end last = campaign_battle_end::in_progress;
        int days = 0;
        for (int day = 1; day <= 400 && !f.w.battles.empty(); ++day)
        {
            const battle_tick tk = run_battles(f.w, reg, day);
            for (const battle_dispatch& d : tk.dispatches)
                last = d.end;
            days = day + 1;
        }
        std::printf("        concluded after %d days: %s\n", days,
                    last == campaign_battle_end::attacker_broken ? "attacker broken"
                    : last == campaign_battle_end::defender_broken ? "defender broken" : "other");
        check(f.w.battles.empty() && (last == campaign_battle_end::attacker_broken
                                      || last == campaign_battle_end::defender_broken),
              "B16d it fights on until a side's readiness is spent - never a stalemate");
    }

    // -----------------------------------------------------------------------
    std::printf("\nB17 — open_tile_battle is entity-id-agnostic: no stance row needed\n");
    {
        // The capability the retired mercenary trigger used (NR-731): a battle
        // between two owners with NO declare_hostile row, opened directly. The
        // march only ever opens one toward a nation it is hostile to; the opener
        // itself reads the sides as unit owners and nothing else.
        fixture f;
        build_fixture(f, /*declare=*/false);
        check(f.w.battles.empty(), "B17 setup: no battle exists before opening one");
        const bool opened = engage(f);
        check(opened, "B17a open_tile_battle opens a battle with no stance row");
        check(f.w.battles.size() == 1, "B17b exactly one battle is live");
        if (!f.w.battles.empty())
        {
            const active_battle& b = f.w.battles.front();
            check(b.attacker == f.att && b.defender == f.def && b.tile == f.tile,
                  "B17c the attacker and defender are the owners named, over the tile named");
            check(b.attacker_units == std::vector<entity_id>{ f.ua }
                      && b.defender_units == std::vector<entity_id>{ f.ub }
                      && b.attacking_units == std::vector<entity_id>{ f.ua },
                  "B17d each side carries exactly its one unit; the attacking stack is the attacker's");
        }
        // ENTRENCHMENT (Ben, 2026-10-29): two fed infantry at parity dig in and hold, so
        // a row that needs an END starves the attacker (its ammunition at the floor, 200): its hits fall out of
        // the near-parity band and the defender breaks it - supply decides.
        f.w.units.at(f.ua).ammo_permille = 200; // BL-1452: at its ammunition floor (the round reads the carried stocks)
        const int before = total_men(f.w);
        bool concluded = false;
        for (int i = 0; i < 200 && !concluded; ++i) // a battle is weeks long (BL-1453)
        {
            const battle_tick bt = run_battles(f.w, reg, i);
            for (const battle_dispatch& d : bt.dispatches)
                if (d.end != campaign_battle_end::in_progress)
                    concluded = true;
        }
        check(concluded, "B17e the battle RESOLVED within 200 days");
        check(f.w.battles.empty(), "B17f ...and is erased on conclusion");
        check(total_men(f.w) < before, "B17g men died through the real step");
    }

    // -----------------------------------------------------------------------
    std::printf("\nB18 — BL-1421: a spent unit retreats one tile away and leaves the fight\n");
    {
        fixture f;
        build_fixture(f);
        engage(f);
        // BL-1453 (land recon): this row is about the RETREAT, so the attacker opens
        // already seeing the defender in full - the recon stock is land_recon_harness's
        // subject, not this row's.
        for (active_battle& b : f.w.battles)
            b.attacker_recon_milli = 1 << 20;
        const recipe_registry& seen = reg;
        // ENTRENCHMENT (Ben, 2026-10-29): two fed infantry at parity dig in and hold, so
        // a row that needs an END starves the attacker (its ammunition at the floor, 200): its hits fall out of
        // the near-parity band and the defender breaks it - supply decides.
        f.w.units.at(f.ua).ammo_permille = 200; // BL-1452: at its ammunition floor (the round reads the carried stocks)
        const entity_id start = f.w.units.at(f.ua).position;
        // OWN GROUND (Ben, 2026-11-27): the attacker's nation holds the ground behind it.
        own_around(f.w, start, f.att, { f.tile });
        bool retreated = false;
        bool stood = false;
        int morale_after = 1000;
        for (int i = 0; i < 200 && !retreated; ++i) // a battle is weeks long (BL-1453)
        {
            run_battles(f.w, seen, i);
            const unit_component& u = f.w.units.at(f.ua);
            if (u.order.retreat)
            {
                retreated    = true;
                stood        = u.position == start;
                morale_after = u.morale_permille;
            }
        }
        // Parity assault on open ground: the attacker is spent (C6), so it goes.
        check(retreated, "B18a the spent attacker was given a retreat (R2: readiness 0 retreats)");
        if (retreated)
        {
            const unit_component& u = f.w.units.at(f.ua);
            const entity_id to = u.order.dest;
            const int side = road_side_between(f.w, start, to);
            check(side >= 0 && hex_side_is_cardinal(side, f.w.tiles.at(start).grid_y),
                  "B18b ...exactly one tile, across a side a march can cross");
            check(!unit_in_battle(f.w, f.ua), "B18c ...and it is out of the fight");
            check(morale_after < 1000, "B18d retreating cost it morale (R4)");
            check(f.w.tile_controller(to) == f.att, "B18i ...onto ground its own nation controls (Ben, 2026-11-27)");
            check(stood, "B18j ...and it has not moved yet: the step is walked, not taken at once");
            check(march_check(f.w, f.att, f.ua, tile_at(f.w, f.body, 1, 1)) == corp_command_result::rejected_state,
                  "B18k while it walks it takes no march order (it cannot turn back)");
            corp_command halt; halt.corp = f.att; halt.verb = corp_verb::halt_unit; halt.subject = f.ua;
            check(apply_corp_command(f.w, seen, halt) == corp_command_result::rejected_state
                      && f.w.units.at(f.ua).order.retreat,
                  "B18l ...and no halt: the retreat is walked out");
            // The flag round-trips the save.
            {
                std::stringstream ss;
                write_world_snapshot(f.w, ss);
                world back;
                const bool read = read_world_snapshot(back, ss);
                check(read && back.units.at(f.ua).order.retreat && back.units.at(f.ua).order.dest == to
                          && back.state_hash(0) == f.w.state_hash(0),
                      "B18m the retreat order round-trips the save, the hash unchanged");
            }
            int days = 0;
            for (; days < 10 && f.w.units.at(f.ua).position != to; ++days)
                run_unit_march(f.w, seen);
            std::printf("        walked to its fall-back in %d day(s)\n", days);
            check(f.w.units.at(f.ua).position == to && days >= 1, "B18n it arrives by its march, a day or more later");
            check(!f.w.units.at(f.ua).order.retreat && f.w.units.at(f.ua).order.dest == null_entity,
                  "B18o ...and the retreat clears on arrival");
        }
    }

    // -----------------------------------------------------------------------
    std::printf("\nB18p - OWN GROUND (Ben, 2026-11-27): a beaten unit never falls back onto ground it does not control\n");
    {
        // B18's fight with the attacker's nation holding ONE tile behind it: that is the
        // only retreat there is.
        fixture f;
        build_fixture(f);
        engage(f);
        for (active_battle& b : f.w.battles)
            b.attacker_recon_milli = 1 << 20;
        f.w.units.at(f.ua).ammo_permille = 200;
        const entity_id start = f.w.units.at(f.ua).position;
        entity_id mine = null_entity;
        for (int side = 0; side < 6 && mine == null_entity; ++side)
            if (const entity_id n = road_edge_neighbour(f.w, start, side);
                n != null_entity && n != f.tile && hex_side_is_cardinal(side, f.w.tiles.at(start).grid_y))
                mine = n;
        f.w.set_tile_nation(mine, f.att);
        entity_id to = null_entity;
        for (int i = 0; i < 200 && to == null_entity && f.w.units.at(f.ua).count > 0; ++i)
        {
            run_battles(f.w, reg, i);
            if (f.w.units.at(f.ua).order.retreat)
                to = f.w.units.at(f.ua).order.dest;
        }
        check(to == mine, "B18p the retreat took the one tile its nation controls, not the open ground beside it");
    }

    // -----------------------------------------------------------------------
    std::printf("\nB18e — THE LAST STAND (Ben, 2026-12-31): a spent unit with nowhere to fall back fights to the last soldier\n");
    {
        // B18's fight, with every neighbour of the attacker's tile but the defended
        // one turned to water: a spent attacker has no tile to step to.
        fixture f;
        build_fixture(f);
        engage(f);
        for (active_battle& b : f.w.battles)
            b.attacker_recon_milli = 1 << 20;
        f.w.units.at(f.ua).ammo_permille = 200;
        const entity_id start = f.w.units.at(f.ua).position;
        int walled = 0;
        for (int side = 0; side < 6; ++side)
        {
            const entity_id n = road_edge_neighbour(f.w, start, side);
            if (n == null_entity || n == f.tile)
                continue;
            f.w.tiles.at(n).substrate = terrain_substrate::ocean;
            ++walled;
        }
        const int men_before = f.w.units.at(f.ua).count;
        int32_t lost_before = 0, lost_after = 0;
        bool gone = false;
        int  stand_days = 0, men_at_stand = 0, def_hurt = 0;
        bool stayed = true, wore = true;
        for (int i = 0; i < 2000 && !gone; ++i)
        {
            if (!f.w.battles.empty() && !f.w.battles.front().days.empty())
                lost_before = f.w.battles.front().days.back().attacker_lost;
            const int64_t pers = unit_personnel(f.w.units.at(f.ua));
            const bool standing = f.w.units.at(f.ua).readiness_permille == 0;
            const int  men_was  = f.w.units.at(f.ua).count;
            const auto def_state = [&] {
                int s = 0;
                if (!f.w.battles.empty())
                    for (const entity_id uid : f.w.battles.front().defender_units)
                        s += f.w.units.at(uid).count + f.w.units.at(uid).readiness_permille
                           + f.w.units.at(uid).battle_ready_carry % 1000;
                return s;
            };
            const int def_was = def_state();
            run_battles(f.w, reg, i);
            const unit_component& u = f.w.units.at(f.ua);
            if (standing)
            {
                if (stand_days++ == 0)
                    men_at_stand = men_was;
                stayed   = stayed && (u.count == 0 || unit_in_battle(f.w, f.ua));
                wore     = wore && u.count <= men_was;
                def_hurt += def_state() != def_was ? 1 : 0;
            }
            if (u.count == 0 || !unit_in_battle(f.w, f.ua))
            {
                gone = true;
                if (!f.w.battles.empty() && !f.w.battles.front().days.empty())
                    lost_after = f.w.battles.front().days.back().attacker_lost;
                std::printf("        walled %d sides; %d men before the fight, %lld personnel on the last day\n",
                            walled, men_before, static_cast<long long>(pers));
            }
        }
        const unit_component& u = f.w.units.at(f.ua);
        std::printf("        stood %d days at no readiness, from %d men; the enemy was hurt on %d of them\n",
                    stand_days, men_at_stand, def_hurt);
        check(walled > 0 && gone, "B18e the cornered attacker's fight ended");
        check(men_at_stand > 0 && stand_days > 1 && stayed && wore,
              "B18e2 ...after it fought on with no readiness left, losing men, day after day");
        check(def_hurt > 0, "B18e3 ...and still hurt the enemy while it did");
        check(u.position == start, "B18f ...without moving: it had nowhere to go");
        check(u.count == 0, "B18g ...and it fought until every soldier was lost");
        check(f.w.battles.empty() || lost_after >= lost_before + 1,
              "B18h ...and the day's record counts the men it lost");
    }

    // -----------------------------------------------------------------------
    std::printf("\nB18x — Ben, 2026-12-31: a bridge favours the defender\n");
    {
        // The same fight three ways: over land, off a bridge, and onto one.
        int spent[3] = {}, lost[3] = {};
        for (int way = 0; way < 3; ++way)
        {
            fixture f;
            build_fixture(f);
            const entity_id from = f.w.units.at(f.ua).position;
            check(lay_road_edge(f.w, from, road_side_between(f.w, from, f.tile), 1), "B18x0 setup: a road joins the two");
            if (way > 0)
                f.w.tiles.at(way == 1 ? from : f.tile).substrate = terrain_substrate::coast;
            engage(f);
            for (int i = 0; i < 5; ++i)
                run_battles(f.w, reg, i);
            spent[way] = 1000 - f.w.units.at(f.ub).readiness_permille;
            lost[way]  = 1000 - f.w.units.at(f.ua).readiness_permille;
        }
        std::printf("  defender's readiness spent in 5 days: land %d, off a bridge %d, onto one %d; attacker's %d, %d, %d\n",
                    spent[0], spent[1], spent[2], lost[0], lost[1], lost[2]);
        check(spent[0] > 0 && spent[1] * 2 <= spent[0], "B18x a defender attacked off a bridge spends under half as much");
        check(spent[2] * 2 <= spent[0], "B18x2 and so does one standing on the bridge");
        check(lost[1] >= lost[0], "B18x3 and the attacker fares no better");
    }

    // -----------------------------------------------------------------------
    std::printf("\nB19 — BL-1421: the winner gains morale, the loser loses it\n");
    {
        // B15's construction: a spent defender, so the attacker wins on round 1.
        fixture f;
        build_fixture(f, /*declare=*/false);
        f.w.units.at(f.ua).morale_permille = 800;
        f.w.units.at(f.ub).morale_permille = 800;
        f.w.units.at(f.ub).readiness_permille = 0;
        give_way_out(f);
        active_battle b;
        b.tile = f.tile; b.province = f.province; b.attacker = f.att; b.defender = f.def;
        b.attacker_units = { f.ua }; b.defender_units = { f.ub };
        b.state.end = campaign_battle_end::in_progress;
        b.state.stream_seed = 0xB1421u; b.state.rng_state = b.state.stream_seed;
        f.w.battles.assign(1, b);
        const battle_tick t = run_battles(f.w, reg, 0);
        const campaign_battle_params p{};
        check(!t.dispatches.empty() && t.dispatches.front().end == campaign_battle_end::defender_broken,
              "B19 setup: the spent defender broke");
        // The winner's +win lands (recovery is quarterly since BL-1445, so nothing
        // moves it back within the day) — so it is above where it started.
        check(f.w.units.at(f.ua).morale_permille >= 800 + p.morale_win,
              "B19a the field's holder gained morale");
        check(f.w.units.at(f.ub).morale_permille < 800,
              "B19b the broken side lost morale");
    }

    // -----------------------------------------------------------------------
    std::printf("\nB20 — BL-1421: out of contact, readiness recovers toward morale\n");
    {
        fixture f;
        build_fixture(f, /*declare=*/false);
        unit_component& u = f.w.units.at(f.ua);
        u.readiness_permille = 0;
        u.morale_permille    = 700;
        u.supply_factor_permille = 1000;
        int prev = 0;
        bool rising = true;
        for (int i = 0; i < 12; ++i)
        {
            // Ben, 2026-10-28: recovery is DAILY, a step of the daily military pass
            // after the march (never of run_battles itself): a day's recovery, twelve times.
            recover_out_of_contact(f.w);
            const int r = f.w.units.at(f.ua).readiness_permille;
            if (r < prev) rising = false;
            prev = r;
        }
        const unit_component& after = f.w.units.at(f.ua);
        std::printf("        readiness 0 -> %d, morale 700 -> %d over twelve idle days\n",
                    after.readiness_permille, after.morale_permille);
        check(rising && after.readiness_permille > 0, "B20a readiness climbs back while out of contact");
        check(after.readiness_permille <= after.morale_permille,
              "B20b ...never above morale");
        check(after.morale_permille > 700, "B20c a fully supplied unit's morale climbs toward its supply");

        unit_component& hungry = f.w.units.at(f.ub);
        hungry.supply_factor_permille = 400;
        recover_out_of_contact(f.w);
        check(f.w.units.at(f.ub).morale_permille < 1000, "B20d an unsupplied unit's morale falls toward its supply");
    }

    // -----------------------------------------------------------------------
    std::printf("\nB21 — BL-1421: a world that never fights is unmoved\n");
    {
        fixture f;
        build_fixture(f, /*declare=*/false);
        const uint64_t h0 = f.w.state_hash(0);
        for (int i = 0; i < 5; ++i) { run_battles(f.w, reg, i); recover_out_of_contact(f.w); }
        check(f.w.state_hash(0) == h0,
              "B21a fully supplied units at full readiness and morale hash exactly as before (R6)");

        // The counter-case, stated so R6's scope is honest: an UNSUPPLIED unit's
        // morale drifts toward its supply even with no fight, and the hash moves.
        f.w.units.at(f.ua).supply_factor_permille = 900;
        const uint64_t h1 = f.w.state_hash(0);
        recover_out_of_contact(f.w); // a day's recovery
        const int step = std::min(campaign_battle_params{}.morale_recovery_permille, 100); // the day's step, capped by the 100 gap to supply
        check(f.w.state_hash(0) != h1 && f.w.units.at(f.ua).morale_permille == 1000 - step,
              "B21b an unsupplied unit's morale moves without a fight (one day's step toward its supply), so the hash does");
    }

    // -----------------------------------------------------------------------
    std::printf("\nB22 — a unit in two battles retreats once, not twice\n");
    {
        // One spent unit of A listed in two battles at once, (P,A,B) and (P,A,C).
        fixture f;
        build_fixture(f, /*declare=*/false);
        const entity_id third = add_corp(f.w, "Third");
        const entity_id t = f.w.units.at(f.ua).position;
        const entity_id uc = add_unit(f.w, third, tile_at(f.w, f.body, 2, 3)); // its own tile
        own_around(f.w, t, f.att, { f.tile, f.w.units.at(uc).position }); // own ground to fall back on
        f.w.units.at(f.ua).readiness_permille = 0;
        auto battle_vs = [&](entity_id def, entity_id du, uint64_t seed) {
            active_battle b;
            b.tile = f.w.units.at(du).position; b.province = f.province;
            b.attacker = f.att; b.defender = def;
            b.attacker_units = { f.ua }; b.defender_units = { du };
            b.state.end = campaign_battle_end::in_progress;
            b.state.stream_seed = seed; b.state.rng_state = seed;
            return b;
        };
        f.w.battles = { battle_vs(f.def, f.ub, 0xB22A), battle_vs(third, uc, 0xB22B) };
        std::sort(f.w.battles.begin(), f.w.battles.end(), battle_order_less);
        run_battles(f.w, reg, 0);
        const campaign_battle_params p{};
        const unit_component& u = f.w.units.at(f.ua);
        const int side = u.order.retreat ? road_side_between(f.w, t, u.order.dest) : -1;
        std::printf("        morale 1000 -> %d; retreating %s\n", u.morale_permille, side >= 0 ? "one tile" : "elsewhere");
        check(u.morale_permille == 1000 - p.morale_loss,
              "B22a it paid the morale loss ONCE (the battle pass itself recovers nothing)");
        check(side >= 0, "B22b it moved one tile, not two");
        const std::set<entity_id> foes = { f.w.units.at(f.ub).position, f.w.units.at(uc).position };
        check(foes.count(u.order.dest) == 0, "B22c it did not retreat onto either foe's tile");
        recover_out_of_contact(f.w);
        check(f.w.units.at(f.ua).morale_permille == 1000 - p.morale_loss + p.morale_recovery_permille,
              "B22d ...and the day's recovery then moves it one step back, once");
    }

    // -----------------------------------------------------------------------
    std::printf("\nB23 — BL-1426 the bunker: its owner's defenders fight from it; artillery wears it; it repairs\n");
    {
        // A completed bunker on the defended tile, in @p owner's state assets.
        const auto add_bunker = [](fixture& f, entity_id owner) {
            const entity_id b = f.w.create_entity();
            building_component bc{};
            bc.tile = f.tile;
            bc.type = building_type::bunker;
            bc.workforce_assigned = 0.0f;
            bc.ticks_remaining = 0;
            f.w.buildings[b] = bc;
            f.w.nations.at(owner).state_assets.push_back(b);
            return b;
        };
        // The fixture's battle FOUGHT OUT through the daily pass, the attacker at 2:1
        // (1000 men on 500): the day it ended, and whether the attacker took the tile.
        // A whole fight, not one day: on day one recon is still building and a near-
        // parity day is dug in (its readiness recovered), so one day measures neither.
        // THE TILE TAKEN: the attacking stack advances onto it. Since BL-1750 (Ben,
        // 2026-11-25: the advance is a march) that is the one-hop order onto the tile,
        // walked from the next day; run_battles alone never walks it.
        const auto took_tile = [](const fixture& f) {
            const auto it = f.w.units.find(f.ua);
            return it != f.w.units.end()
                && (it->second.position == f.tile || it->second.order.dest == f.tile);
        };
        const auto fight_out = [&reg, &took_tile](fixture& f) {
            f.w.units.at(f.ua).count = 1000;
            open_tile_battle(f.w, 0, f.tile, f.att, f.def, { f.ua });
            int day = 0;
            for (; day < 400 && !f.w.battles.empty(); ++day)
                run_battles(f.w, reg, day);
            return std::pair<int, bool>{ day, took_tile(f) };
        };
        fixture open, bunk, foreign;
        build_fixture(open);
        build_fixture(bunk);
        build_fixture(foreign);
        const entity_id bk = add_bunker(bunk, bunk.def);
        add_bunker(foreign, foreign.att); // the ATTACKER's bunker on the defended tile
        check(tile_bunker(bunk.w, bunk.tile, bunk.def) == bk && tile_bunker(bunk.w, bunk.tile, bunk.att) == null_entity,
              "B23a tile_bunker names the owner's completed bunker on the tile, and nobody else's");
        const auto o = fight_out(open);
        const auto b = fight_out(bunk);
        const auto x = fight_out(foreign);
        std::printf("        2:1 fought out: open ground ends day %d (%s); in the defender's bunker day %d (%s); "
                    "another nation's bunker day %d (%s)\n", o.first, o.second ? "tile taken" : "held",
                    b.first, b.second ? "tile taken" : "held", x.first, x.second ? "tile taken" : "held");
        check(o.second && (!b.second || b.first > o.first),
              "B23b the defender fighting from its own bunker holds, or holds longer, against what takes it in the open");
        check(x == o, "B23c a bunker that is not the defender's own gives it nothing");
        // Ben, 2026-11-03 (NR-1124): at +30% defence a supplied 2:1 attack breaks a
        // bunker slowly - it takes the tile, later than in the open.
        check(o.second && b.second && b.first > o.first,
              "B23i TARGET a supplied 2:1 attack eventually takes the bunker, later than open ground");
        // ...and artillery shortens it: the same 2:1 with one fully armed battery beside
        // it. The battery adds force in the open too, so the reading is the DELAY the
        // bunker costs (bunker day minus open day), with guns against without.
        {
            const auto fight_out_guns = [&reg, &took_tile](fixture& f) {
                f.w.units.at(f.ua).count = 1000;
                const entity_id g = add_unit(f.w, f.att, tile_at(f.w, f.body, 2, 2), 300);
                f.w.units.at(g).type = static_cast<uint16_t>(modern_row_for(land_class::artillery));
                open_tile_battle(f.w, 0, f.tile, f.att, f.def, { f.ua, g });
                int day = 0;
                for (; day < 400 && !f.w.battles.empty(); ++day)
                    run_battles(f.w, reg, day);
                return std::pair<int, bool>{ day, took_tile(f) };
            };
            fixture og, bg;
            build_fixture(og);
            build_fixture(bg);
            add_bunker(bg, bg.def);
            const auto go = fight_out_guns(og);
            const auto gb = fight_out_guns(bg);
            std::printf("        2:1 plus one battery: open ground day %d (%s); bunker day %d (%s); "
                        "the bunker's delay %d days with guns, %d without\n", go.first,
                        go.second ? "tile taken" : "held", gb.first, gb.second ? "tile taken" : "held",
                        gb.first - go.first, b.first - o.first);
            check(go.second && gb.second && gb.first - go.first < b.first - o.first,
                  "B23j TARGET artillery shortens the bunker's delay to a supplied 2:1 attack");
        }

        // Artillery wears it: one fully armed battery beside the attacking infantry.
        fixture art;
        build_fixture(art);
        const entity_id abk = add_bunker(art, art.def);
        const entity_id gun = add_unit(art.w, art.att, tile_at(art.w, art.body, 2, 2), 300);
        art.w.units.at(gun).type = static_cast<uint16_t>(modern_row_for(land_class::artillery));
        open_tile_battle(art.w, 0, art.tile, art.att, art.def, { art.ua, gun });
        const battle_tick bt = run_battles(art.w, reg, 0);
        const int cond = art.w.buildings.at(abk).condition_permille;
        std::printf("        one battery, one day: condition 1000 -> %d (reported lost %d); bunk (no guns) %d\n",
                    cond, bt.bunker_condition_lost, bunk.w.buildings.at(bk).condition_permille);
        check(cond < 1000 && bt.bunker_condition_lost == 1000 - cond,
              "B23d the attacker's artillery takes condition off the bunker, and the pass reports it");
        check(bunk.w.buildings.at(bk).condition_permille == 1000,
              "B23e infantry alone does not wear the bunker");

        // It repairs over time: the one repair pass (the air pass's). Its goods leg is
        // air_combat_harness's subject; here the basket is emptied so the fixture, which
        // has no market, measures the mend alone.
        recipe_registry free_repair = reg;
        {
            military_capability_params mp = free_repair.military();
            mp.air.repair_goods_per_permille = {};
            free_repair.set_military(mp);
        }
        economy_report rep;
        art.w.battles.clear();
        (void)run_air_missions(art.w, free_repair, rep, 10);
        const int mended = art.w.buildings.at(abk).condition_permille;
        std::printf("        ten days of repair: %d -> %d\n", cond, mended);
        check(mended > cond && mended <= 1000, "B23f a worn bunker repairs over time");

        // Only the defenders standing ON the bunker's tile fight from it: one joined
        // from an adjacent tile stands in the open (cold review).
        {
            fixture g;
            build_fixture(g);
            add_bunker(g, g.def);
            const entity_id beside = add_unit(g.w, g.def, tile_at(g.w, g.body, 4, 2), 300);
            active_battle ab;
            ab.tile = g.tile; ab.attacker = g.att; ab.defender = g.def;
            ab.defender_units = { g.ub, beside };
            const land_combat_stats inf = land_class_stats(land_class::infantry);
            std::vector<land_combatant> def(2);
            def[0].unit = g.ub;   def[0].men = 500; def[0].stats = inf;
            def[1].unit = beside; def[1].men = 300; def[1].stats = inf;
            const entity_id used = fortify_defenders(g.w, ab, def);
            std::printf("        on the tile: defence %d cover %d; beside it: defence %d cover %d\n",
                        def[0].stats.defence, def[0].cover, def[1].stats.defence, def[1].cover);
            check(used != null_entity && def[0].cover > 0 && def[0].stats.defence > inf.defence
                      && def[1].cover == 0 && def[1].stats.defence == inf.defence,
                  "B23g only the defender standing on the bunker's tile is fortified; the adjacent one is not");
        }
    }

    // -----------------------------------------------------------------------
    std::printf("\nB24 - units join and leave one at a time; two edges flank; a unit fights in several battles (BL-1752, BL-1753)\n");
    {
        // An attacker ordered onto a tile its nation is already fighting over joins that
        // battle and its attacking stack, and opens nothing.
        fixture f;
        build_fixture(f);
        check(engage(f), "B24 setup: the first attack opens");
        const entity_id late = add_unit(f.w, f.att, tile_at(f.w, f.body, 4, 2));
        const int opened = open_tile_battles(f.w, 1, { tile_attack{ f.tile, f.att, f.def, late, movement_order{} } });
        const active_battle& b = f.w.battles.front();
        const auto has = [](const std::vector<entity_id>& v, entity_id u) {
            return std::find(v.begin(), v.end(), u) != v.end();
        };
        check(opened == 0 && f.w.battles.size() == 1 && has(b.attacker_units, late) && has(b.attacking_units, late),
              "B24a a late attacker JOINS the battle and its attacking stack, opening no second battle");

        // A defender that arrives on the defended tile joins the defence that day.
        const entity_id arrived = add_unit(f.w, f.def, f.tile);
        run_battles(f.w, reg, 1);
        check(!f.w.battles.empty() && has(f.w.battles.front().defender_units, arrived),
              "B24b a defender arriving on the defended tile joins the defence");
    }
    {
        // (cold review) A unit that joined beside the tile on the opening day, later
        // ordered onto it, joins the attacking stack; and a spent defender on the tile
        // that could not retreat is not drawn back in.
        fixture f;
        build_fixture(f);
        const entity_id beside = add_unit(f.w, f.att, tile_at(f.w, f.body, 4, 2));
        check(engage(f), "B24 setup: the attack opens with a stack beside the tile");
        const auto has = [](const std::vector<entity_id>& v, entity_id u) {
            return std::find(v.begin(), v.end(), u) != v.end();
        };
        const active_battle& b = f.w.battles.front();
        check(has(b.attacker_units, beside) && !has(b.attacking_units, beside),
              "B24 setup: the stack beside fights but is not the attacking stack");
        open_tile_battles(f.w, 1, { tile_attack{ f.tile, f.att, f.def, beside, movement_order{} } });
        check(has(f.w.battles.front().attacking_units, beside),
              "B24g a unit already in the fight, ordered onto the tile, joins the attacking stack");
        const entity_id spent = add_unit(f.w, f.def, f.tile);
        f.w.units.at(spent).readiness_permille = 0;
        run_battles(f.w, reg, 2);
        check(f.w.battles.empty() || !has(f.w.battles.front().defender_units, spent),
              "B24h a spent defender on the tile is not drawn back into the defence");
    }
    {
        // Two attackers from ONE edge against two from TWO edges: the same men, the same
        // fire, and the flanked defender loses about 30% more readiness in a day.
        const auto one_day = [&](bool second_edge) {
            fixture f;
            build_fixture(f);
            add_unit(f.w, f.att, tile_at(f.w, f.body, second_edge ? 4 : 2, 2)); // joins at open, beside the tile
            open_tile_battle(f.w, 0, f.tile, f.att, f.def, { f.ua });
            run_battles(f.w, reg, 1);
            return 1000 - f.w.units.at(f.ub).readiness_permille;
        };
        const int lost = one_day(false), lost_f = one_day(true);
        std::printf("      a day's readiness lost by the defender: one edge %d, two edges %d\n", lost, lost_f);
        check(lost > 0 && lost_f * 1000 >= lost * 1250 && lost_f * 1000 <= lost * 1350,
              "B24c two edges flank: the defender loses about 30% more readiness to the same attack");
    }
    {
        // A unit already in a battle that is then attacked fights in BOTH: a new battle
        // opens over its tile, and its one set of sub-units carries the wear of each.
        fixture f;
        build_fixture(f);
        const entity_id third = add_corp(f.w, "Third");
        declare_hostile(f.w, third, f.def);
        declare_hostile(f.w, third, f.att);
        add_unit(f.w, f.att, tile_at(f.w, f.body, 2, 2)); // 2:1 in each fight, so neither digs in
        check(engage(f), "B24 setup: the first battle opens");
        const entity_id uc = add_unit(f.w, third, tile_at(f.w, f.body, 3, 3));
        add_unit(f.w, third, tile_at(f.w, f.body, 3, 3));
        const bool second = open_tile_battle(f.w, 0, f.tile, third, f.def, { uc });
        int in = 0;
        for (const active_battle& b : f.w.battles)
            in += std::find(b.defender_units.begin(), b.defender_units.end(), f.ub) != b.defender_units.end();
        check(second && f.w.battles.size() == 2 && in == 2,
              "B24d a defender already fighting is attacked again: a new battle opens and it defends in both");
        const entity_id ud = add_unit(f.w, third, tile_at(f.w, f.body, 1, 2));
        const entity_id att_tile = f.w.units.at(f.ua).position;
        check(open_tile_battle(f.w, 0, att_tile, third, f.att, { ud }) && f.w.battles.size() == 3,
              "B24e an attacker already fighting is attacked on its own tile: it defends there too");

        fixture g; // the same first battle alone
        build_fixture(g);
        add_unit(g.w, g.att, tile_at(g.w, g.body, 2, 2));
        engage(g);
        run_battles(f.w, reg, 1);
        run_battles(g.w, reg, 1);
        const unit_component& both = f.w.units.at(f.ub);
        const unit_component& one  = g.w.units.at(g.ub);
        std::printf("      defender readiness after a day: one battle %d, two battles %d\n",
                    one.readiness_permille, both.readiness_permille);
        check(both.readiness_permille < one.readiness_permille,
              "B24f its sub-units are shared: fighting two battles wears it more than one");
    }

    // -----------------------------------------------------------------------
    std::printf("\nB25 - a front unit advances only onto supported ground (Ben, 2026-11-27)\n");
    {
        // B23's fight, 2:1 for the attacker, fought out. The defended tile touches no
        // ground the attacker controls (the fixture owns no tiles), so it is unsupported.
        const auto fight = [&reg](bool on_front, bool support) {
            fixture f;
            build_fixture(f);
            f.w.units.at(f.ua).count = 1000;
            if (on_front)
                f.w.units.at(f.ua).front = f.w.units.at(f.ua).position; // any key: assigned
            if (support)
            {
                int given = 0;
                for (int side = 0; side < 6 && given < 2; ++side)
                    if (const entity_id n = road_edge_neighbour(f.w, f.tile, side); n != null_entity)
                    {
                        f.w.set_tile_nation(n, f.att);
                        ++given;
                    }
            }
            open_tile_battle(f.w, 0, f.tile, f.att, f.def, { f.ua });
            int day = 0;
            for (; day < 400 && !f.w.battles.empty(); ++day)
                run_battles(f.w, reg, day);
            const unit_component& u = f.w.units.at(f.ua);
            const bool won = f.w.units.at(f.ub).count <= 0 || f.w.units.at(f.ub).position != f.tile;
            const bool took = u.position == f.tile || u.order.dest == f.tile;
            return std::make_pair(won, took);
        };
        const auto hand   = fight(false, false);
        const auto front  = fight(true, false);
        const auto backed = fight(true, true);
        std::printf("        won/took: hand march %d/%d; front unit, unsupported %d/%d; front unit, supported %d/%d\n",
                    hand.first, hand.second, front.first, front.second, backed.first, backed.second);
        check(hand.first && hand.second, "B25a control: a unit on a hand march takes the tile it won, as before");
        check(front.first && !front.second, "B25b a front unit that wins onto unsupported ground holds where it stood");
        check(backed.first && backed.second, "B25c ...and advances once the tile touches 2 tiles its nation controls");
    }

    // -----------------------------------------------------------------------
    std::printf("\nB26 - A RETREAT WALKS (Ben, 2026-11-27): the winner waits for the tile to clear, then takes it\n");
    {
        // B25's hand-march fight, 2:1, the defender's nation holding the ground behind it.
        fixture f;
        build_fixture(f);
        f.w.units.at(f.ua).count = 1000;
        own_around(f.w, f.tile, f.def, { f.w.units.at(f.ua).position });
        open_tile_battle(f.w, 0, f.tile, f.att, f.def, { f.ua });
        int day = 0;
        for (; day < 400 && !f.w.units.at(f.ub).order.retreat && f.w.units.at(f.ub).count > 0; ++day)
            run_battles(f.w, reg, day);
        const unit_component& a = f.w.units.at(f.ua);
        const unit_component& d = f.w.units.at(f.ub);
        check(d.order.retreat && d.position == f.tile, "B26a the beaten defender is walking its retreat, still on the tile");
        check(a.order.dest == f.tile && a.position != f.tile,
              "B26b ...and the winner's advance is ordered though the tile is not yet clear");
        const std::size_t battles_before = f.w.battles.size();
        run_unit_march(f.w, reg, day);
        const bool cleared = f.w.units.at(f.ub).position != f.tile;
        check(f.w.battles.size() == battles_before, "B26c the advance opens no battle on the retreating unit");
        std::printf("        day 1 of the walk: defender %s, winner %s\n", cleared ? "off the tile" : "still on it",
                    f.w.units.at(f.ua).position == f.tile ? "on the tile" : "waiting");
        check(cleared, "B26d the defender's retreat is walked off the tile");
        int days = 1;
        for (; days < 10 && f.w.units.at(f.ua).position != f.tile; ++days)
            run_unit_march(f.w, reg, day + days);
        check(f.w.units.at(f.ua).position == f.tile, "B26e the winner then steps onto the tile it won");
        check(f.w.tile_controller(f.w.units.at(f.ub).position) == f.def,
              "B26f the defender ended on its own nation's ground");
    }

    // -----------------------------------------------------------------------
    std::printf("\nB27 - BREAKING OFF (Ben, 2026-11-27): a unit marches out of a battle, free; a side gone leaves the field\n");
    {
        const auto march_to = [&reg](fixture& f, entity_id actor, entity_id unit, entity_id tile) {
            corp_command c; c.corp = actor; c.verb = corp_verb::march_unit; c.subject = unit; c.tile = tile;
            return apply_corp_command(f.w, reg, c);
        };
        const auto concluded = [](const battle_tick& bt, entity_id tile, campaign_battle_end& end, entity_id& field) {
            for (const battle_dispatch& d : bt.dispatches)
                if (d.tile == tile && d.end != campaign_battle_end::in_progress)
                {
                    end = d.end;
                    field = d.field_held_by;
                    return true;
                }
            return false;
        };
        // A side tile of the attacker's own tile that is neither the defended tile nor water.
        const auto away_from = [](fixture& f, entity_id from, entity_id not_this) {
            for (int side = 0; side < 6; ++side)
                if (const entity_id n = road_edge_neighbour(f.w, from, side);
                    n != null_entity && n != not_this && hex_side_is_cardinal(side, f.w.tiles.at(from).grid_y))
                    return n;
            return null_entity;
        };

        // The attacker's only unit marches away.
        {
            fixture f;
            build_fixture(f);
            engage(f);
            run_battles(f.w, reg, 0); // a day fought
            const entity_id start = f.w.units.at(f.ua).position;
            const entity_id to = away_from(f, start, f.tile);
            check(march_to(f, f.att, f.ua, f.tile) == corp_command_result::rejected_state
                      && unit_in_battle(f.w, f.ua),
                  "B27a control: a march onto the defended tile is not a break-off");
            const int men = f.w.units.at(f.ua).count;
            check(march_to(f, f.att, f.ua, to) == corp_command_result::applied,
                  "B27b an attacking unit in a battle may march away (anywhere but the defended tile)");
            check(!unit_in_battle(f.w, f.ua) && f.w.units.at(f.ua).order.leaving == f.tile,
                  "B27c ...it is out of the fight at once, the battle's tile its bar");
            campaign_battle_end end = campaign_battle_end::in_progress;
            entity_id field = null_entity;
            const battle_tick bt = run_battles(f.w, reg, 1);
            check(concluded(bt, f.tile, end, field) && end == campaign_battle_end::attacker_withdrew && field == f.def,
                  "B27d its side empty, the battle concludes the next day: the attacker withdrew, the defender holds the field");
            check(f.w.units.at(f.ua).count == men,
                  "B27e ...free: the unit lost no men to leaving");
            check(march_to(f, f.att, f.ua, f.tile) == corp_command_result::rejected_state,
                  "B27f it may not march back onto the battle's tile");
            corp_command halt; halt.corp = f.att; halt.verb = corp_verb::halt_unit; halt.subject = f.ua;
            check(apply_corp_command(f.w, reg, halt) == corp_command_result::applied
                      && f.w.units.at(f.ua).order.leaving == f.tile
                      && march_to(f, f.att, f.ua, f.tile) == corp_command_result::rejected_state,
                  "B27g ...nor after a halt: the halt keeps the bar");
            {
                std::stringstream ss;
                write_world_snapshot(f.w, ss);
                world back;
                check(read_world_snapshot(back, ss) && back.units.at(f.ua).order.leaving == f.tile
                          && back.state_hash(0) == f.w.state_hash(0),
                      "B27h the bar round-trips the save, the hash unchanged");
            }
            check(march_to(f, f.att, f.ua, to) == corp_command_result::applied, "B27i a march elsewhere is taken");
            for (int d = 0; d < 10 && f.w.units.at(f.ua).order.dest != null_entity; ++d)
                run_unit_march(f.w, reg);
            check(f.w.units.at(f.ua).position == to && f.w.units.at(f.ua).order.leaving == null_entity,
                  "B27j ...and on arrival the bar clears");
        }

        // One of two attacking units marches away: the fight goes on.
        {
            fixture f;
            build_fixture(f);
            const entity_id start = f.w.units.at(f.ua).position;
            const entity_id second = add_unit(f.w, f.att, start);
            open_tile_battle(f.w, 0, f.tile, f.att, f.def, { f.ua, second });
            run_battles(f.w, reg, 0);
            check(march_to(f, f.att, second, away_from(f, start, f.tile)) == corp_command_result::applied,
                  "B27k one of two attacking units marches away");
            run_battles(f.w, reg, 1);
            check(!f.w.battles.empty() && f.w.battles.front().state.end == campaign_battle_end::in_progress
                      && unit_in_battle(f.w, f.ua) && !unit_in_battle(f.w, second),
                  "B27l ...the battle goes on with the unit that stayed");
        }

        // The defender's only unit marches away: only onto its own ground; the tile is forfeit.
        {
            fixture f;
            build_fixture(f);
            const entity_id start = f.w.units.at(f.ua).position;
            entity_id mine = null_entity, open = null_entity;
            for (int side = 0; side < 6; ++side)
                if (const entity_id n = road_edge_neighbour(f.w, f.tile, side);
                    n != null_entity && n != start && hex_side_is_cardinal(side, f.w.tiles.at(f.tile).grid_y))
                {
                    if (mine == null_entity) mine = n;
                    else if (open == null_entity) open = n;
                }
            f.w.set_tile_nation(f.tile, f.def);
            f.w.set_tile_nation(mine, f.def);
            engage(f);
            run_battles(f.w, reg, 0);
            check(march_to(f, f.def, f.ub, open) == corp_command_result::rejected_state && unit_in_battle(f.w, f.ub),
                  "B27m a defending unit may not break off onto ground its nation does not control");
            check(march_to(f, f.def, f.ub, mine) == corp_command_result::applied && !unit_in_battle(f.w, f.ub),
                  "B27n ...it may onto its own ground, and is out of the fight");
            campaign_battle_end end = campaign_battle_end::in_progress;
            entity_id field = null_entity;
            const battle_tick bt = run_battles(f.w, reg, 1);
            const unit_component& a = f.w.units.at(f.ua);
            check(concluded(bt, f.tile, end, field) && end == campaign_battle_end::defender_withdrew && field == f.att,
                  "B27o the defender gone, the battle concludes: the attacker holds the field");
            check(a.order.dest == f.tile, "B27p ...the tile is forfeit: the attacking stack is given the advance onto it");
            const std::size_t before = f.w.battles.size();
            for (int d = 0; d < 12 && f.w.units.at(f.ua).position != f.tile; ++d)
                run_unit_march(f.w, reg, 2 + d);
            check(f.w.units.at(f.ub).position == mine && f.w.units.at(f.ua).position == f.tile
                      && f.w.battles.size() == before,
                  "B27q the defender walks off, the attacker walks on after it, and no new battle opens");
        }
    }

    std::printf("\n%d checks, %d failures\n", checks, failures);
    std::printf("%s\n", failures == 0 ? "ALL PASS (0 failures)" : "FAILURES PRESENT");
    return failures == 0 ? 0 : 1;
}
