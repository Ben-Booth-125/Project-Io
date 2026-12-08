#include "logistic_points.hpp"
#include "stance.hpp" // BL-1531: a friend's shore

#include "logistics.hpp"       // body_tile_grid, invalidate_logistics_caches
#include "market_clearing.hpp" // market_for_tile
#include "road_generation.hpp"  // lay_own_ground_join: the port link's road (Ben, 2026-10-25)
#include "river_generation.hpp" // BL-1340: hex_side_for_offset — a step prices the edge it crosses
#include "hex_neighbors.hpp"    // BL-1396: the sea walk crosses all six hex sides
#include "state_industry.hpp"  // state_gate_would_idle (the reading at the gate)
#include "placement_rules.hpp" // the stack cap a stacked hub respects (Ben, 2026-10-26)
#include "lp_bill.hpp"         // BL-1843: the seeding lays for the bill
#include "centre_route.hpp"    // BL-1843: a consumer's two routes, read once

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <cstdio>
#include <functional>
#include <map>
#include <queue>
#include <set>
#include <tuple>
#include <utility>

bool lp_source_network(building_type t, lp_network& out)
{
    switch (t)
    {
        case building_type::inland_logistics_hub: out = lp_network::road; return true;
        case building_type::railway_station:      out = lp_network::rail; return true;
        case building_type::port:                 out = lp_network::sea;  return true;
        default: return false;
    }
}

bool lp_source_running(const building_component& b)
{
    return b.ticks_remaining <= 0 && !b.decommissioned && !b.state_idle;
}

bool lp_consumer(const building_component& b)
{
    return (b.type == building_type::extraction_site || b.type == building_type::processing_facility)
        && b.ticks_remaining <= 0 && !b.decommissioned && !b.state_idle;
}

float lp_need(const building_component& b)
{
    if (!lp_consumer(b))
        return 0.0f;
    const float wt  = std::clamp(b.workforce_target / 100.0f, 0.0f, 2.0f);
    const float run = std::max(0.0f, b.workforce_assigned) * wt;
    // Ben, 2026-10-24: a mid-quarter completion needs points for its share of the
    // quarter only (PRODUCTION.md § Construction is measured in days).
    const float n   = lp_need_per_run * run * building_output_share(b);
    return std::isfinite(n) ? n : 0.0f;
}

float lp_reach(lp_network n, float d)
{
    const std::size_t i = static_cast<std::size_t>(n);
    if (!std::isfinite(d) || d < 0.0f)
        return 0.0f;
    if (lp_full_strength(n, d)) // BL-1360: with the float tolerance (lp_full_eps)
        return 1.0f;
    const float over = d - lp_full_reach[i];
    if (over >= lp_fade_length[i])
        return 0.0f;
    return 1.0f - over / lp_fade_length[i];
}

namespace {

/// Cost of stepping INTO @p tc on network @p n, having left @p from across its hex side
/// @p side; negative = impassable. BL-1340: the road rung is the EDGE's tier — the
/// crossing the step actually makes — not a property of either tile, so a step off the
/// network pays `lp_offnet_step` even between two tiles that each carry roads elsewhere.
float step_cost(const world& w, entity_id tile, const tile_component& tc, lp_network n,
                const tile_component& from, int side)
{
    const bool water = is_water(tc.substrate);
    switch (n)
    {
        case lp_network::road:
        {
            // Ben, 2026-10-24: THE NETWORK IS THE ROADS AND THE RAIL. A hub's points
            // travel only along a roaded edge; a step off the road is impassable, so
            // no point reaches a tile no road leads to. (NR-1050's off-network unit
            // supply is overturned, Ben 2026-10-28: a unit's supply is routed at its
            // tile like any request, so an army past its roads is unfed.)
            // A BRIDGE IS A ROAD (Ben, 2026-10-17: a road may span water): a roaded
            // edge onto a water tile carries points like any other, so a strait the
            // road crosses is no gap in the network; water no road crosses still is.
            (void)water;
            const std::uint8_t lvl = road_tier_on_side(from, side);
            return (lvl >= 1 && lvl <= 3) ? lp_road_step[lvl] : -1.0f;
        }
        case lp_network::rail:
            // BL-1360: never reached from lp_distance_field, which reads rail point to
            // point off the rail network; kept total so the switch stays exhaustive.
            if (water)
                return -1.0f;
            return w.rail_track.count(tile) != 0 ? 1.0f : lp_offnet_step;
        case lp_network::sea:
            // BL-1396: never reached from lp_distance_field, which walks sea over water
            // only (a step 1, a landing 1, no step inland); kept total for the switch.
            return water ? 1.0f : lp_offnet_step;
    }
    return -1.0f;
}

} // namespace

std::unordered_map<entity_id, float> lp_sea_walk(world& w, entity_id body,
                                                 const std::vector<entity_id>& seeds)
{
    const std::size_t si = static_cast<std::size_t>(lp_network::sea);
    return lp_sea_walk(w, body, seeds, lp_full_reach[si] + lp_fade_length[si]);
}

std::unordered_map<entity_id, float> lp_sea_walk(world& w, entity_id body,
                                                 const std::vector<entity_id>& seeds, float bound)
{
    // BL-1396 (Ben, 2026-10-21): A PORT'S POINTS CROSS WATER AND LAND ON THE SHORE. From
    // the seed tiles (a port's own tile, or a whole shore), the walk steps onto water,
    // crosses water a tile at a time and LANDS on the tiles beside it, every step costing
    // 1; a landing ends the walk, so the points reach the shores the water joins and no
    // further inland (a hub's ground), and land to land is never a sea step. ALL SIX HEX
    // SIDES (cold review): a port is placed against sea on any of its six sides
    // (placement_rules::is_coastal), so a four-way walk left a legal port with sea only
    // on a diagonal side reaching nothing. LAKES TOO (Ben, 2026-10-21, NR-1061: "Ports
    // should be able to cover lakes too"): the walk crosses any water (is_water), though
    // a port still STANDS only on a sea coast, as placement rules. Bounded at @p bound.
    //
    // Ben, 2026-10-25: NO LONGER A PORT'S FIELD - points ride the lanes (lp_lane_walk). This
    // walk survives as the MEASURE: the water distance within which two ports are laned
    // (road_generation.cpp, `lay_port_lanes`), and the reach generation's port link reads.
    std::unordered_map<entity_id, float> dist;
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end() || seeds.empty())
        return dist;
    const int gw = bit->second.grid_width, gh = bit->second.grid_height;
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    using item = std::pair<float, entity_id>;
    std::priority_queue<item, std::vector<item>, std::greater<item>> pq;
    std::vector<entity_id> sorted = seeds;
    std::sort(sorted.begin(), sorted.end());
    for (const entity_id s : sorted)
    {
        const auto tit = w.tiles.find(s);
        if (tit == w.tiles.end() || tit->second.body != body)
            continue;
        if (dist.emplace(s, 0.0f).second)
            pq.push({0.0f, s});
    }
    while (!pq.empty())
    {
        const auto [d, t] = pq.top();
        pq.pop();
        if (dist[t] < d)
            continue;
        const tile_component& tc = w.tiles.at(t);
        const bool here_sea = is_water(tc.substrate); // sea or lake (NR-1061)
        if (!here_sea && d > 0.0f)
            continue; // a landing: the walk ends on the coast
        for (int side = 0; side < 6; ++side)
        {
            const hex_neighbors::coord nb = hex_neighbors::neighbour(tc.grid_x, tc.grid_y, side);
            if (nb.gy < 0 || nb.gy >= gh)
                continue;
            const int nx = ((nb.gx % gw) + gw) % gw; // columns wrap
            const std::size_t ci = static_cast<std::size_t>(nb.gy) * static_cast<std::size_t>(gw)
                                 + static_cast<std::size_t>(nx);
            if (ci >= grid.size())
                continue;
            const entity_id nt = grid[ci];
            if (nt == null_entity)
                continue;
            if (!here_sea && !is_water(w.tiles.at(nt).substrate))
                continue; // land to land is no sea route (only a seed is land)
            const float nd = d + 1.0f;
            if (nd > bound)
                continue;
            const auto it = dist.find(nt);
            if (it == dist.end() || nd < it->second)
            {
                dist[nt] = nd;
                pq.push({nd, nt});
            }
        }
    }
    return dist;
}

std::unordered_map<entity_id, float> lp_lane_walk(world& w, entity_id body,
                                                  const std::vector<entity_id>& seeds)
{
    // POINTS RIDE THE LANES (Ben, 2026-10-25; LOGISTICS.md § One pool, "Points ride the
    // lanes", and § 4b, "Every port lays lanes"). The network is the roads and the rail
    // (Ben, 2026-10-24), and on the water the lane is the network: from the seed tiles (a
    // port's own tile) the walk steps onto a LANED sea tile beside it, along laned water a
    // tile at a time, and LANDS only on a tile holding a standing port beside the lane - the
    // coastal road that port stands on. Every step costs 1; a landing ends the walk. All six
    // hex sides, as a port is placed against sea on any of them and as the any-water walk
    // read them (BL-1396), so a lane's cardinal staircase is ridden at about its hex length.
    // A lane over a LAKE is ridden as a lane over the sea (Ben, 2026-10-25, NR-1061: ports
    // on a lake lay lanes over it). Open water no lane crosses, and a shore with no port,
    // carry nothing. Bounded at
    // the sea's full reach plus its fade.
    std::unordered_map<entity_id, float> dist;
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end() || seeds.empty())
        return dist;
    const int gw = bit->second.grid_width, gh = bit->second.grid_height;
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    const std::size_t si = static_cast<std::size_t>(lp_network::sea);
    const float bound = lp_full_reach[si] + lp_fade_length[si];
    // Where a lane may land: every standing port's tile on this body.
    std::set<entity_id> landings;
    for (const auto& [bid, b] : w.buildings)
    {
        (void)bid;
        if (b.type != building_type::port || b.ticks_remaining > 0 || b.decommissioned)
            continue;
        if (w.closed_ports.count(b.tile) != 0)
            continue; // BL-1530: a blockaded port takes no landing, and makes no points below
        const auto tit = w.tiles.find(b.tile);
        if (tit != w.tiles.end() && tit->second.body == body)
            landings.insert(b.tile);
    }
    using item = std::pair<float, entity_id>;
    std::priority_queue<item, std::vector<item>, std::greater<item>> pq;
    std::vector<entity_id> sorted = seeds;
    std::sort(sorted.begin(), sorted.end());
    for (const entity_id s : sorted)
    {
        const auto tit = w.tiles.find(s);
        if (tit == w.tiles.end() || tit->second.body != body)
            continue;
        if (dist.emplace(s, 0.0f).second)
            pq.push({0.0f, s});
    }
    while (!pq.empty())
    {
        const auto [d, t] = pq.top();
        pq.pop();
        if (dist[t] < d)
            continue;
        const tile_component& tc = w.tiles.at(t);
        const bool on_lane = is_water(tc.substrate);
        if (!on_lane && d > 0.0f)
            continue; // a landing: the walk ends on the port's coast
        for (int side = 0; side < 6; ++side)
        {
            const hex_neighbors::coord nb = hex_neighbors::neighbour(tc.grid_x, tc.grid_y, side);
            if (nb.gy < 0 || nb.gy >= gh)
                continue;
            const int nx = ((nb.gx % gw) + gw) % gw; // columns wrap
            const std::size_t ci = static_cast<std::size_t>(nb.gy) * static_cast<std::size_t>(gw)
                                 + static_cast<std::size_t>(nx);
            if (ci >= grid.size())
                continue;
            const entity_id nt = grid[ci];
            if (nt == null_entity)
                continue;
            const tile_component& ntc = w.tiles.at(nt);
            if (is_water(ntc.substrate))
            {
                if (ntc.lane_level == 0)
                    continue; // open water: no lane, no points
            }
            else if (!on_lane || landings.count(nt) == 0)
                continue; // land only from a lane, and only where a port stands
            const float nd = d + 1.0f;
            if (nd > bound)
                continue;
            const auto it = dist.find(nt);
            if (it == dist.end() || nd < it->second)
            {
                dist[nt] = nd;
                pq.push({nd, nt});
            }
        }
    }
    return dist;
}

namespace {

/// The road walk lp_distance_field and lp_road_steps share (BL-1468): 4-cardinal steps
/// over roaded edges at `step_cost`, columns wrapping, bounded at @p bound.
std::unordered_map<entity_id, float> cardinal_walk(world& w, entity_id body, lp_network n,
                                                   const std::vector<entity_id>& seeds,
                                                   float bound)
{
    std::unordered_map<entity_id, float> dist;
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end() || seeds.empty())
        return dist;
    const int gw = bit->second.grid_width, gh = bit->second.grid_height;
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    using item = std::pair<float, entity_id>;
    std::priority_queue<item, std::vector<item>, std::greater<item>> pq;
    std::vector<entity_id> sorted_seeds = seeds;
    std::sort(sorted_seeds.begin(), sorted_seeds.end());
    for (const entity_id s : sorted_seeds)
    {
        const auto tit = w.tiles.find(s);
        if (tit == w.tiles.end() || tit->second.body != body)
            continue;
        if (dist.emplace(s, 0.0f).second)
            pq.push({0.0f, s});
    }
    while (!pq.empty())
    {
        const auto [d, t] = pq.top();
        pq.pop();
        const auto dit = dist.find(t);
        if (dit != dist.end() && dit->second < d)
            continue;
        const tile_component& tc = w.tiles.at(t);
        const int x = tc.grid_x, y = tc.grid_y;
        const int cand[4] = {y > 0 ? (y - 1) * gw + x : -1, y * gw + (x + 1) % gw,
                             y + 1 < gh ? (y + 1) * gw + x : -1, y * gw + (x + gw - 1) % gw};
        // BL-1340: the hex side of each cardinal step, in the same order as `cand`
        // (N, E, S, W), read off the tile being LEFT — so the step prices the edge it
        // crosses. The two diagonal hex sides a 4-cardinal walk skips carry no road a
        // step can use, which is the geometry the river discount already lives with.
        const int step_dc[4] = {  0,  1,  0, -1 };
        const int step_dr[4] = { -1,  0,  1,  0 };
        for (int ci = 0; ci < 4; ++ci)
        {
            const int c = cand[ci];
            if (c < 0 || static_cast<std::size_t>(c) >= grid.size())
                continue;
            const entity_id nt = grid[static_cast<std::size_t>(c)];
            if (nt == null_entity)
                continue;
            const tile_component& ntc = w.tiles.at(nt);
            const int side = hex_side_for_offset(step_dc[ci], step_dr[ci], (y & 1) != 0);
            const float sc = step_cost(w, nt, ntc, n, tc, side);
            if (sc < 0.0f)
                continue;
            const float nd = d + sc;
            if (nd > bound)
                continue;
            const auto nit = dist.find(nt);
            if (nit == dist.end() || nd < nit->second)
            {
                dist[nt] = nd;
                pq.push({nd, nt});
            }
        }
    }
    return dist;
}

} // namespace

std::unordered_map<entity_id, float> lp_distance_field(world& w, entity_id body, lp_network n,
                                                       const std::vector<entity_id>& seeds)
{
    std::unordered_map<entity_id, float> dist;
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end() || seeds.empty())
        return dist;

    // BL-1360: RAIL IS POINT TO POINT (Ben, 2026-10-16: "Railways can reach 20 tiles,
    // but they only supply the exact tile they connect to"; LOGISTICS.md § One pool).
    // A station's points land on its own tile and on every OTHER STATION's tile the
    // line joins it to within reach - never on the country the track passes through,
    // which is the rule goods already obey (they board and leave only at stations,
    // § 4c). The distance is the line's own track steps, read off the one rail
    // network the router uses, so cut and idle track and unfunded stations carry
    // nothing here exactly as they carry no cargo.
    if (n == lp_network::rail)
    {
        const float rail_bound = lp_full_reach[static_cast<std::size_t>(n)]
                               + lp_fade_length[static_cast<std::size_t>(n)];
        const world::rail_network& net = body_rail_network(w, body);
        std::vector<entity_id> sorted = seeds;
        std::sort(sorted.begin(), sorted.end());
        for (const entity_id s : sorted)
        {
            const auto tit = w.tiles.find(s);
            if (tit == w.tiles.end() || tit->second.body != body)
                continue;
            dist[s] = 0.0f;
            // `stations` is sorted ascending (body_rail_network), so a binary search.
            const auto sit = std::lower_bound(net.stations.begin(), net.stations.end(), s);
            if (sit == net.stations.end() || *sit != s)
                continue; // a station joined to no line delivers to its own tile only
            const std::size_t i = static_cast<std::size_t>(sit - net.stations.begin());
            for (std::size_t j = 0; j < net.stations.size(); ++j)
            {
                const int steps = (i < net.steps.size() && j < net.steps[i].size())
                                  ? net.steps[i][j] : -1;
                if (j == i || steps < 0 || static_cast<float>(steps) > rail_bound)
                    continue;
                const auto [it, fresh] = dist.emplace(net.stations[j], static_cast<float>(steps));
                if (!fresh && static_cast<float>(steps) < it->second)
                    it->second = static_cast<float>(steps);
            }
        }
        return dist;
    }

    // Sea has its own walk, taken before this loop: along the lanes (Ben, 2026-10-25;
    // lp_lane_walk), which replaced BL-1396's any-water walk as a port's field.
    if (n == lp_network::sea)
        return lp_lane_walk(w, body, seeds);
    return cardinal_walk(w, body, n, seeds,
                         lp_full_reach[static_cast<std::size_t>(n)]
                             + lp_fade_length[static_cast<std::size_t>(n)]);
}

