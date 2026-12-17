// Headless harness for the supply layer (BL-039 / BL-038 / BL-045 / BL-354).
// Verifies requirements R1, R4, R6, R7, R8 and econ-tick orbital purity
// without SDL / Lua / ImGui.
//
// Build (from repo root, after sourcing vcvars64):
//   cl /nologo /std:c++20 /EHsc /I src tools\verify\supply_advance.cpp ^
//      src\world\world.cpp src\world\supply_system.cpp ^
//      src\world\market_clearing.cpp src\world\orbital_system.cpp ^
//      /Fo:build_gen\verify\supply_advance\ /Fe:build_gen\verify\supply_advance.exe
// Run:
//   .\build_gen\verify\supply_advance.exe

#include "world/components.hpp"
#include "world/market_clearing.hpp"
#include "world/orbital_system.hpp"
#include "world/recipe_registry.hpp"
#include "world/economy_system.hpp" // economy_report (the trade pass's registers)
#include "world/supply_system.hpp"
#include "world/world.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

static int g_failures = 0;

static void check(bool cond, const char* what, float got = 0.0f, float want = 0.0f)
{
    if (cond)
        std::printf("  PASS  %s\n", what);
    else
    {
        std::printf("  FAIL  %s   (got %.4f, want %.4f)\n", what, got, want);
        ++g_failures;
    }
}

static bool near(float a, float b) { return std::fabs(a - b) < 1e-3f; }
static std::size_t ri(resource_type r) { return static_cast<std::size_t>(r); }

// ---------------------------------------------------------------------------
// R1: advance_convoys increments progress; sets arrived when >= 1.0
// ---------------------------------------------------------------------------
static void test_advance_convoys()
{
    std::printf("--- R1: advance_convoys ---\n");
    world w;

    convoy_component c;
    c.speed    = 0.4f;
    c.progress = 0.0f;
    c.arrived  = false;
    w.convoys.push_back(c);

    advance_convoys(w);
    check(!w.convoys[0].arrived, "not arrived after first advance (0.4 < 1.0)");
    check(near(w.convoys[0].progress, 0.4f), "progress == 0.4 after 1 tick",
          w.convoys[0].progress, 0.4f);

    advance_convoys(w);
    check(!w.convoys[0].arrived, "not arrived after second advance (0.8 < 1.0)");
    check(near(w.convoys[0].progress, 0.8f), "progress == 0.8 after 2 ticks",
          w.convoys[0].progress, 0.8f);

    advance_convoys(w);
    check(w.convoys[0].arrived, "arrived after third advance (1.2 >= 1.0)");
    check(near(w.convoys[0].progress, 1.0f), "progress clamped to 1.0",
          w.convoys[0].progress, 1.0f);
}

// ---------------------------------------------------------------------------
// R4: logistics cost constants reachable via recipe_registry
// ---------------------------------------------------------------------------
static void test_logistics_constants()
{
    std::printf("--- R4: logistics constants ---\n");
    recipe_registry reg;
    // Defaults from economy.lua: land=0.02, sea=0.002 (BL-1194), air=0.15, space=1.00
    check(near(reg.logistics_cost(convoy_mode::land),  0.02f), "land cost == 0.02",
          reg.logistics_cost(convoy_mode::land), 0.02f);
    check(near(reg.logistics_cost(convoy_mode::sea),   0.002f), "sea cost == 0.002",
          reg.logistics_cost(convoy_mode::sea), 0.002f);
    check(near(reg.logistics_cost(convoy_mode::air),   0.15f), "air cost == 0.15",
          reg.logistics_cost(convoy_mode::air), 0.15f);
    check(near(reg.logistics_cost(convoy_mode::space), 1.00f), "space cost == 1.00",
          reg.logistics_cost(convoy_mode::space), 1.00f);

    // set_logistics_cost mutates correctly
    reg.set_logistics_cost(convoy_mode::land, 0.03f);
    check(near(reg.logistics_cost(convoy_mode::land), 0.03f), "set_logistics_cost mutates",
          reg.logistics_cost(convoy_mode::land), 0.03f);
}

