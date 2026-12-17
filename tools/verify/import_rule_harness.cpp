// import_rule_harness (BL-1921) - real off-world demand, and the goods a body may import.
//
// docs/economy/MARKETS.md § Spontaneous market emergence ("What clears there: real buyers
// only") and § An empty shelf imports ("A body imports only what it makes"), Ben 2026-12-15.
//
//   P  PRODUCING, the one definition (import_rule.hpp), on the sole maker of a real good:
//      idled, unfunded, unstaffed, still building, switched to another recipe, or gone to
//      another body, it stops its body's import; restored, it starts it again.
//   M  A MINE counts while its reserve is worth working, and stops when it is spent.
//   S  ONE SET PER PASS: an open scope holds its answer; `shelf_imports_now` never reads it.
//   I  EVERY DRAW, on the settled world with every home shelf emptied of every good but power: each
//      good imported on the tick is one the body makes; goods it does not make are wanted
//      and not imported.
//   C  THE LAST MAKER CLOSES: a real plant importing a real input goes on importing it
//      while one maker stands, and stops on the tick after the last one closes - idle,
//      short of that good, its want still posted - and its forecast says so too.
//   B  A SITE the same: owed a material the body makes, it imports it and pays; with the
//      last maker closed it draws nothing and stays owed.
//   O  AN OUTPOST'S DEMAND IS ITS OWN: an empty outpost market asks for nothing while home
//      asks for plenty; with a plant on it, its demand is exactly what that plant's owner
//      bid there; and it imports an input only once a maker stands on that body.
//   D  THE HOME DIAL (`price_band.imports_need_a_maker_at_home`). Every row above runs with
//      it TRUE, so the rule is read on a full economy. FALSE, as shipped and ruled: home imports with no maker standing,
//      the draw, the site, the forecast and the scorer agreeing; an outpost is unmoved.
//
// The world is the app's campaign start, settled (harness_params.hpp), so the goods, the
// makers and the recipes are the shipped ones. Build and run from the repo root:
//   bash tools/verify/build_lua_harness.sh import_rule_harness
//   ./build_gen/verify/import_rule_harness.exe [--seed N]   (default 0)

#include "harness_params.hpp"
#include "scripting/lua_state.hpp"
#include "world/components.hpp"
#include "world/economy_system.hpp"
#include "world/import_rule.hpp"
#include "world/input_reach.hpp"
#include "world/market_clearing.hpp"
#include "world/recipe_registry.hpp"
#include "world/site_quote.hpp"
#include "world/world.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace
{

int g_failures = 0;
int g_checks   = 0;

void check(bool ok, const std::string& what)
{
    ++g_checks;
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok)
        ++g_failures;
}

std::string good(std::size_t r) { return "good " + std::to_string(r); }

entity_id body_at(const world& w, entity_id tile)
{
    const auto it = w.tiles.find(tile);
    return it != w.tiles.end() ? it->second.body : null_entity;
}

std::vector<entity_id> sorted_buildings(const world& w)
{
    std::vector<entity_id> ids;
    for (const auto& kv : w.buildings)
        ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());
    return ids;
}

/// Every building on @p body that could be making @p r, running or not: closing them all
/// closes the body's last maker whatever the rule under test thinks "producing" is.
std::vector<entity_id> could_make(const world& w, const recipe_registry& reg, entity_id body, std::size_t r)
{
    std::vector<entity_id> out;
    for (const entity_id bid : sorted_buildings(w))
        if (body_at(w, w.buildings.at(bid).tile) == body && building_makes(w, reg, bid, r))
            out.push_back(bid);
    return out;
}

void close_all(world& w, const std::vector<entity_id>& ids)
{
    for (const entity_id bid : ids)
        w.buildings.at(bid).decommissioned = true;
}

/// Units of @p r imported at @p market this tick, every owner.
float imported_at(const economy_report& rep, entity_id market, std::size_t r)
{
    float q = 0.0f;
    for (const auto& [key, row] : rep.imports)
        if (key.second == market)
            q += row[r];
    return q;
}

float wanted_at(const economy_report& rep, entity_id market, std::size_t r)
{
    float q = 0.0f;
    for (const auto& [key, row] : rep.wants)
        if (key.second == market)
            q += row[r];
    return q;
}

const building_report* row_of(const economy_report& rep, entity_id bid)
{
    for (const building_report& br : rep.buildings)
        if (br.building == bid)
            return &br;
    return nullptr;
}

