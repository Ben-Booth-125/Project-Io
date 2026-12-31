// ---------------------------------------------------------------------------
// tools/verify/extraction_methods.cpp - BL-1867 (engines and extraction methods).
//
// PRODUCTION.md § Extraction methods (Ben, 2026-12-11), on the shipped recipes and economy:
//
//   M1 yield          a fully supplied Mechanised site makes x2.0 the hand rate, and draws its
//                     authored inputs per unit of output; Tooled x1.5 in the ancient band.
//   M2 same labour    the method changes neither the workforce nor the wage reading.
//   M3 reserve        the deposit drains by exactly what the site makes, so twice as fast.
//   M4 partial supply a half-supplied site lands half way between the two rates; a shelf
//                     that cannot serve it leaves it at the hand rate, never below and never
//                     idle; an empty shelf imports, as a processor's input does.
//   M5 demand         a site posts its method's want, supplied or not.
//   M6 a building     no site switches its method (Ben, 2026-12-17): a Mechanised mine is built
//                     over a hand-dug one at 1.5x less the hand mine, which digs until it is done
//                     and then goes; a cancelled one refunds; a works' recipe on a mine and a
//                     method on a works are refused whole.
//   M7 the gate       Mechanised is refused until the nation holds Offshore Drilling; no other
//                     era's method is ever built.
//   M8 forecast       the quote and the prospective estimate read next month's revenue and
//                     input cost, at full, half and no supply.
//   M9 no world       the shipped world opens with no site on a method.
//   M10 a stack       three sites on a short shelf share it, and the estimates sum to what
//                     the stack then makes and draws.
//   M11 a shared shelf a site beside a hungrier works ends the month with no stock stranded,
//                     and the fuel billed is the fuel the two used.
//   M12 rivals        a rival nation builds a Mechanised mine over its own; a player's nation,
//                     seated or spectated, is never built for; nor a mine whose ore will not pay.
//
// --census <seed> <years> [steps]: the shipped world run forward with every nation on the
// rival layer: how many sites, stacks and nations mechanise, what engines are made and cost,
// what the step pays at each month's prices, and how long the deposits under sites last.
//
// --twin <seed> <ticks>: the shipped world, every nation handed the technology, run twice in
// one process: each tick's world must match part by part, and the first that does not is named.
//
// Build: bash tools/verify/build_lua_harness.sh extraction_methods
// ---------------------------------------------------------------------------
#include "harness_params.hpp"
#include "scripting/lua_state.hpp"
#include "world/building_profit.hpp"
#include "world/campaign_settle.hpp"
#include "world/components.hpp"
#include "world/construction.hpp"
#include "world/corp_ai.hpp"
#include "world/corp_command.hpp"
#include "world/digitisation_tree_data.hpp"
#include "world/economy_system.hpp"
#include "world/finish_campaign_world.hpp"
#include "world/hard_coded_world.hpp"
#include "world/market_clearing.hpp"
#include "world/nation_tech.hpp"
#include "world/orbital_system.hpp"
#include "world/placement_rules.hpp"
#include "world/recipe_registry.hpp"
#include "world/resource_names.hpp"
#include "world/site_quote.hpp"
#include "world/state_industry.hpp"
#include "world/works_roster.hpp"
#include "world/world.hpp"
#include "world/world_gen_config.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace
{
int g_fail = 0;
void check(bool ok, const std::string& what, double got = 0.0, double want = 0.0)
{
    std::printf("%s  %s", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) std::printf("   (got %.5f, want %.5f)", got, want);
    std::printf("\n");
    if (!ok) ++g_fail;
}
bool near(double a, double b, double rel = 1e-3) { return std::fabs(a - b) <= rel * std::fabs(b) + 1e-6; }
constexpr std::size_t ri(resource_type r) { return static_cast<std::size_t>(r); }
constexpr std::size_t iron = ri(resource_type::iron_ore);

void load(lua_state& lua, world_gen_config& cfg, works_registry& works, recipe_registry& reg)
{
    lua.load("scripts/world_gen.lua");
    cfg.load_from_lua(lua);
    lua.load("scripts/works.lua");
    works.load_from_lua(lua);
    lua.load("scripts/recipes.lua");
    lua.load("scripts/economy.lua");
    reg.load_from_lua(lua);
}

// One nation, one market, one roaded iron tile with a working hand-dug site. Power is taken
// off the sites (their own good, tested elsewhere) so the method's inputs are the subject.
struct fixture
{
    world     w;
    entity_id nation = null_entity, market = null_entity, tile = null_entity, site = null_entity;
};
fixture stage(const recipe_registry& reg, const world_gen_config& cfg, int sites = 1)
{
    fixture f;
    world& w = f.w;
    const entity_id body = w.create_entity();
    w.bodies[body] = body_component{};
    w.bodies[body].name = "Fixture";
    w.bodies[body].grid_width = 1;
    w.bodies[body].grid_height = 1;
    w.home_body = body; // home imports freely (MARKETS.md § An empty shelf imports)
    f.tile = w.create_entity();
    {
        tile_component tc{};
        tc.body = body;
        tc.substrate = terrain_substrate::rocky;
        tc.resource_deposit[iron]   = 2.0f;
        tc.resource_remaining[iron] = 1.0e6f;
        tc.road_edges = road_edges_on_every_side(1);
        w.tiles[f.tile] = tc;
    }
    f.market = w.create_entity();
    {
        market_component m;
        m.body        = body;
        m.centre_tile = f.tile;
        for (std::size_t r = 0; r < resource_count; ++r)
            m.base_price[r] = cfg.kepler_base_price[r];
        m.price = m.base_price;
        // Power on the shelf: the grid serves the site, so its method is what varies.
        m.inventory[ri(resource_type::power)] = 1.0e6f;
        w.markets[f.market] = m;
    }
    f.nation = w.create_entity();
    nation_component nc{};
    nc.name     = "Holder";
    nc.treasury = 1.0e6f;
    nc.tiles    = {f.tile};
    for (int i = 0; i < sites; ++i)
    {
        const entity_id s = w.create_entity();
        building_component b{};
        b.tile = f.tile;
        b.type = building_type::extraction_site;
        b.target_resource    = resource_type::iron_ore;
        b.workforce_assigned = 0.5f;
        b.workforce_auto     = false;
        w.buildings[s]  = b;
        w.stockpiles[s] = stockpile_component{};
        nc.state_assets.push_back(s);
        if (i == 0) f.site = s;
    }
    w.nations[f.nation] = nc;
    w.tile_to_nation[f.tile] = f.nation;
    {
        province pr{}; // one roaded province, so the grid reaches the site
        pr.id    = static_cast<std::uint32_t>(f.tile);
        pr.body  = body;
        pr.tiles = {f.tile};
        w.provinces.provinces = {pr};
        w.provinces.tile_province[f.tile] = pr.id;
    }
    (void)reg;
    return f;
}
// A logistics hub on the fixture's tile, so the build door finds it in reach (BL-323 S2).
void anchor(fixture& f)
{
    const entity_id hub = f.w.create_entity();
    building_component b{};
    b.tile = f.tile;
    b.type = building_type::inland_logistics_hub;
    f.w.buildings[hub] = b;
    f.w.nations.at(f.nation).state_assets.push_back(hub);
    invalidate_logistics_caches(f.w);
}
struct month { building_report row; float drained = 0.0f, wage = 0.0f, engines = 0.0f, fuel = 0.0f, imported = 0.0f; economy_report rep; };
month run(world w, const recipe_registry& reg, const fixture& f) // a copy: each row starts clean
{
    month m;
    const float had = w.tiles.at(f.tile).resource_remaining[iron];
    m.rep = run_economy_step(w, reg);
    if (const auto it = m.rep.building_row.find(f.site); it != m.rep.building_row.end())
        m.row = m.rep.buildings[it->second];
    else
        for (const building_report& r : m.rep.buildings)
            if (r.building == f.site) m.row = r;
    m.drained = had - w.tiles.at(f.tile).resource_remaining[iron];
    m.wage    = estimate_building_profit(w, reg, m.rep, f.site).wages;
    const auto bought = m.rep.purchases.find({f.nation, f.market});
    if (bought != m.rep.purchases.end())
    {
        m.engines = bought->second[ri(resource_type::engines)];
        m.fuel    = bought->second[ri(resource_type::refined_fuel)];
    }
    if (const auto im = m.rep.imports.find({f.nation, f.market}); im != m.rep.imports.end())
        m.imported = im->second[ri(resource_type::engines)];
    return m;
}

int node_index(const char* id)
{
    for (int i = 0; i < static_cast<int>(io::dg::node_count); ++i)
        if (std::string(io::dg::nodes[static_cast<std::size_t>(i)].id) == id) return i;
    return -1;
}

void run_rules(recipe_registry& reg, const world_gen_config& cfg)
{
    reg.set_era(era_band::industrial);
    const std::uint16_t mech = reg.recipe_id("extraction_mechanised"), tooled = reg.recipe_id("extraction_tooled");
    const recipe& M = *reg.get_recipe(mech);
    constexpr std::size_t EN = ri(resource_type::engines), RF = ri(resource_type::refined_fuel);

    const fixture hand = stage(reg, cfg);
    const month   mh   = run(hand.w, reg, hand);
    const float   root = mh.row.output_quantity;
    check(root > 0.0f, "M1 the hand-dug site works", root, 1);
    if (!(root > 0.0f))
        std::printf("      rows %zu, labour %.3f, power need %.4f fill %.2f, idle %d\n", mh.rep.buildings.size(),
                    mh.row.effective_workforce, mh.row.power_need, mh.row.power_fill, mh.row.idle);
    if (!(root > 0.0f)) return;

    fixture full = hand;
    full.w.buildings.at(full.site).recipe = mech;
    full.w.markets.at(full.market).inventory[EN] = 1.0e4f;
    full.w.markets.at(full.market).inventory[RF] = 1.0e4f;
    const month mf = run(full.w, reg, full);
    check(near(mf.row.output_quantity, 2.0 * root), "M1 fully supplied, Mechanised makes x2.0 the hand rate",
          mf.row.output_quantity, 2.0 * root);
    check(near(mf.engines / mf.row.output_quantity, M.inputs[EN], 1e-5) && near(mf.fuel / mf.row.output_quantity, M.inputs[RF], 1e-5),
          "M1 it draws its authored engines and fuel per unit of output", mf.engines / mf.row.output_quantity, M.inputs[EN]);
    check(mf.row.effective_workforce == mh.row.effective_workforce && mf.wage == mh.wage && mh.wage > 0.0f,
          "M2 the same labour and the same wage", mf.wage, mh.wage);
    check(near(mh.drained, root, 5e-2) && near(mf.drained, mf.row.output_quantity, 5e-2) && near(mf.drained, 2.0 * mh.drained, 5e-2),
          "M3 the deposit drains by what the site makes, twice as fast", mf.drained, 2.0 * mh.drained);

    fixture half = full;
    half.w.markets.at(half.market).inventory[EN] = 0.5f * M.inputs[EN] * 2.0f * root;
    const month mp = run(half.w, reg, half);
    check(near(mp.row.output_quantity, 1.5 * root), "M4 half the engines: half way between the rates", mp.row.output_quantity, 1.5 * root);
    check(near(mp.fuel, 0.5 * mf.fuel, 1e-3) && mp.row.has_limiting && mp.row.limiting_input == resource_type::engines,
          "M4 it draws fuel in step and names engines as what it is short of", mp.fuel, 0.5 * mf.fuel);
    // Out of reach: no base price, so the good can be neither bought nor imported.
    fixture none = full;
    none.w.markets.at(none.market).inventory[EN] = 0.0f;
    none.w.markets.at(none.market).base_price[EN] = 0.0f;
    none.w.markets.at(none.market).price[EN] = 0.0f;
    const month mn = run(none.w, reg, none);
    check(mn.row.output_quantity == root && mn.row.active && !mn.row.idle && mn.fuel == 0.0f,
          "M4 no engines to be had: the hand rate exactly, not idle, and it wastes no fuel", mn.row.output_quantity, root);
    fixture bare = full;
    bare.w.markets.at(bare.market).inventory[EN] = 0.0f;
    const month mb = run(bare.w, reg, bare);
    check(near(mb.row.output_quantity, 2.0 * root) && near(mb.imported, 1.5 * M.inputs[EN] * 2.0 * root, 1e-4)
              && mb.engines == 0.0f && near(mb.fuel, mf.fuel, 1e-4),
          "M4 an empty shelf: the full rate, its engines imported at 1.5x the quantity", mb.imported, 1.5 * M.inputs[EN] * 2.0 * root);
    const auto want = [&](const month& m, const fixture& f, std::size_t r) {
        const auto it = m.rep.wants.find({f.nation, f.market});
        return it != m.rep.wants.end() ? it->second[r] : 0.0f;
    };
    check(near(want(mf, full, EN), M.inputs[EN] * 2.0 * root, 1e-4) && near(want(mb, bare, EN), M.inputs[EN] * 2.0 * root, 1e-4)
              && want(mh, hand, EN) == 0.0f,
          "M5 a site posts its method's whole want, supplied or not; a hand-dug one posts none",
          want(mb, bare, EN), M.inputs[EN] * 2.0 * root);

    // A spent deposit: the method's faster draw never yields less than digging by hand.
    for (const float left : {0.02f, 0.06f, 0.3f, 2.0f, 12.0f})
    {
        fixture a = hand, b = full;
        a.w.tiles.at(a.tile).resource_remaining[iron] = left * root;
        b.w.tiles.at(b.tile).resource_remaining[iron] = left * root;
        const month ma = run(a.w, reg, a), mb = run(b.w, reg, b);
        check(mb.row.output_quantity >= ma.row.output_quantity * 0.999f && mb.drained <= left * root * 1.001f,
              "M3 " + std::to_string(left) + " months left: no worse than by hand, and no more than is there",
              mb.row.output_quantity, ma.row.output_quantity);
    }

    // M6/M7: A MINE'S METHOD IS ITS BUILDING (Ben, 2026-12-17; PRODUCTION.md § A method is a
    // building). No site switches its method. A deeper one is a mine of its own, built over a
    // hand-dug mine on the deposit, at 1.5x a hand mine less the hand mine it trades in; the
    // old mine digs until the new one is done, which then takes its place.
    const int ex_a = node_index("DG-PR-EX-A");
    check(ex_a >= 0 && recipe_unlock_node_name("extraction_mechanised") == "Offshore Drilling",
          "M7 the tree opens Mechanised at Offshore Drilling");
    const std::uint16_t hand_id = reg.extraction_root_id();
    fixture d = stage(reg, cfg, 3);
    anchor(d);
    const float purse = d.w.nations.at(d.nation).treasury;
    {
        corp_command c;
        c.corp = d.nation; c.verb = corp_verb::set_recipe; c.subject = d.site;
        for (const std::uint16_t to : {mech, tooled, hand_id, reg.recipe_id("steel"), no_recipe,
                                       static_cast<std::uint16_t>(60000)})
        {
            c.recipe = to;
            check(apply_corp_command(d.w, reg, c) != corp_command_result::applied
                      && d.w.buildings.at(d.site).recipe == no_recipe && d.w.nations.at(d.nation).treasury == purse,
                  "M6 no site switches its method: recipe " + std::to_string(to) + " is refused, nothing moves");
        }
    }
    const std::size_t stood = d.w.buildings.size();
    const auto build = [&](fixture& f, building_type type, std::uint16_t m, entity_id& made) {
        return construct_nation(f.w, reg, f.nation, f.tile, type, resource_type::iron_ore, m, made);
    };
    entity_id made = null_entity;
    check(build(d, building_type::extraction_site, mech, made) == construction_result::tech_locked
              && d.w.buildings.size() == stood && d.w.nations.at(d.nation).treasury == purse,
          "M7 before the technology a Mechanised mine is refused whole, nothing spent");
    if (ex_a >= 0) d.w.nation_tech[d.nation].held.set(static_cast<std::size_t>(ex_a));
    check(build(d, building_type::extraction_site, tooled, made) == construction_result::invalid_tile
              && d.w.buildings.size() == stood, "M7 the ancient band's Tooled is not built in the industrial band");
    for (const std::uint16_t bad : {hand_id, tooled, mech})
    {
        corp_command o;
        o.corp = d.nation; o.verb = corp_verb::build; o.tile = d.tile;
        o.type = building_type::processing_facility; o.recipe = bad;
        check(apply_corp_command(d.w, reg, o) != corp_command_result::applied
                  && build(d, building_type::processing_facility, bad, made) == construction_result::invalid_tile
                  && d.w.buildings.size() == stood && d.w.nations.at(d.nation).treasury == purse,
              "M6 the build door refuses a works on extraction method " + std::to_string(bad));
    }
    check(build(d, building_type::extraction_site, reg.recipe_id("steel"), made) == construction_result::invalid_tile
              && d.w.buildings.size() == stood, "M6 and a mine on a works' recipe");
    {
        // The price, on bare ground and over a hand-dug mine.
        fixture bare0 = stage(reg, cfg, 0);
        anchor(bare0);
        const float h0 = construction_capex(bare0.w, reg, bare0.tile, building_type::extraction_site, resource_type::iron_ore, no_recipe);
        const float m0 = construction_capex(bare0.w, reg, bare0.tile, building_type::extraction_site, resource_type::iron_ore, mech);
        check(h0 > 0.0f && near(m0, 1.5 * h0, 1e-4), "M6 on bare ground a Mechanised mine costs 1.5x a hand-dug one", m0, 1.5 * h0);
        const float h3 = construction_capex(d.w, reg, d.tile, building_type::extraction_site, resource_type::iron_ore, no_recipe);
        const float m3 = construction_capex(d.w, reg, d.tile, building_type::extraction_site, resource_type::iron_ore, mech);
        check(near(m3, 0.5 * h3, 2e-3), "M6 over a hand-dug mine it costs that less the hand mine: 0.5x", m3, 0.5 * h3);
    }
    {
        fixture twin = d; // the same ground, full: three mines is the deposit's stack
        entity_id hand_made = null_entity;
        const construction_result twin_r = build(twin, building_type::extraction_site, no_recipe, hand_made);
        check(twin_r != construction_result::placed && twin.w.buildings.size() == stood,
              "M6 the deposit's stack is full: a fourth hand-dug mine is refused", static_cast<int>(twin_r), 1);
    }
    const construction_result up_r = build(d, building_type::extraction_site, mech, made);
    check(up_r == construction_result::placed && made != null_entity && d.w.buildings.at(made).recipe == mech
              && d.w.buildings.at(made).replaces == d.site
              && d.w.buildings.at(made).bill_permille == reg.trade_in_bill_permille(),
          "M6 but a Mechanised mine is placed over the full stack, trading in its oldest hand-dug mine",
          static_cast<int>(up_r), 0);
    if (up_r != construction_result::placed)
        return;
    {
        const building_component& s = d.w.buildings.at(made);
        const float dur  = reg.economics(building_type::extraction_site).build_duration_ticks;
        const float hand_credits = reg.live_build_credits(building_type::extraction_site, resource_type::iron_ore, no_recipe)
                                 * static_cast<float>(s.days_remaining) / (dur * k_construction_quarter_days);
        check(near(s.build_credit_paid, 0.5 * hand_credits, 2e-3) && near(purse - d.w.nations.at(d.nation).treasury, s.build_credit_paid, 1e-3),
              "M6 and pays half a hand mine's credits up front", s.build_credit_paid, 0.5 * hand_credits);
    }
    {
        // The day it completes, the old mine's stock passes to the new one.
        fixture done = d;
        building_component& s = done.w.buildings.at(made);
        s.ticks_remaining = 0; s.days_remaining = 0;
        done.w.stockpiles[done.site].quantities[iron] = 4.5f;
        done.w.stockpiles[made].quantities[iron]      = 1.0f;
        done.w.buildings.at(done.site).workforce_target = 137;
        complete_trade_in(done.w, made);
        check(done.w.buildings.at(made).workforce_target == 137 && !done.w.buildings.at(made).workforce_auto,
              "M6 the new mine takes the old one's staffing dial");
        check(done.w.buildings.count(done.site) == 0 && done.w.stockpiles.count(done.site) == 0
                  && done.w.stockpiles.at(made).quantities[iron] == 5.5f && done.w.buildings.at(made).replaces == null_entity,
              "M6 the old mine's stock passes to the new one, and the old one goes");
        const auto& assets = done.w.nations.at(done.nation).state_assets;
        check(std::find(assets.begin(), assets.end(), done.site) == assets.end(), "M6 and leaves the nation's books");
    }
    {
        fixture cut = d; // a cancelled upgrade: the hand mine stays, the credits come back
        const float paid = cut.w.buildings.at(made).build_credit_paid;
        const float owed = cut.w.nations.at(cut.nation).refund_unbooked;
        check(demolish_state_building(cut.w, cut.nation, made) && cut.w.buildings.count(cut.site) != 0
                  && near(cut.w.nations.at(cut.nation).refund_unbooked - owed, paid, 1e-4),
              "M6 a cancelled upgrade keeps the hand-dug mine and refunds its credits", paid, 0.0);
    }
    {
        // The hand-dug mine digs on while the new one is built; the day it completes it goes,
        // its staffing and its stock passing to the Mechanised mine.
        world& w = d.w;
        market_component& mk = w.markets.at(d.market);
        const auto row = reg.resource_build_cost_for(building_type::extraction_site, resource_type::iron_ore, mech);
        for (std::size_t r = 0; r < resource_count; ++r)
            if (row[r] > 0.0f) mk.inventory[r] += 1.0e5f;
        bool dug_meanwhile = false, dug_last = false;
        int  months = 0;
        while (w.buildings.count(made) != 0 && w.buildings.at(made).ticks_remaining > 0 && months < 12)
        {
            const economy_report rep = run_economy_step(w, reg);
            ++months;
            dug_last = false;
            for (const building_report& r : rep.buildings)
                if (r.building == d.site && r.output_quantity > 0.0f) dug_meanwhile = dug_last = true;
            if (w.buildings.count(made) != 0 && w.buildings.at(made).ticks_remaining > 0)
                check(w.buildings.count(d.site) != 0, "M6 month " + std::to_string(months) + ": the hand-dug mine still stands");
        }
        // The old mine goes as the next quarter opens, having dug its days of this one.
        check(w.buildings.count(d.site) != 0, "M6 the quarter it opens, the hand-dug mine still stands");
        (void)run_economy_step(w, reg);
        int mines = 0;
        for (const auto& [id, b] : w.buildings) { (void)id; mines += b.type == building_type::extraction_site; }
        check(dug_meanwhile, "M6 the hand-dug mine digs while the new one is built");
        // Review fix: the quarter the upgrade opens, the old mine still digs its days before.
        check(dug_last, "M6 the hand-dug mine digs its days in the quarter its upgrade opens");
        check(w.buildings.count(made) != 0 && w.buildings.at(made).ticks_remaining <= 0 && w.buildings.count(d.site) == 0
                  && w.buildings.at(made).replaces == null_entity && mines == 3,
              "M6 on completion the hand-dug mine is gone and the stack is three mines again", mines, 3);
    }

    // W: A WORKS' UPGRADE IS A BUILDING (Ben, 2026-12-17; PRODUCTION.md § A method is a building).
    // The Steel Mill: the Computerised Mill is its upgrade, the iron-nickel mill its variant.
    {
        const std::uint16_t mill = reg.recipe_id("steel"), bess = reg.recipe_id("steel_computerised"),
                            nick = reg.recipe_id("steel_from_iron_nickel");
        const auto works = [&](fixture& f, std::uint16_t m, entity_id& made) {
            return construct_nation(f.w, reg, f.nation, f.tile, building_type::processing_facility,
                                    resource_type::steel, m, made);
        };
        const auto finish = [&](fixture& f, entity_id b) { // stands complete, as a month of building leaves it
            f.w.buildings.at(b).ticks_remaining = 0;
            f.w.buildings.at(b).days_remaining  = 0;
        };
        const auto quote = [&](const fixture& f, std::uint16_t m) {
            return construction_capex(f.w, reg, f.tile, building_type::processing_facility, resource_type::steel, m);
        };
        fixture g = stage(reg, cfg, 0);
        anchor(g);
        for (int i = 0; i < io::dg::node_count; ++i) // Packet Networks opens the upgrade
            if (std::string(io::dg::nodes[static_cast<std::size_t>(i)].id) == "DG-NE-MK-B")
                g.w.nation_tech[g.nation].held.set(static_cast<std::size_t>(i));
        {
            const entity_id town = g.w.create_entity(); // a works draws its hands from a centre near it
            g.w.population_centres[town] = population_centre_component{};
            g.w.population_centre_tile[town] = g.tile;
        }
        check(near(quote(g, bess), 1.5 * quote(g, mill), 1e-4) && near(quote(g, nick), quote(g, mill), 1e-4),
              "W1 on bare ground the Computerised Mill costs 1.5x a Steel Mill; the variant costs the same",
              quote(g, bess), 1.5 * quote(g, mill));
        entity_id m1 = null_entity, b1 = null_entity, v1 = null_entity;
        const construction_result r1 = works(g, mill, m1);
        check(r1 == construction_result::placed, "W2 a Steel Mill is built", static_cast<int>(r1), 0);
        if (r1 != construction_result::placed)
            return;
        finish(g, m1);
        check(near(quote(g, bess), 0.5 * quote(g, mill), 2e-3), "W2 over it the converter costs half a mill",
              quote(g, bess), 0.5 * quote(g, mill));
        fixture h = g; // the variant beside it instead
        const construction_result rv = works(h, nick, v1);
        check(rv == construction_result::placed && h.w.buildings.at(v1).replaces == null_entity
                  && h.w.buildings.at(v1).recipe == nick && h.w.buildings.at(m1).recipe == mill,
              "W3 a variant is a building of its own: built beside the mill, trading nothing in", static_cast<int>(rv), 0);
        if (rv == construction_result::placed)
        {
            finish(h, v1);
            check(product_stack_members(h.w, reg, h.tile, mill).size() == 1
                      && product_stack_members(h.w, reg, h.tile, nick).size() == 1,
                  "W3 the mill and the variant are two stacks");
            entity_id b2 = null_entity;
            check(works(h, bess, b2) == construction_result::placed && h.w.buildings.at(b2).replaces == m1,
                  "W4 an upgrade trades in the oldest building of the tier below");
            entity_id b3 = null_entity;
            fixture k = h;
            k.w.buildings.at(b2).ticks_remaining = 0; // the converter stands; the variant is left below it
            k.w.buildings.at(b2).days_remaining  = 0;
            complete_trade_in(k.w, b2);
            check(works(k, bess, b3) == construction_result::placed && k.w.buildings.at(b3).replaces == v1,
                  "W4 and the variant is the tier below too");
        }
        const float purse = g.w.nations.at(g.nation).treasury;
        const construction_result rb = works(g, bess, b1);
        check(rb == construction_result::placed && g.w.buildings.at(b1).replaces == m1 && g.w.buildings.at(b1).recipe == bess
                  && near(purse - g.w.nations.at(g.nation).treasury, g.w.buildings.at(b1).build_credit_paid, 1e-3),
              "W5 the converter placed over the mill trades it in, and pays its credits", static_cast<int>(rb), 0);
        if (rb == construction_result::placed)
        {
            // While the converter builds, the mill is claimed: a second converter finds nothing
            // below it to trade in, and is quoted whole.
            check(near(quote(g, bess), 1.5 * quote(g, mill), 2e-3) && trade_in_building(g.w, reg, g.tile,
                      building_type::processing_facility, resource_type::steel, bess) == null_entity,
                  "W5 the mill, claimed by its converter, is not traded in twice", quote(g, bess), 1.5 * quote(g, mill));
            fixture done = g;
            finish(done, b1);
            complete_trade_in(done.w, b1);
            check(done.w.buildings.count(m1) == 0 && done.w.buildings.at(b1).replaces == null_entity
                      && product_stack_members(done.w, reg, done.tile, bess).size() == 1
                      && product_stack_members(done.w, reg, done.tile, mill).empty(),
                  "W6 on completion the mill is gone and the converter stands in its place");
            fixture cut = g;
            check(demolish_state_building(cut.w, cut.nation, b1) && cut.w.buildings.count(m1) != 0,
                  "W7 a cancelled converter leaves the mill standing");
        }
    }

    // M8: what the two forecasts say of next month, at four supplies.
    for (const auto& [f, name] : {std::pair<const fixture*, const char*>{&full, "full"}, {&half, "half"}, {&bare, "imported"}, {&none, "no"}})
    {
        world w = f->w;
        const building_component& b = w.buildings.at(f->site); // the building itself: the estimate knows it by identity
        site_quote_context cx = make_site_quote_context(w, reg, nullptr);
        const site_quote    q = quote_site(w, reg, cx, f->tile, b.type, b.target_resource, b.recipe, 1.0f, f->site, &b);
        const building_profit e = estimate_prospective_profit(w, reg, f->tile, b.type, b.target_resource, b.recipe, &b);
        const month m = run(w, reg, *f);
        const market_component& mk = w.markets.at(f->market);
        const float price = mk.price[iron];
        const float bill  = m.engines * mk.price[EN] + m.fuel * mk.price[RF]
            + m.imported * import_price(mk, EN, reg.price_band().import_mult, reg.price_band().ceil_mult);
        check(near(e.revenue, m.row.output_quantity * price, 2e-2), std::string("M8 ") + name + " supply: the estimate's revenue is the month's",
              e.revenue, m.row.output_quantity * price);
        check(near(e.input_cost - e.power_cost, bill, 2e-2), std::string("M8 ") + name + " supply: the estimate's input cost is the month's",
              e.input_cost - e.power_cost, bill);
        check(q.profit.method_units == e.method_units && near(q.profit.input_cost, e.input_cost, 1e-3),
              std::string("M8 ") + name + " supply: the quote agrees with the estimate", q.profit.input_cost, e.input_cost);
    }

    // M10: three sites, engines for half of what they want between them.
    {
        fixture s3 = stage(reg, cfg, 3);
        for (auto& [id, b] : s3.w.buildings) { (void)id; b.recipe = mech; }
        s3.w.markets.at(s3.market).inventory[EN] = 0.5f * 3.0f * M.inputs[EN] * 2.0f * root;
        s3.w.markets.at(s3.market).inventory[RF] = 1.0e4f;
        double est_rev = 0, est_in = 0, made = 0;
        for (const auto& [id, b] : s3.w.buildings)
        {
            (void)id;
            const building_profit e = estimate_prospective_profit(s3.w, reg, s3.tile, b.type, b.target_resource, b.recipe, &b);
            est_rev += e.revenue; est_in += e.input_cost - e.power_cost;
        }
        const month m = run(s3.w, reg, s3);
        for (const building_report& r : m.rep.buildings) made += r.output_quantity;
        const market_component& mk = s3.w.markets.at(s3.market);
        const double bill = m.engines * mk.price[EN] + m.fuel * mk.price[RF]
            + m.imported * import_price(mk, EN, reg.price_band().import_mult, reg.price_band().ceil_mult);
        std::printf("      three sites made %.3f (hand %.3f each), drew %.5f engines, imported %.5f\n", made, root, m.engines, m.imported);
        check(near(est_rev, 1.5 * 3.0 * root * mk.price[iron], 2e-2), "M10 the estimates read the shelf for the whole stack: half a fill each",
              est_rev, 1.5 * 3.0 * root * mk.price[iron]);
        check(near(made, 1.5 * 3.0 * root) && near(m.engines, 0.5 * 3.0 * M.inputs[EN] * 2.0 * root, 1e-3) && m.imported == 0.0f,
              "M10 the stack draws the shelf out between them", made, 1.5 * 3.0 * root);
        check(est_rev <= made * mk.price[iron] * 1.02 && est_in <= bill * 1.02, "M10 the estimates never promise more than the month makes",
              est_rev, made * mk.price[iron]);
    }

    // M10 again: the row's bill is what its inputs cost, on a shelf the draw empties (which read
    // afterwards looks like an import at three times the price).
    for (const bool empty : {false, true})
    {
        fixture s3 = stage(reg, cfg, 3);
        for (auto& [id, b] : s3.w.buildings) { (void)id; b.recipe = mech; }
        market_component& mk = s3.w.markets.at(s3.market);
        mk.inventory[EN] = empty ? 0.0f : 0.5f * 3.0f * M.inputs[EN] * 2.0f * root;
        mk.inventory[RF] = empty ? 0.0f : 0.5f * 3.0f * M.inputs[RF] * 2.0f * root;
        const economy_report rep = run_economy_step(s3.w, reg);
        double rows = 0, cards = 0, cost = 0;
        for (const building_report& r : rep.buildings)
        {
            rows += r.method_bill;
            const building_profit e = estimate_building_profit(s3.w, reg, rep, r.building);
            cards += e.input_cost - e.power_cost;
        }
        const std::pair<entity_id, entity_id> key{s3.nation, s3.market};
        for (const std::size_t r : {EN, RF})
        {
            if (const auto it = rep.purchases.find(key); it != rep.purchases.end()) cost += it->second[r] * posted_price(mk, r);
            if (const auto it = rep.imports.find(key); it != rep.imports.end())
                cost += it->second[r] * import_price(mk, r, reg.price_band().import_mult, reg.price_band().ceil_mult);
        }
        check(cost > 0.0 && near(rows, cost, 1e-3) && near(cards, cost, 1e-3),
              std::string("M10 the rows and the cards bill what was drawn, ") + (empty ? "imported" : "off a shelf it emptied"), rows, cost);
    }

    // M11: one shelf of refined fuel, a site and a works that wants far more of it.
    {
        // The era's first works recipe burning refined fuel beside another bought good, which is
        // kept short and unimportable: the works holds a floor on the fuel and cannot use it all.
        std::uint16_t thirsty = no_recipe;
        std::size_t   other   = resource_count;
        for (std::size_t i = 0; i < reg.recipe_count() && thirsty == no_recipe; ++i)
            if (const recipe* rc = reg.get_recipe(static_cast<std::uint16_t>(i));
                rc != nullptr && !rc->extraction && !rc->retired && rc->inputs[RF] > 0.0f && era_permits(reg.era(), rc->era))
                for (std::size_t r = 0; r < resource_count && thirsty == no_recipe; ++r)
                    if (r != RF && r != EN && r != ri(resource_type::power) && rc->inputs[r] > 0.0f)
                    {
                        thirsty = static_cast<std::uint16_t>(i);
                        other   = r;
                    }
        check(thirsty != no_recipe, "M11 a works recipe burns refined fuel");
        if (thirsty != no_recipe)
        {
            const recipe& T = *reg.get_recipe(thirsty);
            fixture g = full;
            const entity_id mill = g.w.create_entity();
            building_component b{};
            b.tile = g.tile; b.type = building_type::processing_facility; b.recipe = thirsty;
            b.workforce_assigned = 0.5f; b.workforce_auto = false;
            g.w.buildings[mill]  = b;
            g.w.stockpiles[mill] = stockpile_component{};
            g.w.nations.at(g.nation).state_assets.push_back(mill);
            for (std::size_t r = 0; r < resource_count; ++r)
                if (r != RF && T.inputs[r] > 0.0f) g.w.markets.at(g.market).inventory[r] = 1.0e4f;
            const float batches    = reg.economics(building_type::processing_facility).base_rate * 0.5f;
            const float site_want  = M.inputs[RF] * 2.0f * root, works_want = T.inputs[RF] * batches;
            market_component& gm   = g.w.markets.at(g.market);
            gm.inventory[RF]       = 0.6f * (site_want + works_want);
            gm.inventory[other]    = 0.3f * T.inputs[other] * batches;
            gm.base_price[other]   = 0.0f;
            world after = g.w;
            const economy_report rep = run_economy_step(after, reg);
            const building_report* sr = nullptr; const building_report* pr = nullptr;
            for (const building_report& r : rep.buildings) { if (r.building == g.site) sr = &r; if (r.building == mill) pr = &r; }
            const float left = after.markets.at(g.market).inventory[RF];
            std::printf("      %s beside it ran %.2f; the site filled %.2f, made %.3f; %.6f fuel left\n", T.name.c_str(),
                        pr != nullptr ? pr->run : -1.0f, sr != nullptr ? sr->method_fill : -1.0f,
                        sr != nullptr ? sr->output_quantity : -1.0f, left);
            check(pr != nullptr && pr->run > 0.0f && pr->run < 0.999f && left > 0.0f, "M11 the works leaves fuel it cannot use", pr != nullptr ? pr->run : -1, 0.3);
            check(sr != nullptr && sr->method_fill > 0.999f && near(sr->output_quantity, 2.0 * root),
                  "M11 and the site's second turn draws it, up to its full rate", sr != nullptr ? sr->method_fill : 0, 1);
            const auto bought = rep.purchases.find({g.nation, g.market});
            const auto im     = rep.imports.find({g.nation, g.market});
            const double drew = (bought != rep.purchases.end() ? bought->second[RF] : 0.0f)
                              + (im != rep.imports.end() ? im->second[RF] / k_import_quantity_mult : 0.0f);
            // The works' own full need, read from its recipe at the run it reached.
            const double works_drew = pr != nullptr ? T.inputs[RF] * pr->run * reg.economics(building_type::processing_facility).base_rate * 0.5 : 0;
            check(sr != nullptr && near(drew, works_drew + M.inputs[RF] * sr->method_units, 1e-2),
                  "M11 the fuel billed is the fuel the two of them used", drew, works_drew + (sr != nullptr ? M.inputs[RF] * sr->method_units : 0));
        }
    }

    // The funding gate's bound covers the month's bill, imports at what they cost.
    {
        const building_component& b = bare.w.buildings.at(bare.site);
        building_component by_hand = b;
        by_hand.recipe = no_recipe;
        const float more = state_building_cost_bound(bare.w, reg, b) - state_building_cost_bound(bare.w, reg, by_hand);
        const market_component& mk = bare.w.markets.at(bare.market);
        const double bill = mb.fuel * mk.price[RF]
            + mb.imported * import_price(mk, EN, reg.price_band().import_mult, reg.price_band().ceil_mult);
        check(more >= bill * 0.999, "M8 the funding gate reserves what the method's inputs will bill, imports included", more, bill);
    }

    // M12: the rival layer builds the upgrade (Ben, 2026-12-17; AI_OPPONENT.md § 11).
    {
        const auto after = [&](bool seated, bool spectating, float steep, float dear = 1.0f) {
            fixture r = full;
            anchor(r);
            world&  w = r.w;
            w.buildings.at(r.site).recipe = no_recipe;
            for (auto& [id, bc] : w.bodies) { (void)id; bc.survey.phase = survey_phase::surveyed; }
            if (ex_a >= 0) w.nation_tech[r.nation].held.set(static_cast<std::size_t>(ex_a));
            if (seated) w.player_entity = r.nation;
            market_component& mk = w.markets.at(r.market);
            mk.demand[iron] = 1.0e4f; // a market that takes all it is sent
            const auto row = reg.resource_build_cost_for(building_type::extraction_site, resource_type::iron_ore, mech);
            for (std::size_t m = 0; m < resource_count; ++m)
                if (row[m] > 0.0f) mk.inventory[m] += 1.0e5f; // what a mine is built of
            mk.inventory[EN] = mk.inventory[RF] = 0.0f; // imported: the first mine's case
            mk.price[iron] = mk.base_price[iron] *= steep;
            for (const std::size_t in : {EN, RF}) mk.price[in] = mk.base_price[in] *= dear;
            corp_ai_params p{};
            p.spectating = spectating;
            for (int t = 1; t <= 24; ++t) // long enough for a second mine's upgrade to finish
            {
                w.current_econ_tick = t;
                economy_report rep = run_economy_step(w, reg);
                w.markets.at(r.market).demand[iron] = 1.0e4f;
                run_corp_strategic_step(w, reg, rep, t, p);
            }
            int mechanised = 0, hand = 0;
            for (const auto& [id, b] : w.buildings)
                if (b.type == building_type::extraction_site && b.ticks_remaining <= 0)
                    (b.recipe == mech ? mechanised : hand) += 1;
            return mechanised >= 1 && hand == 0; // a paying deposit may take a second mine, upgraded too
        };
        check(after(false, false, 10.0f), "M12 a rival nation builds Mechanised mines over its own hand-dug ones");
        check(!after(true, false, 10.0f), "M12 the player's seated nation is never built for");
        check(!after(true, true, 10.0f), "M12 nor the player's nation under spectate");
        check(!after(false, false, 0.02f), "M12 a rival keeps a hand-dug mine where the ore will not pay for the inputs");
        check(!after(false, false, 2.0f, 20.0f), "M12 or where the inputs are dear");
    }

    // Tooled, in its own band: built over a hand-dug mine with no technology, x1.5 once standing.
    reg.set_era(era_band::ancient);
    {
        fixture ta = stage(reg, cfg);
        anchor(ta);
        entity_id tm = null_entity;
        check(construct_nation(ta.w, reg, ta.nation, ta.tile, building_type::extraction_site, resource_type::iron_ore,
                               tooled, tm) == construction_result::placed && ta.w.buildings.at(tm).replaces == ta.site,
              "M1 the ancient band: a Tooled mine is built over a hand-dug one with no technology");
        fixture tb = stage(reg, cfg);
        const month t0 = run(tb.w, reg, tb);
        tb.w.buildings.at(tb.site).recipe = tooled; // as it stands once built
        tb.w.markets.at(tb.market).inventory[ri(resource_type::tools)] = 1.0e4f;
        const month t1 = run(tb.w, reg, tb);
        check(t0.row.output_quantity > 0.0f && near(t1.row.output_quantity, 1.5 * t0.row.output_quantity),
              "M1 a Tooled mine makes x1.5", t1.row.output_quantity, 1.5 * t0.row.output_quantity);
    }
    reg.set_era(era_band::industrial);
}

void census(const recipe_registry& reg, world& w, int years, int step_years)
{
    const std::uint16_t mech = reg.recipe_id("extraction_mechanised");
    const recipe& M = *reg.get_recipe(mech);
    constexpr std::size_t EN = ri(resource_type::engines), AU = ri(resource_type::automobiles), RF = ri(resource_type::refined_fuel);
    double yr_en = 0, yr_au = 0, yr_drawn = 0, full_want = 0;
    std::map<std::string, double> err; // forecast audit
    double q_rev = 0, m_rev = 0, q_in = 0, m_in = 0, abs_err = 0; int audited = 0;
    std::map<std::string, double> miss; std::map<std::string, int> missed;
    std::map<entity_id, std::uint16_t> on_was; std::map<entity_id, int> stepped_at; // steps taken, and taken back within a year
    int fwd = 0, back = 0, quick = 0;
    double h_q = 0, h_m = 0, h_abs = 0; int h_n = 0; // the control: hand-dug sites, the same forecast
    economy_report last;
    for (int k = 1; k <= years * k_econ_ticks_per_year; ++k)
    {
        const bool audit = k % k_econ_ticks_per_year == 6;
        proc_trace_armed() = true;
        std::map<entity_id, building_profit> said;
        std::map<entity_id, std::pair<double, int>> then; // the price it was said at, and the staffing dial
        if (audit)
            for (const auto& [id, b] : w.buildings)
                if (b.type == building_type::extraction_site && !b.decommissioned && b.ticks_remaining <= 0 && !b.state_idle)
                {
                    said[id] = estimate_prospective_profit(w, reg, b.tile, b.type, b.target_resource, b.recipe, &b);
                    then[id] = {posted_price(w.markets.at(market_for_tile(w, b.tile)), ri(b.target_resource)), b.workforce_target};
                }
        advance_orbits(w, static_cast<double>(k_econ_tick_days));
        const int day = k * k_econ_tick_days;
        w.current_day_tick = day;
        settle_tick_result t = run_settle_tick(w, reg, k_campaign_settle_ticks + (k - 1), day, /*spectating=*/true, nullptr);
        for (const building_report& r : t.report.buildings)
        {
            if (r.type == building_type::processing_facility && r.active)
                if (const recipe* rc = reg.get_recipe(r.recipe))
                {
                    if (rc->outputs[EN] > 0) yr_en += r.output_quantity;
                    if (rc->outputs[AU] > 0) yr_au += r.output_quantity;
                }
            if (r.type == building_type::extraction_site && r.method_units > 0) yr_drawn += M.inputs[EN] * r.method_units;
            if (r.type == building_type::extraction_site) full_want += r.wanted[EN] + r.suppressed[EN];
            if (const auto it = said.find(r.building); it != said.end())
            {
                const market_component& mk = w.markets.at(market_for_tile(w, w.buildings.at(r.building).tile));
                const double p = mk.price[ri(r.target_resource)];
                if (w.buildings.at(r.building).recipe != mech)
                {
                    h_q += it->second.revenue; h_m += r.output_quantity * p; ++h_n;
                    h_abs += std::fabs(it->second.revenue - r.output_quantity * p);
                    continue;
                }
                const double rev = r.output_quantity * p, in = r.method_units * (M.inputs[EN] * method_input_unit_cost(w, reg, mk, EN) + M.inputs[RF] * method_input_unit_cost(w, reg, mk, RF));
                // Where a miss comes from: the price moving, the dial moving, labour or power short,
                // or the method itself (what is left).
                const auto& [p0, dial] = then.at(r.building);
                const double units = p0 > 0 ? it->second.revenue / p0 : 0;
                miss["price"] += std::fabs(units * (p - p0));
                const double off = std::fabs(units - r.output_quantity) * p;
                const building_component& nb = w.buildings.at(r.building);
                const char* why = off <= 0.02 * std::max(rev, static_cast<double>(it->second.revenue)) ? "none"
                    : nb.workforce_target != dial ? "staffing dial"
                    : r.power_fill < reg.t_full() ? "power"
                    : r.effective_workforce < 0.98f * nb.workforce_assigned ? "labour"
                    : r.exhausted || nb.decommissioned || nb.state_idle ? "stopped"
                    : r.method_fill < 0.98f ? "shelf shared" : "other";
                miss[why] += off; ++missed[why];
                q_rev += it->second.revenue; m_rev += rev; abs_err += std::fabs(it->second.revenue - rev);
                q_in += it->second.input_cost - it->second.power_cost; m_in += in; ++audited;
            }
        }
        last = std::move(t.report);
        for (const auto& [id, b] : w.buildings)
            if (b.type == building_type::extraction_site)
            {
                const auto [it, fresh] = on_was.emplace(id, b.recipe);
                if (fresh || it->second == b.recipe) continue;
                it->second = b.recipe;
                ++(b.recipe == mech ? fwd : back);
                if (const auto [s, first] = stepped_at.emplace(id, k); !first) { quick += k - s->second <= 12; s->second = k; }
            }
        if (k % (step_years * k_econ_ticks_per_year) != 0) continue;
        int sites = 0, on = 0, ew = 0, aw = 0, held = 0, fed = 0; std::set<entity_id> nat, all_nat;
        std::map<std::size_t, std::pair<int, int>> pays; // good -> (pays, asked)
        double gain = 0, months_h = 0, months_m = 0; int spent = 0, nh = 0, nm = 0; std::vector<double> life_h, life_m;
        double fill = 0;
        for (const building_report& r : last.buildings)
        {
            const auto bit = w.buildings.find(r.building);
            if (bit == w.buildings.end()) continue;
            const building_component& b = bit->second;
            if (r.type == building_type::processing_facility)
            {
                if (const recipe* rc = reg.get_recipe(r.recipe)) { ew += rc->outputs[EN] > 0; aw += rc->outputs[AU] > 0; }
                continue;
            }
            if (r.type != building_type::extraction_site) continue;
            ++sites;
            if (r.exhausted) ++spent;
            all_nat.insert(r.corp);
            const bool m = b.recipe == mech;
            if (m) { ++on; nat.insert(r.corp); fill += r.method_fill; fed += r.method_fill > 0.99f; }
            const market_component& mk = w.markets.at(market_for_tile(w, b.tile));
            const double price = posted_price(mk, ri(b.target_resource));
            const double per = 0.5 * price - M.inputs[EN] * method_input_unit_cost(w, reg, mk, EN) - M.inputs[RF] * method_input_unit_cost(w, reg, mk, RF); // per mechanised unit, imports at their price
            auto& pr = pays[ri(b.target_resource)];
            pr.first += per > 0; ++pr.second; gain += per;
            if (r.output_quantity > 0 && !placement_rules::is_depositless_site(w, b.tile, b.target_resource))
            {
                double all = 0;
                for (const entity_id s : placement_rules::stack_members(w, b.tile, b.type, b.target_resource))
                    if (const auto rr = last.building_row.find(s); rr != last.building_row.end()) all += last.buildings[rr->second].output_quantity;
                const double mo = all > 0 ? w.tiles.at(b.tile).resource_remaining[ri(b.target_resource)] / all : 0;
                (m ? life_m : life_h).push_back(mo / 12.0);
            }
        }
        for (const auto& [n, st] : w.nation_tech) if (w.nations.count(n) && recipe_unlocked(w, reg, n, mech)) { ++held; (void)st; }
        std::vector<double> pe, pa; double stock_en = 0;
        for (const auto& [id, m] : w.markets) { (void)id; pe.push_back(posted_price(m, EN) / std::max(0.01f, m.base_price[EN])); pa.push_back(posted_price(m, AU) / std::max(0.01f, m.base_price[AU])); stock_en += m.inventory[EN]; }
        const auto med = [](std::vector<double> v) { if (v.empty()) return 0.0; std::sort(v.begin(), v.end()); return v[v.size() / 2]; };
        int paying = 0, asked = 0; for (const auto& [g, p] : pays) { (void)g; paying += p.first; asked += p.second; }
        std::printf("year %2d: sites %d, mechanised %d (fully fed %d, mean fill %.2f) in %zu of %zu nations; %d nations hold the technology | "
                    "engine works %d, car works %d | engines made %.1f, drawn %.1f, wanted %.1f, shelved %.1f; cars made %.1f | "
                    "engine price x%.2f base, cars x%.2f | the step pays at %d of %d sites | deposit life by hand %.0f y, mechanised %.0f y (medians); spent %d\n",
                    k / k_econ_ticks_per_year, sites, on, fed, on ? fill / on : 0.0, nat.size(), all_nat.size(), held, ew, aw,
                    yr_en / (step_years * 12), yr_drawn / (step_years * 12), full_want / (step_years * 12), stock_en, yr_au / (step_years * 12), med(pe), med(pa), paying, asked, med(life_h), med(life_m), spent);
        std::printf("         steps: %d forward, %d back; %d within a year of the site's last\n", fwd, back, quick);
        fwd = back = quick = 0;
        if (k == years * k_econ_ticks_per_year)
            for (const auto& [g, p] : pays)
                std::printf("    %-22s the step pays at %d of %d sites\n", resource_names::name_of(static_cast<resource_type>(g)).c_str(), p.first, p.second);
        // Why a works is or is not raised: who lives on rung 4, what they bid, and what the
        // two works would earn at their best market, every input bought at its posted price.
        {
            int centres[6] = {};
            for (const auto& [id, c] : w.population_centres) { (void)id; if (!c.razed) ++centres[std::clamp(c.scale, 0, 5)]; }
            double bid_au = 0, bid_en = 0; int mk_au = 0;
            for (const auto& [id, m] : w.markets) { (void)id; bid_au += m.demand[AU]; bid_en += m.demand[EN]; mk_au += m.demand[AU] > 0; }
            std::printf("         centres by scale %d/%d/%d/%d/%d; bid a month: cars %.2f in %d markets, engines %.2f;", centres[1],
                        centres[2], centres[3], centres[4], centres[5], bid_au, mk_au, bid_en);
            for (const char* name : {"engines", "automobiles"})
            {
                double best = -1e9, made = 0, price = 0; int black = 0;
                for (const auto& [id, m] : w.markets)
                {
                    (void)id;
                    if (w.tiles.count(m.centre_tile) == 0) continue;
                    const building_profit q = estimate_prospective_profit(w, reg, m.centre_tile, building_type::processing_facility,
                                                                          resource_type::iron_ore, reg.recipe_id(name));
                    black += q.net() > 0;
                    const std::size_t g = std::string(name) == "engines" ? EN : AU;
                    if (q.net() > best) { best = q.net(); made = q.revenue / std::max(0.01f, posted_price(m, g)); price = posted_price(m, g); }
                }
                std::printf(" %s works: nets over 0 at %d markets, best %.0f a month (makes %.1f at %.1f);", name, black, best, made, price);
            }
            std::printf("\n");
        }
        // Which gate refused a works, over every nation's build walk since the last reading.
        for (const std::size_t g : {EN, AU})
        {
            nation_build_tally::proc_trace s;
            for (const auto& [n, tl] : nation_build_tally_log())
                if (const auto p = tl.by_product.find(static_cast<int>(g)); p != tl.by_product.end())
                {
                    const auto& q = p->second;
                    s.visit += q.visit; s.locked += q.locked; s.air += q.air; s.stacked += q.stacked; s.supply += q.supply;
                    s.ceiling += q.ceiling; s.arrive += q.arrive; s.nodata += q.nodata; s.veto += q.veto; s.best += q.best;
                    s.placement += q.placement; s.net += q.net; s.materials += q.materials; s.cand += q.cand;
                    for (const auto& [r, c] : q.shorts) s.shorts[r] += c;
                }
            std::printf("         %s walk: visits %d, locked %d, stacked %d, input supply %d, ceiling %d, not arriving %d, no data %d, glut veto %d, "
                        "lost to a sibling %d, placement %d, net %d, materials %d, candidates %d; short of",
                        resource_names::name_of(static_cast<resource_type>(g)).c_str(), s.visit, s.locked, s.stacked, s.supply, s.ceiling,
                        s.arrive, s.nodata, s.veto, s.best, s.placement, s.net, s.materials, s.cand);
            for (const auto& [r, c] : s.shorts) std::printf(" %s %d", resource_names::name_of(static_cast<resource_type>(r)).c_str(), c);
            std::printf("; bids");
            std::vector<double> bids;
            for (const auto& [id, m] : w.markets) if ((void)id, m.demand[g] > 0) bids.push_back(m.demand[g]);
            std::sort(bids.rbegin(), bids.rend());
            for (const double b : bids) std::printf(" %.3f", b);
            std::printf("\n");
        }
        nation_build_tally_log().clear();
        yr_en = yr_au = yr_drawn = full_want = 0;
        (void)gain; (void)months_h; (void)months_m; (void)nh; (void)nm;
        std::fflush(stdout);
    }
    std::printf("forecast audit: %d mechanised sites asked; revenue quoted %.0f against %.0f made (mean miss %.1f%%); inputs quoted %.1f against %.1f drawn\n",
                audited, q_rev, m_rev, m_rev > 0 ? 100.0 * abs_err / m_rev : 0.0, q_in, m_in);
    for (const auto& [why, v] : miss)
        std::printf("       miss from %s: %.0f over %d readings\n", why.c_str(), v, missed.count(why) ? missed[why] : audited);
    std::printf("       control: %d hand-dug sites; revenue quoted %.0f against %.0f made (mean miss %.1f%%)\n",
                h_n, h_q, h_m, h_m > 0 ? 100.0 * h_abs / h_m : 0.0);
}
} // namespace

