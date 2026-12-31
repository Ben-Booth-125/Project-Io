#include "space_effects.hpp"

#include "components.hpp"
#include "market_clearing.hpp" // market_for_tile
#include "orbital_market.hpp"
#include "space_assets.hpp"
#include "solar_storm.hpp"     // BL-1605: a struck satellite is dark
#include "space_tech_keys.hpp"
#include "stations.hpp"
#include "survey_system.hpp"
#include "world.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <vector>

// See space_effects.hpp for the rule and the step order (SPACE_ASSETS.md
// § Satellites, § Space stations, § The orbital market).

namespace {

/// An ACTIVE satellite of @p nation that no solar storm darkens at
/// the world's current econ tick (BL-1605, solar_storm.hpp).
bool is_active_sat(const world& w, const space_asset& a, entity_id nation)
{
    return a.owner == nation && a.cls == space_asset_class::satellite
        && a.state == space_asset_state::active
        && !solar_storm_satellite_dark(w, a, w.current_econ_tick);
}

const station_module_spec& spec_of(const station_params& stp, uint8_t kind)
{
    static const station_module_spec none{};
    return kind < station_module_kind_count ? stp.modules[kind] : none;
}

/// Buy @p qty of @p good off @p market's shelf for @p nation at the posted
/// price, whole or nothing, under the fair-price ceiling. Returns the credits
/// paid (0 for qty <= 0), or a negative value when the buy was refused.
float buy_off_shelf(world& w, entity_id nation, entity_id market, resource_type good, float qty,
                    float reservation_mult)
{
    if (!(qty > 0.0f))
        return 0.0f;
    const auto nit = w.nations.find(nation);
    const auto mit = w.markets.find(market);
    if (nit == w.nations.end() || mit == w.markets.end())
        return -1.0f;
    const std::size_t ri = static_cast<std::size_t>(good);
    market_component& mc = mit->second;
    if (!shelf_admits(mc, ri, reservation_mult, /*off_buys=*/true))
        return -1.0f;
    const float unit = posted_price(mc, ri);
    const float cost = unit * qty;
    if (!std::isfinite(cost) || !(unit > 0.0f))
        return -1.0f;
    if (mc.inventory[ri] < qty || nit->second.treasury < cost)
        return -1.0f;
    mc.inventory[ri]     -= qty;
    nit->second.treasury -= cost;
    return cost;
}

/// A station's month of @p good: off its body's orbital market, else off its owner's home
/// shelf (SPACE_ASSETS.md § The orbital market). Whole from one of them, booked as a space
/// charge. The credits paid, or negative when neither would sell.
float station_buy(world& w, entity_id nation, orbital_node node, resource_type good, float qty,
                  float reservation_mult)
{
    const float up = orbital_buy(w, nation, node.body, good, qty, reservation_mult);
    if (up >= 0.0f)
        return up;
    const auto  own    = w.nations.find(nation);
    const float before = own != w.nations.end() ? own->second.treasury : 0.0f;
    const float paid   = buy_off_shelf(w, nation, space_home_market_of(w, nation), good, qty, reservation_mult);
    if (paid > 0.0f && own != w.nations.end())
        book_space_charge(own->second, before);
    return paid;
}

/// BL-1820: @p nation's prospecting on @p body at @p tick (storms read at it).
space_prospect_rate_info prospect_rate_at(const world& w, entity_id nation, entity_id body,
                                          const space_effects_params& p, int tick)
{
    space_prospect_rate_info r;
    if (nation == null_entity || body == null_entity)
        return r;
    for (const auto& [id, a] : w.space_assets) // ascending id
    {
        (void)id;
        if (a.owner != nation || a.state != space_asset_state::active)
            continue;
        if (a.cls == space_asset_class::rover && a.node.kind == orbital_node_kind::surface && a.node.body == body)
            ++r.rovers;
        else if (a.cls == space_asset_class::satellite
                 && space_served_body(a.node) == body && !solar_storm_satellite_dark(w, a, tick))
            ++r.satellites;
    }
    if (r.rovers > 0)
        r.rate = r.rovers * std::max(0, p.prospect_provinces_per_month)
               + r.satellites * std::max(0, p.prospect_per_survey_satellite);
    return r;
}

} // namespace

