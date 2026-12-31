#pragma once

#include "entity.hpp"
#include "nation_tax.hpp" // BL-1335: k_default_tax_tier (header-only, std only)

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// ---------------------------------------------------------------------------
// Shared enumerations
// ---------------------------------------------------------------------------

/// Resource types produced, traded, and consumed in the economy. Ordered by the
/// production tiers in docs/economy/RESOURCES.md. All values are defined from the
/// start so array sizes are correct and no data-model retrofit is required as the
/// economy is authored; resources outside the prototype subset simply carry zero
/// tile deposits and no market entries until a later pass authors them.
enum class resource_type : uint8_t
{
    // --- Tier 1: raw materials (Earth-sourced) ---
    iron_ore              = 0,  ///< Backbone structural mineral.
    coal                  = 1,  ///< Carbon energy source and smelting reagent.
    petroleum             = 2,  ///< Liquid hydrocarbon; fuel precursor.
    silica                = 3,  ///< Silicon dioxide; semiconductor and bulk input.
    copper_ore            = 4,  ///< Primary conductive metal ore.
    rare_earth_ore        = 5,  ///< Critical minerals for computers and magnets.
    agricultural_produce  = 6,  ///< Food crop output; needs water and habitability.
    // --- Tier 1: raw materials (space-sourced) ---
    water                 = 7,  ///< Extracted from surface/subsurface ice.
    iron_nickel_ore       = 8,  ///< Metallic-asteroid feedstock for steel.
    platinum_group_metals = 9,  ///< Ultra-rare catalytic metals; belt's high-value good.
    regolith              = 10, ///< Loose surface material on airless bodies; in-situ build mass.
    // --- Tier 1: ambient (low-value, near-universal) ---
    stone                 = 11, ///< Universal construction aggregate.
    timber                = 12, ///< Construction material and fuel.
    sand                  = 13, ///< Glass precursor; construction aggregate.
    clay                  = 14, ///< Ceramics and construction.
    peat                  = 15, ///< Pre-industrial fuel.
    // --- Tier 1: endemic trade goods (the MERCANTILE value track, BL-191) ---
    //
    // These are Tier 1 raws like any other, but their value comes from a
    // different place. An industrial good is worth something because it is
    // USEFUL — coal burns, iron bears load. An endemic good is worth something
    // because it only grows THERE: the biosphere evolved it in one region and
    // nowhere else, so its price is a function of distance from where it grows.
    //
    // A body only carries the ones its own biosphere produced, and only in the
    // band and sector it evolved in. See docs/economy/RESOURCES.md § Mercantile.
    tobacco               = 16, ///< Temperate/subtropical grassland leaf crop.
    spices                = 17, ///< Tropical wetland and forest aromatics.
    coffee                = 18, ///< Subtropical highland forest bean.
    furs                  = 19, ///< Subpolar and polar tundra pelts.
    // --- Tier 2: refined goods (prototype subset) ---
    steel                 = 20, ///< Smelted from iron ore (+ coal).
    refined_fuel          = 21, ///< Refined from petroleum.
    food_rations          = 22, ///< Processed from agricultural produce.
    // --- Ancient intermediates (BL-286, 2026-08-04) ---
    //
    // REMOVED 2026-08-16 (Ben's call on NR-257, option B): grain, fodder, salt,
    // transport_capacity and bullion were five of BL-286's eleven values, added
    // with "behaviour unfiled" and still, twelve days later, produced by nothing,
    // yielded by no deposit and consumed by nothing. chain_depth's R1 row found
    // them; they are gone rather than exempted, and the ids below shifted down
    // by five to close the gap.
    //
    // Re-adding one is an APPEND at the end of the enum with its behaviour filed
    // in the same change — never a re-insertion here, which would repoint every
    // id after it. The admission rule (PRODUCTION.md, BL-340) is the standing
    // answer: a value earns its place by being consumed by an authored recipe or
    // contracted for by a named actor, and nothing else gets in.
    charcoal              = 23, ///< Refined fuel-wood; pre-coal smelting/heating input.
    iron_blooms           = 24, ///< Bloomery-refined iron intermediate — distinct from raw iron/iron-nickel ore.
    trade_goods_misc      = 25, ///< Placeholder endemic-luxury-class good; a specific luxury name is a later design step.
    // --- Tier 2: propellant (BL-308, 2026-08-09) ---
    //
    // The good a Launchpad burns to put a convoy into space. Two authored
    // routes (scripts/recipes.lua, PRODUCTION.md § Chemical Plant): the Era 0
    // atmosphere route (refined fuel + oxygen separated from the local
    // atmosphere, so no stockpiled oxidiser input) and the Era 1 airless route
    // (water electrolysis supplying the oxidiser). Liquid oxygen is folded into
    // both recipes rather than given its own enum value — nothing outside the
    // Chemical Plant would ever hold it.
    //
    // SAVE-FORMAT NOTE (BL-308 / BL-107): resource_type is a serialised width
    // and every per-resource array is sized off `count`, so APPENDING a value
    // renumbers nothing but DOES change every array's length. When BL-340
    // appended here there was no serialisation layer and the append was free.
    // IT IS NOT FREE ANY MORE: BL-107 landed 2026-08-22 (world_save.cpp, magic
    // + `world_save_version`), so from then on a new resource_type value is a
    // save-format break and needs a version bump + migration.
    propellant            = 26, ///< Launch propellant; a Launchpad makes boost from it, a space unit's tank holds it.
    // --- Tier 2/3: processing chain roster (BL-340, 2026-08-11) ---
    //
    // Closes the minable-but-unsellable asymmetry on silica/copper_ore/
    // rare_earth_ore (base_price 0 before this) and gives the militia's
    // procurement contracts (BL-350) a terminal good to buy. Admission rule
    // applied (PRODUCTION.md / this item's design): every value here is
    // consumed by an authored recipe, or is a terminal object a named actor
    // contracts for. No orphans — see BL-286 for the cautionary precedent.
    silicon                = 27, ///< Refined from silica. Refinery.
    refined_copper         = 28, ///< Refined from copper ore. Smelter.
    ree_alloy              = 29, ///< Refined from rare earth ore. Refinery.
    machinery              = 30, ///< Steel + refined copper. Fabricator. Alloys' alternative path.
    alloys                 = 31, ///< Steel + REE alloy. Fabricator.
    computers            = 32, ///< Silicon + refined copper + REE alloy. Computer Works.
    spacecraft_components  = 33, ///< Alloys + computers. Assembly Plant. Terminal — the militia's
                                 ///< procurement contract object (BL-350); no background demand.
    // --- Habitability tranche (BL-368, 2026-08-11) ---
    //
    // The three habitability goods population centres actually consume as
    // tradeable goods (RESOURCES.md § Habitability goods). Building Materials
    // and Utilities are deliberately excluded — Building Materials feeds
    // construction cost (PRODUCTION.md's concern, a different consumption
    // path) and Utilities is an abstracted budget cost with no resource
    // identity of its own. Admission rule satisfied on both ends: population
    // centres are the consumer (inject_population_demand, market_clearing.cpp),
    // each has a producing recipe (recipes.lua).
    clean_water            = 34, ///< Water Treatment Plant, from water. Reduces habitability if undersupplied.
    consumer_goods         = 35, ///< Consumer Goods Factory, from food_rations + steel. Reduces workforce efficiency if undersupplied.
    medical_supplies       = 36, ///< Pharmaceutical Lab, from water + agricultural_produce. Reduces habitability if undersupplied.
    // --- The military terminal good (BL-457, 2026-08-17) ---
    //
    // The 2026-08-10 refocus (NR-120) put the player as a militia whose trade is
    // "coloured directly with military use, and space equipment". The space half
    // landed with BL-340 — the chain terminates in spacecraft_components, which
    // BL-350's procurement contracts buy. The military half had NO OBJECT AT ALL
    // until this value: no ordnance, no munitions, no small arms anywhere in the
    // roster. It went unnoticed because nothing consumed one.
    //
    // Admission rule (PRODUCTION.md / BL-340) satisfied on both ends, which is
    // what makes it admissible now and not before: PRODUCED by an authored
    // Fabricator recipe (steel + machinery, recipes.lua), and CONSUMED by
    // BL-454's per-tick unit upkeep draw — a named actor, carried in
    // chain_depth's R1 exemption table beside propellant and the habitability
    // goods rather than assumed.
    //
    // ONE value, not the three Ben's words named ("supplies, rations, weapons"):
    // food_rations already covers rations and is already produced, and a
    // "supplies" value with no distinct consumer is exactly the
    // produced-by-nothing shape NR-257 deleted five of. A distinct field ration
    // or medical draw later is an APPEND with its behaviour filed in the same
    // change — never a re-insertion here, which would repoint every id after it.
    ordnance               = 37, ///< Fabricator, from steel + machinery. Terminal military good; drawn per-tick by unit upkeep (BL-454).
    // --- Ancient roster, slice 1 (BL-585/BL-586, 2026-08-24) ---
    //
    // The wide ancient roster's first slice: four processing outputs from
    // EXISTING raws (clay, stone, timber, iron_blooms) — no new tile deposit,
    // no new extraction target, no new placement rule. `hides` and its two
    // consumers (`leather`, `cloth`) are deliberately NOT in this slice: they
    // need a new extractable raw with real tile-generation deposits, which is
    // a separate change (BL-586's own design names the deferral).
    //
    // Admission rule (PRODUCTION.md / BL-340): PRODUCED by an authored recipe
    // (recipes.lua, this same change). CONSUMED: `planks` by the Toolmaker
    // recipe below (a real recipe input); `ceramics`, `dressed_stone` and
    // `tools` are TERMINAL — sold on the market, reprocessed by nothing —
    // same shape as `trade_goods_misc`, and named in chain_depth's R1
    // exemption table for exactly that reason rather than left to read as an
    // orphan. `tools` gains a second, real consumer (a construction-material
    // draw) when BL-590 lands; the exemption is not a promise, it is today's
    // honest state.
    //
    // world_save_version bumped 8 -> 9 for this append (world_save.hpp).
    ceramics               = 38, ///< Potter, from clay. Terminal — sold, not reprocessed.
    dressed_stone          = 39, ///< Stonemason, from stone. Terminal — sold, not reprocessed.
    planks                 = 40, ///< Sawmill, from timber. Consumed by the Toolmaker.
    tools                  = 41, ///< Toolmaker, from iron_blooms + planks. Ancient depth 3, tied with the existing ceiling. Terminal for now.
    // --- Ancient roster, slice 2 (BL-586, 2026-08-24) ---
    //
    // The three chains slice 1 deliberately deferred: `hides` is the roster's
    // first ENDEMIC raw (planetology.cpp's C -> D candidate list, alongside
    // tobacco/spices/coffee/furs — lat/sector-restricted, richness-scored,
    // NOT the plain cover-based ambient mechanic timber/clay use), on the
    // pasture/hunting-ground reading of `terrain_cover::grass` (Ben,
    // 2026-08-24). `fibre` is the ordinary case: a grass/marsh crop, grown by
    // the SAME cover-based ambient/biotic mechanic `agricultural_produce`
    // uses, additively — a tile can carry both.
    //
    // Admission rule (PRODUCTION.md / BL-340): PRODUCED — `hides` by the
    // endemic pass, `fibre` by tile_generation.cpp's ambient pass, `leather`/
    // `cloth`/`rigging` by the Tannery/Weaver/Shipwright recipes below
    // (recipes.lua, this same change). CONSUMED — `hides` by the Tannery,
    // `fibre` by the Weaver, `planks` (already consumed by the Toolmaker) and
    // `cloth` both by the Shipwright; `leather` and `rigging` are TERMINAL —
    // sold on the market, reprocessed by nothing — same shape as `ceramics`/
    // `dressed_stone` above, and named in chain_depth's R1 exemption table for
    // exactly that reason. `rigging` is the roster's chosen name for the
    // "terminal trade good" the design table calls Shipwright's output —
    // ropework/cordage/tackle, a genuine ancient-craft good a shipyard
    // plausibly makes, in the same generic-material-noun register as
    // `ceramics`/`dressed_stone`/`tools` (never a proper noun).
    //
    // world_save_version bumped 9 -> 10 for this append (world_save.hpp).
    hides                  = 42, ///< Endemic (BL-191-shaped), pasture/hunting ground. Consumed by the Tannery.
    fibre                  = 43, ///< Ambient grass/marsh crop, alongside agricultural_produce. Consumed by the Weaver.
    leather                = 44, ///< Tannery, from hides. Terminal — sold, not reprocessed.
    cloth                  = 45, ///< Weaver, from fibre. Consumed by the Shipwright.
    rigging                = 46, ///< Shipwright, from planks + cloth. Ancient depth 2. Terminal — sold, not reprocessed.
    // --- The grid good (BL-708, 2026-08-31) ---
    //
    // POWER, and it is the roster's first good whose MOVEMENT and MARKET are
    // separate questions (docs/economy/PRODUCTION.md § Power, and
    // docs/economy/LOGISTICS.md § 3a Power rides this network). It has a price
    // and it clears like any other good; what it never does is ride a convoy —
    // transmission is the road network itself, read as a boolean through
    // `tile_reach_cost`, at a flat one-tick latency regardless of distance.
    //
    // Admission rule (PRODUCTION.md / BL-340) satisfied on both ends, which is
    // the only reason it is admissible: PRODUCED by the two authored generation
    // recipes (recipes.lua — coal-fired and oil-fired, INDUSTRIAL band only),
    // and CONSUMED as the per-tick upkeep draw of every extraction site and
    // processing facility in that band (economy.building_upkeep.goods). Neither
    // link is a pool draw, so both BID: `fuel -> generator -> power -> upkeep`
    // is a chain that prices at every step, which is what finally gives `coal`
    // and `petroleum` an endpoint the market can see.
    //
    // TWO PROPERTIES SET IT APART from every value above, and both are carried
    // as authored DATA in `grid_goods_params` (recipe_registry.hpp) rather than
    // as a branch on this enumerator anywhere in logic:
    //   * it is CONNECTION-GATED — it only reaches a tile the network reaches;
    //   * its stockpile has a CEILING — a generator running into a full store is
    //     producing nothing anyone will ever buy.
    //
    // world_save_version bumped 20 -> 21 for this append (world_save.hpp).
    power                  = 47, ///< Power Plant, from coal or petroleum. Industrial band only. Drawn per-tick as building upkeep; never cargo.

    // --- RETIRED SLOT: construction capacity (BL-709, 2026-08-31; retired Ben,
    //     2026-10-27, BL-1438 retire construction capacity) ---
    //
    // Construction capacity was the output of a construction-yard sector (five
    // era-banded production methods) that every build site drew alongside its
    // materials. The system is retired: a site progresses on its materials and
    // its days alone (docs/economy/PRODUCTION.md § Construction as a rate).
    //
    // THE ENUMERATOR STAYS, producing and consuming nothing, because it indexes
    // saved per-resource arrays (market inventory, prices, pools) and saved
    // fields: deleting it would shift `count` and break every save. Nothing
    // authors a recipe that makes or draws it, generation seeds none, and an
    // old save's leftover shelf stock simply spoils away (economy.shelf_spoilage).
    // Its grid-good row (never cargo, connection-gated) stays authored so such
    // stock can never be hauled.
    //
    // world_save_version bumped 21 -> 22 for the original append (world_save.hpp).
    construction_capacity  = 48, ///< RETIRED (BL-1438): nothing produces or consumes it; the slot keeps saved arrays aligned.

    // --- The kit goods, by kind (BL-1422; MILITARY.md § Land — equipment, refit and
    //     manpower, Ben 2026-10-27) ---
    //
    // "Six goods, by kind, not by generation": small arms, armoured vehicles,
    // artillery pieces, guided weapons and drones, with the existing computers. A
    // later kit item names how many of each it takes (unit_designs.cpp); later items
    // need more and add computers, so the economy feels each generation without a
    // good for every rung. Ordnance stays every unit's per-tick draw.
    //
    // Admission rule (PRODUCTION.md / BL-340): PRODUCED by five authored Arms Works
    // recipes (recipes.lua, this same change); CONSUMED by the kit draw — a hire, a
    // refit and a wounded unit's refill buy them off the shelf (corp_command.cpp
    // kit goods, MILITARY.md § Land — equipment, refit and manpower). Named in
    // chain_depth's R1 exemption table beside ordnance rather than assumed.
    //
    // world_save_version bumped 73 -> 74 for this append (world_save.hpp): every
    // per-resource array widens 49 -> 54, and an older stream is read at its own
    // width (`k_resource_count_pre_kit_goods`), the new goods zero.
    small_arms             = 49, ///< Arms Works, from steel + machinery. Rifles and section weapons.
    armoured_vehicles      = 50, ///< Arms Works, from steel + machinery + alloys. Fighting vehicles, tanks, scouts.
    artillery_pieces       = 51, ///< Arms Works, from steel + machinery. Guns and launchers.
    guided_weapons         = 52, ///< Arms Works, from computers + ordnance. Missiles, guided rockets, submunitions.
    drones                 = 53, ///< Arms Works, from computers + alloys. Every drone item.

    // --- The sixth kit good (BL-1436; Ben, 2026-11-03, kit tree form ruling 6) ---
    //
    // Airframes: every manned aircraft's hull (fighter, multirole, bomber, helicopter
    // and recon airframes; a drone's airframe is drones'). Made from alloys,
    // machinery and computers at the Arms Works; consumed by the air kit draw.
    // world_save_version bumped 75 -> 76 for this append: every per-resource array
    // widens 54 -> 55, and a v74/v75 stream is read 54 wide
    // (`k_resource_count_pre_airframes`), an older one 49 wide, the new good zero.
    airframes              = 54, ///< Arms Works, from alloys + machinery + computers. Manned airframes.

    // --- The seventh kit good (BL-1527; Ben, 2026-11-05, MILITARY.md § Sea) ---
    //
    // Ship hulls: what every later ship hull item draws. Made from steel, alloys and
    // machinery at the Arms Works. world_save_version bumped 80 -> 81 for this append: a
    // v76..v80 stream is read 55 wide (`k_resource_count_pre_ship_hulls`), the new good zero.
    ship_hulls             = 55, ///< Arms Works, from steel + alloys + machinery. Later ship hulls.

    // --- The Digitisation age's era goods (BL-1891; Ben, 2026-12-12, RESOURCES.md § Era goods) ---
    //
    // world_save_version bumped 112 -> 113 for this append: a v81..v112 stream (56 wide) is
    // read `k_resource_count_pre_era_goods` wide, the new goods zero.
    batteries              = 56, ///< Battery Works: lead-acid, lithium-ion, solid-state cells.
    solar_panels           = 57, ///< Solar Panel Works, from silicon + refined copper.

    // --- The Early Space age's first era good (BL-1892; Ben, 2026-12-12) ---
    //
    // A GRID good like power (economy.grid_goods): never cargo, network-gated, its store
    // capped. world_save_version bumped 113 -> 114: a v113 stream is read
    // `k_resource_count_pre_intelligence` wide, the new good zero.
    intelligence           = 58, ///< Data Centre, from computers and grid power.

    // --- The late Early Space chain (BL-1893; Ben, 2026-12-12) ---
    //
    // One chain off the homeworld (RESOURCES.md § Era goods). world_save_version bumped
    // 114 -> 115: a v114 stream is read `k_resource_count_pre_late_chain` wide, these zero.
    orbital_crystals       = 59, ///< a station's Microgravity factory, from silicon.
    superconductors        = 60, ///< Superconductor Works, from REE alloy + PGM.
    helium_3               = 61, ///< Helium-3 Plant, a by-product of regolith processing.
    nanomaterials          = 62, ///< Nanotube Works, from refined fuel on an iron-nickel catalyst.
    quantum_processors     = 63, ///< Quantum Foundry, from orbital crystals + superconductors + computers.
    fusion_cells           = 64, ///< Fusion Cell Works, from helium-3 + superconductors.

    // --- Antimatter (BL-1894; Ben, 2026-12-12) ---
    //
    // A placeholder for Era 3 (RESOURCES.md § Era goods): its one recipe names a mechanic key
    // no tree carries, so nothing makes it. world_save_version bumped 115 -> 116: a v115
    // stream is read `k_resource_count_pre_antimatter` wide, this zero.
    antimatter             = 65, ///< Antimatter Works, from fusion cells (placeholder, locked).

    // --- Rockets (BL-1920; Ben, 2026-12-15; TRADE.md § Trade between bodies: rockets) ---
    //
    // PRODUCED by the Rocket Works; CONSUMED by every Launchpad with room in its store, and
    // through it by every launch. world_save_version bumped 121 -> 122: a v116..v121 stream is
    // read `k_resource_count_pre_rockets` wide, this zero.
    rockets                = 66, ///< Rocket Works. Stored at Launchpads; carries cargo between bodies.

    // --- Engines and automobiles (BL-1867; Ben, 2026-12-11) ---
    //
    // The industrial band's machine good, drawn by Mechanised extraction sites and by the
    // Automobile Works, and the car the top stratum buys (RESOURCES.md § Engines and
    // automobiles). world_save_version bumped to 123: a v122 stream is read
    // `k_resource_count_pre_engines` wide, these two zero.
    engines                = 67, ///< Engine Works, from steel + machinery + refined copper.
    automobiles            = 68, ///< Automobile Works, from engines + steel + computers.
    count                  = 69
};

static constexpr std::size_t resource_count = static_cast<std::size_t>(resource_type::count);

/// THE RETIRED GOODS (Ben, 2026-12-24: "remove the resources with no production method";
/// RESOURCES.md § Retired goods). Nothing in the campaign's band can make them, so no list
/// names one and no market prices one. Each enumerator stays: it indexes saved per-resource
/// arrays, and the masked ancient recipes still name it. `construction_capacity` is BL-1438's.
constexpr bool is_retired_good(std::size_t r)
{
    switch (static_cast<resource_type>(r))
    {
    case resource_type::charcoal:
    case resource_type::iron_blooms:
    case resource_type::trade_goods_misc:
    case resource_type::ceramics:
    case resource_type::dressed_stone:
    case resource_type::planks:
    case resource_type::tools:
    case resource_type::leather:
    case resource_type::cloth:
    case resource_type::rigging:
    case resource_type::construction_capacity:
        return true;
    default:
        return false;
    }
}

/// BL-1422: the roster's width before the kit goods were appended (v73 and older
/// streams carry per-resource arrays this wide; world_save.cpp reads them so).
static constexpr std::size_t k_resource_count_pre_kit_goods = 49;

/// BL-1436: the roster's width before airframes was appended (v74 and v75 streams carry
/// per-resource arrays this wide).
static constexpr std::size_t k_resource_count_pre_airframes = 54;

/// BL-1527: the roster's width before ship hulls was appended (v76..v80 streams carry
/// per-resource arrays this wide).
static constexpr std::size_t k_resource_count_pre_ship_hulls = 55;

/// BL-1891: the roster's width before the Digitisation age's era goods were appended
/// (v81 and v88..v112 streams carry per-resource arrays this wide).
static constexpr std::size_t k_resource_count_pre_era_goods = 56;

/// BL-1892: the roster's width before intelligence was appended (v113 streams).
static constexpr std::size_t k_resource_count_pre_intelligence = 58;

/// BL-1893: the roster's width before the late Early Space chain was appended (v114 streams).
static constexpr std::size_t k_resource_count_pre_late_chain = 59;

/// BL-1894: the roster's width before antimatter was appended (v115 streams).
static constexpr std::size_t k_resource_count_pre_antimatter = 65;

