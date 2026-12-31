// BL-1868 (MILITARY_STANDING_WANTS) — the Strategic Headquarters' military stockpile.
// shq.hpp is the contract; MARKETS.md § The one held stock is the authority.

#include "shq.hpp"

#include "carried_supplies.hpp"
#include "economy_system.hpp"
#include "lp_bill.hpp"
#include "market_clearing.hpp"
#include "offworld_base.hpp" // NR-1452: a base is the nation's capital on its world
#include "nation_budget.hpp"
#include "recipe_registry.hpp"
#include "shq_params.hpp"
#include "unit_roster.hpp" // row_establishment: the stand-in unit of a nation with no force
#include "world.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace {

constexpr std::array<bool, resource_count> make_shq_mask()
{
    std::array<bool, resource_count> m{};
    for (const resource_type r : k_shq_goods)
        m[static_cast<std::size_t>(r)] = true;
    return m;
}
constexpr std::array<bool, resource_count> k_shq_mask = make_shq_mask();

bool any_stock(const shq_component& s)
{
    for (const float q : s.stock)
        if (q > 0.0f)
            return true;
    return false;
}

/// The nation's `strategic_reserve` share this tick - nation_budget.cpp's own arithmetic,
/// as network_upkeep.cpp and space_programme.cpp read it, so the line spends what the pass
/// would have granted it. 0 with no budget recorded.
float strategic_reserve_share(const world& w, entity_id nation, float treasury)
{
    const auto bit = w.nation_budgets.find(nation);
    if (bit == w.nation_budgets.end())
        return 0.0f;
    const nation_budget& bud = bit->second;
    const float reserve   = std::clamp(bud.reserve_fraction, 0.0f, 1.0f);
    const float spendable = budget_tick_spendable(treasury, reserve);
    float weight_total = 0.0f;
    for (std::size_t i = 0; i < priority_count; ++i)
        if (std::isfinite(bud.weights[i]) && bud.weights[i] > 0.0f)
            weight_total += bud.weights[i];
    const std::size_t li = static_cast<std::size_t>(budget_priority::strategic_reserve);
    const float weight = (std::isfinite(bud.weights[li]) && bud.weights[li] > 0.0f) ? bud.weights[li] : 0.0f;
    if (!(spendable > 0.0f) || !(weight_total > 0.0f))
        return 0.0f;
    return (spendable * weight) / weight_total;
}

entity_id body_of(const world& w, entity_id tile)
{
    const auto t = w.tiles.find(tile);
    return t != w.tiles.end() ? t->second.body : null_entity;
}

} // namespace

bool shq_good(std::size_t r)
{
    return r < resource_count && k_shq_mask[r];
}

entity_id shq_site_market(const world& w, entity_id site)
{
    return w.tiles.find(site) != w.tiles.end() ? market_for_tile(w, site) : null_entity;
}

entity_id shq_capital_site(const world& w, entity_id nation)
{
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end())
        return null_entity;
    const entity_id cap = nit->second.capital_tile;
    return shq_of(w, cap, nation) != nullptr ? cap : null_entity;
}

entity_id shq_holder(const world& w, entity_id site)
{
    const auto n = w.tile_to_nation.find(site);
    if (site == null_entity || n == w.tile_to_nation.end())
        return null_entity;
    const auto nit = w.nations.find(n->second);
    if (nit == w.nations.end() || nit->second.ended)
        return null_entity;
    if (nit->second.capital_tile == site)
        return n->second;
    // ITS CAPITAL ON ANOTHER WORLD (Ben, 2026-12-21, NR-1452): its base there.
    const entity_id body = body_of(w, site);
    if (body != null_entity && body != body_of(w, nit->second.capital_tile)
        && offworld_base_capital(w, n->second, body) == site)
        return n->second;
    return null_entity;
}

const shq_component* shq_of(const world& w, entity_id market, entity_id nation)
{
    if (nation == null_entity)
        return nullptr;
    const auto it = w.shqs.find(market);
    if (it == w.shqs.end() || it->second.nation != nation || shq_holder(w, market) != nation)
        return nullptr;
    return &it->second;
}

