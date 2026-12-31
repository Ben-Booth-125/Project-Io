// recruits.cpp — BL-1463 (MILITARY.md § Recruits, Ben 2026-10-30). See recruits.hpp.

#include "recruits.hpp"
#include "economy_system.hpp" // BL-1423: unit_supply_need - the supply bill a refill plans after

#include "air_combat.hpp"      // air_roster_table
#include "army_groups.hpp"     // prune_army_groups
#include "carried_supplies.hpp" // carried_stock_goods - a conscript's first fill
#include "nation_tech.hpp"      // nation_has_mechanic - the conscript training techs
#include "shq.hpp"              // shq_take - what the SHQ gives a call-up
#include "war.hpp"              // war_side
#include "components.hpp"
#include "logistic_points.hpp" // lp_tick::supply_share
#include "lp_bill.hpp"         // BL-1843: lp_quote_unit, the haul weights - a refill plans its haul
#include "recipe_registry.hpp"
#include "sea_combat.hpp"      // ship_crew - the men a nation's ships hold
#include "space_assets.hpp"    // space_home_body_of - the towns a nation recruits from
#include "unit_designs.hpp"    // BL-1423: kit_goods, unit_land_class - a refill's equipment
#include "unit_roster.hpp"     // hire_batch_manpower
#include "world.hpp"

#include <algorithm>

#include <cmath>
#include <limits>
#include <cstdio>
#include <map>

namespace {

/// A base of theatre @p t that makes recruits this quarter: complete, not idled by its
/// owner, not idled by the state's funding plan.
bool base_makes(const building_component& b, recruit_theatre t)
{
    const building_type want = t == recruit_theatre::land ? building_type::military_base
                             : t == recruit_theatre::air  ? building_type::airbase
                                                          : building_type::port;
    return b.type == want && b.ticks_remaining <= 0 && !b.decommissioned && !b.state_idle;
}

int rate_of(const recipe_registry& reg, recruit_theatre t)
{
    const recruit_params& rp = reg.military().recruits;
    return std::max(0, t == recruit_theatre::land ? rp.land_per_base
                     : t == recruit_theatre::air  ? rp.air_per_base
                                                  : rp.sea_per_port);
}

int32_t* pool_of(nation_component& n, recruit_theatre t)
{
    return t == recruit_theatre::land ? &n.land_recruits
         : t == recruit_theatre::air  ? &n.air_recruits
                                      : &n.sea_recruits;
}

/// @p nation's running bases of theatre @p t, ascending building id.
std::vector<entity_id> bases_of(const world& w, const nation_component& n, recruit_theatre t)
{
    std::vector<entity_id> out;
    for (const entity_id bid : n.state_assets)
    {
        const auto bit = w.buildings.find(bid);
        if (bit != w.buildings.end() && base_makes(bit->second, t))
            out.push_back(bid);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

/// Take @p n heads from @p p (n <= its available heads): the carry takes them, and each
/// whole thousand comes off `population`. Returns the thousands lost.
int take_heads(population_centre_component& p, int64_t n)
{
    const int64_t carry = static_cast<int64_t>(p.recruit_heads_taken) + n;
    const int64_t lost  = carry / 1000;
    p.population        = static_cast<int>(static_cast<int64_t>(p.population) - lost);
    p.recruit_heads_taken = static_cast<int32_t>(carry % 1000);
    return static_cast<int>(lost);
}

int share_permille(const recipe_registry& reg, recruit_theatre t)
{
    const recruit_params& rp = reg.military().recruits;
    return std::clamp(t == recruit_theatre::land ? rp.land_share_permille
                      : t == recruit_theatre::air  ? rp.air_share_permille
                                                   : rp.sea_share_permille, 0, k_recruit_share_max_permille);
}

/// What a nation's manpower limit is read off: the towns it recruits from, and its men
/// serving by theatre (land, air, sea).
struct manpower
{
    std::vector<entity_id> centres; ///< ascending id
    int64_t people = 0;
    std::array<int64_t, 3> serving{};
};

/// Every nation's, or @p only's alone. One walk of the centres, units, musters, wings and
/// ships; the sums are integers, so no store's order reaches them.
std::map<entity_id, manpower> read_manpower(const world& w, const recipe_registry& reg, entity_id only = null_entity)
{
    std::map<entity_id, manpower> out;
    const auto of = [&](entity_id n) -> manpower* {
        if (n == null_entity || (only != null_entity && n != only) || w.nations.find(n) == w.nations.end())
            return nullptr;
        return &out[n];
    };
    std::map<entity_id, entity_id> home; // nation -> home body
    for (const auto& [cid, tile] : w.population_centre_tile)
    {
        const auto cit = w.population_centres.find(cid);
        const auto nit = w.tile_to_nation.find(tile);
        const auto tit = w.tiles.find(tile);
        if (cit == w.population_centres.end() || nit == w.tile_to_nation.end() || tit == w.tiles.end()
            || (only != null_entity && nit->second != only))
            continue;
        const int64_t heads = centre_heads_available(cit->second);
        manpower* m = heads > 0 ? of(nit->second) : nullptr;
        if (m == nullptr)
            continue;
        auto hit = home.find(nit->second);
        if (hit == home.end())
            hit = home.emplace(nit->second, space_home_body_of(w, nit->second)).first;
        if (hit->second != null_entity && tit->second.body != hit->second)
            continue; // an off-world town's people are not the home bases' to take
        m->centres.push_back(cid);
        m->people += heads;
    }
    for (auto& [nid, m] : out)
        std::sort(m.centres.begin(), m.centres.end());
    for (const auto& [uid, u] : w.units)
        if (manpower* m = u.conscript_permille > 0 ? nullptr : of(u.owner)) // conscripts fill no recruits' place
            m->serving[0] += unit_personnel(u);
    for (const muster_order& o : w.musters)
        if (manpower* m = of(o.owner))
            m->serving[0] += hire_unit_recruits(o.unit_type);
    for (const auto& [wid, wg] : w.wings)
        if (manpower* m = of(wg.owner))
        {
            const int64_t crew    = wing_crew(reg, wg.type);
            const int64_t missing = std::clamp<int64_t>(int64_t{k_wing_hp_full} - wg.hp_ppm, 0, k_wing_hp_full);
            m->serving[1] += crew - (missing * crew + k_wing_hp_full - 1) / k_wing_hp_full; // as a refill reads it
        }
    for (const auto& [sid, s] : w.ships)
        if (manpower* m = of(s.owner))
            m->serving[2] += ship_crew(reg, s.type);
    return out;
}

/// The most theatre @p t's pool takes in, off @p m.
int pool_limit(const recipe_registry& reg, const nation_component& n, const manpower& m, recruit_theatre t)
{
    const int64_t total = m.people + m.serving[0] + m.serving[1] + m.serving[2] + std::max(0, n.land_recruits)
                        + std::max(0, n.air_recruits) + std::max(0, n.sea_recruits);
    const int64_t limit = total / 1000 * share_permille(reg, t) + total % 1000 * share_permille(reg, t) / 1000;
    return static_cast<int>(std::clamp<int64_t>(limit - m.serving[static_cast<std::size_t>(t)], 0, k_recruit_pool_max));
}

/// Take @p want heads (at most the towns' people) from @p m's centres, each in proportion to
/// the heads it has left: whole heads, the odd ones to the largest remainders, ties to the
/// lowest id. Returns the thousands lost. Drawn 2^20 heads at a time, so want x heads (a
/// centre's under 2^41) stays inside int64 whatever a save holds.
int draw_from_towns(world& w, manpower& m, int64_t want)
{
    if (constexpr int64_t part = int64_t{1} << 20; want > part)
    {
        int lost = 0;
        for (int64_t left = want; left > 0; left -= part)
            lost += draw_from_towns(w, m, std::min(left, part));
        return lost;
    }
    struct share { entity_id id; int64_t take; int64_t rest; };
    std::vector<share> shares;
    shares.reserve(m.centres.size());
    int64_t given = 0;
    for (const entity_id cid : m.centres)
    {
        const int64_t heads = centre_heads_available(w.population_centres.at(cid));
        const int64_t q = want * heads / m.people;
        shares.push_back({cid, q, want * heads % m.people});
        given += q;
    }
    std::vector<std::size_t> order(shares.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(),
                     [&](std::size_t a, std::size_t b) { return shares[a].rest > shares[b].rest; });
    for (std::size_t i = 0; i < order.size() && given < want; ++i, ++given)
        ++shares[order[i]].take; // rest > 0 here, so the town has the head to give
    int lost = 0;
    for (const share& s : shares)
        if (s.take > 0)
            lost += take_heads(w.population_centres.at(s.id), s.take);
    m.people -= want;
    return lost;
}

} // namespace

int hire_unit_recruits(uint16_t row)
{
    // BL-1748: a hire musters its class's establishment (advance_musters) and spends
    // each element's recruits - 1000 for a rifle unit, 200 for a tank unit.
    return row_hire_recruits(row);
}

int wing_crew(const recipe_registry& reg, uint16_t row)
{
    const auto& table = air_roster_table();
    if (row >= table.size())
        return 0;
    return std::max(0, reg.military().air.cls[static_cast<std::size_t>(table[row].cls)].crew);
}

int recruit_pool(const world& w, entity_id nation, recruit_theatre t)
{
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end())
        return 0;
    return t == recruit_theatre::land ? nit->second.land_recruits
         : t == recruit_theatre::air  ? nit->second.air_recruits
                                      : nit->second.sea_recruits;
}

int recruit_quarter_output(const world& w, const recipe_registry& reg, entity_id nation,
                           recruit_theatre t)
{
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end())
        return 0;
    const int64_t out = static_cast<int64_t>(bases_of(w, nit->second, t).size()) * rate_of(reg, t);
    return static_cast<int>(std::min<int64_t>(out, k_recruit_pool_max));
}

