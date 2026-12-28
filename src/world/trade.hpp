#pragma once

// BL-1266 — TRADE (docs/economy/TRADE.md). Trade is the only way goods move
// between markets (Ben, 2026-10-10): a corporation's Marketplaces and
// Ports make TRADE POINTS each tick; each point moves a good's authored
// CAPACITY in units; a TRADE buys on one market's shelf, pays the haul, and the
// goods land and sell on another's. Manual trades spend the points an owner
// reserves; auto trade spends the rest on the best-margin routes.
//
// The shipment itself — the priced leg and the convoy — is supply_system's
// (`price_trade_leg`, `commit_trade_shipment`); this file decides what ships.

#include "economy_system.hpp" // economy_report: the want/fill registers a trade buys through
#include "logistics.hpp"      // the network: legs, reach, anchor pathing
#include "lp_bill.hpp"        // BL-1843: the haul is the Logistic Point bill
#include "recipe_registry.hpp"
#include "world.hpp"

#include <cstddef>
#include <map>
#include <tuple>
#include <utility>
#include <map>
#include <vector>

struct logistics_nodes; // supply_system.hpp

/// One trade pass's counters (TRADE.md), for the tick summary and the harnesses.
struct trade_tick
{
    int   corps_trading    = 0;    ///< Corporations that made any trade points.
    float points_made      = 0.0f; ///< Every trade point made this tick.
    float points_spent     = 0.0f; ///< Points that moved goods (units sent / capacity).
    int   manual_shipments = 0;    ///< Shipments of manual trades.
    int   auto_shipments   = 0;    ///< Shipments auto trade chose.
    int   refused_no_lp    = 0;    ///< Shipments the passive Logistic Point cap refused outright.
    int   refused_front    = 0;    ///< BL-1505: shipments refused because every lane crosses a warring front.
    int   refused_embargo  = 0;    ///< BL-1418: shipments refused because the destination's nation embargoes the trader.
    float units_shipped    = 0.0f; ///< Units of every good sent within a body.
    int   rocket_launches  = 0;    ///< BL-1923: rockets launched with cargo for another body.
};

/// Is @p t a TRADE building — one that makes trade points (TRADE.md § The
/// Marketplace: the Marketplace, and Ports)?
inline bool is_trade_building(building_type t)
{
    return t == building_type::planetary_marketplace || t == building_type::port;
}

/// The trade points ONE building makes this tick (TRADE.md § The Planetary
/// Marketplace). Zero unless it is a completed, active trade building whose
/// upkeep was met this tick (`economy_report::upkeep_unmet`). A Marketplace
/// makes `trade.marketplace_points` per unit of EFFECTIVE workforce — its
/// staffed rate, as a processor's base_rate is its output per unit of effective
/// workforce: `workforce_assigned x contention x clamp(workforce_target/100,
/// 0, 2)`. A Port (it staffs at zero) makes `trade.port_points` flat.
/// @p contention is the (owner, body) labour scalar this tick (1 if unknown).
float building_trade_points(const recipe_registry& reg, const building_component& b,
                            float contention, bool upkeep_met);

/// BL-1966: the same for a building of @p nation, whose held nodes scale what a MARKETPLACE makes
/// (subject `marketplace_trade_points`; a Port's points are not touched). What the tick sums and
/// the building's card prints.
float building_trade_points(const world& w, const recipe_registry& reg, const building_component& b,
                            entity_id nation, float contention, bool upkeep_met);

/// The trade points @p corp's trade buildings make, PER MARKET (Ben,
/// 2026-10-10, NR-1018: each building makes its points for the market it
/// stands in), ascending market id. With @p report, this tick's labour
/// contention and unmet upkeep apply; null reads every building as staffed at
/// its own assignment with its upkeep met (the scorer's structural estimate).
std::map<entity_id, float> market_trade_points(const world& w, const recipe_registry& reg,
                                               const economy_report* report, entity_id corp);

/// The trade points @p corp's trade buildings make this tick (the sum of
/// `market_trade_points`).
float corp_trade_points(const world& w, const recipe_registry& reg,
                        const economy_report& report, entity_id corp);

/// BL-1402 (TRADE.md § Auto and reserved trade; NATIONS.md § What a nation
/// owns): THE ONE ACCESSOR for an owner's trade reserve — a corporation's
/// `trade_reserve` or a nation's — so every reader and writer (the trade pass,
/// the verbs, the surfaces) agrees which field an owner keeps. Null (const
/// overload: 0) for an id that is neither. A nation's verb (`apply_state_command`)
/// writes through the non-const overload.
float* trade_reserve_of(world& w, entity_id owner);
float  trade_reserve_of(const world& w, entity_id owner);

/// BL-1402: the same accessor for the trade points an owner MADE on its last
/// trade pass (`run_trades` writes it for every economic owner).
float* trade_points_of(world& w, entity_id owner);
float  trade_points_of(const world& w, entity_id owner);

/// The markets @p corp TRADES FROM: every market whose catchment holds one of
/// its completed, active trade buildings, ascending id (Ben, 2026-10-10,
/// NR-1018). Its trades — auto and manual — leave from these; they reach any
/// market a leg reaches from the source's centre (`rank_trade_routes`).
/// BL-1402: @p corp is any owner — a corporation or a nation (`assets_of`).
std::vector<entity_id> corp_trade_markets(const world& w, entity_id corp);

/// Is @p t a well-formed manual trade in @p w as it stands — a live owner
/// (corporation or, BL-1402, nation), two distinct existing markets ON ONE BODY (between
/// bodies goods move by rocket: TRADE.md § Trade between bodies), a good trade carries
/// (capacity > 0, not a grid good), finite points > 0, and a source market
/// the owner trades from (`corp_trade_markets`; NR-1018)? The command seam refuses a trade
/// this rejects; the save loader, which has no registry, checks the owner,
/// the markets, the points and the per-owner cap, and the trade pass re-checks
/// this every tick (a trade it rejects ships nothing).
bool trade_is_valid(const world& w, const recipe_registry& reg, const standing_trade& t);

