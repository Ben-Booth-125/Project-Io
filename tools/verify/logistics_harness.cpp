// Headless harness for the planetary-logistics economic core (BL-077).
// Verifies the terrain-weighted intra-body A* pathfinder (world/logistics.*):
// terrain weighting, road discount, cylinder wrap, ocean-crossing mode selection,
// and route-cache idempotence — over hand-built tile grids, no SDL / Lua / ImGui.
//
// Registered automatically as the `logistics_harness` CTest test (BL-104 glob).
// Run: ctest --test-dir build -R logistics_harness   (or the built exe directly)

#include "world/components.hpp"
#include "world/construction.hpp"
#include "world/economy_system.hpp" // economy_report (commit_trade_shipment)
#include "world/logistics.hpp"
#include "world/placement_rules.hpp" // BL-1816: can_place_road (N0)
#include "world/province.hpp"        // BL-1816: a held province (N6)
#include "world/recipe_registry.hpp"
#include "world/river_generation.hpp" // river_edge_discount (BL-1126 T4b-T4d)
#include "world/supply_system.hpp"
#include "world/world.hpp"
#include "lp_fixture.hpp" // BL-1361: the anchor's nation, so a shipment draws points

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <tuple>
#include <unordered_map>

static int g_failures = 0;

static void check(bool cond, const char* what)
{
    if (cond) std::printf("  PASS  %s\n", what);
    else { std::printf("  FAIL  %s\n", what); ++g_failures; }
}

static bool approx(float a, float b) { return std::fabs(a - b) < 1e-4f; }

// Build a body with a gw x gh grid of uniform tiles; return the body id.
static entity_id make_grid(world& w, int gw, int gh,
                           terrain_landform lf = terrain_landform::plains,
                           terrain_substrate sub = terrain_substrate::sedimentary,
                           std::uint8_t road = 0)
{
    const entity_id body = w.create_entity();
    body_component bc{};
    bc.name = "Test"; bc.type = body_type::planet;
    bc.grid_width = gw; bc.grid_height = gh;
    w.bodies[body] = bc;
    for (int r = 0; r < gh; ++r)
        for (int c = 0; c < gw; ++c)
        {
            const entity_id t = w.create_entity();
            tile_component tc{};
            tc.body = body; tc.grid_x = c; tc.grid_y = r;
            tc.substrate = sub; tc.landform = lf;
            // BL-1340: a road is an EDGE. A fixture tile 'carrying a road' is one in the
            // middle of a run: every side at that tier, so a step across any boundary of it
            // pays the tier — which is what the per-node field meant before the move.
            tc.road_edges = road_edges_on_every_side(road);
            w.tiles[t] = tc;
        }
    return body;
}

static entity_id tile_at(world& w, entity_id body, int c, int r)
{
    const auto bit = w.bodies.find(body);
    const int gw = bit->second.grid_width;
    return body_tile_grid(w, body)[static_cast<std::size_t>(r) * static_cast<std::size_t>(gw)
                                   + static_cast<std::size_t>(c)];
}