int64_t nation_people_heads(const world& w, entity_id nation)
{
    const recipe_registry none{}; // the people are read off the towns alone
    const auto all = read_manpower(w, none, nation);
    const auto it  = all.find(nation);
    return it == all.end() ? 0 : it->second.people;
}

int64_t recruits_serving(const world& w, const recipe_registry& reg, entity_id nation, recruit_theatre t)
{
    const auto all = read_manpower(w, reg, nation);
    const auto it  = all.find(nation);
    return it == all.end() ? 0 : it->second.serving[static_cast<std::size_t>(t)];
}

int recruit_cap(const world& w, const recipe_registry& reg, entity_id nation, recruit_theatre t)
{
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end())
        return 0;
    const auto all = read_manpower(w, reg, nation);
    const auto it  = all.find(nation);
    return pool_limit(reg, nit->second, it == all.end() ? manpower{} : it->second, t);
}

int64_t centre_heads_available(const population_centre_component& p)
{
    if (p.razed || p.population <= 0)
        return 0;
    return std::max<int64_t>(0, static_cast<int64_t>(p.population) * 1000 - p.recruit_heads_taken);
}

std::string recruit_shortfall_text(int need, int held)
{
    char buf[96];
    std::snprintf(buf, sizeof buf, "Needs %d recruits; the pool holds %d", need, held);
    return buf;
}

recruitment_tick run_recruitment(world& w, const recipe_registry& reg)
{
    recruitment_tick out;
    if (w.nations.empty() || w.buildings.empty())
        return out;

    std::vector<entity_id> nids;
    nids.reserve(w.nations.size());
    for (const auto& [nid, nc] : w.nations)
        nids.push_back(nid);
    std::sort(nids.begin(), nids.end());

    std::map<entity_id, manpower> power = read_manpower(w, reg);

    for (const entity_id nid : nids)
    {
        nation_component& nc = w.nations.at(nid);
        recruitment_row row;
        row.nation = nid;
        bool any_base = false;
        for (const recruit_theatre t :
             {recruit_theatre::land, recruit_theatre::air, recruit_theatre::sea})
        {
            const std::vector<entity_id> bases = bases_of(w, nc, t);
            if (bases.empty())
                continue;
            any_base = true;
            // BL-1642 (the tick is a month): the rate is authored a QUARTER and each
            // month grants its share (quarter_count_this_tick: 50 -> 16, 17, 17), so a
            // quarter makes exactly the ruling's count.
            const int quarter_rate = rate_of(reg, t);
            const int rate = quarter_count_this_tick(quarter_rate, w.current_econ_tick);
            int32_t* pool = pool_of(nc, t);
            // AT THE LIMIT IT TAKES NO MORE: what its bases make, as far as there is room.
            const int64_t room = std::max<int64_t>(0, int64_t{pool_limit(reg, nc, power[nid], t)} - *pool);
            const int64_t want = std::min<int64_t>(static_cast<int64_t>(bases.size()) * rate, room);
            manpower&     m    = power.at(nid);
            const int64_t take = std::min(want, m.people);
            if (take > 0)
            {
                out.centres_lost_thousand += draw_from_towns(w, m, take);
                out.heads_taken += take;
                *pool += static_cast<int32_t>(take);
            }
            const int made = static_cast<int>(take), shortfall = static_cast<int>(want - take);
            (t == recruit_theatre::land ? row.land_made
             : t == recruit_theatre::air ? row.air_made : row.sea_made)   = made;
            (t == recruit_theatre::land ? row.land_short
             : t == recruit_theatre::air ? row.air_short : row.sea_short) = shortfall;
        }
        if (any_base)
            out.nations.push_back(row);
    }
    return out;
}

