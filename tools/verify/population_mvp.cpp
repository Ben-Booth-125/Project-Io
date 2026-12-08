// Headless harness for population-static-mvp (BL-047) and workforce-pool-step2
// (BL-042). Verifies without SDL / Lua / ImGui:
//   R3: generate_population_centres seeds centres on Kepler
//   R4: market demand for agricultural_produce is non-zero after the tick pair
//       run_economy_step + clear_markets (the BL-190 population injection lives
//       in clear_markets, after its demand reset)
//   R5: agglomeration -- larger population scale drives more workforce supply
//       (verified via workforce_contention scalar on identical buildings)
// workforce-pool-step2:
//   R1: workforce pool supply derives from population centres; higher scale body
//       supplies more labour (lower workforce_contention at the same demand)
//
// Build (from repo root, after sourcing vcvars64):
//   cl /nologo /std:c++20 /EHsc /I src tools\verify\population_mvp.cpp ^
//      src\world\world.cpp src\world\tile_generation.cpp src\world\nation_generation.cpp ^
//      src\world\corporation_generation.cpp src\world\placement_rules.cpp ^
//      src\world\population_generation.cpp src\world\hard_coded_world.cpp ^
//      src\world\orbital_system.cpp src\world\economy_system.cpp ^
//      src\world\market_clearing.cpp src\world\budget_system.cpp ^
//      /Fo:build_gen\verify\population_mvp\ /Fe:build_gen\verify\population_mvp.exe
// Run:
//   .\build_gen\verify\population_mvp.exe
//
// Note: recipe_registry.cpp is NOT linked -- it depends on Lua. The registry
// is used inline-only (set_thresholds / set_economics / add_recipe are in header).

#include "world/budget_system.hpp"
#include "world/components.hpp"
#include "world/economy_system.hpp"
#include "world/hard_coded_world.hpp"
#include "harness_params.hpp"
#include "world/market_clearing.hpp"
#include "world/recipe_registry.hpp"
#include "world/world.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <memory>
#include <utility>
#include <vector>

static int g_failures = 0;
static int g_passes   = 0;

static void check(bool cond, const char* what, float got = 0.0f, float want = 0.0f)
{
    if (cond) {
        std::printf("  PASS  %s\n", what);
        ++g_passes;
    } else {
        std::printf("  FAIL  %s   (got %.4f, want %.4f)\n", what, got, want);
        ++g_failures;
    }
}

static std::size_t ri(resource_type r)
{
    return static_cast<std::size_t>(r);
}

// ---------------------------------------------------------------------------
// R3 + R4: population centres on Kepler; demand non-zero after econ step
// ---------------------------------------------------------------------------
static void test_population_on_kepler()
{
    std::printf("--- R3: population centres on Kepler ---\n");

    world w = make_hard_coded_world(no_prehistory());
    const entity_id kepler = w.home_body;

    // Count centres whose tile belongs to Kepler.
    int kepler_centres = 0;
    for (const auto& kv : w.population_centres)
    {
        const entity_id cid = kv.first;
        const auto tile_it  = w.population_centre_tile.find(cid);
        if (tile_it == w.population_centre_tile.end())
            continue;
        const auto tc_it = w.tiles.find(tile_it->second);
        if (tc_it != w.tiles.end() && tc_it->second.body == kepler)
            ++kepler_centres;
    }

    std::printf("  Kepler population centres: %d\n", kepler_centres);
    check(kepler_centres >= 20, "Kepler has >= 20 population centres (target 20-40)");

    // At least one Town+ (scale >= 2) from the weighted draw.
    int has_town_plus = 0;
    for (const auto& kv : w.population_centres)
        if (kv.second.scale >= 2) ++has_town_plus;
    check(has_town_plus > 0, "at least one centre scale >= 2 (Town+)");

    // -------------------------------------------------------------------------
    // R4: market demand for agricultural_produce is non-zero after the full tick
    // pair. The population injection lives in clear_markets (after its demand
    // reset — BL-190 ordering fix), so the econ step alone no longer shows it.
    // -------------------------------------------------------------------------
    std::printf("--- R4: agricultural demand non-zero after econ step + clearing ---\n");

    // The comment here used to read "empty -- population injection runs
    // unconditionally", and that premise died with BL-368. inject_population_demand
    // now reads reg.population_demand_basket() (BL-640: the era-resolved fold
    // of the shared tranche and the band's own), which on a default-
    // constructed registry is all zeroes — so this assertion has been measuring an
    // empty basket rather than an absent population, and failing for a reason that
    // had nothing to do with what it tests.
    //
    // Authoring the basket here rather than loading scripts/economy.lua is
    // deliberate and forced: recipe_registry.cpp is not linked into this harness
    // (it pulls sol2/Lua — see the note at the top of this file), so the Lua route
    // is unavailable. The weight below mirrors economy.lua's agricultural_produce
    // row so the check stays anchored to the shipped value rather than an invented
    // one.
    recipe_registry reg;
    {
        population_demand_params pd; // defaults for elasticity/scale, as economy.lua has them
        pd.demand_basket[ri(resource_type::agricultural_produce)] = 0.20f; // economy.lua's row
        reg.set_population_demand(pd);
    }
    const economy_report report = run_economy_step(w, reg);
    clear_markets(w, reg, report);

    // DIAGNOSTIC, added 2026-08-12. This loop used to `break` at the FIRST
    // Kepler market in map order and assert on that one alone, which was only
    // ever safe while the body carried a single market. Print every market's
    // figure and assert on the TOTAL: the requirement is that population demand
    // reaches the market layer, not that it reaches whichever market happens to
    // be iterated first.
    bool  found_demand = false;
    float total_demand = 0.0f;
    int   kepler_markets = 0;
    for (const auto& kv : w.markets)
    {
        const market_component& mc = kv.second;
        if (mc.body != kepler)
            continue;
        const float demand = mc.demand[ri(resource_type::agricultural_produce)];
        std::printf("  Kepler market %d agricultural_produce demand: %.1f\n",
                    kepler_markets, demand);
        ++kepler_markets;
        total_demand += demand;
        found_demand = true;
    }
    {
        std::printf("  Kepler markets: %d, total agricultural_produce demand: %.1f\n",
                    kepler_markets, total_demand);
        check(total_demand > 0.0f,
              "Kepler market.demand[agricultural_produce] > 0 after econ step + clearing");
    }
    if (!found_demand)
    {
        std::printf("  FAIL  No market found for Kepler body\n");
        ++g_failures;
    }
}

