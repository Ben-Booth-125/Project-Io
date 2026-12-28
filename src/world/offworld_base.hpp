#pragma once

#include "components.hpp" // resource_type
#include "entity.hpp"
#include "rocket_trade.hpp" // rocket_flight: a Lander in flight

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string_view>
#include <vector>

struct world;
class recipe_registry;

// ---------------------------------------------------------------------------
// Off-world bases (BL-1601) and the Lander that founds them (BL-1924) —
// docs/politics/NATIONS.md § Off-world bases; docs/military/SPACE_FLEETS.md § Space
// convoys; docs/ui/DISCOVERY.md § Mapping, then prospecting;
// docs/generation/PROVINCES.md; docs/economy/POPULATION.md.
// ---------------------------------------------------------------------------
// A BASE IS A CAPITAL ON ANOTHER BODY, and a LANDER founds it. A Lander is a MISSION:
// one `rocket_flight` of kind lander (rocket_trade.hpp), not a trade, not a space unit.
//
// THE QUOTE (`quote_lander`, pure) prices one mission from a Launchpad to a tile:
// every cost, what is held of each, and the one reason it is refused.
// THE VERB (`launch_lander`) executes that quote, or writes nothing. Refused unless
//   - the nation holds `base_founding` (space_tech_keys.hpp), and its bases plus its
//     Landers in flight are fewer than its base limit (BL-1817);
//   - the tile is free land on a gridded body other than the star and the home worlds,
//     MAPPED and in a FULLY PROSPECTED province no nation holds (the ground
//     `offworld_base_candidates` lists), with no other Lander of the nation bound there;
//   - the pad is the nation's, running, on another body, and that body is not
//     blockaded for it; and the path's Δv, one way, is inside the rocket's range;
//   - the goods stand on the pad's market shelf: a Launchpad's own construction
//     basket and the starter goods (`offworld_base_params::starter`); the pad holds a
//     whole rocket and the boost (`rocket_leg_boost` at `lander_weight`); the treasury
//     holds the goods at the posted price and the Launchpad's flat build credits; and
//     a centre of the nation on the pad's body can spare the colonists.
//
// COLONISTS are counted in thousands of heads, as a centre's population is.
// `lander_colonists` is how many a mission carries: the heads whose labour
// (`centre_labour_units`) covers a Launchpad's staffing. They leave the most populous
// of the nation's centres on the pad's body, which keeps at least a thousand.
//
// THE LANDING (`land_rocket_lander`, rocket_trade.hpp; the flight day calls it when the
// flight reaches the body's surface). On the chosen tile, or, when that ground was taken
// on the way, at the site of the nearest province that still qualifies; with none the
// flight is lost with all aboard. Then:
//   1. A body with no provinces is PARTITIONED (`partition_body_if_unpartitioned`).
//      Prospecting partitions such a body first, so this is the guard.
//   2. The base CLAIMS ITS PROVINCE: every unowned tile of it becomes the nation's
//      (`world::set_tile_nation`, the nation's tile list and deposit profile as
//      `cede_provinces` moves them), and the nation holds the province.
//   3. A POPULATION CENTRE is founded on the tile with every colonist aboard
//      (scale 1, the tile's habitability), named after its body.
//   4. The body's MARKET: `maybe_spawn_market` founds one centred on the tile when
//      the body has none; a body that has one already routes the base to it.
//   5. A Track on the base's tile, and a `world::offworld_bases` record keyed by the
//      centre.
//   6. The starter goods go on that market's shelf, and the LAUNCHPAD stands, complete
//      and staffed, at Round trip only: through the ordinary build door, on the base's
//      tile or the nearest tile of the province that door admits. A nation already
//      holding a pad on that body may stand no second (SPACE_ASSETS.md § Launching), so
//      its parts go on the shelf instead.
// From then on nothing about the base is special: the nation builds on its own
// ground there, its market clears, its logistics route — the ordinary systems.
//
// LIFE SUPPORT (`run_offworld_base_quarter`, the nation step, once a quarter).
// Each base, ascending centre id, needs `water_per_k` water and `food_per_k`
// food rations per thousand people, scaled by the habitability its tile falls
// short of 1 — a body that gives full habitability needs nothing. Bought whole
// off the base's own market (the shelf its tile routes to) at the posted price
// under the fair-price ceiling, paid from its owner's treasury. A base that
// cannot buy the whole lot SHRINKS by `shrink_share` of its people (at least one
// thousand) and counts an unfed quarter; at none it is razed (the razed
// settlement tier: no labour, no demand). A FED base reads habitability 1 where
// the economy aggregates its body's habitability (the labour cap, workforce
// efficiency and the growth gate, economy_system.cpp): life support is what makes
// up the shortfall, which is what it is for. An unfed one reads its tile's. The
// province a fed base stands in reads its ground at full habitability for its
// building ceiling too (province.cpp `measure_province_sustain`), else an airless
// base province sustains the one-building floor.
// OXYGEN has no good of its own: it is folded into water (electrolysis, as the
// propellant chain folds it), so the lot is water and food rations (STAND-IN).
//
// DETERMINISM: std::map stores walked ascending; integer head counts; the lot
// is float arithmetic over static inputs. No RNG, no clock.
//
// SAVED: world::offworld_bases — the BL-1601 trailing section (world_save.hpp), hashed
// when non-empty; a Lander in flight is a `world::rocket_flights` row (v122). Streams
// older than v122 also hold colonists aboard units, and Hauler and Lander designs, units
// and raise orders: `retire_carrier_hulls` converts them on load.
// ---------------------------------------------------------------------------

