#pragma once

#include "components.hpp"
#include "world.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

// ---------------------------------------------------------------------------
// Intra-body logistics pathfinding (BL-077 — planetary logistics core)
// ---------------------------------------------------------------------------
// Terrain-weighted A* over a body's tile grid: the shortest weighted path
// between two tiles, each tile weighted by its landform build-cost (TILES.md)
// and each EDGE discounted by the road and river crossing it (BL-1340: a road
// is an edge, not a tile), respecting the east-west cylinder wrap. Ocean
// tiles are crossable at a higher "sea-leg" cost, so a path exists on any
// connected body; whether the cheapest path touches ocean selects sea vs land
// mode. Results cache on `world` (body_tile_index + astar_cost_cache), so the
// per-Tick dispatch loop pays the search once per fixed endpoint pair.
//
// Grid topology matches nation_generation.cpp: 4-cardinal neighbours, column
// wrap, raster index grid_y*grid_width + grid_x; the search reuses that file's
// priority-queue Dijkstra shape.

/// Canonical per-tile logistics traversal cost by landform (TILES.md multipliers:
/// plains 1.0, highland 1.25, mountain 2.0, canyon 1.5, valley 1.1, crater 1.3,
/// rift 1.6). Deliberately distinct from nation_generation's private expansion_cost
/// (a different concept — territory growth — left untouched to preserve world-gen
/// determinism).
float landform_logistics_cost(terrain_landform lf);

/// Traversal-cost multiplier for a road tier (BL-077 ladder). Tier 0 = 1.0 (no road);
/// higher tiers reduce the cost so A* prefers roaded corridors. BL-1340: the ladder is
/// unchanged, but it is read of an EDGE's tier, never a tile's — `road_edge_discount` is
/// the cost model's one caller.
float road_traversal_multiplier(std::uint8_t tier);

/// Per-EDGE road discount (BL-1340; LOGISTICS.md § 1 and § 4): the multiplier for the
/// step that leaves @p from across its hex side @p side. 1.0 where that side carries no
/// road. SYMMETRIC, unlike the river discount: the mirror invariant means the facing side
/// of the neighbour holds the same tier, so a road costs the same both ways and adds no
/// direction to a path. Stacks MULTIPLICATIVELY with `river_edge_discount`, exactly where
/// that one is applied.
///
/// @param from  The tile being left (the "from" node of the hop).
/// @param side  Hex side index (0-5, hex_side_for_offset's ordering) the hop crosses.
float road_edge_discount(const tile_component& from, int side);

/// A BRIDGE DECK'S OWN WEIGHT (BL-1340; LOGISTICS.md § 4, "A road runs from one tile
/// centre to another, and may span water", Ben 2026-10-17). A road edge may span water,
/// and a run of such edges IS a bridge; what a crossing on one costs is its ROAD tier's
/// price, not the water's sea leg — "a bridge that did not beat the water it crosses
/// would be a decoration". So the water node of a roaded edge is priced as the road's own
/// surface, plains 1.0, before the tier discount. Neither the sea leg nor a sea lane is
/// read on a bridged node: a bridge is road, not water.
inline constexpr float k_bridge_deck_cost = 1.0f;

/// One NODE's weight inside an edge whose road tier is @p tier: the bridge deck where the
/// node is water and the edge carries a road, `tile_traversal_cost` otherwise (BL-1340).
float road_edge_node_cost(const tile_component& tc, std::uint8_t tier);

/// THE ONE HOP PRICE (BL-1340), shared by every consumer so none can drift: the step that
/// leaves @p from across its hex side @p side and lands on @p to costs the MEAN of the two
/// nodes' weights, times the river discount of that side of @p from (directed — downstream
/// is cheaper), times the ROAD discount of the crossing (symmetric). Water nodes of a
/// roaded edge are priced as the bridge deck. @p side < 0 (not neighbours) prices the mean
/// alone. Called by both intra-body floods (`flood_edge_cost`), the reach field, the sea
/// leg, `lane_clock`, and `run_unit_march`.
///
/// @param read_river  false suppresses the river term alone (the road, the bridge deck and
///        the node mean are unchanged). `body_reach_field` passes false: reach is a SCALAR
///        per tile, read as "can this be supplied", and a river's discount runs one way
///        only — a directed term in an undirected field would make reach depend on which
///        way it was asked. Everything that prices a DIRECTED hop leaves it true.
float edge_traversal_cost(const tile_component& from, const tile_component& to, int side,
                          bool read_river = true);

/// A tile's traversal-cost WEIGHT — ocean or landform cost, discounted by a sea lane
/// where one lies on it. The per-node weight A*, body_reach_field's Dijkstra, and
/// (BL-470) a marching unit all share; a hop's cost is the mean of its two nodes times
/// the edge's own river and ROAD discounts (BL-1340: a road is an edge, so it is no
/// longer a term here).
/// Exposed (promoted out of logistics.cpp's anonymous namespace) so run_unit_march
/// (economy_system.cpp) spends march points against the SAME cost function
/// rather than a second invented model.
float tile_traversal_cost(const tile_component& tc);

/// The hex side of @p a that a step @p a -> @p b crosses, honouring the east-west
/// cylinder wrap; -1 if the two are not neighbours, not on one body, or unknown. The
/// one place a raster step becomes a SIDE, so every consumer of the edge road reads the
/// same geometry (BL-1340).
int road_side_between(const world& w, entity_id a, entity_id b);

