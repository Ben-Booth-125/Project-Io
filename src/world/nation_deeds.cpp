#include "nation_deeds.hpp"

#include "components.hpp"
#include "digitisation_tree_data.hpp"
#include "economy_system.hpp"
#include "recipe_registry.hpp"
#include "workforce.hpp"
#include "world.hpp"

#include <algorithm>

namespace {

/// The quest rows, read once: what each counter must reach. The store check holds every counter
/// to one quest, so a counter has one count and one length.
struct counter_need
{
    int count = 0, months = 0; ///< 0 months: no quest reads it.
};

const std::array<counter_need, deed_counter_count>& counter_needs()
{
    static const std::array<counter_need, deed_counter_count> k = [] {
        std::array<counter_need, deed_counter_count> out{};
        for (const io::dg::deed& d : io::dg::deeds)
            if (deed_counter c{}; d.months > 0 && parse_deed_counter(d.measure, c))
                out[static_cast<std::size_t>(c)] = { d.count, d.months };
        return out;
    }();
    return k;
}

/// The Mines and Oil Platforms, by PRODUCTION.md's own table (§ Extraction buildings), and so
/// exactly the ground the quest's bonus pays on. A stone quarry, a pit, a farm or a well is neither.
bool is_mine_or_platform(const building_component& b)
{
    if (b.type != building_type::extraction_site)
        return false;
    switch (b.target_resource)
    {
        case resource_type::iron_ore:
        case resource_type::coal:
        case resource_type::silica:
        case resource_type::copper_ore:
        case resource_type::rare_earth_ore:
        case resource_type::peat:
        case resource_type::petroleum: return true;
        default: return false;
    }
}

bool counts_for(const recipe_registry& reg, const building_component& b, deed_counter c)
{
    if (c == deed_counter::mines_staffed)
        return is_mine_or_platform(b);
    if (b.type != building_type::processing_facility)
        return false;
    const recipe* rc = reg.get_recipe(b.recipe);
    if (rc == nullptr)
        return false;
    return (c == deed_counter::computer_works_staffed && rc->group == "Computer Works")
        || (c == deed_counter::propellant_plants_staffed && rc->group == "Propellant Plant");
}

} // namespace

bool nation_deed_record::empty() const
{
    return marks == 0 && std::all_of(months.begin(), months.end(), [](std::uint16_t m) { return m == 0; });
}

bool parse_deed_counter(std::string_view key, deed_counter& out)
{
    static constexpr std::array<std::string_view, deed_counter_count> k{
        "mines_staffed", "computer_works_staffed", "propellant_plants_staffed", "land_units_supplied" };
    const auto it = std::find(k.begin(), k.end(), key);
    if (it == k.end())
        return false;
    out = static_cast<deed_counter>(it - k.begin());
    return true;
}

bool parse_deed_mark(std::string_view key, deed_mark& out)
{
    static constexpr std::array<std::string_view, deed_mark_count> k{ "rocket_delivered", "war_won" };
    const auto it = std::find(k.begin(), k.end(), key);
    if (it == k.end())
        return false;
    out = static_cast<deed_mark>(it - k.begin());
    return true;
}

void mark_deed(world& w, entity_id nation, deed_mark m)
{
    if (w.nations.count(nation) != 0 && m < deed_mark::count)
        w.nation_deeds[nation].marks |= 1u << static_cast<unsigned>(m);
}

bool building_fully_staffed(const world& w, const economy_report& report, entity_id id,
                            const building_component& b)
{
    if (b.ticks_remaining > 0 || b.decommissioned || b.state_idle || b.workforce_target < workforce_target_max
        || !(b.workforce_assigned > 0.0f))
        return false;
    const auto git = report.building_labour.find(id);
    const auto tit = w.tiles.find(b.tile);
    if (git == report.building_labour.end() || tit == w.tiles.end())
        return false;
    // The grant is kept after the body's habitability rescale. Undone here: the question is
    // whether the workers came, not how well the air lets them work.
    // A loaded save restores the grants without the habitability, so it is derived where missing.
    const float eff = workforce_efficiency(growth_body_habitability(w, &report, tit->second.body));
    return git->second >= 0.995f * eff; // the building card's own "short of workers" line
}

int deed_counter_now(const world& w, const recipe_registry& reg, const economy_report& report,
                     entity_id nation, deed_counter c)
{
    int n = 0;
    if (c == deed_counter::land_units_supplied)
    {
        const auto fed = [nation](const unit_component& u) {
            return u.owner == nation && u.count > 0 && u.supply_factor_permille >= 1000;
        };
        for (const auto& [uid, u] : w.units) // a count: the walk order cannot matter
            n += fed(u) ? 1 : 0;
        for (const auto& [sid, s] : w.ships) // units aboard stand outside w.units, still the nation's
            for (const auto& [uid, u] : s.aboard)
                n += fed(u) ? 1 : 0;
        return n;
    }
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end())
        return 0;
    for (const entity_id bid : nit->second.state_assets)
    {
        const auto bit = w.buildings.find(bid);
        if (bit != w.buildings.end() && counts_for(reg, bit->second, c)
            && building_fully_staffed(w, report, bid, bit->second))
            ++n;
    }
    return n;
}

void advance_deeds(world& w, const recipe_registry& reg, const economy_report& report)
{
    if (w.settle_build_gate)
        return; // play starts every run at 0
    std::vector<entity_id> ids;
    for (const auto& [nid, nc] : w.nations)
        if (!nc.ended)
            ids.push_back(nid);
    std::sort(ids.begin(), ids.end());
    for (const entity_id nid : ids)
        for (std::size_t i = 0; i < deed_counter_count; ++i)
        {
            const counter_need need = counter_needs()[i];
            if (need.months <= 0)
                continue;
            const auto rit = w.nation_deeds.find(nid);
            const int  had = rit != w.nation_deeds.end() ? rit->second.months[i] : 0;
            if (had >= need.months)
                continue; // done, and done for good
            const bool held = deed_counter_now(w, reg, report, nid, static_cast<deed_counter>(i)) >= need.count;
            // An entry is made only when there is something to hold.
            if (held)
                w.nation_deeds[nid].months[i] = static_cast<std::uint16_t>(had + 1);
            else if (had > 0)
                w.nation_deeds[nid].months[i] = 0;
        }
}

std::vector<deed_progress> deed_progress_of(const world& w, entity_id nation, int node)
{
    static const nation_deed_record none{};
    const auto it = w.nation_deeds.find(nation);
    const nation_deed_record& rec = it != w.nation_deeds.end() ? it->second : none;
    std::vector<deed_progress> out;
    for (const io::dg::deed& d : io::dg::deeds)
    {
        if (d.node != node)
            continue;
        deed_progress p;
        deed_counter  c{};
        deed_mark     m{};
        if (d.months > 0 && parse_deed_counter(d.measure, c))
        {
            p.id     = static_cast<std::uint8_t>(c);
            p.count  = d.count;
            p.length = d.months;
            p.months = std::min<int>(rec.months[static_cast<std::size_t>(c)], d.months);
            p.met    = p.months >= d.months;
        }
        else if (d.months == 0 && parse_deed_mark(d.measure, m))
        {
            p.mark = true;
            p.id   = static_cast<std::uint8_t>(m);
            p.met  = rec.has(m);
        }
        else
            continue; // nation_tech_harness holds every row to a known measure
        out.push_back(p);
    }
    return out;
}
