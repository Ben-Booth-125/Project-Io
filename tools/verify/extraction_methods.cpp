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
//   M6 both ways      the step moves the whole stack, costs nothing, sets no lock and goes back;
//                     a works' recipe on a site and a method on a works are refused whole.
//   M7 the gate       Mechanised is refused until the nation holds Offshore Drilling; no other
//                     era's method is ever offered; construction joins a stack's method.
//   M8 forecast       the quote and the prospective estimate read next month's revenue and
//                     input cost, at full, half and no supply.
//   M9 no world       the shipped world opens with no site on a method.
//   M10 a stack       three sites on a short shelf share it, and the estimates sum to what
//                     the stack then makes and draws.
//   M11 a shared shelf a site beside a hungrier works ends the month with no stock stranded,
//                     and the fuel billed is the fuel the two used.
//   M12 rivals        a rival nation steps its own site; a player's nation, seated or
//                     spectated, is never stepped; nor is a site whose ore will not pay.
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

    // M6/M7: the door.
    const int ex_a = node_index("DG-PR-EX-A");
    check(ex_a >= 0 && recipe_unlock_node_name("extraction_mechanised") == "Offshore Drilling",
          "M7 the tree opens Mechanised at Offshore Drilling");
    fixture d = stage(reg, cfg, 3);
    const auto press = [&](entity_id s, std::uint16_t to) {
        return try_switch_recipe(d.w, reg, d.nation, d.w.buildings.at(s), to);
    };
    const float purse = d.w.nations.at(d.nation).treasury;
    const std::string shut = [&] {
        const auto r = press(d.site, mech);
        return r == recipe_switch_result::tech_locked && d.w.buildings.at(d.site).recipe == no_recipe
               && d.w.nations.at(d.nation).treasury == purse ? "" : "open";
    }();
    check(shut.empty(), "M7 before the technology the step is refused whole, nothing spent");
    if (ex_a >= 0) d.w.nation_tech[d.nation].held.set(static_cast<std::size_t>(ex_a));
    check(press(d.site, tooled) == recipe_switch_result::invalid, "M7 the ancient band's Tooled is no step in the industrial band");
    check(press(d.site, reg.recipe_id("steel")) != recipe_switch_result::applied
              && d.w.buildings.at(d.site).recipe == no_recipe, "M6 a works' recipe is refused on a site");
    check(press(d.site, mech) == recipe_switch_result::applied, "M6 with it the step applies");
    // FREE AND BOTH WAYS (Ben, 2026-12-16; PRODUCTION.md § Extraction methods).
    const std::uint16_t hand_id = reg.extraction_root_id();
    const auto stack_on = [&](std::uint16_t stored) {
        int members = 0; bool all = true;
        for (const auto& [id, b] : d.w.buildings) { (void)id; ++members; all = all && b.recipe == stored && b.recipe_switch_cooldown == 0; }
        return all && members == 3;
    };
    check(stack_on(mech), "M6 the whole stack steps together, with no retool lock");
    check(press(d.site, mech) == recipe_switch_result::invalid, "M6 the running method is no step");
    check(press(d.site, hand_id) == recipe_switch_result::applied && stack_on(no_recipe),
          "M6 it goes back to the hand method the same month, stored as no recipe");
    check(press(d.site, hand_id) == recipe_switch_result::invalid && stack_on(no_recipe), "M6 a hand-dug site pressed to Hand is no step");
    check(press(d.site, mech) == recipe_switch_result::applied && stack_on(mech), "M6 and forward again");
    check(d.w.nations.at(d.nation).treasury == purse, "M6 and none of it costs anything",
          purse - d.w.nations.at(d.nation).treasury, 0.0);
    {
        // Toggling ties up no money: a treasury that can pay for one month of the method's
        // inputs can be asked any number of times, and each way back returns what was held.
        fixture t = d;
        building_component& b = t.w.buildings.at(t.site);
        (void)try_switch_recipe(t.w, reg, t.nation, b, hand_id);
        t.w.state_ledger[t.nation].committed = 0.0f;
        const float free0 = state_uncommitted_treasury(t.w, t.nation);
        check(try_switch_recipe(t.w, reg, t.nation, b, mech) == recipe_switch_result::applied, "M6 the step forward applies");
        const float held = free0 - state_uncommitted_treasury(t.w, t.nation);
        check(held > 0.0f, "M6 and holds a month of the new inputs", held, 0.0);
        check(try_switch_recipe(t.w, reg, t.nation, b, hand_id) == recipe_switch_result::applied
                  && near(state_uncommitted_treasury(t.w, t.nation), free0, 1e-4), "M6 the step back returns it");
        t.w.nations.at(t.nation).treasury = held * 1.5f;
        bool ok = true;
        for (int i = 0; i < 20; ++i)
            ok = ok && try_switch_recipe(t.w, reg, t.nation, b, mech) == recipe_switch_result::applied
                 && try_switch_recipe(t.w, reg, t.nation, b, hand_id) == recipe_switch_result::applied;
        check(ok, "M6 so twenty toggles in a month are as good as one");
    }
    {
        // A spent treasury cannot hold a nation to a method it can no longer feed.
        fixture broke = d;
        broke.w.nations.at(broke.nation).treasury = 0.0f;
        building_component& b = broke.w.buildings.at(broke.site);
        check(try_switch_recipe(broke.w, reg, broke.nation, b, hand_id) == recipe_switch_result::applied && b.recipe == no_recipe,
              "M6 the way back is open to an empty treasury");
        // The command seam says the same of both presses, and a hand-dug site makes its hand rate again.
        fixture c2 = d;
        corp_command c;
        c.corp = c2.nation; c.verb = corp_verb::set_recipe; c.subject = c2.site; c.recipe = hand_id;
        check(apply_corp_command(c2.w, reg, c) == corp_command_result::applied && c2.w.buildings.at(c2.site).recipe == no_recipe,
              "M6 the command seam steps back");
        check(apply_corp_command(c2.w, reg, c) == corp_command_result::rejected_state, "M6 and refuses the method it runs");
        fixture never = stage(reg, cfg, 3);
        const month back = run(c2.w, reg, c2), hand3 = run(never.w, reg, never);
        check(near(back.row.output_quantity, hand3.row.output_quantity, 1e-3) && back.row.output_quantity > 0.0f,
              "M6 a site back on Hand digs as one that never left it", back.row.output_quantity, hand3.row.output_quantity);
    }
    {
        corp_command c;
        c.corp = d.nation; c.verb = corp_verb::set_recipe; c.subject = d.site;
        for (const std::uint16_t bad : {reg.recipe_id("steel"), no_recipe, static_cast<std::uint16_t>(60000)})
        {
            c.recipe = bad;
            check(apply_corp_command(d.w, reg, c) != corp_command_result::applied && d.w.buildings.at(d.site).recipe == mech,
                  "M6 the command seam refuses recipe " + std::to_string(bad) + " on a site");
        }
        const entity_id mill = d.w.create_entity();
        building_component b{};
        b.tile = d.tile; b.type = building_type::processing_facility; b.recipe = reg.recipe_id("steel");
        d.w.buildings[mill] = b;
        d.w.nations.at(d.nation).state_assets.push_back(mill);
        c.subject = mill; c.recipe = mech;
        check(apply_corp_command(d.w, reg, c) != corp_command_result::applied && d.w.buildings.at(mill).recipe == reg.recipe_id("steel"),
              "M6 the command seam refuses an extraction method on a works");
        // ... and the build door, with the technology held: no works stands, nothing is spent.
        const std::size_t stood = d.w.buildings.size();
        const float       cash  = d.w.nations.at(d.nation).treasury;
        for (const std::uint16_t bad : {reg.extraction_root_id(), tooled, mech})
        {
            corp_command o;
            o.corp = d.nation; o.verb = corp_verb::build; o.tile = d.tile;
            o.type = building_type::processing_facility; o.recipe = bad;
            entity_id made = null_entity;
            const construction_result cr = construct_nation(d.w, reg, d.nation, d.tile, building_type::processing_facility,
                                                            resource_type::iron_ore, bad, made);
            check(apply_corp_command(d.w, reg, o) != corp_command_result::applied && cr == construction_result::invalid_tile
                      && d.w.buildings.size() == stood && d.w.nations.at(d.nation).treasury == cash,
                  "M6 the build door refuses a works on extraction method " + std::to_string(bad));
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

    // M12: the rival layer's step.
    {
        int steps = 0; // how often the last run changed method
        const auto after = [&](bool seated, bool spectating, float steep, std::uint16_t start = no_recipe,
                               float dear = 1.0f) {
            fixture r = full;
            world&  w = r.w;
            steps = 0;
            w.buildings.at(r.site).recipe = start;
            for (auto& [id, bc] : w.bodies) { (void)id; bc.survey.phase = survey_phase::surveyed; }
            if (ex_a >= 0) w.nation_tech[r.nation].held.set(static_cast<std::size_t>(ex_a));
            if (seated) w.player_entity = r.nation;
            market_component& mk = w.markets.at(r.market);
            mk.demand[iron] = 1.0e4f; // a market that takes all it is sent
            mk.inventory[EN] = mk.inventory[RF] = 0.0f; // imported: the first mine's case
            mk.price[iron] = mk.base_price[iron] *= steep;
            for (const std::size_t in : {EN, RF}) mk.price[in] = mk.base_price[in] *= dear;
            corp_ai_params p{};
            p.spectating = spectating;
            for (int t = 1; t <= 12; ++t)
            {
                w.current_econ_tick = t;
                const std::uint16_t was = w.buildings.at(r.site).recipe; // the economy step runs the rival layer too
                economy_report rep = run_economy_step(w, reg);
                w.markets.at(r.market).demand[iron] = 1.0e4f;
                run_corp_strategic_step(w, reg, rep, t, p);
                if (w.buildings.count(r.site) == 0) return false;
                steps += w.buildings.at(r.site).recipe != was;
            }
            return w.buildings.at(r.site).recipe == mech;
        };
        check(after(false, false, 10.0f), "M12 a rival nation mechanises its own site");
        check(!after(true, false, 10.0f), "M12 the player's seated nation is never stepped");
        check(!after(true, true, 10.0f), "M12 nor the player's nation under spectate");
        check(!after(false, false, 0.02f), "M12 a rival leaves a site by hand where the ore will not pay for the inputs");
        // The way back (Ben, 2026-12-17, NR-1434), and the margin between the two steps.
        // Dear inputs, at a mine that pays by hand: where the ore is the cheap part the mine loses
        // either way, and staffing it down is the better move.
        bool on = after(false, false, 2.0f, mech, 20.0f);
        check(!on && steps == 1, "M12 and steps a mechanised one back there, once", steps, 1);
        on = after(false, false, 10.0f, mech);
        check(on && steps == 0, "M12 but keeps the method where it pays", steps, 0);
        on = after(true, false, 2.0f, mech, 20.0f) && steps == 0 && after(true, true, 2.0f, mech, 20.0f);
        check(on && steps == 0, "M12 the player's nation is never stepped back, seated or spectated", steps, 0);
        int both = 0, held = 0, flips = 0, backs = 0; // by input price: what a hand-dug and a mechanised mine end on
        for (float dear = 1.0f; dear < 40.0f; dear *= 1.08f)
        {
            const bool up = after(false, false, 2.0f, no_recipe, dear); flips += steps > 1;
            const bool still = after(false, false, 2.0f, mech, dear);   flips += steps > 1;
            held += !up && still; // the dead band: each stays as it was
            both += up && !still;
            backs += !still;
        }
        check(flips == 0 && both == 0 && backs > 0, "M12 no input price makes a mine flip", flips + both, 0);
        check(held > 0, "M12 and between the steps each mine stays as it is", held, 1);

        // A stack of three, the months' input prices and shelf set by @p month. Returns the months
        // it changed method in; `split` where its members ever disagree.
        bool split = false;
        const auto stack_run = [&](std::uint16_t start, float steep, const auto& month) {
            fixture r = stage(reg, cfg, 3);
            world&  w = r.w;
            for (auto& [id, b] : w.buildings) { (void)id; b.recipe = start; }
            for (auto& [id, bc] : w.bodies) { (void)id; bc.survey.phase = survey_phase::surveyed; }
            if (ex_a >= 0) w.nation_tech[r.nation].held.set(static_cast<std::size_t>(ex_a));
            market_component& mk = w.markets.at(r.market);
            mk.price[iron] = mk.base_price[iron] *= steep;
            const std::array<float, resource_count> base = mk.base_price;
            std::vector<int> when;
            std::uint16_t was = start;
            for (int t = 1; t <= 30; ++t)
            {
                w.current_econ_tick = t;
                mk.demand[iron] = 1.0e4f;
                month(t, mk, base);
                (void)run_economy_step(w, reg);
                for (const auto& [id, b] : w.buildings)
                    if (b.type == building_type::extraction_site && b.target_resource == resource_type::iron_ore
                        && b.recipe != w.buildings.at(r.site).recipe) split = true;
                if (w.buildings.at(r.site).recipe != was) { was = w.buildings.at(r.site).recipe; when.push_back(t); }
            }
            return when;
        };
        // Prices that swing between the two answers every month: the stack is held between steps.
        const std::vector<int> swung = stack_run(no_recipe, 2.0f, [&](int t, market_component& mk, const auto& base) {
            mk.inventory[EN] = mk.inventory[RF] = 0.0f;
            for (const std::size_t in : {EN, RF}) mk.price[in] = mk.base_price[in] = base[in] * (t % 2 ? 1.0f : 20.0f);
        });
        int gap = 1000;
        for (std::size_t i = 1; i < swung.size(); ++i) gap = std::min(gap, swung[i] - swung[i - 1]);
        check(swung.size() >= 2 && gap >= corp_ai_params{}.cooldown_evals && !split,
              "M12 a stack in a swinging market rests between steps, and moves as one", gap, corp_ai_params{}.cooldown_evals);
        // A shelf that feeds it part of its need, bought at a price the method earns at.
        // Several shares: whether the draw leaves nothing or a rounding's trace varies by it.
        int priced_out = 0;
        for (const float share : {0.2f, 0.25f, 0.3f, 0.4f, 0.5f, 0.6f, 0.75f, 0.8f})
            priced_out += !stack_run(mech, 1.6f, [&](int, market_component& mk, const auto& base) {
                for (const std::size_t in : {EN, RF})
                {
                    mk.price[in] = mk.base_price[in] = base[in] * 6.0f;
                    mk.inventory[in] = share * 3.0f * M.inputs[in] * 2.0f * root;
                }
            }).empty();
        check(priced_out == 0, "M12 a short shelf the stack draws out is not priced as imports", priced_out, 0);
    }

    // Tooled, in its own band.
    reg.set_era(era_band::ancient);
    fixture ta = stage(reg, cfg);
    const month t0 = run(ta.w, reg, ta);
    ta.w.markets.at(ta.market).inventory[ri(resource_type::tools)] = 1.0e4f;
    const float before = ta.w.nations.at(ta.nation).treasury;
    const recipe_switch_result tr = try_switch_recipe(ta.w, reg, ta.nation, ta.w.buildings.at(ta.site), tooled);
    const float paid_after = ta.w.nations.at(ta.nation).treasury;
    const month t1 = run(ta.w, reg, ta);
    check(tr == recipe_switch_result::applied && before == paid_after
              && t0.row.output_quantity > 0.0f && near(t1.row.output_quantity, 1.5 * t0.row.output_quantity),
          "M1 the ancient band: Tooled opens free, with no technology, and makes x1.5", t1.row.output_quantity, 1.5 * t0.row.output_quantity);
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
        run_rules(reg, cfg);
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
