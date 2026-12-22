// ration_supply_census.cpp — why a market has no rations. A READING, not a gate: it walks
// each home-body market's rations back from the shelf: who stands there, what its people
// bid for and got, what its own food processors made and what stopped them, what farms
// feed them, what trade landed, and what the best route in would pay.
//
//   build_gen/verify/ration_supply_census.exe [--seed N] [--live T]
//       [--points K] [--plants] [--chest C]
//
// WHAT-IFS, each applied by this harness alone and never in the game: --points multiplies
// the trade points every Marketplace and Port makes; --plants stands a food processor and
// three farms, before the settle, in each market with farmland, no major and no processor of its own;
// --chest adds C credits to every minor's treasury at the handoff.
//
// Flows are means over the last 12 settle ticks (and over the last 12 of T live ones); the
// shelf, price and route are read as the last tick left them.
// Build: bash tools/verify/build_lua_harness.sh ration_supply_census. Run from the repo root.

#include "harness_params.hpp"
#include "scripting/lua_state.hpp"
#include "world/campaign_settle.hpp"
#include "world/components.hpp"
#include "world/economy_system.hpp"
#include "world/market_clearing.hpp"
#include "world/placement_rules.hpp"
#include "world/supply_system.hpp"
#include "world/trade.hpp"
#include "world/world.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace {

constexpr std::size_t k_food = static_cast<std::size_t>(resource_type::food_rations);
constexpr std::size_t k_agri = static_cast<std::size_t>(resource_type::agricultural_produce);

struct flow
{
    double made = 0, agri_made = 0, agri_drawn = 0, hh_bid = 0, hh_fill = 0, proc_want = 0, demand = 0;
    double landed = 0, sent = 0, agri_landed = 0, agri_sent = 0, points = 0, spent = 0;
    double shelf = 0, price = 0, agri_shelf = 0, agri_price = 0, dry = 0;
    int    n = 0;
};

using flows = std::map<entity_id, flow>;

void sample(const world& w, const recipe_registry& reg, const economy_report& rep,
            std::set<std::uint64_t>& seen, flows& out)
{
    for (const building_report& b : rep.buildings)
    {
        const auto it = w.buildings.find(b.building);
        if (it == w.buildings.end()) continue;
        flow& f = out[market_for_tile(w, it->second.tile)];
        if (b.type == building_type::processing_facility && b.recipe != no_recipe)
        {
            const recipe* r = reg.get_recipe(b.recipe);
            if (r == nullptr) continue;
            if (r->outputs[k_food] > 0.0f) f.made += b.output_quantity;
            if (r->outputs[k_agri] > 0.0f) f.agri_made += b.output_quantity;
        }
        else if (b.target_resource == resource_type::agricultural_produce)
            f.agri_made += b.output_quantity;
    }
    for (const auto& [mid, m] : w.markets)
    {
        flow& f = out[mid];
        f.hh_bid    += m.household_bid[k_food] + m.background_bid[k_food];
        f.hh_fill   += m.household_fill[k_food] + m.background_fill[k_food];
        f.proc_want += m.processor_want[k_food];
        f.demand    += m.demand[k_food];
        f.shelf     += m.inventory[k_food];
        f.price     += posted_price(m, k_food);
        f.agri_shelf += m.inventory[k_agri];
        f.agri_price += posted_price(m, k_agri);
        f.dry       += m.inventory[k_food] < 0.05f ? 1 : 0;
        ++f.n;
    }
    for (const auto& c : w.convoys) // each shipment once, the tick it is first seen
    {
        const bool fresh = seen.insert(static_cast<std::uint64_t>(c.id)).second;
        if (const float cap = reg.trade().capacity[static_cast<std::size_t>(c.cargo_resource)]; fresh && cap > 0.0f)
            out[c.source_market].spent += c.cargo_qty / cap;
        if (fresh && (c.cargo_resource == resource_type::food_rations || c.cargo_resource == resource_type::agricultural_produce))
        {
            const bool food = c.cargo_resource == resource_type::food_rations;
            (food ? out[c.dest_market].landed : out[c.dest_market].agri_landed) += c.cargo_qty;
            (food ? out[c.source_market].sent : out[c.source_market].agri_sent) += c.cargo_qty;
        }
    }
    for (const auto& [nid, nc] : w.nations)
        for (const auto& [mid, p] : market_trade_points(w, reg, &rep, nid))
            out[mid].points += p;
}