std::unordered_map<entity_id, float> lp_road_steps(world& w, entity_id body,
                                                   const std::vector<entity_id>& seeds)
{
    return cardinal_walk(w, body, lp_network::road, seeds,
                         std::numeric_limits<float>::infinity());
}

bool lp_share_rule_valid(const std::array<float, lp_class_count>& share)
{
    double sum = 0.0;
    for (const float s : share)
    {
        if (!std::isfinite(s) || s < 0.0f || s > 1.0f)
            return false;
        sum += s;
    }
    return std::fabs(sum - 1.0) <= 1e-4;
}

namespace {

struct resolver_input
{
    std::vector<entity_id>               ids;      ///< building ids ascending
    std::unordered_map<entity_id, entity_id> owner_of;
    std::map<entity_id, entity_id>       champion; ///< nation -> champion (memo)
};

entity_id host_nation(const world& w, entity_id tile)
{
    const auto it = w.tile_to_nation.find(tile);
    return it != w.tile_to_nation.end() ? it->second : null_entity;
}

void read_input(const world& w, resolver_input& in)
{
    in.ids.reserve(w.buildings.size());
    for (const auto& kv : w.buildings)
        in.ids.push_back(kv.first);
    std::sort(in.ids.begin(), in.ids.end());
    for (const entity_id owner : economic_owner_ids(w))
        if (const std::vector<entity_id>* a = assets_of(w, owner))
            for (const entity_id bid : *a)
                in.owner_of.emplace(bid, owner);
}

entity_id champion_memo(const world& w, resolver_input& in, entity_id nation)
{
    const auto it = in.champion.find(nation);
    if (it != in.champion.end())
        return it->second;
    // BL-1407: a major is the saved fact (no champion corporation exists).
    const entity_id c = is_major_nation(w, nation) ? nation : null_entity;
    in.champion.emplace(nation, c);
    return c;
}

using field_key = std::tuple<entity_id, int, entity_id>; // nation, network, body

} // namespace

// The routing helpers (defined with lp_route_to below), declared here because step 1
// of the resolver needs the chain to know which sources add to the pool.
namespace {
entity_id chain_anchor(const world& w, entity_id nation, entity_id body);
const std::set<entity_id>& memo_chain(world& w, lp_reach_memo& memo, entity_id nation,
                                      entity_id body, entity_id centre);
} // namespace

lp_tick resolve_logistic_points(world& w, const std::vector<lp_supply_claim>& supplies)
{
    lp_tick out;
    resolver_input in;
    read_input(w, in);

    // 1. Sources, ascending building id. Routing (step 2) reads each one on its own
    //    reach through the memo, so no per-network seed set is built here (BL-1356).
    //    ONLY A CONNECTED SOURCE ADDS TO THE POOL (Ben, 2026-10-21, NR-1057): a hub with
    //    no chain back to the capital makes points nobody can draw.
    lp_reach_memo memo;
    std::map<entity_id, lp_nation_row> rows;
    for (const entity_id bid : in.ids)
    {
        const building_component& b = w.buildings.at(bid);
        lp_network net;
        if (!lp_source_network(b.type, net) || !lp_source_running(b) || (b.type == building_type::port && w.closed_ports.count(b.tile) != 0))
            continue;
        const auto tit = w.tiles.find(b.tile);
        if (tit == w.tiles.end())
            continue;
        const entity_id nation = host_nation(w, b.tile);
        const std::size_t ni = static_cast<std::size_t>(net);
        // Ben 2026-10-14: a source makes points IN PROPORTION to the upkeep
        // goods it receives (half its stone, half its points), never zeroed
        // outright — the building's upkeep supply factor (BL-641), linear.
        const float made = lp_source_points[ni] * building_supply_scalar(b);
        bool linked = true;
        if (nation != null_entity)
        {
            const entity_id anchor = chain_anchor(w, nation, tit->second.body);
            linked = anchor == null_entity
                  || memo_chain(w, memo, nation, tit->second.body, anchor).count(bid) != 0;
        }
        out.sources.push_back({bid, b.tile, nation, net, made, linked});
        if (nation == null_entity)
            continue; // nobody's ground: adds to no pool
        if (!linked)
            continue; // off the chain: adds to no pool either
        lp_nation_row& r = rows[nation];
        r.nation = nation;
        r.made[ni] += made;
        ++r.sources[ni];
    }
    for (auto& [nid, r] : rows)
        r.pool = r.made[0] + r.made[1] + r.made[2];

    // 1b. A UNIT'S SUPPLY CLAIMS FIRST (BL-1445; LOGISTICS.md § How a tile's points get
    // to it, "A unit's supply draws on the pool, and claims first", NR-917 kept). The
    // requests arrive in ascending unit id. Each is PAID AT THE CLOSEST ROAD (BL-1456):
    // the unit's own tile when its network reaches it, else the nearest tile it reaches
    // within 8 steps over crossable land (`unit_supply_draw_tile`), and routed there
    // against its own nation's sources, exactly as a building's request is (step 2
    // below): its claim is need x cover, served while the pool lasts - so what
    // production claims against below is `pool - supply_granted`, not `pool`. A unit
    // with no nation, or more than 8 tiles from any tile its network reaches, is
    // granted nothing; a request of zero is fully granted (share 1000).
    for (const lp_supply_claim& c : supplies)
    {
        lp_supply_row sr;
        sr.unit   = c.unit;
        sr.nation = c.nation;
        sr.tile   = c.tile;
        sr.need   = c.need;
        if (c.need > 0.0f)
        {
            sr.share_permille = 0;
            const auto tit = w.tiles.find(c.tile);
            if (c.nation != null_entity && tit != w.tiles.end())
            {
                // The row is created if this nation has none yet: a nation with no
                // sources still ASKED, and `supply_claim` is the ledger of what was
                // asked. Its pool is 0, so the claim is granted nothing and production
                // sees exactly what it saw before.
                lp_nation_row& r = rows[c.nation];
                r.nation = c.nation;
                r.supply_claim += c.need;
                // BL-1456 (Ben, 2026-10-29; LOGISTICS.md § A unit draws off the road):
                // PAID AT THE CLOSEST ROAD. The unit's own tile when its network reaches
                // it; else the nearest tile it reaches within 8 steps over crossable
                // land, ties to the lowest id; else nothing - past its roads, unfed. The
                // request stays the quantity of its supplies, charged at that tile's cover.
                sr.paid_tile = unit_supply_draw_tile(w, memo, c.nation, c.tile,
                                                     lp_offroad_draw_steps, &sr.draw_steps);
                sr.cover = sr.paid_tile == null_entity
                    ? 0.0f
                    : lp_route_to(w, memo, c.nation, w.tiles.at(sr.paid_tile).body, sr.paid_tile).cover;
                const float claim = c.need * std::clamp(sr.cover, 0.0f, 1.0f);
                // `supply_granted` IS the running total, so what is left is the pool
                // minus it - no second accumulator to keep in step with it.
                const float left = std::max(0.0f, r.pool - r.supply_granted);
                sr.granted = std::min(claim, left);
                r.supply_granted += sr.granted;
                // Integer per-mille, truncated - with ONE relative tolerance
                // (`k_share_eps`, 1e-5 of the request), so float noise never costs a
                // per-mille: a quotient a hair under an exact per-mille (1.2 / 2.0 =
                // 0.59999996) reads as that per-mille, and a grant a hair under the
                // whole request (a summed cover of 0.9999999) reads as 1000, not 999
                // for ever.
                constexpr float k_share_eps = 1e-5f;
                const float ratio = std::clamp(sr.granted / c.need, 0.0f, 1.0f);
                sr.share_permille = ratio >= 1.0f - k_share_eps
                    ? 1000
                    : std::min(1000, static_cast<int>(std::floor((ratio + k_share_eps) * 1000.0f)));
                // BL-1463 (MILITARY.md § Recruits): the refill is granted in WHOLE
                // recruits at this share. The share's grant of the recruits' part is
                // trimmed to what the delivered recruits cost, so no point is drawn for
                // a fraction of a recruit nobody receives (a share of 990 on one missing
                // man delivers none and pays none). The supplies' part is untouched.
                if (c.recruits > 0)
                    sr.recruits_delivered = static_cast<int>(
                        static_cast<int64_t>(c.recruits) * sr.share_permille / 1000);
                if (c.recruits > 0 && c.lp_per_recruit > 0.0f)
                {
                    const float recruit_need = static_cast<float>(c.recruits) * c.lp_per_recruit;
                    const float granted_part = sr.granted * std::clamp(recruit_need / c.need, 0.0f, 1.0f);
                    const float paid_part    = static_cast<float>(sr.recruits_delivered) * c.lp_per_recruit;
                    const float excess       = std::max(0.0f, granted_part - paid_part);
                    sr.granted       = std::max(0.0f, sr.granted - excess);
                    r.supply_granted = std::max(0.0f, r.supply_granted - excess);
                }
            }
        }
        else
            sr.recruits_delivered = std::max(0, c.recruits); // a request of zero is granted whole
        out.supplies.push_back(sr);
        out.supply_share[sr.unit] = sr.share_permille;
    }

    // 2. Consumers: need, coverage (ROUTED, BL-1356), class. The memo is step 1's.
    // Each row's place in the queue: inside the falloff first, then by its nearest
    // qualifying source's distance, then by building id (LOGISTICS.md: "distance
    // orders the queue; it never raises the bill").
    struct queue_key { bool full; float norm; };
    std::vector<queue_key> qkeys;
    for (const entity_id bid : in.ids)
    {
        const building_component& b = w.buildings.at(bid);
        if (!lp_consumer(b))
            continue;
        // An unowned building never reaches the production pass (it walks the
        // owners' asset lists), so it claims nothing.
        const auto oit = in.owner_of.find(bid);
        if (oit == in.owner_of.end())
            continue;
        lp_building_row row;
        row.building = bid;
        row.owner  = oit->second;
        row.nation = host_nation(w, b.tile);
        row.need   = lp_need(b);
        const auto tit = w.tiles.find(b.tile);
        if (row.nation != null_entity && tit != w.tiles.end())
        {
            // BL-1405 (LOGISTICS.md § Logistic Points, "One pool"; Ben, 2026-10-23):
            // ONE CLASS. After the fold every building on a nation's ground is the
            // nation's, so its pool serves its own buildings as one queue - the
            // state / champion / other split has no subject. Every claim is `state`.
            row.cls = lp_class::state;
            // BL-1522: a rig on shelf sea is routed at its port (null: none in reach,
            // unsupplied); every other building at its own tile.
            const entity_id at = lp_request_tile(w, row.nation, b.tile, b.type, b.target_resource, &memo);
            const lp_route route = at == null_entity
                ? lp_route{}
                : lp_route_to(w, memo, row.nation, tit->second.body, at);
            row.coverage = route.cover;
            qkeys.push_back({route.full, route.norm});
            lp_nation_row& r = rows[row.nation];
            r.nation = row.nation;
            r.claim[static_cast<std::size_t>(row.cls)] += row.need * row.coverage;
        }
        else
            qkeys.push_back({false, 0.0f});
        out.buildings.push_back(row);
    }

    // 3. Grants per nation. `plenty` marks a pool that covers every claim on it, so
    //    step 4 hands those requests their claim EXACTLY rather than what is left of
    //    a float sum drained in another order (cold review). BL-1405: the share rule
    //    retired, so `nation_component::lp_shares` is NOT read and `rule_set` is
    //    always false - one class, one queue.
    std::map<entity_id, std::array<bool, lp_class_count>> plenty;
    for (auto& [nid, r] : rows)
    {
        std::array<bool, lp_class_count> g{};
        r.rule_set = false;
        const float total = r.claim[0] + r.claim[1] + r.claim[2];
        // BL-1445: what the units' supply left. A nation row created by a CONSUMER
        // (no sources, so no row at 1b) has pool 0 and granted 0, so this is 0 for
        // it exactly as `pool` was before supply joined.
        const float avail = std::max(0.0f, r.pool - r.supply_granted);
        const float f = total > 0.0f ? std::min(1.0f, avail / total) : 0.0f;
        g.fill(avail >= total);
        for (std::size_t k = 0; k < lp_class_count; ++k)
            r.granted[k] = r.claim[k] * f;
        plenty[nid] = g;
    }
    // 4. SERVE IN QUEUE ORDER (BL-1356). Each nation's grant per class is what step 3
    // settled; it is handed out request by request in queue order, each request
    // taking its routed claim (need x coverage) whole while the class has points left.
    // Where points are plenty this is exactly the pro-rata answer (every claim met);
    // where they are short, the near requests are met and the far ones wait, rather
    // than every building getting the same thin share. A far building's claim is never
    // larger than a near one's: distance orders the queue and never raises the bill.
    std::vector<std::size_t> order(out.buildings.size());
    for (std::size_t i = 0; i < order.size(); ++i)
        order[i] = i;
    std::sort(order.begin(), order.end(), [&](std::size_t x, std::size_t y) {
        const lp_building_row& a = out.buildings[x];
        const lp_building_row& b = out.buildings[y];
        if (a.nation != b.nation) return a.nation < b.nation;
        if (qkeys[x].full != qkeys[y].full) return qkeys[x].full; // inside the falloff first
        if (qkeys[x].norm != qkeys[y].norm) return qkeys[x].norm < qkeys[y].norm;
        return a.building < b.building;
    });
    // ONE QUEUE (BL-1405): the mechanical share is "in proportion to need" only while
    // points suffice, and a queue when they do not.
    std::map<entity_id, float> left;
    for (const auto& [nid, r] : rows)
        left[nid] = r.granted[0] + r.granted[1] + r.granted[2];
    for (const std::size_t i : order)
    {
        lp_building_row& row = out.buildings[i];
        if (row.nation != null_entity && row.need > 0.0f)
        {
            float& pot  = left[row.nation];
            const float claim = row.need * row.coverage;
            const float give  = plenty[row.nation][0] ? claim : std::max(0.0f, std::min(claim, pot));
            pot -= give;
            row.granted  = give;
            row.fraction = std::clamp(give / row.need, 0.0f, 1.0f);
        }
    }
    // The nation rows report what the queue actually handed each class - with no rule
    // that is no longer the pro-rata split step 3 computed, and a ledger that showed
    // the split while the buildings got the queue would be two answers to one question.
    for (auto& [nid, r] : rows)
        r.granted.fill(0.0f);
    for (const lp_building_row& row : out.buildings)
    {
        out.fraction[row.building] = row.fraction;
        if (row.nation != null_entity)
            rows[row.nation].granted[static_cast<std::size_t>(row.cls)] += row.granted;
    }
    // BL-1361: what a shipment may draw is the pool less the supply grant and
    // production's (LOGISTICS.md: supply, production, trade) - one pot (BL-1405).
    for (auto& [nid, r] : rows)
    {
        const float avail = std::max(0.0f, r.pool - r.supply_granted);
        const float total = std::max(0.0f, avail - (r.granted[0] + r.granted[1] + r.granted[2]));
        r.left.fill(0.0f);
        r.left[0] = total;
    }
    // BL-1361: every market's anchor - its centre tile, routed as any request is, so a
    // shipment's share is capped by the cover there. Read here, with this tick's memo,
    // so the trade pass never re-floods a source field per shipment.
    for (const auto& [mid, mc] : w.markets)
    {
        lp_trade_anchor a;
        const auto tit = w.tiles.find(mc.centre_tile);
        if (tit != w.tiles.end())
        {
            a.nation = host_nation(w, mc.centre_tile);
            if (a.nation != null_entity)
                a.cover = lp_route_to(w, memo, a.nation, tit->second.body, mc.centre_tile).cover;
        }
        out.trade_anchors[mid] = a;
    }
    out.resolved = true;
    out.nations.reserve(rows.size());
    for (auto& [nid, r] : rows)
        out.nations.push_back(r);
    return out;
}

// BL-1361: a shipment draws points again (LOGISTICS.md § How a tile's points get to it,
// Ben 2026-10-16) - by cargo quantity, at the anchor it leaves, from what production left.
namespace {

/// The index in `t.nations` of the row an anchor draws on, or -1 when the anchor has
/// no nation or the nation made no pool this tick.
std::ptrdiff_t anchor_row(const lp_tick& t, const lp_trade_anchor& a)
{
    if (a.nation == null_entity)
        return -1;
    // `nations` is ascending nation id (the resolver's own std::map order).
    const auto it = std::lower_bound(t.nations.begin(), t.nations.end(), a.nation,
                                     [](const lp_nation_row& r, entity_id n) { return r.nation < n; });
    return (it != t.nations.end() && it->nation == a.nation) ? (it - t.nations.begin()) : -1;
}

/// The pot a trader draws from at a nation: BL-1405, the one pot, whoever trades -
/// the same single class the production queue serves its buildings in.
std::size_t trader_pot(const world&, const lp_nation_row&, entity_id)
{
    return static_cast<std::size_t>(lp_class::state);
}

} // namespace