// --- Conscripts (Ben, 2026-12-29; MILITARY.md § Conscripts) -----------------------------------

namespace {

/// Put @p n heads back into @p m's towns, each in proportion to the heads it has: the odd ones to
/// the first towns by id.
void return_to_towns(world& w, const manpower& m, int64_t n)
{
    if (n <= 0 || m.people <= 0)
        return;
    int64_t left = n;
    std::vector<int64_t> give(m.centres.size(), 0);
    for (std::size_t i = 0; i < m.centres.size(); ++i)
    {
        give[i] = n * centre_heads_available(w.population_centres.at(m.centres[i])) / m.people;
        left -= give[i];
    }
    for (std::size_t i = 0; left > 0; i = (i + 1) % give.size(), --left)
        ++give[i];
    for (std::size_t i = 0; i < give.size(); ++i)
    {
        population_centre_component& p = w.population_centres.at(m.centres[i]);
        int64_t carry = static_cast<int64_t>(p.recruit_heads_taken) - give[i];
        if (carry < 0)
        {
            const int64_t thousands = (-carry + 999) / 1000;
            p.population = static_cast<int>(static_cast<int64_t>(p.population) + thousands);
            carry += thousands * 1000;
        }
        p.recruit_heads_taken = static_cast<int32_t>(carry);
    }
}

} // namespace

unit_component conscript_unit(entity_id nation)
{
    unit_component u{};
    u.owner         = nation;
    u.type          = conscript_row();
    u.count         = row_establishment(u.type);
    u.establishment = u.count;
    u.class_sized   = true;
    return u;
}

bool nation_at_war(const world& w, entity_id nation)
{
    for (const auto& [key, war] : w.wars)
        if (war_side(war, nation) >= 0)
            return true;
    return false;
}

uint16_t conscript_row()
{
    static const uint16_t row = [] {
        const std::vector<roster_row>& t = unit_roster_table();
        for (std::size_t i = 0; i < t.size(); ++i)
            if (t[i].band == roster_band::modern && land_class_for(t[i]) == land_class::infantry)
                return static_cast<uint16_t>(i);
        return static_cast<uint16_t>(0xFFFFu);
    }();
    return row;
}

int conscripts_serving(const world& w, entity_id nation)
{
    int n = 0;
    for (const auto& [uid, u] : w.units)
        n += u.owner == nation && u.conscript_permille > 0 && u.count > 0 ? 1 : 0;
    for (const auto& [sid, s] : w.ships)
        for (const auto& [uid, u] : s.aboard)
            n += u.owner == nation && u.conscript_permille > 0 && u.count > 0 ? 1 : 0;
    return n;
}

int conscripts_mustering(const world& w, entity_id nation)
{
    int n = 0;
    for (const world::conscript_muster& m : w.conscript_musters)
        n += m.nation == nation ? m.units : 0;
    return n;
}

int conscripts_called(const world& w, entity_id nation)
{
    return conscripts_serving(w, nation) + conscripts_mustering(w, nation);
}

int conscript_limit(const world& w, const recipe_registry& reg, entity_id nation)
{
    const recruit_params& rp = reg.military().recruits;
    if (conscript_row() == 0xFFFFu)
        return 0;
    const int64_t men    = row_hire_recruits(conscript_row());
    const int64_t people = nation_people_heads(w, nation) + conscripts_called(w, nation) * men;
    return static_cast<int>(std::clamp<int64_t>(people / 1000 * rp.conscript_share_permille / std::max<int64_t>(1, men), 0,
                                                std::max(0, rp.conscript_units_max)));
}

int conscript_quality_permille(const world& w, const recipe_registry& reg, entity_id nation)
{
    const recruit_params& rp = reg.military().recruits;
    int q = rp.conscript_quality_permille;
    for (const char* key : {"conscript_training_1", "conscript_training_2", "conscript_training_3"})
        q += nation_has_mechanic(w, nation, key) ? rp.conscript_tech_permille : 0;
    return std::clamp(q, 1, 1000); // never 0: that is a regular
}

std::array<float, resource_count> conscript_fill_goods(const world& w, const recipe_registry& reg, entity_id nation)
{
    return carried_stock_goods(w, reg.military().supplies, conscript_unit(nation), 1000, 1000, 1000, 0);
}

int conscripts_supplied(const world& w, const recipe_registry& reg, entity_id nation)
{
    if (conscript_row() == 0xFFFFu)
        return 0;
    const std::array<float, resource_count> per = conscript_fill_goods(w, reg, nation);
    float units = static_cast<float>(k_conscript_units_limit);
    for (std::size_t r = 0; r < resource_count; ++r)
        if (per[r] > 0.0f)
            units = std::min(units, shq_nation_stock(w, nation, r) / per[r]);
    return static_cast<int>(std::floor(units + 1e-3f)); // a stock short by rounding alone still counts
}

