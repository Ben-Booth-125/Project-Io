#pragma once

// ---------------------------------------------------------------------------
// BL-1868 (MILITARY_STANDING_WANTS) — THE STRATEGIC HEADQUARTERS' MILITARY STOCKPILE
// ---------------------------------------------------------------------------
// MARKETS.md § The one held stock (Ben, 2026-12-18) is the authority. Every nation has ONE
// Strategic Headquarters (SHQ), at its CAPITAL (Ben, 2026-12-19: "let's just do 1 at the
// capital instead"), and one more at its capital on each other world - its base there (Ben,
// 2026-12-21, NR-1452: "Separate SHQs on other worlds' capitals (goods go by rocket)"). Each
// buys military goods off the shelf of the market its site clears against onto a government stockpile,
// toward a per-good TARGET, only while the posted price is under the good's price CAP,
// and faster the further under it: nothing at the cap, the whole gap at a price of
// nothing. The intake is posted demand (a State-channel want), billed at the posted
// price by the clear and paid from the `strategic_reserve` budget line.
//
// IT IS THE ONLY MILITARY SOURCE. A unit's monthly supply, a wounded unit's refit, a
// hire and the campaign gate read and draw this stock, never a shelf. A unit pays the haul from
// the capital (`lp_quote_unit_tile`), so roads and railroads are what make a far army cheap.
// Losing or moving the capital destroys the stock (`sync_shqs`); there is no holding cost.
// Private: another nation reads neither stock nor settings.
//
// DETERMINISM. `world::shqs` is a std::map (ascending site); every walk below is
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
inline constexpr float k_shq_limit_max  = 1.0e7f;
/// `set_army_supply`: the most units it may name, and the `order` that clears the figure.
inline constexpr uint32_t k_shq_supply_units_max = 10000;
inline constexpr uint32_t k_shq_supply_no_cap    = 0xFFFFFFFFu;

/// AN SHQ IS KEYED BY ITS SITE: its nation's capital TILE, or its base's on another world
/// (`offworld_base_capital`). The nation whose capital @p site is while it holds that tile; null otherwise.
entity_id shq_holder(const world& w, entity_id site);
/// The market @p site buys on and is priced by: the one the capital clears against. Null when none.
entity_id shq_site_market(const world& w, entity_id site);
/// @p nation's SHQ site, null with none (no capital it holds, or not yet stood by `sync_shqs`).
entity_id shq_capital_site(const world& w, entity_id nation);

/// The live SHQ at @p site for @p nation, or null when there is none or the record is stale (a
/// capital lost since the last `sync_shqs`: no read or draw may touch it).
const shq_component* shq_of(const world& w, entity_id site, entity_id nation);
shq_component*       shq_of(world& w, entity_id site, entity_id nation);

/// What @p nation's capital SHQ holds of good @p r (0 for a non-military good, or with no SHQ).
float shq_nation_stock(const world& w, entity_id nation, std::size_t r);

/// ONE SHQ PER WORLD (Ben, 2026-12-21, NR-1452): @p nation's SHQ on @p body - its capital's on
/// the capital's world, its base's (`offworld_base_capital`) on another - or null with none.
entity_id shq_site_on(const world& w, entity_id nation, entity_id body);
/// What @p nation's SHQ on @p tile's world holds of good @p r (0 with none there).
float shq_stock_at(const world& w, entity_id nation, entity_id tile, std::size_t r);

/// THE LIFECYCLE (MARKETS.md): one record per nation holding its capital. A record whose nation
/// lost or moved its capital is erased, its stock destroyed; the new capital's opens empty and
/// unset. Returns how many stockpiles were destroyed with any stock in them. Idempotent; called
/// at the top of the economy step and after each military day.
int sync_shqs(world& w);

/// Can @p nation's SHQ serve @p body: it has an SHQ there (`shq_site_on`, NR-1452)?
bool shq_serves_body(const world& w, entity_id nation, entity_id body);

/// @p nation's SHQ on @p tile's world when it holds any @p r, with the haul it bills per unit of
/// haul weight from that SHQ (0 without a cache); empty otherwise. No stock crosses between
/// worlds (NR-1452). With @p any_body - a hire's or refit's kit - the capital's SHQ instead,
/// wherever @p tile is.
struct shq_source
{
    entity_id site       = null_entity;
    float     per_weight = 0.0f;
};
std::vector<shq_source> shq_sources(world& w, lp_route_cache* routes, entity_id nation, entity_id tile,
                                    std::size_t r, bool any_body);

/// DRAW @p qty of military good @p r for @p nation at @p tile off its SHQ (`shq_sources`).
/// Returns what was taken (<= qty). Nothing is paid: the SHQ bought it.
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

/// SUPPLY FOR N UNITS (Ben, 2026-12-19): the forces @p nation has - land units, mustered wings
/// and ships, those `shq_monthly_army_draw` counts.
uint32_t shq_force_units(const world& w, entity_id nation);
/// The units @p nation's purse pays for: what it set (`world::shq_supply_units`), else its
/// forces, at least 1 so a nation with none can still stock a first unit's goods.
uint32_t shq_supply_units(const world& w, entity_id nation);
/// What a month of supply for @p units costs @p nation: its forces' mean monthly draw
/// (`shq_monthly_army_draw`; a full first-row unit's with none) at its capital SHQ's posted prices.
float shq_supply_cost(const world& w, const recipe_registry& reg, entity_id nation, uint32_t units);
/// THE MONTH'S PURSE for @p nation's SHQ: a SEATED nation in play pays for the units it set
/// (`shq_supply_cost`), or, with none set, has no limit but its treasury; a rival, and every
/// nation through the settle, its `strategic_reserve` line's share of @p treasury.
float shq_month_purse(const world& w, const recipe_registry& reg, entity_id nation, float treasury,
                      bool spectating = false);
