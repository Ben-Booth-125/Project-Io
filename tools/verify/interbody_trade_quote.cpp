// interbody_trade_quote.cpp - A MEASUREMENT, not a gate: what does one trade between two bodies
// cost on a generated campaign world, and what does the off-world market bid?
//
// docs/economy/TRADE.md § A trade ("Between bodies"); docs/military/SPACE_FLEETS.md § Space
// convoys; docs/economy/MARKETS.md § Spontaneous market emergence.
//
// ONE SEED (default 0), the app's start and its settle, then STAGED, never the shipped pace: the
// seated nation is handed both tech trees, credits, astronauts, a staffed Launchpad and
// Marketplace at its capital's market, and on the home moon and the first asteroid a province, a
// base centre (4 thousand heads), a staffed Launchpad and a Marketplace, each with banked boost.
// Home launch goods are stocked so a Hauler can be readied. It prints:
//   BODIES  every body's climb, the path from home's low orbit, and the space ores on its ground
//   QUOTE   per hull kit and lane, both directions: the cap, the days, the ready cost of a fresh
//           Hauler and of a reused one, the boost, the cost per unit on a FULL hold, and the cost
//           per unit the ranking reads (`trade_haul_per_unit`, which asks for ONE unit)
//   MARKET  the base market's bids, prices and shelf after --months of play with no cargo sent
//   RANK    the routes between bodies the ranking would take, on the straight lane and by Hauler
//   RUN     a manual trade of platinum-group metals moon -> home on every point the base makes,
//           played --run months: Haulers readied, units landed, credits spent and earned
// RUN STOCKS the metal on the moon shelf: the moon of seed 0 has no deposit of it. A staged pad also
// bids for components and propellant, which helps hold their home price at its ceiling.
// Asserts nothing about magnitudes.
//
//   build_gen/verify/interbody_trade_quote.exe [--seed N] [--months M] [--run R]
// Build: bash tools/verify/build_lua_harness.sh interbody_trade_quote. Run from the repo root.

#include "harness_params.hpp"
#include "scripting/lua_state.hpp"
#include "world/campaign_settle.hpp"
#include "world/digitisation_tree_data.hpp"
#include "world/early_space_tree_data.hpp"
#include "world/market_clearing.hpp"
#include "world/nation_tech.hpp"
#include "world/offworld_base.hpp"
#include "world/orbital_graph.hpp"
#include "world/orbital_system.hpp"
#include "world/resource_names.hpp"
#include "world/space_convoy.hpp"
#include "world/space_units.hpp"
#include "world/spawn_seat.hpp"
#include "world/supply_system.hpp"
#include "world/trade.hpp"
#include "world/world.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace {

using rt = resource_type;
constexpr std::size_t ix(rt r) { return static_cast<std::size_t>(r); }
std::string nm(std::size_t r) { return resource_names::name_of(static_cast<rt>(r)); }

uint8_t item(const char* id)
{
    const auto& cat = space_item_catalogue();
    for (std::size_t i = 0; i < cat.size(); ++i)
        if (std::strcmp(cat[i].id, id) == 0)
            return static_cast<uint8_t>(i);
    return k_no_space_item;
}

space_design hauler(const char* drive, const char* tanks)
{
    space_design d;
    d.fill(k_no_space_item);
    d[static_cast<std::size_t>(space_unit_slot::drive)] = item(drive);
    d[static_cast<std::size_t>(space_unit_slot::tanks)] = item(tanks);
    d[static_cast<std::size_t>(space_unit_slot::bay)]   = item("bay.cargo");
    return d;
}

entity_id add_building(world& w, entity_id nation, entity_id tile, building_type t)
{
    const entity_id id = w.create_entity();
    building_component b{};
    b.tile = tile;
    b.type = t;
    b.workforce_assigned = 0.5f;
    b.boost = t == building_type::launchpad ? 1500.0f : 0.0f;
    b.ticks_remaining = 0;
    w.buildings.emplace(id, b);
    w.nations.at(nation).state_assets.push_back(id);
    return id;
}

