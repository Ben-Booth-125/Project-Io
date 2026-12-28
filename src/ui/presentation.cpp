#include "presentation.hpp"

#include "world/polity_identity.hpp" // polity_slot_offsets, polity_slot_family (BL-1087)

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <cstddef>

namespace ui {

namespace {

// BL-1089 — THE PER-WORLD TABLES. Presentation state, not world state: set
// from the saved report at Begin and on load, cleared with the world, read by
// `nation_colour` / `realm_colour`. Sorted by id so the lookup is a binary
// search, and never hashed on an id.
std::vector<std::pair<entity_id, ImU32>> g_nation_colours;
std::vector<uint32_t>                    g_realm_colours; ///< By polity id; 0 = no entry.
std::vector<std::pair<entity_id, entity_id>> g_nation_border_pairs; ///< BL-1323, for the verify hook.

constexpr ImU32 k_nation_table[palette::nation_slot_count] = {
    IM_COL32(213,  94,   0, 255), // vermillion
    IM_COL32(230, 159,   0, 255), // orange
    IM_COL32(240, 228,  66, 255), // yellow
    IM_COL32(  0, 158, 115, 255), // bluish green
    IM_COL32( 86, 180, 233, 255), // sky blue
    IM_COL32(  0, 114, 178, 255), // blue
    IM_COL32(204, 121, 167, 255), // reddish purple
    IM_COL32(150, 150, 150, 255), // neutral grey (stands in for Okabe-Ito black — pure black would vanish on the dark canvas)
    IM_COL32(140,  60,   0, 255), // vermillion, shaded
    IM_COL32(150, 210, 180, 255), // bluish green, tinted
    IM_COL32(150, 180, 220, 255), // blue, tinted
    IM_COL32(150,  80, 110, 255), // reddish purple, shaded
};

const ImU32* pinned_nation_colour(entity_id id)
{
    const auto it = std::lower_bound(g_nation_colours.begin(), g_nation_colours.end(), id,
                                     [](const std::pair<entity_id, ImU32>& e, entity_id v) {
                                         return e.first < v;
                                     });
    if (it == g_nation_colours.end() || it->first != id) return nullptr;
    return &it->second;
}

// Indexed by static_cast<std::size_t>(resource_type); order matches the enum in
// components.hpp. Identity colours are chosen to read distinctly against the
// dark canvas and from one another.
//
// Re-picked 2026-07-08 (BL-016) against the Okabe-Ito colourblind-
// safe set. The prior Iron Ore / Copper Ore rust-browns sat too close in hue to
// Agricultural Produce / Timber's crop-greens under deuteranopia/protanopia
// simulation (the same red-on-green confusion the Resource lens's deposit fill
// inherits from this table) — the ore hues are shifted toward Okabe-Ito
// vermillion/orange and the crop/foliage hues toward its bluish-green, so the two
// families separate on hue, not just on the raw values a trichromat would read.
constexpr resource_presentation resource_table[resource_count] = {
    // --- Tier 1: raw materials (Earth-sourced) ---
    { "Iron Ore",          "Fe",  IM_COL32(196, 110,  60, 255) }, // vermillion rust
    { "Coal",              "Coal",IM_COL32( 70,  72,  78, 255) }, // near-black grey
    { "Petroleum",         "Oil", IM_COL32( 96,  82, 110, 255) }, // dark violet-brown
    { "Silica",            "Si",  IM_COL32(196, 188, 150, 255) }, // pale sand
    { "Copper Ore",        "Cu",  IM_COL32(214, 140,  60, 255) }, // Okabe-Ito orange
    { "Rare Earth Ore",    "REE", IM_COL32(200, 170, 240, 255) }, // violet
    { "Agricultural Produce","Agr",IM_COL32(110, 190, 130, 255) }, // bluish-green crop
    // --- Tier 1: raw materials (space-sourced) ---
    { "Water",             "H2O", IM_COL32(120, 180, 230, 255) }, // water blue
    { "Iron-Nickel Ore",   "FeNi",IM_COL32(150, 140, 130, 255) }, // dull steel
    { "Platinum Group",    "PGM", IM_COL32(220, 224, 232, 255) }, // bright platinum
    { "Regolith",          "Reg", IM_COL32(140, 132, 120, 255) }, // grey-tan dust
    // --- Tier 1: ambient ---
    { "Stone",             "Stn", IM_COL32(150, 150, 150, 255) }, // neutral grey
    { "Timber",            "Tmb", IM_COL32( 90, 170, 120, 255) }, // bluish-green foliage
    { "Sand",              "Snd", IM_COL32(214, 196, 140, 255) }, // light sand
    { "Clay",              "Cly", IM_COL32(178, 130, 100, 255) }, // earthy clay
    { "Peat",              "Pt",  IM_COL32(110,  86,  64, 255) }, // dark peat brown
    // --- Tier 1: endemic trade goods (mercantile track) ---
    // Warmer, more saturated hues than the industrial raws, so a market strip
    // reads at a glance as "this is the cargo people get rich on".
    { "Tobacco",           "Tob", IM_COL32(176, 138,  74, 255) }, // cured leaf gold-brown
    { "Spices",            "Spc", IM_COL32(206, 106,  52, 255) }, // paprika orange-red
    { "Coffee",            "Cof", IM_COL32(120,  74,  52, 255) }, // roasted bean brown
    { "Furs",              "Fur", IM_COL32(198, 178, 152, 255) }, // pale pelt cream
    // --- Tier 2: refined goods (prototype subset) ---
    { "Steel",             "Stl", IM_COL32(150, 165, 185, 255) }, // blue-grey alloy
    { "Refined Fuel",      "Fuel",IM_COL32(210, 160,  80, 255) }, // amber fuel
    { "Food Rations",      "Food",IM_COL32(220, 180, 120, 255) }, // warm ration tan
    // --- Ancient intermediates (BL-286/BL-429). STALE COMMENT REMOVED
    // (BL-591, 2026-08-24): these three were left as explicit nulls with a
    // "still unauthored" note that predates BL-429 (2026-08-15) giving all
    // three real producers and consumers — they have been live, produced
    // goods for over a week with no display name, the exact "(unnamed
    // resource)" defect this file's own comment on Ordnance already
    // documents happening once before. Found while authoring the depth
    // readout (BL-591), which needs to NAME the good that set a corp's
    // reached depth — charcoal is the ancient chain's very first output.
    { "Charcoal",           "Chr", IM_COL32( 90,  68,  56, 255) }, // dark burnt-wood brown
    { "Iron Blooms",        "FeBl",IM_COL32(172, 122,  96, 255) }, // rough smelted rust, between Iron Ore and Steel
    { "Trade Goods",        "Trd", IM_COL32(200, 172, 112, 255) }, // modest warm gold — a luxury, not a treasure
    // --- Propellant (BL-308). Authored, unlike the eight above: a corp holds it
    // in its (corp, body) pool and the Launchpad burns it, so it reaches the
    // stockpile strips the moment a Chemical Plant runs.
    { "Propellant",        "Prop",IM_COL32(180, 220, 235, 255) }, // cryogenic pale blue
    // --- Tier 2/3: processing chain roster (BL-340). Margin widens up the
    // tiers, so hue saturates and warms from silicon through spacecraft
    // components — the value gradient reads on the strip, not just in price.
    { "Silicon",            "Si+", IM_COL32(210, 200, 170, 255) }, // pale refined sand
    { "Refined Copper",     "Cu+", IM_COL32(224, 150,  80, 255) }, // brighter Okabe-Ito orange
    { "REE Alloy",          "REE+",IM_COL32(210, 180, 245, 255) }, // brighter violet
    { "Machinery",          "Mch", IM_COL32(170, 175, 190, 255) }, // cool machined steel
    { "Alloys",             "Aly", IM_COL32(190, 160, 200, 255) }, // steel-violet blend
    { "Computers",          "Cmp", IM_COL32(130, 200, 210, 255) }, // circuit teal
    { "Spacecraft Components","S/C",IM_COL32(235, 210, 100, 255) }, // high-value gold
    // --- Habitability tranche (BL-368, 2026-08-11) — authored 2026-08-17 by
    // BL-457. These three shipped in August with no presentation row: the array
    // is declared [resource_count] but only 34 of its 37 initialisers were
    // given, so C++ value-initialised the rest to nulls and presentation_of()
    // returned "(unnamed resource)" for all three. Not a crash — the fallback
    // did its job — but a population centre's own demand basket rendered
    // nameless. Found while appending ordnance, because a positional array
    // cannot gain index 37 without filling 34-36 first.
    //
    // Cooler and paler than the industrial tier: welfare goods, not
    // high-margin products, which is the same argument that priced them
    // modestly above their inputs in world_gen.lua.
    { "Clean Water",        "H2O+",IM_COL32(165, 215, 240, 255) }, // treated, paler than raw water
    { "Consumer Goods",     "Cns", IM_COL32(205, 172, 162, 255) }, // soft domestic rose-tan
    { "Medical Supplies",   "Med", IM_COL32(212, 232, 220, 255) }, // clinical pale green-white
    // --- The military terminal good (BL-457, 2026-08-17). Oxblood: the one
    // saturated red-crimson in the table, deliberately NOT reusing the
    // orange-browns the raws occupy (iron ore, spices, copper) so a strip
    // carrying ordnance reads as carrying something else entirely. It is a
    // terminal good like spacecraft components, and the pair should be
    // distinguishable at a glance — gold for the space road, oxblood for the
    // military one.
    { "Ordnance",           "Ord", IM_COL32(178,  66,  78, 255) }, // oxblood — terminal military good
    // --- Ancient roster, slice 1 (BL-585/BL-586, 2026-08-24) — authored WITH
    // the append this time, not left null: the depth readout (BL-591) needs
    // to name whichever of these a corp reaches next.
    { "Ceramics",           "Cer", IM_COL32(188, 128,  92, 255) }, // fired terracotta, warmer than raw Clay
    { "Dressed Stone",      "DStn",IM_COL32(180, 178, 170, 255) }, // paler, worked grey against raw Stone
    { "Planks",             "Plk", IM_COL32(196, 158, 104, 255) }, // milled wood tan, against Timber's foliage green
    { "Tools",              "Tool",IM_COL32(158, 148, 128, 255) }, // worked bronze-grey, cooler than Iron Blooms
    // --- Ancient roster, slice 2 (BL-586, 2026-08-24) — Tannery/Weaver/
    // Shipwright, authored WITH the append, same discipline as slice 1. Hides
    // and fibre sit with the endemic/ambient raws in hue register (pelt cream,
    // crop green); leather/cloth/rigging warm and saturate with depth, the
    // same value-gradient argument the Tier 2/3 processing roster above uses.
    { "Hides",              "Hid", IM_COL32(168, 118,  90, 255) }, // raw pelt hide, between Furs' cream and Clay's earth
    { "Fibre",              "Fib", IM_COL32(150, 196, 108, 255) }, // pale crop green, beside Agricultural Produce
    { "Leather",            "Lthr",IM_COL32(120,  78,  52, 255) }, // tanned, darker and warmer than raw Hides
    { "Cloth",              "Cth", IM_COL32(210, 200, 160, 255) }, // woven undyed fibre, paler than raw Fibre
    { "Rigging",            "Rig", IM_COL32(176, 140,  72, 255) }, // tarred cordage gold-brown, the roster's deepest good
    // The two goods that are SERVICES rather than substances, and the only rows
    // here whose colour is not a material's. Power is BL-708's; it was left
    // unauthored and so rendered as "(unnamed resource)" through the fallback
    // below — authored here with BL-709's own row rather than left for a good
    // the player now buys every tick to keep reading as a gap.
    { "Power",              "Pwr", IM_COL32(240, 208,  80, 255) }, // live-wire yellow, no material shares it
    { "Construction Capacity", "Cap", IM_COL32(232, 148,  40, 255) }, // hazard orange — crews and plant, the sector's throughput
    // BL-1422: the kit goods by kind, in the military family beside Ordnance's oxblood.
    { "Small Arms",         "SmA", IM_COL32(150,  96,  70, 255) }, // gunmetal brown
    { "Armoured Vehicles",  "AFV", IM_COL32(112, 120,  88, 255) }, // olive drab
    { "Artillery Pieces",   "Art", IM_COL32(160,  82,  60, 255) }, // rust
    { "Guided Weapons",     "GW",  IM_COL32(196, 104, 120, 255) }, // rose: computers meets ordnance
    { "Drones",             "Drn", IM_COL32(128, 140, 170, 255) }, // slate blue
    { "Airframes",          "Afr", IM_COL32(150, 160, 176, 255) }, // BL-1436: aluminium grey, a hull's skin
    { "Ship hulls",         "Shl", IM_COL32(112, 128, 144, 255) }, // BL-1527: naval grey
    // BL-1891: the Digitisation age's era goods, beside Computers' circuit teal.
    { "Batteries",          "Bat", IM_COL32(120, 200, 120, 255) }, // charge green
    { "Solar Panels",       "Sol", IM_COL32( 70, 110, 190, 255) }, // cell blue
    { "Intelligence",       "Int", IM_COL32(200, 140, 230, 255) }, // BL-1892: synapse violet, a grid good like power
    { "Orbital Crystals",   "Cry", IM_COL32(150, 210, 230, 255) }, // BL-1893
    { "Superconductors",    "Spc", IM_COL32(110, 170, 210, 255) }, // BL-1893
    { "Helium-3",           "He3", IM_COL32(220, 200, 120, 255) }, // BL-1893
    { "Nanomaterials",      "Nan", IM_COL32( 60,  60,  70, 255) }, // BL-1893
    { "Quantum Processors", "Qpu", IM_COL32(120, 220, 200, 255) }, // BL-1893
    { "Fusion Cells",       "Fus", IM_COL32(240, 150,  60, 255) }, // BL-1893
    { "Antimatter",         "Atm", IM_COL32(250, 110, 230, 255) }, // BL-1894
    { "Rockets",            "Rkt", IM_COL32(236, 236, 240, 255) }, // BL-1920: a white hull
    { "Engines",            "Eng", IM_COL32(196, 120,  72, 255) }, // BL-1867
    { "Automobiles",        "Aut", IM_COL32(206,  70,  74, 255) }, // BL-1867
};

// Reserved corporation identity colours. Slot 0 is the player's corporation; the
// rest are rival slots. Re-picked 2026-07-08 (BL-016) from the Okabe-Ito
// colourblind-safe palette so player/rival and rival/rival pairs stay
// distinguishable under deuteranopia/protanopia — the prior red/green pair
// (slots 1/2) was exactly the confusion set the accessibility review flagged.
constexpr ImU32 corp_table[palette::corp_slot_count] = {
    IM_COL32(  0, 114, 178, 255), // player — Okabe-Ito blue
    IM_COL32(213,  94,   0, 255), // vermillion
    IM_COL32(  0, 158, 115, 255), // bluish green
    IM_COL32(240, 228,  66, 255), // yellow
    IM_COL32(204, 121, 167, 255), // reddish purple
    IM_COL32( 86, 180, 233, 255), // sky blue
};

} // namespace

const resource_presentation& presentation_of(resource_type r)
{
    // resource_table is declared [resource_count], so widening resource_type
    // silently appends ZERO-FILLED rows — a NULL name, not a missing row the
    // compiler would complain about. Every caller hands the result straight to
    // a "%s", so an unauthored resource is a null dereference rather than a
    // visible gap. BL-286 added eight logistics goods whose presentation is not
    // authored yet (BL-287-290 give them behaviour, and names/colours with it);
    // today they stay unreached only because nothing produces them and the
    // callers happen to guard on a positive quantity.
    static constexpr resource_presentation unauthored{
        "(unnamed resource)", "?", IM_COL32(140, 140, 140, 255) };
    const auto i = static_cast<std::size_t>(r);
    if (i >= resource_count || resource_table[i].name == nullptr)
        return unauthored;
    return resource_table[i];
}

const char* resource_name(resource_type r)
{
    return presentation_of(r).name;
}

const char* substrate_name(terrain_substrate s)
{
    switch (s)
    {
        case terrain_substrate::barren:      return "Barrens";
        case terrain_substrate::rocky:       return "Rock";
        case terrain_substrate::sedimentary: return "Soil";
        case terrain_substrate::volcanic:    return "Volcanic";
        case terrain_substrate::metallic:    return "Metallic";
        case terrain_substrate::regolith:    return "Regolith";
        case terrain_substrate::icy:         return "Ice";
        case terrain_substrate::ocean:       return "Ocean";
        case terrain_substrate::lake:        return "Lake";  // BL-516
        case terrain_substrate::coast:       return "Coast";
    }
    return "?";
}

const char* cover_name(terrain_cover c)
{
    switch (c)
    {
        case terrain_cover::none:   return "None";
        case terrain_cover::grass:  return "Grass";
        case terrain_cover::scrub:  return "Scrub";
        case terrain_cover::forest: return "Forest";
        case terrain_cover::marsh:  return "Marsh";
        case terrain_cover::snow:   return "Snow";
        case terrain_cover::dunes:  return "Dunes";
        case terrain_cover::ash:    return "Ash";
        case terrain_cover::salt:   return "Salt";
        case terrain_cover::urban:  return "Urban";
    }
    return "?";
}

const char* cover_density_word(std::uint8_t density)
{
    if (density == 0)  return nullptr;
    if (density < 100) return "Sparse";
    if (density < 190) return "Moderate";
    return "Dense";
}

namespace {

/// The cover as an ADJECTIVE, for composing with a substrate noun.
const char* cover_adjective(terrain_cover c)
{
    switch (c)
    {
        case terrain_cover::grass:  return "Grassy";
        case terrain_cover::scrub:  return "Scrubby";
        case terrain_cover::forest: return "Forested";
        case terrain_cover::marsh:  return "Marshy";
        case terrain_cover::snow:   return "Snowy";
        case terrain_cover::dunes:  return "Dune";
        case terrain_cover::ash:    return "Ashen";
        case terrain_cover::salt:   return "Salt-crusted";
        case terrain_cover::urban:  return "Urban";
        case terrain_cover::none:   break;
    }
    return nullptr;
}

} // namespace

std::string terrain_name(terrain_substrate sub, terrain_cover cov, std::uint8_t density)
{
    (void)density; // the density WORD is a separate line; see cover_density_word

    // Water and paving are answers on their own — neither wants a qualifier, and
    // urban deliberately says nothing about the ground it stands on even though
    // (since BL-519) the ground is still there underneath.
    // BL-516: each water kind names itself. They are three answers, not one with
    // a qualifier — a lake is not a kind of ocean.
    if (sub == terrain_substrate::ocean) return "Ocean";
    if (sub == terrain_substrate::coast) return "Coast";
    if (sub == terrain_substrate::lake)  return "Lake";
    if (cov == terrain_cover::urban)     return "Urban";

    // THE FAMILIAR NAMES. Every one of these is the exact word the pre-split
    // model showed for the composition this pair replaces, so the split is
    // invisible to a player looking at ground they already knew.
    if (sub == terrain_substrate::sedimentary)
    {
        switch (cov)
        {
            case terrain_cover::grass:  return "Grassland";
            case terrain_cover::forest: return "Forest";
            case terrain_cover::marsh:  return "Wetland";
            case terrain_cover::scrub:  return "Scrubland"; // was "Tundra"
            case terrain_cover::none:   return "Bare Soil";
            default: break;
        }
    }

    if (cov == terrain_cover::none)
        return substrate_name(sub);

    const char* adj = cover_adjective(cov);
    if (adj == nullptr)
        return substrate_name(sub);
    return std::string(adj) + " " + substrate_name(sub);
}

std::string terrain_name(const tile_component& t)
{
    return terrain_name(t.substrate, t.cover, t.cover_density);
}

const char* landform_name(terrain_landform l)
{
    switch (l)
    {
        case terrain_landform::plains:   return "Plains";
        case terrain_landform::highland: return "Highland";
        case terrain_landform::mountain: return "Mountain";
        case terrain_landform::canyon:   return "Canyon";
        case terrain_landform::valley:   return "Valley";
        case terrain_landform::crater:   return "Crater";
        case terrain_landform::rift:     return "Rift";
    }
    return "?";
}

const char* body_type_name(body_type t)
{
    switch (t)
    {
        case body_type::planet:   return "Planet";
        case body_type::moon:     return "Moon";
        case body_type::asteroid: return "Asteroid";
        case body_type::station:  return "Station";
        case body_type::star:     return "Star";
        case body_type::gas_giant: return "Gas giant";
        case body_type::ice_giant: return "Ice giant";
    }
    return "?";
}

const char* building_type_name(building_type t)
{
    switch (t)
    {
        case building_type::none:                 return "None";
        case building_type::extraction_site:      return "Extraction Site";
        case building_type::processing_facility:  return "Processing Facility";
        case building_type::port:                 return "Port";
        case building_type::launchpad:            return "Launchpad";
        case building_type::inland_logistics_hub: return "Truck Depot"; // BL-149
        case building_type::military_base:        return "Military Base";        // BL-325 S1
        case building_type::research_institute:   return "Research Institute";   // BL-332
        case building_type::schooling:            return "Schooling";            // BL-615
        case building_type::university:           return "University";           // BL-615
        case building_type::planetary_marketplace: return "Marketplace"; // BL-1266
        case building_type::railway_station:      return "Railway Station";      // BL-1255
        case building_type::airbase:              return "Airbase";              // BL-1449
        case building_type::bunker:               return "Bunker";               // BL-1426
        case building_type::orbital_defence_battery: return "Orbital Defence Battery"; // BL-1599
        case building_type::astronaut_training_centre: return "Astronaut Training Centre"; // BL-1585
        case building_type::missile_silo:         return "Missile Silo";         // BL-1643
        case building_type::centre_works:         return "Centre Works";         // BL-1776
    }
    return "None";
}

const char* extraction_building_name(resource_type r)
{
    switch (r)
    {
        case resource_type::iron_ore:       return "Iron Mine";
        case resource_type::coal:           return "Coal Mine";
        case resource_type::petroleum:      return "Oil Field";
        case resource_type::silica:         return "Silica Quarry";
        case resource_type::copper_ore:     return "Copper Mine";
        case resource_type::rare_earth_ore: return "Rare-Earth Mine";
        case resource_type::water:          return "Water Extractor";
        case resource_type::stone:          return "Quarry";
        case resource_type::timber:         return "Woodcutter's Camp";
        case resource_type::sand:           return "Sand Pit";
        case resource_type::clay:           return "Clay Pit";
        case resource_type::peat:           return "Peat Cutting";
        default:                            return resource_name(r);
    }
}

namespace palette {

ImU32 readable_on_chrome(ImU32 colour)
{
    constexpr float k_min_luma = 118.0f;
    const float cr = static_cast<float>((colour >> IM_COL32_R_SHIFT) & 0xFF);
    const float cg = static_cast<float>((colour >> IM_COL32_G_SHIFT) & 0xFF);
    const float cb = static_cast<float>((colour >> IM_COL32_B_SHIFT) & 0xFF);
    const float luma = 0.299f * cr + 0.587f * cg + 0.114f * cb;
    if (luma >= k_min_luma)
        return colour;
    const float t = (k_min_luma - luma) / (255.0f - luma);
    const auto  mix = [t](float v) { return static_cast<int>(v + (255.0f - v) * t); };
    return IM_COL32(mix(cr), mix(cg), mix(cb), (colour >> IM_COL32_A_SHIFT) & 0xFF);
}

ImU32 corp_colour(int slot)
{
    const int s = ((slot % corp_slot_count) + corp_slot_count) % corp_slot_count;
    return corp_table[s];
}

int corp_emblem_shape(entity_id corp)
{
    return static_cast<int>(
        (static_cast<uint32_t>(corp) * 2654435761u) % corp_emblem_shape_count);
}

ImU32 corp_identity_colour(entity_id corp, entity_id player)
{
    if (corp == player)
        return corp_colour(0);
    int slot = static_cast<int>(
        (static_cast<uint32_t>(corp) * 2654435761u) % corp_slot_count);
    if (slot == 0)
        slot = 1;
    return corp_colour(slot);
}

ImU32 nation_colour(entity_id id)
{
    // Re-picked 2026-07-08 (BL-016): the prior 12-hue even wheel stepped straight
    // through the deutan/protan confusion band (red -> orange -> yellow -> lime
    // -> green reads as one indistinguishable smear under either deficiency —
    // the Country lens's worst-cited hazard). Twelve slots now extend the eight
    // Okabe-Ito colourblind-safe hues with four lightness-shifted variants of the
    // same safe hues (rather than new hues), since varying lightness within a
    // safe hue family is the standard way to extend a small CVD-safe palette.
    // The table itself sits at file scope (k_nation_table) since BL-1323, so the
    // bordering-colour pass can offer its slots as re-slot candidates.
    // BL-1089: the per-world table first — a nation's colour is its realm's,
    // pinned at Begin/load from the saved report. The hash is the fallback.
    if (const ImU32* pinned = pinned_nation_colour(id)) return *pinned;
    // Knuth multiplicative hash so consecutive nation ids (the common case) land
    // on well-separated palette slots rather than adjacent hues.
    const uint32_t h = static_cast<uint32_t>(id) * 2654435761u;
    return k_nation_table[h % nation_slot_count];
}

void set_nation_colour_table(const std::vector<std::pair<entity_id, ImU32>>& table)
{
    g_nation_colours = table;
    std::sort(g_nation_colours.begin(), g_nation_colours.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
}

void clear_nation_colour_table()
{
    g_nation_colours.clear();
    g_realm_colours.clear();
    g_nation_border_pairs.clear();
}

bool nation_colour_pinned(entity_id id)
{
    return pinned_nation_colour(id) != nullptr;
}

float colour_distance(ImU32 a, ImU32 b)
{
    const auto lab = [](ImU32 c, float out[3]) {
        const auto lin = [](float v) {
            return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
        };
        const float r = lin(static_cast<float>((c >> IM_COL32_R_SHIFT) & 0xFF) / 255.0f);
        const float g = lin(static_cast<float>((c >> IM_COL32_G_SHIFT) & 0xFF) / 255.0f);
        const float bb = lin(static_cast<float>((c >> IM_COL32_B_SHIFT) & 0xFF) / 255.0f);
        const float x = (0.4124f * r + 0.3576f * g + 0.1805f * bb) / 0.95047f;
        const float y = (0.2126f * r + 0.7152f * g + 0.0722f * bb);
        const float z = (0.0193f * r + 0.1192f * g + 0.9505f * bb) / 1.08883f;
        const auto f = [](float t) {
            return t > 0.008856f ? std::cbrt(t) : (7.787f * t + 16.0f / 116.0f);
        };
        const float fx = f(x), fy = f(y), fz = f(z);
        out[0] = 116.0f * fy - 16.0f;
        out[1] = 500.0f * (fx - fy);
        out[2] = 200.0f * (fy - fz);
    };
    float la[3], lb[3];
    lab(a, la);
    lab(b, lb);
    const float d0 = la[0] - lb[0], d1 = la[1] - lb[1], d2 = la[2] - lb[2];
    return std::sqrt(d0 * d0 + d1 * d1 + d2 * d2);
}

namespace {
// Smallest bordering-pair distance and the count under the threshold.
void measure_bordering(const std::vector<ImU32>& colour,
                       const std::vector<std::vector<int32_t>>& nbrs,
                       double& min_d, int& clashes)
{
    min_d = 0.0;
    clashes = 0;
    bool any = false;
    for (std::size_t a = 0; a < colour.size() && a < nbrs.size(); ++a)
        for (const int32_t b : nbrs[a])
        {
            if (b <= static_cast<int32_t>(a) || static_cast<std::size_t>(b) >= colour.size()) continue;
            if (colour[a] == 0u || colour[static_cast<std::size_t>(b)] == 0u) continue;
            const double d = colour_distance(colour[a], colour[static_cast<std::size_t>(b)]);
            if (!any || d < min_d) min_d = d;
            any = true;
            if (d < nation_min_colour_distance) ++clashes;
        }
}
} // namespace

nation_separation_result separate_bordering_nation_colours(
    std::vector<ImU32>& colour,
    const std::vector<std::vector<int32_t>>& nbrs,
    const std::vector<int>& territory)
{
    nation_separation_result r;
    measure_bordering(colour, nbrs, r.min_before, r.clashes_before);

    // Candidates: the twelve nation slots, then the twenty fallback slots.
    std::vector<ImU32> candidates;
    for (int i = 0; i < nation_slot_count; ++i) candidates.push_back(k_nation_table[i]);
    for (int i = 0; i < lapse_polity_slot_count; ++i) candidates.push_back(lapse_polity_colour(i));

    const auto size_of = [&](std::size_t n) {
        return n < territory.size() ? territory[n] : 0;
    };
    constexpr int k_max_rounds = 8; // bounded: a round that moves nothing ends it sooner
    const std::size_t nn = std::min(colour.size(), nbrs.size());
    for (int round = 0; round < k_max_rounds; ++round)
    {
        ++r.rounds;
        int moved = 0;
        for (std::size_t n = 0; n < nn; ++n)
        {
            if (colour[n] == 0u) continue;
            // Does n lose a clash to some neighbour (n is the smaller, or ties and
            // n is the higher index)? Then n is the one that moves.
            bool must_move = false;
            for (const int32_t b : nbrs[n])
            {
                if (b < 0 || static_cast<std::size_t>(b) >= colour.size()) continue;
                const std::size_t bi = static_cast<std::size_t>(b);
                if (bi == n || colour[bi] == 0u) continue;
                if (colour_distance(colour[n], colour[bi]) >= nation_min_colour_distance) continue;
                const int sn = size_of(n), sb = size_of(bi);
                if (sn < sb || (sn == sb && n > bi)) { must_move = true; break; }
            }
            if (!must_move) continue;
            // Nearest candidate clearing EVERY neighbour.
            ImU32 best = 0u;
            float best_d = std::numeric_limits<float>::max();
            for (const ImU32 c : candidates)
            {
                bool clears = true;
                for (const int32_t b : nbrs[n])
                {
                    if (b < 0 || static_cast<std::size_t>(b) >= colour.size()) continue;
                    const std::size_t bi = static_cast<std::size_t>(b);
                    if (bi == n || colour[bi] == 0u) continue;
                    if (colour_distance(c, colour[bi]) < nation_min_colour_distance) { clears = false; break; }
                }
                if (!clears) continue;
                const float d = colour_distance(c, colour[n]);
                if (d < best_d) { best_d = d; best = c; }
            }
            if (best == 0u || best == colour[n]) continue; // no slot clears: keep, logged as a residual clash
            colour[n] = best;
            ++moved;
            ++r.reslotted;
        }
        if (moved == 0) break;
    }
    measure_bordering(colour, nbrs, r.min_after, r.clashes_after);
    return r;
}

void set_nation_border_pairs(const std::vector<std::pair<entity_id, entity_id>>& pairs)
{
    g_nation_border_pairs = pairs;
}

int nation_colour_clashes(double* min_distance, int* pair_count)
{
    int clashes = 0;
    double min_d = 0.0;
    bool any = false;
    for (const auto& [a, b] : g_nation_border_pairs)
    {
        const double d = colour_distance(nation_colour(a), nation_colour(b));
        if (!any || d < min_d) min_d = d;
        any = true;
        if (d < nation_min_colour_distance) ++clashes;
    }
    if (min_distance) *min_distance = min_d;
    if (pair_count) *pair_count = static_cast<int>(g_nation_border_pairs.size());
    return clashes;
}

void set_realm_colour_table(const std::vector<uint32_t>& colour_by_polity)
{
    g_realm_colours = colour_by_polity;
}

ImU32 realm_colour(int polity, bool* found)
{
    if (polity >= 0 && static_cast<std::size_t>(polity) < g_realm_colours.size()
        && g_realm_colours[static_cast<std::size_t>(polity)] != 0u)
    {
        if (found) *found = true;
        return static_cast<ImU32>(g_realm_colours[static_cast<std::size_t>(polity)]);
    }
    if (found) *found = false;
    return lapse_polity_colour(polity < 0 ? 0 : polity);
}

ImU32 market_catchment_colour(int index)
{
    constexpr float golden = 0.6180339887f;
    const int   i   = index < 0 ? 0 : index;
    float       hue = 0.08f + golden * static_cast<float>(i);
    hue -= static_cast<float>(static_cast<int>(hue));
    constexpr float values[3] = { 0.92f, 0.72f, 0.54f };
    const float v = values[i % 3];
    const float s = 0.62f;
    float r = 0.0f, g = 0.0f, b = 0.0f;
    ImGui::ColorConvertHSVtoRGB(hue, s, v, r, g, b);
    return IM_COL32(static_cast<int>(r * 255.0f + 0.5f),
                    static_cast<int>(g * 255.0f + 0.5f),
                    static_cast<int>(b * 255.0f + 0.5f), 255);
}

ImU32 lineage_colour(float hue, int depth)
{
    // Saturation fixed, value stepping down by generation. Both ends were chosen
    // against the round's backdrop: the root rung must read as a colour rather
    // than a pastel over `col_wild` grey, and the capped rung must still stand
    // off the near-black sea the map is drawn on.
    hue -= static_cast<float>(static_cast<int>(hue));
    if (hue < 0.0f) hue += 1.0f;
    const int   d = depth < 0 ? 0 : (depth > lineage_depth_cap ? lineage_depth_cap : depth);
    const float s = 0.62f;
    const float v = 0.90f - 0.10f * static_cast<float>(d);
    float r = 0.0f, g = 0.0f, b = 0.0f;
    ImGui::ColorConvertHSVtoRGB(hue, s, v, r, g, b);
    return IM_COL32(static_cast<int>(r * 255.0f + 0.5f),
                    static_cast<int>(g * 255.0f + 0.5f),
                    static_cast<int>(b * 255.0f + 0.5f), 255);
}

ImU32 lapse_polity_colour(int slot)
{
    // Twenty hues, ordered so that consecutive slots are far apart on the wheel
    // and alternate light/dark: the greedy colouring hands out the LOWEST free
    // slot, so the first few slots carry most of the map and must be the most
    // distinct from each other. Mid luminance throughout, because the map lays
    // these over a relief base as a translucent tint (BL-915) and a very dark
    // hue would vanish into the shading.
    static constexpr ImU32 table[lapse_polity_slot_count] = {
        IM_COL32(213,  94,   0, 255), // vermillion
        IM_COL32(  0, 114, 178, 255), // blue
        IM_COL32(240, 228,  66, 255), // yellow
        IM_COL32(  0, 158, 115, 255), // bluish green
        IM_COL32(204, 121, 167, 255), // reddish purple
        IM_COL32(230, 159,   0, 255), // orange
        IM_COL32( 86, 180, 233, 255), // sky blue
        IM_COL32(170, 200,  60, 255), // lime
        IM_COL32(150,  80, 110, 255), // reddish purple, shaded
        IM_COL32(200, 200, 200, 255), // pale grey
        IM_COL32(140,  60,   0, 255), // vermillion, shaded
        IM_COL32(150, 180, 220, 255), // blue, tinted
        IM_COL32(120, 110,  40, 255), // olive
        IM_COL32( 40, 120, 130, 255), // teal, shaded
        IM_COL32(230, 130, 130, 255), // salmon
        IM_COL32( 90,  90, 170, 255), // indigo
        IM_COL32(150, 210, 180, 255), // bluish green, tinted
        IM_COL32(190, 140,  90, 255), // tan
        IM_COL32(110, 160,  60, 255), // green, shaded
        IM_COL32(220, 180, 220, 255), // lilac
    };
    if (slot < 0) slot = -slot;
    return table[slot % lapse_polity_slot_count];
}

ImU32 shade_rung(ImU32 c, int rung)
{
    if (rung <= 0) return c;
    if (rung > 2) rung = 2;
    // One rung is a value step of 0.78, the size the lineage palette's own
    // depth steps take (0.90 -> 0.80 -> 0.70 reads as three rungs there), so a
    // ratchet reads as "grown" on the same scale a daughter culture reads as
    // "younger". Alpha untouched: the fill's opacity is the map's, not the
    // colour's.
    const float k = rung == 1 ? 0.78f : 0.60f;
    const int r = static_cast<int>(static_cast<float>((c >> IM_COL32_R_SHIFT) & 0xFF) * k + 0.5f);
    const int g = static_cast<int>(static_cast<float>((c >> IM_COL32_G_SHIFT) & 0xFF) * k + 0.5f);
    const int b = static_cast<int>(static_cast<float>((c >> IM_COL32_B_SHIFT) & 0xFF) * k + 0.5f);
    const int a = static_cast<int>((c >> IM_COL32_A_SHIFT) & 0xFF);
    return IM_COL32(r, g, b, a);
}

ImU32 polity_slot_colour(int slot, int family_count, int rung)
{
    if (slot < 0) slot = 0;
    if (family_count <= 0)
        return shade_rung(lapse_polity_colour(slot), rung);

    const int wedge  = polity_slot_family(slot) % family_count;
    const int offset = polity_slot_offset(slot);

    // THE WEDGE IS THE LINEAGE PALETTE'S: the k-th root cradle owns hue k / F
    // (`build_lineage_palette`, history_lapse.cpp), so a realm and the culture
    // base under it share a hue by construction rather than by lookup.
    const float wedge_w = 1.0f / static_cast<float>(family_count);
    const float centre  = wedge_w * static_cast<float>(wedge);

    // SIX OFFSETS, greedy-lowest-first, SEPARATED ON THE VALUE AXIS: a hue
    // nudge inside the wedge (in wedge half-widths, small so kin still read
    // as one family) paired with six distinct values. Value is the axis a
    // colour deficiency keeps, so the first three offsets — the ones adjacent
    // kin actually receive — sit at 1.00 / 0.60 / 0.82 (gaps of 0.18 and
    // more); the last three fill the levels between, and the sixth is a rare
    // spill. MEASURED (tools/session/cvd_palette_check.js, BL-1087 R5): the
    // first cut paired offsets 0 and 3 at one value and they collapsed to
    // under 2 dE under protan and deutan; this set holds the first three at
    // 10+ dE under every deficiency and the whole six at ~5 (the structural
    // floor of six levels in [0.52, 1.0]).
    static constexpr float nudge[polity_slot_offsets] = { 0.0f, +0.35f, -0.35f, +0.2f, -0.2f, 0.0f };
    static constexpr float value[polity_slot_offsets] = { 1.00f, 0.60f, 0.82f, 0.70f, 0.92f, 0.52f };
    float hue = centre + nudge[offset] * (wedge_w * 0.5f);
    hue -= static_cast<float>(static_cast<int>(hue));
    if (hue < 0.0f) hue += 1.0f;

    // WEDGE PARITY alternates the base lightness (0.98 / 0.76) AND the
    // saturation (0.80 / 0.55): the two axes a colour deficiency keeps, so two
    // wedges whose hues fall together under deutan or protan simulation still
    // read apart — the twelve-slot nation table's own reasoning (widen by
    // lightness within safe hues, never by new hues), taken to a wheel of
    // wedges. Measured: wedge centres hold at 15+ dE under deutan and protan
    // up to six families, and at 9 dE at eight — the nation table's own
    // worst pair under protan.
    const float base_v = (wedge % 2 == 0) ? 0.98f : 0.76f;
    const float s      = (wedge % 2 == 0) ? 0.80f : 0.55f;
    const float v      = base_v * value[offset];
    float r = 0.0f, g = 0.0f, b = 0.0f;
    ImGui::ColorConvertHSVtoRGB(hue, s, v, r, g, b);
    const ImU32 c = IM_COL32(static_cast<int>(r * 255.0f + 0.5f),
                             static_cast<int>(g * 255.0f + 0.5f),
                             static_cast<int>(b * 255.0f + 0.5f), 255);
    return shade_rung(c, rung);
}

ImU32 culture_base_colour(float hue, int depth)
{
    // Dull on purpose: saturation a third of the lineage palette's, value in
    // the middle, so over the relief base it reads as tinted ground and the
    // polity tint laid over it stays the political read. Depth steps down as
    // `lineage_colour` does, so a family's members keep their order.
    hue -= static_cast<float>(static_cast<int>(hue));
    if (hue < 0.0f) hue += 1.0f;
    const int   d = depth < 0 ? 0 : (depth > lineage_depth_cap ? lineage_depth_cap : depth);
    const float s = 0.32f;
    const float v = 0.62f - 0.05f * static_cast<float>(d);
    float r = 0.0f, g = 0.0f, b = 0.0f;
    ImGui::ColorConvertHSVtoRGB(hue, s, v, r, g, b);
    return IM_COL32(static_cast<int>(r * 255.0f + 0.5f),
                    static_cast<int>(g * 255.0f + 0.5f),
                    static_cast<int>(b * 255.0f + 0.5f), 255);
}

ImU32 building_kind_colour(building_type type)
{
    // Hue-separated by hand, not hashed: building_type is a closed enumeration of
    // eight, and the one place these colours are read (a stacked tile's ring) is
    // exactly where two adjacent hues would be indistinguishable. Each hue also
    // carries a mnemonic rather than being arbitrary — ochre for what comes out of
    // the ground, steel blue for the works that refines it, teal for the water-side
    // port, violet for the launch to orbit, lime for the road node, crimson for the
    // garrison, magenta for the institute.
    switch (type)
    {
        case building_type::extraction_site:      return IM_COL32(222, 168,  82, 255); // ochre
        case building_type::processing_facility:  return IM_COL32(108, 160, 220, 255); // steel blue
        case building_type::port:                 return IM_COL32( 96, 206, 198, 255); // teal
        case building_type::launchpad:            return IM_COL32(168, 132, 236, 255); // violet
        case building_type::inland_logistics_hub: return IM_COL32(176, 206, 104, 255); // lime
        case building_type::military_base:        return IM_COL32(222,  96,  92, 255); // crimson
        case building_type::research_institute:   return IM_COL32(232, 124, 196, 255); // magenta
        case building_type::schooling:            return IM_COL32(240, 200, 110, 255); // amber — BL-615
        case building_type::university:           return IM_COL32(150, 170, 244, 255); // periwinkle — BL-615
        case building_type::planetary_marketplace: return IM_COL32( 72, 186, 104, 255); // emerald — BL-1269, the trade house
        case building_type::railway_station:      return IM_COL32(150, 150, 160, 255); // iron grey — BL-1255
        case building_type::airbase:              return IM_COL32( 84, 100, 236, 255); // ultramarine — BL-1450, the air theatre (clear of hover blue and periwinkle)
        case building_type::bunker:               return IM_COL32(160, 150, 130, 255); // concrete — BL-1426
        case building_type::orbital_defence_battery: return IM_COL32(120, 128, 150, 255); // gunmetal — BL-1599
        case building_type::astronaut_training_centre: return IM_COL32(118, 196, 214, 255); // visor blue — BL-1585
        case building_type::missile_silo:         return IM_COL32(118, 128,  78, 255); // olive drab — BL-1643
        case building_type::centre_works:         return IM_COL32(214, 176, 120, 255); // sandstone — BL-1776, the settlement growing
        case building_type::none:                 break;
    }
    return neutral;
}

} // namespace palette

ImU32 value_colour(fmt::sign s)
{
    switch (s)
    {
        case fmt::sign::positive: return palette::positive;
        case fmt::sign::negative: return palette::negative;
        case fmt::sign::zero:     return palette::neutral;
    }
    return palette::neutral;
}

ImU32 value_colour(double v)
{
    return value_colour(fmt::sign_of(v));
}

} // namespace ui