/// The same-body haul memo one ranking pass keeps (cost is linear in quantity,
/// so a one-unit leg prices every quantity): per (source, destination) market,
/// corporation- and good-independent. NaN = no route. Callers hold one per pass
/// and hand it to every `rank_trade_routes` call in that pass.
///
/// BL-1843: the figure memoised is the Logistic Point bill per unit of HAUL WEIGHT on the
/// centre-to-centre route (`lp_quote_trade`); `trade_haul_per_unit` multiplies it by the
/// good's haul weight. The convoy route still decides only whether the pair is viable.
struct trade_haul_memo
{
    std::map<std::pair<entity_id, entity_id>, float> intra;
    /// BL-1505: the same for a trader at war, whose lanes are its own: (party, source, dest).
    std::map<std::tuple<entity_id, entity_id, entity_id>, float> at_war;
    /// BL-1843: the bill's route cache for the pass (fields per centre, depot cover) - the
    /// tick's SHARED cache (`lp_tick_routes`, BL-1843 fix round), taken at first use and
    /// held for the pass. Read it through `trade_lp_routes`.
    std::shared_ptr<lp_route_cache> lp_routes;
};

/// @p memo's route cache: the tick's shared one (`lp_tick_routes`), taken at first use.
lp_route_cache& trade_lp_routes(world& w, const recipe_registry& reg, trade_haul_memo& memo);

/// One route auto trade (and the scorer's trade candidate) can rank: good @p r
/// from market @p a to market @p b.
struct trade_route_offer
{
    float       score;  ///< Margin per POINT: `margin_per_unit x capacity(r)`.
    entity_id   a;
    entity_id   b;
    std::size_t r;
    float       landed; ///< Source price + haul per unit (the cost a unit lands at).
    float       margin_per_unit; ///< `price_B - price_A - haul per unit`.
};

/// Do the two markets stand on different bodies? Goods cross between bodies by rocket
/// (rocket_flights.hpp), never by a trade. False when either is unknown.
bool trade_crosses_bodies(const world& w, entity_id from_market, entity_id to_market);

/// The haul per unit of good @p ri from @p a to @p b for @p corp: the
/// corporation-independent market leg (memoised in @p memo). NaN when not viable, and
/// always between bodies (BL-1923: rockets carry that, rocket_flights.hpp).
float trade_haul_per_unit(world& w, const recipe_registry& reg, const logistics_nodes& nodes,
                          trade_haul_memo& memo, entity_id corp, entity_id a, entity_id b,
                          std::size_t ri);

/// THE ROUTE RANKING auto trade spends by (TRADE.md § Auto and reserved trade),
/// shared with the scorer's trade candidate (AI_OPPONENT.md § 11, "a rival may
/// set its own trades") so there is one estimate, not two. Fills @p out with
/// every route from a market in @p sources to ANY market OF ITS BODY (reach runs from
/// market centre to market centre; the leg decides viability — NR-1018) that
/// earns more than `dispatch_margin()` of its
/// source price — the source shelf holds the good under the fair-price
/// ceiling, `(price_B - price_A - haul) > margin x price_A` — best margin per
/// point first (ties: source, destination, good, ascending). Reads public
/// prices and the network's haul only. Writes nothing but logistics caches and
/// @p memo. Deterministic: sorted walks.
void rank_trade_routes(world& w, const recipe_registry& reg, const logistics_nodes& nodes,
                       trade_haul_memo& memo, entity_id corp,
                       const std::vector<entity_id>& sources, std::vector<trade_route_offer>& out,
                       std::vector<std::tuple<entity_id, entity_id, std::size_t>>* no_route_at_war = nullptr);

/// THE TRADE PASS, once per economy tick, after `run_economy_step` (its
/// production has landed and its draws are made) and before `clear_markets`
/// (which bills the trades' purchases and prices their wants). For every
/// economic owner (`economic_owner_ids`: corporations and state-industry
/// nations, BL-1402), ascending id:
///   1. its trade points this tick, PER MARKET (`market_trade_points`), their
///      sum stored through `trade_points_of`;
///   2. its MANUAL trades (`world::trades`, placement order) spend up to its
///      one reserve (`trade_reserve_of`, clamped to the points made), each out of
///      the points of the market it leaves: each ships up to
///      `points x capacity(R)` — bought, hauled, landed — margin or no margin;
///   3. the reserve manual trades left unspent is held back from every market
///      in proportion to what it has left; AUTO spends the rest, each market's
///      points on routes leaving it, best margin per point first,
///      `(price_B - price_A - haul per unit) x capacity(R)`, to any market a
///      leg reaches (ties: source, destination,
///      good, ascending), each route sized to what B can absorb above the
///      landed cost (`trade_room`) and what A's shelf holds, until the points
///      run out or no route earns more than `dispatch_margin()` of its source
///      price.
///   4. THE ROCKETS (BL-1923, rocket_flights.hpp `run_rocket_launches`): trade between
///      bodies, after every nation's same-body trade and out of what its treasury has left.
/// The player's shipments are recorded for the Trade-flow lens
/// (`world::player_trade_flow`). Deterministic: sorted walks only.
///
/// BL-1352: the retired per-anchor Logistic Point pool this pass used to be handed
/// is gone (logistics.hpp says why), and nothing here drew it. BL-1361 revives a
/// shipment's draw, by cargo quantity, against the NATION's pool.
trade_tick run_trades(world& w, const recipe_registry& reg, economy_report& report);