float lp_trade_admit(const world& w, const lp_tick& t, entity_id trader, entity_id market,
                     float units, float points_per_unit)
{
    if (!std::isfinite(units) || !(units > 0.0f))
        return 0.0f;
    if (!std::isfinite(points_per_unit) || !(points_per_unit > 0.0f))
        points_per_unit = 1.0f;
    const auto ait = t.trade_anchors.find(market);
    if (ait == t.trade_anchors.end() || !(ait->second.cover > 0.0f))
        return 0.0f;
    const std::ptrdiff_t i = anchor_row(t, ait->second);
    if (i < 0)
        return 0.0f;
    const lp_nation_row& r = t.nations[static_cast<std::size_t>(i)];
    const float pot   = r.left[trader_pot(w, r, trader)];
    const float share = units * std::min(1.0f, ait->second.cover);
    const float admit = std::min(share, pot / points_per_unit); // the units the pot pays for
    // The retired cap's crumb rule (BL-1186 E1): an anchor's last crumbs do not make a
    // convoy - nothing below one unit unless the cargo's covered share is itself
    // smaller (cold review: the uncovered cargo refused every sub-unit cargo at a
    // cover below 1, however full the pot).
    return (admit + 1e-6f >= std::min(share, 1.0f)) ? std::max(0.0f, admit) : 0.0f;
}

void lp_trade_draw(const world& w, lp_tick& t, entity_id trader, entity_id market, float units,
                   float points_per_unit)
{
    if (!std::isfinite(units) || !(units > 0.0f))
        return;
    if (!std::isfinite(points_per_unit) || !(points_per_unit > 0.0f))
        points_per_unit = 1.0f;
    const float points = units * points_per_unit;
    const auto ait = t.trade_anchors.find(market);
    if (ait == t.trade_anchors.end())
        return;
    const std::ptrdiff_t i = anchor_row(t, ait->second);
    if (i < 0)
        return;
    lp_nation_row& r = t.nations[static_cast<std::size_t>(i)];
    float& pot = r.left[trader_pot(w, r, trader)];
    pot = std::max(0.0f, pot - points);
    r.trade_drawn += points;
}

float lp_trade_left(const lp_tick& t, entity_id market)
{
    const auto ait = t.trade_anchors.find(market);
    if (ait == t.trade_anchors.end() || !(ait->second.cover > 0.0f))
        return 0.0f;
    const std::ptrdiff_t i = anchor_row(t, ait->second);
    if (i < 0)
        return 0.0f;
    const lp_nation_row& r = t.nations[static_cast<std::size_t>(i)];
    return r.left[0] + r.left[1] + r.left[2];
}

// BL-1356 (LOGISTICS.md § How a tile's points get to it; the four mechanism rules,
// Ben 2026-10-20; the capital as anchor, 2026-10-21). Routing reads INDIVIDUAL
// sources: each is tested on its own reach, so a hub with no chain back to its
// nation's capital supplies nothing, and the coverage a tile gets is the qualifying reaches taken nearest first
// and summed - the fade caps each source's share and the next one tops it up.
namespace {

/// What a nation's chain is anchored to on @p body (Ben, 2026-10-21: "Logistics
/// should centre on the capital for all"): its capital tile, when it stands on this
/// body. Null when the nation has none here - nothing to be connected back to, so
/// every source passes the test on that ground.
entity_id chain_anchor(const world& w, entity_id nation, entity_id body)
{
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end() || nit->second.capital_tile == null_entity)
        return null_entity;
    const auto tit = w.tiles.find(nit->second.capital_tile);
    if (tit == w.tiles.end() || tit->second.body != body)
        return offworld_base_capital(w, nation, body); // BL-1601: a base is its capital there
    return nit->second.capital_tile;
}

/// BL-1531 (MILITARY.md § Sea, landings): a sea source's lane lands no points on land a nation
/// hostile to @p nation holds, either way declared. A landed army must take the port, and one it
/// occupies reads as its own. Hostility alone: a world with no hostile pair cannot move here.
bool lane_barred(const world& w, entity_id nation, const lp_source_ref& s, entity_id tile)
{
    if (s.network != lp_network::sea || tile == s.tile)
        return false;
    const entity_id holder = w.tile_controller(tile);
    return holder != null_entity && holder != nation
        && (is_hostile(w, nation, holder) || is_hostile(w, holder, nation));
}

const std::vector<lp_source_ref>& memo_sources(world& w, lp_reach_memo& memo, entity_id nation,
                                               entity_id body)
{
    const auto key = std::make_pair(nation, body);
    auto it = memo.sources.find(key);
    if (it != memo.sources.end())
        return it->second;
    std::vector<lp_source_ref> list;
    for (const auto& [bid, b] : w.buildings)
    {
        lp_network net;
        if (!lp_source_network(b.type, net) || !lp_source_running(b) || (b.type == building_type::port && w.closed_ports.count(b.tile) != 0))
            continue;
        const auto st = w.tiles.find(b.tile);
        const auto sn = w.tile_to_nation.find(b.tile);
        if (st != w.tiles.end() && st->second.body == body && sn != w.tile_to_nation.end()
            && sn->second == nation)
            list.push_back({bid, b.tile, net});
    }
    // Ascending building id, so nothing downstream depends on the map's walk order.
    std::sort(list.begin(), list.end(),
              [](const lp_source_ref& x, const lp_source_ref& y) { return x.building < y.building; });
    return memo.sources.emplace(key, std::move(list)).first->second;
}

const std::unordered_map<entity_id, float>& memo_field(world& w, lp_reach_memo& memo,
                                                       const lp_source_ref& s, entity_id body)
{
    // BL-1396: a port's field is the world's cached sea field from its tile - returned by
    // reference, read at once by every caller and held across no world mutation. Along
    // the lanes (Ben, 2026-10-25: lp_lane_walk).
    if (s.network == lp_network::sea)
    {
        auto ct = w.lp_sea_fields.find(s.tile);
        if (ct == w.lp_sea_fields.end())
            ct = w.lp_sea_fields.emplace(s.tile, lp_lane_walk(w, body, {s.tile})).first;
        return ct->second;
    }
    auto it = memo.fields.find(s.building);
    if (it == memo.fields.end())
        it = memo.fields.emplace(s.building, lp_distance_field(w, body, s.network, {s.tile})).first;
    return it->second;
}

/// THE CHAIN (Ben, 2026-10-20, after the direct rule measured G1 96.0 -> 71.2): the
/// sources connected to @p centre are those whose own reach touches the centre, and
/// then, repeatedly, those whose reach touches the tile of one already connected,
/// until nothing more joins. A monotone closure, so its result is the same whatever
/// order the sources are visited in.
const std::set<entity_id>& memo_chain(world& w, lp_reach_memo& memo, entity_id nation,
                                      entity_id body, entity_id centre)
{
    const auto key = std::make_tuple(nation, body, centre);
    auto it = memo.connected.find(key);
    if (it != memo.connected.end())
        return it->second;
    const std::vector<lp_source_ref>& list = memo_sources(w, memo, nation, body);
    std::set<entity_id> in;
    std::vector<entity_id> anchors{centre};
    std::vector<const lp_source_ref*> joined; // the connected sources, for the reverse test
    // A LINK COUNTS EITHER WAY (Ben, 2026-10-21, NR-1058): @p s joins when its own reach
    // touches an anchor (the capital or a connected source's tile), OR a connected
    // source's reach touches s's tile - so a station a connected road hub covers is on
    // the chain, though a station's own field holds only other stations.
    const auto touches = [&](const lp_source_ref& s) {
        const auto& f = memo_field(w, memo, s, body);
        for (const entity_id a : anchors)
        {
            const auto dit = f.find(a);
            if (dit != f.end() && lp_reach(s.network, dit->second) > 0.0f)
                return true;
        }
        for (const lp_source_ref* j : joined)
        {
            const auto& fj = memo_field(w, memo, *j, body);
            const auto dit = fj.find(s.tile);
            if (dit != fj.end() && lp_reach(j->network, dit->second) > 0.0f)
                return true;
        }
        return false;
    };
    for (bool grew = true; grew;)
    {
        grew = false;
        for (const lp_source_ref& s : list)
        {
            if (in.count(s.building) != 0 || !touches(s))
                continue;
            in.insert(s.building);
            anchors.push_back(s.tile);
            joined.push_back(&s);
            grew = true;
        }
    }
    return memo.connected.emplace(key, std::move(in)).first->second;
}

/// Whether @p s is connected to @p centre. A market with no centre tile (the
/// single-market body's unanchored case) has nothing to be connected back to, so
/// every source passes there.
bool memo_connected(world& w, lp_reach_memo& memo, entity_id nation, const lp_source_ref& s,
                    entity_id body, entity_id centre)
{
    if (centre == null_entity)
        return true;
    return memo_chain(w, memo, nation, body, centre).count(s.building) != 0;
}

/// One qualifying source for a tile's request, as routing ranks it.
struct route_cand { float norm; entity_id building; float reach; lp_network net; float dist; };

/// THE QUALIFYING SOURCES for @p tile, nearest first (a tie to the lower building id):
/// every running source of @p nation on @p body whose own reach touches the tile and
/// that is connected to the capital, save a lane barred from a hostile port (`lane_barred`). The one ranking `lp_route_to` routes on and
/// `lp_route_flow` reads back, so the two cannot disagree about which sources carry a
/// request. @p blocked is set when a source reached the tile but has no chain back.
std::vector<route_cand> route_cands(world& w, lp_reach_memo& memo, entity_id nation,
                                    entity_id body, entity_id tile, bool& blocked)
{
    // The chain's anchor is the nation's CAPITAL, whatever market the tile clears in.
    const entity_id centre = chain_anchor(w, nation, body);
    std::vector<route_cand> cands;
    for (const lp_source_ref& s : memo_sources(w, memo, nation, body))
    {
        const auto& f = memo_field(w, memo, s, body);
        const auto dit = f.find(tile);
        if (dit == f.end())
            continue;
        const float r = lp_reach(s.network, dit->second);
        if (!(r > 0.0f))
            continue;
        if (lane_barred(w, nation, s, tile))
            continue;
        if (!memo_connected(w, memo, nation, s, body, centre))
        {
            blocked = true;
            continue;
        }
        cands.push_back({dit->second / lp_full_reach[static_cast<std::size_t>(s.network)],
                         s.building, r, s.network, dit->second});
    }
    // Nearest first; a tie in distance goes to the lower building id, never to order.
    std::sort(cands.begin(), cands.end(), [](const route_cand& x, const route_cand& y) {
        return x.norm != y.norm ? x.norm < y.norm : x.building < y.building;
    });
    return cands;
}

} // namespace

lp_route lp_route_to(world& w, lp_reach_memo& memo, entity_id nation, entity_id body,
                     entity_id tile)
{
    lp_route out;
    if (nation == null_entity || tile == null_entity)
        return out;
    const std::vector<route_cand> cands = route_cands(w, memo, nation, body, tile, out.blocked);
    if (cands.empty())
        return out; // `blocked` survives: the card names why a near hub gives nothing
    float sum = 0.0f;
    for (const route_cand& k : cands)
    {
        sum += k.reach;
        ++out.used;
        if (sum >= 1.0f)
            break; // covered: the further sources are not drawn on
    }
    out.cover    = std::min(1.0f, sum);
    out.reached  = true;
    out.full     = cands.front().reach >= 1.0f;
    out.norm     = cands.front().norm;
    out.network  = cands.front().net;
    out.distance = cands.front().dist;
    return out;
}

entity_id unit_supply_draw_tile(world& w, const std::function<bool(entity_id)>& reached,
                                entity_id unit_tile, int max_steps, int* steps_out)
{
    if (steps_out != nullptr)
        *steps_out = -1;
    const auto here = w.tiles.find(unit_tile);
    if (here == w.tiles.end())
        return null_entity;
    const entity_id body = here->second.body;
    // On the network: the request is the road's own.
    if (reached(unit_tile))
    {
        if (steps_out != nullptr)
            *steps_out = 0;
        return unit_tile;
    }
    // Breadth-first, ONE LAYER AT A TIME, bounded at @p max_steps. A layer is walked in
    // the order it was found, each tile's sides in index order; the visited set is a
    // lookup only, never iterated, so nothing here depends on hash layout. The winner
    // is the LOWEST id among the first layer holding a reached tile - not the first
    // found - so the tie rule is the doc's, not the walk's.
    std::set<entity_id>    seen{unit_tile};
    std::vector<entity_id> layer{unit_tile}, next;
    for (int step = 1; step <= max_steps && !layer.empty(); ++step)
    {
        next.clear();
        for (const entity_id cur : layer)
        {
            const int row = w.tiles.at(cur).grid_y;
            for (int side = 0; side < 6; ++side)
            {
                if (!road_side_is_crossable(side, row))
                    continue; // the four sides every cost walk crosses
                const entity_id nb = road_edge_neighbour(w, cur, side);
                if (nb == null_entity || seen.count(nb) != 0)
                    continue;
                const auto nit = w.tiles.find(nb);
                if (nit == w.tiles.end() || nit->second.body != body
                    || is_water(nit->second.substrate))
                    continue; // crossable LAND only: a water gap is no step
                seen.insert(nb);
                next.push_back(nb);
            }
        }
        entity_id best = null_entity;
        for (const entity_id t : next)
            if ((best == null_entity || t < best) && reached(t))
                best = t;
        if (best != null_entity)
        {
            if (steps_out != nullptr)
                *steps_out = step;
            return best;
        }
        layer.swap(next);
    }
    return null_entity; // past its roads
}

entity_id unit_supply_draw_tile(world& w, lp_reach_memo& memo, entity_id nation,
                                entity_id unit_tile, int max_steps, int* steps_out)
{
    if (steps_out != nullptr)
        *steps_out = -1;
    const auto here = w.tiles.find(unit_tile);
    if (nation == null_entity || here == w.tiles.end())
        return null_entity;
    const entity_id body = here->second.body;
    return unit_supply_draw_tile(
        w, [&](entity_id t) { return lp_route_to(w, memo, nation, body, t).reached; },
        unit_tile, max_steps, steps_out);
}

std::unordered_set<entity_id> lp_reached_tiles(world& w, lp_reach_memo& memo, entity_id nation,
                                               entity_id body)
{
    // `route_cands`' qualifying test, turned inside out: a tile is reached when some
    // source of the nation has it in its field with reach > 0 AND is connected to the
    // capital. Sources walked in ascending id (memo_sources); the set is lookup only.
    std::unordered_set<entity_id> out;
    if (nation == null_entity)
        return out;
    const entity_id centre = chain_anchor(w, nation, body);
    for (const lp_source_ref& s : memo_sources(w, memo, nation, body))
    {
        if (!memo_connected(w, memo, nation, s, body, centre))
            continue;
        for (const auto& [tile, d] : memo_field(w, memo, s, body))
            if (lp_reach(s.network, d) > 0.0f && !lane_barred(w, nation, s, tile))
                out.insert(tile);
    }
    return out;
}

entity_id unit_supply_draw_tile(world& w, entity_id nation, entity_id unit_tile, int max_steps,
                                int* steps_out)
{
    lp_reach_memo memo;
    return unit_supply_draw_tile(w, memo, nation, unit_tile, max_steps, steps_out);
}

entity_id rig_supply_port_tile(world& w, entity_id nation, entity_id rig_tile, int* steps_out,
                               lp_reach_memo* memo)
{
    // BL-1522 (Ben, 2026-11-10; LOGISTICS.md § Logistic Points, "A rig is supplied through
    // its own port"). Ports are the only gateway: a rig's request is paid at the nearest
    // standing port of its own nation within `lp_rig_port_reach` water tiles, and routed
    // there exactly as that port tile's own request would be.
    if (steps_out != nullptr)
        *steps_out = -1;
    const auto here = w.tiles.find(rig_tile);
    if (nation == null_entity || here == w.tiles.end() || !is_coastal_water(here->second.substrate))
        return null_entity;
    // The nation's standing ports, by tile. An existence set: the walk below decides.
    // Read once per memo where one is handed in (the lens asks of every shelf tile).
    std::set<entity_id> local;
    std::set<entity_id>* slot = &local;
    bool read = false;
    if (memo != nullptr)
    {
        const auto [it, fresh] = memo->rig_ports.try_emplace(nation);
        slot = &it->second;
        read = !fresh;
    }
    if (!read)
        for (const auto& [bid, b] : w.buildings)
        {
            (void)bid;
            if (b.type != building_type::port || b.ticks_remaining > 0 || b.decommissioned
                || w.closed_ports.count(b.tile) != 0)
                continue;
            const auto hn = w.tile_to_nation.find(b.tile);
            if (hn != w.tile_to_nation.end() && hn->second == nation)
                slot->insert(b.tile);
        }
    const std::set<entity_id>& ports = *slot;
    if (ports.empty())
        return null_entity;
    // The any-water walk from the rig (six sides, a landing on the shore ending it),
    // bounded at the reach; every step 1, so a distance is a whole count of tiles.
    const std::unordered_map<entity_id, float> dist =
        lp_sea_walk(w, here->second.body, {rig_tile}, static_cast<float>(lp_rig_port_reach));
    entity_id best = null_entity;
    float     best_d = 0.0f;
    for (const entity_id p : ports) // ascending tile id: the first at the least distance wins
    {
        const auto it = dist.find(p);
        if (it == dist.end())
            continue;
        if (best == null_entity || it->second < best_d)
        {
            best   = p;
            best_d = it->second;
        }
    }
    if (best != null_entity && steps_out != nullptr)
        *steps_out = static_cast<int>(std::lround(best_d));
    return best;
}