// ---------------------------------------------------------------------------
// R5 + workforce-pool-step2 R1: larger population scale -> more labour supply.
//
// Sets up a synthetic world with two bodies; corp owns extraction sites on both.
// body_low  has one pop centre scale 1 of 20k people (supply 20 * k_labour_share = 1.0)
// body_high has one pop centre scale 4 of 1000k people (supply 50.0)
// Labour follows the people (Ben, 2026-11-25): supply is a share of heads, not a scale table.
//
// Pass 1: 1 building per body. body_low supply (1.0) barely covers demand (1).
//         body_high is clearly uncontended (30.0 >> 1).
// Pass 2: +5 buildings on body_low (demand 6 > supply 1). Contention drops on
//         body_low; body_high stays near 1.0.
// ---------------------------------------------------------------------------
static void test_agglomeration_and_pool()
{
    std::printf("--- R5 + workforce-pool-step2 R1: agglomeration workforce supply ---\n");

    world w;

    // One corp owns all buildings.
    const entity_id corp = w.create_entity();
    // BL-1407: the owner is a NATION, and a nation runs a building only when its
    // treasury funds it (plan_state_funding); the retired firm ran unfunded.
    { nation_component nc{}; nc.treasury = 1.0e6f; w.nations[corp] = nc; }

    // body_low: pop scale 1, 20k people -> 1.0 labour unit.
    const entity_id body_low = w.create_entity();
    {
        body_component bc{};
        bc.name        = "Low";
        bc.grid_width  = 10;
        bc.grid_height = 4;
        w.bodies[body_low] = bc;
    }
    {
        const entity_id mkt = w.create_entity();
        market_component mc{};
        mc.body = body_low;
        w.markets[mkt] = mc;
    }
    // Tile for body_low.
    const entity_id tile_low = w.create_entity();
    {
        tile_component tc{};
        tc.body  = body_low;
        tc.grid_x = 0;
        tc.grid_y = 0;
        w.tiles[tile_low] = tc;
    }
    // Pop centre scale 1 on tile_low.
    {
        const entity_id pop = w.create_entity();
        population_centre_component pcc{};
        pcc.scale        = 1;
        pcc.population   = 20;
        pcc.habitability = 1.0f;
        w.population_centres[pop]      = pcc;
        w.population_centre_tile[pop]  = tile_low;
    }

    // body_high: pop scale 4, 1000k people -> 50 labour units.
    const entity_id body_high = w.create_entity();
    {
        body_component bc{};
        bc.name        = "High";
        bc.grid_width  = 10;
        bc.grid_height = 4;
        w.bodies[body_high] = bc;
    }
    {
        const entity_id mkt = w.create_entity();
        market_component mc{};
        mc.body = body_high;
        w.markets[mkt] = mc;
    }
    const entity_id tile_high = w.create_entity();
    {
        tile_component tc{};
        tc.body  = body_high;
        tc.grid_x = 0;
        tc.grid_y = 0;
        w.tiles[tile_high] = tc;
    }
    {
        const entity_id pop = w.create_entity();
        population_centre_component pcc{};
        pcc.scale        = 4;
        pcc.population   = 1000;
        pcc.habitability = 1.0f;
        w.population_centres[pop]      = pcc;
        w.population_centre_tile[pop]  = tile_high;
    }

    // Helper: add an extraction site on a given tile for the shared corp.
    // workforce_assigned = 1.0 so the economy system counts 1 unit of labour
    // demand for this building (as if it was at full staffing at construction).
    auto add_extractor = [&](entity_id tile_id)
    {
        building_component bld{};
        bld.tile              = tile_id;
        bld.type              = building_type::extraction_site;
        bld.target_resource   = resource_type::iron_ore;
        bld.workforce_target  = 100;
        bld.workforce_assigned = 1.0f; // demand counts only non-zero assigned workers
        const entity_id bid   = w.create_entity();
        w.buildings[bid] = bld;
        w.nations[corp].state_assets.push_back(bid);
    };

    // BL-1745 (labour per province): a pool is its owner nation's - the centres on the
    // owner's tiles staff its buildings - so the fixture's ground is the owner's.
    w.tile_to_nation[tile_low]  = corp;
    w.tile_to_nation[tile_high] = corp;

    // One extractor on each body.
    add_extractor(tile_low);
    add_extractor(tile_high);

    recipe_registry reg;
    building_economics ex{};
    ex.base_rate  = 10.0f;
    ex.maintenance = 2.0f;
    ex.base_wage  = 5.0f;
    reg.set_economics(building_type::extraction_site, ex);
    reg.set_thresholds(1.0f, 0.2f);

    // Pass 1.
    economy_report r1 = run_economy_step(w, reg);
    const auto key_low  = std::make_pair(corp, body_low);
    const auto key_high = std::make_pair(corp, body_high);
    const auto i1l = r1.workforce_contention.find(key_low);
    const auto i1h = r1.workforce_contention.find(key_high);
    const float c1l = (i1l != r1.workforce_contention.end()) ? i1l->second : 1.0f;
    const float c1h = (i1h != r1.workforce_contention.end()) ? i1h->second : 1.0f;
    std::printf("  Pass 1: scale-1=%.4f  scale-4=%.4f\n", c1l, c1h);
    check(std::fabs(c1l - 1.0f) < 1e-3f,
          "scale-1 body starts uncontended with 1 building (supply 1.0 == demand 1)");
    check(std::fabs(c1h - 1.0f) < 1e-3f,
          "scale-4 body is uncontended with 1 building (supply 50 >> demand 1)");

    // Pass 2: +5 extractors on body_low (demand 6 > supply 1.0).
    for (int i = 0; i < 5; ++i)
        add_extractor(tile_low);

    economy_report r2 = run_economy_step(w, reg);
    const auto i2l = r2.workforce_contention.find(key_low);
    const auto i2h = r2.workforce_contention.find(key_high);
    const float c2l = (i2l != r2.workforce_contention.end()) ? i2l->second : 1.0f;
    const float c2h = (i2h != r2.workforce_contention.end()) ? i2h->second : 1.0f;
    std::printf("  Pass 2: scale-1=%.4f  scale-4=%.4f\n", c2l, c2h);

    check(c2l < 1.0f,
          "scale-1 body becomes contended (6 buildings vs supply 1.0)");
    check(c2h >= 0.99f,
          "scale-4 body stays near-uncontended (supply 50 >> demand 6)");
    check(c2l < c2h,
          "scale-1 body worse contention than scale-4 under same demand");
}

