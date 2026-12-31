#pragma once

// BL-1841 (markets found and close) — MARKETS.md § Markets are founded and
// closed, and § Market centres and seeding ("a major nation's capital always
// holds a market, on its own tile, and it never folds or closes").
//
// A market is opened after the carve in two places, and priced the same way in
// both — as the carve priced its own markets (`world::carve_pricing`):
//   * at the finish, on every MAJOR nation's capital tile that holds none
//     (`ensure_major_capital_markets`), priced at the capital premium a living
//     polity's capital carries;
//   * in play, by the `found_market` verb, on a Town-or-larger centre on the
//     actor's own ground.
// A market is closed in play by the `close_market` verb: its shelf stock is
// lost, every trade set to or from it is cancelled, and it is erased with NO
// routing record, so its tiles join the nearest remaining markets by the
// ordinary catchment (`market_for_tile`).
//
// Pure functions of the world they are handed, deterministic: every walk is in
// ascending id order, never in hash-map order.

#include "world.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

/// The premium a capital's market is priced at over the carve's (Ben,
/// 2026-09-24, NR-916: "1.25 is fine, we can tune later"). Shared by the
/// history's capital shells (hard_coded_world.cpp) and a major's capital market
/// opened at the finish, so the two can never drift apart.
inline constexpr float k_capital_market_price_premium = 1.25f;

/// THE CARVE'S ENDEMIC ARITHMETIC, one body for generation and play: good grows
/// at @p sources (grid positions); a market centred at (@p cx, @p cy) prices it
/// at `source_price x (1 + distance_gain x norm)`, norm the wrapped distance to
/// the nearest source over the half-diagonal, capped at 1. An unanchored market
/// (@p anchored false) prices at the midpoint, norm 0.5. @p sources non-empty.
inline float carve_endemic_base_price(float source_price, float distance_gain, int gw, int gh,
                                      const std::vector<std::pair<int, int>>& sources,
                                      bool anchored, int cx, int cy)
{
    const float half_diag = std::sqrt(static_cast<float>((gw / 2) * (gw / 2) + gh * gh));
    float norm = 0.5f;
    if (anchored)
    {
        float best = half_diag;
        for (const auto& [sx, sy] : sources)
        {
            int dc = std::abs(cx - sx);
            if (dc > gw / 2) dc = gw - dc; // the surface wraps
            const int dr = std::abs(cy - sy);
            const float d = std::sqrt(static_cast<float>(dc * dc + dr * dr));
            best = std::min(best, d);
        }
        norm = std::min(1.0f, best / half_diag);
    }
    return source_price * (1.0f + distance_gain * norm);
}

/// Price @p mc (its `body` and `centre_tile` set) as the carve priced its own
/// markets: `world::carve_pricing`'s template base price for every good, then
/// each endemic good with a deposit on the body by distance from where it grows;
/// `price` opens at the base. False, and @p mc untouched, when the world
/// recorded no carve pricing or @p mc stands on another body.
bool price_market_like_carve(const world& w, market_component& mc);

/// Take every retired good (`is_retired_good`; RESOURCES.md § Retired goods) off the market:
/// its base and price go to 0 - the "not traded here" every reader already knows - at every
/// market and in the carve's template, which prices each market founded later. Run when a
/// campaign world is finished and when the app loads a save. Idempotent; each market is
/// written alone, so walk order cannot reach the result.
void unprice_retired_goods(world& w);

/// A save from before rockets were made four times a batch at a quarter of the price (Ben,
/// 2026-12-24) holds the old base: re-based to the new one, posted prices with it. A no-op on
/// a world already on it, so a second load changes nothing.
void reprice_old_rockets(world& w);

/// A save's Bessemer Converters, standing, building or queued, become Steel Mills, which run the
/// converter's recipe (Ben, 2026-12-31). Returns how many.
int convert_retired_converters(world& w, const recipe_registry& reg);

/// A save keeps the base prices of the day it was made. Move every good whose authored price
/// has changed since onto @p authored, each market keeping its own ratio to it (premium, endemic
/// distance, off-world markup) and its price's ratio to base. A no-op on a current save.
void adopt_authored_prices(world& w, const std::array<float, resource_count>& authored);

