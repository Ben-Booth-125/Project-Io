#include "orbital_market.hpp"

#include "market_clearing.hpp" // price_target, k_price_smoothing
#include "recipe_registry.hpp"
#include "rocket_flights.hpp" // rocket_supply_ahead
#include "rocket_trade.hpp"  // rocket_pad_body
#include "space_effects.hpp" // space_home_market_of
#include "stations.hpp"
#include "world.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

bool orbital_good(std::size_t r)
{
    for (const resource_type g : k_orbital_goods)
        if (static_cast<std::size_t>(g) == r)
            return true;
    return false;
}

const market_component* trade_market_at(const world& w, entity_id id)
{
    if (const auto it = w.markets.find(id); it != w.markets.end())
        return &it->second;
    const auto oit = w.orbital_markets.find(id);
    return oit == w.orbital_markets.end() ? nullptr : &oit->second;
}

market_component* trade_market_at(world& w, entity_id id)
{
    return const_cast<market_component*>(trade_market_at(static_cast<const world&>(w), id));
}

float orbital_absorbable(const world& w, const recipe_registry& reg, entity_id body, std::size_t r,
                         float landed_cost)
{
    const auto it = w.orbital_markets.find(body);
    if (it == w.orbital_markets.end() || r >= resource_count || !(it->second.base_price[r] > 0.0f)
        || !(landed_cost > 0.0f))
        return 0.0f;
    const market_component& m = it->second;
    const float base = m.base_price[r];
    const float aim  = landed_cost * (1.0f + reg.dispatch_margin());
    if (!std::isfinite(aim) || aim >= base * reg.price_band().ceil_mult)
        return 0.0f;
    // price_target inverted at the aim: base x sqrt(cover / stock) = aim.
    const float ratio = base / aim;
    const float stock = k_orbital_cover_months * std::max(0.0f, m.demand[r]) * ratio * ratio;
    return std::isfinite(stock) ? std::max(0.0f, stock - std::max(0.0f, m.inventory[r])) : 0.0f;
}

float orbital_buy(world& w, entity_id nation, entity_id body, resource_type good, float qty,
                  float reservation_mult)
{
    if (!(qty > 0.0f) || !std::isfinite(qty))
        return 0.0f;
    const auto it  = w.orbital_markets.find(body);
    const auto nit = w.nations.find(nation);
    if (it == w.orbital_markets.end() || nit == w.nations.end())
        return -1.0f;
    market_component& m = it->second;
    const std::size_t r = static_cast<std::size_t>(good);
    m.hauler_want[r] += qty;
    const float price = posted_price(m, r);
    const float cost  = price * qty;
    if (!shelf_admits(m, r, reservation_mult, true) || !(price > 0.0f) || !std::isfinite(cost)
        || m.inventory[r] < qty || nit->second.treasury < cost)
        return -1.0f;
    const float before = nit->second.treasury;
    m.inventory[r]       -= qty;
    nit->second.treasury -= cost;
    book_space_charge(nit->second, before);
    return cost;
}

float orbital_sell(world& w, entity_id nation, entity_id body, resource_type good, float qty)
{
    const auto it = w.orbital_markets.find(body);
    const std::size_t r = static_cast<std::size_t>(good);
    if (it == w.orbital_markets.end() || w.nations.count(nation) == 0 || !(qty > 0.0f) || !std::isfinite(qty)
        || !(it->second.base_price[r] > 0.0f))
        return 0.0f;
    const float earned = posted_price(it->second, r) * qty;
    if (!std::isfinite(earned) || !(earned > 0.0f))
        return 0.0f;
    it->second.inventory[r] += qty;
    it->second.supply[r]    += k_orbital_use_ease * qty; // the eased monthly deliveries: see run_orbital_markets
    w.orbital_sales[nation] += earned;
    return earned;
}