space_prospect_rate_info space_prospect_rate(const world& w, entity_id nation, entity_id body,
                                             const space_effects_params& p)
{
    return prospect_rate_at(w, nation, body, p, w.current_econ_tick);
}

entity_id space_home_market_of(const world& w, entity_id nation)
{
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end())
        return null_entity;
    if (nit->second.capital_tile != null_entity)
    {
        const entity_id m = market_for_tile(w, nit->second.capital_tile);
        if (m != null_entity && w.markets.find(m) != w.markets.end())
            return m;
    }
    const entity_id home = space_home_body_of(w, nation);
    entity_id best = null_entity;
    for (const auto& [mid, mc] : w.markets)
        if (mc.body == home && home != null_entity && (best == null_entity || mid < best))
            best = mid;
    return best;
}

float space_navigation_factor(const world& w, entity_id nation, entity_id body,
                              const space_effects_params& p)
{
    if (w.space_assets.empty() || nation == null_entity || body == null_entity)
        return 1.0f;
    for (const auto& [id, a] : w.space_assets)
    {
        (void)id;
        if (is_active_sat(w, a, nation)
            && space_served_body(a.node) == body)
        {
            const float f = p.navigation_logistics_factor;
            return (std::isfinite(f) && f > 0.0f) ? f : 1.0f;
        }
    }
    return 1.0f;
}

bool space_observation_lifts_vision(const world& w, entity_id nation, entity_id body)
{
    if (w.space_assets.empty() || nation == null_entity || body == null_entity)
        return false;
    // NR-1284: the data comes home at once — no coverage gate.
    for (const auto& [id, a] : w.space_assets)
    {
        (void)id;
        if (is_active_sat(w, a, nation)
            && space_served_body(a.node) == body)
            return true;
    }
    return false;
}

bool space_comms_lifts_activity_fog(const world& w, entity_id nation)
{
    if (w.space_assets.empty() || nation == null_entity)
        return false;
    for (const auto& [id, a] : w.space_assets)
    {
        (void)id;
        if (is_active_sat(w, a, nation))
            return true;
    }
    return false;
}

