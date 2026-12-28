#include "logistics.hpp"
#include "lp_bill.hpp"       // lp_route_shared: where the hop tables are held
#include "world_threads.hpp" // BL-1900: the process-wide worker cap
#include "fronts.hpp" // reanchor_fronts: a bridge moves a span
#include "war.hpp" // BL-1505: at_war
#include "river_generation.hpp"
#include "hex_neighbors.hpp" // BL-1186: a port reaches its sea across any hex side
#include "road_generation.hpp" // BL-1230: kMaxCrossingTiles, the strait a road crosses
#include "stance.hpp" // BL-1255: is_hostile, the rail cut reads declared hostility
#include <array>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <queue>
#include <set>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

/// Sea-leg traversal cost for an ocean tile — costlier than any land landform, so A*
/// prefers a land route and only crosses water when it must. A calibration constant.
constexpr float sea_leg_cost = 2.5f;

/// The anchor TILE set — every city, plus every built-and-active port / inland
/// logistics hub — exactly `is_supply_anchor`'s predicate, collected once rather
/// than probed per tile. It is PLACEMENT's distance rule: `body_reach_field` is its
/// one consumer, per BL-325 ruling 3 ("no second distance/anchor model").
///
/// It is NOT a Logistic Point model and must not become one again (BL-1352): points
/// are made by hubs, stations and ports on a nation's ground, never by a city.
std::unordered_set<entity_id> collect_anchor_tile_set(const world& w)
{
    std::unordered_set<entity_id> anchor_tiles;
    for (const auto& [centre, ctile] : w.population_centre_tile)
    {
        (void)centre;
        anchor_tiles.insert(ctile);
    }
    for (const auto& [bid, bc] : w.buildings)
    {
        (void)bid;
        if ((bc.type == building_type::port || bc.type == building_type::inland_logistics_hub)
            && bc.ticks_remaining <= 0 && !bc.decommissioned)
            anchor_tiles.insert(bc.tile);
    }
    return anchor_tiles;
}

/// Raster index for (col, row) with the column wrapped into [0, gw). Mirrors
/// nation_generation.cpp's raster_idx so the two share one grid convention.
inline int raster_idx(int col, int row, int gw)
{
    return ((col % gw) + gw) % gw + row * gw;
}


/// Lowest-cost-first priority-queue entry (mirrors nation_generation's bfs_entry).
struct pq_entry
{
    float cost;
    int   col;
    int   row;
    bool operator>(const pq_entry& o) const { return cost > o.cost; }
};

} // namespace

/// EVERY HOP OF ONE BODY, PRICED ONCE (Ben, 2026-12-23: a faster month that moves no world).
/// Each path flood reads the same six steps out of the same cells and used to look up both
/// tiles and price the hop again, for every flood. Per cell and step (`flood_step`'s order):
/// where it lands (-1: no such step), its price toward the settled cell (`flood_edge_cost`),
/// the same with no river (the reach field's), and whether it is a bridge. A pure function
/// of the body's tiles; derived, never saved, never hashed.
struct flood_hop_table
{
    static constexpr int steps = 6;
    int gw = 0, gh = 0;
    std::vector<int>          to;
    std::vector<float>        cost, dry_cost;
    std::vector<std::uint8_t> bridge;
    std::vector<std::uint8_t> water; ///< per cell
    bool operator==(const flood_hop_table&) const = default;
};

float landform_logistics_cost(terrain_landform lf)
{
    switch (lf)
    {
        case terrain_landform::plains:   return 1.0f;
        case terrain_landform::highland: return 1.25f;
        case terrain_landform::mountain: return 2.0f;
        case terrain_landform::canyon:   return 1.5f;
        case terrain_landform::valley:   return 1.1f;
        case terrain_landform::crater:   return 1.3f;
        case terrain_landform::rift:     return 1.6f;
    }
    return 1.0f;
}

float road_traversal_multiplier(std::uint8_t tier)
{
    // Each tier cuts the traversal cost; tier 0 = 1.0. 1/(1 + 0.5*tier): Track(1) ~0.67,
    // Road(2) 0.50, Highway(3) 0.40 — diminishing returns up the ladder (BL-172).
    return 1.0f / (1.0f + 0.5f * static_cast<float>(tier));
}

float road_edge_node_cost(const tile_component& tc, std::uint8_t tier)
{
    // A BRIDGE IS ROAD, NOT WATER (BL-1340, Ben 2026-10-17). Where a roaded edge spans
    // water, the water node is priced as the road's own deck — so neither the sea leg nor
    // a sea lane is read there, and the crossing costs its tier's price.
    if (tier > 0 && is_water(tc.substrate))
        return k_bridge_deck_cost;
    return tile_traversal_cost(tc);
}

float edge_traversal_cost(const tile_component& from, const tile_component& to, int side,
                          bool read_river)
{
    const std::uint8_t tier = road_tier_on_side(from, side);
    const float river = (read_river && side >= 0) ? river_edge_discount(from, side) : 1.0f;
    return 0.5f * (road_edge_node_cost(from, tier) + road_edge_node_cost(to, tier))
           * river * road_traversal_multiplier(tier);
}

float road_edge_discount(const tile_component& from, int side)
{
    // BL-1340 — THE LADDER MOVED TO THE EDGE (LOGISTICS.md § 4). The same
    // `road_traversal_multiplier` the node used to carry, read of the one crossing the hop
    // makes. SYMMETRIC by the mirror invariant: the facing side of the tile being entered
    // holds the same tier, so a road prices the hop the same way round — a river is what
    // makes a path directed, never a road.
    return road_traversal_multiplier(road_tier_on_side(from, side));
}

static float sea_lane_traversal_multiplier(std::uint8_t lane_level)
{
    // THE LANE READS AS THE LAND STAMP READS THE SAME COUNT (LOGISTICS.md § 4b): a leg
    // earns its lane at `sea_lane_tier1_uses` (4), and four uses is the count the ancient
    // stamp turns into a ROAD (`kAncientRoadUses`, § 4a) -- so the lane's one rung is the
    // road ladder's second rung on the water, road_traversal_multiplier(2) = x0.50. The sea
    // leg's 2.5 becomes 1.25 along a lane: still dearer than plains, cheaper than a rift.
    return lane_level > 0 ? road_traversal_multiplier(2) : 1.0f;
}

/// A tile's traversal cost: ocean = sea leg, land = landform cost, the sea scaled by any
/// lane on it. The per-node weight; an edge cost is the average of its two nodes, times
/// that edge's river and road discounts (A* and body_reach_field's Dijkstra both do this
/// — see their own comments). BL-1340: the ROAD discount is no longer here, because a
/// road is an edge between two tiles and never a property of one.
///
/// PROMOTED OUT OF the anonymous namespace above for BL-470 (unit march seam):
/// run_unit_march (economy_system.cpp) spends a marching unit's march points
/// against this SAME per-tile weight, one hop at a time, rather than inventing
/// a second traversal-cost model. `sea_leg_cost` stays private to this file —
/// the only caller outside it reads land tiles a unit can actually stand on.
float tile_traversal_cost(const tile_component& tc)
{
    const float base = is_water(tc.substrate) // BL-516: water of any kind is the sea-mode leg
                           ? sea_leg_cost
                           : landform_logistics_cost(tc.landform);
    // BL-1098: a sea lane discounts the water it lies on (only ever stamped on water - the
    // sea, or a lake a port lays one over, NR-1061; a land tile's lane_level is always 0,
    // so this factor is 1 there).
    return base * sea_lane_traversal_multiplier(tc.lane_level);
}


// ---------------------------------------------------------------------------
// Road edges (BL-1340) — LOGISTICS.md § 4. A road is an edge between two tiles
// ---------------------------------------------------------------------------
// Both halves of a crossing are written together (`lay_road_edge`), every count
// reads the canonical half only (`count_road_edges`), and the two halves agreeing
// is asserted rather than assumed (`road_edges_mirrored`).

namespace {

/// (body, grid_y, grid_x) -> tile, over a CONST world: the neighbour lookup the two
/// const readers below need, built in a std::map so the walk order is the raster's and
/// no unordered-map layout can reach the answer.
std::map<std::tuple<entity_id, int, int>, entity_id> road_tile_index(const world& w)
{
    std::map<std::tuple<entity_id, int, int>, entity_id> idx;
    for (const auto& [tid, tc] : w.tiles)
        idx.emplace(std::make_tuple(tc.body, tc.grid_y, tc.grid_x), tid);
    return idx;
}

/// The grid width of @p body, or 0 if unknown — the east-west wrap's modulus.
int road_grid_width(const world& w, entity_id body)
{
    const auto bit = w.bodies.find(body);
    return bit != w.bodies.end() ? bit->second.grid_width : 0;
}

/// The neighbour of (@p gx, @p gy) across hex side @p side on a @p gw x @p gh grid, with
/// the east-west wrap and no vertical wrap. Returns false where the row does not exist.
bool road_neighbour_cell(int gx, int gy, int side, int gw, int gh, int& nx, int& ny)
{
    if (side < 0 || side > 5 || gw <= 0)
        return false;
    const hex_neighbors::coord c = hex_neighbors::neighbour(gx, gy, side);
    if (c.gy < 0 || (gh > 0 && c.gy >= gh))
        return false;
    nx = ((c.gx % gw) + gw) % gw;
    ny = c.gy;
    return true;
}

} // namespace

int road_side_between(const world& w, entity_id a, entity_id b)
{
    const auto ait = w.tiles.find(a);
    const auto bit = w.tiles.find(b);
    if (ait == w.tiles.end() || bit == w.tiles.end() || ait->second.body != bit->second.body)
        return -1;
    const int gw = road_grid_width(w, ait->second.body);
    int dc = bit->second.grid_x - ait->second.grid_x;
    if (gw > 1) // the east-west cylinder wrap
    {
        if (dc > 1)  dc -= gw;
        if (dc < -1) dc += gw;
    }
    return hex_side_for_offset(dc, bit->second.grid_y - ait->second.grid_y,
                               (ait->second.grid_y & 1) != 0);
}

entity_id road_edge_neighbour(const world& w, entity_id tile, int side)
{
    const auto tit = w.tiles.find(tile);
    if (tit == w.tiles.end())
        return null_entity;
    const auto bit = w.bodies.find(tit->second.body);
    if (bit == w.bodies.end())
        return null_entity;
    const int gw = bit->second.grid_width, gh = bit->second.grid_height;
    int nx = 0, ny = 0;
    if (!road_neighbour_cell(tit->second.grid_x, tit->second.grid_y, side, gw, gh, nx, ny))
        return null_entity;
    const auto git = w.body_tile_index.find(tit->second.body);
    if (git != w.body_tile_index.end())
    {
        const std::size_t idx = static_cast<std::size_t>(ny) * static_cast<std::size_t>(gw)
                              + static_cast<std::size_t>(nx);
        return idx < git->second.size() ? git->second[idx] : null_entity;
    }
    // No warm raster (a const caller cannot build one): one scan, and the answer is the
    // same tile either way — a body holds one tile per cell.
    for (const auto& [tid, tc] : w.tiles)
        if (tc.body == tit->second.body && tc.grid_x == nx && tc.grid_y == ny)
            return tid;
    return null_entity;
}

entity_id road_edge_neighbour(world& w, entity_id tile, int side)
{
    const auto tit = w.tiles.find(tile);
    if (tit == w.tiles.end())
        return null_entity;
    body_tile_grid(w, tit->second.body); // warm the raster, then read it const
    return road_edge_neighbour(static_cast<const world&>(w), tile, side);
}

bool lay_road_edge(world& w, entity_id tile, int side, std::uint8_t tier)
{
    // BL-1346: the catchment reads the roads, so laying one moves the field. Bumped
    // here rather than in `invalidate_logistics_caches`, which fires for reasons the
    // catchment does not read (see world::catchment_generation).
    ++w.catchment_generation;

    if (side < 0 || side > 5 || tier == 0 || tier > 3)
        return false;
    const auto tit = w.tiles.find(tile);
    if (tit == w.tiles.end())
        return false;
    // EVERY SIDE MAY CARRY A ROAD (Ben, 2026-12-10, BL-1862; it overturned the four-sides
    // rule of 2026-10-17): the walks step a road diagonal wherever one is laid, so no side
    // is a receipt. The one predicate stays asked here so a future rule lands in one place.
    if (!road_side_is_crossable(side, tit->second.grid_y))
        return false;
    const entity_id other = road_edge_neighbour(w, tile, side);
    if (other == null_entity)
        return false; // a road to nowhere cannot be expressed (LOGISTICS.md § 4)
    const auto oit = w.tiles.find(other);
    if (oit == w.tiles.end())
        return false;
    // EITHER END MAY BE WATER (Ben, 2026-10-17): a run of such edges is a bridge. The old
    // BL-516 refusal — "a road is a land feature" — was a statement about a road being a
    // TILE property; an edge between two centres can span the water between them.
    if (road_tier_on_side(tit->second, side) >= tier)
        return false; // raises only — max on overlap
    // A BRIDGE OPENS A SPAN (Ben, 2026-11-09; MILITARY.md § Fronts): a water tile taking
    // its first road becomes front ground, so the front cache must re-derive here. Else a
    // run that loaded after the bridge and one that did not would hold different spans.
    const bool opens_span = (is_water(tit->second.substrate) && !tile_has_road(tit->second))
                         || (is_water(oit->second.substrate) && !tile_has_road(oit->second));
    // A SAVE NEVER HOLDS A KEY ON A MOVED FRONT (the rule `occupy_on_entry`'s pass keeps,
    // fronts.hpp): the road verb is instant and a save can land before the next day's
    // re-anchor, and a load has no old fronts to remap a key against. So the keys are
    // remapped around the write. Only where one is stored: generation lays its bridges
    // before any exists, and needs no derivation per tile.
    bool key_stored = opens_span && !w.front_orders.empty();
    if (opens_span && !key_stored)
        for (const auto& [uid, u] : w.units)
            if (u.front != null_entity)
            {
                (void)uid;
                key_stored = true; // an existence test: the walk's order cannot reach it
                break;
            }
    if (key_stored)
        reanchor_fronts(w); // the old fronts, before the write
    if (opens_span)
        ++w.territory_generation;
    set_road_tier_on_side(tit->second, side, tier);
    set_road_tier_on_side(oit->second, opposite_hex_side(side), tier);
    if (key_stored)
        reanchor_fronts(w);
    return true;
}

int count_road_edges(const world& w, int* per_tier)
{
    if (per_tier != nullptr)
        per_tier[0] = per_tier[1] = per_tier[2] = 0;
    int total = 0;
    // THE CANONICAL HALF: sides 0-2 (E, NE, NW). Every edge is side 0, 1 or 2 of exactly
    // one of its two tiles, so this sees each crossing once — a walk over all six sides
    // would count every one of them twice.
    for (const auto& [tid, tc] : w.tiles)
    {
        (void)tid;
        for (int s = 0; s < 3; ++s)
        {
            const std::uint8_t t = road_tier_on_side(tc, s);
            if (t == 0)
                continue;
            ++total;
            if (per_tier != nullptr && t <= 3)
                ++per_tier[t - 1];
        }
    }
    return total;
}

std::map<entity_id, std::array<int, 3>> count_road_edges_by_nation(const world& w)
{
    std::map<entity_id, std::array<int, 3>> out;
    const auto idx = road_tile_index(w);
    const auto holder = [&](entity_id t) {
        const auto it = w.tile_to_nation.find(t);
        return it != w.tile_to_nation.end() ? it->second : null_entity;
    };
    // The canonical half (sides 0-2) counts each crossing once; the OWNER is this tile's
    // nation, or the far end's where this ground is unowned (see the header).
    for (const auto& [tid, tc] : w.tiles)
    {
        const int gw = road_grid_width(w, tc.body);
        const auto bit = w.bodies.find(tc.body);
        const int gh = bit != w.bodies.end() ? bit->second.grid_height : 0;
        for (int s = 0; s < 3; ++s)
        {
            const std::uint8_t tier = road_tier_on_side(tc, s);
            if (tier == 0 || tier > 3)
                continue;
            entity_id owner = holder(tid);
            if (owner == null_entity)
            {
                int nx = 0, ny = 0;
                if (road_neighbour_cell(tc.grid_x, tc.grid_y, s, gw, gh, nx, ny))
                {
                    const auto nit = idx.find(std::make_tuple(tc.body, ny, nx));
                    if (nit != idx.end())
                        owner = holder(nit->second);
                }
            }
            if (owner == null_entity)
                continue; // a road nobody holds is nobody's to maintain
            ++out[owner][static_cast<std::size_t>(tier) - 1];
        }
    }
    return out;
}

bool road_edges_mirrored(const world& w, entity_id* bad_tile)
{
    const auto idx = road_tile_index(w);
    std::map<entity_id, const tile_component*> ordered; // tile-id order: the first offender is stable
    for (const auto& [tid, tc] : w.tiles)
        ordered.emplace(tid, &tc);
    for (const auto& [tid, tcp] : ordered)
    {
        const tile_component& tc = *tcp;
        const int gw = road_grid_width(w, tc.body);
        const auto bit = w.bodies.find(tc.body);
        const int gh = bit != w.bodies.end() ? bit->second.grid_height : 0;
        for (int s = 0; s < 6; ++s)
        {
            int nx = 0, ny = 0;
            if (!road_neighbour_cell(tc.grid_x, tc.grid_y, s, gw, gh, nx, ny))
                continue; // no neighbour that way: nothing to agree with
            const auto nit = idx.find(std::make_tuple(tc.body, ny, nx));
            if (nit == idx.end())
                continue; // the cell is absent from the world (a hand-built fixture)
            const auto ntc = w.tiles.find(nit->second);
            if (ntc == w.tiles.end())
                continue;
            if (road_tier_on_side(tc, s) != road_tier_on_side(ntc->second, opposite_hex_side(s)))
            {
                if (bad_tile != nullptr)
                    *bad_tile = tid;
                return false;
            }
        }
    }
    return true;
}

