#include "terrain_bonus.hpp"

#include <algorithm>

// TILES.md § Terrain as a throughput quantity owns the table below; change one,
// change both.

namespace terrain_bonus
{
namespace
{

bool is_water(const tile_component& tc)
{
    return tc.substrate == terrain_substrate::ocean
        || tc.substrate == terrain_substrate::coast
        || tc.substrate == terrain_substrate::lake;
}

bool any_of(std::string_view g, std::initializer_list<std::string_view> names)
{
    return std::find(names.begin(), names.end(), g) != names.end();
}

} // namespace

reading processing_reading(const tile_component& tc, std::string_view g, std::string_view recipe)
{
    reading r;
    if (is_water(tc) || g.empty())
        return r;

    // Cover.
    switch (tc.cover)
    {
    case terrain_cover::grass:
        if (g == "Food Processor") r.cover += 0.05f;
        break;
    case terrain_cover::forest:
        if (any_of(g, { "Sawmill", "Charcoal Works" })) r.cover += 0.10f;
        break;
    case terrain_cover::salt:
        if (g == "Propellant Plant") r.cover += 0.10f;
        break;
    default:
        break;
    }

    // Substrate.
    switch (tc.substrate)
    {
    case terrain_substrate::rocky:
        if (g == "Stonemason") r.substrate += 0.10f;
        break;
    case terrain_substrate::volcanic:
        if (g == "Propellant Plant") r.substrate += 0.05f;
        break;
    case terrain_substrate::metallic:
        if (any_of(g, { "Steel Mill", "Copper Refinery", "Bloomery", "Toolmaker" })) r.substrate += 0.10f;
        break;
    case terrain_substrate::regolith:
        if (any_of(g, { "Stonemason", "Potter's Kiln" })) r.substrate += 0.05f;
        break;
    default:
        break;
    }

    // Landform.
    switch (tc.landform)
    {
    case terrain_landform::plains:
        r.landform += 0.05f; // flat sites, every processing building
        break;
    case terrain_landform::valley:
        if (g == "Food Processor") r.landform += 0.05f;
        break;
    case terrain_landform::highland:
        if (recipe == "wind_turbine") r.landform += 0.05f; // a Power Plant row keys on its plant type
        break;
    default:
        break;
    }
    r.share = std::min(r.cover + r.substrate + r.landform, k_cap);
    return r;
}

float processing_share(const tile_component& tc, std::string_view g, std::string_view recipe)
{
    return processing_reading(tc, g, recipe).share;
}

std::vector<suit> suits(const tile_component& tc, bool deposits_known)
{
    struct named { std::string_view group, recipe, label; };
    static constexpr named k_named[] = {
        { "Food Processor", {}, "Food Processor" }, { "Sawmill", {}, "Sawmill" },
        { "Charcoal Works", {}, "Charcoal Works" }, { "Propellant Plant", {}, "Propellant Plant" },
        { "Stonemason", {}, "Stonemason" }, { "Power Plant", "wind_turbine", "Wind Turbine" },
        { "Steel Mill", {}, "Steel Mill" }, { "Copper Refinery", {}, "Copper Refinery" },
        { "Bloomery", {}, "Bloomery" }, { "Toolmaker", {}, "Toolmaker" },
        { "Potter's Kiln", {}, "Potter's Kiln" },
    };
    std::vector<suit> out;
    const float general = processing_share(tc, "*"); // a building the table names nowhere
    for (const named& n : k_named)
    {
        const float s = processing_share(tc, n.group, n.recipe);
        if (s > general)
            out.push_back({ n.label, s });
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const suit& a, const suit& b) { return a.share > b.share; });
    if (general > 0.0f)
        out.push_back({ "Other works", general });
    if (!deposits_known)
        return out;
    const auto holds = [&](resource_type r) { return tc.resource_deposit[static_cast<std::size_t>(r)] > 0.0f; };
    if (const float f = extraction_share(tc, resource_type::agricultural_produce, false);
        f > 0.0f && holds(resource_type::agricultural_produce))
        out.push_back({ "Farm", f });
    if (const float q = extraction_share(tc, resource_type::stone, false);
        q > 0.0f && (holds(resource_type::stone) || holds(resource_type::sand)
                     || holds(resource_type::clay) || holds(resource_type::silica)))
        out.push_back({ "Quarry", q });
    return out;
}

reading extraction_reading(const tile_component& tc, resource_type target, bool depositless)
{
    reading r;
    if (is_water(tc) || depositless)
        return r;
    switch (tc.landform)
    {
    case terrain_landform::valley:
        if (target == resource_type::agricultural_produce) r.landform += 0.10f;
        break;
    case terrain_landform::canyon:
        if (target == resource_type::stone || target == resource_type::sand
            || target == resource_type::clay || target == resource_type::silica)
            r.landform += 0.10f;
        break;
    default:
        break;
    }
    r.share = std::min(r.landform, k_cap);
    return r;
}

float extraction_share(const tile_component& tc, resource_type target, bool depositless)
{
    return extraction_reading(tc, target, depositless).share;
}

} // namespace terrain_bonus