entity_id lp_request_tile(world& w, entity_id nation, entity_id tile, building_type type,
                          resource_type target, lp_reach_memo* memo)
{
    const auto tit = w.tiles.find(tile);
    if (tit != w.tiles.end() && placement_rules::is_offshore_rig(tit->second.substrate, type, target))
        return rig_supply_port_tile(w, nation, tile, nullptr, memo);
    return tile;
}

entity_id lp_site_request_tile(world& w, entity_id nation, entity_id tile, lp_reach_memo* memo)
{
    return lp_request_tile(w, nation, tile, building_type::extraction_site,
                           resource_type::petroleum, memo);
}

namespace {

/// Steps from @p target over @p nation's own dry ground (4-neighbour, columns wrap) -
/// what a chain is steered by. A grid distance steered it across water or round the
/// wrap toward ground it could never reach; a walk over the ground a hub may stand on
/// cannot. A tile it does not reach is not a step closer.
std::unordered_map<entity_id, int> own_ground_steps(world& w, entity_id nation, entity_id body,
                                                    entity_id target)
{
    std::unordered_map<entity_id, int> dist;
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end())
        return dist;
    const int gw = bit->second.grid_width, gh = bit->second.grid_height;
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    std::vector<entity_id> q{target};
    dist[target] = 0;
    for (std::size_t head = 0; head < q.size(); ++head)
    {
        const entity_id cur = q[head];
        const tile_component& tc = w.tiles.at(cur);
        const int x = tc.grid_x, y = tc.grid_y;
        const int cand[4] = {y > 0 ? (y - 1) * gw + x : -1, y * gw + (x + 1) % gw,
                             y + 1 < gh ? (y + 1) * gw + x : -1, y * gw + (x + gw - 1) % gw};
        for (const int cc : cand)
        {
            if (cc < 0 || static_cast<std::size_t>(cc) >= grid.size())
                continue;
            const entity_id nt = grid[static_cast<std::size_t>(cc)];
            const auto nn = w.tile_to_nation.find(nt);
            if (nt == null_entity || dist.count(nt) != 0 || nn == w.tile_to_nation.end()
                || nn->second != nation || is_water(w.tiles.at(nt).substrate))
                continue;
            dist[nt] = dist[cur] + 1;
            q.push_back(nt);
        }
    }
    return dist;
}

} // namespace

lp_chain_plan lp_plan_chain(world& w, lp_reach_memo& memo, entity_id nation, entity_id body,
                            entity_id target, const std::function<bool(entity_id)>& may_place,
                            int max_hubs)
{
    lp_chain_plan out;
    if (nation == null_entity || target == null_entity)
        return out;
    const lp_route now = lp_route_to(w, memo, nation, body, target);
    if (now.cover >= 1.0f)
    {
        out.reachable = true; // covered as it stands
        return out;
    }
    const entity_id anchor = chain_anchor(w, nation, body);
    if (anchor == null_entity)
    {
        // Nothing to be connected back to: any hub passes, so one on the target covers it.
        if (may_place(target))
        {
            out.reachable = true;
            out.tiles.push_back(target);
        }
        return out;
    }

    std::vector<entity_id> anchors{anchor};
    const std::set<entity_id>& chain = memo_chain(w, memo, nation, body, anchor);
    for (const lp_source_ref& sr : memo_sources(w, memo, nation, body))
        if (chain.count(sr.building) != 0)
            anchors.push_back(sr.tile);
    const auto fc    = lp_distance_field(w, body, lp_network::road, {target});
    const auto steps = own_ground_steps(w, nation, body, target);
    std::set<entity_id> planned;
    float extra = 0.0f; // the planned hubs' reach at the target, on top of what routes now
    int last_gap = std::numeric_limits<int>::max();
    for (int n = 0; n < max_hubs; ++n)
    {
        if (now.cover + extra >= 1.0f)
        {
            out.reachable = true;
            return out;
        }
        const auto fz = lp_distance_field(w, body, lp_network::road, anchors);
        const auto free_tile = [&](entity_id t) { return planned.count(t) == 0 && may_place(t); };

        // (a) one hub that carries the target at full strength AND touches the chain
        entity_id best = null_entity;
        float best_z = 0.0f;
        for (const auto& [t2, dc] : fc)
        {
            if (!lp_full_strength(lp_network::road, dc))
                continue;
            const auto zt = fz.find(t2);
            if (zt == fz.end() || !(lp_reach(lp_network::road, zt->second) > 0.0f) || !free_tile(t2))
                continue;
            if (best == null_entity || zt->second < best_z || (zt->second == best_z && t2 < best))
            {
                best   = t2;
                best_z = zt->second;
            }
        }
        if (best != null_entity)
        {
            out.tiles.push_back(best);
            out.reachable = true;
            return out;
        }

        // (b) extend the chain: the tile it touches nearest the target by the walk
        //     (further out first on a tie, then the lower tile id)
        entity_id ext = null_entity;
        int ext_gap = 0;
        float ext_z = 0.0f;
        for (const auto& [t2, dz] : fz)
        {
            if (!(lp_reach(lp_network::road, dz) > 0.0f) || !free_tile(t2))
                continue;
            const auto st = steps.find(t2);
            if (st == steps.end())
                continue;
            const int gap = st->second;
            if (ext == null_entity || gap < ext_gap || (gap == ext_gap && dz > ext_z)
                || (gap == ext_gap && dz == ext_z && t2 < ext))
            {
                ext     = t2;
                ext_gap = gap;
                ext_z   = dz;
            }
        }
        if (ext == null_entity || ext_gap >= last_gap)
            return out; // the chain cannot get closer: unreachable, and nothing is kept
        last_gap = ext_gap;
        out.tiles.push_back(ext);
        planned.insert(ext);
        anchors.push_back(ext);
        if (const auto it = fc.find(ext); it != fc.end())
            extra += lp_reach(lp_network::road, it->second);
    }
    out.tiles.clear(); // ran out of hubs before covering it: not reachable within the bound
    return out;
}

float lp_coverage_at(world& w, lp_reach_memo& memo, entity_id tile, lp_coverage_why* why)
{
    if (why != nullptr)
        *why = {};
    const auto tit = w.tiles.find(tile);
    const auto nit = w.tile_to_nation.find(tile);
    if (tit == w.tiles.end() || nit == w.tile_to_nation.end())
        return 0.0f;
    // BL-1522: the only building that stands on shelf sea is a rig, and a rig is
    // routed at its own nation's port within reach (lp_site_request_tile, the
    // resolver's rule) - so that is the cover a building standing here would get. No
    // port in reach: 0, unreached, and the why says so.
    const entity_id at = lp_site_request_tile(w, nit->second, tile, &memo);
    if (at == null_entity)
    {
        if (why != nullptr)
            why->no_port = true;
        return 0.0f;
    }
    const lp_route r = lp_route_to(w, memo, nit->second, tit->second.body, at);
    if (why != nullptr)
        *why = { r.reached, r.network, r.distance, r.used, r.blocked };
    return r.cover;
}

float lp_points_reaching(world& w, lp_reach_memo& memo, const lp_tick& t, entity_id tile,
                         int* sources_out)
{
    if (sources_out != nullptr)
        *sources_out = 0;
    const auto tit = w.tiles.find(tile);
    const auto nit = w.tile_to_nation.find(tile);
    if (tit == w.tiles.end() || nit == w.tile_to_nation.end())
        return 0.0f;
    const entity_id nation = nit->second;
    const entity_id body   = tit->second.body;
    const entity_id centre = chain_anchor(w, nation, body);
    // BL-1522: a shelf tile reads the points reaching its supplying port, the tile its
    // rig is routed at (lp_site_request_tile) - none with no own port in reach.
    const entity_id at = lp_site_request_tile(w, nation, tile, &memo);
    if (at == null_entity)
        return 0.0f;
    float sum = 0.0f;
    int   n   = 0;
    // Ascending building id (memo_sources' order), so the float sum is replay-exact.
    for (const lp_source_ref& s : memo_sources(w, memo, nation, body))
    {
        const auto& f   = memo_field(w, memo, s, body);
        const auto  dit = f.find(at);
        if (dit == f.end())
            continue;
        const float r = lp_reach(s.network, dit->second);
        if (!(r > 0.0f) || !memo_connected(w, memo, nation, s, body, centre))
            continue;
        // `t.sources` is ascending building id: a binary search, not a walk.
        const auto sit = std::lower_bound(
            t.sources.begin(), t.sources.end(), s.building,
            [](const lp_source_row& row, entity_id id) { return row.building < id; });
        if (sit == t.sources.end() || sit->building != s.building)
            continue; // not in this tick's resolve: it made nothing this tick
        sum += r * sit->made;
        ++n;
    }
    if (sources_out != nullptr)
        *sources_out = n;
    return sum;
}

namespace {

/// The tiles of the cheapest walk from @p from back to the seed of @p s's own field,
/// @p from first and the seed last - RECONSTRUCTED, not recorded: the resolver keeps
/// only each tile's distance, so the walk is read back off that field by stepping, at
/// every tile, to the 4-cardinal neighbour the Dijkstra in `lp_distance_field` relaxed
/// it from - the neighbour P with dist(P) + step_cost(P -> here) equal to dist(here),
/// the same float sum the walk made (a 1e-4 tolerance as a fallback), the lowest tile
/// id where two qualify. A rail field is point to point, so for it the ends alone. A SEA
/// field rides the lanes (Ben, 2026-10-25), so its walk is read back the same way over the
/// six hex sides `lp_lane_walk` steps on - every step 1, the predecessor a lane tile or the
/// port itself - and the routed flow lies on the LANE TILES between the two ports.
std::vector<entity_id> field_walk_back(world& w, entity_id body, const lp_source_ref& s,
                                       const std::unordered_map<entity_id, float>& f,
                                       entity_id from)
{
    std::vector<entity_id> out;
    out.push_back(from);
    if (from == s.tile)
        return out;
    if (s.network == lp_network::rail)
    {
        out.push_back(s.tile);
        return out;
    }
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end())
        return out;
    const int gw = bit->second.grid_width, gh = bit->second.grid_height;
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    if (s.network == lp_network::sea)
    {
        entity_id cur = from;
        for (int guard = 0; guard < 4096; ++guard)
        {
            const auto cit = f.find(cur);
            if (cit == f.end() || !(cit->second > 0.0f))
                break; // the port (distance 0), or a tile the field never held
            const tile_component& tc = w.tiles.at(cur);
            entity_id best = null_entity;
            for (int side = 0; side < 6; ++side)
            {
                const hex_neighbors::coord nb = hex_neighbors::neighbour(tc.grid_x, tc.grid_y, side);
                if (nb.gy < 0 || nb.gy >= gh)
                    continue;
                const std::size_t pi = static_cast<std::size_t>(nb.gy) * static_cast<std::size_t>(gw)
                                     + static_cast<std::size_t>(((nb.gx % gw) + gw) % gw);
                if (pi >= grid.size() || grid[pi] == null_entity)
                    continue;
                const entity_id p = grid[pi];
                const auto pit = f.find(p);
                if (pit == f.end() || pit->second + 1.0f != cit->second)
                    continue;
                // A predecessor is laned water or the port itself: a landing never steps on.
                if (!is_water(w.tiles.at(p).substrate) && pit->second > 0.0f)
                    continue;
                if (best == null_entity || p < best)
                    best = p;
            }
            if (best == null_entity)
                break;
            out.push_back(best);
            cur = best;
        }
        return out;
    }
    const int step_dc[4] = {  0,  1,  0, -1 };
    const int step_dr[4] = { -1,  0,  1,  0 };
    entity_id cur = from;
    for (int guard = 0; guard < 4096; ++guard)
    {
        const auto cit = f.find(cur);
        if (cit == f.end() || !(cit->second > 0.0f))
            break; // the seed (distance 0), or a tile the field never held
        const tile_component& tc = w.tiles.at(cur);
        entity_id best = null_entity, near = null_entity;
        for (int k = 0; k < 4; ++k)
        {
            // P stepped INTO `cur` by (dc, dr), so P sits at cur - (dc, dr).
            const int py = tc.grid_y - step_dr[k];
            if (py < 0 || py >= gh)
                continue;
            const int px = ((tc.grid_x - step_dc[k]) % gw + gw) % gw; // columns wrap
            const std::size_t pi = static_cast<std::size_t>(py) * static_cast<std::size_t>(gw)
                                 + static_cast<std::size_t>(px);
            if (pi >= grid.size() || grid[pi] == null_entity)
                continue;
            const entity_id p = grid[pi];
            const auto pit = f.find(p);
            if (pit == f.end() || !(pit->second < cit->second))
                continue;
            const tile_component& ptc = w.tiles.at(p);
            const int side = hex_side_for_offset(step_dc[k], step_dr[k], (py & 1) != 0);
            const float sc = step_cost(w, cur, tc, s.network, ptc, side);
            if (sc < 0.0f)
                continue;
            const float d = pit->second + sc;
            if (d == cit->second && (best == null_entity || p < best))
                best = p;
            else if (std::fabs(d - cit->second) <= 1e-4f && (near == null_entity || p < near))
                near = p;
        }
        const entity_id next = best != null_entity ? best : near;
        if (next == null_entity)
            break;
        out.push_back(next);
        cur = next;
    }
    return out;
}

} // namespace