shq_component* shq_of(world& w, entity_id market, entity_id nation)
{
    return const_cast<shq_component*>(shq_of(static_cast<const world&>(w), market, nation));
}

float shq_nation_stock(const world& w, entity_id nation, std::size_t r)
{
    const entity_id site = shq_good(r) ? shq_capital_site(w, nation) : null_entity;
    return site != null_entity ? std::max(0.0f, w.shqs.at(site).stock[r]) : 0.0f;
}

entity_id shq_site_on(const world& w, entity_id nation, entity_id body)
{
    if (body == null_entity)
        return null_entity;
    const entity_id cap = shq_capital_site(w, nation);
    if (cap != null_entity && body_of(w, cap) == body)
        return cap;
    const entity_id base = offworld_base_capital(w, nation, body);
    return base != null_entity && shq_of(w, base, nation) != nullptr ? base : null_entity;
}

float shq_stock_at(const world& w, entity_id nation, entity_id tile, std::size_t r)
{
    const entity_id site = shq_good(r) ? shq_site_on(w, nation, body_of(w, tile)) : null_entity;
    return site != null_entity ? std::max(0.0f, w.shqs.at(site).stock[r]) : 0.0f;
}

int sync_shqs(world& w)
{
    int destroyed = 0;
    // A capital lost or moved destroys the stock there (MARKETS.md); nothing moves with it.
    for (auto it = w.shqs.begin(); it != w.shqs.end();)
    {
        if (shq_holder(w, it->first) == it->second.nation && it->second.nation != null_entity)
        {
            ++it;
            continue;
        }
        destroyed += any_stock(it->second) ? 1 : 0;
        it = w.shqs.erase(it);
    }
    std::vector<entity_id> nids;
    for (const auto& [nid, nc] : w.nations)
        nids.push_back(nid);
    std::sort(nids.begin(), nids.end());
    for (const entity_id nid : nids)
    {
        const entity_id cap = w.nations.at(nid).capital_tile;
        if (shq_holder(w, cap) != nid || w.shqs.find(cap) != w.shqs.end())
            continue;
        shq_component s;
        s.nation = nid;
        w.shqs.emplace(cap, s);
    }
    // One more at each base that is its nation's capital on another world (NR-1452).
    for (const auto& [cid, b] : w.offworld_bases) // ascending centre id
    {
        const entity_id tile = offworld_base_tile(w, cid);
        const entity_id nid  = shq_holder(w, tile);
        if (nid == null_entity || w.shqs.find(tile) != w.shqs.end())
            continue;
        shq_component s;
        s.nation = nid;
        w.shqs.emplace(tile, s);
    }
    return destroyed;
}

bool shq_serves_body(const world& w, entity_id nation, entity_id body)
{
    return shq_site_on(w, nation, body) != null_entity;
}

std::vector<shq_source> shq_sources(world& w, lp_route_cache* routes, entity_id nation, entity_id tile,
                                    std::size_t r, bool any_body)
{
    // A unit's supply comes off its own world's SHQ (NR-1452); a hire's or refit's kit (@p any_body)
    // comes off the capital's, as the recruits who carry it come from the whole nation.
    const entity_id site = !shq_good(r) ? null_entity
                         : any_body     ? shq_capital_site(w, nation)
                                        : shq_site_on(w, nation, body_of(w, tile));
    if (site == null_entity || !(w.shqs.at(site).stock[r] > 0.0f))
        return {};
    if (routes == nullptr)
        return {{site, 0.0f}};
    // The unit pays the haul from its own world's SHQ (Ben, 2026-12-21, NR-1452).
    const lp_haul_quote q = lp_quote_unit_tile(w, *routes, nation, tile, site);
    if (!q.reachable || !std::isfinite(q.per_weight))
        return {};
    return {{site, q.per_weight}};
}