// ---------------------------------------------------------------------------
// population-dynamic R2: body habitability < 0.6 applies a reduced workforce
// multiplier. Uses a synthetic single-body world with habitability=0.3.
// With one building (demand 1) and pop supply 1.0, contention should be 1.0
// normally, but the hab scalar reduces it to 0.5 + (0.3/0.6)*0.5 = 0.75.
// ---------------------------------------------------------------------------
static void test_habitability_scalar()
{
    std::printf("--- population-dynamic R2: habitability scalar ---\n");

    world w;

    const entity_id corp = w.create_entity();
    // BL-1407: the owner is a NATION, and a nation runs a building only when its
    // treasury funds it (plan_state_funding); the retired firm ran unfunded.
    { nation_component nc{}; nc.treasury = 1.0e6f; w.nations[corp] = nc; }

    const entity_id body = w.create_entity();
    {
        body_component bc{};
        bc.name        = "LowHab";
        bc.grid_width  = 10;
        bc.grid_height = 4;
        w.bodies[body] = bc;
    }

    {
        const entity_id mkt = w.create_entity();
        market_component mc{};
        mc.body = body;
        w.markets[mkt] = mc;
    }

    const entity_id tile = w.create_entity();
    {
        tile_component tc{};
        tc.body  = body;
        tc.grid_x = 0;
        tc.grid_y = 0;
        w.tiles[tile] = tc;
    }
    w.tile_to_nation[tile] = corp; // BL-1745: the pool is the owner's centres'

    // Pop centre with habitability 0.3 (below the 0.6 threshold).
    {
        const entity_id pop = w.create_entity();
        population_centre_component pcc{};
        pcc.scale        = 2;   // supply = 50k * k_labour_share = 2.5
        pcc.population   = 50;
        pcc.habitability = 0.3f; // triggers hab_scalar = 0.5 + (0.3/0.6)*0.5 = 0.75
        w.population_centres[pop]     = pcc;
        w.population_centre_tile[pop] = tile;
    }

    // One extraction site (demand = 1.0 workforce_assigned).
    {
        building_component bld{};
        bld.tile               = tile;
        bld.type               = building_type::extraction_site;
        bld.target_resource    = resource_type::iron_ore;
        bld.workforce_target   = 100;
        bld.workforce_assigned = 1.0f;
        const entity_id bid    = w.create_entity();
        w.buildings[bid] = bld;
        w.nations[corp].state_assets.push_back(bid);
    }

    recipe_registry reg;
    building_economics ex{};
    ex.base_rate  = 10.0f;
    ex.base_wage  = 5.0f;
    reg.set_economics(building_type::extraction_site, ex);
    reg.set_thresholds(1.0f, 0.2f);

    const economy_report rpt = run_economy_step(w, reg);

    // body_habitability should reflect the pop centre's hab (0.3).
    const auto hit = rpt.body_habitability.find(body);
    const float hab = (hit != rpt.body_habitability.end()) ? hit->second : 1.0f;
    std::printf("  body_habitability=%.4f\n", hab);
    check(hab < 0.5f, "body with habitability=0.3 centre reports hab < 0.5");

    // Contention for this corp/body: supply = 2.5, demand = 1.0 -> raw = 1.0,
    // then hab_scalar = 0.5 + (0.3/0.6)*0.5 = 0.75 applied -> contention < 1.0.
    const auto key = std::make_pair(corp, body);
    const auto cit = rpt.workforce_contention.find(key);
    const float contention = (cit != rpt.workforce_contention.end()) ? cit->second : 1.0f;
    std::printf("  contention=%.4f (expected ~0.75)\n", contention);
    check(contention < 1.0f, "low-habitability body has contention < 1.0 (hab scalar applies)");
    check(contention > 0.5f, "low-habitability body contention > 0.5 (not fully throttled at 0.3)");
}

// ---------------------------------------------------------------------------
// population-dynamic R3: sustained ticks with habitability >= 0.5 AND met
// ratio >= 0.5 cause a scale-1 centre at the scale-2 headcount rung to promote
// (BL-616: promotion is population-driven — rung + sustained window).
// Sets food supply equal to demand each tick to satisfy the growth condition.
// ---------------------------------------------------------------------------
static void test_population_growth()
{
    std::printf("--- population-dynamic R3: population growth level-up ---\n");

    world w;

    const entity_id body = w.create_entity();
    {
        body_component bc{};
        bc.name = "GrowBody";
        bc.grid_width  = 10;
        bc.grid_height = 4;
        w.bodies[body] = bc;
    }

    const entity_id tile = w.create_entity();
    {
        tile_component tc{};
        tc.body  = body;
        tc.grid_x = 0;
        tc.grid_y = 0;
        w.tiles[tile] = tc;
    }

    // Market: food supply set equal to demand each iteration.
    const entity_id mkt = w.create_entity();
    {
        market_component mc{};
        mc.body = body;
        w.markets[mkt] = mc;
    }

    // Pop centre scale 1, good habitability. BL-616 (centre promotion and
    // decline) made promotion POPULATION-driven: a centre promotes when its
    // headcount has held above the NEXT tier's rung (k_population_for_scale)
    // for a sustained window, so this fixture seeds the headcount AT the
    // scale-2 rung (50) and the window (50 qualifying ticks) is what the run
    // proves — the old fixed 200-tick accumulator threshold is gone.
    const entity_id pop = w.create_entity();
    {
        population_centre_component pcc{};
        pcc.scale        = 1;
        pcc.population   = 50;
        pcc.habitability = 0.9f;
        w.population_centres[pop]     = pcc;
        w.population_centre_tile[pop] = tile;
    }

    recipe_registry reg;

    // Run 210 ticks. Before each tick, satisfy food supply = demand to keep the
    // met-supply gate satisfied. (With this empty registry the demand basket is
    // all-zero, so the gate is trivially met regardless — the supply dance is
    // belt-and-braces against a future non-empty basket.) The population demand
    // itself is injected by clear_markets (BL-190 ordering fix), not the econ
    // step. BL-616: promotion fires once the rung-level headcount has held
    // through the 50-tick sustained window, so 210 ticks is ample.
    for (int t = 0; t < 210; ++t)
    {
        // Set food supply to match last tick's demand (or enough to be >= 50%).
        market_component& mc = w.markets.at(mkt);
        const std::size_t food_idx = static_cast<std::size_t>(resource_type::agricultural_produce);
        mc.supply[food_idx] = mc.demand[food_idx] > 0.0f ? mc.demand[food_idx] : 1.0f;

        const economy_report rep = run_economy_step(w, reg);
        clear_markets(w, reg, rep);
    }

    const population_centre_component& pcc_after = w.population_centres.at(pop);
    std::printf("  after 210 ticks: scale %d population %d (growth_accumulator=%d)\n",
                pcc_after.scale, pcc_after.population, pcc_after.growth_accumulator);
    // Promotion is a build (Ben, 2026-11-25; POPULATION.md § Promotion is a build): a fed
    // centre grows its heads, and its tier holds until centre works complete on it.
    check(pcc_after.population > 50, "a fed centre grows its population");
    check(pcc_after.scale == 1, "the tier holds: no automatic promotion (promotion is a build)");
}