const std::vector<entity_id>& body_tile_grid(world& w, entity_id body)
{
    const auto it = w.body_tile_index.find(body);
    if (it != w.body_tile_index.end())
        return it->second;

    std::vector<entity_id> grid;
    const auto bit = w.bodies.find(body);
    if (bit != w.bodies.end())
    {
        const int gw = bit->second.grid_width;
        const int gh = bit->second.grid_height;
        if (gw > 0 && gh > 0)
        {
            grid.assign(static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh), null_entity);
            for (const auto& [tid, tc] : w.tiles)
            {
                if (tc.body != body)
                    continue;
                if (tc.grid_x < 0 || tc.grid_x >= gw || tc.grid_y < 0 || tc.grid_y >= gh)
                    continue;
                grid[static_cast<std::size_t>(tc.grid_y) * static_cast<std::size_t>(gw)
                     + static_cast<std::size_t>(tc.grid_x)] = tid;
            }
        }
    }
    const auto ins = w.body_tile_index.emplace(body, std::move(grid));
    return ins.first->second;
}

namespace {

/// 4-cardinal offsets, matching nation_generation::cardinal_neighbours (N, S, W, E).
constexpr int k_flood_off_dc[4] = {  0,  0, -1, 1 };
constexpr int k_flood_off_dr[4] = { -1,  1,  0, 0 };

/// Steps a flood tries from each cell (BL-1862, Ben 2026-12-10): the four cardinal
/// offsets above, then the two ROAD DIAGONALS of the cell's row (`road_diagonal_side`).
constexpr int k_flood_steps = 6;

/// Flood step @p i (0..k_flood_steps-1) out of @p cur_tc on row @p row: writes the
/// unwrapped offset and answers whether the step may be taken. Steps 0-3 are the cardinal
/// four, always offered; 4-5 the two diagonals, offered ONLY across a side of the cell
/// that carries a road (the mirror invariant puts the same tier on the facing side). A
/// fixed order, so every flood stays byte-identical run to run.
inline bool flood_step(const tile_component& cur_tc, int row, int i, int& dc, int& dr)
{
    if (i < 4)
    {
        dc = k_flood_off_dc[i];
        dr = k_flood_off_dr[i];
        return true;
    }
    const int k = i - 4;
    if (road_tier_on_side(cur_tc, road_diagonal_side(k, row)) == 0)
        return false;
    dc = road_diagonal_dc(row);
    dr = road_diagonal_dr(k);
    return true;
}

/// THE DIRECTED EDGE both intra-body floods relax (flood_field_for and, BL-1117,
/// build_lp_anchor_field). A flood grows outward from its anchor, but what it
/// prices is TRAVEL TOWARD the anchor (BL-1126, path cost reads the cache;
/// LOGISTICS.md § 1: a path is directed, and its cost is always origin ->
/// destination). So reaching neighbour @p n_tc (row @p n_row) from the settled
/// cell @p cur_tc along offset @p i prices the hop n -> settled:
/// the mean of the two node weights, times the river discount of the side of
/// @p n_tc the hop LEAVES by (river_edge_discount reads the tile being left;
/// downstream is cheaper than upstream). A field anchored at D then holds, at
/// every cell O, the cost of travelling O -> D, which is what intra_body_path(O,
/// D) reads. Both floods share this one expression so they cannot disagree.
inline float flood_edge_cost(const tile_component& cur_tc, const tile_component& n_tc,
                             int n_row, int dc, int dr)
{
    // ONE HOP PRICE, held in `edge_traversal_cost` (BL-1340) so no reader can drift from
    // another: the mean of the two node weights, the river discount of the side LEFT
    // (directed), the ROAD discount of the crossing (symmetric), and a water node of a
    // roaded edge priced as the bridge deck. The hop runs n -> settled: the reverse of
    // offset (dc, dr), from n's row parity.
    const int hex_side = hex_side_for_offset(-dc, -dr, (n_row & 1) != 0);
    return edge_traversal_cost(n_tc, cur_tc, hex_side);
}

/// BL-1340: does the crossing between the settled cell and neighbour @p n_tc (reached by
/// offset (dc, dr) out of the settled cell, @p n_tc on row @p n_row) carry a road? A LAND
/// leg crosses water only on a bridge — that is what a bridge is for — so the water gates
/// below read this rather than refusing every water hop (BL-1125 refused them all, before
/// a bridge existed).
inline bool flood_edge_is_bridge(const tile_component& n_tc, int n_row, int dc, int dr)
{
    const int hex_side = hex_side_for_offset(-dc, -dr, (n_row & 1) != 0);
    return road_tier_on_side(n_tc, hex_side) > 0;
}

/// The tile of every raster cell of @p grid (nullptr for an absent cell or one the
/// tile map does not hold), looked up once. A flood reads each cell's tile from
/// several hops; reading it here instead moves no answer.
std::vector<const tile_component*> flood_tile_raster(const world& w, const std::vector<entity_id>& grid,
                                                     int total)
{
    std::vector<const tile_component*> cells(static_cast<std::size_t>(total), nullptr);
    for (std::size_t i = 0; i < cells.size() && i < grid.size(); ++i)
    {
        const entity_id tid = grid[i];
        if (tid == null_entity)
            continue;
        const auto tit = w.tiles.find(tid);
        if (tit != w.tiles.end())
            cells[i] = &tit->second;
    }
    return cells;
}

/// Read cell @p idx's hops off its tile and its neighbours' into @p h.
template <class TileAt>
void read_hops(flood_hop_table& h, const TileAt& tile_at, int idx)
{
    const int row = idx / h.gw, col = idx % h.gw;
    const tile_component* cur = tile_at(idx);
    h.water[static_cast<std::size_t>(idx)] = (cur != nullptr && is_water(cur->substrate)) ? 1 : 0;
    for (int i = 0; i < flood_hop_table::steps; ++i)
    {
        const std::size_t k = static_cast<std::size_t>(idx * flood_hop_table::steps + i);
        h.to[k]       = -1;
        h.cost[k]     = 0.0f;
        h.dry_cost[k] = 0.0f;
        h.bridge[k]   = 0;
        int dc = 0, dr = 0;
        if (cur == nullptr || !flood_step(*cur, row, i, dc, dr))
            continue; // absent, or a diagonal with no road across it (BL-1862)
        const int nr = row + dr;
        if (nr < 0 || nr >= h.gh)
            continue;
        const int nidx = raster_idx(col + dc, nr, h.gw);
        const tile_component* n = tile_at(nidx);
        if (n == nullptr)
            continue; // absent grid cell — impassable
        h.to[k]       = nidx;
        h.cost[k]     = flood_edge_cost(*cur, *n, nr, dc, dr);
        h.dry_cost[k] = edge_traversal_cost(*n, *cur, hex_side_for_offset(-dc, -dr, (nr & 1) != 0),
                                            /*read_river=*/false);
        h.bridge[k]   = flood_edge_is_bridge(*n, nr, dc, dr) ? 1 : 0;
    }
}

flood_hop_table build_flood_hops(const world& w, int gw, int gh, const std::vector<entity_id>& grid)
{
    flood_hop_table h;
    h.gw = gw;
    h.gh = gh;
    const std::size_t total = static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh);
    h.to.assign(total * flood_hop_table::steps, -1);
    h.cost.assign(total * flood_hop_table::steps, 0.0f);
    h.dry_cost.assign(total * flood_hop_table::steps, 0.0f);
    h.bridge.assign(total * flood_hop_table::steps, 0);
    h.water.assign(total, 0);
    const std::vector<const tile_component*> cells = flood_tile_raster(w, grid, gw * gh);
    const auto tile_at = [&cells](int i) { return cells[static_cast<std::size_t>(i)]; };
    for (int i = 0; i < gw * gh; ++i)
        read_hops(h, tile_at, i);
    return h;
}

/// @p body's hop table as its tiles stand: held while no cache is dropped and no road laid
/// (`lp_tile_stamp`). Never called from a worker (it fills the cache).
const flood_hop_table& flood_hops(world& w, entity_id body, int gw, int gh, const std::vector<entity_id>& grid)
{
    auto& [stamp, held] = lp_route_shared_of(w).flood_hops[body];
    const lp_tile_stamp now = lp_tile_stamp_of(w);
    if (held == nullptr || !(stamp == now) || held->gw != gw || held->gh != gh)
    {
        held  = std::make_shared<flood_hop_table>(build_flood_hops(w, gw, gh, grid));
        stamp = now;
    }
    return *held;
}

/// THE FLOOD every field but a sea leg's is: Dijkstra outward from @p anchor_tc over @p h.
/// @p land_only refuses water entered other than by a bridge (BL-1340); @p closed(cell, next)
/// refuses a hop for its own reason (BL-1505: a warring front). The steps are tried and the
/// labels pushed in one fixed order: which of two equal routes a cell keeps is the heap's
/// call, so the order is part of the answer.
template <class Closed>
logistics_flood_field flood_over_hops(const flood_hop_table& h, const tile_component& anchor_tc,
                                      bool land_only, const Closed& closed)
{
    struct entry
    {
        float cost;
        int   idx;
        bool operator>(const entry& o) const { return cost > o.cost; }
    };
    logistics_flood_field f;
    const std::size_t total = static_cast<std::size_t>(h.gw) * static_cast<std::size_t>(h.gh);
    f.dist.assign(total, 1e30f);
    f.came_from.assign(total, -1);
    f.crossed.assign(total, 0);
    std::vector<char> settled(total, 0);
    f.anchor_idx = raster_idx(anchor_tc.grid_x, anchor_tc.grid_y, h.gw);
    f.dist[static_cast<std::size_t>(f.anchor_idx)]    = 0.0f;
    f.crossed[static_cast<std::size_t>(f.anchor_idx)] = is_water(anchor_tc.substrate) ? 1 : 0; // BL-516
    std::priority_queue<entry, std::vector<entry>, std::greater<entry>> pq;
    pq.push({ 0.0f, f.anchor_idx });
    while (!pq.empty())
    {
        const std::size_t idx = static_cast<std::size_t>(pq.top().idx);
        pq.pop();
        if (settled[idx])
            continue;
        settled[idx] = 1;
        const std::size_t first = idx * flood_hop_table::steps;
        for (std::size_t k = first; k < first + flood_hop_table::steps; ++k)
        {
            if (h.to[k] < 0)
                continue;
            const std::size_t n = static_cast<std::size_t>(h.to[k]);
            if (settled[n])
                continue;
            if (land_only && h.water[n] && !h.bridge[k])
                continue; // a land leg enters water only across a bridge (BL-1340)
            if (closed(static_cast<int>(idx), h.to[k]))
                continue;
            const float nd = f.dist[idx] + h.cost[k];
            if (nd < f.dist[n])
            {
                f.dist[n]      = nd;
                f.crossed[n]   = (f.crossed[idx] || h.water[n]) ? 1 : 0;
                f.came_from[n] = static_cast<int>(idx);
                pq.push({ nd, h.to[k] });
            }
        }
    }
    return f;
}

/// Fetch or build the COMPLETED flood field anchored at @p anchor_tile — the
/// full Dijkstra the pair search used to run per endpoint pair, run once and
/// kept on `world.logistics_flood_fields` (2026-08-25 warm-start stall).
/// dispatch_convoys prices hundreds of origins against the same few
/// destination centres, and rival place_road (BL-599) clears the pair cache at
/// tick rate, so the per-pair searches re-flooded the grid hundreds of times
/// every econ tick — the 2026-08-12 AppHangB1 disease with a new carrier.
///
/// A Dijkstra (the "A*" name carried no heuristic) with no early exit; a settled
/// node's parent is final. THE FIELD IS A DESTINATION'S (BL-1126): every edge is
/// priced as the hop TOWARD the anchor (`flood_edge_cost`), so `dist[i]` is the
/// cost of travelling cell i -> anchor and `came_from[i]` is cell i's next hop
/// on that route. `intra_body_path(o, d)` reads d's field at o, never o's field
/// at d — the two differ wherever a river discounts an edge one way only.
/// The unconfined flood anchored at @p anchor_tc, built and returned without
/// touching any cache: a pure function of the body's tiles, so it may run on a
/// worker thread (rewarm_flood_fields) and give the field the lazy path would.
logistics_flood_field build_unconfined_flood(const flood_hop_table& hops, const tile_component& anchor_tc)
{
    return flood_over_hops(hops, anchor_tc, /*land_only=*/false, [](int, int) { return false; });
}

const logistics_flood_field& flood_field_for(world& w, entity_id body, entity_id anchor_tile,
                                             int gw, int gh,
                                             const std::vector<entity_id>& grid,
                                             const tile_component& anchor_tc)
{
    const auto key = std::make_pair(body, anchor_tile);
    auto fit = w.logistics_flood_fields.find(key);
    if (fit == w.logistics_flood_fields.end())
        fit = w.logistics_flood_fields
                  .emplace(key, build_unconfined_flood(flood_hops(w, body, gw, gh, grid), anchor_tc))
                  .first;
    fit->second.asked = true; // bookkeeping only (rewarm_flood_fields)
    return fit->second;
}

} // namespace

std::vector<std::pair<int, float>> bounded_cost_to_tile(world& w, entity_id body,
                                                        entity_id anchor_tile, float max_cost,
                                                        bool land_only)
{
    std::vector<std::pair<int, float>> out;
    const auto bit = w.bodies.find(body);
    const auto ait = w.tiles.find(anchor_tile);
    if (bit == w.bodies.end() || ait == w.tiles.end() || ait->second.body != body)
        return out;
    const int gw = bit->second.grid_width;
    const int gh = bit->second.grid_height;
    if (gw <= 0 || gh <= 0)
        return out;
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    if (static_cast<int>(grid.size()) < gw * gh)
        return out;

    const auto tile_at = [&](int idx) -> const tile_component* {
        const entity_id tid = grid[static_cast<std::size_t>(idx)];
        if (tid == null_entity)
            return nullptr;
        const auto tit = w.tiles.find(tid);
        return (tit != w.tiles.end()) ? &tit->second : nullptr;
    };

    // The same Dijkstra as flood_field_for, over the same directed edge, cut
    // off at max_cost: a node is pushed only when its cost is within reach, so
    // the walk visits the reach and nothing beyond it. Not cached.
    const int total = gw * gh;
    std::vector<float> dist(static_cast<std::size_t>(total), 1e30f);
    std::vector<char>  settled(static_cast<std::size_t>(total), 0);
    const int ac = ait->second.grid_x, ar = ait->second.grid_y;
    dist[static_cast<std::size_t>(raster_idx(ac, ar, gw))] = 0.0f;
    std::priority_queue<pq_entry, std::vector<pq_entry>, std::greater<pq_entry>> pq;
    pq.push({ 0.0f, ac, ar });
    while (!pq.empty())
    {
        const pq_entry cur = pq.top();
        pq.pop();
        const int idx = raster_idx(cur.col, cur.row, gw);
        if (settled[static_cast<std::size_t>(idx)])
            continue;
        settled[static_cast<std::size_t>(idx)] = 1;
        out.emplace_back(idx, dist[static_cast<std::size_t>(idx)]);

        const tile_component* cur_tc = tile_at(idx);
        if (!cur_tc)
            continue;
        for (int i = 0; i < k_flood_steps; ++i)
        {
            int dc = 0, dr = 0;
            if (!flood_step(*cur_tc, cur.row, i, dc, dr))
                continue; // a diagonal with no road across it (BL-1862)
            const int nr = cur.row + dr;
            if (nr < 0 || nr >= gh)
                continue;
            const int nc = ((cur.col + dc) % gw + gw) % gw;
            const int nidx = raster_idx(nc, nr, gw);
            if (settled[static_cast<std::size_t>(nidx)])
                continue;
            const tile_component* n_tc = tile_at(nidx);
            if (!n_tc)
                continue;
            if (land_only && is_water(n_tc->substrate) && !flood_edge_is_bridge(*n_tc, nr, dc, dr))
                continue; // BL-1125: no water hop without a port at both ends — OR a
                          // bridge (BL-1340, Ben 2026-10-17), which is what one is for
            const float nd = dist[static_cast<std::size_t>(idx)]
                           + flood_edge_cost(*cur_tc, *n_tc, nr, dc, dr);
            if (nd <= max_cost && nd < dist[static_cast<std::size_t>(nidx)])
            {
                dist[static_cast<std::size_t>(nidx)] = nd;
                pq.push({ nd, nc, nr });
            }
        }
    }
    return out;
}

const logistics_path& intra_body_path(world& w, entity_id body, entity_id src_tile,
                                      entity_id dst_tile)
{
    logistics_path res;

    // THE ORDERED PAIR (BL-1126, path cost reads the cache). A path is directed
    // (LOGISTICS.md § 1): a river discounts an edge one way only, so src -> dst
    // and dst -> src are two answers, and the key names which one this is.
    const auto key = std::make_tuple(body, src_tile, dst_tile);
    const auto cit = w.astar_cost_cache.find(key);
    if (cit != w.astar_cost_cache.end())
        return cit->second;

    const auto bit = w.bodies.find(body);
    const auto sit = w.tiles.find(src_tile);
    const auto dit = w.tiles.find(dst_tile);
    if (bit == w.bodies.end() || sit == w.tiles.end() || dit == w.tiles.end()
        || sit->second.body != body || dit->second.body != body)
    {
        // unreachable / unknown endpoints
        return w.astar_cost_cache.emplace(key, std::move(res)).first->second;
    }

    const int gw = bit->second.grid_width;
    const int gh = bit->second.grid_height;
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    if (gw <= 0 || gh <= 0 || grid.empty())
        return w.astar_cost_cache.emplace(key, std::move(res)).first->second;

    if (src_tile == dst_tile)
    {
        res.reachable     = true;
        res.cost          = 0.0f;
        res.crosses_ocean = is_water(sit->second.substrate); // BL-516
        res.tiles         = { src_tile };
        return w.astar_cost_cache.emplace(key, std::move(res)).first->second;
    }

    // ONE WAY ONLY: the DESTINATION's completed flood field (2026-08-25 — see
    // flood_field_for), built if absent, read at the origin. Never the origin's
    // field, even when it exists: that field prices the reverse route, and
    // answering from whichever field happened to be cached made the cost a
    // function of cache state, so a loaded game (caches empty) re-derived some
    // pairs the other way round and continued differently (lp_anchor_field_check
    // L1). The hot callers ask many origins about the same few destinations
    // (dispatch's net-price rule toward market centres, the march toward its
    // order's tile), so one field per destination is also the cheap shape.
    const logistics_flood_field& field = flood_field_for(w, body, dst_tile, gw, gh, grid, dit->second);
    const int src_idx = raster_idx(sit->second.grid_x, sit->second.grid_y, gw);

    if (field.dist[static_cast<std::size_t>(src_idx)] < 1e30f)
    {
        res.reachable     = true;
        res.cost          = field.dist[static_cast<std::size_t>(src_idx)];
        res.crosses_ocean = field.crossed[static_cast<std::size_t>(src_idx)] != 0;

        // Reconstruct the tile sequence (BL-152): walk src's next hops to the
        // anchor (the travel order), then store it lo -> hi. THE STORED ORDER
        // STAYS CANONICAL even though the key is ordered: every reader that
        // wants travel order flips it when src is not the lower id
        // (convoy_route_tiles, body_surface_canvas; LOGISTICS.md § 2's trap).
        std::vector<entity_id> seq;
        for (int i = src_idx; i != -1; i = field.came_from[static_cast<std::size_t>(i)])
        {
            const entity_id tid = grid[static_cast<std::size_t>(i)];
            if (tid != null_entity) seq.push_back(tid);
            if (i == field.anchor_idx) break;
        }
        if (src_tile > dst_tile) // seq runs src -> dst; lo -> hi needs the flip
            std::reverse(seq.begin(), seq.end());
        res.tiles = std::move(seq);
    }
    return w.astar_cost_cache.emplace(key, std::move(res)).first->second;
}