/// The best rations route into each market right now, from any shelf, priced as auto trade
/// prices it; and the best among sources that make trade points.
struct route { float gap = 0, margin = -1e9f, shelf = 0; entity_id from = null_entity; };

void print(world& w, const recipe_registry& reg, const economy_report& rep, const flows& fl,
           std::uint32_t seed, const char* when)
{
    entity_id home = null_entity;
    for (const auto& [nid, nc] : w.nations)
        if (nc.is_major)
            home = w.tiles.at(nc.capital_tile).body;

    std::map<entity_id, int> farmland, minors, majors;
    std::map<entity_id, double> people;
    for (const auto& [tid, t] : w.tiles)
        if (t.body == home && t.resource_deposit[k_agri] > 0.0f && w.tile_to_nation.count(tid))
            ++farmland[market_for_tile(w, tid)];
    for (const auto& [nid, nc] : w.nations)
        if (!nc.ended)
            ++(nc.is_major ? majors : minors)[market_for_tile(w, nc.capital_tile)];

    struct plants { int n = 0, building = 0, off = 0, ran = 0, farms = 0, farms_ran = 0; double run = 0, wf = 0; std::map<int, int> limit; };
    std::map<entity_id, plants> pl;
    std::map<entity_id, const building_report*> row;
    for (const building_report& b : rep.buildings) row[b.building] = &b;
    for (const auto& [bid, b] : w.buildings)
    {
        const auto r = row.find(bid);
        plants& p = pl[market_for_tile(w, b.tile)];
        if (b.type == building_type::processing_facility && b.recipe != no_recipe
            && reg.get_recipe(b.recipe) != nullptr && reg.get_recipe(b.recipe)->outputs[k_food] > 0.0f)
        {
            ++p.n;
            p.wf += b.workforce_target;
            if (b.ticks_remaining > 0) ++p.building;
            else if (b.decommissioned || b.state_idle) ++p.off;
            else if (r != row.end() && r->second->active) { ++p.ran; p.run += r->second->run; }
            if (r != row.end() && r->second->has_limiting) ++p.limit[static_cast<int>(r->second->limiting_input)];
        }
        else if (b.type != building_type::processing_facility && b.target_resource == resource_type::agricultural_produce
                 && r != row.end() && r->second->type == b.type && r->second->target_resource == resource_type::agricultural_produce)
        {
            ++p.farms;
            p.farms_ran += r->second->active ? 1 : 0;
        }
    }

    const logistics_nodes nodes = collect_logistics_nodes(w);
    trade_haul_memo memo;
    std::vector<entity_id> mids;
    for (const auto& [mid, m] : w.markets) if (m.body == home) mids.push_back(mid);
    std::sort(mids.begin(), mids.end());
    for (const entity_id b : mids)
    {
        const market_component& mb = w.markets.at(b);
        route any, pts;
        for (const entity_id a : mids)
        {
            const market_component& ma = w.markets.at(a);
            if (a == b || ma.inventory[k_food] < 0.5f) continue;
            const float haul = trade_haul_per_unit(w, reg, nodes, memo, null_entity, a, b, k_food);
            if (!std::isfinite(haul)) continue;
            const float gap = dispatch_market_price(mb, k_food) - posted_price(ma, k_food);
            const route r{ gap, gap - haul, ma.inventory[k_food], a };
            if (r.margin > any.margin) any = r;
            const auto f = fl.find(a);
            if (f != fl.end() && f->second.points > 0.0 && r.margin > pts.margin) pts = r;
        }
        const flow& f = fl.at(b);
        const double n = f.n;
        const plants& p = pl[b];
        std::printf("  MKT seed %u %-4s %llu majors %d minors %d | shelf %7.2f dry %3.0f%% price/base %5.2f | want %6.3f got %6.3f army+proc %6.3f | "
                    "made %6.3f landed %6.3f sent %6.3f | plants %d (building %d off %d ran %d run %.2f wf %.0f) short of",
                    seed, when, static_cast<unsigned long long>(b), majors[b], minors[b], static_cast<double>(mb.inventory[k_food]),
                    100.0 * f.dry / n, f.price / n / mb.base_price[k_food], f.hh_bid / n, f.hh_fill / n,
                    (f.demand - f.hh_bid) / n, f.made / n, f.landed / n, f.sent / n, p.n, p.building, p.off, p.ran,
                    p.ran ? p.run / p.ran : 0.0, p.n ? p.wf / p.n : 0.0);
        for (const auto& [g, c] : p.limit) std::printf(" %d:%d", g, c);
        std::printf(" | agri made %.2f shelf %.2f price/base %.2f farms %d ran %d farmland %d landed %.2f sent %.2f | trade points %.2f spent %.2f | "
                    "best route margin %.2f (gap %.2f, shelf %.1f), with points %.2f (gap %.2f) | base %.2f\n",
                    f.agri_made / n, f.agri_shelf / n, f.agri_price / n / mb.base_price[k_agri], p.farms, p.farms_ran, farmland[b],
                    f.agri_landed / n, f.agri_sent / n, f.points / n, f.spent / n, any.from == null_entity ? -999.0 : any.margin, any.gap, any.shelf,
                    pts.from == null_entity ? -999.0 : pts.margin, pts.gap, mb.base_price[k_food]);
    }
}

