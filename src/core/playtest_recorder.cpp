// BL-1747 (virtual playtest): the monthly recorder. See playtest_recorder.hpp.

#include "core/playtest_recorder.hpp"

#include "ui/presentation.hpp" // building_type_name
#include "world/building_profit.hpp"
#include "world/import_rule.hpp"
#include "world/campaign_settle.hpp"
#include "world/components.hpp"
#include "world/economy_system.hpp"
#include "world/nation_step.hpp"
#include "world/nation_tech.hpp"
#include "world/recipe_registry.hpp"
#include "world/resource_names.hpp"
#include "world/space_assets.hpp"
#include "world/space_tech_keys.hpp"
#include "world/space_units.hpp"
#include "world/stations.hpp"
#include "world/war.hpp"
#include "world/world.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace {

// Per-nation monthly fields, in column order. Money is credits for the month.
enum nation_field : int
{
    nf_treasury, nf_income, nf_expenditure, nf_maintenance, nf_wages, nf_upkeep, nf_research,
    nf_taxes, nf_refunds, nf_net, nf_gdp, nf_population_k, nf_men, nf_units, nf_buildings,
    nf_building_sites, nf_capex, nf_provinces, nf_tech_held, nf_rp_pool, nf_tax_tier, nf_discontent,
    nf_count
};
const char* const k_nation_fields[nf_count] = {
    "treasury", "income", "expenditure", "maintenance", "wages", "upkeep", "research",
    "taxes", "refunds", "net", "gdp", "population_k", "men", "units", "buildings",
    "building_sites", "capex", "provinces", "tech_held", "rp_pool", "tax_tier", "discontent"};

enum world_field : int
{
    wf_price_index, wf_priced_goods, wf_proc_active, wf_proc_starved, wf_proc_idle, wf_ext_active,
    wf_ext_idle, wf_ext_exhausted, wf_wars_active, wf_province_changes, wf_buildings_completed,
    wf_buildings_ended, wf_count
};
const char* const k_world_fields[wf_count] = {
    "price_index", "priced_goods", "proc_active", "proc_starved", "proc_idle", "ext_active",
    "ext_idle", "ext_exhausted", "wars_active", "province_changes", "buildings_completed",
    "buildings_ended"};

// Per good, per month, over every market (the public aggregates any rival
// reads, MARKETS.md): listed supply, posted demand, shelf stock, the
// demand-weighted price over base, markets whose supply is at least twice their
// demand (the scorer's glut veto ratio), and the extraction sites working it.
enum goods_field : int
{
    gf_supply, gf_demand, gf_inventory, gf_price_ratio, gf_glut_markets, gf_mines, gf_mines_idle,
    gf_mines_active, gf_output, gf_count
};
const char* const k_goods_fields[gf_count] = {
    "supply", "demand", "inventory", "price_ratio", "glut_markets", "mines", "mines_idle",
    "mines_active", "output"};

constexpr int k_age_months[3] = {60, 120, 240};

void put_num(std::ostream& o, double v)
{
    if (!std::isfinite(v)) { o << "null"; return; }
    char buf[40];
    if (v == std::floor(v) && std::fabs(v) < 1e15)
        std::snprintf(buf, sizeof buf, "%.0f", v);
    else
        std::snprintf(buf, sizeof buf, "%.2f", v);
    o << buf;
}

std::string escape(const std::string& s)
{
    std::string out;
    for (const char c : s)
    {
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if (static_cast<unsigned char>(c) < 0x20) out += ' ';
        else out += c;
    }
    return out;
}

bool site_finished(const building_component& b)
{
    return b.ticks_remaining <= 0 && b.days_remaining <= 0;
}

} // namespace

void playtest_recorder::begin(const world& w, const recipe_registry& reg)
{
    m_nations.clear();
    for (const auto& kv : w.nations) m_nations.push_back(kv.first);
    std::sort(m_nations.begin(), m_nations.end());
    for (const entity_id n : m_nations) m_major[n] = is_major_nation(w, n);
    m_series.assign(m_nations.size(), std::vector<std::vector<double>>(nf_count));
    m_world.assign(wf_count, {});
    m_goods.assign(resource_count * gf_count, {});
    m_prev_holder = w.province_holder;
    sample(w, reg, nullptr, 0);
}