logistics_path intra_body_path_avoiding(world& w, entity_id body, entity_id src_tile,
                                        entity_id dst_tile, const std::set<entity_id>& blocked,
                                        const std::function<bool(const tile_component&)>* wall)
{
    // The flood_field_for Dijkstra, anchored at the DESTINATION over the same
    // directed edge (flood_edge_cost), with two differences: a blocked cell is
    // never settled through (save the anchor and the walker's own cell), and the
    // search stops once the origin settles. Uncached, by value.
    logistics_path res;
    const auto bit = w.bodies.find(body);
    const auto sit = w.tiles.find(src_tile);
    const auto dit = w.tiles.find(dst_tile);
    if (bit == w.bodies.end() || sit == w.tiles.end() || dit == w.tiles.end()
        || sit->second.body != body || dit->second.body != body)
        return res;
    const int gw = bit->second.grid_width;
    const int gh = bit->second.grid_height;
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    if (gw <= 0 || gh <= 0 || grid.empty())
        return res;
    if (src_tile == dst_tile)
    {
        res.reachable = true;
        res.tiles     = { src_tile };
        return res;
    }

    const int total = gw * gh;
    std::vector<float> dist(static_cast<std::size_t>(total), 1e30f);
    std::vector<int>   came_from(static_cast<std::size_t>(total), -1);
    std::vector<char>  settled(static_cast<std::size_t>(total), 0);
    const auto tile_at = [&](int idx) -> const tile_component* {
        const entity_id tid = grid[static_cast<std::size_t>(idx)];
        if (tid == null_entity)
            return nullptr;
        const auto tit = w.tiles.find(tid);
        return (tit != w.tiles.end()) ? &tit->second : nullptr;
    };
    const int anchor_idx = raster_idx(dit->second.grid_x, dit->second.grid_y, gw);
    const int src_idx    = raster_idx(sit->second.grid_x, sit->second.grid_y, gw);
    dist[static_cast<std::size_t>(anchor_idx)] = 0.0f;
    bool crossed_any = is_water(dit->second.substrate);

    std::priority_queue<pq_entry, std::vector<pq_entry>, std::greater<pq_entry>> pq;
    pq.push({ 0.0f, dit->second.grid_x, dit->second.grid_y });
    while (!pq.empty())
    {
        const pq_entry cur = pq.top();
        pq.pop();
        const int idx = raster_idx(cur.col, cur.row, gw);
        if (settled[static_cast<std::size_t>(idx)])
            continue;
        settled[static_cast<std::size_t>(idx)] = 1;
        if (idx == src_idx)
            break;
        const tile_component* cur_tc = tile_at(idx);
        if (!cur_tc)
            continue;
        for (int i = 0; i < k_flood_steps; ++i)
        {
            int dc = 0, dr = 0;
            if (!flood_step(*cur_tc, cur.row, i, dc, dr))
                continue; // a diagonal with no road across it (BL-1862)
            const int nr = cur.row + dr;
            if (nr < 0 || nr >= gh)
                continue;
            const int nc = ((cur.col + dc) % gw + gw) % gw;
            const int nidx = raster_idx(nc, nr, gw);
            if (settled[static_cast<std::size_t>(nidx)])
                continue;
            const tile_component* n_tc = tile_at(nidx);
            if (!n_tc)
                continue;
            const entity_id nid = grid[static_cast<std::size_t>(nidx)];
            if (nidx != src_idx && blocked.count(nid) != 0)
                continue; // another nation's stack: never walked through
            if (nidx != src_idx && wall != nullptr && (*wall)(*n_tc))
                continue; // BL-1455: ground the walker's class cannot enter without a road
            const float nd = dist[static_cast<std::size_t>(idx)] + flood_edge_cost(*cur_tc, *n_tc, nr, dc, dr);
            if (nd < dist[static_cast<std::size_t>(nidx)])
            {
                dist[static_cast<std::size_t>(nidx)]      = nd;
                came_from[static_cast<std::size_t>(nidx)] = idx;
                pq.push({ nd, nc, nr });
            }
        }
    }
    if (!settled[static_cast<std::size_t>(src_idx)] || dist[static_cast<std::size_t>(src_idx)] >= 1e30f)
        return res;

    res.reachable = true;
    res.cost      = dist[static_cast<std::size_t>(src_idx)];
    std::vector<entity_id> seq;
    for (int i = src_idx; i != -1; i = came_from[static_cast<std::size_t>(i)])
    {
        const entity_id tid = grid[static_cast<std::size_t>(i)];
        if (tid != null_entity)
        {
            seq.push_back(tid);
            const auto tit = w.tiles.find(tid);
            crossed_any = crossed_any || (tit != w.tiles.end() && is_water(tit->second.substrate));
        }
        if (i == anchor_idx) break;
    }
    res.crosses_ocean = crossed_any;
    if (src_tile > dst_tile)
        std::reverse(seq.begin(), seq.end());
    res.tiles = std::move(seq);
    return res;
}

logistics_path intra_body_path_priced(world& w, entity_id body, entity_id src_tile,
                                      entity_id dst_tile, const std::set<entity_id>& blocked,
                                      const std::function<bool(const tile_component&)>* wall,
                                      const hop_price_fn& price)
{
    logistics_path res;
    const auto bit = w.bodies.find(body);
    const auto sit = w.tiles.find(src_tile);
    const auto dit = w.tiles.find(dst_tile);
    if (bit == w.bodies.end() || sit == w.tiles.end() || dit == w.tiles.end()
        || sit->second.body != body || dit->second.body != body || !price)
        return res;
    const int gw = bit->second.grid_width;
    const int gh = bit->second.grid_height;
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    if (gw <= 0 || gh <= 0 || grid.empty())
        return res;
    if (src_tile == dst_tile)
    {
        res.reachable = true;
        res.tiles     = { src_tile };
        return res;
    }

    const int total = gw * gh;
    std::vector<float> dist(static_cast<std::size_t>(total), 1e30f);
    std::vector<int>   came_from(static_cast<std::size_t>(total), -1);
    std::vector<char>  settled(static_cast<std::size_t>(total), 0);
    const int src_idx = raster_idx(sit->second.grid_x, sit->second.grid_y, gw);
    const int dst_idx = raster_idx(dit->second.grid_x, dit->second.grid_y, gw);
    dist[static_cast<std::size_t>(src_idx)] = 0.0f;

    // (cost, raster index): equal costs settle by the lower index, a fixed order.
    using entry = std::pair<float, int>;
    std::priority_queue<entry, std::vector<entry>, std::greater<entry>> pq;
    pq.push({ 0.0f, src_idx });
    while (!pq.empty())
    {
        const entry cur = pq.top();
        pq.pop();
        const int idx = cur.second;
        if (settled[static_cast<std::size_t>(idx)])
            continue;
        settled[static_cast<std::size_t>(idx)] = 1;
        if (idx == dst_idx)
            break;
        const entity_id cid = grid[static_cast<std::size_t>(idx)];
        const auto cit = cid != null_entity ? w.tiles.find(cid) : w.tiles.end();
        if (cit == w.tiles.end())
            continue;
        const int col = idx % gw, row = idx / gw;
        // Every hex side (Ben, 2026-11-10): the offsets that name a side for this row's
        // parity - six of the eight around it - in a fixed order.
        for (int k = 0; k < 9; ++k)
        {
            const int dc = k % 3 - 1, dr = k / 3 - 1;
            if ((dc == 0 && dr == 0) || hex_side_for_offset(dc, dr, (row & 1) != 0) < 0)
                continue;
            const int nr = row + dr;
            if (nr < 0 || nr >= gh)
                continue;
            const int nc = ((col + dc) % gw + gw) % gw;
            const int nidx = raster_idx(nc, nr, gw);
            if (settled[static_cast<std::size_t>(nidx)])
                continue;
            const entity_id nid = grid[static_cast<std::size_t>(nidx)];
            if (nid == null_entity)
                continue;
            const auto nit = w.tiles.find(nid);
            if (nit == w.tiles.end())
                continue;
            if (nidx != dst_idx && blocked.count(nid) != 0)
                continue; // another nation's stack: never walked through
            if (wall != nullptr && (*wall)(nit->second))
                continue; // ground the walker's class cannot enter
            const float step = price(cid, cit->second, nid, nit->second);
            if (!(step >= 0.0f))
                continue;
            const float nd = dist[static_cast<std::size_t>(idx)] + step;
            if (nd < dist[static_cast<std::size_t>(nidx)])
            {
                dist[static_cast<std::size_t>(nidx)]      = nd;
                came_from[static_cast<std::size_t>(nidx)] = idx;
                pq.push({ nd, nidx });
            }
        }
    }
    if (!settled[static_cast<std::size_t>(dst_idx)] || dist[static_cast<std::size_t>(dst_idx)] >= 1e30f)
        return res;

    res.reachable = true;
    res.cost      = dist[static_cast<std::size_t>(dst_idx)];
    bool crossed_any = false;
    std::vector<entity_id> seq; // dst -> src
    for (int i = dst_idx; i != -1; i = came_from[static_cast<std::size_t>(i)])
    {
        const entity_id tid = grid[static_cast<std::size_t>(i)];
        if (tid != null_entity)
        {
            seq.push_back(tid);
            const auto tit = w.tiles.find(tid);
            crossed_any = crossed_any || (tit != w.tiles.end() && is_water(tit->second.substrate));
        }
        if (i == src_idx) break;
    }
    res.crosses_ocean = crossed_any;
    if (src_tile < dst_tile) // seq runs dst -> src; lo -> hi needs the flip
        std::reverse(seq.begin(), seq.end());
    res.tiles = std::move(seq);
    return res;
}

// ---------------------------------------------------------------------------
// BL-1186 (goods cross markets): a route's LEGS
// ---------------------------------------------------------------------------

namespace {

/// Fetch or build @p domain's flood field anchored at @p anchor_tile — the
/// leg-confined sibling of flood_field_for, over the SAME directed edge
/// (`flood_edge_cost`), so a leg's cost is priced exactly as intra_body_path
/// prices the same tiles. Kept on world.leg_flood_fields, apart from the
/// unconfined fields, so the counts the warm-start probes read stay theirs.
///
///   land: never enters a water cell.
///   sea:  the anchor (the destination PORT) expands into water only; a water
///         cell expands anywhere; a land cell other than the anchor is settled
///         (a sea leg may END there — the origin port) but never expanded. So
///         every reached land cell is reached across water from the anchor and
///         the leg is port -> water -> port, nothing else.
/// The flood itself. @p party, when not null, closes every hop across a front it is at war
/// across (BL-1505): the one difference between an ordinary field and a warring one, so a
/// detour is priced on exactly the edges every other path is.
logistics_flood_field build_leg_flood(world& w, entity_id party, leg_domain domain, int gw, int gh,
                                      const std::vector<entity_id>& grid,
                                      const tile_component& anchor_tc, const flood_hop_table& hops)
{
    if (domain == leg_domain::land)
    {
        if (party == null_entity)
            return flood_over_hops(hops, anchor_tc, /*land_only=*/true, [](int, int) { return false; });
        return flood_over_hops(hops, anchor_tc, /*land_only=*/true, [&](int from, int to) {
            return lane_hop_closed(w, party, grid[static_cast<std::size_t>(from)], grid[static_cast<std::size_t>(to)]);
        }); // BL-1505
    }
    // A SEA LEG, from here on.
    logistics_flood_field f;
    const int total = gw * gh;
    f.dist.assign(static_cast<std::size_t>(total), 1e30f);
    f.came_from.assign(static_cast<std::size_t>(total), -1);
    f.crossed.assign(static_cast<std::size_t>(total), 0);
    std::vector<char> settled(static_cast<std::size_t>(total), 0);

    // Each cell's tile looked up ONCE per build rather than once per hop: the same
    // pointer the per-hop lookup returned, so the walk is unchanged.
    const std::vector<const tile_component*> cells = flood_tile_raster(w, grid, total);
    const auto tile_at = [&cells](int idx) -> const tile_component* {
        return cells[static_cast<std::size_t>(idx)];
    };
    // What counts as WATER: a sea leg sails the SEA only — ports gate on `is_coastal`, which
    // reads is_sea, so a lake is no sea lane (a lake cell is to a sea leg what land is:
    // somewhere it may end, never a cell it crosses).
    const auto wet = [](const tile_component& t) { return is_sea(t.substrate); };

    const int ac = anchor_tc.grid_x, ar = anchor_tc.grid_y;
    f.anchor_idx = raster_idx(ac, ar, gw);
    f.dist[static_cast<std::size_t>(f.anchor_idx)]    = 0.0f;
    f.crossed[static_cast<std::size_t>(f.anchor_idx)] = is_water(anchor_tc.substrate) ? 1 : 0;

    std::priority_queue<pq_entry, std::vector<pq_entry>, std::greater<pq_entry>> pq;
    pq.push({ 0.0f, ac, ar });

    while (!pq.empty())
    {
        const pq_entry cur = pq.top();
        pq.pop();
        const int idx = raster_idx(cur.col, cur.row, gw);
        if (settled[static_cast<std::size_t>(idx)])
            continue;
        settled[static_cast<std::size_t>(idx)] = 1;

        const tile_component* cur_tc = tile_at(idx);
        if (!cur_tc)
            continue;
        const bool cur_water = wet(*cur_tc);
        // A sea leg crosses land only at its two ends: a land cell that is not
        // the anchor is where a leg ENDS, never a cell it passes through.
        if (!cur_water && idx != f.anchor_idx)
            continue;

        // The cardinal four: a sea leg's diagonal is the port hop below.
        for (int i = 0; i < 4; ++i)
        {
            const int dc = k_flood_off_dc[i], dr = k_flood_off_dr[i];
            const int nr = cur.row + dr;
            if (nr < 0 || nr >= gh)
                continue;
            const int nc = ((cur.col + dc) % gw + gw) % gw;
            const int nidx = raster_idx(nc, nr, gw);
            if (settled[static_cast<std::size_t>(nidx)])
                continue;
            const tile_component* n_tc = tile_at(nidx);
            if (!n_tc)
                continue;
            const bool n_water = wet(*n_tc);
            if (!cur_water && !n_water)
                continue; // the anchor port leaves by water, never overland

            if (party != null_entity
                && lane_hop_closed(w, party, grid[static_cast<std::size_t>(idx)],
                                   grid[static_cast<std::size_t>(nidx)]))
                continue; // BL-1505

            const float edge = flood_edge_cost(*cur_tc, *n_tc, nr, dc, dr);
            const float nd   = f.dist[static_cast<std::size_t>(idx)] + edge;
            if (nd < f.dist[static_cast<std::size_t>(nidx)])
            {
                f.dist[static_cast<std::size_t>(nidx)] = nd;
                f.crossed[static_cast<std::size_t>(nidx)] =
                    (f.crossed[static_cast<std::size_t>(idx)] || n_water) ? 1 : 0;
                f.came_from[static_cast<std::size_t>(nidx)] = idx;
                pq.push({ nd, nc, nr });
            }
        }

        // A PORT TOUCHES THE WATER IT IS COASTAL TO. Placement's `is_coastal` reads
        // all six hex sides, the flood only four (the cardinal pair of each hex row
        // misses two diagonals), so a Port whose sea lies only on a diagonal would be
        // placeable yet never reachable by sea. The sea leg therefore also makes the
        // port <-> water hop across the two diagonals the cardinal walk skips —
        // land-to-water out of the anchor, water-to-land into the origin port — and
        // nothing else: water-to-water stays cardinal, so the crossing itself is
        // priced exactly as the unconfined flood prices it. Same node-mean edge and
        // river side rule as flood_edge_cost (the hop leaves the neighbour by the
        // side facing back, (side + 3) % 6).
        {
            const auto& off = hex_neighbors::offsets(cur.row);
            for (int side = 0; side < 6; ++side)
            {
                const int nr = cur.row + off[side][1];
                if (nr < 0 || nr >= gh)
                    continue;
                const int nc   = ((cur.col + off[side][0]) % gw + gw) % gw;
                const int nidx = raster_idx(nc, nr, gw);
                if (settled[static_cast<std::size_t>(nidx)])
                    continue;
                const tile_component* n_tc = tile_at(nidx);
                if (!n_tc)
                    continue;
                const bool n_water = wet(*n_tc);
                if (cur_water == n_water)
                    continue; // only the port <-> water hop
                if (party != null_entity
                    && lane_hop_closed(w, party, grid[static_cast<std::size_t>(idx)],
                                       grid[static_cast<std::size_t>(nidx)]))
                    continue; // BL-1505
                // BL-1340: the ONE hop price, as the cardinal hops above — priced from
                // the neighbour leaving by the side facing back, so a bridge or a river
                // on that side is read here too.
                const float edge = edge_traversal_cost(*n_tc, *cur_tc, (side + 3) % 6);
                const float nd = f.dist[static_cast<std::size_t>(idx)] + edge;
                if (nd < f.dist[static_cast<std::size_t>(nidx)])
                {
                    f.dist[static_cast<std::size_t>(nidx)] = nd;
                    f.crossed[static_cast<std::size_t>(nidx)] = 1;
                    f.came_from[static_cast<std::size_t>(nidx)] = idx;
                    pq.push({ nd, nc, nr });
                }
            }
        }
    }

    return f;
}

const logistics_flood_field& leg_flood_field_for(world& w, entity_id body, entity_id anchor_tile,
                                                 leg_domain domain, int gw, int gh,
                                                 const std::vector<entity_id>& grid,
                                                 const tile_component& anchor_tc)
{
    const auto key = std::make_tuple(body, anchor_tile, static_cast<std::uint8_t>(domain));
    auto fit = w.leg_flood_fields.find(key);
    if (fit == w.leg_flood_fields.end())
        fit = w.leg_flood_fields
                  .emplace(key, build_leg_flood(w, null_entity, domain, gw, gh, grid, anchor_tc,
                                                flood_hops(w, body, gw, gh, grid)))
                  .first;
    fit->second.asked = true; // bookkeeping only (rewarm_flood_fields)
    return fit->second;
}

} // namespace

