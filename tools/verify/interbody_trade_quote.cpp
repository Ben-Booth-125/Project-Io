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
// Every pad is staged with rockets. It prints:
//   BODIES  every body's climb, the path from home's low orbit, and the space ores on its ground
//   QUOTE   per pad pair, both directions: what the rocket quote says (`quote_rocket_trip`)
//   MARKET  the base market's bids, prices and shelf after --months of play with no cargo sent
//   RUN     a standing order of platinum-group metals moon -> home, played --run months:
//           rockets in flight and units landed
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
#include "world/rocket_flights.hpp"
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
    const rocket_trip_quote q = quote_rocket_trip(w, reg, n, a.pad, b.pad);
    std::printf("  QUOTE %-16s: dv %.1f + %.1f of %.1f, load %.1f of %.1f weight in %zu goods earning %.0f, return %.0f; "
                "boost %.1f at %.1f, wear %.0f; trip %.0f; %s\n",
                label, q.dv_out, q.dv_back, q.range, q.load.weight, q.payload, q.load.goods.size(), q.load.profit(),
                q.return_profit, q.boost(), q.boost_price, q.wear * q.rocket_price, q.trip_profit(),
                q.flies() ? "flies" : rocket_trip_block_text(q.block));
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
    int months = 12, run = 24, supplied = 0;
    bool tech = true;
    for (int i = 1; i + 1 < argc; i += 2)
    {
        if (std::strcmp(argv[i], "--seed") == 0) seed = static_cast<std::uint32_t>(std::strtoul(argv[i + 1], nullptr, 10));
        if (std::strcmp(argv[i], "--months") == 0) months = std::atoi(argv[i + 1]);
        if (std::strcmp(argv[i], "--run") == 0) run = std::atoi(argv[i + 1]);
        if (std::strcmp(argv[i], "--supplied") == 0) supplied = std::atoi(argv[i + 1]);
        if (std::strcmp(argv[i], "--tech") == 0) tech = std::atoi(argv[i + 1]) != 0;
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
        if (tech)
            t.es_held.set(); // --tech 0: the first rocket, no Early Space node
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
        if (s->pad != null_entity) { w.buildings.at(s->pad).boost = 1500.0f; w.buildings.at(s->pad).rockets = 4.0f; w.buildings.at(s->pad).workforce_assigned = 0.5f; }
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
    // BL-1928: A SUPPLIED HOME (--supplied M months). The home shelf is kept stocked with what
    // pads burn and rockets are made of, as working plants would keep it, so their prices
    // settle; the bases' shelves and banks start empty. Nothing is ordered: what flies is what
    // the trade pass finds worth flying.
    if (supplied > 0)
    {
        for (const site* s : {&m, &r})
            if (s->market != null_entity)
            {
                for (const rt g : {rt::spacecraft_components, rt::alloys, rt::machinery, rt::steel, rt::computers, rt::propellant, rt::platinum_group_metals})
                    w.markets.at(s->market).inventory[ix(g)] = 0.0f;
                w.buildings.at(s->pad).boost = 0.0f;
                w.buildings.at(s->pad).rockets = 0.0f;
            }
        std::map<std::pair<entity_id, std::size_t>, double> sent;
        std::uint32_t seen = w.next_rocket_id;
        int launched = 0;
        step_months(months + 1, supplied, [&] {
            stock_launch_goods(home.market);
            w.markets.at(home.market).inventory[ix(rt::rockets)] = 50.0f;
            for (const auto& [id, f] : w.rocket_flights)
                if (id >= seen && f.from_pad == home.pad)
                {
                    ++launched;
                    for (const rocket_cargo& g : f.cargo)
                        sent[{f.to_body, ix(g.resource)}] += g.qty;
                }
            seen = w.next_rocket_id;
        });
        const market_component& hm = w.markets.at(home.market);
        std::printf("  SUPPLIED HOME, %d months: %d rockets left home by the trade pass; at home components %.2f propellant %.2f "
                    "rockets %.2f, home pad boost %.0f rockets %.1f, treasury %.0f\n",
                    supplied, launched, posted_price(hm, ix(rt::spacecraft_components)), posted_price(hm, ix(rt::propellant)),
                    posted_price(hm, ix(rt::rockets)), w.buildings.at(home.pad).boost, w.buildings.at(home.pad).rockets, nc.treasury);
        for (const auto& [k, q] : sent)
            std::printf("      to %-14s %-22s %.1f\n", w.bodies.at(k.first).name.c_str(), nm(k.second).c_str(), q);
        for (const site* s : {&m, &r})
            if (s->market != null_entity)
            {
                std::printf("      %s pad: boost %.0f rockets %.1f\n", w.bodies.at(s->body).name.c_str(), w.buildings.at(s->pad).boost,
                            w.buildings.at(s->pad).rockets);
                quote(w, reg, n, home, *s, ("supplied home->" + w.bodies.at(s->body).name).c_str());
                quote(w, reg, n, *s, home, (w.bodies.at(s->body).name + "->supplied home").c_str());
            }
        months += supplied;
    }
    // The standing order.
    if (m.market != null_entity && run > 0)
    {
        const std::size_t pgm = ix(rt::platinum_group_metals);
        (void)set_rocket_order(w, n, m.pad, home.pad, rt::platinum_group_metals, 40.0f);
        double landed = 0.0;
        std::size_t most = 0;
        step_months(months + 1, run, [&] {
            for (const convoy_component& c : w.convoys)
                if (c.corp == n && c.mode == convoy_mode::space && c.arrived && c.cargo_resource == rt::platinum_group_metals)
                    landed += c.cargo_qty;
            most = std::max(most, w.rocket_flights.size());
            w.markets.at(m.market).inventory[pgm] = 500.0f;
            w.buildings.at(m.pad).boost = 1500.0f;
            w.buildings.at(m.pad).rockets = 4.0f;
        });
        std::printf("  RUN moon->home platinum-group metals, %d months, an order of 40 a month: %.1f landed, most rockets in "
                    "flight at once %zu; home price at the end %.2f\n",
                    run, landed, most, w.markets.at(home.market).price[pgm]);
    }
    std::printf("interbody_trade_quote: done\n");
    return 0;
}
