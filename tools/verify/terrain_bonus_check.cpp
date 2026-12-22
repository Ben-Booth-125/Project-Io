// terrain_bonus_check - TILES.md § Terrain as a throughput quantity.
//
// Checks the table against the doc's rows, Ben's three calls (bonuses only,
// capped at +15%, extraction reads landform only), and that the share reaches
// the output a processing building is credited (processing_output_at, the
// scaling credit_processing_outputs lands). Headless; no Lua, no world gen.

#include "world/components.hpp"
#include "world/economy_system.hpp"
#include "world/recipe_registry.hpp"
#include "world/terrain_bonus.hpp"
#include "world/world.hpp"

#include <cmath>
#include <cstdio>
#include <string_view>

namespace
{
int g_fail = 0, g_pass = 0;

void check(bool ok, const char* what)
{
    std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    (ok ? g_pass : g_fail)++;
}

bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

tile_component ground(terrain_substrate s, terrain_cover c, terrain_landform l)
{
    tile_component t{};
    t.substrate = s;
    t.cover     = c;
    t.landform  = l;
    return t;
}
} // namespace

int main()
{
    using S = terrain_substrate;
    using C = terrain_cover;
    using L = terrain_landform;
    namespace tb = terrain_bonus;

    // The doc's worked examples.
    check(near(tb::processing_share(ground(S::metallic, C::none, L::plains), "Steel Mill"), 0.15f),
          "T1: a Steel Mill on metallic plains makes 15% more");
    check(near(tb::processing_share(ground(S::volcanic, C::salt, L::plains), "Propellant Plant"), 0.15f),
          "T2: a Propellant Plant on volcanic salt plains stops at the cap (10% + 5% + 5% -> 15%)");
    check(near(tb::processing_share(ground(S::sedimentary, C::none, L::highland), "Power Plant", "wind_turbine"), 0.05f)
              && near(tb::processing_share(ground(S::sedimentary, C::none, L::highland), "Power Plant", "coal_power_plant"), 0.0f)
              && near(tb::processing_share(ground(S::volcanic, C::none, L::rift), "Power Plant", "coal_power_plant"), 0.0f),
          "T2b: Power Plant rows key on plant type - a Wind Turbine gains on highland, a coal plant nowhere");
    check(near(tb::extraction_share(ground(S::sedimentary, C::grass, L::valley),
                                    resource_type::agricultural_produce, false), 0.10f),
          "T3: a farm in a valley draws 10% faster");

    // Single rows.
    check(near(tb::processing_share(ground(S::sedimentary, C::forest, L::highland), "Sawmill"), 0.10f),
          "T4: forest gives a Sawmill 10%");
    check(near(tb::processing_share(ground(S::sedimentary, C::none, L::plains), "Machine Works"), 0.05f),
          "T5: plains give every processing building 5%");
    check(near(tb::processing_share(ground(S::rocky, C::none, L::mountain), "Machine Works"), 0.0f),
          "T6: an unsuited tile gives nothing, and no malus");
    check(near(tb::extraction_share(ground(S::rocky, C::none, L::canyon), resource_type::stone, false), 0.10f),
          "T7: a canyon gives a stone quarry 10%");

    // Ben's calls.
    check(near(tb::extraction_share(ground(S::sedimentary, C::grass, L::plains),
                                    resource_type::agricultural_produce, false), 0.0f),
          "T8: extraction reads landform only - grass, which gates produce, gives a farm nothing");
    check(near(tb::extraction_share(ground(S::sedimentary, C::grass, L::valley),
                                    resource_type::agricultural_produce, true), 0.0f),
          "T9: a depositless site (Fishing Wharf) earns nothing");
    check(near(tb::processing_share(ground(S::coast, C::none, L::plains), "Steel Mill"), 0.0f),
          "T10: water earns nothing");

    // Every axis combination, every building the table names: 0 <= share <= cap.
    static constexpr std::string_view groups[] = {
        "Food Processor", "Sawmill", "Charcoal Works", "Propellant Plant", "Stonemason", "Power Plant",
        "Steel Mill", "Copper Refinery", "Bloomery", "Toolmaker", "Potter's Kiln", "Machine Works", "*" };
    bool bounded = true;
    for (int s = 0; s <= 9; ++s)
        for (int c = 0; c <= 9; ++c)
            for (int l = 0; l <= 6; ++l)
            {
                const tile_component t = ground(static_cast<S>(s), static_cast<C>(c), static_cast<L>(l));
                for (const std::string_view g : groups)
                {
                    const float v = tb::processing_share(t, g);
                    bounded = bounded && v >= 0.0f && v <= tb::k_cap + 1e-6f;
                }
                for (int r = 0; r < static_cast<int>(resource_count); ++r)
                {
                    const float v = tb::extraction_share(t, static_cast<resource_type>(r), false);
                    bounded = bounded && v >= 0.0f && v <= tb::k_cap + 1e-6f;
                }
            }
    check(bounded, "T11: over every axis combination, every share is a bonus no larger than 15%");

    // The hover's list agrees with the function.
    {
        const auto su = tb::suits(ground(S::metallic, C::none, L::plains), true);
        check(!su.empty() && su.front().who == "Steel Mill" && near(su.front().share, 0.15f)
                  && su.back().who == "Other works" && near(su.back().share, 0.05f),
              "T12: the Suits list leads with Steel Mill +15% and ends with Other works +5%");
        check(tb::suits(ground(S::barren, C::none, L::mountain), true).empty(),
              "T13: ground that suits nothing lists nothing");
    }

    {
        tile_component v = ground(S::sedimentary, C::grass, L::valley);
        const bool none_listed = tb::suits(v, true).empty() || tb::suits(v, true).back().who != "Farm";
        v.resource_deposit[static_cast<std::size_t>(resource_type::agricultural_produce)] = 0.5f;
        check(none_listed && tb::suits(v, true).back().who == "Farm" && tb::suits(v, false).back().who != "Farm",
              "T15: a valley lists Farm only when it holds produce and its deposits are known");
    }

    {
        const tb::reading r = tb::processing_reading(ground(S::volcanic, C::salt, L::plains), "Propellant Plant");
        check(near(r.cover, 0.10f) && near(r.substrate, 0.05f) && near(r.landform, 0.05f) && near(r.share, 0.15f),
              "T16: the card's reading splits the bonus by axis (salt 10%, volcanic 5%, plains 5%) and caps the total");
    }

    // Wiring: the credited output carries the share.
    {
        world w;
        recipe_registry reg;
        const entity_id tile = w.create_entity();
        w.tiles[tile] = ground(S::metallic, C::none, L::plains);
        const entity_id flat = w.create_entity();
        w.tiles[flat] = ground(S::rocky, C::none, L::mountain);
        recipe rcp{};
        rcp.group = "Steel Mill";
        const float on  = processing_output_at(w, reg, null_entity, rcp, 0, 100.0f, tile);
        const float off = processing_output_at(w, reg, null_entity, rcp, 0, 100.0f, flat);
        std::printf("      credited: %.3f on metallic plains, %.3f on a rocky mountain\n",
                    static_cast<double>(on), static_cast<double>(off));
        check(near(on / off, 1.15f), "T14: a Steel Mill's credited output is 15% higher on metallic plains");
    }

    std::printf("%s (%d pass, %d fail)\n", g_fail ? "FAILED" : "OK", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