void run_orbital_markets(world& w, const recipe_registry& reg)
{
    if (w.stations.empty() && w.orbital_markets.empty())
        return; // a world with no station ticks as before

    // 1. The bodies with a station, and the lowest-id station in place at each.
    std::map<entity_id, entity_id> opener; // body -> station, or null while none has arrived
    for (const auto& [sid, st] : w.stations) // ascending
    {
        entity_id& o = opener[st.node.body];
        const auto cit = w.space_assets.find(st.core);
        if (o == null_entity && cit != w.space_assets.end()
            && (cit->second.state == space_asset_state::active || cit->second.state == space_asset_state::decaying))
            o = sid;
    }
    for (auto it = w.orbital_markets.begin(); it != w.orbital_markets.end();)
        it = opener.count(it->first) == 0 ? w.orbital_markets.erase(it) : std::next(it);

    // 2. Prices: the month's buying eased into the monthly use, then the price toward its target.
    // A load still flying here counts as stock, more as it nears (TRADE.md § Unloading).
    const auto& band  = reg.price_band();
    const auto  ahead = rocket_supply_ahead(w);
    for (auto& [body, m] : w.orbital_markets)
        for (const resource_type g : k_orbital_goods)
        {
            const std::size_t r = static_cast<std::size_t>(g);
            m.demand[r] += k_orbital_use_ease * (m.hauler_want[r] - m.demand[r]);
            if (m.demand[r] < 1.0e-6f)
                m.demand[r] = 0.0f;
            m.supply[r] *= 1.0f - k_orbital_use_ease; // each delivery since adds its share: read, never priced on
            if (m.supply[r] < 1.0e-6f)
                m.supply[r] = 0.0f;
            m.hauler_want[r] = 0.0f;
            const auto  fly    = ahead.find({body, r});
            const float coming = fly == ahead.end() ? 0.0f : fly->second;
            const float target = price_target(m.base_price[r], m.inventory[r] + coming, k_orbital_cover_months * m.demand[r],
                                              band.floor_mult, band.ceil_mult);
            if (m.base_price[r] > 0.0f)
                m.price[r] += k_price_smoothing * (target - m.price[r]);
        }

    // 3. New markets open at base prices: the opener's home market's, or the lowest-id ground
    // market's that prices the good.
    for (const auto& [body, sid] : opener)
    {
        if (sid == null_entity || w.orbital_markets.count(body) != 0)
            continue;
        market_component m{};
        m.body = body;
        const entity_id home = space_home_market_of(w, w.stations.at(sid).owner);
        for (const resource_type g : k_orbital_goods)
        {
            const std::size_t r = static_cast<std::size_t>(g);
            const auto hit = w.markets.find(home);
            float base = hit != w.markets.end() ? hit->second.base_price[r] : 0.0f;
            if (!(base > 0.0f))
            {
                entity_id best = null_entity;
                for (const auto& [mid, mc] : w.markets) // a pure minimum over an unordered walk
                    if (mc.base_price[r] > 0.0f && (best == null_entity || mid < best))
                        best = mid;
                base = best != null_entity ? w.markets.at(best).base_price[r] : 0.0f;
            }
            m.base_price[r] = m.price[r] = base;
        }
        w.orbital_markets.emplace(body, m);
    }
}

bool station_dock_working(const world& w, entity_id station)
{
    if (w.stations.count(station) == 0)
        return false;
    const station_params stp{}; // the registry carries these defaults
    const station_budget b = evaluate_station_budget(w, stp, station, w.current_econ_tick);
    for (const entity_id e : b.working)
    {
        const auto it = w.space_assets.find(e);
        if (it != w.space_assets.end() && it->second.module == static_cast<uint8_t>(station_module_kind::dock))
            return true;
    }
    return false;
}

float station_dock_left(const world& w, entity_id station)
{
    const auto it = w.stations.find(station);
    if (it == w.stations.end() || !station_dock_working(w, station))
        return 0.0f;
    const auto uit = w.station_dock_used.find(station);
    return std::max(0.0f, station_dock_limit(it->second.level) - (uit == w.station_dock_used.end() ? 0.0f : uit->second));
}

void station_dock_pass(world& w, entity_id station, float weight)
{
    if (weight > 0.0f && std::isfinite(weight) && w.stations.count(station) != 0)
        w.station_dock_used[station] += weight;
}

bool is_station_of(const world& w, entity_id nation, entity_id id)
{
    const auto it = w.stations.find(id);
    return it != w.stations.end() && it->second.owner == nation && nation != null_entity;
}

entity_id rocket_end_body(const world& w, entity_id nation, entity_id id)
{
    return is_station_of(w, nation, id) ? w.stations.at(id).node.body : rocket_pad_body(w, nation, id);
}