std::unordered_map<entity_id, lp_flow> lp_route_flow(world& w, lp_reach_memo& memo,
                                                     const lp_tick& t, entity_id nation,
                                                     entity_id body)
{
    std::unordered_map<entity_id, lp_flow> flow;
    if (nation == null_entity || body == null_entity)
        return flow;
    const entity_id centre = chain_anchor(w, nation, body);
    const std::vector<lp_source_ref>& list = memo_sources(w, memo, nation, body);

    // 1. THE CHAIN AS A TREE. `memo_chain` keeps only WHICH sources are connected; the
    // link each joined by is recovered here by repeating its closure exactly - the same
    // rounds, the same ascending order, the same two tests in the same order - and
    // recording the first link that admitted each source: its own reach touching the
    // capital or a joined source's tile (the walk back along ITS field), else a joined
    // source's reach touching its tile (the walk back along THAT source's field). A
    // source's path to the capital is that link's tiles plus its parent's path.
    std::map<entity_id, std::vector<std::pair<entity_id, entity_id>>> to_root; // source -> (tile, walk source), sorted unique
    if (centre != null_entity)
    {
        std::vector<entity_id> anchor_tiles{centre};
        std::vector<entity_id> anchor_owner{null_entity}; // null = the capital itself
        std::vector<const lp_source_ref*> joined;
        std::set<entity_id> in;
        for (bool grew = true; grew;)
        {
            grew = false;
            for (const lp_source_ref& s : list)
            {
                if (in.count(s.building) != 0)
                    continue;
                std::vector<entity_id> walk;
                entity_id parent = null_entity, owner = null_entity;
                bool linked = false;
                const auto& f = memo_field(w, memo, s, body);
                for (std::size_t a = 0; a < anchor_tiles.size() && !linked; ++a)
                {
                    const auto dit = f.find(anchor_tiles[a]);
                    if (dit != f.end() && lp_reach(s.network, dit->second) > 0.0f)
                    {
                        walk   = field_walk_back(w, body, s, f, anchor_tiles[a]);
                        parent = anchor_owner[a];
                        owner  = s.building;
                        linked = true;
                    }
                }
                for (std::size_t j = 0; j < joined.size() && !linked; ++j)
                {
                    const auto& fj = memo_field(w, memo, *joined[j], body);
                    const auto dit = fj.find(s.tile);
                    if (dit != fj.end() && lp_reach(joined[j]->network, dit->second) > 0.0f)
                    {
                        walk   = field_walk_back(w, body, *joined[j], fj, s.tile);
                        parent = joined[j]->building;
                        owner  = joined[j]->building;
                        linked = true;
                    }
                }
                if (!linked)
                    continue;
                // Each tile of the link is tagged with the source whose FIELD the walk
                // ran down - the source whose points are carried along that link.
                std::vector<std::pair<entity_id, entity_id>> hop;
                hop.reserve(walk.size());
                for (const entity_id tile : walk)
                    hop.push_back({tile, owner});
                if (parent != null_entity)
                {
                    const auto pit = to_root.find(parent);
                    if (pit != to_root.end())
                        hop.insert(hop.end(), pit->second.begin(), pit->second.end());
                }
                std::sort(hop.begin(), hop.end());
                hop.erase(std::unique(hop.begin(), hop.end()), hop.end());
                to_root[s.building] = std::move(hop);
                in.insert(s.building);
                anchor_tiles.push_back(s.tile);
                anchor_owner.push_back(s.building);
                joined.push_back(&s);
                grew = true;
            }
        }
    }
    const auto source_ref = [&](entity_id building) -> const lp_source_ref* {
        const auto it = std::lower_bound(list.begin(), list.end(), building,
            [](const lp_source_ref& r, entity_id id) { return r.building < id; });
        return (it != list.end() && it->building == building) ? &*it : nullptr;
    };
    // STACKED SOURCES ARE ONE NODE (Ben, 2026-10-26: "multiple levels of logistics
    // hubs"). Several sources of one network on one tile share one field, so routing's
    // nearest-first tie hands every request to the lowest id and its siblings would carry
    // nothing here although each adds its points to the pool. Wherever a walk carries a
    // source's points, its connected same-tile, same-network siblings' points pass too.
    std::map<entity_id, std::vector<entity_id>> siblings; // source -> co-tile sources (itself included)
    // A SOURCE DELIVERS WHERE IT STANDS (Ben, 2026-10-26): a connected source's points are
    // available on its own tile at full reach, whether or not a request's nearest-first
    // route happened to pick it - the capital's own hub counted nothing at the capital
    // while every request near it routed to a nearer source. tile -> connected sources.
    std::map<entity_id, std::vector<entity_id>> on_tile;
    {
        std::map<std::pair<entity_id, int>, std::vector<entity_id>> node;
        for (const lp_source_ref& s : list) // ascending building id
        {
            if (centre != null_entity && memo_chain(w, memo, nation, body, centre).count(s.building) == 0)
                continue; // off the chain: carries nothing anywhere
            node[{s.tile, static_cast<int>(s.network)}].push_back(s.building);
            on_tile[s.tile].push_back(s.building);
        }
        for (const auto& [key, ids] : node)
            if (ids.size() > 1)
                for (const entity_id b : ids)
                    siblings[b] = ids;
    }
    const auto tag = [&](std::vector<entity_id>& out_owners, entity_id src) {
        const auto sit = siblings.find(src);
        if (sit == siblings.end())
            out_owners.push_back(src);
        else
            out_owners.insert(out_owners.end(), sit->second.begin(), sit->second.end());
    };

    // 2. EVERY REQUEST, ALONG ITS ROUTE. Each producing building on this nation's ground
    // here is routed exactly as the resolver routed it (`route_cands`, nearest first,
    // topped up until covered); each source it drew on carries its share of the request
    // - its reach there, the last one cut to what covers it - and the same share of
    // what the building was GRANTED. That share is laid on every tile from the building
    // back to the source, and on along the source's chain to the capital, each tile
    // once per share. A building no source qualifies for lays its request on its own
    // tile, with nothing granted. Every walk a share used also records, per tile, the
    // source whose field it ran down - the sources whose points pass through there.
    std::unordered_map<entity_id, std::vector<entity_id>> owners; // tile -> walk sources
    std::vector<std::pair<entity_id, entity_id>> walk;             // (tile, source)
    std::vector<entity_id> tiles;
    for (const lp_building_row& br : t.buildings) // ascending building id
    {
        if (br.nation != nation || !(br.need > 0.0f))
            continue;
        const auto bit = w.buildings.find(br.building);
        if (bit == w.buildings.end())
            continue;
        const auto tit = w.tiles.find(bit->second.tile);
        if (tit == w.tiles.end() || tit->second.body != body)
            continue;
        // BL-1522: a rig on shelf sea is routed at its supplying port tile, the resolver's
        // and lp_coverage_at's one rule (lp_request_tile), so the lens agrees with cover. A
        // rig with no own port in reach lays its request on its own tile, unreached.
        const entity_id routed = lp_request_tile(w, nation, bit->second.tile, bit->second.type,
                                                 bit->second.target_resource, &memo);
        if (routed == null_entity)
        {
            flow[bit->second.tile].requested += br.need;
            continue;
        }
        const entity_id home = routed;
        bool blocked = false;
        const std::vector<route_cand> cands = route_cands(w, memo, nation, body, home, blocked);
        float cover = 0.0f;
        std::vector<std::pair<const route_cand*, float>> carried; // source, its share of cover
        for (const route_cand& k : cands)
        {
            const float take = std::min(k.reach, 1.0f - cover);
            carried.push_back({&k, take});
            cover += take;
            if (cover >= 1.0f)
                break;
        }
        if (carried.empty() || !(cover > 0.0f))
        {
            flow[home].requested += br.need;
            continue;
        }
        for (const auto& [k, take] : carried)
        {
            const lp_source_ref* s = source_ref(k->building);
            if (s == nullptr)
                continue;
            const float share = take / cover;
            walk.clear();
            for (const entity_id tile :
                 field_walk_back(w, body, *s, memo_field(w, memo, *s, body), home))
                walk.push_back({tile, s->building});
            const auto rit = to_root.find(s->building);
            if (rit != to_root.end())
                walk.insert(walk.end(), rit->second.begin(), rit->second.end());
            tiles.clear();
            for (const auto& [tile, src] : walk)
            {
                tiles.push_back(tile);
                tag(owners[tile], src);
            }
            std::sort(tiles.begin(), tiles.end());
            tiles.erase(std::unique(tiles.begin(), tiles.end()), tiles.end());
            for (const entity_id tile : tiles)
            {
                lp_flow& fl = flow[tile];
                fl.requested += br.need * share;
                fl.granted   += br.granted * share;
            }
        }
    }

    // 3. WHAT THE CHAIN COULD DELIVER THERE. Each source whose walk crosses a tile is
    // counted ONCE at that tile, however many requests' walks brought it: the points it
    // made this tick x its reach at the tile (its own field there). Summed in ascending
    // source id, so the float sum is replay-exact.
    for (auto& [tile, srcs] : owners)
    {
        if (const auto ot = on_tile.find(tile); ot != on_tile.end())
            srcs.insert(srcs.end(), ot->second.begin(), ot->second.end());
        std::sort(srcs.begin(), srcs.end());
        srcs.erase(std::unique(srcs.begin(), srcs.end()), srcs.end());
        float avail = 0.0f;
        for (const entity_id b : srcs)
        {
            const lp_source_ref* s = source_ref(b);
            if (s == nullptr)
                continue;
            const auto sit = std::lower_bound(
                t.sources.begin(), t.sources.end(), b,
                [](const lp_source_row& row, entity_id id) { return row.building < id; });
            if (sit == t.sources.end() || sit->building != b)
                continue;
            const auto& f = memo_field(w, memo, *s, body);
            const auto dit = f.find(tile);
            if (dit == f.end())
                continue;
            avail += sit->made * lp_reach(s->network, dit->second);
        }
        flow[tile].available = avail;
    }
    return flow;
}

// ---------------------------------------------------------------------------
// Generation
// ---------------------------------------------------------------------------

bool unit_tile_within_draw(world& w, entity_id nation, entity_id tile,
                           const std::function<bool(entity_id)>& has_cover)
{
    // THE CLAIM'S OWN WALK (BL-1456, merged with BL-1452): garrison placement and the
    // seeding's garrison step ask exactly what a unit's supply claim answers - is a tile
    // the caller's network reaches within the draw - so the two can never disagree.
    // @p has_cover is the caller's "reached" (a mid-seeding caller reads its live memo).
    (void)nation; // the caller's has_cover is already that nation's reach
    return unit_supply_draw_tile(w, has_cover, tile, lp_offroad_draw_steps) != null_entity;
}