void rewarm_flood_fields(world& w)
{
    // THE SAME FIELDS, BUILT AT ONCE (Ben, 2026-11-18: a faster settle that moves no
    // world). invalidate_logistics_caches remembers which flood fields stood; the
    // first strategic pass after it asks for most of them again, one Dijkstra at a
    // time, on one actor's turn. Each field is a pure function of the body's tiles
    // (build_unconfined_flood, build_leg_flood with no party), so building them on
    // worker threads gives the field the lazy path would have built, bit for bit,
    // and the caches are never saved or hashed. Only the work moves: a world built
    // with this call and one built without hold the same state. A field nobody asks
    // for again costs a worker's time and stays cached until the next clear.
    std::vector<std::pair<entity_id, entity_id>> want_u;
    std::vector<std::tuple<entity_id, entity_id, std::uint8_t>> want_l;
    for (const auto& k : w.flood_rewarm_keys)
        if (w.logistics_flood_fields.find(k) == w.logistics_flood_fields.end())
            want_u.push_back(k);
    for (const auto& k : w.leg_flood_rewarm_keys)
        if (w.leg_flood_fields.find(k) == w.leg_flood_fields.end())
            want_l.push_back(k);
    w.flood_rewarm_keys.clear();
    w.leg_flood_rewarm_keys.clear();
    if (want_u.empty() && want_l.empty())
        return;

    // Everything a job reads, resolved here on the calling thread: body_tile_grid
    // fills its own cache on first use, so it is never called from a worker.
    struct job
    {
        entity_id                      body = null_entity, anchor_tile = null_entity;
        bool                           leg = false;
        leg_domain                     domain{};
        int                            gw = 0, gh = 0;
        const std::vector<entity_id>*  grid = nullptr;
        const tile_component*          anchor = nullptr;
        const flood_hop_table*         hops = nullptr;
        logistics_flood_field          out;
        bool                           done = false;
    };
    std::vector<job> jobs;
    jobs.reserve(want_u.size() + want_l.size());
    const auto add_job = [&](entity_id body, entity_id anchor_tile, bool leg, leg_domain d) {
        const auto bit = w.bodies.find(body);
        const auto tit = w.tiles.find(anchor_tile);
        if (bit == w.bodies.end() || tit == w.tiles.end() || tit->second.body != body)
            return; // the lazy path builds (or refuses) it as it always did
        const std::vector<entity_id>& grid = body_tile_grid(w, body);
        const int gw = bit->second.grid_width, gh = bit->second.grid_height;
        if (gw <= 0 || gh <= 0 || grid.empty())
            return;
        job j;
        j.body = body; j.anchor_tile = anchor_tile; j.leg = leg; j.domain = d; j.gw = gw; j.gh = gh; j.grid = &grid; j.anchor = &tit->second;
        j.hops = &flood_hops(w, body, gw, gh, grid);
        jobs.push_back(std::move(j));
    };
    for (const auto& [body, anchor] : want_u)
        add_job(body, anchor, false, leg_domain{});
    for (const auto& [body, anchor, d] : want_l)
        add_job(body, anchor, true, static_cast<leg_domain>(d));
    if (jobs.empty())
        return;

    const auto run = [&w](job& j) {
        j.out  = j.leg ? build_leg_flood(w, null_entity, j.domain, j.gw, j.gh, *j.grid, *j.anchor, *j.hops)
                       : build_unconfined_flood(*j.hops, *j.anchor);
        j.done = true;
    };
    const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
    // BL-1900: under the process-wide cap (world_threads.hpp); 0 = no cap, the count above.
    const int threads = world_thread_budget(
        static_cast<int>(std::min<std::size_t>(std::min(hw, 8u), jobs.size())));
    if (threads <= 1)
    {
        for (job& j : jobs)
            run(j);
    }
    else
    {
        // Strided, each result at its own index: nothing below can see which
        // finished first.
        // A thread that cannot start, or a worker that throws (resource
        // exhaustion), leaves its jobs undone; they run serially below, on this
        // thread, exactly as the lazy path would have run them.
        std::vector<std::thread> pool;
        pool.reserve(static_cast<std::size_t>(threads));
        try
        {
            for (int t = 0; t < threads; ++t)
                pool.emplace_back([&, t] {
                    try
                    {
                        for (std::size_t i = static_cast<std::size_t>(t); i < jobs.size();
                             i += static_cast<std::size_t>(threads))
                            run(jobs[i]);
                    }
                    catch (...) {}
                });
        }
        catch (...) {}
        for (std::thread& th : pool)
            th.join();
        for (job& j : jobs)
            if (!j.done)
                run(j);
    }
    for (job& j : jobs)
    {
        if (j.leg)
            w.leg_flood_fields.emplace(
                std::make_tuple(j.body, j.anchor_tile, static_cast<std::uint8_t>(j.domain)),
                std::move(j.out));
        else
            w.logistics_flood_fields.emplace(std::make_pair(j.body, j.anchor_tile), std::move(j.out));
    }
}

// ---------------------------------------------------------------------------
// BL-1505: lanes under a war
// ---------------------------------------------------------------------------

entity_id lane_party(const world& w, entity_id owner)
{
    if (owner == null_entity || w.wars.empty())
        return null_entity;
    for (const auto& [key, rec] : w.wars) // a pure any-of
        if (war_side(rec, owner) >= 0) // BL-1706: a joiner is a party too
            return owner;
    return null_entity;
}

bool lane_hop_closed(const world& w, entity_id party, entity_id a, entity_id b)
{
    const entity_id ca = w.tile_controller(a), cb = w.tile_controller(b);
    if (ca == cb || ca == null_entity || cb == null_entity)
        return false;
    if (ca == party)
        return at_war(w, party, cb);
    return cb == party && at_war(w, party, ca);
}

bool lane_crosses_warring_front(const world& w, entity_id party, const std::vector<entity_id>& tiles)
{
    for (std::size_t i = 1; i < tiles.size(); ++i)
        if (lane_hop_closed(w, party, tiles[i - 1], tiles[i]))
            return true;
    return false;
}

namespace {

/// The lane caches answer for one map of fronts and one set of wars: past either, drop them.
void refresh_lane_caches(world& w)
{
    std::vector<std::pair<entity_id, entity_id>> wars;
    wars.reserve(w.wars.size());
    for (const auto& [key, rec] : w.wars) // std::map: ascending
    {
        wars.push_back(key);
        for (const war_member& m : rec.joiners) // BL-1706: who stands across moves the lanes too
            wars.emplace_back(m.nation, static_cast<entity_id>(m.side));
    }
    if (w.lane_cache_territory == w.territory_generation && w.lane_cache_wars == wars)
        return;
    w.lane_path_cache.clear();
    w.lane_flood_fields.clear();
    w.lane_cache_territory = w.territory_generation;
    w.lane_cache_wars      = std::move(wars);
}

constexpr std::uint8_t k_lane_kind_unconfined = 0xFF; // beside leg_domain's values

} // namespace

const logistics_path& lane_leg_path(world& w, entity_id party, entity_id body, entity_id src_tile,
                                    entity_id dst_tile, leg_domain domain)
{
    if (party == null_entity)
        return intra_body_leg_path(w, body, src_tile, dst_tile, domain);
    refresh_lane_caches(w);
    const auto kind = static_cast<std::uint8_t>(domain);
    const auto key  = std::make_tuple(party, body, src_tile, dst_tile, kind);
    if (const auto it = w.lane_path_cache.find(key); it != w.lane_path_cache.end())
        return it->second;

    const logistics_path& base = intra_body_leg_path(w, body, src_tile, dst_tile, domain);
    if (!base.reachable || !lane_crosses_warring_front(w, party, base.tiles))
        return w.lane_path_cache.emplace(key, base).first->second; // closing edges adds no reach

    // The detour: the same flood with the front's hops closed, read as intra_body_leg_path
    // reads its field.
    logistics_path res;
    const auto bit = w.bodies.find(body);
    const auto sit = w.tiles.find(src_tile);
    const auto dit = w.tiles.find(dst_tile);
    const int gw = bit->second.grid_width, gh = bit->second.grid_height;
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    const auto fkey = std::make_tuple(party, body, dst_tile, kind);
    auto fit = w.lane_flood_fields.find(fkey);
    if (fit == w.lane_flood_fields.end())
        fit = w.lane_flood_fields
                  .emplace(fkey, build_leg_flood(w, party, domain, gw, gh, grid, dit->second,
                                                 flood_hops(w, body, gw, gh, grid)))
                  .first;
    const logistics_flood_field& field = fit->second;
    const int src_idx = raster_idx(sit->second.grid_x, sit->second.grid_y, gw);
    if (field.dist[static_cast<std::size_t>(src_idx)] < 1e30f)
    {
        res.reachable     = true;
        res.cost          = field.dist[static_cast<std::size_t>(src_idx)];
        res.crosses_ocean = field.crossed[static_cast<std::size_t>(src_idx)] != 0;
        std::vector<entity_id> seq;
        for (int i = src_idx; i != -1; i = field.came_from[static_cast<std::size_t>(i)])
        {
            const entity_id tid = grid[static_cast<std::size_t>(i)];
            if (tid != null_entity) seq.push_back(tid);
            if (i == field.anchor_idx) break;
        }
        if (src_tile > dst_tile) // seq runs src -> dst; stored lo -> hi like intra_body_path
            std::reverse(seq.begin(), seq.end());
        res.tiles = std::move(seq);
    }
    return w.lane_path_cache.emplace(key, std::move(res)).first->second;
}

const logistics_path& lane_path(world& w, entity_id party, entity_id body, entity_id src_tile,
                                entity_id dst_tile)
{
    if (party == null_entity)
        return intra_body_path(w, body, src_tile, dst_tile);
    refresh_lane_caches(w);
    const auto key = std::make_tuple(party, body, src_tile, dst_tile, k_lane_kind_unconfined);
    if (const auto it = w.lane_path_cache.find(key); it != w.lane_path_cache.end())
        return it->second;
    const logistics_path& base = intra_body_path(w, body, src_tile, dst_tile);
    if (!base.reachable || !lane_crosses_warring_front(w, party, base.tiles))
        return w.lane_path_cache.emplace(key, base).first->second;
    // A front on the cheapest path: the land leg is the road round it (a sea route is the
    // router's other candidate, priced beside it). Copied first: the emplace below is
    // into the same map, and std::map nodes stay put, but the two are separate answers.
    logistics_path detour = lane_leg_path(w, party, body, src_tile, dst_tile, leg_domain::land);
    return w.lane_path_cache.emplace(key, std::move(detour)).first->second;
}

const logistics_path& intra_body_leg_path(world& w, entity_id body, entity_id src_tile,
                                          entity_id dst_tile, leg_domain domain)
{
    logistics_path res;
    const auto key = std::make_tuple(body, src_tile, dst_tile, static_cast<std::uint8_t>(domain));
    const auto cit = w.leg_path_cache.find(key);
    if (cit != w.leg_path_cache.end())
        return cit->second;

    const auto bit = w.bodies.find(body);
    const auto sit = w.tiles.find(src_tile);
    const auto dit = w.tiles.find(dst_tile);
    if (bit == w.bodies.end() || sit == w.tiles.end() || dit == w.tiles.end()
        || sit->second.body != body || dit->second.body != body)
        return w.leg_path_cache.emplace(key, std::move(res)).first->second;

    const int gw = bit->second.grid_width;
    const int gh = bit->second.grid_height;
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    if (gw <= 0 || gh <= 0 || grid.empty())
        return w.leg_path_cache.emplace(key, std::move(res)).first->second;

    if (src_tile == dst_tile)
    {
        // A zero-length leg: the cargo is already where the leg would take it
        // (an origin ON its port). A sea leg is never zero-length: one port is
        // no crossing.
        if (domain == leg_domain::land && !is_water(sit->second.substrate))
        {
            res.reachable = true;
            res.cost      = 0.0f;
            res.tiles     = { src_tile };
        }
        return w.leg_path_cache.emplace(key, std::move(res)).first->second;
    }
    if (domain == leg_domain::land
        && (is_water(sit->second.substrate) || is_water(dit->second.substrate)))
        return w.leg_path_cache.emplace(key, std::move(res)).first->second;

    const logistics_flood_field& field =
        leg_flood_field_for(w, body, dst_tile, domain, gw, gh, grid, dit->second);
    const int src_idx = raster_idx(sit->second.grid_x, sit->second.grid_y, gw);
    if (field.dist[static_cast<std::size_t>(src_idx)] < 1e30f)
    {
        res.reachable     = true;
        res.cost          = field.dist[static_cast<std::size_t>(src_idx)];
        res.crosses_ocean = field.crossed[static_cast<std::size_t>(src_idx)] != 0;
        std::vector<entity_id> seq;
        for (int i = src_idx; i != -1; i = field.came_from[static_cast<std::size_t>(i)])
        {
            const entity_id tid = grid[static_cast<std::size_t>(i)];
            if (tid != null_entity) seq.push_back(tid);
            if (i == field.anchor_idx) break;
        }
        if (src_tile > dst_tile) // seq runs src -> dst; stored lo -> hi like intra_body_path
            std::reverse(seq.begin(), seq.end());
        res.tiles = std::move(seq);
    }
    return w.leg_path_cache.emplace(key, std::move(res)).first->second;
}

land_leg_groups label_land_legs(world& w, entity_id body)
{
    land_leg_groups out;
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end())
        return out;
    const int gw = bit->second.grid_width, gh = bit->second.grid_height;
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    if (gw <= 0 || gh <= 0 || grid.empty())
        return out;
    const int total = gw * gh;
    const flood_hop_table& h = flood_hops(w, body, gw, gh, grid);
    out.gw = gw;
    out.gh = gh;
    out.both_ways.resize(static_cast<std::size_t>(total));
    for (int i = 0; i < total; ++i)
        out.both_ways[static_cast<std::size_t>(i)] = i;
    out.any_way = out.both_ways;
    // A group's label is its lowest cell.
    const auto root = [](std::vector<int>& up, int i) {
        while (up[static_cast<std::size_t>(i)] != i)
            i = up[static_cast<std::size_t>(i)] = up[static_cast<std::size_t>(up[static_cast<std::size_t>(i)])];
        return i;
    };
    const auto join = [&root](std::vector<int>& up, int a, int b) {
        a = root(up, a);
        b = root(up, b);
        up[static_cast<std::size_t>(std::max(a, b))] = std::min(a, b);
    };
    // flood_over_hops' one land rule: water is entered only across a bridge.
    const auto open = [&h](std::size_t k) {
        return h.to[k] >= 0 && (!h.water[static_cast<std::size_t>(h.to[k])] || h.bridge[k]);
    };
    constexpr std::size_t steps = flood_hop_table::steps;
    for (int idx = 0; idx < total; ++idx)
        for (std::size_t k = static_cast<std::size_t>(idx) * steps; k < (static_cast<std::size_t>(idx) + 1) * steps; ++k)
        {
            if (!open(k))
                continue;
            const int to = h.to[k];
            join(out.any_way, idx, to);
            for (std::size_t b = static_cast<std::size_t>(to) * steps; b < (static_cast<std::size_t>(to) + 1) * steps; ++b)
                if (h.to[b] == idx && open(b))
                {
                    join(out.both_ways, idx, to);
                    break;
                }
        }
    for (int i = 0; i < total; ++i)
    {
        out.both_ways[static_cast<std::size_t>(i)] = root(out.both_ways, i);
        out.any_way[static_cast<std::size_t>(i)]   = root(out.any_way, i);
    }
    return out;
}

const std::vector<entity_id>& body_active_port_tiles(world& w, entity_id body)
{
    const auto it = w.body_port_tiles.find(body);
    if (it != w.body_port_tiles.end())
        return it->second;
    std::vector<entity_id> ports;
    for (const auto& [bid, bc] : w.buildings)
    {
        (void)bid;
        if (bc.type != building_type::port || bc.ticks_remaining > 0 || bc.decommissioned)
            continue;
        if (w.closed_ports.count(bc.tile) != 0)
            continue; // BL-1530: a blockaded port loads and unloads no sea leg, for anyone
        const auto tit = w.tiles.find(bc.tile);
        if (tit != w.tiles.end() && tit->second.body == body)
            ports.push_back(bc.tile);
    }
    // Ascending and unique: a fixed walk order however w.buildings hashes, and
    // two ports on one tile are one port.
    std::sort(ports.begin(), ports.end());
    ports.erase(std::unique(ports.begin(), ports.end()), ports.end());
    return w.body_port_tiles.emplace(body, std::move(ports)).first->second;
}

float leg_travel_days(const world& w, entity_id body, float path_cost, convoy_mode mode)
{
    const float km_per_tile = body_km_per_tile(w, body);
    if (km_per_tile <= 0.0f || !(path_cost > 0.0f))
        return 0.0f;
    const float km_per_day = (mode == convoy_mode::sea) ? coastal_km_per_day : caravan_km_per_day;
    return path_cost * km_per_tile / km_per_day;
}

int travel_ticks_for_days(float days)
{
    const int ticks = static_cast<int>(days / static_cast<float>(econ_tick_days_world) + 0.999f);
    return ticks < 1 ? 1 : ticks;
}

