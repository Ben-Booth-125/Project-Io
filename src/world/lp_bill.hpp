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
// This header owns the bill's ARITHMETIC and its ROUTE READ; the funding gate reserves it
// (state_industry.cpp `plan_state_funding`, through `lp_gate_bill`), the economy step pays
// it (economy_system.cpp, the bill pass before production, the charge after) and the trade
// seam owns a shipment's (supply_system.cpp `price_trade_leg`).
//
// THE ROUTE. `centre_route.hpp` (BL-1842) gives a tile's legs to its owning market's
// centre: road and off-road lengths, and at most one hub hop (rail or sea). THE WEAKEST
// LINK IS PER ROUTE (LOGISTICS.md: one transport_factor on the whole effective distance;
// "one uncovered stretch costs the whole haul its cut"):
//   * AN ALL-ROAD ROUTE takes ONE factor on its whole distance: 1 / (1 + c), c the bonus
//     of its least-covered road tile. A truck depot (inland_logistics_hub) on a road tile
//     covers every road tile within `lp_depot_cover_steps` steps ALONG THE ROAD (roaded
//     edges only) with +50% per depot level; a tile sums every covering bonus. NO FLOOR
//     (NR-1352).
//   * ANY OFF-ROAD STEP on it is an uncovered link: factor 1 on the WHOLE route ("the
//     off-road leg ... carries factor 1 on its route").
//   * A HUB ROUTE's two road sides (tile to boarding hub; alighting hub to centre) are each
//     such a route, cut separately ("each road leg of a rail route takes its own weakest
//     link"); the hop takes the hub's cut:
//   * RAIL hop: +400% per station level, factor 1 / (1 + sum). The WEAKER end's levels set
//     it (the weakest-link rule carried to the hop - a decision of this file, BL-1843).
//   * SEA hop: the port's cut, a calibrated constant `lp_port_bonus`.
// A LEVEL is one standing building of the type on the tile: depots and stations stack on a
// tile under the building cap, and each is a level. Running = complete, not decommissioned,
// not state-idle (a port also not closed).
//
// THE HUB TRANSFER IS LOADING. A hub leg's `transfer` (the station or port handling,
// expressed by centre_route as distance) is billed at the rate but NEVER cut - it is
// handling, like loading, and the doc says "the loading cost is never cut".
//
// THE ROUTE IS THE CHEAPER BILL ("the cheaper bill is the route"). The field is searched on
// the cut (centre_route.hpp, THE CUT): for each cover level present on the body's road
// tiles, the shortest walk on road tiles of at least that cover, at its factor; level 0 the
// catchment's walk at factor 1; the cheapest wins, a tie to the lower level. A hub route's
// road sides are searched the same way, and the cheaper of road and hub is taken.
//
// HOSTILE HUBS (LOGISTICS.md § Rail: a hub at each end; decided 2026-12-07, NR-1359). A
// route may use any station or port except one held (tile_to_nation) by a nation at war
// with the route's owner. The field is built with those hubs refused.
//
// AN OFFSHORE RIG bills through its own port (`rig_supply_port_tile`): a sea leg rig -> port
// at the port's cut, one port's handling as transfer, then the port tile's route onward.
//
// AN UNANCHORED MARKET (no centre tile) has nowhere to haul to: a building it serves owes no
// bill and runs. A building whose haul weighs nothing never idles for want of a route.
//
// DETERMINISM. Depot cover is summed in ascending building id; fields are keyed in
// std::maps; the unordered maps here are LOOKUP ONLY and never iterated into state. Nothing
// here is saved: every figure is derived. The step tables and the tick's fields are shared
// through `world::lp_route_slot` (`lp_tick_routes`), stamped on what they read.
//
// THE NUMBERS ARE CALIBRATED, NOT RULED (LOGISTICS.md: "Ben rules on the reading, not the
// constants"). They live here, beside the bill, because the registry header that carries the
// economy.lua tunables is outside this change's reach; moving them to scripts/economy.lua is
// owed (BL-1843 report).

#include "centre_route.hpp"
#include "components.hpp"
#include "logistics.hpp" // land_leg_groups
#include "world.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

class recipe_registry;

