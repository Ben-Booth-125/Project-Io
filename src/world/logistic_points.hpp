#pragma once

// ---------------------------------------------------------------------------
// BL-1843 (LP cost model; LOGISTICS.md § Logistic Points, Ben 2026-12-06): LOGISTIC
// POINTS ARE A COST, NOT A CAPACITY. The pool below NO LONGER GATES PRODUCTION nor caps a
// trade's cargo: the economy step bills each producing building in credits (lp_bill.hpp)
// and writes that reading over `lp_tick::buildings` and `fraction` (need = the planned
// bill, granted = what was charged, coverage = 1 with a haul route, fraction = 1 paid /
// 0 idled); a same-body trade pays the bill as its haul (`price_trade_leg`). What still
// reads the pool, for the follow-on lanes to move: a UNIT's supply claims and their share
// (the army lane: the 6-tile rule and the unit's haul bill), the Logistics and Throughput
// lenses (`lp_route_flow`, `lp_points_reaching`, `lp_coverage_at`), generation's
// garrison chain (`seed_logistics_sources` step 1b) and the chain plan (`lp_plan_chain`),
// the rival scorer's chain sourcing (corp_ai.cpp), and the tile card's pool lines. The
// text below describes the pool as it still runs for those readers.
// ---------------------------------------------------------------------------
//
// ---------------------------------------------------------------------------
// Logistic Points — ONE POOL PER NATION (BL-1309; LOGISTICS.md § Logistic
// Points, "One pool, made by buildings, consumed by production", Ben 2026-10-14)
// ---------------------------------------------------------------------------
// Logistic Points are a per-tick RATE held by each nation, never banked:
//
//   * MADE ONLY BY BUILDINGS, each on its own network. A completed, running
//     logistics hub makes points carried along ROADS (a higher road tier is a
//     cheaper step, so the full-strength distance is longer); a railway station
//     along RAIL; a port over SEA. Cities make none. Whoever built a source, it
//     adds to the pool of the nation whose GROUND it stands on. It makes its
//     points IN PROPORTION to the upkeep goods it receives (Ben 2026-10-14:
//     half its stone, half its points; never zeroed outright) — its upkeep
//     supply factor, `building_supply_scalar`.
//   * REACH FADES WITH DISTANCE. A building is reached at full strength out to
//     its source's threshold distance along that source's network, then the
//     reach falls linearly to zero over the fade length. Its COVERAGE is the
//     best reach any of its host nation's sources gives it. Off a network a step
//     is impassable (Ben, 2026-10-24: the network is the roads and the rail), so
//     points reach no tile a road or line does not lead to. `lp_offnet_step`
//     survives only as the market-attraction leg's price basis (NR-1050).
//   * PRODUCTION CONSUMES THEM. Each producing building (extraction site,
//     processing facility: complete, not idled) NEEDS `lp_need_per_run` points
//     per unit of its run (labour assigned x workforce target). Its claim on the
//     pool is need x coverage; the pool grants claims (below) and the building
//     produces in proportion to need granted / need — the scalar the economy
//     step folds into the building's labour, so half the points is half the
//     output.
//   * THE HOST NATION'S POOL, ONE CLASS (BL-1405). After the fold every building
//     on a nation's ground is the nation's, and draws on that nation's pool as one
//     queue. The share is MECHANICAL: while points suffice every claim is met;
//     short, claims are served in routed queue order. The state / champion /
//     other share rule (`set_logistics_shares`, BL-1309) RETIRED with the
//     corporations (Ben, 2026-10-23): the verb is refused and the stored rule is
//     ignored. `lp_class` keeps its three slots for the ledger's shape only;
//     every claim is `state`.
//   * A building on nobody's ground has no pool: it produces nothing.
//
// PURE AND UNCACHED: `resolve_logistic_points` is a function of the world's
// buildings, tiles, road levels, track and ownership, recomputed every tick.
// Every walk is in ascending id order and every field is a bounded Dijkstra
// with (cost, tile id) ordering, so the answer is replay-exact.
//
//   * A UNIT'S SUPPLY DRAWS THE SAME POOL, AND CLAIMS FIRST (BL-1445; LOGISTICS.md
//     § How a tile's points get to it, "A unit's supply draws on the pool, and
//     claims first", Ben 2026-10-28, overturning the 2026-10-16 march draw).
//     Movement draws no points: a march is paid in days. Once a quarter each unit
//     asks the points its supplies need - their QUANTITY, as a shipment's draw is
//     its cargo - PAID AT THE CLOSEST ROAD of its network (its own tile when the
//     network reaches it; BL-1456, below), routed against its own nation's
//     sources exactly as a building's request is (`lp_route_to`: the claim is
//     need x cover). The supply claims are served in ascending unit id, BEFORE any
//     producer (NR-917 kept), and PRODUCTION'S GRANTS ARE COMPUTED ON WHAT IS LEFT.
//     So guns, butter and freight compete in one currency, and a campaign visibly
//     starving its own industry is the intended, legible cost of an army in the
//     field. A unit more than 8 tiles from any tile its network reaches is
//     granted nothing.
//
//     OFF THE ROAD, UP TO 8 TILES (BL-1456; LOGISTICS.md § A unit draws off the
//     road, Ben 2026-10-29): a unit off its network is PAID AT THE CLOSEST ROAD -
//     the nearest tile its network reaches within 8 steps over crossable land, ties
//     to the lowest tile id (`unit_supply_draw_tile`) - and served by that tile's
//     cover. More than 8 from any, it draws nothing. Recomputed every resolve.
//
//     WHOSE POOL: THE UNIT'S NATION'S, routed from that nation's own sources -
//     never the pool of a foreign ground it stands on, which would fund an
//     invasion out of the invaded nation's points.
//
//     BL-1352 retired the second, unrelated system this used to be: a flat
//     20/tick pool at EVERY POPULATION CENTRE (`active_lp_anchor_pools`), which
//     the marches and the Throughput lens read while this pool ran the economy.
//     That is why cities appeared to supply logistics when the doc had already
//     ruled they make none.