/// offworld_base.cpp's own holder write, which it keeps private.
void set_holder(world& w, uint32_t pid, entity_id holder)
{
    const auto& v = w.provinces.provinces;
    for (std::size_t i = 0; i < v.size(); ++i)
        if (v[i].id == pid)
        {
            if (w.province_holder.size() < v.size())
                w.province_holder.resize(v.size(), null_entity);
            w.province_holder[i] = holder;
        }
}

struct site { entity_id body = null_entity, tile = null_entity, market = null_entity, pad = null_entity; };

site stage_base(world& w, const recipe_registry& reg, entity_id nation, entity_id body)
{
    site s;
    s.body = body;
    std::vector<entity_id> ids;
    for (const auto& [tid, t] : w.tiles)
        if (t.body == body && !is_water(t.substrate))
            ids.push_back(tid);
    std::sort(ids.begin(), ids.end());
    // The dry tile with the most platinum-group metal; ties to the lowest id.
    for (const entity_id t : ids)
        if (s.tile == null_entity
            || w.tiles.at(t).resource_deposit[ix(rt::platinum_group_metals)]
                   > w.tiles.at(s.tile).resource_deposit[ix(rt::platinum_group_metals)])
            s.tile = t;
    if (s.tile == null_entity)
        return s;
    (void)partition_body_if_unpartitioned(w, body);
    const uint32_t pid = w.provinces.province_of(s.tile);
    if (const province* pr = w.provinces.find(pid))
        for (const entity_id t : pr->tiles)
        {
            w.set_tile_nation(t, nation);
            w.nations.at(nation).tiles.push_back(t);
        }
    set_holder(w, pid, nation);
    const entity_id centre = w.create_entity();
    population_centre_component pc;
    pc.scale = 1;
    pc.population = 4;
    pc.habitability = w.tiles.at(s.tile).habitability;
    w.population_centres[centre] = pc;
    w.population_centre_tile[centre] = s.tile;
    w.population_centre_name[centre] = w.bodies.at(body).name + " Base";
    w.offworld_bases[centre] = offworld_base{};
    maybe_spawn_market(w, reg, body, s.tile);
    s.market = market_for_tile(w, s.tile);
    s.pad = add_building(w, nation, s.tile, building_type::launchpad);
    add_building(w, nation, s.tile, building_type::planetary_marketplace);
    invalidate_logistics_caches(w);
    return s;
}

void quote(world& w, const recipe_registry& reg, entity_id n, const site& a, const site& b, const char* label)
{
    const std::size_t pgm = ix(rt::platinum_group_metals);
    const struct { const char* name; const char* drive; const char* tanks; } kits[] = {
        {"chemical/standard", "drive.chemical", "tanks.standard"},
        {"chemical/extended", "drive.chemical", "tanks.extended"},
        {"nuclear/extended", "drive.nuclear_thermal", "tanks.extended"},
    };
    const auto nodes = collect_logistics_nodes(w);
    w.space_unit_designs.erase(n);
    const convoy_leg lane1 = price_trade_leg(w, reg, nodes, n, a.market, b.market, pgm, 1.0f);
    std::printf("  QUOTE %-16s straight lane      : viable %d  %.3f cr/unit, %d month(s), %.0f boost a launch, any cargo\n",
                label, lane1.viable, lane1.cost, lane1.travel_ticks, lane_launch_boost());
    for (const auto& k : kits)
    {
        if (set_space_unit_design(w, n, space_hull::hauler, hauler(k.drive, k.tanks)) != space_unit_result::ok)
        {
            std::printf("  QUOTE %-16s %s: design refused\n", label, k.name);
            continue;
        }
        const space_haul_quote q = quote_space_haul(w, reg.space_units(), n, a.market, b.market);
        if (!q.viable)
        {
            std::printf("  QUOTE %-16s Hauler %-17s: NOT VIABLE (cap %.1f, ready %.0f cr)\n", label, k.name, q.cap, q.fixed_credits);
            continue;
        }
        const float full = q.cost_for(q.cap) / q.cap;
        // The same trip by a Hauler already in orbit with an empty tank: the refuel alone.
        const space_design_stats st = evaluate_space_design(space_hull::hauler, hauler(k.drive, k.tanks));
        const float refuel = st.tank * posted_price(w.markets.at(a.market), ix(rt::propellant));
        const float reuse = (refuel + q.boost_price * q.cap * q.lift_per_unit) / q.cap;
        trade_haul_memo memo;
        const float ranked = trade_haul_per_unit(w, reg, nodes, memo, n, a.market, b.market, pgm);
        std::printf("  QUOTE %-16s Hauler %-17s: cap %.1f, %.0f days, ready %.0f cr + %.0f boost, lift %.2f boost/unit; "
                    "full hold %.1f cr/unit fresh, %.1f reused; RANKED AT %.0f cr/unit\n",
                    label, k.name, q.cap, q.days, q.fixed_credits, q.fixed_boost, q.lift_per_unit, full, reuse, ranked);
    }
}