/// May a land unit step from @p from across hex side @p side onto @p to? Land, or a bridge
/// from a side its road enters by (LOGISTICS.md § 4: a bridge is a road). Ben, 2026-12-31.
inline bool foot_step_open(const tile_component& from, const tile_component& to, int side)
{
    return !is_water(to.substrate) || road_tier_on_side(from, side) > 0;
}

/// The tile across hex side @p side of @p tile, honouring the east-west cylinder wrap;
/// null_entity where the grid has no such neighbour — the top and bottom rows do not
/// wrap (BL-1340). The CONST overload is the placement-rule / UI read: it uses the
/// body raster cache when one is warm and falls back to a single scan of the tile map
/// when it is not, so a const caller never has to warm a cache to ask who adjoins whom.
entity_id road_edge_neighbour(world& w, entity_id tile, int side);
entity_id road_edge_neighbour(const world& w, entity_id tile, int side);

/// Lay a road of @p tier on hex side @p side of tile @p tile, writing BOTH halves of the
/// edge — @p side of @p tile and the facing side of the neighbour across it — so the
/// mirror invariant holds by construction (BL-1340). Raises only: an edge already at or
/// above @p tier is left alone. Does NOT invalidate the logistics caches; the caller does
/// that once per batch.
///
/// EITHER END MAY BE WATER (Ben, 2026-10-17): a run of such edges is a bridge, and no
/// second mechanism or field expresses one. What is still impossible is a road belonging
/// to no crossing — the thing the ruling was aimed at.
///
/// @return false (nothing written) if the tile is unknown, @p side has no neighbour on the
///         grid (the top and bottom rows do not wrap), or the edge already stands at
///         @p tier or better.
bool lay_road_edge(world& w, entity_id tile, int side, std::uint8_t tier);

/// Every road edge in the world, counted ONCE (BL-1340): a tile's sides 0-2 (E, NE, NW)
/// are the canonical half of every crossing — the facing sides 3-5 are those same edges
/// seen from the other end — so walking every tile and reading only those three sides
/// counts each edge exactly once. @p per_tier (optional, 3 ints) takes the Track / Road /
/// Highway split.
int count_road_edges(const world& w, int* per_tier = nullptr);

/// The same count, SPLIT BY THE NATION THAT HOLDS IT (BL-1340; review of 0831de6d): per
/// nation, how many road edges at tier 1 / 2 / 3. Attribution is by EITHER END — the
/// nation of the tile that sees the edge from its canonical half, or, where that ground is
/// unowned, the nation at the other end. Billing the canonical half alone left about half
/// of every frontier road unbilled, selected by nothing but grid orientation. An edge
/// between two nations is one nation's; an edge nobody holds is nobody's and appears under
/// no key. THE ONE COUNTER every production reader shares, so the rule verified in
/// tools/verify/road_edges.cpp is the rule that runs.
std::map<entity_id, std::array<int, 3>> count_road_edges_by_nation(const world& w);

/// THE MIRROR INVARIANT (BL-1340; LOGISTICS.md § 4): for every tile and every side whose
/// neighbour is present on the grid, the neighbour's facing side carries the same tier.
/// Asserted after generation and on load — a world that fails it is not a world.
/// @p bad_tile (optional) takes the first offending tile in tile-id order.
bool road_edges_mirrored(const world& w, entity_id* bad_tile = nullptr);

/// Per-body raster index (grid_y*grid_width + grid_x -> tile entity, null_entity for an
/// absent cell), built and cached in world.body_tile_index on first use. Deterministic —
/// a pure function of the body's tiles, independent of tiles-map iteration order. Returns
/// an empty vector for an unknown body.
const std::vector<entity_id>& body_tile_grid(world& w, entity_id body);

/// Terrain-weighted least-cost path between two tiles on the same body, with cylinder
/// wrap, the road discount and the river discount. Returns {reachable=false} if either
/// tile is unknown or not on `body`.
///
/// DIRECTED, AND A PURE FUNCTION OF THE ORDERED PAIR (BL-1126, path cost reads the
/// cache; LOGISTICS.md § 1). A river discounts an edge one way only, so the cost is
/// always the travel cost @p src_tile -> @p dst_tile, read from @p dst_tile's flood
/// field (built if absent) and never from @p src_tile's, and cached on
/// world.astar_cost_cache under the ORDERED key (body, src, dst). The answer is the
/// same warm or cold, before or after a load. `tiles` stays stored lo -> hi (a
/// reader wanting travel order flips it when src is the higher id).
///
/// Returns a reference into the cache (BL-362: a cache hit used to copy the whole tile
/// vector). Valid until invalidate_logistics_caches clears the map — read or copy it
/// before any call that can invalidate; never mutate it through a cast.
const logistics_path& intra_body_path(world& w, entity_id body, entity_id src_tile,
                                      entity_id dst_tile);

