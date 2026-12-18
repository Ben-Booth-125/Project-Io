// recipe_switch_harness - BL-430 (alternate production methods), retired into its ruling's
// successor: A METHOD IS A BUILDING (Ben, 2026-12-17; PRODUCTION.md § A method is a building).
// No building changes its method; each method is a building chosen when it is built, and an
// upgrade is built over the tier below. Over a hand-built registry and world:
//
//   T1  the registry: every method its own building, tiers by the upgrade tag, 1.5x a tier,
//       the trade-in share, and each building's name.
//   T2  the set_recipe verb refuses every method, mutating nothing.
//   T3  stacks are per method.
//   T4  the AI's stack speaker.
//   T5  era-banded roots.
//
// The trade-in itself, on the shipped registry, is extraction_methods' M6 (a mine) and
// building_tiers (a works).

#include "scripting/lua_state.hpp"
#include "world/components.hpp"
#include "world/corp_ai.hpp"
#include "world/corp_command.hpp"
#include "world/economy_system.hpp"
#include "world/recipe_registry.hpp"
#include "world/world.hpp"

#include <cstdio>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

int g_failures = 0;

void check(bool ok, const std::string& what)
{
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok)
        ++g_failures;
}

// --- S1-S5: mechanism, over a hand-built world -----------------------------

entity_id make_processor(world& w, entity_id body, uint16_t recipe)
{
    const entity_id tile = w.create_entity();
    tile_component tc{};
    tc.body = body;
    w.tiles[tile] = tc;

    const entity_id bld = w.create_entity();
    building_component b{};
    b.tile = tile;
    b.type = building_type::processing_facility;
    b.recipe = recipe;
    w.buildings[bld] = b;
    return bld;
}