std::vector<conscript_share> conscript_plan(const world& w, const recipe_registry& reg, entity_id nation, int most)
{
    std::vector<conscript_share> out;
    int want = std::min(conscript_limit(w, reg, nation) - conscripts_called(w, nation), conscripts_supplied(w, reg, nation));
    if (most > 0)
        want = std::min(want, most);
    if (want <= 0)
        return out;
    const auto all = read_manpower(w, reg, nation);
    const auto it  = all.find(nation);
    if (it == all.end())
        return out;
    struct ground { entity_id tile = null_entity; int64_t best = 0, heads = 0; };
    std::map<uint32_t, ground> provinces;
    for (const entity_id cid : it->second.centres) // ascending: a tie keeps the lowest id
    {
        const entity_id tile = w.population_centre_tile.at(cid);
        const uint32_t  pid  = w.provinces.province_of(tile);
        if (pid == 0)
            continue;
        const int64_t heads = centre_heads_available(w.population_centres.at(cid));
        ground& g = provinces[pid];
        g.heads += heads;
        if (heads > g.best)
        {
            g.best = heads;
            g.tile = tile;
        }
    }
    for (const auto& [uid, u] : w.units) // a test: the walk order cannot matter
        if (u.count > 0 && u.owner != nation)
            for (auto& [pid, g] : provinces)
                if (g.tile == u.position)
                    g.heads = 0;
    const int64_t men = row_hire_recruits(conscript_row());
    int64_t people = 0;
    for (const auto& [pid, g] : provinces)
        people += g.heads;
    if (people <= 0 || men <= 0)
        return out;
    // Largest remainder, ties to the lowest province; never more than half a province's people.
    std::vector<int64_t> rest;
    int64_t given = 0;
    for (const auto& [pid, g] : provinces)
    {
        const int64_t q = std::min(int64_t{want} * g.heads / people, g.heads / 2 / men);
        out.push_back({pid, g.tile, static_cast<int>(q)});
        rest.push_back((q + 1) * men <= g.heads / 2 ? int64_t{want} * g.heads % people : -1);
        given += q;
    }
    std::vector<std::size_t> order(out.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return rest[a] > rest[b]; });
    for (std::size_t i = 0; i < order.size() && given < want && rest[order[i]] >= 0; ++i, ++given)
        ++out[order[i]].units;
    out.erase(std::remove_if(out.begin(), out.end(), [](const conscript_share& s) { return s.units <= 0; }), out.end());
    return out;
}

int raise_conscripts(world& w, const recipe_registry& reg, entity_id nation, int most)
{
    const std::vector<conscript_share> plan = conscript_plan(w, reg, nation, most);
    int units = 0;
    for (const conscript_share& s : plan)
        units += s.units;
    if (units == 0)
        return 0;

    // Their goods leave the SHQ today. The plan never passes what it holds.
    const std::array<float, resource_count> per = conscript_fill_goods(w, reg, nation);
    const entity_id capital = w.nations.at(nation).capital_tile;
    for (std::size_t r = 0; r < resource_count; ++r)
        if (per[r] > 0.0f)
            (void)shq_take(w, nullptr, nation, capital, r, per[r] * static_cast<float>(units), /*any_body=*/true);

    const int64_t men = row_hire_recruits(conscript_row());
    const auto all = read_manpower(w, reg, nation);
    for (const conscript_share& s : plan)
    {
        manpower m;
        for (const entity_id cid : all.at(nation).centres)
            if (w.provinces.province_of(w.population_centre_tile.at(cid)) == s.province)
            {
                m.centres.push_back(cid);
                m.people += centre_heads_available(w.population_centres.at(cid));
            }
        (void)draw_from_towns(w, m, s.units * men);
        w.conscript_musters.push_back({nation, s.province, s.tile, s.units,
                                       std::max(1, reg.military().recruits.conscript_muster_days)});
    }
    return units;
}

namespace {

/// The day's call-ups: a finished one stands at its town. At peace, or once the town is another
/// nation's, its men go back to the towns and its goods to the SHQ. While another nation's unit is
/// on the town it waits. Returns the units sent back.
int run_conscript_musters_day(world& w, const recipe_registry& reg)
{
    if (w.conscript_musters.empty())
        return 0;
    std::vector<world::conscript_muster> keep;
    std::vector<world::conscript_muster> rows = std::move(w.conscript_musters);
    w.conscript_musters.clear();
    int back = 0;
    for (world::conscript_muster& m : rows)
    {
        const auto held = w.tile_to_nation.find(m.tile);
        if (w.nations.count(m.nation) == 0 || !nation_at_war(w, m.nation) || held == w.tile_to_nation.end()
            || held->second != m.nation)
        {
            back += m.units;
            const auto all = read_manpower(w, reg, m.nation);
            if (const auto it = all.find(m.nation); it != all.end())
                return_to_towns(w, it->second, int64_t{m.units} * row_hire_recruits(conscript_row()));
            if (const entity_id site = shq_capital_site(w, m.nation); site != null_entity)
            {
                const std::array<float, resource_count> per = conscript_fill_goods(w, reg, m.nation);
                for (std::size_t r = 0; r < resource_count; ++r)
                    if (shq_good(r))
                        w.shqs.at(site).stock[r] += per[r] * static_cast<float>(m.units);
            }
            continue;
        }
        m.days = std::max(0, m.days - 1);
        bool blocked = false;
        if (m.days == 0)
            for (const auto& [uid, u] : w.units) // a test: the walk order cannot matter
                blocked = blocked || (u.count > 0 && u.owner != m.nation && u.position == m.tile);
        if (m.days > 0 || blocked)
        {
            m.days = std::max(1, m.days);
            keep.push_back(m);
            continue;
        }
        const int quality = conscript_quality_permille(w, reg, m.nation);
        for (int k = 0; k < m.units; ++k)
        {
            unit_component u     = conscript_unit(m.nation);
            u.position           = m.tile;
            u.conscript_permille = quality;
            u.readiness_permille = std::clamp(reg.military().recruits.conscript_readiness_permille, 0, 1000);
            u.food_permille = u.ammo_permille = u.equipment_permille = 1000;
            w.units.emplace(w.create_entity(), std::move(u));
        }
    }
    w.conscript_musters = std::move(keep);
    return back;
}

} // namespace

int send_conscripts_home(world& w, const recipe_registry& reg, entity_id nation)
{
    int64_t men = 0;
    int     home = 0;
    for (auto& [uid, u] : w.units) // a sum: the walk order cannot matter
        if (u.owner == nation && u.conscript_permille > 0 && u.count > 0)
        {
            men += unit_personnel(u);
            u.count = 0; // removed below, by the one disband path
            ++home;
        }
    if (home == 0)
        return 0;
    const auto all = read_manpower(w, reg, nation);
    if (const auto it = all.find(nation); it != all.end())
        return_to_towns(w, it->second, men);
    (void)disband_orphaned_units(w);
    prune_army_groups(w);
    return home;
}