/// Whether @p nation's SHQ runs on a player's settings: a seat's, in play. They stand while a
/// rival holds a dropped seat (nothing retunes them), so the player returns to them as left.
/// False through the settle, and for the viewpoint anchor of a @p spectating session.
bool shq_player_run(const world& w, entity_id nation, bool spectating);

/// THE INTAKE (MARKETS.md § The one held stock): every SHQ, nations ascending, good by good in
/// `k_shq_buy_order`. Each good's want is the gap to its target x `shq_intake_rate`, at most its
/// monthly limit, posted on its market's book (`report.wants`); what the shelf holds of it is
/// drawn onto the stockpile and billed at the posted price by the clear (`report.purchases`), no
/// more than the purse this tick (`shq_month_purse`) and the treasury (less what the clear
/// already bills it) can pay. Rolls `drawn` into `drawn_last`.
shq_intake_tick run_shq_intake(world& w, const recipe_registry& reg, economy_report& report,
                               bool spectating = false);

/// One unit's part of `shq_monthly_army_draw`, not yet masked to military goods.
std::array<float, resource_count> shq_unit_monthly_draw(const world& w, const recipe_registry& reg,
                                                        const unit_component& u);
/// What @p nation's units draw of each military good in a month at their camp drain: rations,
/// ordnance, refined fuel and their kit's wear (`carried_month_drain` through
/// `carried_stock_goods`), ascending unit id. The basis of the default targets and of the
/// rival's intake.
std::array<float, resource_count> shq_monthly_army_draw(const world& w, const recipe_registry& reg,
                                                        entity_id nation, entity_id body = null_entity);
/// What the SHQ at @p site feeds a month: the whole force for the capital's, the forces on its
/// own world for a base's (NR-1452). Zero for no SHQ there.
std::array<float, resource_count> shq_site_draw(const world& w, const recipe_registry& reg, entity_id site);

/// The default intake at @p site: each good's target is `default_months` of the monthly draw plus
/// the kit reserve, its cap `default_cap_mult` x the market's base price. A rival's, and every
/// nation's through the settle; a player's SHQ opens with none (`shq_clear_settings`).
void shq_default_settings(const world& w, const recipe_registry& reg, entity_id site,
                          const std::array<float, resource_count>& monthly,
                          std::array<float, resource_count>& target, std::array<float, resource_count>& cap);

/// A SEAT OPENS WITH NO SHQ SETTINGS (Ben, 2026-12-19): clears @p nation's targets, caps, limits
/// and purse, its stock untouched. Called where a seat is taken.
void shq_clear_settings(world& w, entity_id nation);

/// THE AUTO BUTTON (Ben, 2026-12-19; `shq_params::auto_*`): what it sets, for each good the army
/// draws - a target, a price cap and a monthly limit. Goods the army does not draw are not named,
/// so a setting the player made for one stands. Pure: the button issues the verbs.
struct shq_auto_setting
{
    resource_type good   = resource_type::food_rations;
    float         target = 0.0f;
    float         cap    = 0.0f;
    float         limit  = 0.0f;
};
std::vector<shq_auto_setting> shq_auto_settings(const world& w, const recipe_registry& reg, entity_id nation,
                                                entity_id site = null_entity);

/// THE ALERT (Ben, 2026-12-19): the goods @p nation's army draws that its SHQ is not set to buy
/// (no target, a cap of 0 or a limit of 0). Empty with no SHQ: nothing could be set.
std::vector<resource_type> shq_unset_goods(const world& w, const recipe_registry& reg, entity_id nation);

/// The rival scorer's factor on its price caps: @p treasury over a year of @p monthly at its
/// capital site's base prices, from 1 / `default_cap_mult` to 1. One rule, read by the scorer
/// (`choose_shq_settings`) and by `shq_feeds`.
float shq_cap_factor(const world& w, const recipe_registry& reg, entity_id nation, float treasury,
                     const std::array<float, resource_count>& monthly);

/// CAN ITS SHQ BUY WHAT AN ARMY EATS? (Ben, 2026-12-18, NR-1446; MILITARY.md § Nation
/// garrisons.) True when a month's rations of @p monthly can be bought in a month by @p nation's
/// SHQ at this moment's posted price and @p treasury, read as `run_shq_intake` reads them: the
/// treasury is the purse (Ben, 2026-12-20), the gap times the rate under the cap a rival
/// would set for that army. Rations alone: the intake buys them before any other good. The shelf
/// is NOT read: a price is the nation's to pay, an empty shelf is the market's shortage. True for
/// an army that eats nothing.
bool shq_feeds(const world& w, const recipe_registry& reg, entity_id nation, float treasury,
               const std::array<float, resource_count>& monthly);

/// GENERATION (NR-1440): stand every SHQ (`sync_shqs`), give it the default settings, and lay
/// down its opening stock - the kit reserve and `opening_months` of its nation's consumables.
/// Returns the nations stocked.
int seed_shq_opening(world& w, const recipe_registry& reg);

/// THE HANDOFF FLOOR (Ben, 2026-12-21; MARKETS.md § The one held stock): at the settle's end
/// each nation's capital stock is raised to `handoff_months` of its army's rations, ordnance
/// and refined fuel, and to the kit reserve; a stock above it is untouched. Returns the
/// nations topped up.
int shq_handoff_floor(world& w, const recipe_registry& reg);

/// Validate a setting as the verb's untrusted input: @p market the site of
/// @p nation's live SHQ; @p r a military good; target and cap finite in [0, max]. True when legal.
bool shq_setting_legal(const world& w, entity_id nation, entity_id market, std::size_t r, float target,
                       float cap);