// ---------------------------------------------------------------------------
// R6: trade points carry nothing between bodies (BL-1923). A convoy between bodies
//     once left a Launchpad on a straight lane, debited by rate x distance x qty; a
//     rocket carries that cargo now (rocket_flight_harness), and no leg is priced.
// ---------------------------------------------------------------------------
static void test_dispatch_and_gate()
{
    std::printf("--- R6: no trade leg between bodies ---\n");
    world w;
    recipe_registry reg;

    // Two bodies: src (iron on its market's shelf) and dest (iron shortfall).
    entity_id src_body  = w.create_entity();
    entity_id dest_body = w.create_entity();
    entity_id corp_id   = w.create_entity();

    // Bodies at known positions (1 AU apart along x-axis → distance = 1 AU).
    body_component bsrc;
    bsrc.name             = "Source";
    bsrc.type             = body_type::planet;
    bsrc.orbital_radius_au = 1.0f;
    bsrc.orbital_angle_rad = 0.0f;  // (1,0)
    bsrc.grid_width = bsrc.grid_height = 4;
    w.bodies[src_body] = bsrc;

    body_component bdst;
    bdst.name             = "Dest";
    bdst.type             = body_type::planet;
    bdst.orbital_radius_au = 2.0f;
    bdst.orbital_angle_rad = 0.0f;  // (2,0) → distance = 1.0 AU
    bdst.grid_width = bdst.grid_height = 4;
    w.bodies[dest_body] = bdst;

    // Corp with starting balance.
    nation_component corp{};
    corp.treasury = 500.0f;
    // BL-1407: the player IS its nation (player_entity below)
    w.nations[corp_id] = corp;
    w.player_entity = corp_id;

    // Dest market with iron shortfall (demand > supply).
    entity_id dest_mkt = w.create_entity();
    {
        market_component mc{};
        mc.body = dest_body;
        mc.supply[ri(resource_type::iron_ore)] = 0.0f;
        mc.demand[ri(resource_type::iron_ore)] = 50.0f;
        mc.base_price[ri(resource_type::iron_ore)] = 5.0f;
        mc.price = mc.base_price;
        w.markets[dest_mkt] = mc;
    }

    // Source market with 100 iron on its SHELF (BL-1265: no pools), priced at 1.
    entity_id tile_id = w.create_entity();
    {
        tile_component tc{};
        tc.body = src_body;
        tc.grid_x = 0; tc.grid_y = 0;
        w.tiles[tile_id] = tc;
    }
    entity_id src_mkt = w.create_entity();
    {
        market_component mc{};
        mc.body = src_body;
        mc.centre_tile = tile_id;
        mc.base_price[ri(resource_type::iron_ore)]   = 1.0f;
        mc.base_price[ri(resource_type::propellant)] = 1.0f;
        mc.price = mc.base_price;
        mc.inventory[ri(resource_type::iron_ore)] = 100.0f;
        w.markets[src_mkt] = mc;
    }

    // One 50-unit shipment src -> dest, priced and committed as a trade ships.
    auto ship50 = [&]() {
        economy_report rep;
        const logistics_nodes nodes = collect_logistics_nodes(w);
        const convoy_leg leg = price_trade_leg(w, reg, nodes, corp_id, src_mkt, dest_mkt,
                                               ri(resource_type::iron_ore), 50.0f);
        return leg.viable
            && commit_trade_shipment(w, reg, rep, corp_id, src_mkt, dest_mkt,
                                     ri(resource_type::iron_ore), 50.0f, leg);
    };

    // --- Test gate: NO launchpad on source body → no convoy ---
    check(!ship50(), "R6: no leg between bodies");
    check(w.convoys.empty(), "R6: no convoy");
    const float balance_before_gate = w.nations.at(corp_id).treasury;
    check(near(balance_before_gate, 500.0f), "R6: balance unchanged",
          balance_before_gate, 500.0f);

    // --- Add launchpad building on source body ---
    entity_id asset_id = w.create_entity();
    {
        building_component bc{};
        bc.tile = tile_id;
        bc.type = building_type::launchpad;
        w.buildings[asset_id] = bc;
    }
    w.nations[corp_id].state_assets.push_back(asset_id);

    // --- With a running pad holding boost and the shelf stocked: still none ---
    w.buildings.at(asset_id).workforce_assigned = 1.0f;
    w.buildings.at(asset_id).boost = 1000.0f;
    check(!ship50(), "R6: nor with a staffed launchpad holding boost");
    check(w.convoys.empty() && near(w.nations.at(corp_id).treasury, 500.0f)
              && near(w.markets.at(src_mkt).inventory[ri(resource_type::iron_ore)], 100.0f),
          "R6: ... and no convoy, no debit, no draw");
}

