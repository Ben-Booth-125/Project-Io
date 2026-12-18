#pragma once

// ---------------------------------------------------------------------------
// BL-1868 (MILITARY_STANDING_WANTS) — THE STRATEGIC HEADQUARTERS' MILITARY STOCKPILE
// ---------------------------------------------------------------------------
// MARKETS.md § The one held stock (Ben, 2026-12-18) is the authority. A Strategic
// Headquarters (SHQ) stands at every market centre, the nation's whose ground the centre
// is on. It buys military goods off its own market's shelf onto a government stockpile,
// toward a per-good TARGET, only while the posted price is under the good's price CAP,
// and faster the further under it: nothing at the cap, the whole gap at a price of
// nothing. The intake is posted demand (a State-channel want), billed at the posted
// price by the clear and paid from the `strategic_reserve` budget line.
//
// IT IS THE ONLY MILITARY SOURCE. A unit's monthly supply, a wounded unit's refit, a
// hire and the campaign gate read and draw these stocks, never a shelf. Stock never
// moves between SHQs; each draw takes each good from the NEAREST of the nation's own
// SHQs holding it - by the haul the unit pays where a route cache is in hand
// (`lp_quote_unit_market`), else by grid distance on the tile's body - so an army abroad
// is fed from home. Capture of the centre destroys the stock (`sync_shqs`); there is no
// holding cost. Private: another nation reads neither stock nor settings.
//
// DETERMINISM. `world::shqs` is a std::map (ascending market id); every walk below is
// over it or over nations ascending, goods in enum order (the intake: `k_shq_buy_order`). No RNG, no clock.
// ---------------------------------------------------------------------------

#include "components.hpp"
#include "entity.hpp"

#include <array>
#include <cstddef>
#include <iterator>
#include <vector>

struct world;
class recipe_registry;
struct economy_report;
struct lp_route_cache;
struct shq_params;

/// The military goods - the only goods an SHQ holds (MARKETS.md: the kit goods, ordnance,
/// food rations and refined fuel). Enum order.
inline constexpr resource_type k_shq_goods[] = {
    resource_type::refined_fuel, resource_type::food_rations, resource_type::ordnance,
    resource_type::small_arms, resource_type::armoured_vehicles, resource_type::artillery_pieces,
    resource_type::guided_weapons, resource_type::drones, resource_type::airframes,
    resource_type::ship_hulls,
};

/// The order the intake spends the month's line in, over every SHQ of a nation good by good:
/// what an army dies without first, then fuel, ammunition and kit. The same goods as
/// `k_shq_goods`.
inline constexpr resource_type k_shq_buy_order[] = {
    resource_type::food_rations, resource_type::refined_fuel, resource_type::ordnance,
    resource_type::small_arms, resource_type::armoured_vehicles, resource_type::artillery_pieces,
    resource_type::guided_weapons, resource_type::drones, resource_type::airframes,
    resource_type::ship_hulls,
};
static_assert(std::size(k_shq_buy_order) == std::size(k_shq_goods));

/// Is @p r a military good, held and drawn only at an SHQ?
bool shq_good(std::size_t r);
inline bool shq_good(resource_type r) { return shq_good(static_cast<std::size_t>(r)); }

/// Upper bounds a setting may name (the verb's untrusted-input range).
inline constexpr float k_shq_target_max = 1.0e7f;
inline constexpr float k_shq_cap_max    = 1.0e7f;

/// The nation whose ground @p market's centre stands on - its SHQ's holder; null when the
/// market has no centre or no nation holds it.
entity_id shq_holder(const world& w, entity_id market);