lp_seed_report seed_logistics_sources(world& w, const recipe_registry* reg)
{
    lp_seed_report rep;
    // EVERY PORT LAYS LANES (Ben, 2026-10-25; LOGISTICS.md § 4b): every port standing at
    // the fold is joined to every other within fifty water tiles before any reach is read,
    // since a port's points ride the lanes. Ascending id, pairs (lo, hi).
    {
        const port_lane_stats ls = lay_all_port_lanes(w);
        rep.port_lanes_laid  += ls.laid;
        rep.port_lane_tiles  += ls.tiles_added;
        rep.port_lanes_unreachable += ls.unreachable;
    }
    constexpr int   k_max_hubs    = 4000; // a bound, never reached on a shipped world

    resolver_input in;
    read_input(w, in);

    // The tiles that already hold a running hub, so none is stacked on one.
    std::set<entity_id> hub_tiles;
    for (const entity_id bid : in.ids)
    {
        const building_component& b = w.buildings.at(bid);
        lp_network net;
        if (!lp_source_network(b.type, net) || !lp_source_running(b))
            continue;
        const auto tit = w.tiles.find(b.tile);
        const entity_id nation = host_nation(w, b.tile);
        if (tit == w.tiles.end() || nation == null_entity)
            continue;
        if (net == lp_network::road)
            hub_tiles.insert(b.tile);
    }
    // BL-1500 (PRODUCTION.md, Ben 2026-11-05: generation obeys the cap with no exemptions):
    // what stands on each tile as the seeding starts, kept current as it lays sources. A
    // lookup only, never iterated, so its layout decides nothing; a count kept rather than
    // walked, because `placeable` is asked once per tile of a field per chain step.
    std::unordered_map<entity_id, int> stack_used;
    for (const entity_id bid : in.ids)
    {
        const building_component& b = w.buildings.at(bid);
        if (b.type != building_type::extraction_site)
            ++stack_used[b.tile];
    }
    const auto has_stack_room = [&](entity_id t) {
        const tile_component& tc = w.tiles.at(t);
        const auto it = stack_used.find(t);
        return (it != stack_used.end() ? it->second : 0)
            < placement_rules::non_extraction_stack_cap(tc.substrate, tc.cover);
    };
    // BL-1356: coverage is ROUTED - the same rule the resolver serves by, so a hub
    // generation places counts only where the economy will let it deliver.
    lp_reach_memo memo;
    const auto coverage_of = [&](entity_id nation, entity_id body, entity_id tile) {
        return lp_route_to(w, memo, nation, body, tile).cover;
    };
    std::set<entity_id> refused_sources; // the tiles a source was refused on for want of room
    const auto place_source = [&](entity_id nation, entity_id tile, entity_id consumer_owner,
                                  building_type type) {
        entity_id owner = null_entity;
        if (champion_memo(w, in, nation) != null_entity)
            owner = nation; // a major: state industry
        else
            owner = consumer_owner;
        if (owner == null_entity)
            return false;
        if (!has_stack_room(tile))
        {
            // Sources, not attempts: a full tile is asked for again by each later consumer.
            refused_sources.insert(tile);
            rep.sources_refused_cap = static_cast<int>(refused_sources.size());
            return false;
        }
        const entity_id bid = w.create_entity();
        building_component bc;
        bc.tile               = tile;
        bc.type               = type;
        bc.workforce_assigned = 0.0f; // zero staff, as every network node
        bc.workforce_target   = default_workforce_target(type); // full (Ben, 2026-10-26)
        bc.ticks_remaining    = 0;    // stands complete, as every generated holding
        w.buildings[bid]  = bc;
        w.stockpiles[bid] = stockpile_component{};
        if (const auto nit = w.nations.find(owner); nit != w.nations.end())
            nit->second.state_assets.push_back(bid);
        else
            return false;
        const entity_id body = w.tiles.at(tile).body;
        memo.sources.erase({nation, body}); // the new source joins the list; old fields stand
        memo.connected.clear();             // and may extend a chain
        hub_tiles.insert(tile);             // no second network node on this tile
        ++stack_used[tile];                 // and one slot of the tile's cap taken
        if (type == building_type::port)
        {
            // A port the seeding lands lays its lanes as it stands (Ben, 2026-10-25): a
            // bridge's two ports are joined by one. The lanes moved traversal cost, so the
            // world's caches went with them (lay_port_lanes); the memo's road fields stand.
            const port_lane_stats ls = lay_port_lanes(w, bid);
            rep.port_lanes_laid  += ls.laid;
            rep.port_lane_tiles  += ls.tiles_added;
            rep.port_lanes_unreachable += ls.unreachable;
            ++rep.ports_placed;
        }
        else
            ++rep.hubs_placed;
        return true;
    };
    const auto place_hub = [&](entity_id nation, entity_id tile, entity_id consumer_owner) {
        return place_source(nation, tile, consumer_owner, building_type::inland_logistics_hub);
    };

    // THE POOL CHAIN (BL-1356) - laid now only toward a GARRISON POST (step 1b below), whose
    //    unit draw still reads the pool. A post is reached BY A HUB CONNECTED TO ITS CAPITAL (the
    //    chain, Ben 2026-10-20; the capital as its anchor, 2026-10-21).
    //    Hubs are laid OUTWARD along the chain: where a tile exists that both carries
    //    the consumer at full strength and touches the chain (the capital, or a
    //    connected source's tile), one hub there covers it; otherwise a hub stands on
    //    the chain's edge nearest the consumer, joining the chain and carrying it
    //    closer, and the search repeats. A road step costs the edge it crosses, the same
    //    both ways, so a field FROM the chain reads whether a hub at X would touch it.
    //    Every choice takes the least key with a tile-id tie-break: order-independent.
    const auto placeable = [&](entity_id t, entity_id nation) {
        return host_nation(w, t) == nation && hub_tiles.count(t) == 0
            && !is_water(w.tiles.at(t).substrate) && has_stack_room(t);
    };
    // Steps from @p target over the nation's own dry ground (4-neighbour, columns wrap):
    // what the chain is steered by. A grid distance steered it across water or round the
    // wrap toward ground it could never reach (the bridge fixture caught it); a walk over
    // the ground a hub may stand on cannot. A tile it does not reach is not a step closer.
    const auto own_steps = [&](entity_id nation, entity_id body, entity_id target) {
        std::unordered_map<entity_id, int> dist;
        const auto bit = w.bodies.find(body);
        if (bit == w.bodies.end())
            return dist;
        const int gw = bit->second.grid_width, gh = bit->second.grid_height;
        const std::vector<entity_id>& grid = body_tile_grid(w, body);
        std::vector<entity_id> q{target};
        dist[target] = 0;
        for (std::size_t head = 0; head < q.size(); ++head)
        {
            const entity_id cur = q[head];
            const tile_component& tc = w.tiles.at(cur);
            const int x = tc.grid_x, y = tc.grid_y;
            const int cand[4] = {y > 0 ? (y - 1) * gw + x : -1, y * gw + (x + 1) % gw,
                                 y + 1 < gh ? (y + 1) * gw + x : -1, y * gw + (x + gw - 1) % gw};
            for (const int cc : cand)
            {
                if (cc < 0 || static_cast<std::size_t>(cc) >= grid.size())
                    continue;
                const entity_id nt = grid[static_cast<std::size_t>(cc)];
                if (nt == null_entity || dist.count(nt) != 0 || host_nation(w, nt) != nation
                    || is_water(w.tiles.at(nt).substrate))
                    continue;
                dist[nt] = dist[cur] + 1;
                q.push_back(nt);
            }
        }
        return dist;
    };
    constexpr int k_chain_steps = 64; // a bound on hubs laid for one consumer
    // The capital's own-ground region per (nation, body): every dry tile of the nation
    // a 4-neighbour walk reaches from the capital without leaving its ground. Read only
    // to say whether a garrison post stands on ground cut off from it (step 1b).
    std::map<std::pair<entity_id, entity_id>, std::set<entity_id>> home_region;
    const auto region_of = [&](entity_id nation, entity_id body, entity_id capital)
        -> const std::set<entity_id>& {
        const auto key = std::make_pair(nation, body);
        auto it = home_region.find(key);
        if (it != home_region.end())
            return it->second;
        std::set<entity_id> seen;
        const auto bit = w.bodies.find(body);
        if (bit != w.bodies.end())
        {
            const int gw = bit->second.grid_width, gh = bit->second.grid_height;
            const std::vector<entity_id>& grid = body_tile_grid(w, body);
            std::vector<entity_id> q{capital};
            seen.insert(capital);
            for (std::size_t head = 0; head < q.size(); ++head)
            {
                const tile_component& tc = w.tiles.at(q[head]);
                const int x = tc.grid_x, y = tc.grid_y;
                const int cand[4] = {y > 0 ? (y - 1) * gw + x : -1, y * gw + (x + 1) % gw,
                                     y + 1 < gh ? (y + 1) * gw + x : -1, y * gw + (x + gw - 1) % gw};
                for (const int cc : cand)
                {
                    if (cc < 0 || static_cast<std::size_t>(cc) >= grid.size())
                        continue;
                    const entity_id nt = grid[static_cast<std::size_t>(cc)];
                    if (nt == null_entity || seen.count(nt) != 0 || host_nation(w, nt) != nation
                        || is_water(w.tiles.at(nt).substrate))
                        continue;
                    seen.insert(nt);
                    q.push_back(nt);
                }
            }
        }
        return home_region.emplace(key, std::move(seen)).first->second;
    };
    // The road chain laid outward to one consumer (step 1 below; re-run after a bridge).
    // @p avoid: a tile the chain must not take - the shore tile a bridge's port needs.
    // @p done: when given, the chain stops as soon as it holds (a garrison post needs
    // only the draw, BL-1452), instead of at the tile's full cover.
    const auto lay_chain = [&](entity_id nation, entity_id body, entity_id ct, entity_id tile,
                               entity_id owner, entity_id avoid = null_entity,
                               const std::function<bool()>* done = nullptr) -> bool {
        const auto fc = lp_distance_field(w, body, lp_network::road, {tile});
        const auto steps = own_steps(nation, body, tile);
        int last_gap = std::numeric_limits<int>::max();
        // BL-1468: the ROAD steer, taken once the own-ground steer stalls (below).
        bool by_road = false;
        std::unordered_map<entity_id, float> road_steps;
        float last_road = std::numeric_limits<float>::infinity();
        bool covered = false;
        for (int step = 0; step < k_chain_steps && rep.hubs_placed < k_max_hubs; ++step)
        {
            if (done != nullptr ? (*done)() : coverage_of(nation, body, tile) >= 1.0f)
            {
                covered = true;
                break;
            }
            std::vector<entity_id> anchors{ct};
            const std::set<entity_id>& chain = memo_chain(w, memo, nation, body, ct);
            for (const lp_source_ref& sr : memo_sources(w, memo, nation, body))
                if (chain.count(sr.building) != 0)
                    anchors.push_back(sr.tile);
            const auto fz = lp_distance_field(w, body, lp_network::road, anchors);

            // (a) One hub that carries the consumer at full strength AND touches the chain.
            entity_id best = null_entity;
            float best_z = 0.0f;
            for (const auto& [t2, dc] : fc)
            {
                if (!lp_full_strength(lp_network::road, dc))
                    continue;
                const auto zt = fz.find(t2);
                if (zt == fz.end() || !(lp_reach(lp_network::road, zt->second) > 0.0f)
                    || !placeable(t2, nation) || t2 == avoid)
                    continue;
                if (best == null_entity || zt->second < best_z || (zt->second == best_z && t2 < best))
                {
                    best   = t2;
                    best_z = zt->second;
                }
            }
            if (best != null_entity)
            {
                place_hub(nation, best, owner);
                continue; // re-checks coverage at the top
            }

            // (b) Extend the chain: the tile the chain touches nearest the consumer on the
            //     grid (further out first on a tie, then the lower tile id).
            entity_id ext = null_entity;
            int ext_gap = 0;
            float ext_z = 0.0f;
            for (const auto& [t2, dz] : fz)
            {
                if (!(lp_reach(lp_network::road, dz) > 0.0f) || !placeable(t2, nation) || t2 == avoid)
                    continue;
                const auto st = steps.find(t2);
                if (st == steps.end())
                    continue; // not on ground that walks to the target: no step closer
                const int gap = st->second;
                if (ext == null_entity || gap < ext_gap || (gap == ext_gap && dz > ext_z)
                    || (gap == ext_gap && dz == ext_z && t2 < ext))
                {
                    ext     = t2;
                    ext_gap = gap;
                    ext_z   = dz;
                }
            }
            // BL-1468: THE OWN-GROUND STEER CAN STALL ON A ROAD THAT LEADS NOWHERE. Points
            // travel only along roads, and the grid walk measures ground, not road: a chain
            // drawn to the frontier tile nearest the consumer on the grid can stand on a
            // spur the consumer's road never joins, and then no tile it touches is any
            // closer (seed 32: a top-row consumer at the head of a road that runs south and
            // west, the chain led onto a dead-end spur beside it). Where that happens the
            // chain is steered by the ROAD WALK from the consumer instead - the frontier
            // tile nearest it along the road (further out first on a tie, then the lower
            // tile id) - and it stops only when no tile it touches is closer by road either.
            // A consumer the own-ground steer reaches is laid exactly as before.
            if (!by_road && (ext == null_entity || ext_gap >= last_gap))
            {
                by_road    = true;
                road_steps = lp_road_steps(w, body, {tile});
                // The bar a road step must beat: the chain's own nearest point along the
                // road (its anchor or a connected source), so the first hub is laid only
                // where it stands closer than anything the chain already holds.
                for (const entity_id at : anchors)
                    if (const auto rt = road_steps.find(at); rt != road_steps.end())
                        last_road = std::min(last_road, rt->second);
            }
            if (by_road)
            {
                entity_id rext = null_entity;
                float rgap = 0.0f, rz = 0.0f;
                for (const auto& [t2, dz] : fz)
                {
                    if (!(lp_reach(lp_network::road, dz) > 0.0f) || !placeable(t2, nation) || t2 == avoid)
                        continue;
                    const auto rt = road_steps.find(t2);
                    if (rt == road_steps.end())
                        continue; // not on the consumer's road: no step closer along it
                    if (rext == null_entity || rt->second < rgap || (rt->second == rgap && dz > rz)
                        || (rt->second == rgap && dz == rz && t2 < rext))
                    {
                        rext = t2;
                        rgap = rt->second;
                        rz   = dz;
                    }
                }
                if (rext == null_entity || !(rgap < last_road))
                    break; // the chain cannot get closer along the road either: stop here
                last_road = rgap;
                place_hub(nation, rext, owner);
                continue;
            }
            if (ext == null_entity || ext_gap >= last_gap)
                break; // the chain cannot get closer (sea, a frontier): stop here
            last_gap = ext_gap;
            place_hub(nation, ext, owner);
        }
        return covered || (done != nullptr ? (*done)() : coverage_of(nation, body, tile) >= 1.0f);
    };

    // The nation's dry ground a 4-neighbour walk reaches from @p start (an island).
    const auto flood_own = [&](entity_id nation, entity_id body, entity_id start) {
        std::set<entity_id> seen;
        const auto bit = w.bodies.find(body);
        if (bit == w.bodies.end())
            return seen;
        const int gw = bit->second.grid_width, gh = bit->second.grid_height;
        const std::vector<entity_id>& grid = body_tile_grid(w, body);
        std::vector<entity_id> q{start};
        seen.insert(start);
        for (std::size_t head = 0; head < q.size(); ++head)
        {
            const tile_component& tc = w.tiles.at(q[head]);
            const int x = tc.grid_x, y = tc.grid_y;
            const int cand[4] = {y > 0 ? (y - 1) * gw + x : -1, y * gw + (x + 1) % gw,
                                 y + 1 < gh ? (y + 1) * gw + x : -1, y * gw + (x + gw - 1) % gw};
            for (const int cc : cand)
            {
                if (cc < 0 || static_cast<std::size_t>(cc) >= grid.size())
                    continue;
                const entity_id nt = grid[static_cast<std::size_t>(cc)];
                if (nt == null_entity || seen.count(nt) != 0 || host_nation(w, nt) != nation
                    || is_water(w.tiles.at(nt).substrate))
                    continue;
                seen.insert(nt);
                q.push_back(nt);
            }
        }
        return seen;
    };

    // A land tile with SEA on one of its six hex sides: where a port can stand - the
    // test placement makes (is_coastal), and the sides the sea walk lands across.
    const auto coastal = [&](entity_id t) {
        const tile_component& tc = w.tiles.at(t);
        const auto bit = w.bodies.find(tc.body);
        if (bit == w.bodies.end() || is_water(tc.substrate))
            return false;
        const int gw = bit->second.grid_width, gh = bit->second.grid_height;
        const std::vector<entity_id>& grid = body_tile_grid(w, tc.body);
        for (int side = 0; side < 6; ++side)
        {
            const hex_neighbors::coord nb = hex_neighbors::neighbour(tc.grid_x, tc.grid_y, side);
            if (nb.gy < 0 || nb.gy >= gh)
                continue;
            const std::size_t ci = static_cast<std::size_t>(nb.gy) * static_cast<std::size_t>(gw)
                                 + static_cast<std::size_t>(((nb.gx % gw) + gw) % gw);
            if (ci < grid.size() && grid[ci] != null_entity && is_sea(w.tiles.at(grid[ci]).substrate))
                return true;
        }
        return false;
    };

    // The bridge reads the sea field itself (lp_sea_walk, BL-1396): one walk, so a bridge
    // it admits is a bridge the ports connect, and no route crosses land between its ends.
    const auto water_field = [&](entity_id body, const std::vector<entity_id>& seeds) {
        return lp_sea_walk(w, body, seeds);
    };

    // THE PORT LINK (BL-1356; Ben, 2026-10-21, and 2026-10-25: "Generate port links for
    // nations"). Ground of a nation's cut off from its capital's road network by water no
    // bridge spans gets a port on each coast, joined by sea - a HOME port on a shore already
    // joined to the capital (an existing connected port, or a new one on the capital's own
    // ground or an island linked before) and an ISLAND port on the cut-off ground's shore -
    // and EACH PORT IS ROADED INTO THE NETWORK ON ITS OWN COAST, by the site pass's own-ground
    // join (`lay_own_ground_join`): the network is the roads and the rail (Ben, 2026-10-24),
    // so a port no road reaches is a port no hub's points reach, and a port no hub covers
    // joins nothing. A sea step costs the same both ways (1 a sea step, 1 a landing), so one
    // field FROM the island's coast reads every home candidate's distance. Least distance,
    // then the lower tile id: order-independent. False when the sea is too wide.
    std::set<std::tuple<entity_id, entity_id, entity_id>> bridged;
    // The ground of every island bridged so far, per (nation, body): its shore is as good
    // a home shore as the capital's for the next island out (island-hopping).
    std::map<std::pair<entity_id, entity_id>, std::set<entity_id>> bridged_ground;
    // Every tile of a linked island -> the island port's tile: the network a road on that
    // ground joins (a later consumer's, or a home port's for the next island out).
    std::map<entity_id, entity_id> ground_port;
    // The road a port link lays: @p from joined to the network holding @p anchor. A laid
    // crossing moves every road field, so the memo's fields and chains are dropped.
    const auto link_road = [&](entity_id nation, entity_id from, entity_id anchor) -> bool {
        int laid = 0;
        if (!lay_own_ground_join(w, nation, from, anchor, &laid))
            return false;
        rep.link_crossings += laid;
        if (laid > 0)
        {
            memo.fields.clear();
            memo.connected.clear();
        }
        return true;
    };
    constexpr int k_link_tries = 8; // shore candidates tried, nearest first, per port
    const auto bridge = [&](entity_id nation, entity_id body, entity_id ct,
                            const std::set<entity_id>& island, entity_id target,
                            entity_id owner) -> bool {
        std::vector<entity_id> shore;
        for (const entity_id t : island)
            if (coastal(t) && placeable(t, nation))
                shore.push_back(t);
        if (shore.empty())
            return false;
        const auto fi = water_field(body, shore);
        // Ben, 2026-10-25: two ports are laned only within FULL reach (fifty), and a port's
        // points ride the lanes - so a bridge across wider water would deliver nothing.
        const auto in_reach = [&](entity_id t) {
            const auto it = fi.find(t);
            return it != fi.end() && it->second > 0.0f && lp_full_strength(lp_network::sea, it->second)
                       ? it->second : -1.0f;
        };
        // (i) a connected port already in reach of the island's shore
        entity_id home = null_entity;
        float home_d = 0.0f;
        const std::set<entity_id>& chain = memo_chain(w, memo, nation, body, ct);
        for (const lp_source_ref& sr : memo_sources(w, memo, nation, body))
        {
            if (sr.network != lp_network::sea || chain.count(sr.building) == 0)
                continue;
            const float d = in_reach(sr.tile);
            if (d >= 0.0f && (home == null_entity || d < home_d || (d == home_d && sr.tile < home)))
            {
                home   = sr.tile;
                home_d = d;
            }
        }
        // (ii) else a new port on a shore already joined to the capital - the capital's
        //      own ground, or an island bridged before - the shore tile nearest the island
        //      by sea that a road joins to the network there. The road chain is laid out to
        //      it (a hub carrying it at full strength), so the port joins the chain - a
        //      connected hub's reach covers its tile, and a link counts either way (NR-1058).
        if (home == null_entity)
        {
            std::set<entity_id> homeland = region_of(nation, body, ct);
            if (const auto bg = bridged_ground.find({nation, body}); bg != bridged_ground.end())
                homeland.insert(bg->second.begin(), bg->second.end());
            std::vector<std::pair<float, entity_id>> cands;
            for (const entity_id t : homeland)
            {
                if (!coastal(t) || !placeable(t, nation))
                    continue;
                const float d = in_reach(t);
                if (d >= 0.0f)
                    cands.push_back({d, t});
            }
            std::sort(cands.begin(), cands.end()); // least distance, then the lower tile id
            int tries = 0;
            for (const auto& [d, t] : cands)
            {
                if (tries++ >= k_link_tries)
                    break;
                const auto gp = ground_port.find(t);
                if (link_road(nation, t, gp != ground_port.end() ? gp->second : ct))
                {
                    home   = t;
                    home_d = d;
                    break;
                }
            }
            if (home == null_entity)
                return false; // the sea is wider than a port's reach, or no road reaches a shore
            if (coverage_of(nation, body, home) < 1.0f)
                lay_chain(nation, body, ct, home, owner, /*avoid=*/home);
            // The port joins the chain only through a connected source whose reach covers
            // its tile (NR-1058). If the road chain did not get there, a port here would
            // deliver nothing, and so would the island port beyond it: place neither.
            if (!(coverage_of(nation, body, home) > 0.0f))
                return false;
            if (hub_tiles.count(home) != 0 || !place_source(nation, home, owner, building_type::port))
                return false;
        }
        // the island port: the shore tile nearest the home port by sea that a road joins to
        // the network the target stands on
        const auto fh = water_field(body, {home});
        std::vector<std::pair<float, entity_id>> lands;
        for (const entity_id t : shore)
        {
            const auto it = fh.find(t);
            if (it == fh.end() || !(it->second > 0.0f) || !lp_full_strength(lp_network::sea, it->second)
                || !placeable(t, nation))
                continue; // within fifty: the two ports are laned (Ben, 2026-10-25)
            lands.push_back({it->second, t});
        }
        std::sort(lands.begin(), lands.end());
        entity_id land = null_entity;
        int tries = 0;
        for (const auto& [d, t] : lands)
        {
            (void)d;
            if (tries++ >= k_link_tries)
                break;
            // A stepping stone (BL-1845) has no target: its port joins nothing on land
            // yet, and the next hop's home port is roaded to it (`ground_port`).
            if (target == null_entity || link_road(nation, t, target))
            {
                land = t;
                break;
            }
        }
        if (land == null_entity)
            return false;
        if (!place_source(nation, land, owner, building_type::port))
            return false;
        for (const entity_id t : island)
            ground_port.emplace(t, land);
        ++rep.islands_bridged;
        return true;
    };
    // THE HOP (BL-1845; Ben, 2026-12-06, NR-1349: "No consumer is stranded by geography").
    // An island past a port's full reach from every home shore may still be within it of
    // the nation's OTHER ground - an islet holding no consumer, so nothing bridged it. The
    // islets are stepping stones: the fewest-hop chain of the nation's own cut-off ground
    // from @p island to a shore the bridge could use as home is found (breadth first, the
    // islets in ascending least-tile order), and each stone is bridged from the home side
    // outward by the ordinary bridge, its port a real port laned at both ends. The caller
    // then bridges @p island from the last stone. False, laying nothing, when no such chain
    // of ports within reach exists; false too when a stone's own bridge fails, the stones
    // bridged before it standing (as a failed bridge's home port does), for a retry to use.
    constexpr int k_hop_depth = 8; // stepping stones on one chain, a bound
    const auto hop = [&](entity_id nation, entity_id body, entity_id ct,
                         const std::set<entity_id>& island, entity_id owner) -> bool {
        const auto nit = w.nations.find(nation);
        if (nit == w.nations.end())
            return false;
        std::set<entity_id> homeland = region_of(nation, body, ct);
        if (const auto bg = bridged_ground.find({nation, body}); bg != bridged_ground.end())
            homeland.insert(bg->second.begin(), bg->second.end());
        // The nation's other ground on this body, in islets (ascending least tile).
        std::vector<entity_id> own;
        for (const entity_id t : nit->second.tiles)
        {
            const auto tit = w.tiles.find(t);
            if (tit == w.tiles.end() || tit->second.body != body || is_water(tit->second.substrate)
                || host_nation(w, t) != nation || homeland.count(t) != 0 || island.count(t) != 0)
                continue;
            own.push_back(t);
        }
        std::sort(own.begin(), own.end());
        std::vector<std::set<entity_id>> stones;
        std::map<entity_id, int> stone_of;
        for (const entity_id t : own)
        {
            if (stone_of.count(t) != 0)
                continue;
            std::set<entity_id> f = flood_own(nation, body, t);
            const int k = static_cast<int>(stones.size());
            for (const entity_id u : f)
                stone_of.emplace(u, k);
            stones.push_back(std::move(f));
        }
        const auto shore_of = [&](const std::set<entity_id>& g) {
            std::vector<entity_id> s;
            for (const entity_id t : g)
                if (coastal(t) && placeable(t, nation))
                    s.push_back(t);
            return s;
        };
        // Breadth first from the island (node -1); a node reaches home when a home shore
        // tile a port may stand on lies within full sea reach of its own shore.
        std::vector<int> parent(stones.size(), -2), depth(stones.size(), 0);
        std::vector<int> q{-1};
        int found = -2; // the stone whose shore reaches home
        for (std::size_t head = 0; head < q.size() && found == -2; ++head)
        {
            const int cur = q[head];
            const int cur_depth = cur < 0 ? 0 : depth[static_cast<std::size_t>(cur)];
            const std::vector<entity_id> s = shore_of(cur < 0 ? island : stones[static_cast<std::size_t>(cur)]);
            if (s.empty())
                continue;
            const auto f = water_field(body, s);
            const auto in_reach = [&](entity_id t) {
                const auto it = f.find(t);
                return it != f.end() && it->second > 0.0f && lp_full_strength(lp_network::sea, it->second);
            };
            if (cur >= 0)
                for (const entity_id t : homeland)
                    if (in_reach(t) && coastal(t) && placeable(t, nation))
                    {
                        found = cur;
                        break;
                    }
            if (found != -2 || cur_depth >= k_hop_depth)
                continue;
            // The stones within reach, ascending index: deterministic.
            std::set<int> next;
            for (const auto& [t, d] : f)
            {
                (void)d;
                const auto so = stone_of.find(t);
                if (so != stone_of.end() && parent[static_cast<std::size_t>(so->second)] == -2 && in_reach(t)
                    && placeable(t, nation))
                    next.insert(so->second);
            }
            for (const int k : next)
            {
                parent[static_cast<std::size_t>(k)] = cur;
                depth[static_cast<std::size_t>(k)]  = cur_depth + 1;
                q.push_back(k);
            }
        }
        if (found < 0)
            return false;
        // Bridge home side first: `found`, then each stone back toward the island.
        for (int k = found; k >= 0; k = parent[static_cast<std::size_t>(k)])
        {
            const std::set<entity_id>& stone = stones[static_cast<std::size_t>(k)];
            const auto key = std::make_tuple(nation, body, *stone.begin());
            if (bridged.count(key) != 0)
                continue;
            if (!bridge(nation, body, ct, stone, null_entity, owner))
                return false;
            bridged.insert(key);
            bridged_ground[{nation, body}].insert(stone.begin(), stone.end());
            ++rep.islands_hopped;
        }
        return true;
    };
    // A bridge, and failing that the stepping stones to one and the bridge again.
    const auto bridge_or_hop = [&](entity_id nation, entity_id body, entity_id ct,
                                   const std::set<entity_id>& island, entity_id target,
                                   entity_id owner) -> bool {
        if (bridge(nation, body, ct, island, target, owner))
            return true;
        return hop(nation, body, ct, island, owner) && bridge(nation, body, ct, island, target, owner);
    };
    // A consumer on linked ground that the chain still misses stands on a road fragment the
    // island port's road does not reach: join it to the port's network, then lay the chain.
    const auto rejoin_linked = [&](entity_id nation, entity_id body, entity_id ct, entity_id tile,
                                   entity_id owner) -> bool {
        const auto gp = ground_port.find(tile);
        if (gp == ground_port.end() || !link_road(nation, tile, gp->second))
            return false;
        return lay_chain(nation, body, ct, tile, owner);
    };

    // 0. EVERY CAPITAL HOLDS ITS DEPOT (BL-1367; Ben 2026-10-18, carried to the bill by
    //    BL-1843). The capital's free source (`capital_free_source`): a major's capital holds
    //    its market centre (`ensure_major_capital_markets`), so its market's haul converges
    //    on the road tiles this depot covers. WHOSE: the nation's own, a minor's as a
    //    major's (Ben, 2026-10-22; NATIONS.md § State industry). A capital on water, or
    //    ground the nation does not hold, gets none here, and the census counts it rather
    //    than this pass forcing it. The chain the pool laid from the capital to every
    //    market centre is retired with the pool (LOGISTICS.md § What generation must provide).
    {
        const auto step0_owner = [](entity_id nation) { return nation; };
        std::vector<entity_id> nids;
        for (const auto& [nid, nc] : w.nations)
        {
            (void)nc;
            nids.push_back(nid);
        }
        std::sort(nids.begin(), nids.end());
        for (const entity_id nid : nids)
        {
            const entity_id cap = w.nations.at(nid).capital_tile;
            const entity_id owner = step0_owner(nid);
            if (cap == null_entity || w.tiles.count(cap) == 0 || owner == null_entity
                || rep.hubs_placed >= k_max_hubs)
                continue;
            // BL-1452 (Ben, 2026-10-29; § Every capital holds a source, "the capital's source
            // runs free"): the free source is the capital's GENERATED type, an inland
            // logistics hub (state_industry `capital_free_source`). So every capital holds a
            // running HUB: a rail station or a state port standing there does not count, and
            // the hub stands beside it - else that capital's only source is billed, and a
            // poor nation's chest sizing cuts it, and the capital goes dark.
            bool holds = hub_tiles.count(cap) != 0;
            for (const entity_id bid : in.ids)
            {
                const building_component& b = w.buildings.at(bid);
                if (b.tile == cap && b.type == building_type::inland_logistics_hub && lp_source_running(b))
                    holds = true;
            }
            if (!holds && placeable(cap, nid))
                place_source(nid, cap, owner, building_type::inland_logistics_hub);
            else if (!holds && host_nation(w, cap) == nid && !is_water(w.tiles.at(cap).substrate)
                     && !has_stack_room(cap))
            {
                // BL-1500: full, and nothing moved to make room. Named, so what the rule
                // refused can be read: this capital opens with no source.
                ++rep.capital_source_refused;
                const tile_component& ctc = w.tiles.at(cap);
                std::printf("[lp] stack cap: capital tile %u of nation %u (%zu tile(s), cap %d) has no room "
                            "for its source; it holds:",
                            static_cast<unsigned>(cap), static_cast<unsigned>(nid),
                            w.nations.at(nid).tiles.size(),
                            placement_rules::non_extraction_stack_cap(ctc.substrate, ctc.cover));
                for (const entity_id bid : in.ids)
                {
                    const building_component& b = w.buildings.at(bid);
                    if (b.tile == cap && b.type != building_type::extraction_site)
                        std::printf(" type%d", static_cast<int>(b.type));
                }
                std::printf("\n");
            }
        }
    }

    // 1. A HAUL ROUTE FOR EVERY CONSUMER (BL-1843; LOGISTICS.md § What generation must
    //    provide, Ben 2026-12-06, NR-1349: "No consumer is stranded by geography"). The bill
    //    reads a building's route to its market centre (`lp_quote_tile`), and the catchment
    //    walk crosses water on foot, dearly, rather than refuse it - so a building is
    //    stranded either with NO route (an offshore rig with no port of its own in reach) or
    //    with one that WADES (an island whose centre lies across the sea). Each is fixed with
    //    a port, never an exemption: the rig gets its own port, the island a port pair, and
    //    the bill then takes the sea route by itself. Ascending building id; a port stood
    //    moves the routes, so the quotes are re-read after each.
    std::vector<entity_id> consumers; // on a nation's ground and owned: ascending id
    for (const entity_id bid : in.ids)
    {
        const building_component& b = w.buildings.at(bid);
        if (!lp_consumer(b) || host_nation(w, b.tile) == null_entity || w.tiles.count(b.tile) == 0
            || in.owner_of.find(bid) == in.owner_of.end())
            continue;
        consumers.push_back(bid);
    }
    lp_route_cache routes;
    const auto quote_of = [&](entity_id bid) {
        lp_route_cache_prepare(w, reg, routes);
        const building_component& b = w.buildings.at(bid);
        const tile_component& tc = w.tiles.at(b.tile);
        const bool rig = placement_rules::is_offshore_rig(tc.substrate, b.type, b.target_resource);
        return lp_quote_tile(w, routes, host_nation(w, b.tile), market_for_tile(w, b.tile), b.tile, rig);
    };
    const auto routes_moved = [&]() {
        invalidate_logistics_caches(w); // a port moves the sea legs and the active-port list
        routes = lp_route_cache{};
    };
    // A RIG'S PORT: the coastal tile of the rig's own nation within `lp_rig_port_reach`
    // water steps of it (the walk `rig_supply_port_tile` reads), nearest, ties to the lower
    // tile id, roaded into its nation's network.
    const auto place_rig_port = [&](entity_id nation, entity_id rig_tile) -> bool {
        const entity_id body = w.tiles.at(rig_tile).body;
        const auto f = lp_sea_walk(w, body, {rig_tile}, static_cast<float>(lp_rig_port_reach));
        entity_id best = null_entity;
        float best_d = 0.0f;
        for (const auto& [t, d] : f)
            if (d > 0.0f && coastal(t) && placeable(t, nation)
                && (best == null_entity || d < best_d || (d == best_d && t < best)))
            {
                best   = t;
                best_d = d;
            }
        if (best == null_entity || !place_source(nation, best, nation, building_type::port))
            return false;
        if (const entity_id ct = chain_anchor(w, nation, body); ct != null_entity)
            (void)link_road(nation, best, ct);
        ++rep.rig_ports_placed;
        return true;
    };
    // AN ISLAND'S PORT PAIR: a port on @p tile's own ground's shore and one on the shore of
    // the ground holding its market centre @p centre (both the nation's, dry, joined by no
    // land), the pair nearest each other by sea - a standing open port of the nation taken
    // before a new one at the same distance - each roaded to its side's network. No range
    // bound: the sea leg prices any crossing the water joins.
    const auto bridge_haul = [&](entity_id nation, entity_id body, entity_id tile, entity_id centre) -> bool {
        const auto cit = w.tiles.find(centre);
        if (cit == w.tiles.end() || cit->second.body != body || is_water(cit->second.substrate)
            || host_nation(w, centre) != nation)
            return false; // a foreign centre's shore is not the nation's to build on
        const std::set<entity_id> island = flood_own(nation, body, tile);
        if (island.count(centre) != 0)
            return false; // one stretch of own ground: the walk wades a bay, no port joins it
        const std::set<entity_id> home = flood_own(nation, body, centre);
        std::set<entity_id> open_ports;
        for (const entity_id t : body_active_port_tiles(w, body))
            if (host_nation(w, t) == nation)
                open_ports.insert(t);
        const auto shore_of = [&](const std::set<entity_id>& g) {
            std::vector<entity_id> s;
            for (const entity_id t : g)
                if (coastal(t) && (open_ports.count(t) != 0 || placeable(t, nation)))
                    s.push_back(t);
            return s;
        };
        const std::vector<entity_id> isle = shore_of(island), shore = shore_of(home);
        if (isle.empty() || shore.empty())
            return false;
        const auto bit = w.bodies.find(body);
        const float bound = (bit != w.bodies.end())
            ? static_cast<float>(4 * (bit->second.grid_width + bit->second.grid_height)) : 0.0f;
        // Nearest by sea: (distance, a new port after a standing one, tile).
        const auto nearest = [&](const std::vector<entity_id>& from, const std::vector<entity_id>& to) {
            const auto f = lp_sea_walk(w, body, from, bound);
            entity_id best = null_entity;
            std::tuple<float, int, entity_id> key{0.0f, 0, null_entity};
            for (const entity_id t : to)
            {
                const auto it = f.find(t);
                if (it == f.end() || !(it->second > 0.0f))
                    continue;
                const std::tuple<float, int, entity_id> k{it->second, open_ports.count(t) != 0 ? 0 : 1, t};
                if (best == null_entity || k < key)
                {
                    best = t;
                    key  = k;
                }
            }
            return best;
        };
        const entity_id at_home = nearest(isle, shore);
        if (at_home == null_entity)
            return false; // no water joins the two shores
        const entity_id at_isle = nearest({at_home}, isle);
        if (at_isle == null_entity)
            return false;
        for (const entity_id t : {at_home, at_isle})
            if (open_ports.count(t) == 0 && !place_source(nation, t, nation, building_type::port))
                return false;
        (void)link_road(nation, at_home, centre);
        (void)link_road(nation, at_isle, tile);
        ++rep.islands_bridged;
        return true;
    };
    {
        std::set<std::tuple<entity_id, entity_id, entity_id>> haul_bridged; // (nation, body, island's least tile)
        for (const entity_id bid : consumers)
        {
            if (rep.hubs_placed >= k_max_hubs)
                break;
            const lp_haul_quote q = quote_of(bid);
            const building_component& b = w.buildings.at(bid);
            const entity_id nation = host_nation(w, b.tile);
            const entity_id body   = w.tiles.at(b.tile).body;
            if (q.no_port)
            {
                if (place_rig_port(nation, b.tile))
                    routes_moved();
                continue;
            }
            if (!q.reachable || !q.wades)
                continue;
            const entity_id mid = market_for_tile(w, b.tile);
            const auto mit = w.markets.find(mid);
            if (mit == w.markets.end())
                continue;
            const std::set<entity_id> island = flood_own(nation, body, b.tile);
            const auto key = std::make_tuple(nation, body, *island.begin());
            if (haul_bridged.count(key) != 0)
                continue; // tried once for this ground: what it laid serves every consumer on it
            haul_bridged.insert(key);
            if (bridge_haul(nation, body, b.tile, mit->second.centre_tile))
                routes_moved();
        }
    }

    // 1b. THE ARMIES (BL-1452; LOGISTICS.md § Where generation puts the sources, Ben
    //     2026-10-29: "logistics serves the armies from generation"). Every garrison post -
    //     the capital's and each border post - is a request beside the producing
    //     buildings: where no source's cover reaches within the unit's draw
    //     (`unit_tile_within_draw`), the chain is laid out toward the post, bridged by sea
    //     where its ground is cut off, exactly as for a consumer, and stops as soon as the
    //     post is within the draw. Ascending unit id: order-independent.
    {
        std::vector<world::generated_garrison> posts = w.gen_garrisons;
        std::sort(posts.begin(), posts.end(),
                  [](const world::generated_garrison& a, const world::generated_garrison& b) {
                      return a.unit < b.unit;
                  });
        for (const world::generated_garrison& g : posts)
        {
            if (rep.hubs_placed >= k_max_hubs)
                break;
            const auto uit = w.units.find(g.unit);
            if (uit == w.units.end() || uit->second.count <= 0)
                continue;
            const entity_id tile   = uit->second.position;
            const entity_id nation = g.nation;
            const auto tit = w.tiles.find(tile);
            if (tit == w.tiles.end() || host_nation(w, tile) != nation)
                continue;
            ++rep.garrison_posts;
            const entity_id body = tit->second.body;
            const std::function<bool()> drawable = [&]() {
                return unit_tile_within_draw(w, nation, tile, [&](entity_id t) {
                    return coverage_of(nation, body, t) > 0.0f;
                });
            };
            if (drawable())
                continue;
            ++rep.garrison_posts_served;
            const entity_id owner = nation;
            const entity_id ct = chain_anchor(w, nation, body);
            if (ct == null_entity)
            {
                if (placeable(tile, nation))
                    place_hub(nation, tile, owner);
            }
            else if (!lay_chain(nation, body, ct, tile, owner, null_entity, &drawable)
                     && region_of(nation, body, ct).count(tile) == 0)
            {
                const std::set<entity_id> island = flood_own(nation, body, tile);
                const auto key = std::make_tuple(nation, body, *island.begin());
                if (bridged.count(key) == 0 && bridge_or_hop(nation, body, ct, island, tile, owner))
                {
                    bridged.insert(key);
                    bridged_ground[{nation, body}].insert(island.begin(), island.end());
                }
                if (!lay_chain(nation, body, ct, tile, owner, null_entity, &drawable))
                    (void)rejoin_linked(nation, body, ct, tile, owner);
            }
            if (!drawable())
                ++rep.garrison_posts_short;
        }
    }

    // 2. DEPOTS WHERE THEY PAY FOR THEMSELVES IN BILL (BL-1843; LOGISTICS.md § What
    //    generation must provide: the opening's depots are laid FOR THE BILL). Per nation
    //    (ascending id), greedily: every consumer's two routes to its centre (the road walk
    //    and the hub route; the bill takes the cheaper) are read once, and each road leg's
    //    cut is its weakest road tile's - so a depot short of a whole leg cuts nothing. A
    //    MOVE completes one route's cover: walking each road leg from the producing end, at
    //    the first uncovered road tile a depot stands as far along the leg as still covers
    //    it (`lp_depot_cover_steps`), on the nation's own dry ground with room under the
    //    cap, until the leg is covered. The move whose cut to the nation's whole nominal bill
    //    (`lp_nominal_haul_weight` x the cheaper route's bill per unit of weight) most
    //    exceeds its depots' running bound (`state_building_cost_bound`) is laid; then the
    //    next, while one cuts strictly more than it costs. Ties to the lower consumer id, the
    //    road walk before the hub route. Rigs bill through their port and are not planned.
    //    Routes do not move as depots stand (a depot is no route hub), so they are read once.
    if (reg != nullptr)
    {
        constexpr int k_depots_per_nation = 64; // a bound, never reached on a shipped world
        struct haul_row
        {
            entity_id    bid    = null_entity;
            float        weight = 0.0f;
            float        bill   = 0.0f;
            centre_route road, hub;
        };
        lp_route_cache rc;
        lp_route_cache_prepare(w, reg, rc);
        lp_cover_map cover = rc.cover; // the depots and stations standing now
        std::map<entity_id, std::vector<haul_row>> by_nation; // ascending nation
        for (const entity_id bid : consumers)
        {
            const building_component& b = w.buildings.at(bid);
            const tile_component& tc = w.tiles.at(b.tile);
            if (placement_rules::is_offshore_rig(tc.substrate, b.type, b.target_resource))
                continue;
            const entity_id nation = host_nation(w, b.tile);
            const auto mit = w.markets.find(market_for_tile(w, b.tile));
            if (mit == w.markets.end() || mit->second.centre_tile == null_entity
                || mit->second.centre_tile == b.tile)
                continue;
            haul_row h;
            h.bid    = bid;
            h.weight = lp_nominal_haul_weight(w, *reg, b);
            if (!(h.weight > 0.0f))
                continue;
            const centre_route_field& f = lp_route_field(w, rc, nation, mit->second.centre_tile);
            h.road = centre_route_from_field(w, f, b.tile, centre_route_pick::road);
            h.hub  = centre_route_from_field(w, f, b.tile, centre_route_pick::hub);
            if (!h.road.reachable && !h.hub.reachable)
                continue;
            by_nation[nation].push_back(std::move(h));
        }
        const auto bill_of = [&](const haul_row& h) {
            float pw = std::numeric_limits<float>::infinity();
            if (h.road.reachable)
                pw = std::min(pw, lp_quote_route(cover, h.road).per_weight);
            if (h.hub.reachable)
                pw = std::min(pw, lp_quote_route(cover, h.hub).per_weight);
            return h.weight * pw;
        };
        std::map<entity_id, std::vector<entity_id>> cover_memo; // depot tile -> the road it covers
        const auto covers = [&](entity_id t) -> const std::vector<entity_id>& {
            auto it = cover_memo.find(t);
            if (it == cover_memo.end())
                it = cover_memo.emplace(t, lp_depot_cover_tiles(w, t)).first;
            return it->second;
        };
        std::map<entity_id, float> cost_memo; // depot tile -> its running bound
        const auto depot_cost = [&](entity_id t) {
            auto it = cost_memo.find(t);
            if (it == cost_memo.end())
            {
                building_component bc;
                bc.tile               = t;
                bc.type               = building_type::inland_logistics_hub;
                bc.workforce_assigned = 0.0f;
                bc.workforce_target   = default_workforce_target(bc.type);
                bc.ticks_remaining    = 0;
                it = cost_memo.emplace(t, state_building_cost_bound(w, *reg, bc)).first;
            }
            return it->second;
        };
        const auto bonus_at = [&](entity_id t) {
            const auto it = cover.road_bonus.find(t);
            return it != cover.road_bonus.end() ? it->second : 0.0f;
        };
        for (auto& [nation, rows] : by_nation)
        {
            for (haul_row& h : rows)
                h.bill = bill_of(h);
            // Road tile -> the rows whose routes cross it (lookup only, never iterated).
            std::unordered_map<entity_id, std::vector<std::size_t>> touches;
            for (std::size_t i = 0; i < rows.size(); ++i)
                for (const centre_route* r : {&rows[i].road, &rows[i].hub})
                    for (const centre_route_leg& leg : r->legs)
                        if (leg.kind == centre_leg_kind::road)
                            for (const entity_id t : leg.tiles)
                            {
                                std::vector<std::size_t>& v = touches[t];
                                if (v.empty() || v.back() != i)
                                    v.push_back(i);
                            }
            const auto depot_ok = [&](entity_id t) {
                const auto tit = w.tiles.find(t);
                return tit != w.tiles.end() && !is_water(tit->second.substrate)
                    && host_nation(w, t) == nation && has_stack_room(t);
            };
            for (int laid = 0; laid < k_depots_per_nation && rep.hubs_placed < k_max_hubs; ++laid)
            {
                std::vector<entity_id> best_depots;
                float best_net = 0.0f, best_cut = 0.0f, best_cost = 0.0f;
                float near_ratio = -1.0f, near_cut = 0.0f, near_cost = 0.0f; // the best move refused
                std::set<std::vector<entity_id>> tried; // one evaluation per depot set a round
                for (const haul_row& h : rows)
                    for (const centre_route* r : {&h.road, &h.hub})
                    {
                        if (!r->reachable)
                            continue;
                        // Plan the move: the depots that complete this route's road cover.
                        std::vector<entity_id> depots;
                        std::map<entity_id, float> delta; // road tile -> bonus the move adds
                        const auto covered = [&](entity_id t) {
                            const auto d = delta.find(t);
                            return bonus_at(t) + (d != delta.end() ? d->second : 0.0f) > 0.0f;
                        };
                        bool ok = true;
                        for (const centre_route_leg& leg : r->legs)
                        {
                            if (leg.kind != centre_leg_kind::road)
                                continue;
                            const std::size_t n = leg.tiles.size();
                            for (std::size_t k = 0; k < n && ok; ++k)
                            {
                                if (covered(leg.tiles[k]))
                                    continue;
                                entity_id at = null_entity;
                                for (std::size_t j = std::min(n - 1, k + static_cast<std::size_t>(lp_depot_cover_steps));; --j)
                                {
                                    if (depot_ok(leg.tiles[j]))
                                    {
                                        at = leg.tiles[j];
                                        break;
                                    }
                                    if (j == k)
                                        break;
                                }
                                if (at == null_entity)
                                {
                                    ok = false;
                                    break;
                                }
                                depots.push_back(at);
                                for (const entity_id t : covers(at))
                                    delta[t] += lp_depot_bonus_per_level;
                                ok = covered(leg.tiles[k]);
                            }
                            if (!ok)
                                break;
                        }
                        if (!ok || depots.empty() || !tried.insert(depots).second)
                            continue;
                        float cost = 0.0f;
                        for (const entity_id t : depots)
                            cost += depot_cost(t);
                        if (!std::isfinite(cost))
                            continue;
                        // Price it: apply the move's cover, re-bill every row it touches, undo.
                        std::set<std::size_t> hit;
                        for (const auto& [t, add] : delta)
                        {
                            (void)add;
                            if (const auto it = touches.find(t); it != touches.end())
                                hit.insert(it->second.begin(), it->second.end());
                        }
                        std::vector<entity_id> fresh; // tiles the move adds to the map
                        for (const auto& [t, add] : delta)
                        {
                            auto [it, inserted] = cover.road_bonus.emplace(t, 0.0f);
                            if (inserted)
                                fresh.push_back(t);
                            it->second += add;
                        }
                        float cut = 0.0f;
                        for (const std::size_t i : hit)
                            cut += rows[i].bill - bill_of(rows[i]);
                        for (const auto& [t, add] : delta)
                            cover.road_bonus[t] -= add; // multiples of 0.5: exact
                        for (const entity_id t : fresh)
                            cover.road_bonus.erase(t);
                        const float net = cut - cost;
                        if (cost > 0.0f && std::isfinite(cut) && cut / cost > near_ratio)
                        {
                            near_ratio = cut / cost;
                            near_cut   = cut;
                            near_cost  = cost;
                        }
                        if (std::isfinite(net) && net > best_net)
                        {
                            best_net     = net;
                            best_cut     = cut;
                            best_cost    = cost;
                            best_depots  = depots;
                        }
                    }
                if (best_depots.empty())
                {
                    // A reading for calibration: the move that came nearest to paying.
                    if (near_ratio >= 0.0f
                        && (rep.depot_near_cost <= 0.0f || near_ratio > rep.depot_near_cut / rep.depot_near_cost))
                    {
                        rep.depot_near_cut  = near_cut;
                        rep.depot_near_cost = near_cost;
                    }
                    break;
                }
                bool stood = true;
                for (const entity_id t : best_depots)
                {
                    if (!place_source(nation, t, nation, building_type::inland_logistics_hub))
                    {
                        stood = false;
                        break;
                    }
                    for (const entity_id c : covers(t))
                        cover.road_bonus[c] += lp_depot_bonus_per_level;
                    ++rep.depots_for_bill;
                }
                if (!stood)
                    break; // refused by the cap mid-move: stop this nation rather than loop
                rep.depot_cut  += best_cut;
                rep.depot_cost += best_cost;
                for (haul_row& h : rows)
                    h.bill = bill_of(h);
            }
        }
    }
    if (rep.hubs_placed > 0 || rep.ports_placed > 0 || rep.link_crossings > 0) // a port moves the sea-leg caches too
        invalidate_logistics_caches(w);

    // 3. The reading, and the seeding's own count (NR-1349): every consumer it left with
    //    no haul route, or with one that still wades.
    lp_seed_read(w, rep, reg);
    {
        lp_route_cache c;
        lp_route_cache_prepare(w, reg, c);
        for (const entity_id bid : consumers)
        {
            const building_component& b = w.buildings.at(bid);
            const tile_component& tc = w.tiles.at(b.tile);
            const bool rig = placement_rules::is_offshore_rig(tc.substrate, b.type, b.target_resource);
            const lp_haul_quote q =
                lp_quote_tile(w, c, host_nation(w, b.tile), market_for_tile(w, b.tile), b.tile, rig);
            if (!q.reachable)
            {
                ++rep.stranded;
                rep.stranded_ids.push_back(bid); // ascending
            }
            else if (q.wades)
                ++rep.stranded_wading;
        }
    }
    return rep;
}

