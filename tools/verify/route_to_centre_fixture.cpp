// ---------------------------------------------------------------------------
// route_to_centre_fixture — BL-1842 (road to centre), the headless proof
// ---------------------------------------------------------------------------
// LOGISTICS.md § Logistic Points, "The owning market" and "Rail: a hub at each end";
// § 1 (the road factor), § 3b (the off-road leg), § 4c (stations), § 4b (sea lanes).
// Hand-laid grids, no generation, no Lua:
//
//   C1  OFF ROAD. A tile with no road to the centre is priced 3 x the ground per step,
//       one off-road leg, tile first.
//   C2  ROAD TIER. A road shortens the distance by 1 / (1 + 0.5 tier); a higher tier is
//       shorter; a half-roaded walk is two legs (off-road, then road), each its own tiles.
//   C3  RAIL HUB. road -> station -> rail -> station -> road is taken when cheaper, and the
//       all-road walk when the hop is priced dearer; the legs name the stations.
//   C4  PORT HUB. road -> port -> sea -> port -> road, likewise.
//   C5  OWNING CENTRE. route_to_centre's market is market_for_tile's on every tile of a
//       two-market body, and its all-road distance is the catchment's own cost (the
//       argmin of the two centres' distances is the same market).
//   C6  TRADES. A centre-to-centre route is the destination's field read at the source.
//   C7  DETERMINISM. Two builds of the same field agree bit for bit.
//   C8  PRICING. centre_hub_pricing_from reads the router's rates as land-rate ratios.
//
// Build: node tools/verify/build_harness.js route_to_centre_fixture
// Run:   build_gen/verify/route_to_centre_fixture.exe
// Exits non-zero on any FAIL.

#include "world/centre_route.hpp"
#include "world/logistics.hpp"
#include "world/market_clearing.hpp"
#include "world/recipe_registry.hpp"
#include "world/river_generation.hpp"
#include "world/world.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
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

bool approx(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps * std::max(1.0f, std::fabs(b)); }