/// Money is not what this harness asks about: no treasury idles a building here.
void fund_everyone(world& w)
{
    for (auto& [nid, nc] : w.nations)
    {
        (void)nid;
        nc.treasury += 1.0e8f;
    }
}

void stock(world& w, entity_id market, float units)
{
    market_component& m = w.markets.at(market);
    for (std::size_t r = 0; r < resource_count; ++r)
        if (m.base_price[r] > 0.0f)
            m.inventory[r] = units;
}

/// A real plant that can be fed, an input of it, and the home buildings that make it.
struct real_case
{
    entity_id              plant  = null_entity;
    entity_id              market = null_entity;
    std::size_t            input  = 0;
    std::vector<entity_id> makers;
};

} // namespace

int main(int argc, char** argv)
{
    std::uint32_t seed = 0;
    for (int i = 1; i + 1 < argc; ++i)
        if (std::strcmp(argv[i], "--seed") == 0)
            seed = static_cast<std::uint32_t>(std::strtoul(argv[++i], nullptr, 10));

    std::printf("import_rule_harness (BL-1921): seed %u\n", seed);
    lua_state    lua;
    world_params wp;
    wp.seed    = seed;
    auto start = std::make_unique<app_start_world>();
    build_app_start_world(lua, wp, *start);
    world&                 w   = start->w;
    const recipe_registry  held = start->reg; // as shipped, home's half of the rule held back
    {
        price_band_params ruled            = start->reg.price_band();
        ruled.imports_need_a_maker_at_home = true;
        start->reg.set_price_band(ruled);
    }
    const recipe_registry& reg = start->reg;
    run_app_validation_settle(w, reg);
    fund_everyone(w);
    const entity_id home = w.home_body;
    if (reg.recipe_count() == 0 || w.buildings.empty())
    {
        std::printf("FATAL: no recipes or no buildings - every row would pass over an empty world\n");
        return 2;
    }

    // ---- the cases, off the settled world -----------------------------------
    // A plant that ran, with an input its body makes and it does not make itself; the
    // fewest makers, then the lowest plant, so a rebuild reads the same case.
    const economy_report settled = [&] { world t = w; return run_economy_step(t, reg, true); }();
    real_case c;
    for (const building_report& br : settled.buildings)
    {
        if (br.type != building_type::processing_facility || !br.active || br.run < 1.0f)
            continue;
        const building_component& b  = w.buildings.at(br.building);
        const recipe*             rc = reg.get_recipe(b.recipe);
        const entity_id           m  = market_for_tile(w, b.tile);
        if (rc == nullptr || m == null_entity || body_at(w, b.tile) != home)
            continue;
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            market_component dry = w.markets.at(m);
            dry.inventory[r]     = 0.0f;
            if (!(rc->inputs[r] > 0.0f) || rc->outputs[r] > 0.0f || !shelf_may_import(dry, r)
                || !body_makes(w, reg, home, r))
                continue;
            std::vector<entity_id> mk = could_make(w, reg, home, r);
            if (mk.size() >= 2 && (c.plant == null_entity || mk.size() < c.makers.size()
                                   || (mk.size() == c.makers.size() && br.building < c.plant)))
                c = {br.building, m, r, mk};
        }
    }
    check(c.plant != null_entity, "setup: a running home plant has an input made by two or more home buildings");
    if (c.plant == null_entity)
        return 1;
    std::printf("     the case: plant %u draws %s at market %u; %zu home buildings could make it\n",
                c.plant, good(c.input).c_str(), c.market, c.makers.size());

    // ---- P: producing, one definition ---------------------------------------
    std::printf("\nP  producing\n");
    {
        world           t    = w;
        const std::size_t r  = c.input;
        entity_id       sole = null_entity;
        for (const entity_id bid : c.makers) // the maker left standing: one that counts alone
        {
            world u = w;
            for (const entity_id o : c.makers)
                if (o != bid)
                    u.buildings.at(o).decommissioned = true;
            if (body_makes(u, reg, home, r))
            {
                sole = bid;
                t    = u;
                break;
            }
        }
        check(sole != null_entity, "P0 one maker alone is enough for its body to import the good");
        if (sole != null_entity)
        {
            building_component&      b     = t.buildings.at(sole);
            const building_component whole = b;
            const auto stops = [&](const char* what) {
                const bool off = !body_makes(t, reg, home, r) && !find_import_makers(t, reg).makes(home, r);
                b              = whole;
                check(off && body_makes(t, reg, home, r) && find_import_makers(t, reg).makes(home, r), what);
            };
            b.decommissioned = true;
            stops("P1 idled, it stops the import; restored, it starts it");
            b.state_idle = true;
            stops("P2 unfunded by its treasury, the same");
            b.workforce_assigned = 0.0f;
            stops("P3 unstaffed, the same");
            b.workforce_target = 0;
            stops("P4 its labour dialled to nothing, the same");
            b.ticks_remaining = 1;
            stops("P5 not yet complete, the same");
            if (b.type == building_type::processing_facility)
                b.recipe = no_recipe;
            else
                b.target_resource = (r == static_cast<std::size_t>(resource_type::coal)) ? resource_type::iron_ore
                                                                                        : resource_type::coal;
            stops("P6 making something else, the same");
            b.supply_factor_permille = 0;
            check(body_makes(t, reg, home, r),
                  "P7 short of its own upkeep it still counts: a dry shelf is not an absent industry");
            b = whole;

            entity_id elsewhere = null_entity;
            for (const auto& [tid, tc] : t.tiles)
                if (tc.body != home && (elsewhere == null_entity || tid < elsewhere))
                    elsewhere = tid;
            check(elsewhere != null_entity && !body_makes(t, reg, body_at(t, elsewhere), r),
                  "P8 a maker at home says nothing for another body");
        }

        market_component m{};
        m.base_price.fill(1.0f);
        check(!shelf_may_import(m, static_cast<std::size_t>(resource_type::power))
                  && !shelf_may_import(m, static_cast<std::size_t>(resource_type::iron_nickel_ore))
                  && !shelf_may_import(m, static_cast<std::size_t>(resource_type::platinum_group_metals))
                  && !shelf_may_import(m, static_cast<std::size_t>(resource_type::regolith)),
              "P9 power and the space ores never import, made or not");
        m.inventory[c.input] = 0.01f;
        check(!shelf_may_import(m, c.input), "P10 a shelf holding any of a good imports none of it");
    }

    // ---- M: a mine ----------------------------------------------------------
    std::printf("\nM  a mine\n");
    {
        bool found = false;
        for (const entity_id bid : sorted_buildings(w))
        {
            const building_component& b = w.buildings.at(bid);
            const std::size_t         r = static_cast<std::size_t>(b.target_resource);
            if (b.type != building_type::extraction_site || body_at(w, b.tile) != home
                || !(w.tiles.at(b.tile).resource_remaining[r] > 0.0f))
                continue;
            world t = w;
            for (const entity_id o : could_make(t, reg, home, r))
                if (t.buildings.at(o).tile != b.tile)
                    t.buildings.at(o).decommissioned = true;
            if (!body_makes(t, reg, home, r))
                continue; // this mine is not working: not the case
            found = true;
            t.tiles.at(b.tile).resource_remaining[r] = 0.0f;
            check(!body_makes(t, reg, home, r), "M1 a spent deposit (" + good(r) + ") is not producing");
            t.tiles.at(b.tile).resource_remaining[r] = 1.0e-3f;
            check(!body_makes(t, reg, home, r), "M2 nor is one under the tick's own floor");
            break;
        }
        check(found, "M0 the settled world has a working mine");
    }

    // ---- S: one set per pass ------------------------------------------------
    std::printf("\nS  one set per pass\n");
    {
        world             t = w;
        market_component& m = t.markets.at(c.market);
        m.inventory[c.input] = 0.0f;
        {
            const import_makers_scope scope(t, reg);
            close_all(t, c.makers);
            check(shelf_imports(t, reg, m, c.input), "S1 an open scope holds the answer it opened with");
            check(!shelf_imports_now(t, reg, m, c.input), "S2 a write between ticks reads the world, not the scope");
            {
                const import_makers_scope inner(t, reg);
                check(!shelf_imports(t, reg, m, c.input), "S3 a pass opened inside it reads the world anew");
            }
            check(shelf_imports(t, reg, m, c.input), "S4 and hands the outer answer back");
        }
        check(!shelf_imports(t, reg, m, c.input), "S5 closed, the world answers again");
    }

    // ---- I: every draw ------------------------------------------------------
    std::printf("\nI  every draw, every home shelf emptied but power\n");
    {
        world t = w;
        for (auto& [mid, m] : t.markets)
        {
            (void)mid;
            const std::size_t power = static_cast<std::size_t>(resource_type::power);
            const float       lit   = m.inventory[power]; // dark, no plant would draw at all
            m.inventory.fill(0.0f);
            m.inventory[power] = std::max(lit, 1.0e6f);
        }
        const economy_report rep = run_economy_step(t, reg, true);
        int   goods_in = 0, goods_refused = 0, wrong = 0;
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            const bool made = !could_make(w, reg, home, r).empty();
            float      in = 0.0f, want = 0.0f;
            for (const auto& [mid, m] : t.markets)
                if (m.body == home && shelf_may_import(m, r))
                {
                    in   += imported_at(rep, mid, r);
                    want += wanted_at(rep, mid, r);
                }
            goods_in += in > 0.0f ? 1 : 0;
            wrong    += (in > 0.0f && !made) ? 1 : 0;
            goods_refused += (want > 0.0f && !(in > 0.0f) && !made) ? 1 : 0;
        }
        std::printf("     %d goods imported; %d wanted goods no home building makes\n", goods_in, goods_refused);
        check(goods_in > 0, "I1 the emptied home world imports");
        check(wrong == 0, "I2 and nothing that no building on it makes");
    }

    // ---- C: the last maker closes -------------------------------------------
    std::printf("\nC  the last maker closes\n");
    {
        const std::size_t r = c.input;
        const auto staged = [&](std::size_t keep) {
            world t = w;
            // Every other want of the plant is on its shelf; only r is dry.
            stock(t, c.market, 1.0e6f);
            t.markets.at(c.market).inventory[r] = 0.0f;
            std::size_t kept = 0;
            for (const entity_id bid : c.makers)
            {
                world u = t;
                for (const entity_id o : c.makers)
                    if (o != bid)
                        u.buildings.at(o).decommissioned = true;
                if (kept < keep && body_makes(u, reg, home, r))
                    ++kept;
                else
                    t.buildings.at(bid).decommissioned = true;
            }
            return t;
        };
        world       one  = staged(1);
        world       none = staged(0);
        const auto quote = [&](world& t) {
            site_quote_context        cx = make_site_quote_context(t, reg, nullptr);
            const building_component& b  = t.buildings.at(c.plant);
            return quote_site(t, reg, cx, b.tile, b.type, b.target_resource, b.recipe, 1.0f, c.plant, &b);
        };
        input_reach        ir_one = make_input_reach(one, reg);
        input_reach        ir_none = make_input_reach(none, reg);
        const input_access a_one  = input_obtainable(one, reg, ir_one, c.market, nullptr, r, 1.0f, null_entity, false);
        const input_access a_none = input_obtainable(none, reg, ir_none, c.market, nullptr, r, 1.0f, null_entity, false);
        check(a_one.obtainable && a_one.unit_cost > 0.0f && !a_none.obtainable,
              "C1 the scorer's question: obtainable as an import with one maker, not with none");
        const site_quote q_one = quote(one), q_none = quote(none);
        check(!(q_one.starved && static_cast<std::size_t>(q_one.short_of) == r)
                  && q_none.starved && static_cast<std::size_t>(q_none.short_of) == r,
              "C2 the plant's forecast: fed with one maker, short of " + good(r) + " with none");

        const economy_report    r_one = run_economy_step(one, reg, true);
        const economy_report    r_none = run_economy_step(none, reg, true);
        const building_report* p_one  = row_of(r_one, c.plant);
        const building_report* p_none = row_of(r_none, c.plant);
        std::printf("     imported at the market: %.3f with one maker, %.3f with none; wanted there %.3f / %.3f\n",
                    imported_at(r_one, c.market, r), imported_at(r_none, c.market, r),
                    wanted_at(r_one, c.market, r), wanted_at(r_none, c.market, r));
        check(p_one != nullptr && p_one->active && imported_at(r_one, c.market, r) > 0.0f,
              "C3 one maker standing: the plant runs on the import");
        float anywhere = 0.0f;
        for (const auto& [key, row] : r_none.imports)
            anywhere += row[r];
        check(anywhere == 0.0f, "C4 the last one closed: nobody imports it anywhere on the body");
        check(p_none != nullptr && p_none->idle && !p_none->active && p_none->has_limiting
                  && static_cast<std::size_t>(p_none->limiting_input) == r,
              "C5 the plant stands idle, short of that input");
        check(p_none != nullptr && p_none->wanted[r] > 0.0f && wanted_at(r_none, c.market, r) > 0.0f,
              "C6 and still bids for it");
    }

    // ---- B: a building site ---------------------------------------------------
    std::printf("\nB  a site's materials\n");
    {
        bool found = false;
        for (const entity_id bid : sorted_buildings(w))
        {
            const building_component& b0 = w.buildings.at(bid);
            const entity_id           m  = market_for_tile(w, b0.tile);
            if (b0.ticks_remaining > 0 || b0.decommissioned || b0.state_idle || m == null_entity
                || body_at(w, b0.tile) != home || building_owner_of(w, bid).id == null_entity)
                continue;
            const auto& bill = reg.resource_build_cost_for(b0.type, b0.target_resource, b0.recipe);
            std::size_t r    = resource_count;
            for (std::size_t k = 0; k < resource_count && r == resource_count; ++k)
            {
                market_component dry = w.markets.at(m);
                dry.inventory[k]     = 0.0f;
                if (bill[k] > 0.0f && shelf_may_import(dry, k) && body_makes(w, reg, home, k)
                    && !building_makes(w, reg, bid, k))
                    r = k;
            }
            if (r == resource_count)
                continue;
            found = true;
            const auto owing = [&](bool makers) {
                world t = w;
                if (!makers)
                    close_all(t, could_make(t, reg, home, r));
                stock(t, m, 1.0e6f);
                t.markets.at(m).inventory[r] = 0.0f;
                building_component& b = t.buildings.at(bid);
                b.build_arrears_milli = 10000; // ten days built, their materials still owed
                const float          paid0 = b.construction_paid;
                const economy_report rep   = run_economy_step(t, reg, true);
                const building_component& after = t.buildings.at(bid);
                return std::make_tuple(after.build_arrears_milli, after.construction_paid - paid0,
                                       wanted_at(rep, m, r));
            };
            const auto [owed_on, paid_on, want_on]    = owing(true);
            const auto [owed_off, paid_off, want_off] = owing(false);
            std::printf("     building %u owed %s: with makers pays %.2f and owes %d; without pays %.2f and owes %d\n",
                        bid, good(r).c_str(), paid_on, owed_on, paid_off, owed_off);
            check(owed_on == 0 && paid_on > 0.0f && want_on > 0.0f, "B1 a material its body makes is imported and paid for");
            check(owed_off == 10000 && paid_off == 0.0f && want_off > 0.0f,
                  "B2 with the last maker closed it stays owed, unpaid and still bid for");
            break;
        }
        check(found, "B0 the settled world has a building to stage as a site");
    }

    // ---- O: an outpost ---------------------------------------------------------
    std::printf("\nO  an outpost\n");
    {
        entity_id tile = null_entity; // the lowest tile on any other body with no market
        for (const auto& [tid, tc] : w.tiles)
            if (tc.body != home && market_for_tile(w, tid) == null_entity && (tile == null_entity || tid < tile))
                tile = tid;
        check(tile != null_entity, "O0 the system has another body to open a market on");
        if (tile != null_entity)
        {
            const entity_id body = body_at(w, tile);
            const auto      tick = [&](world& t) {
                economy_report rep = run_economy_step(t, reg, true);
                clear_markets(t, reg, rep);
                return rep;
            };
            // Nothing stands there: nothing is asked for, whatever home is short of.
            {
                world           t  = w;
                const entity_id om = maybe_spawn_market(t, reg, body, tile);
                (void)tick(t);
                float out = 0.0f, at_home = 0.0f;
                for (const auto& [mid, m] : t.markets)
                    for (std::size_t r = 0; r < resource_count; ++r)
                        (m.body == home ? at_home : (mid == om ? out : at_home)) += m.demand[r];
                std::printf("     home asks for %.1f units; the empty outpost for %.1f\n", at_home, out);
                check(om != null_entity && at_home > 0.0f && out == 0.0f,
                      "O1 an empty outpost market bids for nothing while home is short");
            }
            // The real plant, moved out there; then a maker of its input beside it.
            const auto outpost = [&](bool maker) {
                world           t  = w;
                const entity_id om = maybe_spawn_market(t, reg, body, tile);
                t.buildings.at(c.plant).tile = tile;
                stock(t, om, 1.0e6f);
                t.markets.at(om).inventory[c.input] = 0.0f;
                if (maker)
                {
                    for (const entity_id bid : c.makers)
                    {
                        building_component& b = t.buildings.at(bid);
                        if (b.type != building_type::processing_facility && b.type != building_type::extraction_site)
                            continue;
                        b.tile = tile;
                        t.tiles.at(tile).resource_deposit[c.input]   = 100.0f;
                        t.tiles.at(tile).resource_remaining[c.input] = 1.0e6f;
                        t.tiles.at(tile).hazard_level                = 0.0f;
                        if (body_makes(t, reg, body, c.input))
                            break;
                    }
                }
                const economy_report rep = tick(t);
                return std::make_tuple(std::move(t), rep, om);
            };
            {
                const auto [t, rep, om] = outpost(false);
                bool  exact = true;
                float asked = 0.0f;
                for (std::size_t r = 0; r < resource_count; ++r)
                {
                    const float d = t.markets.at(om).demand[r];
                    asked += d;
                    exact = exact && d == wanted_at(rep, om, r);
                }
                std::printf("     one plant there: it asks for %.3f units, %.3f of them %s; imports %.3f\n", asked,
                            t.markets.at(om).demand[c.input], good(c.input).c_str(), imported_at(rep, om, c.input));
                check(asked > 0.0f && exact, "O2 its demand is exactly what the buildings on it bid");
                check(t.markets.at(om).demand[c.input] > 0.0f && imported_at(rep, om, c.input) == 0.0f,
                      "O3 the plant bids for its input and imports none: home makes it, this body does not");
            }
            {
                const auto [t, rep, om] = outpost(true);
                (void)t;
                check(imported_at(rep, om, c.input) > 0.0f, "O4 with a maker standing on the body, it imports");
            }
        }
    }

    // ---- D: the home dial ------------------------------------------------------
    std::printf("\nD  the home dial at false\n");
    {
        const std::size_t r = c.input;
        check(!held.price_band().imports_need_a_maker_at_home, "D0 it ships false");
        {
            world t = w;
            stock(t, c.market, 1.0e6f);
            market_component& m = t.markets.at(c.market);
            m.inventory[r]      = 0.0f;
            close_all(t, c.makers);
            int wrong = 0;
            for (std::size_t k = 0; k < resource_count; ++k)
            {
                market_component dry = m;
                dry.inventory[k]     = 0.0f;
                wrong += shelf_imports(t, held, dry, k) != shelf_may_import(dry, k) ? 1 : 0;
                wrong += shelf_imports_now(t, held, dry, k) != shelf_may_import(dry, k) ? 1 : 0;
            }
            check(wrong == 0, "D1 at home every good answers for its shelf alone, made or not");
            check(shelf_imports(t, held, m, r) && !shelf_imports(t, reg, m, r),
                  "D2 the case, its last maker closed: imports at false, not at true");
            input_reach        ir = make_input_reach(t, held);
            const input_access a  = input_obtainable(t, held, ir, c.market, nullptr, r, 1.0f, null_entity, false);
            site_quote_context cx = make_site_quote_context(t, held, nullptr);
            const building_component& b = t.buildings.at(c.plant);
            const site_quote q = quote_site(t, held, cx, b.tile, b.type, b.target_resource, b.recipe, 1.0f, c.plant, &b);
            check(a.obtainable && !(q.starved && static_cast<std::size_t>(q.short_of) == r),
                  "D3 the scorer and the forecast say so");
            const economy_report   rep = run_economy_step(t, held, true);
            const building_report* p   = row_of(rep, c.plant);
            check(p != nullptr && p->active && imported_at(rep, c.market, r) > 0.0f, "D4 and the plant runs on it");
        }
        entity_id tile = null_entity;
        for (const auto& [tid, tc] : w.tiles)
            if (tc.body != home && market_for_tile(w, tid) == null_entity && (tile == null_entity || tid < tile))
                tile = tid;
        if (tile != null_entity)
        {
            world           t  = w;
            const entity_id om = maybe_spawn_market(t, held, body_at(t, tile), tile);
            t.buildings.at(c.plant).tile = tile;
            stock(t, om, 1.0e6f);
            t.markets.at(om).inventory[r] = 0.0f;
            const economy_report rep = run_economy_step(t, held, true);
            check(wanted_at(rep, om, r) > 0.0f && imported_at(rep, om, r) == 0.0f,
                  "D5 the same plant on an outpost bids for it and imports none");
        }
        else
            check(false, "D5 the system has another body");
    }

    std::printf("\nimport_rule_harness: %d checks, %d failure%s\n", g_checks, g_failures, g_failures == 1 ? "" : "s");
    return g_failures == 0 ? 0 : 1;
}