/// `intra_body_path` solved AROUND @p blocked (2026-10-27, one nation per tile —
/// MILITARY.md § Marching): the same directed Dijkstra over the same edges, from
/// @p dst_tile's side, that never enters a tile in @p blocked save @p dst_tile
/// itself (and @p src_tile, where the walker already stands). NOT cached — the
/// blocked set is the units' positions, which move every tick — and returned by
/// value, `tiles` in the same canonical lo -> hi order. Deterministic: the queue
/// is fed in a fixed order and nothing reads a hash layout.
///
/// @p wall, when given, is a second per-tile test of the same kind (BL-1455, terrain
/// and the classes: a class's blocked-unless-roaded ground): a tile it answers true for
/// is never entered either, save @p src_tile (a unit may leave a wall it stands on).
/// The destination is not tested - the caller refuses a walled destination itself.
logistics_path intra_body_path_avoiding(world& w, entity_id body, entity_id src_tile,
                                        entity_id dst_tile, const std::set<entity_id>& blocked,
                                        const std::function<bool(const tile_component&)>* wall = nullptr);

/// One hop's price for `intra_body_path_priced`: travelling @p from -> @p to, adjacent.
using hop_price_fn = std::function<float(entity_id from, const tile_component& from_tc,
                                         entity_id to, const tile_component& to_tc)>;

/// `intra_body_path_avoiding` with the hop priced by @p price rather than the network's
/// edge (Ben, 2026-11-10: a march takes the route ITS OWN days make fastest - MILITARY.md
/// § Terrain and the classes). ALL SIX hex sides (Ben, 2026-11-10: a march steps across any
/// side of its hex; the network's walks keep their four), the same @p blocked and @p wall
/// rules (neither tested on @p src_tile; @p blocked never on @p dst_tile), searched FORWARD
/// from @p src_tile and stopped once @p dst_tile settles, so @p price is asked in travel
/// order. Uncached, by value, `tiles` in the canonical lo -> hi order. Deterministic: ties
/// settle by raster index.
logistics_path intra_body_path_priced(world& w, entity_id body, entity_id src_tile,
                                      entity_id dst_tile, const std::set<entity_id>& blocked,
                                      const std::function<bool(const tile_component&)>* wall,
                                      const hop_price_fn& price);

/// Every cell of @p body whose travel cost TO @p anchor_tile is at most
/// @p max_cost, as (raster index, cost) pairs in settle order (cost
/// ascending). The same directed edge weights `intra_body_path`'s flood
/// relaxes (landform x road x river, a water cell at the sea weight, cylinder
/// wrap), so with @p land_only false a cell's cost here equals
/// intra_body_path(cell, anchor).cost wherever both are within reach. That is
/// a PATH cost, not a convoy's bill: a convoy also needs a port at both ends to
/// cross water and is billed per mode. @p land_only true never enters a water
/// cell (the anchor itself is always settled). A bounded Dijkstra, NOT cached
/// and touching no cache but the raster index (`body_tile_grid`). BL-1125: the
/// gravity fold's reach.
std::vector<std::pair<int, float>> bounded_cost_to_tile(world& w, entity_id body,
                                                        entity_id anchor_tile, float max_cost,
                                                        bool land_only);

// ---------------------------------------------------------------------------
// A route's LEGS (BL-1186, goods cross markets — SUPPLY.md § Logistical cost)
// ---------------------------------------------------------------------------
// "Mode is a property of the leg, not of the whole route": a route that crosses
// water is land -> port -> sea -> port -> land, each leg priced at its own mode.
// These are the leg-confined paths that route is built from; supply_system.cpp's
// router chooses the ports.

/// The domain one leg of a route may cross.
enum class leg_domain : std::uint8_t
{
    land = 1, ///< never enters a water cell
    sea  = 2, ///< SEA only (is_sea: never a lake), between two endpoints that may be land (the ports)
};

/// The least-cost path @p src_tile -> @p dst_tile confined to @p domain: one LEG.
/// The same directed edge weights intra_body_path relaxes (landform x road x river,
/// water at the sea weight, cylinder wrap), so a land leg costs exactly what the
/// unconfined path costs over the same tiles.
///   land: never enters water; a water endpoint is unreachable. src == dst on land
///         is a reachable zero-cost leg (an origin standing on its port).
///   sea:  leaves @p dst_tile's flood (the destination PORT) by SEA only (a lake is no lane), crosses
///         water, and may END on a land cell touching that water (the origin port)
///         but never continues overland — port -> water -> port and nothing else.
///         Never zero-length: one port is no crossing. The port <-> water hop is
///         made across any of the six hex sides (placement's `is_coastal` reads
///         six, the flood four), so every placeable Port is a reachable sea end;
///         water-to-water stays cardinal, priced exactly as intra_body_path.
/// Directed and cached like intra_body_path: the destination's leg flood on
/// world.leg_flood_fields, the pair on world.leg_path_cache under the ORDERED key,
/// both cleared by invalidate_logistics_caches and on load. `tiles` is stored lo -> hi
/// (intra_body_path's orientation rule). A reference into the cache.
const logistics_path& intra_body_leg_path(world& w, entity_id body, entity_id src_tile,
                                          entity_id dst_tile, leg_domain domain);

/// While one stands, a road laid still drops every path answer it moved, but the rebuild
/// (`rewarm_flood_fields`) waits for the last lay. Only the work moves, never an answer.
class road_lay_batch
{
public:
    explicit road_lay_batch(world& w);
    ~road_lay_batch();
    road_lay_batch(const road_lay_batch&)            = delete;
    road_lay_batch& operator=(const road_lay_batch&) = delete;

private:
    world& m_w;
};