void lp_seed_read(world& w, lp_seed_report& rep, const recipe_registry* reg)
{
    rep.nations = static_cast<int>(w.nations.size());
    rep.consumers = rep.nobodys_ground = rep.routed = rep.no_route = rep.wading = rep.cut_routes = 0;
    rep.bill_total = 0.0f;
    for (int& n : rep.sources_by_net)
        n = 0;
    rep.no_route_ids.clear();
    std::vector<entity_id> ids;
    ids.reserve(w.buildings.size());
    for (const auto& [bid, b] : w.buildings)
    {
        (void)b;
        ids.push_back(bid);
    }
    std::sort(ids.begin(), ids.end());
    lp_route_cache c;
    lp_route_cache_prepare(w, reg, c);
    for (const entity_id bid : ids)
    {
        const building_component& b = w.buildings.at(bid);
        lp_network net;
        if (lp_source_network(b.type, net) && lp_source_running(b)
            && !(b.type == building_type::port && w.closed_ports.count(b.tile) != 0))
            ++rep.sources_by_net[static_cast<std::size_t>(net)];
        if (!lp_consumer(b))
            continue;
        const auto tit = w.tiles.find(b.tile);
        if (tit == w.tiles.end())
            continue;
        ++rep.consumers;
        const entity_id nation = host_nation(w, b.tile);
        if (nation == null_entity)
        {
            ++rep.nobodys_ground;
            continue;
        }
        const bool rig = placement_rules::is_offshore_rig(tit->second.substrate, b.type, b.target_resource);
        const lp_haul_quote q = lp_quote_tile(w, c, nation, market_for_tile(w, b.tile), b.tile, rig);
        if (!q.reachable)
        {
            ++rep.no_route;
            rep.no_route_ids.push_back(bid); // ascending
            continue;
        }
        ++rep.routed;
        if (q.wades)
            ++rep.wading;
        if (q.weakest_road_factor < 1.0f)
            ++rep.cut_routes;
        if (reg != nullptr)
        {
            const float bill = lp_bill_for(q, lp_nominal_haul_weight(w, *reg, b));
            if (std::isfinite(bill))
                rep.bill_total += bill;
        }
    }
}