void playtest_recorder::after_tick(const world& w, const recipe_registry& reg, const settle_tick_result& t,
                                   int month)
{
    sample(w, reg, &t, month);
}

void playtest_recorder::sample(const world& w, const recipe_registry& reg, const settle_tick_result* t, int month)
{
    m_months = month;
    const std::size_t nn = m_nations.size();
    std::map<entity_id, std::size_t> index;
    for (std::size_t i = 0; i < nn; ++i) index[m_nations[i]] = i;

    std::vector<double> gdp(nn, 0.0), capex(nn, 0.0), men(nn, 0.0), units(nn, 0.0), pop(nn, 0.0);
    std::vector<double> built(nn, 0.0), sites(nn, 0.0), provinces(nn, 0.0);
    double world_row[wf_count] = {};
    std::vector<double> goods_row(resource_count * gf_count, 0.0);
    const auto G = [&](std::size_t r, int f) -> double& { return goods_row[r * gf_count + f]; };

    // --- Buildings: whose, and their month. -------------------------------
    std::map<entity_id, entity_id> owner_of; // building -> nation (state_assets)
    for (const entity_id n : m_nations)
        for (const entity_id bid : w.nations.at(n).state_assets) owner_of[bid] = n;

    std::vector<entity_id> ids;
    ids.reserve(w.buildings.size());
    for (const auto& kv : w.buildings) ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());

    const import_makers_scope import_scope(w, reg); // one walk for every reading below
    for (const entity_id bid : ids)
    {
        const building_component& b = w.buildings.at(bid);
        entity_id owner = null_entity;
        if (const auto oit = owner_of.find(bid); oit != owner_of.end()) owner = oit->second;
        else if (const auto tn = w.tile_to_nation.find(b.tile); tn != w.tile_to_nation.end()) owner = tn->second;

        auto [lit, fresh] = m_buildings.try_emplace(bid);
        building_life& L = lit->second;
        if (fresh)
        {
            L.id       = bid;
            L.type     = static_cast<uint8_t>(b.type);
            L.recipe   = b.recipe;
            L.resource = static_cast<uint8_t>(b.target_resource);
            L.placed_m = month;
        }
        if (L.end_m >= 0) continue;
        L.owner = owner;
        const bool finished = site_finished(b);
        if (b.decommissioned)
        {
            L.end_m = month;
            world_row[wf_buildings_ended] += 1;
            continue;
        }
        if (!finished)
        {
            if (const auto it = index.find(owner); it != index.end()) sites[it->second] += 1;
            L.capex = b.construction_paid;
            continue;
        }
        if (L.done_m < 0)
        {
            L.done_m = month;
            L.capex  = std::max<double>(L.capex, b.construction_paid);
            if (month > 0)
            {
                world_row[wf_buildings_completed] += 1;
                if (const auto it = index.find(owner); it != index.end()) capex[it->second] += L.capex;
            }
        }
        if (const auto it = index.find(owner); it != index.end()) built[it->second] += 1;

        if (t == nullptr) continue; // month 0: no tick report yet
        const building_profit p = estimate_building_reading(w, reg, t->report, bid);
        if (const auto tn = w.tile_to_nation.find(b.tile); tn != w.tile_to_nation.end())
        {   // GDP: the diplomacy ledger's read (estimate_building_profit's revenue on the nation's tiles)
            const building_profit g = estimate_building_profit(w, reg, t->report, bid);
            if (g.has_data)
                if (const auto it = index.find(tn->second); it != index.end()) gdp[it->second] += g.revenue;
        }
        if (p.has_data)
        {
            const int age = month - L.done_m; // months of operation completed, this one included
            L.cum_net += p.net();
            L.max_streak = std::max(L.max_streak, b.loss_streak);
            if (p.net() < 0.0 && b.loss_streak == 0) ++L.months_neg_reset;
            L.cum_revenue += p.revenue;
            ++L.months_run;
            if (age <= 12) L.net_y1 += p.net();
            for (int a = 0; a < 3; ++a)
                if (!L.reached[a] && age >= k_age_months[a])
                {
                    L.reached[a] = true;
                    L.net_at[a]  = L.cum_net;
                    L.idle_at[a] = dial_idled(b) || !(b.workforce_assigned > 0.0f);
                }
        }
        if (const auto rit = t->report.building_row.find(bid); rit != t->report.building_row.end())
        {
            const building_report& r = t->report.buildings[rit->second];
            if (r.active) ++L.months_active;
            if (r.active && p.has_data) L.net_active += p.net();
            if (r.exhausted) ++L.months_exhausted;
            if (!r.active)
            {   // why it stood idle, first reason that holds
                if (dial_idled(b)) ++L.months_dial;
                else if (b.state_idle) ++L.months_unfunded;
                else if (!(b.workforce_assigned > 0.0f)) ++L.months_unstaffed;
                else if (!(r.effective_workforce > 0.0f))
                {
                    ++L.months_nolabour;
                    const auto lf = t->report.logistic_points.fraction.find(bid);
                    if (lf != t->report.logistic_points.fraction.end() && !(lf->second > 0.0f))
                    {
                        ++L.months_nolp;
                        const auto& rows = t->report.logistic_points.buildings; // ascending id
                        const auto rw = std::lower_bound(rows.begin(), rows.end(), bid,
                            [](const lp_building_row& a, entity_id id) { return a.building < id; });
                        if (rw != rows.end() && rw->building == bid && !(rw->coverage > 0.0f)) ++L.months_noreach;
                    }
                }
            }
            if (b.type == building_type::processing_facility)
            {
                if (r.active) world_row[wf_proc_active] += 1;
                else if (r.has_limiting) { world_row[wf_proc_starved] += 1; ++L.months_starved; }
                else world_row[wf_proc_idle] += 1;
            }
            else if (b.type == building_type::extraction_site)
            {
                const std::size_t gr = static_cast<std::size_t>(b.target_resource);
                if (r.active) { G(gr, gf_mines_active) += 1; G(gr, gf_output) += r.output_quantity; }
                if (r.exhausted) world_row[wf_ext_exhausted] += 1;
                else if (r.active) world_row[wf_ext_active] += 1;
                else world_row[wf_ext_idle] += 1;
            }
        }
        else if ((b.type == building_type::extraction_site || b.type == building_type::processing_facility) && b.state_idle)
            ++L.months_unfunded; // the treasury left it unfunded: no production row
        else if (b.type == building_type::extraction_site || b.type == building_type::processing_facility)
            ++L.months_norow;
    }
    // A building gone from the store has ended too.
    for (auto& [bid, L] : m_buildings)
        if (L.end_m < 0 && w.buildings.count(bid) == 0)
        {
            L.end_m = month;
            world_row[wf_buildings_ended] += 1;
        }

    // --- Population, units, provinces. ------------------------------------
    for (const auto& [cid, pc] : w.population_centres)
    {
        const auto tit = w.population_centre_tile.find(cid);
        if (tit == w.population_centre_tile.end()) continue;
        const auto nt = w.tile_to_nation.find(tit->second);
        if (nt == w.tile_to_nation.end()) continue;
        if (const auto it = index.find(nt->second); it != index.end()) pop[it->second] += pc.population;
    }
    for (const auto& [uid, u] : w.units)
        if (const auto it = index.find(u.owner); it != index.end())
        {
            men[it->second] += u.count;
            units[it->second] += 1;
        }
    for (const entity_id h : w.province_holder)
        if (const auto it = index.find(h); it != index.end()) provinces[it->second] += 1;

    // --- Wars: open, close, and the provinces that changed hands. ----------
    for (const auto& [pair, wr] : w.wars)
        if (m_open_wars.count(pair) == 0)
        {
            war_life L;
            L.declarer = wr.declarer;
            L.defender = wr.defender;
            L.open_m   = month;
            m_open_wars[pair] = m_wars.size();
            m_wars.push_back(L);
        }
    for (auto it = m_open_wars.begin(); it != m_open_wars.end();)
    {
        war_life& L = m_wars[it->second];
        const auto wit = w.wars.find(it->first);
        if (wit == w.wars.end())
        {
            L.close_m = month;
            it = m_open_wars.erase(it);
            continue;
        }
        L.declarer_men_lost   = wit->second.declarer_men_lost;
        L.defender_men_lost   = wit->second.defender_men_lost;
        L.declarer_exhaustion = wit->second.declarer_exhaustion;
        L.defender_exhaustion = wit->second.defender_exhaustion;
        ++it;
    }
    world_row[wf_wars_active] = static_cast<double>(w.wars.size());
    if (m_prev_holder.size() == w.province_holder.size())
        for (std::size_t p = 0; p < w.province_holder.size(); ++p)
        {
            const entity_id was = m_prev_holder[p], now = w.province_holder[p];
            if (was == now) continue;
            world_row[wf_province_changes] += 1;
            for (const auto& [pair, wi] : m_open_wars)
            {
                war_life& L = m_wars[wi];
                if (was == L.defender && now == L.declarer) ++L.provinces_to_declarer;
                else if (was == L.declarer && now == L.defender) ++L.provinces_to_defender;
            }
        }
    m_prev_holder = w.province_holder;

    // --- Price index: mean of price / base price over every priced good. --
    {
        std::vector<entity_id> mids;
        for (const auto& kv : w.markets) mids.push_back(kv.first);
        std::sort(mids.begin(), mids.end());
        double sum = 0.0;
        int    k   = 0;
        for (const entity_id mid : mids)
        {
            const market_component& m = w.markets.at(mid);
            for (std::size_t r = 0; r < resource_count; ++r)
                if (m.price[r] > 0.0f && m.base_price[r] > 0.0f)
                {
                    sum += static_cast<double>(m.price[r]) / static_cast<double>(m.base_price[r]);
                    ++k;
                }
        }
        world_row[wf_price_index]  = k > 0 ? sum / k : 0.0;
        world_row[wf_priced_goods] = k;
    }

    // --- Space firsts and ends. --------------------------------------------
    std::map<entity_id, bool> launched, stationed, far_unit;
    for (const auto& [sid, a] : w.space_assets) launched[a.owner] = true;
    for (const auto& [sid, st] : w.stations) stationed[st.owner] = true;
    for (const auto& [uid, u] : w.space_units) far_unit[u.owner] = true;

    for (std::size_t i = 0; i < nn; ++i)
    {
        const entity_id n = m_nations[i];
        const nation_component& nc = w.nations.at(n);
        firsts& F = m_firsts[n];
        if (F.rocketry < 0 && nation_has_mechanic(w, n, space_keys::dispatch)) F.rocketry = month;
        if (F.pad < 0)
        {
            const entity_id hb = space_home_body_of(w, n);
            if (hb != null_entity && space_has_staffed_pad(w, n, hb)) F.pad = month;
        }
        if (F.launch < 0 && launched.count(n) != 0) F.launch = month;
        if (F.station < 0 && stationed.count(n) != 0) F.station = month;
        if (F.far_unit < 0 && far_unit.count(n) != 0) F.far_unit = month;
        if (F.ended < 0 && nc.ended) F.ended = month;

        double row[nf_count] = {};
        row[nf_treasury] = nc.treasury;
        if (t != nullptr && !nc.returns.empty())
        {
            const quarterly_return& r = nc.returns.back(); // the month's filed return (BL-1642)
            row[nf_income] = r.income;           row[nf_expenditure] = r.expenditure;
            row[nf_maintenance] = r.maintenance; row[nf_wages] = r.wages;
            row[nf_upkeep] = r.upkeep;           row[nf_research] = r.research;
            row[nf_taxes] = r.taxes;             row[nf_refunds] = r.refunds;
            row[nf_net] = r.net;
        }
        row[nf_gdp]            = gdp[i];
        row[nf_population_k]   = pop[i];
        row[nf_men]            = men[i];
        row[nf_units]          = units[i];
        row[nf_buildings]      = built[i];
        row[nf_building_sites] = sites[i];
        row[nf_capex]          = capex[i];
        row[nf_provinces]      = provinces[i];
        if (const auto tit = w.nation_tech.find(n); tit != w.nation_tech.end())
        {
            row[nf_tech_held] = static_cast<double>(tit->second.held.count());
            row[nf_rp_pool]   = static_cast<double>(tit->second.pool_milli) / 1000.0;
        }
        row[nf_tax_tier]   = nc.tax_tier;
        row[nf_discontent] = nation_discontent(w, n);
        for (int f = 0; f < nf_count; ++f) m_series[i][f].push_back(row[f]);
    }
    // --- Goods: the markets' public aggregates, and the sites working each. ----
    for (const auto& [bid, b] : w.buildings)
    {
        if (b.type != building_type::extraction_site || !site_finished(b)) continue;
        const std::size_t gr = static_cast<std::size_t>(b.target_resource);
        G(gr, b.decommissioned ? gf_mines_idle : gf_mines) += 1;
    }
    {
        std::vector<double> wsum(resource_count, 0.0);
        for (const auto& [mid, m] : w.markets)
            for (std::size_t r = 0; r < resource_count; ++r)
            {
                G(r, gf_supply) += m.supply[r];
                G(r, gf_demand) += m.demand[r];
                G(r, gf_inventory) += m.inventory[r];
                if (m.demand[r] > 0.0f && m.supply[r] >= 2.0f * m.demand[r]) G(r, gf_glut_markets) += 1;
                if (m.base_price[r] > 0.0f && m.demand[r] > 0.0f && std::isfinite(m.price[r]))
                {
                    G(r, gf_price_ratio) += m.demand[r] * (m.price[r] / m.base_price[r]);
                    wsum[r] += m.demand[r];
                }
            }
        for (std::size_t r = 0; r < resource_count; ++r)
            G(r, gf_price_ratio) = wsum[r] > 0.0 ? G(r, gf_price_ratio) / wsum[r] : 0.0;
    }
    for (std::size_t i = 0; i < goods_row.size(); ++i) m_goods[i].push_back(goods_row[i]);

    for (int f = 0; f < wf_count; ++f) m_world[f].push_back(world_row[f]);
}