/// One base: the centre it is keyed by names its tile, the tile its body and its
/// owner. SERIALISED (BL-1601).
struct offworld_base
{
    int32_t founded_tick   = 0; ///< The econ tick it was founded at.
    int32_t unfed_quarters = 0; ///< Consecutive econ ticks (months since BL-1642) its life support went unbought.
    /// BL-1642: the shrink CARRIED between unfed months, in milli-heads, [0, 1000). Each
    /// unfed month adds its share of the people (at least a third of a head, the quarter
    /// tick's one-head floor spread over its three months); a whole head leaves when the
    /// carry reaches 1000. Feeding does not clear it, so no pattern of fed and unfed
    /// months dodges the calendar rate. SERIALISED from world v95.
    int32_t loss_carry_milli = 0;
};

/// BL-1642: the carry's bound (exclusive), and the least a month adds to it.
inline constexpr int32_t k_offworld_loss_carry_max   = 1000;
inline constexpr int32_t k_offworld_loss_floor_milli = 334; // a third of a head: 3 months >= 1 head

/// One good a Lander carries.
struct lander_good
{
    resource_type resource = resource_type::water;
    float         qty      = 0.0f;
};

/// The dials. First cut, in-band; not a Lua key yet.
struct offworld_base_params
{
    /// BL-1924: the fewest colonists (thousands) a Lander carries; `lander_colonists`
    /// raises it to what staffs a Launchpad.
    int32_t       min_colonists = 1;
    /// BL-1924: the starter goods, beside the Launchpad's parts. Water and rations are
    /// six months of life support for ten thousand colonists on an airless body (a third
    /// of a unit per thousand a month); the machinery and propellant are the base's first
    /// upkeep and its pad's first boost.
    std::array<lander_good, 4> starter{{
        { resource_type::water,        20.0f },
        { resource_type::food_rations, 20.0f },
        { resource_type::machinery,    10.0f },
        { resource_type::propellant,   10.0f },
    }};
    /// BL-1924: the weight a Lander moves beside the rocket's own. A figure of its own,
    /// above a cargo rocket's payload (`rocket_params::payload`): that payload is what a
    /// rocket lifts and still brings itself home with, and a Lander never comes home. It
    /// covers the goods, the colonists and the descent stage, and is paid for in boost.
    float         lander_weight = 100.0f;
    float         water_per_k   = 1.0f / 3.0f;            ///< Water per thousand a tick (a month; a quarter 1.0, BL-1642) at habitability 0.
    float         food_per_k    = 1.0f / 3.0f;            ///< Food rations per thousand a tick (a month; a quarter 1.0) at habitability 0.
    float         shrink_share  = 0.0914397f;             ///< Of its people a base loses an unfed tick: 1 - 0.75^(1/3), the quarter's 0.25 a month (BL-1642).
    float         reservation_mult = 0.0f;                ///< The fair-price ceiling (0 = buy what the shelf holds).
    /// BL-1817 (BASE_LIMIT_BY_TECH; Ben, 2026-12-03): the off-world bases a nation may
    /// hold IN ALL before any node raises it. Each held node carrying the
    /// `offworld_base_limit` modifier (op add) adds its value (+1).
    int32_t       base_limit_start = 2;
};