// --- The constants. calibrated, BL-1843 ---------------------------------------------------
/// Credits per unit of haul weight, per haul: the loading/unloading cost. calibrated, BL-1843.
inline constexpr float lp_bill_loading = 0.007f; // x0.35 with every price (Ben, 2026-12-24)
/// Credits per unit of haul weight per unit of effective distance. calibrated, BL-1843.
inline constexpr float lp_bill_rate = 0.0035f; // x0.35 with it
/// A TRADE'S haul is the bill times this (TRADE.md § A trade; Ben, 2026-12-28: "Set to x100"):
/// a market-to-market leg only, never a building's or a unit's own haul.
inline constexpr float lp_trade_haul_mult = 100.0f;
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
    /// The nations holding a running depot's tile (`tile_to_nation`), ascending, once each.
    /// Read by the war filter (`lp_owner_view`) to tell whether a route's owner is at war
    /// with any of them.
    std::vector<entity_id> depot_holders;
};

/// Build the cover from every running truck depot and railway station in the world.
/// Depots are walked in ascending building id; each spreads its bonus over the road
/// tiles within `lp_depot_cover_steps` roaded 4-cardinal steps of its tile (its own tile
/// included when it is a road tile). Every nation's depot counts on every route but one
/// whose owner is at war with the depot's holder (Ben, 2026-12-08, NR-1360): such a route
/// reads the cover built with @p exclude_holders (ascending) left out (`lp_owner_view`).
lp_cover_map build_lp_cover(world& w, const std::vector<entity_id>* exclude_holders = nullptr);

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
    /// The highest (least cut) road-side factor on the route: 1 when it has no road side,
    /// takes an off-road step, or its weakest road tile is uncovered. Why a bill is what it is.
    float weakest_road_factor = 1.0f;
    bool  no_port    = false; ///< an offshore rig with no own port within reach
    /// The market has no centre tile: nothing to haul to, so no bill (reachable, 0).
    bool  unanchored = false;
    /// The route crosses WATER ON FOOT: an off-road leg of it steps onto a water tile (the
    /// catchment walk prices it, dearly, rather than refusing it). What generation's seeding
    /// bridges with a port pair (LOGISTICS.md § What generation must provide, NR-1349).
    bool  wades      = false;
};

/// A unit's haul quote and where it reaches the road.
struct lp_unit_quote
{
    lp_haul_quote quote;                 ///< unreachable past its roads or with no route
    entity_id     road_tile = null_entity; ///< the road tile hauled to; null past its roads
    int           steps     = -1;        ///< off-road steps from it to the unit (0 on it)
    entity_id     market    = null_entity; ///< the market whose centre the haul starts from
    centre_route  route;                   ///< the route priced (off-road leg first); unreachable with none
};

/// The per-tick cache: the pricing, the cover, each body's cut spec, and one field per
/// (centre tile, refused-hub set). Owned by a caller for the span its world does not
/// change, or shared through `lp_tick_routes`. Never saved.
struct lp_route_cache
{
    bool               ready = false;
    bool               from_registry = false; ///< pricing read off a registry (else the shipped ratios)
    centre_hub_pricing pricing;
    lp_cover_map       cover;
    /// (centre tile, refused hub tiles ascending) -> that field.
    std::map<std::pair<entity_id, std::vector<entity_id>>, std::shared_ptr<const centre_route_field>> fields;
    /// (owner, body) -> the hub tiles that owner may not use there, ascending.
    std::map<std::pair<entity_id, entity_id>, std::vector<entity_id>> refused;
    /// body -> its cut spec's road bonuses and levels (the hop factor is bound per build).
    std::map<entity_id, centre_route_cut> cuts;
    /// (owner, market, tile, rig) -> its quote: one answer per cache span.
    std::map<std::tuple<entity_id, entity_id, entity_id, bool>, lp_haul_quote> quotes;
    /// (nation, unit tile) -> its unit quote (`lp_quote_unit`): one answer per cache span.
    std::map<std::pair<entity_id, entity_id>, lp_unit_quote> unit_quotes;
    /// BL-1868: (nation, unit tile, market) -> that market's haul to the unit
    /// (`lp_quote_unit_market`): one answer per cache span.
    std::map<std::tuple<entity_id, entity_id, entity_id>, lp_haul_quote> unit_market_quotes;
    /// (source, destination market) -> the haul per unit of weight for a trader at peace, NaN
    /// where no convoy can run the pair (trade.cpp `trade_haul_per_unit`): one answer for every
    /// nation, over this cache's span. A pair only rail could join is not kept: the stamp does
    /// not name the hostile units that cut track.
    std::map<std::pair<entity_id, entity_id>, float> trade_pairs;
    /// Ben, 2026-12-08 (NR-1360): the hostile depot holders, ascending -> a view of this
    /// cache whose cover leaves their depots out (`lp_owner_view`). Built on first ask.
    std::map<std::vector<entity_id>, std::shared_ptr<lp_route_cache>> hostile_views;
    /// owner -> the depot holders at war with it, ascending (empty: it reads this cache).
    std::map<entity_id, std::vector<entity_id>> hostile_holders;
    bool          is_view         = false; ///< a hostile view: its own cover, never a view of its own
    /// What a SHARED cache was built under (`lp_tick_routes`): reused while all match.
    int           stamp_tick      = -1;
    std::uint64_t stamp_catchment = 0;
    std::uint64_t stamp_hubs      = 0; ///< the wars, the idle track, the closed ports
};