namespace
{
// One world's reading at a tick, in parts, so a split names where it began.
struct parts { std::uint64_t h[7] = {}; };
parts read_parts(const world& w)
{
    parts out;
    const auto mix = [&](int k, const void* p, std::size_t n) {
        std::uint64_t& h = out.h[k];
        for (std::size_t i = 0; i < n; ++i)
            h = (h ^ static_cast<const unsigned char*>(p)[i]) * 1099511628211ull;
    };
    const auto ids = [](const auto& m) {
        std::vector<entity_id> v;
        for (const auto& kv : m) v.push_back(kv.first);
        std::sort(v.begin(), v.end());
        return v;
    };
    for (const entity_id id : ids(w.markets))
    {
        const market_component& m = w.markets.at(id);
        mix(0, m.price.data(), sizeof m.price);
        mix(1, m.inventory.data(), sizeof m.inventory);
        mix(2, m.demand.data(), sizeof m.demand);
        mix(2, m.supply.data(), sizeof m.supply);
    }
    for (const entity_id id : ids(w.buildings))
    {
        const building_component& b = w.buildings.at(id);
        mix(3, &id, sizeof id); mix(3, &b.type, sizeof b.type); mix(3, &b.recipe, sizeof b.recipe);
        mix(4, &b.workforce_target, sizeof b.workforce_target); mix(4, &b.ticks_remaining, sizeof b.ticks_remaining);
    }
    for (const entity_id id : ids(w.nations)) mix(5, &w.nations.at(id).treasury, sizeof(float));
    for (const entity_id id : ids(w.tiles)) mix(6, w.tiles.at(id).resource_remaining.data(), sizeof w.tiles.at(id).resource_remaining);
    return out;
}

void twin(recipe_registry& reg, const world_gen_config& cfg, const works_registry& works, int seed, int ticks)
{
    static const char* const k_part[7] = {"prices", "shelves", "bids and listings", "building set and recipes",
                                          "staffing and sites", "treasuries", "reserves"};
    const int node = node_index("DG-PR-EX-A");
    std::vector<parts> first;
    for (int pass = 0; pass < 2; ++pass)
    {
        world_params p = arc_params(world_arc::shipped);
        p.seed = static_cast<std::uint32_t>(seed);
        generation_report rep{};
        world w = make_hard_coded_world(p, &rep, cfg, nullptr, &works);
        (void)finish_campaign_world(w, rep, reg, p, cfg, nullptr);
        for (auto& [id, n] : w.nations) { (void)n; w.nation_tech[id].held.set(static_cast<std::size_t>(node)); }
        int mechanised = 0;
        for (int k = 0; k <= ticks; ++k)
        {
            if (k > 0)
            {
                advance_orbits(w, static_cast<double>(k_econ_tick_days));
                w.current_day_tick = k * k_econ_tick_days;
                (void)run_settle_tick(w, reg, k_campaign_settle_ticks + (k - 1), k * k_econ_tick_days, /*spectating=*/true, nullptr);
            }
            const parts now = read_parts(w);
            if (pass == 0) { first.push_back(now); continue; }
            std::string split;
            for (int i = 0; i < 7; ++i)
                if (now.h[i] != first[static_cast<std::size_t>(k)].h[i]) split += std::string(split.empty() ? "" : ", ") + k_part[i];
            if (!split.empty())
            {
                check(false, "D1 the two runs split at tick " + std::to_string(k) + ": " + split);
                return;
            }
        }
        for (const auto& [id, b] : w.buildings) { (void)id; mechanised += reg.extraction_method(b.recipe) != nullptr; }
        std::printf("seed %d pass %d: %d sites on a method after %d ticks\n", seed, pass, mechanised, ticks);
        std::fflush(stdout);
    }
    check(true, "D1 two runs in one process agree at every tick");
}
} // namespace