/// AN SHQ'S SITE (Ben, 2026-12-18, NR-1445: "Nations with no market centre should use their
/// capital as the SHQ location"). An SHQ is keyed by its SITE: a market id for the SHQ at a
/// market centre, or the capital's TILE id for the SHQ of a nation that holds no market centre.
/// Every "market" parameter of this header names a site. A capital SHQ's holder is the nation
/// whose capital that tile is, while it holds it; it buys on the market its capital clears against.
/// The tile a site stands on: the market's centre, or the capital tile itself. Null when neither.
entity_id shq_site_tile(const world& w, entity_id site);
/// The market a site buys on and is priced by: the market itself, or the market the capital
/// tile clears against. Null when none.
entity_id shq_site_market(const world& w, entity_id site);
/// Is @p site a capital SHQ's (a tile, not a market)?
bool shq_site_is_capital(const world& w, entity_id site);
/// CLOSING (Ben, 2026-12-18, NR-1447): a capital SHQ whose nation now holds a market centre. It
/// stands beside the centre's SHQ and units draw on it, but it buys nothing and takes no
/// setting; `sync_shqs` erases it once it is empty. Derived, never saved.
bool shq_closing(const world& w, entity_id site);
/// @p nation's live sites that buy - every one but a closing capital SHQ - ascending.
std::vector<entity_id> shq_buying_sites_of(const world& w, entity_id nation);
/// @p nation's capital SHQ among its live sites that buy: the one standing on its capital tile, else the
/// one buying on its capital's market, else its lowest site; null with none.
entity_id shq_capital_site(const world& w, entity_id nation);

/// The live SHQ of @p market for @p nation, or null when the market has none, or its record
/// belongs to another holder (a centre captured since the last `sync_shqs`: its stock is
/// already lost, and no read or draw may touch it).
const shq_component* shq_of(const world& w, entity_id market, entity_id nation);
shq_component*       shq_of(world& w, entity_id market, entity_id nation);

/// Every market whose live SHQ is @p nation's, ascending id.
std::vector<entity_id> shq_markets_of(const world& w, entity_id nation);

/// What @p nation holds of good @p r over all its live SHQs (0 for a non-military good).
float shq_nation_stock(const world& w, entity_id nation, std::size_t r);

/// THE LIFECYCLE (MARKETS.md: "a new market centre has one from the day it is founded; a
/// closed one loses it"; "capture destroys it"): one record per market whose centre a
/// nation holds. A record whose holder changed is reset - stock and settings gone, the new
/// holder's opening empty; a record for a closed market, or one whose centre no nation
/// holds, is erased. A capital SHQ whose nation takes a centre is kept, set to buy nothing,
/// until it is drawn empty (`shq_closing`). Returns how many stockpiles were destroyed with any stock in them.
/// Idempotent; called at the top of the economy step, after each military day, and by the
/// verbs that found and close markets.
int sync_shqs(world& w);

/// @p nation's live SHQs holding any @p r, NEAREST FIRST to @p tile, with the haul each
/// would bill per unit of haul weight (0 when ordered without a cache). With @p routes, by
/// `lp_quote_unit_market` - only SHQs on @p tile's body that reach it, ties to the lower
/// market id. Without, by grid distance on @p tile's body (ties lower id), then, when
/// @p any_body, every other body's SHQs ascending id.
struct shq_source
{
    entity_id market     = null_entity;
    float     per_weight = 0.0f;
};
std::vector<shq_source> shq_sources(world& w, lp_route_cache* routes, entity_id nation, entity_id tile,
                                    std::size_t r, bool any_body);

/// DRAW @p qty of military good @p r for @p nation at @p tile off its SHQs, nearest first
/// (`shq_sources`). Returns what was taken (<= qty); each SHQ's `drawn` records its part.
/// Nothing is paid: the SHQ bought it. 0 for a non-military good.
float shq_take(world& w, lp_route_cache* routes, entity_id nation, entity_id tile, std::size_t r, float qty,
               bool any_body);

/// The intake's rate at @p price under @p cap: (cap - price) / cap in [0, 1]; 0 at or over
/// the cap and for a cap of 0; 1 at a price of nothing.
float shq_intake_rate(float price, float cap);

/// One pass's account (a reading, never saved).
struct shq_intake_tick
{
    int   shqs   = 0;     ///< Live SHQs visited.
    float units  = 0.0f;  ///< Goods bought onto stockpiles, all goods.
    float spent  = 0.0f;  ///< Credits, at the posted price.
    /// Food rations only, one count per SHQ short of its target: what bound its intake this
    /// tick - 0 bought the whole want, 1 the purse cut the want, 2 the price at or over the cap,
    /// 3 no purse left, 4 the shelf refused the bid, 5 the shelf held less than the want; 6 of
    /// the no-purse, those whose strategic_reserve line was the lesser (the rest: the treasury).
    /// A reading for harnesses; nothing acts on it.
    std::array<int, 7> ration_bind{};
};

