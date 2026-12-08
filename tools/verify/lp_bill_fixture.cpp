// ---------------------------------------------------------------------------
// lp_bill_fixture — BL-1843 (LP cost model), the headless proof
// ---------------------------------------------------------------------------
// LOGISTICS.md § Logistic Points ("The bill", "Depots cover roads; the weakest link sets
// the cut", "Rail: a hub at each end"; NR-1352 no floor). Hand-laid one-row grids for the
// arithmetic, then the shipped start (seed 0) for the economy step and the trade seam:
//
//   B1  ARITHMETIC. per_weight = loading + rate x effective distance on an uncovered road;
//       the bill is quantity x haul weight x per_weight; a tile on its centre pays loading.
//   B2  WEAKEST LINK. A depot covering the whole road leg cuts it to 1/1.5; a depot leaving
//       ONE road tile of the leg uncovered leaves the whole leg uncut.
//   B3  STACKING, NO FLOOR. Depot levels on a tile: 1, 2, 4 levels cut to 1/1.5, 1/2, 1/3 -
//       each strictly cheaper. A station level 2 at both ends cuts the rail leg more than
//       level 1 (1/9 against 1/5); a second level at ONE end only changes nothing (the
//       weaker end sets the hop).
//   B4  OFF-ROAD UNCOVERS THE ROUTE. A tile past the road's end: one off-road step makes the
//       WHOLE route factor 1 (LOGISTICS.md: the weakest link is per route). B11: a mine one
//       step off a fully covered road pays factor 1 on the whole haul; the road tile beside it
//       is cut. B12: road - gap - road, every road tile covered, takes factor 1.
//   B5  HOSTILE HUB REFUSED. A rail route through a station held by a nation at war with
//       the route's owner is refused - the road walk is billed; at peace the hub is used.
//   B6  THE CHEAPER BILL. Where the hub route is longer in distance but cheaper once cut,
//       the bill takes it.
//   B7  TRADE = TILE. A trade's quote between two centres equals a building's quote on the
//       source centre's tile billed to the destination market.
//   B8  THE GATE FUNDS THE BILL (shipped seed 0; BL-1482). One nation's treasury emptied:
//       its earners still run and pay their bills (the gate funded running cost + bill
//       together), none idles unpaid, what the gate cannot fund idles unfunded, and the
//       treasury falls by exactly the bills charged. B8b: every bill reservation the gate
//       committed is charged or released by the end of the bill pass.
//   B9  TRADE PAYS THE BILL (shipped seed 0). price_trade_leg's cost on a same-body pair is
//       qty x haul weight x the bill, its transport part through the nation's modifiers.
//   B10 DETERMINISM. Two independent caches quote every billed building identically; the
//       shared tick cache quotes as a fresh one; three billed ticks twice hash alike.
//   B13 THE CHEAPER BILL ON ROADS. Road A 20 steps uncovered against road B 22 steps under
//       four depot levels: B is the route, at B's weakest cover.
//   B14 AN UNANCHORED MARKET owes no bill (reachable, 0).
//   B15 THE ROW'S CAUSES. no_route / unpaid / bad_bill are distinct; a charge short of the
//       bill is read off the row (lp_bill_shortfall).
//
// Build: bash tools/verify/build_lua_harness.sh lp_bill_fixture
// Run:   build_gen/verify/lp_bill_fixture.exe
// Exits non-zero on any FAIL.

#include "harness_params.hpp"
#include "scripting/lua_state.hpp"
#include "world/centre_route.hpp"
#include "world/economy_system.hpp"
#include "world/logistic_points.hpp"
#include "world/logistics.hpp"
#include "world/lp_bill.hpp"
#include "world/market_clearing.hpp"
#include "world/nation_tech.hpp"
#include "world/placement_rules.hpp"
#include "world/river_generation.hpp"
#include "world/space_effects.hpp"
#include "world/state_industry.hpp"
#include "world/trade.hpp"
#include "world/supply_system.hpp"
#include "world/war.hpp"
#include "world/world.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace {

int g_fail = 0;
int g_pass = 0;

void check(bool ok, const char* row, const std::string& what)
{
    std::printf("  [%s] %s %s\n", ok ? "PASS" : "FAIL", row, what.c_str());
    if (ok) ++g_pass; else ++g_fail;
}

bool approx(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps * std::max(1.0f, std::fabs(b)); }

std::string fmt(const char* f, double a = 0, double b = 0, double c = 0, double d = 0)
{
    char buf[320];
    std::snprintf(buf, sizeof buf, f, a, b, c, d);
    return buf;
}

entity_id make_row_body(world& w, int gw)
{
    const entity_id body = w.create_entity();
    body_component bc{};
    bc.grid_width  = gw;
    bc.grid_height = 1;
    w.bodies[body] = bc;
    for (int c = 0; c < gw; ++c)
    {
        const entity_id t = w.create_entity();
        tile_component tc{};
        tc.body = body; tc.grid_x = c; tc.grid_y = 0;
        tc.substrate = terrain_substrate::sedimentary; tc.cover = terrain_cover::grass; tc.cover_density = 150;
        tc.landform = terrain_landform::plains;
        w.tiles[t] = tc;
    }
    return body;
}

entity_id tile_at(world& w, entity_id body, int c) { return body_tile_grid(w, body)[static_cast<std::size_t>(c)]; }

entity_id add_market(world& w, entity_id body, entity_id centre)
{
    const entity_id m = w.create_entity();
    market_component mc{};
    mc.body = body;
    mc.centre_tile = centre;
    w.markets[m] = mc;
    return m;
}

entity_id add_building(world& w, entity_id tile, building_type type)
{
    const entity_id b = w.create_entity();
    building_component bc{};
    bc.type = type;
    bc.tile = tile;
    bc.ticks_remaining = 0;
    w.buildings[b] = bc;
    return b;
}

const int k_east = hex_side_for_offset(1, 0, /*odd_row=*/false);

void road(world& w, entity_id body, int from, int to, std::uint8_t tier)
{
    for (int c = from; c < to; ++c)
        lay_road_edge(w, tile_at(w, body, c), k_east, tier);
}

