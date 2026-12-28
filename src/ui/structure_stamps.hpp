#pragma once

#include "world/entity.hpp"

#include <cstdint>
#include <vector>

// ---------------------------------------------------------------------------
// Structure stamps (BL-1241, structures baked) — the installation pass of the
// ground bake and the STAMP SEAM it draws through. docs/ui/RENDERING.md
// § Installations is the authority.
//
// What stands on a tile is baked into the ground as painterly structures, not
// drawn over it as a glyph: one structure per STACK (placement_rules::
// stack_members — (type, target)), up to three, the dominant (lowest-id) stack
// largest and in front; a population centre as a settlement whose footprint and
// height step with its scale; a razed centre as a ruin; a site under
// construction as scaffolding.
//
// THE SEAM. A stamp is keyed by WHAT IT DEPICTS (`stamp_key`): a building's type
// plus its family (extraction target family / the active recipe's group), a
// settlement's scale, a ruin, scaffolding. The bake asks the seam for a key
// (`bake_params::stamps`, a `stamp_sheet`): an authored raster registered for
// the key is blitted; every key without one draws its PROCEDURAL form. Today no
// sheet ships, so every key is procedural — and nothing procedural is thrown
// away when art arrives, because the art replaces a key, not the pass.
//
// The pass is static art (no owner colour, no running-state cue): the snapshot
// below carries nothing tick-rate, so the chunk hash it feeds moves on a
// construction event, never on a tick. Pure and SDL/ImGui/Lua-free like the
// rest of the bake, so tools/verify/ground_bake_check can exercise it.
// ---------------------------------------------------------------------------

struct world;
class recipe_registry;

namespace ui::ground {

struct geometry;
struct bake_params;
struct bake_source;

/// What a stamp depicts — the seam's first key field.
enum class stamp_subject : std::uint8_t
{
    none       = 0,
    building   = 1, ///< A standing installation: type + family.
    settlement = 2, ///< A population centre: scale.
    ruin       = 3, ///< A razed population centre.
    scaffold   = 4, ///< A site under construction (type + family kept: the footprint it will become).
};

/// An extraction site's form family, keyed on its target resource — the
/// mine head-frame, the quarry pit, the well housing… (the retired glyph's
/// per-target split, regrouped by what the works LOOK like).
enum class extraction_family : std::uint8_t
{
    mine = 0,   ///< Ores and coal: head-frame, winding house, spoil heap.
    quarry,     ///< Stone, sand, clay, silica, regolith: a terraced open pit.
    oil_well,   ///< Petroleum: a derrick and tank farm.
    water_well, ///< Water: a well housing and a water tower.
    timber,     ///< Timber: log stacks and a saw shed.
    farm,       ///< Produce, fibre: fields, barn, silo.
    plantation, ///< Tobacco, spices, coffee: bush rows and a drying shed.
    peat,       ///< Peat: cut trenches and stacked turves.
    trapping,   ///< Hides, furs: a lodge and drying racks.
    count
};

/// A processing facility's form family — the family of its product building (its
/// recipe's `group`, recipes.lua; one building per product, Ben 2026-11-11), so *what
/// is made here* reads before a hover. Several product buildings share a family's form.
enum class processing_family : std::uint8_t
{
    general = 0,
    metal_foundry,
    fuel_production,
    construction_materials,
    construction,
    artisan_goods,
    food_processing,
    chemical_works,
    refinery,
    power_generation,
    computers,
    advanced_fabrication,
    welfare_goods,
    count
};

/// THE SEAM'S KEY: what one structure stamp depicts. Two installations with the
/// same key draw the same form (hash-varied in detail by their grid position).
struct stamp_key
{
    stamp_subject subject = stamp_subject::none;
    std::uint8_t  type    = 0; ///< building_type (building / scaffold).
    std::uint8_t  family  = 0; ///< extraction_family or processing_family by type; 0 otherwise.
    std::uint8_t  scale   = 0; ///< Settlement scale 1-5; a power station's fuel (power_look); 0 otherwise.