// ---------------------------------------------------------------------------
// Logistics reach (BL-323 S2)
// ---------------------------------------------------------------------------

bool is_supply_anchor(const world& w, entity_id tile)
{
    if (tile == null_entity)
        return false;

    // A city anchors supply for free — the same free-hub discount BL-149 gives it.
    for (const auto& [centre, ctile] : w.population_centre_tile)
    {
        (void)centre;
        if (ctile == tile)
            return true;
    }

    // So does a port or an inland logistics hub: the two buildings whose whole
    // purpose is to be a node. A launchpad is deliberately NOT an anchor — it
    // dispatches off-world and supplies nothing on the surface.
    //
    // Built AND active only (Ben's ruling, 2026-08-08): a hub that is still a
    // construction site anchors nothing — the same completion contract the
    // convoy discount already applies (supply_system.cpp § collect_logistics_nodes).
    // Before this the two paths disagreed: an unbuilt shell extended placement
    // reach while conferring no discount.
    for (const auto& [bid, bc] : w.buildings)
    {
        (void)bid;
        if (bc.tile != tile)
            continue;
        if ((bc.type == building_type::port || bc.type == building_type::inland_logistics_hub)
            && bc.ticks_remaining <= 0 && !bc.decommissioned)
            return true;
    }
    return false;
}

bool body_has_supply_anchor(const world& w, entity_id body)
{
    // Cities count, wherever they are on the body.
    for (const auto& [centre, ctile] : w.population_centre_tile)
    {
        (void)centre;
        const auto tit = w.tiles.find(ctile);
        if (tit != w.tiles.end() && tit->second.body == body)
            return true;
    }
    // Anchor-TYPE buildings count by EXISTENCE, deliberately ignoring the
    // completion/decommission state is_supply_anchor requires. This is the
    // first-anchor bootstrap's guard (Ben's ruling, 2026-08-08): the exemption
    // ends the moment the first port/hub is COMMITTED, so a player cannot spam
    // free anchors across a virgin body while the first one is still building.
    for (const auto& [bid, bc] : w.buildings)
    {
        (void)bid;
        if (bc.type != building_type::port && bc.type != building_type::inland_logistics_hub)
            continue;
        const auto tit = w.tiles.find(bc.tile);
        if (tit != w.tiles.end() && tit->second.body == body)
            return true;
    }
    return false;
}

namespace {

using reach_queue = std::priority_queue<pq_entry, std::vector<pq_entry>, std::greater<pq_entry>>;

/// The reach field's Dijkstra loop, run from whatever @p open holds over @p cost.
/// body_reach_field runs it from the anchor seeds.
void reach_settle(const flood_hop_table& h, std::vector<float>& cost, reach_queue& open)
{
    // Multi-source Dijkstra over the same 4-cardinal, column-wrapping grid the
    // A* uses, with the same edge cost: `edge_traversal_cost`, the ONE hop price.
    // Sharing the cost function is the point: reach means "suppliable", not a second
    // distance metric invented for placement.
    //
    // BL-1340 (review of 0831de6d): when the road discount moved off the node and onto
    // the crossing, this walk — which built its own edge out of two node weights — lost
    // roads ALTOGETHER, so a road bought no reach and the AI's road candidate scored
    // against a field it could not move. It reads the crossing now. The RIVER term is
    // deliberately suppressed (`read_river = false`): reach is one scalar a tile, and a
    // discount that runs one way only would make it depend on the direction asked.
    while (!open.empty())
    {
        const pq_entry cur = open.top();
        open.pop();
        const int cur_idx = raster_idx(cur.col, cur.row, h.gw);
        if (cur.cost > cost[static_cast<std::size_t>(cur_idx)])
            continue;

        // The cardinal four, then the road diagonals (BL-1862) where a road crosses them; each
        // hop priced n -> settled as every flood prices it, less its river.
        const std::size_t first = static_cast<std::size_t>(cur_idx) * flood_hop_table::steps;
        for (std::size_t k = first; k < first + flood_hop_table::steps; ++k)
        {
            const int nidx = h.to[k];
            if (nidx < 0)
                continue;
            const float next = cur.cost + h.dry_cost[k];
            if (next < cost[static_cast<std::size_t>(nidx)])
            {
                cost[static_cast<std::size_t>(nidx)] = next;
                open.push(pq_entry{ next, nidx % h.gw, nidx / h.gw });
            }
        }
    }
}

} // namespace

const std::vector<float>& body_reach_field(world& w, entity_id body)
{
    if (const auto it = w.body_reach_cost.find(body); it != w.body_reach_cost.end())
        return it->second;

    constexpr float inf = std::numeric_limits<float>::infinity();
    std::vector<float> cost;

    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end())
        return w.body_reach_cost.emplace(body, std::move(cost)).first->second;

    const int gw = bit->second.grid_width;
    const int gh = bit->second.grid_height;
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    if (gw <= 0 || gh <= 0 || grid.empty())
        return w.body_reach_cost.emplace(body, std::move(cost)).first->second;

    const int total = gw * gh;
    cost.assign(static_cast<std::size_t>(total), inf);

    // Collect the anchor tile set ONCE, then seed by lookup. The seed loop used
    // to call is_supply_anchor per grid cell, and that predicate walks every
    // population centre and every building — O(tiles x (centres + buildings)),
    // which the 0 CE world turned pathological: 45,240 cells x ~1,100 ancient-era
    // centres was ~50M map probes per rebuild, and the rebuild fired every warm-
    // start tick (2026-08-12, the AppHangB1 stall). Same predicate, same
    // conditions, one linear pass — the seeded set is identical.
    const std::unordered_set<entity_id> anchor_tiles = collect_anchor_tile_set(w);

    // Seed every anchor at zero. RASTER ORDER, never tiles-map order — this runs
    // inside a deterministic simulation and the seed order must not depend on
    // hash-map iteration.
    reach_queue open;
    for (int i = 0; i < total; ++i)
    {
        const entity_id tid = grid[static_cast<std::size_t>(i)];
        if (tid == null_entity || anchor_tiles.find(tid) == anchor_tiles.end())
            continue;
        cost[static_cast<std::size_t>(i)] = 0.0f;
        open.push(pq_entry{ 0.0f, i % gw, i / gw });
    }

    reach_settle(flood_hops(w, body, gw, gh, grid), cost, open);

    return w.body_reach_cost.emplace(body, std::move(cost)).first->second;
}

float tile_reach_cost(const world& w, entity_id tile)
{
    const auto tit = w.tiles.find(tile);
    if (tit == w.tiles.end())
        return -1.0f;

    const auto fit = w.body_reach_cost.find(tit->second.body);
    if (fit == w.body_reach_cost.end() || fit->second.empty())
        return -1.0f; // not computed — distinct from computed-and-unreachable

    const auto bit = w.bodies.find(tit->second.body);
    if (bit == w.bodies.end())
        return -1.0f;

    const int gw = bit->second.grid_width;
    if (gw <= 0)
        return -1.0f;
    const std::size_t idx = static_cast<std::size_t>(tit->second.grid_y) * static_cast<std::size_t>(gw)
                          + static_cast<std::size_t>(tit->second.grid_x);
    if (idx >= fit->second.size())
        return -1.0f;
    return fit->second[idx];
}

// ---------------------------------------------------------------------------
// BL-1230 (power crosses markets) — the power grid at province grain
// ---------------------------------------------------------------------------
// LOGISTICS.md § 3a, "The province is the grid's cell (Ben, 2026-10-07)". A
// union-find over the partition's provinces: every province holding a roaded
// land tile is wired, and two wired provinces join wherever roads join — two
// roaded tiles 4-cardinal adjacent (east-west wrapped), or two roaded tiles
// either side of a strait (at most kMaxCrossingTiles of non-ocean water, the
// crossing the road-only walk of road_generation.cpp admits). The grid id is
// the lowest province id in the component, read only after every union, so no
// visit order can reach the answer.
namespace {

struct province_dsu
{
    std::vector<std::size_t> parent;
    explicit province_dsu(std::size_t n) : parent(n)
    {
        for (std::size_t i = 0; i < n; ++i)
            parent[i] = i;
    }
    std::size_t find(std::size_t a)
    {
        while (parent[a] != a)
        {
            parent[a] = parent[parent[a]];
            a = parent[a];
        }
        return a;
    }
    void unite(std::size_t a, std::size_t b)
    {
        a = find(a);
        b = find(b);
        if (a == b)
            return;
        if (b < a)
            std::swap(a, b);
        parent[b] = a; // cosmetic: the grid id is re-derived as a minimum below
    }
};

} // namespace

const std::map<std::uint32_t, std::uint32_t>& province_power_grid(world& w)
{
    const std::vector<province>& provs = w.provinces.provinces;
    if (w.power_grid_built && w.power_grid_stamp == provs.size())
        return w.power_grid_of_province;

    w.power_grid_of_province.clear();
    w.power_grid_built = true;
    w.power_grid_stamp = provs.size();
    if (provs.empty())
        return w.power_grid_of_province;

    const std::size_t np = provs.size();
    auto index_of = [&](std::uint32_t pid) -> std::size_t {
        const auto it = std::lower_bound(provs.begin(), provs.end(), pid,
                                         [](const province& p, std::uint32_t id) { return p.id < id; });
        return (it != provs.end() && it->id == pid) ? static_cast<std::size_t>(it - provs.begin()) : np;
    };

    // Wired provinces, and the bodies they sit on (ascending: std::set).
    std::vector<char> wired(np, 0);
    std::set<entity_id> bodies;
    for (std::size_t i = 0; i < np; ++i)
    {
        for (const entity_id t : provs[i].tiles)
        {
            const auto tit = w.tiles.find(t);
            if (tit == w.tiles.end() || is_water(tit->second.substrate))
                continue;
            if (tile_has_road(tit->second)) // BL-1340: any side of the tile carries a road
            {
                wired[i] = 1;
                bodies.insert(provs[i].body);
                break;
            }
        }
    }

    province_dsu dsu(np);
    for (const entity_id body : bodies)
    {
        const auto bit = w.bodies.find(body);
        if (bit == w.bodies.end())
            continue;
        const int gw = bit->second.grid_width;
        const int gh = bit->second.grid_height;
        if (gw <= 0 || gh <= 0)
            continue;
        const std::vector<entity_id> raster = body_tile_grid(w, body); // a copy: owned here
        const std::size_t n = static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh);
        if (raster.size() < n)
            continue;

        // Per cell: the province index of a ROADED land cell (np otherwise), and
        // whether the cell is crossable water (non-ocean water).
        std::vector<std::size_t> road_prov(n, np);
        std::vector<char>        strait(n, 0);
        for (std::size_t c = 0; c < n; ++c)
        {
            const auto tit = w.tiles.find(raster[c]);
            if (tit == w.tiles.end())
                continue;
            const tile_component& tc = tit->second;
            if (is_water(tc.substrate))
            {
                strait[c] = is_open_ocean(tc.substrate) ? 0 : 1;
                continue;
            }
            if (tile_has_road(tc)) // BL-1340: on the network = any side carries a road
                road_prov[c] = index_of(w.provinces.province_of(raster[c]));
        }

        auto cell_at = [&](int x, int y) -> int {
            if (y < 0 || y >= gh)
                return -1;
            const int wx = ((x % gw) + gw) % gw; // the east-west wrap
            return y * gw + wx;
        };

        std::vector<int> frontier, next;
        std::vector<int> seen_stamp(n, -1);
        for (int c = 0; c < static_cast<int>(n); ++c)
        {
            const std::size_t pc = road_prov[static_cast<std::size_t>(c)];
            if (pc >= np)
                continue;
            const int cx = c % gw, cy = c / gw;

            // Land: right and down suffice for an undirected adjacency.
            const int right = cell_at(cx + 1, cy);
            const int down  = cell_at(cx, cy + 1);
            if (right >= 0 && road_prov[static_cast<std::size_t>(right)] < np)
                dsu.unite(pc, road_prov[static_cast<std::size_t>(right)]);
            if (down >= 0 && road_prov[static_cast<std::size_t>(down)] < np)
                dsu.unite(pc, road_prov[static_cast<std::size_t>(down)]);
            // A road across the southern road diagonal (BL-1862) joins too; the northern
            // one is the same edge read from the far cell's southern side.
            {
                const auto ctit = w.tiles.find(raster[static_cast<std::size_t>(c)]);
                if (ctit != w.tiles.end()
                    && road_tier_on_side(ctit->second, road_diagonal_side(1, cy)) != 0)
                {
                    const int diag = cell_at(cx + road_diagonal_dc(cy), cy + road_diagonal_dr(1));
                    if (diag >= 0 && road_prov[static_cast<std::size_t>(diag)] < np)
                        dsu.unite(pc, road_prov[static_cast<std::size_t>(diag)]);
                }
            }

            // A strait: a breadth-first run of at most kMaxCrossingTiles water
            // cells from this road, joining any road on the far shore.
            frontier.clear();
            seen_stamp[static_cast<std::size_t>(c)] = c;
            frontier.push_back(c);
            for (int depth = 0; depth < kMaxCrossingTiles && !frontier.empty(); ++depth)
            {
                next.clear();
                for (const int f : frontier)
                {
                    const int fx = f % gw, fy = f / gw;
                    const int nb[4] = { cell_at(fx - 1, fy), cell_at(fx + 1, fy),
                                        cell_at(fx, fy - 1), cell_at(fx, fy + 1) };
                    for (const int v : nb)
                    {
                        if (v < 0 || seen_stamp[static_cast<std::size_t>(v)] == c)
                            continue;
                        seen_stamp[static_cast<std::size_t>(v)] = c;
                        if (strait[static_cast<std::size_t>(v)])
                            next.push_back(v);
                    }
                }
                // The far shore: roads adjacent to this depth's water cells.
                for (const int f : next)
                {
                    const int fx = f % gw, fy = f / gw;
                    const int nb[4] = { cell_at(fx - 1, fy), cell_at(fx + 1, fy),
                                        cell_at(fx, fy - 1), cell_at(fx, fy + 1) };
                    for (const int v : nb)
                        if (v >= 0 && road_prov[static_cast<std::size_t>(v)] < np)
                            dsu.unite(pc, road_prov[static_cast<std::size_t>(v)]);
                }
                frontier.swap(next);
            }
        }
    }

    // Grid id = the lowest wired province id in the component. Ascending walk:
    // the first member met of each root is its lowest id.
    std::vector<std::uint32_t> grid_of_root(np, 0);
    for (std::size_t i = 0; i < np; ++i)
    {
        if (!wired[i])
            continue;
        const std::size_t root = dsu.find(i);
        if (grid_of_root[root] == 0)
            grid_of_root[root] = provs[i].id;
        w.power_grid_of_province.emplace(provs[i].id, grid_of_root[root]);
    }
    return w.power_grid_of_province;
}

std::uint32_t tile_power_grid(world& w, entity_id tile)
{
    const auto& grid = province_power_grid(w);
    const std::uint32_t pid = w.provinces.province_of(tile);
    if (pid == 0)
        return 0;
    const auto it = grid.find(pid);
    return (it != grid.end()) ? it->second : 0;
}

// ---------------------------------------------------------------------------
// RETIRED: the per-anchor Logistic Point pool (BL-1352 — logistics.hpp says why)
// ---------------------------------------------------------------------------
// `active_lp_anchor_pools` and `lp_pool_for_body` lived here. The anchor TILE set
// they shared with `body_reach_field` stays, because placement's distance rule owns
// it; nothing derives points from a population centre any more.

namespace {

/// BL-1117 (settle tick one): ONE multi-source Dijkstra from every anchor in
/// @p anchors (ascending), carrying which anchor each cell's cost came from.
///
/// WHAT IT REPLACES. `nearest_lp_anchor` used to call `intra_body_path(from,
/// anchor)` for every anchor in the pool. On a cold cache each pair double-
/// missed and flooded the WHOLE BODY from the anchor, so the first convoy commit
/// of a settle built one flood field per city: 9,038 on seed 0 (~90 s, ~2.5 GB of
/// fields), 6,079 on seed 28.
///
/// WHY IT IS THE SAME QUANTITY. The edges are `flood_edge_cost` — each hop priced
/// TOWARD the anchor, exactly as an anchor's own flood field prices it — so a
/// cell's cost is the cost of travelling cell -> anchor, which is what
/// `intra_body_path(from, anchor)` reads (BL-1126: the destination's field, read
/// at the origin). Float addition is monotone and a non-negative edge never
/// lowers a sum, so Dijkstra settles each cell at the minimum over paths of the
/// float sum built from its source; seeding every anchor at 0 is one super-
/// source with zero edges (exact in float), so `cost[i]` is EXACTLY min over
/// anchors a of a's own flood distance at cell i.
///
/// THE CONTRACT: an anchor at least cost, and a fixed choice among exact ties.
/// Each label is the pair (cost, anchor) compared in that order and the queue
/// pops in that order, so a settled label is final and the choice is a pure
/// function of the inputs. It is USUALLY the lowest-id anchor among the equal-
/// cost ones, but not always: round-half-to-even can fold a one-ulp gap between
/// two partial sums into an equal total (inside one binade, not only at a
/// boundary), and then the cell inherits the anchor the smaller partial sum
/// carried, which may be the higher id. The cost is exact either way.
/// lp_anchor_field_check's F2 row counts those cells against a brute-force flood
/// per anchor and prints the count on its verdict line.
lp_anchor_field build_lp_anchor_field(world& w, entity_id body, std::vector<entity_id> anchors)
{
    lp_anchor_field f;
    f.anchors = std::move(anchors);

    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end())
        return f;
    const int gw = bit->second.grid_width;
    const int gh = bit->second.grid_height;
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    if (gw <= 0 || gh <= 0 || grid.empty())
        return f;

    const int total = gw * gh;
    f.cost.assign(static_cast<std::size_t>(total), 1e30f);
    f.nearest.assign(static_cast<std::size_t>(total), null_entity);
    std::vector<char> settled(static_cast<std::size_t>(total), 0);

    const auto tile_at = [&](int idx) -> const tile_component* {
        const entity_id tid = grid[static_cast<std::size_t>(idx)];
        if (tid == null_entity)
            return nullptr;
        const auto tit = w.tiles.find(tid);
        return (tit != w.tiles.end()) ? &tit->second : nullptr;
    };