/// BL-1920: the roster's width before rockets was appended (v116..v121 streams).
static constexpr std::size_t k_resource_count_pre_rockets = 66;
/// BL-1867: the roster's width before engines and automobiles were appended (v122 streams).
static constexpr std::size_t k_resource_count_pre_engines = 67;

// ===========================================================================
// BL-762 — where a resource CAME FROM
// ===========================================================================
//
// THE GAP THIS CLOSES. Nothing in the codebase could answer "is this resource
// biological". The roster above groups by SOURCE LOCATION and TIER (Earth /
// space / ambient / endemic / Tier 2 / ancient), and RESOURCES.md groups by
// production tier and value track — neither axis is geological vs biological.
// The only 'biotic' predicate in the tree is `is_biotic_cover`, which classifies
// COVER. Meanwhile the split already existed IMPLICITLY, as scattered inline
// gates in planetology's S8 legacy block: coal gated on peak life reaching land,
// petroleum on oxygenation, peat and timber and produce on life still being
// present — fossils keyed to `peak`, living resources to `stage`, which is
// exactly why a dead world keeps its coal and loses its forests.
//
// So this is not a new idea; it is the existing idea given ONE home instead of
// six scattered ones. Ben's reorder (2026-09-03, points 1 and 2) needs it
// because phase 1 seeds geology with the body while phase 2 derives the
// biosphere's residue from the paleo record (BL-765).
//
// FOSSIL AND LIVING ARE BOTH `biological`, DELIBERATELY. Coal and timber differ
// in WHEN their life existed, not in whether it did, and planetology already
// encodes that difference in which scalar it gates on. Splitting the enum three
// ways here would duplicate that distinction in a second place, which is the
// defect this type exists to remove.

enum class resource_origin : std::uint8_t
{
    /// Sentinel only. The static_assert below makes it a COMPILE error for any
    /// resource to still carry it, so adding a row to `resource_type` without
    /// classifying it does not build. That is the point: a runtime check would
    /// let an unclassified resource ship and be discovered by its absence.
    unset = 0,
    /// The lithosphere's: ores, aggregates, ice. Placed with the body (phase 1).
    geological,
    /// The biosphere's residue, whether fossil (coal, petroleum, peat) or living
    /// (timber, crops, hides). Placed by the Life phase from the paleo record.
    biological,
    /// Made by a recipe, never deposited. Has no origin in the ground at all,
    /// and asking for one is a category error rather than a missing entry.
    manufactured,
};

/// Which of the three @p r belongs to. Total over `resource_type` by
/// construction — there is no `default:`, so the sentinel return is reachable
/// only for a row nobody classified, and the static_assert below catches that
/// at compile time.
constexpr resource_origin resource_origin_of(resource_type r)
{
    switch (r)
    {
        // --- geological: the lithosphere's ---------------------------------
        case resource_type::iron_ore:
        case resource_type::silica:
        case resource_type::copper_ore:
        case resource_type::rare_earth_ore:
        case resource_type::water:
        case resource_type::iron_nickel_ore:
        case resource_type::platinum_group_metals:
        case resource_type::regolith:
        case resource_type::stone:
        case resource_type::sand:
        case resource_type::clay:
            return resource_origin::geological;

        // --- biological: fossil --------------------------------------------
        case resource_type::coal:
        case resource_type::petroleum:
        case resource_type::peat:
        // --- biological: living --------------------------------------------
        case resource_type::agricultural_produce:
        case resource_type::timber:
        case resource_type::fibre:
        case resource_type::tobacco:
        case resource_type::spices:
        case resource_type::coffee:
        case resource_type::furs:
        case resource_type::hides:
            return resource_origin::biological;

        // --- manufactured: no deposit anywhere -----------------------------
        case resource_type::steel:
        case resource_type::refined_fuel:
        case resource_type::food_rations:
        case resource_type::charcoal:
        case resource_type::iron_blooms:
        case resource_type::trade_goods_misc:
        case resource_type::propellant:
        case resource_type::silicon:
        case resource_type::refined_copper:
        case resource_type::ree_alloy:
        case resource_type::machinery:
        case resource_type::alloys:
        case resource_type::computers:
        case resource_type::spacecraft_components:
        case resource_type::clean_water:
        case resource_type::consumer_goods:
        case resource_type::medical_supplies:
        case resource_type::ordnance:
        case resource_type::ceramics:
        case resource_type::dressed_stone:
        case resource_type::planks:
        case resource_type::tools:
        case resource_type::leather:
        case resource_type::cloth:
        case resource_type::rigging:
        case resource_type::power:
        case resource_type::construction_capacity:
        case resource_type::small_arms:
        case resource_type::armoured_vehicles:
        case resource_type::artillery_pieces:
        case resource_type::guided_weapons:
        case resource_type::drones:
        case resource_type::airframes:
        case resource_type::ship_hulls:
        case resource_type::batteries:
        case resource_type::solar_panels:
        case resource_type::intelligence:
        case resource_type::orbital_crystals:
        case resource_type::superconductors:
        case resource_type::helium_3:
        case resource_type::nanomaterials:
        case resource_type::quantum_processors:
        case resource_type::fusion_cells:
        case resource_type::antimatter:
        case resource_type::rockets:
        case resource_type::engines:
        case resource_type::automobiles:
            return resource_origin::manufactured;

        case resource_type::count:
            break;
    }
    return resource_origin::unset;
}

namespace detail
{

inline constexpr std::array<resource_origin, resource_count> build_resource_origins()
{
    std::array<resource_origin, resource_count> t{};
    for (std::size_t i = 0; i < resource_count; ++i)
        t[i] = resource_origin_of(static_cast<resource_type>(i));
    return t;
}

inline constexpr std::array<resource_origin, resource_count> resource_origins =
    build_resource_origins();

inline constexpr bool resource_origins_are_total()
{
    for (std::size_t i = 0; i < resource_count; ++i)
        if (resource_origins[i] == resource_origin::unset) return false;
    return true;
}

} // namespace detail

// THE COMPLETENESS GUARANTEE, and it is a compile error rather than a check.
// Add a row to `resource_type` without classifying it and this fails to build,
// naming the problem. A harness assertion would have let it ship.
static_assert(detail::resource_origins_are_total(),
              "every resource_type must declare a resource_origin - see resource_origin_of");

/// True for the biosphere's residue, fossil or living. The predicate the Life
/// phase's deposit pass (BL-765) selects on.
constexpr bool is_biological_resource(resource_type r)
{
    return resource_origin_of(r) == resource_origin::biological;
}

/// True for the lithosphere's. The predicate phase 1's deposit pass keeps.
constexpr bool is_geological_resource(resource_type r)
{
    return resource_origin_of(r) == resource_origin::geological;
}


// ---------------------------------------------------------------------------
// The tile terrain axes (BL-519, 2026-08-21)
// ---------------------------------------------------------------------------
// A tile is described on THREE orthogonal axes: what the ground is MADE OF
// (`terrain_substrate`), what SITS ON IT (`terrain_cover`, which may be
// `none`), and what SHAPE it is (`terrain_landform`, unchanged).
//
// WHY THE SPLIT EXISTS. Until BL-519 there were two axes, and the first of them
// was doing three unrelated jobs at once: substrate (barren/rocky/volcanic/
// metallic/regolith), cover (forest/grassland/tundra/wetland) and state
// (urban/icy/ocean). Ben's brief was "a mountain might have a forest or not" —
// and a mountain WITH a forest was already expressible (composition=forest ×
// landform=mountain). What could not be said was a ROCKY mountain that happens
// to be forested, because the one slot had been spent on the forest.
//
// `urban` was the proof rather than the exception. It is a one-way transform
// (BL-366) that OVERWROTE the composition, so paving a metallic tile destroyed
// the fact that it was metallic. The split fixes that as a side effect: urban is
// a COVER value (Ben's call, 2026-08-21), so a city now sits ON its geology
// instead of erasing it, and `maybe_transform_to_urban` leaves the substrate
// alone.
//
// THIS ADDS NO CONCEPT. It un-mixes one that got overloaded. Authority:
// docs/economy/TILES.md; the deposit consequences are in
// docs/economy/RESOURCES.md.
// ---------------------------------------------------------------------------

/// What the ground is MADE OF — the geology. Fixed at generation and NEVER
/// transformed: nothing in the simulation rewrites a tile's substrate, which is
/// the property that distinguishes this axis from `terrain_cover`.
///
/// Determines which MINERAL deposits can appear (ore follows the substrate;
/// timber and produce follow the cover), the tile's base build cost, and the
/// terrain colour the map lenses tint. See docs/economy/TILES.md.
enum class terrain_substrate : uint8_t
{
    barren      = 0, ///< Dry, dusty, minimal organics; iron ore, coal, petroleum.
    rocky       = 1, ///< Hard rock outcrops; iron, copper, rare earth ore.
    sedimentary = 2, ///< Soil, silt and sandstone — the ground a biotic cover grows on.
                     ///< NEW with BL-519: the old model had no way to say "real
                     ///< soil" except by spending the slot on what grew there.
    volcanic    = 3, ///< Geologically active; rare earth and iron ore. High hazard.
    metallic    = 4, ///< High metal content; iron-nickel ore, platinum group metals.
    regolith    = 5, ///< Loose surface material on airless bodies.
    icy         = 6, ///< Ice-dominated ground; water ice. A SUBSTRATE, not a cover —
                     ///< an ice cap is what the ground is, whereas `cover::snow` is
                     ///< what fell on it and could melt.
    ocean       = 7, ///< OPEN water: the sea, out of sight of land. Carries no land
                     ///< deposits and no buildings. NARROWED by BL-516 — it used to
                     ///< mean every water tile; the shallows and the inland waters
                     ///< are now `coast` and `lake` below.

    // BL-516 (Ben, 2026-08-21): "We can have lakes, coasts, and oceans." Water
    // stops being one value, and it stays on THIS axis because BL-519's interim
    // note was right about why: every existing consumer asks "is this water?" of
    // the ground. APPENDED, NEVER RENUMBERED — `ocean` keeps id 7, so no wire
    // value, golden or fixture shifts meaning.
    //
    // The three kinds are EXCLUSIVE and STRUCTURAL — one authored threshold, the
    // measured lake size cap (BL-1200), and nothing else picks between them
    // (tile_generation.cpp § classify_water_kinds):
    //   * `lake`  — an enclosed water component (not the body's largest) BELOW
    //               the lake size cap; a larger enclosed one is sea.
    //   * `coast` — a sea tile with at least one land neighbour: the shoreline ring.
    //   * `ocean` — a sea tile with none: open water.
    //
    // ASK THE QUESTION YOU MEAN. Almost every existing consumer asks "is this
    // water?", and must keep asking exactly that — use `is_water()`. Only the
    // consumers that genuinely care WHICH water (the road pass's strait rule, the
    // province partition's size band, the lenses) name a kind.
    //
    // A WATER TILE STILL CARRIES `terrain_cover::none`, whichever kind it is. The
    // cover axis describes what grew on ground; water has no ground.
    lake        = 8, ///< Small enclosed water (below the lake size cap). Buildings refuse it as ocean does.
    coast       = 9, ///< Shallow sea adjacent to land — the shoreline ring. Not buildable.
};

// ---------------------------------------------------------------------------
// Water predicates (BL-516) — the choke point every water test goes through
// ---------------------------------------------------------------------------
// These live HERE, beside the axis, rather than in placement_rules.hpp, because
// half the callers (logistics, rivers, roads, provinces, terrain combat) ask the
// question about TERRAIN and have no business depending on the placement layer.
// `placement_rules::is_water_tile` delegates to `is_water` so there is one
// implementation and one truth.

/// Is this ground water OF ANY KIND? The question nearly every consumer means:
/// nothing is built here, nothing is farmed here, and a land walker stops here.
constexpr bool is_water(terrain_substrate s)
{
    return s == terrain_substrate::ocean || s == terrain_substrate::coast
           || s == terrain_substrate::lake;
}

/// Open sea, out of sight of land — the water a road never crosses and a large
/// sea province is drawn over.
constexpr bool is_open_ocean(terrain_substrate s) { return s == terrain_substrate::ocean; }

/// The shoreline ring: sea with land on at least one side. A strait is made of
/// these and only these, which is what lets the road pass tell a crossing from
/// an open-sea route out of the DATA rather than out of a run length.
constexpr bool is_coastal_water(terrain_substrate s) { return s == terrain_substrate::coast; }

/// Inland water with no path to the sea.
constexpr bool is_lake(terrain_substrate s) { return s == terrain_substrate::lake; }

/// Sea of either kind — water that is part of the body's connected ocean, as
/// opposed to a lake. What "coastal" means for a port: a lakeshore is not a coast.
constexpr bool is_sea(terrain_substrate s)
{
    return s == terrain_substrate::ocean || s == terrain_substrate::coast;
}

/// What SITS ON the substrate — and it may be absent. `none` is a FIRST-CLASS
/// value, and that absence is the whole point of the axis: "a mountain with no
/// forest" stops being a different kind of ground from "a mountain with one".
///
/// Determines BIOTIC deposits (timber, produce), defensive cover and forage in
/// combat, and the overlay pattern BL-520 draws. Unlike the substrate, a cover
/// CAN change — `urban` is the one transform that does so today (BL-366).
enum class terrain_cover : uint8_t
{
    none   = 0, ///< Bare ground. A real answer, not a missing one.
    grass  = 1, ///< Open fertile cover; agricultural produce.
    scrub  = 2, ///< Sparse woody cover — the half-step that makes a forest line
                ///< gradual instead of a hard edge. Also where `tundra` went:
                ///< tundra was a climate outcome wearing a terrain slot, and it
                ///< is now scrub (or none) on cold ground (Ben, 2026-08-21).
    forest = 3, ///< Dense tree cover; timber. Ben's example case.
    marsh  = 4, ///< Bog, floodplain, fen; produce and clay. Wants low landforms.
    snow   = 5, ///< Lying snow. Falls out of latitude × BL-517's retained height
                ///< with no new generation input.
    dunes  = 6, ///< Wind-blown sand. Explains why some barren ground is workable
                ///< and some is not.
    ash    = 7, ///< Volcanic fall. A hazard reading rather than a resource one.
    salt   = 8, ///< Dry-basin crust; a home for a salt deposit if one is restored.
    urban  = 9, ///< BL-366: one-way transform, fired when a tile's non-extraction
                ///< building stack fills its cap. No new extraction or ambient
                ///< placement; existing extraction sites are grandfathered. High
                ///< habitability ceiling; never reverts.
                ///<
                ///< A COVER, by Ben's call (2026-08-21) — so it still erases what
                ///< grew here, but no longer erases the GEOLOGY underneath, which
                ///< was the shipped bug the axis split was reaching for.
};

/// Cover density, 0-255: sparse scrub at the bottom, closed-canopy forest at the
/// top. Ben's call, 2026-08-21 — cover is GRADED, not binary.
///
/// ONE NUMBER, TWO CONSUMERS, and that is why it earns a field rather than being
/// two: BL-520's texture reads it as how heavily to draw the overlay pattern, and
/// the economy reads it as biotic yield (timber richness, forage in combat). A
/// sparse wood should both LOOK thin and CUT thin, and a single scalar is what
/// keeps those two from drifting apart.
///
/// INVARIANT: density is 0 if and only if cover is `none`. Every producer and
/// consumer may rely on it; `tile_axes_harness` asserts it over generated worlds.
inline constexpr std::uint8_t k_cover_density_max = 255;

/// Cover density as a fraction in [0, 1] — the form every scalar consumer wants.
inline constexpr float cover_fraction(std::uint8_t density)
{
    return static_cast<float>(density) / static_cast<float>(k_cover_density_max);
}

/// True if @p c is a BIOTIC cover — something that grew rather than something
/// that fell, was blown, or was built. The distinction the deposit rules turn on:
/// timber and produce need life, snow/dunes/ash/salt/urban do not supply it.
inline constexpr bool is_biotic_cover(terrain_cover c)
{
    return c == terrain_cover::grass || c == terrain_cover::scrub
        || c == terrain_cover::forest || c == terrain_cover::marsh;
}

/// Physical shape of a tile — its elevation, slope, and form. Modifies the base
/// properties set by composition without changing them. The second axis of the
/// tile model; the build-cost multiplier notes follow docs/economy/TILES.md.
enum class terrain_landform : uint8_t
{
    plains   = 0, ///< Flat, easy access. ×1.0 build cost. Default for most tiles.
    highland = 1, ///< Elevated plateau, moderate slope. ×1.25.
    mountain = 2, ///< Steep peaks; difficult terrain. ×2.0. Boosts mineral richness.
    canyon   = 3, ///< Deep gorge, access from above. ×1.5. Erosion-exposed deposits.
    valley   = 4, ///< Low ground between higher terrain. ×1.1. Fertile.
    crater   = 5, ///< Impact basin; common on airless bodies. ×1.3.
    rift     = 6, ///< Geological fault zone. ×1.6. Strong volcanic association.
};

/// Celestial body classification.
enum class body_type : uint8_t
{
    planet   = 0,
    moon     = 1,
    asteroid = 2,
    station  = 3,
    star     = 4, ///< The system's central star. Sits at the centre, stationary; has no surface.
    gas_giant = 5, ///< BL-1822: orbit-only — orbits, slots and moons, no tile grid (PLANETOLOGY.md § The system's size).
    ice_giant = 6, ///< BL-1822: orbit-only, as a gas giant.
};

/// A giant is orbit-only: it has orbits, slots and moons, and no ground.
inline bool body_type_is_giant(body_type t)
{
    return t == body_type::gas_giant || t == body_type::ice_giant;
}

/// Type of surface installation.
enum class building_type : uint8_t
{
    none                = 0,
    extraction_site     = 1,
    processing_facility = 2,
    port                = 3,
    launchpad           = 4, ///< Space-launch facility; gates space-mode convoy dispatch.
    inland_logistics_hub = 5, ///< BL-149: land-mode logistics node; its tile discounts intra-body haul cost (like a city).
    military_base       = 6, ///< BL-325 S1: unit muster building. Produces nothing, staffs at zero,
                             ///< and is deliberately NOT a supply anchor — military reach IS the
                             ///< economic reach field (BL-325 ruling 3). Hire moves onto it in S2.
    research_institute  = 7, ///< BL-332: the dedicated "how does tech get done" building. Produces
                             ///< nothing tradeable; staffed at construction like the University
                             ///< (Ben, 2026-10-10) and counted only while staffed —
                             ///< its output is research points, each quarter, into its owning
                             ///< corp's home nation's pool (BL-1273; nation_tech.hpp's
                             ///< `advance_research`), not a resource_type.
    schooling           = 8, ///< BL-615: passive education building (same shape as research_institute:
                             ///< produces nothing tradeable, staffs at zero). PASSIVE for now — its
                             ///< qualification-raising effect is a separate seam (POPULATION.md
                             ///< § Qualification). Placement-gated: must stand IN a population
                             ///< centre of any stratum (placement_gate, POPULATION.md § Strata
                             ///< gate buildings).
    university          = 9, ///< BL-615: the schooling building's City-tier sibling. Same passive
                             ///< shape; placement-gated to a centre of stratum City (4) or above —
                             ///< "you can't build a university in a town" (Ben, 2026-08-25).
    planetary_marketplace = 10, ///< BL-1266 (TRADE.md § The Marketplace): makes TRADE
                                ///< POINTS for its owner each tick at its staffed rate, as a processor
                                ///< makes goods; carries a fuel and building-material upkeep (unmet:
                                ///< no points that tick). Produces no good.
    railway_station = 11, ///< BL-1255 (LOGISTICS.md § 4c; PRODUCTION.md § Infrastructure
                          ///< buildings): where goods board and leave the rail network. On a
                          ///< city tile touching track, zero staff, a build cost and upkeep —
                          ///< the port's shape on land. Produces nothing. State industry in a
                          ///< major (transport sector), a background firm's in a minor.
    airbase = 12, ///< BL-1449 (MILITARY.md § Air, Ben 2026-10-28): the one door an air wing is
                  ///< hired at, built on a nation's own ground as a military base is. Produces
                  ///< nothing, staffs at zero, is no supply anchor. A wing records its airbase
                  ///< and is disbanded when it goes (the muster_base orphan rule). A military
                  ///< base hosts no wings.
    bunker = 13, ///< BL-1426 (MILITARY.md § Fortifications): concrete on a tile. Produces
                 ///< nothing, staffs at zero, no supply anchor. The owner's units defending
                 ///< its tile gain defence and hardness, scaled by its `condition_permille`;
                 ///< artillery in a battle there and strategic bombing degrade it, and the
                 ///< one repair pass mends it. One to a tile.
    astronaut_training_centre = 14, ///< BL-1585 (SPACE_ASSETS.md § Astronauts): turns its staffed
                                    ///< workforce into astronauts each quarter, into its owner's
                                    ///< pool up to a cap (stations.hpp, run_astronaut_training).
                                    ///< Produces no good; staffed at construction like the institute.
    orbital_defence_battery = 15, ///< BL-1599 (SPACE_FLEETS.md § Bombardment and fire at orbit): fires
                                  ///< each day at hostile units in its body's low orbit, scaled by its
                                  ///< `condition_permille` (space_bombard.hpp). Produces nothing, staffs
                                  ///< at zero, no supply anchor; opened by the `orbital_defence_battery`
                                  ///< mechanic.
    missile_silo = 16, ///< BL-1643 (MILITARY.md § Missiles, Ben 2026-11-11): the long-range
                       ///< launcher, built on the nation's own ground. Fires long-range and
                       ///< tactical nuclear missiles from its nation's magazine at
                       ///< `missile_params::silo_range` tiles, only while its condition stands
                       ///< above `silo_min_condition_permille` (missiles.hpp). Produces nothing,
                       ///< staffs at zero, no supply anchor; a strike or a bombing may name it.
    centre_works = 17, ///< Centre promotion (Ben, 2026-11-25; POPULATION.md § Promotion is a
                       ///< build): the works that raise the tile's centre one tier, or found
                       ///< a village on a tile without one. A SITE only: the day it completes
                       ///< it promotes or founds and is taken down. Produces nothing, staffs
                       ///< at zero, stands on no stack and under no province ceiling.
};

/// One past the last building type — the wire parser's range gate (BL-396:
/// run_serve refuses any `type=` outside [0, building_type_count) rather than
/// letting a narrowing cast truncate it into a type the caller never named,
/// or index the per-type economics table out of bounds). Derived from the
/// enum's tail, the same way resource_count derives from resource_type::count:
/// appending a type means moving this with it.
static constexpr uint8_t building_type_count =
    static_cast<uint8_t>(building_type::centre_works) + 1;

/// Infrastructure is every building that is not a producer (PRODUCTION.md §
/// Infrastructure buildings): ports, logistics hubs, railway stations, the
/// marketplace, launchpads, military bases and the education/research houses.
/// Extraction and processing are the producers the workforce solver steps.
inline bool is_infrastructure(building_type t)
{
    return t != building_type::none && t != building_type::extraction_site
        && t != building_type::processing_facility;
}

/// The workforce target a building is authored at. Infrastructure staffs to
/// full employment — the internal maximum 200, shown 100 % — and stays there
/// (Ben, 2026-10-26: "infrastructure reaches full workforce"; PRODUCTION.md §
/// Labour demand and the shortfall). A producer opens at nominal 100 (shown
/// 50 %) and the solver or the dial moves it from there.
inline int default_workforce_target(building_type t)
{
    return is_infrastructure(t) ? 200 : 100;
}