int run_conscripts_day(world& w, const recipe_registry& reg)
{
    const int back = run_conscript_musters_day(w, reg);
    std::map<entity_id, std::vector<entity_id>> held; // nation -> its conscripts ashore
    for (const auto& [uid, u] : w.units)
        if (u.conscript_permille > 0)
            held[u.owner].push_back(uid);
    for (auto& [sid, s] : w.ships)
        for (auto& [uid, u] : s.aboard)
            if (u.conscript_permille > 0)
                u.conscript_permille = conscript_quality_permille(w, reg, u.owner);
    int home = 0;
    for (auto& [nation, ids] : held)
    {
        std::sort(ids.begin(), ids.end());
        // A seat's stand until its player disbands them (Ben, 2026-12-31).
        if (nation_at_war(w, nation) || is_seated(w, nation))
        {
            const int q = conscript_quality_permille(w, reg, nation);
            for (const entity_id uid : ids)
                w.units.at(uid).conscript_permille = q;
            continue;
        }
        home += send_conscripts_home(w, reg, nation);
    }
    return home + back;
}

std::array<float, resource_count> conscript_reserve_goods(const world& w, const recipe_registry& reg, entity_id nation)
{
    std::array<float, resource_count> out{};
    const int limit = conscript_limit(w, reg, nation);
    if (limit <= 0)
        return out;
    const int   serving = conscripts_called(w, nation);
    const float fresh   = static_cast<float>(std::max(0, limit - serving));
    const float months  = static_cast<float>(reg.military().recruits.conscript_stock_months);
    const unit_component u = conscript_unit(nation);
    const carried_supply_params& sp = reg.military().supplies;
    const std::array<int, 4> drain = carried_month_drain(sp, u);
    const float all = static_cast<float>(std::max(limit, serving));
    const std::array<float, resource_count> fill  = carried_stock_goods(w, sp, u, 1000, 0, 1000, 0);
    const std::array<float, resource_count> shell = carried_stock_goods(w, sp, u, 0, 1000, 0, 0); // one refill each
    const std::array<float, resource_count> month = carried_stock_goods(w, sp, u, drain[0], 0, drain[2], 0);
    for (std::size_t r = 0; r < resource_count; ++r)
        if (shq_good(r))
            out[r] = fresh * fill[r] + all * (shell[r] + months * month[r]);
    return out;
}

std::array<float, resource_count> refill_goods_per_man(const world& w, const unit_component& u)
{
    std::array<float, resource_count> per{};
    const std::vector<roster_row>& table = unit_roster_table();
    if (u.type >= table.size())
        return per;
    const roster_row& row = table[u.type];
    // What a hire of this unit buys: its recorded design's kit goods (none for base kit)
    // and each gated axis's flat cost at the candidate a HIRE would take - the first one
    // the owner's shelves hold `hire_axis_cost` of beyond what the kit and the earlier
    // axes already draw (corp_command.cpp `plan_hire_goods`, the same rule), so a unit
    // its nation could hire it can refill. No candidate covering: the first (and the
    // shelf then cannot equip the man, so he is not planned). The unit's OWN kit, so a
    // stale design refills on the kit it fights with.
    per = kit_goods(unit_land_class(u), u.kit);
    for (std::size_t i = 0; i < hire_axis_count; ++i)
    {
        const hire_axis axis = static_cast<hire_axis>(i);
        if (gate_axis_q(row.gate, axis) <= 0)
            continue;
        resource_type pick = hire_axis_resources(axis).candidates[0];
        for (const resource_type r : hire_axis_resources(axis))
            if (corp_stockpile_total(w, u.owner, r) >= per[static_cast<std::size_t>(r)] + hire_axis_cost)
            {
                pick = r;
                break;
            }
        per[static_cast<std::size_t>(pick)] += hire_axis_cost;
    }
    // BL-1748: per ELEMENT - the hire's goods over the elements it raises.
    const int   scale    = unit_scale_establishment(u);
    const float elements = static_cast<float>(scale > 0 ? scale : hire_batch_manpower);
    for (float& q : per)
        q /= elements;
    return per;
}

namespace {

/// Float noise on a whole man's share: a shelf holding n men's goods to within this
/// fraction of ONE man's share equips n. Never more than 1e-5 of a man over-granted, and
/// `apply_recruit_refills` clamps to what was actually bought with the same tolerance.
constexpr float k_refit_share_eps = 1e-5f;

/// The men @p avail goods equip at @p per a man (INT_MAX when nothing is needed).
int men_equipped(const std::array<float, resource_count>& avail,
                 const std::array<float, resource_count>& per)
{
    int64_t n = std::numeric_limits<int32_t>::max();
    for (std::size_t r = 0; r < resource_count; ++r) // resource order: a fixed walk
        if (per[r] > 0.0f)
            n = std::min<int64_t>(n, static_cast<int64_t>(std::floor(std::max(0.0f, avail[r]) / per[r]
                                                                     + k_refit_share_eps)));
    return static_cast<int>(std::max<int64_t>(0, n));
}

/// The highest posted price @p nation could pay for @p r on its shelves. BL-1868: a military
/// good costs nothing to draw - it comes off the nation's SHQ stockpile, bought already.
float shelf_price_bound(const world& w, entity_id nation, std::size_t r)
{
    if (shq_good(r))
        return 0.0f;
    float px = 0.0f;
    for (const entity_id mid : corp_markets(w, nation))
        if (const auto mit = w.markets.find(mid); mit != w.markets.end())
            px = std::max(px, posted_price(mit->second, r));
    return px;
}

/// THE PLAN'S SHELVES (BL-1423 cold review): every market's buyable stock, read once and
/// RESERVED as units plan, across ALL nations - two nations on one market draw on one
/// shelf - market by market in each nation's own `corp_markets` order, exactly as
/// `buy_from_corp_shelves` takes it. A market is read on first use: priced and admitted
/// to an off-buy (`shelf_admits`), else it holds nothing for the refill.
struct shelf_book
{
    std::map<entity_id, std::array<float, resource_count>> left;
    /// BL-1868: each nation's SHQ stock of the military goods, read on first use and
    /// reserved as its units plan (a military good is never a shelf's).
    std::map<entity_id, std::array<float, resource_count>> shq_left;

    std::array<float, resource_count>& shq_of_nation(const world& w, entity_id nation)
    {
        auto it = shq_left.find(nation);
        if (it != shq_left.end())
            return it->second;
        std::array<float, resource_count> s{};
        for (std::size_t r = 0; r < resource_count; ++r)
            if (shq_good(r))
                s[r] = shq_nation_stock(w, nation, r);
        return shq_left.emplace(nation, s).first->second;
    }