    /// (cost, anchor) ascending, then the cell: a total order, so the pop order
    /// (and with it every label) is a function of the inputs alone.
    struct entry
    {
        float     cost;
        entity_id anchor;
        int       idx;
        bool operator>(const entry& o) const
        {
            if (cost != o.cost) return cost > o.cost;
            if (anchor != o.anchor) return anchor > o.anchor;
            return idx > o.idx;
        }
    };
    std::priority_queue<entry, std::vector<entry>, std::greater<entry>> pq;

    // Seeds. An anchor the per-pair loop could never have reached is skipped
    // the same way intra_body_path refuses it: unknown, or not on this body.
    for (const entity_id a : f.anchors)
    {
        const auto tit = w.tiles.find(a);
        if (tit == w.tiles.end() || tit->second.body != body)
            continue;
        const tile_component& tc = tit->second;
        if (tc.grid_y < 0 || tc.grid_y >= gh)
            continue;
        const int idx = raster_idx(tc.grid_x, tc.grid_y, gw);
        const std::size_t si = static_cast<std::size_t>(idx);
        if (f.nearest[si] == null_entity || a < f.nearest[si])
        {
            f.cost[si]    = 0.0f;
            f.nearest[si] = a;
            pq.push({ 0.0f, a, idx });
        }
    }

    while (!pq.empty())
    {
        const entry cur = pq.top();
        pq.pop();
        const std::size_t ci = static_cast<std::size_t>(cur.idx);
        if (settled[ci])
            continue;
        settled[ci] = 1;

        const tile_component* cur_tc = tile_at(cur.idx);
        if (!cur_tc)
            continue;
        const int   col      = cur.idx % gw;
        const int   row      = cur.idx / gw;

        for (int i = 0; i < k_flood_steps; ++i)
        {
            int dc = 0, dr = 0;
            if (!flood_step(*cur_tc, row, i, dc, dr))
                continue; // a diagonal with no road across it (BL-1862)
            const int nr = row + dr;
            if (nr < 0 || nr >= gh)
                continue;
            const int nc = ((col + dc) % gw + gw) % gw;
            const int nidx = raster_idx(nc, nr, gw);
            const std::size_t ni = static_cast<std::size_t>(nidx);
            if (settled[ni])
                continue;
            const tile_component* n_tc = tile_at(nidx);
            if (!n_tc)
                continue; // absent grid cell — impassable

            const float edge = flood_edge_cost(*cur_tc, *n_tc, nr, dc, dr);
            const float nd   = f.cost[ci] + edge;
            if (nd < f.cost[ni] || (nd == f.cost[ni] && f.nearest[ci] < f.nearest[ni]))
            {
                f.cost[ni]    = nd;
                f.nearest[ni] = f.nearest[ci];
                pq.push({ nd, f.nearest[ci], nidx });
            }
        }
    }
    return f;
}

/// True when @p f was built over exactly @p pool's key set. EXACT, never a
/// fingerprint: a false match would hand back another anchor set's answer.
bool built_over(const lp_anchor_field& f, const std::unordered_map<entity_id, float>& pool)
{
    if (f.anchors.size() != pool.size())
        return false;
    for (const auto& kv : pool)
        if (!std::binary_search(f.anchors.begin(), f.anchors.end(), kv.first))
            return false;
    return true;
}

} // namespace

const lp_anchor_field& body_lp_anchor_field(world& w, entity_id body,
                                            const std::unordered_map<entity_id, float>& pool)
{
    const auto it = w.lp_anchor_fields.find(body);
    if (it != w.lp_anchor_fields.end() && built_over(it->second, pool))
        return it->second;

    // Built over the POOL's key set, not re-derived from the world: the pool is
    // the tick's snapshot of which anchors hold Logistic Points, and the caller
    // indexes it with the answer (`pools.at(nearest)`), so the answer must be one
    // of its keys even when an anchor changed state since the pool was made.
    std::vector<entity_id> anchors;
    anchors.reserve(pool.size());
    for (const auto& kv : pool)
        anchors.push_back(kv.first);
    std::sort(anchors.begin(), anchors.end());
    lp_anchor_field built = build_lp_anchor_field(w, body, std::move(anchors));
    return w.lp_anchor_fields.insert_or_assign(body, std::move(built)).first->second;
}

entity_id nearest_lp_anchor(world& w, entity_id body, entity_id from_tile,
                            const std::unordered_map<entity_id, float>& pool)
{
    if (pool.empty())
        return null_entity;
    // intra_body_path refuses an unknown or foreign endpoint as unreachable, so
    // every anchor did: nothing is nearest.
    const auto sit = w.tiles.find(from_tile);
    if (sit == w.tiles.end() || sit->second.body != body)
        return null_entity;
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end())
        return null_entity;
    const int gw = bit->second.grid_width;
    const int gh = bit->second.grid_height;
    if (gw <= 0 || sit->second.grid_y < 0 || sit->second.grid_y >= gh)
        return null_entity;

    const lp_anchor_field& f = body_lp_anchor_field(w, body, pool);
    const std::size_t idx =
        static_cast<std::size_t>(raster_idx(sit->second.grid_x, sit->second.grid_y, gw));
    if (idx >= f.nearest.size() || !(f.cost[idx] < 1e30f))
        return null_entity; // no anchor of the pool reaches this tile
    return f.nearest[idx];
}

// ---------------------------------------------------------------------------
// Physical scale and travel time (Ben, 2026-08-12)
// ---------------------------------------------------------------------------

float body_km_per_tile(const world& w, entity_id body)
{
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end())
        return 0.0f;

    const int gw = bit->second.grid_width;
    if (gw <= 0)
        return 0.0f;

    // Rocky-planet mass-radius relation, R proportional to M^0.27. A generation
    // -time constant, computed per call rather than cached because the callers
    // are per-dispatch, not per-frame.
    //
    // HELD AT ITS PRE-BL-1638 READ. Until generated body mass (BL-1638), a
    // generated world wrote `mass_earths` on the homeworld only, so every other
    // generated body read the 1.0 default here. Its mass is now generated and
    // saved, and the orbital graph reads it, but the ground distance scale must
    // not move with it: on a generated world (one with a home body) a non-home
    // body keeps reading Earth mass. A hand-built world with no home body reads
    // its field exactly as before.
    const bool held = w.home_body != null_entity && body != w.home_body;
    const float mass = (!held && bit->second.mass_earths > 0.0f) ? bit->second.mass_earths : 1.0f;
    const float radius_km = earth_radius_km * std::pow(mass, 0.27f);

    // Columns wrap, so the grid width spans the full circumference.
    constexpr float two_pi = 6.283185307f;
    return (two_pi * radius_km) / static_cast<float>(gw);
}

int convoy_travel_ticks(const world& w, entity_id body, const logistics_path& path)
{
    if (!path.reachable)
        return 1;

    const float km_per_tile = body_km_per_tile(w, body);
    if (km_per_tile <= 0.0f)
        return 1; // No scale for this body — fall back to the old one-tick haul.

    // `path.cost` is already terrain-weighted, so it is a count of EFFECTIVE
    // tiles rather than raw ones: a mountain crossing costs two plains'
    // traversal and therefore two plains' worth of days.
    const float effective_tiles = (path.cost > 0.0f)
                                      ? path.cost
                                      : static_cast<float>(path.tiles.size());
    const float km = effective_tiles * km_per_tile;

    const float km_per_day = path.crosses_ocean ? coastal_km_per_day : caravan_km_per_day;
    const float days       = km / km_per_day;

    // Quantise up to whole econ ticks: the economy clears quarterly, so a haul
    // lands on a clearing boundary or it does not land at all.
    const int ticks = static_cast<int>(days / static_cast<float>(econ_tick_days_world) + 0.999f);
    return ticks < 1 ? 1 : ticks;
}

// ---------------------------------------------------------------------------
// Convoy position (BL-458)
// ---------------------------------------------------------------------------

namespace {

/// One leg of a convoy's lane while it is being laid: where its tiles start in the
/// lane (the join tile it shares with the leg before) and the days it takes.
struct lane_leg
{
    std::size_t first = 0;
    float       days  = 0.0f;
};

/// Append one leg's tiles to @p out, oriented `from` -> `to`. The leg cache stores
/// its sequence lo->hi like intra_body_path (the ORIENTATION RULE below), so the
/// flip is owed here too. A tile shared with the previous leg's last (the port the
/// two legs meet at) is written once. Records the leg's start and its travel days
/// (leg_travel_days on the leg's own path cost, at @p mode's speed — the figure the
/// haul was priced and timed on). False when the leg has no path.
bool append_leg(world& w, entity_id party, entity_id body, entity_id from, entity_id to,
                leg_domain domain, convoy_mode mode, std::vector<entity_id>& out,
                std::vector<lane_leg>& legs)
{
    const logistics_path& lp = lane_leg_path(w, party, body, from, to, domain); // BL-1505
    if (!lp.reachable || lp.tiles.empty())
        return false;
    std::vector<entity_id> seq = lp.tiles; // copied: the cache entry stays canonical lo->hi
    if (from != std::min(from, to))
        std::reverse(seq.begin(), seq.end());
    std::size_t k = 0;
    if (!out.empty() && out.back() == seq.front())
        k = 1;
    lane_leg leg;
    leg.first = (k == 1) ? out.size() - 1 : out.size();
    leg.days  = leg_travel_days(w, body, lp.cost, mode);
    out.insert(out.end(), seq.begin() + static_cast<std::ptrdiff_t>(k), seq.end());
    legs.push_back(leg);
    return true;
}

/// BL-1255: append a RAIL leg station @p from -> station @p to (rail_leg_path,
/// already oriented from -> to), at rail speed. Same shared-tile rule as append_leg.
bool append_rail_leg(world& w, entity_id party, entity_id body, entity_id from, entity_id to,
                     std::vector<entity_id>& out, std::vector<lane_leg>& legs)
{
    // BL-1255 fix round (review 5, one price): the lane runs over the SAME
    // cut- and idle-respecting path the price was read off. Only when no such
    // path remains — the line was cut (or idled) under the cargo after dispatch —
    // does the lane fall back to the physical track, so a hostile unit standing
    // on the line is ON the lane and intercepts the cargo there (§ 7).
    logistics_path lp = rail_leg_path(w, body, from, to, /*respect_cuts=*/true);
    if (!lp.reachable || lp.tiles.empty())
        lp = rail_leg_path(w, body, from, to, /*respect_cuts=*/false);
    if (!lp.reachable || lp.tiles.empty())
        return false;
    // BL-1505: track runs where it runs. A line over a warring front is no lane for a party.
    if (party != null_entity && lane_crosses_warring_front(w, party, lp.tiles))
        return false;
    std::size_t k = 0;
    if (!out.empty() && out.back() == lp.tiles.front())
        k = 1;
    lane_leg leg;
    leg.first = (k == 1) ? out.size() - 1 : out.size();
    leg.days  = rail_travel_days(w, body, lp.cost);
    out.insert(out.end(), lp.tiles.begin() + static_cast<std::ptrdiff_t>(k), lp.tiles.end());
    legs.push_back(leg);
    return true;
}

/// THE CLOCK ALONG THE LANE (BL-1195). `at[i]` is the fraction of the whole journey's
/// time spent when the cargo reaches tile i: 0 at the origin, 1 at the destination.
/// Each leg takes its own days (caravan overland, coastal by sea — roughly five times
/// faster), and within a leg the days split over its hops in proportion to each hop's
/// PRICED edge cost — the node mean of the two tiles' traversal weights times the
/// river discount of the side the hop leaves by, exactly what `flood_edge_cost`
/// charges and the leg's path cost sums. So the clock reads the same cost the path
/// was priced on, and a convoy's progress (the fraction of its travel ticks elapsed)
/// maps to the tile the cargo is actually on, river stretches included. With no
/// physical scale on the body (no days at all) the tiles are spaced evenly, which is
/// what every reader did before.
std::vector<float> lane_clock(const world& w, const std::vector<entity_id>& tiles,
                              const std::vector<lane_leg>& legs)
{
    const std::size_t n = tiles.size();
    std::vector<float> at(n, 0.0f);
    if (n < 2)
        return at;

    // The cost of the hop a -> b as the flood prices it: `edge_traversal_cost`, the ONE
    // hop price (BL-1340) — node mean, the river discount on the side of `a` facing `b`
    // (the tile being LEFT; downstream cheaper than upstream), the road discount of that
    // crossing, and a bridged water node at its deck. The east-west wrap is undone so a
    // hop across the seam finds its side.
    const auto hop_cost = [&](entity_id ta, entity_id tb) {
        const auto ia = w.tiles.find(ta);
        const auto ib = w.tiles.find(tb);
        if (ia == w.tiles.end() || ib == w.tiles.end())
            return 1.0f;
        // ONE wrap rule, through the one helper (`road_side_between`): three different
        // guards for the same cylinder (gw > 1, gw > 2, none) lived in this file.
        return edge_traversal_cost(ia->second, ib->second, road_side_between(w, ta, tb));
    };

    std::vector<float> hop(n - 1, 0.0f); // days spent on hop i -> i+1
    float total = 0.0f;
    for (std::size_t l = 0; l < legs.size(); ++l)
    {
        const std::size_t a = legs[l].first;
        const std::size_t b = (l + 1 < legs.size()) ? legs[l + 1].first : n - 1;
        if (b <= a || !(legs[l].days > 0.0f) || !std::isfinite(legs[l].days))
            continue;
        float sum = 0.0f;
        for (std::size_t i = a; i < b; ++i)
        {
            hop[i] = hop_cost(tiles[i], tiles[i + 1]);
            sum += hop[i];
        }
        for (std::size_t i = a; i < b; ++i)
        {
            const float share = (sum > 0.0f) ? hop[i] / sum : 1.0f / static_cast<float>(b - a);
            hop[i] = legs[l].days * share;
        }
        total += legs[l].days;
    }

    if (!(total > 0.0f) || !std::isfinite(total))
    {
        for (std::size_t i = 0; i < n; ++i)
            at[i] = static_cast<float>(i) / static_cast<float>(n - 1);
        return at;
    }
    float run = 0.0f;
    for (std::size_t i = 1; i < n; ++i)
    {
        run += hop[i - 1];
        at[i] = std::min(run / total, 1.0f);
    }
    at[n - 1] = 1.0f;
    return at;
}

} // namespace

namespace {

convoy_route convoy_route_for(world& w, const convoy_component& cv, entity_id party)
{
    convoy_route route;

    const auto dm = w.markets.find(cv.dest_market);
    if (dm == w.markets.end())
        return route; // unresolved destination — no lane to stand on

    // The source's body. A market source carries its own; a convoy out of a
    // BODY-LEVEL pool (BL-1003: commit_convoy stamps its `source_market` null, as
    // no market sent it) takes it from the origin tile recorded at dispatch
    // (BL-1195), so it has a lane like any other.
    const auto sm = w.markets.find(cv.source_market);
    entity_id src_body = null_entity;
    if (sm != w.markets.end())
        src_body = sm->second.body;
    else if (cv.origin_tile != null_entity)
    {
        const auto ot = w.tiles.find(cv.origin_tile);
        if (ot != w.tiles.end())
            src_body = ot->second.body;
    }
    if (src_body == null_entity || src_body != dm->second.body)
        return route; // inter-body leg: in transit between bodies, on no tile

    const entity_id body = src_body;
    // BL-1195: the lane starts where the haul was priced from — the dispatch's
    // origin tile — and falls back to the source centre for a convoy that never
    // passed the dispatch seam (one built by hand, which records no route).
    const entity_id st = (cv.origin_tile != null_entity)
                             ? cv.origin_tile
                             : (sm != w.markets.end() ? sm->second.centre_tile : null_entity);
    const entity_id dt = dm->second.centre_tile;
    if (st == null_entity || dt == null_entity)
        return route; // an unanchored market has no centre to route from/to

    std::vector<entity_id> tiles;
    std::vector<lane_leg>  legs;

    // BL-1195 (SUPPLY.md § Logistical cost): THE LANE IS THE LEGS. A route that
    // crossed water was priced land -> port -> sea -> port -> land (BL-1186), so its
    // lane is those three legs end to end, through the two Ports recorded at
    // dispatch. Reading the direct centre-to-centre path instead put the head, the
    // vision beam, interdiction and capture on ground the cargo never crosses. The
    // Ports are fixed at dispatch; each leg's path is read from the network as it
    // stands now.
    if (cv.station_a != null_entity && cv.station_b != null_entity)
    {
        // BL-1255: road -> rail -> road through the two stations fixed at dispatch.
        // The rail leg is the path the price used (append_rail_leg), falling back to
        // the physical track only when the line was cut under the cargo, so a
        // hostile unit standing on it intercepts it (§ 7). Track lifted: no lane.
        if (!append_leg(w, party, body, st, cv.station_a, leg_domain::land, convoy_mode::land, tiles, legs)
            || !append_rail_leg(w, party, body, cv.station_a, cv.station_b, tiles, legs)
            || !append_leg(w, party, body, cv.station_b, dt, leg_domain::land, convoy_mode::land, tiles,
                           legs))
            return route;
    }
    else if (cv.port_a != null_entity && cv.port_b != null_entity)
    {
        if (!append_leg(w, party, body, st, cv.port_a, leg_domain::land, convoy_mode::land, tiles, legs))
            return route; // a leg the dispatch walked no longer exists: no lane
        route.sea_first = static_cast<int>(tiles.size()) - 1;
        if (!append_leg(w, party, body, cv.port_a, cv.port_b, leg_domain::sea, convoy_mode::sea,
                        tiles, legs))
            return route;
        route.sea_last = static_cast<int>(tiles.size()) - 1;
        if (!append_leg(w, party, body, cv.port_b, dt, leg_domain::land, convoy_mode::land, tiles,
                        legs))
            return route;
    }
    else
    {
        // One overland leg, chosen exactly as route_intra_body chose it: the
        // unconfined cheapest path while it stays on land, else the cheapest
        // LAND-ONLY path (a pair whose cheapest path crosses water but which has a
        // road round).
        const logistics_path& lp = lane_path(w, party, body, st, dt); // BL-1505
        if (!lp.reachable || lp.tiles.empty())
            return route;
        bool laid = false;
        if (lp.crosses_ocean)
            laid = append_leg(w, party, body, st, dt, leg_domain::land, convoy_mode::land, tiles, legs);
        // No overland road: only a convoy built outside the dispatch seam reaches
        // here (the router refuses such a pair a land route). It keeps the direct
        // path, the one lane it can be given.
        if (!laid)
        {
            tiles = lp.tiles; // copied: the cache entry stays canonical lo->hi
            // THE ORIENTATION RULE (BL-458). intra_body_path stores its sequence
            // lo->hi under its ordered (src, dst) key (BL-1126), so the cached order
            // is source->destination only when the source tile is the lower id. Flip
            // it when it is not. Skipping this puts a convoy's head at the far end of
            // its own lane about half the time, and the vision beam renders
            // identically either way, so nothing on screen would report it.
            if (st != std::min(st, dt))
                std::reverse(tiles.begin(), tiles.end());
            legs.clear();
            legs.push_back({0, leg_travel_days(w, body, lp.cost, cv.mode == convoy_mode::sea
                                                                     ? convoy_mode::sea
                                                                     : convoy_mode::land)});
        }
    }

    route.body  = body;
    route.at    = lane_clock(w, tiles, legs);
    for (const lane_leg& l : legs)
        if (std::isfinite(l.days) && l.days > 0.0f)
            route.days += l.days;
    route.tiles = std::move(tiles);
    return route;
}

} // namespace