#include "components.hpp"
#include "world.hpp"

#include <array>
#include <functional>
#include <map>
#include <set>
#include <tuple>
#include <utility>
#include <cstddef>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class recipe_registry;

/// Who on a nation's ground a building's claim is counted under. BL-1405: one
/// class - every claim is `state`; `champion` and `other` are retired slots.
enum class lp_class : std::uint8_t
{
    state    = 0, ///< the host nation's own state industry
    champion = 1, ///< the host nation's champion corporation
    other    = 2, ///< every other owner: other firms, foreign firms
};
inline constexpr std::size_t lp_class_count = 3;

/// Which network a source makes points along.
enum class lp_network : std::uint8_t
{
    road = 0, ///< inland logistics hub
    rail = 1, ///< railway station
    sea  = 2, ///< port
};
inline constexpr std::size_t lp_network_count = 3;

// --- Calibration (BL-1309, measured on the shipped 1960 start; BL-1360 retuned the
// --- road tiers and rail). Distances are in network-cost units: a road step costs
// --- `lp_road_step[tier]` (one step off the road costs `lp_offnet_step`), a sea step
// --- costs 1 and a landing on the coast 1, with no step inland (BL-1396), and rail
// --- counts TRACK STEPS between stations - point to point, no off-network step at all.

/// Points a source makes per tick, by network.
/// Per tick, a month: a third of the quarter tick's {120, 150, 120} (BL-1642).
inline constexpr std::array<float, lp_network_count> lp_source_points = {40.0f, 50.0f, 40.0f};
/// Full-strength distance, by network.
///
/// BL-1360 (Ben, 2026-10-16; LOGISTICS.md § One pool): a better road carries points
/// further - Track 6 tiles, Road 8, Highway 10 at full strength, fading to ZERO AT
/// DOUBLE (12 / 16 / 20). The road entry stays one cost threshold, 6, and the TIER
/// is carried by the step cost below: 6 / 1.0 = 6, 6 / 0.75 = 8, 6 / 0.6 = 10 tiles.
/// Rail carries 20 track steps, delivered point to point (lp_distance_field), and
/// fades to zero at double (40) - the road's rule (Ben, 2026-10-23, NR-1056).
/// BL-1396 (Ben, 2026-10-21): a port stretches FIFTY water tiles at full strength,
/// fading to zero at double (100) - the road's rule at sea's scale - and over water
/// only: its points land on the coastal tiles they reach and go no further inland.
inline constexpr std::array<float, lp_network_count> lp_full_reach = {6.0f, 20.0f, 50.0f};
/// Fade length beyond the full-strength distance (reach 0 at full + fade). Every
/// network's equals its full reach, which is what "zero at double" means.
inline constexpr std::array<float, lp_network_count> lp_fade_length = {6.0f, 20.0f, 50.0f};
/// A road step's cost by tier (index 1..3). Index 0 is "no road": off the network.
/// BL-1360: 1.0 / 0.75 / 0.6, so the tiers reach 6 / 8 / 10 tiles at full strength.
inline constexpr std::array<float, 4> lp_road_step = {3.0f, 1.0f, 0.75f, 0.6f};
/// One step off a road source's network (onto land with no road). Rail takes no
/// off-network step (point to point, BL-1360), and neither does sea: a port's points
/// land on the coast and stop (BL-1396).
inline constexpr float lp_offnet_step = 3.0f;
/// Points a producing building needs per tick per unit of run
/// (workforce_assigned x workforce_target/100).
inline constexpr float lp_need_per_run = 10.0f / 3.0f; ///< A month's: the quarter's 10 / 3 (BL-1642).

/// One producing building's line.
struct lp_building_row
{
    entity_id building = null_entity;
    entity_id owner    = null_entity;
    entity_id nation   = null_entity; ///< host nation (ground), null = nobody's ground
    lp_class  cls      = lp_class::other;
    float     need     = 0.0f; ///< points needed at its run
    float     coverage = 0.0f; ///< [0,1], the best reach of the host's sources
    float     granted  = 0.0f; ///< points granted (<= need x coverage)
    float     fraction = 0.0f; ///< granted / need in [0,1] — the output scalar
};

/// One nation's pool this tick.
struct lp_nation_row
{
    entity_id nation = null_entity;
    float     pool   = 0.0f;         ///< made this tick, before the supply claims
    /// BL-1445: what this nation's units ASKED for their supplies (the quantity, before
    /// cover), and what they were granted. Production claims against
    /// `pool - supply_granted`, never against `pool`.
    float     supply_claim   = 0.0f;
    float     supply_granted = 0.0f;
    std::array<float, lp_network_count> made{}; ///< by network
    std::array<int,   lp_network_count> sources{};
    std::array<float, lp_class_count>   claim{};
    std::array<float, lp_class_count>   granted{};
    bool      rule_set = false; ///< BL-1405: the share rule retired; always false
    /// BL-1361: what production LEFT in each pot once its queue was served - the
    /// points a shipment leaving this nation's ground may draw (LOGISTICS.md § How a
    /// tile's points get to it: "a shipment draws what production left"). With a share
    /// rule each class keeps its own pot; with none, pot 0 holds all of it. The trade
    /// pass draws these down (`lp_trade_draw`).
    std::array<float, lp_class_count>   left{};
    /// BL-1361: points shipments drew this tick, every class together.
    float     trade_drawn = 0.0f;
};

