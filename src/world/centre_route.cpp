// BL-1842 (road to centre) - see centre_route.hpp for the rule and its sources.
#include "centre_route.hpp"

#include "logistics.hpp"
#include "market_clearing.hpp"
#include "recipe_registry.hpp"
#include "river_generation.hpp" // hex_side_for_offset - a step becomes a side

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <queue>
#include <tuple>

namespace {

constexpr float k_inf = std::numeric_limits<float>::infinity();

/// The step table, priced exactly as the catchment's (market_clearing.cpp
/// `attraction_field`): a cell's price into each cardinal neighbour, negative where the
/// catchment skips the step, and whether the step crosses a ROADED edge. A cell whose own
/// tile is missing expands nowhere.
struct step_table
{
    std::vector<std::array<float, 4>>        price;
    std::vector<std::array<int, 4>>          to;
    std::vector<std::array<std::uint8_t, 4>> roaded;
};

/// A cell's 4-cardinal neighbour in direction @p d, column wrapped and row clamped - the
/// catchment's own walk and direction order. -1 off the grid.
int cell_step(int gw, int gh, int cell, int d, int& out_dc, int& out_dr)
{
    static const int k_card[4][2] = {{+1, 0}, {-1, 0}, {0, +1}, {0, -1}};
    const int r = cell / gw, cx = cell % gw;
    const int nr = r + k_card[d][1];
    if (nr < 0 || nr >= gh)
        return -1;
    const int nc = ((cx + k_card[d][0]) % gw + gw) % gw;
    out_dc = k_card[d][0];
    out_dr = k_card[d][1];
    return nr * gw + nc;
}

step_table build_steps(const world& w, const std::vector<entity_id>& raster, int gw, int gh)
{
    const std::size_t n = static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh);
    step_table t;
    t.price.assign(n, std::array<float, 4>{-1.0f, -1.0f, -1.0f, -1.0f});
    t.to.assign(n, std::array<int, 4>{-1, -1, -1, -1});
    t.roaded.assign(n, std::array<std::uint8_t, 4>{0, 0, 0, 0});
    for (std::size_t cell = 0; cell < n && cell < raster.size(); ++cell)
    {
        const entity_id from_id = raster[cell];
        if (from_id == null_entity)
            continue;
        const auto fit = w.tiles.find(from_id);
        if (fit == w.tiles.end())
            continue;
        const tile_component& from = fit->second;
        for (int k = 0; k < 4; ++k)
        {
            int dc = 0, dr = 0;
            const int nb = cell_step(gw, gh, static_cast<int>(cell), k, dc, dr);
            if (nb < 0 || static_cast<std::size_t>(nb) >= n || static_cast<std::size_t>(nb) >= raster.size())
                continue;
            const entity_id to_id = raster[static_cast<std::size_t>(nb)];
            if (to_id == null_entity)
                continue;
            const auto tit = w.tiles.find(to_id);
            if (tit == w.tiles.end())
                continue;
            const int side = hex_side_for_offset(dc, dr, (from.grid_y & 1) != 0);
            const bool road = side >= 0 && road_tier_on_side(from, side) != 0;
            const float step = road ? edge_traversal_cost(from, tit->second, side, /*read_river=*/false)
                                    : k_offroad_leg_per_tile * tile_traversal_cost(tit->second);
            if (!(step > 0.0f))
                continue;
            t.price[cell][static_cast<std::size_t>(k)]  = step;
            t.to[cell][static_cast<std::size_t>(k)]     = nb;
            t.roaded[cell][static_cast<std::size_t>(k)] = road ? 1 : 0;
        }
    }
    return t;
}

