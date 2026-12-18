// BL-1868 (MILITARY_STANDING_WANTS) — the Strategic Headquarters' military stockpile.
// shq.hpp is the contract; MARKETS.md § The one held stock is the authority.

#include "shq.hpp"

#include "carried_supplies.hpp"
#include "economy_system.hpp"
#include "lp_bill.hpp"
#include "market_clearing.hpp"
#include "nation_budget.hpp"
#include "recipe_registry.hpp"
#include "shq_params.hpp"
#include "world.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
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

} // namespace

bool shq_good(std::size_t r)
{
    return r < resource_count && k_shq_mask[r];
}

entity_id shq_site_tile(const world& w, entity_id site)
{
    if (const auto m = w.markets.find(site); m != w.markets.end())
        return m->second.centre_tile;
    return w.tiles.find(site) != w.tiles.end() ? site : null_entity;
}

entity_id shq_site_market(const world& w, entity_id site)
{
    if (w.markets.find(site) != w.markets.end())
        return site;
    return w.tiles.find(site) != w.tiles.end() ? market_for_tile(w, site) : null_entity;
}

bool shq_site_is_capital(const world& w, entity_id site)
{
    return w.markets.find(site) == w.markets.end() && w.tiles.find(site) != w.tiles.end();
}

bool shq_closing(const world& w, entity_id site)
{
    if (!shq_site_is_capital(w, site))
        return false;
    const entity_id holder = shq_holder(w, site);
    if (holder == null_entity)
        return false;
    for (const auto& [sid, s] : w.shqs) // ascending
        if (s.nation == holder && !shq_site_is_capital(w, sid) && shq_holder(w, sid) == holder)
            return true;
    return false;
}

std::vector<entity_id> shq_buying_sites_of(const world& w, entity_id nation)
{
    std::vector<entity_id> sites = shq_markets_of(w, nation);
    sites.erase(std::remove_if(sites.begin(), sites.end(), [&w](entity_id s) { return shq_closing(w, s); }),
                sites.end());
    return sites;
}

entity_id shq_capital_site(const world& w, entity_id nation)
{
    const std::vector<entity_id> sites = shq_buying_sites_of(w, nation);
    if (sites.empty())
        return null_entity;
    const auto nit = w.nations.find(nation);
    const entity_id cap = nit != w.nations.end() ? nit->second.capital_tile : null_entity;
    for (const entity_id s : sites)
        if (cap != null_entity && shq_site_tile(w, s) == cap)
            return s;
    const entity_id cap_market = cap != null_entity ? market_for_tile(w, cap) : null_entity;
    for (const entity_id s : sites)
        if (cap_market != null_entity && shq_site_market(w, s) == cap_market)
            return s;
    return sites.front();
}