bool makes_rations(const recipe_registry& reg, const building_component& b)
{
    return b.type == building_type::processing_facility && b.recipe != no_recipe
        && reg.get_recipe(b.recipe) != nullptr && reg.get_recipe(b.recipe)->outputs[k_food] > 0.0f;
}

bool is_farm(const building_component& b)
{
    return b.type == building_type::extraction_site && b.target_resource == resource_type::agricultural_produce;
}

/// What each side's ground opens with, before the settle has run.
void print_mix(const world& w, const recipe_registry& reg, std::uint32_t seed, const char* when)
{
    for (const bool major : { true, false })
    {
        int n = 0, none = 0, with_plant = 0, with_farm = 0, plants = 0, farms = 0, works = 0, sites = 0;
        std::map<std::string, int> made;
        for (const auto& [nid, nc] : w.nations)
        {
            if (nc.ended || nc.is_major != major) continue;
            ++n;
            int p = 0, f = 0, any = 0;
            for (const entity_id a : nc.state_assets)
            {
                const auto it = w.buildings.find(a);
                if (it == w.buildings.end()) continue;
                const building_component& b = it->second;
                if (b.type == building_type::processing_facility)
                {
                    ++works; ++any;
                    if (b.recipe != no_recipe && reg.get_recipe(b.recipe) != nullptr) ++made[reg.get_recipe(b.recipe)->name];
                }
                if (b.type == building_type::extraction_site) { ++sites; ++any; }
                p += makes_rations(reg, b);
                f += is_farm(b);
            }
            none += any == 0; with_plant += p > 0; with_farm += f > 0; plants += p; farms += f;
        }
        std::printf("  MIX seed %u %-5s %s %d: ration plants %d in %d nations, farms %d in %d, all plants %d, all sites %d, nations with neither %d |",
                    seed, when, major ? "majors" : "minors", n, plants, with_plant, farms, with_farm, works, sites, none);
        for (const auto& [name, c] : made) std::printf(" %s:%d", name.c_str(), c);
        std::printf("\n");
    }
}