/// WHICH LAND JOINS WHICH, read off the hops a land leg may take (the land rule of
/// `intra_body_leg_path`) with no route priced. A bridge deck may be left where it may not be
/// entered, so a hop can run one way only; hence two labels per raster cell:
///   both_ways: cells joined by hops open in both directions. Same label: a land leg runs.
///   any_way:   cells joined by any hop at all. Different labels: none does.
/// Neither says anything of the pair between (same `any_way`, different `both_ways`): ask
/// the leg. A pure function of the body's tiles.
struct land_leg_groups
{
    int              gw = 0, gh = 0;
    std::vector<int> both_ways, any_way;
};
land_leg_groups label_land_legs(world& w, entity_id body);

// ---------------------------------------------------------------------------
// BL-1505 (SUPPLY.md § A lane does not cross a warring front, Ben 2026-11-05)
// ---------------------------------------------------------------------------
// A lane may not cross a front (owner or occupier, `world::tile_controller`) between
// nations at war. It binds the two parties only: a neutral third nation's convoy is not
// bound, and neither is a leg with no owner to be at war. THE ROUTE PRICE AND THE LANE ARE
// ONE ANSWER: the router and `convoy_route_tiles` both read the two functions below.

/// The nation a lane must answer for: @p owner when it is party to a war, else
/// null_entity. A null party reads the ordinary paths, to the bit.
entity_id lane_party(const world& w, entity_id owner);

/// Does a hop between these tiles cross a front @p party is at war across?
bool lane_hop_closed(const world& w, entity_id party, entity_id a, entity_id b);

/// Does this walk cross one? Order does not matter: every consecutive pair is read.
bool lane_crosses_warring_front(const world& w, entity_id party, const std::vector<entity_id>& tiles);

/// `intra_body_path` as @p party may fly it: the ordinary path while it crosses no warring
/// front (the cheapest open path is still the cheapest), else the cheapest overland detour.
/// Not reachable when there is none. A reference into a cache, as intra_body_path's is.
const logistics_path& lane_path(world& w, entity_id party, entity_id body, entity_id src_tile,
                                entity_id dst_tile);

/// `intra_body_leg_path` as @p party may fly it, on the same rule.
const logistics_path& lane_leg_path(world& w, entity_id party, entity_id body, entity_id src_tile,
                                    entity_id dst_tile, leg_domain domain);

/// BL-1186: the tiles of @p body carrying a BUILT, ACTIVE Port (the sea leg's gate,
/// SUPPLY.md § Infrastructure gates), ascending and unique. Cached on
/// world.body_port_tiles; cleared with the logistics caches.
const std::vector<entity_id>& body_active_port_tiles(world& w, entity_id body);

// ---------------------------------------------------------------------------
// Logistics reach (BL-323 S2 — the placement-side "breadth must cost something")
// ---------------------------------------------------------------------------
// Until this, placement had no distance rule of any kind: a corp could site a
// building arbitrarily far from any road, hub, city or port at no cost and with
// no refusal. That makes optimal siting "the richest tile anywhere" — a lookup
// rather than a decision, and the first thing an AI on the corp-command seam
// finds. Reach is the constraint that gives siting a trade-off.
//
// Deliberately the SAME cost function convoys already pay (landform weight x
// road discount), so the rule reads as "you must be able to supply it", not as
// a second, invented distance metric.

/// True iff @p tile carries something that anchors supply: a city (population
/// centre), or a BUILT, ACTIVE port or inland logistics hub (the completion
/// contract matches the convoy discount — an unbuilt or decommissioned node
/// anchors nothing). These are exactly BL-148/149's logistics nodes — the
/// places a convoy can already start cheaply — so reach inherits that
/// vocabulary rather than introducing a rival one.
bool is_supply_anchor(const world& w, entity_id tile);

/// True iff @p body carries any anchor at all: a city, or a port/hub building
/// in ANY state (under construction and decommissioned included — existence,
/// not activity). The first-anchor bootstrap reads this: on a body where it is
/// false, an anchor-type placement skips the reach rule, and committing that
/// first anchor immediately makes it true again so the exemption cannot be
/// used twice while the first hub is still building.
bool body_has_supply_anchor(const world& w, entity_id body);

/// Weighted cost from every tile of @p body to its NEAREST supply anchor, raster
/// indexed (grid_y*grid_width + grid_x). Infinity where no anchor is reachable
/// (an unanchored body, or an island cut off from one).
///
/// One multi-source Dijkstra over the body, cached on `world.body_reach_cost`
/// and invalidated wherever `astar_cost_cache` is. Deterministic: seeded from
/// the anchor set in raster order, never in tiles-map iteration order.
const std::vector<float>& body_reach_field(world& w, entity_id body);

/// Reach cost for one tile, read-only. Returns -1 when the field has not been
/// built for that body yet, so a caller can tell "not computed" from "computed
/// and unreachable" (which returns infinity). The const half of the pair above:
/// UI surfaces hold a `const world&` and must not trigger the Dijkstra.
float tile_reach_cost(const world& w, entity_id tile);

/// BL-1230 (power crosses markets) — LOGISTICS.md § 3a, "The province is the
/// grid's cell". A province with a road tile in it is WIRED; wired provinces
/// whose roads join form ONE grid. Roads join where two roaded land tiles are
/// 4-cardinal neighbours (east-west wrapped — the road raster's own adjacency),
/// or across a strait: a run of at most kMaxCrossingTiles non-ocean water tiles
/// between them, the same crossing the road-only walk admits. The province is
/// the cell, so two road pieces in one province are one grid even where their
/// tiles do not touch.
///
/// Returns wired province id -> grid id, the grid id being the LOWEST wired
/// province id in it, so the answer is independent of every visit order.
/// Built lazily and cached on `world.power_grid_of_province`; cleared by
/// invalidate_logistics_caches. Deterministic.
const std::map<std::uint32_t, std::uint32_t>& province_power_grid(world& w);