/// BL-615 stratum placement gates (docs/economy/POPULATION.md § Strata gate
/// buildings): which relationship to the population-centre scale ladder a
/// building's SITE must hold. Authored DATA on the building definition —
/// per-type in `building_economics` (scripts/economy.lua), with a per-recipe
/// radius override for processing facilities (scripts/recipes.lua) — and read
/// generically by `placement_rules::can_place_in_world`; never a
/// building-name switch in logic. A default-constructed gate gates nothing,
/// so every pre-BL-615 call site and hand-built harness registry is unchanged.
struct placement_gate
{
    /// The building must stand ON a tile hosting a population centre.
    bool requires_centre = false;
    /// The hosting centre must be at least this stratum (1–5, the
    /// Outpost→Metropolis scale ladder). 0 = no minimum. A non-zero minimum
    /// implies the centre requirement (a tile with no centre has no stratum).
    int min_centre_scale = 0;
    /// The building must stand within this grid distance of SOME population
    /// centre on the same body (wrapped squared-grid-distance metric, the
    /// codebase's standard proximity measure). 0 = ungated.
    int centre_proximity_radius = 0;
};

/// Sentinel `building_component.recipe` value meaning "no processing recipe is
/// assigned" — used by extraction sites and unconfigured processors. The recipe
/// id is otherwise an index into the recipe registry (see recipe_registry.hpp).
static constexpr uint16_t no_recipe = 0xFFFFu;

// ---------------------------------------------------------------------------
// Component structs
// ---------------------------------------------------------------------------

/// Fixed physical description of a tile. Properties are authored at world
/// creation and never mutated during play.
///
/// resource_deposit is indexed by static_cast<std::size_t>(resource_type).
/// A zero value means the resource is absent on this tile.
struct tile_component
{
    entity_id  body;      ///< Body this tile belongs to.
    int        grid_x;    ///< Column index within the body's tile grid.
    int        grid_y;    ///< Row index within the body's tile grid.
    /// What the ground is MADE OF. Fixed at generation; nothing rewrites it.
    terrain_substrate   substrate;
    /// What SITS ON the ground, `none` included. Mutable — `urban` is the one
    /// transform today (maybe_transform_to_urban, placement_rules.cpp).
    terrain_cover       cover = terrain_cover::none;
    /// How heavily the cover sits, 0-255. ZERO IF AND ONLY IF `cover` is `none`
    /// — an invariant `tile_axes_harness` asserts, not merely a convention.
    std::uint8_t        cover_density = 0;
    terrain_landform    landform;    ///< Physical shape (elevation/slope).
    /// Fixed deposit **richness** per resource type (the extraction rate multiplier).
    /// Value-initialised for the same reason as market_component's arrays below: a
    /// resource no generation rule authors must read as zero, not as stack garbage.
    std::array<float, resource_count> resource_deposit = {};

    /// Finite depletion reserve per resource type. **Live** — extraction draws this
    /// down each tick (run_extraction, economy_system.cpp): richness sets the rate,
    /// this reserve is consumed and tapers the output as it nears empty, at which
    /// point the building reports the deposit exhausted. Seeded at generation to
    /// richness × a reserve factor. Indexed by resource_type, as above.
    std::array<float, resource_count> resource_remaining = {};

    float      hazard_level;     ///< 0.0 (safe) – 1.0 (extreme hazard).
    float      habitability;     ///< 0.0 (uninhabitable) – 1.0 (hospitable).
    /// Background nation industrial occupation [0, 1].
    ///
    /// NOT A TERRAIN FIELD, despite the name, and NOT related to
    /// `terrain_substrate` or `cover_density` — it predates both (BL-365's
    /// background-industry premise) and means how heavily the nation's own
    /// industry already occupies this tile. Left named as it is because
    /// renaming it is a separate change with its own call sites; flagged here
    /// so the collision misleads nobody.
    float      substrate_density = 0.0f;

    /// Road tiers on this tile's six hex sides (BL-1340; LOGISTICS.md § 4. A road is an edge
    /// between two tiles). TWO BITS A SIDE, side i at bits 2i..2i+1: 0 = none, 1 = Track,
    /// 2 = Road, 3 = Highway -- twelve bits a tile. Side ordering is the river pass's:
    /// 0=E, 1=NE, 2=NW, 3=W, 4=SW, 5=SE (odd-r offset, hex_neighbors.hpp).
    ///
    /// A ROAD IS AN EDGE, NEVER A TILE, exactly as a river already is: BOTH tiles of a
    /// crossing carry it, side i of one tile mirroring side i+3 mod 6 of its neighbour, and
    /// the two agreeing is an INVARIANT -- `road_edges_mirrored` (logistics.hpp) asserts it
    /// after generation and `read_world_snapshot` rejects a stream that breaks it. So
    /// "this tile has a Highway" is no longer something the world can say; a tier belongs to
    /// a crossing, and every count of roads counts EDGES, each one once (`count_road_edges`).
    ///
    /// A tier discounts the EDGE's traversal cost (`road_edge_discount`, applied beside the
    /// river discount), never either node's. Written by BL-146/BL-172 road generation and
    /// BL-147/BL-172 player placement; 0 everywhere in the economic core.
    std::uint16_t road_edges = 0;

    /// River edge bitmask (BL-170). Bit i (0-5) set means this tile's hex side i carries a
    /// river crossing. Side ordering: 0=E, 1=NE, 2=NW, 3=W, 4=SW, 5=SE (odd-r offset — see
    /// river_generation.hpp). A river is an EDGE, never a tile — no lake/water tile feature
    /// is implied by this field. Written by generate_rivers (src/world/river_generation.cpp),
    /// a sibling pass run after generate_body_tiles; 0 on every body until that pass runs.
    std::uint8_t river_edges = 0;

    /// Per-side flow direction for the bits set in river_edges (BL-170): bit i set means side i
    /// is the DOWNSTREAM (outflow) direction from this tile; bit i clear (but river_edges bit i
    /// set) means side i is the upstream (inflow) direction. Meaningless for bits not set in
    /// river_edges. See river_edge_discount (src/world/river_generation.hpp) for how this feeds
    /// the intra-body logistics cost.
    std::uint8_t river_downstream = 0;

    /// Normalised generation heightmap value for this tile, [0, 1] (BL-517).
    ///
    /// **Captured, never recomputed.** This is the exact float tile generation Pass 1
    /// produced for this tile — the continent-biased, normalised heightmap the whole
    /// pipeline was then derived from (`generate_body_tiles`, src/world/tile_generation.cpp).
    /// It is copied out of the pass's own `height` vector at tile assembly; nothing
    /// re-derives it, and it is the same number `generation_record::height` reports.
    ///
    /// **Why it is world state and not a ledger breadcrumb.** Every other Pass 1/2
    /// intermediate (moisture, band, ocean_score) stays disposable and regenerates on
    /// demand — `docs/generation/GENERATION_LEDGER.md` § Data lifetime. Height graduated
    /// out of that set on 2026-08-21 because BL-515 grows province borders against
    /// elevation DIFFERENCE, making it an input to a live partition rather than a
    /// breadcrumb explaining a past decision. The rule that keeps this from becoming a
    /// loophole is in that doc: an intermediate graduates only when a system outside the
    /// ledger reads it, and it graduates by being named there. Do not delete this field
    /// to restore the symmetry.
    ///
    /// **Not a terrain input.** `landform` and `substrate` are NOT derived from this
    /// field — they were decided inside the pass by rules this capture does not touch.
    /// `cover` is the one partial exception, and it is deliberate: BL-519's snow cover
    /// reads latitude × this height, which is what let snow arrive without a new
    /// generation input of its own.
    /// Reading it is legitimate; re-deriving terrain from it is a different item.
    ///
    /// 0.0 on any tile not produced by `generate_body_tiles` (hand-built harness fixtures).
    float height = 0.0f;

    /// Sea-lane tier on this tile (BL-1098; LOGISTICS.md § 4b, EXPLORATION.md § The colonial
    /// tie is a sea lane). 0 = no lane; 1 = a lane -- the ONE rung a sea leg earns by traffic
    /// (`history_sim_params::sea_lane_tier1_uses`), never bought. Set by `stamp_sea_lanes`
    /// after the history spans, on SEA tiles only (ocean or coast), along the water-only path
    /// each earned lane takes; and by `lay_port_lanes` / `lay_all_port_lanes` (Ben,
    /// 2026-10-25) between ports within fifty - on the sea, or over a LAKE two ports touch
    /// (NR-1061). Never on land. Read by `tile_traversal_cost` (`sea_lane_traversal_multiplier`),
    /// so a lane discounts the water leg for every consumer of traversal cost, and by a port's
    /// Logistic Point field (`lp_lane_walk`). 0 everywhere no lane was laid.
    std::uint8_t lane_level = 0;
};

// ---------------------------------------------------------------------------
// Road edges (BL-1340) -- the accessors for tile_component::road_edges
// ---------------------------------------------------------------------------
// A road is an EDGE between two tiles (LOGISTICS.md § 4): two bits a side, six
// sides. These are the only places the packing is known; nothing else shifts.

/// The hex side facing @p side from the neighbour across it (i + 3 mod 6).
inline constexpr int opposite_hex_side(int side) { return (side + 3) % 6; }

/// Road tier on hex side @p side (0-5) of @p tc: 0 none / 1 Track / 2 Road / 3 Highway.
/// Out-of-range sides read 0 rather than UB -- callers derive a side from an offset
/// table that can legitimately answer "not a neighbour".
inline std::uint8_t road_tier_on_side(const tile_component& tc, int side)
{
    if (side < 0 || side > 5)
        return 0;
    return static_cast<std::uint8_t>((tc.road_edges >> (2 * side)) & 0x3u);
}

/// Write @p tier (0-3) onto side @p side (0-5) of @p tc. ONE HALF OF AN EDGE: the
/// caller must write the facing side of the neighbour too, or the mirror invariant
/// breaks. `lay_road_edge` (logistics.hpp) does both and is what callers should use.
inline void set_road_tier_on_side(tile_component& tc, int side, std::uint8_t tier)
{
    if (side < 0 || side > 5 || tier > 3)
        return;
    const auto mask = static_cast<std::uint16_t>(0x3u << (2 * side));
    tc.road_edges = static_cast<std::uint16_t>((tc.road_edges & ~mask)
                                               | (static_cast<std::uint16_t>(tier) << (2 * side)));
}

/// True if ANY side of @p tc carries a road -- "this tile is on the network", which is
/// still a legitimate question even though "this tile's tier" is not.
inline bool tile_has_road(const tile_component& tc) { return tc.road_edges != 0; }

/// EVERY side at one tier — the mask a hand-built fixture wants when it means "this tile
/// is in the middle of a road", and what the pre-v53 migration would have made of a tile
/// whose neighbours were all roaded. tier x 0b010101010101: 1 -> 0x555, 2 -> 0xAAA,
/// 3 -> 0xFFF. NOT for generation or placement, which lay one crossing at a time.
inline constexpr std::uint16_t road_edges_on_every_side(std::uint8_t tier)
{
    return static_cast<std::uint16_t>((tier > 3 ? 3u : static_cast<unsigned>(tier)) * 0x555u);
}

/// EVERY SIDE MAY CARRY A ROAD (Ben, 2026-12-10, BL-1862; LOGISTICS.md § 4), overturning
/// the four-sides rule of 2026-10-17. Of a tile's six sides the cost walks' four cardinal
/// steps reach four - an even row E(0), NE(1), W(3), SE(5); an odd row E(0), NW(2), W(3),
/// SW(4) - and every walk that reads road edges also steps the other two, the ROAD
/// DIAGONALS (`road_diagonal_side`), across a side that carries a road. So a road on any
/// side is crossed, drawn and priced: none is "a receipt, not a road". Kept as the one
/// predicate every writer asks, so any future restriction lands in one place.
///
/// @param side   Hex side 0-5.
/// @param grid_y The row of the tile the side belongs to (no longer read).
inline constexpr bool road_side_is_crossable(int side, int grid_y)
{
    (void)grid_y;
    return side >= 0 && side <= 5;
}

/// True if hex side @p side of a tile on row @p grid_y is one of the four a CARDINAL step
/// crosses (E, W, and the row's vertical pair: even NE/SE, odd NW/SW). The OFF-ROAD
/// geometry: a walk with no road under it (the § 3b off-road leg, a unit's draw search)
/// keeps these four. What the four-sides rule of 2026-10-17 used to answer for roads.
inline constexpr bool hex_side_is_cardinal(int side, int grid_y)
{
    if (side < 0 || side > 5)
        return false;
    if (side == 0 || side == 3)
        return true;
    return (grid_y & 1) ? (side == 2 || side == 4) : (side == 1 || side == 5);
}

/// The two ROAD DIAGONALS of a tile on row @p grid_y (BL-1862): the hex sides the four
/// cardinal steps (x+-1, y) and (x, y+-1) do NOT reach. Even row: NW(2), SW(4); odd row:
/// NE(1), SE(5). A walk steps a diagonal ONLY across a side carrying a road; off the road
/// every walk keeps its four cardinal steps. @p k is 0 (the northern one) or 1 (southern).
inline constexpr int road_diagonal_side(int k, int grid_y)
{
    return (grid_y & 1) ? (k == 0 ? 1 : 5) : (k == 0 ? 2 : 4);
}

/// Column offset of either road diagonal from row @p grid_y (odd-r: an odd row's diagonals
/// lean east, an even row's west). Unwrapped; callers own the east-west cylinder wrap.
inline constexpr int road_diagonal_dc(int grid_y) { return (grid_y & 1) ? 1 : -1; }

/// Row offset of road diagonal @p k (0 north, 1 south).
inline constexpr int road_diagonal_dr(int k) { return k == 0 ? -1 : 1; }

/// "No side named" — the one value a `place_road` caller may pass instead of a side
/// (BL-1340). The implementation then picks the cheapest land neighbour deterministically
/// (`placement_rules::auto_road_side`): lowest traversal cost, ties to the lower side
/// index. Outside 0-5 by construction, so no real side can collide with it.
inline constexpr std::uint8_t k_road_side_auto = 0xFFu;

/// The highest tier on any of @p tc's sides. A DISPLAY / PLANNER read, never a cost:
/// the cost of a step is the tier of the one edge it crosses (`road_edge_discount`).
inline std::uint8_t max_road_tier(const tile_component& tc)
{
    std::uint8_t best = 0;
    for (int s = 0; s < 6; ++s)
        best = std::max(best, road_tier_on_side(tc, s));
    return best;
}

/// Survey lifecycle of a body (BL-067, docs/ui/SOLAR.md § Survey badge), the
/// PLAYER'S view of it (survey_system.hpp § the player's mirror). A body starts
/// `hidden` - the player knows only its type, orbital position and grid size -
/// reads `scanning` while the player's nation maps and prospects it (regions
/// revealed one at a time) and `surveyed` once every region is mapped and every
/// province prospected. The values are the save's bytes: 1 was the retired survey
/// probe's `in_transit` (BL-1639 (retire survey probe)), which a stream may still
/// hold and the reader takes as `hidden` (world_save.cpp `r_body`).
enum class survey_phase : uint8_t { hidden = 0, scanning = 2, surveyed = 3 };

/// Per-body survey progress. Carried inline on `body_component` (bodies are few).
/// The reveal is deterministic: `regions_total` partitions the grid by a fixed
/// super-cell size, regions reveal in raster (row-major) order, and a tile is
/// visible iff its region's reveal-index < `regions_done`. No RNG anywhere — the
/// order is a pure function of grid dimensions (see survey_system.hpp).
struct survey_state
{
    survey_phase phase           = survey_phase::hidden;
    int          regions_total   = 0;  ///< The grid's survey regions (grid + super-cell size).
    int          regions_done    = 0;  ///< Regions revealed so far, in raster order.
    int          ticks_remaining = 0;  ///< `k_survey_ticks_orbit_mapped` while `scanning`, else 0 (no schedule runs since BL-1639).
};

/// BL-1600 — ONE NATION'S KNOWLEDGE OF ONE BODY off the home world
/// (DISCOVERY.md § Mapping, then prospecting). Keyed (nation, body) in
/// `world::survey_knowledge`; a record exists once the nation has mapped at least
/// one region. MAPPING keeps the survey region as its unit (survey_system.hpp):
/// it runs in raster order, so the mapped regions are always the prefix
/// [0, regions_mapped). PROSPECTING's unit is the PROVINCE (Ben, 2026-12-02;
/// BL-1798 (prospecting rework)): a province is prospected whole once every tile
/// of it is mapped, drawn at random (BL-1820), so the prospected provinces are a
/// set of province ids. A province id is one of its tiles' entity ids
/// (province.hpp), so an id stays a tile of the body even after an in-play merge
/// retires it as a province; such an id simply matches no province.
/// SERIALISED (world_save.cpp: the BL-1600 section, and the BL-1798 section
/// holding the province ids) and hashed when non-empty.
struct body_survey_knowledge
{
    int32_t               regions_total  = 0; ///< survey_region_count of the body's grid.
    int32_t               regions_mapped = 0; ///< Mapped regions: the raster prefix [0, n).
    std::vector<uint32_t> provinces;          ///< Prospected province ids, strictly ascending.
};

/// A celestial body — the primary unit of territorial control and the location
/// where extraction, market activity, and conflict occur.
///
/// Orbital model: a body orbits the star unless `parent` is set, in which case
/// it orbits that parent body (a moon around its planet). `orbital_radius_au`
/// and `orbital_angle_rad` are interpreted relative to whichever centre applies.
/// `orbital_angle_rad` advances each frame by `orbital_angular_velocity_rad_per_day`
/// (see advance_orbits in orbital_system.hpp); the authored value is the phase
/// at world construction, frozen into `orbital_epoch_angle_rad` so the econ tick
/// can reconstruct positions purely from the day tick (orbital_angle_at_tick).
/// Atmospheric density class. `none` or `thin` gates out organic compositions
/// (grassland, forest, wetland) and routes a body to the airless tables.
/// Derived per body by the Planetology pass (`body_profile::atmosphere`,
/// tile_generation.hpp) and copied onto `body_component::atmosphere` at world
/// setup. Lives here, not in tile_generation.hpp, so the world record can hold it.
enum class atmosphere_class : uint8_t { none, thin, moderate, thick };

/// Is a body of this atmosphere class AIRLESS? `none` or `thin` — the
/// codebase's one definition, and it must not drift from planetology: the
/// Planetology pass (planetology.cpp, the `airless` flag beside each
/// `st.profile.atmosphere` assignment) sets `airless = true` exactly when it
/// assigns `none` or `thin` (surface pressure 0), and the enum's doc above
/// routes those two to the airless tables. Read by the propellant routes
/// (PRODUCTION.md § Chemical Plant, "And it runs only there", Ben 2026-10-09)
/// and by hard_coded_world's "held an atmosphere" stage line.
inline bool atmosphere_is_airless(atmosphere_class a)
{
    return a == atmosphere_class::none || a == atmosphere_class::thin;
}

struct body_component
{
    std::string name;
    body_type   type;
    entity_id   parent = null_entity; ///< Body this one orbits; null_entity = orbits the star directly.
    float       orbital_radius_au;    ///< Orbital distance in AU — from the star, or from `parent` if set.
    float       orbital_angle_rad;    ///< Current angular position, radians. 0 = right, increases counter-clockwise.
    float       orbital_angular_velocity_rad_per_day = 0.0f; ///< Angular speed; advances orbital_angle_rad over time. 0 = stationary.
    float       orbital_epoch_angle_rad = 0.0f; ///< Phase at world construction (tick 0); never advanced. Basis for orbital_angle_at_tick.
    int         grid_width;           ///< Number of tile columns.
    int         grid_height;          ///< Number of tile rows.

    /// Body mass in Earth masses, carried down from planetology's `home_mass`
    /// (Ben, 2026-08-12). Added so the PHYSICAL tile scale can be derived from
    /// the generation chain rather than authored beside it: a rocky planet's
    /// radius follows its mass, the radius gives a circumference, and the
    /// circumference over `grid_width` gives kilometres per tile
    /// (`body_km_per_tile`, logistics.hpp).
    ///
    /// Defaults to Earth mass so a body built without one still has a sane
    /// scale rather than a zero that would read as "instant travel".
    float       mass_earths = 1.0f;

    /// The body's atmosphere class, copied from its generated
    /// `body_profile::atmosphere` when the Planetology pass's profile is applied
    /// (`generate_body_tiles`). Saved (world_save_version 41). A body built with
    /// no generated profile — a hand-built harness world — reads `moderate`, the
    /// `body_profile` default: it has air, so it keeps the atmosphere route.
    /// Airless is `atmosphere_is_airless(atmosphere)`.
    atmosphere_class atmosphere = atmosphere_class::moderate;

    /// Survey progress (BL-067). `home_body` is seeded `surveyed`; all others open
    /// `hidden` until the player's nation maps them. Written by the player's mirror
    /// (survey_system.hpp); read by the Solar/Planetary canvases and the Selection panel.
    survey_state survey;
};

/// Surface installation stub. Combat and production logic are added in later
/// layers; this struct exists so the data model does not need retrofitting.
struct building_component
{
    entity_id     tile;               ///< Tile this building occupies.
    building_type type;
    float         workforce_assigned; ///< 0.0–1.0 fraction of allocated workforce.

    /// Extraction target — the resource this building harvests from its tile's
    /// deposit. Authored at placement; meaningful only for extraction_site.
    /// What a building *does* is this field, not the generic building_type.
    resource_type target_resource = resource_type::iron_ore;

    /// Processing recipe id — an index into the recipe registry (recipe_registry.hpp).
    /// Authored at placement and fixed at construction; meaningful only for
    /// processing_facility. `no_recipe` means none assigned.
    uint16_t      recipe = no_recipe;

    /// Workforce target as a percentage of nominal capacity. Range [0, 200] internal,
    /// SHOWN as target/2 % (BL-1322, Ben 2026-10-13: 100 % is the label for full employment = 200); 100 = nominal
    /// staffing. Scales actual output and the labour portion of maintenance.
    /// Applied in economy_system and budget_system. On the PLAYER's buildings the
    /// economy tick sets it — one 50-internal step (25 % shown) a quarter toward the solver's best
    /// (BL-181/BL-1322); the player has no control over it. A rival's scorer sets
    /// it through `set_workforce`.
    int  workforce_target = 100;

    /// Kept in the save and the state hash. Since BL-1322 it is NOT read for the
    /// player's corp — the auto-solver steps every player producing building with
    /// no opt-out. On a RIVAL it records that the workforce dial, not the solver,
    /// holds the target (`set_workforce` clears it; `dial_idled` reads it).
    bool workforce_auto = true;

    /// When true the building produces nothing and is charged only material
    /// (fixed overhead) maintenance — no labour cost. Pending removal by the
    /// player. Set by the building-management UI (construction_panel).
    bool decommissioned = false;

    /// Index of the active recipe in the building type's recipe list. 0 = default.
    /// Used by the management UI; the economy system continues to use the `recipe`
    /// field (the registry-wide index), which is updated when the player selects a
    /// different recipe via `active_recipe_index`.
    int  active_recipe_index = 0;

    /// Economy ticks left before this building completes construction and starts
    /// producing (playtest patch, 2026-07-06 — a build-spree headless check found
    /// the player could place a dozen-plus buildings in a single instant burst
    /// with zero ticks elapsed, since construction had no time cost at all; this
    /// is the pacing gate). Since construction is measured in DAYS (Ben,
    /// 2026-10-24) it is the quarters `days_remaining` spans, ceil(days / 90),
    /// kept in step by the daily advance (`advance_construction_to`); it reaches 0
    /// on the day the site completes, at which point the building is built and
    /// operational. `> 0` stays the one "still building" test every pass reads.
    int  ticks_remaining = 0;