entity_id shq_holder(const world& w, entity_id market)
{
    if (shq_site_is_capital(w, market))
    {
        // A capital SHQ: its holder is the nation whose capital the tile is, while it holds it.
        const auto n = w.tile_to_nation.find(market);
        if (n == w.tile_to_nation.end())
            return null_entity;
        const auto nit = w.nations.find(n->second);
        if (nit == w.nations.end() || nit->second.capital_tile != market)
            return null_entity;
        return n->second;
    }
    const auto m = w.markets.find(market);
    if (m == w.markets.end() || m->second.centre_tile == null_entity)
        return null_entity;
    const auto n = w.tile_to_nation.find(m->second.centre_tile);
    if (n == w.tile_to_nation.end() || w.nations.find(n->second) == w.nations.end())
        return null_entity;
    return n->second;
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

std::vector<entity_id> shq_markets_of(const world& w, entity_id nation)
{
    std::vector<entity_id> out;
    if (nation == null_entity)
        return out;
    for (const auto& [mid, s] : w.shqs) // std::map: ascending
        if (s.nation == nation && shq_holder(w, mid) == nation)
            out.push_back(mid);
    return out;
}

float shq_nation_stock(const world& w, entity_id nation, std::size_t r)
{
    if (!shq_good(r) || nation == null_entity)
        return 0.0f;
    float total = 0.0f;
    for (const auto& [mid, s] : w.shqs) // ascending: a fixed sum
        if (s.nation == nation && shq_holder(w, mid) == nation)
            total += std::max(0.0f, s.stock[r]);
    return total;
}

int sync_shqs(world& w)
{
    int destroyed = 0;
    // Erase the records of markets gone or centres no nation holds; reset the captured.
    for (auto it = w.shqs.begin(); it != w.shqs.end();)
    {
        const entity_id holder = shq_holder(w, it->first);
        if (holder == null_entity)
        {
            destroyed += any_stock(it->second) ? 1 : 0;
            it = w.shqs.erase(it);
            continue;
        }
        if (it->second.nation != holder)
        {
            // CAPTURE DESTROYS IT (MARKETS.md): the new holder's SHQ opens empty, unset.
            destroyed += any_stock(it->second) ? 1 : 0;
            it->second = shq_component{};
            it->second.nation = holder;
        }
        ++it;
    }
    // Stand one at every centre a nation holds that has none yet. `markets` is unordered:
    // collect, sort, insert (a std::map insert is order-free anyway; the sort keeps the walk
    // readable and deterministic should it ever grow side effects).
    std::vector<entity_id> mids;
    for (const auto& [mid, m] : w.markets)
        if (m.centre_tile != null_entity && w.shqs.find(mid) == w.shqs.end())
            mids.push_back(mid);
    std::sort(mids.begin(), mids.end());
    for (const entity_id mid : mids)
    {
        const entity_id holder = shq_holder(w, mid);
        if (holder == null_entity)
            continue;
        shq_component s;
        s.nation = holder;
        w.shqs.emplace(mid, s);
    }
    // NR-1445 (Ben, 2026-12-18): A NATION HOLDING NO MARKET CENTRE keeps its SHQ at its capital.
    // A capital SHQ of a nation that now holds a centre is CLOSING (Ben, 2026-12-18, NR-1447): it
    // stands, its settings cleared so it buys nothing, until it is drawn empty, and is then gone;
    // nothing is lost. If the nation holds no centre again first, it is a standing capital SHQ
    // again, unset. A nation with none and a capital it holds stands one there.
    std::vector<entity_id> nids;
    for (const auto& [nid, nc] : w.nations)
        nids.push_back(nid);
    std::sort(nids.begin(), nids.end());
    std::map<entity_id, bool> holds_centre;
    for (const auto& [site, s] : w.shqs) // ascending
        if (!shq_site_is_capital(w, site) && s.nation != null_entity)
            holds_centre[s.nation] = true;
    for (auto it = w.shqs.begin(); it != w.shqs.end();)
    {
        if (shq_site_is_capital(w, it->first) && holds_centre.count(it->second.nation) != 0)
        {
            if (!any_stock(it->second))
            {
                it = w.shqs.erase(it);
                continue;
            }
            it->second.target.fill(0.0f);
            it->second.cap.fill(0.0f);
            it->second.settled = false;
        }
        ++it;
    }
    for (const entity_id nid : nids)
    {
        if (holds_centre.count(nid) != 0)
            continue;
        const nation_component& nc = w.nations.at(nid);
        const entity_id cap = nc.capital_tile;
        if (nc.ended || cap == null_entity || w.shqs.find(cap) != w.shqs.end() || shq_holder(w, cap) != nid)
            continue;
        shq_component s;
        s.nation = nid;
        w.shqs.emplace(cap, s);
    }
    return destroyed;
}

std::vector<shq_source> shq_sources(world& w, lp_route_cache* routes, entity_id nation, entity_id tile,
                                    std::size_t r, bool any_body)
{
    std::vector<shq_source> out;
    if (!shq_good(r) || nation == null_entity)
        return out;
    const auto tt = w.tiles.find(tile);
    const entity_id body = tt != w.tiles.end() ? tt->second.body : null_entity;
    struct cand
    {
        entity_id market;
        bool      same_body;
        double    key; // haul per weight, or grid distance
    };
    std::vector<cand> cs;
    for (const auto& [mid, s] : w.shqs) // ascending
    {
        if (s.nation != nation || !(s.stock[r] > 0.0f) || shq_holder(w, mid) != nation)
            continue;
        const auto ct = w.tiles.find(shq_site_tile(w, mid));
        if (ct == w.tiles.end())
            continue;
        const bool same = ct->second.body == body;
        if (routes != nullptr)
        {
            if (!same)
                continue;
            // A capital SHQ (NR-1445) routes from its own tile over the nation's roads.
            const lp_haul_quote q = shq_site_is_capital(w, mid)
                ? lp_quote_unit_tile(w, *routes, nation, tile, mid)
                : lp_quote_unit_market(w, *routes, nation, tile, mid);
            if (!q.reachable || !std::isfinite(q.per_weight))
                continue;
            cs.push_back({mid, true, static_cast<double>(q.per_weight)});
            continue;
        }
        if (!same && !any_body)
            continue;
        double d = 0.0;
        if (same && tt != w.tiles.end())
            d = std::abs(ct->second.grid_x - tt->second.grid_x) + std::abs(ct->second.grid_y - tt->second.grid_y);
        cs.push_back({mid, same, d});
    }
    std::stable_sort(cs.begin(), cs.end(), [](const cand& a, const cand& b) {
        if (a.same_body != b.same_body)
            return a.same_body; // this body first
        if (a.key != b.key)
            return a.key < b.key;
        return a.market < b.market;
    });
    out.reserve(cs.size());
    for (const cand& c : cs)
        out.push_back({c.market, routes != nullptr ? static_cast<float>(c.key) : 0.0f});
    return out;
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
        shq_component& s = w.shqs.at(src.market);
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

shq_intake_tick run_shq_intake(world& w, const recipe_registry& reg, economy_report& report)
{
    shq_intake_tick out;
    sync_shqs(w);
    if (w.shqs.empty())
        return out;
    const float res_mult = reg.price_band().reservation_mult;

    // Nations ascending, each one's SHQs ascending market id.
    std::map<entity_id, std::vector<entity_id>> by_nation;
    for (const auto& [mid, s] : w.shqs)
        if (s.nation != null_entity)
            by_nation[s.nation].push_back(mid);

    for (const auto& [n, mids] : by_nation)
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
        // the whole settle, and opened on empty SHQs it could have paid to fill.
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
        const float line = strategic_reserve_share(w, n, treasury);
        // An SHQ stood unset (a new or captured centre, a v123 load) takes the defaults now.
        // A closing capital SHQ (NR-1447) is never set and never buys.
        bool any_unset = false;
        const std::vector<entity_id> buying = shq_buying_sites_of(w, n);
        for (const entity_id mid : buying)
            any_unset = any_unset || !w.shqs.at(mid).settled;
        if (any_unset)
        {
            const std::array<float, resource_count> monthly = shq_monthly_army_draw(w, reg, n);
            const entity_id cap_mid = shq_capital_site(w, n);
            for (const entity_id mid : buying)
            {
                shq_component& s = w.shqs.at(mid);
                if (s.settled)
                    continue;
                shq_default_settings(w, reg, n, mid, static_cast<int>(buying.size()), mid == cap_mid, monthly,
                                     s.target, s.cap);
                s.settled = true;
            }
        }
        float spent = 0.0f;
        for (const entity_id mid : mids)
        {
            shq_component& s = w.shqs.at(mid);
            s.drawn_last = s.drawn;
            s.drawn.fill(0.0f);
            s.intake.fill(0.0f);
        }
        // FOOD FIRST, AT EVERY SHQ, THEN THE REST (2026-12-18): the line is one purse, and in enum
        // order a fleet's fuel took all of it while the army starved beside a full shelf of rations.
        for (const resource_type rt : k_shq_buy_order)
        {
            const std::size_t r = static_cast<std::size_t>(rt);
            for (const entity_id mid : buying) // a closing one's draws rolled above; it buys nothing
            {
                shq_component& s = w.shqs.at(mid);
                const entity_id buy_at = shq_site_market(w, mid); // NR-1445: a capital SHQ buys where it clears
                const auto mit = w.markets.find(buy_at);
                if (mit == w.markets.end())
                    continue;
                market_component& m = mit->second;
                out.shqs += rt == k_shq_buy_order[0] ? 1 : 0;
                const float gap = s.target[r] - std::max(0.0f, s.stock[r]);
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
                const float purse = std::max(0.0f, std::min(line - spent, uncommitted - committed));
                float want = gap * rate;
                const float full_want = want;
                if (price > 0.0f)
                    want = std::min(want, purse / price);
                if (!(want > 1.0e-6f) || !std::isfinite(want))
                {
                    if (rations)
                    {
                        ++out.ration_bind[3];
                        out.ration_bind[6] += (line - spent) <= (uncommitted - committed) ? 1 : 0;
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
                                                        entity_id nation)
{
    std::array<float, resource_count> out{};
    std::vector<entity_id> ids;
    for (const auto& [uid, u] : w.units)
        if (u.owner == nation && u.count > 0)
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
        if (wg.owner == nation && wg.muster_days <= 0)
            for (std::size_t r = 0; r < resource_count; ++r)
                out[r] += reg.military().air.wing_upkeep_goods[r];
    for (const auto& [sid, s] : w.ships)
        if (s.owner == nation && s.muster_days <= 0)
            for (std::size_t r = 0; r < resource_count; ++r)
                out[r] += reg.military().sea.ship_upkeep_goods[r];
    for (std::size_t r = 0; r < resource_count; ++r)
        if (!shq_good(r))
            out[r] = 0.0f;
    return out;
}

void shq_default_settings(const world& w, const recipe_registry& reg, entity_id nation, entity_id market,
                          int n_shqs, bool capital, const std::array<float, resource_count>& monthly,
                          std::array<float, resource_count>& target, std::array<float, resource_count>& cap)
{
    (void)nation;
    const shq_params& p = reg.military().shq;
    target.fill(0.0f);
    cap.fill(0.0f);
    const auto mit = w.markets.find(shq_site_market(w, market)); // NR-1445: a capital SHQ's own market
    if (mit == w.markets.end())
        return;
    const float split = n_shqs > 0 ? 1.0f / static_cast<float>(n_shqs) : 1.0f;
    for (const resource_type rt : k_shq_goods)
    {
        const std::size_t r = static_cast<std::size_t>(rt);
        target[r] = std::max(0.0f, p.default_months) * monthly[r] * split;
        cap[r]    = std::max(0.0f, p.default_cap_mult) * mit->second.base_price[r];
    }
    if (capital)
    {
        target[static_cast<std::size_t>(resource_type::small_arms)]        += p.kit_reserve_small_arms;
        target[static_cast<std::size_t>(resource_type::armoured_vehicles)] += p.kit_reserve_armoured_vehicles;
        target[static_cast<std::size_t>(resource_type::artillery_pieces)]  += p.kit_reserve_artillery_pieces;
    }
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
    const std::vector<entity_id> sites = shq_buying_sites_of(w, nation);
    float purse = std::max(0.0f, std::min(strategic_reserve_share(w, nation, treasury), treasury));
    if (sites.empty() || !(purse > 0.0f))
        return false;
    const entity_id cap_site = shq_capital_site(w, nation);
    const float factor = shq_cap_factor(w, reg, nation, treasury, monthly);
    float owed = monthly[food];
    for (const entity_id site : sites) // ascending, as the intake walks them
    {
        const auto mit = w.markets.find(shq_site_market(w, site));
        if (mit == w.markets.end() || !(mit->second.base_price[food] > 0.0f))
            continue;
        std::array<float, resource_count> target{}, cap{};
        shq_default_settings(w, reg, nation, site, static_cast<int>(sites.size()), site == cap_site, monthly, target, cap);
        const float price = posted_price(mit->second, food);
        float buy = std::min(owed, target[food] * shq_intake_rate(price, cap[food] * factor));
        if (price > 0.0f)
            buy = std::min(buy, purse / price);
        if (!(buy > 0.0f))
            continue;
        owed -= buy;
        purse = std::max(0.0f, purse - buy * price);
    }
    return owed <= 1.0e-4f * monthly[food];
}

int seed_shq_opening(world& w, const recipe_registry& reg)
{
    sync_shqs(w);
    const shq_params& p = reg.military().shq;
    std::vector<entity_id> nids;
    for (const auto& [nid, nc] : w.nations)
        nids.push_back(nid);
    std::sort(nids.begin(), nids.end());
    int stocked = 0;
    for (const entity_id nid : nids)
    {
        const std::vector<entity_id> mids = shq_markets_of(w, nid);
        if (mids.empty())
            continue;
        const std::array<float, resource_count> monthly = shq_monthly_army_draw(w, reg, nid);
        const entity_id cap_mid = shq_capital_site(w, nid);
        const int n = static_cast<int>(mids.size());
        for (const entity_id mid : mids)
        {
            shq_component& s = w.shqs.at(mid);
            shq_default_settings(w, reg, nid, mid, n, mid == cap_mid, monthly, s.target, s.cap);
            s.settled = true;
            // THE OPENING STOCK: months of consumables split over the SHQs, and the kit
            // reserve at the capital's (it replaces the shelf reserve, NR-1440).
            for (const resource_type rt : { resource_type::food_rations, resource_type::ordnance,
                                            resource_type::refined_fuel })
            {
                const std::size_t r = static_cast<std::size_t>(rt);
                s.stock[r] += std::max(0.0f, p.opening_months) * monthly[r] / static_cast<float>(n);
            }
            if (mid == cap_mid)
            {
                s.stock[static_cast<std::size_t>(resource_type::small_arms)]        += p.kit_reserve_small_arms;
                s.stock[static_cast<std::size_t>(resource_type::armoured_vehicles)] += p.kit_reserve_armoured_vehicles;
                s.stock[static_cast<std::size_t>(resource_type::artillery_pieces)]  += p.kit_reserve_artillery_pieces;
            }
        }
        ++stocked;
    }
    return stocked;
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
    return shq_of(w, market, nation) != nullptr && !shq_closing(w, market); // a closing one buys nothing (NR-1447)
}