/// The grid @p tile's province is on, or 0 when the province is dark (no road)
/// or the tile is unpartitioned. Builds the cache on first use.
std::uint32_t tile_power_grid(world& w, entity_id tile);

/// BL-1230: the grid goods whose supply is the GRID's rather than the market's —
/// wired by the province, filled from any shelf on the grid, priced against the
/// grid. POWER ONLY: the ruling (LOGISTICS.md § 3a, Ben 2026-10-07) names power,
/// and construction capacity, the other grid good, keeps its tile-reach wire,
/// local shelf and local price (BL-708/BL-709) until a ruling says otherwise.
/// The one place the roster is named; every reader asks this.
inline bool grid_good_crosses_markets(std::size_t r)
{
    return r == static_cast<std::size_t>(resource_type::power);
}

/// Clear the path-cost and reach-field caches together. Call after any event
/// that can change traversal cost or the anchor set. The caches rebuild lazily
/// on next read, so an over-clear costs one Dijkstra, never a wrong answer; a
/// MISSED clear is a reach field that lies.
///
/// NARROWED 2026-08-12. Ben's 2026-08-08 ruling chose the simple every-event
/// rule over per-type cleverness because "each of these is rare against the
/// per-frame reads". The 0 CE world broke that premise: with the corp AI
/// building/idling every tick and hundreds of generated sites completing
/// through the warm start, the caches were cleared essentially every econ tick
/// and the rebuilds (per-pair Dijkstras over 45,240 tiles, plus the reach
/// field) became the tick — the AppHangB1 stall. The sim-rate call sites now
/// gate on `building_affects_logistics`: only a port / inland hub can change
/// the anchor set, and no building type changes traversal cost (that is
/// road_level — place_road clears only what its one crossing can move,
/// invalidate_logistics_caches_after_road below). Player-rate UI
/// sites keep the unconditional clear; over-clearing at click rate is free.
inline void invalidate_logistics_caches(world& w)
{
    // Remember which flood fields were ASKED for since they were cached, for
    // rewarm_flood_fields: a field the rewarm rebuilt that nobody then asked for is
    // not remembered again, so the list tracks what the sim uses rather than every
    // anchor ever flooded. A second clear with nothing cached keeps the first list.
    if (!w.logistics_flood_fields.empty() || !w.leg_flood_fields.empty())
    {
        w.flood_rewarm_keys.clear();
        w.leg_flood_rewarm_keys.clear();
        for (const auto& kv : w.logistics_flood_fields)
            if (kv.second.asked) w.flood_rewarm_keys.push_back(kv.first);
        for (const auto& kv : w.leg_flood_fields)
            if (kv.second.asked) w.leg_flood_rewarm_keys.push_back(kv.first);
    }
    w.astar_cost_cache.clear();
    w.logistics_flood_fields.clear(); // same contract: any traversal/anchor change stales it
    w.leg_flood_fields.clear();       // BL-1186: the leg-confined floods and pairs, and the
    w.leg_path_cache.clear();         // per-body port set (a port completing or idling moves
    w.lane_path_cache.clear();        // BL-1505: the warring lanes read the same roads and ports
    w.lane_flood_fields.clear();
    w.body_port_tiles.clear();        // it: building_affects_logistics), on the same contract
    w.rail_networks.clear();          // BL-1255: stations and track move it, same contract
    w.body_reach_cost.clear();
    w.lp_sea_fields.clear();          // BL-1396: a port's sea field, same contract
    w.lp_anchor_fields.clear();       // BL-1117: road-weighted and anchor-keyed, so it stales
                                      // on exactly the events the three above do
    w.power_grid_of_province.clear(); // BL-1230: the power grid is a function of road_level
    w.power_grid_built = false;
    bump_logistics_cache_generation(w); // BL-1195: the UI's lane cache re-reads on this
}

/// Rebuild, on worker threads, the flood fields invalidate_logistics_caches last
/// cleared (both caches' keys as they stood), skipping any already rebuilt. Each
/// field is a pure function of the body's tiles, so the cache ends holding the
/// fields the lazy path would build, bit for bit; only the work moves. Called by
/// the strategic pass, whose first actor otherwise rebuilds them one at a time.
void rewarm_flood_fields(world& w);

/// THE ROAD LAY'S CLEAR (place_road). A lay raises the tier of ONE crossing, between
/// @p tile_a and @p tile_b (both halves), and changes nothing else a logistics cache
/// reads; @p old_a / @p old_b are the two tiles as they stood before it. Where
/// invalidate_logistics_caches drops every cache in the world, this keeps every answer
/// the lay provably cannot move and drops or repairs the rest, so a reader gets bit for
/// bit what a full clear and a rebuild would give it (logistics.cpp § A road lay):
///   - a flood field (unconfined or leg) is KEPT where the build that made it never
///     reads the crossing's new price, and DROPPED otherwise — a field's next hop breaks
///     cost ties by heap order, which no repair can reproduce;
///   - a pair path stands exactly as long as its destination's field;
///   - the reach field is CLEARED on every body, as a full clear does: tile_reach_cost
///     answers -1 for a field that is absent, and callers read that without warming;
///   - the power grid is kept unless a land end takes its first road;
///   - the warring lanes and the body's nearest-anchor field are dropped;
///   - the port set, the rail networks and the ports' sea fields read no road: kept.
/// Flood fields on other bodies are untouched. The dropped fields the sim had asked for are
/// rebuilt at once on worker threads (rewarm_flood_fields). Anything unexpected (an end
/// off the grid, two bodies) falls back to invalidate_logistics_caches. The market
/// catchment is the other reader of roads; its rebuild repairs in place on its own
/// (market_clearing.cpp, attraction_field).
void invalidate_logistics_caches_after_road(world& w, entity_id tile_a, entity_id tile_b,
                                            const tile_component& old_a,
                                            const tile_component& old_b);