    /// LEGACY since construction is measured in days (Ben, 2026-10-24): read once,
    /// by `construction_days_left`'s derivation for a writer that set only the
    /// ticks (a fixture, a v56 save), then zeroed; the daily progress lives in
    /// `build_day_milli`. Historic note: BL-095: sub-tick construction progress accumulator in [0, 1). Each tick the
    /// build advances by a rate in [0, 1] set by how much of its per-tick material
    /// need the local market can supply (full/stretched/paused); when the
    /// accumulator crosses 1.0 one whole `ticks_remaining` unit is consumed. This
    /// keeps `ticks_remaining` an integer gate while allowing a material-starved
    /// build to stretch over many ticks. Not meaningful once ticks_remaining == 0.
    float construction_progress = 0.0f;

    /// BL-1206 (seat clean slate): every credit charged the owner for this site
    /// so far — the whole flat build cost, paid once at placement (Ben,
    /// 2026-10-25), and the materials each tick draws in arrears at the posted
    /// price clearing bills them at (MARKETS.md: a draw pays the posted price). The site's own record of
    /// what it cost; a cancelled build is refunded only its credits (`build_credit_paid`), the
    /// materials staying spent (Ben, 2026-10-26, NR-1075).
    /// Stays at its final figure once the build completes. world_save_version 37.
    float construction_paid = 0.0f;

    /// BL-1637 (SPACE_ASSETS.md § Boost): a Launchpad's banked launch capacity —
    /// the goods of its launches, already bought and readied by its daily intake
    /// (`run_pad_intake`), spent by every climb through it. Never traded. 0 on every
    /// other building type. world_save_version 96 (its own trailing section).
    float boost = 0.0f;

    /// BL-1920 (TRADE.md § Trade between bodies: rockets): the rockets a Launchpad
    /// stores, whole and worn shares. A launch needs a whole one. 0 on every other
    /// type. SERIALISED with the two below (v122), hashed only when off the defaults.
    float rockets = 0.0f;
    /// The pad's arrival setting: false "Round trip only", true "One way trip".
    bool one_way_arrivals = false;
    /// The pad's boost production method (SPACE_ASSETS.md § Boost); 0 is the first.
    uint8_t boost_method = 0;

    /// UPGRADES ARE BUILDINGS (Ben, 2026-12-17; PRODUCTION.md § Upgrades are buildings):
    /// the building this SITE was placed to replace, which runs on until the site completes
    /// and is taken down that day. Null on every other building. Saved in v124.
    entity_id replaces = null_entity;
    /// The share of its building's bill this site pays, per-mille: 1000, or what the
    /// traded-in building left to pay. Outlives the build, whose last materials are drawn
    /// in arrears. Saved in v124, hashed only when off 1000.
    int bill_permille = 1000;

    // --- Construction is measured in DAYS (Ben, 2026-10-24; PRODUCTION.md
    // § Construction is measured in days). A building can finish between quarters.
    // `ticks_remaining` stays the "still building" gate every pass reads, kept equal
    // to the quarters `days_remaining` spans (ceil(days / 90)); a writer that sets
    // ticks_remaining directly (a fixture, a v56 save) has its days derived from it
    // (`sync_construction_days`). All SERIALISED in world_save v57's trailing
    // construction-days section, and folded into state_hash sparsely.

    /// Days of full-rate work left on this site; 0 once complete.
    int  days_remaining = 0;

    /// This quarter's supply rate, per-mille (1000 = full): the milli-days of work
    /// the site makes each day. Set at the quarter's clearing (run_construction);
    /// 0 = paused (or not yet cleared).
    int  build_rate_permille = 0;

    /// Days of THIS quarter the site builds at that rate — the days left in the
    /// quarter at placement, then 90 (or the days left in its last quarter) from
    /// each tick. The site advances on at most this many.
    int  build_paid_days = 0;

    /// Progress toward the next whole day of work, in milli-days, [0, 1000).
    int  build_day_milli = 0;

    /// The day of the current quarter (1..90) the building completed on; 0 = none.
    /// Turned into `output_share_permille` when the quarter closes.
    int  completion_day = 0;

    /// The share of the quarter just closed that this building stood complete,
    /// per-mille. THIS economy tick's output, operating costs, wages, inputs,
    /// upkeep goods and Logistic Point need are scaled by it; 1000 = a whole
    /// quarter (every building but one that completed mid-quarter).
    int  output_share_permille = 1000;

    /// Materials are drawn IN ARREARS (Ben, 2026-10-25, ruling NR-1073;
    /// PRODUCTION.md § Construction is measured in days): the milli-days of work
    /// built and whose materials (construction capacity included) the market has
    /// not yet been paid for. Every day built adds its rate here; the next economy
    /// tick draws the basket for them off the shelf, and what the shelf cannot
    /// cover stays owed and is drawn first at the tick after. Can outlive the
    /// site: a building completing with materials owed still pays them.
    int  build_arrears_milli = 0;

    /// The credits paid for this site at placement (Ben, 2026-10-25): the WHOLE
    /// flat build cost (`build_cost` x the site multiplier), taken once when the
    /// site is placed — no quarter pays credits after. A site cancelled or
    /// demolished before it completes refunds exactly this to its payer (Ben,
    /// 2026-10-25); the materials it drew are not returned. 0 once complete (no
    /// refund is owed for a standing building) and on a founding site, which
    /// generation prices itself.
    float build_credit_paid = 0.0f;

    /// BL-079: consecutive economy ticks this building has been estimated
    /// loss-making. Read only by the scoped background-corp agency (a non-player corp
    /// idles a building whose streak passes a threshold); reset to 0 on any
    /// profitable tick. Never advanced for the player's own buildings.
    int  loss_streak = 0;

    /// BL-202: strategic-scorer cooldown, in owning-corp evaluations. Set when
    /// the scored utility layer touches this building (dial change / build);
    /// while > 0 the building is not a dial candidate (the anti-thrash rule,
    /// AI_OPPONENT.md § 5 Hysteresis). Decremented each evaluation of the
    /// owning corp. Never set on player buildings.
    int  ai_cooldown = 0;

    /// BL-614 (wage competition; docs/economy/POPULATION.md § Contention): this
    /// building's wage premium over its type's authored `base_wage`, as a
    /// fraction — offered wage = base_wage × (1 + wage_bid). When a (corp,
    /// body) labour pool is contended, scarce labour allocates to the buildings
    /// offering the higher wage (offered wage descending, then building id
    /// ascending), superseding the uniform proportional scalar; wages are then
    /// paid AT THE OFFERED RATE on the labour actually allocated
    /// (compute_building_opex). FIRST CUT, flagged for overturn (NR-629):
    /// data-only, no UI and no verb sets it, so every offered wage is currently
    /// base_wage and contention resolves by building id — the per-building dial
    /// vs per-body dial vs derived clearing wage question stays open on the
    /// item. Non-negative by contract (a bid raises, never undercuts, in this
    /// cut). SERIALISED (world_save.cpp's building record) —
    /// `world_save_version` 13 → 14 moved with it (11 → 12 pre-renumber); a non-finite or negative
    /// value refuses the whole stream.
    float wage_bid = 0.0f;

    /// BL-641. How well this building is supplied, per-mille (1000 = fully
    /// supplied). THE SAME QUANTITY `unit_component::supply_factor_permille`
    /// is, on the other kind of asset, and moved by the same rule: the
    /// building-upkeep pass (economy_system.cpp § run_building_upkeep) draws a
    /// per-type goods vector from the owner's pool on this building's own body,
    /// and an unmet draw takes the SAME subtraction an out-of-supply unit takes.
    /// It never destroys, idles or decommissions the building — a factory short
    /// of its tools runs badly; it does not vanish (FINANCE.md § Upkeep is
    /// credits AND goods — for buildings too).
    ///
    /// WHAT READS IT: `building_supply_scalar` below, folded into the nominal
    /// output of extraction and processing — so an unsupplied firm is measurably
    /// weaker IN PRODUCTION, exactly as an unsupplied army is measurably weaker
    /// in the resolver. Both the live tick and the profitability preview read it
    /// through that one helper, so they cannot drift.
    ///
    /// SERIALISED (world_save.cpp's building record) — `world_save_version`
    /// 17 → 18 moved with it; a non-1000-clamped, out-of-[0,1000] value refuses
    /// the whole stream.
    int32_t supply_factor_permille = 1000;

    /// BL-430: economy ticks remaining before this building's recipe may be
    /// switched again through the PLAYER-grade seam (corp_command's set_recipe
    /// verb, and the construction_panel UI, which shares its gate). Set from
    /// recipe_switch_params::cooldown_ticks on a successful switch through that
    /// seam; decremented once per economy tick (run_economy_step). NOT touched by
    /// the BL-079 reflex switch, which stays free/instant — see recipe_switch_params.
    int  recipe_switch_cooldown = 0;

    /// BL-1296 (state industry; NATIONS.md § State industry, "A losing building
    /// idles", Ben 2026-10-13): true while this STATE building's owning nation's
    /// treasury could not cover this tick's costs. Decided each tick, before
    /// anything is charged, by `plan_state_funding` (state_industry.hpp) — an
    /// idled state building produces nothing, draws nothing, staffs nothing and
    /// pays nothing (no maintenance either), until a later tick's treasury can
    /// pay again. The state never runs into debt. Always false on a building a
    /// corporation owns. SERIALISED in the v48 state-industry trailing section
    /// (world_save.cpp) so a load reads what the surfaces read before the save.
    bool state_idle = false;

    /// BL-1449 (MILITARY.md § Air, strategic bombing): the building's CONDITION,
    /// per-mille, full (1000) when built. A strategic mission lowers it; its
    /// throughput scales with it (`building_supply_scalar` folds it in, so every
    /// reader of output — the tick, the preview, the Logistic Point sources —
    /// sees the same rate); it repairs a little each day by drawing goods
    /// (air_combat.cpp's repair pass), so an unbuildable repair stays damaged.
    /// Saved sparsely in world_save v65's air section; hashed only when < 1000.
    int32_t condition_permille = 1000;
};

/// Ben, 2026-12-17: is @p b off the defaults of an upgrade's site (`replaces`, `bill_permille`)?
/// What the save's v124 section writes and the state hash folds.
inline bool upgrade_site_fields_set(const building_component& b)
{
    return b.replaces != null_entity || b.bill_permille != 1000;
}

/// BL-641. The output scalar `building_component::supply_factor_permille`
/// expresses, as a multiplier on nominal output. THE ONE CONVERSION — the live
/// extraction/processing tick and the profitability preview both call this, so
/// a preview can never price output the tick will not deliver.
///
/// A fully-supplied building (the default, and the ONLY state reachable while
/// the authored upkeep rates are zero) returns exactly 1.0f and the caller's
/// arithmetic is bit-for-bit what it was before this field existed. Values above
/// 1000 are clamped rather than rewarded: supply cannot make a building better
/// than its own nominal, only worse.
///
/// BL-1449: THE CONDITION FOLDS IN HERE TOO (MILITARY.md § Air: "a factory at
/// half condition runs at half rate"), multiplied in, so a bombed building and an
/// unsupplied one dim by the same channel. A full-condition building takes the
/// unchanged path, bit for bit.
inline float building_supply_scalar(const building_component& b)
{
    const float supply = (b.supply_factor_permille >= 1000)
             ? 1.0f
             : ((b.supply_factor_permille <= 0)
                    ? 0.0f
                    : static_cast<float>(b.supply_factor_permille) / 1000.0f);
    if (b.condition_permille >= 1000)
        return supply;
    const float cond = (b.condition_permille <= 0)
                           ? 0.0f
                           : static_cast<float>(b.condition_permille) / 1000.0f;
    return supply * cond;
}

/// THE CALENDAR'S WORLD-SIDE MIRROR (Ben, 2026-11-11: the tick is a month). An
/// economy tick is one 30-day month, so twelve make a year; a month is worth a
/// third of the old quarter. Every per-tick flow is authored per month, every
/// duration counted in ticks is counted in months. MIRRORS sim_loop (core/), which
/// world/* may not include; save_roundtrip / the stepped-clock harness hold them equal.
inline constexpr int k_econ_tick_days         = 30;
inline constexpr int k_econ_ticks_per_year    = 12;
/// Ticks in the old quarter tick - the factor a per-quarter figure divides by and a
/// count of quarters multiplies by when it is restated per month.
inline constexpr int k_econ_ticks_per_quarter = 3;

/// A WHOLE-NUMBER per-quarter count spread over the quarter's three monthly ticks
/// (BL-1642): the tick's share is floor(n x (m+1) / 3) - floor(n x m / 3), m the tick's
/// place in its quarter, so every quarter sums to exactly @p per_quarter (4 regions a
/// quarter: 1, 1, 2). For a count that cannot be divided by three - regions mapped,
/// astronauts trained. Pure and integer: the tick alone decides it.
inline int quarter_count_this_tick(int per_quarter, int econ_tick);

/// A QUARTERLY CADENCE on the monthly tick (BL-1642): true on one month in three -
/// the month `quarter_count_this_tick(1, ...)` gives its one - so a pass a dated ruling
/// sets "every quarter" runs at the ruling's rate, not three times as often.
inline bool is_quarter_tick(int econ_tick)
{
    const int m = ((econ_tick % k_econ_ticks_per_quarter) + k_econ_ticks_per_quarter)
                % k_econ_ticks_per_quarter;
    return m == k_econ_ticks_per_quarter - 1;
}

inline int quarter_count_this_tick(int per_quarter, int econ_tick)
{
    if (per_quarter <= 0)
        return 0;
    const int m = ((econ_tick % k_econ_ticks_per_quarter) + k_econ_ticks_per_quarter)
                % k_econ_ticks_per_quarter;
    const long long n = per_quarter;
    return static_cast<int>(n * (m + 1) / k_econ_ticks_per_quarter - n * m / k_econ_ticks_per_quarter);
}

/// Construction is measured in DAYS (Ben, 2026-10-24; PRODUCTION.md § Construction
/// is measured in days). The days of one economy tick - a month, 30 days (the name
/// is the quarter tick's, kept to spare the churn).
inline constexpr int k_construction_quarter_days = k_econ_tick_days;

/// The days of work a site has left. 0 once complete (`ticks_remaining <= 0` is the
/// gate). Where `days_remaining` disagrees with `ticks_remaining` (a writer set the
/// ticks directly — a fixture, a v56 save), the days are derived from the ticks: a
/// quarter is 90 days, less the legacy `construction_progress` fraction of one.
inline int construction_days_left(const building_component& b)
{
    if (b.ticks_remaining <= 0)
        return 0;
    const int q = k_construction_quarter_days;
    if (b.days_remaining > 0 && (b.days_remaining + q - 1) / q == b.ticks_remaining)
        return b.days_remaining;
    const float part = (b.construction_progress > 0.0f && b.construction_progress < 1.0f)
                           ? b.construction_progress : 0.0f;
    const int days = b.ticks_remaining * q - static_cast<int>(part * static_cast<float>(q));
    return days > 1 ? days : 1;
}

/// Bring a site's days into agreement with its ticks (above), in place; a complete
/// building's construction state is cleared. Idempotent.
inline void sync_construction_days(building_component& b)
{
    if (b.ticks_remaining <= 0)
    {
        b.days_remaining = 0;
        b.build_rate_permille = 0;
        b.build_paid_days = 0;
        b.build_day_milli = 0;
        b.build_credit_paid = 0.0f; // complete: nothing left to refund
        return;
    }
    const int d = construction_days_left(b);
    if (d != b.days_remaining)
    {
        b.days_remaining  = d;
        b.build_day_milli = 0;
    }
    b.construction_progress = 0.0f; // legacy accumulator: read once, by the derivation
}

/// The construction-day state AS IT IS READ — the one shape the save writes and
/// state_hash folds (Ben, 2026-10-24), so a save round trip hashes equal even when a
/// writer set `ticks_remaining` alone (a founding that stands a site complete, a
/// fixture): a complete building carries no site state, and a site's days are the
/// ones its ticks span. Order: days, rate, paid days, sub-day milli, completion day,
/// output share.
struct construction_day_state
{
    int days = 0, rate = 0, paid = 0, milli = 0, completion_day = 0, share = 1000;
    int arrears = 0;    ///< Ben, 2026-10-25: milli-days of materials owed
    float credit = 0.0f; ///< Ben, 2026-10-25: credits paid at placement (a site only)
    bool any() const
    {
        return days != 0 || rate != 0 || paid != 0 || milli != 0 || completion_day != 0
            || share != 1000 || arrears != 0 || credit != 0.0f;
    }
};
inline construction_day_state canonical_construction_days(const building_component& b)
{
    construction_day_state s;
    s.completion_day = b.completion_day;
    s.share          = b.output_share_permille;
    s.arrears        = b.build_arrears_milli > 0 ? b.build_arrears_milli : 0; // owed, built or not
    if (b.ticks_remaining > 0)
    {
        s.days   = construction_days_left(b);
        s.rate   = b.build_rate_permille;
        s.paid   = b.build_paid_days;
        s.milli  = (s.days == b.days_remaining) ? b.build_day_milli : 0;
        s.credit = b.build_credit_paid > 0.0f ? b.build_credit_paid : 0.0f;
    }
    return s;
}

/// The share of a full quarter's work a site with @p days_left needs: 1 with a
/// quarter or more to go, less in its last quarter. The quarter ahead's rate is set
/// against this share of a quarter's materials (run_construction; the UI's mirror).
inline float construction_quarter_fraction(int days_left)
{
    const int q = k_construction_quarter_days;
    return (days_left >= q || days_left <= 0)
               ? 1.0f
               : static_cast<float>(days_left) / static_cast<float>(q);
}

/// The first-quarter proration (Ben, 2026-10-24): the share of the quarter just
/// closed this building stood complete, as a multiplier. Exactly 1.0f for every
/// building that ran the whole quarter, so their arithmetic is bit-for-bit
/// unchanged.
inline float building_output_share(const building_component& b)
{
    return (b.output_share_permille >= 1000)
             ? 1.0f
             : ((b.output_share_permille <= 0)
                    ? 0.0f
                    : static_cast<float>(b.output_share_permille) / 1000.0f);
}

/// Pooled resource quantities held by an entity.
/// Used for building output buffers, convoy cargo, and similar stores.
///
/// Indexed by static_cast<std::size_t>(resource_type).
struct stockpile_component
{
    std::array<float, resource_count> quantities = {};
};

/// Local exchange for a single body. Supply, demand, and prices resolve at
/// each economy tick boundary.
///
/// All arrays are indexed by static_cast<std::size_t>(resource_type).
struct market_component
{
    entity_id body;
    /// Tile this market is centred on (usually a body's principal/capital tile).
    /// A body may carry **several** markets, each with a distinct centre; a tile
    /// clears against the market whose centre is nearest (see `market_for_tile`).
    /// `null_entity` = unanchored: a body with a single market routes to it
    /// regardless of centre (the degenerate, behaviour-preserving case).
    entity_id centre_tile = null_entity;
    // VALUE-INITIALISED DELIBERATELY (2026-08-04). These four carried no
    // initialiser and relied on every slot being written at world creation.
    // That held only while the authored resource set covered the whole enum:
    // BL-286 added eight goods nothing authors yet, so their slots kept
    // whatever was on the stack — which surfaced as a NaN price propagating
    // into prospective_profit's revenue estimate, in Release only (Debug
    // fills fresh allocations with a pattern and hid it). An unauthored
    // resource must read as zero, not as garbage.
    std::array<float, resource_count> supply = {};
    std::array<float, resource_count> demand = {};
    std::array<float, resource_count> price = {};      ///< Current resolved price; set to base_price until first tick.
    std::array<float, resource_count> base_price = {}; ///< Rarity-derived floor; authored at world creation.

    /// BL-130: REAL persistent per-resource stock — not reset each tick (unlike
    /// supply/demand above, which stay per-tick FLOW figures for price
    /// resolution/reporting). Fills from this tick's sell-side clearing
    /// (`clear_markets`, after all auto-surplus/standing-sell listing);
    /// drains during the PRIOR phase of the same economy tick — production
    /// (`run_processing`) and construction (`run_construction`), both of which
    /// run before `clear_markets` — against whatever stock is left from
    /// PRIOR ticks' sales. A processor or a build can therefore only draw what
    /// the market genuinely has on hand; it is no longer an unconditional,
    /// infinite auto-buy. See docs/economy/MARKETS.md § Real market inventory.
    std::array<float, resource_count> inventory = {};

    /// BL-1196 (households consume): the HOUSEHOLD channel's want and fill at
    /// the last clear (MARKETS.md § Want and fill; POPULATION.md § Population
    /// demand). `household_bid` is the population channel's price-elastic bid,
    /// summed over every centre clearing here (the household share of
    /// `demand`); `household_fill` is what those households physically DREW
    /// off `inventory` at the end of the clear — `min(bid, shelf)` per good.
    /// The growth gate reads `fill / bid` (`population_met_ratio`) BEFORE the
    /// next clear rewrites both, so they are SERIALISED (world_save_version 35;
    /// BL-1196 first claimed 32, renumbered at the integration over BL-1201).
    std::array<float, resource_count> household_bid  = {};
    std::array<float, resource_count> household_fill = {};

    /// BL-1203 (water reaches dry markets; SUPPLY.md § A shipment, "What a
    /// hauler sees as unmet demand", Ben 2026-10-05). Two reads of the last
    /// clear for DISPATCH — neither ever bids (BL-1172 unchanged); the price law
    /// reads `hauler_want` only as the cap on the shelf's share of supply
    /// (BL-1209, `pricing_supply`: k x (demand + hauler_want); inert at k = 0):
    ///   * `household_weight` — the households' bid BEFORE the price-elastic
    ///     factor (sum over the centres clearing here of scale x demand_scale x
    ///     basket), so the dispatcher can re-read the bid at a cargo's LANDED
    ///     price: bid(L) = weight x clamp((base / L)^e).
    ///   * `hauler_want` — processor input and construction material want that
    ///     went UNBID because the posted price stood over the buyer's fair-price
    ///     ceiling (reservation_mult x base); room only when the landed cost is
    ///     under that ceiling.
    /// Dispatch reads them on the tick AFTER the clear that wrote them (as it
    /// reads `demand`), so they are SERIALISED (world_save_version 36).
    std::array<float, resource_count> household_weight = {};
    std::array<float, resource_count> hauler_want      = {};

    /// BL-1227 (AI_OPPONENT.md § 2B, Ben 2026-10-07/08: what counts as a bid for
    /// the dead-market veto). The UNPOSTED bid — a buyer of this market that
    /// takes or wants goods without posting a bid: the space programme, network
    /// upkeep and procurement (what they WANTED here, filled or not), space-lane
    /// launch fuel taken from a corporation's pool, building upkeep met from a
    /// corporation's own pool, and what a RUNNING processor here consumed.
    /// `unposted_bid[r]` is the latest tick's total, `unposted_bid_tick[r]` the
    /// econ tick it was recorded on; a later tick's first record overwrites it.
    /// The scorer reads it as a bid while it is no older than its evaluation
    /// cadence, so every corporation evaluating between two records sees it
    /// (HELD FOR THE CADENCE). SERIALISED (world_save_version 38). Written only
    /// through `note_unposted_bid`.
    std::array<float, resource_count>   unposted_bid      = {};
    std::array<int32_t, resource_count> unposted_bid_tick = {};

    /// BL-1217 lever D (behind `economy.background_demand.consumes`, authored
    /// true in economy.lua): the BACKGROUND channel's bid at the last clear
    /// (`inject_background_demand`) and what it DREW off `inventory`
    /// (`draw_background_basket`, zero while the switch is off).
    /// `background_bid` is TRANSIENT (rewritten inside the clear before anything
    /// reads it; verify harnesses only). `background_fill` is SERIALISED (BL-1217
    /// G1b R2, world_save_version 43): the supply clause reads it as the
    /// background's draw at the last clear (input_reach.hpp § EVERY BUYER),
    /// between clears, so a load must restore it.
    std::array<float, resource_count> background_bid  = {};
    std::array<float, resource_count> background_fill = {};