float offroad(world& w, entity_id body, int from, int to)
{
    float s = 0.0f;
    const int d = to > from ? 1 : -1;
    for (int c = from + d; c != to + d; c += d)
        s += k_offroad_leg_per_tile * tile_traversal_cost(w.tiles.at(tile_at(w, body, c)));
    return s;
}

lp_haul_quote quote(world& w, entity_id m, entity_id tile, entity_id owner = null_entity)
{
    lp_route_cache c;
    lp_route_cache_prepare(w, nullptr, c);
    return lp_quote_tile(w, c, owner, m, tile, false);
}

// The road walk 100 -> 110 at tier 2 on plains is 10 x 1 x 0.5 = 5.
constexpr float k_road5 = 5.0f;

void b1_arithmetic()
{
    std::printf("\n-- B1: the bill's arithmetic\n");
    world w;
    const entity_id body = make_row_body(w, 200);
    const entity_id m = add_market(w, body, tile_at(w, body, 100));
    road(w, body, 100, 110, 2);
    const lp_haul_quote q = quote(w, m, tile_at(w, body, 110));
    const float want = lp_bill_loading + lp_bill_rate * k_road5;
    check(q.reachable && approx(q.distance, k_road5) && approx(q.per_weight, want), "B1",
          fmt("uncovered road, distance %.3f: per weight %.5f (want loading + rate x 5 = %.5f)", q.distance,
              q.per_weight, want));
    const float qty = 40.0f;
    const float hw  = lp_haul_weight(resource_type::iron_ore);
    check(approx(lp_bill_for(q, qty * hw), qty * hw * want), "B1",
          fmt("40 iron ore (weight %.2f) pay %.4f cr = 40 x %.2f x %.5f", hw, lp_bill_for(q, qty * hw), hw, want));
    check(lp_haul_weight(resource_type::electronics) < lp_haul_weight(resource_type::steel)
              && lp_haul_weight(resource_type::steel) < lp_haul_weight(resource_type::coal),
          "B1", "haul weights: electronics < steel < coal (value-dense light, bulk heavy)");
    const lp_haul_quote at = quote(w, m, tile_at(w, body, 100));
    check(at.reachable && approx(at.per_weight, lp_bill_loading), "B1",
          fmt("a tile on its centre pays loading alone: %.5f", at.per_weight));
}

void b2_b3_depots()
{
    std::printf("\n-- B2/B3: depot cover, the weakest link, stacking with no floor\n");
    float uncut = 0.0f;
    {
        world w;
        const entity_id body = make_row_body(w, 200);
        const entity_id m = add_market(w, body, tile_at(w, body, 100));
        road(w, body, 100, 110, 2);
        uncut = quote(w, m, tile_at(w, body, 110)).per_weight;
    }
    float last = 0.0f;
    const int levels[3] = {1, 2, 4};
    for (int li = 0; li < 3; ++li)
    {
        world w;
        const entity_id body = make_row_body(w, 200);
        const entity_id m = add_market(w, body, tile_at(w, body, 100));
        road(w, body, 100, 110, 2);
        for (int k = 0; k < levels[li]; ++k)
            add_building(w, tile_at(w, body, 105), building_type::inland_logistics_hub);
        const lp_haul_quote q = quote(w, m, tile_at(w, body, 110));
        const float factor = 1.0f / (1.0f + lp_depot_bonus_per_level * static_cast<float>(levels[li]));
        const float want = lp_bill_loading + lp_bill_rate * k_road5 * factor;
        check(approx(q.per_weight, want), li == 0 ? "B2" : "B3",
              fmt("%.0f depot level(s) at column 105 cover 100..110: factor %.4f, per weight %.5f (want %.5f)",
                  levels[li], factor, q.per_weight, want));
        if (li > 0)
            check(q.per_weight < last, "B3",
                  fmt("%.0f levels cut more than the level below (%.5f < %.5f): no floor", levels[li], q.per_weight, last));
        last = q.per_weight;
    }
    {
        // A depot at 101 covers 100..107 along the road; 108..110 are uncovered, so the
        // leg's weakest tile is uncovered and the WHOLE leg goes uncut.
        world w;
        const entity_id body = make_row_body(w, 200);
        const entity_id m = add_market(w, body, tile_at(w, body, 100));
        road(w, body, 100, 110, 2);
        add_building(w, tile_at(w, body, 101), building_type::inland_logistics_hub);
        lp_route_cache c;
        lp_route_cache_prepare(w, nullptr, c);
        const bool covered_107 = lp_road_tile_factor(c.cover, tile_at(w, body, 107)) < 1.0f;
        const bool bare_108    = lp_road_tile_factor(c.cover, tile_at(w, body, 108)) == 1.0f;
        check(covered_107 && bare_108, "B2", "a depot covers 6 steps along the road: 107 covered, 108 not");
        const lp_haul_quote q = lp_quote_tile(w, c, null_entity, m, tile_at(w, body, 110), false);
        check(approx(q.per_weight, uncut), "B2",
              fmt("three uncovered road tiles cost the whole leg its cut: %.5f (uncut %.5f)", q.per_weight, uncut));
        // ...while a tile whose leg lies wholly inside the cover IS cut.
        const lp_haul_quote in = lp_quote_tile(w, c, null_entity, m, tile_at(w, body, 106), false);
        const float want_in = lp_bill_loading + lp_bill_rate * 3.0f / 1.5f;
        check(approx(in.per_weight, want_in), "B2",
              fmt("a tile at 106 (leg 106..100, all covered): %.5f (want %.5f)", in.per_weight, want_in));
    }
    {
        // A depot not on the road covers nothing along it.
        world w;
        const entity_id body = make_row_body(w, 200);
        const entity_id m = add_market(w, body, tile_at(w, body, 100));
        road(w, body, 100, 110, 2);
        add_building(w, tile_at(w, body, 130), building_type::inland_logistics_hub);
        check(approx(quote(w, m, tile_at(w, body, 110)).per_weight, uncut), "B2",
              "a depot off the road (column 130) cuts nothing");
    }
}