float shq_take(world& w, lp_route_cache* routes, entity_id nation, entity_id tile, std::size_t r, float qty,
               bool any_body)
{
    if (!shq_good(r) || !(qty > 0.0f) || !std::isfinite(qty))
        return 0.0f;
    float taken = 0.0f;
    for (const shq_source& src : shq_sources(w, routes, nation, tile, r, any_body))
    {
        if (!(qty - taken > 0.0f))
            break;
        shq_component& s = w.shqs.at(src.site);
        const float t = std::min(qty - taken, std::max(0.0f, s.stock[r]));
        if (!(t > 0.0f))
            continue;
        s.stock[r] -= t;
        if (s.stock[r] < 0.0f)
            s.stock[r] = 0.0f;
        s.drawn[r] += t;
        taken += t;
    }
    return taken;
}

float shq_intake_rate(float price, float cap)
{
    if (!(cap > 0.0f) || !std::isfinite(cap) || !std::isfinite(price))
        return 0.0f;
    if (!(price < cap))
        return 0.0f;
    if (!(price > 0.0f))
        return 1.0f;
    return std::clamp((cap - price) / cap, 0.0f, 1.0f);
}

uint32_t shq_force_units(const world& w, entity_id nation)
{
    uint32_t n = 0;
    for (const auto& [uid, u] : w.units) // a count: order-free
        n += (u.owner == nation && u.count > 0) ? 1u : 0u;
    for (const auto& [wid, wg] : w.wings)
        n += (wg.owner == nation && wg.muster_days <= 0) ? 1u : 0u;
    for (const auto& [sid, s] : w.ships)
        n += (s.owner == nation && s.muster_days <= 0) ? 1u : 0u;
    return n;
}

uint32_t shq_supply_units(const world& w, entity_id nation)
{
    const auto it = w.shq_supply_units.find(nation);
    return it != w.shq_supply_units.end() ? it->second : std::max(1u, shq_force_units(w, nation));
}

float shq_supply_cost(const world& w, const recipe_registry& reg, entity_id nation, uint32_t units)
{
    const auto mit = w.markets.find(shq_site_market(w, shq_capital_site(w, nation)));
    if (units == 0 || mit == w.markets.end())
        return 0.0f;
    uint32_t forces = shq_force_units(w, nation);
    std::array<float, resource_count> draw{};
    if (forces > 0)
        draw = shq_monthly_army_draw(w, reg, nation);
    else
    {
        unit_component u{}; // no force to take a mean of: one full unit of the first roster row
        u.owner = nation;
        u.count = row_establishment(0);
        u.establishment = u.count;
        draw   = shq_unit_monthly_draw(w, reg, u);
        forces = 1;
    }
    float cost = 0.0f;
    for (const resource_type rt : k_shq_goods)
    {
        const std::size_t r = static_cast<std::size_t>(rt);
        if (mit->second.base_price[r] > 0.0f) // unpriced == unbuyable
            cost += draw[r] * posted_price(mit->second, r);
    }
    cost = cost * static_cast<float>(units) / static_cast<float>(forces);
    return std::isfinite(cost) ? std::max(0.0f, cost) : 0.0f;
}

bool shq_player_run(const world& w, entity_id nation, bool spectating)
{
    return !spectating && !w.settle_build_gate && holds_seat(w, nation);
}

float shq_month_purse(const world& w, const recipe_registry& reg, entity_id nation, float treasury, bool spectating)
{
    if (shq_player_run(w, nation, spectating))
    {
        const auto it = w.shq_supply_units.find(nation);
        return it != w.shq_supply_units.end() ? shq_supply_cost(w, reg, nation, it->second)
                                              : std::numeric_limits<float>::infinity();
    }
    return strategic_reserve_share(w, nation, treasury);
}

