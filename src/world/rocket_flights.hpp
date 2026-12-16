#pragma once

#include "components.hpp"
#include "entity.hpp"
#include "rocket_trade.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

struct world;
struct economy_report;
class recipe_registry;

// ---------------------------------------------------------------------------
// Rocket flights (BL-1923): what loads, what launches, and the flight's day.
// docs/economy/TRADE.md § Trade between bodies: rockets (§ What flies, § In
// flight); docs/military/SPACE_FLEETS.md § Space convoys, § Blockade.
// ---------------------------------------------------------------------------
// THE QUOTE (`quote_rocket_trip`) is the whole decision for one pad pair, pure:
// the load, its weight, the boost, the profit, and whether it flies or why not.
// The launch executes the quote it was handed and decides nothing more, so a
// surface that draws the quote draws what the month's pass will do.
//
// THE LOAD, up to the payload by haul weight: the pair's standing orders first,
// ascending id, whatever they lose, each to what is left of its month; then goods
// by margin per unit of weight (ties: the lower good), each bounded by the source
// shelf, the treasury, and the room the far market has (`trade_room`, which counts
// what is already flying there). The mix leaves `base_keep_months` of life support on a
// shelf the nation's own bases eat from (BL-1929). The margin is same-body trade's own reading with
// no haul: `dispatch_market_price` there less `posted_price` here, and on the way
// out it must clear `dispatch_margin()` of the source price as a route's must.
//
// BOOST for the whole trip leaves the source pad at launch: the way out at the
// load's weight and, for a round trip, the way back at a full payload. A mix is
// trimmed to what the bank can lift. AN ORDER'S LOAD IS NOT: it waits for the boost
// it needs, unless the bank can hold no more, so an order never spends a rocket on
// the scraps of the last launch's boost.
//
// THE RULE with no order aboard: the load's profit, plus what the return load would
// earn at today's prices, is at least the boost at its replacement price and the
// wear of a rocket at its price, times (1 + `launch_margin`). Rockets of the pair
// already on their way out take the best return goods first, so the return counted
// is the NEXT payload's worth, never the same goods twice.
//
// THE MONTH (`run_rocket_launches`, the end of the trade pass): every nation
// ascending, every ordered pair of its running pads on different bodies launches while
// the quote flies: first every pair with an order due, then the paying mix. A pad whose
// order waits for boost launches nothing else that month. The cargo is
// bought through `report.purchases` / `report.wants`, as a trade's is.
//
// THE DAY (`run_rocket_day`): see rocket_trade.hpp. A cargo lands as an ARRIVED
// convoy (mode space), which `credit_arrived_convoys` sells at the next clear, with
// the tariff, the Traded-in record and the trade route every delivery has. The
// return load is bought on the spot off the far shelf: the treasury pays now, booked
// as a space charge on the next return (`book_space_charge`).
//
// CONSERVED: a cargo unit leaves one shelf and lands on one market or is destroyed
// with its rocket; a rocket leaves a pad whole and comes back, or lands on a market,
// less its wear.
// ---------------------------------------------------------------------------

/// Why a pad pair's rocket does not fly today. `none` = it flies.
enum class rocket_trip_block : uint8_t
{
    none = 0,
    no_pads,        ///< Not two Launchpads of the nation on two different bodies.
    no_rocketry,    ///< The nation holds no Rocketry.
    unstaffed,      ///< The leaving pad is not running.
    far_unstaffed,  ///< The receiving pad is not running.
    no_market,      ///< A pad stands in no market.
    embargoed,      ///< The far market's nation embargoes the owner.
    blockaded,      ///< Either body is blockaded.
    out_of_range,   ///< The trip's Δv is past one fuelling.
    no_rocket,      ///< The pad holds no whole rocket.
    boost_short,    ///< The pad's boost cannot lift the load.
    nothing_to_carry,
    does_not_pay,   ///< The whole trip earns less than its costs and the margin.
    feeds_base,     ///< All that would pay is what the nation's own bases there live on.
};

/// One reason in a few words, for a surface. "" for `none`.
const char* rocket_trip_block_text(rocket_trip_block b);

/// One load, as the builder chose it.
struct rocket_load
{
    std::vector<rocket_cargo> goods;  ///< In loading order; each good once.
    /// What each standing order got: (order id, units), ascending id.
    std::vector<std::pair<uint32_t, float>> orders;
    float weight       = 0.0f;
    float order_weight = 0.0f; ///< The part of `weight` the orders loaded.
    float cost         = 0.0f; ///< What the goods cost at the source's posted prices.
    float value        = 0.0f; ///< What they fetch at the far market's price today.
    bool  kept_back    = false; ///< A paying good stayed: the nation's own bases there live on it.
    float profit() const { return value - cost; }
};

/// One pad pair's trip, priced (see the header). Pure.
struct rocket_trip_quote
{
    rocket_trip_block block = rocket_trip_block::no_pads;
    bool flies() const { return block == rocket_trip_block::none; }

    entity_id nation = null_entity;
    entity_id from_pad = null_entity, to_pad = null_entity;
    entity_id from_body = null_entity, to_body = null_entity;
    entity_id from_market = null_entity, to_market = null_entity;
    bool      one_way = false;       ///< The receiving pad's setting.

    float dv_out = 0.0f, dv_back = 0.0f; ///< Surface to surface; `dv_back` 0 one way.
    float range  = 0.0f;                 ///< The most Δv one fuelling covers.
    float payload = 0.0f;                ///< The most weight a rocket lifts.