convoy_route convoy_route_under(world& w, const convoy_component& cv, entity_id party)
{
    return convoy_route_for(w, cv, party);
}

convoy_route convoy_route_tiles(world& w, const convoy_component& cv)
{
    return convoy_route_for(w, cv, lane_party(w, cv.corp));
}

bool convoy_stranded_by_front(world& w, const convoy_component& cv)
{
    const entity_id party = lane_party(w, cv.corp);
    return party != null_entity && convoy_route_for(w, cv, party).tiles.empty()
        && !convoy_route_for(w, cv, null_entity).tiles.empty();
}

int convoy_lane_index(const std::vector<float>& at, float progress)
{
    if (at.empty())
        return -1;
    const float p = std::isfinite(progress) ? std::clamp(progress, 0.0f, 1.0f) : 0.0f;
    // An arrived convoy stands on the destination, always. The clock's tail can
    // clamp to 1 a tile or more early (float rounding in lane_clock's running sum),
    // and lower_bound would then answer the FIRST tile reading 1 — leaving the
    // destination out of the last tick's sweep.
    const int n = static_cast<int>(at.size());
    if (p >= 1.0f)
        return n - 1;
    // The tile whose clock reading is nearest p. lower_bound finds i, the first
    // tile reading >= p; p sits between at[i-1] and at[i], and an exact tie between
    // those two goes to the later tile, i. Where several tiles share one reading (a
    // hop of zero time), lower_bound lands on the first of them.
    const auto it = std::lower_bound(at.begin(), at.end(), p);
    if (it == at.end())
        return n - 1;
    const int i = static_cast<int>(it - at.begin());
    if (i == 0)
        return 0;
    const float up   = at[static_cast<std::size_t>(i)] - p;
    const float down = p - at[static_cast<std::size_t>(i - 1)];
    return (up <= down) ? i : i - 1;
}

entity_id convoy_tile_at(world& w, const convoy_component& cv)
{
    const convoy_route route = convoy_route_tiles(w, cv);
    const int head = convoy_lane_index(route.at, cv.progress);
    if (head < 0)
        return null_entity;
    return route.tiles[static_cast<std::size_t>(head)];
}

// ---------------------------------------------------------------------------
// Railways (BL-1255) — see logistics.hpp
// ---------------------------------------------------------------------------

namespace {

/// The four cardinal neighbours of grid cell (x, y) on a gw x gh grid, columns
/// wrapping; -1 for a step off the top or bottom edge. Fixed order N, E, S, W.
std::array<int, 4> rail_neighbours(int x, int y, int gw, int gh)
{
    std::array<int, 4> n{-1, -1, -1, -1};
    if (y > 0)      n[0] = (y - 1) * gw + x;
    n[1] = y * gw + ((x + 1) % gw);
    if (y + 1 < gh) n[2] = (y + 1) * gw + x;
    n[3] = y * gw + ((x + gw - 1) % gw);
    return n;
}

} // namespace

bool tile_has_track(const world& w, entity_id tile)
{
    return tile != null_entity && w.rail_track.count(tile) != 0;
}

bool tile_touches_track(world& w, entity_id tile)
{
    if (tile_has_track(w, tile))
        return true;
    const auto tit = w.tiles.find(tile);
    if (tit == w.tiles.end() || w.rail_track.empty())
        return false;
    const auto bit = w.bodies.find(tit->second.body);
    if (bit == w.bodies.end())
        return false;
    const int gw = bit->second.grid_width, gh = bit->second.grid_height;
    const std::vector<entity_id>& grid = body_tile_grid(w, tit->second.body);
    for (const int ni : rail_neighbours(tit->second.grid_x, tit->second.grid_y, gw, gh))
        if (ni >= 0 && static_cast<std::size_t>(ni) < grid.size()
            && tile_has_track(w, grid[static_cast<std::size_t>(ni)]))
            return true;
    return false;
}

entity_id rail_operator(const world& w, entity_id owner)
{
    // BL-1407 (RELATIONS.md § Stance: stance is between nations): the track's
    // owner IS its operator — a nation; the champion that once operated it
    // retired with the corporation.
    if (owner == null_entity)
        return null_entity;
    return w.nations.count(owner) != 0 ? owner : null_entity;
}

std::vector<entity_id> rail_cut_tiles(const world& w, entity_id body)
{
    std::vector<entity_id> cut;
    if (w.rail_track.empty() || w.units.empty() || w.corp_hostile_pairs.empty())
        return cut;
    for (const auto& [uid, uc] : w.units)
    {
        (void)uid;
        if (uc.position == null_entity || uc.owner == null_entity || uc.count <= 0)
            continue;
        const auto rt = w.rail_track.find(uc.position);
        if (rt == w.rail_track.end())
            continue;
        const auto tit = w.tiles.find(uc.position);
        if (tit == w.tiles.end() || tit->second.body != body)
            continue;
        const entity_id op = rail_operator(w, rt->second);
        if (op != null_entity && uc.owner != op && is_hostile(w, uc.owner, op))
            cut.push_back(uc.position);
    }
    // Sorted and unique: the unit walk is unordered, the set is not.
    std::sort(cut.begin(), cut.end());
    cut.erase(std::unique(cut.begin(), cut.end()), cut.end());
    return cut;
}

namespace {

/// BFS over uncut track from station tile @p from: per raster cell, the step
/// count (-1 unreached) and the parent cell. Expansion runs from the start and
/// from track tiles only; a non-track tile beside the line (a station standing
/// next to it) is reached as a SINK and never expanded, so a train never runs
/// across open ground. The first step out of the start must land on track
/// unless the start itself is track. Neighbour order is fixed (N, E, S, W) and
/// the frontier is FIFO, so the parent chain is a pure function of the grid.
void rail_bfs(world& w, entity_id body, entity_id from, const std::vector<entity_id>& cut,
              std::vector<int>& dist, std::vector<int>& parent, bool respect_idle = true)
{
    const auto bit = w.bodies.find(body);
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    dist.assign(grid.size(), -1);
    parent.assign(grid.size(), -1);
    const auto tit = w.tiles.find(from);
    if (bit == w.bodies.end() || tit == w.tiles.end() || tit->second.body != body)
        return;
    const int gw = bit->second.grid_width, gh = bit->second.grid_height;
    // BL-1255 fix round: IDLE track (its owner's upkeep unfunded this tick,
    // `world::rail_idle`) carries nothing, exactly as cut track does.
    const auto is_cut = [&](entity_id t) {
        if (std::binary_search(cut.begin(), cut.end(), t))
            return true;
        if (!respect_idle || w.rail_idle.empty())
            return false;
        const auto rt = w.rail_track.find(t);
        return rt != w.rail_track.end() && w.rail_idle.count(rt->second) != 0;
    };
    const int start = tit->second.grid_y * gw + tit->second.grid_x;
    if (start < 0 || static_cast<std::size_t>(start) >= grid.size())
        return;
    const bool start_on_track = tile_has_track(w, from) && !is_cut(from);
    std::vector<int> frontier{start};
    dist[static_cast<std::size_t>(start)] = 0;
    for (std::size_t head = 0; head < frontier.size(); ++head)
    {
        const int c = frontier[head];
        const entity_id ct = grid[static_cast<std::size_t>(c)];
        const bool c_track = tile_has_track(w, ct);
        if (c != start && !c_track)
            continue; // a sink: reached, never expanded
        for (const int n : rail_neighbours(c % gw, c / gw, gw, gh))
        {
            if (n < 0 || static_cast<std::size_t>(n) >= grid.size() || dist[static_cast<std::size_t>(n)] >= 0)
                continue;
            const entity_id nt = grid[static_cast<std::size_t>(n)];
            if (nt == null_entity || is_cut(nt))
                continue;
            // Off the start: a start beside the line steps only onto track.
            if (c == start && !start_on_track && !tile_has_track(w, nt))
                continue;
            dist[static_cast<std::size_t>(n)]   = dist[static_cast<std::size_t>(c)] + 1;
            parent[static_cast<std::size_t>(n)] = c;
            frontier.push_back(n);
        }
    }
}

} // namespace

const world::rail_network& body_rail_network(world& w, entity_id body)
{
    std::vector<entity_id> cut = rail_cut_tiles(w, body);
    const auto it = w.rail_networks.find(body);
    if (it != w.rail_networks.end() && it->second.cut == cut)
        return it->second;

    world::rail_network net;
    net.cut = cut;
    if (!w.rail_track.empty())
    {
        for (const auto& [bid, bc] : w.buildings)
        {
            (void)bid;
            // BL-1255 (review 3): an unfunded (state_idle) station carries nothing
            // either; the funding gate clears the network when one flips.
            if (bc.type != building_type::railway_station || bc.ticks_remaining > 0 || bc.decommissioned
                || bc.state_idle)
                continue;
            const auto tit = w.tiles.find(bc.tile);
            if (tit == w.tiles.end() || tit->second.body != body)
                continue;
            if (tile_touches_track(w, bc.tile))
                net.stations.push_back(bc.tile);
        }
        std::sort(net.stations.begin(), net.stations.end());
        net.stations.erase(std::unique(net.stations.begin(), net.stations.end()), net.stations.end());
    }
    const std::size_t n = net.stations.size();
    net.steps.assign(n, std::vector<int>(n, -1));
    if (n >= 2)
    {
        const int gw = w.bodies.at(body).grid_width;
        std::vector<int> dist, parent;
        for (std::size_t i = 0; i < n; ++i)
        {
            rail_bfs(w, body, net.stations[i], cut, dist, parent);
            for (std::size_t j = 0; j < n; ++j)
            {
                if (j == i)
                    continue;
                const tile_component& tj = w.tiles.at(net.stations[j]);
                const int cj = tj.grid_y * gw + tj.grid_x;
                if (cj >= 0 && static_cast<std::size_t>(cj) < dist.size())
                    net.steps[i][j] = dist[static_cast<std::size_t>(cj)];
            }
        }
    }
    return w.rail_networks.insert_or_assign(body, std::move(net)).first->second;
}

logistics_path rail_leg_path(world& w, entity_id body, entity_id a, entity_id b,
                             bool respect_cuts)
{
    logistics_path out;
    if (a == null_entity || b == null_entity || a == b)
        return out;
    const auto bit = w.bodies.find(body);
    const auto bt  = w.tiles.find(b);
    if (bit == w.bodies.end() || bt == w.tiles.end() || bt->second.body != body)
        return out;
    const int gw = bit->second.grid_width;
    std::vector<int> dist, parent;
    rail_bfs(w, body, a, respect_cuts ? rail_cut_tiles(w, body) : std::vector<entity_id>{}, dist,
             parent, respect_cuts);
    const int cb = bt->second.grid_y * gw + bt->second.grid_x;
    if (cb < 0 || static_cast<std::size_t>(cb) >= dist.size() || dist[static_cast<std::size_t>(cb)] < 0)
        return out;
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    std::vector<entity_id> tiles;
    for (int c = cb; c >= 0; c = parent[static_cast<std::size_t>(c)])
        tiles.push_back(grid[static_cast<std::size_t>(c)]);
    std::reverse(tiles.begin(), tiles.end()); // a -> b
    out.reachable = true;
    out.cost      = static_cast<float>(dist[static_cast<std::size_t>(cb)]);
    out.tiles     = std::move(tiles);
    return out;
}

float rail_travel_days(const world& w, entity_id body, float steps)
{
    const float km_per_tile = body_km_per_tile(w, body);
    if (km_per_tile <= 0.0f || !(steps > 0.0f))
        return 0.0f;
    return steps * km_per_tile / rail_km_per_day;
}

// ---------------------------------------------------------------------------
// A road lay: the caches it can move, and only those (LOGISTICS.md § 4)
// ---------------------------------------------------------------------------
// place_road lowers the price of ONE crossing — both halves of one edge — and
// touches no other tile, building or anchor. invalidate_logistics_caches drops
// every logistics cache in the world for it; with rival nations laying roads
// (BL-1837) that clear fired several times a month and every flood field the sim
// reads was rebuilt behind it, serially. invalidate_logistics_caches_after_road
// keeps every cached answer the lay provably cannot move, and drops or repairs
// the rest, so what a reader gets is bit for bit what a full clear and a rebuild
// would have given it. Nothing here is saved or hashed.

namespace {

/// Every relaxation the flood builder (build_unconfined_flood when @p leg is false,
/// build_leg_flood with no party when true) makes OUT OF the settled cell @p c INTO
/// the cell @p t, in the builder's own order, calling @p fn with the candidate
/// distance it compares against t's label. The same gates and the same arithmetic
/// as the builder's loop, over @p tile_at, so a caller can ask it of the tiles as
/// they stand or as they stood before a lay. Called only when t is not yet settled
/// at c's turn (the builder skips a settled target before any of this).
template <class TileAt, class Fn>
void flood_relaxations_into(const logistics_flood_field& f, bool leg, leg_domain domain,
                            int gw, int gh, const TileAt& tile_at, int c, int t, Fn&& fn)
{
    const tile_component* cur_tc = tile_at(c);
    if (!cur_tc)
        return;
    const int row = c / gw, col = c % gw;
    const auto wet = [domain](const tile_component& tc) {
        return domain == leg_domain::sea ? is_sea(tc.substrate) : is_water(tc.substrate);
    };
    const bool cur_water = leg && wet(*cur_tc);
    if (leg && domain == leg_domain::sea && !cur_water && c != f.anchor_idx)
        return; // the builder settles this cell but never expands it
    const float d = f.dist[static_cast<std::size_t>(c)];
    // The builder's own steps: a sea leg the cardinal four, every other flood the road
    // diagonals too (BL-1862), each read off the tiles as @p tile_at gives them.
    const int steps = (leg && domain == leg_domain::sea) ? 4 : k_flood_steps;
    for (int i = 0; i < steps; ++i)
    {
        int dc = 0, dr = 0;
        if (!flood_step(*cur_tc, row, i, dc, dr))
            continue;
        const int nr = row + dr;
        if (nr < 0 || nr >= gh)
            continue;
        const int nc = ((col + dc) % gw + gw) % gw;
        if (raster_idx(nc, nr, gw) != t)
            continue;
        const tile_component* n_tc = tile_at(t);
        if (!n_tc)
            continue;
        if (leg)
        {
            const bool n_water = wet(*n_tc);
            if (domain == leg_domain::land && n_water && !flood_edge_is_bridge(*n_tc, nr, dc, dr))
                continue;
            if (domain == leg_domain::sea && !cur_water && !n_water)
                continue;
        }
        const float edge = flood_edge_cost(*cur_tc, *n_tc, nr, dc, dr);
        const float nd   = d + edge;
        fn(nd);
    }
    if (leg && domain == leg_domain::sea)
    {
        const auto& off = hex_neighbors::offsets(row);
        for (int side = 0; side < 6; ++side)
        {
            const int nr = row + off[side][1];
            if (nr < 0 || nr >= gh)
                continue;
            const int nc = ((col + off[side][0]) % gw + gw) % gw;
            if (raster_idx(nc, nr, gw) != t)
                continue;
            const tile_component* n_tc = tile_at(t);
            if (!n_tc)
                continue;
            if (cur_water == wet(*n_tc))
                continue;
            const float edge = edge_traversal_cost(*n_tc, *cur_tc, (side + 3) % 6);
            const float nd   = f.dist[static_cast<std::size_t>(c)] + edge;
            fn(nd);
        }
    }
}

/// TRUE ONLY WHEN a rebuild of @p f after the lay would replay the build that made it,
/// step for step — so the cached field IS the rebuild, came_from and its tie-breaks
/// included. Cells @p ia and @p ib are the crossing's two ends; @p tile_old and
/// @p tile_new read the tiles before and after the lay.
///
/// WHY THIS AND NOT A REPAIR. A flood field stores each cell's next hop, and where two
/// neighbours offer a cell the same float cost the hop it keeps is whichever of them the
/// builder's heap popped first — and the heap does not order equal keys stably, so ANY
/// change to what was pushed can reorder ties anywhere downstream. A repaired field could
/// hold a different (equally cheap) hop than a rebuild, and a path is its tiles. So a
/// field is kept only where the lay changes nothing the builder did, and dropped
/// otherwise (a rebuild then gives exactly what a full clear would have).
///
/// THE ARGUMENT. Nothing the builder does reads the crossing except the one relaxation
/// across it: out of whichever end settles first (s) into the other (t) — the other way
/// round, s is already settled and is skipped before the hop is priced. The builder pops
/// in non-decreasing cost, so where dist[s] < dist[t] s settles first (t never settles
/// if it was unreached). At s's turn t's label is at most m, the least candidate offered
/// it by any neighbour u that settled before s — every u with dist[u] < dist[s] did. If
/// the crossing's candidate is no less than m, before the lay and after it, the
/// relaxation writes nothing and pushes nothing in either build, so the two builds
/// are the same build. Ends at an equal finite distance are dropped (who settled first
/// is the heap's call); two unreached ends never settle, so the crossing is never read.
template <class TileOld, class TileNew>
bool flood_unmoved_by_crossing(const logistics_flood_field& f, bool leg, leg_domain domain,
                               int gw, int gh, const TileOld& tile_old, const TileNew& tile_new,
                               int ia, int ib)
{
    const std::size_t total = static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh);
    if (f.dist.size() != total || ia < 0 || ib < 0
        || static_cast<std::size_t>(ia) >= total || static_cast<std::size_t>(ib) >= total)
        return false;
    const float da = f.dist[static_cast<std::size_t>(ia)];
    const float db = f.dist[static_cast<std::size_t>(ib)];
    if (!(da < 1e30f) && !(db < 1e30f))
        return true;
    if (da == db)
        return false;
    const int s = (da < db) ? ia : ib;
    const int t = (da < db) ? ib : ia;
    const float ds = f.dist[static_cast<std::size_t>(s)];