enum class offworld_base_result : uint8_t
{
    ok = 0,
    rejected_invalid,        ///< Unknown tile, the star, no grid, water, or the home body.
    rejected_unknown_nation,
    rejected_tech_locked,    ///< `base_founding` is not held, or the body is not the home world's moon.
    rejected_unmapped,       ///< The nation has not mapped the tile.
    rejected_claimed,        ///< The tile or its province is held, or a centre or building stands on it.
    rejected_no_colonists,   ///< RETIRED with the landed colonists (BL-1924); never returned.
    rejected_no_kit,         ///< RETIRED with the base kit; never returned.
    rejected_unknown_unit,   ///< RETIRED with `embark_colonists`, as the four below marked so.
    rejected_not_owner,      ///< RETIRED.
    rejected_not_lander,     ///< RETIRED.
    rejected_wrong_node,     ///< RETIRED.
    rejected_no_pad,         ///< The pad is not a running Launchpad of the nation's.
    rejected_no_berths,      ///< RETIRED.
    rejected_no_people,      ///< No centre of the nation on the pad's body can spare the colonists.
    // BL-1798, appended so no earlier value moves:
    rejected_unprospected,   ///< The tile's province is not fully prospected by the nation.
    // BL-1817, appended:
    rejected_base_limit,     ///< Bases held and Landers in flight already reach `offworld_base_limit`.
    // BL-1924 (the Lander mission), appended:
    rejected_retired,        ///< `found_base` / `embark_colonists`: retired verbs, always refused.
    rejected_in_flight,      ///< A Lander of the nation is already flying to that province.
    rejected_same_body,      ///< The pad stands on the body the tile is on.
    rejected_blockaded,      ///< The pad's body is blockaded for the nation.
    rejected_no_route,       ///< No path from the pad's surface to the tile's.
    rejected_range,          ///< The path's Δv, one way, is past the rocket's range.
    rejected_no_market,      ///< The pad routes to no market to buy from.
    rejected_goods_short,    ///< The shelf cannot fill every good whole at a fair price.
    rejected_no_rocket,      ///< The pad holds no whole rocket.
    rejected_boost_short,    ///< The pad holds too little boost.
    rejected_treasury,       ///< The treasury cannot pay the credits.
};

/// What a founding did.
struct offworld_base_op
{
    offworld_base_result result = offworld_base_result::rejected_invalid;
    entity_id centre      = null_entity;
    entity_id market      = null_entity; ///< The market the base routes to.
    bool      new_market  = false;       ///< The founding spawned it.
    bool      partitioned = false;       ///< The body had no provinces and was partitioned.
    uint32_t  province    = 0;           ///< The province claimed.
    int32_t   colonists   = 0;           ///< Heads (thousands) landed.
    int32_t   tiles_claimed = 0;
    bool      road_laid   = false;       ///< A Track was laid on the base tile.
};

/// BL-1797 (moon base siting): one CANDIDATE SITE per province of @p body a founding
/// by @p nation could take (NATIONS.md § Off-world bases: "only fully prospected
/// provinces are candidates") - the province fully prospected by @p nation and held
/// by no nation, with at least one free land tile (nobody's, no centre or building
/// on it). Its site is the most habitable such tile, ties to the lower row, then
/// column. Ascending province id. Empty on the home body, the star, or a body the
/// nation has prospected nothing of. A pure read: the Lander's landing, the Planetary
/// canvas's candidate draw and the Space ledger's Prospecting view all ask it.
struct offworld_base_site
{
    uint32_t  province = 0;
    entity_id tile     = null_entity;
    int       col = 0, row = 0;
    float     hab = 0.0f;
};
std::vector<offworld_base_site> offworld_base_candidates(const world& w, entity_id nation, entity_id body);

