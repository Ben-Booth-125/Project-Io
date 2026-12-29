#pragma once

#include "components.hpp" // resource_type
#include "entity.hpp"
#include "orbital_node.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

struct world;
class recipe_registry;
struct recipe;

// ---------------------------------------------------------------------------
// Rockets: trade between bodies (BL-1920) - docs/economy/TRADE.md § Trade between
// bodies: rockets; docs/economy/SPACE_ASSETS.md § Boost.
// ---------------------------------------------------------------------------
// A ROCKET IS A GOOD (`resource_type::rockets`). A Launchpad stores whole and part
// rockets (`building_component::rockets`), and every launch needs a whole one there.
// Cargo between two pads of one nation flies as a `rocket_flight`, which stands at
// each orbital node of its path in turn.
//
// THIS FILE holds the shared types, the dials and the pure readings every rocket
// system shares: what a nation's rockets can do, what a leg costs, and taking a
// rocket off a pad. The flights' launching and their day, the pads' buying, and the
// Lander mission live with their own systems and read these.
//
// SAVED: the pads' rocket fields, `world::rocket_orders` and `world::rocket_flights`
// (world_save.hpp's v122 block). Hashed when any is held.
// ---------------------------------------------------------------------------

enum class rocket_flight_kind : uint8_t
{
    trade  = 0, ///< Cargo from a pad to a pad.
    lander = 1, ///< The mission that founds a base (NATIONS.md § Off-world bases).
};

enum class rocket_flight_phase : uint8_t
{
    outbound  = 0,
    returning = 1, ///< A round trip on its way home.
};

/// One good aboard. Goods aboard are bought and paid for; they sell where they land.
struct rocket_cargo
{
    resource_type resource   = resource_type::iron_ore;
    float         qty        = 0.0f;
    entity_id     src_market = null_entity; ///< Where it was bought.
    float         cost       = 0.0f;        ///< What it cost there, in credits, in all.
};

/// One rocket on its way. SERIALISED (v122).
struct rocket_flight
{
    entity_id           nation = null_entity;
    rocket_flight_kind  kind   = rocket_flight_kind::trade;
    rocket_flight_phase phase  = rocket_flight_phase::outbound;
    /// Fixed at launch from the receiving pad's setting: it carries no boost home and
    /// joins that pad's market as a good. Always true for a Lander.
    bool                one_way = false;
    entity_id           from_pad  = null_entity; ///< The pad it left. May since be gone.
    entity_id           to_pad    = null_entity; ///< The pad it flies to, or the station (`to_station`); null for a Lander.
    entity_id           from_body = null_entity;
    entity_id           to_body   = null_entity;
    /// The node it stands at, or left while `hop_days > 0`.
    orbital_node        node{};
    /// The node it is flying to while `hop_days > 0`; otherwise equal to `node`.
    orbital_node        next{};
    int32_t             hop_days = 0;
    std::vector<rocket_cargo> cargo;
    /// A Lander's payload beyond its goods: colonists (thousands) and the landing tile.
    int32_t             colonists = 0;
    entity_id           tile      = null_entity;
    /// Ben, 2026-12-28 (TRADE.md § Stations). SERIALISED (v128). `to_pad` is a station, whose
    /// Dock takes the cargo; the way back is to `from_pad`.
    bool                to_station = false;
    /// The station it refuels at on the way, both ways; null for a flight with no stop.
    entity_id           relay      = null_entity;
    bool                relayed    = false; ///< It has passed `relay` on this phase.
};

/// Does @p f carry a station field off its default (the v128 section writes only such)?
inline bool rocket_flight_has_station(const rocket_flight& f)
{
    return f.to_station || f.relayed || f.relay != null_entity;
}

/// BL-1925: one rocket destroyed on its way, as the flight day reports it. A report row,
/// NEVER SAVED and read by no simulation step: a surface says what was lost and where.
struct rocket_loss
{
    entity_id           nation    = null_entity;
    rocket_flight_kind  kind      = rocket_flight_kind::trade;
    rocket_flight_phase phase     = rocket_flight_phase::outbound;
    entity_id           from_body = null_entity;
    entity_id           to_body   = null_entity;
    orbital_node        node{};           ///< Where it was met.
    float               cargo = 0.0f;     ///< Units aboard, all goods.
    int32_t             colonists = 0;    ///< Thousands aboard (a Lander).
};