void run_mechanism_checks()
{
    std::printf("=== A METHOD IS A BUILDING (Ben, 2026-12-17; PRODUCTION.md § A method is a building) ===\n\n");

    recipe_registry reg;
    world w;
    const entity_id body = w.create_entity();
    w.bodies[body] = body_component{};
    const entity_id corp = w.create_entity();
    { nation_component cc{}; cc.treasury = 1000.0f; w.nations[corp] = cc; }

    // One "Test Mill": a root, a variant of it, an upgrade of it and an upgrade of that; and
    // another product's building.
    recipe rr; rr.name = "mill_root";    rr.group = "Test Mill";
    rr.outputs[static_cast<std::size_t>(resource_type::steel)] = 1.0f;
    recipe rv; rv.name = "mill_variant"; rv.group = "Test Mill"; rv.variant_of = "mill_root";
    rv.outputs[static_cast<std::size_t>(resource_type::steel)] = 1.0f;
    recipe ru; ru.name = "mill_upgrade"; ru.group = "Test Mill"; ru.upgrade_of = "mill_root";
    ru.outputs[static_cast<std::size_t>(resource_type::steel)] = 1.0f;
    recipe r3; r3.name = "mill_third";   r3.group = "Test Mill"; r3.upgrade_of = "mill_upgrade";
    r3.outputs[static_cast<std::size_t>(resource_type::steel)] = 1.0f;
    recipe ro; ro.name = "other_root";   ro.group = "Other Works";
    ro.outputs[static_cast<std::size_t>(resource_type::alloys)] = 1.0f;
    const uint16_t idR = reg.add_recipe(rr);
    const uint16_t idV = reg.add_recipe(rv);
    const uint16_t idU = reg.add_recipe(ru);
    const uint16_t id3 = reg.add_recipe(r3);
    const uint16_t idO = reg.add_recipe(ro);

    // T1 - the registry: each method its own building, tiers by the upgrade tag.
    check(reg.same_building(idR, idR) && !reg.same_building(idR, idV) && !reg.same_building(idR, idU),
          "T1a every method is a building of its own: a variant is not its root's building");
    check(reg.same_tier_siblings(idR, idV) && !reg.same_tier_siblings(idR, idU) && !reg.same_tier_siblings(idR, idO),
          "T1b the root and its variant are the first tier's two buildings; an upgrade and another product are not");
    check(reg.building_tier(idR) == 1 && reg.building_tier(idV) == 1 && reg.building_tier(idU) == 2
              && reg.building_tier(id3) == 3 && reg.building_tier(idO) == 1,
          "T1c tiers count the upgrade tags: root and variant 1, upgrade 2, its upgrade 3");
    check(reg.is_upgrade_of(idU, idR) && reg.is_upgrade_of(idU, idV) && reg.is_upgrade_of(id3, idU)
              && !reg.is_upgrade_of(id3, idR) && !reg.is_upgrade_of(idR, idU) && !reg.is_upgrade_of(idU, idO),
          "T1d an upgrade is built over the tier below - the root or its variant - and nothing else");
    check(reg.tier_cost_factor(idR) == 1.0f && reg.tier_cost_factor(idU) == 1.5f && reg.tier_cost_factor(id3) == 2.25f
              && reg.trade_in_bill_permille() == 333,
          "T1e each tier costs 1.5x the one below; a trade-in leaves a third of the bill to pay");
    check(reg.building_name(idR) == "Test Mill" && reg.building_name(idV) == "mill_variant"
              && reg.building_name(idU) == "mill_upgrade",
          "T1f the first tier's root carries the product's name, every other building its method's");

    // T2 - no building changes its method, through the one verb that once did.
    const entity_id m1 = make_processor(w, body, idR);
    const entity_id tile = w.buildings.at(m1).tile;
    const entity_id m2 = w.create_entity();
    { building_component b{}; b.tile = tile; b.type = building_type::processing_facility; b.recipe = idV;
      w.buildings[m2] = b; }
    w.nations[corp].state_assets.push_back(m1);
    w.nations[corp].state_assets.push_back(m2);
    for (const uint16_t to : {idV, idU, id3, idO, idR, static_cast<uint16_t>(60000)})
    {
        corp_command cmd;
        cmd.corp = corp; cmd.verb = corp_verb::set_recipe; cmd.subject = m1; cmd.recipe = to;
        check(apply_corp_command(w, reg, cmd) != corp_command_result::applied && w.buildings.at(m1).recipe == idR
                  && w.nations[corp].treasury == 1000.0f,
              "T2 set_recipe to " + std::to_string(to) + " is refused, and mutates nothing");
    }

    // T3 - stacks are per method: the root and its variant on one tile are two stacks.
    check(product_stack_members(w, reg, tile, idR) == std::vector<entity_id>{m1}
              && product_stack_members(w, reg, tile, idV) == std::vector<entity_id>{m2}
              && product_stack_method(w, reg, tile, idU) == no_recipe,
          "T3a the root's and the variant's buildings are two stacks of one each");
    check(unify_product_stack_methods(w, reg) == 0 && w.buildings.at(m1).recipe == idR && w.buildings.at(m2).recipe == idV,
          "T3b unifying the stacks moves neither: each runs its own method");

    // T4 - the AI's stack speaker (corp_ai.cpp): the lowest-id member eligible this pass.
    const entity_id m3 = w.create_entity();
    { building_component b{}; b.tile = tile; b.type = building_type::processing_facility; b.recipe = idR;
      w.buildings[m3] = b; }
    w.nations[corp].state_assets.push_back(m3);
    const std::set<entity_id> mine(w.nations[corp].state_assets.begin(), w.nations[corp].state_assets.end());
    const product_stack_retool both = product_stack_retool_speaker(w, reg, m3, mine);
    check(both.speaker == m1 && both.active == 2 && both.billed == 2,
          "T4a with both root mills running, the oldest speaks for the stack (2 active, 2 billed)");
    w.buildings.at(m1).decommissioned = true;
    const product_stack_retool idled = product_stack_retool_speaker(w, reg, m1, mine);
    check(idled.speaker == m3 && idled.active == 1 && idled.billed == 2,
          "T4b an idled oldest member does not block: the next speaks (1 active, 2 billed)");
    w.buildings.at(m1).decommissioned = false;

    // T5 - two untagged roots of one product whose era bands never meet are no siblings (no
    // campaign runs both); an untagged pair that shares a band, or a band-free side, are.
    recipe ra; ra.name = "mill_ancient";    ra.group = "Era Mill"; ra.era = era_band::ancient;
    ra.outputs[static_cast<std::size_t>(resource_type::steel)] = 1.0f;
    recipe ri; ri.name = "mill_industrial"; ri.group = "Era Mill"; ri.era = era_band::industrial;
    ri.outputs[static_cast<std::size_t>(resource_type::steel)] = 1.0f;
    recipe rn; rn.name = "mill_any";        rn.group = "Era Mill";
    rn.outputs[static_cast<std::size_t>(resource_type::steel)] = 1.0f;
    const uint16_t idA8 = reg.add_recipe(ra);
    const uint16_t idI8 = reg.add_recipe(ri);
    const uint16_t idN8 = reg.add_recipe(rn);
    check(!reg.same_tier_siblings(idA8, idI8) && reg.same_tier_siblings(idA8, idN8) && reg.same_tier_siblings(idN8, idI8),
          "T5 untagged ancient and industrial roots are no siblings; a band-free method is a sibling of either");
}

} // namespace

int main()
{
    run_mechanism_checks();

    std::printf("\n=== %s (%d failure%s) ===\n",
                g_failures == 0 ? "ALL PASS" : "FAILURES",
                g_failures, g_failures == 1 ? "" : "s");
    return g_failures == 0 ? 0 : 1;
}