/// Is @p body a moon of @p nation's home world? Off-World Bases opens those alone; every
/// other body waits for a later age (Ben, 2026-12-28; NATIONS.md § Off-world bases).
bool offworld_base_home_moon(const world& w, entity_id nation, entity_id body);

/// Is it one, and does @p nation hold `base_founding`? A base already standing, or a
/// Lander in flight, is unaffected.
bool offworld_base_body_open(const world& w, entity_id nation, entity_id body);

/// BL-1817 (NATIONS.md § Off-world bases): the bases @p nation holds in all - every
/// `world::offworld_bases` record whose tile @p nation owns and whose centre is not
/// razed (a razed base frees its place; a captured one counts for its captor).
int offworld_base_count(const world& w, entity_id nation);

/// BL-1817: how many bases @p nation may hold in all - `p.base_limit_start`, plus each
/// held node's `offworld_base_limit` modifier (`nation_scalar`, op add). Never below 0.
int offworld_base_limit(const world& w, entity_id nation, const offworld_base_params& p = {});

/// BL-1817: may @p nation launch one more Lander - are its bases and its Landers in
/// flight together below its limit? The verb refuses with `rejected_base_limit` otherwise.
bool offworld_base_under_limit(const world& w, entity_id nation, const offworld_base_params& p = {});

/// BL-1924: the colonists (thousands) one Lander carries: the fewest heads whose labour
/// covers a Launchpad's staffing (economy_system.hpp's `centre_labour_units` against
/// construction.hpp's `construction_initial_workforce`), at least `p.min_colonists`.
int32_t lander_colonists(const offworld_base_params& p = {});

/// BL-1924: the Landers of @p nation in flight. Each holds a place under its base limit.
int landers_in_flight(const world& w, entity_id nation);

/// One good of a Lander's lot, as the quote reads the pad's shelf.
struct lander_quote_good
{
    resource_type resource = resource_type::water;
    float need  = 0.0f;
    float held  = 0.0f;   ///< On the shelf now.
    float price = 0.0f;   ///< Posted there.
    bool  ok    = false;  ///< The shelf fills it whole, under the fair-price ceiling.
};

/// BL-1924: a Lander mission, priced (see the header). Every figure that can be read is
/// filled whatever `result` says, so a surface can show the costs beside the refusal.
struct lander_quote
{
    offworld_base_result result = offworld_base_result::rejected_invalid;
    entity_id nation = null_entity, pad = null_entity, tile = null_entity;
    entity_id from_body = null_entity, to_body = null_entity;
    uint32_t  province = 0;
    entity_id market   = null_entity;         ///< The shelf the goods come off.
    std::vector<lander_quote_good> goods;     ///< Ascending resource: the Launchpad's parts and the starter goods, summed.
    float     goods_credits = 0.0f;           ///< The goods at the posted price.
    float     pad_credits   = 0.0f;           ///< The Launchpad's flat build credits.
    float     credits       = 0.0f;           ///< The two together: what the treasury pays.
    float     treasury      = 0.0f;
    float     rockets_held  = 0.0f;           ///< On the pad; one is needed.
    float     boost = 0.0f, boost_held = 0.0f;
    float     dv = 0.0f, range = 0.0f;        ///< The path one way, and the rocket's range.
    float     days = 0.0f;                    ///< The path's travel days.
    int32_t   colonists = 0;                  ///< Thousands.
    entity_id colonist_centre = null_entity;  ///< The centre they leave.
    int       bases = 0, in_flight = 0, base_limit = 0;
    bool      stands_pad = false;             ///< False: the nation holds a pad there already, so the parts land as goods.
    bool ok() const { return result == offworld_base_result::ok; }
};
lander_quote quote_lander(const world& w, const recipe_registry& reg, entity_id nation, entity_id pad,
                          entity_id tile, const offworld_base_params& p = {});