/// Ben, 2026-12-29 (TRADE.md § Unloading): what rockets have landed for one nation at one
/// market and not yet put on its shelf, keyed (nation, market, good). SERIALISED (v128).
struct rocket_hold
{
    float     left      = 0.0f; ///< Units still to come out, > 0.
    float     per_month = 0.0f; ///< The least that comes out a month, > 0.
    entity_id src_market = null_entity; ///< Where the newest load came from; null once its first part is out.
};

/// Months a landed load takes to reach the shelf, when the shelf does not need it sooner.
inline constexpr int k_rocket_unload_months = 6;

/// A nation's standing order: good, pad to pad, units a month. SERIALISED (v122).
struct rocket_order
{
    uint32_t      id       = 0; ///< The map's key; from `world::next_rocket_id`.
    entity_id     nation   = null_entity;
    entity_id     from_pad = null_entity;
    entity_id     to_pad   = null_entity; ///< A pad, or a station of the nation's.
    resource_type resource = resource_type::iron_ore;
    float         qty      = 0.0f; ///< Units a month, > 0.
    /// Units of it flown since the last monthly pass began (rocket_flights.hpp), so the
    /// leaving pad's own rockets and the ones coming home share one month's quantity.
    float         sent     = 0.0f;
};

/// The dials. First cut, in-band; not a Lua key (as the sibling space dials).
struct rocket_params
{
    float payload   = 40.0f; ///< The most haul weight one rocket lifts.
    float dry       = 10.0f; ///< The rocket's own weight, moved on every leg.
    float range_dv  = 48.0f; ///< The most Δv one fuelling covers: out, or out and back.
    float wear      = 0.25f; ///< The share of a rocket one flight wears out.
    /// Boost per Δv unit per unit of weight moved.
    float boost_per_dv_weight = 0.002f; // was 0.02 (Ben, 2026-12-28: a launch costs a tenth)
    float pad_storage = 10.0f; ///< The most rockets a pad stores (Ben, 2026-12-25; was 4).
    float pad_buys_per_month = 1.0f; ///< The most rockets a pad buys in a month (Ben, 2026-12-25).
    /// A trip must earn this share over its costs to launch on its own.
    float launch_margin = 0.1f;
    /// BL-1929: the months of life support the paying mix leaves on a shelf that feeds the
    /// nation's own off-world bases. A standing order may still take it.
    float base_keep_months = 12.0f;
};

/// What @p nation's rockets can do: the dials with its held technology folded in.
struct rocket_stats
{
    float payload   = 0.0f;
    float range_dv  = 0.0f;
    float wear      = 0.0f; ///< In [0, 1].
    float boost_per_dv_weight = 0.0f;
};
rocket_stats rocket_stats_of(const world& w, entity_id nation, const rocket_params& p);

/// The haul weight of @p qty units of good @p r (lp_bill.hpp's one table); 0 = never cargo.
float rocket_cargo_weight(std::size_t r, float qty);

/// Boost for one leg of @p dv moving @p cargo_weight and the rocket itself.
/// +infinity on a non-finite or negative input (a leg no pad can pay). Pure.
float rocket_leg_boost(const rocket_params& p, const rocket_stats& s, double dv, float cargo_weight);

/// May @p b hold rockets and launch: a completed, running, staffed Launchpad.
bool rocket_pad_running(const building_component& b);

/// Does @p b hold any rocket field off its default (the save and the hash write only such)?
inline bool rocket_pad_fields_set(const building_component& b)
{
    return b.rockets != 0.0f || b.one_way_arrivals || b.boost_method != 0;
}

/// BL-1922: the rockets @p b still has room for; 0 when it is not a running pad.
float rocket_pad_room(const building_component& b, const rocket_params& p);

/// The most of that room @p b may buy this month (`pad_buys_per_month`).
float rocket_pad_want(const building_component& b, const rocket_params& p);