void b3_rail()
{
    std::printf("\n-- B3: station levels on the rail leg\n");
    float per[3] = {0, 0, 0};
    for (int variant = 0; variant < 3; ++variant)
    {
        world w;
        const entity_id body = make_row_body(w, 300);
        const entity_id m = add_market(w, body, tile_at(w, body, 150));
        const entity_id owner = w.create_entity();
        for (int c = 155; c <= 240; ++c)
            w.rail_track[tile_at(w, body, c)] = owner;
        add_building(w, tile_at(w, body, 155), building_type::railway_station);
        add_building(w, tile_at(w, body, 240), building_type::railway_station);
        if (variant >= 1)
            add_building(w, tile_at(w, body, 240), building_type::railway_station); // a level at ONE end
        if (variant == 2)
            add_building(w, tile_at(w, body, 155), building_type::railway_station); // and the other
        const lp_haul_quote q = quote(w, m, tile_at(w, body, 250));
        per[variant] = q.per_weight;
        if (variant == 0)
        {
            const centre_hub_pricing p{};
            const float rail = 85.0f * p.rail_per_step;
            const float want = lp_bill_loading
                             + lp_bill_rate * (offroad(w, body, 240, 250) + rail / 5.0f + offroad(w, body, 150, 155)
                                               + p.rail_transfer);
            check(q.reachable && q.via_hub && approx(q.per_weight, want), "B3",
                  fmt("level 1 stations: the rail leg at 1/5, transfer uncut: %.5f (want %.5f)", q.per_weight, want));
        }
    }
    check(approx(per[1], per[0]), "B3",
          fmt("a second level at one end only: unchanged (%.5f = %.5f; the weaker end sets the hop)", per[1], per[0]));
    check(per[2] < per[0], "B3",
          fmt("level 2 at both ends cuts more than level 1: %.5f < %.5f (1/9 against 1/5, no floor)", per[2], per[0]));
}

void b4_offroad()
{
    std::printf("\n-- B4: the off-road leg is an uncovered link - factor 1 on the WHOLE route\n");
    world w;
    const entity_id body = make_row_body(w, 200);
    const entity_id m = add_market(w, body, tile_at(w, body, 100));
    road(w, body, 100, 110, 2);
    add_building(w, tile_at(w, body, 105), building_type::inland_logistics_hub);
    const lp_haul_quote q = quote(w, m, tile_at(w, body, 115));
    const float want = lp_bill_loading + lp_bill_rate * (offroad(w, body, 110, 115) + k_road5);
    check(q.reachable && approx(q.per_weight, want), "B4",
          fmt("5 off-road steps then a covered road: the whole haul at factor 1: %.5f (want %.5f)", q.per_weight,
              want));
    // B11: a mine ONE step off a fully covered road pays factor 1 on the whole haul, while
    // the road tile beside it is cut.
    const lp_haul_quote on  = quote(w, m, tile_at(w, body, 110));
    const lp_haul_quote off = quote(w, m, tile_at(w, body, 111));
    const float want_on  = lp_bill_loading + lp_bill_rate * k_road5 / 1.5f;
    const float want_off = lp_bill_loading + lp_bill_rate * (offroad(w, body, 110, 111) + k_road5);
    check(approx(on.per_weight, want_on) && approx(off.per_weight, want_off) && off.weakest_road_factor == 1.0f,
          "B11",
          fmt("on the covered road %.5f (cut, want %.5f); one step off it %.5f (factor 1 on all, want %.5f)",
              on.per_weight, want_on, off.per_weight, want_off));
}

void b12_road_gap_road()
{
    std::printf("\n-- B12: road - gap - road takes factor 1\n");
    world w;
    const entity_id body = make_row_body(w, 200);
    const entity_id m = add_market(w, body, tile_at(w, body, 100));
    road(w, body, 100, 105, 2); // 100..105
    road(w, body, 106, 110, 2); // 106..110; 105 -> 106 is off-road
    add_building(w, tile_at(w, body, 102), building_type::inland_logistics_hub);
    add_building(w, tile_at(w, body, 108), building_type::inland_logistics_hub);
    lp_route_cache c;
    lp_route_cache_prepare(w, nullptr, c);
    bool all_covered = true;
    for (int col = 100; col <= 110; ++col)
        all_covered = all_covered && lp_road_tile_factor(c.cover, tile_at(w, body, col)) < 1.0f;
    check(all_covered, "B12", "every road tile on both stretches is covered");
    const lp_haul_quote q = lp_quote_tile(w, c, null_entity, m, tile_at(w, body, 110), false);
    const float want = lp_bill_loading + lp_bill_rate * (2.5f + offroad(w, body, 105, 106) + 2.0f);
    check(q.reachable && approx(q.per_weight, want), "B12",
          fmt("the gap costs the whole haul its cut: %.5f (want %.5f, uncut)", q.per_weight, want));
}