shq_intake_tick run_shq_intake(world& w, const recipe_registry& reg, economy_report& report, bool spectating)
{
    shq_intake_tick out;
    sync_shqs(w);
    if (w.shqs.empty())
        return out;
    const float res_mult = reg.price_band().reservation_mult;

    // Each nation's SHQs - its capital's and one on each other world it holds a base on (Ben,
    // 2026-12-21, NR-1452) - ascending site, nations ascending.
    std::map<entity_id, std::vector<entity_id>> by_nation;
    for (const auto& [site, s] : w.shqs) // ascending site
        by_nation[s.nation].push_back(site);

    for (const auto& [n, sites] : by_nation)
    {
        const auto nit = w.nations.find(n);
        if (nit == w.nations.end())
            continue;
        const float treasury = nit->second.treasury;
        // Held goods wait; a funded building does not (cold review, 2026-12-18): the intake
        // spends only what the tick's funded buildings have not committed, as the rocket bid does.
        // The settle's surplus cap (`purse_room_of`) is not read here (NR-1449, a call taken): it
        // is there to stop BUILDING on the opening chest, and an army's supply is a running cost,
        // so the chest pays for it through the settle too, less the garrison wage falling due. Under that cap a minor with no surplus bought nothing for
        // the whole settle, and opened on an empty SHQ it could have paid to fill.
        float uncommitted = purse_room_ungated_of(w, n);
        if (const auto wage = w.settle_wage.find(n); w.settle_build_gate && wage != w.settle_wage.end())
            uncommitted = std::max(0.0f, uncommitted - wage->second);
        // What the clear already bills this nation this tick, at the posted price (the pad
        // intake's reading): the intake spends only what is left.
        float committed = 0.0f;
        for (auto it = report.purchases.lower_bound(std::make_pair(n, entity_id{0}));
             it != report.purchases.end() && it->first.first == n; ++it)
        {
            const auto pm = w.markets.find(it->first.second);
            if (pm == w.markets.end())
                continue;
            for (std::size_t r = 0; r < resource_count; ++r)
                if (it->second[r] > 0.0f)
                    committed += it->second[r] * posted_price(pm->second, r);
        }
        const float line = shq_month_purse(w, reg, n, treasury, spectating);
        const bool  played = shq_player_run(w, n, spectating);
        // Each SHQ readied for the month: an SHQ stood unset takes the defaults for the units on
        // its own world - but a seat's, in play, waits for its player (Ben, 2026-12-19: no
        // default; the alert and Auto answer it).
        std::vector<std::pair<entity_id, entity_id>> live; // (site, the market it buys on)
        for (const entity_id site : sites)
        {
            shq_component& s = w.shqs.at(site);
            if (!s.settled && !played)
            {
                shq_default_settings(w, reg, site, shq_site_draw(w, reg, site), s.target, s.cap);
                s.settled = true;
            }
            s.drawn_last = s.drawn;
            s.drawn.fill(0.0f);
            s.intake.fill(0.0f);
            const entity_id buy_at = shq_site_market(w, site); // the market its capital clears against
            if (w.markets.find(buy_at) == w.markets.end())
                continue;
            live.emplace_back(site, buy_at);
            ++out.shqs;
        }
        // THE EXPECTED CONSCRIPTS (Ben, 2026-12-29; MILITARY.md § Conscripts): a seat's capital holds
        // their goods over its own targets, for each good its player has it buy at all.
        const entity_id capital = shq_capital_site(w, n);
        const std::array<float, resource_count> levy =
            played ? conscript_reserve_goods(w, reg, n) : std::array<float, resource_count>{};
        float spent = 0.0f;
        // FOOD FIRST, THEN THE REST (2026-12-18): the line is one purse over every SHQ of the
        // nation, good by good; in enum order a fleet's fuel took all of it while the army
        // starved beside a full shelf of rations.
        for (const resource_type rt : k_shq_buy_order)
        {
            const std::size_t r = static_cast<std::size_t>(rt);
            for (const auto& [site, buy_at] : live)
            {
                shq_component& s = w.shqs.at(site);
                market_component& m = w.markets.at(buy_at);
                const float extra = site == capital && s.target[r] > 0.0f ? levy[r] : 0.0f;
                const float gap = s.target[r] + extra - std::max(0.0f, s.stock[r]);
                if (!(gap > 0.0f) || !(m.base_price[r] > 0.0f)) // unpriced == unbuyable
                    continue;
                const float price = posted_price(m, r);
                const float rate  = shq_intake_rate(price, s.cap[r]);
                const bool rations = rt == resource_type::food_rations;
                if (!(rate > 0.0f))
                {
                    if (rations) ++out.ration_bind[2];
                    continue;
                }
                // THE BID IS BACKED BY MONEY: the want, or what of it the line and the
                // treasury can still pay for. A price must not rise on a buyer that cannot come.
                // A RIVAL'S RATIONS ARE NOT THE LINE'S (Ben, 2026-12-20): the treasury buys them. A poor
                // nation's line came to less than its army's few credits of food, and the men starved.
                const bool  off_line = rations && !played;
                // Two limits, never their sum (Ben, 2026-12-24): the treasury less every bill already
                // drawn, and what the funded buildings have not reserved less this pass's own buys.
                // The reservation HOLDS those buildings' inputs, so taking the bills off it too
                // counted them twice, and an army starved beside a full shelf.
                const float left     = std::min(treasury - committed, uncommitted - spent);
                const float purse    = std::max(0.0f, off_line ? left : std::min(line - spent, left));
                float want = gap * rate;
                // The month's limit: one pass a month, so it bounds the pass. A player's setting.
                // The levy's goods ride over it, a month's share at a time; a limit of 0 still buys none.
                if (s.limit[r] >= 0.0f && played)
                    want = std::min(want, s.limit[r] > 0.0f ? s.limit[r] + extra / 3.0f : 0.0f);
                if (want <= 0.0f)
                    continue;
                const float full_want = want;
                if (price > 0.0f)
                    want = std::min(want, purse / price);
                if (!(want > 1.0e-6f) || !std::isfinite(want))
                {
                    if (rations)
                    {
                        ++out.ration_bind[3];
                        out.ration_bind[6] += !off_line && (line - spent) <= left ? 1 : 0;
                    }
                    continue;
                }
                const bool admitted = shelf_admits(m, r, res_mult, /*off_buys=*/true);
                (admitted ? report.wants : report.hauler_wants)[std::make_pair(n, buy_at)][r] += want;
                if (!admitted)
                {
                    if (rations) ++out.ration_bind[4];
                    continue;
                }
                const float drawn = std::min(want, std::max(0.0f, m.inventory[r]));
                if (rations)
                    ++out.ration_bind[drawn + 1.0e-6f < want ? 5 : want + 1.0e-6f < full_want ? 1 : 0];
                if (!(drawn > 1.0e-6f))
                    continue;
                m.inventory[r] -= drawn;
                report.purchases[std::make_pair(n, buy_at)][r] += drawn;
                s.stock[r]  += drawn;
                s.intake[r] += drawn;
                committed   += drawn * price;
                spent       += drawn * price;
                out.units   += drawn;
            }
        }
        if (spent > 0.0f)
            report.shq_spend[n] = spent;
        out.spent += spent;
    }
    return out;
}