std::string fmt(const char* f, double a = 0, double b = 0, double c = 0)
{
    char buf[256];
    std::snprintf(buf, sizeof buf, f, a, b, c);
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

/// The off-road price of walking from column @p from to @p to (exclusive of @p from).
float offroad(world& w, entity_id body, int from, int to)
{
    float s = 0.0f;
    const int d = to > from ? 1 : -1;
    for (int c = from + d; c != to + d; c += d)
        s += k_offroad_leg_per_tile * tile_traversal_cost(w.tiles.at(tile_at(w, body, c)));
    return s;
}

bool tiles_are(world& w, entity_id body, const std::vector<entity_id>& t, int from, int to)
{
    const int d = to > from ? 1 : -1;
    if (t.size() != static_cast<std::size_t>(std::abs(to - from) + 1)) return false;
    for (std::size_t i = 0; i < t.size(); ++i)
        if (t[i] != tile_at(w, body, from + d * static_cast<int>(i))) return false;
    return true;
}

void c1_c2()
{
    std::printf("\n-- C1/C2: the off-road leg, and the road tier\n");
    float last = 0.0f;
    for (int tier = 0; tier <= 3; ++tier)
    {
        world w;
        const entity_id body = make_row_body(w, 200);
        add_market(w, body, tile_at(w, body, 100));
        if (tier > 0)
            for (int c = 100; c < 110; ++c)
                lay_road_edge(w, tile_at(w, body, c), k_east, static_cast<std::uint8_t>(tier));
        const centre_route r = route_to_centre(w, tile_at(w, body, 110));
        if (tier == 0)
        {
            const float want = offroad(w, body, 100, 110);
            check(r.reachable && !r.via_hub && approx(r.distance, want), "C1",
                  fmt("10 unroaded steps cost 3 x ground each: %.3f (want %.3f)", r.distance, want));
            check(r.legs.size() == 1 && r.legs[0].kind == centre_leg_kind::off_road
                      && tiles_are(w, body, r.legs[0].tiles, 110, 100),
                  "C1", "one off-road leg, tile first, 11 tiles");
        }
        else
        {
            const float want = 10.0f * tile_traversal_cost(w.tiles.at(tile_at(w, body, 105)))
                             * road_traversal_multiplier(static_cast<std::uint8_t>(tier));
            check(approx(r.distance, want), "C2",
                  fmt("tier %.0f road: %.3f (want 10 x 1/(1+0.5 tier) = %.3f)", tier, r.distance, want));
            check(r.distance < last, "C2", fmt("tier %.0f is shorter than the tier below (%.3f < %.3f)", tier, r.distance, last));
            check(r.legs.size() == 1 && r.legs[0].kind == centre_leg_kind::road
                      && tiles_are(w, body, r.legs[0].tiles, 110, 100),
                  "C2", fmt("tier %.0f: one road leg over the 11 road tiles", tier));
        }
        last = r.distance;
    }
    {
        // Half roaded: the centre's road runs 100 -> 105; 105 -> 110 is open ground.
        world w;
        const entity_id body = make_row_body(w, 200);
        add_market(w, body, tile_at(w, body, 100));
        for (int c = 100; c < 105; ++c)
            lay_road_edge(w, tile_at(w, body, c), k_east, 2);
        const centre_route r = route_to_centre(w, tile_at(w, body, 110));
        const float want = offroad(w, body, 105, 110)
                         + 5.0f * tile_traversal_cost(w.tiles.at(tile_at(w, body, 102))) * road_traversal_multiplier(2);
        check(approx(r.distance, want), "C2", fmt("half roaded: %.3f (want %.3f)", r.distance, want));
        const bool shape = r.legs.size() == 2 && r.legs[0].kind == centre_leg_kind::off_road
                        && tiles_are(w, body, r.legs[0].tiles, 110, 105) && r.legs[1].kind == centre_leg_kind::road
                        && tiles_are(w, body, r.legs[1].tiles, 105, 100);
        check(shape, "C2", "two legs: off-road 110..105 (uncovered), road 105..100");
        check(shape && approx(r.legs[0].distance + r.legs[1].distance, r.distance), "C2", "the legs sum to the distance");
    }
}

void c3_rail()
{
    std::printf("\n-- C3: a rail hub\n");
    world w;
    const entity_id body = make_row_body(w, 300);
    const entity_id m = add_market(w, body, tile_at(w, body, 150));
    const entity_id owner = w.create_entity();
    for (int c = 155; c <= 240; ++c)
        w.rail_track[tile_at(w, body, c)] = owner;
    add_building(w, tile_at(w, body, 155), building_type::railway_station);
    add_building(w, tile_at(w, body, 240), building_type::railway_station);
    const entity_id t = tile_at(w, body, 250);

    const centre_hub_pricing p{};
    const centre_route r = route_to_centre(w, t, p);
    const float road = offroad(w, body, 150, 250);
    const float hub  = offroad(w, body, 150, 155) + 85.0f * p.rail_per_step + p.rail_transfer + offroad(w, body, 240, 250);
    check(r.market == m && approx(r.road_distance, road), "C3", fmt("all-road walk %.3f (want %.3f)", r.road_distance, road));
    check(r.via_hub && r.hub_kind == centre_leg_kind::rail && approx(r.distance, hub), "C3",
          fmt("the rail route is taken: %.3f (want %.3f, road %.3f)", r.distance, hub, road));
    const bool shape = r.legs.size() == 3 && r.legs[0].kind == centre_leg_kind::off_road
                    && tiles_are(w, body, r.legs[0].tiles, 250, 240) && r.legs[1].kind == centre_leg_kind::rail
                    && r.legs[1].hub_from == tile_at(w, body, 240) && r.legs[1].hub_to == tile_at(w, body, 155)
                    && tiles_are(w, body, r.legs[1].tiles, 240, 155) && r.legs[2].kind == centre_leg_kind::off_road
                    && tiles_are(w, body, r.legs[2].tiles, 155, 150);
    check(shape, "C3", "legs: off-road 250..240, rail 240..155 (station to station), off-road 155..150");
    check(shape && approx(r.legs[1].transfer, p.rail_transfer), "C3", "the rail leg carries its transfer");

    centre_hub_pricing dear = p;
    dear.rail_transfer = 1.0e4f;
    const centre_route d = route_to_centre(w, t, dear);
    check(!d.via_hub && approx(d.distance, road) && d.legs.size() == 1, "C3",
          fmt("priced dearer, the road is kept: %.3f (road %.3f)", d.distance, road));

    // A road to the far station shortens its road leg, and that leg is cut on its own.
    for (int c = 240; c < 250; ++c)
        lay_road_edge(w, tile_at(w, body, c), k_east, 1);
    const centre_route rr = route_to_centre(w, t, p);
    check(rr.via_hub && rr.legs.size() == 3 && rr.legs[0].kind == centre_leg_kind::road
              && tiles_are(w, body, rr.legs[0].tiles, 250, 240) && rr.distance < r.distance,
          "C3", fmt("a road to the station: the first leg is road and shorter (%.3f < %.3f)", rr.distance, r.distance));
}

void c4_port()
{
    std::printf("\n-- C4: a port hub\n");
    world w;
    const entity_id body = make_row_body(w, 300);
    for (int c = 160; c <= 230; ++c)
        w.tiles.at(tile_at(w, body, c)).substrate = terrain_substrate::ocean;
    add_market(w, body, tile_at(w, body, 150));
    add_building(w, tile_at(w, body, 159), building_type::port);
    add_building(w, tile_at(w, body, 231), building_type::port);
    const entity_id t = tile_at(w, body, 240);

    const centre_hub_pricing p{};
    const centre_route r = route_to_centre(w, t, p);
    const logistics_path& sea = intra_body_leg_path(w, body, tile_at(w, body, 159), tile_at(w, body, 231), leg_domain::sea);
    const float sea_cost = sea.reachable ? sea.cost : -1.0f;
    const float hub = offroad(w, body, 150, 159) + sea_cost * p.sea_per_cost + p.port_transfer + offroad(w, body, 231, 240);
    check(sea_cost > 0.0f, "C4", fmt("the two ports are joined by sea (path cost %.3f)", sea_cost));
    check(r.via_hub && r.hub_kind == centre_leg_kind::sea && approx(r.distance, hub), "C4",
          fmt("the port route is taken: %.3f (want %.3f, road %.3f)", r.distance, hub, r.road_distance));
    const bool shape = r.legs.size() == 3 && r.legs[0].kind == centre_leg_kind::off_road
                    && tiles_are(w, body, r.legs[0].tiles, 240, 231) && r.legs[1].kind == centre_leg_kind::sea
                    && r.legs[1].hub_from == tile_at(w, body, 231) && r.legs[1].hub_to == tile_at(w, body, 159)
                    && !r.legs[1].tiles.empty() && r.legs[1].tiles.front() == tile_at(w, body, 231)
                    && r.legs[1].tiles.back() == tile_at(w, body, 159)
                    && r.legs[2].kind == centre_leg_kind::off_road && tiles_are(w, body, r.legs[2].tiles, 159, 150);
    check(shape, "C4", "legs: off-road 240..231, sea 231..159 (port to port), off-road 159..150");

    centre_hub_pricing dear = p;
    dear.port_transfer = 1.0e5f;
    const centre_route d = route_to_centre(w, t, dear);
    check(!d.via_hub && approx(d.distance, d.road_distance), "C4",
          fmt("priced dearer, the walk is kept: %.3f (road %.3f)", d.distance, d.road_distance));
}

void c5_c6_c7()
{
    std::printf("\n-- C5/C6/C7: owning centre, trades, determinism\n");
    world w;
    const entity_id body = make_row_body(w, 200);
    const entity_id m1 = add_market(w, body, tile_at(w, body, 40));
    const entity_id m2 = add_market(w, body, tile_at(w, body, 120));
    // A road out of m2 toward m1, so the border is not the midpoint.
    for (int c = 70; c < 120; ++c)
        lay_road_edge(w, tile_at(w, body, c), k_east, 3);
    const centre_route_field f1 = build_centre_route_field(w, tile_at(w, body, 40));
    const centre_route_field f2 = build_centre_route_field(w, tile_at(w, body, 120));
    int agree = 0, argmin = 0, moved = 0;
    for (int c = 0; c < 200; ++c)
    {
        const entity_id t = tile_at(w, body, c);
        const entity_id mft = market_for_tile(w, t);
        const centre_route r = route_to_centre(w, t);
        if (r.market == mft && r.centre_tile == w.markets.at(mft).centre_tile) ++agree;
        const float a = f1.road[static_cast<std::size_t>(c)], b = f2.road[static_cast<std::size_t>(c)];
        const entity_id pick = (a < b || (a == b && m1 < m2)) ? m1 : m2;
        if (pick == mft) ++argmin;
        if (mft == m2 && c < 80) ++moved;
        if (r.road_distance != (mft == m1 ? a : b)) argmin = -10000; // bit for bit
    }
    check(agree == 200, "C5", fmt("route_to_centre's market is market_for_tile's on %.0f / 200 tiles", agree));
    check(argmin == 200, "C5", fmt("the all-road distance IS the catchment cost: argmin agrees on %.0f / 200", argmin));
    check(moved > 0, "C5", fmt("the road pulls %.0f tiles west of the midpoint into m2", moved));

    const centre_route tr = route_between_centres(w, m1, m2);
    check(tr.reachable && tr.tile == tile_at(w, body, 40) && tr.market == m2
              && tr.distance == f2.road[40],
          "C6", fmt("a trade m1 -> m2 is m2's field at m1's centre: %.3f", tr.distance));

    const centre_route_field again = build_centre_route_field(w, tile_at(w, body, 120));
    bool same = again.road.size() == f2.road.size();
    for (std::size_t i = 0; same && i < again.road.size(); ++i)
        same = std::memcmp(&again.road[i], &f2.road[i], sizeof(float)) == 0 && again.road_prev[i] == f2.road_prev[i]
            && again.road_via[i] == f2.road_via[i];
    check(same, "C7", "two builds of one field agree bit for bit");
}

} // namespace

int main()
{
    std::printf("route_to_centre_fixture (BL-1842)\n");
    c1_c2();
    c3_rail();
    c4_port();
    c5_c6_c7();
    {
        std::printf("\n-- C8: the hub pricing is the convoy router's, as ratios to the land rate\n");
        const recipe_registry reg;
        const centre_hub_pricing p = centre_hub_pricing_from(reg);
        const float land = reg.logistics_cost(convoy_mode::land);
        check(approx(p.rail_per_step, reg.rail().cost_per_step / land)
                  && approx(p.rail_transfer, 2.0f * reg.rail().station_handling / land)
                  && approx(p.sea_per_cost, reg.logistics_cost(convoy_mode::sea) / land)
                  && approx(p.port_transfer, 2.0f * reg.port_handling() / land),
              "C8", fmt("rail %.4f/step + %.3f, sea %.4f/cost", p.rail_per_step, p.rail_transfer, p.sea_per_cost)
                        + fmt(" (port %.3f)", p.port_transfer));
    }
    std::printf("\n%d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