/// One Dijkstra over the step table from @p seeds (cell, starting cost; a cell seeded twice
/// keeps its lower cost, the first on a tie). Queue ordered on (cost, tile id, cell), the
/// catchment's own order, so a single seed at cost 0 reproduces its cost field bit for bit.
/// @p origin takes each cell's seed index (-1 where unreached).
void flood(const std::vector<entity_id>& raster, const step_table& st,
           const std::vector<std::pair<int, float>>& seeds, std::vector<float>& cost,
           std::vector<int>& prev, std::vector<std::uint8_t>& via, std::vector<int>& origin)
{
    const std::size_t n = st.price.size();
    cost.assign(n, k_inf);
    prev.assign(n, -1);
    via.assign(n, 0);
    origin.assign(n, -1);
    using entry = std::tuple<float, entity_id, int>;
    std::priority_queue<entry, std::vector<entry>, std::greater<entry>> pq;
    for (std::size_t s = 0; s < seeds.size(); ++s)
    {
        const int c = seeds[s].first;
        const float v = seeds[s].second;
        if (c < 0 || static_cast<std::size_t>(c) >= n || !(v < cost[static_cast<std::size_t>(c)]))
            continue;
        cost[static_cast<std::size_t>(c)]   = v;
        origin[static_cast<std::size_t>(c)] = static_cast<int>(s);
        pq.emplace(v, raster[static_cast<std::size_t>(c)], c);
    }
    while (!pq.empty())
    {
        const entry top = pq.top();
        pq.pop();
        const float d = std::get<0>(top);
        const int cell = std::get<2>(top);
        const std::size_t ci = static_cast<std::size_t>(cell);
        if (d > cost[ci])
            continue;
        for (int k = 0; k < 4; ++k)
        {
            const float step = st.price[ci][static_cast<std::size_t>(k)];
            if (!(step > 0.0f))
                continue;
            const std::size_t ni = static_cast<std::size_t>(st.to[ci][static_cast<std::size_t>(k)]);
            const float nd = d + step;
            if (nd < cost[ni])
            {
                cost[ni]   = nd;
                prev[ni]   = cell;
                via[ni]    = st.roaded[ci][static_cast<std::size_t>(k)];
                origin[ni] = origin[ci];
                pq.emplace(nd, raster[ni], static_cast<int>(ni));
            }
        }
    }
}

int cell_of(const world& w, entity_id tile, entity_id body, int gw, int gh)
{
    const auto tit = w.tiles.find(tile);
    if (tit == w.tiles.end() || tit->second.body != body)
        return -1;
    const int x = tit->second.grid_x, y = tit->second.grid_y;
    if (x < 0 || x >= gw || y < 0 || y >= gh)
        return -1;
    return y * gw + x;
}

/// Cut a walk (cells from the tile side to the anchor side, each step's road flag on the
/// cell it ENTERS from its anchor-side neighbour) into maximal runs of one kind, appended
/// to @p out in haul order. @p cost is the walk's label field: a leg's distance is the
/// difference of its ends' labels.
void cut_walk(const std::vector<entity_id>& raster, const std::vector<int>& cells,
              const std::vector<std::uint8_t>& via, const std::vector<float>& cost,
              std::vector<centre_route_leg>& out)
{
    // cells[i] -> cells[i+1] is one step; the flood walked it cells[i+1] -> cells[i], so its
    // road flag sits on cells[i].
    std::size_t i = 0;
    while (i + 1 < cells.size())
    {
        const bool road = via[static_cast<std::size_t>(cells[i])] != 0;
        std::size_t j = i + 1;
        while (j + 1 < cells.size() && (via[static_cast<std::size_t>(cells[j])] != 0) == road)
            ++j;
        centre_route_leg leg;
        leg.kind = road ? centre_leg_kind::road : centre_leg_kind::off_road;
        for (std::size_t k = i; k <= j; ++k)
            leg.tiles.push_back(raster[static_cast<std::size_t>(cells[k])]);
        leg.distance = cost[static_cast<std::size_t>(cells[i])] - cost[static_cast<std::size_t>(cells[j])];
        out.push_back(std::move(leg));
        i = j;
    }
}

/// The cells from @p from back along @p prev to the walk's root, @p from first.
std::vector<int> walk_back(const std::vector<int>& prev, int from)
{
    std::vector<int> cells;
    for (int c = from; c >= 0; c = prev[static_cast<std::size_t>(c)])
    {
        cells.push_back(c);
        if (cells.size() > prev.size())
            break; // defensive: a predecessor chain is acyclic by construction
    }
    return cells;
}

} // namespace

centre_hub_pricing centre_hub_pricing_from(const recipe_registry& reg)
{
    centre_hub_pricing p;
    const float land = reg.logistics_cost(convoy_mode::land);
    if (!(land > 0.0f) || !std::isfinite(land))
        return p;
    const float sea = reg.logistics_cost(convoy_mode::sea);
    const auto ok = [](float v) { return std::isfinite(v) && v >= 0.0f; };
    if (ok(reg.rail().cost_per_step))
        p.rail_per_step = reg.rail().cost_per_step / land;
    if (ok(reg.rail().station_handling))
        p.rail_transfer = 2.0f * reg.rail().station_handling / land;
    if (ok(sea))
        p.sea_per_cost = sea / land;
    if (ok(reg.port_handling()))
        p.port_transfer = 2.0f * reg.port_handling() / land;
    return p;
}

