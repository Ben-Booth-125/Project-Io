// BL-1842 (road to centre) - see centre_route.hpp for the rule and its sources.
#include "centre_route.hpp"

#include "logistics.hpp"
#include "lp_bill.hpp" // lp_route_shared_of - where the step table is kept
#include "market_clearing.hpp"
#include "recipe_registry.hpp"
#include "river_generation.hpp" // hex_side_for_offset - a step becomes a side

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <queue>
#include <tuple>

namespace {

constexpr float k_inf = std::numeric_limits<float>::infinity();

/// Steps per cell: the four cardinal, then the two road diagonals (BL-1862).
constexpr int k_steps = 6;

/// A cell's neighbour in direction @p d, column wrapped and row clamped - the catchment's
/// own walk and direction order: 0-3 the cardinal four, 4-5 the cell row's two ROAD
/// DIAGONALS (`road_diagonal_side`; the caller prices one only across a road). -1 off
/// the grid.
int cell_step(int gw, int gh, int cell, int d, int& out_dc, int& out_dr)
{
    static const int k_card[4][2] = {{+1, 0}, {-1, 0}, {0, +1}, {0, -1}};
    const int r = cell / gw, cx = cell % gw;
    const int dc = d < 4 ? k_card[d][0] : road_diagonal_dc(r);
    const int dr = d < 4 ? k_card[d][1] : road_diagonal_dr(d - 4);
    const int nr = r + dr;
    if (nr < 0 || nr >= gh)
        return -1;
    const int nc = ((cx + dc) % gw + gw) % gw;
    out_dc = dc;
    out_dr = dr;
    return nr * gw + nc;
}

centre_step_table build_steps(const world& w, const std::vector<entity_id>& raster, int gw, int gh, entity_id body)
{
    const std::size_t n = static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh);
    centre_step_table t;
    t.body = body;
    t.gw = gw;
    t.gh = gh;
    t.price.assign(n, std::array<float, 6>{-1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f});
    t.to.assign(n, std::array<int, 6>{-1, -1, -1, -1, -1, -1});
    t.roaded.assign(n, std::array<std::uint8_t, 6>{0, 0, 0, 0, 0, 0});
    t.road_index.assign(n, -1);
    // Each cell's tile and its off-road price, read once: six neighbours ask for each.
    std::vector<const tile_component*> tile(n, nullptr);
    std::vector<float>                 off(n, 0.0f);
    for (std::size_t cell = 0; cell < n && cell < raster.size(); ++cell)
        if (raster[cell] != null_entity)
            if (const auto it = w.tiles.find(raster[cell]); it != w.tiles.end())
            {
                tile[cell] = &it->second;
                off[cell]  = k_offroad_leg_per_tile * tile_traversal_cost(it->second);
            }
    for (std::size_t cell = 0; cell < n; ++cell)
    {
        if (tile[cell] == nullptr)
            continue;
        const tile_component& from = *tile[cell];
        if (max_road_tier(from) != 0)
        {
            t.road_index[cell] = static_cast<int>(t.road_cells.size());
            t.road_cells.push_back(static_cast<int>(cell)); // ascending: the walk is in cell order
        }
        for (int k = 0; k < k_steps; ++k)
        {
            int dc = 0, dr = 0;
            const int nb = cell_step(gw, gh, static_cast<int>(cell), k, dc, dr);
            if (nb < 0 || static_cast<std::size_t>(nb) >= n || tile[static_cast<std::size_t>(nb)] == nullptr)
                continue;
            const int side = hex_side_for_offset(dc, dr, (from.grid_y & 1) != 0);
            const bool road = side >= 0 && road_tier_on_side(from, side) != 0;
            if (k >= 4 && !road)
                continue; // a road diagonal is a step only across a road (BL-1862)
            const float step = road ? edge_traversal_cost(from, *tile[static_cast<std::size_t>(nb)], side, /*read_river=*/false)
                                    : off[static_cast<std::size_t>(nb)];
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
void flood(const std::vector<entity_id>& raster, const centre_step_table& st,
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
        for (int k = 0; k < k_steps; ++k)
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

/// THE REPAIR of one dense walk (Ben, 2026-12-23: month tick speed). @p cost, @p prev,
/// @p via and @p origin hold `flood`'s answer over @p was from @p old_seeds; on return they
/// hold, bit for bit, its answer over @p now from @p seeds. @p changed lists the cells whose
/// steps differ between the tables.
///
/// WHY IT IS EXACT. Every step costs more than nothing, so the flood pops cells in (cost,
/// tile id) order and its answer is a function of the table and the seeds alone: a cell's
/// cost is the least of its seed and each neighbour's cost plus the step; a cell at its
/// seed's cost has no predecessor; and any other's predecessor is, of the neighbours that
/// give its cost, the one popped first. The repair restores the costs, then reads the
/// predecessors back by that rule wherever an input to it moved.
void repair_flood(const std::vector<entity_id>& raster, const centre_step_table& was,
                  const centre_step_table& now, const std::vector<int>& changed,
                  const std::vector<std::pair<int, float>>& old_seeds,
                  const std::vector<std::pair<int, float>>& seeds, std::vector<float>& cost,
                  std::vector<int>& prev, std::vector<std::uint8_t>& via, std::vector<int>* origin)
{
    const std::size_t n = now.price.size();
    const auto at = [](int c) { return static_cast<std::size_t>(c); };

    // A cell's own seed: its least cost, the first seed on a tie (flood's rule).
    std::map<int, std::pair<float, int>> seed_at;
    for (std::size_t s = 0; s < seeds.size(); ++s)
    {
        const int c = seeds[s].first;
        if (c < 0 || at(c) >= n || !(seeds[s].second < k_inf))
            continue;
        const auto it = seed_at.find(c);
        if (it == seed_at.end())
            seed_at.emplace(c, std::make_pair(seeds[s].second, static_cast<int>(s)));
        else if (seeds[s].second < it->second.first)
            it->second = {seeds[s].second, static_cast<int>(s)};
    }

    // Per-cell marks for this call only: a stamp, so nothing is cleared between calls.
    static thread_local std::vector<std::uint32_t> mark_moved, mark_read;
    static thread_local std::uint32_t stamp = 0;
    if (mark_moved.size() < n || stamp == std::numeric_limits<std::uint32_t>::max())
    {
        mark_moved.assign(std::max(n, mark_moved.size()), 0);
        mark_read.assign(std::max(n, mark_read.size()), 0);
        stamp = 0;
    }
    ++stamp;
    std::vector<int> moved; // cells whose cost is, or may be, no longer the prior's
    const auto move = [&](int c) {
        if (mark_moved[at(c)] == stamp)
            return false;
        mark_moved[at(c)] = stamp;
        moved.push_back(c);
        return true;
    };

    // 1. WHAT LOST ITS WALK: a cell whose own step in, or own seed, got dearer or went, and
    // every cell walked through it.
    for (const auto& [c, v] : old_seeds)
    {
        if (c < 0 || at(c) >= n || prev[at(c)] >= 0 || !std::isfinite(cost[at(c)]))
            continue;
        const auto it = seed_at.find(c);
        if (it == seed_at.end() || it->second.first > cost[at(c)])
            move(c);
    }
    for (const int c : changed)
        for (std::size_t k = 0; k < static_cast<std::size_t>(k_steps); ++k)
        {
            const int nb = was.to[at(c)][k];
            if (nb < 0 || prev[at(nb)] != c)
                continue;
            float step = k_inf;
            for (std::size_t j = 0; j < static_cast<std::size_t>(k_steps); ++j)
                if (now.to[at(c)][j] == nb && now.price[at(c)][j] > 0.0f)
                    step = std::min(step, now.price[at(c)][j]);
            if (cost[at(c)] + step > cost[at(nb)])
                move(nb);
        }
    for (std::size_t i = 0; i < moved.size(); ++i) // grows as it is walked
        for (const int nb : was.to[at(moved[i])])
            if (nb >= 0 && prev[at(nb)] == moved[i])
                move(nb);
    const std::size_t lost = moved.size();
    for (std::size_t i = 0; i < lost; ++i)
    {
        cost[at(moved[i])] = k_inf;
        prev[at(moved[i])] = -1;
    }

    // Each step INTO @p c, by its tail: the six neighbours are the same set read either way
    // (adjacent rows' road diagonals mirror each other), so a tail is a neighbour of @p c.
    const auto each_in = [&](int c, const auto& fn) {
        for (int k = 0; k < k_steps; ++k)
        {
            int dc = 0, dr = 0;
            const int from = cell_step(now.gw, now.gh, c, k, dc, dr);
            if (from < 0 || !std::isfinite(cost[at(from)]))
                continue;
            for (std::size_t j = 0; j < static_cast<std::size_t>(k_steps); ++j)
                if (now.to[at(from)][j] == c && now.price[at(from)][j] > 0.0f)
                    fn(from, j);
        }
    };

    // 2. THE COSTS: the lost cells from their edge, then everything a cheaper step or seed
    // reaches. The least fixed point is one value whatever order the queue takes.
    using entry = std::pair<float, int>;
    std::priority_queue<entry, std::vector<entry>, std::greater<entry>> pq;
    const auto offer = [&](int c, float v) {
        if (!(v < cost[at(c)]))
            return;
        cost[at(c)] = v;
        move(c);
        pq.emplace(v, c);
    };
    const auto relax_from = [&](int c, float d) {
        for (std::size_t k = 0; k < static_cast<std::size_t>(k_steps); ++k)
            if (now.price[at(c)][k] > 0.0f)
                offer(now.to[at(c)][k], d + now.price[at(c)][k]);
    };
    for (std::size_t i = 0; i < lost; ++i)
    {
        const int c = moved[i];
        float best = k_inf;
        each_in(c, [&](int from, std::size_t j) { best = std::min(best, cost[at(from)] + now.price[at(from)][j]); });
        offer(c, best);
    }
    for (const auto& [c, s] : seed_at)
        offer(c, s.first);
    for (const int c : changed)
        if (std::isfinite(cost[at(c)]))
            relax_from(c, cost[at(c)]);
    while (!pq.empty())
    {
        const entry top = pq.top();
        pq.pop();
        if (!(top.first > cost[at(top.second)]))
            relax_from(top.second, top.first);
    }

    // 3. THE PREDECESSORS, wherever one could have moved: the moved cells and their
    // neighbours, the heads of a changed step, and every seeded cell. (A cell seeded before and not
    // now either lost its walk above, or never stood on that seed.)
    std::vector<int> read;
    const auto reread = [&](int c) {
        if (c < 0 || at(c) >= n || mark_read[at(c)] == stamp)
            return;
        mark_read[at(c)] = stamp;
        read.push_back(c);
    };
    for (const int c : moved)
    {
        reread(c);
        for (const int nb : now.to[at(c)])
            reread(nb);
    }
    for (const int c : changed)
        for (std::size_t k = 0; k < static_cast<std::size_t>(k_steps); ++k)
        {
            reread(was.to[at(c)][k]);
            reread(now.to[at(c)][k]);
        }
    for (const auto& [c, s] : seed_at)
        reread(c);
    const auto seeded = [&](int c) -> int {
        const auto it = seed_at.find(c);
        return (it != seed_at.end() && it->second.first == cost[at(c)]) ? it->second.second : -1;
    };
    for (const int c : read)
    {
        int           best     = -1;
        std::uint8_t  best_via = 0;
        if (std::isfinite(cost[at(c)]) && seeded(c) < 0)
            each_in(c, [&](int from, std::size_t j) {
                if (cost[at(from)] + now.price[at(from)][j] != cost[at(c)] || from == best)
                    return; // not the walk's step; or its tail's later slot (the first one took it)
                if (best < 0 || std::make_pair(cost[at(from)], raster[at(from)])
                                    < std::make_pair(cost[at(best)], raster[at(best)]))
                {
                    best     = from;
                    best_via = now.roaded[at(from)][j];
                }
            });
        prev[at(c)] = best;
        via[at(c)]  = best_via;
    }

    // 4. THE SEED EACH CELL WALKS FROM, carried down the changed walks. A cell costs more
    // than its predecessor, so by ascending cost a predecessor is always settled first.
    if (origin == nullptr)
        return;
    for (const int c : read)
        pq.emplace(cost[at(c)], c);
    while (!pq.empty())
    {
        const int c = pq.top().second;
        pq.pop();
        const int p = prev[at(c)];
        const int o = p >= 0 ? (*origin)[at(p)] : std::isfinite(cost[at(c)]) ? seeded(c) : -1;
        if (o == (*origin)[at(c)])
            continue;
        (*origin)[at(c)] = o;
        for (const int nb : now.to[at(c)])
            if (nb >= 0 && prev[at(nb)] == c)
                pq.emplace(cost[at(nb)], nb);
    }
}

/// The cells whose steps differ between two tables of one body, ascending. Kept on the
/// world's shared slot: every field repaired between the same two tables asks for it.
const std::vector<int>& changed_steps(world& w, const std::shared_ptr<const centre_step_table>& was,
                                      const std::shared_ptr<const centre_step_table>& now)
{
    std::vector<lp_step_change>& kept = lp_route_shared_of(w).step_changes;
    for (const lp_step_change& e : kept)
        if (e.was == was && e.now == now)
            return e.cells;
    // Only changes INTO the table in force are asked again.
    kept.erase(std::remove_if(kept.begin(), kept.end(),
                              [&](const lp_step_change& e) { return e.now->body == now->body && e.now != now; }),
               kept.end());
    lp_step_change e;
    e.was = was;
    e.now = now;
    if (was != now)
        for (std::size_t c = 0; c < now->price.size(); ++c)
            if (was->price[c] != now->price[c] || was->to[c] != now->to[c] || was->roaded[c] != now->roaded[c])
                e.cells.push_back(static_cast<int>(c));
    kept.push_back(std::move(e));
    return kept.back().cells;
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

/// BL-1843 fix round: ONE COVER LEVEL's walk over the ROAD CELLS only. A step is taken
/// only across a roaded edge, from a road cell of bonus >= @p level into another; each
/// step costs @p factor x its catchment price. Seeds are (road index, starting cost, the
/// seed's tag); a road cell below the level is never seeded. Queue ordered on (cost,
/// tile id, cell), the dense walk's order. @p tag takes each road cell's seed tag (-1
/// where unreached).
void flood_level(const std::vector<entity_id>& raster, const centre_step_table& st,
                 const std::vector<float>& bonus, float level, float factor,
                 const std::vector<std::tuple<int, float, int>>& seeds, std::vector<float>& cost,
                 std::vector<int>& prev, std::vector<int>* tag)
{
    const std::size_t r = st.road_cells.size();
    cost.assign(r, k_inf);
    prev.assign(r, -1);
    if (tag != nullptr)
        tag->assign(r, -1);
    const auto ok = [&](int ri) {
        return ri >= 0 && static_cast<std::size_t>(ri) < bonus.size() && bonus[static_cast<std::size_t>(ri)] >= level;
    };
    using entry = std::tuple<float, entity_id, int>; // (cost, tile id, cell)
    std::priority_queue<entry, std::vector<entry>, std::greater<entry>> pq;
    for (const auto& [ri, v, t] : seeds)
    {
        if (!ok(ri) || !(v < cost[static_cast<std::size_t>(ri)]))
            continue;
        cost[static_cast<std::size_t>(ri)] = v;
        if (tag != nullptr)
            (*tag)[static_cast<std::size_t>(ri)] = t;
        const int cell = st.road_cells[static_cast<std::size_t>(ri)];
        pq.emplace(v, raster[static_cast<std::size_t>(cell)], cell);
    }
    while (!pq.empty())
    {
        const entry top = pq.top();
        pq.pop();
        const float d = std::get<0>(top);
        const int cell = std::get<2>(top);
        const std::size_t ci = static_cast<std::size_t>(cell);
        const int ri = st.road_index[ci];
        if (d > cost[static_cast<std::size_t>(ri)])
            continue;
        for (std::size_t k = 0; k < static_cast<std::size_t>(k_steps); ++k)
        {
            if (!st.roaded[ci][k])
                continue;
            const float step = st.price[ci][k];
            if (!(step > 0.0f))
                continue;
            const int nb = st.to[ci][k];
            const int nri = st.road_index[static_cast<std::size_t>(nb)];
            if (!ok(nri))
                continue;
            const float nd = d + factor * step;
            if (nd < cost[static_cast<std::size_t>(nri)])
            {
                cost[static_cast<std::size_t>(nri)] = nd;
                prev[static_cast<std::size_t>(nri)] = ri;
                if (tag != nullptr)
                    (*tag)[static_cast<std::size_t>(nri)] = (*tag)[static_cast<std::size_t>(ri)];
                pq.emplace(nd, raster[static_cast<std::size_t>(nb)], nb);
            }
        }
    }
}

/// The catchment price of the step @p from -> @p to (adjacent cells), 0 when none.
float step_price(const centre_step_table& st, int from, int to)
{
    const std::size_t fi = static_cast<std::size_t>(from);
    for (std::size_t k = 0; k < static_cast<std::size_t>(k_steps); ++k)
        if (st.to[fi][k] == to && st.price[fi][k] > 0.0f)
            return st.price[fi][k];
    return 0.0f;
}

/// A level walk read back: the road cells from road index @p from along @p prev to its
/// root, @p from first, as cells.
std::vector<int> walk_back_level(const centre_step_table& st, const std::vector<int>& prev, int from)
{
    std::vector<int> cells;
    for (int ri = from; ri >= 0; ri = prev[static_cast<std::size_t>(ri)])
    {
        cells.push_back(st.road_cells[static_cast<std::size_t>(ri)]);
        if (cells.size() > prev.size())
            break; // defensive: acyclic by construction
    }
    return cells;
}

/// One ROAD leg over @p cells (tile side first), walked at cover @p level: its tiles and
/// its distance, the catchment's step prices summed in the walk's own direction.
centre_route_leg level_leg(const std::vector<entity_id>& raster, const centre_step_table& st,
                           const std::vector<int>& cells, float level)
{
    centre_route_leg leg;
    leg.kind  = centre_leg_kind::road;
    leg.level = level;
    for (const int c : cells)
        leg.tiles.push_back(raster[static_cast<std::size_t>(c)]);
    for (std::size_t i = 0; i + 1 < cells.size(); ++i)
        leg.distance += step_price(st, cells[i + 1], cells[i]); // walked anchor -> tile
    return leg;
}

/// The cheapest level of the ROAD route at @p cell: (cut cost, level index), k_inf when
/// no level reaches it. A tie stays on the lower level.
std::pair<float, int> road_cut_at(const centre_route_field& f, int cell)
{
    std::pair<float, int> best{k_inf, -1};
    const std::size_t ci = static_cast<std::size_t>(cell);
    if (ci < f.road.size() && std::isfinite(f.road[ci]))
        best = {f.road[ci], 0};
    if (f.steps == nullptr || ci >= f.steps->road_index.size())
        return best;
    const int ri = f.steps->road_index[ci];
    if (ri < 0)
        return best;
    for (std::size_t k = 1; k < f.levels.size() && k - 1 < f.lvl_road.size(); ++k)
    {
        const float d = f.lvl_road[k - 1][static_cast<std::size_t>(ri)];
        if (!std::isfinite(d))
            continue;
        const float c = d / (1.0f + f.levels[k]);
        if (c < best.first)
            best = {c, static_cast<int>(k)};
    }
    return best;
}

/// The cheapest level of the HUB route at @p cell: (cut cost, level index).
std::pair<float, int> hub_cut_at(const centre_route_field& f, int cell)
{
    std::pair<float, int> best{k_inf, -1};
    const std::size_t ci = static_cast<std::size_t>(cell);
    if (ci < f.hub.size() && std::isfinite(f.hub[ci]))
        best = {f.hub[ci], 0};
    if (f.steps == nullptr || ci >= f.steps->road_index.size())
        return best;
    const int ri = f.steps->road_index[ci];
    if (ri < 0)
        return best;
    for (std::size_t k = 1; k < f.levels.size() && k - 1 < f.lvl_hub.size(); ++k)
    {
        const float c = f.lvl_hub[k - 1][static_cast<std::size_t>(ri)];
        if (c < best.first)
            best = {c, static_cast<int>(k)};
    }
    return best;
}

/// The ROAD route from @p cell to the centre at level index @p k, appended in haul
/// order; returns its distance (uncut).
float append_road_route(const std::vector<entity_id>& raster, const centre_route_field& f, int cell, int k,
                        std::vector<centre_route_leg>& out)
{
    if (k <= 0)
    {
        cut_walk(raster, walk_back(f.road_prev, cell), f.road_via, f.road, out);
        return f.road[static_cast<std::size_t>(cell)];
    }
    const int ri = f.steps->road_index[static_cast<std::size_t>(cell)];
    const std::vector<int> cells = walk_back_level(*f.steps, f.lvl_road_prev[static_cast<std::size_t>(k - 1)], ri);
    if (cells.size() >= 2)
        out.push_back(level_leg(raster, *f.steps, cells, f.levels[static_cast<std::size_t>(k)]));
    return f.lvl_road[static_cast<std::size_t>(k - 1)][static_cast<std::size_t>(ri)];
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

std::shared_ptr<const centre_step_table> centre_steps_for(world& w, entity_id body)
{
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end())
        return nullptr;
    const int gw = bit->second.grid_width, gh = bit->second.grid_height;
    const std::size_t n = static_cast<std::size_t>(std::max(0, gw)) * static_cast<std::size_t>(std::max(0, gh));
    const std::vector<entity_id>& raster = body_tile_grid(w, body);
    if (n == 0 || raster.size() < n)
        return nullptr;
    // THE ROADS ARE THE STEP TABLE'S INPUT, so it keys on the catchment's own generation
    // (bumped by every road laid, cut or migrated - world::catchment_generation) and on
    // the grid's shape: the same signals that rebuild the catchment rebuild this.
    lp_route_shared& sh = lp_route_shared_of(w);
    const auto it = sh.steps.find(body);
    if (it != sh.steps.end() && it->second.first == w.catchment_generation && it->second.second != nullptr
        && it->second.second->gw == gw && it->second.second->gh == gh)
        return it->second.second;
    std::shared_ptr<const centre_step_table> t =
        std::make_shared<const centre_step_table>(build_steps(w, raster, gw, gh, body));
    sh.steps[body] = std::make_pair(w.catchment_generation, t);
    return t;
}

centre_route_field build_centre_route_field(world& w, entity_id centre_tile,
                                            const centre_hub_pricing& pricing,
                                            const std::vector<entity_id>& refused_hubs,
                                            const centre_route_cut* cut,
                                            const centre_route_field* prior)
{
    centre_route_field f;
    const auto cit = w.tiles.find(centre_tile);
    if (cit == w.tiles.end())
        return f;
    const entity_id body = cit->second.body;
    const std::shared_ptr<const centre_step_table> stp = centre_steps_for(w, body);
    if (stp == nullptr)
        return f;
    const centre_step_table& st = *stp;
    const int gw = st.gw, gh = st.gh;
    const std::vector<entity_id>& raster = body_tile_grid(w, body);
    f.body        = body;
    f.centre_tile = centre_tile;
    f.gw          = gw;
    f.gh          = gh;
    f.pricing     = pricing;
    f.steps       = stp;

    // THE CUT SPEC's levels (BL-1843 fix round): level 0 always, then each positive cover
    // level present, ascending. A spec whose bonuses do not fit this body's road cells is
    // read as no spec (defensive: it was built for another stamp).
    const bool cut_ok = cut != nullptr && cut->road_bonus.size() == st.road_cells.size();
    static const std::vector<float> k_no_bonus;
    const std::vector<float>& bonus = cut_ok ? cut->road_bonus : k_no_bonus;
    if (cut_ok)
        for (const float c : cut->levels)
            if (c > 0.0f && std::isfinite(c) && c > f.levels.back())
                f.levels.push_back(c);
    const std::size_t nlev = f.levels.size();
    const auto hop_factor = [&](centre_leg_kind kind, entity_id from, entity_id to) {
        if (cut == nullptr || !cut->hop_factor)
            return 1.0f;
        const float v = cut->hop_factor(kind, from, to);
        return (std::isfinite(v) && v >= 0.0f) ? v : 1.0f;
    };

    // THE ROAD ROUTE, LEVEL 0: the catchment's own field from this centre.
    const int start = cell_of(w, centre_tile, body, gw, gh);
    // A prior field of this centre is repaired rather than walked again (centre_route.hpp).
    const std::size_t cells = st.price.size();
    const bool repair = prior != nullptr && start >= 0 && prior->body == body && prior->centre_tile == centre_tile
                     && prior->steps != nullptr && prior->steps->gw == gw && prior->steps->gh == gh
                     && prior->steps->price.size() == cells && prior->road.size() == cells
                     && prior->hub.size() == cells;
    static const std::vector<int> k_no_change;
    const std::vector<int>& changed = repair ? changed_steps(w, prior->steps, stp) : k_no_change;
    if (repair)
    {
        f.road      = prior->road;
        f.road_prev = prior->road_prev;
        f.road_via  = prior->road_via;
        if (!changed.empty())
            repair_flood(raster, *prior->steps, st, changed, {{start, 0.0f}}, {{start, 0.0f}}, f.road, f.road_prev,
                         f.road_via, nullptr);
    }
    else
    {
        std::vector<int> unused_origin;
        flood(raster, st, {{start, 0.0f}}, f.road, f.road_prev, f.road_via, unused_origin);
    }
    // LEVELS >= 1: the road-only walk over road tiles of cover >= the level (distance,
    // uncut; the factor is applied when the levels are compared).
    const int start_ri = (start >= 0) ? st.road_index[static_cast<std::size_t>(start)] : -1;
    f.lvl_road.resize(nlev - 1);
    f.lvl_road_prev.resize(nlev - 1);
    for (std::size_t k = 1; k < nlev; ++k)
        flood_level(raster, st, bonus, f.levels[k], 1.0f, {{start_ri, 0.0f, 0}}, f.lvl_road[k - 1],
                    f.lvl_road_prev[k - 1], nullptr);

    // THE HUBS. Each boarding hub's best partner: the centre-side hub whose road route
    // (its cheapest level) plus the hop is cheapest ON THE CUT, ties to the lower partner
    // tile (ascending, strict <).
    std::vector<centre_route_field::hub_entry> hubs;
    // BL-1843: a refused hub (held by a nation at war with the route's owner) neither
    // boards nor alights. A sorted list, so the test is a binary search.
    const auto refused = [&](entity_id t) {
        return !refused_hubs.empty() && std::binary_search(refused_hubs.begin(), refused_hubs.end(), t);
    };
    const auto consider = [&](centre_leg_kind kind, const std::vector<entity_id>& tiles,
                              const std::function<bool(std::size_t, std::size_t, float&)>& hop,
                              float per, float transfer) {
        // Each hub's own road route to the centre, read once: every other hub pairs with it.
        std::vector<int>                   at_cell(tiles.size(), -1);
        std::vector<std::pair<float, int>> to_centre(tiles.size(), {k_inf, -1});
        for (std::size_t j = 0; j < tiles.size(); ++j)
            if (!refused(tiles[j]))
            {
                at_cell[j] = cell_of(w, tiles[j], body, gw, gh);
                if (at_cell[j] >= 0)
                    to_centre[j] = road_cut_at(f, at_cell[j]);
            }
        for (std::size_t i = 0; i < tiles.size(); ++i)
        {
            centre_route_field::hub_entry e;
            e.kind = kind;
            e.tile = tiles[i];
            e.cell = at_cell[i]; // -1 when refused
            if (e.cell < 0)
                continue;
            float best = k_inf;
            for (std::size_t j = 0; j < tiles.size(); ++j)
            {
                const int pc = at_cell[j];
                const std::pair<float, int>& rc = to_centre[j];
                if (j == i || pc < 0 || !std::isfinite(rc.first))
                    continue;
                // THE CHEAP EXIT: the hop's haul is never negative, so this partner costs at
                // least its road route and the transfer, and only a cheaper one is taken.
                if (!(rc.first + transfer < best))
                    continue;
                float len = 0.0f;
                if (!hop(j, i, len)) // centre side j -> tile side i, the walks' orientation
                    continue;
                const float haul = len * per;
                const float seed = rc.first + (haul * hop_factor(kind, tiles[i], tiles[j]) + transfer);
                if (seed < best)
                {
                    best            = seed;
                    e.partner       = tiles[j];
                    e.partner_cell  = pc;
                    e.partner_level = rc.second;
                    e.link          = haul + transfer;
                    e.transfer      = transfer;
                    e.seed          = seed;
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
    // with its route's cut cost there - the tile-side road leg, at level 0 (any step,
    // factor 1) and at each cover level (road tiles of that cover, at its factor).
    std::vector<std::pair<int, float>> seeds;
    seeds.reserve(f.hubs.size());
    for (const auto& e : f.hubs)
        seeds.emplace_back(e.cell, e.seed);
    if (repair)
    {
        f.hub      = prior->hub;
        f.hub_prev = prior->hub_prev;
        f.hub_via  = prior->hub_via;
        f.hub_seed = prior->hub_seed;
        std::vector<std::pair<int, float>> old_seeds;
        old_seeds.reserve(prior->hubs.size());
        for (const auto& e : prior->hubs)
            old_seeds.emplace_back(e.cell, e.seed);
        // A hub opened or shut renumbers the entries: carry each cell's to its new number.
        // One whose hub is gone (-1) lost its walk with it, and is read again below.
        std::vector<int> renumbered(prior->hubs.size(), -1);
        bool same = prior->hubs.size() == f.hubs.size();
        for (std::size_t i = 0, j = 0; i < prior->hubs.size(); ++i) // both ascending (tile, kind)
        {
            const auto key = [](const centre_route_field::hub_entry& e) {
                return std::make_tuple(e.tile, static_cast<int>(e.kind));
            };
            while (j < f.hubs.size() && key(f.hubs[j]) < key(prior->hubs[i]))
                ++j;
            if (j < f.hubs.size() && key(f.hubs[j]) == key(prior->hubs[i]))
                renumbered[i] = static_cast<int>(j);
            same = same && renumbered[i] == static_cast<int>(i);
        }
        if (!same)
            for (int& s : f.hub_seed)
                if (s >= 0)
                    s = renumbered[static_cast<std::size_t>(s)];
        if (!changed.empty() || !same || old_seeds != seeds)
            repair_flood(raster, *prior->steps, st, changed, old_seeds, seeds, f.hub, f.hub_prev, f.hub_via,
                         &f.hub_seed);
    }
    else
        flood(raster, st, seeds, f.hub, f.hub_prev, f.hub_via, f.hub_seed);
    f.lvl_hub.resize(nlev - 1);
    f.lvl_hub_prev.resize(nlev - 1);
    f.lvl_hub_seed.resize(nlev - 1);
    if (nlev > 1)
    {
        std::vector<std::tuple<int, float, int>> lseeds;
        for (std::size_t s = 0; s < f.hubs.size(); ++s)
            lseeds.emplace_back(st.road_index[static_cast<std::size_t>(f.hubs[s].cell)], f.hubs[s].seed,
                                static_cast<int>(s));
        for (std::size_t k = 1; k < nlev; ++k)
            flood_level(raster, st, bonus, f.levels[k], 1.0f / (1.0f + f.levels[k]), lseeds, f.lvl_hub[k - 1],
                        f.lvl_hub_prev[k - 1], &f.lvl_hub_seed[k - 1]);
    }
    return f;
}

centre_route centre_route_from_field(world& w, const centre_route_field& f, entity_id tile,
                                     centre_route_pick pick, bool uncut_tile_side)
{
    centre_route r;
    r.tile        = tile;
    r.centre_tile = f.centre_tile;
    if (f.body == null_entity || f.steps == nullptr)
        return r;
    const int cell = cell_of(w, tile, f.body, f.gw, f.gh);
    if (cell < 0)
        return r;
    const std::size_t ci = static_cast<std::size_t>(cell);
    const std::vector<entity_id>& raster = body_tile_grid(w, f.body);
    std::pair<float, int> road = road_cut_at(f, cell);
    std::pair<float, int> hub  = hub_cut_at(f, cell);
    if (uncut_tile_side)
    {
        // Level 0 only on the tile's side: the catchment walk, and the hub walk at factor 1.
        road = std::isfinite(f.road[ci]) ? std::make_pair(f.road[ci], 0) : std::make_pair(k_inf, -1);
        hub  = (ci < f.hub.size() && std::isfinite(f.hub[ci])) ? std::make_pair(f.hub[ci], 0)
                                                                : std::make_pair(k_inf, -1);
    }
    if (pick == centre_route_pick::road)
        hub = {k_inf, -1};
    else if (pick == centre_route_pick::hub && !std::isfinite(hub.first))
        return r;
    if (!std::isfinite(road.first) && !std::isfinite(hub.first))
        return r;
    r.reachable     = true;
    r.road_distance = f.road[ci];
    // The cheaper on the cut by itself; a tie stays on the road. A hub pick takes the hub.
    r.via_hub = std::isfinite(hub.first) && (pick == centre_route_pick::hub || !(road.first <= hub.first));
    r.cut     = r.via_hub ? hub.first : road.first;
    if (!r.via_hub)
    {
        r.distance = append_road_route(raster, f, cell, road.second, r.legs);
        return r;
    }
    const int k = hub.second;
    const centre_route_field::hub_entry* e = nullptr;
    float tile_side = 0.0f;
    if (k <= 0)
    {
        e = &f.hubs[static_cast<std::size_t>(f.hub_seed[ci])];
        // 1. Tile -> boarding hub, along the level-0 hub walk (factor 1: labels are distance).
        const std::size_t before = r.legs.size();
        cut_walk(raster, walk_back(f.hub_prev, cell), f.hub_via, f.hub, r.legs);
        for (std::size_t i = before; i < r.legs.size(); ++i)
            tile_side += r.legs[i].distance;
    }
    else
    {
        const int ri = f.steps->road_index[ci];
        const std::size_t kk = static_cast<std::size_t>(k - 1);
        e = &f.hubs[static_cast<std::size_t>(f.lvl_hub_seed[kk][static_cast<std::size_t>(ri)])];
        const std::vector<int> cells = walk_back_level(*f.steps, f.lvl_hub_prev[kk], ri);
        if (cells.size() >= 2)
        {
            r.legs.push_back(level_leg(raster, *f.steps, cells, f.levels[static_cast<std::size_t>(k)]));
            tile_side = r.legs.back().distance;
        }
    }
    r.hub_kind = e->kind;
    // 2. The hub hop, boarding -> alighting.
    centre_route_leg hop;
    hop.kind     = e->kind;
    hop.hub_from = e->tile;
    hop.hub_to   = e->partner;
    hop.distance = e->link;
    hop.transfer = e->transfer;
    if (e->kind == centre_leg_kind::rail)
        hop.tiles = rail_leg_path(w, f.body, e->tile, e->partner, /*respect_cuts=*/true).tiles; // a -> b
    else
    {
        hop.tiles = intra_body_leg_path(w, f.body, e->partner, e->tile, leg_domain::sea).tiles; // lo -> hi
        if (!hop.tiles.empty() && hop.tiles.front() != e->tile)
            std::reverse(hop.tiles.begin(), hop.tiles.end());
    }
    r.legs.push_back(std::move(hop));
    // 3. Alighting hub -> centre, along its road route at its own level.
    const float centre_side = append_road_route(raster, f, e->partner_cell, e->partner_level, r.legs);
    // With one level and no hop cut, the cut cost IS the distance, exactly (the label);
    // otherwise the legs sum.
    const bool uncut = f.levels.size() == 1 && (e->seed == f.road[static_cast<std::size_t>(e->partner_cell)] + e->link);
    r.distance = uncut ? hub.first : tile_side + e->link + centre_side;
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