std::array<float, resource_count> shq_site_draw(const world& w, const recipe_registry& reg, entity_id site)
{
    const auto it = w.shqs.find(site);
    if (it == w.shqs.end())
        return {};
    const entity_id nation = it->second.nation;
    // The capital's SHQ reads the whole force, as it did before other worlds had their own;
    // a base's reads the forces on its world (NR-1452).
    return site == shq_capital_site(w, nation) ? shq_monthly_army_draw(w, reg, nation)
                                               : shq_monthly_army_draw(w, reg, nation, body_of(w, site));
}

std::array<float, resource_count> shq_unit_monthly_draw(const world& w, const recipe_registry& reg,
                                                        const unit_component& u)
{
    const carried_supply_params& sp = reg.military().supplies;
    const std::array<int, 4> drain = carried_month_drain(sp, u);
    // A peace month spends no ammunition, so the ordnance basis is one full ammunition
    // stock - what a unit refills after a fight (MILITARY.md § Carried supplies).
    return carried_stock_goods(w, sp, u, drain[0], 1000, drain[2], unit_carries_fuel(u) ? drain[3] : 0);
}

std::array<float, resource_count> shq_monthly_army_draw(const world& w, const recipe_registry& reg,
                                                        entity_id nation, entity_id body)
{
    std::array<float, resource_count> out{};
    // On @p body only, when named: each world's SHQ feeds the forces standing on it (NR-1452).
    const auto here = [&](entity_id tile) { return body == null_entity || body_of(w, tile) == body; };
    std::vector<entity_id> ids;
    for (const auto& [uid, u] : w.units)
        if (u.owner == nation && u.count > 0 && here(u.position))
            ids.push_back(uid);
    std::sort(ids.begin(), ids.end());
    for (const entity_id uid : ids)
    {
        const std::array<float, resource_count> g = shq_unit_monthly_draw(w, reg, w.units.at(uid));
        for (std::size_t r = 0; r < resource_count; ++r)
            out[r] += g[r];
    }
    // Wings and ships draw their monthly upkeep goods where they stand (air_combat.cpp,
    // sea_combat.cpp); ascending id (std::map).
    for (const auto& [wid, wg] : w.wings)
        if (wg.owner == nation && wg.muster_days <= 0
            && (body == null_entity || (w.buildings.count(wg.airbase) != 0 && here(w.buildings.at(wg.airbase).tile))))
            for (std::size_t r = 0; r < resource_count; ++r)
                out[r] += reg.military().air.wing_upkeep_goods[r];
    for (const auto& [sid, s] : w.ships)
        if (s.owner == nation && s.muster_days <= 0 && here(s.tile))
            for (std::size_t r = 0; r < resource_count; ++r)
                out[r] += reg.military().sea.ship_upkeep_goods[r];
    for (std::size_t r = 0; r < resource_count; ++r)
        if (!shq_good(r))
            out[r] = 0.0f;
    return out;
}