centre_route_field build_centre_route_field(world& w, entity_id centre_tile,
                                            const centre_hub_pricing& pricing,
                                            const std::vector<entity_id>& refused_hubs)
{
    centre_route_field f;
    const auto cit = w.tiles.find(centre_tile);
    if (cit == w.tiles.end())
        return f;
    const entity_id body = cit->second.body;
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end())
        return f;
    const int gw = bit->second.grid_width, gh = bit->second.grid_height;
    const std::size_t n = static_cast<std::size_t>(std::max(0, gw)) * static_cast<std::size_t>(std::max(0, gh));
    const std::vector<entity_id>& raster = body_tile_grid(w, body);
    if (n == 0 || raster.size() < n)
        return f;
    f.body        = body;
    f.centre_tile = centre_tile;
    f.gw          = gw;
    f.gh          = gh;
    f.pricing     = pricing;

    const step_table st = build_steps(w, raster, gw, gh);

    // THE ALL-ROAD WALK: the catchment's own field from this centre.
    const int start = cell_of(w, centre_tile, body, gw, gh);
    std::vector<int> unused_origin;
    flood(raster, st, {{start, 0.0f}}, f.road, f.road_prev, f.road_via, unused_origin);

    // THE HUBS. Each boarding hub's best partner: the centre-side hub whose all-road walk
    // plus the hop is cheapest, ties to the lower partner tile (ascending, strict <).
    std::vector<centre_route_field::hub_entry> hubs;
    // BL-1843: a refused hub (held by a nation at war with the route's owner) neither
    // boards nor alights. A sorted list, so the test is a binary search.
    const auto refused = [&](entity_id t) {
        return !refused_hubs.empty() && std::binary_search(refused_hubs.begin(), refused_hubs.end(), t);
    };
    const auto consider = [&](centre_leg_kind kind, const std::vector<entity_id>& tiles,
                              const std::function<bool(std::size_t, std::size_t, float&)>& hop,
                              float per, float transfer) {
        for (std::size_t i = 0; i < tiles.size(); ++i)
        {
            centre_route_field::hub_entry e;
            e.kind = kind;
            e.tile = tiles[i];
            e.cell = cell_of(w, tiles[i], body, gw, gh);
            if (e.cell < 0 || refused(tiles[i]))
                continue;
            float best = k_inf;
            for (std::size_t j = 0; j < tiles.size(); ++j)
            {
                if (j == i || refused(tiles[j]))
                    continue;
                const int pc = cell_of(w, tiles[j], body, gw, gh);
                if (pc < 0 || !std::isfinite(f.road[static_cast<std::size_t>(pc)]))
                    continue;
                float len = 0.0f;
                if (!hop(j, i, len)) // centre side j -> tile side i, the walks' orientation
                    continue;
                const float link = len * per + transfer;
                const float seed = f.road[static_cast<std::size_t>(pc)] + link;
                if (seed < best)
                {
                    best           = seed;
                    e.partner      = tiles[j];
                    e.partner_cell = pc;
                    e.link         = link;
                    e.transfer     = transfer;
                    e.seed         = seed;
                }
            }
            if (e.partner != null_entity)
                hubs.push_back(e);
        }
    };

    // Rail: the router's network (built, funded stations touching track; uncut track).
    if (!w.rail_track.empty())
    {
        const world::rail_network net = body_rail_network(w, body); // a copy: the hop reads no cache
        consider(centre_leg_kind::rail, net.stations,
                 [&](std::size_t j, std::size_t i, float& len) {
                     const int s = net.steps[j][i];
                     if (s < 0)
                         return false;
                     len = static_cast<float>(s);
                     return true;
                 },
                 pricing.rail_per_step, pricing.rail_transfer);
    }
    // Sea: every built, open port, joined by the sea leg (port -> sea -> port).
    {
        const std::vector<entity_id> ports = body_active_port_tiles(w, body); // a copy
        if (ports.size() >= 2)
            consider(centre_leg_kind::sea, ports,
                     [&](std::size_t j, std::size_t i, float& len) {
                         const logistics_path& s =
                             intra_body_leg_path(w, body, ports[j], ports[i], leg_domain::sea);
                         if (!s.reachable)
                             return false;
                         len = s.cost;
                         return true;
                     },
                     pricing.sea_per_cost, pricing.port_transfer);
    }
    std::sort(hubs.begin(), hubs.end(),
              [](const centre_route_field::hub_entry& a, const centre_route_field::hub_entry& b) {
                  return std::make_tuple(a.tile, static_cast<int>(a.kind))
                       < std::make_tuple(b.tile, static_cast<int>(b.kind));
              });
    f.hubs = std::move(hubs);

    // THE BEST HUB ROUTE: one walk outward from every boarding hub at once, each seeded
    // with its route's cost there. A tile's hub cost is then min over hubs of the seed plus
    // the walk from that hub to it - the tile-side road leg.
    std::vector<std::pair<int, float>> seeds;
    seeds.reserve(f.hubs.size());
    for (const auto& e : f.hubs)
        seeds.emplace_back(e.cell, e.seed);
    flood(raster, st, seeds, f.hub, f.hub_prev, f.hub_via, f.hub_seed);
    return f;
}

