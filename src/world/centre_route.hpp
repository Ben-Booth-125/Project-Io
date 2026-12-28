#pragma once
// ---------------------------------------------------------------------------
// BL-1842 (road to centre) - THE ROUTE FROM A TILE TO ITS OWNING MARKET CENTRE
// ---------------------------------------------------------------------------
// LOGISTICS.md § Logistic Points, "The owning market: any nation's, nearer by road" and
// "Rail: a hub at each end" (Ben, 2026-12-06). The ROUTING READ the Logistic Point bill
// (BL-1843) consumes; it bills nothing itself.
//
// WHO OWNS A TILE. `market_for_tile` - the catchment attraction (MARKETS.md § Catchment
// is an attraction): one rule picks the market a tile clears in and the one it hauls
// to. Any nation's centre. No road is required to produce.
//
// THE EFFECTIVE DISTANCE. The walk the catchment itself prices, on the same steps at the
// same floats: a ROADED edge costs `edge_traversal_cost` (§ 1: the mean of its two nodes
// times the road factor 1 / (1 + 0.5 tier); river term off, as the catchment has it), and
// any other 4-cardinal step costs the § 3b off-road leg, `k_offroad_leg_per_tile` x the
// ground it lands on. One Dijkstra rooted at the centre, so a tile's all-road distance is
// bit for bit the cost its catchment was decided on. ORIENTATION: every walk is priced
// from its anchor (a centre or a hub) OUTWARD, the catchment's own direction; the off-road
// step reads the ground it lands on, so a walk is directed and this is the one direction.
//
// HUBS. A railway station and a port are hubs (§ 4c; "A port is a hub, as a railway station
// is"): a route may run road -> hub -> rail or sea -> hub -> road, one hub hop. A route takes
// the CHEAPER of the all-road walk and the best hub route by itself (a tie stays on the
// road). Hubs are the ones the convoy router already reads: `body_rail_network`'s stations
// (built, funded, touching track; joined over uncut track) and `body_active_port_tiles`
// (built, open), joined by `intra_body_leg_path`'s sea leg.
//
// THE HUB LEG'S PRICE, IN DISTANCE. The existing convoy pricing (scripts/economy.lua
// `logistics`), turned into land-distance units: a rail step is cost_per_step / land rate
// of a distance unit, a sea leg's path cost sea rate / land rate, and each hub hop adds its
// two handling fees over the land rate as a TRANSFER. `centre_hub_pricing_from` reads the
// live registry; the defaults are the shipped ratios. CALIBRATED BY BL-1843 (LP cost model):
// the bill decides whether the transfer stays in the distance or moves into its loading.
//
// THE CUT (BL-1843 fix round). A field may be built with a CUT SPEC - each road tile's
// summed depot bonus, the cover levels present and the hub hop's factor - and then
// compares routes on the CUT cost (transport x its factor, plus the hub transfers, which
// are never cut) rather than on distance: LOGISTICS.md's "the cheaper bill is the route".
// The weakest link is PER ROUTE: one factor 1 / (1 + c) on a road route's whole length,
// c its least-covered road tile, and factor 1 when it takes any off-road step; a hub
// route's two road sides are each their own route. The search is exact: for every cover
// level c present on the body's road tiles, the shortest walk on road tiles of cover >= c
// (no off-road step) gives D_c, priced D_c / (1 + c); level 0 is the catchment's own walk
// (off-road steps allowed) at factor 1. The cheapest level wins, a tie to the lower level.
// With no cut spec there is one level, 0, at factor 1, and the cut cost IS the distance.
//
// DETERMINISM. A pure function of the tiles, the roads, the centres, the stations and ports
// standing, the pricing and the cut spec. Dijkstra queues order on (cost, tile id, cell);
// hubs are walked ascending by tile; every tie goes to the lower tile id, a level tie to the
// lower level. Nothing here is saved: a derived read. The per-body STEP TABLE is cached
// (`centre_steps_for`, keyed on the catchment's own generation: the roads). A field may be
// REPAIRED from an earlier one of its centre (`build_centre_route_field`, @p prior), which
// saves the walk and changes no bit of the answer.
// Non-const `world&` only for the derived caches it reads through (the raster index, the
// rail network, the sea-leg cache, the step table).

#include "world.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

class recipe_registry;

/// THE STEP TABLE of one body, priced exactly as the catchment's (market_clearing.cpp
/// `attraction_field`): each cell's price into each cardinal neighbour and, slots 4-5,
/// each ROAD DIAGONAL (BL-1862; priced only where a road crosses it) - negative where
/// the catchment skips the step - the neighbour, and whether the step crosses a ROADED
/// edge; plus the body's ROAD CELLS (ascending cell; a road tile is one with any road
/// side) and each cell's index among them (-1 off the road). A function of the tiles and
/// the roads only, so it is cached per body on the catchment generation.
struct centre_step_table
{
    entity_id body = null_entity;
    int gw = 0, gh = 0;
    std::vector<std::array<float, 6>>        price;
    std::vector<std::array<int, 6>>          to;
    std::vector<std::array<std::uint8_t, 6>> roaded;
    std::vector<int> road_cells; ///< ascending cell
    std::vector<int> road_index; ///< cell -> index in road_cells, or -1
};