/// What a launch did.
struct lander_launch
{
    lander_quote quote;      ///< `quote.result` is the verb's.
    uint32_t     flight = 0; ///< The `world::rocket_flights` id; 0 when refused.
};

/// BL-1924, THE LAUNCH VERB: execute `quote_lander`, or write nothing. The flight stands
/// at its body's surface node with `hop_days` 0; the flight day moves it.
lander_launch launch_lander(world& w, const recipe_registry& reg, entity_id nation, entity_id pad,
                            entity_id tile, const offworld_base_params& p = {});

/// Found a base of @p nation on @p tile with @p colonists thousand people: steps 1 to 5 of
/// the landing (see the header), the part of it that is only the base. NOT A VERB: it takes
/// nothing from anybody, and the colonists are the caller's to have moved. Refused whole,
/// nothing written: a count below 1, an unknown nation, or ground that does not qualify.
offworld_base_op found_offworld_base(world& w, const recipe_registry& reg, entity_id nation, entity_id tile,
                                     int32_t colonists);

/// BL-1924, THE OLD STREAM'S CONVERSION (world_save.cpp, streams older than v122): the
/// Hauler and Lander hulls are retired. @p colonists (unit id -> thousands aboard) go back
/// to their nation's most populous home centre; the crews of those hulls, flying or under
/// construction, rejoin the astronaut pool (the save's reader has already set their cargo
/// down); their designs, labels, units and raise orders are dropped.
void retire_carrier_hulls(world& w, const std::map<entity_id, int32_t>& colonists);

/// The base's owner (its tile's nation), body and tile; null for an unknown centre.
entity_id offworld_base_tile(const world& w, entity_id centre);

/// Is @p centre a base whose life support was bought last quarter (it has people
/// and no unfed quarter)? A base just founded reads fed until its first quarter.
bool offworld_base_fed(const world& w, entity_id centre);

/// The nation's CAPITAL ON @p body when its own capital stands elsewhere: the tile
/// of its base there (the lowest base centre id whose tile the nation holds), else
/// null. NATIONS.md § Off-world bases: "the base is ... the nation's capital on that
/// body". Read where "the capital" anchors a body's logistics: the Logistic Point
/// chain's anchor (logistic_points.cpp `chain_anchor`) and the capital's free source
/// (state_industry.cpp `capital_free_source`). No base, null.
entity_id offworld_base_capital(const world& w, entity_id nation, entity_id body);

/// The habitability the economy reads for @p centre: a fed base's life support makes
/// up what its body falls short of, so it reads 1; every other centre its own @p own.
/// The two body aggregates (the labour cap and the growth/efficiency mean,
/// economy_system.cpp) read it. No base, no change.
float offworld_base_habitability(const world& w, entity_id centre, float own);

/// What one quarter did — reported, never stored.
struct offworld_base_quarter_report
{
    int   fed = 0, unfed = 0, razed = 0;
    int   heads_lost = 0;   ///< Thousands.
    float water_bought = 0.0f, food_bought = 0.0f, spent = 0.0f;
};

/// BL-1929: the life support @p centre needs this month - the water and the food rations, every
/// other good 0; nothing for an unknown or razed base, or on ground that gives full habitability.
/// Pure; the month below buys exactly this lot.
std::array<float, resource_count> offworld_base_life_support(const world& w, entity_id centre,
                                                             const offworld_base_params& p = {});

/// BL-1929: what the bases fed off @p market need a month: @p nation's, or every nation's for
/// null. Pure.
std::array<float, resource_count> offworld_life_support_at(const world& w, entity_id nation, entity_id market,
                                                           const offworld_base_params& p = {});

/// THE QUARTER (see the header). Empty stores do nothing at all.
void run_offworld_base_quarter(world& w, const offworld_base_params& p,
                               offworld_base_quarter_report* out = nullptr);

/// Ceilings the save reader holds the stream to.
inline constexpr std::size_t k_offworld_bases_max    = 1u << 16;
inline constexpr int32_t     k_offworld_unfed_max    = 1 << 20;
inline constexpr int32_t     k_space_colonists_max   = 1 << 16; ///< `embark_colonists`' field range.