    // Every cell that can relax t: its cardinal and hex neighbours (a superset;
    // flood_relaxations_into admits only the builder's own hops).
    int cand[10];
    int nc_count = 0;
    {
        const int row = t / gw, col = t % gw;
        for (int i = 0; i < 4; ++i)
        {
            const int r = row + k_flood_off_dr[i];
            if (r < 0 || r >= gh)
                continue;
            cand[nc_count++] = raster_idx(col + k_flood_off_dc[i], r, gw);
        }
        const auto& off = hex_neighbors::offsets(row);
        for (int side = 0; side < 6; ++side)
        {
            const int r = row + off[side][1];
            if (r < 0 || r >= gh)
                continue;
            cand[nc_count++] = raster_idx(col + off[side][0], r, gw);
        }
    }

    const auto quiet = [&](const auto& tile_at) {
        float m = 1e30f; // t's label before anything offers it one
        for (int k = 0; k < nc_count; ++k)
        {
            const int u = cand[k];
            if (u == s || !(f.dist[static_cast<std::size_t>(u)] < ds))
                continue;
            flood_relaxations_into(f, leg, domain, gw, gh, tile_at, u, t,
                                   [&](float nd) { if (nd < m) m = nd; });
        }
        bool writes = false;
        flood_relaxations_into(f, leg, domain, gw, gh, tile_at, s, t,
                               [&](float nd) { if (nd < m) writes = true; });
        return !writes;
    };
    return quiet(tile_old) && quiet(tile_new);
}

void (*g_road_lay_audit_hook)(world&) = nullptr;

} // namespace

void set_logistics_road_lay_hook(void (*hook)(world&))
{
    g_road_lay_audit_hook = hook;
}

road_lay_batch::road_lay_batch(world& w) : m_w(w) { ++lp_route_shared_of(w).road_batches; }

road_lay_batch::~road_lay_batch()
{
    if (--lp_route_shared_of(m_w).road_batches == 0)
        rewarm_flood_fields(m_w);
}

void invalidate_logistics_caches_after_road(world& w, entity_id tile_a, entity_id tile_b,
                                            const tile_component& old_a,
                                            const tile_component& old_b)
{
    const auto ita = w.tiles.find(tile_a);
    const auto itb = w.tiles.find(tile_b);
    const auto bit = (ita != w.tiles.end()) ? w.bodies.find(ita->second.body) : w.bodies.end();
    if (ita == w.tiles.end() || itb == w.tiles.end() || ita->second.body != itb->second.body
        || bit == w.bodies.end())
    {
        invalidate_logistics_caches(w);
        return;
    }
    const entity_id body = ita->second.body;
    const int gw = bit->second.grid_width;
    const int gh = bit->second.grid_height;
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    const std::size_t total = static_cast<std::size_t>(gw > 0 ? gw : 0) * static_cast<std::size_t>(gh > 0 ? gh : 0);
    const tile_component& na = ita->second;
    const tile_component& nb = itb->second;
    const bool placed = gw > 0 && gh > 0 && grid.size() >= total
                     && na.grid_y >= 0 && na.grid_y < gh && nb.grid_y >= 0 && nb.grid_y < gh
                     && old_a.grid_x == na.grid_x && old_a.grid_y == na.grid_y
                     && old_b.grid_x == nb.grid_x && old_b.grid_y == nb.grid_y;
    const int ia = placed ? raster_idx(na.grid_x, na.grid_y, gw) : -1;
    const int ib = placed ? raster_idx(nb.grid_x, nb.grid_y, gw) : -1;
    if (!placed || ia == ib || grid[static_cast<std::size_t>(ia)] != tile_a
        || grid[static_cast<std::size_t>(ib)] != tile_b)
    {
        invalidate_logistics_caches(w);
        return;
    }

    // The tiles as they stand, and as they stood before the lay (only the crossing's
    // two ends differ).
    const auto tile_new = [&](int idx) -> const tile_component* {
        const entity_id tid = grid[static_cast<std::size_t>(idx)];
        if (tid == null_entity)
            return nullptr;
        const auto tit = w.tiles.find(tid);
        return (tit != w.tiles.end()) ? &tit->second : nullptr;
    };
    const auto tile_old = [&](int idx) -> const tile_component* {
        if (idx == ia) return &old_a;
        if (idx == ib) return &old_b;
        return tile_new(idx);
    };

    // ---- Flood fields: kept where the lay provably changes nothing; dropped otherwise.
    std::vector<std::pair<entity_id, entity_id>>                dropped_u;
    std::vector<std::tuple<entity_id, entity_id, std::uint8_t>> dropped_l;
    for (auto it = w.logistics_flood_fields.begin(); it != w.logistics_flood_fields.end();)
    {
        if (it->first.first != body
            || flood_unmoved_by_crossing(it->second, false, leg_domain{}, gw, gh, tile_old, tile_new, ia, ib))
        {
            ++it;
            continue;
        }
        if (it->second.asked)
            dropped_u.push_back(it->first);
        it = w.logistics_flood_fields.erase(it);
    }
    for (auto it = w.leg_flood_fields.begin(); it != w.leg_flood_fields.end();)
    {
        if (std::get<0>(it->first) != body
            || flood_unmoved_by_crossing(it->second, true, static_cast<leg_domain>(std::get<2>(it->first)),
                                         gw, gh, tile_old, tile_new, ia, ib))
        {
            ++it;
            continue;
        }
        if (it->second.asked)
            dropped_l.push_back(it->first);
        it = w.leg_flood_fields.erase(it);
    }
    // rewarm_flood_fields rebuilds what was dropped (it skips what still stands).
    w.flood_rewarm_keys.insert(w.flood_rewarm_keys.end(), dropped_u.begin(), dropped_u.end());
    w.leg_flood_rewarm_keys.insert(w.leg_flood_rewarm_keys.end(), dropped_l.begin(), dropped_l.end());
    std::sort(w.flood_rewarm_keys.begin(), w.flood_rewarm_keys.end());
    w.flood_rewarm_keys.erase(std::unique(w.flood_rewarm_keys.begin(), w.flood_rewarm_keys.end()),
                              w.flood_rewarm_keys.end());
    std::sort(w.leg_flood_rewarm_keys.begin(), w.leg_flood_rewarm_keys.end());
    w.leg_flood_rewarm_keys.erase(std::unique(w.leg_flood_rewarm_keys.begin(), w.leg_flood_rewarm_keys.end()),
                                  w.leg_flood_rewarm_keys.end());

    // ---- Pair paths: a pair is read off its destination's field and nothing else, so
    // it stands exactly as long as that field does. A same-tile or refused pair holds no
    // field; one on this body is dropped too (its rebuild is the same trivial answer).
    for (auto it = w.astar_cost_cache.begin(); it != w.astar_cost_cache.end();)
    {
        const auto& [pb, src, dst] = it->first;
        (void)src;
        if (pb == body && w.logistics_flood_fields.count(std::make_pair(pb, dst)) == 0)
            it = w.astar_cost_cache.erase(it);
        else
            ++it;
    }
    for (auto it = w.leg_path_cache.begin(); it != w.leg_path_cache.end();)
    {
        const auto& [pb, src, dst, dom] = it->first;
        (void)src;
        if (pb == body && w.leg_flood_fields.count(std::make_tuple(pb, dst, dom)) == 0)
            it = w.leg_path_cache.erase(it);
        else
            ++it;
    }

    // ---- The warring lanes (BL-1505): rebuilt only at war, and cheap; dropped whole.
    w.lane_path_cache.clear();
    w.lane_flood_fields.clear();

    // ---- The reach field: CLEARED, every body, as the full clear does. tile_reach_cost
    // reads a field's ABSENCE (-1, not computed) and several callers read it without
    // warming first, so a repaired field would answer where the old clear left -1 and
    // move the world (cold review, 2026-12-05). The rebuild is cheap (~3 s in 60 months).
    w.body_reach_cost.clear();

    // ---- The nearest-anchor field: a lexicographic label whose tie-breaks are not a
    // fixed point (build_lp_anchor_field), so this body's is dropped.
    w.lp_anchor_fields.erase(body);

    // ---- The power grid reads only WHICH land tiles carry a road. A crossing between
    // two tiles that already did (or a water end, which wires nothing) moves no grid.
    const auto wires_nothing_new = [](const tile_component& before) {
        return is_water(before.substrate) || tile_has_road(before);
    };
    if (!wires_nothing_new(old_a) || !wires_nothing_new(old_b))
    {
        w.power_grid_of_province.clear();
        w.power_grid_built = false;
    }

    // ---- Untouched: the port set (buildings), the rail networks (track, stations,
    // cuts) and the ports' sea fields (lanes and ports) read no road at all.

    // ---- The hop table: a hop reads its two ends, so only the crossing's ends and the
    // cells that step onto them are read again. Every other table is untouched. Only a table
    // that stood right up to THIS lay (one count of the catchment's) is kept.
    const lp_tile_stamp stood{w.logistics_cache_generation, w.catchment_generation - 1};
    bump_logistics_cache_generation(w); // BL-1195: the UI's lane cache re-reads on this
    for (auto& [b, entry] : lp_route_shared_of(w).flood_hops)
    {
        auto& [stamp, held] = entry;
        if (held == nullptr || !(stamp == stood) || (b == body && (held->gw != gw || held->gh != gh)))
            continue; // already stale: built afresh when next asked for
        if (b == body)
            for (const int end : {ia, ib})
            {
                read_hops(*held, tile_new, end);
                const int row = end / gw, col = end % gw;
                for (int dr = -1; dr <= 1; ++dr)
                    for (int dc = -1; dc <= 1; ++dc)
                        if (row + dr >= 0 && row + dr < gh)
                            read_hops(*held, tile_new, raster_idx(col + dc, row + dr, gw));
            }
        stamp = lp_tile_stamp_of(w);
    }

    // The dropped fields the sim was reading, rebuilt now on worker threads rather than
    // one at a time by whoever asks next (rewarm_flood_fields: the same fields, bit for
    // bit; only the wait moves). A batch of lays rebuilds once, at its end.
    if (lp_route_shared_of(w).road_batches == 0)
        rewarm_flood_fields(w);

    if (g_road_lay_audit_hook != nullptr)
        g_road_lay_audit_hook(w);
}

namespace {

bool same_field(const logistics_flood_field& a, const logistics_flood_field& b)
{
    return a.anchor_idx == b.anchor_idx && a.dist.size() == b.dist.size()
        && a.came_from == b.came_from && a.crossed == b.crossed
        && (a.dist.empty()
            || std::memcmp(a.dist.data(), b.dist.data(), a.dist.size() * sizeof(float)) == 0);
}

std::string field_diff(const char* kind, entity_id body, entity_id anchor, const logistics_flood_field& held,
                       const logistics_flood_field& fresh)
{
    int dist = 0, hop = 0, crossed = 0;
    for (std::size_t i = 0; i < held.dist.size() && i < fresh.dist.size(); ++i)
    {
        if (std::memcmp(&held.dist[i], &fresh.dist[i], sizeof(float)) != 0) ++dist;
        if (held.came_from[i] != fresh.came_from[i]) ++hop;
        if (held.crossed[i] != fresh.crossed[i]) ++crossed;
    }
    return std::string(kind) + " body " + std::to_string(body) + " anchor " + std::to_string(anchor)
         + ": dist " + std::to_string(dist) + ", next hop " + std::to_string(hop) + ", crossed "
         + std::to_string(crossed) + " cells differ";
}

bool same_path(const logistics_path& a, const logistics_path& b)
{
    return a.reachable == b.reachable && a.crosses_ocean == b.crosses_ocean && a.tiles == b.tiles
        && std::memcmp(&a.cost, &b.cost, sizeof(float)) == 0;
}

} // namespace

logistics_cache_audit_result audit_logistics_caches(world& w)
{
    logistics_cache_audit_result r;
    const auto body_dims = [&](entity_id body, int& gw, int& gh) {
        const auto bit = w.bodies.find(body);
        if (bit == w.bodies.end()) return false;
        gw = bit->second.grid_width;
        gh = bit->second.grid_height;
        return gw > 0 && gh > 0;
    };
    // The hop tables: each body's read off its tiles afresh, the held one compared with it,
    // and every field below rebuilt on the fresh one.
    std::map<entity_id, flood_hop_table> hops;
    const auto fresh_hops = [&](entity_id body, int gw, int gh) -> const flood_hop_table& {
        auto it = hops.find(body);
        if (it == hops.end())
            it = hops.emplace(body, build_flood_hops(w, gw, gh, body_tile_grid(w, body))).first;
        return it->second;
    };
    for (const auto& [body, entry] : lp_route_shared_of(w).flood_hops)
    {
        int gw = 0, gh = 0;
        if (entry.second == nullptr || !(entry.first == lp_tile_stamp_of(w)) || !body_dims(body, gw, gh))
            continue;
        ++r.fields;
        if (!(*entry.second == fresh_hops(body, gw, gh)))
        {
            ++r.mismatches;
            if (r.first_bad.empty())
                r.first_bad = "hop table body " + std::to_string(body);
        }
    }
    for (const auto& [key, f] : w.logistics_flood_fields)
    {
        int gw = 0, gh = 0;
        const auto tit = w.tiles.find(key.second);
        if (!body_dims(key.first, gw, gh) || tit == w.tiles.end()) { ++r.mismatches; continue; }
        const logistics_flood_field fresh =
            build_unconfined_flood(fresh_hops(key.first, gw, gh), tit->second);
        ++r.fields;
        if (!same_field(f, fresh))
        {
            ++r.mismatches;
            ++r.bad_unconfined;
            if (r.first_bad.empty())
                r.first_bad = field_diff("unconfined", key.first, key.second, f, fresh);
        }
    }
    for (const auto& [key, f] : w.leg_flood_fields)
    {
        int gw = 0, gh = 0;
        const auto tit = w.tiles.find(std::get<1>(key));
        if (!body_dims(std::get<0>(key), gw, gh) || tit == w.tiles.end()) { ++r.mismatches; continue; }
        const logistics_flood_field fresh =
            build_leg_flood(w, null_entity, static_cast<leg_domain>(std::get<2>(key)), gw, gh,
                            body_tile_grid(w, std::get<0>(key)), tit->second,
                            fresh_hops(std::get<0>(key), gw, gh));
        ++r.fields;
        if (!same_field(f, fresh))
        {
            ++r.mismatches;
            ++r.bad_leg;
            if (r.first_bad.empty())
                r.first_bad = field_diff(std::get<2>(key) == static_cast<std::uint8_t>(leg_domain::sea) ? "leg-sea" : "leg-land",
                                         std::get<0>(key), std::get<1>(key), f, fresh);
        }
    }
    // Pairs: each re-derived from scratch (its key dropped, asked again, compared, the
    // fresh answer left standing — the same value).
    {
        std::vector<std::tuple<entity_id, entity_id, entity_id>> keys;
        for (const auto& kv : w.astar_cost_cache) keys.push_back(kv.first);
        for (const auto& k : keys)
        {
            const logistics_path held = w.astar_cost_cache.at(k);
            w.astar_cost_cache.erase(k);
            const logistics_path& fresh = intra_body_path(w, std::get<0>(k), std::get<1>(k), std::get<2>(k));
            ++r.pairs;
            if (!same_path(held, fresh)) { ++r.mismatches; ++r.bad_pairs; }
        }
        std::vector<std::tuple<entity_id, entity_id, entity_id, std::uint8_t>> lkeys;
        for (const auto& kv : w.leg_path_cache) lkeys.push_back(kv.first);
        for (const auto& k : lkeys)
        {
            const logistics_path held = w.leg_path_cache.at(k);
            w.leg_path_cache.erase(k);
            const logistics_path& fresh = intra_body_leg_path(w, std::get<0>(k), std::get<1>(k), std::get<2>(k),
                                                              static_cast<leg_domain>(std::get<3>(k)));
            ++r.pairs;
            if (!same_path(held, fresh)) { ++r.mismatches; ++r.bad_pairs; }
        }
    }
    // Reach fields: each rebuilt from scratch beside the held one.
    {
        std::vector<entity_id> bodies;
        for (const auto& kv : w.body_reach_cost) bodies.push_back(kv.first);
        std::sort(bodies.begin(), bodies.end());
        for (const entity_id b : bodies)
        {
            const std::vector<float> held = w.body_reach_cost.at(b);
            w.body_reach_cost.erase(b);
            const std::vector<float>& fresh = body_reach_field(w, b);
            ++r.reach_fields;
            if (held.size() != fresh.size()
                || (!held.empty() && std::memcmp(held.data(), fresh.data(), held.size() * sizeof(float)) != 0))
            {
                ++r.mismatches;
                ++r.bad_reach;
                if (r.first_bad.empty())
                {
                    int cells = 0;
                    for (std::size_t i = 0; i < held.size() && i < fresh.size(); ++i)
                        if (std::memcmp(&held[i], &fresh[i], sizeof(float)) != 0) ++cells;
                    r.first_bad = "reach body " + std::to_string(b) + ": " + std::to_string(cells) + " cells differ";
                }
            }
        }
    }
    // The power grid, where built.
    if (w.power_grid_built)
    {
        const std::map<std::uint32_t, std::uint32_t> held = w.power_grid_of_province;
        w.power_grid_built = false;
        ++r.power_grids;
        if (province_power_grid(w) != held) { ++r.mismatches; ++r.bad_power; }
    }
    return r;
}