/// The cells whose steps differ between two step tables of one body (centre_route.cpp
/// `changed_steps`): what a field built on `was` is repaired from to stand on `now`.
struct lp_step_change
{
    std::shared_ptr<const centre_step_table> was, now;
    std::vector<int> cells; ///< ascending
};

struct flood_hop_table; // logistics.cpp: every hop of one body, priced

/// What a table read off the tiles stands at. BOTH counts: generation lays roads that drop no
/// logistics cache, and those move `catchment_generation` alone; a clear moves the other.
struct lp_tile_stamp
{
    std::uint64_t logistics = 0, catchment = 0;
    bool operator==(const lp_tile_stamp&) const = default;
};
inline lp_tile_stamp lp_tile_stamp_of(const world& w)
{
    return {w.logistics_cache_generation, w.catchment_generation};
}

/// The world's shared route caches (`world::lp_route_slot`): each body's step table,
/// keyed on the catchment generation it was built at, and the tick's route cache.
struct lp_route_shared
{
    std::map<entity_id, std::pair<std::uint64_t, std::shared_ptr<const centre_step_table>>> steps;
    std::shared_ptr<lp_route_cache> tick;
    /// THE LAST FIELD BUILT PER KEY, and the tick it was last asked in: never an answer, only
    /// where the next build of that key starts (Ben, 2026-12-23: a road laid repairs the
    /// fields, it does not rebuild them). The repair gives what a full build gives, so
    /// nothing in the world can tell whether an entry was here. One unasked for two ticks is
    /// dropped when the next tick opens.
    std::map<std::pair<entity_id, std::vector<entity_id>>,
             std::pair<std::shared_ptr<const centre_route_field>, int>> prior;
    /// body -> which land joins which (`label_land_legs`), and the stamp it was read at.
    std::map<entity_id, std::pair<lp_tile_stamp, land_leg_groups>> land_groups;
    /// body -> every hop a path flood may take there, priced (logistics.cpp `flood_hops`), and
    /// the stamp it stands at. A road laid re-reads its own two ends.
    std::map<entity_id, std::pair<lp_tile_stamp, std::shared_ptr<flood_hop_table>>> flood_hops;
    std::vector<lp_step_change> step_changes; ///< between a prior's step table and today's
    /// Road lays in hand (`road_lay_batch`): above 0, a lay drops what it moved and leaves the
    /// rebuild to the batch's end.
    int road_batches = 0;
    /// The tick's span is open: from the funding gate (`lp_tick_routes(.., fresh)`) to the
    /// end of the trade pass (`lp_tick_routes_close`). Only inside it is a cache kept.
    bool open = false;
};

/// @p w's shared route caches, created on first use.
lp_route_shared& lp_route_shared_of(world& w);

/// THE CACHE @p owner's ROUTES READ (Ben, 2026-12-08, NR-1360): @p c itself, unless a
/// depot is held by a nation at war with @p owner - then a view of @p c (kept in it) whose
/// cover leaves every such holder's depots out, so an enemy's depot cuts nothing on the
/// route. A war changes the shared cache's stamp, so a view never outlives its wars.
lp_route_cache& lp_owner_view(world& w, lp_route_cache& c, entity_id owner);