void b13_cheaper_bill_road()
{
    std::printf("\n-- B13: the route is the cheaper BILL, not the shorter road\n");
    // Three rows. Road A: row 1, columns 10 -> 30, tier 2 (20 steps, distance 10), its middle
    // uncovered. Road B: (10,1) up to row 0, along it to column 30, down to (30,1) - 22
    // steps, distance 11 - covered all along by depots of 4 levels.
    world w;
    const int gw = 60, gh = 3;
    const entity_id body = w.create_entity();
    body_component bc{};
    bc.grid_width  = gw;
    bc.grid_height = gh;
    w.bodies[body] = bc;
    for (int r = 0; r < gh; ++r)
        for (int col = 0; col < gw; ++col)
        {
            const entity_id t = w.create_entity();
            tile_component tc{};
            tc.body = body; tc.grid_x = col; tc.grid_y = r;
            tc.substrate = terrain_substrate::sedimentary; tc.cover = terrain_cover::grass; tc.cover_density = 150;
            tc.landform = terrain_landform::plains;
            w.tiles[t] = tc;
        }
    const auto at = [&](int col, int r) {
        return body_tile_grid(w, body)[static_cast<std::size_t>(r * gw + col)];
    };
    const auto lay = [&](int c0, int r0, int c1, int r1) {
        const int side = hex_side_for_offset(c1 - c0, r1 - r0, (r0 & 1) != 0);
        return lay_road_edge(w, at(c0, r0), side, 2);
    };
    bool laid = true;
    for (int col = 10; col < 30; ++col)
        laid = lay(col, 1, col + 1, 1) && laid;
    laid = lay(10, 1, 10, 0) && laid;
    for (int col = 10; col < 30; ++col)
        laid = lay(col, 0, col + 1, 0) && laid;
    laid = lay(30, 0, 30, 1) && laid;
    check(laid, "B13", "both roads laid");
    for (const int col : {12, 18, 24, 29})
        for (int k = 0; k < 4; ++k)
            add_building(w, at(col, 0), building_type::inland_logistics_hub);
    const entity_id m = add_market(w, body, at(10, 1));
    lp_route_cache c;
    lp_route_cache_prepare(w, nullptr, c);
    float least_b = 1e9f;
    for (int col = 10; col <= 30; ++col)
    {
        const auto it = c.cover.road_bonus.find(at(col, 0));
        least_b = std::min(least_b, it != c.cover.road_bonus.end() ? it->second : 0.0f);
    }
    const bool a_gap = lp_road_tile_factor(c.cover, at(20, 1)) == 1.0f;
    check(least_b >= 2.0f && a_gap, "B13",
          fmt("road B covered at least +%.0f%% everywhere; road A's middle uncovered", 100.0 * least_b));
    const centre_route_field plain = build_centre_route_field(w, at(10, 1));
    const float dist_a = plain.road[static_cast<std::size_t>(1 * gw + 30)];
    const lp_haul_quote q = lp_quote_tile(w, c, null_entity, m, at(30, 1), false);
    const float bill_a = lp_bill_loading + lp_bill_rate * dist_a;
    check(approx(dist_a, 10.0f), "B13", fmt("in distance road A wins: %.3f", dist_a));
    check(q.reachable && approx(q.distance, 11.0f) && q.per_weight < bill_a, "B13",
          fmt("on the bill road B is taken: distance %.3f, %.5f < road A's %.5f", q.distance, q.per_weight, bill_a));
    // Its cut is road B's weakest tile's, on the whole 11.
    const float want = lp_bill_loading + lp_bill_rate * 11.0f / (1.0f + least_b);
    check(approx(q.per_weight, want), "B13", fmt("at road B's weakest cover: %.5f (want %.5f)", q.per_weight, want));
}

void b14_unanchored()
{
    std::printf("\n-- B14: an unanchored market owes no bill\n");
    world w;
    const entity_id body = make_row_body(w, 50);
    const entity_id m = add_market(w, body, null_entity);
    const lp_haul_quote q = quote(w, m, tile_at(w, body, 20));
    check(q.reachable && q.unanchored && q.per_weight == 0.0f && lp_bill_for(q, 40.0f) == 0.0f, "B14",
          "a market with no centre: reachable, nothing to haul to, a bill of 0");
}

void b15_row_causes()
{
    std::printf("\n-- B15: the row's causes and the charge shortfall\n");
    lp_building_row r{};
    r.coverage = 0.0f; r.fraction = 0.0f;
    const bool nr = lp_bill_status_of(r) == lp_bill_status::no_route;
    r.coverage = 1.0f; r.need = 3.0f;
    const bool up = lp_bill_status_of(r) == lp_bill_status::unpaid;
    r.need = 0.0f;
    const bool bad = lp_bill_status_of(r) == lp_bill_status::bad_bill;
    r.fraction = 1.0f; r.need = 2.0f; r.granted = 2.0f;
    const bool paid = lp_bill_status_of(r) == lp_bill_status::paid && lp_bill_shortfall(r) == 0.0f;
    r.granted = 1.25f;
    const bool shortr = lp_bill_status_of(r) == lp_bill_status::paid && approx(lp_bill_shortfall(r), 0.75f);
    check(nr && up && bad && paid && shortr, "B15",
          "no route / unpaid / bad bill (distinct) / paid / paid short 0.75 read off the row's own numbers");
}

void b5_hostile()
{
    std::printf("\n-- B5: a hostile hub is refused\n");
    world w;
    const entity_id body = make_row_body(w, 300);
    const entity_id m = add_market(w, body, tile_at(w, body, 150));
    const entity_id x = w.create_entity(), y = w.create_entity();
    for (int c = 155; c <= 240; ++c)
        w.rail_track[tile_at(w, body, c)] = x;
    add_building(w, tile_at(w, body, 155), building_type::railway_station);
    add_building(w, tile_at(w, body, 240), building_type::railway_station);
    w.set_tile_nation(tile_at(w, body, 240), x);
    const lp_haul_quote peace = quote(w, m, tile_at(w, body, 250), y);
    war_record wr{};
    wr.declarer = x;
    wr.defender = y;
    w.wars[{x, y}] = wr;
    const lp_haul_quote war = quote(w, m, tile_at(w, body, 250), y);
    const lp_haul_quote own = quote(w, m, tile_at(w, body, 250), x);
    check(peace.via_hub, "B5", "at peace the route boards at the station");
    check(!war.via_hub && war.reachable && approx(war.distance, offroad(w, body, 150, 250)), "B5",
          fmt("at war with the station's holder: the road walk is billed (%.3f; peace %.3f)", war.distance, peace.distance));
    check(own.via_hub, "B5", "the holder itself still uses its own station");
}