    std::array<float, resource_count>& of(const world& w, entity_id mid)
    {
        auto it = left.find(mid);
        if (it != left.end())
            return it->second;
        std::array<float, resource_count> s{};
        const market_component& mc = w.markets.at(mid);
        for (std::size_t r = 0; r < resource_count; ++r)
            if (mc.base_price[r] > 0.0f && shelf_admits(mc, r, 0.0f, /*off_buys=*/true))
                s[r] = std::max(0.0f, mc.inventory[r]);
        return left.emplace(mid, s).first->second;
    }

    /// What @p nation's markets hold of each good, unreserved; a military good its SHQ.
    std::array<float, resource_count> avail(const world& w, entity_id nation, const std::vector<entity_id>& mids)
    {
        std::array<float, resource_count> a{};
        for (const entity_id mid : mids)
        {
            const std::array<float, resource_count>& s = of(w, mid);
            for (std::size_t r = 0; r < resource_count; ++r)
                if (!shq_good(r))
                    a[r] += s[r];
        }
        const std::array<float, resource_count>& q = shq_of_nation(w, nation);
        for (std::size_t r = 0; r < resource_count; ++r)
            if (shq_good(r))
                a[r] = q[r];
        return a;
    }

    /// Reserve @p qty of each good, filling markets in @p mids order (the buy's order).
    void take(const world& w, entity_id nation, const std::vector<entity_id>& mids,
              const std::array<float, resource_count>& qty)
    {
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            if (shq_good(r))
            {
                float& q = shq_of_nation(w, nation)[r];
                q = std::max(0.0f, q - qty[r]);
                continue;
            }
            float want = qty[r];
            for (const entity_id mid : mids)
            {
                if (!(want > 0.0f))
                    break;
                float& s = of(w, mid)[r];
                const float t = std::min(want, s);
                s -= t;
                want -= t;
            }
        }
    }
};

} // namespace

float refill_haul_weight_per_recruit(const world& w, const recipe_registry& reg, const unit_component& u,
                                     float* qty_out)
{
    float kit_per_man = 0.0f, kit_weight = 0.0f;
    const std::array<float, resource_count> per = refill_goods_per_man(w, u);
    for (std::size_t r = 0; r < resource_count; ++r) // resource order: a fixed sum
    {
        kit_per_man += per[r];
        kit_weight  += per[r] * lp_haul_weight(static_cast<resource_type>(r));
    }
    // BL-1748: per ELEMENT, the authored rate read per reference man.
    const float men_qty = reg.military().recruits.lp_per_recruit * unit_reference_per_element(u);
    if (qty_out != nullptr)
        *qty_out = men_qty + kit_per_man;
    return men_qty * lp_recruit_haul_weight + kit_weight;
}

float refill_kit_cost(const world& w, entity_id nation, const std::array<float, resource_count>& per)
{
    float cost = 0.0f;
    for (std::size_t r = 0; r < resource_count; ++r) // resource order: a fixed sum
        if (per[r] > 0.0f)
            cost += per[r] * shelf_price_bound(w, nation, r);
    return cost;
}

std::array<float, resource_count> wing_refill_goods_per_recruit(const recipe_registry& reg, const air_wing& wg)
{
    std::array<float, resource_count> per{};
    const auto& table = air_roster_table();
    if (wg.type >= table.size())
        return per;
    const int crew = wing_crew(reg, wg.type);
    if (crew <= 0)
        return per;
    per = air_kit_goods(table[wg.type].cls, wg.kit);
    const air_class_stats& cs = reg.military().air.cls[static_cast<std::size_t>(table[wg.type].cls)];
    for (std::size_t g = 0; g < resource_count; ++g)
        per[g] = (per[g] + cs.hire_goods[g]) / static_cast<float>(crew);
    return per;
}

std::vector<recruit_refill> plan_recruit_refills(world& w, const recipe_registry& reg, lp_route_cache* routes)
{
    std::vector<recruit_refill> plan;
    if (w.units.empty())
        return plan;
    std::vector<entity_id> ids;
    ids.reserve(w.units.size());
    for (const auto& [uid, u] : w.units)
        ids.push_back(uid);
    std::sort(ids.begin(), ids.end());

    // THE PURSE ROOM A REFILL MAY PLAN AGAINST (BL-1843, LP cost model; MILITARY.md § Land,
    // "receives the whole recruits its granted share pays for, each with his equipment").
    // The supply BILL (`bill_unit_supplies`) is charged after this plan, in the same
    // ascending unit id, and the refill buys its kit after the bill. So the plan spends the
    // room as the bill and the buy will: each unit's supplies' haul first, then each recruit
    // his kit AND his haul together - never the kit alone, which let the bill take the kit's
    // money for men who then could not be equipped.
    lp_route_cache local_routes;
    lp_route_cache& rc = routes != nullptr ? *routes : local_routes;
    lp_route_cache_prepare(w, &reg, rc);
    const unit_upkeep_params& up = reg.military().upkeep;
    std::map<entity_id, float> room; // nation -> purse room not yet planned
    for (const entity_id uid : ids)
    {
        const unit_component& u = w.units.at(uid);
        if (u.count <= 0 || w.nations.find(u.owner) == w.nations.end())
            continue;
        if (room.find(u.owner) == room.end())
        {
            // NR-1370 (Ben, 2026-12-08): the room the gate held back for the units is theirs.
            // Under the settle's surplus cap the refill reads the gated purse alone (the hold
            // came out of the chest too; BL-1452's one purse gate).
            float held = 0.0f;
            if (!w.settle_build_gate)
                if (const auto lit = w.state_ledger.find(u.owner); lit != w.state_ledger.end())
                    held = lit->second.unit_supply_reserved;
            room.emplace(u.owner, std::max(0.0f, purse_room_of(w, u.owner)) + held);
        }
    }

    std::map<entity_id, int64_t> left; // nation -> land pool not yet planned
    shelf_book shelves;
    for (const entity_id uid : ids)
    {
        const unit_component& u = w.units.at(uid);
        if (u.count <= 0)
            continue;
        const auto nit = w.nations.find(u.owner);
        if (nit == w.nations.end())
            continue;
        // The unit's haul quote, the bill's own (`lp_quote_unit` on the same cache), and its
        // supplies' haul set aside first: the bill pays them before its recruits.
        const lp_unit_quote uq = lp_quote_unit(w, rc, u.owner, u.position);
        const bool hauled = uq.quote.reachable && std::isfinite(uq.quote.per_weight);
        float& rm = room.at(u.owner);
        if (hauled)
            rm = std::max(0.0f, rm - unit_supplies_haul_bill(w, rc, u.owner, u.position, unit_supply_goods(u, up),
                                                             uq.quote.per_weight)); // BL-1868: the bill's own
        const int lacks = u.conscript_permille > 0 ? 0 : unit_establishment(u) - u.count; // the next call-up's to replace
        if (lacks <= 0)
            continue;
        auto lit = left.find(u.owner);
        if (lit == left.end())
            lit = left.emplace(u.owner, std::max<int32_t>(0, nit->second.land_recruits)).first;
        // BL-1748: `planned` is ELEMENTS; each takes its crew in recruits.
        const int crew = unit_recruits_per_element(u);
        int planned = static_cast<int>(std::min<int64_t>(lacks, lit->second / crew));
        if (planned <= 0)
            continue;
        const std::array<float, resource_count> per = refill_goods_per_man(w, u);
        const std::vector<entity_id> mids = corp_markets(w, u.owner);
        planned = std::min(planned, men_equipped(shelves.avail(w, u.owner, mids), per));
        // And the purse room: each man's kit at the highest posted price AND his haul at
        // the unit's quote, after the units before it (BL-1843).
        // A unit past its roads is planned on its kit alone: the bill grants it nothing
        // (share 0), so none of its haul is ever charged.
        const float per_cost = refill_kit_cost(w, u.owner, per)
                             + (hauled ? refill_haul_weight_per_recruit(w, reg, u) * uq.quote.per_weight : 0.0f);
        if (per_cost > 0.0f)
            planned = std::min<int>(planned, static_cast<int>(std::floor(std::max(0.0f, rm) / per_cost)));
        if (planned <= 0)
            continue;
        rm -= per_cost * static_cast<float>(planned);
        lit->second -= static_cast<int64_t>(planned) * crew;
        std::array<float, resource_count> qty{};
        for (std::size_t r = 0; r < resource_count; ++r)
            qty[r] = per[r] * static_cast<float>(planned);
        shelves.take(w, u.owner, mids, qty);
        plan.push_back({uid, u.owner, planned});
    }
    return plan;
}

