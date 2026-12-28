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

/// A tile drawing or layer (BL-1957), decoded on first use and kept for the process's life, the bake's
/// workers sharing one copy (the lock guards only the table; an asset is never written once read):
/// gnd_<tier>_<set>_<LL>_<open|plot> from assets/tiles/ground, ovl_/riv_/twn_ keys from assets/tiles/layers.
/// Its image covers the hex's square, [-1, 1] each way, tile-relative. Null where the files are absent.
const asset* find(const std::string& key);

/// What a tile lays from its drawings: the ground drawing of its road layout (the plot form under a
/// works), a river layer, the heavier tiers' overlays, a settlement's layer, each turned (radians, the
/// bake's sense) and mirrored (across the east-west line, before the turn) onto the tile's sides.
struct drawing
{
    const asset* ground = nullptr; float g_rot = 0; bool g_flip = false;
    const asset* river = nullptr;  float r_rot = 0; bool r_flip = false;
    const asset* over[4] = {};     float o_rot[4] = {}; bool o_flip[4] = {}; int n_over = 0;
    const asset* town = nullptr;   float t_rot = 0; bool t_flip = false;
    std::uint8_t tiers[6] = {};    ///< The tier laid across each side (route_paint.hpp tile_side_tiers).
    bool  plot = false;            ///< The ground is the plot form: a works stands at (bx, by), turned brot.
    float bx = 0, by = 0, brot = 0;
    float jx = 0, jy = 0;          ///< Where the plot form's arms meet, tile-relative: its drive runs there.
};
/// The tile's drawing from the tier laid across each side (route_paint.hpp tile_side_tiers), its river
/// sides, its set, its settlement's scale (0: none) and whether it stands works. False, @p d empty,
/// where it lays nothing - no road and no settlement, or the files are absent.
bool plan_drawing(const std::uint8_t (&tiers)[6], std::uint8_t rivers, std::uint8_t set, int scale, bool works, drawing& d);
/// Lay @p d into @p p, tile-relative: its paint, bottom first, and its solids; where a road's arm
/// crosses the river layer's water, a bridge stands over it (deck, parapets and piers).
void lay(towns::plan& p, const drawing& d);
/// The road arms @p d paints, tile-relative, bottom first (the presets' own curves:
/// tools/art/road_mocks/presets.js arms, smoothed as kit.js does). Appended to @p out.
void road_paths(const drawing& d, std::vector<road_path>& out);
/// Whether set @p set's drawings leave its plants to the game: their ground is painted bare, and what
/// grows on an undrawn tile of the set (tile_sets.hpp growth_at) grows on a drawn one, where
/// ground_open says. The other sets' drawings stand their own, or their ground has none.
bool grows(std::uint8_t set);
/// Whether @p d leaves its set's ground open at (@p x, @p y), tile-relative, with room for a crown: clear
/// of its roads (@p roads: road_paths), its plot and drive, and of every layer laid over it.
bool ground_open(const drawing& d, const std::vector<road_path>& roads, float x, float y);
/// Stand works @p w's building in the plot of @p d's plot form. False where it has no plot or no look.
bool raise_on_plot(towns::plan& p, const towns::country& land, towns::work w, std::uint32_t seed, const drawing& d);

/// How many plot units one tile-relative unit holds at road-plan scale 1 (the plot's size).
constexpr float k_plot_unit = 0.70f;

} // namespace ui::ground::tile_assets
