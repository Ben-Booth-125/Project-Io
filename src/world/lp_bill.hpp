#pragma once
// ---------------------------------------------------------------------------
// BL-1843 (LP cost model) - THE LOGISTIC POINT BILL
// ---------------------------------------------------------------------------
// LOGISTICS.md § Logistic Points (Ben, 2026-12-06; NR-1352 2026-12-07): Logistic Points are
// a COST, not a capacity. Moving production cargo between a building and its market centre
// costs credits - a sink, paid by the owning nation:
//
//   bill             = quantity x haul_weight x (loading + rate x effective_distance x transport_factor)
//   transport_factor = the weakest link's 1 / (1 + sum of efficiency bonuses)
//
// This header owns the bill's ARITHMETIC and its ROUTE READ; the economy step owns when it
// is paid (economy_system.cpp, the bill pass before production) and the trade seam owns a
// shipment's (supply_system.cpp `price_trade_leg`). Nothing here writes the world.
//
// THE ROUTE. `centre_route.hpp` (BL-1842) gives a tile's legs to its owning market's
// centre: road and off-road lengths, and at most one hub hop (rail or sea). Each leg is
// priced at its own transport factor:
//   * ROAD leg: its WEAKEST road tile's - the least-covered tile on the leg. A truck depot
//     (inland_logistics_hub) on a road tile covers every road tile within
//     `lp_depot_cover_steps` steps ALONG THE ROAD (roaded edges only) with +50% per depot
//     level; a tile sums every covering bonus; factor 1 / (1 + sum). NO FLOOR (NR-1352).
//   * OFF-ROAD leg: uncovered, factor 1.
//   * RAIL leg: +400% per station level, factor 1 / (1 + sum). The leg's two ends are both
//     stations, and the WEAKER end's levels set it (the weakest-link rule, carried to the
//     hub hop - a decision of this file, flagged in the BL-1843 report).
//   * SEA leg: the port's cut, a calibrated constant `lp_port_bonus`.
// A LEVEL is one standing building of the type on the tile: depots and stations stack on a
// tile under the building cap, and each is a level. Running = complete, not decommissioned,
// not state-idle (a port also not closed).
//
// THE HUB TRANSFER IS LOADING. A hub leg's `transfer` (the station or port handling,
// expressed by centre_route as distance) is billed at the rate but NEVER cut - it is
// handling, like loading, and the doc says "the loading cost is never cut". So:
//   per_weight = loading + rate x (sum over legs of (leg.distance - leg.transfer) x factor
//                                   + sum of transfers)
//
// THE ROUTE IS THE CHEAPER BILL. A field holds two routes for every tile - the all-road walk
// and the best hub route (best in DISTANCE, centre_route's rule) - and the bill reads both
// and takes the cheaper CUT bill, a tie to the road. (The hub route compared is the
// distance-best one; a hub route that is longer but better covered is not searched.)
//
// HOSTILE HUBS. A route may not use a station or port held (tile_to_nation) by a nation at
// war with the route's owner (main session's decision on Ben's behalf, sprint 76; filed as
// an NR). The field is built with those hubs refused.
//
// AN OFFSHORE RIG bills through its own port (`rig_supply_port_tile`): a sea leg rig -> port
// at the port's cut, one port's handling as transfer, then the port tile's route onward.
//
// DETERMINISM. Depot cover is summed in ascending building id; fields are keyed in
// std::maps; the unordered maps here are LOOKUP ONLY and never iterated into state. Nothing
// here is saved: every figure is derived per tick.
//
// THE NUMBERS ARE CALIBRATED, NOT RULED (LOGISTICS.md: "Ben rules on the reading, not the
// constants"). They live here, beside the bill, because the registry header that carries the
// economy.lua tunables is outside this change's reach; moving them to scripts/economy.lua is
// owed (BL-1843 report).

#include "centre_route.hpp"
#include "components.hpp"
#include "world.hpp"

#include <cstdint>
#include <map>
#include <unordered_map>
#include <utility>
#include <vector>

class recipe_registry;

// --- The constants. calibrated, BL-1843 ---------------------------------------------------
/// Credits per unit of haul weight, per haul: the loading/unloading cost. calibrated, BL-1843.
inline constexpr float lp_bill_loading = 0.02f;
/// Credits per unit of haul weight per unit of effective distance. calibrated, BL-1843.
inline constexpr float lp_bill_rate = 0.01f;
/// A truck depot's bonus per level (+50%, Ben 2026-12-06). Ruled.
inline constexpr float lp_depot_bonus_per_level = 0.5f;
/// A truck depot covers road tiles within this many steps along the road (Ben 2026-12-06). Ruled.
inline constexpr int lp_depot_cover_steps = 6;
/// A railway station's bonus per level on the rail leg (+400%, Ben 2026-12-06). Ruled.
inline constexpr float lp_station_bonus_per_level = 4.0f;
/// A port's bonus on the sea leg - the "large cut" (factor 1 / (1 + 4) = a fifth). calibrated, BL-1843.
inline constexpr float lp_port_bonus = 4.0f;