/// BL-1361: a market's centre tile as a shipment's ANCHOR - the nation whose pool a
/// shipment leaving that market draws, and the routed cover there (`lp_route.cover`):
/// the share of a request the anchor's qualifying sources can carry. No nation (the
/// centre is nobody's ground) draws on no pool and admits nothing.
struct lp_trade_anchor
{
    entity_id nation = null_entity;
    float     cover  = 0.0f;
};

/// A source as the resolver read it.
struct lp_source_row
{
    entity_id  building = null_entity;
    entity_id  tile     = null_entity;
    entity_id  nation   = null_entity; ///< host nation, or null on nobody's ground: it feeds NO pool
    lp_network network  = lp_network::road;
    /// The points it actually makes this tick, upkeep folded in. Carried rather than
    /// left to each reader to recompute: a surface that re-derived it is how the lens
    /// and the economy came to disagree in the first place (BL-1352).
    float      made     = 0.0f;
    /// BL-1356 (Ben, 2026-10-21, NR-1057): on the chain back to its nation's capital.
    /// Only a connected source adds `made` to the pool; an isolated one makes points
    /// nobody can draw. True where the nation has no capital on this body.
    bool       connected = true;
};

/// One unit's supplies, handed IN by the economy step (BL-1445, `collect_supply_claims`),
/// which owns what a unit's supplies are. BL-1843 (LP cost model; LOGISTICS.md § A unit
/// pays its haul from the nearest road): no pool serves it any more - the claim is BILLED
/// (`bill_unit_supplies`, economy_system.hpp) at quantity x haul weight, in the order
/// given (ascending unit id), from its nation's treasury. A transient, never saved.
struct lp_supply_claim
{
    entity_id unit   = null_entity;
    entity_id nation = null_entity; ///< the unit's own nation, whose treasury pays; null = none pays
    entity_id tile   = null_entity; ///< the tile it stands on; hauled to from `unit_supply_draw_tile` of it
    float     need   = 0.0f;        ///< the quantity of its supplies this tick
    /// BL-1463 (MILITARY.md § Recruits): the recruits the unit plans to refill this
    /// tick, and the quantity each carries. `need` INCLUDES recruits x lp_per_recruit.
    /// The refill is granted in WHOLE recruits: the unit receives floor(recruits x share
    /// / 1000), and the bill is trimmed so the treasury pays only for those
    /// (`lp_supply_row::recruits_delivered`).
    int       recruits       = 0;
    float     lp_per_recruit = 0.0f;
    /// BL-1843: the HAUL WEIGHT of the supplies (each good's quantity x `lp_haul_weight`,
    /// recruits included) - the bill's base - and each recruit's share of it.
    float     weight             = 0.0f;
    float     weight_per_recruit = 0.0f;
    /// BL-1843 (MILITARY.md § Land: "each with his equipment"): what ONE recruit's goods
    /// cost at the highest price his nation's shelves post. The bill grants a recruit only
    /// when the purse covers his haul AND this, holding this back for the buy after it,
    /// so it never charges the haul of a man whose kit cannot then be bought.
    float     kit_cost_per_recruit = 0.0f;
    /// BL-1868 (MARKETS.md § The one held stock): the supplies' goods, recruits aside, so the
    /// bill hauls each from where it comes - a military good from the nearest SHQ of the
    /// nation holding it (`unit_supplies_haul_bill`). Zero for a wing's claim.
    std::array<float, resource_count> goods{};
};

/// One unit's answer. BL-1843 (LP cost model): a BILL row, `bill_unit_supplies`.
struct lp_supply_row
{
    entity_id unit    = null_entity;
    entity_id nation  = null_entity;
    entity_id tile    = null_entity;
    float     need    = 0.0f; ///< BL-1843: the supply bill, credits (quantity x haul weight x the route's rate)
    float     cover   = 0.0f; ///< BL-1843: 1 with a haul route (a road of its network within reach), else 0
    float     granted = 0.0f; ///< BL-1843: the credits the treasury paid, <= need
    /// BL-1456 / BL-1843 (LOGISTICS.md § A unit pays its haul from the nearest road): the
    /// ROAD TILE the haul reaches - the unit's own tile when it is a road of its nation's
    /// network (owned or occupied), else the closest such tile within
    /// `lp_offroad_draw_steps` (6) steps over crossable land (`unit_supply_draw_tile`),
    /// else null (past its roads: share 0). Recomputed every tick.
    entity_id paid_tile  = null_entity;
    /// Steps from the unit's tile to `paid_tile` (0 on the network); -1 with no paid tile.
    int       draw_steps = -1;
    /// granted / need in integer per-mille (truncated); 1000 for a bill of zero, 0 past
    /// its roads or with no haul route. An unpaid bill is a SHORTAGE: the share the
    /// treasury could not pay is the share the stocks are not refilled.
    /// The share `run_nation_garrison_upkeep` folds into the one decay rule.
    int       share_permille = 1000;
    /// BL-1463: the whole recruits this request's refill delivers - floor(recruits x
    /// share_permille / 1000). `granted` holds only what they and the supplies' share cost:
    /// the fraction of a recruit the share would have paid for is never drawn.
    int       recruits_delivered = 0;
};

struct lp_tick
{
    std::vector<lp_nation_row>   nations;   ///< ascending nation id
    std::vector<lp_source_row>   sources;   ///< ascending building id
    std::vector<lp_building_row> buildings; ///< ascending building id
    std::vector<lp_supply_row>   supplies;  ///< BL-1445, in the order claims were served (ascending unit id)
    /// building id -> fraction, for the economy step's lookup.
    std::unordered_map<entity_id, float> fraction;
    /// unit id -> its supply share per-mille, for the upkeep pass's lookup (BL-1445).
    std::map<entity_id, int> supply_share;
    /// BL-1361: market id -> its anchor, for every market, read at resolve.
    std::map<entity_id, lp_trade_anchor> trade_anchors;
    /// BL-1361: true once `resolve_logistic_points` filled this tick. A shipment
    /// committed against a report nobody resolved (a fixture) resolves it first.
    bool resolved = false;
};