void b6_cheaper_bill()
{
    std::printf("\n-- B6: the route is the cheaper BILL\n");
    // The road walk is 20 uncovered off-road... instead: a long rail hop that is longer in
    // distance than the road once the transfer is counted, but cheaper once both stations
    // stack levels. Road: 150..190 tier 3 (40 x 0.4 = 16). Rail 150..190, stations at both.
    world w;
    const entity_id body = make_row_body(w, 300);
    const entity_id m = add_market(w, body, tile_at(w, body, 150));
    road(w, body, 150, 190, 3);
    const entity_id owner = w.create_entity();
    for (int c = 150; c <= 190; ++c)
        w.rail_track[tile_at(w, body, c)] = owner;
    for (int k = 0; k < 3; ++k)
    {
        add_building(w, tile_at(w, body, 150), building_type::railway_station);
        add_building(w, tile_at(w, body, 190), building_type::railway_station);
    }
    centre_hub_pricing p{};
    p.rail_per_step = 1.0f; // rail priced dear per step: 40 + transfer 8 = 48 > 16 road
    lp_route_cache c;
    c.pricing = p;
    c.cover   = build_lp_cover(w);
    c.ready   = true;
    const centre_route_field f = build_centre_route_field(w, tile_at(w, body, 150), p);
    const centre_route best = centre_route_from_field(w, f, tile_at(w, body, 190));
    const lp_haul_quote q = lp_quote_tile(w, c, null_entity, m, tile_at(w, body, 190), false);
    const float road_bill = lp_bill_loading + lp_bill_rate * 16.0f;
    const float rail_bill = lp_bill_loading + lp_bill_rate * (40.0f / 13.0f + p.rail_transfer);
    check(!best.via_hub, "B6", fmt("in distance the road wins (%.3f)", best.distance));
    check(rail_bill < road_bill && q.via_hub && approx(q.per_weight, rail_bill), "B6",
          fmt("on the cut bill the rail wins: %.5f (rail at 1/13 %.5f, road %.5f)", q.per_weight, rail_bill, road_bill));
}

void b7_trade_is_tile()
{
    std::printf("\n-- B7: a trade pays the same bill\n");
    world w;
    const entity_id body = make_row_body(w, 200);
    const entity_id m1 = add_market(w, body, tile_at(w, body, 40));
    const entity_id m2 = add_market(w, body, tile_at(w, body, 120));
    road(w, body, 40, 120, 1);
    add_building(w, tile_at(w, body, 80), building_type::inland_logistics_hub);
    lp_route_cache c;
    lp_route_cache_prepare(w, nullptr, c);
    const lp_haul_quote t = lp_quote_trade(w, c, null_entity, m1, m2);
    const lp_haul_quote b = lp_quote_tile(w, c, null_entity, m2, tile_at(w, body, 40), false);
    check(t.reachable && approx(t.per_weight, b.per_weight) && approx(t.distance, b.distance), "B7",
          fmt("trade m1 -> m2 %.5f = a building on m1's centre billed to m2 %.5f", t.per_weight, b.per_weight));
}