    rocket_load load;
    float boost_out  = 0.0f;         ///< Boost for the way out at `load.weight`.
    float boost_back = 0.0f;         ///< Boost for the way back at a full payload.
    float boost() const { return boost_out + boost_back; }
    float boost_held  = 0.0f;        ///< The leaving pad's bank.
    float boost_price = 0.0f;        ///< One boost's replacement price there.
    float rocket_price = 0.0f;       ///< A rocket's price there.
    float wear         = 0.0f;       ///< The share of it this trip wears out.

    /// What the next return load would earn at today's prices (0 one way).
    float return_profit = 0.0f;

    /// What the trip costs beyond its cargo.
    float trip_cost() const { return boost() * boost_price + wear * rocket_price; }
    /// What the whole trip earns: both loads' profit less the boost and the wear.
    float trip_profit() const { return load.profit() + return_profit - trip_cost(); }
};

/// Every running Launchpad of @p nation, ascending pad id: the pads the month's pass
/// launches between. Its builder allows one a body, but a war can hand over a second.
/// The nation must exist.
std::vector<entity_id> launch_pads_of(const world& w, entity_id nation);

/// BL-1927: what one payload bought at @p far_pad and flown home to @p home_pad would earn at
/// today's prices, whatever @p far_pad's arrivals setting: the return half of a round trip,
/// before its boost. 0 when either is not a Launchpad of the nation's. Pure.
float rocket_return_load_profit(const world& w, const recipe_registry& reg, entity_id nation,
                                entity_id home_pad, entity_id far_pad);

/// Quote the trip from @p from_pad to @p to_pad for @p nation. @p committed is what
/// the nation has already agreed to pay this tick (billed at the clear).
rocket_trip_quote quote_rocket_trip(const world& w, const recipe_registry& reg, entity_id nation,
                                    entity_id from_pad, entity_id to_pad, float committed = 0.0f);

/// What one unit of boost costs to replace at @p pad: the goods the pad's intake turns
/// into it, at the pad's market's posted prices. 0 for a pad in no market.
float rocket_boost_price(const world& w, const recipe_registry& reg, entity_id pad);

/// Launch the trip @p q describes: one whole rocket and the boost off the pad, the cargo
/// off the shelf into @p report's bills and wants, the flight made and under way. The
/// flight's id; 0, with nothing written, when @p q does not fly or the world has moved
/// since it was made. @p io_committed takes the cargo's bill.
uint32_t launch_rocket_trip(world& w, const recipe_registry& reg, economy_report& report,
                            const rocket_trip_quote& q, float* io_committed = nullptr);

/// THE MONTH (see the header). @p committed: each nation's purchases already agreed this
/// trade pass; the launches add theirs. @p launched, when given, takes every quote flown.
/// Returns the rockets launched.
int run_rocket_launches(world& w, const recipe_registry& reg, economy_report& report,
                        std::map<entity_id, float>& committed,
                        std::vector<rocket_trip_quote>* launched = nullptr);

/// The market @p f's cargo is bound for: its target pad's, or null when that pad is gone
/// (and always for a Lander, whose goods found a base).
entity_id rocket_flight_market(const world& w, const rocket_flight& f);

/// Units of good @p r flying to market @p dest, every nation's. `trade_pending` counts it.
float rocket_cargo_bound_for(const world& w, entity_id dest, std::size_t r);

/// BL-1926: the flight days until @p f reaches the surface it is bound for, counted as the
/// flight day counts them: the hop it is on, then every hop of the path left, and the day
/// it leaves a node it stands at. Longer when a blockade or a battle holds it. -1 = no path.
int rocket_flight_days_left(const world& w, const rocket_flight& f);

// ---- BL-1925: what a surface reads of the pads and the flights. All pure. ----

/// @p nation's pads as its rockets use them: every running pad, and on a body with none
/// running the lowest-id pad standing or building there, and any pad a standing order
/// names. Ascending id.
std::vector<entity_id> rocket_trade_pads(const world& w, entity_id nation);

/// What one unit of boost costs at @p pad by method @p method (`boost_method_at`), at the
/// posted prices of the pad's market. 0 for a pad in no market.
float rocket_boost_method_price(const world& w, const recipe_registry& reg, entity_id pad, uint8_t method);

/// The days a rocket takes between the surfaces of @p from and @p to, counted hop by hop as
/// a flight's are; -1 where no path runs.
int32_t rocket_trip_days(const world& w, entity_id from, entity_id to);

/// Why a flight stands where it is instead of flying on.
enum class rocket_flight_wait : uint8_t
{
    none = 0,       ///< It is flying.
    battle,         ///< A hostile force is at its node, and its escort is fighting.
    blockade,       ///< The body it flies to, or its market, is blockaded.
    pad_gone,       ///< Its pad is gone, mothballed or another nation's.
    pad_unstaffed,  ///< Its pad is not running.
    pad_no_market,  ///< Its pad stands in no market.
    no_path,
};
rocket_flight_wait rocket_flight_waiting(const world& w, const rocket_flight& f);

/// One wait in a few words, for a surface. "" for `none`.
const char* rocket_flight_wait_text(rocket_flight_wait r);

/// What one flight day did. Reported, never stored.
struct rocket_day_report
{
    int   landed     = 0; ///< Landings at the far pad.
    int   home       = 0; ///< Round trips that came home.
    int   landers    = 0; ///< Landers that came down.
    int   lost       = 0; ///< Destroyed by a hostile armed unit.
    int   stopped    = 0; ///< Held at a node with an escort, the battle undecided.
    int   battles    = 0; ///< Battles an escorted meeting opened.
    int   waiting    = 0; ///< In low orbit over a body that will not take it today.
    float cargo_lost = 0.0f;
    std::vector<rocket_loss> losses; ///< BL-1925: one row per `lost`, in flight order.
};