/// The --plants what-if: a food processor and three farms per market that has farmland and
/// no major and no food processor, on one nation's ground, copied from a standing pair.
void add_plants(world& w, const recipe_registry& reg, std::uint32_t seed)
{
    const building_component *plant = nullptr, *farm = nullptr;
    std::set<entity_id> served;
    for (const auto& [bid, b] : w.buildings)
    {
        if (makes_rations(reg, b)) { served.insert(market_for_tile(w, b.tile)); if (!plant) plant = &b; }
        if (is_farm(b) && !farm) farm = &b;
    }
    if (plant == nullptr || farm == nullptr) return;
    const building_component tp = *plant, tf = *farm;
    std::map<entity_id, std::vector<entity_id>> ground; // market -> held farmland, richest first
    for (const auto& [nid, nc] : w.nations)
        if (nc.is_major) served.insert(market_for_tile(w, nc.capital_tile));
    for (const auto& [tid, t] : w.tiles)
        if (t.resource_deposit[k_agri] > 0.0f && w.tile_to_nation.count(tid))
            if (const entity_id m = market_for_tile(w, tid); m != null_entity && !served.count(m)) ground[m].push_back(tid);
    int markets = 0, farms = 0;
    const auto stand = [&](building_component b, entity_id tile) {
        const entity_id id = w.create_entity();
        b.tile = tile;
        b.ticks_remaining = 0; b.days_remaining = 0;
        b.decommissioned = false; b.state_idle = false;
        w.buildings.emplace(id, b);
        w.nations.at(w.tile_to_nation.at(tile)).state_assets.push_back(id);
    };
    for (auto& [m, tiles] : ground)
    {
        std::sort(tiles.begin(), tiles.end(), [&](entity_id a, entity_id b) {
            const float x = w.tiles.at(a).resource_deposit[k_agri], y = w.tiles.at(b).resource_deposit[k_agri];
            return x != y ? x > y : a < b; });
        std::vector<entity_id> ok;
        entity_id site = null_entity;
        for (const entity_id t : tiles)
        {
            const entity_id n = w.tile_to_nation.at(t);
            if (!w.nations.count(n) || (!ok.empty() && n != w.tile_to_nation.at(ok[0]))) continue;
            if (ok.size() < 3 && placement_rules::can_place_in_world(w, t, building_type::extraction_site,
                    resource_type::agricultural_produce, -1.0f, n)) { ok.push_back(t); continue; }
            if (!ok.empty() && site == null_entity && placement_rules::can_place_in_world(w, t, building_type::processing_facility,
                    resource_type::iron_ore, -1.0f, n)) site = t;
            if (ok.size() == 3 && site != null_entity) break;
        }
        if (ok.empty() || site == null_entity) continue;
        ++markets;
        for (const entity_id t : ok) { stand(tf, t); ++farms; }
        stand(tp, site);
    }
    std::printf("  WHATIF seed %u plants: %d of %zu unserved markets given a food processor, %d farms\n", seed, markets, ground.size(), farms);
}

} // namespace

int main(int argc, char** argv)
{
    std::uint32_t seed = 0;
    int live = 24;
    float points = 1.0f, chest = 0.0f;
    bool plants = false;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--plants") == 0) plants = true;
        else if (i + 1 >= argc) break;
        else if (std::strcmp(argv[i], "--points") == 0) points = static_cast<float>(std::atof(argv[++i]));
        else if (std::strcmp(argv[i], "--chest") == 0) chest = static_cast<float>(std::atof(argv[++i]));
        else if (std::strcmp(argv[i], "--seed") == 0) seed = static_cast<std::uint32_t>(std::atoi(argv[++i]));
        else if (std::strcmp(argv[i], "--live") == 0) live = std::atoi(argv[++i]);
    }
    lua_state lua;
    world_params p;
    p.seed = seed;
    auto start = std::make_unique<app_start_world>();
    build_app_start_world(lua, p, *start);
    world& w = start->w;

    print_mix(w, start->reg, seed, "start");
    if (points != 1.0f)
    {
        trade_params tp = start->reg.trade();
        tp.marketplace_points *= points;
        tp.port_points *= points;
        start->reg.set_trade(tp);
    }
    if (plants) add_plants(w, start->reg, seed);

    std::set<std::uint64_t> seen;
    flows fl;
    settle_tick_result last;
    for (int t = 0; t < k_app_validation_ticks; ++t)
    {
        last = run_settle_tick(w, start->reg, t, 0, /*spectating=*/true);
        flows skip;
        sample(w, start->reg, last.report, seen, t >= k_app_validation_ticks - 12 ? fl : skip);
    }
    clear_research_at_handover(w);
    print_mix(w, start->reg, seed, "open");
    print(w, start->reg, last.report, fl, seed, "open");
    if (chest != 0.0f)
        for (auto& [nid, nc] : w.nations)
            if (!nc.is_major && !nc.ended) nc.treasury += chest;

    fl.clear();
    for (int k = 1; k <= live; ++k)
    {
        const int day = k * 90;
        advance_orbits(w, 90.0);
        w.current_day_tick = day;
        last = run_settle_tick(w, start->reg, k_app_validation_ticks + k - 1, day, /*spectating=*/false);
        flows skip;
        sample(w, start->reg, last.report, seen, k > live - 12 ? fl : skip);
    }
    if (live > 0) print_mix(w, start->reg, seed, "live");
    if (live > 0)
        print(w, start->reg, last.report, fl, seed, "live");
    return 0;
}