    /// BL-1217 G1b R3 (MARKETS.md step 3, "the pull draws after the
    /// processors", Ben 2026-10-09): one tick of this market's PROCESSOR want —
    /// the want its processors POSTED here this tick plus the want the
    /// fair-price ceiling SILENCED (`economy_report::processor_wants`; wanted,
    /// not drawn; no construction, upkeep, household, background or nation
    /// part; Ben 2026-10-09). draw_background_basket leaves this much on the shelf and draws
    /// only what stands above it. TRANSIENT and NOT serialised: clear_markets
    /// rewrites it on every market before the draw reads it, inside the same
    /// clear, so a load that leaves it zero changes nothing the sim computes.
    std::array<float, resource_count> processor_want = {};
    /// The Logistic Points left at this market's anchor (its centre tile) at the
    /// end of the last trade pass (`run_trades`) — its nation's pots once the
    /// march, production and that pass's shipments had drawn (BL-1361): units of
    /// cargo a further shipment leaving here could still have passed that tick;
    /// 0 when no connected source covers the centre. Every class's pot together:
    /// under a nation's share rule a given trader may draw only its class's part,
    /// and each shipment carries at most the anchor's cover x its cargo. Read by
    /// the rival Marketplace build's estimate (corp_ai.cpp; AI_OPPONENT.md § 11),
    /// which must not count on shipments the cap would refuse. SERIALISED
    /// (world_save_version 46).
    float trade_lp_spare = 0.0f;

    /// BL-1320 — THE TRADE VALUE RECORD (TRADE.md § The trade value record,
    /// Ben 2026-10-13). Credits of trade cargo that left this market and landed
    /// on it, every corporation's trades alike:
    ///   * out — at dispatch (`run_trades`' ship), units bought x this market's
    ///     posted price, the price the purchase is billed at;
    ///   * in  — on landing (`credit_arrived_convoys`), units landed x this
    ///     market's last resolved price, the import tariff's price. A cargo
    ///     intercepted on its lane never reaches that loop and is never counted.
    /// `*_accum` gathers the quarter in progress; `clear_markets` publishes it
    /// into `*_last` at the end of its clear and zeroes it, so `*_last` is the
    /// same quarter the exchange record's newest rows ("Sold here") describe.
    /// A REPORT, NEVER AN INPUT: no simulation step reads these, so they move no
    /// price, decision or digest. NOT SERIALISED and NOT folded into
    /// `world::state_hash`: a loaded game reads `trade_value_known == false`
    /// until its first quarter completes, and the ledger says so.
    float traded_out_accum = 0.0f;
    float traded_in_accum  = 0.0f;
    float traded_out_last  = 0.0f;
    float traded_in_last   = 0.0f;
    bool  trade_value_known = false;
};

/// A good's monthly buying limit when none is set (`shq_component::limit`).
inline constexpr float k_shq_no_limit = -1.0f;
inline constexpr std::array<float, resource_count> shq_no_limits()
{
    std::array<float, resource_count> a{};
    for (float& x : a) x = k_shq_no_limit;
    return a;
}

/// BL-1868 (MILITARY_STANDING_WANTS; MARKETS.md § The one held stock, Ben 2026-12-18) —
/// A STRATEGIC HEADQUARTERS' MILITARY STOCKPILE: the one stock any owner holds. One per
/// nation (Ben, 2026-12-19), at its capital (`world::shqs`, keyed by the capital's tile), and one
/// at its base on each other world (Ben, 2026-12-21, NR-1452).
/// Its intake buys military goods off the shelf of the market the capital clears against, toward `target`, faster the further the posted price is under `cap`
/// (`run_shq_intake`); every military draw comes off this stock (shq.hpp). When the
/// capital is lost or moves the record is erased and its stock destroyed. SERIALISED (world_save v124), folded
/// into `state_hash`. Arrays indexed by `resource_type`; only the military goods
/// (`shq_good`) are ever nonzero.
struct shq_component
{
    entity_id nation = null_entity; ///< The holder the stock belongs to; its nation.
    /// Whether its intake has been set (by generation, the verb, or the defaults at its first
    /// intake pass). An SHQ stood since - a moved capital, a v123 load - opens unset; a player's
    /// stays so until its player sets it, a rival's takes `shq_default_settings` at its first pass.
    bool settled = false;
    std::array<float, resource_count> stock  = {}; ///< Held, off the shelf, private.
    std::array<float, resource_count> target = {}; ///< Intake buys toward this.
    std::array<float, resource_count> cap    = {}; ///< Price cap: no intake at or over it; 0 buys nothing.
    /// The most of a good it buys in a month (Ben, 2026-12-19); `k_shq_no_limit` sets none, 0 buys nothing.
    std::array<float, resource_count> limit  = shq_no_limits();
    std::array<float, resource_count> intake = {}; ///< Bought at the last intake pass (a reading).
    std::array<float, resource_count> drawn  = {}; ///< Drawn since the last intake pass (a reading).
    std::array<float, resource_count> drawn_last = {}; ///< Drawn in the month the last intake pass closed (a reading).
};

/// BL-1172 — THE POSTED PRICE of good `r` on market `m`: the price that stands
/// on the shelf while the tick's draws are made — the last clearing's price,
/// or the base price on a market that has never resolved one. Every shelf draw
/// is DECIDED against it and BILLED at it (FINANCE.md § Standing-force upkeep,
/// Ben 2026-10-03: "A draw pays the posted price"). `market_component::price`
/// is written only at the end of `clear_markets`, so the price a draw saw is
/// the price clearing bills, whichever pass drew.
///
/// Lives beside `market_component` because every buyer reads it: the economy
/// step's draws, `clear_markets`, the nations' purchases and the scorer's
/// input check (corp_ai.cpp) — one rule, one definition.
/// BL-1227: record @p quantity of good @p r as an unposted bid on @p m at econ
/// tick @p tick (see market_component::unposted_bid). Same-tick records add; the
/// first record of a later tick overwrites. Non-positive quantities are ignored.
inline void note_unposted_bid(market_component& m, std::size_t r, float quantity, int tick)
{
    if (!(quantity > 0.0f))
        return;
    if (m.unposted_bid_tick[r] == tick && m.unposted_bid[r] > 0.0f)
        m.unposted_bid[r] += quantity;
    else
    {
        m.unposted_bid[r]      = quantity;
        m.unposted_bid_tick[r] = tick;
    }
}

/// BL-1227: is an unposted bid on good @p r held at econ tick @p tick — recorded
/// no more than @p hold_ticks ago (the scorer passes its cadence)?
inline bool unposted_bid_held(const market_component& m, std::size_t r, int tick, int hold_ticks)
{
    // Never read AHEAD: a record dated after `tick` (a settle replayed from
    // econ tick 1, the --serve path) is not held — it would otherwise count
    // for its whole lead over the current tick plus the cadence.
    return m.unposted_bid[r] > 0.0f && tick >= m.unposted_bid_tick[r]
        && tick - m.unposted_bid_tick[r] <= hold_ticks;
}

/// THE COMPOSITE BID for good @p r on market @p m at econ tick @p tick — what
/// counts as a bid for the BUILD VETO (AI_OPPONENT.md § 2B, Ben 2026-10-07/08):
/// the posted `demand`, PLUS the want the fair-price ceiling silenced
/// (`hauler_want`), PLUS the unposted bid held for @p hold_ticks (off-book
/// want, pool-fed launch fuel and upkeep, what running processors consume).
/// The veto reads it for PRESENCE only (corp_ai.cpp, `zero_bid_veto`).
inline float composite_bid(const market_component& m, std::size_t r, int tick, int hold_ticks)
{
    float bid = std::max(0.0f, m.demand[r]) + std::max(0.0f, m.hauler_want[r]);
    if (unposted_bid_held(m, r, tick, hold_ticks))
        bid += m.unposted_bid[r];
    return bid;
}

/// THE DIAL'S BID for good @p r on market @p m (AI_OPPONENT.md § 11): posted
/// `demand`, and nothing else. With no corporation pools every want is posted
/// (BL-1265, MARKETS.md § The shelf economy), so the stock-fed draw register
/// the dial once added (BL-1217) retired with the pool; the grant's reading
/// collapses to posted demand. The plant's own market only. Read by the
/// background workforce dial (`solve_workforce_target`) as its buyer signal,
/// weighed against supply exactly as demand is. `tick` and `hold_ticks` are
/// kept so the callers' shape is unchanged; nothing here is held.
inline float dial_bid(const market_component& m, std::size_t r, int /*tick*/, int /*hold_ticks*/)
{
    return std::max(0.0f, m.demand[r]);
}

/// BL-1227 / BL-1217 (D3 fix): has market @p m EVER CLEARED, read from existing
/// state at econ tick @p tick? clear_markets runs once per econ step, after the
/// economy step the scorer runs in, so at econ step k > 0 every market standing
/// at step k-1 has cleared — and a market that has cleared bids or lists
/// SOMETHING (households bid every tick wherever people live). One whose every
/// supply / demand / silenced-want slot is still zero is read as not yet
/// cleared. Shared by the build veto's "no clear yet: no signal"
/// (`zero_bid_veto`) and the dial's "forecast at base where no fact exists
/// yet" (`solve_workforce_target`).
///
/// ONLY REGISTERS A CLEAR WRITES (BL-1217, review of the D3 rework): supply,
/// demand (with every demand injector) and hauler_want are written inside
/// clear_markets and nowhere else. `unposted_bid` is NOT a clear fact — the
/// economy step writes it mid-tick — so a market carved by emergence at a
/// building's completion (economy step, before the clear) could carry one from
/// the same step's production pass and read as cleared before its first clear.
inline bool market_has_cleared(const market_component& m, int tick)
{
    if (tick <= 0)
        return false; // no clear has run yet
    for (std::size_t g = 0; g < resource_count; ++g)
        if (m.supply[g] > 0.0f || m.demand[g] > 0.0f || m.hauler_want[g] > 0.0f)
            return true;
    return false;
}

/// BL-1217 (AI_OPPONENT.md, "The dial forecasts at base where no fact exists
/// yet", Ben 2026-10-09): does the background dial forecast good @p r at its
/// BASE price? Only where the market lists none of it, the dial's bid
/// (`dial_bid`) is zero, AND the market has never cleared — the build veto's
/// own "no clear yet: no signal". One definition for the solver and its probe.
inline bool dial_forecasts_at_base(const market_component& m, std::size_t r, int tick, int hold_ticks)
{
    return !(m.supply[r] > 0.0f) && !(dial_bid(m, r, tick, hold_ticks) > 0.0f)
        && !market_has_cleared(m, tick);
}

/// BL-1227: one off-book WANT a state purchase derivation recorded — what a
/// nation's space programme or network upkeep wanted of @p resource this tick,
/// filled or not, at @p market (null: no supplier anywhere, so the caller
/// records it at the nation's capital market).
struct market_want
{
    entity_id     nation   = null_entity;
    entity_id     market   = null_entity;
    resource_type resource = resource_type::iron_ore;
    float         quantity = 0.0f;
};

inline float posted_price(const market_component& m, std::size_t r)
{
    return (m.price[r] > 0.0f) ? m.price[r] : m.base_price[r];
}

/// BL-1172 — THE FAIR-PRICE CEILING, one rule for every goods draw (FINANCE.md
/// § Standing-force upkeep, Ben 2026-10-03: "unit and building upkeep, processor
/// inputs and construction alike buy only at or under it, and a draw over it
/// does not bid either"; nations' network upkeep and space programme too).
/// CONSTRUCTION IS EXEMPT (Ben, 2026-12-10): a site's draw reads
/// `construction_admits`, never this — see there.
/// True when a draw may buy good `r` off `m`'s shelf — and, where it is false,
/// the draw registers no want for it either: it is priced (`base > 0` — unpriced is
/// unbuyable, the ceiling being 0) and its posted price is at or under
/// `reservation_mult x base`. `reservation_mult <= 0` is the authored OFF
/// switch, and OFF means what each draw did before the ceiling existed:
/// upkeep (`off_buys = false`) never buys; processor inputs, construction and
/// a nation's network upkeep and space programme (`off_buys = true`) buy
/// whatever the shelf holds.
inline bool shelf_admits(const market_component& m, std::size_t r, float reservation_mult,
                         bool off_buys)
{
    if (reservation_mult <= 0.0f)
        return off_buys;
    const float base = m.base_price[r];
    return base > 0.0f && posted_price(m, r) <= base * reservation_mult;
}

/// CONSTRUCTION BUYS OVER THE CEILING (Ben, 2026-12-10; MARKETS.md § Settled).
/// A construction site's goods draw is exempt from the fair-price ceiling: a
/// good in stock is bought at its posted price however dear, and the build goes
/// on paying more, so a market with dear construction goods never deadlocks a
/// build. Only the price test is dropped: an unpriced good (`base <= 0`) stays
/// unbuyable while the ceiling is on, exactly as `shelf_admits` holds it, and
/// with the ceiling OFF a site buys whatever the shelf holds, as before. Every
/// other draw keeps `shelf_admits`.
inline bool construction_admits(const market_component& m, std::size_t r, float reservation_mult)
{
    if (reservation_mult <= 0.0f)
        return true;
    return m.base_price[r] > 0.0f;
}

/// AN EMPTY SHELF IMPORTS (Ben, 2026-11-27; MARKETS.md § An empty shelf imports).
/// When a market holds NONE of a good, a processor input, a building's upkeep or
/// a construction material may still be had: it arrives from outside the world
/// at `import_price`, and the draw needs `k_import_quantity_mult` times what it
/// would have drawn — its effect is two-thirds of a unit's. Only when empty: a
/// shelf with any stock is drawn as it stands and the rest goes short. Priced
/// goods only (`base > 0`); power is the grid's and never imports, and nor do the
/// space ores (Ben, 2026-11-27): iron-nickel, platinum-group metals and regolith
/// are space's to supply (RESOURCES.md, the era split). Water imports: the ground
/// mines it too. Not bought
/// from any market: the money leaves the world and no exchange is recorded.
/// THE SHELF'S HALF OF THE RULE ONLY. A body also imports only what some building on it
/// makes (BL-1921), so a draw asks `shelf_imports` (import_rule.hpp), never this.
inline constexpr float k_import_quantity_mult = 1.5f;
inline bool shelf_may_import(const market_component& m, std::size_t r)
{
    return !(m.inventory[r] > 0.0f) && m.base_price[r] > 0.0f
        && r != static_cast<std::size_t>(resource_type::power)
        && r != static_cast<std::size_t>(resource_type::construction_capacity)
        && r != static_cast<std::size_t>(resource_type::iron_nickel_ore)
        && r != static_cast<std::size_t>(resource_type::platinum_group_metals)
        && r != static_cast<std::size_t>(resource_type::regolith);
}
/// The unit price of an import: `import_mult x base` (the price band's), or the
/// band's cap where it is authored 0.
inline float import_price(const market_component& m, std::size_t r, float import_mult,
                          float ceil_mult)
{
    return m.base_price[r] * (import_mult > 0.0f ? import_mult : ceil_mult);
}


/// BL-1125 (markets can die) — a market folded away at generation, kept as a
/// ROUTING record only (MARKETS.md § Market centres and seeding: "a folded
/// market's catchment passes to the market that absorbs it"). A tile routes to
/// its nearest ORIGINAL market centre — standing and folded alike — and a
/// folded one hands it to `into`, the standing market that absorbed it. `into`
/// is always a standing market: a fold that absorbs an earlier absorber
/// re-points every record that named it. Held in `world::folded_markets`.
struct folded_market
{
    entity_id body        = null_entity;
    entity_id centre_tile = null_entity;
    entity_id into        = null_entity;

    bool operator==(const folded_market& o) const
    {
        return body == o.body && centre_tile == o.centre_tile && into == o.into;
    }
};

/// BL-1841 (markets found and close) — HOW GENERATION PRICED ITS CARVE MARKETS,
/// kept so a market opened later (a major's capital market at the finish, a
/// `found_market` in play) is priced exactly as the carve priced its own
/// (MARKETS.md § Market centres and seeding): the template base price for
/// every good, and each endemic good by distance from where it grows,
/// `source_price x (1 + distance_gain x norm)`. The inputs live in
/// world_gen.lua, which play does not hold, so generation records them here.
/// `body` null: nothing recorded (a fixture with no carve, a pre-v112 stream),
/// and nothing can be priced like a carve market. SERIALISED (v112).
struct market_carve_pricing
{
    entity_id body = null_entity;                    ///< The body the carve ran on (the home body).
    std::array<float, resource_count> base_price{};  ///< Template base price per resource (0 = unpriced).
    std::vector<uint8_t>  endemics;                ///< Endemic goods (resource ids), ascending, distinct.
    float endemic_source_price  = 0.0f;              ///< Price at the source tile.
    float endemic_distance_gain = 0.0f;              ///< Multiplier across the globe (half-diagonal = 1).

    bool operator==(const market_carve_pricing& o) const
    {
        return body == o.body && base_price == o.base_price && endemics == o.endemics
            && endemic_source_price == o.endemic_source_price
            && endemic_distance_gain == o.endemic_distance_gain;
    }
};

/// BL-1125 — a body's catchment raster: the market every tile routes to, in
/// raster order (grid_y * grid_width + grid_x). A DERIVED CACHE behind
/// `market_for_tile`, never saved: a pure function of the body's standing
/// markets' centres and its fold map, rebuilt whenever `sig` (a digest of
/// exactly those) no longer matches.
struct body_route_cache
{
    std::uint64_t          sig = 0;
    int                    gw  = 0;
    int                    gh  = 0;
    std::vector<entity_id> route;
    /// What the raster was built from, kept so a rebuild after a road lay can repair
    /// rather than redo it (market_clearing.cpp, attraction_field): the step table,
    /// each centre's (tile, cell) and each centre's cost field. Derived like the rest.
    std::vector<std::array<float, 6>>        steps; // cardinal four + two road diagonals (BL-1862)
    std::vector<std::array<int, 6>>          to_cell;
    std::vector<std::pair<entity_id, int>>   job_keys;
    std::vector<std::vector<float>>          costs;
};

// THE ORDER BOOK RETIRED (BL-1265; MARKETS.md § The shelf economy, Ben
// 2026-10-10): `sell_order` and `buy_order` are gone with it — no standing
// orders; everyone buys at the posted price and production sells on landing.

/// A MANUAL TRADE (BL-1266; TRADE.md § A trade): a standing route an owner sets
/// — move good `resource` from market `from_market` to market `to_market` with
/// `points` of its reserved trade points. Each tick it ships up to
/// `points x capacity(resource)` units: it buys on `from_market`'s shelf at the
/// posted price (under the fair-price ceiling), pays the haul, and the goods
/// land and sell on `to_market`'s shelf. A trade that loses money still runs
/// until its owner changes it. Held in `world::trades`, in placement order —
/// the order the owner's reserve is spent in. Written only through the
/// `set_trade` / `clear_trade` corp verbs (the player's, and a rival's under
/// the AI_OPPONENT.md § 11 grant). SERIALISED (world_save_version 46).
struct standing_trade
{
    /// Stable handle from `world::allocate_trade_id()`: nonzero once placed,
    /// never reused, stable across an erase of another trade and a round-trip.
    uint32_t      id          = 0;
    entity_id     owner       = null_entity;
    resource_type resource    = resource_type::iron_ore;
    entity_id     from_market = null_entity;
    entity_id     to_market   = null_entity;
    float         points      = 0.0f; ///< Trade points assigned per tick (> 0).
};

/// A live price quote (BL-350) — the answer to `request_quote`, before it is
/// accepted into a `procurement_contract`. Parallel to the order book rather
/// than an entry in it (that item's Q4): the book is price-time priority over
/// ANONYMOUS asks, with no representation for a named counterparty or a lead
/// time. Held in `world::procurement_quotes`; `accept_quote` consumes one by
/// id, converting it into a contract.
struct procurement_quote
{
    uint32_t      id           = 0;              ///< Stable handle: nonzero once issued, never reused (world::next_procurement_id).
    entity_id     buyer        = null_entity;
    entity_id     supplier     = null_entity;
    entity_id     body         = null_entity;    ///< Where the supplier fulfils from.
    /// BL-392: where the goods LAND — the buyer's own body, not the supplier's.
    /// Delivery used to credit `body`, so the stock arrived on a body the buyer
    /// had no processor reservation on and the auto-surplus path liquidated it
    /// in the same tick. Null only if the buyer owns nothing anywhere, in which
    /// case it degrades to `body` (the pre-BL-392 behaviour, and the only case
    /// where there is nowhere better to put it).
    entity_id     delivery_body = null_entity;
    resource_type resource     = resource_type::iron_ore;
    float         quantity     = 0.0f;
    float         unit_price   = 0.0f;           ///< Quoted at request time; locked in on accept. BL-392: spot LESS the volume discount.
    int32_t       lead_time_ticks = 0;            ///< BL-392: `base_ticks x ceil(quantity / the SUPPLIER's throughput for this good)`.
    /// BL-392: carriage to `delivery_body`, in credits, for the WHOLE order.
    /// Zero when the delivery body is the fulfilment body. Paid to the supplier,
    /// who arranges the shipping — so it is a transfer, never a burn.
    float         freight_cost = 0.0f;
};

/// An accepted procurement contract (BL-350) — "a build order placed with
/// someone else", BL-095's pay-as-you-build shape with the materials drawn
/// against the SUPPLIER's market and the output delivered to the BUYER's pool.
/// Held in `world::procurement_contracts`.
struct procurement_contract
{
    uint32_t      id              = 0;             ///< Stable handle: nonzero once issued, never reused (world::next_procurement_id).
    entity_id     buyer           = null_entity;
    entity_id     supplier        = null_entity;
    entity_id     body            = null_entity;
    resource_type resource        = resource_type::iron_ore;
    entity_id     delivery_body   = null_entity; ///< BL-392: where the goods land — see procurement_quote.
    float         quantity        = 0.0f;
    float         unit_price      = 0.0f;
    int32_t       lead_time_ticks = 0;
    int32_t       ticks_elapsed   = 0;
    float         deposit_paid    = 0.0f; ///< Already debited at accept_quote (economy.procurement.deposit_fraction).
    float         freight_cost    = 0.0f; ///< BL-392: carriage for the whole order; paid to the supplier.
};

static_assert(sizeof(procurement_quote)    == 40, "procurement_quote is a save-format record — see procurement.hpp");
static_assert(sizeof(procurement_contract) == 48, "procurement_contract is a save-format record — see procurement.hpp");

/// Land-use classification of a tile (docs/economy/POPULATION.md § Land use):
/// undeveloped, extraction, urban, amenity, or infrastructure. Held sparsely in
/// `world::land_use` keyed by tile entity — an absent entry IS undeveloped, so
/// the store carries only the ground something has happened to.
///
/// BL-612 (urban ground stamped): generation stamps `urban` footprints under
/// population centres, sized by centre scale, so city ground is scarce and
/// contested from turn one. The urban COVER transform (TILES.md § Urban
/// transform) is the tile-axis rule this composes with; extraction already
/// standing when ground goes urban is grandfathered, per the same section.
///
/// (The enum read `residential/industrial/agricultural/wilderness` until
/// 2026-08-25 — a dormant shape no code ever stored, superseded by the doc's
/// five states; BL-612 is its first real user.)
struct land_use_component
{
    enum class type : uint8_t { undeveloped = 0, extraction, urban, amenity, infrastructure };
    type use = type::undeveloped;
};