centre_route centre_route_from_field(world& w, const centre_route_field& f, entity_id tile,
                                     centre_route_pick pick)
{
    centre_route r;
    r.tile        = tile;
    r.centre_tile = f.centre_tile;
    if (f.body == null_entity)
        return r;
    const int cell = cell_of(w, tile, f.body, f.gw, f.gh);
    if (cell < 0)
        return r;
    const std::size_t ci = static_cast<std::size_t>(cell);
    const std::vector<entity_id>& raster = body_tile_grid(w, f.body);
    const float road = f.road[ci];
    float       hub  = f.hub.empty() ? k_inf : f.hub[ci];
    if (pick == centre_route_pick::road)
        hub = k_inf;
    else if (pick == centre_route_pick::hub && !std::isfinite(hub))
        return r;
    if (!std::isfinite(road) && !std::isfinite(hub))
        return r;
    r.reachable     = true;
    r.road_distance = road;
    // The cheaper by itself; a tie stays on the road. A hub pick takes the hub route.
    r.via_hub  = std::isfinite(hub) && (pick == centre_route_pick::hub || !(road <= hub));
    r.distance = r.via_hub ? hub : road;
    if (!r.via_hub)
    {
        cut_walk(raster, walk_back(f.road_prev, cell), f.road_via, f.road, r.legs);
        return r;
    }
    const int si = f.hub_seed[ci];
    const centre_route_field::hub_entry& e = f.hubs[static_cast<std::size_t>(si)];
    r.hub_kind = e.kind;
    // 1. Tile -> boarding hub, along the hub walk.
    cut_walk(raster, walk_back(f.hub_prev, cell), f.hub_via, f.hub, r.legs);
    // 2. The hub hop, boarding -> alighting.
    centre_route_leg hop;
    hop.kind     = e.kind;
    hop.hub_from = e.tile;
    hop.hub_to   = e.partner;
    hop.distance = e.link;
    hop.transfer = e.transfer;
    if (e.kind == centre_leg_kind::rail)
        hop.tiles = rail_leg_path(w, f.body, e.tile, e.partner, /*respect_cuts=*/true).tiles; // a -> b
    else
    {
        hop.tiles = intra_body_leg_path(w, f.body, e.partner, e.tile, leg_domain::sea).tiles; // lo -> hi
        if (!hop.tiles.empty() && hop.tiles.front() != e.tile)
            std::reverse(hop.tiles.begin(), hop.tiles.end());
    }
    r.legs.push_back(std::move(hop));
    // 3. Alighting hub -> centre, along the all-road walk.
    cut_walk(raster, walk_back(f.road_prev, e.partner_cell), f.road_via, f.road, r.legs);
    return r;
}

centre_route route_to_centre(world& w, entity_id tile, const centre_hub_pricing& pricing)
{
    centre_route r;
    r.tile = tile;
    const entity_id mid = market_for_tile(w, tile);
    const auto mit = w.markets.find(mid);
    if (mit == w.markets.end() || mit->second.centre_tile == null_entity)
    {
        r.market = mid;
        return r; // an unanchored market has no centre to haul to
    }
    const centre_route_field f = build_centre_route_field(w, mit->second.centre_tile, pricing);
    r = centre_route_from_field(w, f, tile);
    r.market = mid;
    return r;
}

centre_route route_between_centres(world& w, entity_id from_market, entity_id to_market,
                                   const centre_hub_pricing& pricing)
{
    centre_route r;
    r.market = to_market;
    const auto a = w.markets.find(from_market);
    const auto b = w.markets.find(to_market);
    if (a == w.markets.end() || b == w.markets.end() || a->second.centre_tile == null_entity
        || b->second.centre_tile == null_entity)
        return r;
    r.tile = a->second.centre_tile;
    const auto ta = w.tiles.find(a->second.centre_tile);
    const auto tb = w.tiles.find(b->second.centre_tile);
    if (ta == w.tiles.end() || tb == w.tiles.end() || ta->second.body != tb->second.body)
        return r; // an inter-body trade has no tile route
    const centre_route_field f = build_centre_route_field(w, b->second.centre_tile, pricing);
    r = centre_route_from_field(w, f, a->second.centre_tile);
    r.market = to_market;
    return r;
}
