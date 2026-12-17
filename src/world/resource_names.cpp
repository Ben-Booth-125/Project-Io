#include "resource_names.hpp"

#include <unordered_map>
#include <vector>

namespace resource_names {
namespace {

/// THE table, hoisted out of `resource_from_name` so the reverse lookup below
/// reads the SAME literal rather than a second copy of it (BL-648). A second
/// copy is exactly the drift this header exists to prevent — see its comment.
const std::unordered_map<std::string, resource_type>& name_table()
{
    static const std::unordered_map<std::string, resource_type> table = {
        { "iron_ore",              resource_type::iron_ore },
        { "coal",                  resource_type::coal },
        { "petroleum",             resource_type::petroleum },
        { "silica",                resource_type::silica },
        { "copper_ore",            resource_type::copper_ore },
        { "rare_earth_ore",        resource_type::rare_earth_ore },
        { "agricultural_produce",  resource_type::agricultural_produce },
        { "water",                 resource_type::water },
        { "iron_nickel_ore",       resource_type::iron_nickel_ore },
        { "platinum_group_metals", resource_type::platinum_group_metals },
        { "regolith",              resource_type::regolith },
        { "stone",                 resource_type::stone },
        { "timber",                resource_type::timber },
        { "sand",                  resource_type::sand },
        { "clay",                  resource_type::clay },
        { "peat",                  resource_type::peat },
        { "tobacco",               resource_type::tobacco },
        { "spices",                resource_type::spices },
        { "coffee",                resource_type::coffee },
        { "furs",                  resource_type::furs },
        // BL-286 logistics/endemic goods.
        { "charcoal",              resource_type::charcoal },
        { "iron_blooms",           resource_type::iron_blooms },
        { "trade_goods_misc",      resource_type::trade_goods_misc },
        { "steel",                 resource_type::steel },
        { "refined_fuel",          resource_type::refined_fuel },
        { "food_rations",          resource_type::food_rations },
        { "propellant",            resource_type::propellant },
        { "silicon",               resource_type::silicon },
        { "refined_copper",        resource_type::refined_copper },
        { "ree_alloy",             resource_type::ree_alloy },
        { "machinery",             resource_type::machinery },
        { "alloys",                resource_type::alloys },
        { "computers",           resource_type::computers },
        { "spacecraft_components", resource_type::spacecraft_components },
        { "clean_water",           resource_type::clean_water },
        { "consumer_goods",        resource_type::consumer_goods },
        { "medical_supplies",      resource_type::medical_supplies },
        { "ordnance",              resource_type::ordnance }, // BL-457
        // BL-585/BL-586 (2026-08-24) — ancient roster slice 1. NR-237's lesson
        // applied on purpose: this table is the ONE mapping recipes.lua AND
        // world_gen.lua's base_price both load through (recipe_registry.cpp,
        // world_gen_config.cpp), so a name missing here throws at load in
        // both files, not silently — add every new resource_type HERE the
        // same change it is appended to the enum, never after.
        { "ceramics",              resource_type::ceramics },
        { "dressed_stone",         resource_type::dressed_stone },
        { "planks",                resource_type::planks },
        { "tools",                 resource_type::tools },
        // BL-586 slice 2 (2026-08-24) — Tannery/Weaver/Shipwright. Same rule
        // as the block above: every new resource_type lands HERE the same
        // change it is appended to the enum.
        { "hides",                 resource_type::hides },
        { "fibre",                 resource_type::fibre },
        { "leather",               resource_type::leather },
        { "cloth",                 resource_type::cloth },
        { "rigging",               resource_type::rigging },
        // BL-708 (2026-08-31) — the grid good. Same rule as the two blocks
        // above: every new resource_type lands HERE the same change it is
        // appended to the enum, or recipes.lua and world_gen.lua both throw.
        { "power",                 resource_type::power },
        // BL-709 (2026-08-31) — the construction sector's product. Same rule
        // again: the name lands here in the same change as the enum append, or
        // recipes.lua and world_gen.lua both throw on the unknown key.
        { "construction_capacity", resource_type::construction_capacity },
        // BL-1422 — the kit goods by kind. Same rule: the names land here in the
        // same change as the enum append.
        { "small_arms",            resource_type::small_arms },
        { "armoured_vehicles",     resource_type::armoured_vehicles },
        { "artillery_pieces",      resource_type::artillery_pieces },
        { "guided_weapons",        resource_type::guided_weapons },
        { "drones",                resource_type::drones },
        // BL-1436 — the sixth kit good (Ben, 2026-11-03). Same rule.
        { "airframes",             resource_type::airframes },
        // BL-1527 — the seventh kit good (Ben, 2026-11-05). Same rule.
        { "ship_hulls",            resource_type::ship_hulls },
        // BL-1891 — the Digitisation age's era goods (Ben, 2026-12-12).
        { "batteries",             resource_type::batteries },
        { "solar_panels",          resource_type::solar_panels },
        // BL-1892 — the Early Space age's grid good (Ben, 2026-12-12).
        { "intelligence",          resource_type::intelligence },
        // BL-1893 — the late Early Space chain (Ben, 2026-12-12).
        { "orbital_crystals",    resource_type::orbital_crystals },
        { "superconductors",     resource_type::superconductors },
        { "helium_3",            resource_type::helium_3 },
        { "nanomaterials",       resource_type::nanomaterials },
        { "quantum_processors",  resource_type::quantum_processors },
        { "fusion_cells",        resource_type::fusion_cells },
        // BL-1894 — antimatter, the Era 3 placeholder (Ben, 2026-12-12).
        { "antimatter",          resource_type::antimatter },
        // BL-1920 - rockets (Ben, 2026-12-15).
        { "rockets",             resource_type::rockets },
        // BL-1867 — engines and automobiles (Ben, 2026-12-11).
        { "engines",             resource_type::engines },
        { "automobiles",         resource_type::automobiles },
    };
    return table;
}

} // namespace

resource_type resource_from_name(const std::string& name, bool& ok)
{
    const auto& table = name_table();
    const auto  it    = table.find(name);
    ok = (it != table.end());
    return ok ? it->second : resource_type::iron_ore;
}

std::string name_of(resource_type r)
{
    // Built once by inverting `name_table()`. DETERMINISTIC despite the source
    // being an unordered_map: where two Lua identifiers ever mapped to one
    // resource_type, the lexicographically smallest wins, so the answer does
    // not depend on bucket layout (io-standing-rules § Determinism).
    static const std::vector<std::string> reverse = [] {
        std::vector<std::string> v(resource_count);
        for (const auto& [n, res] : name_table())
        {
            const std::size_t i = static_cast<std::size_t>(res);
            if (i < v.size() && (v[i].empty() || n < v[i]))
                v[i] = n;
        }
        return v;
    }();

    const std::size_t i = static_cast<std::size_t>(r);
    if (i < reverse.size() && !reverse[i].empty())
        return reverse[i];
    // A resource_type with no entry is a content bug this table's own comment
    // warns about; name it by id rather than by an empty string so a caller
    // printing it produces something a reader can act on.
    return "resource#" + std::to_string(i);
}

} // namespace resource_names