// ---------------------------------------------------------------------------
// R7 + R8: credit_arrived_convoys LANDS the cargo for its owner on the
// destination market and leaves market supply alone (BL-382 — a direct supply
// write was zeroed by the next clear_markets before pricing read it; BL-1265:
// the landing is listed and sold at that clear instead of an auto-surplus pass)
// ---------------------------------------------------------------------------
static void test_credit_arrived()
{
    std::printf("--- R7 + R8: credit_arrived_convoys ---\n");
    world w;

    entity_id dest_body = w.create_entity();
    entity_id corp_id   = w.create_entity();
    entity_id dest_mkt  = w.create_entity();

    body_component bc{};
    bc.name = "Dest"; bc.type = body_type::planet;
    bc.orbital_radius_au = 1.0f; bc.orbital_angle_rad = 0.0f;
    bc.grid_width = bc.grid_height = 4;
    w.bodies[dest_body] = bc;

    market_component mc{};
    mc.body = dest_body;
    mc.supply[ri(resource_type::iron_ore)] = 10.0f;
    w.markets[dest_mkt] = mc;

    // Pre-seed a landing this tick (production, say).
    w.land_goods(corp_id, dest_mkt, ri(resource_type::iron_ore), 5.0f);

    // Arrived convoy carrying 30 iron.
    convoy_component cv{};
    cv.dest_market    = dest_mkt;
    cv.cargo_resource = resource_type::iron_ore;
    cv.cargo_qty      = 30.0f;
    cv.progress       = 1.0f;
    cv.arrived        = true;
    cv.corp           = corp_id;
    w.convoys.push_back(cv);

    credit_arrived_convoys(w);

    check(w.convoys.empty(), "convoy retired after credit");

    const float landed = w.landed(corp_id, dest_mkt, ri(resource_type::iron_ore));
    check(near(landed, 5.0f + 30.0f), "R7: the cargo lands for its owner on the destination",
          landed, 5.0f + 30.0f);

    const float mkt_supply = w.markets.at(dest_mkt).supply[ri(resource_type::iron_ore)];
    check(near(mkt_supply, 10.0f), "R8: market supply untouched (BL-382)",
          mkt_supply, 10.0f);
}
// ---------------------------------------------------------------------------
// R8: two-body price convergence via repeated convoy deliveries
//
// Body A: abundant iron supply (a large shelf) → low market price.
// Body B: iron demand only (no supply, no pool) → price at ceiling.
// Each delivery tick: seed an arrived convoy, credit it, clear markets.
// After 8 deliveries body B's landings list as supply → price falls.
// ---------------------------------------------------------------------------
static void test_price_convergence()
{
    std::printf("--- R8: two-body price convergence ---\n");
    world w;
    recipe_registry reg;

    entity_id body_a = w.create_entity();
    entity_id body_b = w.create_entity();
    entity_id corp   = w.create_entity();

    body_component ba{};
    ba.name = "BodyA"; ba.type = body_type::planet;
    ba.orbital_radius_au = 1.0f; ba.orbital_angle_rad = 0.0f;
    ba.grid_width = ba.grid_height = 4;
    w.bodies[body_a] = ba;

    body_component bb{};
    bb.name = "BodyB"; bb.type = body_type::planet;
    bb.orbital_radius_au = 2.0f; bb.orbital_angle_rad = 0.0f;
    bb.grid_width = bb.grid_height = 4;
    w.bodies[body_b] = bb;

    nation_component cc{};
    cc.treasury = 1000.0f;
    w.nations[corp] = cc;

    entity_id mkt_a = w.create_entity();
    {
        market_component mc{};
        mc.body = body_a;
        mc.base_price[ri(resource_type::iron_ore)] = 1.0f;
        mc.price[ri(resource_type::iron_ore)]      = 1.0f;
        w.markets[mkt_a] = mc;
    }
    w.markets.at(mkt_a).inventory[ri(resource_type::iron_ore)] = 500.0f; // BL-1265: on A's shelf

    entity_id mkt_b = w.create_entity();
    {
        market_component mc{};
        mc.body = body_b;
        mc.base_price[ri(resource_type::iron_ore)] = 1.0f;
        mc.price[ri(resource_type::iron_ore)]      = 1.0f;
        w.markets[mkt_b] = mc;
    }

    // Standing iron_ore shortfall on body B drives demand each tick.
    //
    // BL-441 moved the demand register from `purchases` to `wants`: `purchases`
    // is now the FILL (the money side — what a consumer was actually delivered
    // and billed for) and `wants` is the BID (what it set out to buy, whether or
    // not the draw succeeded). This fixture is the bid — a standing shortfall on
    // a body with NO supply, which is by construction a want that is never
    // filled — so it has to be authored on `wants`. Left on `purchases` alone it
    // registered zero demand and body B's price sat exactly on base, which is
    // what this row caught at integration. `purchases` is kept alongside because
    // the corp is still the party being charged; the two carrying the same number
    // here is a property of the fixture, not of the engine.
    economy_report report;
    std::array<float, resource_count> shortfall{};
    shortfall[ri(resource_type::iron_ore)] = 50.0f;
    report.wants[{corp, mkt_b}]     = shortfall; // keyed (corp, market)
    report.purchases[{corp, mkt_b}] = shortfall;

    // --- Phase 1: diverge without convoys (3 ticks to settle EMA) ---
    for (int i = 0; i < 3; ++i)
        clear_markets(w, reg, report);

    const float price_b_before = w.markets.at(mkt_b).price[ri(resource_type::iron_ore)];
    check(price_b_before > 1.0f,
          "divergence: body B price above base (demand, no supply)",
          price_b_before, 1.0f);

    // --- Phase 2: deliver 60 iron to body B each tick ---
    for (int tick = 0; tick < 8; ++tick)
    {
        convoy_component cv{};
        cv.dest_market    = mkt_b;
        cv.cargo_resource = resource_type::iron_ore;
        cv.cargo_qty      = 60.0f;
        cv.progress       = 1.0f;
        cv.arrived        = true;
        cv.corp           = corp;
        w.convoys.push_back(cv);

        credit_arrived_convoys(w);
        clear_markets(w, reg, report);
    }

    const float price_b_after = w.markets.at(mkt_b).price[ri(resource_type::iron_ore)];
    check(price_b_after < price_b_before,
          "convergence: body B price falls after repeated convoy deliveries",
          price_b_after, price_b_before);

    std::printf("  INFO  price_b: before=%.3f  after=%.3f\n", price_b_before, price_b_after);
}