void rank_bodies(world& w, const recipe_registry& reg, entity_id n, const char* label)
{
    trade_haul_memo memo;
    const auto nodes = collect_logistics_nodes(w);
    std::vector<trade_route_offer> offers;
    rank_trade_routes(w, reg, nodes, memo, n, corp_trade_markets(w, n), offers);
    int inter = 0, shown = 0;
    for (const auto& o : offers)
        if (w.markets.at(o.a).body != w.markets.at(o.b).body)
            ++inter;
    std::printf("  RANK %-14s: %zu routes pay, %d between bodies\n", label, offers.size(), inter);
    for (std::size_t i = 0; i < offers.size() && shown < 12; ++i)
    {
        const auto& o = offers[i];
        if (w.markets.at(o.a).body == w.markets.at(o.b).body)
            continue;
        ++shown;
        std::printf("      #%-4zu %-22s %s -> %s  buy %.2f, sells %.2f, margin %.2f, room %.1f\n", i + 1, nm(o.r).c_str(),
                    w.bodies.at(w.markets.at(o.a).body).name.c_str(), w.bodies.at(w.markets.at(o.b).body).name.c_str(),
                    posted_price(w.markets.at(o.a), o.r), o.margin_per_unit + o.landed, o.margin_per_unit,
                    trade_room(w, reg, o.b, o.r, o.landed));
    }
}

void print_market(const world& w, const char* label, entity_id mid, entity_id home)
{
    const market_component& m = w.markets.at(mid);
    const market_component& h = w.markets.at(home);
    std::printf("  MARKET %s (bid per month, price, shelf | home capital price)\n", label);
    for (std::size_t r = 0; r < resource_count; ++r)
        if (m.demand[r] > 0.005f || m.supply[r] > 0.005f || m.inventory[r] > 0.005f)
            std::printf("      %-22s bid %9.2f  price %8.2f (x%.1f base)  shelf %8.1f | %8.2f\n", nm(r).c_str(), m.demand[r],
                        m.price[r], m.base_price[r] > 0.0f ? m.price[r] / m.base_price[r] : 0.0f, m.inventory[r], h.price[r]);
}

} // namespace