// ---------------------------------------------------------------------------
// BL-1163 (play villages decline): the growth gate is judged PER CENTRE, at the
// centre's OWN market, over the HOUSEHOLD basket it bids there
// (population_met_ratio). This replaces BL-357's body-wide aggregate, which it
// deliberately reverses: one market's shortage must not shrink a centre that
// clears elsewhere, and another market's plenty must not grow one that starves.
// Two markets on one body, each anchored on its own tile; the centre stands on
// A's anchor, so it clears at A. Market state is set by hand each tick (no
// clear_markets — the growth step reads the household bid and fill as the
// previous clearing left them; BL-1196 made the fill a real draw, so the
// registers are `household_bid` / `household_fill`, not supply / demand).
//   Run 1: A met (10/10), B starved (0/10)          -> grows (B is not its market)
//   Run 2: A starved (0/10), B met (10/10)          -> does NOT grow (the old
//          aggregate read 10/20 = 0.5 and grew it)
//   Run 3: A's household good met, A's STEEL 0/10   -> grows (steel is a firm's
//          want, not the household's — out of the basket)
// ---------------------------------------------------------------------------
static void test_multi_market_growth_aggregate()
{
    std::printf("--- BL-1163: growth gate judged at the centre's own market, household basket ---\n");

    world w;

    const entity_id body = w.create_entity();
    {
        body_component bc{};
        bc.name        = "TwoMkt";
        bc.grid_width  = 10;
        bc.grid_height = 4;
        w.bodies[body] = bc;
    }

    auto make_tile = [&](int x, int y) {
        const entity_id t = w.create_entity();
        tile_component tc{};
        tc.body   = body;
        tc.grid_x = x;
        tc.grid_y = y;
        w.tiles[t] = tc;
        return t;
    };
    const entity_id tile   = make_tile(0, 0); // A's anchor; the centre stands here
    const entity_id tile_b = make_tile(9, 3); // B's anchor, far side of the body

    const std::size_t food  = ri(resource_type::agricultural_produce);
    const std::size_t steel = ri(resource_type::steel);

    auto make_market = [&](entity_id anchor) {
        const entity_id m = w.create_entity();
        market_component mc{};
        mc.body        = body;
        mc.centre_tile = anchor;
        mc.base_price[food]  = 1.0f; // priced, so the household bids it
        mc.base_price[steel] = 1.0f;
        w.markets[m] = mc;
        return m;
    };
    const entity_id mkt_a = make_market(tile);
    const entity_id mkt_b = make_market(tile_b);
    check(market_for_tile(w, tile) == mkt_a, "fixture: the centre's tile clears at market A");

    const entity_id pop = w.create_entity();
    {
        population_centre_component pcc{};
        pcc.scale        = 1;
        pcc.population   = 50; // at the scale-2 rung — BL-616 promotion is population-driven (see R3 above)
        pcc.habitability = 0.9f;
        w.population_centres[pop]     = pcc;
        w.population_centre_tile[pop] = tile;
    }

    // The household basket: one good. No growth-side list exists any more.
    recipe_registry reg;
    {
        population_demand_params pd;
        pd.demand_basket[food] = 1.0f;
        reg.set_population_demand(pd);
    }

    auto run = [&](float a_food, float b_food, float a_steel) {
        population_centre_component& pcc = w.population_centres.at(pop);
        pcc.scale              = 1;
        pcc.population         = 50;
        pcc.growth_accumulator = 0;
        for (int t = 0; t < 210; ++t)
        {
            market_component& a = w.markets.at(mkt_a);
            market_component& b = w.markets.at(mkt_b);
            a.household_bid[food]  = 10.0f; a.household_fill[food]  = a_food;
            b.household_bid[food]  = 10.0f; b.household_fill[food]  = b_food;
            // Steel: a firm's want on the ordinary registers. Never a household
            // bid, so it never reaches the gate (run 3).
            a.demand[steel] = 10.0f; a.supply[steel] = a_steel;
            run_economy_step(w, reg);
        }
        // Promotion is a build (Ben, 2026-11-25): growth is read in heads, not the tier.
        return w.population_centres.at(pop).population;
    };

    const int s1 = run(10.0f, 0.0f, 10.0f);
    std::printf("  run 1 (A met, B starved): population %d, met at A %.2f\n", s1,
                population_met_ratio(w, reg, mkt_a));
    check(s1 > 50, "centre grows when ITS market fills the household bid (B's shortage is not its)");

    const int s2 = run(0.0f, 10.0f, 10.0f);
    std::printf("  run 2 (A starved, B met): population %d, met at A %.2f\n", s2,
                population_met_ratio(w, reg, mkt_a));
    check(s2 <= 50, "centre does not grow when its own market starves, whatever B holds");

    const int s3 = run(10.0f, 0.0f, 0.0f);
    std::printf("  run 3 (A household met, A steel 0/10): population %d, met at A %.2f\n", s3,
                population_met_ratio(w, reg, mkt_a));
    check(s3 > 50, "a firm's want (steel) unmet does not hold a centre back");
}

// ---------------------------------------------------------------------------
// Household stack review fix: a market made since the last clear has recorded
// NO household bid, so population_met_ratio's 1.0 there is "no reading". The
// growth gate must CARRY the centre's streak (no step either way), not read it
// met — one spurious met tick would reset a decline streak.
//   U1: market prices the basket good, bid 0 everywhere -> recorded = false;
//       a centre on a -7 decline streak keeps -7 and its population.
//   U2: once a bid is recorded (bid 10, fill 0) -> recorded = true and the
//       streak extends to -8 (the ordinary decline arm).
//   U3: a market pricing NO basket good -> recorded = true, 1.0 (unchanged:
//       nothing the people could want there).
// ---------------------------------------------------------------------------
static void test_unrecorded_bid_carries_streak()
{
    std::printf("--- review fix: a market with no recorded household bid carries the streak ---\n");

    world w;
    const entity_id body = w.create_entity();
    {
        body_component bc{};
        bc.name        = "NewMkt";
        bc.grid_width  = 4;
        bc.grid_height = 4;
        w.bodies[body] = bc;
    }
    const entity_id tile = w.create_entity();
    {
        tile_component tc{};
        tc.body = body;
        w.tiles[tile] = tc;
    }
    const std::size_t food  = ri(resource_type::agricultural_produce);
    const std::size_t steel = ri(resource_type::steel);
    const entity_id mkt = w.create_entity();
    {
        market_component mc{};
        mc.body        = body;
        mc.centre_tile = tile;
        mc.base_price[food] = 1.0f; // priced: the households WOULD bid it
        w.markets[mkt] = mc;
    }
    const entity_id pop = w.create_entity();
    {
        population_centre_component pcc{};
        pcc.scale              = 1;
        pcc.population         = 20; // between the scale-1 and scale-2 rungs
        pcc.habitability       = 0.9f;
        pcc.growth_accumulator = -7; // mid decline streak
        w.population_centres[pop]     = pcc;
        w.population_centre_tile[pop] = tile;
    }
    recipe_registry reg;
    {
        population_demand_params pd;
        pd.demand_basket[food] = 1.0f;
        reg.set_population_demand(pd);
    }

    bool recorded = true;
    const float m0 = population_met_ratio(w, reg, mkt, &recorded);
    std::printf("  U1 no bid recorded: met %.2f recorded %d\n", m0, recorded ? 1 : 0);
    check(!recorded, "U1 a market pricing the basket with no recorded bid reports recorded = false");
    run_economy_step(w, reg);
    {
        const population_centre_component& pcc = w.population_centres.at(pop);
        std::printf("  U1 after one step: streak %d population %d\n", pcc.growth_accumulator, pcc.population);
        check(pcc.growth_accumulator == -7 && pcc.population == 20,
              "U1 the decline streak is CARRIED (no spurious met tick resets it)");
    }

    {
        market_component& mc = w.markets.at(mkt);
        mc.household_bid[food]  = 10.0f;
        mc.household_fill[food] = 0.0f;
    }
    recorded = false;
    const float m1 = population_met_ratio(w, reg, mkt, &recorded);
    run_economy_step(w, reg);
    std::printf("  U2 bid recorded, unfilled: met %.2f recorded %d streak %d\n", m1, recorded ? 1 : 0,
                w.population_centres.at(pop).growth_accumulator);
    check(recorded && w.population_centres.at(pop).growth_accumulator == -8,
          "U2 a recorded unmet bid extends the decline streak as before");

    {
        market_component& mc = w.markets.at(mkt);
        mc.base_price.fill(0.0f);
        mc.base_price[steel] = 1.0f; // prices only a firm's good
        mc.household_bid.fill(0.0f);
        mc.household_fill.fill(0.0f);
    }
    recorded = false;
    const float m2 = population_met_ratio(w, reg, mkt, &recorded);
    std::printf("  U3 no basket good priced: met %.2f recorded %d\n", m2, recorded ? 1 : 0);
    check(recorded && m2 == 1.0f, "U3 a market pricing no basket good still reads 1.0, recorded");
}