/// @p body's step table: cached on @p w (`world::lp_route_slot`), rebuilt when the
/// catchment generation moves (a road laid, cut or migrated). Null for an unknown body.
std::shared_ptr<const centre_step_table> centre_steps_for(world& w, entity_id body);

/// What one length of a route is.
enum class centre_leg_kind : std::uint8_t
{
    road     = 1, ///< steps across ROADED edges only; every tile on it is a road tile
    off_road = 2, ///< § 3b steps, no road edge: an uncovered link (factor 1 on the bill)
    rail     = 3, ///< station -> track -> station
    sea      = 4, ///< port -> sea -> port
};

/// The hub legs' prices, in land-distance units (see the header comment).
struct centre_hub_pricing
{
    float rail_per_step = 0.1f;  ///< distance per track step   (0.00066667 / 0.006667)
    float rail_transfer = 8.0f;  ///< distance per rail hop     (2 x 0.026667 / 0.006667)
    float sea_per_cost  = 0.1f;  ///< distance per sea path cost (0.00066667 / 0.006667)
    float port_transfer = 10.0f; ///< distance per sea hop      (2 x 0.033333 / 0.006667)
};

/// The pricing read off @p reg: the same rates the convoy router charges, as ratios to the
/// land rate. A non-positive or non-finite land rate keeps the defaults.
centre_hub_pricing centre_hub_pricing_from(const recipe_registry& reg);

/// One length of a route, in HAUL order (the producing tile first, the centre last).
struct centre_route_leg
{
    centre_leg_kind kind = centre_leg_kind::road;
    /// The tiles this leg crosses, tile side first, both ends included. A road leg's tiles
    /// are all road tiles - the set a bill searches for its least-covered one. A rail leg
    /// is its track, station to station; a sea leg its water, port to port.
    std::vector<entity_id> tiles;
    /// The effective distance this leg contributes, its transfer included. Legs sum to the
    /// route's `distance` within float rounding.
    float distance = 0.0f;
    /// Rail and sea legs: the hub handling share of `distance` (0 on a road or off-road leg).
    float transfer = 0.0f;
    /// Rail and sea legs: the hub tiles, tile side (boarding) then centre side (alighting).
    entity_id hub_from = null_entity;
    entity_id hub_to   = null_entity;
    /// Road legs: the cover level the search walked it at (every tile on it has at least
    /// this bonus). 0 on the catchment's walk, which may cross off-road ground.
    float level = 0.0f;
};

/// A tile's route to a market centre.
struct centre_route
{
    bool      reachable   = false; ///< false: no centre, another body, or a torn grid
    entity_id tile        = null_entity;
    entity_id market      = null_entity; ///< the owning market (`market_for_tile`), or the trade's destination
    entity_id centre_tile = null_entity;
    /// The effective distance the taken route runs (uncut, transfers included).
    float distance      = 0.0f;
    /// The catchment's all-road walk distance (level 0), whichever route was taken.
    float road_distance = 0.0f;
    /// What the route was chosen on: cut transport plus transfers, in distance units
    /// (= `distance` with no cut spec).
    float cut           = 0.0f;
    bool  via_hub       = false;
    centre_leg_kind hub_kind = centre_leg_kind::road; ///< rail or sea when via_hub
    /// The legs in haul order, tile to centre. Empty when the tile is the centre.
    std::vector<centre_route_leg> legs;
};

/// THE CUT SPEC a field is searched under (BL-1843 fix round; see the header comment).
struct centre_route_cut
{
    /// Per road cell (the step table's `road_cells` order): its summed depot bonus.
    /// Empty: no cover anywhere (one level, 0).
    std::vector<float> road_bonus;
    /// The distinct POSITIVE bonuses present in `road_bonus`, ascending.
    std::vector<float> levels;
    /// A hub hop's factor on its haul (the transfer is never cut). Null: 1.
    std::function<float(centre_leg_kind, entity_id hub_from, entity_id hub_to)> hop_factor;
};

/// The whole body read once for one centre: what a caller pricing many tiles to the same
/// centre (the bill, every building of a market) builds once and reads per tile.
struct centre_route_field
{
    entity_id body        = null_entity;
    entity_id centre_tile = null_entity;
    int       gw = 0, gh = 0;
    centre_hub_pricing pricing;
    std::shared_ptr<const centre_step_table> steps;
    /// Level 0 first (always 0), then the cut spec's levels ascending.
    std::vector<float> levels{0.0f};