/// A population centre occupying a tile. Scale governs agglomeration bonuses
/// and workforce supply; population is the absolute headcount in thousands;
/// habitability is a 0–1 scalar read from the tile at generation and cached here.
/// No AI behaviour in the prototype — data-model only.
/// See docs/economy/POPULATION.md.
struct population_centre_component
{
    int   scale              = 1;    ///< 1–5: village, town, city, metropolis, megacity (POPULATION.md).
    int   population         = 0;    ///< Absolute headcount in thousands.
    float habitability       = 1.0f; ///< 0–1 scalar inherited from the tile.
    int   growth_accumulator = 0;    ///< Ticks of qualifying growth; resets on level-up.

    /// BL-611 (province centre anchor): true for a centre founded by
    /// `ensure_province_anchor_centres` AFTER the partition shipped, to anchor
    /// a province the centre-seeded fill left without one. The partition's
    /// seed gathering SKIPS these — the partition is a pure function of the
    /// pre-anchor centre set and the seed, so a rebuild from the stored seed
    /// reproduces it exactly (province_partition_harness P6/P7) instead of
    /// re-seeding from centres the partition itself caused. Everything else —
    /// the holder derivation, demand, naming, the urban stamp — treats an
    /// anchor as the ordinary centre it is.
    bool province_anchor = false;

    /// BL-624 (razed settlement tier; Ben, 2026-08-25: "keep razed settlement
    /// as a settlement tier, so it's cheap to rebuild there"). True after
    /// `raze_centre` DEMOTES this centre: population zeroed, but the entity,
    /// its name, its tile and its urban ground all persist, and the centre
    /// still anchors its province (scale is set to 1 at the raze so the
    /// anchor derivation — a strictly-positive scale scan — still finds it).
    /// While razed the centre contributes NO labour, NO demand, NO
    /// agglomeration and NO habitability weight, and migration ignores it;
    /// the ordinary growth pass re-settles it at a reduced gate
    /// (economy_system.cpp § k_resettle_window_ticks), clearing this flag.
    ///
    /// A bool beside `province_anchor`, not a tier enum: razed is ORTHOGONAL
    /// to scale (the rung a rebuild climbs back through) and to anchor-hood
    /// (which must survive the raze), so folding it into either would
    /// conflate independent axes.
    bool razed = false;

    /// BL-1463 (MILITARY.md § Recruits): heads a base has taken from this centre that
    /// `population` (thousands) has not yet lost, in [0, 999]. A recruit is ONE head; at
    /// a thousand the centre loses one from `population` and the carry falls by 1000, so
    /// the headcount a province gives is exact however few recruits a quarter takes. The
    /// heads a centre can still give are `population x 1000 - this` (0 once razed). Saved
    /// (world_save_version 68, only where non-zero) and hashed only where non-zero.
    int32_t recruit_heads_taken = 0;

    /// POPULATION_GROWTH_RATE (Ben, 2026-11-10; POPULATION.md § Growth, decline and
    /// razing): the fraction of a thousand heads the growth rate has accrued and not
    /// yet added to (or shed from) `population`, always in [0, 1). Carried so a small
    /// village still grows at a rate rather than rounding to nothing. Saved
    /// (world_save_version 82, a trailing section, only where non-zero); an older
    /// stream loads every carry at 0.
    float growth_carry = 0.0f;

    /// BL-1840 (migration own nation monthly; Ben, 2026-12-06; POPULATION.md § Migration):
    /// the share of one head (a thousand people) this centre's emigrant pool has accrued
    /// and not yet sent, in billionths, always in [0, 1e9). Migration runs every month and
    /// a small centre's month is under one head, so the fraction is carried rather than
    /// floored away. Saved (world_save_version 111, a trailing section, only where
    /// non-zero) and hashed only where non-zero; an older stream loads every carry at 0.
    uint32_t migration_carry_ppb = 0;
};

/// Deployable unit stub. Faction AI and transport are deferred; the combat
/// engine (BL-272, see world/combat.hpp) reads `type` when a stack is
/// resolved into an army_stack_entry for resolve_battle. `type` is an opaque
/// index into whichever roster table the current era supplies (BL-274 owns
/// rosters, not this file) — unit_component itself does not interpret it.
///
/// BL-157 ruled tile position canonical over body/region (2026-08-07); this
/// struct shipped with a `body` field ahead of that ruling — `position`
/// (BL-324, 2026-08-08) is the fix, landed with the hire-unit item that first
/// needed tile grain rather than deferring it back to BL-157.
/// BL-459 (2026-08-17) REMOVED the stored `strength` field. It was documented as
/// a "fixed-point combat strength scalar" and BOTH writers set it to the same
/// value as `count` — a literal duplicate kept in sync by hand, with nothing
/// enforcing it. Strength is now DERIVED, never stored:
///
///     strength = count x roster_type_quality x supply_factor   (x100 fixed point)
///
/// computed by `unit_strength(world, unit_component)` in world/unit_roster.hpp.
/// A stored writable field would let the duplicate come straight back, so the
/// field is gone rather than merely deprecated. `count` stays the honest
/// headcount; `supply_factor_permille` is the only new state, and it is written
/// by BL-454's upkeep pass, not by the hire path.
/// BL-470: a path-march order in flight. `dest == null_entity` means "no
/// active order" — the unit is halted (or has never been given one), the
/// only state `halt_unit` needs to restore. The path is computed ONCE, at
/// order time, from the same cost function `body_reach_field` and the A*
/// pathfinder use (`intra_body_path`, logistics.hpp) — never re-Dijkstra'd
/// per tick. `next_index` is the index into `path` of the next tile the unit
/// has not yet reached (`path[0]` is the tile the unit stood on when the
/// order was placed, so a fresh order starts at `next_index == 1`).
/// `progress` banks fractional movement toward the next hop's cost, in units of
/// TRAVERSAL COST (a plains tile is 1.0), from DAY to day: each day a unit gains
/// 1 / its class's days-per-plains-tile (BL-1445, move by days; MILITARY.md
/// § Marching) and steps when the bank covers the hop. The field's unit is the
/// one it always had - a march point is one unit of traversal cost - so an old
/// save's banked fraction reads as the same partial tile; only the rate it
/// fills at moved, from once a quarter to once a day. See run_unit_march
/// (economy_system.cpp).
///
/// EVERY MARCH GOES TO A TILE AND ENDS ON IT (Ben, 2026-10-27: "all marches go
/// to a tile"). `dest` is the commanded tile; the march ends when the path is
/// exhausted. The province grain BL-511 gave the order (a `dest_province` the
/// march ended on entering) is retired; the save keeps its u32 slot, written 0
/// and read past (world_save.cpp `w_unit`).
struct movement_order
{
    entity_id               dest       = null_entity;
    std::vector<entity_id>  path;
    std::size_t             next_index = 1;
    float                   progress   = 0.0f;
    /// A RETREAT WALKS (Ben, 2026-11-27; MILITARY.md § Battles, Retreat): a beaten unit's
    /// fall-back is this order, walked at its class's pace from the next day. While it is
    /// set the unit takes no other order (march_check, halt_unit refuse it, a front leaves
    /// it alone) and joins no fight beside it; it clears with the order on arrival. Saved
    /// in the unit record's retired march-province slot (world_save.cpp, w_unit).
    bool                    retreat    = false;
    /// A BATTLE IS LEFT BY MARCHING AWAY (Ben, 2026-11-27; MILITARY.md § Battles, "Breaking
    /// off"): the defended tile of the battle this unit marched out of, else null. While it is
    /// set the unit's marches may not go onto or through that tile; while the unit still
    /// stands on it, it does not hold it (a march onto it waits for it to clear, as for a
    /// retreat) and does not rejoin the defence there. A re-issued march and a halt keep it;
    /// it clears with the order when a march arrives. Saved in the same retired slot as
    /// `retreat` (world_save.cpp, w_unit), as the tile id with the high bit set.
    entity_id               leaving    = null_entity;
};

/// BL-1434 (unit designs; MILITARY.md § The kit): the kit fitted to a land class's
/// slots, as one VARIANT per slot — the item's place in that slot's list of the kit
/// catalogue (unit_designs.hpp), where 0 is the slot's BASE kit (the 1960 standard).
/// So a zero-initialised design is all base kit, which is every design a nation
/// starts on and every unit raised before designs existed. Slots past the class's
/// own count are always 0. The catalogue owns what a variant names.
inline constexpr std::size_t k_kit_slot_max = 3;

struct unit_design
{
    std::array<uint8_t, k_kit_slot_max> fit{};

    /// True when every slot holds its base kit.
    bool is_base() const
    {
        for (const uint8_t v : fit)
            if (v != 0) return false;
        return true;
    }
    bool operator==(const unit_design& o) const { return fit == o.fit; }
    bool operator!=(const unit_design& o) const { return fit != o.fit; }
};

/// BL-1749 (MILITARY.md § Battles, "Sub-units", Ben 2026-11-25): ONE SUB-UNIT of a land
/// unit - its class's count of them stand in index order, the lowest-index one with
/// readiness its front. `pool` is the sub-unit's readiness times its elements (element
/// per-mille), so the unit's readiness is exactly the pools' sum over its elements.
/// Elements 0: destroyed. Elements and pool 0: fallen back, out of the line.
struct sub_unit_state
{
    uint16_t elements = 0;
    int32_t  pool     = 0;
    bool operator==(const sub_unit_state& o) const { return elements == o.elements && pool == o.pool; }
    bool operator!=(const sub_unit_state& o) const { return !(*this == o); }
};

struct unit_component
{
    entity_id position;      ///< Tile the unit currently occupies (BL-157: tile-canonical).
    entity_id owner;         ///< Corporation or faction entity that controls this unit.
    int       count;         ///< Number of units in the group.
    uint16_t  type = 0;      ///< Opaque roster-type index; see combat.hpp's army_stack_entry.

    /// BL-470: the unit's standing movement order, if any. `order.dest ==
    /// null_entity` means unordered/halted — a freshly hired unit starts this
    /// way, unpinning nothing until march_unit is issued (BL-393's open half:
    /// units were write-only and inert until this field gave them somewhere
    /// to go).
    movement_order order;

    /// BL-454. How well this unit is supplied, per-mille (1000 = fully supplied).
    /// Lowered by the ONE decay rule with TWO triggers in the upkeep pass
    /// (economy_system.cpp § run_unit_upkeep): the unit is beyond the reach field,
    /// or its upkeep goods draw went unmet. Both are the same subtraction for the
    /// same reason — an army that is not being supplied gets weaker — so they are
    /// deliberately not two rules. Feeds `unit_strength` and the combat adapter,
    /// so an unsupplied army is measurably weaker IN THE RESOLVER, not merely
    /// more expensive.
    int32_t   supply_factor_permille = 1000;

    /// BL-454. The military_base this unit was mustered at, or `null_entity` for
    /// a unit that predates the muster rule (the hard-coded world's stub). The
    /// ORPHAN KEY: `demolish_building` erases the building, the corp asset and the
    /// stockpile but never touches `w.units`, so demolishing a muster base used to
    /// leave every unit raised there orphaned. The upkeep pass is the only place
    /// that can see it; it disbands a unit whose muster base has been erased.
    /// Null means "no muster base recorded" and is never orphaned.
    entity_id muster_base = null_entity;

    // The fight's state (BL-1421; MILITARY.md § The campaign force model). HP is
    // `count` — men fit to fight — against `establishment`, the count the unit is
    // raised to; a unit at 0 men dies through the upkeep pass's orphan cleanup.

    /// The count this unit is raised to, the HP bar's full mark and what a refit
    /// fills back to. 0 means "unset" and reads as the current count
    /// (`unit_establishment`), so a fixture that sets only `count` still holds.
    int32_t   establishment = 0;

    /// Cohesion in contact, per-mille. Takes the larger share of landed damage;
    /// at 0 the unit leaves the fight and retreats. Recovers out of contact,
    /// never above `morale_permille`.
    int32_t   readiness_permille = 1000;
    /// BL-1453 (cold review): THE BATTLE CARRY. A weeks-long battle lands a fraction of
    /// a man, and of a per-mille of readiness, a day on a small or poorly seen force;
    /// flooring each day would freeze the fight. The sub-unit remainder of each is
    /// carried here day to day (the land round's own units: readiness in milli-hits x
    /// 1000 against men x readiness_cost, men in milli-hits against hp_cost), so a side
    /// that lands any hits always wears the other down. Saved (world_save_version 67).
    int32_t   battle_ready_carry = 0;
    int32_t   battle_hp_carry    = 0;
    /// BL-1453 (MILITARY.md § Recon, "Only haste attacks blind"): the day stamp on
    /// which the unit came onto its tile (the march, a retreat, an advance), or -1
    /// when it has stood there since before any stamp (raised there, generated). A
    /// unit counts toward its side's OPENING recon only if it took its tile before
    /// the contact's day — it stood a whole day facing the enemy. Saved (v67).
    int32_t   tile_since_day     = -1;

    /// Will to fight, per-mille. Scales the unit's attack and caps its readiness.
    /// Moved by a battle's result and, out of contact, toward its supply.
    int32_t   morale_permille = 1000;

    // Refit to a newer type (Ben, 2026-10-27; MILITARY.md § The muster interface,
    // "Refit to a newer type"). `refit_unit` sets both; each day of the walk takes a
    // day off `refit_days` (BL-1704), and at zero `type` becomes `refit_type`.
    // While refitting the unit keeps its old type, fights as it, and may not march.

    /// The roster row the unit is refitting to, or `k_no_refit` when it is not.
    uint16_t  refit_type = 0xFFFFu;

    /// Days left on the refit; 0 when not refitting.
    int32_t   refit_days = 0;

    /// BL-1427 (fronts): the front this unit is assigned to, named by its key (a tile of
    /// its span, normally the lowest; unique per nation — fronts.hpp), or `null_entity` when unassigned.
    /// Set by `assign_front`; kept on its span by `reanchor_fronts`.
    entity_id front = null_entity;

    /// BL-1504 (MILITARY.md § Defend province): the province this unit is ordered to
    /// defend, or 0xFFFFFFFF (`no_province`, corp_command.hpp: 0 is a real id). Set by
    /// `defend_province`, and by the start order on a major's capital province. It
    /// excludes a front: the verb clears `front`, and `assign_front` clears this.
    uint32_t  defend_province = 0xFFFFFFFFu;
    /// BL-1504: the tile it returns to with no hostile stack in the province.
    entity_id defend_post = null_entity;

    /// BL-1434 (unit designs): the design the unit was raised or last refitted to —
    /// a SNAPSHOT of its class's live design at that moment, not a reference to it,
    /// so a later change to the live design leaves the unit on its old kit until it
    /// refits (`unit_design_stale`). Its combat stats read it (`unit_land_stats`).
    /// Base kit for every unit that predates designs. Saved (world_save_version 64)
    /// and hashed only when not base.
    unit_design kit{};

    /// BL-1434: the design a refit brings the unit to, set with `refit_type` by
    /// `refit_unit` (the live design when the refit was ordered, its kit paid for
    /// then) and taken into `kit` when the refit completes. Base when not refitting.
    unit_design refit_kit{};

    // BL-1452 (carried supplies; MILITARY.md § Carried supplies, Ben 2026-10-29): the
    // three stocks a unit carries, each per-mille of full, and the starvation carry.
    // Full at hire (these defaults), drained and refilled once a day by
    // `run_carried_supplies_day` (carried_supplies.hpp), read by the land round
    // through `carried_attack_permille` / `carried_combat_permille`. Saved
    // (world_save_version 66, only off full) and hashed only off full.

    /// Carried food, per-mille. Below 1000 the unit is hungry; at 0 it starves.
    int32_t   food_permille = 1000;

    /// Carried ammunition, per-mille. Scales every combat stat, floored at 20%.
    int32_t   ammo_permille = 1000;

    /// Carried equipment (the kit fit to use), per-mille. Scales every combat stat.
    int32_t   equipment_permille = 1000;

    /// The starvation remainder: establishment-days owed toward the next man lost,
    /// in [0, k_starvation_days). A starving unit loses establishment / 180 men a day
    /// with this integer carry, so the whole establishment goes in exactly 180 days.
    int32_t   starvation_carry = 0;

    /// Each stock's sub-per-mille remainder, in [0, k_supply_remainder_unit) millionths
    /// of full (carried_supplies.hpp): the delivery's fraction carried day to day, so a
    /// cover at break-even neither drifts up nor down. 0 at full.
    int32_t   food_remainder = 0;
    int32_t   ammo_remainder = 0;
    int32_t   equipment_remainder = 0;

    /// THE ROAD SHARE (Ben, 2026-10-29; MILITARY.md § Carried supplies): the
    /// Logistic Point share, per-mille, the unit's supply request was granted at its
    /// tile this quarter (`lp_tick::supply_share`, written by the quarterly garrison
    /// upkeep). It — not `supply_factor_permille`, which an unpaid wage or an unmet
    /// goods draw also lowers — is the road half of the share that resupplies the stocks;
    /// the bought share below is the other, and the lower of the two refills (BL-1678).
    int32_t   lp_share_permille = 1000;

    // BL-1678 (stocks are bought; MILITARY.md § Carried supplies, Ben 2026-11-19): the
    // FUEL stock and each stock's BOUGHT share. Saved (world_save_version 97, the unit
    // stocks section, only off these defaults) and hashed only off them.

    /// Carried fuel, per-mille. Only a class its roster row gates on energy carries it
    /// (`unit_carries_fuel`); every other unit holds 1000 and never moves it. Scales every
    /// combat stat as ammunition does; at 0 the unit may not march.
    int32_t   fuel_permille = 1000;
    int32_t   fuel_remainder = 0;

    /// The share of last month's purchase for each stock that the shelf met, per-mille
    /// (`run_unit_upkeep`). A stock refills at the LOWER of this and the road share.
    int32_t   food_bought_permille = 1000;
    int32_t   ammo_bought_permille = 1000;
    int32_t   equipment_bought_permille = 1000;
    int32_t   fuel_bought_permille = 1000;

    /// ON ACCOUNT: what each stock was delivered since the last purchase BEYOND its camp
    /// drain, in thousandths of a per-mille (negative when it was delivered less). The
    /// monthly purchase bills a month's camp drain plus this, then zeroes it - so a fight,
    /// a march or a refill is paid for in the month after it is delivered, and a quiet unit
    /// at full stock never moves it.
    int32_t   food_owed = 0;
    int32_t   ammo_owed = 0;
    int32_t   equipment_owed = 0;
    int32_t   fuel_owed = 0;

    /// BL-1531 (MILITARY.md § Sea, landings): THE SURF. The transport a unit is landing from,
    /// while it fights for the shore from the water beside it; null otherwise, which is every
    /// unit that is not in a contested landing. Saved (the v81 section) and hashed only when set.
    entity_id landing_ship = null_entity;

    /// BL-1737 (MILITARY.md § Army groups, Ben 2026-11-22): the army group this unit sits in,
    /// a key of `world::army_groups`, or null for none. One group at most. Set only by
    /// `set_army_group` (army_groups.hpp). Saved (the v101 section) and hashed only when set.
    entity_id army_group = null_entity;

    /// BL-1748 (MILITARY.md § The unit model, Ben 2026-11-25): true when `count` and
    /// `establishment` are in the CLASS'S ELEMENTS (a rifle unit 1000 men, a tank unit 50
    /// tanks) - every unit a muster, an opening force or a garrison raises. False (the
    /// default, a fixture, a unit from a stream before v102): they are REFERENCE men, as
    /// every land unit's were before the class sizes. Either way the unit costs and fights
    /// in reference men (`unit_reference_men_milli`). Saved (the v102 section) and hashed
    /// only when set.
    bool class_sized = false;

    /// CONSCRIPTS (Ben, 2026-12-29; MILITARY.md § Conscripts): 0 is a regular unit; above it the
    /// unit was conscripted for a war, and its combat stats are this many thousandths of a
    /// regular's (`conscript_quality_permille`, raised by research). At peace it goes home: a player's
    /// when it is disbanded, a rival's at once.
    int32_t conscript_permille = 0;

    /// BL-1749 (MILITARY.md § Battles, "Sub-units"): the unit's sub-units in line order,
    /// or EMPTY for a unit that has never fought - read as its class's count, levelled
    /// (`reconcile_sub_units`). Held in step with `count` and `readiness_permille` by the
    /// battle, levelled out of contact. Saved (the v103 section) and hashed only when held.
    std::vector<sub_unit_state> sub_units;
};

/// BL-1737 (MILITARY.md § Army groups): a named, lasting set of one nation's land units.
/// Its members are not stored here: they are the units whose `army_group` names it, so a
/// unit that dies leaves its group with nothing to update. A group no unit names is
/// removed by `prune_army_groups`. Named by its ordinal: 1st Army, 2nd Army, ...
struct army_group_component
{
    entity_id owner   = null_entity; ///< The nation whose units it holds (the seat's alone).
    uint32_t  ordinal = 0;           ///< 1-based; unique per owner; the lowest free at forming.
};

/// True when a unit's carried supplies are all full with nothing carried and its road
/// share is whole — the state the save and the hash leave out (BL-1452).
inline bool unit_supplies_full(const unit_component& u)
{
    return u.food_permille == 1000 && u.ammo_permille == 1000 && u.equipment_permille == 1000
        && u.starvation_carry == 0 && u.food_remainder == 0 && u.ammo_remainder == 0
        && u.equipment_remainder == 0 && u.lp_share_permille == 1000;
}

/// BL-1678: true when the fuel stock and the four bought shares sit at their defaults —
/// the state the v100 unit stocks section and the hash leave out.
inline bool unit_stocks_bought_default(const unit_component& u)
{
    return u.fuel_permille == 1000 && u.fuel_remainder == 0 && u.food_bought_permille == 1000
        && u.ammo_bought_permille == 1000 && u.equipment_bought_permille == 1000
        && u.fuel_bought_permille == 1000 && u.food_owed == 0 && u.ammo_owed == 0
        && u.equipment_owed == 0 && u.fuel_owed == 0;
}

/// `unit_component::refit_type`'s "not refitting" sentinel. Never a roster index.
inline constexpr uint16_t k_no_refit = 0xFFFFu;

/// Is @p u refitting to a newer type?
inline bool unit_refitting(const unit_component& u)
{
    return u.refit_type != k_no_refit;
}

/// A hire waiting to become a unit (BL-1435, muster queue; MILITARY.md § The
/// muster interface — "raising takes time", Ben 2026-10-27). `hire_unit` pays and
/// queues one at the base; each day of the walk takes a day off it (BL-1704), and at
/// zero it becomes a unit standing on the base's tile.
struct muster_order
{
    uint32_t  id             = 0;           ///< Issue order; unique, ascending.
    entity_id base           = null_entity; ///< The military_base it musters at.
    entity_id owner          = null_entity; ///< The nation raising it.
    uint16_t  unit_type      = 0;           ///< Roster row index, as unit_component::type.
    int32_t   days_total     = 0;           ///< The muster's length, for the queue's progress bar.
    int32_t   days_remaining = 0;           ///< Days left; <= 0 completes on the next tick.
    /// BL-1434: the class's live design when the hire was paid — its kit was bought
    /// then — which the unit records when the muster completes. Saved (v64) only
    /// when not base.
    unit_design kit{};
};

// ---------------------------------------------------------------------------
// BL-1449 — air wings (MILITARY.md § Air, Ben 2026-10-28)
// ---------------------------------------------------------------------------
// A wing is BASED at an airbase and ASSIGNED to provinces with a mission; it never
// stands on a tile. So it is NOT a unit_component and lives in its own container
// (`world::wings`): no land path — march, battle contact, tile blocking, fronts,
// upkeep, the blackboard's unit section — can mistake it for a ground unit, because
// none of them can see it. air_combat.hpp owns everything a wing does.