/// VERIFY ONLY (tools/verify/road_cache_audit.cpp): rebuild every cached flood field,
/// pair path, reach field and the power grid from scratch and count those that differ
/// from what the cache holds, bit for bit. Leaves the caches holding the same values.
struct logistics_cache_audit_result
{
    int fields = 0, pairs = 0, reach_fields = 0, power_grids = 0;
    int mismatches = 0;
    /// The mismatches by family: unconfined fields, leg fields, pair paths, reach
    /// fields, the power grid.
    int bad_unconfined = 0, bad_leg = 0, bad_pairs = 0, bad_reach = 0, bad_power = 0;
    std::string first_bad; ///< what the first mismatch was, for the harness's log
};
logistics_cache_audit_result audit_logistics_caches(world& w);

/// VERIFY ONLY: a function invalidate_logistics_caches_after_road calls after every
/// lay (null by default), so a harness can audit the caches at the moment a road lands.
void set_logistics_road_lay_hook(void (*hook)(world&));

/// True when a state change on this building TYPE can alter a cached logistics
/// answer — i.e. it can appear in the anchor set (is_supply_anchor: completed,
/// non-idled ports and inland hubs). Every other type affects neither anchors
/// nor traversal, so its completion/idle/demolition needs no cache clear.
inline bool building_affects_logistics(building_type t)
{
    return t == building_type::port || t == building_type::inland_logistics_hub
        || t == building_type::railway_station; // BL-1255: a station joins the rail network
}

// ---------------------------------------------------------------------------
// Active Logistic Points (BL-596 — LOGISTICS.md § Logistic Points)
// ---------------------------------------------------------------------------
// RETIRED: THE PER-ANCHOR LOGISTIC POINT POOL (BL-1352)
// ---------------------------------------------------------------------------
// `active_lp_anchor_pools` made a flat pool at EVERY population centre, port and
// hub, and `lp_pool_map` / `lp_pool_for_body` carried it through the tick. It was a
// SECOND Logistic Point system, unrelated to the per-nation pool that runs the
// economy (`logistic_points.hpp`), and the march and the Throughput lens read it -
// which is why cities appeared to supply logistics after the doc had ruled they make
// none. Marches now draw the nation's pool and claim first (BL-1352); a shipment's
// draw comes back against that same pool in BL-1361.
//
// WHAT SURVIVES, deliberately: `collect_anchor_tile_set` (file-local) and
// `body_reach_field`, which are PLACEMENT's distance rule and have nothing to do with
// points; and the anchor-selection pathing below, which BL-1361 needs to say which
// anchor a shipment leaves from.

/// An anchor tile in @p pool (a body's per-anchor LP pool) at least
/// intra-body path cost from @p from_tile (`intra_body_path(from_tile, anchor)`,
/// origin -> anchor), with a FIXED CHOICE among exact ties — usually the lowest
/// tile id, not always (logistics.cpp § build_lp_anchor_field: rounding can
/// fold a one-ulp gap into a tie) — so hash-map iteration over @p pool cannot
/// matter. Returns `null_entity` if none of @p pool's anchors is reachable
/// from @p from_tile. Factored out of BL-596's `run_unit_march` (its own
/// inline nearest-anchor reduction over a marching unit's current position)
/// so BL-597's `commit_convoy` reuses it for a convoy's dispatch tile rather
/// than inventing a second anchor-selection rule (LOGISTICS.md rule 2: adopt
/// the node half, refuse a second distance model).
///
/// ONE FIELD PER BODY (BL-1117, settle tick one). Answered from the body's
/// `lp_anchor_field` — one multi-source Dijkstra over @p pool's anchors, built
/// on first use and cached on `world::lp_anchor_fields` — never from the
/// per-pair path cache. The cost is the anchor's own flood distance at
/// @p from_tile — the from_tile -> anchor travel cost `intra_body_path` reads
/// for this pair — so the answer is a pure function of the body's tiles and
/// @p pool's KEY SET: identical warm or cold, before or after a load. Builds no
/// `logistics_flood_fields` entry.
entity_id nearest_lp_anchor(world& w, entity_id body, entity_id from_tile,
                            const std::unordered_map<entity_id, float>& pool);

/// The nearest-anchor field @p nearest_lp_anchor answers from, over @p pool's
/// key set (built or rebuilt as needed). Exposed for the purity/exactness
/// harness (tools/verify/lp_anchor_field_check.cpp) and for a future
/// Throughput lens; the reference is valid until the next logistics-cache clear
/// or the next call for this body with a different anchor set.
const lp_anchor_field& body_lp_anchor_field(world& w, entity_id body,
                                            const std::unordered_map<entity_id, float>& pool);