/// BL-1361 (LOGISTICS.md § How a tile's points get to it, "A shipment draws points
/// again", Ben 2026-10-16): the units of a @p units cargo leaving @p market that its
/// anchor admits for @p trader this tick - ONE point per unit of cargo, what moves and
/// not how far. The anchor's cover caps the share (cover x cargo, the fade's rule for
/// any request); the trader's pot of what production left caps the rest. Never refused
/// whole: it returns what is admitted, 0 only when nothing is - and, as the retired cap
/// did, never a crumb below one unit unless the cargo's covered share is smaller. Pure.
///
/// BL-1549 (LOGISTICS.md § A shipment draws points again, "Points are drawn by value",
/// Ben 2026-11-07): each unit costs @p points_per_unit points - its authored base value
/// over `trade_params::lp_value_per_point`; 1 is the per-unit rule.
float lp_trade_admit(const world& w, const lp_tick& t, entity_id trader, entity_id market,
                     float units, float points_per_unit = 1.0f);

/// BL-1361: draw @p units of cargo, at @p points_per_unit points each (BL-1549), for a
/// shipment @p trader sent from @p market, from the pot `lp_trade_admit` read. Call
/// only with what it admitted.
void lp_trade_draw(const world& w, lp_tick& t, entity_id trader, entity_id market, float units,
                   float points_per_unit = 1.0f);

/// BL-1361: the points still left at @p market's anchor - its nation's pots together,
/// 0 where the anchor has no cover or no nation. What `market_component::
/// trade_lp_spare` records after the trade pass.
float lp_trade_left(const lp_tick& t, entity_id market);

/// The network a building type makes points along, or false when it makes none.
bool lp_source_network(building_type t, lp_network& out);

/// True when @p b is a running source (complete, not decommissioned, not state-idle).
bool lp_source_running(const building_component& b);

/// True when @p b is a producing building that consumes points this tick.
bool lp_consumer(const building_component& b);

/// Points @p b needs at its run (0 for a non-consumer).
float lp_need(const building_component& b);

/// BL-1360: the tolerance on "full strength". 0.6 is not exact in float, so a sum of
/// steps that is 6.0 in arithmetic can land a hair either side of it. Ten straight
/// highway steps measure 5.9999995 (under, logistic_points_harness L7), but a path
/// mixing tiers is not guaranteed to, and the ruling's "Road 8, Highway 10" must not
/// hinge on rounding. Hygiene, not a measured failure. Every
/// reader that asks "is this full strength?" goes through `lp_full_strength`, so the
/// figure and the words beside it cannot disagree.
inline constexpr float lp_full_eps = 1e-4f;

/// True when network distance @p d is inside @p n's full-strength reach.
inline bool lp_full_strength(lp_network n, float d)
{
    return d <= lp_full_reach[static_cast<std::size_t>(n)] + lp_full_eps;
}

/// Reach in [0,1] of a source on network @p n at network distance @p d.
float lp_reach(lp_network n, float d);

/// BL-1396: the any-water walk from @p seeds - water (sea or lake, NR-1061) crossed on all
/// six hex sides, a landing on the shore ending the walk, every step 1, bounded at the
/// sea's reach (or @p bound). No longer a port's field (Ben, 2026-10-25: points ride the
/// lanes, `lp_lane_walk`): it is the MEASURE of the fifty within which two ports are
/// laned (`lay_port_lanes`), and what generation's bridge reads.
std::unordered_map<entity_id, float> lp_sea_walk(world& w, entity_id body,
                                                 const std::vector<entity_id>& seeds);
std::unordered_map<entity_id, float> lp_sea_walk(world& w, entity_id body,
                                                 const std::vector<entity_id>& seeds, float bound);

/// A PORT'S FIELD (Ben, 2026-10-25; LOGISTICS.md § One pool, "Points ride the lanes"):
/// from @p seeds (a port's tile) onto a laned water tile beside it (sea, or a lake: NR-1061),
/// along laned water on all six hex sides, LANDING only on a standing port's tile beside a
/// lane - every step 1, a landing ending the walk, bounded at the sea's full reach plus
/// fade. Open water no lane crosses, and a shore with no port, are never reached. What lp_distance_field
/// returns for lp_network::sea.
std::unordered_map<entity_id, float> lp_lane_walk(world& w, entity_id body,
                                                  const std::vector<entity_id>& seeds);

/// BL-1468: the ROAD walk lp_distance_field takes, UNBOUNDED - every tile a road walk
/// from @p seeds reaches, at its road distance. What the generation chain is steered by
/// when the walk over own ground has led it onto a road that does not lead on to its
/// consumer (seed_logistics_sources).
std::unordered_map<entity_id, float> lp_road_steps(world& w, entity_id body,
                                                   const std::vector<entity_id>& seeds);

/// Network distance field from @p seeds on @p body for network @p n, bounded at
/// that network's full + fade: tile -> distance, only tiles within the bound.
/// Road: every tile the walk reaches. Sea: the lanes and the port tiles they land on
/// (`lp_lane_walk`, Ben 2026-10-25). RAIL (BL-1360): point to point - the
/// seed station tiles themselves (0) and the OTHER station tiles the rail network
/// joins them to (track steps), and no other tile at all.
std::unordered_map<entity_id, float> lp_distance_field(world& w, entity_id body, lp_network n,
                                                       const std::vector<entity_id>& seeds);