/// Fill @p c's pricing and cover (once; later calls return at once).
void lp_route_cache_prepare(world& w, const recipe_registry* reg, lp_route_cache& c);

/// THE TICK'S SHARED ROUTE CACHE (BL-1843 fix round): one cache for the funding gate, the
/// bill pass, the trade pass and the AI's trade pricing, reused while its stamp holds - the
/// economy tick; the catchment generation (the catchment's own signals: a road laid, cut or
/// migrated, a tile changing hands; a new market is a new centre, so a new field key); the
/// wars standing, the idle track, the closed ports, the track's extent and every depot,
/// station and port with whether it runs (the hubs and the cover); and whether its pricing
/// came off a registry. A cache is KEPT only inside the tick's span (the gate to the end of
/// the trade pass); between ticks each caller builds its own, as a loaded save would. NOT `logistics_cache_generation`, which moves
/// for reasons no route reads (world.hpp says why the catchment refuses it too). The depot
/// and station cover is read when the cache opens: the funding gate opens it @p fresh each
/// tick once the network nodes are decided, and the economy step prices the tick on it.
/// Held by shared_ptr, so a holder keeps its cache whatever a later call replaces.
std::shared_ptr<lp_route_cache> lp_tick_routes(world& w, const recipe_registry* reg, bool fresh = false);

/// Close the tick's span (the end of the trade pass, `run_trades`): the kept cache is
/// dropped, and until the next funding gate every caller builds its own (see above).
void lp_tick_routes_close(world& w);

/// A hub hop's factor on its haul: rail at the weaker end's station levels, sea at the
/// port's cut, anything else 1.
float lp_hop_factor(const lp_cover_map& c, centre_leg_kind kind, entity_id hub_from, entity_id hub_to);

/// The hub tiles (stations and ports) on @p body held by a nation at war with @p owner,
/// ascending. Memoised in @p c.
const std::vector<entity_id>& lp_refused_hubs(world& w, lp_route_cache& c, entity_id owner,
                                              entity_id body);

/// Price one route already read, by the per-route weakest link (see the header comment).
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
/// bill of the road and hub routes, hostile hubs refused. @p rig: the building is an
/// offshore rig, billed through its own port. Unreachable when the tile is not on the
/// centre's body, the walk does not reach it, or a rig has no port. A market with NO centre
/// quotes reachable at 0 (`unanchored`): there is nothing to haul to. A market whose centre
/// is the tile itself quotes the loading alone.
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

/// THE HAUL a building's production moves this tick (LOGISTICS.md § The bill: outputs to
/// the centre, a recipe's inputs from it; upkeep goods and construction materials never
/// pay): its summed haul weight, and (@p out_units) its output units - the charge's base -
/// at @p labour (the labour grant the economy step runs it at; 1 for the funding gate's
/// bound). 0 for a building that makes nothing. The extraction draw is `extraction_nominal`'s.
float lp_building_haul_weight(const world& w, const recipe_registry& reg, const building_component& b,
                              entity_id owner, float labour, float* out_units);

/// THE FUNDING GATE'S BILL BOUND for @p b (BL-1843 fix round; FINANCE.md, the funding gate):
/// its haul at a full labour grant (every grant the tick hands out is <= 1) at its quote, so
/// `plan_state_funding` funds a building's running cost and its bill together and one rule
/// decides who runs. 0 for a building that hauls nothing, owes no bill (an unanchored
/// market), has no route or a non-finite bill (the bill pass idles those two and says why),
/// or is not producing (not complete, decommissioned).
float lp_gate_bill(world& w, const recipe_registry& reg, lp_route_cache& c, const building_component& b,
                   entity_id owner);

/// One building's line of the tick's bill (economy_report::lp_bill rows are not kept: the
/// pool's `lp_building_row` carries the reading - see economy_system.cpp's bill pass).
enum class lp_bill_status : std::uint8_t
{
    paid     = 0, ///< the building ran and its bill was charged (see `lp_bill_shortfall`)
    unpaid   = 1, ///< its bill passed what the funding gate reserved plus the purse's room: idle
    no_route = 2, ///< no haul route to its market centre (or a rig with no port): idle
    bad_bill = 3, ///< a route, but its bill is not a finite number: idle (a defect, said)
};