// ---------------------------------------------------------------------------
// POPULATION_GROWTH_RATE review fixes (POPULATION.md § Growth, decline and
// razing, "Growth is a rate"). One market, one centre, the bid recorded by hand.
//   G1: a centre drained to 0 heads (recruiting, recruits.cpp take_heads) with
//       its staples met takes no rate step: it stays at 0, it does not get a
//       head back from nothing on every tick.
//   G2: a carry just under 1 whose step rounds to 1.0f in the narrowing is a
//       whole head: population +1, carry 0 (not the head silently dropped).
//   G3: upper goods bid and filled with NO staple priced: staples read 0, the
//       staples floor fails, and the centre declines rather than grows.
// ---------------------------------------------------------------------------
static void test_growth_rate_review_fixes()
{
    std::printf("--- POPULATION_GROWTH_RATE review fixes: empty centres, the carry edge, no staples ---\n");

    const std::size_t food  = ri(resource_type::agricultural_produce);
    const std::size_t cloth = ri(resource_type::cloth);
    struct fixture
    {
        world w;
        entity_id mkt = null_entity, pop = null_entity;
        recipe_registry reg;
    };
    // `staple_priced` false: food is in the basket but the market prices none.
    auto make = [&](int population, float carry, bool staple_priced, const growth_params& gp) {
        auto f = std::make_unique<fixture>();
        world& w = f->w;
        const entity_id body = w.create_entity();
        {
            body_component bc{};
            bc.name        = "Rate";
            bc.grid_width  = 4;
            bc.grid_height = 4;
            w.bodies[body] = bc;
        }
        const entity_id tile = w.create_entity();
        {
            tile_component tc{};
            tc.body = body;
            w.tiles[tile] = tc;
        }
        f->mkt = w.create_entity();
        {
            market_component mc{};
            mc.body        = body;
            mc.centre_tile = tile;
            if (staple_priced)
            {
                mc.base_price[food]     = 1.0f;
                mc.household_bid[food]  = 10.0f;
                mc.household_fill[food] = 10.0f; // staples fully met
            }
            mc.base_price[cloth]     = 1.0f;
            mc.household_bid[cloth]  = 10.0f;
            mc.household_fill[cloth] = 10.0f;    // upper rung fully met
            w.markets[f->mkt] = mc;
        }
        f->pop = w.create_entity();
        {
            population_centre_component pcc{};
            pcc.scale        = 1;
            pcc.population   = population;
            pcc.habitability = 0.9f;
            pcc.growth_carry = carry;
            w.population_centres[f->pop]     = pcc;
            w.population_centre_tile[f->pop] = tile;
        }
        population_demand_params pd;
        pd.demand_basket[food] = 1.0f; // the shared tranche: the staple
        era_basket upper;
        upper.demand_basket[cloth] = 1.0f; // a band row: an upper rung
        pd.baskets.push_back(upper);
        f->reg.set_population_demand(pd);
        f->reg.set_growth(gp);
        return f;
    };

    // G1 — drained to zero.
    {
        auto f = make(0, 0.0f, true, growth_params{});
        for (int t = 0; t < 5; ++t)
            run_economy_step(f->w, f->reg);
        const population_centre_component& pcc = f->w.population_centres.at(f->pop);
        std::printf("  G1 a 0-head centre, staples met, after 5 steps: population %d carry %.4f\n",
                    pcc.population, static_cast<double>(pcc.growth_carry));
        check(pcc.population == 0 && pcc.growth_carry == 0.0f,
              "G1 a centre at 0 heads takes no rate step (no head from nothing)",
              static_cast<float>(pcc.population), 0.0f);
    }

    // G2 — the carry edge. A rate of 2e-7 a year on one thousand heads adds
    // 5e-8 a quarter; on a carry of nextafter(1, 0) = 0.99999994 the sum is
    // 0.99999999, past the midpoint 0.99999997, so it narrows to 1.0f.
    {
        growth_params gp;
        gp.base_rate_raw       = 2.0e-7f;
        gp.base_rate_qualified = 2.0e-7f;
        gp.consumer_bonus      = 0.0f;
        const float edge = std::nextafter(1.0f, 0.0f);
        auto f = make(1, edge, true, gp);
        run_economy_step(f->w, f->reg);
        const population_centre_component& pcc = f->w.population_centres.at(f->pop);
        std::printf("  G2 carry %.8f + 5e-8: population 1 -> %d carry %.8f\n",
                    static_cast<double>(edge), pcc.population, static_cast<double>(pcc.growth_carry));
        check(pcc.population == 2 && pcc.growth_carry == 0.0f,
              "G2 a carry that rounds to 1.0f is a whole head: population +1, carry 0",
              static_cast<float>(pcc.population), 2.0f);
    }

    // G3 — upper goods and no staple.
    {
        auto f = make(1000, 0.0f, false, growth_params{});
        const population_fill fill = population_basket_fill(f->w, f->reg, f->mkt);
        const centre_growth_reading g = read_centre_growth(f->w, f->reg, f->pop, nullptr);
        run_economy_step(f->w, f->reg);
        const population_centre_component& pcc = f->w.population_centres.at(f->pop);
        std::printf("  G3 cloth met, no staple priced: staples %.2f upper %.2f staples_ok %d rate %+.4f; 1000 -> %d\n",
                    static_cast<double>(fill.staples), static_cast<double>(fill.upper), g.staples_ok ? 1 : 0,
                    static_cast<double>(g.annual_rate), pcc.population);
        check(fill.recorded && fill.staples == 0.0f && fill.upper == 1.0f && !g.staples_ok && g.annual_rate < 0.0f,
              "G3 upper goods bid with no staple: staples read 0 and the staples floor fails");
        check(pcc.population < 1000 && pcc.growth_accumulator < 0,
              "G3 ... and the centre declines rather than grows", static_cast<float>(pcc.population), 999.0f);
    }
}