/// The six air classes. APPEND-ONLY: a wing's roster row names one.
enum class air_class : uint8_t
{
    fighter    = 0, ///< Air superiority. Air attack only.
    multirole  = 1, ///< Tactical bombing; superiority at a discount.
    bomber     = 2, ///< Strategic bombing. Long range, costly; dies to dense air defence.
    helicopter = 3, ///< Tactical bombing. Short range, cheap; strong hard attack.
    drone      = 4, ///< Tactical bombing, recon. Cheap; no pilot, so no morale.
    recon      = 5, ///< Recon / AWACS. No attack; raises its side's hits and spots.
};
inline constexpr int air_class_count = 6;

/// A wing's mission. APPEND-ONLY (saved, and carried in `corp_command::order`).
enum class air_mission : uint8_t
{
    none        = 0, ///< Unassigned: on the ground at its airbase.
    superiority = 1, ///< Fight hostile aircraft over the provinces.
    tactical    = 2, ///< Bomb hostile units, units in battle first.
    strategic   = 3, ///< Bomb hostile buildings' condition.
    recon       = 4, ///< Raise its side's hits and spot hostile units.
};
inline constexpr int air_mission_count = 5;

/// The most provinces one assignment may name (the verb's fixed-size field).
inline constexpr std::size_t k_air_mission_provinces_max = 8;

/// A wing's HP is held in parts per million of its full HP, so damage on any
/// class's HP scale lands without rounding to nothing.
inline constexpr int32_t k_wing_hp_full = 1000000;

struct air_wing
{
    entity_id owner   = null_entity; ///< The nation that flies it.
    entity_id airbase = null_entity; ///< Its base: the ORPHAN KEY, as a unit's muster_base.
    uint16_t  type    = 0;           ///< Air roster row (air_combat.hpp `air_roster_table`).
    int32_t   hp_ppm  = k_wing_hp_full; ///< HP, ppm of full. At 0 the wing is lost.
    int32_t   morale_permille        = 1000; ///< Scales its attack. A drone's stays 1000.
    int32_t   supply_factor_permille = 1000; ///< Steered by its upkeep draw, as a unit's.
    int32_t   muster_days = 0;       ///< Days left raising it; it flies nothing until 0.
    unit_design kit{};               ///< The air design it was raised to (airframe/armament/avionics).
    air_mission mission = air_mission::none;
    std::vector<uint32_t> provinces; ///< Assigned provinces, ascending, <= k_air_mission_provinces_max.
};

// ---------------------------------------------------------------------------
// BL-1430 — ships (MILITARY.md § Sea, Ben 2026-11-05)
// ---------------------------------------------------------------------------
// A ship stands on a water tile and sails, so it has a position a wing does not; but it
// is NOT a unit_component and lives in its own container (`world::ships`) for the reason
// a wing does: no land pass can see it. sea_combat.hpp owns everything a ship does.

/// The four ship classes. APPEND-ONLY: a ship's roster row names one.
enum class ship_class : uint8_t
{
    submarine = 0, ///< Raids. High stealth; hits capital ships and transports.
    destroyer = 1, ///< High detection; the class that hits submarines.
    capital   = 2, ///< The heaviest attack and HP; cannot hit a submarine.
    transport = 3, ///< No attack and no mission; carries land units.
};
inline constexpr int ship_class_count = 4;

/// A ship's mission. APPEND-ONLY (saved, and carried in `corp_command::order`).
enum class sea_mission : uint8_t
{
    none     = 0, ///< Unassigned: lies at its home port.
    patrol   = 1, ///< Raises its side's detection in the zone; engages what it finds.
    escort   = 2, ///< Covers its nation's sea legs through the zone.
    raid     = 3, ///< Takes hostile sea legs through the zone.
    blockade = 4, ///< Holds the water at a hostile port's mouth.
};
inline constexpr int sea_mission_count = 5;

/// The most provinces one assignment may name (the verb's fixed-size field).
inline constexpr std::size_t k_sea_mission_provinces_max = 8;

/// A ship's HP is held in parts per million of its full HP, as a wing's is.
inline constexpr int32_t k_ship_hp_full = 1000000;

struct sea_ship
{
    entity_id owner     = null_entity; ///< The nation that sails it.
    entity_id home_port = null_entity; ///< Its port: raised at, supplied and refit at.
    entity_id tile      = null_entity; ///< The water tile it stands on.
    uint16_t  type      = 0;           ///< Sea roster row (sea_combat.hpp `ship_roster_table`).
    int32_t   hp_ppm    = k_ship_hp_full; ///< HP, ppm of full. At 0 the ship is sunk.
    int32_t   morale_permille        = 1000; ///< Scales its attack.
    int32_t   supply_factor_permille = 1000; ///< Steered by its upkeep draw, as a unit's.
    int32_t   muster_days = 0;         ///< Days left raising it; it does nothing until 0.
    bool      refitting = false;       ///< Those days are a refit's: a fielded ship, not a hire.
    int32_t   sail_bank_permille = 0;  ///< Part of a tile sailed, per-mille of a day.
    bool      returning = false;       ///< Broken off: making for home until mended.
    unit_design kit{};                 ///< The design it was raised to (hull/armament/sensors).
    sea_mission mission = sea_mission::none;
    std::vector<uint32_t>  provinces;  ///< The zone, ascending, <= k_sea_mission_provinces_max.
    std::vector<entity_id> route;      ///< Water tiles still to sail, next first.
    /// BL-1531: the coast tile a transport is ordered to land on, or null.
    entity_id landing_tile = null_entity;
    /// BL-1531: days of the landing still to run, once it lies off that coast.
    int32_t   landing_days = 0;
    /// BL-1531: the land units aboard, ascending id. They are OUT of `world::units` while here,
    /// for the reason a ship is not a unit: no land pass walks them, so none can march, fight,
    /// feed or starve one. They go down with the ship.
    std::vector<std::pair<entity_id, unit_component>> aboard;
};

/// BL-1427 (fronts; MILITARY.md § Fronts): a front's order. Hold is the default and
/// is never stored; push is open only toward a neighbour the nation is hostile to.
enum class front_order : uint8_t
{
    hold = 0,
    push = 1,
};

/// One stored front order: the nation, the front's key (fronts.hpp), the order.
struct front_order_entry
{
    entity_id   nation = null_entity;
    entity_id   key    = null_entity;
    front_order order  = front_order::hold;
};

/// The count a unit is raised to: `establishment`, or the current count where
/// none was recorded.
inline int unit_establishment(const unit_component& u)
{
    return u.establishment > 0 ? u.establishment : u.count;
}

// ---------------------------------------------------------------------------
// Convoy component
// ---------------------------------------------------------------------------

/// A goods convoy in transit between two markets. Created at dispatch, retired on
/// arrival. Progress advances per Tick via advance_convoys (supply_system.hpp).
/// Cargo is committed from the source pool at dispatch; destination is credited on
/// arrival. See docs/development/BACKLOG.md § BL-039 and supply_system.hpp.
enum class convoy_mode : uint8_t { land = 0, sea = 1, air = 2, space = 3 };

struct convoy_component
{
    entity_id   source_market  = null_entity; ///< Market the cargo was dispatched from.
    entity_id   dest_market    = null_entity; ///< Market the cargo is bound for.
    convoy_mode mode           = convoy_mode::land;
    resource_type cargo_resource = resource_type::iron_ore;
    float       cargo_qty      = 0.0f;
    float       progress       = 0.0f; ///< 0.0 (just dispatched) → 1.0 (arrived).
    float       speed          = 0.0f; ///< Progress increment per Tick (1/distance in ticks).
    entity_id   corp           = null_entity; ///< Dispatching corporation.
    bool        arrived        = false; ///< Set true when progress >= 1.0; retirement pending.

    // --- BL-452: the layer becomes reachable by command (2026-08-17) ---

    /// Stable handle, allocated at dispatch from `world::allocate_convoy_id`.
    /// A convoy is a **transient** subject — it exists for a handful of ticks
    /// and is then erased — but `hold_convoy` has to name one, and naming it by
    /// vector index would let one convoy's arrival re-point a command already
    /// composed against another. Same "stable across erase, never reused"
    /// contract as a procurement id (world.hpp § next_procurement_id), and carried in
    /// `corp_command::order` for the same reason: it is a handle, not an entity.
    uint32_t    id             = 0;
    /// True while the convoy is **held** — `advance_convoys` skips it, so it
    /// stops making progress and simply waits on its lane. Deliberately NOT a
    /// cancel: the cargo left the source pool at dispatch, so a cancel would
    /// have to invent a return leg or mint the goods back. Toggled by the
    /// `hold_convoy` verb; a held convoy costs nothing further (the haul is paid
    /// once, at dispatch) and resumes exactly where it stopped.
    bool        held           = false;
    /// Credits the dispatch actually charged for this haul — recorded so the
    /// Convoys tab can report what the cargo in flight has already cost, which
    /// is otherwise unrecoverable once the balance has moved on.
    float       cost_paid      = 0.0f;

    // --- BL-1195: the lane follows the legs the cargo travels (SUPPLY.md) ---

    /// The intra-body route's waypoints, recorded at dispatch so every reader
    /// (`convoy_route_tiles`: the drawn head, the vision beam, interdiction and
    /// capture) walks the route the haul was priced on rather than the direct
    /// centre-to-centre path. `origin_tile` is the tile the cargo left from (the
    /// dispatch's `convoy_origin_tile`, or a market export's centre); `port_a` /
    /// `port_b` are the loading and unloading Ports of a land -> sea -> land
    /// route, both `null_entity` for a single overland leg. All three are
    /// `null_entity` on a space lane and on a convoy built outside the dispatch
    /// seam, which then falls back to the source market's centre and the
    /// overland-or-direct path.
    entity_id   origin_tile    = null_entity;
    entity_id   port_a         = null_entity;
    entity_id   port_b         = null_entity;
    /// BL-1255: the boarding and alighting railway STATIONS (their tiles) of a
    /// road -> rail -> road route; both null otherwise. Fixed at dispatch like the
    /// Ports. SERIALISED in the v49 rail trailing section (world_save.cpp).
    entity_id   station_a      = null_entity;
    entity_id   station_b      = null_entity;

    /// BL-1195: TRANSIENT, never serialised. The progress the convoy stood at before
    /// this tick's `advance_convoys`, so interdiction sweeps every tile the cargo
    /// crossed this tick rather than only the tile it stops on. Set by
    /// `advance_convoys`, consumed and reset to -1 by `intercept_convoys` in the same
    /// tick; -1 means "did not move this tick: check the head only" (a loaded save,
    /// a hand-built convoy).
    float       progress_before = -1.0f;

    /// BL-1505: the tile the cargo stood on at the end of the last tick, kept only while its
    /// owner is at war and null otherwise: a front moves the lane, not the cargo, so this is
    /// how `advance_convoys` knows where the cargo is when the lane under it re-solves.
    /// SERIALISED in the v79 trailing section (world_save.cpp).
    entity_id   lane_head = null_entity;
};

// ---------------------------------------------------------------------------
// Trade route (BL-088)
// ---------------------------------------------------------------------------

/// A persistent body-pair trade lane that a corporation's commerce has actually
/// run. Unlike convoy_component (transient — created at dispatch, erased on
/// arrival), a trade_route is **never erased**: it accumulates and carries a
/// last-traffic stamp so a reader can age it to 'stale' without any deletion
/// logic. Keyed on the *unordered* (body_a, body_b) pair plus the dispatching
/// corp. Upserted in credit_arrived_convoys when a convoy completes a lane
/// between two distinct bodies. Consumed by the commercial-sphere fog (BL-089),
/// which reads the player's routes to light the Solar canvas.
/// See docs/economy/SUPPLY.md and supply_system.hpp.
struct trade_route
{
    entity_id body_a       = null_entity; ///< One endpoint body (unordered relative to body_b).
    entity_id body_b       = null_entity; ///< The other endpoint body.
    entity_id corp         = null_entity; ///< Dispatching corporation (the fog reads the player's).
    int       last_tick    = 0;           ///< Day (sim day tick) a convoy last COMPLETED this lane; drives stale-aging.
    int       convoy_count = 0;           ///< Cumulative completions on this lane (telemetry / future volume model).
};

// ---------------------------------------------------------------------------
// Corporation enumerations
// ---------------------------------------------------------------------------

/// Primary industrial focus of a corporation. Semantically distinct from the
/// nation-level economic_focus even though the values mirror it — they model
/// different concepts (corporate strategy vs. national economic policy) and
/// are intentionally kept as separate types so they can diverge independently.
enum class industrial_focus : uint8_t
{
    extraction  = 0, ///< Raw-material producers; prefer resource-rich land tiles.
    processing  = 1, ///< Refiners and converters; prefer proximity to extraction clusters.
    trade       = 2, ///< Logistics and market operators; prefer port-adjacent tiles.
};

// BL-1407: `ownership_class` (Pass 2b, BL-631) retired with the firm; its pure
// derivation lives on, generation-only, in corporation_generation.hpp, where it
// still steers the legacy roster's focus reroll (so no RNG stream moves).

// ---------------------------------------------------------------------------
// The quarterly return (BL-626)
// ---------------------------------------------------------------------------

/// One NATION's filed balance sheet for one economy tick (BL-1407: re-subjected
/// from the retired corporation, FINANCE.md § The monthly return). An economy
/// tick IS one month (`k_econ_ticks_per_year` == 12), so the ledger's cadence is the
/// money loop's own; `apply_budget`'s state pass files one of these per nation at
/// the end of every tick, into `nation_component::returns`. Authority: docs/economy/FINANCE.md § The monthly return.
///
/// **It is a RETAIN, not a second computation.** Every flow here already exists
/// in `corp_budget` and is copied across unchanged; `net` is the movement the
/// loop actually applied to `nation_component::treasury` this tick, read off
/// the balance itself rather than re-derived from the flows. That is the property
/// that makes the record incapable of disagreeing with the loop that wrote it:
/// summing a corp's filed `net` over a run telescopes back to its balance delta
/// exactly, because each term IS a difference of two consecutive balances.
/// (`corp_budget::net()` is the same quantity to within float grouping — the
/// budget loop accumulates its delta interleaved and deliberately does not
/// re-group, so a re-grouped sum can differ by a ULP and would not telescope.)
///
/// `holdings` and `book_value` are the two STOCK figures that make the row a
/// balance sheet rather than an income statement alone. `book_value` is the sum
/// of the recipe registry's flat `build_cost` over the corp's holdings — which is
/// HISTORICAL COST, and deliberately NOT what the build press charges. The press
/// adds a materials term valued at the CURRENT MARKET PRICE
/// (`construction.cpp`'s `econ.build_cost + material_cost`); folding that in
/// would make this row mark-to-market, moving a firm's book value every quarter
/// with commodity prices it does not own and swinging the acquisition price with
/// it. A book value that moves on its own is not a book value.
/// Authority: `docs/economy/FINANCE.md` § The monthly return.
///
/// Nothing here is estimated, and nothing here is read during the tick that
/// writes it: the record is a pure downstream observation of the money loop and
/// cannot feed back into it.
struct quarterly_return
{
    // The seven flows, copied from `corp_budget` (economy_system.hpp).
    float income      = 0.0f;
    float expenditure = 0.0f;
    float maintenance = 0.0f;
    float wages       = 0.0f;
    float interest    = 0.0f;
    float levies      = 0.0f;
    float upkeep      = 0.0f;

    /// BL-1206 (seat clean slate): credits REFUNDED to the firm since its last
    /// return — the credits of cancelled construction, the seat's clean slate among
    /// them, credited at the cancellation and booked on the next return (FINANCE.md § The monthly return).
    /// A credit, so `net` = income − expenditure − maintenance − wages − interest
    /// − levies − upkeep + refunds. Zero on every other row. world_save_version 37.
    float refunds     = 0.0f;

    /// BL-1335 (NATIONS.md § Taxes and Discontent): the tax this firm paid its
    /// home nation this quarter, taken inside apply_budget before the return is
    /// filed, so `net` = income − expenditure − maintenance − wages − interest
    /// − levies − upkeep − taxes + refunds and the returns still telescope.
    /// SERIALISED in the v52 trailing tax section (only firms that ever paid).
    float taxes       = 0.0f;

    /// BL-1539 (Ben, 2026-11-05: research counts inside net; FINANCE.md § The monthly
    /// return): the credits the nation's research line spent since its last return. A
    /// debit, paid in the nation step AFTER the return is written and booked on the
    /// next one, as a refund is, so `net` = the flows - research + refunds. Other debits
    /// land outside it (FINANCE.md § What a return does not carry), so a nation can lose
    /// treasury at a positive `net`. `upkeep` above is booked the same way
    /// (garrison pay and space upkeep, also nation-step debits). SERIALISED in the v80 section.
    float research    = 0.0f;

    /// No meaning: holds the record padding-free at 64, since its bytes are hashed raw
    /// and implicit padding is unspecified. Always zero, and never saved.
    float reserved_   = 0.0f;

    /// Closing `nation_component::treasury` (BL-1407; the field keeps its name).
    float balance = 0.0f;

    /// `nation_component::state_assets.size()` — the building count.
    uint32_t holdings = 0;

    /// Sum of `recipe_registry::build_credits_for` over the holdings (the building's own authored credits).
    float book_value = 0.0f;

    /// The exact balance delta this tick — closing balance less opening balance,
    /// taken in DOUBLE (BL-1337). A float could not carry it: when a balance
    /// crosses zero the difference of two floats can need more significand than
    /// a float has (17.797 → −1.704 is a −19.50 delta at −1.70's precision), and
    /// a rounded `net` both misstates the quarter and fails to replay onto the
    /// balance the loop wrote. The difference of two floats is exact in double
    /// whenever their exponents are within 29 of each other, so this IS the
    /// movement. Declared LAST so the record has no padding (sizeof 64, asserted
    /// below — the record's bytes are hashed raw by a harness). SERIALISED as the
    /// record's f32 slot plus the v54 trailing exact-net section.
    double net = 0.0;
};
static_assert(sizeof(quarterly_return) == 64,
              "quarterly_return must stay padding-free: its bytes are compared raw");

/// Rolling retention of `nation_component::returns`: ten years at four
/// economy ticks to the year (Ben, 2026-08-26). Bounded by construction, and
/// that is the point — the record is world state and crosses the serialisation
/// seam, so it must not grow with campaign length. Oldest dropped first.
inline constexpr std::size_t k_quarterly_return_retention = 120; ///< Months: ten years, the 40 quarters (BL-1642).

// BL-1407: `corporation_component` — and with it the whole-firm acquisition's
// trailing window — is DELETED (Ben, 2026-10-23: no corporation and no company;
// every building is its ground nation's, NATIONS.md § What a nation owns). The
// quarterly return above is the NATION's now (`nation_component::returns`).

/// BL-1407 — A CHARTER'S GENERATION RECORD (CORPORATION_GENERATION.md § Design
/// principles: "A charter is the unit the budget buys ... It owns nothing and
/// outlives its placement only as a record"). The charter walk, the landscape
/// search and the major reconciliation reason over charters — which centre's
/// budget bought which buildings, of what focus, with what capital — and this is
/// where that reasoning keeps its bookkeeping. IT OWNS NOTHING: every building a
/// charter places is its ground nation's from the moment it is chartered
/// (`nation_component::state_assets`, NATIONS.md § What a nation owns); `assets`
/// here is only the charter's own index of the buildings it placed. GENERATION-
/// TRANSIENT: held in `world::gen_charters`, never saved, never hashed, and closed
/// (its capital credited to its home treasury, the record dropped) by
/// `close_charters` at the finish, before the settle.
struct charter_holding
{
    std::string      name;                 ///< The charter's generated name (reports only).
    entity_id        home_nation = null_entity; ///< The nation whose centre's budget bought it.
    industrial_focus focus       = ::industrial_focus::extraction;
    float            starting_capital = 0.0f; ///< Pass 4's draw (kept so no RNG stream moves).
    float            balance          = 0.0f; ///< Its capital, credited to its home treasury at the close.
    /// The generation's PROVISIONAL seat (BL-1407): `world::player_entity` names
    /// its home nation; the Begin seat re-points the nation and never reads this.
    bool             is_player     = false;
    /// A background charter (the walk's gap filler) rather than a specialist —
    /// a specialist is what makes its home nation a major (`mark_majors_from_champions`).
    bool             is_background = false;
    /// The buildings this charter placed and that still stand — an INDEX, never
    /// ownership (the ground nation owns each one).
    std::vector<entity_id> assets;
    /// The charter's anchor building (the old HQ), read only by generation: the
    /// muster base is laid beside it and the opening stock reads its market.
    entity_id        hq_building     = null_entity;
    float            influence_range = 0.0f;
    int32_t          founded_year    = 0;
    int32_t          origin_region   = -1;
};

/// BL-428: how far down the production graph a PRODUCED-EVER set has reached —
/// the deepest good in it. 0 for an empty set (the raws and nothing beyond).
/// BL-1407: the per-corporation `produced_ever` retired with the type; the
/// computation survives over any such set, exercised by `chain_depth.cpp`,
/// because `depth_of` is a load-bearing dominance axis in that harness's R2 row.
/// NO LONGER A GATE (BL-692, 2026-08-29).
///
/// Unreachable goods (`depth_of` == -1) cannot raise it.
///
/// @param produced_ever  One flag per resource: has it ever been produced.
/// @param reg            Loaded registry, read for `depth_of` under the campaign's band.
/// @return               The reached depth (>= 0).
template <typename Registry>
int reached_depth(const std::array<bool, resource_count>& produced_ever, const Registry& reg)
{
    int best = 0;
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        if (!produced_ever[r])
            continue;
        const int d = reg.depth_of(static_cast<resource_type>(r));
        if (d > best)
            best = d;
    }
    return best;
}

// ---------------------------------------------------------------------------
// Nation enumerations
// ---------------------------------------------------------------------------

/// Broad political orientation of a nation. Seeds the starting sentiment graph
/// and the tone of diplomatic interactions between nations.
enum class ideology : uint8_t
{
    authoritarian = 0, ///< Centralised state authority; hostile to mercantile/technocratic neighbours.
    technocratic  = 1, ///< Governance by technical expertise; cooperative with innovation-focused peers.
    mercantile    = 2, ///< Trade-first policy; favours open markets and corporation access.
    isolationist  = 3, ///< Minimises external interaction; low base sentiment toward all neighbours.
};

/// Military and territorial posture of a nation at campaign start.
enum class expansionism : uint8_t
{
    passive    = 0, ///< Defensive; does not initiate border pressure.
    moderate   = 1, ///< Opportunistic; will contest resources near existing borders.
    aggressive = 2, ///< Proactively pressures neighbours and contests unclaimed zones.
};

/// Dominant economic activity of a nation; biases infrastructure investment
/// and the resource demands it places on corporations operating within it.
enum class economic_focus : uint8_t
{
    extraction  = 0, ///< Raw-material economy; values ore and agricultural output.
    processing  = 1, ///< Industrial economy; demands refined goods and energy inputs.
    trade       = 2, ///< Commercial economy; prioritises port capacity and market access.
};

// ---------------------------------------------------------------------------
// Nation component
// ---------------------------------------------------------------------------

/// BL-1885: `nation_component::qualification_score`'s "not yet seeded" value.
inline constexpr float k_qualification_score_unseeded = -1.0f;