    /// LEVEL 0, THE CATCHMENT'S WALK (dense over the body): distance from the centre to
    /// each cell, the previous cell toward the centre (-1 at the centre and where
    /// unreached), and whether the step INTO the cell from it crossed a roaded edge.
    std::vector<float>        road;
    std::vector<int>          road_prev;
    std::vector<std::uint8_t> road_via;
    /// LEVELS >= 1 (sparse over the road cells; index k-1 for level k): the road-only
    /// distance from the centre over road tiles of bonus >= the level, and the previous
    /// road index toward the centre.
    std::vector<std::vector<float>> lvl_road;
    std::vector<std::vector<int>>   lvl_road_prev;

    /// One hub hop: boarding at `tile` (the tile-side hub) and alighting at `partner` (the
    /// centre-side hub), whose road route to the centre finishes the route.
    struct hub_entry
    {
        centre_leg_kind kind = centre_leg_kind::rail;
        entity_id tile    = null_entity;
        int       cell    = -1;
        entity_id partner = null_entity;
        int       partner_cell = -1;
        int       partner_level = 0;   ///< the level of the partner's road route to the centre
        float     link     = 0.0f; ///< the hub leg's distance, transfer included
        float     transfer = 0.0f;
        float     seed     = 0.0f; ///< the route's CUT cost at `tile`: partner road cut + hop cut
    };
    std::vector<hub_entry> hubs; ///< ascending (tile, kind); only those with a priced partner

    /// The best hub route, LEVEL 0 (dense): its cut cost at each cell, the previous cell
    /// toward the boarding hub, whether that step was roaded, and which `hubs` entry it
    /// boards at (-1: none).
    std::vector<float>        hub;
    std::vector<int>          hub_prev;
    std::vector<std::uint8_t> hub_via;
    std::vector<int>          hub_seed;
    /// The best hub route at LEVELS >= 1 (sparse over road cells; index k-1): cut cost,
    /// previous road index toward the boarding hub, the `hubs` entry boarded.
    std::vector<std::vector<float>> lvl_hub;
    std::vector<std::vector<int>>   lvl_hub_prev;
    std::vector<std::vector<int>>   lvl_hub_seed;
};

/// Build @p centre_tile's field over its body. Empty (body null) when the tile is unknown.
/// @p refused_hubs (ascending tile ids): station and port tiles the route may NOT use,
/// as boarding or alighting hub - BL-1843's hostile-hub rule (a station or port held by
/// a nation at war with the route's owner), decided by the caller. Empty: every hub.
/// @p cut: the cut spec (null: none - the field compares on distance).
/// @p prior: a field built earlier for the SAME centre, under any roads, hubs, refusals,
/// pricing or cut. The two dense walks are then REPAIRED from it - only the cells a changed
/// step or hub seed can reach are walked again - and the answer is bit for bit the field a
/// full build gives (tools/verify/route_repair_audit). Null, or another centre's: a full build.
centre_route_field build_centre_route_field(world& w, entity_id centre_tile,
                                            const centre_hub_pricing& pricing = {},
                                            const std::vector<entity_id>& refused_hubs = {},
                                            const centre_route_cut* cut = nullptr,
                                            const centre_route_field* prior = nullptr);

/// Which of a field's two routes to read. `best` is the cheaper on the cut cost, a tie to
/// the road.
enum class centre_route_pick : std::uint8_t
{
    best = 0,
    road = 1, ///< the road route only (unreachable where it does not reach)
    hub  = 2, ///< the best hub route only (unreachable with no hub route)
};

/// @p tile's route read off @p f (`market` left null; the caller names it). Unreachable
/// when the tile is not on the field's body. @p uncut_tile_side: the tile's side of the
/// route is uncovered whatever it crosses (a unit's haul, whose off-road leg past @p tile
/// costs that side its cut) - so only level 0 is read there: the shortest walk, which is
/// then the cheapest. The centre side of a hub route keeps its own level.
centre_route centre_route_from_field(world& w, const centre_route_field& f, entity_id tile,
                                     centre_route_pick pick = centre_route_pick::best,
                                     bool uncut_tile_side = false);

/// THE READ: @p tile's route to its OWNING market's centre (`market_for_tile`). Builds the
/// centre's field - a Dijkstra over the body - so a caller asking many tiles of one market
/// should build the field once instead.
centre_route route_to_centre(world& w, entity_id tile, const centre_hub_pricing& pricing = {});

/// A TRADE's route: the same read with @p from_market's centre standing as the producing
/// tile and @p to_market's centre as the market. Unreachable when either is unanchored or
/// the two stand on different bodies (an inter-body trade has no tile route).
centre_route route_between_centres(world& w, entity_id from_market, entity_id to_market,
                                   const centre_hub_pricing& pricing = {});