/// Resolve this tick's pools, claims and grants. Pure; mutates only caches.
///
/// BL-1843 (LP cost model): a unit's supply no longer claims on the pool - its supplies
/// pay a bill (`bill_unit_supplies`, economy_system.hpp), which fills `supplies` and
/// `supply_share` after this resolve. Here they stay empty.
lp_tick resolve_logistic_points(world& w);

/// One running source as routing reads it (BL-1356).
struct lp_source_ref
{
    entity_id  building = null_entity;
    entity_id  tile     = null_entity;
    lp_network network  = lp_network::road;
};

/// Per-evaluation memo for routing (`lp_route_to`, `lp_coverage_at`). BL-1356: a
/// tile's points come from INDIVIDUAL sources, each tested on its own reach, so the
/// memo holds each source's own field rather than one field per network. Clear it
/// after any source is built, idled or demolished, or any road changes.
struct lp_reach_memo
{
    /// (nation, body) -> that nation's running sources on that body, ascending building id.
    std::map<std::pair<entity_id, entity_id>, std::vector<lp_source_ref>> sources;
    /// source building -> its own distance field (`lp_distance_field` from its tile alone).
    std::map<entity_id, std::unordered_map<entity_id, float>> fields;
    /// (nation, body, anchor tile) -> the sources CONNECTED to that anchor - the nation's
    /// capital (Ben, 2026-10-21): the chain (Ben, 2026-10-20), a source whose reach
    /// touches the anchor or the tile of a source already in the set, closed outward
    /// until nothing more joins.
    std::map<std::tuple<entity_id, entity_id, entity_id>, std::set<entity_id>> connected;
    /// BL-1522: nation -> its standing port tiles (`rig_supply_port_tile`), read once per memo.
    std::map<entity_id, std::set<entity_id>> rig_ports;
    void clear() { sources.clear(); fields.clear(); connected.clear(); rig_ports.clear(); }
};

/// How a tile's request is routed (BL-1356; LOGISTICS.md § How a tile's points get
/// to it, the four mechanism rules, Ben 2026-10-20). A source QUALIFIES for a tile
/// when its own reach touches the tile and it is CONNECTED to its nation's capital
/// (its reach touches the capital or a connected source's tile - the chain);
/// the qualifying sources are taken nearest first, each carrying its reach x the
/// request, until the request is covered.
struct lp_route
{
    /// Qualifying reaches summed, at most 1: the share of a request that may be granted.
    float      cover    = 0.0f;
    /// True when at least one source qualifies.
    bool       reached  = false;
    /// The NEAREST qualifying source carries full strength here: the request is
    /// "inside the falloff range" and is queued ahead of every request that is not.
    bool       full     = false;
    /// The nearest qualifying source's distance as a fraction of its network's full
    /// reach, so road, rail and sea order on one scale. Orders requests within a band.
    float      norm     = 0.0f;
    lp_network network  = lp_network::road; ///< the nearest qualifying source's network
    float      distance = 0.0f;             ///< and its network distance to the tile
    /// How many qualifying sources the cover was summed from (1 = no top-up).
    int        used     = 0;
    /// A source reached the tile but is not connected to the capital (no chain back),
    /// so it was not counted - the reason a tile beside a hub can read 0.
    bool       blocked  = false;
};

/// Route @p tile's request against @p nation's running sources on @p body.
lp_route lp_route_to(world& w, lp_reach_memo& memo, entity_id nation, entity_id body,
                     entity_id tile);

/// BL-1843 (Ben, 2026-12-06; LOGISTICS.md § A unit pays its haul from the nearest road):
/// "A unit may stand up to 6 tiles from a road of its nation's network; beyond that it
/// suffers supply shortages. The 6 replaces the 8-tile off-road draw." Ruled. The one
/// constant (`k_unit_draw_reach_tiles` is this).
inline constexpr int lp_offroad_draw_steps = 6;

/// BL-1843: is @p tile a ROAD OF @p nation's NETWORK, for a unit's haul - a tile @p nation
/// holds (`world::tile_controller`: its own, or ground it occupies - "occupied ground is the
/// occupier's road", Ben 2026-11-28) carrying a road edge, or a standing open port
/// (`body_active_port_tiles`: "a port it occupies serves it as its own"). Pure but for the
/// port cache.
bool lp_unit_road_tile(world& w, entity_id nation, entity_id tile);

/// WHERE A UNIT'S SUPPLY IS HAULED TO (BL-1456, re-ruled by BL-1843). @p unit_tile itself
/// when it is a road of @p nation's network (`lp_unit_road_tile`); else the CLOSEST such
/// road tile within @p max_steps steps of it over crossable land - a breadth-first walk
/// across the four cardinal sides (`hex_side_is_cardinal`: off the road, every cost walk
/// keeps the cardinal four), entering only land tiles and bridges, so a water gap is no step - ties to the
/// lowest tile id. null_entity when none is in bound: the unit is past its roads and
/// draws nothing. Pure and deterministic (layer by layer, sides in order, the winner the
/// minimum id of the first layer that holds one). The simulation calls it with the
/// default bound; the Logistics lens with a wider one, for display only.
/// @param steps_out Optional; receives the steps to the tile (0 on it), -1 with none.
entity_id unit_supply_draw_tile(world& w, lp_reach_memo& memo, entity_id nation,
                                entity_id unit_tile, int max_steps = lp_offroad_draw_steps,
                                int* steps_out = nullptr);
/// BL-1522 (offshore drilling; LOGISTICS.md § Logistic Points, "A rig is supplied
/// through its own port", Ben 2026-11-10): how far, in water tiles, an Oil Platform on
/// shelf sea may lie from a standing port of its own nation and still be supplied.
/// Six: the Track's full-strength reach on land, a port's short service run.
inline constexpr int lp_rig_port_reach = 6;