int main(int argc, char** argv)
{
    std::uint32_t seed = 0;
    int months = 12, run = 24;
    for (int i = 1; i + 1 < argc; i += 2)
    {
        if (std::strcmp(argv[i], "--seed") == 0) seed = static_cast<std::uint32_t>(std::strtoul(argv[i + 1], nullptr, 10));
        if (std::strcmp(argv[i], "--months") == 0) months = std::atoi(argv[i + 1]);
        if (std::strcmp(argv[i], "--run") == 0) run = std::atoi(argv[i + 1]);
    }
    lua_state lua;
    world_params wp;
    wp.seed = seed;
    auto start = std::make_unique<app_start_world>();
    build_app_start_world(lua, wp, *start);
    world& w = start->w;
    const recipe_registry& reg = start->reg;
    for (int step = 0; step < k_campaign_settle_ticks; ++step)
        (void)run_settle_tick(w, reg, step, 0, true);
    clear_research_at_handover(w);
    seat_player_corporation(w, seed, start->land.search.winner_score);
    const entity_id n = player_nation(w);
    nation_component& nc = w.nations.at(n);
    {
        nation_tech_state& t = w.nation_tech[n];
        t.held.set();
        t.es_held.set();
    }
    nc.treasury = 1.0e7f;
    nc.astronauts = 500;

    std::vector<entity_id> bodies;
    for (const auto& [bid, b] : w.bodies)
        if (b.type != body_type::star)
            bodies.push_back(bid);
    std::sort(bodies.begin(), bodies.end());
    entity_id moon = null_entity, rock = null_entity;
    const std::array<rt, 4> ores{rt::platinum_group_metals, rt::iron_nickel_ore, rt::regolith, rt::water};
    std::printf("SEED %u; player nation %s\n", seed, nc.name.c_str());
    for (const entity_id b : bodies)
    {
        const body_component& bc = w.bodies.at(b);
        if (moon == null_entity && bc.type == body_type::moon && bc.parent == w.home_body) moon = b;
        if (rock == null_entity && bc.type == body_type::asteroid) rock = b;
        const orbital_path_result p = orbital_path(w, {}, {w.home_body, orbital_node_kind::low_orbit}, {b, orbital_node_kind::low_orbit});
        std::printf("  BODY %-14s type %d %.2f AU mass %.3f climb %.2f; from home low orbit %.2f dv, %.0f days;", bc.name.c_str(),
                    static_cast<int>(bc.type), bc.orbital_radius_au, bc.mass_earths, orbital_climb_dv(w, {}, b), p.dv, p.days);
        for (const rt o : ores)
        {
            int c = 0; double best = 0.0;
            for (const auto& [tid, t] : w.tiles)
                if (t.body == b && t.resource_deposit[ix(o)] > 0.0f) { ++c; best = std::max<double>(best, t.resource_deposit[ix(o)]); }
            std::printf(" %s %d tiles (best %.1f)", nm(ix(o)).c_str(), c, best);
        }
        std::printf("\n");
    }

    site home;
    home.body = w.home_body;
    home.tile = nc.capital_tile;
    home.market = market_for_tile(w, home.tile);
    home.pad = add_building(w, n, home.tile, building_type::launchpad);
    add_building(w, n, home.tile, building_type::planetary_marketplace);
    const site m = moon != null_entity ? stage_base(w, reg, n, moon) : site{};
    const site r = rock != null_entity ? stage_base(w, reg, n, rock) : site{};

    const auto stock_launch_goods = [&](entity_id mid) {
        for (const rt g : {rt::spacecraft_components, rt::alloys, rt::machinery, rt::steel, rt::computers, rt::propellant})
            w.markets.at(mid).inventory[ix(g)] = std::max(w.markets.at(mid).inventory[ix(g)], 5000.0f);
    };
    const auto step_months = [&](int k0, int count, auto&& after) {
        for (int k = k0; k < k0 + count; ++k)
        {
            // The step walks the month's space days itself (close_construction_quarter).
            advance_orbits(w, static_cast<double>(k_econ_tick_days));
            w.current_day_tick = k * k_econ_tick_days;
            (void)run_settle_tick(w, reg, k_campaign_settle_ticks + k - 1, k * k_econ_tick_days, false);
            for (auto& [cid, b] : w.offworld_bases) // staged people: never starved out
            {
                (void)b;
                w.population_centres.at(cid).population = 4;
            }
            after();
        }
    };

    // The base market, with nobody shipping (no reserve, no design, the pads idle of boost).
    for (const site* s : std::array<const site*, 3>{&home, &m, &r})
        if (s->pad != null_entity) w.buildings.at(s->pad).boost = 0.0f;
    step_months(1, months, [] {});
    if (m.market != null_entity) print_market(w, "moon base, nothing shipped", m.market, home.market);
    if (r.market != null_entity) print_market(w, "asteroid base, nothing shipped", r.market, home.market);

    for (const site* s : std::array<const site*, 3>{&home, &m, &r})
        if (s->pad != null_entity) { w.buildings.at(s->pad).boost = 1500.0f; w.buildings.at(s->pad).workforce_assigned = 0.5f; }
    stock_launch_goods(home.market);
    std::printf("  HOME launch prices: components %.2f alloys %.2f machinery %.2f steel %.2f propellant %.2f; PGM %.2f (base %.2f, bid %.2f)\n",
                posted_price(w.markets.at(home.market), ix(rt::spacecraft_components)), posted_price(w.markets.at(home.market), ix(rt::alloys)),
                posted_price(w.markets.at(home.market), ix(rt::machinery)), posted_price(w.markets.at(home.market), ix(rt::steel)),
                posted_price(w.markets.at(home.market), ix(rt::propellant)), posted_price(w.markets.at(home.market), ix(rt::platinum_group_metals)),
                w.markets.at(home.market).base_price[ix(rt::platinum_group_metals)], w.markets.at(home.market).demand[ix(rt::platinum_group_metals)]);
    {
        double bid = 0.0, hi = 0.0;
        for (const auto& [mid, mk] : w.markets)
            if (mk.body == w.home_body) { bid += mk.demand[ix(rt::platinum_group_metals)]; hi = std::max<double>(hi, mk.price[ix(rt::platinum_group_metals)]); }
        std::printf("  HOME BODY platinum-group metals: bid %.2f a month over every market, dearest %.2f\n", bid, hi);
    }
    for (const site* s : {&m, &r})
    {
        if (s->market == null_entity) continue;
        stock_launch_goods(s->market);
        w.markets.at(s->market).inventory[ix(rt::platinum_group_metals)] = 500.0f;
        const std::string out = "home->" + w.bodies.at(s->body).name, back = w.bodies.at(s->body).name + "->home";
        quote(w, reg, n, home, *s, out.c_str());
        quote(w, reg, n, *s, home, back.c_str());
    }
    w.space_unit_designs.erase(n);
    rank_bodies(w, reg, n, "straight lane");
    (void)set_space_unit_design(w, n, space_hull::hauler, hauler("drive.nuclear_thermal", "tanks.extended"));
    rank_bodies(w, reg, n, "Hauler");

    // The manual trade, every point the moon base makes.
    if (m.market != null_entity && run > 0)
    {
        nc.trade_reserve = 1000.0f;
        standing_trade t;
        t.id = w.allocate_trade_id();
        t.owner = n; t.resource = rt::platinum_group_metals;
        t.from_market = m.market; t.to_market = home.market; t.points = 100.0f;
        w.trades.push_back(t);
        const std::size_t pgm = ix(rt::platinum_group_metals);
        std::map<uint32_t, float> cost;
        double sent = 0.0; std::size_t seen_ships = 0;
        step_months(months + 1, run, [&] {
            for (const convoy_component& c : w.convoys)
                if (c.corp == n && c.mode == convoy_mode::space && cost.emplace(c.id, c.cost_paid).second)
                    sent += c.cargo_qty;
            std::size_t ships = 0;
            for (const auto& [id, u] : w.space_units) ships += u.owner == n && u.hull == space_hull::hauler;
            seen_ships = std::max(seen_ships, ships);
            stock_launch_goods(m.market);
            w.markets.at(m.market).inventory[pgm] = 500.0f;
            w.buildings.at(m.pad).boost = 1500.0f;
        });
        double spent = 0.0;
        for (const auto& [id, c] : cost) spent += c;
        std::printf("  RUN moon->home platinum-group metals, %d months, every point the base makes: %zu shipments, %.1f units, "
                    "most Haulers at once %zu, space side %.0f cr (%.1f a unit); home price at the end %.2f\n",
                    run, cost.size(), sent, seen_ships, spent, sent > 0.0 ? spent / sent : 0.0, w.markets.at(home.market).price[pgm]);
    }
    std::printf("interbody_trade_quote: done\n");
    return 0;
}