// ---------------------------------------------------------------------------
// Physical scale and travel time (Ben, 2026-08-12)
// ---------------------------------------------------------------------------
//
// WHAT WAS MISSING. Before this, the codebase had no tile scale at all and no
// intra-body travel time. Convoy speed was `1 / distance_in_AU` — an
// INTERPLANETARY calibration — and `body_distance_au` returns 0 for two markets
// on the same body, so speed clamped to 1.0 and every intra-body convoy arrived
// in exactly one econ tick (90 days) whether it crossed one tile or all 312.
// Distance cost money and never cost time.
//
// That is why tripling the map (hard_coded_world.hpp) could not on its own make
// distance feel bigger: with travel time constant, a bigger map means the same
// 90 days buys three times the reach.

/// Reference figures for an Earth-mass world. Named rather than inlined because
/// they are the calibration this whole model hangs on.
inline constexpr float earth_radius_km = 6371.0f;

/// Kilometres across one tile on @p body — the physical scale the game has
/// never had.
///
/// DERIVED, NOT AUTHORED. Planetology already generates `home_mass` in Earth
/// masses; a rocky planet's radius follows its mass as roughly R ∝ M^0.27, so
/// the circumference and therefore the tile width fall out of a scalar the
/// generation chain already settled. That keeps this a *consequence* of an
/// upstream stage rather than a magic number sitting beside it.
///
/// At Earth mass on the 312-column grid this is ~128 km per tile, which puts a
/// day's march (~25 km) at about a fifth of a tile and makes a tile a
/// region-sized unit rather than a field.
///
/// Returns 0 for an unknown body, which callers must treat as "no scale" rather
/// than "instant".
float body_km_per_tile(const world& w, entity_id body);

/// Days a laden convoy takes to cross one *effective* tile — that is, one unit
/// of `logistics_path::cost`, which is already terrain-weighted (plains 1.0,
/// mountain 2.0). Terrain cost IS a time multiplier, so the existing A* weights
/// do double duty here rather than needing a parallel table.
///
/// Two modes, because they differ by roughly five times and that difference is
/// the whole reason coastal trade is worth designing (BL-188):
///   - land: an ox-and-cart caravan, ~25 km/day
///   - sea:  a coasting vessel, ~130 km/day
inline constexpr float caravan_km_per_day = 25.0f;
inline constexpr float coastal_km_per_day = 130.0f;

/// Days in one econ tick. MIRRORS `sim_loop::econ_tick_days` (core/sim_loop.hpp,
/// 30 x 1 = 30, a month since Ben's 2026-11-11 ruling) through components.hpp's
/// k_econ_tick_days, restated rather than included because `world/*` must
/// not depend on `core/*` — the headless harnesses link the world layer alone.
/// If the tick length ever changes, these must change together; the
/// stepped-clock harness asserts they agree.
inline constexpr int econ_tick_days_world = k_econ_tick_days;

/// Econ ticks a convoy needs to traverse @p path on @p body, minimum 1.
///
/// The result is deliberately quantised to whole econ ticks: the economy
/// resolves quarterly, so a convoy that would take 40 days still lands on the
/// next clearing. What changes is that a long haul now takes MANY quarters and
/// a short one takes a single quarter, where previously every haul took exactly
/// one regardless of length.
int convoy_travel_ticks(const world& w, entity_id body, const logistics_path& path);

/// BL-1186: days ONE leg of a multi-leg route takes — @p path_cost effective tiles at
/// its own mode's speed (sea: coastal, otherwise caravan), on convoy_travel_ticks' scale.
/// 0 for a zero-length leg or a body with no scale. A route sums its legs' days and
/// quantises once (travel_ticks_for_days), so a short land leg is not rounded up to a
/// whole quarter on its own.
float leg_travel_days(const world& w, entity_id body, float path_cost, convoy_mode mode);

/// Whole econ ticks for @p days, minimum 1 — convoy_travel_ticks' own quantisation.
int travel_ticks_for_days(float days);

// ---------------------------------------------------------------------------
// Convoy position (BL-458 — a convoy already HAS a position)
// ---------------------------------------------------------------------------
// `convoy_component` stores no path and no tile, which reads at first like
// interdiction needing new state. It does not. The full tile path is derivable
// from the two market endpoints, and `progress` interpolates a head along it.
// body_surface_canvas.cpp has derived exactly that since BL-152 to draw the
// vision beam; this is that derivation MOVED out of the renderer, so the world
// and the picture cannot disagree about where a convoy is.
//
// THE ORIENTATION RULE LIVES HERE, and that is the point of the move.
// `intra_body_path` caches on the ORDERED (src, dst) key (BL-1126: a path is
// directed) but stores its reconstructed tile sequence lo->hi whichever way the
// pair was asked — so the cached path runs source->destination only when the
// source tile happens to be the numerically lower id. Every reader therefore
// owes a conditional reverse.
// A reader that forgets it puts the head at the WRONG END of the lane roughly
// half the time, and on screen the beam looks fine either way, so nothing
// catches it. One owner of the rule, asserted in both directions by
// tools/verify/interdiction.cpp.