/// WHERE A RIG'S REQUEST IS PAID (BL-1522). For a building standing on shelf sea
/// (`placement_rules::is_offshore_rig`) the request is routed at a PORT, never at the
/// water tile it stands on: the tile of the nearest standing port (complete, not
/// decommissioned, not closed) on @p nation's own ground within `lp_rig_port_reach`
/// water steps of @p rig_tile - the any-water walk (`lp_sea_walk`, six sides, a landing
/// ending the walk) - ties to the lowest tile id. null_entity when none is in reach:
/// the rig is unsupplied and its cover is 0. Pure and order-independent.
/// @param steps_out Optional; receives the water steps to the port, -1 with none.
entity_id rig_supply_port_tile(world& w, entity_id nation, entity_id rig_tile,
                               int* steps_out = nullptr, lp_reach_memo* memo = nullptr);

/// The tile a building's Logistic Point request is ROUTED at: its own tile, or for a
/// rig on shelf sea its port (`rig_supply_port_tile`; null when it has none). The one
/// substitution the resolver and `lp_coverage_at` both make, so they cannot disagree.
entity_id lp_request_tile(world& w, entity_id nation, entity_id tile, building_type type,
                          resource_type target, lp_reach_memo* memo = nullptr);

/// The tile a building STANDING on @p tile would be routed at, for a tile-level read
/// (cover, points reaching, the site reads): `lp_request_tile` asked of the one
/// building shelf sea takes, the Oil Platform (extraction_site -> petroleum). Land, and
/// any other water, is its own tile; a shelf tile is its port, null with none in reach.
entity_id lp_site_request_tile(world& w, entity_id nation, entity_id tile,
                               lp_reach_memo* memo = nullptr);

/// The same, on a memo of its own (a caller with no resolve in hand, e.g. placement).
entity_id unit_supply_draw_tile(world& w, entity_id nation, entity_id unit_tile,
                                int max_steps = lp_offroad_draw_steps, int* steps_out = nullptr);
/// The same walk with "on the network" handed in as @p reached - the one search the
/// two forms above wrap (they pass `lp_route_to`'s `reached`). For a caller asking of
/// many units at once, which builds the set once (`lp_reached_tiles`) and tests a tile
/// by a lookup rather than routing it.
entity_id unit_supply_draw_tile(world& w, const std::function<bool(entity_id)>& reached,
                                entity_id unit_tile, int max_steps = lp_offroad_draw_steps,
                                int* steps_out = nullptr);

/// Every tile on @p body where `lp_route_to(w, memo, nation, body, tile).reached` holds:
/// some source of @p nation that is connected to its capital reaches it with reach > 0.
/// Built from the same per-source fields routing reads, so a tile is in it exactly when
/// routing would say reached. For LOOKUP ONLY - its iteration order is a hash table's and
/// must never reach state. A derived read, never serialised.
std::unordered_set<entity_id> lp_reached_tiles(world& w, lp_reach_memo& memo, entity_id nation,
                                               entity_id body);

/// The hub chain @p target needs (BL-1395; LOGISTICS.md § Where generation puts the
/// sources, "The chain is laid outward from the capital"): the road hubs, in the order
/// they would be built, that bring @p target to full coverage on @p nation's chain -
/// a hub carrying it at full strength where one can stand touching the chain, else an
/// extension on the chain's edge, steered by the walk over the nation's own dry ground,
/// repeated. Nothing is placed; @p may_place says which tiles a hub may take. The
/// first tile is exactly the tile generation would place next, so generation and the
/// rival scorer (AI_OPPONENT.md § 11, 2026-10-21) lay one chain by one rule.
struct lp_chain_plan
{
    bool                   reachable = false; ///< the target can be covered this way
    std::vector<entity_id> tiles;             ///< hubs to build, in order (empty: covered now)
};
lp_chain_plan lp_plan_chain(world& w, lp_reach_memo& memo, entity_id nation, entity_id body,
                            entity_id target, const std::function<bool(entity_id)>& may_place,
                            int max_hubs = 64);

/// Where a tile's coverage came from: the NEAREST QUALIFYING source's network and
/// its network distance (BL-1356). `reached` is false when no source of the host
/// nation both reaches the tile and is connected to its capital (BL-1353's card).
struct lp_coverage_why
{
    bool       reached  = false;
    lp_network network  = lp_network::road;
    float      distance = 0.0f;
    int        used     = 0;     ///< sources the cover was topped up from (lp_route::used)
    bool       blocked  = false; ///< a source reached here but has no chain to the capital (lp_route::blocked)
    bool       no_port  = false; ///< BL-1522: a shelf tile with no own port within lp_rig_port_reach
};

/// The coverage a building standing on @p tile would get from the running
/// sources of the nation whose ground it is ([0,1]; 0 on nobody's ground).
/// @param why Optional; receives the network and distance the figure came from.
float lp_coverage_at(world& w, lp_reach_memo& memo, entity_id tile,
                     lp_coverage_why* why = nullptr);

/// The Logistic Points REACHING @p tile this tick (Ben, 2026-10-24: the Throughput
/// lens reads absolute points, LENSES.md § Throughput lens): every running source of
/// the nation whose ground the tile is that QUALIFIES for it - its own reach touches
/// the tile and it is connected to the capital, `lp_route_to`'s test - contributing
/// its reach there x the points it made this tick (`lp_source_row::made`, read off
/// @p t). Every qualifying source counts, not only the ones routing tops a request up
/// from: this is what is available at the tile, not what a request drew. 0 on
/// nobody's ground. A derived READ for the lens - pure, summed in ascending building
/// id, never serialised, never read by the simulation.
/// @param sources_out Optional; receives how many sources contributed.
float lp_points_reaching(world& w, lp_reach_memo& memo, const lp_tick& t, entity_id tile,
                         int* sources_out = nullptr);

