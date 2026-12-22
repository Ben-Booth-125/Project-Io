#pragma once
// The close-up tile assets (BL-1957, docs/ui/RENDERING.md § Installations): a building's look and the
// plot it stands in, authored and rendered offline by the mock painter (tools/art/road_mocks) and
// shipped in assets/tiles. The game draws the roads and the set's ground; a works tile takes the
// set's plot (its cleared yard and the set's own edge) and the building's yard image, both laid flat
// into the bake, and their solids stand in the 3D ground - all where the tile's road plan puts the
// works (route_paint.hpp tile_road_plan).
//
// Loaded once, on first use, and never written after: the bake's workers share it read-only. Pure
// data, so the bake stays deterministic. Missing or unreadable files leave the asset absent and the
// works fall back to their procedural look (town_forms.hpp raise).

#include "ui/structure_stamps.hpp"
#include "ui/town_forms.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace ui::ground::tile_assets
{

/// A decoded RGBA8 image, rows top (the plot's back, -y) to bottom (its front, +y).
struct image
{
    int w = 0, h = 0;
    std::vector<std::uint8_t> rgba;
};

/// One asset in the plot's own frame: centre 0, front +y, one unit = one plot unit.
struct asset
{
    bool  ok = false;
    float extent = 0;                       ///< The image covers [-extent, extent] each way, plot units.
    image yard;                             ///< Paint and water where the plot is cleared; transparent elsewhere.
    std::vector<structure_solid> solids;    ///< What stands, plot units.
};

/// The building looks, by the asset's file key (assets/tiles/buildings/<key>.png).
enum class look : std::uint8_t
{
    none, bfarm_a, bfarm_b, bfarm_c, fac_a, fac_b, fac_c, mine_a, mine_b, mine_c, pow_a, pow_b, pow_c,
    x_quarry, x_oil, x_water, x_timber, x_plantation, x_peat, x_trapping, x_fuel, x_construction,
    x_chemical, x_refinery, x_computers, x_fabrication, x_fusion, x_port, x_launchpad, x_depot,
    x_market, x_rail, x_astro, x_research, x_school, x_university, x_works, x_base, x_airbase,
    x_bunker, x_silo, x_odb, count
};

struct library
{
    asset buildings[static_cast<int>(look::count)];
    asset plots[sets::k_kinds];              ///< By tile set (tile_sets.hpp kind); 0 unused.
    int   loaded = 0;                        ///< How many assets read whole.
};

/// The shared library, loaded from @p root on the first call (later calls ignore @p root).
/// Never null; an empty library when nothing could be read.
const library& shared(const std::string& root = "assets/tiles");

/// The building look a works shows: the work, the ground it stands on, its seed.
look look_of(towns::work w, std::uint8_t set, std::uint32_t seed);

/// Lay works @p w by its assets into @p p (tile-relative, canonical), centred at (@p ox, @p oy),
/// scaled by @p k (the road plan's scale), its front turned to face (@p fx, @p fy) - the junction it
/// is reached from. False, @p p untouched, where the library lacks the building or the set's plot.
bool raise(towns::plan& p, const towns::country& land, towns::work w, std::uint32_t seed,
           float ox, float oy, float k, float fx, float fy);

/// How many plot units one tile-relative unit holds at road-plan scale 1 (the plot's size).
constexpr float k_plot_unit = 0.70f;

} // namespace ui::ground::tile_assets