/// THE HAUL WEIGHT of good @p r (RESOURCES.md § Haul weight): the multiplier on its bill per
/// unit moved. Bulk heavy (ore, coal, stone, grain, timber ~1), value-dense light. A grid
/// good (power) and the retired construction_capacity weigh 0. calibrated, BL-1843.
float lp_haul_weight(resource_type r);

/// Depot and station cover, read once per tick (or per evaluation).
struct lp_cover_map
{
    /// road tile -> summed depot bonus covering it (0.5 per covering depot level). Lookup only.
    std::unordered_map<entity_id, float> road_bonus;
    /// station tile -> running railway stations standing on it (its levels). Lookup only.
    std::unordered_map<entity_id, int> station_levels;
};

/// Build the cover from every running truck depot and railway station in the world.
/// Depots are walked in ascending building id; each spreads its bonus over the road
/// tiles within `lp_depot_cover_steps` roaded 4-cardinal steps of its tile (its own tile
/// included when it is a road tile). Every nation's depot counts on every route.
lp_cover_map build_lp_cover(world& w);

/// The transport factor of a road tile: 1 / (1 + its summed bonus). No floor.
float lp_road_tile_factor(const lp_cover_map& c, entity_id tile);

/// The road tiles ONE depot level standing on @p tile covers - every road tile within
/// `lp_depot_cover_steps` roaded 4-cardinal steps, its own tile first when it is a road
/// tile, then breadth first, each layer ascending. The walk `build_lp_cover` spreads a
/// standing depot by, for a planner pricing a depot not yet built (generation's seeding).
std::vector<entity_id> lp_depot_cover_tiles(world& w, entity_id tile);

/// A route's bill per unit of haul weight, and how it was made.
struct lp_haul_quote
{
    bool  reachable  = false;
    float per_weight = 0.0f; ///< loading + rate x (cut transport + transfers): credits per unit weight
    float distance   = 0.0f; ///< the route's effective distance (uncut, transfers included)
    float transport  = 0.0f; ///< the cut transport distance (transfers excluded)
    float transfer   = 0.0f; ///< hub handling, in distance units, billed uncut
    bool  via_hub    = false;
    centre_leg_kind hub_kind = centre_leg_kind::road;
    /// The lowest road-leg factor on the route (1 when it has no road leg, or when its
    /// weakest leg is uncovered). For a reader: why a bill is what it is.
    float weakest_road_factor = 1.0f;
    bool  no_port    = false; ///< an offshore rig with no own port within reach
    /// The route crosses WATER ON FOOT: an off-road leg of it steps onto a water tile (the
    /// catchment walk prices it, dearly, rather than refusing it). What generation's seeding
    /// bridges with a port pair (LOGISTICS.md § What generation must provide, NR-1349).
    bool  wades      = false;
};

/// The per-tick cache: the pricing, the cover, and one field per (centre tile, refused-hub
/// set). Owned by a caller for the span its world does not change (one economy tick's bill
/// pass; one trade pass). Never saved.
struct lp_route_cache
{
    bool               ready = false;
    centre_hub_pricing pricing;
    lp_cover_map       cover;
    /// (centre tile, refused hub tiles ascending) -> that field.
    std::map<std::pair<entity_id, std::vector<entity_id>>, centre_route_field> fields;
    /// (owner, body) -> the hub tiles that owner may not use there, ascending.
    std::map<std::pair<entity_id, entity_id>, std::vector<entity_id>> refused;
};

/// Fill @p c's pricing and cover (once; later calls return at once).
void lp_route_cache_prepare(world& w, const recipe_registry* reg, lp_route_cache& c);

/// The hub tiles (stations and ports) on @p body held by a nation at war with @p owner,
/// ascending. Memoised in @p c.
const std::vector<entity_id>& lp_refused_hubs(world& w, lp_route_cache& c, entity_id owner,
                                              entity_id body);

/// Price one route already read (its legs cut at their factors).
lp_haul_quote lp_quote_route(const lp_route_cache& c, const centre_route& r);
/// The same, read against @p cover rather than a cache's (a planner pricing cover that does
/// not stand yet). `wades` is not set here: it needs the world (`lp_route_wades`).
lp_haul_quote lp_quote_route(const lp_cover_map& cover, const centre_route& r);

/// Does @p r cross water on foot - an off-road leg stepping onto a water tile?
bool lp_route_wades(const world& w, const centre_route& r);

/// The field @p owner's routes to @p centre_tile are read off, hostile hubs refused -
/// memoised in @p c (the one `lp_quote_tile` reads). For a planner that reads a building's
/// two routes once and prices them against many cover maps.
const centre_route_field& lp_route_field(world& w, lp_route_cache& c, entity_id owner,
                                         entity_id centre_tile);