    std::uint32_t packed() const
    {
        return static_cast<std::uint32_t>(subject)
             | (static_cast<std::uint32_t>(type)   << 8)
             | (static_cast<std::uint32_t>(family) << 16)
             | (static_cast<std::uint32_t>(scale)  << 24);
    }
    bool operator==(const stamp_key& o) const { return packed() == o.packed(); }
};

/// What one tile stands, snapshotted at source-prepare time: the structure of its
/// building with the most levels (a tie: the higher tier, then the lowest id), or
/// its settlement alone, or a ruin with any building beside it (RENDERING.md § Installations).
struct tile_installation
{
    static constexpr int k_max_stacks = 1; // a tile shows one building (Ben, 2026-12-20)
    stamp_key    stacks[k_max_stacks];
    /// The building shown - what a hover on its structure shows
    /// (TOOLTIP.md, Ben 2026-11-20). Not hashed: it moves only with the stacks.
    entity_id    rep[k_max_stacks] = { null_entity };
    std::uint8_t n_stacks = 0;
    stamp_key    settlement; ///< subject none / settlement / ruin.
};

/// The installation half of the bake source: sparse, raster-indexed.
struct installation_snapshot
{
    std::vector<std::int32_t>      of_tile; ///< Per raster tile: index into `list`, or -1.
    std::vector<tile_installation> list;
};

// --- The authored-raster side of the seam ---------------------------------

/// One authored stamp: an RGBA8 (ABGR u32) sprite, anchored at its ground
/// contact point, sized in canonical units (hex circumradius = 1). Drawn
/// before the grade like the procedural forms; its alpha is coverage.
struct authored_stamp
{
    stamp_key                  key;
    int                        w = 0, h = 0;
    std::vector<std::uint32_t> px;
    float anchor_x = 0.5f, anchor_y = 1.0f; ///< Ground contact, fraction of w/h.
    float width_canonical = 0.6f;           ///< Drawn width at slot size 1.
};

/// A set of authored stamps, immutable once handed to the bake (it travels by
/// pointer in bake_params to the worker). Empty or absent = all procedural.
struct stamp_sheet
{
    std::vector<authored_stamp> stamps;
    const authored_stamp* find(const stamp_key& k) const
    {
        for (const authored_stamp& s : stamps)
            if (s.key == k)
                return &s;
        return nullptr;
    }
};

// --- The pass --------------------------------------------------------------

/// Snapshot the installations standing on @p body's REVEALED tiles into
/// @p s.inst (call after the tile pass has set s.cls: a masked tile records
/// nothing, so no structure leaks through the survey mask). Reads buildings
/// (type, target, recipe group via @p reg, under-construction), and population
/// centres (scale, razed) — nothing tick-rate. @p reg may be null: processing
/// facilities then draw the general form.
void extract_installations(const world& w, entity_id body, const recipe_registry* reg,
                           bake_source& s);

/// Stamp every structure that can reach the window into @p out — pads, SE
/// shadows, then the structures back-to-front, NW-lit, before the grade.
/// Honours @p tag exactly as the tree stamps do (never paints lock fill or the
/// transparent margin). Deterministic and wrap-exact: hashes key on WRAPPED
/// grid coordinates, positions on unwrapped centres.
/// @p between (BL-1253): called once, after the ground parts (pads, fields,
/// yards, forecourt aprons, a town's paving) and before the shadows and the
/// standing structures — the route pass's slot (route_paint.hpp), so a road
/// lies on the yard it arrives at and under every shadow and roof. Called even
/// when nothing stands in reach.
void stamp_installations(const bake_source& src, const geometry& g, const bake_params& p,
                         int px0, int py0, int pw, int ph, std::uint32_t* out,
                         const std::uint8_t* tag,
                         void (*between)(void*) = nullptr, void* between_ctx = nullptr,
                         const std::uint8_t* cover = nullptr, const std::uint8_t* wet = nullptr);

/// The installation fields the pass reads for every tile whose structures can
/// reach the window, folded into one value for region_hash — with the route
/// half (route_hash, BL-1253) folded in: a road is laid by a construction
/// event like a building, re-bakes by the same partial windows, and decides a
/// roaded cluster's layout.
std::uint64_t installation_hash(const bake_source& src, const geometry& g,
                                int px0, int py0, int pw, int ph);

/// How far one tile's structures reach from its centre, canonical units (BL-1246,
/// the partial re-bake): pads, the SE shadow, the east lean and the standing
/// height at @p g's angle. The window walk of the pass and of the hash is this
/// extent inverted, so a pixel outside it cannot be touched by the tile.
struct structure_extent { double left = 0, right = 0, up = 0, down = 0; };
structure_extent installation_extent(const geometry& g);

/// A grid cell, column UNWRAPPED (it may lie past either edge of the grid; the
/// tile is column mod gw) so its centre sits beside the window it was found for.
struct grid_cell { int c = 0, r = 0; };

/// BL-1246, the partial re-bake: append to @p out every tile that can reach the
/// window (the pass's own walk) whose installation differs between @p a and
/// @p b. Returns the count appended, or -1 when the sources' grids differ.
int changed_installation_tiles(const bake_source& a, const bake_source& b, const geometry& g,
                               int px0, int py0, int pw, int ph, std::vector<grid_cell>& out);

/// BL-1246, the partial re-bake: the pixel box [x0, x1) x [y0, y1) (absolute
/// bake pixels, x beside unwrapped column @p c) of every pixel the pass can
/// touch for tile (@p c, @p r) — its parts rasterised exactly as the pass
/// draws them, in every mode, writing nothing. False when the tile stands
/// nothing that draws. Never smaller than what the pass paints for it.
bool installation_tile_bounds(const bake_source& src, const geometry& g, const bake_params& p,
                              int c, int r, int& x0, int& y0, int& x1, int& y1);

/// Radius (canonical units, from the tile centre) inside which the tree stamp
/// leaves raster tile @p i clear — the ground an installation stands on.
float installation_clear_radius(const bake_source& src, std::size_t i);
/// True where raster tile @p i stands a works with a look by ground (town_forms.hpp raise):
/// the 3D ground's country trees stand among its buildings rather than clearing a disc (BL-1962).
bool installation_blends(const bake_source& src, std::size_t i);

/// The depicted-subject name of a key (verify / log use).
const char* stamp_name(const stamp_key& k);

/// One stack structure's place on its tile, as the installation pass stands it: its
/// footprint centre offset from the tile centre and its radius, canonical units (hex
/// circumradius = 1, flat ground, y down), and the stack's lowest-id building.
struct stack_spot
{
    double    x = 0.0, y = 0.0, r = 0.0;
    entity_id building = null_entity;
};

/// The stack structures of raster tile @p raster_i, dominant first, into @p out; returns
/// how many (0 when the tile stands none). The same slot table and roaded shift the
/// installation pass draws by, so the hover hit-test cannot disagree with the art
/// (TOOLTIP.md § Where hover readouts live, Ben 2026-11-20).
int installation_stack_spots(const bake_source& src, std::size_t raster_i,
                             stack_spot (&out)[tile_installation::k_max_stacks]);

/// BL-1670 (procedural 3D buildings; RENDERING.md § The 3D ground, "Buildings are procedural
/// geometry"): one STANDING part of a tile's structures - the same parts the installation
/// pass paints, in canonical units, for the 3D ground to build as low-poly geometry. Ground
/// parts (pads, fields, yards) are not here: the bake keeps them.
struct structure_solid
{
    enum kind_t : std::uint8_t { box, gable, saw, cyl, dome, heap, sphere, beam, ring, hip, tree };
    kind_t       kind = box;
    std::uint8_t cap  = 0;      ///< Cylinders: 0 flat, 1 dome, 2 cone, 3 open.
    float x = 0, y = 0;         ///< Footprint centre (canonical; the column as asked, unwrapped).
    float hw = 0, hd = 0;       ///< Half extents x / y; cylinders: base and top radius.
    float z0 = 0, h = 0, rh = 0;///< Base height, body height, roof rise (saw: teeth count).
    float x2 = 0, y2 = 0, z2 = 0, w = 0; ///< A beam's far end and thickness; a ring's thickness.
    float storey = 0;           ///< > 0: its walls carry windows, one row to this height.
    float rot = 0;              ///< A box's, gable's or hip's turn about its centre.
    float eave = 0;             ///< How far a pitched roof overhangs; a cylinder's cap, in its own radii.
    float rim = 0;              ///< A flat roof's parapet; a beam's other thickness (0: square).
    std::uint8_t sides = 0;     ///< A cylinder's or heap's sides; 0 the common count.
    // A tree: hw its crown, cap its kind (town_forms.hpp tree_kind), h a seed 0..1.
    float roof[3] = {}, wall[3] = {};    ///< Linear 0..1 colours of the top and the sides.
};

/// Every standing part tile (@p c, unwrapped, @p r) carries, appended to @p out - built
/// through the pass's own tile builder, so the geometry is exactly what the bake would paint.
void installation_solids(const bake_source& src, int c, int r, std::vector<structure_solid>& out);

/// BL-1957: whether tile @p i is laid from its tile drawing (tile_assets.hpp) - a land tile with a road
/// or a settlement whose drawing files are present. Its roads are then the drawing's, not the route
/// pass's, and what the drawing stands comes through installation_solids.
bool tile_drawn(const bake_source& src, std::size_t i);
namespace tile_assets { struct drawing; }
/// BL-1957: tile @p i's drawing (tile_assets.hpp plan_drawing). False where it lays nothing.
bool tile_drawing(const bake_source& src, std::size_t i, tile_assets::drawing& d);

/// One road arm as a tile drawing paints it, tile-relative: from its side's midpoint inward, or side to
/// side where two sides join in one curve.
struct road_path
{
    std::uint8_t tier = 0;               ///< k_route_track .. k_route_rail.
    bool ends_inside = false;            ///< Its last point is a junction or a dead end, not a side.
    std::vector<float> x, y;
};
/// The roads of tile @p i as its drawing paints them, bottom first, appended to @p out: the ONE path the
/// Logistics lens strokes on a drawn tile. False, nothing appended, where tile_drawn is false.
bool tile_road_paths(const bake_source& src, std::size_t i, std::vector<road_path>& out);

/// How far the works on raster tile @p i dig the ground down at tile-relative (@p x, @p y):
/// an open pit, or a town sunk in a crater. 0 for every other tile.
float installation_dug(const bake_source& src, std::size_t i, float x, float y);

} // namespace ui::ground