/// Is @p market a standing market centred on a living MAJOR nation's capital
/// tile? Such a market never folds and never closes.
bool is_major_capital_market(const world& w, entity_id market);

/// Reset every per-body market index (`markets_by_body`'s stamp, the folded
/// index, the routing signature and the catchment raster), so no read can see
/// a market set that has just changed. `fold_market_into` and both verbs call it.
void invalidate_market_indexes(world& w);

/// Open a market centred on @p tile, priced like a carve market
/// (`price_market_like_carve`) and then lifted by @p premium on every good.
/// Every routing record centred on the same tile is dropped: a fold's record
/// on that tile would tie the new centre on every tile and win them all by its
/// lower absorber id, leaving the new market a centre with no catchment. Returns
/// the new market, or null when the tile is not a tile or cannot be priced. The
/// caller has checked everything else.
entity_id open_market_at(world& w, entity_id tile, float premium = 1.0f);

/// What `ensure_major_capital_markets` did.
struct major_capital_markets_report
{
    int majors         = 0; ///< living majors with a capital tile
    int already_held   = 0; ///< ...whose capital tile already held a standing market
    int opened         = 0; ///< ...given one here
    int unpriced       = 0; ///< ...given none: the world recorded no carve pricing
    std::vector<entity_id> opened_ids; ///< the markets opened, ascending major id
};

/// A MAJOR NATION'S CAPITAL ALWAYS HOLDS A MARKET, ON ITS OWN TILE (Ben,
/// 2026-12-06). Majors are decided at the finish (`reconcile_majors`), after the
/// carve and both folds have run, so the guarantee is made here: every living
/// major (ascending id) whose capital tile holds no standing market gets one,
/// priced like a carve market at the capital premium. Idempotent.
major_capital_markets_report ensure_major_capital_markets(world& w);

/// One line on stdout for the report.
void print_major_capital_markets(const major_capital_markets_report& r);

/// The materials a market centre costs to found, bought off the founder's
/// shelves at their posted prices (MARKETS.md: "deliberately expensive in
/// materials ... the cost is the whole constraint").
std::array<float, resource_count> found_market_goods();

/// Every check `found_market` makes but the payment, READ-ONLY, in its order:
/// @p centre is a population centre with a tile (rejected_invalid), on the body
/// the carve priced (rejected_placement), of Town size or larger, scale >= 2
/// (rejected_placement), standing on @p nation's own ground (rejected_placement);
/// no standing market is centred on that tile (rejected_state); the world
/// recorded carve pricing (rejected_state).
corp_command_result found_market_check(const world& w, entity_id nation, entity_id centre);

/// Every check `close_market` makes, READ-ONLY, in its order: @p market is a
/// standing market (rejected_invalid); its centre tile is @p nation's ground
/// (rejected_not_owner — an unanchored market is nobody's); it is not a major's
/// capital market (rejected_state); it is not the last standing market on its
/// body, which would leave the body's tiles routed nowhere (rejected_state); no
/// space convoy names it: a rocket's cargo is down there, waiting for the clear to
/// sell it (rejected_state).
corp_command_result close_market_check(const world& w, entity_id nation, entity_id market);

/// What one `close_market` did.
struct market_close_tally
{
    double stock_lost        = 0.0; ///< Units on the closed shelf, lost.
    int    trades_cancelled  = 0;   ///< Manual trades set to or from it, erased.
    int    convoys_lost      = 0;   ///< Cargo in flight TO it, lost with the shelf.
    int    records_dropped   = 0;   ///< Fold records it had absorbed, dropped.
};

/// Close @p market (the caller passed `close_market_check`). Its shelf stock is
/// LOST; every manual trade from or to it is cancelled (auto trade is chosen
/// afresh each tick and never ranks a market that is gone); cargo in flight to
/// it is lost with the shelf, while cargo already sent FROM it lands where it
/// was bound. The market is erased with NO routing record, and every fold
/// record that named it as the absorber is dropped too, so all of its catchment
/// — its own and what it had absorbed — rejoins the nearest remaining markets
/// by the ordinary catchment. The market indexes are invalidated.
market_close_tally close_market(world& w, entity_id market);