// ---------------------------------------------------------------------------
// BL-354: econ-tick orbital purity. The angle a sim pass reads is a function of the
// tick alone. (That the trade between bodies reads only that angle is
// rocket_flight_harness's D2: its path is the one thing that still reads an orbit.)
// ---------------------------------------------------------------------------
static void test_orbital_purity()
{
    std::printf("--- BL-354: econ-tick orbital purity ---\n");

    // The tick-pure angle reads only authored fields: scribbling the live angle
    // changes nothing, and the same tick always reproduces the same angle.
    {
        body_component bc{};
        bc.orbital_radius_au                    = 1.0f;
        bc.orbital_epoch_angle_rad              = 0.7f;
        bc.orbital_angular_velocity_rad_per_day = 0.02f;
        const float before = orbital_angle_at_tick(bc, 500);
        bc.orbital_angle_rad = 9.9f; // garbage live angle
        const float after   = orbital_angle_at_tick(bc, 500);
        check(before == after, "orbital_angle_at_tick ignores live orbital_angle_rad",
              after, before);
        check(orbital_angle_at_tick(bc, 500) == before,
              "orbital_angle_at_tick reproducible from tick alone",
              orbital_angle_at_tick(bc, 500), before);
        check(orbital_angle_at_tick(bc, 501) != before,
              "orbital_angle_at_tick advances with the tick",
              orbital_angle_at_tick(bc, 501), before);
    }
}

// ---------------------------------------------------------------------------

int main()
{
    std::printf("supply_advance harness — BL-039 supply layer\n\n");
    test_advance_convoys();
    test_logistics_constants();
    test_dispatch_and_gate();
    test_credit_arrived();
    test_price_convergence();
    test_orbital_purity();

    std::printf("\n%s  (%d failure%s)\n",
                g_failures == 0 ? "ALL PASS" : "SOME FAILURES",
                g_failures, g_failures == 1 ? "" : "s");
    return g_failures > 0 ? 1 : 0;
}