// ---------------------------------------------------------------------------
// BL-1196 (households consume): MULTI-TICK. The households a market serves draw
// their bid off its shelf at the end of every clear, and the next tick's growth
// gate reads what they received (household_fill / household_bid). A one-tick
// row cannot see a shelf drain, so every row here runs the real tick pair
// (run_economy_step + clear_markets) for 60 ticks.
//
// The fixture pins the bid: elasticity exponent 0 (factor 1 at any price) and
// demand_scale 10, so a scale-1 centre bids exactly 10 food a tick. Population
// 20 sits between the scale-1 and scale-2 rungs (10 / 50), so no promotion or
// demotion changes the bid mid-run; a growth or shed step is max(1, 20/25) = 1.
// No corporation exists, so nothing is ever LISTED — supply stays 0 every tick.
// Under the pro-rata stand-in (supply / demand) such a centre read met 0 and
// could never grow beside a full shelf; under the draw it eats the shelf.
//
//   Row D1 (draw down): shelf 300. Every clear takes min(10, shelf) — the shelf
//          falls by exactly the fill, to 0 after 30 clears, 300 drawn in all.
//          While it lasts the centre grows; once it is bare the centre sheds.
//   Row D2 (threshold): the shelf is restocked by hand before every tick (a
//          stand-in seller) with 0.6 x the bid: met 0.6 -> grows. With 0.4 x
//          the bid: met 0.4 -> sheds. The draw, not the stock, decides.
//   Row D3 (pooled, pro rata): two centres (scale 1 and 2 -> bids 10 and 20)
//          share one market restocked with 15 a tick: the pooled bid is 30,
//          the fill 15, and both centres read met 0.5.
// ---------------------------------------------------------------------------
static void test_household_draw_multi_tick()
{
    std::printf("--- BL-1196: households draw their basket off the shelf; growth reads the fill ---\n");

    const std::size_t food = ri(resource_type::agricultural_produce);

    struct fixture
    {
        world w;
        entity_id mkt = null_entity;
        std::vector<entity_id> pops;
        recipe_registry reg;
    };
    auto make = [&](std::initializer_list<int> scales) {
        auto f = std::make_unique<fixture>();
        world& w = f->w;
        const entity_id body = w.create_entity();
        {
            body_component bc{};
            bc.name        = "Shelf";
            bc.grid_width  = 4;
            bc.grid_height = 4;
            w.bodies[body] = bc;
        }
        const entity_id tile = w.create_entity();
        {
            tile_component tc{};
            tc.body = body;
            w.tiles[tile] = tc;
        }
        f->mkt = w.create_entity();
        {
            market_component mc{};
            mc.body            = body;
            mc.base_price[food] = 1.0f;
            w.markets[f->mkt]  = mc;
        }
        for (const int sc : scales)
        {
            const entity_id pop = w.create_entity();
            population_centre_component pcc{};
            pcc.scale        = sc;
            pcc.population   = (sc == 1) ? 20 : 120; // each between its rungs
            pcc.habitability = 0.9f;
            w.population_centres[pop]     = pcc;
            w.population_centre_tile[pop] = tile;
            f->pops.push_back(pop);
        }
        population_demand_params pd;
        pd.demand_basket[food] = 1.0f;
        pd.demand_elasticity   = 0.0f;  // factor 1 at every price
        pd.demand_scale        = 10.0f; // 10 a tick per scale point
        f->reg.set_population_demand(pd);
        return f;
    };
    auto tick = [](fixture& f) {
        const economy_report rep = run_economy_step(f.w, f.reg);
        clear_markets(f.w, f.reg, rep);
    };

    // ---- D1: a 300-unit shelf drawn down over 60 clears -------------------
    {
        auto f = make({ 1 });
        f->w.markets.at(f->mkt).inventory[food] = 300.0f;
        float drawn = 0.0f, max_err = 0.0f, max_supply = 0.0f;
        int pop_at_empty = -1, tick_empty = -1;
        for (int t = 1; t <= 60; ++t)
        {
            const float before = f->w.markets.at(f->mkt).inventory[food];
            tick(*f);
            const market_component& mc = f->w.markets.at(f->mkt);
            const float fill = mc.household_fill[food];
            drawn += fill;
            max_err = std::max(max_err, std::fabs((before - fill) - mc.inventory[food]));
            max_err = std::max(max_err, std::fabs(fill - std::min(mc.household_bid[food], before)));
            max_supply = std::max(max_supply, mc.supply[food]);
            if (tick_empty < 0 && mc.inventory[food] <= 0.0f)
            {
                tick_empty   = t;
                // The growth pass of the NEXT tick still reads this full fill,
                // so the fed streak ends one tick later; read pop here anyway.
                pop_at_empty = f->w.population_centres.at(f->pops[0]).population;
            }
        }
        const market_component& mc = f->w.markets.at(f->mkt);
        const int pop_end = f->w.population_centres.at(f->pops[0]).population;
        std::printf("  D1 bid %.2f/tick, nothing listed (max supply %.2f); shelf bare after clear %d, %.2f drawn in all\n",
                    mc.household_bid[food], max_supply, tick_empty, drawn);
        std::printf("     population 20 -> %d at the empty shelf -> %d at tick 60 (met now %.2f)\n",
                    pop_at_empty, pop_end, population_met_ratio(f->w, f->reg, f->mkt));
        check(std::fabs(mc.household_bid[food] - 10.0f) < 1e-4f, "D1 the pinned bid is 10 a tick",
              mc.household_bid[food], 10.0f);
        check(max_err < 1e-3f, "D1 every clear: fill = min(bid, shelf) and the shelf falls by exactly the fill",
              max_err, 0.0f);
        check(tick_empty == 30, "D1 the 300 shelf is bare after exactly 30 clears", static_cast<float>(tick_empty), 30.0f);
        check(std::fabs(drawn - 300.0f) < 1e-2f, "D1 households drew the whole shelf and nothing more", drawn, 300.0f);
        check(max_supply == 0.0f, "D1 nothing was listed: the fill came off the shelf, not off listings");
        check(pop_at_empty > 20, "D1 the centre GREW while its draw met the bid (supply was 0 the whole time)",
              static_cast<float>(pop_at_empty), 21.0f);
        check(pop_end < pop_at_empty, "D1 the centre SHED once the shelf was bare",
              static_cast<float>(pop_end), static_cast<float>(pop_at_empty));
    }

    // ---- D2: restocked at 0.6 / 0.4 of the bid -----------------------------
    auto restocked = [&](float share, float& met_out) {
        auto f = make({ 1 });
        for (int t = 1; t <= 60; ++t)
        {
            f->w.markets.at(f->mkt).inventory[food] += share * 10.0f; // the stand-in seller
            tick(*f);
        }
        met_out = population_met_ratio(f->w, f->reg, f->mkt);
        return f->w.population_centres.at(f->pops[0]).population;
    };
    {
        float met_hi = 0.0f, met_lo = 0.0f;
        const int pop_hi = restocked(0.6f, met_hi);
        const int pop_lo = restocked(0.4f, met_lo);
        std::printf("  D2 restocked 0.6 x bid: met %.2f, population 20 -> %d; 0.4 x bid: met %.2f, 20 -> %d\n",
                    met_hi, pop_hi, met_lo, pop_lo);
        check(std::fabs(met_hi - 0.6f) < 1e-4f && pop_hi > 20, "D2 a draw meeting 0.6 of the bid grows the centre",
              static_cast<float>(pop_hi), 21.0f);
        check(std::fabs(met_lo - 0.4f) < 1e-4f && pop_lo < 20, "D2 a draw meeting 0.4 of the bid sheds it",
              static_cast<float>(pop_lo), 19.0f);
    }

    // ---- D3: two centres, one market, pooled pro rata ----------------------
    {
        auto f = make({ 1, 2 });
        for (int t = 1; t <= 5; ++t)
        {
            f->w.markets.at(f->mkt).inventory[food] += 15.0f;
            tick(*f);
        }
        const market_component& mc = f->w.markets.at(f->mkt);
        const float met = population_met_ratio(f->w, f->reg, f->mkt);
        std::printf("  D3 pooled bid %.2f, fill %.2f, shelf %.2f, met %.2f (both centres read it)\n",
                    mc.household_bid[food], mc.household_fill[food], mc.inventory[food], met);
        check(std::fabs(mc.household_bid[food] - 30.0f) < 1e-3f && std::fabs(mc.household_fill[food] - 15.0f) < 1e-3f
                  && mc.inventory[food] < 1e-3f,
              "D3 two centres' bids pool (10 + 20) and draw the 15 restocked", mc.household_fill[food], 15.0f);
        check(std::fabs(met - 0.5f) < 1e-4f, "D3 every centre on the market reads the same share, 0.5", met, 0.5f);
    }
}