void shipped_rows(lua_state& lua)
{
    std::printf("\n-- B8/B9/B10: the shipped start, seed 0\n");
    world_params params = arc_params(world_arc::shipped);
    params.seed = 0;
    app_start_world out;
    build_app_start_world(lua, params, out);
    const recipe_registry& reg = out.reg;

    // B8: two copies; on the second, the nation with the most bills owed has its purse emptied.
    world a = out.w;
    const economy_report ra = run_economy_step(a, reg, /*spectating=*/true);
    std::map<entity_id, int> owed;
    for (const lp_building_row& r : ra.logistic_points.buildings)
        if (r.need > 0.0f && r.fraction > 0.0f)
            ++owed[r.owner];
    entity_id victim = null_entity;
    int most = 0;
    for (const auto& [o, n] : owed)
        if (n > most) { most = n; victim = o; }
    check(victim != null_entity, "B8", fmt("a nation owes bills on %.0f buildings", most));
    float charged = 0.0f;
    int paid_rows = 0, rows_total = 0;
    for (const lp_building_row& r : ra.logistic_points.buildings)
    {
        ++rows_total;
        if (r.fraction > 0.0f) ++paid_rows;
        if (r.owner == victim) charged += r.granted;
    }
    std::printf("  [info] B8 copy A: %d billed rows, %d paid; the victim was charged %.3f cr\n", rows_total, paid_rows,
                static_cast<double>(charged));
    {
        // CALIBRATION READING (info only): each paid building's charged bill as a share of
        // its output's value at its market's base price, extraction and processing apart.
        std::vector<double> ext, proc;
        for (const lp_building_row& r : ra.logistic_points.buildings)
        {
            const auto it = ra.building_row.find(r.building);
            if (it == ra.building_row.end() || !(r.granted > 0.0f))
                continue;
            const building_report& br = ra.buildings[it->second];
            const building_component& bc = a.buildings.at(r.building);
            const auto mk = a.markets.find(market_for_tile(a, bc.tile));
            if (mk == a.markets.end())
                continue;
            double value = 0.0;
            if (bc.type == building_type::extraction_site)
                value = br.output_quantity * mk->second.base_price[static_cast<std::size_t>(bc.target_resource)];
            else if (const recipe* rcp = reg.get_recipe(bc.recipe); rcp != nullptr)
            {
                double outs = 0.0;
                for (std::size_t g = 0; g < resource_count; ++g)
                    outs += rcp->outputs[g];
                for (std::size_t g = 0; g < resource_count && outs > 0.0; ++g)
                    value += br.output_quantity * (rcp->outputs[g] / outs) * mk->second.base_price[g];
            }
            if (value > 0.0)
                (bc.type == building_type::extraction_site ? ext : proc).push_back(r.granted / value);
        }
        const auto pct = [](std::vector<double> v, double q) {
            if (v.empty()) return 0.0;
            std::sort(v.begin(), v.end());
            return 100.0 * v[static_cast<std::size_t>(q * static_cast<double>(v.size() - 1))];
        };
        std::printf("  [info] CALIBRATION bill / output value: extraction n=%zu p25 %.1f%% median %.1f%% p75 %.1f%%; "
                    "processing n=%zu p25 %.1f%% median %.1f%% p75 %.1f%%\n",
                    ext.size(), pct(ext, 0.25), pct(ext, 0.5), pct(ext, 0.75), proc.size(), pct(proc, 0.25),
                    pct(proc, 0.5), pct(proc, 0.75));
    }
    {
        // B8 (BL-1843 fix round; FINANCE.md "Earners keep running", BL-1482): the victim's
        // treasury emptied. The funding gate funds a building's running cost AND its bill
        // together: what it funds RUNS - BL-1482's earners at an empty treasury among them,
        // their bills charged - and what it cannot fund, bill included, idles as UNFUNDED
        // (state_idle, the gate's own cause). The bill pass never idles a gate-funded
        // building as unpaid for want of a purse the gate already reserved.
        world b = out.w;
        if (float* p = purse_of(b, victim)) *p = 0.0f;
        const economy_report rb = run_economy_step(b, reg, /*spectating=*/true);
        int ran = 0, ran_billed = 0, unpaid = 0, other_idle = 0, unfunded = 0;
        float charged_b = 0.0f;
        std::map<entity_id, const lp_building_row*> row_of;
        for (const lp_building_row& r : rb.logistic_points.buildings)
            if (r.owner == victim)
                row_of[r.building] = &r;
        for (const entity_id bid : b.nations.at(victim).state_assets)
        {
            const auto bit = b.buildings.find(bid);
            if (bit == b.buildings.end()
                || (bit->second.type != building_type::extraction_site
                    && bit->second.type != building_type::processing_facility)
                || bit->second.ticks_remaining > 0 || bit->second.decommissioned)
                continue;
            const auto rit = row_of.find(bid);
            if (rit == row_of.end())
            {
                if (bit->second.state_idle) ++unfunded; // the gate's cause, on the building
                continue;
            }
            const lp_bill_status st = lp_bill_status_of(*rit->second);
            if (st == lp_bill_status::paid)
            {
                ++ran;
                if (rit->second->granted > 0.0f) { ++ran_billed; charged_b += rit->second->granted; }
            }
            else if (st == lp_bill_status::unpaid)
                ++unpaid;
            else
                ++other_idle;
        }
        std::printf("  [info] B8 copy B (treasury 0): %d ran (%d billed, %.3f cr), %d unfunded by the gate, "
                    "%d unpaid, %d idle no-route/bad-bill\n",
                    ran, ran_billed, static_cast<double>(charged_b), unfunded, unpaid, other_idle);
        check(ran_billed > 0, "B8",
              fmt("BL-1482: at an empty treasury %.0f earners still ran and paid their bills (%.3f cr)", ran_billed,
                  charged_b));
        check(unpaid == 0, "B8", fmt("no gate-funded building idled unpaid (%.0f did)", unpaid));
        check(unfunded > 0, "B8", fmt("what the gate cannot fund, bill included, idles unfunded (%.0f)", unfunded));
        // The treasury after: the earners' bills came out of the gate's reservation (FINANCE.md:
        // briefly below zero, never clamped), and nothing else was charged here.
        const float after = b.nations.at(victim).treasury;
        check(approx(after, -charged_b, 1e-3f), "B8",
              fmt("the treasury fell by exactly what was charged: %.4f (charged %.4f)", after, charged_b));
    }
    {
        // B8b: an idled building releases its commitment, and a charged one consumes it. The
        // gate (with any funded raise) reserved each bill; across the bill pass the summed
        // commitment falls by exactly the reservations. Read on both copies.
        float gate_bills = 0.0f;
        {
            world g = out.w;
            std::map<entity_id, float> reserved;
            plan_state_funding(g, reg, &reserved);
            for (const auto& [bid, r] : reserved) { (void)bid; gate_bills += r; }
        }
        for (const bool empty : {false, true})
        {
            world e = out.w;
            if (empty)
                if (float* p = purse_of(e, victim)) *p = 0.0f;
            const economy_report re = run_economy_step(e, reg, /*spectating=*/true);
            const float want = re.lp_bill_commit_before - re.lp_bill_reserved;
            std::printf("  [info] B8b %s: reserved %.4f (the gate alone %.4f); committed %.4f before the pass, %.4f after\n",
                        empty ? "victim emptied" : "full purses", static_cast<double>(re.lp_bill_reserved),
                        static_cast<double>(gate_bills), static_cast<double>(re.lp_bill_commit_before),
                        static_cast<double>(re.lp_bill_commit_after));
            check(re.lp_bill_reserved > 0.0f && approx(re.lp_bill_commit_after, want, 1e-4f), "B8b",
                  fmt("every bill reservation charged or released: committed %.4f after = %.4f before - %.4f reserved",
                      re.lp_bill_commit_after, re.lp_bill_commit_before, re.lp_bill_reserved));
        }
    }

    {
        // B18 (Ben, 2026-12-08, NR-1370; NR-917 kept): THE UNITS ARE PAID FIRST. The gate
        // holds the units' bill back before any producer is funded: holding the victim's whole
        // treasury for its units funds fewer of its producers than holding nothing.
        world g = out.w, h = out.w;
        std::map<entity_id, float> rg, rh;
        plan_state_funding(g, reg, &rg);
        plan_state_funding(h, reg, &rh, nullptr, [&](lp_route_cache&) {
            return std::map<entity_id, float>{{victim, 1.0e9f}};
        });
        const auto& lg = g.state_ledger[victim];
        const auto& lh = h.state_ledger[victim];
        check(lg.unit_supply_reserved == 0.0f && lh.unit_supply_reserved > 0.0f && lh.funded < lg.funded, "B18",
              fmt("the units held %.2f cr first: %.0f buildings funded (%.0f with nothing held)",
                  lh.unit_supply_reserved, lh.funded, lg.funded));
        // End to end: with a purse that covers its units' bill and little more, the victim's
        // units are fed whole and the reservation is released by the end of the step.
        world e = out.w;
        const lp_tick pv = preview_supply_bills(e, reg, collect_supply_claims(e, reg), /*charge=*/false);
        float unit_bill = 0.0f;
        for (const lp_nation_row& r : pv.nations)
            if (r.nation == victim) unit_bill = r.supply_claim;
        if (!(unit_bill > 0.0f))
            std::printf("  [info] B18 the victim's units owe no bill at the start: end-to-end row skipped\n");
        else
        {
            if (float* p = purse_of(e, victim)) *p = unit_bill * 1.05f;
            const economy_report re = run_economy_step(e, reg, /*spectating=*/true);
            int fed = 0, short_ = 0;
            for (const lp_supply_row& sr : re.logistic_points.supplies)
                if (sr.nation == victim && sr.need > 0.0f)
                    (sr.share_permille >= 1000 ? fed : short_) += 1;
            const auto lit = e.state_ledger.find(victim);
            check(fed > 0 && short_ == 0 && (lit == e.state_ledger.end() || lit->second.unit_supply_reserved == 0.0f),
                  "B18", fmt("a purse of 1.05x the units' bill (%.2f): %.0f units fed whole, %.0f short; the hold released",
                             unit_bill, fed, short_));
        }
    }
    check(charged > 0.0f, "B8", fmt("with its purse, the victim paid %.3f cr of bills (a sink)", charged));

    // B9: price_trade_leg on a same-body pair of markets.
    {
        world w = out.w;
        const logistics_nodes nodes = collect_logistics_nodes(w);
        const entity_id trader = victim;
        std::vector<entity_id> mids;
        for (const auto& [mid, mc] : w.markets)
            if (mc.centre_tile != null_entity)
                mids.push_back(mid);
        std::sort(mids.begin(), mids.end());
        bool done = false;
        const std::size_t ri = static_cast<std::size_t>(resource_type::iron_ore);
        for (std::size_t i = 0; i < mids.size() && !done; ++i)
            for (std::size_t j = 0; j < mids.size() && !done; ++j)
            {
                if (i == j || w.markets.at(mids[i]).body != w.markets.at(mids[j]).body)
                    continue;
                const convoy_leg leg = price_trade_leg(w, reg, nodes, trader, mids[i], mids[j], ri, 10.0f);
                if (!leg.viable || leg.mode == convoy_mode::space)
                    continue;
                lp_route_cache c;
                lp_route_cache_prepare(w, &reg, c);
                const entity_id home = owner_home_nation(w, trader);
                const lp_haul_quote q = lp_quote_trade(w, c, home, mids[i], mids[j]);
                const float weight = 10.0f * lp_haul_weight(resource_type::iron_ore);
                effect_target at;
                at.resource = static_cast<int>(ri);
                const float transport = nation_scalar(w, home, modifier_subject::logistics_cost, at,
                                                      weight * lp_bill_rate * q.transport)
                                      * space_navigation_factor(w, home, w.markets.at(mids[i]).body);
                const float want = weight * (lp_bill_loading + lp_bill_rate * q.transfer) + transport;
                check(approx(leg.cost, want, 1e-3f), "B9",
                      fmt("10 iron ore between markets: leg cost %.5f = the bill %.5f (distance %.3f, via hub %.0f)",
                          leg.cost, want, q.distance, q.via_hub ? 1 : 0));
                done = true;
            }
        check(done, "B9", "a viable same-body trade leg was found to price");
    }

    // B10: two caches, every billed building quoted identically.
    {
        world w = out.w;
        lp_route_cache c1, c2;
        lp_route_cache_prepare(w, &reg, c1);
        lp_route_cache_prepare(w, &reg, c2);
        int n = 0, diff = 0;
        for (const lp_building_row& r : ra.logistic_points.buildings)
        {
            const building_component& bc = w.buildings.at(r.building);
            const bool rig = placement_rules::is_offshore_rig(w.tiles.at(bc.tile).substrate, bc.type, bc.target_resource);
            const entity_id mk = market_for_tile(w, bc.tile);
            const lp_haul_quote q1 = lp_quote_tile(w, c1, r.owner, mk, bc.tile, rig);
            const lp_haul_quote q2 = lp_quote_tile(w, c2, r.owner, mk, bc.tile, rig);
            const lp_haul_quote q3 = lp_quote_tile(w, *lp_tick_routes(w, &reg), r.owner, mk, bc.tile, rig);
            ++n;
            if (q1.reachable != q2.reachable || q1.per_weight != q2.per_weight || q3.reachable != q1.reachable
                || q3.per_weight != q1.per_weight)
                ++diff;
        }
        check(n > 0 && diff == 0, "B10", fmt("%.0f buildings quoted by two fresh caches and the shared one: %.0f differ", n, diff));
    }
    // PERFORMANCE (info): measured as the BL-1843 core's fixture measured it - three economy
    // steps back to back on one copy, and beside each a FRESH cache quoting every producing
    // building (the cost the step table cache and the shared fields save).
    {
        world z = out.w;
        double step_ms = 0.0, quote_ms = 0.0;
        for (int t = 0; t < 3; ++t)
        {
            {
                const auto q0 = std::chrono::steady_clock::now();
                lp_route_cache c;
                lp_route_cache_prepare(z, &reg, c);
                for (const auto& [bid, bc] : z.buildings)
                    if (lp_consumer(bc))
                        (void)lp_quote_tile(z, c, null_entity, market_for_tile(z, bc.tile), bc.tile, false);
                quote_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - q0).count();
            }
            const auto s0 = std::chrono::steady_clock::now();
            (void)run_economy_step(z, reg, /*spectating=*/true);
            step_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - s0).count();
        }
        std::printf("  [info] TIMING (the core's measure) per tick: economy step %.0f ms, a fresh cache quoting "
                    "every producer ~%.0f ms\n",
                    step_ms / 3.0, quote_ms / 3.0);
    }
    // B10: three economy steps on two copies of the start land on the same state hash.
    {
        world x = out.w, y = out.w;
        double step_ms = 0.0, trade_ms = 0.0;
        for (int t = 0; t < 3; ++t)
        {
            const auto s0 = std::chrono::steady_clock::now();
            economy_report rx = run_economy_step(x, reg, /*spectating=*/true);
            const auto s1 = std::chrono::steady_clock::now();
            (void)run_trades(x, reg, rx);
            const auto s2 = std::chrono::steady_clock::now();
            step_ms  += std::chrono::duration<double, std::milli>(s1 - s0).count();
            trade_ms += std::chrono::duration<double, std::milli>(s2 - s1).count();
            economy_report ry = run_economy_step(y, reg, /*spectating=*/true);
            (void)run_trades(y, reg, ry);
        }
        std::printf("  [info] TIMING per tick: economy step %.0f ms, run_trades %.0f ms\n", step_ms / 3.0,
                    trade_ms / 3.0);
        const std::uint64_t hx = x.state_hash(3), hy = y.state_hash(3);
        check(hx == hy, "B10", fmt("three billed ticks twice: state hashes agree (%.0f)", static_cast<double>(hx % 1000000ull)));
    }
}