/// A convoy's lane as tiles. `body` is the body both endpoints sit on, or
/// `null_entity` for an inter-body (space) lane, which has no tile path at all.
/// `tiles` runs SOURCE -> DESTINATION and is empty when the lane is inter-body,
/// when either endpoint market / centre tile is unresolved, or when no path
/// exists.
struct convoy_route
{
    entity_id              body = null_entity;
    std::vector<entity_id> tiles;
    /// BL-1195: the lane's clock — `at[i]` is the fraction of the journey's TIME
    /// spent on reaching `tiles[i]` (0 at the origin, 1 at the destination), each
    /// leg at its own speed. Same size as `tiles`. Read through convoy_lane_index.
    std::vector<float>     at;
    /// BL-1505: the whole lane's time, the days `at` divides up. 0 on a body with no scale.
    float                  days = 0.0f;
    /// BL-1529: the sea leg's span in `tiles`, both end ports included; -1 with no sea leg.
    /// A land leg can cross water by a bridge, so the substrate alone cannot say which leg a
    /// tile is on. `on_sea_leg` is the one test.
    int                    sea_first = -1;
    int                    sea_last  = -1;
    bool on_sea_leg(int li) const { return sea_first >= 0 && li >= sea_first && li <= sea_last; }
};

/// Derive @p cv's lane, oriented source->destination. Non-const `w` because
/// `intra_body_path` populates the A* cache; nothing else is mutated and no
/// game state is created. (BL-458's design writes this as taking a
/// `const world&`; that is not achievable without a second, uncached A*.)
convoy_route convoy_route_tiles(world& w, const convoy_component& cv);

/// BL-1505: does the front alone leave this convoy with no lane? True when its owner is at
/// war, the convoy is on one body, its lane does not solve for its owner, and the same lane
/// solves for a neutral. A road or a port lost in transit is not this (SUPPLY.md).
bool convoy_stranded_by_front(world& w, const convoy_component& cv);

/// BL-1505: @p cv's lane as @p party may fly it (null: as a neutral). `convoy_route_tiles` is
/// this with the convoy's own party.
convoy_route convoy_route_under(world& w, const convoy_component& cv, entity_id party);

/// BL-1195: the index along a lane of the tile the cargo is on at @p progress (the
/// fraction of its travel time elapsed), read off the lane's clock
/// (`convoy_route::at`): nearest clock reading, a tie to the later tile, and p >= 1
/// always the destination (the last index). A land leg
/// is slower than a sea leg, so this is NOT an even spacing over tiles. The one
/// rule the sim's position, interdiction's sweep and the renderer's head share.
/// Returns -1 for an empty lane.
int convoy_lane_index(const std::vector<float>& at, float progress);

/// The tile @p cv's head occupies right now, or `null_entity` when it has none:
/// an inter-body leg in transit, an unresolved endpoint, or an unreachable
/// lane. The interdiction trigger's single question.
entity_id convoy_tile_at(world& w, const convoy_component& cv);

// ---------------------------------------------------------------------------
// Railways (BL-1255 — LOGISTICS.md § 4c, Ben 2026-10-13)
// ---------------------------------------------------------------------------
// A railway is a network of its own: track laid tile to tile (`world::rail_track`),
// entered and left only at a railway station. A rail leg runs station to station
// over connected track; its length is the count of track STEPS (track is graded:
// terrain does not weight it, and no road discount applies). The grid is the one
// every traversal reader walks: four cardinal steps, columns wrapping.
//
// IDLE TRACK (the fix round): track whose owner's upkeep this tick's funding gate
// could not fund (`world::rail_idle`) carries nothing, like cut track; an unfunded
// (state_idle) station boards nothing.
//
// THE CUT (§ 7, "interdiction cuts a rail line as it cuts a road"): a track tile
// on which a unit stands whose owner has DECLARED hostility toward the track's
// operator (the owning corporation, or a nation's champion) is cut — the line does
// not pass it, so the stations beyond it are stranded. Read fresh on every network
// read (units move every tick); the derived network rebuilds when the set changes.

/// Whether @p tile carries rail track.
bool tile_has_track(const world& w, entity_id tile);

/// Whether @p tile has track on it or on one of its four neighbours — a station's
/// placement condition ("on a city tile touching a rail line").
bool tile_touches_track(world& w, entity_id tile);

/// The corporation that operates track owned by @p owner: the corporation itself,
/// or a nation's champion. Null for unowned track.
entity_id rail_operator(const world& w, entity_id owner);

/// The track tiles on @p body currently cut by a hostile unit, ascending.
std::vector<entity_id> rail_cut_tiles(const world& w, entity_id body);

/// The rail network of @p body as the router reads it (built, active stations
/// touching track; steps between each pair over uncut track). Derived, cached.
const world::rail_network& body_rail_network(world& w, entity_id body);

/// The rail leg from station tile @p a to station tile @p b: the tile sequence
/// a -> ... -> b over uncut track (both station tiles included), and its cost in
/// track steps. Unreachable when the stations are not joined.
/// @p respect_cuts false reads the physical track, ignoring cuts AND idle track
/// (a convoy's lane falls back to it when the line was cut under the cargo).
logistics_path rail_leg_path(world& w, entity_id body, entity_id a, entity_id b,
                             bool respect_cuts = true);

/// Travel days for a rail leg of @p steps track steps.
float rail_travel_days(const world& w, entity_id body, float steps);

/// Rail speed, km per day: a goods train at an era-appropriate average, an
/// order of magnitude over the caravan (25) and three times the coaster (130).
inline constexpr float rail_km_per_day = 400.0f;