void playtest_recorder::write_json(std::ostream& o, const recipe_registry& reg) const
{
    o << "{\n    \"schema\": \"playtest/1\", \"months\": " << m_months
      << ", \"month_zero\": \"the settled world before the first live tick; flows are 0 there\"";

    o << ",\n    \"nation_fields\": [";
    for (int f = 0; f < nf_count; ++f) o << (f ? ", " : "") << "\"" << k_nation_fields[f] << "\"";
    o << "],\n    \"nations\": [";
    for (std::size_t i = 0; i < m_nations.size(); ++i)
    {
        const entity_id n = m_nations[i];
        const firsts& F = m_firsts.at(n);
        o << (i ? ",\n" : "\n") << "      {\"id\": " << n << ", \"major\": " << (m_major.at(n) ? "true" : "false")
          << ", \"firsts\": {\"rocketry\": " << F.rocketry << ", \"pad\": " << F.pad << ", \"launch\": " << F.launch
          << ", \"station\": " << F.station << ", \"far_unit\": " << F.far_unit << ", \"ended\": " << F.ended
          << "},\n       \"series\": [";
        for (int f = 0; f < nf_count; ++f)
        {
            o << (f ? ",\n        [" : "\n        [");
            const std::vector<double>& s = m_series[i][f];
            for (std::size_t m = 0; m < s.size(); ++m) { if (m) o << ","; put_num(o, s[m]); }
            o << "]";
        }
        o << "]}";
    }
    o << "\n    ],\n    \"world_fields\": [";
    for (int f = 0; f < wf_count; ++f) o << (f ? ", " : "") << "\"" << k_world_fields[f] << "\"";
    o << "],\n    \"world\": [";
    for (int f = 0; f < wf_count; ++f)
    {
        o << (f ? ",\n      [" : "\n      [");
        for (std::size_t m = 0; m < m_world[f].size(); ++m) { if (m) o << ","; put_num(o, m_world[f][m]); }
        o << "]";
    }

    o << "\n    ],\n    \"building_fields\": [\"id\", \"kind\", \"what\", \"owner\", \"placed_m\", \"done_m\", "
         "\"end_m\", \"capex\", \"net_y1\", \"net_5y\", \"net_10y\", \"net_20y\", \"net_total\", \"revenue_total\", "
         "\"months_run\", \"months_active\", \"months_starved\", \"net_active\", \"months_dial\", "
         "\"months_unfunded\", \"months_unstaffed\", \"idle_10y\", \"months_exhausted\", \"months_norow\", \"months_nolabour\", \"months_nolp\", \"months_noreach\", \"max_streak\", \"months_neg_reset\"],\n    \"buildings\": [";
    bool first = true;
    for (const auto& [bid, L] : m_buildings)
    {
        const building_type bt = static_cast<building_type>(L.type);
        std::string what;
        if (bt == building_type::extraction_site)
            what = resource_names::name_of(static_cast<resource_type>(L.resource));
        else if (bt == building_type::processing_facility)
        {
            const recipe* rc = L.recipe != no_recipe ? reg.get_recipe(L.recipe) : nullptr;
            what = rc != nullptr ? rc->name : "no_recipe";
        }
        o << (first ? "\n      [" : ",\n      [") << L.id << ",\"" << escape(ui::building_type_name(bt)) << "\",\""
          << escape(what) << "\"," << L.owner << "," << L.placed_m << "," << L.done_m << "," << L.end_m << ",";
        first = false;
        put_num(o, L.capex);  o << ",";
        put_num(o, L.net_y1); o << ",";
        for (int a = 0; a < 3; ++a) { if (L.reached[a]) put_num(o, L.net_at[a]); else o << "null"; o << ","; }
        put_num(o, L.cum_net);     o << ",";
        put_num(o, L.cum_revenue); o << ",";
        o << L.months_run << "," << L.months_active << "," << L.months_starved << ",";
        put_num(o, L.net_active); o << ",";
        o << L.months_dial << "," << L.months_unfunded << "," << L.months_unstaffed << ","
          << (L.reached[1] ? (L.idle_at[1] ? "1" : "0") : "null") << ","
          << L.months_exhausted << "," << L.months_norow << "," << L.months_nolabour << "," << L.months_nolp << "," << L.months_noreach << "," << L.max_streak << "," << L.months_neg_reset << "]";
    }

    // The catalogue a "never built" list is read against: every recipe the
    // registry holds, and every resource an extraction site may target.
    o << "\n    ],\n    \"recipes\": [";
    for (std::size_t i = 0; i < reg.recipe_count(); ++i)
    {
        const recipe* rc = reg.get_recipe(static_cast<uint16_t>(i));
        o << (i ? ", " : "") << "\"" << escape(rc != nullptr ? rc->name : "") << "\"";
    }
    o << "],\n    \"resources\": [";
    for (std::size_t r = 0; r < resource_count; ++r)
        o << (r ? ", " : "") << "\"" << escape(resource_names::name_of(static_cast<resource_type>(r))) << "\"";

    o << "],\n    \"goods_fields\": [";
    for (int f = 0; f < gf_count; ++f) o << (f ? ", " : "") << "\"" << k_goods_fields[f] << "\"";
    o << "],\n    \"goods\": [";
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        o << (r ? ",\n      [" : "\n      [");
        for (int f = 0; f < gf_count; ++f)
        {
            o << (f ? ", [" : "[");
            const std::vector<double>& s = m_goods[r * gf_count + f];
            for (std::size_t m = 0; m < s.size(); ++m) { if (m) o << ","; put_num(o, s[m]); }
            o << "]";
        }
        o << "]";
    }
    o << "],\n    \"wars\": [";
    for (std::size_t i = 0; i < m_wars.size(); ++i)
    {
        const war_life& L = m_wars[i];
        o << (i ? ",\n" : "\n") << "      {\"declarer\": " << L.declarer << ", \"defender\": " << L.defender
          << ", \"open_m\": " << L.open_m << ", \"close_m\": " << L.close_m
          << ", \"declarer_men_lost\": " << L.declarer_men_lost << ", \"defender_men_lost\": " << L.defender_men_lost
          << ", \"provinces_to_declarer\": " << L.provinces_to_declarer
          << ", \"provinces_to_defender\": " << L.provinces_to_defender << ", \"declarer_exhaustion\": ";
        put_num(o, L.declarer_exhaustion);
        o << ", \"defender_exhaustion\": ";
        put_num(o, L.defender_exhaustion);
        o << "}";
    }
    o << "\n    ]\n  }";
}