int main()
{
    std::printf("=== logistics_harness (BL-077 planetary logistics core) ===\n");

    // T1 — cylinder wrap: on a 6-wide single-row grid, col0->col5 is one edge the
    // short way (wrap), not five the long way; col0->col3 is three either way.
    {
        world w; const entity_id b = make_grid(w, 6, 1);
        const logistics_path p05 = intra_body_path(w, b, tile_at(w,b,0,0), tile_at(w,b,5,0));
        const logistics_path p03 = intra_body_path(w, b, tile_at(w,b,0,0), tile_at(w,b,3,0));
        check(p05.reachable && approx(p05.cost, 1.0f), "wrap: col0->col5 costs one edge (1.0), not five");
        check(approx(p03.cost, 3.0f), "col0->col3 costs three edges (3.0) either way");
        check(!p05.crosses_ocean, "all-land wrap path is land mode (no ocean)");
    }

    // T2 — terrain weighting: a straight column of mountains costs 2x the same column
    // of plains (gw=1 removes any wrap shortcut).
    {
        world wp; const entity_id bp = make_grid(wp, 1, 5, terrain_landform::plains);
        world wm; const entity_id bm = make_grid(wm, 1, 5, terrain_landform::mountain);
        const float cp = intra_body_path(wp, bp, tile_at(wp,bp,0,0), tile_at(wp,bp,0,4)).cost;
        const float cm = intra_body_path(wm, bm, tile_at(wm,bm,0,0), tile_at(wm,bm,0,4)).cost;
        check(approx(cp, 4.0f), "plains column (4 edges) costs 4.0");
        check(approx(cm, 8.0f), "mountain column (4 edges) costs 8.0");
        check(cm > cp, "mountains cost more than plains over the same path");
    }

    // T3 — road discount: the tier of the EDGE lowers the cost of the step across it.
    {
        world w0; const entity_id b0 = make_grid(w0, 1, 5, terrain_landform::plains,
                                                 terrain_substrate::sedimentary, /*road=*/0);
        world w2; const entity_id b2 = make_grid(w2, 1, 5, terrain_landform::plains,
                                                 terrain_substrate::sedimentary, /*road=*/2);
        const float c0 = intra_body_path(w0, b0, tile_at(w0,b0,0,0), tile_at(w0,b0,0,4)).cost;
        const float c2 = intra_body_path(w2, b2, tile_at(w2,b2,0,0), tile_at(w2,b2,0,4)).cost;
        check(c2 < c0, "a roaded corridor costs less than an unroaded one");
        check(approx(c2, 2.0f), "a Road (tier 2) crossing halves the plains column cost (4.0 -> 2.0)");
    }

    // T4 — route-cache idempotence: the same query returns an identical cost, and
    // the cache keys the ORDERED pair. RETIRED HERE (BL-1126, path cost reads the
    // cache): the old "the path cost is symmetric in its endpoints" assertion. It
    // passed only because this grid has no river; a path is directed (LOGISTICS.md
    // § 1), and T4b-T4d below pin the direction on grids that do carry one.
    {
        world w; const entity_id b = make_grid(w, 4, 4, terrain_landform::highland);
        const entity_id s = tile_at(w,b,0,0), d = tile_at(w,b,3,3);
        const float first  = intra_body_path(w, b, s, d).cost;
        const float second = intra_body_path(w, b, s, d).cost;
        (void)intra_body_path(w, b, d, s);
        check(approx(first, second), "re-querying the same lane returns an identical cost (cache)");
        check(w.astar_cost_cache.count(std::make_tuple(b, s, d)) == 1
                  && w.astar_cost_cache.count(std::make_tuple(b, d, s)) == 1,
              "the pair cache keys the ORDERED pair: s->d and d->s are two entries (BL-1126)");
    }

    // T4b-T4d — THE DIRECTION (BL-1126; LOGISTICS.md § 1). A river discounts an
    // edge one way only: river_edge_discount(from, side) reads the tile a hop
    // LEAVES, downstream cheaper than upstream. So intra_body_path(A, B) must price
    // the hop A -> B by A's side toward B, and (B, A) by B's side toward A. The two
    // factors are read through river_edge_discount itself, never written out, and
    // must be two distinct discounts below 1 so a flat function cannot pass.
    {
        tile_component probe{};
        probe.river_edges = 1u; probe.river_downstream = 1u;   // side 0, flowing out
        const float down = river_edge_discount(probe, 0);
        probe.river_downstream = 0u;                            // side 0, flowing in
        const float up   = river_edge_discount(probe, 0);
        check(down < up && up < 1.0f, "river_edge_discount: downstream < upstream < 1 (the two factors differ)");

        // T4b — an EAST-WEST hop on a 3x2 grid. A = (0,0) plains, B = (1,0)
        // highland; the river runs A -> B: A's side 0 (E) downstream, B's side 3
        // (W) upstream. Every other route is at least two edges.
        {
            world w; const entity_id b = make_grid(w, 3, 2);
            const entity_id ta = tile_at(w, b, 0, 0), tb = tile_at(w, b, 1, 0);
            w.tiles[tb].landform = terrain_landform::highland;
            w.tiles[ta].river_edges |= 1u << 0; w.tiles[ta].river_downstream |= 1u << 0;
            w.tiles[tb].river_edges |= 1u << 3; // bit 3 of river_downstream clear: upstream
            const float mean = 0.5f * (tile_traversal_cost(w.tiles[ta]) + tile_traversal_cost(w.tiles[tb]));
            const logistics_path ab = intra_body_path(w, b, ta, tb);
            const logistics_path ba = intra_body_path(w, b, tb, ta);
            check(ab.reachable && approx(ab.cost, mean * down),
                  "T4b east-west: cost(A,B) = mean x the downstream factor (A leaves by its side 0)");
            check(ba.reachable && approx(ba.cost, mean * up),
                  "T4b east-west: cost(B,A) = mean x the upstream factor (B leaves by its side 3)");
        }

        // T4c — a ROW-CROSSING hop pins the parity. A = (0,0) on an EVEN row,
        // C = (0,1) on an ODD row, straight below. A's southward hop is side 5 (SE)
        // on an even row; C's northward hop is side 2 (NW) on an odd row. The river
        // runs A -> C. Reading the wrong tile's row parity lands on a side with no
        // river (4 for A, 1 for C) and prices the hop at the full mean.
        {
            world w; const entity_id b = make_grid(w, 3, 2);
            const entity_id ta = tile_at(w, b, 0, 0), tc = tile_at(w, b, 0, 1);
            w.tiles[tc].landform = terrain_landform::mountain;
            w.tiles[ta].river_edges |= 1u << 5; w.tiles[ta].river_downstream |= 1u << 5;
            w.tiles[tc].river_edges |= 1u << 2; // upstream
            const float mean = 0.5f * (tile_traversal_cost(w.tiles[ta]) + tile_traversal_cost(w.tiles[tc]));
            const logistics_path ac = intra_body_path(w, b, ta, tc);
            const logistics_path ca = intra_body_path(w, b, tc, ta);
            check(ac.reachable && approx(ac.cost, mean * down),
                  "T4c row crossing: cost(A even,C odd) = mean x downstream (A's side 5, even-row parity)");
            check(ca.reachable && approx(ca.cost, mean * up),
                  "T4c row crossing: cost(C odd,A even) = mean x upstream (C's side 2, odd-row parity)");
        }

        // T4d — the NEAREST ANCHOR is decided by the direction. One row of five:
        // origin O = col 2, anchors at col 1 (the LOWER tile id) and col 3, both one
        // plains edge away. The river leaves O eastward downstream (O side 0) and
        // westward upstream (O side 3; col 1's side 0 flows into O), so travel O ->
        // col 3 is the cheaper hop and col 3 is nearest. Priced the other way
        // (anchor -> O) col 1 would win, and on a riverless row the tie would go to
        // col 1 too, so only the direction can make col 3 the answer.
        {
            world w; const entity_id b = make_grid(w, 5, 1);
            const entity_id t1 = tile_at(w, b, 1, 0), to = tile_at(w, b, 2, 0),
                            t3 = tile_at(w, b, 3, 0);
            w.tiles[to].river_edges |= (1u << 0) | (1u << 3);
            w.tiles[to].river_downstream |= 1u << 0;               // O -> col 3 downstream
            w.tiles[t3].river_edges |= 1u << 3;                    // col 3 -> O upstream
            w.tiles[t1].river_edges |= 1u << 0;
            w.tiles[t1].river_downstream |= 1u << 0;               // col 1 -> O downstream
            const std::unordered_map<entity_id, float> pool = { { t1, 1.0f }, { t3, 1.0f } };
            const entity_id nearest = nearest_lp_anchor(w, b, to, pool);
            check(t1 < t3, "T4d setup: the col-1 anchor holds the lower tile id (a tie would pick it)");
            check(nearest == t3,
                  "T4d nearest anchor: O's downstream neighbour (col 3) wins, priced O -> anchor");
            check(intra_body_path(w, b, to, t3).cost < intra_body_path(w, b, to, t1).cost,
                  "T4d agrees with intra_body_path: cost(O, col 3) < cost(O, col 1)");
        }
    }

    // T5 — mode selection: a path forced through ocean reports crosses_ocean (=> sea);
    // an all-land path does not (=> land).
    {
        world wl; const entity_id bl = make_grid(wl, 1, 3, terrain_landform::plains);
        const logistics_path land = intra_body_path(wl, bl, tile_at(wl,bl,0,0), tile_at(wl,bl,0,2));
        check(land.reachable && !land.crosses_ocean, "all-land column -> land mode");

        world ws; const entity_id bs = make_grid(ws, 1, 3, terrain_landform::plains);
        // Make the middle tile ocean, so the only col-0 path must cross it.
        const entity_id mid = tile_at(ws, bs, 0, 1);
        ws.tiles[mid].substrate = terrain_substrate::ocean;
        const logistics_path sea = intra_body_path(ws, bs, tile_at(ws,bs,0,0), tile_at(ws,bs,0,2));
        check(sea.reachable && sea.crosses_ocean, "a path forced through ocean -> sea mode");
        check(approx(sea.cost, 3.5f), "ocean sea-leg raises the crossing cost (0.5*(1+2.5)*2 = 3.5)");
    }

    // T6 — data model: road_edges defaults to 0; land_use has the infrastructure value.
    {
        tile_component tc{};
        check(tc.road_edges == 0, "tile_component.road_edges defaults to 0 (no side roaded)");
        const land_use_component::type infra = land_use_component::type::infrastructure;
        check(infra == land_use_component::type::infrastructure, "land_use has an infrastructure value");
    }

    // T7 — intra-body haul (BL-1265/1266: the dispatcher retired; a convoy is a
    // TRADE's shipment). A trade buys 10 units on a source market's shelf at
    // (0,0) and hauls them to a market at (0,2) as a land convoy whose cost uses
    // the A* tile distance (not the space lane). The column is two wide so the
    // passive-LP anchor every same-body shipment needs (BL-597) — a hub at
    // (1,0) — sits OFF the (0,0)->(0,2) path and discounts nothing.
    //
    // Shared setup: returns the trader's balance before the shipment.
    struct haul_fixture
    {
        world           w;
        recipe_registry reg; // default per-mode logistics costs {land .02, sea .05, air .15, space 1}
        entity_id       corp = null_entity, src = null_entity, dst = null_entity;
        entity_id       mid_tile = null_entity; ///< the tile the path crosses
    };
    auto make_haul = [](haul_fixture& f) {
        military_capability_params mil = f.reg.military();
        f.reg.set_military(mil);
        f.corp = f.w.create_entity();
        nation_component cc{}; cc.treasury = 1000.0f;
        const entity_id body = make_grid(f.w, 2, 3, terrain_landform::plains);
        f.w.nations[f.corp] = cc;
        f.w.player_entity = f.corp;
        const entity_id hub = f.w.create_entity();
        building_component hb{};
        hb.tile = tile_at(f.w, body, 1, 0); hb.type = building_type::inland_logistics_hub;
        f.w.buildings[hub] = hb;
        f.src = f.w.create_entity();
        market_component ms{}; ms.body = body; ms.centre_tile = tile_at(f.w, body, 0, 0);
        ms.base_price[0] = 1.0f; ms.price = ms.base_price; ms.inventory[0] = 100.0f;
        f.w.markets[f.src] = ms;
        f.dst = f.w.create_entity();
        market_component md{}; md.body = body; md.centre_tile = tile_at(f.w, body, 0, 2);
        md.demand[0] = 10.0f; md.base_price[0] = 5.0f; md.price = md.base_price;
        f.w.markets[f.dst] = md;
        f.mid_tile = tile_at(f.w, body, 0, 1);
        // BL-1361: the hub at (1,0) is the anchor's source; the ground must be a
        // nation's for its pool to exist.
        lp_fixture::stage(f.w, body, {});
        return f.w.nations[f.corp].treasury;
    };
    // Price the leg and commit one 10-unit shipment; the haul is debited now
    // (the purchase is billed at the clear, which this harness does not run).
    auto ship = [](haul_fixture& f) {
        economy_report rep;
        const logistics_nodes nodes = collect_logistics_nodes(f.w);
        const convoy_leg leg = price_trade_leg(f.w, f.reg, nodes, f.corp, f.src, f.dst, 0, 10.0f);
        return commit_trade_shipment(f.w, f.reg, rep, f.corp, f.src, f.dst, 0, 10.0f, leg);
    };
    {
        haul_fixture f;
        const float bal_before = make_haul(f);
        const std::size_t convoys_before = f.w.convoys.size();
        const bool sent = ship(f);
        check(sent && f.w.convoys.size() == convoys_before + 1, "an intra-body trade shipment commits one convoy");
        if (f.w.convoys.size() == convoys_before + 1)
        {
            const convoy_component& cv = f.w.convoys.back();
            check(cv.mode == convoy_mode::land, "intra-body plains route uses land mode, not space");
            check(cv.corp == f.corp, "convoy attributed to the trading corp");
        }
        const float spent = bal_before - f.w.nations[f.corp].treasury;
        check(spent > 0.0f, "intra-body logistics cost is debited from the corp balance");
        // A* (0,0)->(0,2) = 2 plains edges = 2.0; qty 10; land unit cost 0.02.
        check(approx(spent, 0.02f * 2.0f * 10.0f), "intra-body cost = land(0.02) * A*(2.0) * qty(10) = 0.4");
    }

    // T8 — BL-148 city discount: a population centre (scale 3) on the crossed tile discounts
    // the haul by city_per_scale(0.04) * 3 = 0.12, so cost 0.4 -> 0.352.
    {
        haul_fixture f;
        const float bal_before = make_haul(f);
        const entity_id centre = f.w.create_entity();
        population_centre_component pc{}; pc.scale = 3;
        f.w.population_centres[centre]     = pc;
        f.w.population_centre_tile[centre] = f.mid_tile;
        ship(f); // default node discount: city_per_scale 0.04, hub 0.12, cap 0.50
        const float spent = bal_before - f.w.nations[f.corp].treasury;
        check(spent > 0.0f && spent < 0.4f, "a route through a city costs less than the undiscounted 0.4");
        check(approx(spent, 0.4f * (1.0f - 0.12f)), "city scale-3 discount: 0.4 * (1 - 0.12) = 0.352");
    }

    // T9 — BL-149 hub discount: a completed Inland Logistics Hub on the crossed tile discounts
    // the haul by the flat hub rate (0.12), reusing the same node-scan, so cost 0.4 -> 0.352.
    {
        haul_fixture f;
        const float bal_before = make_haul(f);
        const entity_id hub = f.w.create_entity();
        building_component hb{};
        hb.tile = f.mid_tile; hb.type = building_type::inland_logistics_hub; hb.ticks_remaining = 0;
        f.w.buildings[hub] = hb;
        ship(f);
        const float spent = bal_before - f.w.nations[f.corp].treasury;
        check(spent > 0.0f && spent < 0.4f, "a route through an inland logistics hub costs less than 0.4");
        check(approx(spent, 0.4f * (1.0f - 0.12f)), "hub flat discount: 0.4 * (1 - 0.12) = 0.352");
    }

    // T9b — a DECOMMISSIONED hub confers NO discount: an inert hub is treated like the
    // production loop treats it (economy_system.cpp), so the haul pays the full 0.4.
    {
        haul_fixture f;
        const float bal_before = make_haul(f);
        const entity_id hub = f.w.create_entity();
        building_component hb{};
        hb.tile = f.mid_tile; hb.type = building_type::inland_logistics_hub;
        hb.ticks_remaining = 0; hb.decommissioned = true;
        f.w.buildings[hub] = hb;
        ship(f);
        const float spent = bal_before - f.w.nations[f.corp].treasury;
        check(approx(spent, 0.4f), "a decommissioned hub confers no discount (full 0.4 cost)");
    }
    // T10 — BL-147/BL-172 road placement: place_road(tier, side) raises THAT crossing to
    // the tier, debits the tier's flat cost (no market -> no materials), and invalidates the
    // A* cache. Upgrade-in-place: a higher tier on the same crossing succeeds; the same or a
    // lower tier is rejected (already at or above).
    //
    // BL-1348 (Ben, 2026-10-16): A ROAD IS LAID FROM A ROAD. The named tile must already
    // carry a crossing, so this section no longer starts from road-free ground -- it seeds
    // the inherited lattice first (one Track between (0,0) and (1,0), as generation's local
    // streets would) and then builds OUT of (1,0) across its east side. Naming the side is
    // what the player's two presses do since BL-1370; the auto form would read the press as
    // "improve the road here" and refuse a tier the crossing already holds.
    {
        world w;
        const entity_id corp = w.create_entity();
        nation_component cc{}; cc.treasury = 1000.0f;
        w.nations[corp] = cc;
        const entity_id body = make_grid(w, 3, 1, terrain_landform::plains);
        const entity_id t = tile_at(w, body, 1, 0);
        // BL-1407: the builder is a NATION, and a nation lays road on its own
        // ground only (placement_rules::can_place_road); the retired corporation
        // had no ground and was not asked. The strip is the nation's.
        for (auto& [tid, tc] : w.tiles)
            if (tc.body == body)
            {
                w.tile_to_nation[tid] = corp;
                w.nations.at(corp).tiles.push_back(tid);
            }

        recipe_registry reg; // default road_econ (no Lua): Track 25 / Road 45 / Highway 90 cr
        // The inherited lattice: a Track from (0,0) across to (1,0) (side 0 = E), so the
        // tile the player builds out of carries a road (BL-1348).
        lay_road_edge(w, tile_at(w, body, 0, 0), 0, 1);
        (void)intra_body_path(w, body, tile_at(w,body,0,0), tile_at(w,body,2,0)); // warm the cache
        const bool cache_warm = !w.astar_cost_cache.empty();
        float bal = w.nations[corp].treasury;

        const construction_result r = place_road(w, reg, corp, t, 1, 0); // Track, east side
        check(r == construction_result::placed, "place_road (Track) from a roaded tile succeeds");
        check(road_tier_on_side(w.tiles[t], 0) == 1, "placed Track raises THAT crossing to 1");
        check(approx(bal - w.nations[corp].treasury, 25.0f),
              "Track debits its flat build_cost (25 cr, no market materials)");
        check(cache_warm && w.astar_cost_cache.empty(),
              "road placement invalidates the A* cost cache");

        // Same tier again -> rejected (already at or above this tier).
        const construction_result r_same = place_road(w, reg, corp, t, 1, 0);
        check(r_same == construction_result::invalid_tile,
              "re-laying the same tier on a road tile is rejected (already at or above)");

        // Upgrade Track -> Highway succeeds, raises the tier, and debits the Highway cost.
        (void)intra_body_path(w, body, tile_at(w,body,0,0), tile_at(w,body,2,0)); // re-warm
        bal = w.nations[corp].treasury;
        const construction_result r_up = place_road(w, reg, corp, t, 3, 0); // Highway, same crossing
        check(r_up == construction_result::placed, "upgrading Track -> Highway succeeds");
        check(road_tier_on_side(w.tiles[t], 0) == 3, "upgrade raises the crossing to 3 (Highway)");
        check(approx(bal - w.nations[corp].treasury, 90.0f),
              "Highway debits its flat build_cost (90 cr)");
        check(w.astar_cost_cache.empty(), "the upgrade invalidates the A* cost cache");

        // A lower tier on the Highway tile -> rejected.
        const construction_result r_down = place_road(w, reg, corp, t, 2, 0); // Road < Highway
        check(r_down == construction_result::invalid_tile,
              "a lower tier on an existing higher road is rejected");
    }

    // T11 — BL-1816 (NEUTRAL_ROAD_CLAIM; LOGISTICS.md § 4, Ben 2026-12-03): a road may be
    // built onto NEUTRAL ground (no owner, no province holder) on every body, and the
    // first to build there claims the tile. A 5x1 strip: (0,0) and (1,0) the player's,
    // a Track between them; (2,0)..(4,0) neutral, a generation Track between (3,0) and
    // (4,0). The claim is the PLAYER'S verb's (a rival's road claims nothing yet).
    {
        world w;
        const entity_id me = w.create_entity();
        const entity_id rival = w.create_entity();
        nation_component nc{}; nc.treasury = 1000.0f;
        w.nations[me] = nc;
        w.nations[rival] = nc;
        w.player_entity = me;
        const entity_id body = make_grid(w, 5, 1, terrain_landform::plains);
        const auto T = [&](int c) { return tile_at(w, body, c, 0); };
        for (int c = 0; c < 2; ++c)
        {
            w.set_tile_nation(T(c), me);
            w.nations.at(me).tiles.push_back(T(c));
        }
        w.tiles[T(2)].resource_deposit[static_cast<std::size_t>(resource_type::iron_ore)] = 7.0f;
        lay_road_edge(w, T(0), 0, 1);
        lay_road_edge(w, T(3), 0, 1); // a neutral road, joined to nobody's network
        recipe_registry reg;

        check(static_cast<bool>(placement_rules::can_place_road(w, T(1), 0, 1, me)),
              "N0  the rules admit a crossing from own ground onto neutral ground (the armed highlight reads them)");
        const float ab0 = w.nations.at(me).resource_abundance[static_cast<std::size_t>(resource_type::iron_ore)];
        const construction_result r1 = place_road(w, reg, me, T(1), 1, 0);
        const auto& tl = w.nations.at(me).tiles;
        check(r1 == construction_result::placed && w.tile_controller(T(2)) == me
                  && std::find(tl.begin(), tl.end(), T(2)) != tl.end()
                  && approx(w.nations.at(me).resource_abundance[static_cast<std::size_t>(resource_type::iron_ore)] - ab0, 7.0f),
              "N1  a Track laid onto neutral ground claims the tile: owner, tile list and deposit profile");
        const construction_result r2 = place_road(w, reg, me, T(2), 1, 0);
        check(r2 == construction_result::placed && w.tile_controller(T(3)) == me
                  && w.tile_controller(T(4)) == null_entity,
              "N2  the claimed tile is own ground: the road walks on from it, claiming only the tile it lands on");

        // N3: the road must still join the builder's network. From a neutral tile that
        // carries a road, but not the builder's: refused, nothing written, nothing claimed.
        {
            world w2 = w;
            w2.tile_to_nation.erase(T(3));
            ++w2.catchment_generation;
            const float bal = w2.nations.at(me).treasury;
            const construction_result r3 = place_road(w2, reg, me, T(3), 2, 0);
            check(r3 == construction_result::foreign_ground && w2.tile_controller(T(4)) == null_entity
                      && approx(w2.nations.at(me).treasury, bal) && road_tier_on_side(w2.tiles.at(T(3)), 0) == 1,
                  "N3  from neutral ground not on the builder's network: refused (foreign_ground), nothing claimed or paid");
            world w3;
            w3.nations[me] = nc;
            w3.player_entity = me;
            const entity_id b3 = make_grid(w3, 3, 1, terrain_landform::plains);
            const construction_result r3b = place_road(w3, reg, me, tile_at(w3, b3, 1, 0), 1, 0);
            check(r3b == construction_result::needs_road && w3.tile_to_nation.empty(),
                  "N3b on bare neutral ground with no road: refused (needs_road), nothing claimed");
        }
        // N4: raising a crossing that already reaches neutral ground claims nothing.
        {
            world w4 = w;
            w4.tile_to_nation.erase(T(3));
            ++w4.catchment_generation;
            const construction_result r4 = place_road(w4, reg, me, T(2), 2, 0); // Track -> Road, same crossing
            check(r4 == construction_result::placed && w4.tile_controller(T(3)) == null_entity,
                  "N4  upgrading a crossing that already reaches neutral ground claims nothing");
        }
        // N5: a rival's road onto neutral ground claims nothing (the AI widening is Ben's call).
        {
            world w5;
            w5.nations[me] = nc;
            w5.nations[rival] = nc;
            w5.player_entity = me;
            const entity_id b5 = make_grid(w5, 3, 1, terrain_landform::plains);
            w5.set_tile_nation(tile_at(w5, b5, 0, 0), rival);
            w5.set_tile_nation(tile_at(w5, b5, 1, 0), rival);
            lay_road_edge(w5, tile_at(w5, b5, 0, 0), 0, 1);
            const construction_result r5 = place_road(w5, reg, rival, tile_at(w5, b5, 1, 0), 1, 0);
            check(r5 == construction_result::placed && w5.tile_controller(tile_at(w5, b5, 2, 0)) == null_entity,
                  "N5  a rival's road onto neutral ground is laid as before and claims nothing");
        }
        // N6: neutral ground means no owner AND no province holder.
        {
            world w6;
            w6.nations[me] = nc;
            w6.nations[rival] = nc;
            w6.player_entity = me;
            const entity_id b6 = make_grid(w6, 3, 1, terrain_landform::plains);
            const auto U = [&](int c) { return tile_at(w6, b6, c, 0); };
            w6.set_tile_nation(U(0), me);
            w6.set_tile_nation(U(1), me);
            lay_road_edge(w6, U(0), 0, 1);
            province pr; pr.id = static_cast<uint32_t>(U(2)); pr.body = b6; pr.tiles = {U(2)};
            w6.provinces.provinces.push_back(pr);
            w6.provinces.tile_province[U(2)] = pr.id;
            w6.province_holder.assign(w6.provinces.provinces.size(), rival);
            const construction_result r6 = place_road(w6, reg, me, U(1), 1, 0);
            check(r6 == construction_result::placed && w6.tile_controller(U(2)) == null_entity,
                  "N6  an unowned tile in a province another nation holds is not neutral: the crossing lands, no claim");
        }
    }

    std::printf("\n%s  (%d failure%s)\n",
                g_failures == 0 ? "ALL PASS" : "FAILURES",
                g_failures, g_failures == 1 ? "" : "s");
    return g_failures == 0 ? 0 : 1;
}