/// The routed FLOW across one tile (Ben, 2026-10-24: the Logistics lens colours each
/// road by it, LENSES.md § Logistics lens). `requested` is the need of every producing
/// building whose routed request crosses the tile on its way to the capital - its own
/// tile's buildings and every building downstream; `granted` the points the resolver
/// GRANTED those same requests; and `available` what the chain COULD deliver there -
/// every source whose walk (building -> source, or a source -> capital link) crosses
/// the tile, counted once, its points made this tick x its reach at the tile. The lens
/// colours a road by available / requested. In LP/tick.
struct lp_flow
{
    float requested = 0.0f;
    float granted   = 0.0f;
    float available = 0.0f;
};

/// The routed flow of @p nation's requests on @p body: tile -> flow, for every tile at
/// least one request crosses. Each building's request is routed as `lp_route_to` routes
/// it (the same qualifying sources, nearest first, topped up until covered); each
/// source it draws on carries its share - its reach there, the last one cut to what
/// covers - of the need and of what @p t granted. That share lies on every tile of the
/// walk from the building back to the source, and on along the source's chain to the
/// capital. Neither walk is recorded by the resolver (it keeps distances and the set of
/// connected sources): both are READ BACK off the same per-source fields it routed on -
/// see `field_walk_back` and the chain tree in logistic_points.cpp. A derived READ for
/// the lens - pure, summed in ascending building id, never serialised, never read by
/// the simulation.
std::unordered_map<entity_id, lp_flow> lp_route_flow(world& w, lp_reach_memo& memo,
                                                     const lp_tick& t, entity_id nation,
                                                     entity_id body);

/// Validate a share rule as the value that lands (each finite, in [0,1], summing
/// to 1 within 1e-4). The seam rejects anything else whole.
bool lp_share_rule_valid(const std::array<float, lp_class_count>& share);

// ---------------------------------------------------------------------------
// Generation: the opening's logistics, laid FOR THE BILL (BL-1843; LOGISTICS.md § What
// generation must provide)
// ---------------------------------------------------------------------------
// Logistic Points are a credit bill, so the seeding no longer lays a pool's chain out from
// the capital to cover every consumer, and no longer stacks hubs against a pool shortfall
// (`stack_logistics_hubs` is retired). It lays, in order:
//   0. EVERY CAPITAL HOLDS ITS DEPOT - the capital's free source (state_industry.hpp
//      `capital_free_source`). A major's capital holds its market centre, so the haul of its
//      market converges on the road tiles that depot covers.
//   1. A HAUL ROUTE FOR EVERY CONSUMER (NR-1349, "No consumer is stranded by geography"):
//      an offshore rig with no port of its own in reach gets one; a building whose cheapest
//      route to its market centre still crosses water on foot gets a PORT PAIR - one on its
//      own ground's shore, one on the shore of the ground holding its centre, nearest by
//      sea, each roaded into its network - so the haul goes by sea. The seeding's own count
//      of consumers left with no haul route (`stranded`) must be zero.
//   1b. THE ARMIES' POOL DRAW (BL-1452, kept for the unit draw, which still reads the pool:
//      the army lane's to retire) - the hub chain toward each garrison post.
//   2. DEPOTS WHERE THEY PAY FOR THEMSELVES IN BILL: per nation, greedily, the depots that
//      complete the cover of one consumer's road legs (a route's cut is its weakest road
//      tile's, so a depot short of a whole leg cuts nothing) - the set whose cut to the
//      nation's whole nominal bill most exceeds the depots' own running bound - while one
//      cuts more than it costs. Needs the registry (the weights and the depot's price):
//      without one, none is laid.
struct lp_seed_report
{
    int nations          = 0;
    int hubs_placed      = 0; ///< every inland hub (depot) the seeding stood, for any reason
    /// THE READING (`lp_seed_read`), on the world as it stands when it was taken.
    int consumers        = 0; ///< producing buildings
    int nobodys_ground   = 0; ///< of them, on no nation's ground (billed to no nation's road)
    int routed           = 0; ///< of the rest, with a haul route to their market centre
    int no_route         = 0; ///< ...with none: the bill idles them (rig with no port, no centre)
    int wading           = 0; ///< routed, but the cheapest route crosses water on foot
    int cut_routes       = 0; ///< routed, every road leg under a depot's cut
    float bill_total     = 0.0f; ///< credits a tick at nominal runs (with the registry only)
    int   sources_by_net[lp_network_count] = {0, 0, 0}; ///< running depots, stations, ports
    /// Sources standing but idled by the state funding gate at the first tick
    /// (a state hub, station or port its treasury cannot fund): not counted in
    /// `sources_by_net`, and cutting nobody's bill. Filled by `lp_seed_read_at_gate`.
    int   gate_idled_sources = 0;
    /// THE SEEDING'S OWN COUNT (NR-1349): consumers on a nation's ground the seeding left
    /// with NO haul route - zero is the contract - ascending ids; and those still wading.
    int   stranded = 0;
    std::vector<entity_id> stranded_ids;
    int   stranded_wading = 0;
    /// Step 1: ports laid (rig ports and bridge ports both, and the garrison chain's), the
    /// rig ports alone, and the islands a port pair bridged.
    int   ports_placed     = 0;
    int   rig_ports_placed = 0;
    int   islands_bridged  = 0;
    /// BL-1845: of `islands_bridged`, stepping stones (the garrison chain's bridge only).
    int   islands_hopped   = 0;
    /// Road crossings laid to join each port the seeding stood to the network on its coast.
    int   link_crossings   = 0;
    /// Every port lays lanes (Ben, 2026-10-25): lanes the seeding laid between ports
    /// (its opening pass over the standing ports, and each port it landed), the tiles they
    /// added to the water, and pairs within fifty no sea walk joins.
    int   port_lanes_laid        = 0;
    int   port_lane_tiles        = 0;
    int   port_lanes_unreachable = 0;
    /// Step 2: depots laid for the bill, the nominal bill they cut (credits a tick) and
    /// what they cost to run (their summed running bound, credits a tick).
    int   depots_for_bill = 0;
    float depot_cut       = 0.0f;
    float depot_cost      = 0.0f;
    /// A calibration reading: of the moves the seeding refused because they cost more than
    /// they cut, the one with the highest cut-to-cost ratio - its cut and its cost.
    float depot_near_cut  = 0.0f;
    float depot_near_cost = 0.0f;
    /// BL-1452: the garrison posts the seeding counted, the ones its hubs were laid
    /// toward, and the ones still past the draw after it (the pool's unit draw).
    int garrison_posts        = 0;
    int garrison_posts_served = 0;
    int garrison_posts_short  = 0;
    /// BL-1500 (PRODUCTION.md, Ben 2026-11-05: generation obeys the cap with no exemptions):
    /// a source asked for on a tile with no room, and a capital left without its source.
    int   sources_refused_cap    = 0; // distinct tiles a source was refused on: full
    int   capital_source_refused = 0;
    /// BL-1636, carried to the bill: the consumers with NO HAUL ROUTE when this report was
    /// last read (`lp_seed_read`), ascending.
    std::vector<entity_id> no_route_ids;
    /// THE SEEDING IS READ ON ITS OWN WORLD. The fold's later steps remove nodes the seeding
    /// stood - the kit's logistics cap takes up a major's nodes past its slots (Ben,
    /// 2026-11-03) and the opening cut leaves unbuilt what a poor chest cannot run (Ben,
    /// 2026-10-29) - and a port taken up can take a route with it. `no_route_at_seeding` is
    /// `no_route_ids` as the seeding left them; the gate's are then each named against the
    /// step after which they lost their route and stayed without one.
    std::vector<entity_id> no_route_at_seeding;
    int   no_route_by_seeding = 0; ///< no route at the gate, and none when the seeding ended
    int   no_route_by_kit_cap = 0; ///< ...lost it at the kit's logistics cap
    int   no_route_by_cut     = 0; ///< ...at the reserve, opening cut or rail prune
    int   no_route_by_gate    = 0; ///< ...only once the funding gate idles what it cannot fund
};