/// A producing building's NOMINAL haul weight per tick: its production cargo at its judged
/// run, each good at its haul weight - an extractor's nominal output (`extraction_nominal`
/// at contention 1), a processor's recipe outputs and inputs at `judged_batches`. An
/// unstaffed building is judged at the staffing a placed one is authored with, as
/// `judged_batches` judges it. The bill pass's own weight at full labour; for a reading or a
/// plan made with no tick in hand (generation's seeding, the opening kit's cap). 0 for a
/// building that hauls nothing.
float lp_nominal_haul_weight(const world& w, const recipe_registry& reg, const building_component& b);

/// THE BUILDING'S QUOTE: @p tile's haul to @p market's centre for @p owner - the cheaper CUT
/// bill of the road walk and the hub route, hostile hubs refused. @p rig: the building is an
/// offshore rig, billed through its own port. Unreachable when the market has no centre, the
/// tile is not on its body, the walk does not reach it, or a rig has no port.
/// A market whose centre is the tile itself quotes the loading alone.
lp_haul_quote lp_quote_tile(world& w, lp_route_cache& c, entity_id owner, entity_id market,
                            entity_id tile, bool rig);

/// THE TRADE'S QUOTE (LOGISTICS.md: "Trades pay the same bill, the market centre standing as
/// the producing tile"): @p src_market's centre hauled to @p dest_market's centre for
/// @p owner. Unreachable across bodies or with either centre unanchored.
lp_haul_quote lp_quote_trade(world& w, lp_route_cache& c, entity_id owner, entity_id src_market,
                             entity_id dest_market);

/// The bill for @p weight units of haul weight on @p q (0 when unreachable).
inline float lp_bill_for(const lp_haul_quote& q, float weight)
{
    return q.reachable ? weight * q.per_weight : 0.0f;
}

/// One building's line of the tick's bill (economy_report::lp_bill rows are not kept: the
/// pool's `lp_building_row` carries the reading - see economy_system.cpp's bill pass).
enum class lp_bill_status : std::uint8_t
{
    paid     = 0, ///< the nation could pay; the building ran
    unpaid   = 1, ///< the nation's purse could not cover the bill: idle this tick
    no_route = 2, ///< no haul route to its market centre (or a rig with no port): idle
};

struct lp_building_row;
struct lp_tick;

/// The cause a bill row records (economy_system.cpp's bill pass writes the pool's row):
/// `coverage` 0 is no route, `fraction` 0 is unpaid, else paid.
lp_bill_status lp_bill_status_of(const lp_building_row& r);

/// @p building's row in @p t (rows are ascending building id), or nullptr.
const lp_building_row* lp_bill_row(const lp_tick& t, entity_id building);

// --- A UNIT'S HAUL (BL-1843 army lane; LOGISTICS.md § A unit pays its haul from the nearest road)
//
// "Food, ammunition, and the recruits and equipment that refill it pay the bill by quantity,
// as any cargo does. A unit may stand up to 6 tiles from a road of its nation's network."
// "Its supplies pay the whole walk - centre to the nearest road tile to the unit, then the
// off-road leg." The ROAD TILE is `unit_supply_draw_tile` (logistic_points.hpp: the nearest
// road of the nation's network, owned or occupied, within `lp_offroad_draw_steps` = 6);
// the CENTRE is the market that road tile clears in (`market_for_tile`, the catchment rule
// every haul takes); the route from it is `lp_quote_tile`'s, cut as any; the OFF-ROAD LEG
// is the steps from the road tile to the unit at the § 3b rate (`k_offroad_leg_per_tile` x
// the unit tile's ground) - an uncovered link, factor 1. Movement pays nothing.

/// A recruit's haul weight per unit of `lp_per_recruit` quantity: a man moves as a refined
/// good does (the unnamed-good weight). His kit pays its goods' own weights. calibrated, BL-1843.
inline constexpr float lp_recruit_haul_weight = 0.5f;

/// A unit's haul quote and where it reaches the road.
struct lp_unit_quote
{
    lp_haul_quote quote;                 ///< unreachable past its roads or with no route
    entity_id     road_tile = null_entity; ///< the road tile hauled to; null past its roads
    int           steps     = -1;        ///< off-road steps from it to the unit (0 on it)
    entity_id     market    = null_entity; ///< the market whose centre the haul starts from
};

/// THE UNIT'S QUOTE: @p nation's supplies hauled to @p unit_tile (see above). Pure but for
/// the cache. A unit standing on a road of its network has no off-road leg.
lp_unit_quote lp_quote_unit(world& w, lp_route_cache& c, entity_id nation, entity_id unit_tile);

/// BL-1843 (LOGISTICS.md rule 3, "a rival must be able to build the cut"): add ONE depot
/// level standing on @p tile to @p cover, as `build_lp_cover` would read it once built - a
/// hypothetical for a scorer pricing the cut. Writes only @p cover.
void lp_cover_add_depot(world& w, lp_cover_map& cover, entity_id tile);