void run_space_effects(world& w, const space_effects_params& p, const station_params& stp,
                       float reservation_mult, int econ_tick, space_effects_report* out)
{
    if (w.space_assets.empty() && w.stations.empty() && w.space_units.empty())
        return; // a world that never launched ticks as before
    space_effects_report rep;

    // ---- The working set per station, and life support (1). ----------------
    struct station_work
    {
        entity_id              id    = null_entity;
        entity_id              owner = null_entity;
        orbital_node           node{};
        std::vector<entity_id> working; ///< After starvation; ascending id.
    };
    std::vector<station_work> works;
    for (const auto& [sid, st] : w.stations) // ascending id
    {
        const station_budget b = evaluate_station_budget(w, stp, sid, econ_tick);
        if (!b.core_in_place)
            continue;
        station_work sw;
        sw.id    = sid;
        sw.owner = st.owner;
        sw.node  = st.node;
        sw.working = b.working;

        bool has_life_support = false;
        for (const entity_id aid : b.working)
            if (w.space_assets.at(aid).module == static_cast<uint8_t>(station_module_kind::life_support))
                has_life_support = true;
        if (has_life_support)
        {
            const float qty = std::max(0.0f, p.rations_per_crew) * static_cast<float>(b.crew_aboard);
            const float paid = station_buy(w, st.owner, st.node, resource_type::food_rations, qty, reservation_mult);
            if (paid >= 0.0f)
            {
                // Water with the rations, as much again. A crew never starves for want of it:
                // what no market sells, the station recycles.
                (void)station_buy(w, st.owner, st.node, resource_type::water, qty, reservation_mult);
                ++rep.stations_fed;
                rep.rations_bought += qty;
                rep.rations_spent  += paid;
            }
            else
            {
                // Starved: the station's life support counts zero, so every
                // module that needs crew stops (evaluate_station_budget's rule
                // with life = 0: the crew shortfall never clears, and only
                // crewless modules are left standing).
                ++rep.stations_starved;
                std::vector<entity_id> kept;
                for (const entity_id aid : sw.working)
                    if (spec_of(stp, w.space_assets.at(aid).module).crew_needed <= 0)
                        kept.push_back(aid);
                sw.working.swap(kept);
            }
        }
        works.push_back(std::move(sw));
    }

    // ---- Modules: the microgravity factory (2). -----------------------------
    for (const station_work& sw : works)
    {
        for (const entity_id aid : sw.working)
        {
            const uint8_t kind = w.space_assets.at(aid).module;
            switch (static_cast<station_module_kind>(kind))
            {
            case station_module_kind::microgravity_factory:
            {
                // At any price (Ben, 2026-12-29): a factory with silicon on sale runs, at a loss too.
                const float paid = station_buy(w, sw.owner, sw.node, resource_type::silicon,
                                               p.factory_input_lot, 0.0f);
                if (paid < 0.0f)
                    break; // no input lot: the factory idles this quarter
                rep.factory_spent  += paid;
                // BL-1893 (Ben, 2026-12-12: the factory always makes orbital crystals;
                // RESOURCES.md § Era goods): orbit is the only place they are grown.
                // They sell where they are grown; a rocket carries them down (TRADE.md § Stations).
                rep.factory_earned += orbital_sell(w, sw.owner, sw.node.body, resource_type::orbital_crystals,
                                                   p.factory_output_lot);
                ++rep.factory_runs;
                break;
            }
            // The rest of the roster's effects, by module:
            case station_module_kind::defence:      break; // space combat (SPACE_FLEETS.md), v0.5.0
            case station_module_kind::dock:         break; // berths and fuel (space_units.cpp), a rocket's stop (orbital_market.hpp)
            case station_module_kind::shipyard:     break; // building space units (SPACE_FLEETS.md), v0.5.0
            case station_module_kind::power:        break; // a budget term (stations.cpp)
            case station_module_kind::habitation:   break; // a budget term (stations.cpp)
            case station_module_kind::life_support: break; // a budget term, and step 1 above
            case station_module_kind::research:
            case station_module_kind::fuel_depot:
            case station_module_kind::observatory:
            case station_module_kind::comms_relay:
            case station_module_kind::cargo_hold:
            case station_module_kind::market:       break; // retired: no station holds one
            case station_module_kind::truss:        break; // rides in no slot
            }
        }
    }

    // ---- Satellites map their body (3). ---------------------------------------
    {
        struct sat_map { entity_id owner; orbital_node node; };
        std::vector<sat_map> sats;
        for (const auto& [id, a] : w.space_assets) // ascending id
        {
            (void)id;
            if (a.cls != space_asset_class::satellite || a.state != space_asset_state::active
                || solar_storm_satellite_dark(w, a, econ_tick)) // BL-1605: dark in a storm
                continue;
            sats.push_back({a.owner, a.node});
        }
        for (const sat_map& s : sats) // NR-1284: no coverage gate
            rep.survey_regions += survey_map_regions(w, s.owner, space_served_body(s.node),
                                                     quarter_count_this_tick(p.survey_regions_per_quarter, econ_tick));
    }

    // ---- Prospecting (4). ---------------------------------------------------
    // BL-1820 (prospecting pace; DISCOVERY.md § Mapping, then prospecting): per
    // (owner, body) with a prospector on the ground, ascending, the month's rate
    // (`prospect_rate_at`: prospectors plus satellites) of seeded draws among
    // the owner's wholly mapped, unprospected provinces. Never ahead of mapping. A
    // refusal for want of mapped ground counts each prospector there as refused.
    {
        std::set<std::pair<entity_id, entity_id>> groups; // (owner, body), ordered
        for (const auto& [id, a] : w.space_assets) // ascending id
        {
            (void)id;
            if (a.cls == space_asset_class::rover && a.state == space_asset_state::active
                && a.node.kind == orbital_node_kind::surface)
                groups.insert({a.owner, a.node.body});
        }
        for (const auto& [owner, body] : groups)
        {
            const space_prospect_rate_info ri = prospect_rate_at(w, owner, body, p, econ_tick);
            for (int k = 0; k < ri.rate; ++k)
            {
                const survey_prospect_result pr = survey_prospect_province(w, owner, body, nullptr, econ_tick);
                if (pr == survey_prospect_result::prospected)
                    ++rep.prospected_provinces;
                else
                {
                    if (pr == survey_prospect_result::not_mapped)
                        rep.prospect_unmapped += ri.rovers;
                    break;
                }
            }
        }
    }

    if (out)
        *out = rep;
}