float recruit_refill_lp_need(const recipe_registry& reg, const recruit_refill& r)
{
    return static_cast<float>(r.planned) * reg.military().recruits.lp_per_recruit;
}

int apply_recruit_refills(world& w, const std::vector<recruit_refill>& plan, const lp_tick& lp,
                          refit_tally* tally)
{
    int delivered = 0;
    for (const recruit_refill& r : plan) // ascending unit id
    {
        const auto uit = w.units.find(r.unit);
        const auto nit = w.nations.find(r.nation);
        if (uit == w.units.end() || nit == w.nations.end() || uit->second.count <= 0)
            continue;
        // The resolver granted the refill in WHOLE recruits and drew points only for
        // those (`lp_supply_row::recruits_delivered`). The supplies are served in
        // ascending unit id, so a binary search finds the row.
        const auto sit = std::lower_bound(lp.supplies.begin(), lp.supplies.end(), r.unit,
            [](const lp_supply_row& s, entity_id v) { return s.unit < v; });
        if (sit == lp.supplies.end() || sit->unit != r.unit)
            continue;
        unit_component& u = uit->second;
        int n = std::min(sit->recruits_delivered, r.planned);
        // Re-bounded against the live state: nothing between the plan and here may have
        // moved either, but a refill never overfills a unit or overdraws a pool.
        n = std::min(n, unit_establishment(u) - u.count);
        const int crew = unit_recruits_per_element(u); // BL-1748: n is elements
        n = std::min<int>(n, std::max<int32_t>(0, nit->second.land_recruits) / crew);
        if (n <= 0)
            continue;
        // BL-1423: EACH MAN COMES WITH HIS EQUIPMENT. The plan reserved his kit on the
        // shelves (across every nation, in this same ascending-unit order) and his kit's
        // and his haul's credits together; the bill (`bill_unit_supplies`) then granted,
        // and charged the haul of, only the recruits whose kit the purse still covers,
        // holding that kit's credits back. So the buy below finds both; it is re-bounded
        // against the live state anyway and then CLAMPED to what the shelves actually sold.
        const std::array<float, resource_count> per = refill_goods_per_man(w, u);
        const int granted = n;
        {
            std::array<float, resource_count> avail{};
            float per_cost = 0.0f;
            for (const entity_id mid : corp_markets(w, r.nation))
            {
                const market_component& mc = w.markets.at(mid);
                for (std::size_t g = 0; g < resource_count; ++g)
                    if (per[g] > 0.0f && !shq_good(g) && mc.base_price[g] > 0.0f && shelf_admits(mc, g, 0.0f, true))
                        avail[g] += std::max(0.0f, mc.inventory[g]);
            }
            // BL-1868: a military good is the nation's SHQ stock, never a shelf's.
            for (std::size_t g = 0; g < resource_count; ++g)
                if (per[g] > 0.0f && shq_good(g))
                    avail[g] = shq_nation_stock(w, r.nation, g);
            for (std::size_t g = 0; g < resource_count; ++g)
                if (per[g] > 0.0f)
                    per_cost += per[g] * shelf_price_bound(w, r.nation, g);
            n = std::min(n, men_equipped(avail, per));
            if (per_cost > 0.0f)
                n = std::min<int>(n, static_cast<int>(std::max(0.0f, std::floor(purse_room_of(w, r.nation) / per_cost))));
        }
        if (n <= 0)
        {
            if (tally != nullptr)
                tally->short_of_goods += granted;
            continue;
        }
        std::array<float, resource_count> bought{};
        for (std::size_t g = 0; g < resource_count; ++g)
            if (per[g] > 0.0f)
                // BL-1868 (MILITARY.md § Land — equipment, refit and manpower): a man's kit
                // comes off his nation's SHQ; anything else off the shelves.
                bought[g] = shq_good(g)
                    ? shq_take(w, nullptr, r.nation, u.position, g, per[g] * static_cast<float>(n), /*any_body=*/true)
                    : buy_from_corp_shelves(w, r.nation, g, per[g] * static_cast<float>(n), 0.0f);
        // The men equipped are those the goods ACTUALLY bought cover (to float noise on
        // one man's share); never more than were granted.
        n = std::min(n, men_equipped(bought, per));
        if (tally != nullptr)
        {
            tally->short_of_goods += granted - n;
            for (std::size_t g = 0; g < resource_count; ++g)
                tally->goods[g] += bought[g];
        }
        if (n <= 0)
            continue;
        u.count += n;
        nit->second.land_recruits -= n * crew;
        delivered += n;
        if (tally != nullptr)
            tally->men += n;
    }
    return delivered;
}