void shq_default_settings(const world& w, const recipe_registry& reg, entity_id site,
                          const std::array<float, resource_count>& monthly,
                          std::array<float, resource_count>& target, std::array<float, resource_count>& cap)
{
    const shq_params& p = reg.military().shq;
    target.fill(0.0f);
    cap.fill(0.0f);
    const auto mit = w.markets.find(shq_site_market(w, site));
    if (mit == w.markets.end())
        return;
    for (const resource_type rt : k_shq_goods)
    {
        const std::size_t r = static_cast<std::size_t>(rt);
        target[r] = std::max(0.0f, p.default_months) * monthly[r];
        cap[r]    = std::max(0.0f, p.default_cap_mult) * mit->second.base_price[r];
    }
    target[static_cast<std::size_t>(resource_type::small_arms)]        += p.kit_reserve_small_arms;
    target[static_cast<std::size_t>(resource_type::armoured_vehicles)] += p.kit_reserve_armoured_vehicles;
    target[static_cast<std::size_t>(resource_type::artillery_pieces)]  += p.kit_reserve_artillery_pieces;
    target[static_cast<std::size_t>(resource_type::refined_fuel)]      += p.kit_reserve_refined_fuel;
}

void shq_clear_settings(world& w, entity_id nation)
{
    sync_shqs(w);
    w.shq_supply_units.erase(nation);
    for (auto& [site, s] : w.shqs) // every world's SHQ of the nation (NR-1452)
    {
        if (s.nation != nation || shq_of(w, site, nation) == nullptr)
            continue;
        s.target.fill(0.0f);
        s.cap.fill(0.0f);
        s.limit   = shq_no_limits();
        s.settled = false;
    }
}