struct lp_building_row;
struct lp_tick;

/// The cause a bill row records (economy_system.cpp's bill pass writes the pool's row; no
/// new saved field - the row's own four numbers carry it):
///   coverage 0                        -> no_route
///   fraction 0, coverage 1, need > 0  -> unpaid
///   fraction 0, coverage 1, need 0    -> bad_bill (a non-finite bill is recorded as 0)
///   fraction > 0                      -> paid
lp_bill_status lp_bill_status_of(const lp_building_row& r);

/// What a building that RAN was charged short of its bill: after the charge the row's
/// `need` is the bill owed on what it made and `granted` what the purse paid. 0 when paid
/// in full, or idle.
float lp_bill_shortfall(const lp_building_row& r);

/// @p building's row in @p t (rows are ascending building id), or nullptr.
const lp_building_row* lp_bill_row(const lp_tick& t, entity_id building);

// --- A UNIT'S HAUL (BL-1843 army lane; LOGISTICS.md § A unit pays its haul from the nearest road)
//
// "Food, ammunition, and the recruits and equipment that refill it pay the bill by quantity,
// as any cargo does. A unit may stand up to 6 tiles from a road of its nation's network."
// "Its supplies pay the whole walk - centre to the nearest road tile to the unit, then the
// off-road leg." The ROAD TILE is `unit_supply_draw_tile` (logistic_points.hpp: the nearest
// road of the nation's network, owned or occupied, within `lp_offroad_draw_steps` = 6);
// the CENTRE is the nation's OWN NEAREST market (Ben, 2026-12-08, NR-1366: "an enemy's market
// never feeds an army"): the market the road tile clears in (the catchment's nearest, by
// effective distance) when that one's centre the nation holds and a route reaches it; else, of
// the markets whose centre tile the nation holds on the road tile's body, the one whose bill to
// the unit is least (ties to the lowest market id). The route from it is `lp_quote_tile`'s, cut
// as any; with no market of its own reachable on the body, no route. The OFF-ROAD LEG
// is the steps from the road tile to the unit at the § 3b rate (`k_offroad_leg_per_tile` x
// the unit tile's ground) - an uncovered link, factor 1. Movement pays nothing.

/// A recruit's haul weight per unit of `lp_per_recruit` quantity: a man moves as a refined
/// good does (the unnamed-good weight). His kit pays its goods' own weights. calibrated, BL-1843.
inline constexpr float lp_recruit_haul_weight = 0.5f;


/// THE UNIT'S QUOTE: @p nation's supplies hauled to @p unit_tile (see above). Pure but for
/// the cache. A unit standing on a road of its network has no off-road leg.
lp_unit_quote lp_quote_unit(world& w, lp_route_cache& c, entity_id nation, entity_id unit_tile);

/// BL-1868 (MARKETS.md § The one held stock; LOGISTICS.md § A unit pays its haul from the
/// nearest road): the haul from ONE market's centre - an SHQ's - to @p unit_tile, by the
/// unit quote's own road tile and off-road leg. Unreachable past the unit's roads, across
/// bodies, for a market with no centre, or with no route. How a unit's nearest SHQ holding a
/// good is chosen, and what that good's haul is billed at.
lp_haul_quote lp_quote_unit_market(world& w, lp_route_cache& c, entity_id nation, entity_id unit_tile,
                                   entity_id market);

/// NR-1445 (MARKETS.md § The one held stock): the same haul from ONE TILE - a capital SHQ's,
/// a nation holding no market centre - to @p unit_tile, over @p nation's own routes from it.
/// Unreachable past the unit's roads, across bodies, or with no route.
lp_haul_quote lp_quote_unit_tile(world& w, lp_route_cache& c, entity_id nation, entity_id unit_tile,
                                 entity_id source_tile);

/// BL-1843 (LOGISTICS.md rule 3, "a rival must be able to build the cut"): add ONE depot
/// level standing on @p tile to @p cover, as `build_lp_cover` would read it once built - a
/// hypothetical for a scorer pricing the cut. Writes only @p cover.
void lp_cover_add_depot(world& w, lp_cover_map& cover, entity_id tile);