void b16_hostile_depot()
{
    std::printf("\n-- B16: an enemy's depot cuts nothing (Ben, 2026-12-08, NR-1360)\n");
    world w;
    const entity_id body = make_row_body(w, 200);
    const entity_id m = add_market(w, body, tile_at(w, body, 100));
    road(w, body, 100, 110, 2);
    const entity_id x = w.create_entity(), y = w.create_entity(), z = w.create_entity();
    add_building(w, tile_at(w, body, 105), building_type::inland_logistics_hub);
    w.set_tile_nation(tile_at(w, body, 105), x);
    const float cut   = lp_bill_loading + lp_bill_rate * k_road5 / (1.0f + lp_depot_bonus_per_level);
    const float uncut = lp_bill_loading + lp_bill_rate * k_road5;
    const lp_haul_quote peace = quote(w, m, tile_at(w, body, 110), y);
    war_record wr{};
    wr.declarer = x;
    wr.defender = y;
    w.wars[{x, y}] = wr;
    const lp_haul_quote war  = quote(w, m, tile_at(w, body, 110), y);
    const lp_haul_quote own  = quote(w, m, tile_at(w, body, 110), x);
    const lp_haul_quote third = quote(w, m, tile_at(w, body, 110), z);
    check(approx(peace.per_weight, cut), "B16", fmt("at peace x's depot cuts y's route: %.5f (want %.5f)", peace.per_weight, cut));
    check(approx(war.per_weight, uncut), "B16",
          fmt("at war with the depot's holder: y's route is uncut, %.5f (want %.5f)", war.per_weight, uncut));
    check(approx(own.per_weight, cut) && approx(third.per_weight, cut), "B16",
          fmt("the holder (%.5f) and a third nation at peace with it (%.5f) keep the cut", own.per_weight, third.per_weight));
    {
        // One shared cache answers every owner: the war view is kept apart from it.
        lp_route_cache c;
        lp_route_cache_prepare(w, nullptr, c);
        const float a = lp_quote_tile(w, c, y, m, tile_at(w, body, 110), false).per_weight;
        const float b = lp_quote_tile(w, c, x, m, tile_at(w, body, 110), false).per_weight;
        check(approx(a, uncut) && approx(b, cut) && approx(lp_road_tile_factor(c.cover, tile_at(w, body, 107)),
                                                           1.0f / (1.0f + lp_depot_bonus_per_level)),
              "B16", "one cache: y quoted uncut, x cut, and the shared cover itself unchanged");
    }
}