// ---------------------------------------------------------------------------
// BL-1217 G1b R3 (MARKETS.md step 3, "Re-ruled — the pull draws after the
// processors", Ben 2026-10-09): the background basket leaves one tick of the
// market's PROCESSOR want (`processor_want`, the processors' posted want this
// clear) on the shelf and draws only what is above it. Pure arithmetic on
// draw_background_basket — the register is set by hand.
//   B1 no processor want:           shelf 100, bid 30 -> draws 30, shelf 70
//   B2 want 80 leaves 20 above it:  shelf 100, bid 30 -> draws 20, shelf 80
//   B3 want over the shelf:         shelf  50, bid 30 -> draws  0, shelf 50
//   B4 switch off:                  shelf 100, bid 30 -> draws  0, shelf 100
// ---------------------------------------------------------------------------
static void test_background_draw_after_processors()
{
    std::printf("--- BL-1217 R3: the background pull draws after one tick of processor want ---\n");
    const std::size_t g = ri(resource_type::machinery);
    auto run = [&](bool consumes, float shelf, float bid, float want, float& fill, float& left) {
        world w;
        const entity_id mkt = w.create_entity();
        market_component mc{};
        mc.inventory[g]      = shelf;
        mc.background_bid[g] = bid;
        mc.processor_want[g] = want;
        w.markets[mkt]       = mc;
        recipe_registry reg;
        background_demand_params bd;
        bd.consumes = consumes;
        reg.set_background_demand(bd);
        draw_background_basket(w, reg);
        fill = w.markets.at(mkt).background_fill[g];
        left = w.markets.at(mkt).inventory[g];
    };
    float f = 0.0f, s = 0.0f;
    run(true, 100.0f, 30.0f, 0.0f, f, s);
    std::printf("  B1 shelf 100, bid 30, want 0: drew %.2f, shelf %.2f\n", f, s);
    check(f == 30.0f && s == 70.0f, "B1 no processor want: the pull draws its whole bid", f, 30.0f);
    run(true, 100.0f, 30.0f, 80.0f, f, s);
    std::printf("  B2 shelf 100, bid 30, want 80: drew %.2f, shelf %.2f\n", f, s);
    check(f == 20.0f && s == 80.0f, "B2 the pull draws only what stands above one tick of processor want", f, 20.0f);
    run(true, 50.0f, 30.0f, 80.0f, f, s);
    std::printf("  B3 shelf 50, bid 30, want 80: drew %.2f, shelf %.2f\n", f, s);
    check(f == 0.0f && s == 50.0f, "B3 a shelf under the processor want is left whole", f, 0.0f);
    run(false, 100.0f, 30.0f, 0.0f, f, s);
    std::printf("  B4 switch off: drew %.2f, shelf %.2f\n", f, s);
    check(f == 0.0f && s == 100.0f, "B4 consumes = false leaves the shelf untouched", f, 0.0f);
}

