#pragma once

#include "components.hpp"
#include "entity.hpp"
#include "orbital_node.hpp"

#include <cstddef>

struct world;
class recipe_registry;

// ---------------------------------------------------------------------------
// The orbital market, and a station's Dock as a rocket's stop
// (SPACE_ASSETS.md § The orbital market, § The Dock; TRADE.md § Stations; Ben,
// 2026-12-28).
// ---------------------------------------------------------------------------
// ONE SMALL MARKET A BODY, shared by every nation with a station there. It opens
// with the body's first station and closes with its last. It trades five goods.
// It is NOT in `world::markets`: that map is the ground's, and a hundred readers
// scan it for catchments, people and shelves. `world::orbital_markets` is keyed by
// the BODY's id, which no ground market shares, so one id names either
// (`trade_market_at`).
//
// THE PRICE FOLLOWS THE SHELF: `k_orbital_cover_months` of what is bought there a
// month, in stock, sells at the base price; an empty shelf climbs to the band's top
// and a glut falls to its floor. Demand is eased over months, since a rocket buys
// in lumps.
//
// MONEY. A sale in orbit is paid at the NEXT clear, with the nation's other trade
// sales (`world::orbital_sales`). A purchase is paid now and booked as a space charge.
//
// THE DOCK passes `station_dock_limit` of haul weight a month, by the station's size
// (`world::station_dock_used`, zeroed as each month's launches begin).
// ---------------------------------------------------------------------------

/// The goods an orbital market trades, in `resource_type` order of listing.
inline constexpr resource_type k_orbital_goods[] = {
    resource_type::orbital_crystals, resource_type::silicon, resource_type::propellant,
    resource_type::food_rations, resource_type::water,
};
inline constexpr std::size_t k_orbital_good_count = sizeof(k_orbital_goods) / sizeof(k_orbital_goods[0]);

/// Months of use in stock at which a good sells at its base price.
inline constexpr float k_orbital_cover_months = 6.0f;
/// How fast the monthly use follows the month's buying.
inline constexpr float k_orbital_use_ease = 1.0f / 6.0f;

bool orbital_good(std::size_t r);

/// The market @p id names: a ground market, or the orbital market of body @p id. Null when neither.
const market_component* trade_market_at(const world& w, entity_id id);
market_component*       trade_market_at(world& w, entity_id id);

/// Units of @p r the orbital market of @p body can take before its price falls to
/// @p landed_cost and the trade margin. What is already flying there is not counted out.
float orbital_absorbable(const world& w, const recipe_registry& reg, entity_id body, std::size_t r,
                         float landed_cost);

/// Buy @p qty whole off the orbital market of @p body for @p nation, under the fair-price
/// ceiling. The credits paid, or negative when refused. The want is noted either way, so an
/// empty shelf's price climbs. A negative answer with no market there notes nothing.
float orbital_buy(world& w, entity_id nation, entity_id body, resource_type good, float qty,
                  float reservation_mult);

/// Sell @p qty onto the orbital market of @p body: its value at the posted price, owed to
/// @p nation at the next clear. 0 when the good is not traded there.
float orbital_sell(world& w, entity_id nation, entity_id body, resource_type good, float qty);

/// THE MONTH, before the stations' own month: markets open and close with the stations, and
/// each good's price moves toward its target.
void run_orbital_markets(world& w, const recipe_registry& reg);

// ---- The Dock ---------------------------------------------------------------

/// Haul weight a station of @p level passes a month: 40, 120, 240.
inline constexpr float station_dock_limit(int level) { return level <= 0 ? 40.0f : level == 1 ? 120.0f : 240.0f; }

/// Has @p station a Dock that works today?
bool station_dock_working(const world& w, entity_id station);

/// The weight @p station may still pass this month; 0 without a working Dock.
float station_dock_left(const world& w, entity_id station);

/// Count @p weight through @p station's Dock.
void station_dock_pass(world& w, entity_id station, float weight);

/// Is @p id a station of @p nation?
bool is_station_of(const world& w, entity_id nation, entity_id id);

/// The body of one end of a rocket's trip: a Launchpad's ground, or a station's node. Null
/// when @p id is neither of @p nation's.
entity_id rocket_end_body(const world& w, entity_id nation, entity_id id);