std::vector<shq_auto_setting> shq_auto_settings(const world& w, const recipe_registry& reg, entity_id nation,
                                                entity_id site)
{
    std::vector<shq_auto_setting> out;
    if (site == null_entity)
        site = shq_capital_site(w, nation);
    const auto mit = w.markets.find(shq_site_market(w, site));
    if (site == null_entity || shq_of(w, site, nation) == nullptr || mit == w.markets.end())
        return out;
    const shq_params& p = reg.military().shq;
    // For the forces on that SHQ's own world (NR-1452).
    const std::array<float, resource_count> monthly = shq_site_draw(w, reg, site);
    for (const resource_type rt : k_shq_goods)
    {
        const std::size_t r = static_cast<std::size_t>(rt);
        if (!(monthly[r] > 0.0f))
            continue;
        shq_auto_setting a;
        a.good   = rt;
        // Up to the figure the boxes show: a tenth for a small limit, whole goods for a target.
        a.target = std::clamp(std::ceil(p.auto_months * monthly[r]), 0.0f, k_shq_target_max);
        const float mult = static_cast<resource_type>(r) == resource_type::food_rations ? p.auto_cap_mult_rations : p.auto_cap_mult;
        a.cap    = std::clamp(mult * mit->second.base_price[r], 0.0f, k_shq_cap_max);
        const float lim = p.auto_buy_months * monthly[r];
        a.limit  = std::clamp(lim < 10.0f ? std::ceil(lim * 10.0f) / 10.0f : std::ceil(lim), 0.0f, k_shq_limit_max);
        out.push_back(a);
    }
    return out;
}

std::vector<resource_type> shq_unset_goods(const world& w, const recipe_registry& reg, entity_id nation)
{
    std::vector<resource_type> out;
    if (shq_capital_site(w, nation) == null_entity)
        return out;
    const std::array<float, resource_count> monthly = shq_monthly_army_draw(w, reg, nation);
    // Capped at no units, it buys nothing of any good.
    const auto sup = w.shq_supply_units.find(nation);
    const bool shut = sup != w.shq_supply_units.end() && sup->second == 0;
    for (const resource_type rt : k_shq_goods)
    {
        const std::size_t r = static_cast<std::size_t>(rt);
        if (!(monthly[r] > 0.0f))
            continue;
        // Set at ANY of its SHQs satisfies it (Ben, 2026-12-19).
        bool set = false;
        for (const auto& [site, s] : w.shqs)
            if (s.nation == nation && shq_of(w, site, nation) != nullptr)
                set |= s.target[r] > 0.0f && s.cap[r] > 0.0f && s.limit[r] != 0.0f;
        if (shut || !set)
            out.push_back(rt);
    }
    return out;
}

float shq_cap_factor(const world& w, const recipe_registry& reg, entity_id nation, float treasury,
                     const std::array<float, resource_count>& monthly)
{
    float month_cost = 0.0f;
    if (const auto cm = w.markets.find(shq_site_market(w, shq_capital_site(w, nation))); cm != w.markets.end())
        for (const resource_type rt : k_shq_goods)
            month_cost += monthly[static_cast<std::size_t>(rt)] * cm->second.base_price[static_cast<std::size_t>(rt)];
    const float mult = std::max(1.0f, reg.military().shq.default_cap_mult);
    if (!(month_cost > 0.0f) || !std::isfinite(month_cost))
        return 1.0f;
    return std::clamp(std::max(0.0f, treasury) / (12.0f * month_cost), 1.0f / mult, 1.0f);
}

bool shq_feeds(const world& w, const recipe_registry& reg, entity_id nation, float treasury,
               const std::array<float, resource_count>& monthly)
{
    constexpr std::size_t food = static_cast<std::size_t>(resource_type::food_rations);
    if (!(monthly[food] > 0.0f))
        return true;
    const entity_id site = shq_capital_site(w, nation);
    const float purse = std::max(0.0f, treasury); // a rival's rations are the treasury's (Ben, 2026-12-20)
    const auto mit = w.markets.find(shq_site_market(w, site));
    if (site == null_entity || !(purse > 0.0f) || mit == w.markets.end() || !(mit->second.base_price[food] > 0.0f))
        return false;
    std::array<float, resource_count> target{}, cap{};
    shq_default_settings(w, reg, site, monthly, target, cap);
    const float price = posted_price(mit->second, food);
    float buy = std::min(monthly[food], target[food] * shq_intake_rate(price, cap[food] * shq_cap_factor(w, reg, nation, treasury, monthly)));
    if (price > 0.0f)
        buy = std::min(buy, purse / price);
    return monthly[food] - buy <= 1.0e-4f * monthly[food];
}