/// THE INTAKE (MARKETS.md § The one held stock): every live SHQ, nations ascending, SHQs
/// good by good in `k_shq_buy_order`, each over its SHQs ascending market id. Each good's want is the gap to its target x
/// `shq_intake_rate`, posted on its market's book (`report.wants`); what the shelf holds of
/// it is drawn onto the stockpile and billed at the posted price by the clear
/// (`report.purchases`), no more than the nation's `strategic_reserve` line share this tick
/// and its treasury (less what the clear already bills it) can pay. Rolls `drawn` into
/// `drawn_last`.
shq_intake_tick run_shq_intake(world& w, const recipe_registry& reg, economy_report& report);

/// One unit's part of `shq_monthly_army_draw`, not yet masked to military goods.
std::array<float, resource_count> shq_unit_monthly_draw(const world& w, const recipe_registry& reg,
                                                        const unit_component& u);
/// What @p nation's units draw of each military good in a month at their camp drain: rations,
/// ordnance, refined fuel and their kit's wear (`carried_month_drain` through
/// `carried_stock_goods`), ascending unit id. The basis of the default targets and of the
/// rival's intake.
std::array<float, resource_count> shq_monthly_army_draw(const world& w, const recipe_registry& reg,
                                                        entity_id nation);

/// The default intake for @p nation's SHQ at @p market, given how many SHQs it has (@p n_shqs)
/// and whether @p market's centre is its capital's catchment: each good's target is
/// `default_months` of the monthly draw split evenly over the SHQs (the capital's adds the kit
/// reserve), its cap `default_cap_mult` x the market's base price.
void shq_default_settings(const world& w, const recipe_registry& reg, entity_id nation, entity_id market,
                          int n_shqs, bool capital, const std::array<float, resource_count>& monthly,
                          std::array<float, resource_count>& target, std::array<float, resource_count>& cap);

/// The rival scorer's factor on its price caps: @p treasury over a year of @p monthly at its
/// capital site's base prices, from 1 / `default_cap_mult` to 1. One rule, read by the scorer
/// (`choose_shq_settings`) and by `shq_feeds`.
float shq_cap_factor(const world& w, const recipe_registry& reg, entity_id nation, float treasury,
                     const std::array<float, resource_count>& monthly);

/// CAN ITS SHQs BUY WHAT AN ARMY EATS? (Ben, 2026-12-18, NR-1446; MILITARY.md § Nation
/// garrisons.) True when a month's rations of @p monthly can be bought in a month by @p nation's
/// SHQs at this moment's posted prices and @p treasury, read as `run_shq_intake` reads them: the
/// strategic_reserve line's share is the purse, each SHQ buys its gap times its rate under the
/// cap a rival would set for that army, site by site. Rations alone: the intake buys them before
/// any other good. The shelf is NOT read: a price is the nation's to pay, an empty shelf is the
/// market's shortage. True for an army that eats nothing. NOT monotone in the army's size with
/// two SHQs or more (a larger army's lower cap can skip a dear SHQ for a cheap one).
bool shq_feeds(const world& w, const recipe_registry& reg, entity_id nation, float treasury,
               const std::array<float, resource_count>& monthly);

/// GENERATION (NR-1440: the opening military reserve opens on the SHQ stockpiles): stand every
/// SHQ (`sync_shqs`), give every nation's SHQs their default settings, and lay down the opening
/// stock - the kit reserve at the capital's SHQ and `opening_months` of each nation's monthly
/// consumables split over its SHQs. Replaces the shelf reserve. Returns the nations stocked.
int seed_shq_opening(world& w, const recipe_registry& reg);

/// Validate a setting as the verb's untrusted input: @p market a market whose live SHQ is
/// @p nation's; @p r a military good; target and cap finite in [0, max]. True when legal.
bool shq_setting_legal(const world& w, entity_id nation, entity_id market, std::size_t r, float target,
                       float cap);