// ---------------------------------------------------------------------------
// BL-1217 G1b R3 round 2: the SAME rule through the real tick —
// run_economy_step + clear_markets, nothing set by hand but the opening state.
// Market A (body 1) holds three buildings of one corp and one population centre
// (the background pull's scale):
//   P1  iron_ore -> steel, shelf admitted: draws 20 iron, posts want 20
//   P2  copper_ore -> refined_copper, copper priced 10x base over the 2x ceiling:
//       SILENCED — posts no demand, draws nothing, its 20 goes to hauler_wants
//   S   a construction site wanting 10 steel (shelf has none: paused, still bids)
// The background pull bids iron and copper on A. Market B (body 2) has no
// processor and opens with a STALE processor_want; market A opens with a stale
// iron processor_want of 1000 — a draw read before the copy would see it.
//   T1 report.processor_wants(corp, A) holds P1's iron 20 and P2's copper 20
//   T2 construction stays out: steel is in demand, not in processor_want
//   T3 the silenced copper is protected (shelf 25 - want 20 = 5 above it) and
//      still out of the price (demand[copper] = the background bid alone)
//   T4 market B's stale processor_want resets to 0
//   T5 the copy happens before the draw: iron fill = min(bid, shelf - 20), not
//      0 (stale 1000) and not min(bid, shelf) (no reserve)
// ---------------------------------------------------------------------------
static void test_background_draw_real_clear()
{
    std::printf("--- BL-1217 R3: real tick, processor want (posted + silenced) is left; construction is not ---\n");
    const std::size_t iron = ri(resource_type::iron_ore), steel = ri(resource_type::steel);
    const std::size_t copper = ri(resource_type::copper_ore), rcopper = ri(resource_type::refined_copper);

    recipe_registry reg;
    reg.set_thresholds(1.0f, 0.2f);
    {
        building_economics pr;
        pr.base_rate = 20.0f; pr.build_cost = 0.0f; pr.build_duration_ticks = 1.0f;
        pr.resource_build_cost[steel] = 10.0f;
        reg.set_economics(building_type::processing_facility, pr);
    }
    recipe r_steel;  r_steel.name = "steel";  r_steel.inputs[iron] = 2.0f;   r_steel.outputs[steel] = 1.0f;
    recipe r_copper; r_copper.name = "rcu";   r_copper.inputs[copper] = 2.0f; r_copper.outputs[rcopper] = 1.0f;
    const uint16_t steel_id = reg.add_recipe(r_steel);
    const uint16_t cu_id    = reg.add_recipe(r_copper);
    {
        price_band_params pb = reg.price_band();
        pb.reservation_mult = 2.0f; // the fair-price ceiling: 2 x base
        reg.set_price_band(pb);
    }
    {
        background_demand_params bd;
        bd.demand_basket[iron]   = 1.0f;
        bd.demand_basket[copper] = 4.0f;
        bd.demand_scale          = 15.0f;
        bd.consumes              = true;
        reg.set_background_demand(bd);
    }

    world w;
    const entity_id body = w.create_entity(); w.bodies[body] = body_component{};
    const entity_id body2 = w.create_entity(); w.bodies[body2] = body_component{};
    const entity_id tile = w.create_entity();
    { tile_component tc{}; tc.body = body; tc.substrate = terrain_substrate::sedimentary;
      tc.cover = terrain_cover::grass; tc.cover_density = 150; w.tiles[tile] = tc; }
    const entity_id mA = w.create_entity();
    {
        market_component mc; mc.body = body; mc.centre_tile = tile;
        mc.base_price[iron] = 2.5f; mc.base_price[steel] = 8.0f;
        mc.base_price[copper] = 3.0f; mc.base_price[rcopper] = 9.0f;
        mc.price = mc.base_price;
        mc.price[copper] = 30.0f;          // 10 x base: over the 2 x ceiling -> P2 silenced
        mc.inventory[iron]   = 50.0f;
        mc.inventory[copper] = 25.0f;
        mc.processor_want[iron] = 1000.0f; // stale: a draw before the copy would leave all
        w.markets[mA] = mc;
    }
    const entity_id mB = w.create_entity();
    {
        market_component mc; mc.body = body2;
        mc.base_price[iron] = 2.5f; mc.price = mc.base_price;
        mc.processor_want[iron] = 50.0f;   // stale, and B has no processor
        w.markets[mB] = mc;
    }
    const entity_id corp = w.create_entity();
    { nation_component cc{}; cc.treasury = 100000.0f; w.nations[corp] = cc; }
    w.player_entity = corp; // BL-1407: was cc.is_player (not AI-driven)
    auto add_bld = [&](uint16_t recipe_id, int ticks_remaining) {
        const entity_id b = w.create_entity();
        building_component bc{}; bc.tile = tile; bc.type = building_type::processing_facility;
        bc.workforce_assigned = 0.5f; bc.recipe = recipe_id; bc.ticks_remaining = ticks_remaining;
        w.buildings[b] = bc;
        w.nations[corp].state_assets.push_back(b);
        return b;
    };
    const entity_id p1 = add_bld(steel_id, 0);
    const entity_id p2 = add_bld(cu_id, 0);
    const entity_id site = add_bld(steel_id, 1);
    (void)site;
    {
        const entity_id pop = w.create_entity();
        population_centre_component pcc{};
        pcc.scale = 1; pcc.population = 20; pcc.habitability = 0.9f;
        w.population_centres[pop]     = pcc;
        w.population_centre_tile[pop] = tile;
    }

    const economy_report rep = run_economy_step(w, reg);
    const float shelf_iron_pre = w.markets.at(mA).inventory[iron]; // after P1's draw, before the clear
    const float shelf_cu_pre   = w.markets.at(mA).inventory[copper];
    clear_markets(w, reg, rep);
    const market_component& A = w.markets.at(mA);
    const market_component& B = w.markets.at(mB);

    bool p1_ran = false, p2_idle = false;
    for (const auto& br : rep.buildings)
    {
        if (br.building == p1) p1_ran = !br.idle;
        if (br.building == p2) p2_idle = br.idle;
    }
    std::array<float, resource_count> prow{}, wrow{};
    if (const auto it = rep.processor_wants.find({ corp, mA }); it != rep.processor_wants.end()) prow = it->second;
    if (const auto it = rep.wants.find({ corp, mA }); it != rep.wants.end()) wrow = it->second;

    std::printf("  T1 P1 ran %d, P2 idle %d; processor_wants(A): iron %.2f copper %.2f steel %.2f | wants(A): iron %.2f copper %.2f steel %.2f\n",
                p1_ran, p2_idle, prow[iron], prow[copper], prow[steel], wrow[iron], wrow[copper], wrow[steel]);
    check(p1_ran && p2_idle, "T1 fixture: P1 runs on the admitted shelf, P2 is silenced by the ceiling");
    check(std::fabs(prow[iron] - 20.0f) < 1e-3f, "T1 run_processing fills processor_wants with P1's posted want (20 iron)", prow[iron], 20.0f);
    check(std::fabs(prow[copper] - 20.0f) < 1e-3f, "T1 ... and with P2's SILENCED want (20 copper)", prow[copper], 20.0f);

    std::printf("  T2 steel: wants %.2f demand %.2f processor_want %.2f\n", wrow[steel], A.demand[steel], A.processor_want[steel]);
    check(wrow[steel] >= 10.0f - 1e-3f && prow[steel] == 0.0f && A.processor_want[steel] == 0.0f,
          "T2 construction's steel bids in `wants` and never enters processor_want", A.processor_want[steel], 0.0f);

    const float cu_fill_want = std::min(A.background_bid[copper], std::max(0.0f, shelf_cu_pre - 20.0f));
    std::printf("  T3 copper: shelf %.2f, processor_want %.2f, bg bid %.2f fill %.2f (want %.2f); demand %.2f, wants %.2f\n",
                shelf_cu_pre, A.processor_want[copper], A.background_bid[copper], A.background_fill[copper],
                cu_fill_want, A.demand[copper], wrow[copper]);
    check(std::fabs(A.processor_want[copper] - 20.0f) < 1e-3f, "T3 the silenced want is copied to the market", A.processor_want[copper], 20.0f);
    check(A.background_bid[copper] > 5.0f && std::fabs(A.background_fill[copper] - cu_fill_want) < 1e-3f,
          "T3 the pull draws only what stands above the silenced want (25 - 20 = 5)", A.background_fill[copper], cu_fill_want);
    check(wrow[copper] == 0.0f && std::fabs(A.demand[copper] - A.background_bid[copper]) < 1e-3f,
          "T3 the ceiling still keeps the silenced want out of the price (demand = background bid alone)",
          A.demand[copper], A.background_bid[copper]);

    std::printf("  T4 market B processor_want[iron] 50 -> %.2f\n", B.processor_want[iron]);
    check(B.processor_want[iron] == 0.0f, "T4 a market with no processor resets its stale processor_want to 0", B.processor_want[iron], 0.0f);

    const float iron_fill_want = std::min(A.background_bid[iron], std::max(0.0f, shelf_iron_pre - 20.0f));
    std::printf("  T5 iron: shelf %.2f, processor_want %.2f (stale 1000), bg bid %.2f fill %.2f (want %.2f; no reserve %.2f)\n",
                shelf_iron_pre, A.processor_want[iron], A.background_bid[iron], A.background_fill[iron],
                iron_fill_want, std::min(A.background_bid[iron], shelf_iron_pre));
    check(std::fabs(A.processor_want[iron] - 20.0f) < 1e-3f, "T5 this tick's processor want replaces the stale 1000", A.processor_want[iron], 20.0f);
    check(iron_fill_want > 0.0f && iron_fill_want < std::min(A.background_bid[iron], shelf_iron_pre)
              && std::fabs(A.background_fill[iron] - iron_fill_want) < 1e-3f,
          "T5 the copy precedes the draw: fill = min(bid, shelf - 20), neither 0 nor the unreserved draw",
          A.background_fill[iron], iron_fill_want);
}

// ---------------------------------------------------------------------------
int main()
{
    test_population_on_kepler();
    test_agglomeration_and_pool();
    test_habitability_scalar();
    test_population_growth();
    test_multi_market_growth_aggregate();
    test_unrecorded_bid_carries_streak();
    test_growth_rate_review_fixes();
    test_household_draw_multi_tick();
    test_background_draw_after_processors();
    test_background_draw_real_clear();

    if (g_failures == 0)
        std::printf("\nALL PASS (%d assertions)\n", g_passes);
    else
        std::printf("\n%d FAILURE(s) / %d assertions\n", g_failures, g_passes + g_failures);

    return g_failures > 0 ? 1 : 0;
}