void b17_unit_own_market()
{
    std::printf("\n-- B17: a unit is billed from its own nation's market (Ben, 2026-12-08, NR-1366)\n");
    // Road 100..140. The enemy e's market centre stands at 100, the nation n's at 130. A unit of
    // n stands on n's road at 110: the catchment sends 110 to e's centre (10 away, 20 to n's),
    // but an enemy's market never feeds an army - the bill is hauled from 130.
    world w;
    const entity_id body = make_row_body(w, 200);
    road(w, body, 100, 140, 2);
    const entity_id e = w.create_entity(), n = w.create_entity();
    for (int c = 100; c <= 104; ++c) w.set_tile_nation(tile_at(w, body, c), e);
    for (int c = 105; c <= 140; ++c) w.set_tile_nation(tile_at(w, body, c), n);
    const entity_id me = add_market(w, body, tile_at(w, body, 100));
    const entity_id mn = add_market(w, body, tile_at(w, body, 130));
    lp_route_cache c;
    lp_route_cache_prepare(w, nullptr, c);
    const entity_id catchment = market_for_tile(w, tile_at(w, body, 110));
    const lp_unit_quote uq = lp_quote_unit(w, c, n, tile_at(w, body, 110));
    const float want = lp_bill_loading + lp_bill_rate * 10.0f; // 20 road tiles at tier 2
    check(catchment == me, "B17", "the road tile at 110 clears in the enemy's market (the catchment unchanged)");
    check(uq.market == mn && uq.quote.reachable && approx(uq.quote.per_weight, want), "B17",
          fmt("the unit is billed from its own centre at 130: %.5f (want %.5f)", uq.quote.per_weight, want));
    check(uq.route.reachable, "B17", "the priced route is reported with the quote");
    // A nation with no market of its own on the body is not fed by anyone else's.
    const entity_id o = w.create_entity();
    for (int c = 141; c <= 150; ++c) w.set_tile_nation(tile_at(w, body, c), o);
    road(w, body, 140, 150, 2);
    lp_route_cache c2;
    lp_route_cache_prepare(w, nullptr, c2);
    const lp_unit_quote none = lp_quote_unit(w, c2, o, tile_at(w, body, 145));
    check(none.road_tile != null_entity && !none.quote.reachable, "B17",
          "a nation with no market of its own on the body: on its road, but no route - a shortage");
}

} // namespace

int main()
{
    b1_arithmetic();
    b2_b3_depots();
    b3_rail();
    b4_offroad();
    b12_road_gap_road();
    b13_cheaper_bill_road();
    b14_unanchored();
    b15_row_causes();
    b5_hostile();
    b16_hostile_depot();
    b17_unit_own_market();
    b6_cheaper_bill();
    b7_trade_is_tile();
    lua_state lua;
    shipped_rows(lua);
    std::printf("\nlp_bill_fixture: %d pass, %d fail -- %s\n", g_pass, g_fail, g_fail == 0 ? "ALL PASS" : "FAILURES");
    return g_fail == 0 ? 0 : 1;
}
