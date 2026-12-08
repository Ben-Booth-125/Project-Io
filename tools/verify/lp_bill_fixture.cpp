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
//   B4  OFF-ROAD UNCOVERED. A tile past the road's end: its off-road leg is factor 1 while
//       the covered road leg is cut.
//   B5  HOSTILE HUB REFUSED. A rail route through a station held by a nation at war with
//       the route's owner is refused - the road walk is billed; at peace the hub is used.
//   B6  THE CHEAPER BILL. Where the hub route is longer in distance but cheaper once cut,
//       the bill takes it.
//   B7  TRADE = TILE. A trade's quote between two centres equals a building's quote on the
//       source centre's tile billed to the destination market.
//   B8  UNPAID IDLES (shipped seed 0). One economy step on two copies; on the second one
//       nation's purse is emptied first. Every billed building of that nation with a bill
//       owed is recorded unpaid (fraction 0, coverage 1) and produced nothing; on the first
//       copy the same buildings paid and the treasury fell by what was charged.
//   B9  TRADE PAYS THE BILL (shipped seed 0). price_trade_leg's cost on a same-body pair is
//       qty x haul weight x the bill, its transport part through the nation's modifiers.
//   B10 DETERMINISM. Two independent caches quote every billed building identically.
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
    std::printf("\n-- B4: the off-road leg is uncovered\n");
    world w;
    const entity_id body = make_row_body(w, 200);
    const entity_id m = add_market(w, body, tile_at(w, body, 100));
    road(w, body, 100, 110, 2);
    add_building(w, tile_at(w, body, 105), building_type::inland_logistics_hub);
    const lp_haul_quote q = quote(w, m, tile_at(w, body, 115));
    const float want = lp_bill_loading + lp_bill_rate * (offroad(w, body, 110, 115) + k_road5 / 1.5f);
    check(q.reachable && approx(q.per_weight, want), "B4",
          fmt("5 off-road steps at factor 1 plus the covered road at 1/1.5: %.5f (want %.5f)", q.per_weight, want));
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
        world b = out.w;
        if (float* p = purse_of(b, victim)) *p = 0.0f;
        const economy_report rb = run_economy_step(b, reg, /*spectating=*/true);
        int unpaid = 0, wrong = 0, produced = 0;
        for (const lp_building_row& r : rb.logistic_points.buildings)
        {
            if (r.owner != victim || !(r.need > 0.0f))
                continue;
            if (lp_bill_status_of(r) == lp_bill_status::unpaid) ++unpaid; else ++wrong;
            if (const auto it = rb.building_row.find(r.building); it != rb.building_row.end()
                && rb.buildings[it->second].output_quantity > 0.0f)
                ++produced;
        }
        check(unpaid > 0 && wrong == 0, "B8",
              fmt("purse emptied: %.0f buildings recorded unpaid, %.0f not", unpaid, wrong));
        check(produced == 0, "B8", fmt("and none of them produced (%.0f did)", produced));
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
            ++n;
            if (q1.reachable != q2.reachable || q1.per_weight != q2.per_weight)
                ++diff;
        }
        check(n > 0 && diff == 0, "B10", fmt("%.0f buildings quoted twice: %.0f differ", n, diff));
    }
    // B10: three economy steps on two copies of the start land on the same state hash.
    {
        world x = out.w, y = out.w;
        double step_ms = 0.0, quote_ms = 0.0;
        for (int t = 0; t < 3; ++t)
        {
            {
                // The bill pass's own cost, measured alone: a fresh cache, every building quoted.
                const auto q0 = std::chrono::steady_clock::now();
                lp_route_cache c;
                lp_route_cache_prepare(x, &reg, c);
                for (const auto& [bid, bc] : x.buildings)
                    if (lp_consumer(bc))
                        (void)lp_quote_tile(x, c, null_entity, market_for_tile(x, bc.tile), bc.tile, false);
                quote_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - q0).count();
            }
            const auto s0 = std::chrono::steady_clock::now();
            (void)run_economy_step(x, reg, /*spectating=*/true);
            step_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - s0).count();
            (void)run_economy_step(y, reg, /*spectating=*/true);
        }
        std::printf("  [info] TIMING per tick: economy step %.0f ms, of which the bill's quotes ~%.0f ms\n",
                    step_ms / 3.0, quote_ms / 3.0);
        const std::uint64_t hx = x.state_hash(3), hy = y.state_hash(3);
        check(hx == hy, "B10", fmt("three billed ticks twice: state hashes agree (%.0f)", static_cast<double>(hx % 1000000ull)));
    }
}

} // namespace

int main()
{
    b1_arithmetic();
    b2_b3_depots();
    b3_rail();
    b4_offroad();
    b5_hostile();
    b6_cheaper_bill();
    b7_trade_is_tile();
    lua_state lua;
    shipped_rows(lua);
    std::printf("\nlp_bill_fixture: %d pass, %d fail -- %s\n", g_pass, g_fail, g_fail == 0 ? "ALL PASS" : "FAILURES");
    return g_fail == 0 ? 0 : 1;
}