// ---- Wings refill too (Ben, 2026-10-31) -----------------------------------------

std::vector<wing_refill> plan_wing_refills(const world& w, const recipe_registry& reg)
{
    std::vector<wing_refill> plan;
    std::map<entity_id, int64_t> left; // nation -> air pool not yet planned
    for (const auto& [wid, wg] : w.wings) // std::map: ascending wing id
    {
        if (wg.muster_days > 0 || wg.hp_ppm <= 0 || wg.hp_ppm >= k_wing_hp_full)
            continue;
        const auto nit = w.nations.find(wg.owner);
        if (nit == w.nations.end())
            continue;
        const entity_id tile = wing_base_tile(w, wg);
        if (tile == null_entity)
            continue;
        const int crew = wing_crew(reg, wg.type);
        if (crew <= 0)
            continue;
        const int64_t missing = static_cast<int64_t>(k_wing_hp_full) - wg.hp_ppm;
        const int64_t lacks   = (missing * crew + k_wing_hp_full - 1) / k_wing_hp_full; // ceil, >= 1
        auto lit = left.find(wg.owner);
        if (lit == left.end())
            lit = left.emplace(wg.owner, std::max<int32_t>(0, nit->second.air_recruits)).first;
        const int planned = static_cast<int>(std::min<int64_t>(lacks, lit->second));
        if (planned <= 0)
            continue;
        lit->second -= planned;
        plan.push_back({wid, wg.owner, tile, planned, static_cast<int>(lacks)});
    }
    return plan;
}

int apply_wing_refills(world& w, const recipe_registry& reg, const std::vector<wing_refill>& plan,
                       const lp_tick& lp)
{
    int delivered = 0;
    for (const wing_refill& r : plan) // ascending wing id
    {
        const auto wit = w.wings.find(r.wing);
        const auto nit = w.nations.find(r.nation);
        if (wit == w.wings.end() || nit == w.nations.end() || wit->second.hp_ppm <= 0)
            continue;
        const auto sit = std::lower_bound(lp.supplies.begin(), lp.supplies.end(), r.wing,
            [](const lp_supply_row& s, entity_id v) { return s.unit < v; });
        if (sit == lp.supplies.end() || sit->unit != r.wing)
            continue;
        air_wing& wg = wit->second;
        const int crew = wing_crew(reg, wg.type);
        if (crew <= 0)
            continue;
        int n = std::min(sit->recruits_delivered, r.planned);
        n = std::min<int>(n, std::max<int32_t>(0, nit->second.air_recruits));
        // BL-1551 (MILITARY.md § What a force costs): each recruit brings his share of the
        // wing's goods, over its crew, bought off the nation's shelves as a land refill's are.
        // The bill granted, and charged the haul of, only the recruits whose goods the purse
        // still covered (BL-1843), so the buy below finds the credits it was held.
        const std::array<float, resource_count> per = wing_refill_goods_per_recruit(reg, wg);
        {
            std::array<float, resource_count> avail{};
            float per_cost = 0.0f;
            for (const entity_id mid : corp_markets(w, r.nation))
            {
                const market_component& mc = w.markets.at(mid);
                for (std::size_t g = 0; g < resource_count; ++g)
                    if (per[g] > 0.0f && !shq_good(g) && mc.base_price[g] > 0.0f && shelf_admits(mc, g, 0.0f, true))
                        avail[g] += std::max(0.0f, mc.inventory[g]);
            }
            // BL-1868: a military good is the nation's SHQ stock, never a shelf's.
            for (std::size_t g = 0; g < resource_count; ++g)
                if (per[g] > 0.0f && shq_good(g))
                    avail[g] = shq_nation_stock(w, r.nation, g);
            for (std::size_t g = 0; g < resource_count; ++g)
                if (per[g] > 0.0f)
                    per_cost += per[g] * shelf_price_bound(w, r.nation, g);
            n = std::min(n, men_equipped(avail, per));
            if (per_cost > 0.0f)
                n = std::min<int>(n, static_cast<int>(std::max(0.0f, std::floor(purse_room_of(w, r.nation) / per_cost))));
        }
        if (n <= 0)
            continue;
        {
            std::array<float, resource_count> bought{};
            for (std::size_t g = 0; g < resource_count; ++g)
                if (per[g] > 0.0f)
                    bought[g] = shq_good(g) // BL-1868: a wing's military goods off its SHQ
                        ? shq_take(w, nullptr, r.nation, r.tile, g, per[g] * static_cast<float>(n), /*any_body=*/true)
                        : buy_from_corp_shelves(w, r.nation, g, per[g] * static_cast<float>(n), 0.0f);
            n = std::min(n, men_equipped(bought, per));
            if (n <= 0)
                continue;
        }
        const int64_t gain = n >= r.lacks
            ? static_cast<int64_t>(k_wing_hp_full) - wg.hp_ppm
            : static_cast<int64_t>(n) * k_wing_hp_full / crew;
        wg.hp_ppm = static_cast<int32_t>(std::min<int64_t>(k_wing_hp_full, wg.hp_ppm + gain));
        nit->second.air_recruits -= n;
        delivered += n;
    }
    return delivered;
}

// ---- A dropped muster refunds its men (Ben, 2026-10-31) ---------------------------

int refund_muster_recruits(world& w, const muster_order& m)
{
    const auto nit = w.nations.find(m.owner);
    if (nit == w.nations.end())
        return 0;
    const int n = hire_unit_recruits(m.unit_type);
    int32_t& pool = nit->second.land_recruits;
    const int64_t after = std::min<int64_t>(static_cast<int64_t>(pool) + n, k_recruit_pool_max);
    const int given = static_cast<int>(after - pool);
    pool = static_cast<int32_t>(after);
    return given;
}