/// BL-1885 (qualification ladder; POPULATION.md § Qualification): the three
/// qualified tiers above ordinary labour, in ascending depth. A head at tier t
/// draws `t + 1` from its nation's score a month.
enum class qualification_tier : std::uint8_t
{
    technical = 0,
    advanced  = 1,
    expert    = 2,
};
inline constexpr int k_qualification_tier_count = 3;

/// BL-1885: what one head at @p t draws from the score each month (1, 2, 3).
inline constexpr float qualification_tier_weight(int t) { return static_cast<float>(t + 1); }

/// All persistent data describing a single nation at campaign start. Nations
/// take no autonomous actions in the prototype; every field except `treasury`
/// is generation output (the treasury is live state, credited each tick by the
/// levy transfer — BL-480). See docs/generation/NATION_GENERATION.md and
/// docs/development/backlog.json for the deferred behaviour design.
struct nation_component
{
    /// Generated name produced by Pass 5 of the nation generation pipeline.
    std::string name;

    /// Ordered list of tile entity IDs controlled by this nation.
    /// Populated by Pass 2 (territory expansion) and stable thereafter.
    std::vector<entity_id> tiles;

    /// Summed resource deposit profile across all owned tiles, indexed by
    /// static_cast<std::size_t>(resource_type). Computed in Pass 3.
    /// A value of 0.0 means the resource is absent from the nation's territory.
    std::array<float, resource_count> resource_abundance{};

    /// Political orientation; drawn from seeded RNG in Pass 4.
    /// Named `politics` (not `ideology`) so the field does not shadow its enum
    /// type — a field whose name matches its type is ill-formed under GCC
    /// (-Wchanges-meaning) and breaks the Linux build. Mirrors the
    /// tile_component convention (terrain_substrate substrate).
    ideology       politics = ::ideology::mercantile;

    /// Military / territorial posture; drawn from seeded RNG in Pass 4.
    expansionism   posture  = ::expansionism::passive;

    /// Dominant economic activity; drawn from seeded RNG in Pass 4.
    economic_focus focus    = ::economic_focus::extraction;

    /// BL-480: the nation's credit account. A law's levy is a TRANSFER — the
    /// payer's debit lands here in the same tick, same float, so the sum is
    /// conserved (asserted by tools/verify/law_author_harness.cpp; the BL-392
    /// class of silent money destruction is gone from this flow). Written only
    /// by `apply_budget`'s levy pass and by the D4 import tariff, which credits
    /// here exactly what the buying corporation is debited — also a transfer,
    /// never a mint. Zero at generation; nothing spends it yet, and a treasury
    /// that started full would be a balance change smuggled in as a field. The
    /// spend side is future nation-grain work under the 2026-08-18 grant.
    /// SERIALISED since BL-107, 2026-08-22 (world_save.cpp's nation record,
    /// `w_nation` / `r_nation`, carries it). Whether `state_hash`
    /// folds it is world.cpp's call — Sprint N3 (T8) folds nation treasuries
    /// only when non-trivial, on the battles precedent; until that lands a
    /// treasury divergence is only detectable through the debit half on corp
    /// balances (review 2026-08-19 #3).
    float treasury = 0.0f;

    /// BL-571 (nation garrisons): the tile the nation's Pass-1 seed grew from —
    /// the same "region the realm grew out of" reading Pass 5 already uses to
    /// pick a tongue for the nation's name, restated as a tile rather than a
    /// tongue. `null_entity` for a nation with no surviving seed to point at
    /// (should not occur for a generated nation, but a hand-built harness
    /// fixture may skip Pass 1 entirely).
    ///
    /// This is the closest thing to a "capital" the world holds today —
    /// nothing else names one — and it exists so garrison seeding has a fixed
    /// point to anchor the capital garrison on: `province_of(capital_tile)` is
    /// MILITARY.md's "nation's capital province". Computed once in Pass 5
    /// (nation_generation.cpp), before the province partition even exists, so
    /// it is stored as a TILE rather than derived as a province at that point.
    ///
    /// SERIALISED (world_save.cpp's nation record) since this item, which is
    /// why `world_save_version` moves with it — a v4 stream simply predates
    /// the field and has nowhere to source it from.
    entity_id capital_tile = null_entity;

    /// BL-1460 fix round: THE CAPITAL AS GENERATION LEFT IT. Written beside
    /// `capital_tile` at every generation site that sets it, so the two are equal in
    /// every generated world; only a ceded capital (war.cpp `cede_provinces`) moves
    /// `capital_tile` away from it. Read by `nation_preference` (market_clearing.cpp)
    /// as the identity a nation's endemic cravings are hashed from, so a capital that
    /// moves at a peace does not re-roll what the nation craves. `null_entity` (a
    /// hand-built fixture) reads as `capital_tile` (`generation_capital_of`).
    /// SERIALISED in the v71 trailing section; an older stream loads it equal to
    /// `capital_tile` (exact: no stream before v69 could hold a cession).
    entity_id generation_capital_tile = null_entity;

    /// BL-613 / BL-1885 (qualification ladder; docs/economy/POPULATION.md
    /// § Qualification): the QUALIFICATION FRACTION, the share of this nation's
    /// workforce that is qualified, in [0, 1]. Nation-grain deliberately — it
    /// reads as a national development level.
    ///
    /// Seeded at generation by `derive_national_character` (settlement.cpp) from
    /// the Era −1 industrialisation-timing record. Early industrialisers open
    /// qualified, late ones raw, never-industrialised nations open at a floor.
    /// A harness fixture that skips the settlement pass keeps the honest default:
    /// no history, no qualified workers.
    ///
    /// In play it is DERIVED each month by the qualified pass (economy_system.cpp):
    /// (qualified heads employed at any tier + the spare score counted as technical
    /// heads) / the nation's workforce, at most 1 — so it equals the seed until the
    /// score moves. Read by population growth's base and road generation's
    /// percentile. SERIALISED (world_save.cpp's nation record, v13); a non-finite
    /// or out-of-[0,1] value refuses the whole stream.
    float qualification = 0.0f;

    /// BL-1885 (qualification ladder, Ben 2026-12-12; POPULATION.md § Qualification,
    /// "One national score"): the nation's QUALIFICATION SCORE, its stock of trained
    /// people in technical-worker equivalents, counted in labour units (1 = a thousand
    /// technical workers). The qualified heads its buildings employ OCCUPY it without
    /// spending it — 1 per technical head, 2 per advanced, 3 per expert (Ben,
    /// 2026-12-13). Each month 1/480 of it expires (a 40-year working life), the
    /// people replace 1/480 of `qualification_base`, and completed schooling
    /// buildings and universities add on top; never above 3 × its workforce.
    ///
    /// `k_qualification_score_unseeded` (-1) means NOT YET SEEDED: the next
    /// qualified pass seeds it to the opening score (`qualification_base`) before it
    /// expires or refills. A generated
    /// world, a hand-built fixture and a pre-v113 stream all start there, so the
    /// seed is one rule read from one place. SERIALISED in the v113 trailing
    /// section; a value that is neither the sentinel nor finite and >= 0 refuses
    /// the stream.
    float qualification_score = k_qualification_score_unseeded;

    /// BL-1885 (Ben, 2026-12-13): the nation's OPENING SCORE, labour units. Set when
    /// the score seeds — (0.05 + 0.6 × the history-seeded `qualification` fraction) ×
    /// 3 × workforce — and read every month after: the people replace 1/480 of it, so
    /// with no schooling the score holds this level. 0 until seeded. SERIALISED beside
    /// the score in the v113 section; a non-finite or negative value refuses the stream.
    float qualification_base = 0.0f;

    /// BL-1296 — THE NATION'S STATE INDUSTRY (NATIONS.md § State industry, Ben
    /// 2026-10-11/13): building entity ids this nation owns OUTRIGHT, with no
    /// corporation between them and it. The ownership authority for a state
    /// building, as `corporation_component::assets` is for a private one — a
    /// building is in exactly one corporation's `assets` or one nation's
    /// `state_assets`, never both, and owner lookups go through
    /// `building_owner_of` (world.hpp). A major's state industry; a minor's list
    /// holds only its logistics network nodes (Ben, 2026-10-22). Filled at the fold
    /// by `hand_over_state_industry`, the Logistic Point seeding and the player's own
    /// state builds; in stored (handover, then build) order, which is the order every
    /// per-owner walk visits it - the funding gate pays its network nodes first,
    /// then the rest in that order.
    /// SERIALISED in the v48 state-industry trailing section (world_save.cpp).
    std::vector<entity_id> state_assets;

    /// BL-1402 (TRADE.md § Auto and reserved trade; NATIONS.md § What a nation
    /// owns): the nation's twins of `corporation_component::trade_reserve` and
    /// `::trade_points`, for the trade buildings in `state_assets`. Read and
    /// written ONLY through `trade_reserve_of` / `trade_points_of` (trade.hpp),
    /// which pick the corporation's field or these by owner, so the two kinds of
    /// owner cannot disagree. 0 reserve = all auto (what a state port always ran).
    /// BL-1407: SERIALISED in the v56 nation-books trailing section.
    float trade_reserve = 0.0f;
    float trade_points  = 0.0f;

    /// BL-1407 — THE NATION'S QUARTERLY RETURNS (FINANCE.md § The monthly
    /// return; GLOSSARY.md § Monthly return): oldest first, at most
    /// `k_quarterly_return_retention` of them, one appended per economy tick by
    /// `apply_budget`'s state pass in ascending nation id. A pure downstream
    /// observation of the money loop. SERIALISED in the v56 nation-books section
    /// (each row's f32 slots, its taxes and its exact double `net`).
    std::vector<quarterly_return> returns;

    /// BL-1206 / BL-1407: a refund already credited to `treasury` (the seat's
    /// cancelled construction) that no return has booked yet, and the treasury it
    /// was credited ONTO; the next return books it as `refunds` and opens from
    /// `refund_opening` when nothing else moved the treasury since. SERIALISED in
    /// the v56 nation-books section.
    float refund_unbooked = 0.0f;
    float refund_opening  = 0.0f;

    /// BL-1539: the running debits the nation step took from `treasury` after the last
    /// return was written and no return has booked yet: the research line's spend and
    /// the standing upkeep: the garrison's pay and each space asset's quarterly upkeep
    /// (Ben, 2026-11-07). The next return books them as `research` and `upkeep`, inside
    /// `net`. Each is the EXACT difference of the treasury across its debit, in double,
    /// so a run's nets still telescope onto the treasury. The Balance card and the
    /// header read them between ticks: they are this quarter's. SERIALISED in the v80
    /// section.
    double research_unbooked = 0.0;
    double upkeep_unbooked   = 0.0;

    /// BL-1802 (FINANCE.md § The monthly return): the SPACE part of `upkeep_unbooked` -
    /// every space charge the nation step took since the last return: each space asset's
    /// upkeep, each space unit's upkeep, a station's life-support rations and a Fuel
    /// depot's fill. Each is ALSO in `upkeep_unbooked` (`book_space_charge`), so the
    /// return books them as `upkeep`; this split only lets the nation overview draw its
    /// Space segment exactly. Never more than `upkeep_unbooked`; zeroed with it when a
    /// return is written. SERIALISED in the v107 section (world_save.cpp).
    double space_unbooked    = 0.0;

    /// BL-1309 — how this nation's Logistic Points were shared among its state,
    /// its champion and other firms. RETIRED (BL-1405; LOGISTICS.md § Logistic
    /// Points, "One pool"; Ben, 2026-10-23): after the fold a nation's pool
    /// serves its own buildings as ONE class, so the resolver never reads this
    /// and `set_logistics_shares` is refused. The field stays, still SERIALISED
    /// in the v50 trailing section (world_save.cpp), so old saves load; nothing
    /// in play can set it.
    struct logistics_share_rule
    {
        bool set = false;
        std::array<float, 3> share{}; ///< state, champion, other; each in [0,1], summing to 1
    };
    logistics_share_rule lp_shares;

    /// BL-1335 — the nation's TAX TIER, I..V (NATIONS.md § Taxes and
    /// Discontent, Ben 2026-10-16): each quarter the nation takes the tier's
    /// rate (economy.tax) of the operating profit of every firm headquartered
    /// on its ground. Opens at the neutral tier III (`k_default_tax_tier`). Set
    /// by the player's `set_tax_tier` verb for the seat's nation, and by the
    /// nation tax scorer (nation_ai.cpp) for every other — and for the seat's
    /// too under spectate. SERIALISED in the v52 trailing section.
    int tax_tier = k_default_tax_tier;

    /// BL-1335 — DISCONTENT, in [0, 1]: the population's mood toward its taxes.
    /// Moved once a quarter by the tier's pressure; above the bite threshold
    /// every building on the nation's ground loses output (nation_tax.hpp).
    /// SERIALISED in the v52 trailing section.
    float discontent = 0.0f;

    /// BL-1404 — MAJORS ARE A SAVED FACT (NATION_GENERATION.md § The nation
    /// count is a target; GLOSSARY.md § Major nation). Set by generation where
    /// a champion is chartered (`mark_majors_from_champions`, after the charter
    /// walk), raised by `reconcile_majors`' TOO FEW branch and cleared by its
    /// TOO MANY branch (the poorest surplus major is DEMOTED and keeps its ground
    /// and buildings). `is_major_nation` reads this, never the corporations — so
    /// a major stays a major once its champion is folded away. SERIALISED in the
    /// v55 trailing section; a v54 stream derives it from the champions.
    bool is_major = false;

    /// BL-1437 (obsolete unit types; MILITARY.md § Land — the classes, Ben 2026-10-27):
    /// the roster rows whose obsolete state this nation has FLIPPED from the default
    /// (`roster_row_obsolete_by_default`: every row below the modern band starts
    /// obsolete). Ascending, no duplicates. Empty for a nation that never touched it.
    /// Saved (world_save_version 60).
    std::vector<uint16_t> roster_obsolete_flips;

    /// BL-1434 (unit designs; MILITARY.md § The kit): this nation's live designs, as
    /// the kit catalogue ids (unit_designs.hpp) of every NON-BASE item it has fitted —
    /// at most one per (class, slot). A slot with no entry holds its base kit, so the
    /// default (all base, every class) is the empty vector and is not stored.
    /// Ascending, no duplicates. Read through `design_of`; written only by
    /// `set_unit_design`. Saved (world_save_version 64) and hashed only when non-empty.
    std::vector<uint16_t> unit_design_kit;
    /// BL-1449 (MILITARY.md § Air): the live AIR designs, as `unit_design_kit` is the
    /// land ones — the air kit catalogue ids (unit_designs.hpp `air_kit_catalogue`)
    /// of every non-base item fitted, at most one per (air class, slot), ascending.
    /// Written only by `set_air_design`. Saved (world_save_version 65).
    std::vector<uint16_t> air_design_kit;
    /// BL-1527 (MILITARY.md § Sea): the ship kit catalogue ids of the NON-BASE items of
    /// this nation's live ship designs (unit_designs.hpp `ship_kit_catalogue`), ascending,
    /// at most one per (class, slot). Written only by `set_ship_design`. Saved (v81).
    std::vector<uint16_t> ship_design_kit;

    /// BL-1463 (MILITARY.md § Recruits, Ben 2026-10-30): the nation's ONE land pool and
    /// ONE air pool of recruits, in heads. Filled each quarter by its bases
    /// (`run_recruitment`, recruits.hpp) under the theatre's share of the people, spent
    /// by a hire (a unit's men, a wing's crew) and by a land unit's refill. Never
    /// negative. Saved (world_save_version 68) and hashed only when non-zero.
    int32_t land_recruits = 0;
    int32_t air_recruits  = 0;
    /// Ben, 2026-11-02 (MILITARY.md § Recruits): the ONE sea pool, filled by the nation's
    /// ports (`run_recruitment`) under its share of the people. Nothing spends it
    /// until ships are raised. Saved (world_save_version 73) and hashed only when non-zero.
    int32_t sea_recruits  = 0;

    /// BL-1562 (NATIONS.md § Elimination, Ben 2026-11-09): this nation has ENDED — a
    /// peace ceded its last land province (`eliminate_nation`, war.hpp). It keeps its id,
    /// name and history as a record, and drops out of every scorer, ledger, lens and
    /// picker; `apply_corp_command` refuses it as an actor. Never cleared. Saved
    /// (world_save_version 81; an older stream reads every nation as not ended) and
    /// hashed only when set.
    bool ended = false;
    /// BL-1585 (SPACE_ASSETS.md § Astronauts): the trained astronaut pool, a count, not
    /// people. Filled by Astronaut Training Centres (`run_astronaut_training`), spent by a
    /// crewed station launch (stations.hpp). In [0, k_astronaut_pool_max]. Saved
    /// (world_save_version 81) and hashed only when non-zero.
    int32_t astronauts    = 0;
};

/// BL-1802 (FINANCE.md § The monthly return): book a space charge the nation step just
/// took from @p nc's treasury, whose value before the debit was @p before. The EXACT
/// difference, in double, goes to `upkeep_unbooked` (so the next return books it as
/// `upkeep`, inside its net, and the nets still telescope) and to `space_unbooked` (its
/// space part, for the overview's Space segment). A credit (treasury risen) books nothing.
inline void book_space_charge(nation_component& nc, float before)
{
    const double d = static_cast<double>(before) - static_cast<double>(nc.treasury);
    if (!(d > 0.0))
        return;
    nc.upkeep_unbooked += d;
    nc.space_unbooked  += d;
}

/// BL-1460 fix round: the capital a nation's generated identity reads —
/// `generation_capital_tile`, or `capital_tile` when it was never stamped.
inline entity_id generation_capital_of(const nation_component& nc)
{
    return nc.generation_capital_tile != null_entity ? nc.generation_capital_tile : nc.capital_tile;
}

// ---------------------------------------------------------------------------
// The exchange record (BL-685)
// ---------------------------------------------------------------------------
// docs/economy/MARKETS.md § The exchange record owns the shape; this is that
// table as a struct, and the field set is a SEAM two layers build against — the
// clearing tick writes it, the Market ledger's Trades tab reads it. Do not add,
// rename or reorder a field without moving the doc with it.
//
// IT RECORDS REVENUE, NOT PROFIT, AND THAT LIMIT IS STRUCTURAL rather than an
// omission. `stockpile_component` is `quantities[]` and nothing else — there is
// no cost basis anywhere in the model, so a unit of ore in a pool does not know
// what it cost to extract or to buy, and the margin on selling it cannot be
// derived from the sale. `quantity * unit_price` is honest; a `profit` field is
// not available at this grain and must not be added here. The two routes to a
// real margin — a weighted-average cost basis carried on the pool, or answering
// margin at the building where `building_profit.hpp` already nets revenue
// against inputs, maintenance and wages — are both larger than this record, and
// neither is taken.

/// One realised exchange, appended by the clearing tick.
///
/// A row is written at each of the four points `clear_markets` actually moves
/// goods for money: auto-surplus clearing, auto-demand (processor input) fills,
/// matched order-book trades, and the buyer-of-last-resort auto-clear of
/// unmatched standing sells. `quantity * unit_price` is exactly the term the
/// same statement accrues into `corp_cash_flow`, so the record and the money
/// loop cannot drift apart.
struct exchange_record
{
    /// The econ tick it cleared on (`world::current_econ_tick`). An econ tick IS
    /// one quarter, so this is the date — a surface renders it as a qtr.
    int           tick       = 0;
    /// Which board. The Trades surface is per-market.
    entity_id     market     = null_entity;
    /// What moved.
    resource_type resource   = resource_type::iron_ore;
    /// How much left the seller's pool (or reached the buyer's).
    float         quantity   = 0.0f;
    /// The price the exchange was MADE at, never the floor or cap an order
    /// carried. An order is honoured *at* clearing, so what a seller asked and
    /// what they got are different numbers and only one of them is the trade:
    /// the two auto SALE paths transact at the resolved reference price; the
    /// auto-demand path (a shelf draw) at the POSTED price it was decided and
    /// billed at (BL-1172, `posted_price`); and a matched trade at the price its
    /// match executed on.
    float         unit_price = 0.0f;
    /// The two counterparties. Either may be a background firm — and either may
    /// be `null_entity`, which means THE MARKET ITSELF rather than "unknown":
    /// three of the four clearing paths trade against the market as buyer or
    /// seller of last resort, and that side has no corp behind it. A reader must
    /// render such a side as the market, never blank the row.
    entity_id     seller     = null_entity;
    entity_id     buyer      = null_entity;
    /// NR-1021 (Ben, 2026-10-10): one row per (market, good, side, tick) — every
    /// corporation's landings of a good on a market in a tick fold into ONE sale
    /// row, every draw into ONE purchase row (the player's own kept apart, so its
    /// history still reads "what I bought"). `side` 0 = a sale TO the market
    /// (`buyer` is the market), 1 = a purchase FROM it (`seller` is the market).
    /// `parties` counts the corporations folded in; with more than one the
    /// corporation side is `null_entity` and a reader renders "N corporations".
    /// `unit_price` is then the row's volume-weighted price.
    std::uint8_t  side       = 0;
    std::uint16_t parties    = 1;
};

/// Fixed-capacity ring of the most recent exchanges, world-wide — capped the way
/// the plot histories are, so a campaign can run indefinitely without the record
/// growing without bound. Insertion order is the deterministic clearing order
/// (see `clear_markets`), so the ring is chronological within a tick as well as
/// across ticks.
///
/// UNLIKE `corp_decision_ring`, this IS save-format state: it is world state the
/// player reads back as history, so it joins the serialisation seam rather than
/// being cleared on load.
struct exchange_record_ring
{
    /// MEASURED rather than guessed (2026-08-30). `data_creep_harness` ran 4500
    /// econ ticks of the generated world and filed 27,690 rows — **6.2 a
    /// quarter** at that world's 8 corporations — with this ring's occupancy
    /// plateauing at 8192 and never creeping past it, which is the row that
    /// asserts the cap holds under a long campaign.
    ///
    /// The shipped campaign carries **160** corporations once
    /// `generate_background_firms` has run (measured the same day). Scaling the
    /// measured rate by the corp count puts a busy quarter near 120 rows, so
    /// 8192 buys on the order of 60-70 quarters — fifteen-odd years of trade
    /// history — for ~205 KB (25 written bytes a row) on a ~17 MB snapshot.
    ///
    /// THE SCALING STEP IS AN EXTRAPOLATION, not a reading: nothing has yet run
    /// a long campaign of a 160-corp world. If the real rate lands far above
    /// 120/quarter the window shortens in proportion. Widening this is a
    /// SAVE-FORMAT change (the written row count follows it), so re-measure
    /// before moving it. `exchange_record_harness`'s E6 row prints the rate for
    /// its own small fixture and says it is a lower bound.
    static constexpr std::size_t capacity = 8192;

    std::vector<exchange_record> entries;   ///< Grows to `capacity`, then wraps.
    std::size_t                  next  = 0; ///< Slot the next row overwrites once full.
    std::size_t                  total = 0; ///< Lifetime rows pushed (telemetry).

    void push(const exchange_record& e)
    {
        if (entries.size() < capacity)
        {
            entries.push_back(e);
        }
        else
        {
            entries[next] = e;
            next = (next + 1) % capacity;
        }
        ++total;
    }

    /// Retained rows, OLDEST FIRST. `entries` is the raw ring and its vector
    /// order stops being chronological the moment the ring wraps, so a reader
    /// walking it directly reads history shuffled at the wrap point. Index 0 here
    /// is always the oldest row still held, `size() - 1` the newest.
    ///
    /// @param i Age index in [0, size()).
    const exchange_record& oldest_first(std::size_t i) const
    {
        return entries[entries.size() < capacity ? i : (next + i) % capacity];
    }

    std::size_t size() const { return entries.size(); }
};