int seed_shq_opening(world& w, const recipe_registry& reg)
{
    sync_shqs(w);
    const shq_params& p = reg.military().shq;
    int stocked = 0;
    for (auto& [site, s] : w.shqs) // ascending
    {
        const std::array<float, resource_count> monthly = shq_site_draw(w, reg, site);
        shq_default_settings(w, reg, site, monthly, s.target, s.cap);
        s.settled = true;
        // THE OPENING STOCK: months of consumables, and the kit reserve (it replaces the
        // shelf reserve, NR-1440).
        for (const resource_type rt : { resource_type::food_rations, resource_type::ordnance,
                                        resource_type::refined_fuel })
            s.stock[static_cast<std::size_t>(rt)] += std::max(0.0f, p.opening_months) * monthly[static_cast<std::size_t>(rt)];
        s.stock[static_cast<std::size_t>(resource_type::small_arms)]        += p.kit_reserve_small_arms;
        s.stock[static_cast<std::size_t>(resource_type::armoured_vehicles)] += p.kit_reserve_armoured_vehicles;
        s.stock[static_cast<std::size_t>(resource_type::artillery_pieces)]  += p.kit_reserve_artillery_pieces;
        s.stock[static_cast<std::size_t>(resource_type::refined_fuel)]      += p.kit_reserve_refined_fuel;
        ++stocked;
    }
    return stocked;
}

int shq_handoff_floor(world& w, const recipe_registry& reg)
{
    sync_shqs(w);
    const shq_params& p = reg.military().shq;
    int topped = 0;
    for (auto& [site, s] : w.shqs) // ascending
    {
        const std::array<float, resource_count> monthly = shq_site_draw(w, reg, site);
        bool any = false;
        auto floor_to = [&](resource_type rt, float want) {
            float& have = s.stock[static_cast<std::size_t>(rt)];
            if (want > have) { have = want; any = true; }
        };
        for (const resource_type rt : { resource_type::food_rations, resource_type::ordnance,
                                        resource_type::refined_fuel })
            floor_to(rt, std::max(0.0f, p.handoff_months) * monthly[static_cast<std::size_t>(rt)]);
        if (site == shq_capital_site(w, s.nation))
        {
            floor_to(resource_type::small_arms,        p.kit_reserve_small_arms);
            floor_to(resource_type::armoured_vehicles, p.kit_reserve_armoured_vehicles);
            floor_to(resource_type::artillery_pieces,  p.kit_reserve_artillery_pieces);
            floor_to(resource_type::refined_fuel,
                     std::max(0.0f, p.handoff_months) * monthly[static_cast<std::size_t>(resource_type::refined_fuel)]
                         + p.kit_reserve_refined_fuel);
            // AND A FULL CALL-UP'S GOODS over those (Ben, 2026-12-31): what the SHQ holds for its
            // expected conscripts (`conscript_reserve_goods`), so a day-one war can raise them.
            const std::array<float, resource_count> levy = conscript_reserve_goods(w, reg, s.nation);
            std::array<float, resource_count> base{};
            for (const resource_type rt : { resource_type::food_rations, resource_type::ordnance,
                                            resource_type::refined_fuel })
                base[static_cast<std::size_t>(rt)] = std::max(0.0f, p.handoff_months) * monthly[static_cast<std::size_t>(rt)];
            base[static_cast<std::size_t>(resource_type::small_arms)] = p.kit_reserve_small_arms;
            for (const resource_type rt : { resource_type::food_rations, resource_type::ordnance, resource_type::small_arms })
                floor_to(rt, base[static_cast<std::size_t>(rt)] + levy[static_cast<std::size_t>(rt)]);
        }
        topped += any;
    }
    return topped;
}

bool shq_setting_legal(const world& w, entity_id nation, entity_id market, std::size_t r, float target,
                       float cap)
{
    if (!shq_good(r))
        return false;
    if (!std::isfinite(target) || !(target >= 0.0f) || !(target <= k_shq_target_max))
        return false;
    if (!std::isfinite(cap) || !(cap >= 0.0f) || !(cap <= k_shq_cap_max))
        return false;
    return shq_of(w, market, nation) != nullptr;
}