/// A UNIT PAYS ITS HAUL FROM THE NEAREST ROAD (BL-1843; LOGISTICS.md): a unit may stand up
/// to this many tiles from a road of its nation's network (6, Ben 2026-12-06).
inline constexpr int k_unit_draw_reach_tiles = lp_offroad_draw_steps; // one constant (BL-1456)

/// THE ONE DRAW PREDICATE (BL-1452): can a unit of @p nation standing on @p tile draw
/// its supply? The claim's own rule (BL-1456, `unit_supply_draw_tile`): true when
/// @p has_cover holds for the tile itself or for a tile within `lp_offroad_draw_steps`
/// steps over crossable land (the march's four sides, water only by a bridge). @p has_cover is the caller's "this tile's routed cover > 0", so a caller
/// mid-seeding reads its own live memo. Garrison placement (`unit_tile_drawable`,
/// nation_generation.hpp) and the source seeding's garrison step both ask this.
bool unit_tile_within_draw(world& w, entity_id nation, entity_id tile,
                           const std::function<bool(entity_id)>& has_cover);

/// Lay the opening's logistics for the bill (the steps above). Nodes are the nation's own
/// (state industry), complete and zero-staffed, as every generated holding is. Ascending
/// ids throughout; deterministic. @p reg: the registry, for step 2 and the bill reading;
/// null lays no depot for the bill and reads no bill.
lp_seed_report seed_logistics_sources(world& w, const recipe_registry* reg = nullptr);

/// The seeding's READING (consumers, their haul routes, the nominal bill with @p reg),
/// refilled on @p w as it stands. `seed_logistics_sources` ends with it.
void lp_seed_read(world& w, lp_seed_report& rep, const recipe_registry* reg = nullptr);

/// BL-1636, carried to the bill: the consumers on a nation's ground with NO HAUL ROUTE on
/// @p w as it stands, ascending - `lp_seed_read`'s `no_route_ids` on a scratch report. A
/// reading only: it writes nothing to the world but the logistics caches.
std::vector<entity_id> lp_no_route_consumers(world& w);

/// Name each consumer in @p rep's `no_route_ids` (the gate read) against the step after
/// which it lost its route and stayed without one: still without after the reserve, opening
/// cut and rail prune (@p after_cut) - and after the kit's cap (@p after_cap) - and at the
/// seeding's end (`no_route_at_seeding`) is the seeding's; and so on back. Fills
/// `no_route_by_*`. The fold (finish_campaign_world) and its harness mirror
/// (harness_params.hpp) both call it.
void lp_attribute_no_route(lp_seed_report& rep, const std::vector<entity_id>& after_cap,
                           const std::vector<entity_id>& after_cut);

/// The reading AT THE FUNDING GATE (BL-1382 economy follow-up, Ben 2026-10-19):
/// a state node the gate will idle at the first tick (`state_gate_would_idle`) neither
/// cuts a bill nor carries a hub route, so the reading is retaken with every state
/// building the gate would idle counted idle - restored afterwards, nothing else
/// written - and `gate_idled_sources` says how many nodes that removed.
void lp_seed_read_at_gate(world& w, const recipe_registry& reg, lp_seed_report& rep);

void print_lp_seed_report(const lp_seed_report& r);