int main(int argc, char** argv)
{
    lua_state        lua;
    world_gen_config cfg{};
    works_registry   works;
    recipe_registry  reg;
    load(lua, cfg, works, reg);
    const bool is_census = argc > 1 && std::string(argv[1]) == "--census";
    const int  seed  = is_census && argc > 2 ? std::atoi(argv[2]) : 0;
    const int  years = is_census && argc > 3 ? std::atoi(argv[3]) : 20;
    if (argc > 3 && std::string(argv[1]) == "--twin")
    {
        reg.set_era(era_band::industrial);
        twin(reg, cfg, works, std::atoi(argv[2]), std::atoi(argv[3]));
        std::printf("=== %d failure(s) ===\n", g_fail);
        return g_fail ? 1 : 0;
    }
    if (!is_census)
        try { run_rules(reg, cfg); }
        catch (const std::exception& e) { check(false, std::string("the rules threw: ") + e.what()); }
    world_params p = arc_params(world_arc::shipped);
    p.seed = static_cast<std::uint32_t>(seed);
    generation_report rep{};
    if (!is_census && argc > 1 && std::string(argv[1]) == "--rules")
    {
        std::printf("=== %d failure(s) ===\n", g_fail);
        return g_fail ? 1 : 0;
    }
    reg.set_era(era_band::industrial);
    world w = make_hard_coded_world(p, &rep, cfg, nullptr, &works);
    (void)finish_campaign_world(w, rep, reg, p, cfg, nullptr);
    int on = 0, works_e = 0, works_a = 0, sites = 0;
    for (const auto& [id, b] : w.buildings)
    {
        (void)id;
        sites += b.type == building_type::extraction_site;
        on    += b.type == building_type::extraction_site && b.recipe != no_recipe;
        if (b.type == building_type::processing_facility)
        {
            works_e += b.recipe == reg.recipe_id("engines");
            works_a += b.recipe == reg.recipe_id("automobiles");
        }
    }
    std::printf("seed %d opens with %d sites, %d on a method; %d Engine Works, %d Automobile Works\n", seed, sites, on, works_e, works_a);
    check(on == 0 && sites > 0, "M9 the shipped world opens with every site dug by hand", on, 0);
    if (is_census)
        census(reg, w, years, argc > 4 ? std::atoi(argv[4]) : 2);
    std::printf("=== %d failure(s) ===\n", g_fail);
    return g_fail ? 1 : 0;
}