std::vector<entity_id> lp_no_route_consumers(world& w)
{
    lp_seed_report scratch;
    lp_seed_read(w, scratch);
    return std::move(scratch.no_route_ids);
}

void lp_attribute_no_route(lp_seed_report& rep, const std::vector<entity_id>& after_cap,
                           const std::vector<entity_id>& after_cut)
{
    const auto in = [](const std::vector<entity_id>& v, entity_id id) {
        return std::binary_search(v.begin(), v.end(), id);
    };
    rep.no_route_by_seeding = rep.no_route_by_kit_cap = rep.no_route_by_cut = rep.no_route_by_gate = 0;
    for (const entity_id id : rep.no_route_ids)
    {
        if (!in(after_cut, id))                     ++rep.no_route_by_gate;
        else if (!in(after_cap, id))                ++rep.no_route_by_cut;
        else if (!in(rep.no_route_at_seeding, id))  ++rep.no_route_by_kit_cap;
        else                                        ++rep.no_route_by_seeding;
    }
}

void lp_seed_read_at_gate(world& w, const recipe_registry& reg, lp_seed_report& rep)
{
    // A node the funding gate idles cuts no bill and carries no hub route
    // (`lp_source_running`, `body_active_port_tiles`), so the reading counts the world as
    // the first tick will run it: every state building the gate would idle is idled for
    // the read and restored after it. Nothing else is touched; the gate itself runs at the
    // top of the first tick and writes the flag for real.
    std::vector<entity_id> flipped;
    rep.gate_idled_sources = 0;
    for (const entity_id bid : state_gate_would_idle(w, reg))
    {
        building_component& b = w.buildings.at(bid);
        lp_network net;
        if (lp_source_network(b.type, net) && lp_source_running(b))
            ++rep.gate_idled_sources;
        if (!b.state_idle)
        {
            b.state_idle = true;
            flipped.push_back(bid);
        }
    }
    // BL-1360: the rail network caches its stations and is rebuilt only on a cut change -
    // so a flip made for this read must clear it, as the real gate does (state_industry.cpp),
    // both ways, and the sea legs' port list with it.
    if (!flipped.empty())
        invalidate_logistics_caches(w);
    lp_seed_read(w, rep, &reg);
    for (const entity_id bid : flipped)
        w.buildings.at(bid).state_idle = false;
    if (!flipped.empty())
        invalidate_logistics_caches(w);
}

void print_lp_seed_report(const lp_seed_report& r)
{
    std::printf("[lp] stack cap: %d source(s) refused on a full tile, %d capital(s) left without "
                "a source by it\n",
                r.sources_refused_cap, r.capital_source_refused);
    std::printf("[lp] seeding (for the bill): %d hubs placed, %d of them depots for the bill "
                "(cutting %.2f cr/tick of nominal bill for %.2f cr/tick of their own running; the move "
                "nearest to paying that was refused cut %.3f for %.3f); "
                "%d ports (%d for rigs, %d islands bridged, %d stepping stones), %d link crossings; "
                "%d consumer(s) the seeding left with no haul route, %d still wading\n",
                r.hubs_placed, r.depots_for_bill, static_cast<double>(r.depot_cut),
                static_cast<double>(r.depot_cost), static_cast<double>(r.depot_near_cut),
                static_cast<double>(r.depot_near_cost), r.ports_placed, r.rig_ports_placed,
                r.islands_bridged, r.islands_hopped, r.link_crossings, r.stranded, r.stranded_wading);
    std::printf("[lp] reading: nodes road %d rail %d sea %d (%d more the funding gate idles); "
                "%d consumers (%d routed, %d with no haul route, %d on nobody's ground; %d wading, "
                "%d under a depot's cut); nominal bill %.2f cr/tick over %d nations\n",
                r.sources_by_net[0], r.sources_by_net[1], r.sources_by_net[2], r.gate_idled_sources,
                r.consumers, r.routed, r.no_route, r.nobodys_ground, r.wading, r.cut_routes,
                static_cast<double>(r.bill_total), r.nations);
    // BL-1636: what the gate read's route-less consumers owe to which step (lp_seed_report).
    std::printf("[lp] no haul route at the gate: %d - %d already without when the seeding ended "
                "(it counted %d stranded), %d after the kit's logistics cap, %d after the reserve, "
                "opening cut and rail prune, %d by the funding gate\n",
                r.no_route, r.no_route_by_seeding, r.stranded, r.no_route_by_kit_cap,
                r.no_route_by_cut, r.no_route_by_gate);
    std::printf("[lp] port lanes: %d laid between ports within fifty, %d sea tiles added, "
                "%d pairs no sea joins\n",
                r.port_lanes_laid, r.port_lane_tiles, r.port_lanes_unreachable);
    std::printf("[lp] garrison posts: %d counted, %d the sources were laid toward, %d still past "
                "the draw\n",
                r.garrison_posts, r.garrison_posts_served, r.garrison_posts_short);
    std::fflush(stdout);
}
