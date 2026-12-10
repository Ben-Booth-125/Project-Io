#pragma once

// ---------------------------------------------------------------------------
// site_quote - BL-1536 (quote obtainable). What the Build door and the site finder
// tell the player a building would earn on a tile.
// ---------------------------------------------------------------------------
// `estimate_prospective_profit` alone prices inputs at the posted price with a full
// run, and output at the posted price however much it would add. On a scarce good
// that price is high exactly because nobody is making it, so the figure was a mirage
// (build_payback_census, 2026-11-05: alloys quoted 4,669, earned 615; electronics
// quoted 2,332, earned -6).
//
// This asks the two questions the player would ask:
//   * can the plant get its inputs here, at what cost, and without its own bid taking
//     the price over what a plant pays (`input_obtainable`, the reservation), and
//   * what does the output sell for once this plant adds to the market's supply
//     (`price_target`, the law clearing itself aims at).
//
// Read-only: it writes no world state and the scorer does not call it, so no digest
// moves. `world&` is non-const only because `input_reach`'s memoised haul asks for it.
// ---------------------------------------------------------------------------

#include "building_profit.hpp"
#include "corp_ai.hpp"
#include "input_reach.hpp"
#include "lp_bill.hpp" // BL-1843: the quote subtracts the expected Logistic Point bill

#include <array>
#include <cstdint>

class recipe_registry;
struct economy_report;

/// Built once per evaluation: the producer index and the plants under construction.
struct site_quote_context
{
    input_reach        reach;
    pending_output_map pending;
    lp_route_cache     routes; ///< BL-1843: the bill's route fields, built once per context
};
/// @p report is the last quarter's: a producer that made nothing supplies nothing.
site_quote_context make_site_quote_context(world& w, const recipe_registry& reg, const economy_report* report);

struct site_quote
{
    building_profit profit;                 ///< The figure to show. Upkeep alone when starved.
    bool            starved = false;        ///< An input is not obtainable, so it would not run.
    resource_type   short_of = resource_type::iron_ore; ///< The first input it cannot get, when starved.
    float           price_share = 1.0f;     ///< The output's forecast price over its posted price.
    /// A processing quote's per-input unit cost, as `profit.input_cost` priced it (the
    /// landed cost where obtainable, else the posted price). Zero elsewhere. Read by the
    /// building card's forecast rows (BL-1857), so each row's total sums to the quote.
    std::array<float, resource_count> input_unit{};
};

/// The quote for a hypothetical building of @p type on @p tile, at the tile's
/// Logistic Point cover @p lp_cover. BL-1843: its `profit.haul` is the expected Logistic
/// Point bill - the quoted run's production cargo (outputs and the inputs it takes, each at
/// its haul weight) times the bill per unit of weight on the tile's route to its market
/// centre, the tile's nation as owner (`lp_quote_tile`) - so `net()` is after the haul. A
/// starved plant, or a tile with no haul route, quotes no bill (it would not run).
/// @p self names a building already ordered there, for a harness asking what its site was
/// worth: its own draw and output are taken out.
///
/// @p running names a plant ALREADY PRODUCING there, for the Method lever asking what it
/// would earn on recipe @p recipe_id (Ben, 2026-11-09). @p self must then be its id. The
/// quote takes its real staffing, supply factor and condition, and reads the market with
/// what the plant listed and bid last quarter taken back out, so a recipe's own footprint
/// is added to a market that no longer holds this plant's. Null: a building not yet running.
site_quote quote_site(world& w, const recipe_registry& reg, site_quote_context& cx,
                      entity_id tile, building_type type, resource_type target,
                      std::uint16_t recipe_id, float lp_cover, entity_id self = null_entity,
                      const building_component* running = nullptr);

/// Ask, and keep in @p cx, the Logistic Point bill `quote_site` would ask for a building of
/// @p type / @p target on @p tile - the same (owner, market, tile, rig) route quote. Every
/// lazily built piece behind it (the route cache's cover, the owner's hostile view, the
/// refused hubs, the body's cut and step table, the centre's field, the quote) is built on
/// the calling thread. The site finder's grid calls it on the main thread before its workers
/// fork, so a worker's quote only reads `cx.routes`.
void warm_site_bill(world& w, const recipe_registry& reg, site_quote_context& cx, entity_id tile,
                    building_type type, resource_type target);