/// Does @p pad hold a whole rocket?
bool rocket_pad_has_rocket(const world& w, entity_id pad);

/// Take one whole rocket off @p pad. False, nothing written, when it holds none.
bool rocket_pad_take(world& w, entity_id pad);

enum class rocket_order_result : uint8_t
{
    ok = 0,
    rejected_invalid,  ///< A non-finite or non-positive quantity, or a good that never flies.
    rejected_pad,      ///< Not a Launchpad and, on another body, a second or a station anywhere.
    rejected_limit,    ///< `k_rocket_orders_per_nation` are held.
    rejected_unknown,  ///< clear: no such order of the nation's.
};

/// The body @p pad stands on when it is a Launchpad of @p nation, built or building; else null.
entity_id rocket_pad_body(const world& w, entity_id nation, entity_id pad);

/// THE PLAYER'S STANDING ORDER (TRADE.md § What flies): @p qty units of @p r a month from
/// @p from to @p to. A second order for the same good and pair replaces the first.
rocket_order_result set_rocket_order(world& w, entity_id nation, entity_id from, entity_id to,
                                     resource_type r, float qty);
rocket_order_result clear_rocket_order(world& w, entity_id nation, uint32_t id);

/// The receiving pad's setting (TRADE.md § The receiving pad's setting). False when the pad
/// is not the nation's.
bool set_pad_arrivals(world& w, entity_id nation, entity_id pad, bool one_way);

/// THE FLIGHT DAY, once a world day after the space units' own (`run_space_day`): every
/// flight, ascending id, moves on, is met, waits, or lands (rocket_flights.cpp; TRADE.md
/// § In flight). A Lander that reaches its body is handed to `land_rocket_lander`.
/// @p out: what the day did (rocket_flights.hpp).
struct rocket_day_report;
void run_rocket_day(world& w, const recipe_registry& reg, rocket_day_report* out = nullptr);

/// A Lander flight has come down at `f.to_body`: found its base there (offworld_base.cpp;
/// NATIONS.md § Off-world bases). The flight day erases the flight after this returns.
void land_rocket_lander(world& w, const recipe_registry& reg, const rocket_flight& f);

/// How a Lander's flight ended (BL-1926).
enum class lander_fate : uint8_t
{
    landed = 0, ///< It founded its base.
    shot_down,  ///< A hostile armed unit destroyed it on the way.
    no_ground,  ///< It came down and no province there qualified any more.
};

/// One Lander's end, for the player's notice: `world::lander_reports`. LANDERS ONLY;
/// a cargo rocket's loss is not this row. Never saved, never hashed, read by no rule.
struct lander_report
{
    uint32_t    flight    = 0;           ///< The `world::rocket_flights` id it flew under.
    lander_fate fate      = lander_fate::landed;
    entity_id   nation    = null_entity;
    entity_id   body      = null_entity; ///< Where it was bound.
    entity_id   tile      = null_entity; ///< landed: the base's tile.
    entity_id   centre    = null_entity; ///< landed: the base's centre.
    bool        diverted  = false;       ///< landed: not on the tile it was sent to.
    int32_t     colonists = 0;           ///< Thousands aboard.
};

/// Append @p r to `w.lander_reports`, the oldest dropped past `k_lander_reports_max`.
void note_lander_report(world& w, const lander_report& r);
inline constexpr std::size_t k_lander_reports_max = 64;

/// Ceilings the save reader holds the stream to.
inline constexpr float       k_pad_rockets_max     = 1000.0f;
inline constexpr uint8_t     k_boost_method_max    = 15;
inline constexpr std::size_t k_rocket_flights_max  = 1u << 20;
inline constexpr std::size_t k_rocket_orders_max   = 1u << 16;
/// The most standing orders one nation may hold.
inline constexpr std::size_t k_rocket_orders_per_nation = 64;
inline constexpr float       k_rocket_qty_max      = 1.0e9f;
inline constexpr int32_t     k_rocket_hop_days_max = 100000;
inline constexpr int32_t     k_rocket_colonists_max = 1000000;
