#include "body_surface_canvas.hpp"
#include "stat_grid.hpp" // unit_seen_by_player: a sighted rival's counter bars
#include "battle_viewer.hpp" // BL-1750: toggle_battle_viewer - the battle mark's press
#include "ui_scale.hpp" // BL-1495: px, px_const
#include "diplomacy_ledger.hpp" // open_declaration — the right-click declare-and-attack
#include "text_fit.hpp"
#include "core/gpu_effects.hpp" // BL-1655: the ground draws through the shader seam
#include "core/ground_slice_3d.hpp" // BL-1665: the 3D slice beside the frame HUD

#include "construction_panel.hpp" // the build-progress circle and its site card (Ben, 2026-10-26)
#include "construction_sites.hpp" // site_press_refusal: why a press with a building chosen placed nothing
#include "format.hpp"             // fmt::abbreviate, the table's own figure on the map
#include "entity_summary.hpp"
#include "highlight.hpp"
#include "hover_card.hpp"
#include "hover_content.hpp"
#include "hex_render.hpp"
#include "front_view.hpp"      // BL-1427: the player's fronts, cached, with their edges
#include "icons.hpp"
#include "logistics_chain.hpp" // the Logistics lens's rail and sea legs (Ben, 2026-10-25)
#include "tile_inspector.hpp"   // history_view_tectonics (BL-660 routing)
#include "market_ledger.hpp" // market_city_name (Market lens catchment key, BL-015)
#include "nav_pane.hpp"
#include "player_side.hpp"     // is_player_side / owner_display_name (BL-1443 right-click orders)
#include "presentation.hpp"
#include "road_tool.hpp"        // BL-1370: the crossings an armed road press may reach
#include "shell_metrics.hpp"     // right chrome column + minimap rect (BL-533 legend home)
#include "ground_bake.hpp"
#include "route_paint.hpp"       // BL-1730: the Logistics lens strokes the bake's own route pieces
#include "structure_stamps.hpp" // installation_stack_spots: hover the structure under the pointer
#include "world/battle_system.hpp" // first_battle_in (BL-469 battle rung)
#include "world/economy_system.hpp" // march_hop_fraction: the glide reads the march's own bank (BL-1507)
#include "world/hex_neighbors.hpp"   // canonical odd-r neighbour offsets (BL-363)
#include "world/logistics.hpp"       // intra_body_path (convoy vision beam, BL-152)
#include "world/logistic_points.hpp" // BL-1352: the Throughput lens reads the REAL sources
#include "world/market_clearing.hpp" // market_for_tile (Scarcity catchment, prices)
#include "world/placement_rules.hpp"
#include "world/space_effects.hpp"   // BL-1586: the Observation satellite's vision lift
#include "wing_card.hpp"          // BL-1450: the wing right-click assignment
#include "ship_card.hpp"          // BL-1534: the ship right-click order
#include "world/air_combat.hpp"     // BL-1450: wings, their airbase tile
#include "world/stance.hpp"           // is_hostile: right-click attack vs declare (BL-1443)
#include "world/river_generation.hpp"   // BL-1340: hex_side_for_offset — a road draws across its edge
#include "world/survey_system.hpp"   // survey_tile_visible (region mask, BL-067)
#include "prospect_view.hpp"          // BL-1610: deposits hidden until prospected
#include "world/workforce.hpp"       // workforce_efficiency (Population lens, BL-069)

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <SDL3/SDL_stdinc.h> // SDL_getenv: the pass meter's off-by-default flag
#include <SDL3/SDL.h>        // the 3D ground's drape: render targets and SDL_RenderGeometry
#include <imgui_internal.h> // ImDrawListSharedData: the static stroke cache re-emits ImGui-tessellated strokes (BL-1260)

namespace ui {

namespace {

// ---------------------------------------------------------------------------
// The vector-layer pass meter (off by default; PLANETARY.md § Draw-loop cost
// model). IO_CANVAS_PASS_LOG=1 charges every map pass its emitted vertices and
// its CPU time, and prints the per-frame mean every 120 frames:
//   CANVAS_PASS draw_r 6.3 lens 0 frames 120 vtx 12345 | fill 1.20ms 4000v | ...
// A running cursor, not nested scopes: `mark(p)` charges everything since the
// previous mark to pass p, so instrumenting a section is one line at its end.
// ---------------------------------------------------------------------------
struct canvas_pass_meter
{
    enum pass : int { setup, ground, shade, tile_misc, fill,
                      lens_marks, roads, lanes, border_rule, player_ring, markers,
                      outline, post, stat, count };
    static constexpr const char* k_names[count] = {
        "setup", "ground", "shade", "tile", "fill", "lensmk",
        "roads", "lanes", "brule", "pring", "markers", "outline", "post", "static" };

    bool        on = false;
    double      ms[count]  = {};
    long long   vtx[count] = {};
    long long   vtx_total  = 0;
    long long   static_builds = 0; ///< static stroke buckets (re)built this tally (BL-1260)
    int         frames     = 0;
    float       last_r     = -1.0f;
    int         last_lens  = -1;
    std::chrono::steady_clock::time_point t;
    int         v = 0;

    /// The top of the canvas draw: everything up to the first mark is `setup`.
    void start(ImDrawList* dl)
    {
        if (!on) return;
        t = std::chrono::steady_clock::now();
        v = dl->VtxBuffer.Size;
    }
    /// Once the zoom and lens are known: a new (radius, lens) starts a new tally.
    void begin(float draw_r, int lens)
    {
        if (!on) return;
        if (std::fabs(draw_r - last_r) > 0.25f || lens != last_lens)
        {
            const auto keep_t = t;
            const int  keep_v = v;
            flush();
            t = keep_t;
            v = keep_v;
            last_r = draw_r;
            last_lens = lens;
        }
    }
    void mark(int p, ImDrawList* dl)
    {
        if (!on) return;
        const auto now = std::chrono::steady_clock::now();
        ms[p]  += std::chrono::duration<double, std::milli>(now - t).count();
        vtx[p] += dl->VtxBuffer.Size - v;
        t = now;
        v = dl->VtxBuffer.Size;
    }
    void end(ImDrawList* dl, int v_start)
    {
        if (!on) return;
        vtx_total += dl->VtxBuffer.Size - v_start;
        if (++frames >= 120)
            flush();
    }
    void flush()
    {
        if (frames > 0)
        {
            const double f = static_cast<double>(frames);
            double tot = 0.0;
            for (double x : ms) tot += x;
            std::printf("CANVAS_PASS draw_r %.1f lens %d frames %d vtx %lld cpu %.2fms",
                        last_r, last_lens, frames,
                        static_cast<long long>(static_cast<double>(vtx_total) / f), tot / f);
            for (int p = 0; p < count; ++p)
                if (ms[p] / f >= 0.005 || vtx[p] > 0)
                    std::printf(" | %s %.2fms %lldv", k_names[p], ms[p] / f,
                                static_cast<long long>(static_cast<double>(vtx[p]) / f));
            std::printf(" | static builds %lld\n", static_builds);
            std::fflush(stdout);
        }
        *this = canvas_pass_meter{ on };
        last_r = -1.0f;
    }
};

canvas_pass_meter& pass_meter()
{
    static canvas_pass_meter m = [] {
        canvas_pass_meter pm;
        const char* e = SDL_getenv("IO_CANVAS_PASS_LOG");
        pm.on = e && *e && e[0] != '0';
        return pm;
    }();
    return m;
}

/// The construction-suitability wash's terrain test: tile-level `can_place`,
/// plus the world-level terrain gate of the two deposit-agnostic extraction
/// routes, which `can_place` passes through for `can_place_in_world` to
/// enforce — the Well on fresh water (BL-1198) and the Fishing Wharf on the
/// coast (BL-168). Without it the wash lit every land tile for a water or
/// agricultural_produce target. Tech, reach and the province ceiling stay out:
/// the wash shows ground, as it always has.
bool suitability_placeable(const world& w, entity_id id, const tile_component& tile,
                           building_type bt, resource_type target)
{
    if (!placement_rules::can_place_site(tile, bt, target)) // BL-1522: the door's check, rig included
        return false;
    if (bt != building_type::extraction_site
        || tile.resource_deposit[static_cast<std::size_t>(target)] > 0.0f)
        return true;
    if (target == resource_type::water)
        return placement_rules::is_fresh_water_adjacent(w, id);
    if (target == resource_type::agricultural_produce)
        return placement_rules::is_coastal(w, id);
    return true;
}

constexpr float kSqrt3 = 1.7320508f;
constexpr float kPi    = 3.14159265f;

// Zoom is normalised to grid height: at zoom = 1 the grid fills kFitMargin of the
// canvas height.
constexpr float kFitMargin       = 0.95f; // grid fills 95% of the canvas height at zoom = 1
// The top of the ladder (Ben, 2026-11-05, with the 96 px master): the top rung
// draws ~94.6 px at the reference 1720x1080 window (5.533 px of radius per unit
// of zoom), just under the master's 96, so no rung magnifies. The ladder halves
// from it, so every rung reads its level at about 1:1 (RENDERING.md § Level of
// detail), and the floor is whatever four halvings leave: ~5.9 px. 17.1 rather
// than 17.35 (exactly 96) keeps a 4K-height window's low rungs just under a level
// too (11.17 px per zoom: 11.94, 23.9, 47.8, 95.5), where 17.25 put them just past
// it, each reading the next level up at 2:1 with twice the chunks on the GPU.
//
// That floor is wider than the 2026-08-12 zoom-out cap, which restricted the
// widest view to 0.7x the old maximum extent (zoom ~1.253) because the full-grid
// view lagged on the 3x map. As a share of that old extent it is now ~0.82x. The
// default framing (4/3, view_nav.cpp) still sits above the floor.
constexpr float kMaxZoom         = 17.1f;
constexpr float kMinZoom         = kMaxZoom / 16.0f; // 1.06875

/// Rungs on the stepped x2 zoom ladder (Ben, 2026-09-01): kMinZoom * 2^k for
/// k = 0..k_zoom_rungs-1. kMinZoom * 16 == kMaxZoom: the ladder spans its range
/// in 5 steps.
constexpr int k_zoom_rungs = 5;

/// BL-1653 (animated zoom step): how long the drawn zoom takes to reach a new rung
/// (RENDERING.md § Level of detail, "A step glides").
constexpr float k_glide_seconds = 0.18f;

// terrain_colour, hex_vertices, and hex_local_centre now live in ui/hex_render.hpp
// (shared with the Selection band's zoomed tile-neighbourhood view, BL-194) so both
// surfaces draw from one terrain palette and one hex geometry rather than diverging.

/// Per-channel linear blend of two opaque colours: result = a·(1−t) + b·t, alpha
/// forced opaque. Used by the Resource lens to composite a deposit hue over terrain
/// at a magnitude-driven opacity, and by the Market lens's diverging wash.
ImU32 lerp_colour(ImU32 a, ImU32 b, float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    const float u = 1.0f - t;
    auto ch = [](ImU32 c, int shift) -> float { return static_cast<float>((c >> shift) & 0xFFu); };
    const int r = static_cast<int>(ch(a, IM_COL32_R_SHIFT) * u + ch(b, IM_COL32_R_SHIFT) * t);
    const int g = static_cast<int>(ch(a, IM_COL32_G_SHIFT) * u + ch(b, IM_COL32_G_SHIFT) * t);
    const int bl= static_cast<int>(ch(a, IM_COL32_B_SHIFT) * u + ch(b, IM_COL32_B_SHIFT) * t);
    return IM_COL32(r, g, bl, 255);
}

// ---------------------------------------------------------------------------
// BL-511 — the province as the rendered and selected unit
// ---------------------------------------------------------------------------
// Geometry is still per hex. What changed is that a hex's fill is blended into
// its province's, so the seams inside a province disappear and the four-tile
// cell reads as one soft shape that still carries its real terrain mixture.
// The two tables below are the whole geometric argument, so they live together.
//
// Vertex i sits at angle 30 + 60i (hex_vertices), and hex_neighbors' side order
// is 0=E, 1=NE, 2=NW, 3=W, 4=SW, 5=SE — i.e. sides at 0, 300, 240, 180, 120, 60
// degrees with y down. Each corner therefore falls exactly between two sides,
// and each side spans exactly two corners.

/// The two sides sharing hex corner i. Read by the blend: a corner takes the
/// mean of this tile and its corner-sharing same-province neighbours.
constexpr int k_corner_sides[6][2] = { {0,5}, {5,4}, {4,3}, {3,2}, {2,1}, {1,0} };

/// The two corners spanning hex side s. Read by the province-edge pass: an edge
/// toward a different province is stroked between these two vertices.
constexpr int k_side_verts[6][2] = { {5,0}, {4,5}, {3,4}, {2,3}, {1,2}, {0,1} };

/// How far a blended corner travels from the tile's OWN fill toward the mean of
/// its blending neighbours. `1.0` is the flat mean — the full-strength blend;
/// `0.0` is no blend at all, every hex flat.
///
/// NAMED FOR LAND, NOT FOR PROVINCES, and the name is the point. BL-511 blended
/// a hex into its PROVINCE, stopping at the cell boundary. BL-514 removed that
/// stop (Ben, 2026-08-22: *"blur should cross province borders"*), so what is
/// dialled here is a **land-wide continuous field** — the corner mean below has
/// no province-match term and must not get one back. `ns.blend` carries the only
/// exclusions that remain, and they are not about provinces.
///
/// BL-597, Ben 2026-08-24: *"Just reduce the amount of smearing so it looks less
/// blurred."* The blend STAYS — it is doing something wanted (land reads as one
/// continuous field rather than a wireframe of seams) and was simply doing too
/// much of it. So this is a MAGNITUDE, not a mechanism change: none of the three
/// offered redesigns (drop it, confine it to the seam, invert it) was taken, and
/// a constant is far cheaper to tune by eye than a pass is to replace.
///
/// Read the chain and it is not a reversal of the original design: BL-511 blended
/// inside a province, BL-514 widened it across the whole landmass, and this is
/// Ben seeing the result of THAT widening at working zoom and pulling it back.
///
/// The value is Ben's eye in the live app, not a derived bound — 0.35 is the
/// starting point the ruling names. `1.0` must reproduce the pre-BL-597 render
/// byte for byte, which is the guard this constant is checked against
/// (`scripts/verify/zoom_ladder.lua`).
constexpr float k_land_blend_strength = 0.35f;

// ---------------------------------------------------------------------------
// BL-601 — the national border band (plain-canvas chrome, no longer a lens)
// ---------------------------------------------------------------------------
// HARD EDGES ONLY (BL-1292; Ben, 2026-10-10: "a lot of visual clutter when many
// nations border each other. One fix would be removing shading inside national
// borders, and just go with the hard edges"). A nation reads as a BORDERED
// REGION: its identity colour is the inset boundary stroke and nothing else —
// no tile is tinted by its nation (the inward falloff wash of 2026-08-24 is
// retired). PLANETARY.md § The national border band.
//
// TWO NEIGHBOURS MEETING MUST NEVER BLEND INTO A THIRD COLOUR: the stroke is
// inset into each nation's own side (k_border_stroke_inset), so a frontier is
// two parallel rules and no pass ever averages two nations' hues.

/// How far the stroke's colour is pulled toward its own luma before drawing —
/// the "muted colour palette" ruling (Ben, 2026-09-01). The border-corridor
/// hover label keeps the full identity colour, because a label must be read,
/// not weighed.
constexpr float k_border_mute = 0.55f;

/// Mute a nation identity colour for the stroke: desaturate toward its own luma
/// by k_border_mute and sit it down slightly, so the rule reads as a claim on
/// the ground rather than as chrome over it.
inline ImU32 muted_nation_colour(ImU32 nc)
{
    const float r = static_cast<float>((nc >> IM_COL32_R_SHIFT) & 0xFFu);
    const float g = static_cast<float>((nc >> IM_COL32_G_SHIFT) & 0xFFu);
    const float b = static_cast<float>((nc >> IM_COL32_B_SHIFT) & 0xFFu);
    const float luma = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    auto ch = [&](float v) {
        return static_cast<int>((v + (luma - v) * k_border_mute) * 0.92f);
    };
    return IM_COL32(ch(r), ch(g), ch(b), 255);
}

/// Resource lens ground (Ben, 2026-10-04): a WHITE WASH that keeps a ghost of the
/// terrain. The tile is desaturated toward its own luma, then pulled most of the way to
/// a pale wash colour (warm off-white on land, pale blue-grey on water so the coastline
/// survives). The deposits, drawn solid with a dark rim, are then the only saturated
/// and the only dark-edged thing on the map.
constexpr float k_resource_ground_desat = 0.80f;
constexpr float k_resource_ground_wash  = 0.72f;

inline ImU32 washed_resource_ground(ImU32 c, bool water)
{
    const float r = static_cast<float>((c >> IM_COL32_R_SHIFT) & 0xFFu);
    const float g = static_cast<float>((c >> IM_COL32_G_SHIFT) & 0xFFu);
    const float b = static_cast<float>((c >> IM_COL32_B_SHIFT) & 0xFFu);
    const float luma = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    const float wr = water ? 206.0f : 244.0f;
    const float wg = water ? 216.0f : 242.0f;
    const float wb = water ? 230.0f : 236.0f;
    auto ch = [&](float v, float w) {
        const float d = v + (luma - v) * k_resource_ground_desat;
        return static_cast<int>(d + (w - d) * k_resource_ground_wash);
    };
    return IM_COL32(ch(r, wr), ch(g, wg), ch(b, wb), 255);
}

// --- A lens washes the rendered ground (BL-1250; LENSES.md § A lens washes the
// rendered ground) ---------------------------------------------------------------
// Under a lens the baked ground stays; each lens's per-tile answer is a translucent
// wash over it in the tile's own geometry. ONE strength per lens family, set by eye
// against the lens_modes / owner_multi_select captures:
//
//   CATEGORICAL (Corporation, Company, Market, Continent, Resource deposits) — a
//   hue says WHICH, and a hue reads at a lower alpha than a value does, because the
//   eye separates hues even over textured ground; the structures, forms and rivers
//   beneath must still read through, so the wash stays under half.
//   SEQUENTIAL (Population, Throughput, Scarcity) — a ramp says HOW MUCH,
//   and a value read needs more of the ramp colour over the ground's own light and
//   dark: a little stronger. Where a sequential lens's old blend already scaled with
//   its value (Scarcity), the value scales this alpha the same way.
constexpr float k_lens_wash_categorical = 0.46f;
constexpr float k_lens_wash_sequential  = 0.54f;
/// BL-1656 (lens lookup): the soft edge of a lens wash drawn by the lens_wash shader,
/// in canonical units (the hex circumradius is 1). Two washes meet half and half on
/// the shared side and reach their own colour this far inside; a wash's rim fades
/// over the same band. The no-shader path keeps hard hex edges.
constexpr float k_lens_edge_band = 0.13f;
/// BL-1660 (shader water): the open-water glint's peak alpha over the baked water.
constexpr float k_water_glint_strength = 0.55f;
/// BL-1659 (live grade shader): the band, in canonical units, over which the
/// draw-time land lift fades across a land/water hex side (NR-1232 option D: the
/// land weight is per tile, so the lift's shore is the hex side, softened).
constexpr float k_lift_edge_band = 0.10f;
/// BL-1658 (close-zoom detail layer; RENDERING.md § Level of detail): the detail
/// texture's luminance swing at its extremes, its repeat in canonical units, and the
/// drawn hex radii (px) it fades in over - none at the 24 px rung, full from 48 px.
/// Ben, 2026-11-16: doubled in swing and size ("not really seeing" the first cut).
constexpr float k_detail_strength = 0.18f;
constexpr float k_detail_period   = 4.0f;
/// The fine layer over it (Ben, 2026-11-15: "two scales"): its own swing and a repeat a
/// quarter of the coarse one. The shader fades it out where its texels shrink below the
/// pixel; at this repeat it shows fully at both of the closest rungs.
constexpr float k_detail_fine_strength = 0.14f;
constexpr float k_detail_fine_period   = 2.0f; // 256 px over 2 units (Ben, 2026-11-16)
constexpr float k_detail_r_none   = 24.0f;
constexpr float k_detail_r_full   = 48.0f;
/// BL-1658 (close-zoom detail layer), the relief (Ben, 2026-11-16: "draw-time relief: lit
/// bumps on a smooth height field, with short shadows"; RENDERING.md § Level of detail,
/// "The ground has relief"): each family's coarse bump height (full swing; vegetation,
/// forest, arid, rock), the fine layer's share of it, and a mountain's multiple. The 3D
/// pass reads them. Calibration, tuned by eye.
constexpr float k_bump_vegetation     = 0.04f;
constexpr float k_bump_forest         = 0.08f;
constexpr float k_bump_arid           = 0.03f;
constexpr float k_bump_rock           = 0.10f;
constexpr float k_bump_fine_share     = 0.3f;
constexpr float k_bump_mountain_mul   = 2.5f;  // a mountain tile's bumps stand this much taller
/// Tiles read on their own (Ben, 2026-11-16: families looked alike and neighbours ran on
/// as wallpaper): each tile reads the textures at its own offset, takes its own tone
/// (full swing of the detail term), and each family carries its own strength.
constexpr float k_tile_tone_swing     = 0.10f;
constexpr float k_fam_vegetation      = 0.8f;
constexpr float k_fam_forest          = 1.3f;
constexpr float k_fam_arid            = 1.0f;
constexpr float k_fam_rock            = 1.25f;
/// The wind: a gust's brightening and each blade's flutter inside it (brightness swings,
/// not a moved lookup: Ben, 2026-11-16, a sway "looks more like the ground is warping"),
/// sand's creep (canonical units a second), and each family's share. Calibration.
constexpr float k_gust_brighten       = 0.06f;
constexpr float k_blade_flutter       = 0.12f;
constexpr float k_sand_creep          = 0.008f;
constexpr float k_wind_vegetation     = 1.0f;
constexpr float k_wind_forest         = 0.6f;
/// BL-1661 (far-zoom cartographic map; RENDERING.md § Level of detail, "The farthest rung
/// is a flat map"): the map's weight rises from none at a drawn hex radius of 16 px to
/// full at 6 px (a third at the 12 px rung); paper, the share of a nation's colour on its
/// land, flat water, and the ink half-widths in screen px.
constexpr float k_map_r_none        = 16.0f;
constexpr float k_map_r_full        = 6.0f;
constexpr float k_map_nation_share  = 0.45f;
constexpr ImU32 k_map_paper         = IM_COL32(216, 205, 178, 255);
constexpr ImU32 k_map_water         = IM_COL32(46, 84, 132, 255);  // Ben, 2026-11-16: "a deeper blue"
constexpr float k_map_coast_half_px = 0.75f;
constexpr float k_map_river_half_px = 0.5f;

/// BL-1658: a tile's detail family (the channel of the detail texture): 0 vegetation,
/// 1 forest, 2 arid, 3 rock - its cover first, its substrate when bare.
int detail_family(const tile_component& t)
{
    switch (t.cover)
    {
    case terrain_cover::grass: case terrain_cover::scrub: case terrain_cover::marsh: return 0;
    case terrain_cover::forest: return 1;
    case terrain_cover::dunes: case terrain_cover::ash: case terrain_cover::salt: return 2;
    case terrain_cover::snow: case terrain_cover::urban: return 3;
    case terrain_cover::none: break;
    }
    switch (t.substrate)
    {
    case terrain_substrate::sedimentary: return 0;
    case terrain_substrate::barren: return 2;
    default: return 3;
    }
}
/// The Resource lens's no-deposit ground: its ruled white wash (Ben, 2026-10-04,
/// "the white wash should still exist") over the bake, paler than the fill path's
/// 72% so the ground's forms survive under it while the deposits stay the only
/// saturated thing.
constexpr float k_resource_ground_wash_alpha = 0.50f;

/// @p c's RGB at alpha @p a (0..1).
inline ImU32 with_alpha(ImU32 c, float a)
{
    const int ai = static_cast<int>(std::lround(std::clamp(a, 0.0f, 1.0f) * 255.0f));
    return (c & ~IM_COL32_A_MASK) | (static_cast<ImU32>(ai) << IM_COL32_A_SHIFT);
}

// --- The close-zoom seam (BL-1251 part 5; RENDERING.md § The grid rule) ---------
// At the two closest rungs only, a faint line between neighbouring tiles: a
// low-alpha BLACK stroke, so it is the ground under it darkened, never a colour of
// its own. Keyed on the drawn radius: 40 px sits between rung 2 (~24 px) and rung 3
// (~48 px) at the reference 1720x1080 window.
constexpr float k_seam_min_drawn_r = 40.0f;
constexpr float k_seam_alpha       = 0.16f;

/// Scale applied to the stroke — its alpha AND its thickness — where an edge
/// faces UNCLAIMED ground rather than another nation (Ben, 2026-08-24: "reduce
/// the border band on edges facing unclaimed ground").
///
/// Both kinds of edge are still borders — a coastline is where a nation stops —
/// but they are not the same claim, and drawing them at the same weight made the
/// band read as heavy on exactly the nations that have the most of it: a country
/// of small islands is nearly all frontier. Resolved PER EDGE — a headland facing
/// the sea on three sides and a neighbour on the fourth draws three light rules
/// and one full one.
constexpr float k_border_unclaimed_scale = 0.40f;

/// The boundary stroke is INSET toward the drawing tile's own centre by this
/// fraction of the circumradius, rather than laid along the shared edge. That is
/// what keeps two neighbours' colours apart: each nation paints a rule just
/// inside its own side of the frontier, so a border reads as two parallel
/// coloured lines with the seam between them — never one line of a mixed hue.
constexpr float k_border_stroke_inset = 0.18f;
constexpr float k_border_stroke_px    = 2.2f;

/// Hit corridor half-width, in screen pixels, around each drawn boundary
/// segment. The drawn stroke is a line and a line is not clickable at play zoom
/// (Ben's ruling on the nation-ledger route), so the band carries a real hit
/// width that is independent of how thick it is drawn.
///
/// CAPPED AS A FRACTION OF THE HEX as well, because a fixed pixel width is only
/// thin at close zoom. A frontier tile can face several foreign neighbours at
/// once, so its corridors ring most of its rim; at play zoom that still leaves
/// the middle of the hex selecting the tile, but a 7 px corridor on a 17 px
/// inradius would swallow the tile whole. The effective width is therefore
/// min(k_border_hit_px, draw_r * k_border_hit_frac) — 7 px wherever a hex is
/// large enough to spare it, and proportional below that.
constexpr float k_border_hit_px   = 7.0f;
constexpr float k_border_hit_frac = 0.18f;

/// `hex_vertices` (hex_render.cpp) off a table: the same six angles through the
/// same float cos/sin, computed once rather than twelve trig calls per hex per
/// wrap copy (the 60 fps budget, PLANETARY.md § Draw-loop cost model). The
/// output is bit-identical — the table holds exactly the values the loop would
/// have computed, and the multiply-add is the same expression.
void hex_verts_fast(ImVec2 out[6], float cx, float cy, float r)
{
    static const std::array<ImVec2, 6> unit = [] {
        std::array<ImVec2, 6> u{};
        for (int i = 0; i < 6; ++i)
        {
            const float angle = kPi / 6.0f + kPi / 3.0f * static_cast<float>(i);
            u[static_cast<std::size_t>(i)] = { std::cos(angle), std::sin(angle) };
        }
        return u;
    }();
    for (int i = 0; i < 6; ++i)
        out[i] = { cx + r * unit[static_cast<std::size_t>(i)].x,
                   cy + r * unit[static_cast<std::size_t>(i)].y };
}

/// Per-tile shade, computed one pass ahead of the draw loop so a tile's
/// neighbours' colours are in hand when its corners are blended.
struct tile_shade
{
    ImU32    fill     = 0;      ///< The tile's final composited colour.
    uint32_t province = 0;      ///< Owning province id; 0 = ocean / unpartitioned.
    bool     blend    = false;  ///< Whether this tile joins its province's blend.
    bool     province_known = false; ///< `province` was looked up (the bake skips it).
};

/// Per-channel mean of @p n opaque colours. The blend's only arithmetic: a
/// corner shared by k same-province tiles takes the mean of their fills, which
/// is what makes the gradient express the MIXTURE rather than a winner.
ImU32 mean_colour(const ImU32* c, int n)
{
    if (n <= 0) return IM_COL32(0, 0, 0, 255);
    int r = 0, g = 0, b = 0;
    for (int i = 0; i < n; ++i)
    {
        r += static_cast<int>((c[i] >> IM_COL32_R_SHIFT) & 0xFFu);
        g += static_cast<int>((c[i] >> IM_COL32_G_SHIFT) & 0xFFu);
        b += static_cast<int>((c[i] >> IM_COL32_B_SHIFT) & 0xFFu);
    }
    return IM_COL32(r / n, g / n, b / n, 255);
}

/// Does @p m's field blend across a province, or must it stay crisp per tile?
///
/// THE PER-LENS REDUCTION IS A DECISION, NOT A DEFAULT (BL-511, requirement R3).
/// The full table with the reasoning for each mode is in PLANETARY.md § Province
/// grain; this is its executable half. Two lenses blend because their field is a
/// continuous property of the ground itself. Every other mode refuses, and the
/// refusals are the interesting half:
///
///   - CATEGORICAL fields (country, continent) must not blend: the mean of two
///     nation colours is a third nation's colour, and the mean of two plate
///     colours is a plate that does not exist. A province straddling a border is
///     a real fact the lens exists to show.
///   - CATCHMENT fields (market, scarcity) are already coarser than a province;
///     blending would soften the catchment boundary the lens is about.
///   - SPARSE fields (the retired corporation and industry lenses) were attributes of one
///     building on one tile. Smearing a point value over the empty ground beside
///     it is exactly the "one tile's value standing for the whole province"
///     defect — so these reduce per PROVINCE instead (see the uniform pass), not
///     per vertex.
///   - Population draws a per-tile DOT, not a fill, so there is no fill to blend.
///   - Reach and Supply-routes are body-level and paint no tile fill at all.
bool lens_blend_mode(overlay_mode m)
{
    // BL-532 (Ben, 2026-08-22): "lenses should not revert to render each tile in
    // the previous mode, we can keep the province view."
    //
    // This OVERRULES the categorical and catchment refusals documented above,
    // knowingly — Ben was asked whether Country and Continent should fill
    // uniformly per province (inventing no colours) or blend across province
    // vertices like everything else, and chose to blend. The objection is not
    // withdrawn, only outranked: the mean of two nation colours IS a third
    // nation colour, so Country can tint a province toward a neighbour it does
    // not belong to. If that reads wrong in play it goes back to Ben (BL-532),
    // rather than being quietly reinstated here.
    //
    // The SPARSE lenses are deliberately still absent, and that is not a partial
    // application of the ruling. Corporation and Production (both since retired)
    // reduced per province and filled it flat (see the uniform pass), so they
    // ALREADY kept the province view that the ruling asks for — vertex-blending
    // them on top would spread one works' value onto the empty ground beside it,
    // which is the one defect the province grain exists to remove. Population,
    // Opportunity, Reach and Supply-routes paint no tile fill to blend at all.
    switch (m)
    {
        case overlay_mode::none:
        case overlay_mode::resource:
        case overlay_mode::continent:
        case overlay_mode::market:
        case overlay_mode::scarcity:  return true;
        default:                      return false;
    }
}

/// Emit @p verts as a 6-triangle fan with per-corner colours — the blend's draw
/// call. ImDrawList's AddConvexPolyFilled is flat-colour only, so the fan is
/// written through the Prim* API. 7 vertices / 18 indices against the ~10 an
/// anti-aliased 6-gon costs, so this is not a regression on the measured
/// vertex budget (BL-269).
void prim_blended_hex(ImDrawList* dl, const ImVec2 verts[6], ImVec2 centre,
                      ImU32 centre_col, const ImU32 corner_col[6])
{
    // The white-pixel UV via the PUBLIC accessor: ImDrawList::_Data points at
    // ImDrawListSharedData, which is only a forward declaration outside
    // imgui_internal.h, so reading TexUvWhitePixel off it does not compile here.
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    dl->PrimReserve(18, 7);
    const unsigned int base = dl->_VtxCurrentIdx;
    dl->PrimWriteVtx(centre, uv, centre_col);
    for (int i = 0; i < 6; ++i)
        dl->PrimWriteVtx(verts[i], uv, corner_col[i]);
    for (int i = 0; i < 6; ++i)
    {
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(base));
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + i));
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + ((i + 1) % 6)));
    }
}

/// The intra-body reach fog's wash (BL-151/152/154): dim a colour toward the fog dark
/// by how little the player sees the tile — `vision` 1 = fully lit, 0 = unreached.
/// Alpha is preserved (lerp_colour forces opaque, which would change how a translucent
/// road span reads). Every layer the fog covers goes through this one function — the
/// lens fill and, since BL-185, the road spans — so the fog reads as a single wash
/// rather than a dark ground with brightly-lit roads laid over it.
/// The activity fog's strength: how far unseen ground is washed toward near-black.
/// 0.5 until 2026-10-10; Ben, walking the it3 C-F palette: "lighten the fog to 20%,
/// it's too dark" (DISCOVERY.md § The two fogs).
constexpr float k_fog_strength = 0.2f;

ImU32 fog_dim(ImU32 c, float vision)
{
    if (vision >= 1.0f)
        return c;
    const ImU32 alpha = (c >> IM_COL32_A_SHIFT) & 0xFFu;
    const ImU32 dim   = lerp_colour(c, IM_COL32(8, 10, 16, 255), k_fog_strength * (1.0f - vision));
    return (dim & ~(0xFFu << IM_COL32_A_SHIFT)) | (alpha << IM_COL32_A_SHIFT);
}

/// ROUTE STROKE WIDTHS, one named constant per tier (RENDERING.md § Roads and sea
/// lanes; Ben, 2026-10-03: "make them thinner"). These are the DRAWN network's weights —
/// the Throughput lens's full-weight network at every rung (BL-1257) and the vector
/// fallback's — not the painted roads, which are thin threads in the bake
/// (route_paint.hpp k_route_width). Each is the stroke width as a fraction
/// of the drawn hex circumradius, which is floored at 10 px before it is applied so
/// the tiers stay apart on the whole-grid view. Half the widths the straight-segment
/// roads used (0.12 / 0.18 / 0.24); the 1 : 1.5 : 2 ladder between the tiers is kept,
/// so Track, Road and Highway still read as three weights.
constexpr float k_road_width_track   = 0.06f;
constexpr float k_road_width_road    = 0.09f;
constexpr float k_road_width_highway = 0.12f;
/// A sea lane's one rung (LOGISTICS.md § 4b): a soft band a little under a Highway,
/// told apart from the road ladder by its sea blue rather than by weight.
constexpr float k_lane_width         = 0.10f;
/// Below this DRAWN hex radius a road or lane curve takes the wide-rung LOD: one
/// stroke per curve, two segments a half (chords at the coarse fill), no apex
/// joint (RENDERING.md § Roads and sea lanes; the 60 fps budget, Ben 2026-10-09).
/// 20 px sits between the second rung (~13 px) and the third (~27 px). The drawn
/// network itself is the Throughput lens's (and the vector fallback's): on the plain
/// canvas a road or lane over baked ground is painted into the bake at every rung,
/// never drawn (BL-1292; Ben, 2026-10-10).
constexpr float k_route_lod_radius_px = 20.0f;

/// Building silhouette radius as a fraction of the hex circumradius — since BL-1241
/// (structures baked) used ONLY by the construction ghost, the one place a building
/// glyph still draws on this canvas (an armed placement is chrome, not ground).
/// The silhouette scales to the hex rather than being a small pin on it; the value leaves the
/// lower-right corner free for the owner emblem tag and keeps the widest glyph (the
/// square) inside the hexagon's inradius. Shared with the construction ghost so the
/// armed preview matches what actually lands.
///
/// BL-596 removed the *plate* this silhouette used to stand on — a built tile no
/// longer swaps its hex out for an owner-tinted fill. The glyph now draws over live
/// ground, so its legibility rests on its own dark outline against a live background,
/// which is what the icon vocabulary is for (ICONS.md § Shared conventions).
constexpr float kBuiltSilhouetteScale = 0.48f;

/// Shared red→yellow→green ramp for every "red to green" lens (Opportunity,
/// Population/workforce, Production). `t` in [0, 1]: 0 = red (low), 0.5 = yellow
/// (mid), 1 = green (high). Routing all these lenses through one helper keeps a
/// mid value reading **yellow** rather than the muddy brown a direct red→green
/// blend (or the former grey neutral) produces. Ben's directive 2026-07-10.
ImU32 ryg_colour(float t)
{
    constexpr ImU32 red    = IM_COL32(216, 100,  96, 255);
    constexpr ImU32 yellow = IM_COL32(228, 200,  84, 255);
    constexpr ImU32 green  = IM_COL32(110, 200, 120, 255);
    t = std::clamp(t, 0.0f, 1.0f);
    return t < 0.5f ? lerp_colour(red,    yellow, t * 2.0f)
                    : lerp_colour(yellow, green,  (t - 0.5f) * 2.0f);
}

/// Paint the lens chrome region's panel — fill, border, and the input blocker — and
/// hand back its rect. Shared by BOTH key families (BL-602), which is the whole point:
/// there is one region, so there is one function that opens it.
///
/// The BLOCKER is a full-region empty ImGui window. The panel paints through a draw
/// list, which draws pixels and nothing else — it registers no window, so
/// `io.WantCaptureMouse` stays false over it, and `app.cpp` derives the canvas's
/// `primary_input` from exactly that flag. Without it, a press on the legend ALSO
/// lands on the canvas behind it: the measured symptom was clicking the legend header
/// toggling the legend AND selecting whatever tile sat underneath.
///
/// @param want_h Height the caller's content needs; the region caps it (shell_metrics).
/// @param id     Distinct blocker-window id, so two keys never collide on one name.
ui::shell_rect open_lens_chrome(ImDrawList* dl, const ui_state& state, float want_h,
                                const char* id)
{
    const ui::shell_rect r =
        ui::lens_chrome_rect(ImGui::GetIO().DisplaySize, state.time_panel_h, want_h);
    ui::note_lens_chrome(r); // BL-1603: the pinned panel stops above it
    const ImVec2 p0 = { r.x, r.y };
    const ImVec2 p1 = { r.x + r.w, r.y + r.h };
    // OPAQUE. The region is chrome sitting on the minimap's edge, not an overlay on
    // the map, and its neighbour (the minimap box) is opaque too — a translucent fill
    // let terrain hexes read faintly through the panel, which is a milder version of
    // exactly the complaint this region exists to answer (NR-601). Nothing underneath
    // it is worth seeing; the key is.
    dl->AddRectFilled(p0, p1, IM_COL32(18, 18, 24, 255), 4.0f);
    dl->AddRect      (p0, p1, IM_COL32(80, 80, 90, 255), 4.0f);

    ImGui::SetNextWindowPos(p0, ImGuiCond_Always);
    ImGui::SetNextWindowSize({ r.w, r.h }, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.0f);
    constexpr ImGuiWindowFlags bflags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoNav   | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::Begin(id, nullptr, bflags);
    ImGui::End();
    ImGui::PopStyleVar();
    return r;
}

/// Shared chrome for a FIXED-HEIGHT lens key — the gradient bars (Resource, Scarcity,
/// Population) and the Continent swatch list. Opens the one lens chrome
/// region at exactly the height the caller measured and returns the inner top-left and
/// content width via @p out_x / @p out_y / @p out_w.
///
/// These keys have nothing to overflow, so they draw OPEN. The collapse affordance
/// belongs only to the count-driven keys, because a list that grows with the world is
/// the only thing it was ever for (Ben, 2026-08-22, NR-503).
///
/// Drawn on the BACKGROUND list like every other key. The Continent key used to take
/// the foreground list with an opaque fill (BL-376) because at the old flush-left
/// anchor it sat inside the always-open Selection band; the region no longer overlaps
/// any window, so the z-order patch has nothing left to work around and one draw path
/// serves all of them.
void begin_lens_key(ImDrawList* dl, const ui_state& state,
                    float body_h, float pad, float& out_x, float& out_y, float& out_w)
{
    const ui::shell_rect r = open_lens_chrome(dl, state, body_h, "##lens_key_blocker");
    out_x = r.x + pad;
    out_y = r.y + pad * 0.5f;
    out_w = r.w - 2.0f * pad;
}

/// --- Resource lens: the toggled set and the pie split (Ben, 2026-10-04) -------
/// The lens shows a SET of extractable resources at once. A tile carrying one of
/// them fills flat with its colour; a tile carrying several splits into equal pie
/// wedges from the hex centre, in toggle order. The cap is six — one per hex edge.

bool lens_resource_on(const ui_state& state, resource_type r)
{
    return std::find(state.lens_resources.begin(), state.lens_resources.end(), r)
           != state.lens_resources.end();
}

/// Toggle @p r in the Resource lens set. Adding past the cap is refused, not
/// wrapped: the checklist greys the unchecked rows when the set is full.
void toggle_lens_resource(ui_state& state, resource_type r)
{
    auto& v = state.lens_resources;
    const auto it = std::find(v.begin(), v.end(), r);
    if (it != v.end())
        v.erase(it);
    else if (static_cast<int>(v.size()) < ui_state::k_lens_resource_cap)
        v.push_back(r);
}

/// The toggled resources this tile carries (deposit > 0), in toggle order. None on
/// ground whose deposits the player has not prospected (BL-1610, @p pv): the lens,
/// its hit test and its outline all read this, so none can draw a hidden band.
int lens_resources_on_tile(const prospect_view& pv, const ui_state& state, const tile_component& tile,
                           resource_type out[ui_state::k_lens_resource_cap])
{
    int n = 0;
    if (tile.body == pv.body && !pv.readable(tile.grid_x, tile.grid_y))
        return 0;
    for (const resource_type r : state.lens_resources)
    {
        const std::size_t i = static_cast<std::size_t>(r);
        if (i < std::size(tile.resource_deposit) && tile.resource_deposit[i] > 0.0f
            && n < ui_state::k_lens_resource_cap)
            out[n++] = r;
    }
    return n;
}

/// A point on the hex perimeter at parameter @p t in [0, 6]: vertex i (in
/// hex_vertices order) sits at t = i, and t walks the edges between them.
ImVec2 hex_perimeter_point(ImVec2 c, float r, float t)
{
    const int   i  = static_cast<int>(std::floor(t)) % 6;
    const float f  = t - std::floor(t);
    const float a0 = kPi / 6.0f + kPi / 3.0f * static_cast<float>(i);
    const float a1 = a0 + kPi / 3.0f;
    return { c.x + r * ((1.0f - f) * std::cos(a0) + f * std::cos(a1)),
             c.y + r * ((1.0f - f) * std::sin(a0) + f * std::sin(a1)) };
}

/// Which of @p n equal perimeter wedges the offset @p d (pointer minus hex centre)
/// falls in — the inverse of the split draw, so a press lands on the wedge it sees.
int lens_wedge_at(ImVec2 d, int n)
{
    if (n <= 1)
        return 0;
    float th = std::atan2(d.y, d.x) - kPi / 6.0f;
    while (th < 0.0f) th += 2.0f * kPi;
    const int i = std::min(5, static_cast<int>(th / (kPi / 3.0f)));
    const float a0 = kPi / 6.0f + kPi / 3.0f * static_cast<float>(i);
    const ImVec2 a{ std::cos(a0), std::sin(a0) };
    const ImVec2 b{ std::cos(a0 + kPi / 3.0f), std::sin(a0 + kPi / 3.0f) };
    const auto cross = [](ImVec2 p, ImVec2 q) { return p.x * q.y - p.y * q.x; };
    const float den = cross(d, { b.x - a.x, b.y - a.y });
    const float s   = (std::fabs(den) > 1e-6f) ? std::clamp(-cross(d, a) / den, 0.0f, 1.0f) : 0.0f;
    const float t   = static_cast<float>(i) + s;
    return std::min(n - 1, static_cast<int>(t * static_cast<float>(n) / 6.0f));
}

/// Draw @p n pie wedges over a hex of circumradius @p r, wedge k in @p cols[k].
/// Each wedge spans 6/n of the perimeter; with n >= 2 that is at most half the
/// hex, so every wedge is convex at the centre and one filled polygon.
void draw_lens_wedges(ImDrawList* dl, ImVec2 c, float r, const ImU32* cols, int n)
{
    for (int k = 0; k < n; ++k)
    {
        const float t0 = 6.0f * static_cast<float>(k)     / static_cast<float>(n);
        const float t1 = 6.0f * static_cast<float>(k + 1) / static_cast<float>(n);
        ImVec2 pts[10];
        int    m = 0;
        pts[m++] = c;
        pts[m++] = hex_perimeter_point(c, r, t0);
        for (int v = static_cast<int>(std::floor(t0)) + 1; static_cast<float>(v) < t1; ++v)
            pts[m++] = hex_perimeter_point(c, r, static_cast<float>(v));
        pts[m++] = hex_perimeter_point(c, r, t1);
        dl->AddConvexPolyFilled(pts, m, cols[k]);
    }
}

/// The lens-local good selector for the Market and Scarcity lenses (BL-134): both
/// pick "which good" from the same `lens_resource` field, so one combo serves them.
/// The Resource lens left this combo for its own toggled checklist (Ben, 2026-10-04).
/// Now lives at the top of the on-canvas legend (moved off the minimap strip,
/// which the former popup button docked in) — a real scrollable ImGui::BeginCombo,
/// hosted in a small borderless window since the legend itself paints on the
/// background draw list rather than a live ImGui window.
constexpr px_const kLensComboH {22.0f};

void draw_lens_resource_combo(ui_state& state, ImVec2 pos, float w)
{
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize({w, kLensComboH}, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.0f);
    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar  | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoCollapse  | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoNav |
        ImGuiWindowFlags_NoSavedSettings;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::Begin("##lens_key_resource_combo", nullptr, flags);
    ImGui::SetNextItemWidth(w);
    if (ImGui::BeginCombo("##lens_key_resource", presentation_of(state.lens_resource).name))
    {
        for (std::size_t i = 0; i < resource_count; ++i)
        {
            const resource_type r = static_cast<resource_type>(i);
            if (ImGui::Selectable(presentation_of(r).name, r == state.lens_resource))
                state.lens_resource = r;
        }
        ImGui::EndCombo();
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

/// BL-1732 (Ben, 2026-11-22): THE LOGISTICS LENS'S NETWORK TOGGLE - Both / Rail / Road,
/// in the key, opening on Both. A toggle (io-standing-rules § Toggle rule): pressing the
/// active Rail or Road returns to Both. Hosted in a small borderless window, as the
/// resource combo is, since the key paints on a draw list. Each segment's press centre
/// is published for the verify read (a chrome position, not tile data).
void draw_logistics_network_toggle(ui_state& state, ImVec2 pos, float w)
{
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize({w, kLensComboH}, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.0f);
    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar  | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoCollapse  | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoNav |
        ImGuiWindowFlags_NoSavedSettings;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {2.0f, 0.0f});
    ImGui::Begin("##lens_key_network_toggle", nullptr, flags);
    static const char* const k_names[3] = { "Both", "Rail", "Road" };
    const float seg_w = (w - 4.0f) / 3.0f;
    for (int i = 0; i < 3; ++i)
    {
        if (i > 0)
            ImGui::SameLine();
        const bool active = state.lp_network_view == i;
        ImGui::PushStyleColor(ImGuiCol_Button, active ? IM_COL32(70, 110, 160, 255) : IM_COL32(40, 46, 56, 230));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, active ? IM_COL32(85, 125, 175, 255) : IM_COL32(58, 66, 80, 240));
        ImGui::PushID(i);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        if (ImGui::Button(k_names[i], {seg_w, static_cast<float>(kLensComboH)}))
            state.lp_network_view = (active && i != 0) ? std::uint8_t{0} : static_cast<std::uint8_t>(i);
        state.lp_view_press[i] = { at.x + seg_w * 0.5f, at.y + static_cast<float>(kLensComboH) * 0.5f };
        ImGui::PopID();
        ImGui::PopStyleColor(2);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

/// Marker glyph for a count-driven lens-key row: a filled swatch (Country / Market),
/// a small dot (Reach), or a thickness bar (Supply). Lets one scrollable renderer
/// serve every list-shaped legend.
enum class key_marker { swatch, dot, bar };

/// One row of a count-driven lens key: a marker + a label, each with its own colour
/// (swatch legends label in neutral grey; the connection legends colour the label by
/// recency tier). `bar_frac` is the [0,1] fill only key_marker::bar reads.
struct key_row
{
    ImU32       marker_colour;
    ImU32       label_colour;
    std::string label;
    key_marker  marker;
    float       bar_frac = 0.0f;
};

/// Shared chrome for a count-driven, potentially-overflowing lens key (BL-163/164):
/// the Country, Market, Reach and Supply-routes legends, whose row list grows with the
/// world. A header bar over a bounded, smoothly-scrolling body of rows, plus an
/// optional good-selector combo (Market). Must run inside the ImGui frame -- it opens
/// child windows, like draw_lens_resource_combo. @p combo_state != nullptr draws the
/// resource selector.
///
/// It lives in the ONE lens chrome region (BL-602, ui/shell_metrics.hpp), the same
/// region the fixed-height gradient keys use: bottom edge on the minimap's top edge,
/// right edge on the screen edge, growing upward and ceilinged below the time panel.
///
/// THE HEADER SITS AT THE FOOT OF THE BOX, and that is deliberate. The region is
/// bottom-anchored, so a header drawn at the top would travel with the box: opening
/// the list moved the control ~320 px up the screen and a second press at the same
/// point landed on the canvas instead of closing it -- the toggle worked exactly once.
/// Drawn at the foot, the header stays on the minimap's edge open or shut, so
/// open/close is one repeatable press in one place, and the list reads as a drawer
/// sliding up out of the minimap header. Above it sits the combo, and above that the
/// rows.
///
/// Collapsed by default (Ben, 2026-08-22, NR-503), so a lens switch never throws a
/// forty-row list over the column. Long labels WRAP rather than widening the box --
/// the width is the chrome column's ("keep names shorter, and use text wrapping").
void draw_scroll_list_key(const char* id, const char* header,
                          const std::vector<key_row>& rows, const char* empty_note,
                          ui_state* combo_state, ui_state& state)
{
    const float pad      = 8.0f;
    const float line_h   = ImGui::GetTextLineHeight();
    const float swatch   = line_h;
    const float row_h    = line_h + 2.0f;              // matches the legacy per-row advance
    const float header_h = line_h + 4.0f;
    const float combo_h  = combo_state ? (kLensComboH + 4.0f) : 0.0f;
    const float bar_max  = 40.0f;                      // key_marker::bar full length

    const ImVec2 disp   = ImGui::GetIO().DisplaySize;
    const float  box_w2 = ui::minimap_rect(disp).w;
    const float  body_w = box_w2 - 2.0f * pad;

    // A row may WRAP, so its height is measured rather than assumed.
    const float label_w = std::max(16.0f, body_w - (swatch + 4.0f));
    float content_h = 0.0f;
    for (const key_row& r : rows)
        content_h += std::max(row_h,
                              ImGui::CalcTextSize(r.label.c_str(), nullptr, false, label_w).y + 2.0f);
    if (rows.empty()) content_h = row_h;

    // Ask for chrome + whatever the rows want; the region caps it against the time
    // panel, so an expanded forty-nation list stops below the clock rather than over it.
    const float chrome = pad + combo_h + header_h + pad;
    const float want_h = chrome + (state.lens_key_open ? content_h : 0.0f);

    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const ui::shell_rect r = open_lens_chrome(dl, state, want_h, "##lens_key_blocker");

    const float x = r.x + pad;
    // Laid out from the FOOT upward: header on the minimap edge, combo above it, rows
    // above that. The rows take whatever the region actually granted, which is how the
    // cap reaches them without a second clamp.
    const float header_y = (r.y + r.h) - pad * 0.5f - header_h;
    const float combo_y  = header_y - combo_h;
    const float rows_top = r.y + pad * 0.5f;
    const float body_h   = std::max(0.0f, combo_y - rows_top);

    if (combo_state)
        draw_lens_resource_combo(*combo_state, {x, combo_y}, body_w);

    // Header row: a caret plus the title, and the whole bar is the toggle. The count
    // rides in the header so a collapsed legend still says how much it is hiding --
    // otherwise "Countries" gives the player no reason to open it. The caret points
    // the way the press will move the body: "^" opens upward, "v" closes it back down.
    {
        char title[96];
        std::snprintf(title, sizeof title, "%s  %s  (%d)",
                      state.lens_key_open ? "v" : "^", header,
                      static_cast<int>(rows.size()));
        dl->AddText({x, header_y}, IM_COL32(235, 235, 235, 255), title); // fit-exempt: header bar spans the chrome column

        // The hit rect spans the header band down to the box foot, not just the text
        // line: a press anywhere on the bar should work, and a narrow blind target is
        // one a script or a player misses.
        const float hit_top = header_y - pad * 0.5f;
        const float hit_h   = (r.y + r.h) - hit_top;
        ImGui::SetNextWindowPos({ r.x, hit_top }, ImGuiCond_Always);
        ImGui::SetNextWindowSize({ box_w2, hit_h }, ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.0f);
        constexpr ImGuiWindowFlags hflags =
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoNav   | ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoSavedSettings;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
        ImGui::Begin("##lens_key_toggle", nullptr, hflags);
        // Toggle rule (standing rules § Toggle rule): the control expresses an active
        // state, so pressing it while open closes it.
        if (ImGui::InvisibleButton("##lens_key_hit", { box_w2, hit_h }))
            state.lens_key_open = !state.lens_key_open;
        ImGui::End();
        ImGui::PopStyleVar();
    }

    if (!state.lens_key_open || body_h <= 0.0f)
        return;

    if (rows.empty())
    {
        dl->AddText({x, rows_top}, IM_COL32(170, 175, 185, 255), empty_note); // fit-exempt: legend box sized to its measured entries (container 2)
        return;
    }

    // Scrollable body: a borderless child overlaying the row area (the combo pattern),
    // so overflow scrolls with a clean scrollbar rather than overrunning the region.
    ImGui::SetNextWindowPos({ x, rows_top }, ImGuiCond_Always);
    ImGui::SetNextWindowSize({ body_w, body_h }, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.0f);
    constexpr ImGuiWindowFlags wflags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoNav   | ImGuiWindowFlags_NoSavedSettings;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::Begin(id, nullptr, wflags);
    ImGui::BeginChild("##rows", { body_w, body_h }, false, ImGuiWindowFlags_NoBackground);
    ImDrawList* wdl = ImGui::GetWindowDrawList();
    for (const key_row& kr : rows)
    {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        switch (kr.marker)
        {
            case key_marker::swatch:
                wdl->AddRectFilled(c, { c.x + swatch, c.y + swatch }, kr.marker_colour);
                break;
            case key_marker::dot:
                wdl->AddCircleFilled({ c.x + 4.0f, c.y + line_h * 0.5f }, 3.5f, kr.marker_colour);
                break;
            case key_marker::bar:
            {
                const float th = 3.0f + (bar_max - 3.0f) * std::clamp(kr.bar_frac, 0.0f, 1.0f);
                wdl->AddRectFilled({ c.x, c.y + line_h * 0.5f - 2.0f },
                                   { c.x + th, c.y + line_h * 0.5f + 2.0f }, kr.marker_colour);
                break;
            }
        }
        // The box does not widen to the longest name -- it is the width of the chrome
        // column -- so a long name WRAPS. AddText with a wrap_width takes the same path
        // ImGui uses for wrapped text, so the row grows by whatever it actually needed
        // and the Dummy below reserves exactly that.
        const float text_x = (kr.marker == key_marker::bar) ? (bar_max + 6.0f) : (swatch + 4.0f);
        const float wrap_w = std::max(16.0f, body_w - text_x);
        wdl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), { c.x + text_x, c.y },
                     kr.label_colour, kr.label.c_str(), nullptr, wrap_w); // fit-exempt: wrapped to the column
        const float this_h = std::max(row_h,
                                      ImGui::CalcTextSize(kr.label.c_str(), nullptr, false, wrap_w).y + 2.0f);
        ImGui::Dummy({ body_w, this_h });
    }
    ImGui::EndChild();
    ImGui::End();
    ImGui::PopStyleVar();
}

/// Legend for the Resource lens (Ben, 2026-10-04): a search box over a checklist of
/// the extractable resources present on the active body. A checked row shows its
/// identity swatch and is drawn on the map; the set holds at most six, so once full
/// the unchecked rows grey out. A good that cannot be extracted (a manufactured good,
/// computers) is never on a body's surface, so it is not offered at all.
void draw_resource_key(const world& w, ui_state& state)
{
    // The goods present on this body, in k_extractable order. Recomputed only when
    // the body changes: deposits are generation data and never move in play.
    // Keyed on the world and its tile count too: a new game can reuse a body id.
    // BL-1610: only PROSPECTED ground offers its goods (prospect_view.hpp), so the
    // key is keyed on how much of the body is prospected too: one more province
    // prospected re-derives it (BL-1798).
    const prospect_view pv = prospect_view_of(w, state.active_body, state.spectating && state.god_view);
    long long prospect_stamp = pv.all ? -1 : 0;
    if (!pv.all)
    {
        if (pv.k != nullptr)
            prospect_stamp += static_cast<long long>(pv.k->provinces.size());
        if (pv.probe && pv.s != nullptr)
            prospect_stamp += 1000000LL * (1 + pv.s->regions_done);
    }
    static const world*               s_world = nullptr;
    static std::size_t                s_tiles = 0;
    static entity_id                  s_body  = null_entity;
    static long long                  s_stamp = -2;
    static std::vector<resource_type> s_present;
    if (s_body != state.active_body || s_world != &w || s_tiles != w.tiles.size() || s_stamp != prospect_stamp)
    {
        s_world = &w;
        s_tiles = w.tiles.size();
        s_body  = state.active_body;
        s_stamp = prospect_stamp;
        s_present.clear();
        std::array<bool, resource_count> seen{};
        for (const auto& [tid, t] : w.tiles)
        {
            if (t.body != state.active_body || !pv.readable(t.grid_x, t.grid_y))
                continue;
            for (std::size_t i = 0; i < resource_count; ++i)
                if (t.resource_deposit[i] > 0.0f)
                    seen[i] = true;
        }
        for (const resource_type r : placement_rules::k_extractable)
            if (seen[static_cast<std::size_t>(r)])
                s_present.push_back(r);
    }

    // Case-insensitive substring filter on the display name.
    const auto matches = [&](resource_type r) {
        const char* q = state.lens_resource_filter;
        if (q[0] == '\0')
            return true;
        std::string name   = presentation_of(r).name;
        std::string needle = q;
        for (char& ch : name)   ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        for (char& ch : needle) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        return name.find(needle) != std::string::npos;
    };
    state.prospect_drawn.key_rows = static_cast<int>(s_present.size()); // BL-1610, for the verify API
    std::vector<resource_type> rows;
    for (const resource_type r : s_present)
        if (matches(r))
            rows.push_back(r);

    const float pad    = 8.0f;
    const float line_h = ImGui::GetTextLineHeight();
    const float row_h  = ImGui::GetFrameHeightWithSpacing();
    const float head_h = line_h + 4.0f;
    const float note_h = line_h + 2.0f;
    const float want_h = pad + head_h + kLensComboH + 4.0f
                       + static_cast<float>(std::max<std::size_t>(rows.size(), 1)) * row_h
                       + note_h + pad;

    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const ui::shell_rect r = open_lens_chrome(dl, state, want_h, "##lens_key_blocker");
    const float x  = r.x + pad;
    const float bw = r.w - 2.0f * pad;
    float       y  = r.y + pad * 0.5f;

    char head[64];
    std::snprintf(head, sizeof head, "Resource deposits  (%d/%d)",
                  static_cast<int>(state.lens_resources.size()), ui_state::k_lens_resource_cap);
    dl->AddText({x, y}, IM_COL32(235, 235, 235, 255), head); // fit-exempt: legend box sized to its measured entries (container 2)
    y += head_h;

    const float note_y = r.y + r.h - pad * 0.5f - note_h;
    const float list_h = std::max(0.0f, note_y - y);

    ImGui::SetNextWindowPos({x, y}, ImGuiCond_Always);
    ImGui::SetNextWindowSize({bw, list_h}, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.0f);
    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoNav    | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoSavedSettings;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::Begin("##lens_key_resource_list", nullptr, flags);
    ImGui::SetNextItemWidth(bw);
    ImGui::InputTextWithHint("##lens_resource_search", "Search resources",
                             state.lens_resource_filter, sizeof state.lens_resource_filter);
    ImGui::Dummy({bw, 2.0f});
    ImGui::BeginChild("##rows", {bw, std::max(0.0f, list_h - kLensComboH - ui::px(4.0f))}, false,
                      ImGuiWindowFlags_NoBackground);
    const bool full = static_cast<int>(state.lens_resources.size()) >= ui_state::k_lens_resource_cap;
    if (rows.empty())
        ImGui::TextDisabled("%s", !s_present.empty() ? "No match"
                                  : pv.all ? "No deposits on this body"
                                           : "No deposits prospected on this body");
    for (const resource_type res : rows)
    {
        const bool on      = lens_resource_on(state, res);
        const bool blocked = full && !on;
        ImGui::PushID(static_cast<int>(res));
        ImGui::BeginDisabled(blocked);
        bool v = on;
        if (ImGui::Checkbox("##on", &v))
            toggle_lens_resource(state, res);
        ImGui::EndDisabled();
        ImGui::SameLine();
        const ImVec2 c   = ImGui::GetCursorScreenPos();
        ImDrawList*  wdl = ImGui::GetWindowDrawList();
        const float  sy  = c.y + (ImGui::GetFrameHeight() - 10.0f) * 0.5f;
        if (on)
            wdl->AddRectFilled({c.x, sy}, {c.x + 10.0f, sy + 10.0f}, presentation_of(res).colour);
        else
            wdl->AddRect({c.x, sy}, {c.x + 10.0f, sy + 10.0f}, IM_COL32(110, 115, 125, 255));
        ImGui::Dummy({14.0f, ImGui::GetFrameHeight()});
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        if (blocked)
            ImGui::TextDisabled("%s", presentation_of(res).name);
        else
            ImGui::TextUnformatted(presentation_of(res).name);
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::End();
    ImGui::PopStyleVar();

    dl->AddText({x, note_y}, IM_COL32(170, 175, 185, 255), // fit-exempt: legend box sized to its measured entries (container 2)
                full ? "Full: six at most" : "Split tile = several here");
}

// BL-1406: the owner key (BL-1240) retired with the Corporation and Company lenses.

/// On-canvas legend for the Market lens: a diverging cheap↔dear gradient bar plus
/// the selected good's name and its current price ratio (or an "untraded" note when
/// the body's market has no entry for it). The one lens chrome region, like every key.
// BL-015: market lens is now a catchment-boundary tint (one colour per market).
// The key shows a colour swatch per market labelled with its city name (matching the
// ledger / selection / CSV — never a bare ordinal, which the player never sees elsewhere).
void draw_market_key(const world& w, ui_state& state,
                     const std::unordered_map<entity_id, ImU32>& catchment_colours)
{
    const float pad    = 8.0f;
    const float line_h = ImGui::GetTextLineHeight();
    const float swatch = line_h;
    // Stable legend order — the source map iterates arbitrarily; sort by market id so the
    // swatch list does not reshuffle frame to frame (colours stay keyed to their market).
    std::vector<std::pair<entity_id, ImU32>> entries(catchment_colours.begin(),
                                                     catchment_colours.end());
    std::sort(entries.begin(), entries.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });

    // Size the box to the widest label so long city names are not clipped. One
    // market_city_name call per market: the row keeps the string the width pass
    // measured (it used to be built twice per market per frame — BL-362).
    float label_w = ui::fit_width("Market catchments");
    std::vector<key_row> rows;
    rows.reserve(entries.size());
    for (const auto& [mid, col] : entries)
    {
        std::string name = market_city_name(w, mid);
        label_w = std::max(label_w, swatch + 4.0f + ui::fit_width(name.c_str()));
        rows.push_back({ col, IM_COL32(220, 220, 220, 255), std::move(name),
                         key_marker::swatch, 0.0f });
    }


    draw_scroll_list_key("##lens_key_market",
                         "Market catchments", rows, "No markets", &state, state);
}

/// The Nations lens key (BL-1323): one swatch per nation holding ground on this
/// body, in ascending id, read from the one pinned table — so the key is the
/// fill's own colours. Same scroll-list shape as the Market key.
void draw_nations_key(const world& w, ui_state& state, const std::vector<entity_id>& raster)
{
    std::vector<entity_id> ids;
    for (const entity_id t : raster)
    {
        const auto it = w.tile_to_nation.find(t);
        if (it != w.tile_to_nation.end() && it->second != null_entity)
            ids.push_back(it->second);
    }
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    std::vector<key_row> rows;
    rows.reserve(ids.size());
    for (const entity_id nid : ids)
    {
        const auto nit = w.nations.find(nid);
        std::string name = (nit != w.nations.end() && !nit->second.name.empty())
                               ? nit->second.name : std::string("Nation");
        rows.push_back({ palette::nation_colour(nid), IM_COL32(220, 220, 220, 255), std::move(name),
                         key_marker::swatch, 0.0f });
    }
    draw_scroll_list_key("##lens_key_nations", "Nations", rows, "No nations", nullptr, state);
}

// The Country lens's per-nation key (BL-133, draw_country_key) RETIRED with the
// lens (BL-601). A scroll-list of every nation on the body was the legend for a
// territory-wide tint — it answered "which colour is whose?" for a wash that no
// longer exists. The band answers it in place: a nation's colour sits on its own
// border, and hovering that border names the nation outright, so the read is at
// the thing rather than in a list beside it.

/// Legend for the Population lens: a low→high habitability gradient bar (dark substrate
/// → liveable green), in the one lens chrome region like every key.
void draw_population_key(ImDrawList* dl, const ui_state& state)
{
    const float pad    = 8.0f;
    const float line_h = ImGui::GetTextLineHeight();
    const float bar_h  = 10.0f;

    const float body_h = pad + line_h + 4.0f + bar_h + 2.0f + line_h + pad;
    float x, y, bar_w;
    begin_lens_key(dl, state, body_h, pad, x, y, bar_w);

    dl->AddText({x, y}, IM_COL32(235, 235, 235, 255), "Workforce efficiency"); // fit-exempt: legend box sized to its measured entries (container 2)
    y += line_h + 4.0f;

    // Red→green rank bar (BL-135): mirrors the per-tile value-mark dot the lens
    // now draws instead of a full-tile tint — low efficiency reads red, full
    // labour reads green.
    constexpr int segs = 24;
    for (int i = 0; i < segs; ++i)
    {
        const float t0 = static_cast<float>(i) / segs;
        const ImU32 c  = ryg_colour(t0);
        dl->AddRectFilled({ x + bar_w * t0, y },
                          { x + bar_w * static_cast<float>(i + 1) / segs, y + bar_h }, c);
    }
    y += bar_h + 2.0f;
    dl->AddText({x, y}, IM_COL32(170, 175, 185, 255), "low"); // fit-exempt: legend box sized to its measured entries (container 2)
    const ImVec2 hts = ImGui::CalcTextSize("high");
    dl->AddText({x + bar_w - hts.x, y}, IM_COL32(170, 175, 185, 255), "high"); // fit-exempt: legend box sized to its measured entries (container 2)
}

/// Colour for tectonic plate @p index (Continent lens, BL-226). A dedicated
/// palette rather than palette::nation_colour, because plates are substrate and
/// not identity — but a *categorical* palette all the same, so the first draft's
/// near-monochrome mineral tones are deliberately abandoned: they blended into
/// one grey wash and the lens could not do the one job it has (tell one plate
/// from the next). These keep the earthy cast that separates them from the
/// nation wheel while carrying real hue AND lightness separation, alternating
/// light/dark so adjacent slots differ even in greyscale. Ten slots covers
/// run_continents' clamp of 4..10 mobile plates; the modulo is belt-and-braces.
ImU32 plate_colour(int index)
{
    static constexpr ImU32 table[10] = {
        IM_COL32(196, 152,  92, 255), // sandstone (light warm)
        IM_COL32( 62,  88, 110, 255), // deep slate (dark cool)
        IM_COL32(182, 108,  86, 255), // clay red (light warm)
        IM_COL32( 70, 110,  92, 255), // dark serpentine (dark cool)
        IM_COL32(206, 190, 128, 255), // pale marl (very light)
        IM_COL32( 96,  76, 116, 255), // dark porphyry (dark violet)
        IM_COL32(150, 176, 106, 255), // olivine (light green)
        IM_COL32( 58,  76,  84, 255), // basalt (very dark)
        IM_COL32(206, 146, 160, 255), // rose quartz (light pink)
        IM_COL32(104,  92,  60, 255), // dark ochre
    };
    return table[static_cast<std::size_t>(((index % 10) + 10) % 10)];
}

/// The Continent lens key. Unlike the gradient keys, this legend has no scale to
/// explain — the tint is categorical — so it explains the one thing that is not
/// self-evident: that the BRIGHT tiles are plate boundaries, and why they matter.
///
/// BL-376: the key keeps this position but is drawn on the FOREGROUND list by its
/// caller, so it floats over the always-open Selection band instead of being buried
/// by it. Purely a draw-order fix — nothing here moves. Because the band, not the
/// canvas, is now what sits underneath, the panel takes an opaque fill: the 210-alpha
/// default let the band's own background bleed through and muddy the plate swatches,
/// which are the one thing this key exists to show.
void draw_continent_key(ImDrawList* dl, const ui_state& state, const continent_state* plates)
{
    const float pad    = 8.0f;
    const float line_h = ImGui::GetTextLineHeight();
    const float sw     = 11.0f; // swatch edge

    const float body_h = pad + line_h + 6.0f + sw + 4.0f + sw + 4.0f + line_h + pad;
    float x, y, inner_w;
    begin_lens_key(dl, state, body_h, pad, x, y, inner_w);
    (void)inner_w;

    dl->AddText({x, y}, IM_COL32(235, 235, 235, 255), "Tectonic plates"); // fit-exempt: legend box sized to its measured entries (container 2)
    y += line_h + 6.0f;

    if (!plates)
    {
        dl->AddText({x, y}, IM_COL32(170, 170, 180, 255), "No plate record"); // fit-exempt: legend box sized to its measured entries (container 2)
        y += line_h + 4.0f;
        dl->AddText({x, y}, IM_COL32(150, 150, 160, 255), "for this body."); // fit-exempt: legend box sized to its measured entries (container 2)
        return;
    }

    const int n = static_cast<int>(plates->plates.size());
    if (n <= 1)
    {
        dl->AddText({x, y}, IM_COL32(170, 170, 180, 255), "Stagnant lid:"); // fit-exempt: legend box sized to its measured entries (container 2)
        y += line_h + 4.0f;
        dl->AddText({x, y}, IM_COL32(150, 150, 160, 255), "one immobile plate."); // fit-exempt: legend box sized to its measured entries (container 2)
        return;
    }

    // A row of plate swatches — the count is the readable fact, not the identity
    // of any one plate, so they run as an unlabelled strip.
    float sx = x;
    for (int i = 0; i < n; ++i)
    {
        dl->AddRectFilled({ sx, y }, { sx + sw, y + sw }, plate_colour(i));
        sx += sw + 3.0f;
    }
    y += sw + 4.0f;

    // The boundary swatch carries the same white lift the map applies, so the
    // legend shows the actual treatment rather than describing it.
    dl->AddRectFilled({ x, y }, { x + sw, y + sw },
                      lerp_colour(plate_colour(0), IM_COL32(255, 255, 245, 255), 0.45f));
    dl->AddText({ x + sw + 6.0f, y - 1.0f }, IM_COL32(220, 220, 228, 255), "pale = boundary"); // fit-exempt: legend box sized to its measured entries (container 2)
    y += sw + 4.0f;

    char buf[64];
    std::snprintf(buf, sizeof(buf), "%d plates - uplift & rift", n);
    dl->AddText({x, y}, IM_COL32(170, 170, 180, 255), buf); // fit-exempt: legend box sized to its measured entries (container 2)
}

/// THE LOGISTICS LENS'S ROAD RAMP (Ben, 2026-10-24; LENSES.md § Logistics lens). A
/// road of the player's nation is coloured by SUPPLIED over REQUESTED - the points
/// granted to the requests routed through it over those requests - on a log2 scale:
/// a ratio of 2 or more is full green, 1 yellow, 0.5 or less full RED (Ben, 2026-10-26:
/// "use red for the extreme"), interpolated on log2 between the three stops. A road no
/// request routes through reads green: its supply is at least double a zero request.
constexpr ImU32 k_logistics_road_red    = IM_COL32(226,  72,  58, 255);
constexpr ImU32 k_logistics_road_yellow = IM_COL32(236, 206,  60, 255);
constexpr ImU32 k_logistics_road_green  = IM_COL32( 84, 214, 104, 255);
/// The ramp position: 0 at 0.5x or less, 0.5 at 1x, 1 at 2x or more.
float logistics_road_t(float supplied, float requested)
{
    if (!(requested > 0.0f))
        return 1.0f;
    if (!(supplied > 0.0f))
        return 0.0f;
    return std::clamp((std::log2(supplied / requested) + 1.0f) * 0.5f, 0.0f, 1.0f);
}
/// The three-stop ramp at position @p t (logistics_road_t): red -> yellow -> green.
ImU32 logistics_ramp_colour(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return t < 0.5f ? lerp_colour(k_logistics_road_red, k_logistics_road_yellow, t * 2.0f)
                    : lerp_colour(k_logistics_road_yellow, k_logistics_road_green, (t - 0.5f) * 2.0f);
}
ImU32 logistics_road_colour(float supplied, float requested)
{
    return logistics_ramp_colour(logistics_road_t(supplied, requested));
}

/// BL-1456: THE OFF-ROAD DASH's two RHYTHMS, as fractions of the hex radius (each with a
/// pixel floor), so the pattern reads alike at every rung of the zoom ladder. A unit
/// within 8 tiles takes the LONG dash, coloured by its share - so a starved one (share
/// 0) is red in long dashes; a unit PAST ITS ROADS takes the SHORT, close-set dash in
/// red - the rhythm, not the colour, is what tells the two apart. The key draws both.
constexpr float k_dash_long_len  = 0.40f, k_dash_long_gap  = 0.25f; // floors 5 px / 3 px
constexpr float k_dash_short_len = 0.12f, k_dash_short_gap = 0.14f; // floors 2 px / 3 px
/// A dashed segment @p a -> @p b: a dark casing 2 px wider under each dash, then the dash.
void stroke_dashed(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 col, float width, float dash,
                   float gap)
{
    const float dx = b.x - a.x, dy = b.y - a.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (!(len > 1.0f) || !(dash > 0.0f))
        return;
    const float ux = dx / len, uy = dy / len;
    for (int pass = 0; pass < 2; ++pass) // casing, then colour
        for (float s = 0.0f; s < len; s += dash + gap)
        {
            const float e = std::min(len, s + dash);
            const ImVec2 p0{a.x + ux * s, a.y + uy * s};
            const ImVec2 p1{a.x + ux * e, a.y + uy * e};
            if (pass == 0)
                dl->AddLine(p0, p1, IM_COL32(12, 16, 24, 190), width + 2.0f);
            else
                dl->AddLine(p0, p1, col, width);
        }
}

/// REACH, KEPT APART FROM TRAFFIC (Ben, 2026-10-25: "an unused road between them
/// reads 0,0"; LENSES.md § Logistics lens). A link of the player's chain that no routed
/// request crosses is CONNECTED, IDLE - a pale steel, neither end of the traffic ramp,
/// so it never reads as a short road nor as a cut one. A road of the player's nation no
/// connected source reaches is OFF THE CHAIN - a dull umber, darker than the plain
/// canvas's sand, so it recedes rather than claiming a colour of the ramp.
constexpr ImU32 k_logistics_idle = IM_COL32(204, 214, 230, 255);
constexpr ImU32 k_logistics_off  = IM_COL32(118, 104,  92, 255);

/// A link's colour by its chain state (ui_state::lp_chain): 2 the traffic ramp over
/// supplied / requested, 1 connected-idle, 0 off the chain.
ImU32 logistics_link_colour(std::uint8_t chain, float supplied, float requested)
{
    if (chain >= 2)
        return logistics_road_colour(supplied, requested);
    return chain == 1 ? k_logistics_idle : k_logistics_off;
}

/// The Throughput lens's ANCHOR ramp: a distinctly HOTTER, near-white cyan over
/// an anchor's share of the body's largest pool. Deliberately a different ramp
/// from the field's — an anchor mark drawn in the field's own colours vanishes
/// into it, which is exactly how the first cut's marks disappeared.
ImU32 throughput_anchor_colour(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return lerp_colour(IM_COL32(70, 150, 190, 255), IM_COL32(240, 252, 255, 255), t);
}

/// On-canvas legend for the Throughput lens (BL-606, LOGISTICS.md § Logistic
/// Points). A fixed-height GRADIENT-BAR key, so it takes the begin_lens_key
/// chrome flush-left of the minimap — but on ImGui's FOREGROUND draw list with
/// an OPAQUE fill, the way draw_continent_key does (BL-376). The six other
/// gradient keys still paint on the background list and are buried by the
/// always-open Selection band; reproducing that here would ship a key nobody
/// can read, so this one follows the fixed precedent rather than the majority.
///
/// It reports the two facts the ramp alone cannot: how many anchors generate on
/// this body, and how much they generate in total this tick. Degrades honestly —
/// a body with no anchor, or an authored rate of zero, says so instead of
/// drawing a scale over nothing.
void draw_throughput_key(ImDrawList* dl, const ui_state& state, ImVec2* toggle_at = nullptr, float* toggle_w = nullptr)
{
    const float pad    = 8.0f;
    const float line_h = ImGui::GetTextLineHeight();
    const float bar_h  = 10.0f;

    const float mark_d = 11.0f; // anchor swatch diameter
    const bool  have   = !state.lp_anchors.empty() && state.lp_anchor_max > 0.0f;
    const bool  dashes = !state.lp_dashes.empty(); // BL-1456: rows only when a dash is drawn
    // A nation with NO connected source still gets the ramp and its arithmetic
    // (Ben, 2026-10-24: "it is not clear whether logistics works as intended"):
    // "Generated 0" beside what production needs is the answer, not a blank key.
    const float body_h = state.lp_player_known
        ? pad + line_h + 4.0f + static_cast<float>(kLensComboH) + 4.0f // BL-1732: the network toggle
              + bar_h + 2.0f + line_h + 2.0f + line_h + 6.0f // ramp, stops, caption
              + 2.0f * (line_h + 2.0f) + 4.0f // the idle and off-chain swatches
              + (dashes ? 2.0f * (line_h + 2.0f) + 4.0f : 0.0f) // BL-1456: the two dashes
              + (have ? std::max(line_h, mark_d) : line_h) + 4.0f
              + 4.0f * (line_h + 2.0f) + pad
        : pad + line_h + 6.0f + line_h + 4.0f + line_h + pad;

    float x, y, bar_w;
    begin_lens_key(dl, state, body_h, pad, x, y, bar_w);

    // BL-1353: THE KEY SAYS WHOSE, AND HOW MUCH - no tagline. Ben, 2026-10-16: "we can
    // drop the '(active logistics points)' taglines, and give a number to each tile".
    // The lens is the player's own network, so what the key carries is the player
    // nation's own figures - the points its sources make this tick, how many sources
    // made them, and what its ground is asking for - and the ramp says what the
    // numbers on the tiles mean.
    dl->AddText({x, y}, IM_COL32(235, 235, 235, 255), "Logistics"); // fit-exempt: legend box sized to its measured entries (container 2)
    y += line_h + (have ? 4.0f : 6.0f);

    if (!state.lp_player_known)
    {
        dl->AddText({x, y}, IM_COL32(170, 170, 180, 255), "No nation to show"); // fit-exempt: legend box sized to its measured entries (container 2)
        y += line_h + 4.0f;
        dl->AddText({x, y}, IM_COL32(150, 150, 160, 255), "from this seat."); // fit-exempt: legend box sized to its measured entries (container 2)
        return;
    }
    // BL-1732: the Both / Rail / Road toggle's row; the caller hosts the live control.
    if (toggle_at) *toggle_at = { x, y };
    if (toggle_w)  *toggle_w  = bar_w;
    y += static_cast<float>(kLensComboH) + 4.0f;

    // Bar 1 - THE ROAD RAMP (Ben, 2026-10-24; red end 2026-10-26): a road's colour is
    // SUPPLIED over REQUESTED on a log2 scale - red at half or less, yellow at 1x,
    // green at double or more. The ground is not tinted, so this is the one ramp.
    constexpr int segs = 24;
    for (int i = 0; i < segs; ++i)
    {
        const float t0 = (static_cast<float>(i) + 0.5f) / segs;
        dl->AddRectFilled({ x + bar_w * static_cast<float>(i) / segs, y },
                          { x + bar_w * static_cast<float>(i + 1) / segs, y + bar_h },
                          logistics_ramp_colour(t0));
    }
    y += bar_h + 2.0f;
    dl->AddText({x, y}, IM_COL32(170, 175, 185, 255), "0.5x"); // fit-exempt: legend box sized to its measured entries (container 2)
    const char* one = "1x";
    const ImVec2 ots = ImGui::CalcTextSize(one);
    dl->AddText({x + (bar_w - ots.x) * 0.5f, y}, IM_COL32(170, 175, 185, 255), one); // fit-exempt: legend box sized to its measured entries (container 2)
    const char* top = "2x+";
    const ImVec2 nts = ImGui::CalcTextSize(top);
    dl->AddText({x + bar_w - nts.x, y}, IM_COL32(170, 175, 185, 255), top); // fit-exempt: legend box sized to its measured entries (container 2)
    y += line_h + 2.0f;
    const char* mid = "supplied / requested";
    const ImVec2 mts = ImGui::CalcTextSize(mid);
    dl->AddText({x + (bar_w - mts.x) * 0.5f, y}, IM_COL32(150, 155, 165, 255), mid); // fit-exempt: legend box sized to its measured entries (container 2)
    y += line_h + 6.0f;

    // REACH APART FROM TRAFFIC (Ben, 2026-10-25): the two states off the ramp - a link
    // on the chain that nothing is routed across, and a road no connected source
    // reaches - each a swatch drawn as the map draws it.
    const auto swatch_row = [&](ImU32 c, const char* label) {
        const float sw = 18.0f, sh = 4.0f, sy = y + (line_h - sh) * 0.5f;
        dl->AddRectFilled({ x, sy - 1.0f }, { x + sw, sy + sh + 1.0f }, IM_COL32(12, 16, 24, 200));
        dl->AddRectFilled({ x + 1.0f, sy }, { x + sw - 1.0f, sy + sh }, c);
        dl->AddText({ x + sw + 6.0f, y }, IM_COL32(200, 205, 214, 255), label); // fit-exempt: legend box sized to its measured entries (container 2)
        y += line_h + 2.0f;
    };
    swatch_row(k_logistics_idle, "connected, idle");
    swatch_row(k_logistics_off, "not tied to the capital");
    y += 4.0f;

    // BL-1456: THE DASH IS NOT THE ROAD RAMP. A dash is coloured by its unit's granted
    // SHARE, linearly (Ben, 2026-10-29), so a green dash means "fed", never "2x+"; the
    // key says so, and shows the past-its-roads rhythm beside it, each sample drawn by
    // the canvas's own stroke at a mid-ladder hex radius of 16 px.
    if (dashes)
    {
        const auto dash_row = [&](ImU32 c, float len, float gap, const char* label) {
            const float sw = 24.0f, cy = y + line_h * 0.5f;
            stroke_dashed(dl, {x, cy}, {x + sw, cy}, c, 2.0f, len, gap);
            dl->AddText({ x + sw + 6.0f, y }, IM_COL32(200, 205, 214, 255), label); // fit-exempt: legend box sized to its measured entries (container 2)
            y += line_h + 2.0f;
        };
        dash_row(k_logistics_road_green, std::max(5.0f, k_dash_long_len * 16.0f),
                 std::max(3.0f, k_dash_long_gap * 16.0f), "unit off road: share of supply granted");
        dash_row(k_logistics_road_red, std::max(2.0f, k_dash_short_len * 16.0f),
                 std::max(3.0f, k_dash_short_gap * 16.0f), "unit past its roads (over 8 tiles)");
        y += 4.0f;
    }

    // Row 2 - the SOURCE MARK, carrying the points that source makes. BL-1352: these
    // are hubs, stations and ports, never cities; BL-1353: and only your nation's.
    if (have)
    {
        const float mr = mark_d * 0.5f;
        dl->AddCircle({x + mr + 1.0f, y + mr}, mr, IM_COL32(10, 18, 30, 220), 18, 4.0f);
        dl->AddCircle({x + mr + 1.0f, y + mr}, mr, throughput_anchor_colour(1.0f), 18, 2.0f);
        char per[48];
        std::snprintf(per, sizeof per, "source: %.0f pts/tick", state.lp_anchor_max);
        dl->AddText({x + mark_d + 8.0f, y + (mark_d - line_h) * 0.5f}, // fit-exempt: legend box sized to its measured entries (container 2)
                    IM_COL32(235, 235, 235, 255), per);
        y += std::max(line_h, mark_d) + 4.0f;
    }
    else
    {
        dl->AddText({x, y}, IM_COL32(235, 200, 120, 255), "No connected source here"); // fit-exempt: legend box sized to its measured entries (container 2)
        y += line_h + 4.0f;
    }

    // And the nation's own arithmetic, ABSOLUTE (Ben, 2026-10-24): what its sources
    // GENERATED, what its buildings CONSUMED and on what, and what production NEEDS.
    const float used = state.lp_player_prod + state.lp_player_supply + state.lp_player_shipping;
    char line[96];
    std::snprintf(line, sizeof line, "Generated %.0f /tick, %d source(s)",
                  static_cast<double>(state.lp_player_pool), state.lp_player_sources);
    dl->AddText({x, y}, IM_COL32(235, 235, 235, 255), line); // fit-exempt: legend box sized to its measured entries (container 2)
    y += line_h + 2.0f;
    std::snprintf(line, sizeof line, "Consumed %.0f /tick, %.0f unused",
                  static_cast<double>(used),
                  static_cast<double>(std::max(0.0f, state.lp_player_pool - used)));
    dl->AddText({x, y}, IM_COL32(235, 235, 235, 255), line); // fit-exempt: legend box sized to its measured entries (container 2)
    y += line_h + 2.0f;
    std::snprintf(line, sizeof line, "  production %.0f of %.0f needed",
                  static_cast<double>(state.lp_player_prod), static_cast<double>(state.lp_player_need));
    dl->AddText({x, y}, IM_COL32(170, 175, 185, 255), line); // fit-exempt: legend box sized to its measured entries (container 2)
    y += line_h + 2.0f;
    std::snprintf(line, sizeof line, "  unit supply %.0f, shipments %.0f",
                  static_cast<double>(state.lp_player_supply), static_cast<double>(state.lp_player_shipping));
    dl->AddText({x, y}, IM_COL32(170, 175, 185, 255), line); // fit-exempt: legend box sized to its measured entries (container 2)
}

/// Legend for the Scarcity lens: an abundant→scarce gradient bar (no tint
/// → hot) plus the selected resource's name and swatch. Same placement as the others.
void draw_scarcity_key(ImDrawList* dl, ui_state& state)
{
    const float pad    = 8.0f;
    const float line_h = ImGui::GetTextLineHeight();
    const float bar_h  = 10.0f;

    const float body_h = pad + kLensComboH + 4.0f
                       + line_h + 4.0f + bar_h + 2.0f + line_h + 4.0f + line_h + pad;
    float x, y, bar_w;
    begin_lens_key(dl, state, body_h, pad, x, y, bar_w);

    draw_lens_resource_combo(state, {x, y}, bar_w);
    y += kLensComboH + 4.0f;

    dl->AddText({x, y}, IM_COL32(235, 235, 235, 255), "Market scarcity"); // fit-exempt: legend box sized to its measured entries (container 2)
    y += line_h + 4.0f;

    // Met (substrate, no tint) → scarce (hot). Mirrors the per-market composite.
    constexpr ImU32 substrate = IM_COL32(40, 40, 48, 255);
    constexpr ImU32 hot       = IM_COL32(220, 70, 55, 255);
    constexpr int segs = 24;
    for (int i = 0; i < segs; ++i)
    {
        const float t0 = static_cast<float>(i) / segs;
        const ImU32 c  = lerp_colour(substrate, hot, t0);
        dl->AddRectFilled({ x + bar_w * t0, y },
                          { x + bar_w * static_cast<float>(i + 1) / segs, y + bar_h }, c);
    }
    y += bar_h + 2.0f;
    dl->AddText({x, y}, IM_COL32(170, 175, 185, 255), "met"); // fit-exempt: legend box sized to its measured entries (container 2)
    const ImVec2 sts = ImGui::CalcTextSize("scarce");
    dl->AddText({x + bar_w - sts.x, y}, IM_COL32(170, 175, 185, 255), "scarce"); // fit-exempt: legend box sized to its measured entries (container 2)
    y += line_h + 4.0f;

    dl->AddRectFilled({x, y + 2.0f}, {x + 10.0f, y + 12.0f},
                      presentation_of(state.lens_resource).colour);
    dl->AddText({x + 14.0f, y}, IM_COL32(235, 235, 235, 255), // fit-exempt: legend box sized to its measured entries (container 2)
                presentation_of(state.lens_resource).name);
}

/// Recency-tier colour shared by the Reach and Supply-routes keys, mirroring the
/// activity-fog convention (DISCOVERY.md, BL-089): fresh reads green, gone-cold
/// reads greyed. (No `visible` case here — a trade_route-only reach has no live
/// convoy/ownership signal to promote it past `known`.)
ImU32 reach_tier_colour(activity_vis tier)
{
    return (tier == activity_vis::known) ? palette::activity_known : palette::activity_stale;
}

/// A body this canvas's active body is connected to via a player `trade_route`,
/// tiered by recency. Shared shape for the Reach lens's pre-pass and key.
struct reach_link { entity_id other_body; activity_vis tier; };

/// One aggregated player trade lane touching the active body. Shared shape for
/// the Supply-routes lens's pre-pass and key.
struct supply_edge { entity_id other_body; int convoy_count; activity_vis tier; };

/// On-canvas legend for the Reach lens (BL-011): this canvas only ever shows the
/// active body's tile grid (never other bodies), so the "highlight the connected
/// bodies" the design calls for reads here as a list of the active body's own
/// connections (name + recency tier) — the body-marker glow the design describes
/// belongs on the Solar canvas, out of this lens work's file scope.
void draw_reach_key(const world& w, const std::vector<reach_link>& links, ui_state& state)
{
    std::vector<key_row> rows;
    rows.reserve(links.size());
    for (const reach_link& link : links)
    {
        const auto  it   = w.bodies.find(link.other_body);
        const char* name = (it != w.bodies.end()) ? it->second.name.c_str() : "unknown body";
        const ImU32 c    = reach_tier_colour(link.tier);
        rows.push_back({ c, c, name, key_marker::dot, 0.0f });
    }
    draw_scroll_list_key("##lens_key_reach",
                         "Reach (your trade network)", rows,
                         "no routes from this body", nullptr, state);
}

/// On-canvas legend for the Supply-routes lens (BL-014): one row per aggregated
/// lane touching the active body — a thickness bar log-scaled from convoy_count
/// stands in for the edge-thickness encoding the design specifies for the
/// (out-of-scope-here) Solar-canvas graph rendering, and colour is the shared
/// recency tier.
void draw_supply_routes_key(const world& w, const std::vector<supply_edge>& edges,
                            ui_state& state)
{
    std::vector<key_row> rows;
    rows.reserve(edges.size());
    for (const supply_edge& edge : edges)
    {
        const auto  it   = w.bodies.find(edge.other_body);
        const char* name = (it != w.bodies.end()) ? it->second.name.c_str() : "unknown body";
        const ImU32 c    = reach_tier_colour(edge.tier);
        // Log-scaled thickness (BL-014, settled): a bare completion reads as a thin
        // sliver; heavy repeat traffic saturates toward the bar's full length rather
        // than dominating the row linearly. Expressed as a [0,1] fraction of bar_max
        // (37 = bar_max 40 − base 3) so the shared renderer paints the bar.
        const float frac = std::clamp(6.0f * std::log(1.0f + static_cast<float>(edge.convoy_count)) / 37.0f,
                                      0.0f, 1.0f);
        rows.push_back({ c, c, name, key_marker::bar, frac });
    }
    draw_scroll_list_key("##lens_key_supply",
                         "Supply routes", rows, "no lanes from this body", nullptr, state);
}

/// --- Trade-flow lens (BL-1222; LENSES.md § Trade-flow lens) -------------------
/// The refusal classes' on-screen names, indexed by `trade_refusal` up to `room`
/// (BL-1418: `embargoed` leads, the worst class):
/// the CORPORATION dispatcher's rules, worst first (LENSES.md § Trade-flow lens).
/// The market-viability skill's logistics row classifies MARKET SHELF exports, a
/// different dispatcher with its own order and its own labels; these are not those.
constexpr int k_trade_refusal_count = 10;
constexpr const char* k_trade_refusal_name[k_trade_refusal_count] = {
    "embargoed", "no lane", "price gate", "no route", "front closed", "costly",
    "no propellant", "no room", "no funds", "room",
};
static_assert(static_cast<int>(trade_refusal::room) + 1 == k_trade_refusal_count,
              "one name per refusal class");
static_assert(std::size(palette::trade_refusal_colour) == k_trade_refusal_count,
              "one colour per refusal class");

/// Arrow stroke width for a flow of @p rate units/tick against the body's
/// heaviest flow @p max_rate: 1.5 px for a trickle, 7 px at the heaviest.
float trade_flow_width(float rate, float max_rate)
{
    const float t = (max_rate > 0.0f) ? std::clamp(rate / max_rate, 0.0f, 1.0f) : 0.0f;
    return 1.5f + 5.5f * t;
}

/// The Trade-flow lens key: the class ramp (colour -> class, worst first) and the
/// flow-width scale in units per tick. A fixed-height key, so it takes the
/// begin_lens_key chrome and draws open.
void draw_trade_flow_key(ImDrawList* dl, const ui_state& state, float max_rate, int flows,
                         int markers)
{
    const float pad    = 8.0f;
    const float line_h = ImGui::GetTextLineHeight();
    const float row_h  = line_h + 2.0f;
    const float sw     = 10.0f;

    const float body_h = pad + line_h + 4.0f + line_h + 2.0f
                       + static_cast<float>(k_trade_refusal_count) * row_h + 6.0f
                       + line_h + 2.0f + 3.0f * row_h + pad;
    float x, y, inner_w;
    begin_lens_key(dl, state, body_h, pad, x, y, inner_w);
    (void)inner_w;

    dl->AddText({x, y}, IM_COL32(235, 235, 235, 255), "Trade flow (your surplus)"); // fit-exempt: legend box sized to its measured entries (container 2)
    y += line_h + 4.0f;

    char buf[96];
    std::snprintf(buf, sizeof buf, "Not sent, best reason (%d)", markers);
    dl->AddText({x, y}, IM_COL32(170, 175, 185, 255), buf); // fit-exempt: legend box sized to its measured entries (container 2)
    y += line_h + 2.0f;
    for (int i = 0; i < k_trade_refusal_count; ++i)
    {
        const ImVec2 c{ x + sw * 0.5f + 1.0f, y + line_h * 0.5f };
        dl->AddCircleFilled(c, sw * 0.5f + 1.5f, IM_COL32(10, 12, 18, 230), 12);
        dl->AddCircleFilled(c, sw * 0.5f, palette::trade_refusal_colour[i], 12);
        dl->AddText({x + sw + 8.0f, y}, IM_COL32(220, 220, 228, 255), k_trade_refusal_name[i]); // fit-exempt: legend box sized to its measured entries (container 2)
        y += row_h;
    }
    y += 6.0f;

    std::snprintf(buf, sizeof buf, "Shipped, units/tick (%d)", flows);
    dl->AddText({x, y}, IM_COL32(170, 175, 185, 255), buf); // fit-exempt: legend box sized to its measured entries (container 2)
    y += line_h + 2.0f;
    const float fracs[3] = { 1.0f, 0.5f, 0.1f };
    for (const float f : fracs)
    {
        const float wpx = trade_flow_width(f * max_rate, max_rate);
        const float ly  = y + line_h * 0.5f;
        dl->AddLine({x, ly}, {x + 36.0f, ly}, palette::trade_flow_arrow, wpx);
        if (max_rate > 0.0f)
            std::snprintf(buf, sizeof buf, "%.3g", f * max_rate); // 3 significant: a trickle reads, not 0.0
        else
            std::snprintf(buf, sizeof buf, "%s", "no shipments");
        dl->AddText({x + 44.0f, y}, IM_COL32(220, 220, 228, 255), buf); // fit-exempt: legend box sized to its measured entries (container 2)
        y += row_h;
        if (!(max_rate > 0.0f))
            break;
    }
}

/// BL-362: changes whenever the logistics caches were cleared since the last look.
/// BL-1195: read off world::logistics_cache_generation, which
/// invalidate_logistics_caches and a load bump — exact, where the old proxy (a
/// shrink of world.astar_cost_cache between two looks) missed a clear that was
/// refilled before the next frame.
std::uint64_t logistics_generation(const world& w)
{
    return w.logistics_cache_generation;
}

/// BL-362 rebuild stamp for the per-frame derived views (vision model, marker
/// maps): their inputs move only on a body switch, an econ/day tick, a building
/// or convoy change, or a logistics invalidation — never mid-frame.
struct body_frame_stamp
{
    entity_id     body      = null_entity;
    int           day_tick  = -1;
    std::size_t   buildings = 0;
    std::size_t   convoys   = 0;
    std::size_t   units     = 0; // BL-575: invalidates the unit-marker groups on hire/disband; a march ORDER doesn't move a unit until a tick advances, which day_tick already catches.
    std::uint64_t logi_gen  = ~0ull; // default never matches a live stamp
    bool operator==(const body_frame_stamp&) const = default;
};

body_frame_stamp make_body_frame_stamp(const world& w, entity_id body)
{
    return { body, w.current_day_tick, w.buildings.size(), w.convoys.size(),
             w.units.size(), logistics_generation(w) };
}

/// Nearest-wins marker hit resolution shared by hover and click (BL-031/BL-059):
/// unit outranks building within the glyph radii; the tile fallback stays with
/// the callers. (The market-centre marker kind retired with its glyph — Ben,
/// 2026-10-10; a market is reached through the Market lens or its ledger.) Unit was added above building by
/// BL-575, matching the repeat-click cycle's own order (Battle -> Soldier ->
/// Building -> Province — SELECTION.md § Tile repeat-click selection cycle):
/// a unit standing on a built tile must be reachable on the FIRST click, not
/// only after cycling past the building. Extracted so the two paths cannot
/// drift (BL-362).
///
/// `ground` is the flat point under the cursor; `screen` the cursor itself. A zone that
/// stands upright on the 3D ground is asked with `screen - shift`, the rest with `ground`.
entity_id resolve_marker_hit(const std::vector<marker_hit_zone>& zones, ImVec2 ground, ImVec2 screen)
{
    float     best_unit_d2 = std::numeric_limits<float>::max();
    float     best_bld_d2  = std::numeric_limits<float>::max();
    entity_id unit = null_entity;
    entity_id bld  = null_entity;
    for (const marker_hit_zone& hz : zones)
    {
        const ImVec2 m = hz.stands ? ImVec2{ screen.x - hz.shift.x, screen.y - hz.shift.y } : ground;
        const float dx = m.x - hz.centre.x;
        const float dy = m.y - hz.centre.y;
        const float d2 = dx * dx + dy * dy;
        if (d2 > hz.radius * hz.radius)
            continue;
        if (hz.kind == marker_hit_zone::kind::unit && d2 < best_unit_d2)
        {
            best_unit_d2 = d2;
            unit         = hz.id;
        }
        else if (hz.kind == marker_hit_zone::kind::building && d2 < best_bld_d2)
        {
            best_bld_d2 = d2;
            bld         = hz.id;
        }
    }
    return unit != null_entity ? unit : bld;
}

/// Nearest-wins STRUCTURE hit resolution (BL-601) — resolve_marker_hit's
/// region-grain sibling, and deliberately the general case rather than a nation
/// lookup: a boundary segment carries its own kind and its own corridor width,
/// so a plate rim or a catchment edge joins by producing zones, not by editing
/// this. BL-603 generalises the pattern.
///
/// A point-to-SEGMENT distance, not point-to-point: the target is a line, and a
/// line is only clickable if it is given a corridor. `half_width` is that
/// corridor, and it has nothing to do with how thick the border is drawn.
///
/// @param zones      This frame's boundary segments.
/// @param mx,my      Cursor position, screen px.
/// @param out_kind   Optional; receives the winning zone's kind.
/// @return           The closest structure whose corridor contains the cursor,
///                   or null_entity.
/// BL-603 — which STRUCTURE is this tile part of, as the ACTIVE LENS defines it?
///
/// The area counterpart to `resolve_structure_hit`, which resolves a structure by
/// its boundary. A catchment has no boundary the player aims at — they aim at
/// ground inside it — so this asks the tile instead.
///
/// LENSES.md's routing table has said since 2026-06-15 that "the active lens does
/// not only re-skin the canvas: it DEFINES what the pointer resolves to". This is
/// that rule at the grain the lens actually DRAWS. A lens whose subject is the
/// tile itself (Population) returns none and keeps tile grain — the
/// selection grain follows the drawing, which is the whole rule.
///
/// A structure USED TO have to be an entity here, because that is what a selection
/// is, and the Resource lens's deposit and the Continent lens's plate are regions
/// with no entity id — so both were absent rather than half-supported, on the
/// grounds that highlighting a region the player then cannot select promises a
/// pivot that does not arrive.
///
/// BOTH NOW RESOLVE (Ben, 2026-08-28, choosing option A over giving them real
/// entity ids in world/). They travel in `ui_state::selected_deposit_resource`
/// and `selected_plate` rather than in `selected_entity`, exactly as the battle
/// triple (BL-469) and `selected_province` (BL-511) do — the sanctioned shape in
/// this codebase for a selection whose subject is not an entity. `out_id` carries
/// a synthetic key for them (index + 1), which no caller may treat as an entity:
/// every comparison pairs it with the kind, and the click path dispatches on the
/// kind before it ever reaches `selected_entity`.
///
/// @param tile_to_corp This frame's tile→owning-corp index, already built by the
///                     caller for the Corporation lens's own tint.
structure_kind lens_structure_of_tile(const world& w, const ui_state& state,
                                      entity_id tile,
                                      const std::unordered_map<entity_id, entity_id>& tile_to_corp,
                                      entity_id* out_id,
                                      const continent_state* plates = nullptr,
                                      int grid_w = 0,
                                      const ImVec2* pointer = nullptr)
{
    (void)tile_to_corp; // BL-1406: its only reader, the owner lenses' tile group, retired
    if (out_id != nullptr)
        *out_id = null_entity;
    if (tile == null_entity)
        return structure_kind::none;

    switch (state.overlay)
    {
    case overlay_mode::nations:
    {
        // BL-1323: under the Nations lens the ground IS the nation, so a press
        // anywhere on its territory resolves to it (SELECTION.md § A lens
        // collapses selection to ONE TIER) — the same kind the border band
        // produces, so the click path and its ledger routing are the band's.
        const auto nit = w.tile_to_nation.find(tile);
        if (nit == w.tile_to_nation.end() || nit->second == null_entity
            || w.nations.find(nit->second) == w.nations.end())
            return structure_kind::none;
        if (out_id != nullptr)
            *out_id = nit->second;
        return structure_kind::nation;
    }
    case overlay_mode::market:
    case overlay_mode::scarcity:
    {
        // Both lenses draw the catchment: Market tints it, Scarcity blocks it.
        // Same structure, so the same pivot — and `market_for_tile` is the very
        // function the two fills already key on, so the highlight can never
        // disagree with the wash it sits under.
        const entity_id m = market_for_tile(w, tile);
        if (m == null_entity)
            return structure_kind::none;
        if (out_id != nullptr)
            *out_id = m;
        return structure_kind::market;
    }
    case overlay_mode::resource:
    {
        // The deposit as DRAWN: every tile whose selected-resource deposit is
        // non-zero. Not a flood fill — the lens itself does not do one ("any tile
        // carrying the resource is part of the deposit", LENSES.md), and the
        // selection grain must follow the drawing or the highlight would disagree
        // with the wash under it. So the whole resource on this body is one
        // structure, and its key is the resource index.
        //
        // A SPLIT tile belongs to several deposits (Ben, 2026-10-04: a toggled set,
        // pie wedges). The press resolves to the wedge under @p pointer (offset from
        // the hex centre); with no pointer it takes the first in toggle order.
        const auto tit = w.tiles.find(tile);
        if (tit == w.tiles.end())
            return structure_kind::none;
        resource_type on_tile[ui_state::k_lens_resource_cap];
        const int n = lens_resources_on_tile(prospect_view_of(w, tit->second.body,
                                                              state.spectating && state.god_view),
                                             state, tit->second, on_tile);
        if (n == 0)
            return structure_kind::none;
        const int k = (pointer != nullptr) ? lens_wedge_at(*pointer, n) : 0;
        if (out_id != nullptr)
            *out_id = static_cast<entity_id>(on_tile[k]) + 1u; // synthetic; +1 keeps 0 = none
        return structure_kind::deposit;
    }
    case overlay_mode::throughput:
    {
        // BL-1353: THE GROUND, for the hover card only (Ben, 2026-10-20, option A).
        // The ground as DRAWN: a cell the field filled is the player nation's own,
        // -1 is somebody else's and stays bare, so it resolves to nothing. Reading
        // the field the fill reads means the card can never light ground the lens
        // left blank. The click path treats this kind as no answer.
        const auto tit = w.tiles.find(tile);
        if (tit == w.tiles.end() || state.lp_reaching_gw <= 0)
            return structure_kind::none;
        const std::size_t idx =
            static_cast<std::size_t>(tit->second.grid_y) * static_cast<std::size_t>(state.lp_reaching_gw)
            + static_cast<std::size_t>(tit->second.grid_x);
        if (idx >= state.lp_reaching.size() || state.lp_reaching[idx] < 0.0f)
            return structure_kind::none;
        if (out_id != nullptr)
            *out_id = tile;
        return structure_kind::ground;
    }
    case overlay_mode::continent:
    {
        // The plate as drawn: the Voronoi region of `plate_id`. A stagnant-lid
        // body has one plate owning everything, which is a legitimate answer
        // rather than a degenerate one — the key is still stable.
        if (plates == nullptr || plates->plate_id.empty() || grid_w <= 0)
            return structure_kind::none;
        const auto tit = w.tiles.find(tile);
        if (tit == w.tiles.end())
            return structure_kind::none;
        const std::size_t idx =
            static_cast<std::size_t>(tit->second.grid_y) * static_cast<std::size_t>(grid_w)
            + static_cast<std::size_t>(tit->second.grid_x);
        if (idx >= plates->plate_id.size())
            return structure_kind::none;
        const int pid = plates->plate_id[idx];
        if (pid < 0)
            return structure_kind::none;
        if (out_id != nullptr)
            *out_id = static_cast<entity_id>(pid) + 1u; // synthetic; +1 keeps 0 = none
        return structure_kind::plate;
    }
    // BL-1406: the Corporation / Company owner groups retired with their lenses.
    default:
        return structure_kind::none;
    }
}

entity_id resolve_structure_hit(const std::vector<structure_hit_zone>& zones,
                                float mx, float my,
                                structure_kind* out_kind = nullptr)
{
    float     best_d2 = std::numeric_limits<float>::max();
    entity_id best    = null_entity;
    for (const structure_hit_zone& hz : zones)
    {
        const float ax = hz.b.x - hz.a.x;
        const float ay = hz.b.y - hz.a.y;
        const float len2 = ax * ax + ay * ay;
        float t = 0.0f;
        if (len2 > 0.0f)
            t = std::clamp(((mx - hz.a.x) * ax + (my - hz.a.y) * ay) / len2, 0.0f, 1.0f);
        const float dx = mx - (hz.a.x + ax * t);
        const float dy = my - (hz.a.y + ay * t);
        const float d2 = dx * dx + dy * dy;
        if (d2 > hz.half_width * hz.half_width || d2 >= best_d2)
            continue;
        best_d2 = d2;
        best    = hz.id;
        if (out_kind != nullptr)
            *out_kind = hz.kind;
    }
    return best;
}

// --- Right-click orders (BL-1443; SELECTION.md § Right-click orders) ---------

/// The player's own units a right-click orders: the selected unit, or every unit
/// of its group when the band shows the group (the same grouping the counter and
/// `unit_group_of` use — same owner, same tile, empty units skipped). Ascending
/// id. Empty when the selection is not a unit of the player's.
std::vector<entity_id> order_units_of(const world& w, const ui_state& state)
{
    std::vector<entity_id> out;
    const auto it = w.units.find(state.selected_entity);
    if (it == w.units.end() || !is_player_side(w, it->second.owner))
        return out;
    // BL-1508: the dragged group, while the band shows it (the units are pruned each frame).
    if (state.selection_unit_group && !state.selected_units.empty()
        && std::find(state.selected_units.begin(), state.selected_units.end(), state.selected_entity)
               != state.selected_units.end())
        return state.selected_units;
    if (!state.selection_unit_group)
    {
        out.push_back(state.selected_entity);
        return out;
    }
    for (const auto& [uid, uc] : w.units)
        if (uc.count > 0 && uc.position == it->second.position && uc.owner == it->second.owner)
            out.push_back(uid);
    if (out.empty())
        out.push_back(state.selected_entity);
    std::sort(out.begin(), out.end());
    return out;
}

/// What a right-click on @p tile would order @p units to do.
struct unit_order_target
{
    int       kind   = 0;           ///< 0 none, 1 move, 2 attack, 3 declare hostility and attack,
                                    ///< 4 back aboard (units in the surf, on their own water).
    entity_id nation = null_entity; ///< The nation whose stack stands on the tile (2, 3).
};

unit_order_target resolve_unit_order(const world& w, const std::vector<entity_id>& units,
                                     entity_id tile)
{
    unit_order_target t;
    if (units.empty() || tile == null_entity)
        return t;
    const auto tit = w.tiles.find(tile);
    // BACK ABOARD (Ben, 2026-11-27, NR-1274 (b)): units in the surf of a landing, pressed
    // on their own water - their transport's tile - break off and go back aboard, free.
    {
        bool all_surf = true;
        for (entity_id u : units)
            if (const auto uit = w.units.find(u); uit == w.units.end() || uit->second.landing_ship == null_entity
                                                   || uit->second.position != tile)
                all_surf = false;
        if (all_surf)
        {
            t.kind = 4;
            return t;
        }
    }
    if (tit == w.tiles.end() || is_water(tit->second.substrate))
        return t; // a land march only: water is ignored
    bool all_here = true;
    for (entity_id u : units)
        if (const auto uit = w.units.find(u); uit == w.units.end() || uit->second.position != tile)
            all_here = false;
    if (all_here)
        return t; // already there: nothing to order
    // One nation per tile (MILITARY.md § Marching): the lowest-id foreign unit names it.
    entity_id lowest = null_entity;
    for (const auto& [uid, uc] : w.units)
        if (uc.count > 0 && uc.position == tile && !is_player_side(w, uc.owner)
            && (lowest == null_entity || uid < lowest))
        {
            lowest   = uid;
            t.nation = uc.owner;
        }
    if (t.nation == null_entity)
        t.kind = 1;
    else
        t.kind = is_hostile(w, player_actor(w), t.nation) ? 2 : 3;
    return t;
}

} // namespace

// BEFORE THE FIRST ECONOMY STEP the report holds no resolve, and a world that has
// not ticked still has its generated hubs: a capture of the lens on the 1960 start
// read "No source makes Logistic Points here", which is a worse lie than the one
// BL-1352 came to fix. So an empty report falls back to ONE resolve - guarded by
// the frame stamp `update_body_vision` uses, which carries `current_day_tick`, the
// building count and the logistics generation, so a paused game resolves once
// rather than once a frame. Shared with the tile card's Logistics section (BL-1354),
// which read the bare report and said "Makes none" on a port while the lens key,
// one panel over, said that port made 120.
const lp_tick& logistic_points_or_fallback(world& w, entity_id body, const lp_tick& resolved)
{
    if (!resolved.sources.empty() || !resolved.nations.empty())
        return resolved;
    static body_frame_stamp s_fallback_stamp;
    static lp_tick          s_fallback;
    const body_frame_stamp stamp = make_body_frame_stamp(w, body);
    if (stamp != s_fallback_stamp)
    {
        s_fallback_stamp = stamp;
        s_fallback       = resolve_logistic_points(w);
    }
    return s_fallback;
}

void update_body_throughput(world& w, ui_state& state, const recipe_registry& reg,
                            const lp_tick& resolved)
{
    // IT READS THE TICK'S OWN RESOLVE, IT DOES NOT RUN ONE (BL-1352). The economy
    // step already resolves this tick's Logistic Points and the report carries the
    // answer, so the lens reads @p resolved — a walk over its source rows, no
    // Dijkstra. A resolve costs a bounded flood per (nation, network, body), which
    // is affordable once a tick in the sim and not affordable again per frame: the
    // first cut of this read did resolve its own, and a verify run of the lens went
    // from seconds to not finishing.
    state.lp_anchors.clear();
    state.lp_anchor_total = 0.0f;
    state.lp_anchor_max   = 0.0f;
    state.lp_reach_max    = 0.0f;
    state.lp_reach_p90    = 0.0f;
    state.lp_reaching.clear();
    state.lp_reaching_gw  = 0;
    state.lp_reaching_gh  = 0;
    // BL-1732: EVERY ARMING OPENS ON BOTH (Ben, 2026-11-22). Taken on the edge, so a
    // view the player picked holds while the lens stays up.
    {
        const bool armed = state.overlay == overlay_mode::throughput;
        if (armed && !state.lp_view_was_armed)
            state.lp_network_view = 0;
        state.lp_view_was_armed = armed;
    }
    const bool view_rail = state.lp_network_view == 1, view_road = state.lp_network_view == 2;
    state.lp_supplied.clear();
    state.lp_requested.clear();
    state.lp_on_road.clear();
    state.lp_granted.clear();
    state.lp_chain.clear();
    state.lp_track.clear();
    state.lp_legs.clear();
    state.lp_dashes.clear(); // BL-1456
    state.lp_links.clear();
    state.lp_both_cells = state.lp_both_added = 0;
    state.lp_both_supplied = state.lp_both_requested = 0.0;
    state.lp_both_road_supplied = state.lp_both_road_requested = 0.0;
    state.lp_both_leg_supplied = state.lp_both_leg_requested = 0.0;
    state.lp_hover_link      = 0;
    state.lp_hover_links     = 0;
    state.lp_hover_chain     = 0;
    state.lp_hover_granted   = 0.0f;
    state.lp_hover_supplied  = 0.0f;
    state.lp_hover_requested = 0.0f;
    state.lp_hover_road      = false;
    state.lp_player_pool     = 0.0f;
    state.lp_player_claim    = 0.0f;
    state.lp_player_need     = 0.0f;
    state.lp_player_prod     = 0.0f;
    state.lp_player_supply    = 0.0f;
    state.lp_player_shipping = 0.0f;
    state.lp_player_sources  = 0;
    state.lp_player_known    = false;
    state.lp_hover_tile      = null_entity;
    state.lp_hover_reached   = false;
    state.lp_hover_no_port   = false;
    state.lp_hover_reaching  = 0.0f;
    state.lp_hover_sources   = 0;
    state.lp_hover_consumed  = 0.0f;
    state.lp_hover_need      = 0.0f;
    state.lp_hover_consumers = 0;

    // Off by default in every sense: no lens, no work. The lens is the only reader,
    // and the pools must not be built when nobody is looking at them — LP is a rate,
    // and a rate nobody consumes is exactly the write-only accumulator LOGISTICS.md
    // rule 3 deleted military_points for.
    if (state.overlay != overlay_mode::throughput || state.active_body == null_entity)
        return;

    // BL-1352: THE REAL SOURCES, and only those. This read used to be
    // `active_lp_anchor_pools` — a flat rate at every population centre, port and
    // hub, from a Logistic Point system that had already been retired — so the lens
    // showed cities supplying logistics while the economy ran on a different model
    // entirely, and that is what Ben saw in play. What it shows now is what
    // `resolve_logistic_points` resolves: each running hub, station and port on this
    // body with the points it actually makes, its upkeep shortfall already folded in.
    // Cities make none and so appear nowhere.
    //
    // The surface itself — per-tile numbers, the player's own nation, the taglines
    // dropped — is BL-1353's; this item only stops the lens drawing a quantity that
    // does not exist. The field ramp below is still PLACEMENT's reach field, which
    // is a different question again, and BL-1353 owns replacing it.
    //
    // What lands in `ui_state` is a photograph of the last resolved tick, retaken
    // every frame from the report — never banked, never fed back to the sim.
    (void)reg;

    const lp_tick& lp = logistic_points_or_fallback(w, state.active_body, resolved);
    state.lp_anchors.reserve(lp.sources.size());
    for (const lp_source_row& src : lp.sources)
    {
        // A source on NOBODY'S GROUND feeds no nation's pool (logistic_points.cpp), so
        // drawing its ring would be the very lens-versus-economy disagreement BL-1352
        // came to end (cold review). BL-1353: and a source on ANOTHER NATION's ground is
        // not this lens's subject either - the lens is the player's own network.
        if (src.nation == null_entity)
            continue;
        // BL-1356 (NR-1057): a source off the chain adds nothing to the pool, so it
        // draws no ring either - the key's sum and the rings stay one answer.
        if (!src.connected)
            continue;
        if (state.lp_player_known)
        {
            const entity_id pn2 = player_nation(w); // BL-1407: the player IS its nation
            if (src.nation != pn2)
                continue;
        }
        // BL-1732: a network view rings its own sources; ports ride every view.
        if ((view_rail && src.network == lp_network::road) || (view_road && src.network == lp_network::rail))
            continue;
        const auto tit = w.tiles.find(src.tile);
        if (tit == w.tiles.end() || tit->second.body != state.active_body)
            continue;
        // ONE MARK A TILE. A tile can carry a hub AND a station; the mark is read back
        // by a lower_bound on the tile, so two rows for one tile would show one of them
        // and count both. They are summed instead, which is what the tile makes.
        const auto at = std::find_if(state.lp_anchors.begin(), state.lp_anchors.end(),
                                     [&](const ui_state::lp_anchor& a) { return a.tile == src.tile; });
        if (at != state.lp_anchors.end())
            at->lp += src.made;
        else
            state.lp_anchors.push_back({ src.tile, src.made });
    }

    // BL-1353: THE PLAYER'S OWN NATION, AND A NUMBER FOR EVERY TILE OF IT.
    //
    // Ben, 2026-10-16: "The lens should also be player facing, so we can see only the
    // player's home nation's road network and points", and "give a number to each
    // tile, so we can see exactly how many points we have". So the field stops being
    // the reach cost - a different question, as LENSES.md itself notes - and becomes
    // the COVERAGE the player nation's own sources give each of its tiles, which is
    // the quantity BL-1309 made per-tile and the doc's old "it cannot vary" argument
    // no longer describes.
    //
    // Whose nation: the player seat is a corporation with a home nation, or a nation
    // itself (the player is a major nation since 2026-10-10). With neither, the lens
    // has nobody to be player-facing for and draws no field at all rather than
    // quietly falling back to everybody's.
    {
        const entity_id pn = player_nation(w); // BL-1407: the player IS its nation
        const auto bit = w.bodies.find(state.active_body);
        if (pn != null_entity && bit != w.bodies.end())
        {
            state.lp_player_known = true;
            const int gw = bit->second.grid_width, gh = bit->second.grid_height;
            state.lp_reaching_gw = gw;
            state.lp_reaching_gh = gh;
            state.lp_reaching.assign(static_cast<std::size_t>(std::max(0, gw))
                                         * static_cast<std::size_t>(std::max(0, gh)), -1.0f);
            // One memo for the whole field: `lp_coverage_at` builds each of the host
            // nation's sources' own field once (BL-1356 routes per source) and answers
            // every later tile from them, so filtering to ONE nation is what makes a
            // per-tile read affordable here at all - a bounded flood per source, not
            // one per tile.
            lp_reach_memo memo;
            const std::vector<entity_id>& raster = body_tile_grid(w, state.active_body);
            for (std::size_t i = 0; i < raster.size() && i < state.lp_reaching.size(); ++i)
            {
                const entity_id tid = raster[i];
                if (tid == null_entity)
                    continue;
                const auto nit = w.tile_to_nation.find(tid);
                if (nit == w.tile_to_nation.end() || nit->second != pn)
                    continue; // somebody else's ground: not this lens's subject
                // ABSOLUTE POINTS (Ben, 2026-10-24): what reaches this tile from the
                // nation's qualifying sources, in LP/tick - not the share of a request.
                state.lp_reaching[i] = lp_points_reaching(w, memo, lp, tid);
            }

            // THE TWO NUMBERS, AND THE ROAD'S COLOUR (Ben, 2026-10-24; LENSES.md
            // § Logistics lens). A road carries the routed FLOW through it - every
            // request whose route to the capital crosses it, and what those requests
            // were granted (`lp_route_flow`, read back off the same per-source fields
            // the resolver routed on, through this frame's memo). Any other tile of the
            // nation carries the points reaching it over its own buildings' need.
            const std::size_t n = state.lp_reaching.size();
            state.lp_supplied.assign(n, -1.0f);
            state.lp_requested.assign(n, -1.0f);
            state.lp_on_road.assign(n, 0);
            state.lp_granted.assign(n, -1.0f);
            std::unordered_map<entity_id, float> own_need;
            for (const lp_building_row& br : lp.buildings)
                if (br.nation == pn && br.need > 0.0f)
                    if (const auto b2 = w.buildings.find(br.building); b2 != w.buildings.end())
                        own_need[b2->second.tile] += br.need;
            // Held across frames on the body's stamp (tick, buildings, logistics
            // generation): the walks back are a read of this tick's routing, so the
            // answer only moves when one of those does.
            // The rail and sea LEGS, each road tile's REACH, and the body's track ride the
            // same stamp (Ben, 2026-10-25; LENSES.md § Logistics lens, "Every link of the
            // chain"): all three are reads of this tick's routing and of the network it
            // ran on, so they move only when the flow does - plus the track count, which
            // a line laid between ticks moves without a building.
            static body_frame_stamp                       s_flow_stamp;
            static entity_id                              s_flow_nation = null_entity;
            static std::size_t                            s_flow_track  = ~std::size_t{0};
            static std::unordered_map<entity_id, lp_flow> s_flow;
            static std::vector<ui::lp_leg>                s_legs;
            static std::vector<std::uint8_t>              s_reached; // per raster cell: a connected source reaches it
            static std::vector<std::uint8_t>              s_track;   // per raster cell: rail track
            const body_frame_stamp fstamp = make_body_frame_stamp(w, state.active_body);
            if (fstamp != s_flow_stamp || pn != s_flow_nation || w.rail_track.size() != s_flow_track)
            {
                s_flow_stamp  = fstamp;
                s_flow_nation = pn;
                s_flow_track  = w.rail_track.size();
                s_flow        = lp_route_flow(w, memo, lp, pn, state.active_body);
                s_legs        = ui::lp_chain_legs(w, memo, lp, pn, state.active_body);
                // REACH, KEPT APART FROM TRAFFIC: `lp_route_to`'s `reached` - some
                // source of the nation reaches the tile and is tied to the capital.
                // Asked of the player's road tiles only, the tiles the lens colours.
                s_reached.assign(n, 0);
                s_track.assign(n, 0);
                for (std::size_t i = 0; i < raster.size() && i < n; ++i)
                {
                    const entity_id tid = raster[i];
                    if (tid == null_entity)
                        continue;
                    if (w.rail_track.count(tid) != 0)
                        s_track[i] = 1;
                    if (state.lp_reaching[i] < 0.0f)
                        continue;
                    const auto tc = w.tiles.find(tid);
                    if (tc != w.tiles.end() && tile_has_road(tc->second))
                        s_reached[i] = lp_route_to(w, memo, pn, state.active_body, tid).reached ? 1 : 0;
                }
            }
            const std::unordered_map<entity_id, lp_flow>& flow = s_flow;
            state.lp_chain.assign(n, 0);
            if (!view_road) // BL-1732: the Road view draws no track
                state.lp_track = s_track;
            for (std::size_t i = 0; i < raster.size() && i < n; ++i)
            {
                if (state.lp_reaching[i] < 0.0f)
                    continue;
                const entity_id tid = raster[i];
                const auto tc = w.tiles.find(tid);
                // BL-1732: the Rail view carries no road link at all.
                if (tc != w.tiles.end() && tile_has_road(tc->second) && !view_rail)
                {
                    const auto fit = flow.find(tid);
                    state.lp_on_road[i]   = 1;
                    // SUPPLIED is what the chain COULD deliver through the road -
                    // Ben's 2x-green / 0.5x-yellow scale needs supply able to exceed
                    // the request - not the grant, which never can.
                    state.lp_supplied[i]  = fit != flow.end() ? fit->second.available : 0.0f;
                    state.lp_granted[i]   = fit != flow.end() ? fit->second.granted   : 0.0f;
                    state.lp_requested[i] = fit != flow.end() ? fit->second.requested : 0.0f;
                    // CARRYING, CONNECTED-IDLE, OR OFF THE CHAIN (Ben, 2026-10-25: "an
                    // unused road between them reads 0,0"). A road no routed request
                    // crosses but a connected source reaches is on the chain: it reads
                    // IDLE, and what it could carry is the points reaching it.
                    if (state.lp_requested[i] > 0.0f)
                        state.lp_chain[i] = 2;
                    else if (i < s_reached.size() && s_reached[i] != 0)
                    {
                        state.lp_chain[i]    = 1;
                        state.lp_supplied[i] = std::max(state.lp_supplied[i], state.lp_reaching[i]);
                    }
                }
                // Ben, 2026-10-24: POINTS ARE SHOWN ON THE NETWORK ONLY - the roads, and
                // (2026-10-25) the rail and sea legs below - so a tile off it carries no
                // numbers; its hover card still explains it.
                (void)own_need;
            }
            // THE RAIL AND SEA LEGS onto the same cells: a leg's run carries its routed
            // flow along its whole length, so track and water between two stations or a
            // port and its landing read as one link, not as a gap.
            //
            // ONE COLOUR PER TILE, BOTH NETWORKS ADDED TOGETHER (Ben, 2026-10-26; LENSES.md
            // § Logistics lens). A tile carrying a road AND a leg sums the two networks'
            // flows - supplied with supplied, requested with requested - and is coloured
            // and labelled once from that sum; where legs share a tile their shares add
            // too, because they are different shares. The one share NOT added is a leg's
            // own at its END on a road the routed flow already names: `lp_route_flow`
            // lays a rail or sea link's share on its two end tiles (a rail field is point
            // to point), so there the road's figure already holds the leg's traffic, and
            // adding it again would count one request twice.
            const int lgw = state.lp_reaching_gw;
            state.lp_links.assign(n, 0);
            for (std::size_t i = 0; i < n; ++i)
                if (state.lp_on_road[i] == 1)
                    state.lp_links[i] = 1;
            // The road's own part and the legs' part, kept apart for the verify census
            // (the tile's figure is their sum; `logistics_roads` reports all three).
            const std::vector<float> road_sup(state.lp_supplied), road_req(state.lp_requested);
            std::vector<float> leg_sup(n, 0.0f), leg_req(n, 0.0f);
            state.lp_legs.reserve(s_legs.size());
            for (const ui::lp_leg& leg : s_legs)
            {
                if (view_road && leg.network == lp_network::rail)
                    continue; // BL-1732: the Road view carries no rail leg (sea legs ride every view)
                ui_state::lp_leg_view lv;
                lv.network   = static_cast<std::uint8_t>(leg.network);
                lv.chain     = leg.requested > 0.0f ? 2 : 1;
                lv.requested = leg.requested;
                lv.granted   = leg.granted;
                lv.available = leg.available;
                for (std::size_t j = 0; j < leg.tiles.size(); ++j)
                {
                    const entity_id tid = leg.tiles[j];
                    const auto tc = w.tiles.find(tid);
                    if (tc == w.tiles.end() || tc->second.body != state.active_body || lgw <= 0)
                        continue;
                    const std::size_t i = static_cast<std::size_t>(tc->second.grid_y)
                                        * static_cast<std::size_t>(lgw)
                                        + static_cast<std::size_t>(tc->second.grid_x);
                    if (i >= n)
                        continue;
                    lv.cells.push_back(static_cast<int>(i));
                    const bool end = j == 0 || j + 1 == leg.tiles.size();
                    const bool road_holds_it = end && (state.lp_links[i] & 1u) != 0
                                            && flow.find(tid) != flow.end();
                    if (state.lp_on_road[i] == 0)
                    {
                        state.lp_on_road[i] = leg.network == lp_network::rail ? 2 : 3;
                        state.lp_supplied[i] = state.lp_requested[i] = state.lp_granted[i] = 0.0f;
                    }
                    state.lp_links[i] |= leg.network == lp_network::rail ? 2u : 4u;
                    if (!road_holds_it)
                    {
                        state.lp_supplied[i]  += leg.available;
                        state.lp_requested[i] += leg.requested;
                        state.lp_granted[i]   += leg.granted;
                        leg_sup[i] += leg.available;
                        leg_req[i] += leg.requested;
                    }
                    // Carrying beats idle beats not tied to the capital, across both networks.
                    state.lp_chain[i] = std::max<std::uint8_t>(state.lp_chain[i], lv.chain);
                }
                state.lp_legs.push_back(std::move(lv));
            }
            for (std::size_t i = 0; i < n; ++i)
            {
                if ((state.lp_links[i] & 1u) == 0 || (state.lp_links[i] & 6u) == 0)
                    continue; // one network only
                ++state.lp_both_cells;
                state.lp_both_supplied      += state.lp_supplied[i];
                state.lp_both_requested     += state.lp_requested[i];
                state.lp_both_road_supplied += std::max(0.0f, road_sup[i]);
                state.lp_both_road_requested += std::max(0.0f, road_req[i]);
                state.lp_both_leg_supplied  += leg_sup[i];
                state.lp_both_leg_requested += leg_req[i];
                if (leg_sup[i] > 0.0f || leg_req[i] > 0.0f)
                    ++state.lp_both_added;
            }
            // BL-1353: the ground card's WHY for the tile under the pointer. The card
            // holds a const world, so it is read here, off the memo the loop above
            // just filled - a lookup, not a flood. The hovered kind is last frame's,
            // the same one-frame lag every hover mark on this canvas already carries.
            if (state.hovered_structure_kind == structure_kind::ground
                && state.hovered_structure != null_entity)
            {
                lp_coverage_why why;
                (void)lp_coverage_at(w, memo, state.hovered_structure, &why);
                state.lp_hover_reaching =
                    lp_points_reaching(w, memo, lp, state.hovered_structure, &state.lp_hover_sources);
                // What the tile's buildings CONSUMED this tick (their granted claims)
                // against what they need at their run - the resolve's own rows.
                for (const lp_building_row& br : lp.buildings)
                {
                    const auto bit2 = w.buildings.find(br.building);
                    if (bit2 == w.buildings.end() || bit2->second.tile != state.hovered_structure)
                        continue;
                    state.lp_hover_consumed += br.granted;
                    state.lp_hover_need     += br.need;
                    ++state.lp_hover_consumers;
                }
                state.lp_hover_reached  = why.reached;
                state.lp_hover_network  = static_cast<int>(why.network);
                state.lp_hover_distance = why.distance;
                state.lp_hover_used     = why.used;
                state.lp_hover_blocked  = why.blocked;
                state.lp_hover_no_port  = why.no_port;
                state.lp_hover_tile     = state.hovered_structure;
                // The card's stacked pair is the tile's own two numbers, read back.
                if (const auto ht = w.tiles.find(state.hovered_structure);
                    ht != w.tiles.end() && ht->second.body == state.active_body)
                {
                    const std::size_t hi = static_cast<std::size_t>(ht->second.grid_y)
                                         * static_cast<std::size_t>(gw)
                                         + static_cast<std::size_t>(ht->second.grid_x);
                    if (hi < n && state.lp_supplied[hi] >= 0.0f)
                    {
                        state.lp_hover_supplied  = state.lp_supplied[hi];
                        state.lp_hover_requested = state.lp_requested[hi];
                        state.lp_hover_road      = state.lp_on_road[hi] != 0;
                        state.lp_hover_granted   = std::max(0.0f, state.lp_granted[hi]);
                        state.lp_hover_link      = state.lp_on_road[hi];
                        state.lp_hover_links     = hi < state.lp_links.size() ? state.lp_links[hi] : 0;
                        state.lp_hover_chain     = hi < state.lp_chain.size() ? state.lp_chain[hi] : 0;
                    }
                }
            }
            // And the player nation's own figures for the key - read off `lp`, the
            // resolve this function actually settled on, NOT `resolved`: before the
            // first economy step the report is empty and `lp` is the guarded fallback
            // (BL-1352), which is exactly the case a --verify capture runs in. Reading
            // the report here printed "your 0 source(s) make 0" on a world with 55.
            for (const lp_nation_row& r : lp.nations)
                if (r.nation == pn)
                {
                    // GENERATED and CONSUMED, both absolute (Ben, 2026-10-24): the pool
                    // its connected sources made, and what production, the units' supply and
                    // the shipments actually drew from it this tick.
                    state.lp_player_pool     = r.pool;
                    state.lp_player_claim    = r.claim[0] + r.claim[1] + r.claim[2];
                    state.lp_player_prod     = r.granted[0] + r.granted[1] + r.granted[2];
                    state.lp_player_supply   = r.supply_granted;
                    state.lp_player_shipping = r.trade_drawn;
                }
            // What the nation's producers NEED at their run, whatever reaches them: the
            // claim is need x cover, so on uncovered ground it reads 0 and hides the
            // very shortfall the key is there to show.
            for (const lp_building_row& br : lp.buildings)
                if (br.nation == pn)
                    state.lp_player_need += br.need;
            for (const lp_source_row& src : lp.sources)
                if (src.nation == pn && src.connected) // BL-1356: only those feeding the pool
                    ++state.lp_player_sources;

            // BL-1456 (Ben, 2026-10-29; LENSES.md § Logistics lens, "A unit off the road
            // is joined to it by a dashed line"). Each of the PLAYER's units on this body
            // that stands off its network: a dash from the road tile its supply is paid
            // at (`unit_supply_draw_tile`, the resolver's own search, within 8) to the
            // unit, coloured by its granted share LINEARLY (Ben, 2026-10-29); past its 8
            // tiles, a RED dash in the short past-its-roads rhythm to the nearest road its
            // network reaches, searched to 32 for this display only (none in bound: no
            // dash). A unit on the network draws none.
            //
            // GEOMETRY AND COLOUR FROM ONE MOMENT. The geometry is the unit's position
            // now; the share is the last resolve's. So the row's share colours the dash
            // only when the road the unit would be paid at NOW is the road the row was
            // paid at; otherwise the dash forecasts, coloured by the cover at that road
            // now. A unit that walked back onto a road draws no dash, whatever its row.
            //
            // Held across frames on the body's stamp, the track count (as the flow is)
            // and the player units' positions. A miss builds the nation's REACHED SET
            // once (`lp_reached_tiles`, the same per-source fields routing reads), so
            // each tile the searches visit is one lookup, not a routing.
            {
                constexpr int k_dash_display_steps = 32;
                static body_frame_stamp                             s_dash_stamp;
                static entity_id                                    s_dash_nation = null_entity;
                static std::size_t                                  s_dash_track  = ~std::size_t{0};
                static std::vector<std::pair<entity_id, entity_id>> s_dash_units; // (unit, tile)
                static std::vector<ui_state::lp_dash_view>          s_dashes;
                std::vector<std::pair<entity_id, entity_id>> units_here;
                for (const auto& [uid, u] : w.units)
                {
                    if (u.owner != pn || u.count <= 0)
                        continue;
                    const auto ut = w.tiles.find(u.position);
                    if (ut != w.tiles.end() && ut->second.body == state.active_body)
                        units_here.emplace_back(uid, u.position);
                }
                std::sort(units_here.begin(), units_here.end()); // ascending id: w.units is unordered
                if (fstamp != s_dash_stamp || pn != s_dash_nation || units_here != s_dash_units
                    || w.rail_track.size() != s_dash_track)
                {
                    s_dash_stamp  = fstamp;
                    s_dash_nation = pn;
                    s_dash_track  = w.rail_track.size();
                    s_dash_units  = units_here;
                    s_dashes.clear();
                    std::map<entity_id, const lp_supply_row*> rows;
                    for (const lp_supply_row& sr : lp.supplies)
                        rows[sr.unit] = &sr;
                    const auto cell_of = [&](entity_id t) -> int {
                        const auto tc = w.tiles.find(t);
                        if (tc == w.tiles.end() || gw <= 0)
                            return -1;
                        return tc->second.grid_y * gw + tc->second.grid_x;
                    };
                    const std::unordered_set<entity_id> reach =
                        units_here.empty() ? std::unordered_set<entity_id>{}
                                           : lp_reached_tiles(w, memo, pn, state.active_body);
                    const std::function<bool(entity_id)> reached = [&](entity_id t) {
                        return reach.count(t) != 0;
                    };
                    for (const auto& [uid, tile] : units_here)
                    {
                        int steps = -1;
                        entity_id road = unit_supply_draw_tile(w, reached, tile,
                                                               lp_offroad_draw_steps, &steps);
                        if (road == tile)
                            continue; // on the network: its request is the road's own
                        ui_state::lp_dash_view d;
                        d.unit = uid;
                        const auto rit = rows.find(uid);
                        if (road == null_entity)
                        {
                            road = unit_supply_draw_tile(w, reached, tile, k_dash_display_steps, &steps);
                            if (road == null_entity)
                                continue; // no road of its network in display bound
                            d.red = true;
                            d.t   = 0.0f;
                        }
                        else if (rit != rows.end() && rit->second->paid_tile == road)
                        {
                            // The road the last resolve paid at: its granted share.
                            d.t = rit->second->need > 0.0f
                                ? std::clamp(rit->second->share_permille / 1000.0f, 0.0f, 1.0f)
                                : 1.0f;
                        }
                        else
                        {
                            // Moved since that resolve, or none served it yet (the guarded
                            // fallback carries no supply claims): a FORECAST, the cover at
                            // the road it would be paid at now.
                            d.forecast = true;
                            d.t = std::clamp(lp_route_to(w, memo, pn, state.active_body, road).cover,
                                             0.0f, 1.0f);
                        }
                        d.road_cell = cell_of(road);
                        d.unit_cell = cell_of(tile);
                        if (d.road_cell >= 0 && d.unit_cell >= 0)
                            s_dashes.push_back(d);
                    }
                }
                if (!view_rail) // BL-1732: a dash joins a unit to its ROAD
                    state.lp_dashes = s_dashes;
            }
        }
    }

    // SORT BEFORE REDUCING. `pools` is an unordered_map, so both the legend's
    // total and the draw's lower_bound would otherwise depend on hash layout —
    // float addition is not associative, and a legend whose number moves with
    // the allocator is not a legend.
    std::sort(state.lp_anchors.begin(), state.lp_anchors.end(),
              [](const ui_state::lp_anchor& a, const ui_state::lp_anchor& b) {
                  return a.tile < b.tile;
              });
    for (const ui_state::lp_anchor& a : state.lp_anchors)
    {
        state.lp_anchor_total += a.lp;
        state.lp_anchor_max = std::max(state.lp_anchor_max, a.lp);
    }

    // The field ramp's denominator. `body_reach_field` is a CACHE HIT here — the
    // caller warms it for this same body one line earlier — so this is a vector
    // read, not a Dijkstra, and the const draw below still triggers nothing.
    // Max over a vector is order-independent, so it is deterministic where a
    // float sum over a hash map would not be.
    const std::vector<float>& reach = body_reach_field(w, state.active_body);
    std::vector<float> finite;
    finite.reserve(reach.size());
    for (const float c : reach)
        if (c >= 0.0f && !std::isinf(c))
        {
            state.lp_reach_max = std::max(state.lp_reach_max, c);
            finite.push_back(c);
        }

    // The 90th percentile, which is what the field ramp actually divides by.
    // nth_element rather than a full sort: this runs once per lens-active frame
    // over ~31k values, and the ramp needs one order statistic, not an ordering.
    // Deterministic despite nth_element's unspecified partial order, because only
    // the value AT the position is read — and equal values are equal.
    if (!finite.empty())
    {
        const std::size_t k = (finite.size() * 9) / 10;
        std::nth_element(finite.begin(), finite.begin() + static_cast<std::ptrdiff_t>(k),
                         finite.end());
        state.lp_reach_p90 = finite[k];
    }
}

void update_body_vision(world& w, ui_state& state, double now_days)
{
    state.sim_now_days = now_days;

    // BL-362: the flood fills, market_for_tile scans and A* corridor walks below
    // depend only on the stamp's inputs — skip the rebuild while none has moved.
    static body_frame_stamp s_vision_stamp;
    const body_frame_stamp stamp = make_body_frame_stamp(w, state.active_body);
    if (stamp == s_vision_stamp)
        return;
    s_vision_stamp = stamp;

    state.permanent_vision.clear();
    state.convoy_beams.clear();
    state.convoy_markers.clear();

    const entity_id body = state.active_body;
    if (body == null_entity) return;
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end()) return;
    const int gw = std::max(1, bit->second.grid_width);
    const int gh = std::max(1, bit->second.grid_height);
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    if (static_cast<int>(grid.size()) < gw * gh) return;

    // Flood `radius` hops out from `seeds` into `out` (odd-r neighbours, column wrap).
    auto flood = [&](const std::vector<entity_id>& seeds, int radius,
                     std::unordered_set<entity_id>& out) {
        std::vector<entity_id> frontier;
        for (const entity_id s : seeds)
            if (s != null_entity && out.insert(s).second) frontier.push_back(s);
        for (int r = 0; r < radius && !frontier.empty(); ++r)
        {
            std::vector<entity_id> next;
            for (const entity_id tid : frontier)
            {
                const auto tit = w.tiles.find(tid);
                if (tit == w.tiles.end()) continue;
                const tile_component& t = tit->second;
                const int (*off)[2] = hex_neighbors::offsets(t.grid_y);
                for (int k = 0; k < 6; ++k)
                {
                    const int nrow = t.grid_y + off[k][1];
                    if (nrow < 0 || nrow >= gh) continue;
                    int ncol = (t.grid_x + off[k][0]) % gw;
                    if (ncol < 0) ncol += gw;
                    const entity_id nb = grid[static_cast<std::size_t>(nrow) * gw + ncol];
                    if (nb != null_entity && out.insert(nb).second) next.push_back(nb);
                }
            }
            frontier.swap(next);
        }
    };

    // The player's building tiles on this body + the markets whose catchment they sit
    // in — the markets the corp operates in (stable; buildings don't move). The centre
    // of operation is the lowest-id player building tile on the body (mirrors
    // market_clearing's file-local representative_tile, which is not header-visible).
    std::vector<entity_id> player_building_tiles;
    std::unordered_set<entity_id> operated_markets;
    entity_id centre         = null_entity;
    entity_id centre_building = null_entity;
    // BL-1406: the player's buildings are its nation's once folded (`assets_of`).
    if (const std::vector<entity_id>* mine = assets_of(w, player_actor(w)); mine != nullptr)
    {
        for (const entity_id bid : *mine)
        {
            const auto bld = w.buildings.find(bid);
            if (bld == w.buildings.end()) continue;
            const entity_id t = bld->second.tile;
            const auto tit = w.tiles.find(t);
            if (tit == w.tiles.end() || tit->second.body != body) continue;
            player_building_tiles.push_back(t);
            const entity_id mid = market_for_tile(w, t);
            if (mid != null_entity) operated_markets.insert(mid);
            if (centre_building == null_entity || bid < centre_building)
            {
                centre_building = bid;
                centre          = t;
            }
        }
    }

    // Layer 1 (permanent): radius-2 pockets around the player's own installations —
    // your buildings are always visible.
    flood(player_building_tiles, 2, state.permanent_vision);

    // BL-1586 (SPACE_ASSETS.md § Satellites): an ACTIVE Observation satellite of the
    // player's serving this body, its node in comms coverage, lifts the vision fog
    // over the whole body. The survey fog is untouched; this is the reach fog only.
    if (space_observation_lifts_vision(w, player_actor(w), body))
        for (const entity_id t : grid)
            if (t != null_entity)
                state.permanent_vision.insert(t);

    // Layer 2 (permanent): 3-wide corridors from the corp centre of operation to each
    // market centre it operates in. A 3-wide corridor is the path tiles flooded one hop
    // to each side.
    if (centre != null_entity)
    {
        for (const entity_id mid : operated_markets)
        {
            const auto mk = w.markets.find(mid);
            if (mk == w.markets.end()) continue;
            const entity_id mc = mk->second.centre_tile;
            if (mc == null_entity) continue;
            const logistics_path& lp = intra_body_path(w, body, centre, mc);
            if (!lp.reachable || lp.tiles.empty()) continue;
            flood(lp.tiles, 1, state.permanent_vision);
        }
    }

    // Layer 3 (moving): the tile path + progress/speed of each live player intra-body
    // convoy, oriented src→dst. The renderer interpolates a head along it and trails a
    // dimming tail one econ tick's travel behind.
    //
    // BL-1195: a lane and its clock are a function of the convoy's endpoints and Ports
    // and of the network, and the network changes only when the logistics caches are
    // dropped. So each convoy's route is CACHED here, keyed on its id and the world's
    // logistics_cache_generation (bumped by invalidate_logistics_caches and on load),
    // with the route-defining fields kept beside it as a guard. A re-route — a road
    // laid, a Port idled — bumps the generation and the next read rebuilds. View
    // state only: nothing here is saved, hashed or read by the sim.
    struct cached_lane
    {
        std::uint64_t gen = 0;
        entity_id     src = null_entity, dst = null_entity, origin = null_entity;
        entity_id     port_a = null_entity, port_b = null_entity;
        convoy_mode   mode = convoy_mode::land;
        convoy_route  route;
    };
    static std::map<std::uint32_t, cached_lane> s_lanes;
    std::map<std::uint32_t, cached_lane> live;
    const entity_id me_lanes = player_actor(w); // BL-1406: convoys re-owned to the nation
    for (const auto& cv : w.convoys)
    {
        // BL-1506: a rival's convoy has a lane on the canvas too; the draw asks the fog.
        // Its markers on another body cost no path read.
        const bool lane_mine = cv.corp == me_lanes || cv.corp == w.player_entity;
        if (!lane_mine)
        {
            const auto dm = w.markets.find(cv.dest_market);
            const auto sm = w.markets.find(cv.source_market);
            if (cv.arrived || dm == w.markets.end() || sm == w.markets.end()
                || dm->second.body != body || sm->second.body != body)
                continue;
        }
        // BL-458: the endpoint resolution, the A* lookup and the lo->hi orientation
        // flip used to live inline here. They are now convoy_route_tiles
        // (world/logistics.hpp), because interdiction has to ask the SAME question
        // ("which tile is this convoy on?") and a second private copy of the
        // orientation rule would be a silent, unrenderable divergence.
        cached_lane entry;
        const auto hit = s_lanes.find(cv.id);
        if (hit != s_lanes.end() && hit->second.gen == w.logistics_cache_generation
            && hit->second.src == cv.source_market && hit->second.dst == cv.dest_market
            && hit->second.origin == cv.origin_tile && hit->second.port_a == cv.port_a
            && hit->second.port_b == cv.port_b && hit->second.mode == cv.mode)
        {
            entry = std::move(hit->second);
        }
        else
        {
            entry.gen    = w.logistics_cache_generation;
            entry.src    = cv.source_market;
            entry.dst    = cv.dest_market;
            entry.origin = cv.origin_tile;
            entry.port_a = cv.port_a;
            entry.port_b = cv.port_b;
            entry.mode   = cv.mode;
            entry.route  = convoy_route_tiles(w, cv);
        }
        if (entry.route.body == body && !entry.route.tiles.empty())
        {
            if (lane_mine)
                state.convoy_beams.push_back(
                    { entry.route.tiles, std::clamp(cv.progress, 0.0f, 1.0f),
                      std::max(cv.speed, 0.0f), entry.route.at });
            if (!cv.arrived)
            {
                ui_state::convoy_marker m;
                m.id       = cv.id;
                m.owner    = cv.corp;
                m.mine     = lane_mine;
                m.progress = std::clamp(cv.progress, 0.0f, 1.0f);
                m.speed    = cv.held ? 0.0f : std::max(cv.speed, 0.0f);
                m.path     = entry.route.tiles;
                m.at       = entry.route.at;
                state.convoy_markers.push_back(std::move(m));
            }
        }
        live[cv.id] = std::move(entry);
    }
    s_lanes.swap(live); // convoys that arrived or were cut drop out of the cache
}

void update_trade_flow_routes(world& w, ui_state& state)
{
    // THE TRADE-FLOW LENS DRAWS THE ROUTE, NOT THE CHORD (Ben, 2026-10-26; LENSES.md
    // § Trade-flow lens). Each flow is drawn along the tiles its NEWEST shipment was
    // priced on - the overland path, or land -> port -> lane -> port -> land, or road ->
    // rail -> road - read by `convoy_route_tiles` from the waypoints the dispatcher
    // recorded, the one owner of "which tiles does this haul ride" (the convoy beam,
    // interdiction and capture read it too). A route is a function of those waypoints
    // and the network, so each is CACHED on them and the world's logistics generation,
    // as the convoy beams' lanes are: a frame re-derives nothing unless a road, a lane,
    // a port or a shipment's route moved. View state only.
    state.tf_routes.clear();
    if (state.overlay != overlay_mode::trade_flow || state.active_body == null_entity)
        return;
    const entity_id me = player_actor(w);
    std::map<std::tuple<entity_id, entity_id, std::uint16_t>, const trade_flow_shipment*> newest;
    for (const trade_flow_pass& p : w.player_trade_flow)
    {
        if (p.corp == null_entity || (p.corp != w.player_entity && p.corp != me))
            continue;
        for (const trade_flow_shipment& s : p.shipments)
            newest[{s.source, s.dest, s.good}] = &s; // later passes overwrite: the newest
    }
    struct cached_route
    {
        std::uint64_t gen = 0;
        entity_id     origin = null_entity, port_a = null_entity, port_b = null_entity;
        entity_id     station_a = null_entity, station_b = null_entity;
        convoy_mode   mode = convoy_mode::land;
        convoy_route  route;
    };
    static std::map<std::tuple<entity_id, entity_id, std::uint16_t>, cached_route> s_routes;
    std::map<std::tuple<entity_id, entity_id, std::uint16_t>, cached_route> live;
    for (const auto& [key, s] : newest)
    {
        const auto sm = w.markets.find(s->source);
        const auto dm = w.markets.find(s->dest);
        if (sm == w.markets.end() || dm == w.markets.end()
            || sm->second.body != state.active_body || dm->second.body != state.active_body)
            continue;
        cached_route entry;
        const auto hit = s_routes.find(key);
        if (hit != s_routes.end() && hit->second.gen == w.logistics_cache_generation
            && hit->second.origin == s->origin_tile && hit->second.port_a == s->port_a
            && hit->second.port_b == s->port_b && hit->second.station_a == s->station_a
            && hit->second.station_b == s->station_b && hit->second.mode == s->mode)
        {
            entry = std::move(hit->second);
        }
        else
        {
            convoy_component cv;
            cv.source_market = s->source;
            cv.dest_market   = s->dest;
            cv.mode          = s->mode;
            cv.origin_tile   = s->origin_tile;
            cv.port_a        = s->port_a;
            cv.port_b        = s->port_b;
            cv.station_a     = s->station_a;
            cv.station_b     = s->station_b;
            entry.gen       = w.logistics_cache_generation;
            entry.origin    = s->origin_tile;
            entry.port_a    = s->port_a;
            entry.port_b    = s->port_b;
            entry.station_a = s->station_a;
            entry.station_b = s->station_b;
            entry.mode      = s->mode;
            entry.route     = convoy_route_tiles(w, cv);
        }
        if (entry.route.body == state.active_body && entry.route.tiles.size() >= 2)
            state.tf_routes.push_back({ std::get<0>(key), std::get<1>(key), std::get<2>(key),
                                        entry.route.tiles });
        live[key] = std::move(entry);
    }
    s_routes.swap(live);
}

void draw_body_surface_canvas(const world& w, ui_state& state, const recipe_registry& reg,
                              const economy_report& report, const generation_report& gen,
                              ImVec2 origin, ImVec2 size,
                              bool input_enabled)
{
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    pass_meter().start(dl);

    dl->AddRectFilled(origin, origin + size, IM_COL32(18, 18, 24, 255));

    // The surface canvas is the bottom rung of the ladder, so it is only ever
    // drawn as the primary view — never the minimap.
    const float min_dim    = std::min(size.x, size.y);
    const bool  draw_title = min_dim > 320.0f;

    auto body_it = w.bodies.find(state.active_body);
    if (body_it == w.bodies.end())
    {
        if (draw_title)
        {
            const char* msg = "No body selected";
            const ImVec2 ts = ImGui::CalcTextSize(msg);
            dl->AddText(origin + (size - ts) * 0.5f, IM_COL32(150, 150, 150, 255), msg); // fit-exempt: legend box sized to its measured entries (container 2)
        }
        return;
    }

    const body_component& body = body_it->second;

    // BL-1822: an orbit-only giant has no ground. Every door to this rung
    // refuses a giant; this is the floor under them.
    if (body_type_is_giant(body.type))
    {
        if (draw_title)
        {
            const std::string msg = body.name + " has no surface: a giant is orbit-only";
            const ImVec2 ts = ImGui::CalcTextSize(msg.c_str());
            dl->AddText(origin + (size - ts) * 0.5f, IM_COL32(150, 150, 150, 255), msg.c_str()); // fit-exempt: centred canvas notice, measured
        }
        return;
    }

    // BL-408 spectator god view: one draw-time flag for every survey-mask read
    // in this pass. Only ever true under spectate — the pair is the gate — so a
    // played session evaluates a single && and renders byte-identical to before.
    const bool god_view_lift = state.spectating && state.god_view;
    // BL-1610: the player's deposit knowledge of this body (prospect_view.hpp). A
    // mapped region draws its terrain; only a prospected one draws its deposits.
    const prospect_view prospect = prospect_view_of(w, state.active_body, god_view_lift);
    state.prospect_drawn.washed = 0;

    float title_h = 0.0f;
    if (draw_title)
    {
        title_h = ImGui::GetTextLineHeightWithSpacing();
        // Survey status suffix (BL-067): a surveyed body shows none; others read
        // their phase so the locked surface is explained in the header.
        char survey_note[64] = "";
        switch (body.survey.phase)
        {
            case survey_phase::hidden:
                std::snprintf(survey_note, sizeof survey_note, "  -  UNSURVEYED"); break;
            case survey_phase::in_transit:
                std::snprintf(survey_note, sizeof survey_note, "  -  Survey en route"); break;
            case survey_phase::scanning:
                std::snprintf(survey_note, sizeof survey_note, "  -  Surveying %d/%d",
                    body.survey.regions_done, body.survey.regions_total); break;
            case survey_phase::surveyed: break;
        }
        // BL-1610: a body the player maps from orbit and prospects on the ground
        // reads both steps' progress (DISCOVERY.md § Mapping, then prospecting).
        if (!prospect.all && prospect.k != nullptr && !prospect.probe)
        {
            // BL-1798: prospecting counts provinces; mapping counts regions.
            const survey_province_tally pt = survey_province_counts(w, player_nation(w), state.active_body);
            std::snprintf(survey_note, sizeof survey_note, "  -  Mapped %d/%d  -  Prospected %d/%d provinces",
                prospect.k->regions_mapped, prospect.k->regions_total, pt.prospected, pt.total);
        }
        char title[176];
        std::snprintf(title, sizeof(title), "%s  -  %s  (%dx%d)%s",
            body.name.c_str(), body_type_name(body.type), body.grid_width, body.grid_height, survey_note);
        dl->AddText(origin + ImVec2{4.0f, 2.0f}, IM_COL32(235, 235, 235, 255), title); // fit-exempt: legend box sized to its measured entries (container 2)
    }

    const int gw = std::max(1, body.grid_width);
    const int gh = std::max(1, body.grid_height);

    // Grid occupies the region below the title bar.
    const ImVec2 grid_area_origin = origin + ImVec2{0.0f, title_h};
    const ImVec2 grid_area_size   = { size.x, size.y - title_h };
    const ImVec2 canvas_centre    = grid_area_origin + grid_area_size * 0.5f;

    // --- Hex size at zoom=1 ---
    // zoom=1 is defined as "the full grid height fills the canvas height." The
    // grid width will typically exceed the canvas at this scale — the player pans
    // horizontally. This definition makes zoom=4/3 mean exactly "3/4 of the grid
    // height is visible" regardless of canvas size or grid aspect ratio, so the
    // same zoom value reads correctly on both the primary view and the minimap.
    const float fit_by_y = grid_area_size.y / (1.5f * static_cast<float>(gh) + 0.5f);
    const float hex_size = fit_by_y * kFitMargin;

    // Grid centre in local (unzoomed) world space — used to centre the grid
    // on the canvas at zoom=1 with no pan.
    const float col_step = kSqrt3 * hex_size;
    const float row_step = 1.5f * hex_size;
    const float grid_cx  = (static_cast<float>(gw) - 0.5f) * col_step * 0.5f;
    const float grid_cy  = static_cast<float>(gh - 1) * row_step * 0.5f;

    // --- View transform (pan/zoom) ---
    // The surface canvas is always primary, so pan and zoom always apply.
    // `target_zoom` is the STATE (the rung); `zoom` is what this frame DRAWS, which a
    // glide (BL-1653, RENDERING.md § Level of detail, "A step glides") moves toward
    // the rung over k_glide_seconds. Everything below draws and hit-tests at `zoom`.
    const float target_zoom = std::clamp(state.planetary_zoom, kMinZoom, kMaxZoom);
    auto& glide = state.planetary_glide;
    {
        if (state.fixed_frame_clock)
            glide.active = false; // --verify: every step is instant
        else if (glide.seen && target_zoom != glide.last_zoom)
        {
            // The rung moved since last frame without the wheel (which starts its own,
            // anchored glide below): the keyboard, a camera jump, a load. Glide about
            // the view centre only when the pan is untouched — that is exactly the
            // keyboard step's own fixed point — and snap otherwise.
            const bool pan_held = state.planetary_pan_x == glide.last_pan_x
                               && state.planetary_pan_y == glide.last_pan_y;
            glide.active   = pan_held && glide.last_drawn > 0.0f;
            glide.anchored = false;
            glide.z0 = glide.last_drawn;
            glide.z1 = target_zoom;
            glide.t  = 0.0f;
        }
        if (glide.active)
        {
            glide.t += std::min(ImGui::GetIO().DeltaTime, 0.05f);
            if (glide.z1 != target_zoom || glide.t >= k_glide_seconds)
                glide.active = false;
        }
    }
    const float zoom = [&] {
        if (!glide.active)
            return target_zoom;
        const float u = glide.t / k_glide_seconds;
        const float e = 1.0f - (1.0f - u) * (1.0f - u) * (1.0f - u); // ease out
        return std::clamp(glide.z0 * std::pow(glide.z1 / glide.z0, e), kMinZoom, kMaxZoom);
    }();

    // Pending centre request (verify.center_tile): now that the exact grid
    // transform is in hand, set the pan that places the requested tile's local
    // centre on the canvas centre — pan = (grid_centre − tile_local) · zoom. This
    // is the one place the centring math lives; Lua callers never replicate it.
    bool centred_now = false; // the 3D camera re-publishes the point once it exists
    if (state.planetary_center_pending)
    {
        centred_now = true;
        const ImVec2 lc = hex_local_centre(state.planetary_center_col,
                                           state.planetary_center_row, hex_size);
        state.planetary_pan_x = (grid_cx - lc.x) * target_zoom;
        state.planetary_pan_y = (grid_cy - lc.y) * target_zoom;
        state.planetary_center_pending = false;
        glide.active = false; // a camera jump lands at once
        // Publish where that tile just landed on screen (BL-521). The transform is
        // only fully known here, so this is the one honest source for "the screen
        // point that is tile (col,row)" — the verify harness's click injection
        // reads it instead of re-deriving title_h / hex_size / pan in Lua.
        state.planetary_center_screen = canvas_centre;
    }

    // The pan DRAWN: the state's pan, or — mid-way through a wheel glide — the pan that
    // keeps the anchored world point under the cursor at the zoom drawn (the wheel
    // step's own formula, so it meets the state's pan as the glide ends).
    float drawn_pan_x = state.planetary_pan_x, drawn_pan_y = state.planetary_pan_y;
    if (glide.active && glide.anchored)
    {
        drawn_pan_x = glide.ax  - (glide.wx - grid_cx) * zoom - canvas_centre.x;
        drawn_pan_y = glide.agy - (glide.wy - grid_cy) * zoom - canvas_centre.y;
    }
    const ImVec2 view_origin = ImVec2{ canvas_centre.x + drawn_pan_x,
                                       canvas_centre.y + drawn_pan_y };

    // Local world space → screen space.
    auto to_screen = [&](ImVec2 lp) -> ImVec2 {
        return {
            view_origin.x + (lp.x - grid_cx) * zoom,
            view_origin.y + (lp.y - grid_cy) * zoom,
        };
    };

    // Rebuild per-frame marker hit-zone list (BL-059). Cleared here so every draw
    // call starts fresh; the tile loop and the market-centre pass below fill it.
    state.marker_hit_zones.clear();
    // Same contract at STRUCTURE grain (BL-601): the national border pass in the
    // tile loop fills this with one corridor segment per drawn frontier edge.
    state.structure_hit_zones.clear();

    // Selection reconciliation. `selected_entity` has many writers (ledger rows,
    // the corporation list, "inspect the thing I just built"); this canvas owns
    // the two fields that hang off it.
    //
    // BL-598: `selected_province` is no longer a rival selection to be CLEARED
    // here — it is the province of whatever tile is selected, so this arm
    // RE-DERIVES it. That is what lets a tile selected from somewhere other than
    // the canvas (a ledger row, the verify harness) still get its province
    // outline, without adding a set-the-mirror duty to every selecting surface.
    // `province_of` returns 0 for anything that is not a tile, so a building or
    // unit selection lands on 0 without a kind test.
    if (state.selected_entity != state.province_sync_entity)
    {
        state.selected_province    = w.provinces.province_of(state.selected_entity);
        // BL-469: the battle selection is a THIRD channel into the same one
        // element, so it clears on the same reconciliation. Without this arm a
        // battle card would survive a click on a building and the Selection
        // element would have two things to draw — the exact failure the
        // province_sync_entity witness exists to prevent, one selection kind
        // later.
        state.clear_battle_selection();
                state.clear_lens_region_selection();
        state.clear_front_selection(); // BL-1427: the front channel, the same rule
        // A selection made elsewhere (a group row, a ledger) is ONE unit's card.
        state.selection_unit_group = false;
        state.selection_army_group = null_entity; // BL-1737: and not an army group's
        state.province_sync_entity = state.selected_entity;
        // BL-1508: a group row opens one unit of the group, and "< Group" comes back to
        // it; anything outside the group retires it.
        if (std::find(state.selected_units.begin(), state.selected_units.end(), state.selected_entity)
            == state.selected_units.end())
            state.selected_units.clear();
    }
    // BL-1508: a fallen unit leaves the group; a group of one is only that unit.
    if (!state.selected_units.empty())
    {
        auto& su = state.selected_units;
        su.erase(std::remove_if(su.begin(), su.end(), [&](entity_id u) {
                     const auto uit = w.units.find(u);
                     return uit == w.units.end() || uit->second.count <= 0;
                 }), su.end());
        if (su.size() < 2)
            su.clear();
        else if (std::find(su.begin(), su.end(), state.selected_entity) == su.end())
        {
            state.selected_entity      = su.front();
            state.province_sync_entity = su.front();
        }
    }

    // A SELECTED BUILDING LIGHTS ITS TILE (Ben, 2026-11-19: "When selecting a
    // building from the buildings list, we should also highlight the tile it's
    // placed on"; ledgers/construction.md § Idle on top, location below). The
    // tile passes outline `selected_entity` when it IS a tile; a building selected
    // from a ledger row (or anywhere) is not one, so its ground drew nothing. The
    // building's tile now takes the same selection outline, whoever selected it.
    entity_id selected_building_tile = null_entity;
    if (const auto sb = w.buildings.find(state.selected_entity); sb != w.buildings.end())
        selected_building_tile = sb->second.tile;
    // ...and a HOVERED roster row lights its tile with the hover ring. The ledger
    // publishes the tile each frame it is hovered; read once and cleared here, so a
    // closed ledger leaves nothing lit.
    const entity_id row_hover_tile = state.construction_ui.row_hover_tile;
    state.construction_ui.row_hover_tile      = null_entity;
    state.construction_ui.building_ring_drawn = false;
    state.construction_ui.row_hover_drawn     = null_entity;
    const auto is_selected_ground = [&](entity_id tid) {
        return tid == state.selected_entity
               || (selected_building_tile != null_entity && tid == selected_building_tile);
    };

    // Clip to the grid area so hexes don't overdraw the title bar or the solar canvas.
    dl->PushClipRect(grid_area_origin, grid_area_origin + grid_area_size, true);

    // Tiles that carry a building, mapped to their type so the marker pass can
    // draw the type-specific glyph. Also track the building entity per tile for
    // hit-zone registration (BL-059), and the corp owning each built tile (marker
    // colour + Corporation lens). BL-362: all three are cached behind the shared
    // stamp — the building/asset sets only move on the events the stamp tracks —
    // and scoped to the active body (queries only ever ask about its tiles).
    static body_frame_stamp s_marker_stamp;
    static std::unordered_map<entity_id, building_type> built_tiles;
    static std::unordered_map<entity_id, entity_id>     tile_to_bld;  // tile_id → building entity
    static std::unordered_map<entity_id, entity_id>     tile_to_corp; // tile_id → owning corp
    // BL-367: how many buildings stand on the tile — the "+N" badge count, and
    // the signal that a marker click should land on the TILE (grouped stack
    // list) rather than assuming the whole hex is one installation.
    static std::unordered_map<entity_id, int>            tile_bld_count;
    // BL-1145 (a province's readers take its anchor, not its lowest tile): the
    // tile each (province, owner) unit group DRAWS on — its lowest-id unit's own
    // tile, so the marker sits where the army stands. Keyed on the same stamp.
    // (The battle glyph's tile is no longer cached here: a battle is keyed by
    // the DEFENDED TILE — BL-1443 — and draws on its `ground_tile`, read per
    // frame below.)
    static std::unordered_map<entity_id, std::vector<unit_marker_summary>> tile_units;

    // THE MARCHING COUNTERS (BL-1507; MILITARY.md § Land — on the canvas: "travelling from
    // tile centre to tile centre, at the pace the march is actually banking"). A unit with
    // a next hop draws APART from its tile's stack, gliding along the hop; the sim still
    // resolves the march tile by tile (`run_unit_march`). Read per frame, never written back.
    // A unit in a live battle holds (its order waits), so it stands with its stack. Units
    // on one hop at one pace are one counter, or a marching stack would read as a lone unit.
    state.unit_glides.clear();
    std::unordered_set<entity_id> gliding;
    std::uint64_t glide_sig = 0; // order-independent: what the cached stacks exclude
    {
        const double now_d    = std::max(0.0, state.sim_now_days);
        const long long today = static_cast<long long>(std::floor(now_d));
        const float day_frac  = static_cast<float>(now_d - std::floor(now_d));
        // THE ORDER DAY (Ben, 2026-11-10: "assigning a unit to move to a tile jumps"). The
        // day tick credits a whole day's walk however late in the day the order came, so
        // a glide read at today's fraction opened partway along the hop the frame the
        // order landed. The day an order lands, its glide maps the REST of the day onto
        // the whole day's walk: it starts where the unit stands and reaches the tick's
        // point as the tick lands. Keyed per unit, kept only while it marches.
        static std::unordered_map<entity_id, std::pair<long long, float>> s_march_start;
        std::unordered_map<entity_id, std::pair<long long, float>> march_start_now;
        std::vector<entity_id> marching;
        for (const auto& [uid, uc] : w.units)
            if (uc.count > 0 && uc.order.dest != null_entity)
                marching.push_back(uid);
        // BL-1750 (MILITARY.md § Marching, "An attack never sets out"): who stands where, so
        // a glide never sets out toward a hop another nation's stack holds - the sim opens a
        // battle there (or re-paths), and walks nothing toward it.
        std::unordered_map<entity_id, std::vector<entity_id>> owners_on;
        if (!marching.empty())
            for (const auto& [uid, uc] : w.units)
                if (uc.count > 0 && uc.position != null_entity)
                    owners_on[uc.position].push_back(uc.owner);
        const auto foreign_on = [&](entity_id tile, entity_id owner) {
            const auto it = owners_on.find(tile);
            if (it == owners_on.end())
                return false;
            for (const entity_id o : it->second)
                if (o != owner) return true;
            return false;
        };
        if (!marching.empty())
        {
            std::sort(marching.begin(), marching.end());
            const std::set<entity_id> fighting = units_in_live_battles(w);
            for (const entity_id uid : marching)
            {
                const unit_component& uc = w.units.at(uid);
                if (fighting.count(uid) != 0)
                    continue;
                const auto here = w.tiles.find(uc.position);
                if (here == w.tiles.end() || here->second.body != state.active_body
                    || w.provinces.province_of(uc.position) == 0)
                    continue;
                std::pair<long long, float> started{ today, day_frac };
                if (const auto ms = s_march_start.find(uid); ms != s_march_start.end())
                    started = ms->second;
                march_start_now[uid] = started;
                float eff = day_frac;
                if (started.first == today)
                    eff = started.second < 0.999f
                        ? std::clamp((day_frac - started.second) / (1.0f - started.second), 0.0f, 1.0f)
                        : 0.0f;
                entity_id from = null_entity, to = null_entity;
                float t = 0.0f;
                if (!march_glide_point(w, reg, uc, eff, from, to, t))
                    continue;
                const entity_id next = uc.order.path[uc.order.next_index];
                if (foreign_on(next, uc.owner) || foreign_on(to, uc.owner))
                    continue; // BL-1750: a contested hop - it does not set out (and eases back below)
                gliding.insert(uid);
                glide_sig += (static_cast<std::uint64_t>(uid) + 1u)
                           * (static_cast<std::uint64_t>(next) + 1u);
                constexpr float k_same_pace = 0.03f;
                unit_glide* same = nullptr;
                for (unit_glide& g : state.unit_glides)
                    if (g.owner == uc.owner && g.from == from && g.to == to
                        && std::fabs(g.t - t) <= k_same_pace)
                    { same = &g; break; }
                if (same != nullptr)
                {
                    same->ids.push_back(uid);
                    continue;
                }
                unit_glide g;
                g.ids.push_back(uid);
                g.owner = uc.owner;
                g.from  = from;
                g.to    = to;
                g.t     = t;
                state.unit_glides.push_back(std::move(g));
            }
        }
        s_march_start.swap(march_start_now);

        // BL-1750: A GLIDE THAT STOPS SHORT EASES BACK. A unit that was gliding last frame
        // and no longer is - its hop became contested, its battle opened, its order went -
        // while it still stands on the tile it set out from, draws a few frames more as a
        // glide at t = 0, so the counter's trail (chase_point, below) slides it home rather
        // than snapping it into its stack.
        struct glide_ease { entity_id from = null_entity, to = null_entity; int frames = 0; };
        constexpr int k_ease_frames = 24;
        static std::unordered_map<entity_id, glide_ease> s_glide_ease;
        std::unordered_map<entity_id, glide_ease> ease_now;
        for (const unit_glide& g : state.unit_glides)
            for (const entity_id uid : g.ids)
                ease_now[uid] = { g.from, g.to, k_ease_frames };
        std::vector<entity_id> easing;
        for (const auto& [uid, e] : s_glide_ease)
            if (gliding.count(uid) == 0 && e.frames > 0)
                easing.push_back(uid);
        std::sort(easing.begin(), easing.end());
        for (const entity_id uid : easing)
        {
            const glide_ease& e = s_glide_ease.at(uid);
            const auto uit = w.units.find(uid);
            if (uit == w.units.end() || uit->second.count <= 0 || uit->second.position != e.from)
                continue;
            const auto here = w.tiles.find(e.from);
            if (here == w.tiles.end() || here->second.body != state.active_body || w.tiles.count(e.to) == 0)
                continue;
            gliding.insert(uid);
            glide_sig += (static_cast<std::uint64_t>(uid) + 1u) * (static_cast<std::uint64_t>(e.to) + 1u);
            unit_glide g;
            g.ids.push_back(uid);
            g.owner = uit->second.owner;
            g.from  = e.from;
            g.to    = e.to;
            g.t     = 0.0f;
            state.unit_glides.push_back(std::move(g));
            ease_now[uid] = { e.from, e.to, e.frames - 1 };
        }
        s_glide_ease.swap(ease_now);
    }
    static std::uint64_t s_glide_sig = 0;

    const body_frame_stamp marker_stamp = make_body_frame_stamp(w, state.active_body);
    if (!(marker_stamp == s_marker_stamp) || glide_sig != s_glide_sig)
    {
        s_marker_stamp = marker_stamp;
        s_glide_sig    = glide_sig;
        built_tiles.clear();
        tile_to_bld.clear();
        tile_to_corp.clear();
        tile_bld_count.clear();
        for (const auto& [bld_id, bld] : w.buildings)
        {
            auto tile_it = w.tiles.find(bld.tile);
            if (tile_it != w.tiles.end() && tile_it->second.body == state.active_body)
            {
                ++tile_bld_count[bld.tile];
                // Lowest building id wins the tile. w.buildings is an unordered_map, so a
                // plain last-writer-wins assignment would let its iteration order pick the
                // representative — fine while a tile holds one building, not once they
                // stack. Lowest-id is stable across frames and across runs.
                const auto prev = tile_to_bld.find(bld.tile);
                if (prev != tile_to_bld.end() && prev->second <= bld_id)
                    continue;
                built_tiles[bld.tile] = bld.type;
                tile_to_bld[bld.tile] = bld_id;
            }
        }
        // BL-1406: a NATION's own buildings (`state_assets`) are owned ground too —
        // once the world is folded every building is a nation's, so without this
        // the index (and the player-identity accent it gates) would be empty. The
        // map's value is the OWNER id: a corporation or a nation (one allocator).
        for (const auto& [nation_id, nation] : w.nations)
        {
            for (entity_id bld_id : nation.state_assets)
            {
                const auto bld_it = w.buildings.find(bld_id);
                if (bld_it == w.buildings.end())
                    continue;
                const auto tile_it = w.tiles.find(bld_it->second.tile);
                if (tile_it != w.tiles.end() && tile_it->second.body == state.active_body)
                    tile_to_corp.emplace(bld_it->second.tile, nation_id);
            }
        }

        // Unit groups per (TILE, owner) (BL-1425; MILITARY.md § Land — on the
        // canvas: "the number of units on that tile"). Units of one owner on one
        // tile draw as ONE counter carrying their count, summed men and
        // establishment (the HP bar) and men-weighted readiness. This replaces
        // BL-575's per-province grouping, which drew a whole province's force on
        // its lowest unit's tile. Iterated in ascending unit id, so each group's
        // `sample_unit` (its click/hover target) is the LOWEST id on the tile —
        // the "lowest id wins" precedent tile_to_bld uses above — and groups on a
        // tile stand in the order their lowest units were raised.
        tile_units.clear();
        {
            std::vector<entity_id> unit_ids;
            unit_ids.reserve(w.units.size());
            for (const auto& [uid, uc] : w.units)
                unit_ids.push_back(uid);
            std::sort(unit_ids.begin(), unit_ids.end());
            for (const entity_id uid : unit_ids)
            {
                const auto& uc = w.units.at(uid);
                if (uc.count <= 0)
                    continue;
                const auto utile_it = w.tiles.find(uc.position);
                if (utile_it == w.tiles.end() || utile_it->second.body != state.active_body)
                    continue;
                if (w.provinces.province_of(uc.position) == 0)
                    continue;
                if (gliding.count(uid) != 0)
                    continue; // BL-1507: it draws apart, on its hop
                std::vector<unit_marker_summary>& groups = tile_units[uc.position];
                auto grp_it = std::find_if(groups.begin(), groups.end(),
                    [&](const unit_marker_summary& g) { return g.owner == uc.owner; });
                if (grp_it == groups.end())
                {
                    unit_marker_summary g;
                    g.owner       = uc.owner;
                    g.sample_unit = uid;
                    groups.push_back(g);
                    grp_it = groups.end() - 1;
                }
                ++grp_it->count;
                grp_it->men           += uc.count;
                grp_it->establishment += unit_establishment(uc);
                grp_it->ready_men     += static_cast<long long>(uc.count) * uc.readiness_permille;
                // A rival's bars draw once every unit in the group is seen (Ben, 2026-11-28):
                // beside one of the player's units, in a battle with them, or by recon.
                if (grp_it->seen && !is_player_side(w, uc.owner))
                    grp_it->seen = unit_seen_by_player(w, uid);
            }
        }

    }

    // AIR WINGS (BL-1450; MILITARY.md § Air). A wing never stands on a tile: it is
    // BASED at its airbase, so its marker draws at the airbase's tile — a round
    // plate at the hex's upper right, clear of the land counter below the centre
    // and the battle glyph at it. The player's own wings only: a rival's air is not
    // on the ground to be seen. Ascending wing id per tile. Rebuilt per frame — a
    // handful of wings, and a mission change moves nothing the stamp would see.
    std::unordered_map<entity_id, std::vector<entity_id>> tile_wings;
    for (const auto& [wid, wg] : w.wings)
    {
        if (!is_player_side(w, wg.owner))
            continue;
        const entity_id bt = wing_base_tile(w, wg);
        const auto tit = w.tiles.find(bt);
        if (tit == w.tiles.end() || tit->second.body != state.active_body)
            continue;
        tile_wings[bt].push_back(wid); // w.wings is ordered: ascending already
    }
    prune_wing_intents(w, state); // a held mission never outlives its wing, nor overrides a real one
    state.wing.markers.clear();
    state.wing.markers_drawn = 0;
    // The selected wing's provinces, outlined on the ground (sorted, as saved).
    std::vector<uint32_t> wing_assigned;
    if (const auto sw = w.wings.find(state.selected_entity);
        sw != w.wings.end() && is_player_side(w, sw->second.owner))
        wing_assigned = sw->second.provinces;
    // SHIPS (BL-1534; MILITARY.md § Sea). A ship stands on a water tile, so its marker draws
    // there, a diamond at the hex's centre: the player's own, and a rival's only where the last
    // sea day's pass found it (`world::ships_found_by_player`, BL-068). Ascending id per tile.
    std::unordered_map<entity_id, std::vector<entity_id>> tile_ships;
    prune_ship_intents(w, state);
    state.ship.markers.clear();
    state.ship.closed_marks = 0;
    state.ship.loss_marks   = 0;
    for (const auto& [sid, sh] : w.ships) // a sorted map: ascending id on each tile
    {
        if (!ship_seen_by_player(w, state, sid))
            continue;
        const auto tit = w.tiles.find(sh.tile);
        if (tit != w.tiles.end() && tit->second.body == state.active_body)
            tile_ships[sh.tile].push_back(sid);
    }
    // The selected ship's zone takes the same outline as a wing's, in the sea's colour, and
    // the coast it is ordered to land on is ringed.
    ImU32     zone_colour  = palette::air_assigned;
    entity_id landing_mark = null_entity;
    if (const auto ss = w.ships.find(state.selected_entity);
        ss != w.ships.end() && is_player_side(w, ss->second.owner))
    {
        wing_assigned = ss->second.provinces;
        zone_colour   = palette::sea_assigned;
        landing_mark  = ss->second.landing_tile;
    }
    // BL-1534 (LOGISTICS.md § 7): a cargo lost or taken lately marks its tile.
    std::unordered_map<entity_id, bool> loss_tiles;
    for (const convoy_loss& cl : state.convoy_losses)
        if (cl.tile != null_entity)
            loss_tiles[cl.tile] = cl.lost;
    // THE DECLARATION'S GOAL PICKING (ledgers/diplomacy.md § The declaration; § 3:
    // a mode of the declaration flow, not an overlay_mode). While it is open every
    // province of the target is outlined as a possible goal, and the chosen ones in
    // the attack's red, thicker. Both lists ascending for the per-tile search.
    const bool declaring = state.diplomacy.declare_target != null_entity;
    std::vector<uint32_t> goal_chosen = state.diplomacy.goals;
    std::sort(goal_chosen.begin(), goal_chosen.end());
    const std::vector<uint32_t>& goal_cands = state.diplomacy.goal_candidates;

    // Spatial index (BL-268): the per-body raster logistics already caches on
    // world.body_tile_index (grid_y*gw + grid_x -> tile entity, null_entity for an
    // absent cell). app::render ensures it is built for the active body before this
    // draw, so the const world& here just reads it — replacing the per-frame
    // unordered_map rebuild that scanned every body's tiles each frame. An absent
    // entry (a tileless body) yields an empty raster, which draws nothing — loud
    // in a golden, never a silent slow path.
    static const std::vector<entity_id> no_raster;
    const auto raster_it = w.body_tile_index.find(state.active_body);
    const std::vector<entity_id>& raster =
        raster_it != w.body_tile_index.end() ? raster_it->second : no_raster;
    const bool raster_ok = raster.size() == static_cast<std::size_t>(gw) * gh;

    // Grid-coordinate lookup into the raster; bounds-checked so callers can pass
    // an out-of-range row (rows do not wrap) and get null_entity, exactly as the
    // old map's find-miss did.
    auto tile_at_rc = [&](int col, int row) -> entity_id {
        if (!raster_ok || col < 0 || col >= gw || row < 0 || row >= gh)
            return null_entity;
        return raster[static_cast<std::size_t>(row) * gw + col];
    };

    // Nation owner of a tile, or null_entity when the tile is absent from
    // tile_to_nation (unclaimed). Used by the border pass to compare adjacent
    // owners; "unclaimed" is treated as its own distinct owner.
    auto nation_of = [&](entity_id tile_id) -> entity_id {
        const auto it = w.tile_to_nation.find(tile_id);
        return it != w.tile_to_nation.end() ? it->second : null_entity;
    };

    // Identity colour for a corporation: delegates to the shared palette source of
    // truth (BL-090) so the marker pass, the Corporation lens, the identity card,
    // the Selection header, and the corp emblem tags all agree.
    // BL-1406: the player's own ground is its NATION's once folded
    // (`player_actor`); it takes the player identity colour like the seat did.
    const entity_id player_owner = player_actor(w);
    auto corp_identity = [&](entity_id corp_id) -> ImU32 {
        return palette::corp_identity_colour(corp_id == player_owner ? w.player_entity : corp_id,
                                             w.player_entity);
    };

    // Resource lens (BL-019): always single-resource. The lens fills the whole
    // contiguous deposit of the selected resource as a flat, uniform colour — the
    // *shape* of the deposit, not a magnitude gradient. A tile is part of the
    // deposit when it carries any of the resource (deposit > 0); contiguous tiles
    // form one blob (8-connected), but since the fill is uniform the per-tile
    // threshold is visually identical, so no flood-fill grouping is needed. No
    // normalisation maxima — the only state the pass needs is the selected index.

    // Market lens pre-pass (BL-015): assign each market on the active body a
    // DISTINCT catchment colour (palette::market_catchment_colour — no two indices
    // share one; Ben, 2026-10-13), markets taken in ascending id so a market keeps
    // its colour frame to frame. Tiles are tinted by their catchment market.
    std::unordered_map<entity_id, ImU32> market_catchment_colour;
    if (state.overlay == overlay_mode::market)
    {
        std::vector<entity_id> body_markets;
        for (const auto& [mid, mk] : w.markets)
            if (mk.body == state.active_body)
                body_markets.push_back(mid);
        std::sort(body_markets.begin(), body_markets.end());
        for (std::size_t i = 0; i < body_markets.size(); ++i)
            market_catchment_colour[body_markets[i]] =
                palette::market_catchment_colour(static_cast<int>(i));
    }

    // Placement-suitability pre-pass (BL-010). A surface tied to *construction mode*,
    // not bare selection: it activates only while a build is armed
    // (state.construction.active) and is keyed to the armed building type/target, so a
    // plain inspection click never re-skins the map (it used to fire on any tile
    // selection, reading as a spurious lens change). Tints every other tile by how
    // well the *armed* building would do there.
    const bool          suitability_active = state.construction.active;
    const building_type suitability_btype  = state.construction.type;
    const resource_type suitability_target = state.construction.target;
    // "Affine" (thrives-here) applies to extraction only: a tile whose own richest
    // extractable resource is the armed target reads as optimal. Other building types
    // carry no terrain-affinity signal — valid-but-not-affine tiles stay uncoloured.
    const bool          suitability_affine_kind =
        (suitability_btype == building_type::extraction_site);

    // THE PLACEMENT LENS (Ben, 2026-10-25; LENSES.md § The placement lens). While the
    // Construction view's site finder has a building chosen, every tile is classed by
    // the finder's own evaluation (construction_sites.cpp, cached off the frame stamp)
    // - a site the Build door accepts, a site no Logistic Points reach, or neither -
    // so the map and the site ledger beside it are one answer in two registers. A
    // mode of the build flow, not an `overlay_mode`: it composites over whatever lens
    // is up, exactly as the suitability wash above does, and a saved view binding
    // never holds it. The canvas only READS the class field; it decides nothing.
    const site_finder_state& site_f = state.site_finder;
    const bool site_active = site_f.live && site_f.body == state.active_body
        && site_f.gw == gw && site_f.gh == body.grid_height
        && site_f.cls.size() == static_cast<std::size_t>(gw) * static_cast<std::size_t>(body.grid_height);
    const auto site_class = [&](int x, int y) -> std::uint8_t {
        return site_f.cls[static_cast<std::size_t>(y) * static_cast<std::size_t>(gw)
                          + static_cast<std::size_t>(x)];
    };
    state.site_finder.map_marks = 0;
    state.site_finder.selected_wash = -1;
    // The Net figures the tile pass collects (Ben, 2026-11-09); drawn with the map chrome.
    struct site_net_label { float x, y, net; };
    std::vector<site_net_label> site_net_labels;
    constexpr float k_site_net_min_r = 14.0f; // below this no figure can fit a hex

    // ARMED ROAD TARGETING (BL-1370; construction.md § "A road is built from a road
    // to a tile, in two presses"). The road row's press armed a TILE and a TIER; the
    // crossings it may legally reach are resolved here, once, from the rules
    // themselves (`ui::road_crossing_targets` -> `placement_rules::can_place_road`),
    // and every one of them is outlined below. Resolved BEFORE the draw loop and off
    // the world rather than off what is on screen, so the set a check reads is the
    // rules' answer and not a function of the camera.
    std::vector<road_target> road_arm_targets;
    if (state.construction.road_arm_tile != null_entity)
        road_arm_targets = road_crossing_targets(w, state.construction.road_arm_tile,
                                                 state.construction.road_arm_tier,
                                                 player_actor(w)); // BL-1357/BL-1406: whose border is it
    state.construction_ui.road_arm_tile = state.construction.road_arm_tile;
    state.construction_ui.road_arm_tier = state.construction.road_arm_tier;
    state.construction_ui.road_drawn    = 0;
    state.construction_ui.road_highlights.clear();
    for (const road_target& rt : road_arm_targets)
    {
        const auto tit = w.tiles.find(rt.tile);
        if (tit == w.tiles.end())
            continue;
        state.construction_ui.road_highlights.push_back(
            {tit->second.grid_x, tit->second.grid_y, rt.side});
    }

    // BL-1797 (moon base siting; NATIONS.md § Off-world bases): while the selected
    // Lander's Found base is lit and this is the body it landed on, the CANDIDATE
    // SITES draw here - every province the player has fully prospected that no
    // nation holds (offworld_base_candidates, the card's own list), washed, with its
    // site tile ringed; the chosen site's province brighter. Prospected ground reads
    // its deposits (prospect_view.hpp), so the Resource lens shows what each holds.
    std::map<uint32_t, entity_id> found_sites; // province -> its site tile
    uint32_t found_chosen_pid = 0;
    state.fleet.candidate_provinces_drawn = -1;
    state.fleet.candidate_tiles_drawn     = 0;
    if (state.fleet.found_armed && state.fleet.unit == state.selected_entity)
        if (const auto uit = w.space_units.find(state.fleet.unit);
            uit != w.space_units.end() && uit->second.owner == player_nation(w)
            && uit->second.state == space_unit_state::landed
            && uit->second.node.kind == orbital_node_kind::surface && uit->second.node.body == state.active_body)
        {
            for (const offworld_base_site& s : offworld_base_candidates(w, player_nation(w), state.active_body))
            {
                found_sites[s.province] = s.tile;
                if (s.tile == state.fleet.found_tile)
                    found_chosen_pid = s.province;
            }
            state.fleet.candidate_provinces_drawn = static_cast<int>(found_sites.size());
        }
    // BL-1797: off the home world a nation's ground is lit at every zoom (a moon
    // never zooms out far enough for the far map's nation hue), so a base's
    // territory reads at the body's full zoom-out. Plain canvas only.
    const bool light_offworld_territory = state.overlay == overlay_mode::none
                                       && state.active_body != w.home_body;

    // Scarcity lens pre-pass (BL-018): a market-level field, not a per-tile one.
    // Scarcity is driven by **supply shortfall** — how much demand outran supply
    // last tick for the selected good, per market (independent of price). Each
    // market's catchment tiles read as one chunky block (market_for_tile). We
    // collect per-market shortfall and the body-max for normalisation; a tile then
    // looks up its market's shortfall and tints uniformly across the catchment.
    std::unordered_map<entity_id, float> scar_shortfall; // market id → shortfall of sel
    float scar_max_shortfall = 0.0f;
    if (state.overlay == overlay_mode::scarcity)
    {
        const std::size_t sel = static_cast<std::size_t>(state.lens_resource);
        for (const auto& [mid, mk] : w.markets)
        {
            if (mk.body != state.active_body)
                continue;
            const float shortfall = std::max(0.0f, mk.demand[sel] - mk.supply[sel]);
            scar_shortfall[mid] = shortfall;
            scar_max_shortfall  = std::max(scar_max_shortfall, shortfall);
        }
    }

    // Supply lens pre-pass: check whether the active body has any player convoys
    // (source or destination). Used inside the tile loop to gate the per-tile glyph.
    // w.convoys is populated by dispatch_convoys (supply_system.cpp) each tick.
    bool supply_active = false;
    if (state.overlay == overlay_mode::supply)
    {
        for (const auto& cv : w.convoys)
        {
            if (cv.corp != player_owner && cv.corp != w.player_entity) // BL-1406
                continue;
            entity_id src_body = null_entity;
            entity_id dst_body = null_entity;
            const auto smk = w.markets.find(cv.source_market);
            const auto dmk = w.markets.find(cv.dest_market);
            if (smk != w.markets.end()) src_body = smk->second.body;
            if (dmk != w.markets.end()) dst_body = dmk->second.body;
            if (src_body == state.active_body || dst_body == state.active_body)
            {
                supply_active = true;
                break;
            }
        }
    }

    // Continent lens pre-pass (BL-226): the Continents/Drift pass (BL-210) decided
    // where the land ended up, then folded its verdict into Pass 1's heightmap and
    // vanished — by the time a tile exists, the plate that raised it is unreadable
    // from the terrain. The generation report retains the plate field precisely so
    // this lens can put it back on the map. Matched by ENTITY ID (BL-257) — body
    // names are generated and display-only, so the old name match was a display
    // string standing in for an identity.
    const continent_state* plates = nullptr;
    if (state.overlay == overlay_mode::continent)
    {
        for (const auto& be : gen.bodies)
            if (be.id == state.active_body) { plates = &be.continents; break; }
        // A world generated before the field was retained (or a body absent from
        // the report) leaves this null — the lens then draws plain terrain and
        // says so in its key, rather than inventing plates.
        if (plates && plates->plate_id.size() !=
                static_cast<std::size_t>(body.grid_width) * static_cast<std::size_t>(body.grid_height))
            plates = nullptr;
    }

    // Reach lens pre-pass (BL-011): `trade_route` is body-level, not per-tile, and
    // this canvas only ever shows the *active* body's tile grid (never other
    // bodies), so the "body-to-body highlight" the design calls for reads here as
    // a per-body connectivity readout for the active body — every other endpoint
    // it is connected to, tiered by recency. Player's own routes only, per the
    // competitor-visibility rule (rival lanes stay private). No falloff/distance
    // model: trade_route carries none to derive one from.
    std::vector<reach_link> reach_links;
    if (state.overlay == overlay_mode::reach)
    {
        for (const trade_route& route : w.trade_routes)
        {
            if (route.corp != player_owner && route.corp != w.player_entity) // BL-1406
                continue;
            entity_id other = null_entity;
            if (route.body_a == state.active_body)      other = route.body_b;
            else if (route.body_b == state.active_body) other = route.body_a;
            else                                        continue;
            const bool fresh = (w.current_day_tick - route.last_tick) <= route_fresh_ticks_default;
            reach_links.push_back({other, fresh ? activity_vis::known : activity_vis::known_stale});
        }
    }

    // Supply-routes lens pre-pass (BL-014): one aggregated edge per unordered
    // (body_a, body_b) pair touching the active body, built from `w.trade_routes`
    // at render time (not per-frame convoy positions). `trade_route` is already
    // upserted per (pair, corp), so filtering to the player's corp yields at most
    // one entry per pair directly — no further aggregation needed. Thickness is
    // log-scaled convoy_count; colour/alpha is the same recency tier as Reach.
    std::vector<supply_edge> supply_edges;
    if (state.overlay == overlay_mode::supply_routes)
    {
        for (const trade_route& route : w.trade_routes)
        {
            if (route.corp != player_owner && route.corp != w.player_entity) // BL-1406
                continue;
            entity_id other = null_entity;
            if (route.body_a == state.active_body)      other = route.body_b;
            else if (route.body_b == state.active_body) other = route.body_a;
            else                                        continue;
            const bool fresh = (w.current_day_tick - route.last_tick) <= route_fresh_ticks_default;
            supply_edges.push_back({other, route.convoy_count,
                                    fresh ? activity_vis::known : activity_vis::known_stale});
        }
    }

    // Intra-body vision — the moving convoy beam (BL-152/154). Permanent vision
    // (state.permanent_vision: radius-2 pockets around the player's buildings + 3-wide
    // corridors from the corp centre of operation to each market centre it operates in)
    // is precomputed each frame in update_body_vision. Here we add the *moving* beam:
    // for each live player convoy we interpolate a HEAD along its path by the fraction
    // through the current econ tick — so it glides smoothly between quarterly steps —
    // and trail a dimming TAIL one econ tick's travel behind it. beam_intensity holds
    // each lit tile's brightness (0..1); the tile loop blends it with permanent vision
    // to size the fog wash. Survey fog (BL-067) still owns unrevealed tiles.
    std::unordered_map<entity_id, float> beam_intensity;
    {
        // Fraction through the current econ tick (90 days); mirrors sim_loop::econ_tick_days.
        const float frac = static_cast<float>(
            std::fmod(std::max(0.0, state.sim_now_days), static_cast<double>(k_econ_tick_days)) / static_cast<double>(k_econ_tick_days)); // BL-1642: a month
        constexpr int beam_radius = 2; // Ben's spec: a radius-2 beam of vision.

        // Flood radius-2 around a path tile, marking each at `inten` (keeping the max).
        auto light = [&](entity_id centre_tile, float inten) {
            if (centre_tile == null_entity) return;
            std::unordered_set<entity_id> seen;
            std::vector<entity_id> frontier{ centre_tile };
            seen.insert(centre_tile);
            { float& v = beam_intensity[centre_tile]; if (inten > v) v = inten; }
            for (int r = 0; r < beam_radius && !frontier.empty(); ++r)
            {
                std::vector<entity_id> next;
                for (const entity_id tid : frontier)
                {
                    const auto tit = w.tiles.find(tid);
                    if (tit == w.tiles.end()) continue;
                    const tile_component& t = tit->second;
                    const int (*off)[2] = hex_neighbors::offsets(t.grid_y);
                    for (int k = 0; k < 6; ++k)
                    {
                        const int nrow = t.grid_y + off[k][1];
                        if (nrow < 0 || nrow >= gh) continue;
                        int ncol = (t.grid_x + off[k][0]) % gw;
                        if (ncol < 0) ncol += gw;
                        const entity_id nb = tile_at_rc(ncol, nrow);
                        if (nb == null_entity) continue;
                        if (seen.insert(nb).second)
                        {
                            next.push_back(nb);
                            float& v = beam_intensity[nb]; if (inten > v) v = inten;
                        }
                    }
                }
                frontier.swap(next);
            }
        };

        for (const auto& cb : state.convoy_beams)
        {
            const int n = static_cast<int>(cb.path.size());
            if (n == 0) continue;
            // Head glides: last econ-step progress + this tick's fraction of a step.
            // BL-1195: read off the lane's clock (convoy_lane_index), so the head
            // stands where the sim says the cargo is — land legs slower than sea.
            const float p    = std::clamp(cb.progress + cb.speed * frac, 0.0f, 1.0f);
            const int   head = std::clamp(convoy_lane_index(cb.at, p), 0, n - 1);
            // Tail = one econ tick's travel in tiles (>=1), dimming to 0 at its far end.
            const int   tail = std::max(1, head - std::max(0, convoy_lane_index(cb.at, p - cb.speed)));
            for (int i = head; i >= 0 && i >= head - tail; --i)
            {
                const float inten = 1.0f - static_cast<float>(head - i) / static_cast<float>(tail);
                if (inten > 0.0f) light(cb.path[static_cast<std::size_t>(i)], inten);
            }
        }
    }

    // A tile's vision scalar (0..1): 1 inside the permanent layers (building pockets +
    // the corp-centre->market corridors), else the moving beam's intensity. Hoisted out
    // of the tile loop's fill block for BL-185, because the road pass now needs the same
    // number for a *neighbour* tile — the fog must size identically wherever it is read.
    //
    // Held as a dense raster, built from the two sparse layers ONCE a frame, for
    // the passes that read it per tile and per neighbour (the 60 fps budget,
    // PLANETARY.md § Draw-loop cost model): ~30k tiles x two set lookups became
    // one array read. 1 inside permanent vision, else the beam.
    //
    // The Resource lens reads SURVEY knowledge, not activity: a deposit is known
    // wherever the ground is surveyed, so the activity fog is lifted under it and
    // the washed-clear map reads clear (Ben, 2026-10-04). The survey mask still
    // owns unsurveyed tiles.
    //
    // The building and ownership indices get the same treatment as a bit mask:
    // both maps are small, so a miss on every other tile was the whole cost.
    static std::vector<float>   vision_raster;
    static std::vector<uint8_t> tile_flags; // bit 0 built, bit 1 owned
    // The battles drawn from each defended tile this frame (BL-1443), filled below. Every
    // one: each draws on its own edge (BL-1750), so a tile two fights share shows two marks.
    static std::unordered_map<entity_id, std::vector<const active_battle*>> battle_mark;
    vision_raster.assign(raster_ok ? raster.size() : 0u, 0.0f);
    tile_flags.assign(raster_ok ? raster.size() : 0u, 0u);
    const auto raster_index_of = [&](entity_id tid) -> int {
        const auto it = w.tiles.find(tid);
        if (it == w.tiles.end() || it->second.body != state.active_body)
            return -1;
        const int x = it->second.grid_x, y = it->second.grid_y;
        return (x >= 0 && x < gw && y >= 0 && y < gh) ? y * gw + x : -1;
    };
    if (raster_ok)
    {
        for (const entity_id tid : state.permanent_vision)
            if (const int ri = raster_index_of(tid); ri >= 0)
                vision_raster[static_cast<std::size_t>(ri)] = 1.0f;
        for (const auto& [tid, inten] : beam_intensity)
            if (const int ri = raster_index_of(tid); ri >= 0)
            {
                float& v = vision_raster[static_cast<std::size_t>(ri)];
                v = std::max(v, inten);
            }
        for (const auto& [tid, bt] : built_tiles)
            if (const int ri = raster_index_of(tid); ri >= 0)
                tile_flags[static_cast<std::size_t>(ri)] |= 1u;
        for (const auto& [tid, corp] : tile_to_corp)
            if (const int ri = raster_index_of(tid); ri >= 0)
                tile_flags[static_cast<std::size_t>(ri)] |= 2u;
        // Bits 2-4 gate the per-tile marker lookups (the 60 fps budget): a unit
        // group draws on this tile, a province's battle glyph would, an LP anchor
        // stands here. Each is a superset test only — the marker passes still ask
        // their own maps — so a tile with the bit clear skips a hash lookup or a
        // binary search that could only have missed.
        for (const auto& [tid, groups] : tile_units)
            if (const int ri = raster_index_of(tid); ri >= 0)
                tile_flags[static_cast<std::size_t>(ri)] |= 4u;
        // Bit 3: a battle's defended tile (BL-1443). Every battle on it, in
        // `world::battles`' sorted order; each is drawn on its own contact edge.
        battle_mark.clear();
        for (const active_battle& b : w.battles)
        {
            if (b.ground_tile == null_entity)
                continue;
            battle_mark[b.ground_tile].push_back(&b);
            if (const int ri = raster_index_of(b.ground_tile); ri >= 0)
                tile_flags[static_cast<std::size_t>(ri)] |= 8u;
        }
        if (state.overlay == overlay_mode::throughput)
            for (const ui_state::lp_anchor& a : state.lp_anchors)
                if (const int ri = raster_index_of(a.tile); ri >= 0)
                    tile_flags[static_cast<std::size_t>(ri)] |= 16u;
    }
    const auto vision_rc = [&](int col, int row) -> float {
        if (state.overlay == overlay_mode::resource)
            return 1.0f;
        if (!raster_ok || col < 0 || col >= gw || row < 0 || row >= gh)
            return 0.0f;
        return vision_raster[static_cast<std::size_t>(row) * gw + col];
    };

    const ImVec2 mouse = state.mouse.active
                         ? ImVec2{state.mouse.x, state.mouse.y}
                         : ImVec2{-1.0f, -1.0f}; // off-screen sentinel suppresses hover

    // --- The camera -------------------------------------------------------------
    // THE 3D GROUND (RENDERING.md § The 3D ground; Ben, 2026-11-16: "work with just 3D
    // from now on"). The ground is a heightmesh under a perspective camera whose tilt
    // follows the zoom. The canvas draws in FLAT ground space, and that flat drawing is
    // DRAPED over the terrain (rendered into a texture the ground shader lays on), while
    // the markers stand upright at their tile's projected point. The cursor is ray-picked
    // into the same flat space, so every hit test still works in one space. There is no
    // other ground (BL-1671 (flat ground retired)): a renderer with no GPU device draws the
    // marks flat over an empty canvas and says it needs one, and a frame before the far
    // page is ready draws the marks alone.
    const ImVec2 fb_scale = ImGui::GetIO().DisplayFramebufferScale;
    bool g3d = false;
    if (raster_ok && gw > 0 && gh > 0 && gfx::gpu_renderer()
        && state.ground.body == state.active_body && state.ground.far_ready)
    {
        gfx::slice::view sv;
        const float gcx = grid_area_origin.x + grid_area_size.x * 0.5f;
        const float gcy = grid_area_origin.y + grid_area_size.y * 0.5f;
        sv.cx     = ((gcx - view_origin.x) / zoom + grid_cx) / hex_size;
        sv.cy     = ((gcy - view_origin.y) / zoom + grid_cy) / hex_size;
        sv.view_h = grid_area_size.y / (zoom * hex_size);
        sv.draw_r = hex_size * zoom;
        sv.x = grid_area_origin.x;  sv.y = grid_area_origin.y;
        sv.w = grid_area_size.x;    sv.h = grid_area_size.y;
        sv.fb = fb_scale.y;
        g3d = gfx::slice::begin_frame(gfx::renderer(), sv);
    }
    // Canonical units (hex circumradius 1) <-> flat ground space.
    const auto flat_of_canon = [&](float x, float y) -> ImVec2 {
        return to_screen({ x * hex_size, y * hex_size });
    };
    const auto canon_of_flat = [&](ImVec2 p) -> ImVec2 {
        return { ((p.x - view_origin.x) / zoom + grid_cx) / hex_size,
                 ((p.y - view_origin.y) / zoom + grid_cy) / hex_size };
    };
    // A flat point to where it is drawn on screen (off screen, far away, when the
    // camera cannot see it); and a screen point to the flat point of the ground under it.
    const auto view_pt = [&](ImVec2 p) -> ImVec2 {
        if (!g3d)
            return p;
        const ImVec2 c = canon_of_flat(p);
        float sx = 0.0f, sy = 0.0f;
        if (gfx::slice::project(c.x, c.y, sx, sy))
            return { sx, sy };
        return { -1e6f, -1e6f };
    };
    const auto ground_pt = [&](ImVec2 s) -> ImVec2 {
        if (!g3d)
            return s;
        float cx_ = 0.0f, cy_ = 0.0f;
        if (s.x < grid_area_origin.x || s.y < grid_area_origin.y
            || s.x > grid_area_origin.x + grid_area_size.x || s.y > grid_area_origin.y + grid_area_size.y
            || !gfx::slice::pick(s.x, s.y, cx_, cy_))
            return { -1e6f, -1e6f };
        return flat_of_canon(cx_, cy_);
    };
    const ImVec2 mouse_g    = ground_pt(mouse);
    // BL-1750: the battle mark under the cursor, asked as a counter's zone is (an upright
    // mark with the screen cursor less its shift, a flat one with the ground point; the
    // marks are registered by the draw pass, which runs before the press).
    const auto battle_mark_under = [&](ImVec2 g) -> const battle_mark_drawn* {
        for (const battle_mark_drawn& m : state.battle_marks)
        {
            const ImVec2 c = m.stands ? ImVec2{ mouse.x - m.shift.x, mouse.y - m.shift.y } : g;
            const float dx = c.x - m.pos.x, dy = c.y - m.pos.y;
            if (dx * dx + dy * dy <= m.r * m.r)
                return &m;
        }
        return nullptr;
    };
    // The centred tile (BL-521) stands where the camera shows its ground, height included.
    if (centred_now && g3d)
        state.planetary_center_screen = view_pt(state.planetary_center_screen);
    // The camera's vertical scale at the view's centre (screen px per flat px), so a
    // verify script can aim a press a fraction of a hex above or below a tile's centre.
    state.view_sy = 1.0f;
    if (g3d)
    {
        const ImVec2 mid = canon_of_flat({ grid_area_origin.x + grid_area_size.x * 0.5f,
                                           grid_area_origin.y + grid_area_size.y * 0.5f });
        float ax = 0.0f, ay = 0.0f, bx = 0.0f, by = 0.0f;
        if (gfx::slice::project(mid.x, mid.y - 0.5f, ax, ay) && gfx::slice::project(mid.x, mid.y + 0.5f, bx, by))
            state.view_sy = std::fabs(by - ay) / (hex_size * zoom);
    }
    // No GPU device, no ground: say so where the ground would be.
    if (!gfx::gpu_renderer())
    {
        const char* const msg = "The planetary ground needs a GPU device.";
        const ImVec2 ts = ImGui::CalcTextSize(msg);
        ImGui::GetForegroundDrawList()->AddText(
            { grid_area_origin.x + (grid_area_size.x - ts.x) * 0.5f,
              grid_area_origin.y + (grid_area_size.y - ts.y) * 0.5f },
            IM_COL32(200, 210, 220, 220), msg); // fit-exempt: one short centred line in the canvas
    }

    // Hover resolves to a single tile copy. Adjacent hexes' circular hit-tests
    // overlap, and the cylinder draws several wrap copies of each tile, so more
    // than one (tile, copy) can satisfy the hover test at once. The nearest hex
    // centre to the cursor wins; its outline is drawn after the grid pass so only
    // one tile highlights (see the highlight tie convention in highlight.hpp).
    entity_id hovered_tile     = null_entity;
    bool      hovered_selected = false;
    bool      have_hover       = false;
    float     best_d2          = std::numeric_limits<float>::max();
    ImVec2    hover_verts[6]   = {};
    ImVec2    hover_offset     = {};   // cursor minus hovered hex centre (Resource lens wedge)

    // Slightly shrink the drawn hex so the background shows through as a border.
    // Use the full circumradius for hit-testing so small hexes stay clickable.
    const float draw_r = hex_size * zoom - 1.0f;
    const float hit_r  = hex_size * zoom;

    // --- Fill level-of-detail (BL-269) ------------------------------------------
    // MEASURED 2026-08-09, pan_perf on the real renderer, Kepler (15,120 tiles):
    //
    //   zoom            vertices   submit ms
    //   0.9 whole grid   157,084      14.25
    //   1.1                6,172       0.47
    //   3.0               23,620       1.95
    //
    // A 25x vertex cliff at the whole-grid view, and submit alone blows the 8 ms
    // frame budget there. Panning is NOT the cost -- the static and panning phases
    // measured identically (157,084 vs 158,407) -- which is why this is a draw-cost
    // fix and not an input fix. Panning only makes the hitches visible, because a
    // frame that takes 3x as long applies 3x the accumulated MouseDelta at once:
    // the right destination by a jumpy route.
    //
    // The cause is `AddConvexPolyFilled(verts, 6, ...)`: with anti-aliasing on, a
    // 6-gon costs ~10 vertices once the AA fringe is counted, times every tile.
    // `AddRectFilled` with no rounding costs 4 and emits no fringe.
    //
    // The threshold is DERIVED, not picked. A hexagon differs from its inscribed
    // rect by the corner cut, `draw_r * (1 - sqrt(3)/2)` = `draw_r * 0.134`. That
    // difference stops being drawable when it falls under one pixel, i.e. at
    // draw_r < 1 / 0.134 = 7.46 px. Round down to 7: at that radius the corner cut
    // is 0.94 px, and the per-tile landform icons (drawn at 0.42 * draw_r, so ~3 px)
    // are already unreadable.
    //
    // The first attempt used 5 px and did not fire at all — at a 1080-tall window
    // the whole-grid view sits at draw_r ~5.1-5.7, just the wrong side of it. Worth
    // recording, because it is the argument for deriving the bound from the geometry
    // rather than eyeballing a constant that happens to work at one window size.
    //
    // Terrain colour, relief shading, the survey mask and the fog wash are all
    // UNAFFECTED — they are colour, not geometry — so the analytic read the
    // whole-grid view exists for is exactly as legible.
    constexpr float k_lod_radius_px = 7.0f;
    const bool      coarse_fill     = draw_r <= k_lod_radius_px;

    // --- Terrain texture strength (BL-520) --------------------------------------
    // Texture gets its OWN level-of-detail bound, and a stricter one than the fill
    // LOD above. The coarse-fill threshold asks "is the corner cut still drawable"
    // and answers 7 px. A texture asks a harder question: a *sampled pattern* at
    // hex scale is not merely invisible when it is too small, it is MOIRE — the
    // marks of adjacent tiles beat against the pixel grid and the map crawls. So
    // the pass is off entirely below 14 px of drawn circumradius and ramps to full
    // strength at 22 px (texture_lod_scale, hex_render.hpp, where the 14 is
    // derived from the 0.20*r mark size needing ~2 px of extent).
    //
    // LENS DECISION (BL-520 open question 1): texture SURVIVES every lens, at
    // 0.45 strength. Two reasons it survives rather than being replaced. First,
    // the precedent is already set one channel over — BL-231's landform relief is
    // composited AFTER the lens tint on exactly the argument that terrain facts
    // stay true under an overlay, and "this ground is closed-canopy forest" is the
    // same class of fact as "this ground is a mountain". Second, replacing it would
    // make every lens a different map rather than the same map read differently,
    // which is the property the lens bar depends on.
    //
    // It is ATTENUATED rather than left at full because a lens fill is a
    // categorical claim and must stay the loudest thing on the tile; and because
    // the marks derive their ink from the lens fill itself (texture_ink), so at
    // 0.45 they read as shading on the lens colour instead of as dirt over it —
    // which was the exact failure mode the open question named.
    constexpr float k_texture_lens_strength = 0.45f;
    const float     texture_strength =
        texture_lod_scale(draw_r)
        * (state.overlay == overlay_mode::none ? 1.0f : k_texture_lens_strength);

    // --- Infinite horizontal scroll ---
    // The grid is a cylinder: column gw wraps onto column 0. In screen space the
    // grid repeats every `period_px = gw * col_step * zoom`. Each tile is drawn
    // (and hit-tested) at every integer wrap offset k whose copy falls within the
    // canvas, so panning past either edge continues seamlessly from the far side.
    const float period_px = static_cast<float>(gw) * col_step * zoom;
    // In 3D, the flat window is the ground the camera sees: its footprint.
    float fp_x0 = 0.0f, fp_y0 = 0.0f, fp_x1 = 0.0f, fp_y1 = 0.0f;
    if (g3d)
        gfx::slice::footprint(fp_x0, fp_y0, fp_x1, fp_y1);
    const float visible_left  = g3d ? flat_of_canon(fp_x0, 0.0f).x - hit_r
                                    : grid_area_origin.x - hit_r;
    const float visible_right = g3d ? flat_of_canon(fp_x1, 0.0f).x + hit_r
                                    : grid_area_origin.x + grid_area_size.x + hit_r;

    // Draw the active body's tiles in a deterministic order — row-major over the
    // raster. This IS the old sorted-by-id order (tile generation creates each
    // body's tiles rows-outer with sequential create_entity ids), so overlapping
    // antialiased hex edges and markers land exactly as before and no golden
    // moves. BL-268 replaces the old per-frame collect-and-sort with the cached
    // raster, and culls to the visible ROW band before any per-tile work: rows do
    // not wrap, so the band falls straight out of the clip rect, mirroring the
    // ±hit_r margin the horizontal wrap-window below already uses. Column
    // visibility is the wrap-window test itself, hoisted to the top of the loop
    // body — an off-screen tile costs one bounds test and one multiply-compare.
    const float row_pitch = 1.5f * hex_size; // hex_local_centre's vertical pitch
    // The clip edges in flat ground space: the camera's footprint in 3D.
    const float clip_top_g = g3d ? flat_of_canon(0.0f, fp_y0).y - hit_r
                                 : grid_area_origin.y - hit_r;
    const float clip_bot_g = g3d ? flat_of_canon(0.0f, fp_y1).y + hit_r
                                 : grid_area_origin.y + grid_area_size.y + hit_r;
    // The markers' vertical cull: the screen band flat, the footprint in 3D.
    const float mark_top = g3d ? clip_top_g : grid_area_origin.y;
    const float mark_bot = g3d ? clip_bot_g : grid_area_origin.y + grid_area_size.y;
    const int row_lo = raster_ok ? std::max(
        0, static_cast<int>(std::floor(
               ((clip_top_g - view_origin.y) / zoom + grid_cy) / row_pitch)))
        : 0;
    const int row_hi = raster_ok ? std::min(
        gh - 1, static_cast<int>(std::ceil(
               ((clip_bot_g - view_origin.y) / zoom + grid_cy) / row_pitch)))
        : -1;

    // --- BL-732: the baked painterly ground (docs/ui/RENDERING.md) ----------
    // With no lens active, the ground is drawn from the baked chunk textures
    // core/ground_layer publishes into `state.ground` — the far page first
    // (whole body, low-res, always ready after a body switch), the ready
    // full-res chunks over it — and the per-tile loop below then SKIPS its
    // fill and texture emit for surveyed tiles (`on_bake`): the no-grid rule,
    // and the fallback-by-coverage rule, in one flag. Canonical space is the
    // hex grid at circumradius 1, so canonical -> local is a scale by hex_size.
    const ground_view& gview = state.ground;
    // Under EVERY lens too (BL-1250, LENSES.md § A lens washes the rendered
    // ground): the lens is a wash over the bake, not a fill that replaces it.
    const bool ground_on = gview.body == state.active_body
                        && gview.far_ready;
    const auto canon_to_screen = [&](float gx_, float gy_) -> ImVec2 {
        return to_screen({ gx_ * hex_size, gy_ * hex_size });
    };
    // Publish this frame's visible window for NEXT frame's bake pass (one
    // frame of latency; the far page covers it). x in canonical units, wrap
    // handled by ground_layer.
    {
        const float x0c = ((visible_left  - view_origin.x) / zoom + grid_cx) / hex_size;
        const float x1c = ((visible_right - view_origin.x) / zoom + grid_cx) / hex_size;
        state.ground_req.body   = state.active_body;
        state.ground_req.x0     = x0c;
        state.ground_req.x1     = x1c;
        state.ground_req.y0     = 1.5f * static_cast<float>(row_lo) - 1.0f;
        state.ground_req.y1     = 1.5f * static_cast<float>(row_hi) + 1.0f;
        // The DRAWN ground radius, hex_size * zoom — not draw_r, which is a
        // 1 px border-inset for the polygon fills. Passing draw_r let a drawn
        // radius in (T, T+1] pick tier T and draw it magnified (BL-1244).
        state.ground_req.draw_r = hit_r; ///< Picks the master's level (RENDERING.md § Level of detail).
        state.ground_req.valid  = raster_ok;
    }
    // Everything from here to the camera at the end of the map passes draws in FLAT
    // ground space, which the 3D finish drapes or stands upright. (The background rect,
    // title and chrome above this line stay screen-space; so does the lens legend, whose
    // vertex range is cut out.)
    const int v_map_start = dl->VtxBuffer.Size;
    canvas_pass_meter& pm = pass_meter();
    pm.begin(draw_r, static_cast<int>(state.overlay));
    pm.mark(canvas_pass_meter::setup, dl);
    int v_key_start = -1, v_key_end = -1;
    const int c_map_start = dl->CmdBuffer.Size; // the first command the map can own
    // 3D: ImGui culls text against the clip rect, so the map passes clip to the flat
    // footprint, not the screen; apply_camera sets the screen clip back on the result.
    if (g3d)
        dl->PushClipRect({ visible_left, clip_top_g }, { visible_right, clip_bot_g }, false);
    // The upright marks (3D): each a vertex span drawn in flat space around its anchor,
    // moved whole to where the camera shows the anchor, so it stands facing the viewer.
    struct upright_span { int v0, v1; ImVec2 at; };
    static std::vector<upright_span> uprights;
    uprights.clear();
    const auto upright = [&](ImVec2 at, int v0) {
        if (g3d && dl->VtxBuffer.Size > v0)
            uprights.push_back({ v0, dl->VtxBuffer.Size, at });
    };
    // An upright mark's hit zone stands where the mark does: the same move, from its
    // anchor's flat point to where the camera shows it; out of sight, it cannot be hit.
    const auto stand_zone = [&](ImVec2 at, bool& stands, ImVec2& shift) {
        if (!g3d)
            return;
        stands = true;
        const ImVec2 c = canon_of_flat(at);
        float sx = 0.0f, sy = 0.0f;
        if (gfx::slice::project(c.x, c.y, sx, sy) && gfx::slice::in_sight(c.x, c.y))
            shift = { sx - at.x, sy - at.y };
        else
            shift = { 1e7f, 1e7f };
    };
    // The cursor in an upright zone's own flat frame.
    const auto zone_cursor = [&](bool stands, ImVec2 shift) -> ImVec2 {
        return stands ? ImVec2{ mouse.x - shift.x, mouse.y - shift.y } : mouse_g;
    };
    int frame_v0 = -1, frame_v1 = -1;
    gfx::slice::inputs slice_in;
    // The drape's frame: the flat footprint, at up to 1.25 texels a framebuffer px.
    const ImVec2 drape_min{ visible_left, clip_top_g }, drape_max{ visible_right, clip_bot_g };
    const float  drape_scale = std::min(1.25f * fb_scale.x,
        4096.0f / std::max({ 1.0f, drape_max.x - drape_min.x, drape_max.y - drape_min.y }));
    SDL_Texture* const drape_tex = g3d
        ? gfx::slice::drape_target(static_cast<int>(std::ceil((drape_max.x - drape_min.x) * drape_scale)),
                                   static_cast<int>(std::ceil((drape_max.y - drape_min.y) * drape_scale)))
        : nullptr;
    // THE GROUND IS EMITTED LAST AND DRAWN FIRST (sprint 51, the 60 fps budget): a
    // three-channel split (0 ground, 1 washes, 2 strokes), the ground written after the
    // vector passes on a vertex offset of its own (emit_ground).
    if (ground_on)
    {
        dl->ChannelsSplit(3);
        dl->ChannelsSetCurrent(2);
    }
    // The washes over the bake (construction suitability, the vision fog; the
    // player-identity wash is retired, BL-1416) are collected as the tile loop meets them and emitted into
    // channel 1 — over the ground, under every stroke — so a run of equal washes
    // along a row can be ONE quad (see the tile loop's on_bake branch).
    struct ground_wash { ImVec2 c; float r; ImVec2 p0, p1; ImU32 col; bool hex; };
    static std::vector<ground_wash> washes;
    washes.clear();
    // The lens's own washes (BL-1250) are a list of their own, emitted BEFORE the
    // player/suitability/fog washes so the fog dims the lens answer exactly as it
    // dimmed the lens fill — and so each list's equal-colour run joining sees its
    // own previous rect. Tiles never overlap, so splitting the lists moves nothing.
    static std::vector<ground_wash> lens_washes;
    lens_washes.clear();
    int lens_run[4] = { -1, -1, -1, -1 }; // last coarse rect per wrap copy (k & 3)
    // A Resource-lens split tile's wedges over the bake, at the wash strength.
    struct ground_wedges { ImVec2 c; float r; ImU32 cols[ui_state::k_lens_resource_cap]; int n; };
    static std::vector<ground_wedges> lens_wedges;
    lens_wedges.clear();
    // BL-1656 (lens lookup): where the renderer runs Io's shaders, the lens answer is
    // a TABLE - one colour per tile, written by the tile loop where it would have
    // pushed a wash - drawn as one quad by the lens_wash shader, which finds each
    // pixel's tile and softens its edges. The split tiles' wedges stay polygons.
    // A table that cannot be made falls back to the polygon washes for good.
    static bool lens_table_failed = false;
    const bool lens_gpu = state.overlay != overlay_mode::none && ground_on && !lens_table_failed
                       && gfx::available(gfx::effect::lens_wash) && gw > 0 && gh > 0;
    static std::vector<std::uint32_t> lens_table;
    // BL-1657 (SDF borders): set where the band is decided, read by emit_ground.
    static bool border_table_failed = false;
    bool border_gpu = false;
    static std::vector<std::uint32_t> border_table;
    // BL-1660 (shader water): the open-water glint's table, likewise.
    static bool water_table_failed = false;
    bool water_gpu = false;
    static std::vector<std::uint32_t> water_table;
    // BL-1661 (far-zoom cartographic map): each surveyed tile's flat colour and river
    // sides, and the map's weight this frame.
    float map_w = 0.0f;
    static std::vector<std::uint32_t> map_table;
    if (lens_gpu)
        lens_table.assign(static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh), 0u);
    // The close-zoom seam (BL-1251 part 5): one segment per shared tile edge.
    static std::vector<ImVec2> seam_segs;
    seam_segs.clear();
    const bool seam_on = hit_r >= k_seam_min_drawn_r;
    const auto emit_ground = [&] {
        if (!ground_on)
            return;
        dl->ChannelsSetCurrent(1);
        // BL-1660 (shader water): light moving on open water, over the ground and
        // under the seam and every wash, so the fog dims it as it dims the ground.
        if (water_gpu)
        {
            SDL_Texture* const wtex = gfx::table_texture(2, gw, gh, water_table.data());
            if (!wtex)
                water_table_failed = true;
            else
            {
                const float params[4] = { static_cast<float>(ImGui::GetTime()), hex_size * zoom,
                                          k_water_glint_strength, 0.0f };
                gfx::set_uniforms(gfx::effect::water_glint, params, sizeof params);
                const float y0c = -1.0f, y1c = 1.5f * static_cast<float>(gh - 1) + 1.0f;
                const auto canon_x = [&](float sx) {
                    return ((sx - view_origin.x) / zoom + grid_cx) / hex_size;
                };
                const float span_x = kSqrt3 * static_cast<float>(gw);
                const float span_y = 1.5f * static_cast<float>(gh);
                const ImVec2 q0 = canon_to_screen(0.0f, y0c), q1 = canon_to_screen(0.0f, y1c);
                gfx::begin(dl, gfx::effect::water_glint);
                dl->AddImage((ImTextureID)(intptr_t)wtex, { visible_left, q0.y }, { visible_right, q1.y },
                             { canon_x(visible_left) / span_x, y0c / span_y },
                             { canon_x(visible_right) / span_x, y1c / span_y });
                gfx::end(dl);
            }
        }
        // The seam first: over the ground, under every wash and stroke. Thin
        // anti-aliased lines — the texture-AA path, a few vertices a segment.
        for (std::size_t si = 0; si + 1 < seam_segs.size(); si += 2)
            dl->AddLine(seam_segs[si], seam_segs[si + 1],
                        IM_COL32(0, 0, 0, static_cast<int>(k_seam_alpha * 255.0f)), 1.0f);
        // NOT anti-aliased: a wash tiles the plane with its neighbours, and an AA
        // fringe both doubles the vertices and leaves a faint seam where two
        // translucent fringes overlap.
        const ImDrawListFlags saved = dl->Flags;
        dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;
        // Batched (the 60 fps budget): one PrimReserve per run of up to 8k
        // washes rather than one per wash. The vertices and indices written are
        // exactly AddRectFilled's (PrimRect) and the non-AA AddConvexPolyFilled
        // fan, in list order; only the reservations are merged.
        const auto emit_list = [&](const std::vector<ground_wash>& list) {
            constexpr std::size_t k_batch = 8192; // x6 vertices stays under 64k
            const ImVec2 uv = dl->_Data->TexUvWhitePixel;
            std::size_t i = 0;
            while (i < list.size())
            {
                const bool hex = list[i].hex;
                std::size_t j = i, n = 0;
                while (j < list.size() && list[j].hex == hex && n < k_batch)
                {
                    if ((list[j].col & IM_COL32_A_MASK) != 0u) // as Add*Filled: skip invisible
                        ++n;
                    ++j;
                }
                if (n > 0)
                {
                    if (hex)
                        dl->PrimReserve(static_cast<int>(n) * 12, static_cast<int>(n) * 6);
                    else
                        dl->PrimReserve(static_cast<int>(n) * 6, static_cast<int>(n) * 4);
                    for (std::size_t q = i; q < j; ++q)
                    {
                        const ground_wash& gw_ = list[q];
                        if ((gw_.col & IM_COL32_A_MASK) == 0u)
                            continue;
                        if (!hex)
                        {
                            dl->PrimRect(gw_.p0, gw_.p1, gw_.col);
                            continue;
                        }
                        ImVec2 hv[6];
                        hex_verts_fast(hv, gw_.c.x, gw_.c.y, gw_.r);
                        const unsigned int base = dl->_VtxCurrentIdx;
                        for (int v = 0; v < 6; ++v)
                        {
                            dl->_VtxWritePtr[v].pos = hv[v];
                            dl->_VtxWritePtr[v].uv  = uv;
                            dl->_VtxWritePtr[v].col = gw_.col;
                        }
                        dl->_VtxWritePtr += 6;
                        for (int v = 2; v < 6; ++v)
                        {
                            dl->_IdxWritePtr[0] = static_cast<ImDrawIdx>(base);
                            dl->_IdxWritePtr[1] = static_cast<ImDrawIdx>(base + v - 1);
                            dl->_IdxWritePtr[2] = static_cast<ImDrawIdx>(base + v);
                            dl->_IdxWritePtr += 3;
                        }
                        dl->_VtxCurrentIdx += 6;
                    }
                }
                i = j;
            }
        };
        SDL_Texture* const lens_tex = lens_gpu
            ? gfx::table_texture(0, gw, gh, lens_table.data()) : nullptr;
        if (lens_gpu && !lens_tex)
            lens_table_failed = true; // this frame draws no lens wash; the next, polygons
        if (lens_tex)
        {
            // One quad over the visible width and the grid's rows; its UVs carry
            // canonical position (u * sqrt(3) * gw, v * 1.5 * gh) and the shader
            // wraps the columns, so no wrap copy is needed. Affine, so the tilt's
            // squash moves its vertices and the lookup follows.
            const float params[4] = { k_lens_edge_band, 0.0f, 0.0f, 0.0f };
            gfx::set_uniforms(gfx::effect::lens_wash, params, sizeof params);
            const float y0c = -1.0f, y1c = 1.5f * static_cast<float>(gh - 1) + 1.0f;
            const auto canon_x = [&](float sx) {
                return ((sx - view_origin.x) / zoom + grid_cx) / hex_size;
            };
            const float span_x = kSqrt3 * static_cast<float>(gw);
            const float span_y = 1.5f * static_cast<float>(gh);
            const ImVec2 q0 = canon_to_screen(0.0f, y0c), q1 = canon_to_screen(0.0f, y1c);
            gfx::begin(dl, gfx::effect::lens_wash);
            dl->AddImage((ImTextureID)(intptr_t)lens_tex, { visible_left, q0.y }, { visible_right, q1.y },
                         { canon_x(visible_left) / span_x, y0c / span_y },
                         { canon_x(visible_right) / span_x, y1c / span_y });
            gfx::end(dl);
        }
        else
            emit_list(lens_washes);
        for (const ground_wedges& wg : lens_wedges)
            draw_lens_wedges(dl, wg.c, wg.r, wg.cols, wg.n);
        emit_list(washes);
        // BL-1657: the border rule, over the stroke layer as the vector rule drew
        // after each tile's network. One quad over the view, as the lens table's.
        if (border_gpu)
        {
            SDL_Texture* const btex = gfx::table_texture(1, gw, gh, border_table.data());
            if (!btex)
                border_table_failed = true; // the next frame draws the vector rule
            else
            {
                const float params[4] = { hex_size * zoom, k_border_stroke_px,
                                          k_border_stroke_inset, k_border_unclaimed_scale };
                gfx::set_uniforms(gfx::effect::border_band, params, sizeof params);
                const float y0c = -1.0f, y1c = 1.5f * static_cast<float>(gh - 1) + 1.0f;
                const auto canon_x = [&](float sx) {
                    return ((sx - view_origin.x) / zoom + grid_cx) / hex_size;
                };
                const float span_x = kSqrt3 * static_cast<float>(gw);
                const float span_y = 1.5f * static_cast<float>(gh);
                const ImVec2 q0 = canon_to_screen(0.0f, y0c), q1 = canon_to_screen(0.0f, y1c);
                dl->ChannelsSetCurrent(2);
                gfx::begin(dl, gfx::effect::border_band);
                dl->AddImage((ImTextureID)(intptr_t)btex, { visible_left, q0.y }, { visible_right, q1.y },
                             { canon_x(visible_left) / span_x, y0c / span_y },
                             { canon_x(visible_right) / span_x, y1c / span_y });
                gfx::end(dl);
                dl->ChannelsSetCurrent(1);
            }
        }
        dl->Flags = saved;
        pm.mark(canvas_pass_meter::fill, dl);
        dl->ChannelsSetCurrent(0);
        // And start the images on a FRESH vertex offset: below 64k vertices the
        // whole list is one offset block, so being emitted last is not enough —
        // each image command would still re-convert every vertex from 0.
        if (dl->Flags & ImDrawListFlags_AllowVtxOffset)
        {
            dl->_CmdHeader.VtxOffset = static_cast<unsigned int>(dl->VtxBuffer.Size);
            dl->_OnChangedVtxOffset();
        }
        // THE 3D GROUND: the camera's frame fills the grid area. Its vertices are
        // screen space already (apply_camera keeps them).
        if (g3d)
        {
            if (SDL_Texture* const f3d = gfx::slice::frame())
            {
                frame_v0 = dl->VtxBuffer.Size;
                const ImVec2 gmax{ grid_area_origin.x + grid_area_size.x, grid_area_origin.y + grid_area_size.y };
                dl->AddImage((ImTextureID)(intptr_t)f3d, grid_area_origin, gmax);
                // The ground marks over it, in the renderer's own queue so they are this
                // frame's: the drape is drawn into its texture (finish_3d) before ImGui
                // renders this list, while the 3D pass's own command buffer reaches the
                // GPU first - sampled there, the marks trailed the land by a frame.
                static int drape_bound_gen = -1;
                SDL_Texture* const dc = gfx::slice::drape_coords();
                const int gen = gfx::slice::drape_generation();
                if (dc && drape_tex && gen != drape_bound_gen)
                    drape_bound_gen = gfx::bind_textures(gfx::effect::drape, &drape_tex, 1, true)
                                    ? gen : -1;
                if (dc && drape_tex && drape_bound_gen == gen && gfx::available(gfx::effect::drape))
                {
                    gfx::begin(dl, gfx::effect::drape);
                    dl->AddImage((ImTextureID)(intptr_t)dc, grid_area_origin, gmax);
                    gfx::end(dl);
                }
                frame_v1 = dl->VtxBuffer.Size;
            }
            dl->ChannelsMerge();
            return;
        }
        // No 3D frame (no GPU device, or the far page not ready): the marks alone.
        dl->ChannelsMerge();
    };
    // THE 3D FINISH. Every map vertex is one of four kinds: the legend's (left alone), the
    // camera's frame (screen space already), an upright mark (moved whole to its anchor's
    // projection), or a ground mark - everything else, drawn in flat ground space. The
    // ground marks are taken out of the list and drawn into the drape texture, which the
    // ground shader lays over the terrain; then the 3D ground renders.
    const auto finish_3d = [&] {
        const int n = dl->VtxBuffer.Size;
        if (n <= v_map_start)
            return;
        ImDrawVert* vtx = dl->VtxBuffer.Data;
        static std::vector<std::uint8_t> kind; // 0 leave, 1 drape, 2 upright, 3 frame
        kind.assign(static_cast<std::size_t>(n - v_map_start), 1u);
        const auto mark = [&](int a, int b, std::uint8_t k) {
            for (int i = std::max(a, v_map_start); i < std::min(b, n); ++i)
                kind[static_cast<std::size_t>(i - v_map_start)] = k;
        };
        if (v_key_start >= 0)
            mark(v_key_start, v_key_end, 0u);
        if (frame_v0 >= 0)
            mark(frame_v0, frame_v1, 3u);
        for (const upright_span& u : uprights)
        {
            mark(u.v0, u.v1, 2u);
            const ImVec2 c = canon_of_flat(u.at);
            float sx = 0.0f, sy = 0.0f;
            const bool seen = gfx::slice::project(c.x, c.y, sx, sy) && gfx::slice::in_sight(c.x, c.y);
            for (int i = u.v0; i < u.v1 && i < n; ++i)
            {
                if (seen)
                {
                    vtx[i].pos.x += sx - u.at.x;
                    vtx[i].pos.y += sy - u.at.y;
                }
                else
                    vtx[i].col &= ~IM_COL32_A_MASK;
            }
        }
        // The drape's frame: the flat footprint, at up to 1.25 texels a framebuffer px.
        const ImVec2 dmin = drape_min;
        const float scale = drape_scale;
        SDL_Renderer* const rr = gfx::renderer();
        SDL_Texture* const dt = drape_tex;
        // Collect the ground marks' triangles, command by command, and the effect
        // callbacks between them, in draw order.
        // Each op owns its vertices (SDL walks every vertex passed it, per call).
        struct drape_op { SDL_Texture* tex; int vfirst, vcount, first, count; ImDrawCmd cb; bool is_cb; };
        static std::vector<drape_op> ops;
        static std::vector<SDL_Vertex> dverts;
        static std::vector<int> didx;
        static std::vector<int> remap, remap_op;
        ops.clear(); dverts.clear(); didx.clear();
        remap.assign(static_cast<std::size_t>(n - v_map_start), -1);
        remap_op.assign(static_cast<std::size_t>(n - v_map_start), -1);
        const ImVec4 grid_clip{ grid_area_origin.x, grid_area_origin.y,
                                grid_area_origin.x + grid_area_size.x, grid_area_origin.y + grid_area_size.y };
        const ImDrawIdx* idx = dl->IdxBuffer.Data;
        for (int ci = 0; ci < dl->CmdBuffer.Size; ++ci)
        {
            ImDrawCmd& cmd = dl->CmdBuffer[ci];
            if (cmd.UserCallback)
            {
                // Only the map's own callbacks (the effect seam's begin and end), and
                // never the composite's, which samples the drape being drawn.
                if (ci >= c_map_start
                    && cmd.UserCallbackData != reinterpret_cast<void*>(
                           static_cast<std::intptr_t>(gfx::effect::drape)))
                    ops.push_back({ nullptr, 0, 0, 0, 0, cmd, true });
                continue;
            }
            if (cmd.ElemCount == 0)
                continue;
            const int first_v = static_cast<int>(cmd.VtxOffset + idx[cmd.IdxOffset]);
            if (first_v < v_map_start)
                continue;
            const bool key_cmd = first_v >= v_key_start && first_v < v_key_end && v_key_start >= 0;
            if (!key_cmd)
                cmd.ClipRect = grid_clip;
            SDL_Texture* const tex = (SDL_Texture*)(intptr_t)cmd.GetTexID();
            const int op_id = static_cast<int>(ops.size());
            const int vfirst = static_cast<int>(dverts.size());
            const int first = static_cast<int>(didx.size());
            for (unsigned e = 0; e + 2 < cmd.ElemCount; e += 3)
            {
                const int i0 = static_cast<int>(cmd.VtxOffset + idx[cmd.IdxOffset + e]);
                if (i0 < v_map_start || kind[static_cast<std::size_t>(i0 - v_map_start)] != 1u)
                    continue;
                for (unsigned q = 0; q < 3; ++q)
                {
                    const int vi = static_cast<int>(cmd.VtxOffset + idx[cmd.IdxOffset + e + q]);
                    if (vi < v_map_start)
                        continue;
                    const std::size_t ri = static_cast<std::size_t>(vi - v_map_start);
                    int& r = remap[ri];
                    if (remap_op[ri] != op_id)
                    {
                        remap_op[ri] = op_id;
                        const ImDrawVert& v = vtx[vi];
                        SDL_Vertex sv;
                        sv.position  = { (v.pos.x - dmin.x) * scale, (v.pos.y - dmin.y) * scale };
                        sv.color     = { ((v.col >> IM_COL32_R_SHIFT) & 0xFFu) / 255.0f,
                                         ((v.col >> IM_COL32_G_SHIFT) & 0xFFu) / 255.0f,
                                         ((v.col >> IM_COL32_B_SHIFT) & 0xFFu) / 255.0f,
                                         ((v.col >> IM_COL32_A_SHIFT) & 0xFFu) / 255.0f };
                        sv.tex_coord = { v.uv.x, v.uv.y };
                        r = static_cast<int>(dverts.size()) - vfirst;
                        dverts.push_back(sv);
                    }
                    didx.push_back(r);
                }
            }
            const int count = static_cast<int>(didx.size()) - first;
            if (count > 0)
                ops.push_back({ tex, vfirst, static_cast<int>(dverts.size()) - vfirst, first, count,
                                ImDrawCmd(), false });
        }
        // Take the ground marks out of the canvas list: their triangles collapse.
        for (int i = v_map_start; i < n; ++i)
            if (kind[static_cast<std::size_t>(i - v_map_start)] == 1u)
            {
                vtx[i].pos = { -1e5f, -1e5f };
                vtx[i].col = 0u;
            }
        // Draw them into the drape.
        float tw = 0.0f, th = 0.0f;
        if (rr && dt && SDL_GetTextureSize(dt, &tw, &th) && tw > 0.0f && th > 0.0f)
        {
            SDL_Texture* const prev = SDL_GetRenderTarget(rr);
            SDL_SetRenderTarget(rr, dt);
            SDL_SetRenderViewport(rr, nullptr);
            SDL_SetRenderClipRect(rr, nullptr);
            SDL_SetRenderDrawColor(rr, 0, 0, 0, 0);
            SDL_RenderClear(rr);
            SDL_SetRenderDrawBlendMode(rr, SDL_BLENDMODE_BLEND);
            for (drape_op& op : ops)
            {
                if (op.is_cb)
                {
                    if (op.cb.UserCallback == ImDrawCallback_ResetRenderState)
                        SDL_SetGPURenderState(rr, nullptr);
                    else
                        op.cb.UserCallback(dl, &op.cb);
                    continue;
                }
                SDL_RenderGeometry(rr, op.tex, dverts.data() + op.vfirst, op.vcount,
                                   didx.data() + op.first, op.count);
            }
            SDL_SetGPURenderState(rr, nullptr);
            SDL_SetRenderTarget(rr, prev);
            // uv = canonical * a + b, the flat transform followed by the drape's.
            slice_in.drape    = dt;
            slice_in.drape_ax = hex_size * zoom * scale / tw;
            slice_in.drape_ay = hex_size * zoom * scale / th;
            slice_in.drape_bx = (view_origin.x - grid_cx * zoom - dmin.x) * scale / tw;
            slice_in.drape_by = (view_origin.y - grid_cy * zoom - dmin.y) * scale / th;
        }
        gfx::slice::render(slice_in);
    };
    // Every map vertex emitted so far, minus the legend's: called once, at
    // whichever exit the frame takes (the input early-out included — a
    // cursor over a panel must not drop the drape).
    // The ground (the 3D frame and its drape) is emitted here, after every mark.
    const auto apply_camera = [&] {
        pm.mark(canvas_pass_meter::post, dl);
        emit_ground();
        pm.mark(canvas_pass_meter::ground, dl);
        pm.end(dl, v_map_start);
        if (g3d)
            finish_3d();
    };

    if (ground_on)
    {
        // BL-736: the ground-detail metric — the texel renderer's answer to a
        // polygon count. Rides the existing frame-HUD toggle; texel:pixel is
        // the number that says whether "blurry" is a resolution problem (it
        // is not, when this reads ~0.85-1.0) or a content problem.
        if (state.show_frame_hud)
        {
            char gbuf[96];
            if (gview.level_ppr > 0.0)
                std::snprintf(gbuf, sizeof gbuf,
                              "ground: level %.0f px/r  ·  %.2f texel/px  ·  %d chunks",
                              gview.level_ppr, gview.level_ppr / hit_r, // texels per DRAWN px
                              static_cast<int>(gview.chunks.size()));
            else
                std::snprintf(gbuf, sizeof gbuf,
                              "ground: far page 6 px/r  ·  %.2f texel/px",
                              6.0f / hit_r);
            // Foreground list: HUD text must not ride the tilt camera's squash.
            ImGui::GetForegroundDrawList()->AddText(
                { grid_area_origin.x + 8.0f,
                  grid_area_origin.y + grid_area_size.y - 22.0f },
                IM_COL32(200, 210, 220, 200), gbuf); // fit-exempt: debug HUD line
        }
    }
    pm.mark(canvas_pass_meter::setup, dl);

    // --- BL-511: the province fill cache ------------------------------------
    // The province, not the hex, is the unit this canvas renders and the player
    // selects. Geometry stays per hex — the cull, the LOD and the wrap window are
    // untouched — but a tile's colour is now blended into its province's, so the
    // seams INSIDE a province disappear and the cell reads as one shape carrying
    // its real terrain mixture (Ben's ruling: a blended gradient, explicitly not a
    // dominant composition and not a texture pattern).
    //
    // That needs a tile's NEIGHBOURS' colours at draw time, so the fill derivation
    // is hoisted out of the draw loop into this lambda and run one pass ahead over
    // the visible row band plus a one-row margin. The derivation itself is
    // unchanged, line for line — only where it runs moved.

    // A tile's catchment market, memoised per frame on the raster: the Market and
    // Scarcity fills key on it, and the hovered-catchment wash asks again for the
    // same tile (the 60 fps budget — it is several lookups a call).
    static std::vector<entity_id> market_memo;
    static std::vector<uint8_t>   market_memo_set;
    const bool memo_markets = state.overlay == overlay_mode::market
                           || state.overlay == overlay_mode::scarcity;
    if (memo_markets)
    {
        market_memo.assign(raster_ok ? raster.size() : 0u, null_entity);
        market_memo_set.assign(raster_ok ? raster.size() : 0u, 0u);
    }
    const auto market_of = [&](entity_id id, const tile_component& tile) -> entity_id {
        const int x = tile.grid_x, y = tile.grid_y;
        if (!memo_markets || !raster_ok || x < 0 || x >= gw || y < 0 || y >= gh)
            return market_for_tile(w, id);
        const std::size_t ri = static_cast<std::size_t>(y) * gw + x;
        if (!market_memo_set[ri])
        {
            market_memo[ri]     = market_for_tile(w, id);
            market_memo_set[ri] = 1u;
        }
        return market_memo[ri];
    };

    auto compute_tile_fill = [&](entity_id id, const tile_component& tile) -> ImU32
    {
        // The ownership bit first: the index is small, so a lookup on every
        // unowned tile was all miss.
        const bool   maybe_owned = !raster_ok
            || (tile_flags[static_cast<std::size_t>(tile.grid_y) * gw + tile.grid_x] & 2u) != 0;
        const auto   corp_it    = maybe_owned ? tile_to_corp.find(id) : tile_to_corp.end();
        const bool   has_owner  = corp_it != tile_to_corp.end();
        // BL-596: EVERY tile starts from its terrain colour, built or not. A built
        // tile used to be swapped wholesale for an owner-tinted plate; Ben, 2026-08-24:
        // "Remove building background. Buildings should be drawn over the hex, not
        // completely on top." The hex is what carries substrate, cover, ownership and
        // every lens, so occluding it to label it trades away the map. Ownership has
        // not lost a channel — it is still on the silhouette's fill, the corp emblem
        // tag, and (for the player) the persistent footprint outline.
        //
        // The Country lens's whole-tile nation tint ALSO used to land here, inside the
        // blended fill (BL-601 removes the lens). It was the wrong place twice over:
        // it made a nation a field rather than a bordered region, and being part of
        // the blended fill it let two neighbours' hues average into a third nation's
        // colour at a shared corner. The national read is the border band now —
        // always-on chrome, composited per tile AFTER the blend.
        ImU32 fill = terrain_colour(tile.substrate, tile.cover, tile.cover_density);
        // BL-1406: the Corporation and Company lens fills retired with the firms;
        // "who owns what" is the Nations lens below.
        if (state.overlay == overlay_mode::resource)
        {
            resource_type on_tile[ui_state::k_lens_resource_cap];
            if (lens_resources_on_tile(prospect, state, tile, on_tile) > 0)
                fill = presentation_of(on_tile[0]).colour | IM_COL32_A_MASK;
            else
                fill = washed_resource_ground(fill, placement_rules::is_water_tile(tile.substrate));
        }
        // Market lens (BL-015): tint each tile with its catchment market's colour
        // so the boundary between markets reads as a colour boundary. Same visual
        // logic as the Corporation lens. Price readout is in the Market Ledger.
        else if (state.overlay == overlay_mode::market)
        {
            const entity_id mid = market_of(id, tile);
            const auto col_it   = market_catchment_colour.find(mid);
            if (col_it != market_catchment_colour.end())
                fill = lerp_colour(fill, col_it->second, 0.55f);
        }
        // Nations lens (BL-1323; LENSES.md § The Nations lens): every tile a
        // nation owns takes that nation's identity colour — the one pinned table,
        // so the fill, the band and every swatch agree. Unowned ground and open
        // ocean (absent from tile_to_nation) keep their terrain hue.
        else if (state.overlay == overlay_mode::nations)
        {
            const auto nit = w.tile_to_nation.find(id);
            if (nit != w.tile_to_nation.end() && nit->second != null_entity)
                fill = lerp_colour(fill, palette::nation_colour(nit->second), 0.7f);
        }
        // Population (Workforce) lens (BL-135, recut to a HEATMAP 2026-08-28 on
        // Ben's instruction: "rework the workforce efficiency lens to be a
        // heatmap, akin to throughput").
        //
        // It was a per-tile red→green DOT drawn in place of the building glyph,
        // which made it the only lens in the roster that answered by adding a mark
        // rather than by colouring the ground — so it read at one tile at a time
        // and never as a field, which is the whole reason to have a lens. Now it
        // tints like every other value lens and the tile keeps its glyphs.
        //
        // WATER IS LEFT ALONE rather than tinted at its floor value. Workforce
        // efficiency is undefined on ocean, not zero, and painting it the ramp's
        // red end would assert "bad ground here" about ground that is not ground.
        // Terrain hue is the honest answer, and it also keeps the coastline
        // legible, which a wall-to-wall wash destroys.
        else if (state.overlay == overlay_mode::population
                 && !placement_rules::is_water_tile(tile.substrate))
        {
            const float eff = workforce_efficiency(std::clamp(tile.habitability, 0.0f, 1.0f));
            fill = lerp_colour(fill, ryg_colour(eff), 0.72f);
        }
        // Scarcity lens (BL-018): a market-level shortfall field. Every tile in a
        // market's catchment reads as one chunky block tinted by that market's
        // supply shortfall of the selected good (demand outran supply last tick),
        // normalised across the body's markets. Hot where scarce; no tint where met.
        else if (state.overlay == overlay_mode::scarcity)
        {
            const auto sf_it = scar_shortfall.find(market_of(id, tile));
            if (sf_it != scar_shortfall.end() && scar_max_shortfall > 0.0f)
            {
                const float scar = std::clamp(sf_it->second / scar_max_shortfall, 0.0f, 1.0f);
                constexpr ImU32 hot = IM_COL32(220, 70, 55, 255);
                fill = lerp_colour(fill, hot, 0.6f * scar);
            }
        }
        // The Logistics lens (overlay_mode::throughput) tints NO ground (Ben, 2026-10-24:
        // "remove the colour gradient from tiles"). It shaded the points reaching each
        // tile until then; its read is now the ROAD colour (supplied over requested, in
        // the route pass) and the two numbers on every tile (LENSES.md § Logistics lens).
        // Continent lens (BL-226): tint each tile by the tectonic plate that owns
        // it, and brighten the tiles that touch another plate. The boundary is the
        // point of the lens — a plate interior is just a region, but a boundary is
        // where the mountains, the rifts and the porphyry copper came from, so it
        // gets the emphasis rather than reading as an incidental edge.
        else if (state.overlay == overlay_mode::continent && plates)
        {
            const int gw  = body.grid_width;
            const int gh  = body.grid_height;
            const int idx = tile.grid_x + tile.grid_y * gw;
            const int me  = plates->plate_id[static_cast<std::size_t>(idx)];

            // Columns wrap (the grid is a cylinder, TILE_GENERATION.md); rows do not.
            bool boundary = false;
            const int cols[2] = { (tile.grid_x + 1) % gw, (tile.grid_x + gw - 1) % gw };
            for (const int c : cols)
                if (plates->plate_id[static_cast<std::size_t>(c + tile.grid_y * gw)] != me) boundary = true;
            for (const int dy : { -1, 1 })
            {
                const int ry = tile.grid_y + dy;
                if (ry < 0 || ry >= gh) continue;
                if (plates->plate_id[static_cast<std::size_t>(tile.grid_x + ry * gw)] != me) boundary = true;
            }

            // The plate tint is near-opaque: this lens is about the plate field,
            // not the terrain under it, and a weak blend let the terrain's own
            // hues swamp the categories. The boundary reads on a SEPARATE channel
            // — a lift toward white on top of the plate colour — because "more of
            // the same colour" is not a visible difference, which is exactly how
            // the first draft's boundaries disappeared.
            fill = lerp_colour(fill, plate_colour(me), 0.80f);
            if (boundary)
                fill = lerp_colour(fill, IM_COL32(255, 255, 245, 255), 0.45f);
        }
        // Player-owned tile? It used to drive a plain-default identity wash here (30%
        // of the player colour on the player's own tiles with no lens). RETIRED (Ben,
        // 2026-10-24): the default view does not mark the player's own buildings at
        // all - no wash, no outline (LENSES.md § The default view). The footprint
        // outline stays under the lenses (the tile loop's ring), where the fill path
        // never washed either.
        const bool is_player_tile = has_owner && (corp_it->second == player_owner
                                                  || corp_it->second == w.player_entity);
        (void)is_player_tile;

        const bool   selected  = is_selected_ground(id);

        // Placement-suitability overlay (BL-010): active only in construction mode.
        // Invalid tiles (can't build) darken; affine tiles (the armed target is their
        // richest extractable) tint green. Skips the selected tile (already outlined).
        if (suitability_active && !selected)
        {
            const bool placeable = suitability_placeable(
                w, id, tile, suitability_btype, suitability_target);
            if (!placeable)
                fill = lerp_colour(fill, IM_COL32(0, 0, 0, 255), 0.35f);
            else if (suitability_affine_kind)
            {
                bool any_dep = false;
                const resource_type best = placement_rules::richest_extractable(tile, any_dep);
                if (any_dep && best == suitability_target)
                    fill = lerp_colour(fill, IM_COL32(100, 200, 100, 255), 0.24f);
            }
        }
        // The placement lens (Ben, 2026-10-25): the site finder's class, the same
        // strengths as the wash over the bake below. The SELECTED tile keeps its
        // wash (Ben, 2026-10-26): a site stays green while selected, the selection
        // mark drawn over it.
        if (site_active)
        {
            const std::uint8_t sc = site_class(tile.grid_x, tile.grid_y);
            if (selected)
                state.site_finder.selected_wash = sc;
            fill = (sc == 0) ? lerp_colour(fill, palette::site_dim, 0.45f)
                 : (sc == 1) ? lerp_colour(fill, palette::site_valid, 0.30f)
                             : lerp_colour(fill, palette::site_no_logistics, 0.40f);
        }

        // Landform relief (BL-231). Composited HERE — after every lens tint and the
        // suitability wash — because composition owns hue and the lenses composite over
        // that hue at 0.6–0.80 alpha; relief folded into the base fill would be buried
        // exactly when a lens is active. Landform drives movement cost (×1.0–×2.0), hazard,
        // habitability and mineral richness, and that cost applies whether or not a lens
        // is on, so this is always-on terrain chrome rather than an overlay_mode.
        //
        // BL-596 removed the `!built` gate here too. It was the plate's argument —
        // shading an identity fill would muddy whose it is — and with the plate gone
        // a built tile's fill IS terrain, so relief applies to it exactly as it does
        // to the ground next door. The landform under a building does not stop being
        // a landform because something was sited on it.
        fill = landform_relief(fill, tile.landform);

        // Survey mask (BL-067): tiles in regions not yet revealed render as a dark
        // locked overlay with no lens detail, borders, markers, or hit-testing — the
        // locked fill is drawn, then the per-copy detail is skipped. A fully surveyed
        // body (home, the star, or a completed survey) reveals everything.
        //
        // BL-408 spectator god view: the mask lifts AT THE DRAW CALL only —
        // `survey_tile_visible` and the survey store are untouched, so nothing the
        // sim or the scorer reads moves. An unsurveyed tile is NOT rendered as
        // ordinary ground: it keeps a heavy wash of the lock colour (the tell), so
        // where the fog still sits — the corps' own blindness — stays legible even
        // while the watcher sees through it. The header's UNSURVEYED/Surveying
        // suffix stays for the same reason.
        const bool surveyed = survey_tile_visible(body.survey, gw, gh, tile.grid_x, tile.grid_y);
        const bool revealed = surveyed || god_view_lift;
        if (!surveyed)
            fill = god_view_lift ? lerp_colour(fill, IM_COL32(12, 14, 20, 255), 0.62f)
                                 : IM_COL32(12, 14, 20, 255);

        // Intra-body vision fog (BL-151/152/154): dim any *revealed* tile by how little
        // the player sees it. Vision = 1 in permanent vision (building pockets + the
        // corp-centre→market corridors, from update_body_vision); otherwise the moving
        // convoy beam's contribution (bright at the head, dimming down the tail). The
        // fog wash scales with (1 − vision), so the surface reads mostly unknown, lit
        // along the player's corridors, with a convoy's beam gliding and trailing over
        // them. Survey mask owns unrevealed tiles, so this skips them. The road pass
        // below reads the same scalar (BL-185) — hence the hoist out of the branch.
        const float vision = vision_rc(tile.grid_x, tile.grid_y);
        if (surveyed) // the survey mask (or its god-view tell) owns unsurveyed tiles
            fill = fog_dim(fill, vision);
        return fill;
    };

    // The lens's answer for one tile ON THE BAKED GROUND (BL-1250; LENSES.md § A
    // lens washes the rendered ground): the colour compute_tile_fill blends in for
    // the active lens, as a translucent wash at its family's strength. Zero = the
    // lens has no answer here; the plain ground shows. The lens SEMANTICS are
    // compute_tile_fill's, line for line — which tiles answer, which colour; only
    // the composite changed (alpha over the bake, not a lerp over a terrain hue).
    // Relief, the survey mask and the fog are not here: the bake carries relief,
    // on_bake is surveyed by definition, and the fog is the wash list after this.
    const auto lens_wash_of = [&](entity_id id, const tile_component& tile) -> ImU32
    {
        const overlay_mode ov = state.overlay;
        if (ov == overlay_mode::resource)
        {
            resource_type on_tile[ui_state::k_lens_resource_cap];
            if (lens_resources_on_tile(prospect, state, tile, on_tile) > 0)
                return with_alpha(presentation_of(on_tile[0]).colour, k_lens_wash_categorical);
            const ImU32 pale = placement_rules::is_water_tile(tile.substrate)
                                   ? IM_COL32(206, 216, 230, 255) : IM_COL32(244, 242, 236, 255);
            return with_alpha(pale, k_resource_ground_wash_alpha);
        }
        if (ov == overlay_mode::market)
        {
            const auto col_it = market_catchment_colour.find(market_of(id, tile));
            return col_it != market_catchment_colour.end()
                       ? with_alpha(col_it->second, k_lens_wash_categorical) : 0u;
        }
        if (ov == overlay_mode::nations)
        {
            const auto nit = w.tile_to_nation.find(id);
            return (nit != w.tile_to_nation.end() && nit->second != null_entity)
                       ? with_alpha(palette::nation_colour(nit->second), k_lens_wash_categorical) : 0u;
        }
        if (ov == overlay_mode::population)
        {
            if (placement_rules::is_water_tile(tile.substrate))
                return 0u;
            const float eff = workforce_efficiency(std::clamp(tile.habitability, 0.0f, 1.0f));
            return with_alpha(ryg_colour(eff), k_lens_wash_sequential);
        }
        if (ov == overlay_mode::scarcity)
        {
            const auto sf_it = scar_shortfall.find(market_of(id, tile));
            if (sf_it == scar_shortfall.end() || scar_max_shortfall <= 0.0f)
                return 0u;
            const float scar = std::clamp(sf_it->second / scar_max_shortfall, 0.0f, 1.0f);
            return scar > 0.0f
                ? with_alpha(IM_COL32(220, 70, 55, 255), k_lens_wash_sequential * scar) : 0u;
        }
        // The Logistics lens tints NO ground (Ben, 2026-10-24: "remove the colour
        // gradient from tiles"): its read is the road colour and the two numbers.
        if (ov == overlay_mode::throughput)
            return 0u;
        if (ov == overlay_mode::continent && plates)
        {
            const int idx = tile.grid_x + tile.grid_y * gw;
            const int me  = plates->plate_id[static_cast<std::size_t>(idx)];
            bool boundary = false;
            const int cols[2] = { (tile.grid_x + 1) % gw, (tile.grid_x + gw - 1) % gw };
            for (const int c : cols)
                if (plates->plate_id[static_cast<std::size_t>(c + tile.grid_y * gw)] != me) boundary = true;
            for (const int dy : { -1, 1 })
            {
                const int ry = tile.grid_y + dy;
                if (ry < 0 || ry >= gh) continue;
                if (plates->plate_id[static_cast<std::size_t>(tile.grid_x + ry * gw)] != me) boundary = true;
            }
            // The boundary lift keeps its own channel: toward white, on the plate hue.
            ImU32 c = plate_colour(me);
            if (boundary)
                c = lerp_colour(c, IM_COL32(255, 255, 245, 255), 0.45f);
            return with_alpha(c, k_lens_wash_categorical);
        }
        return 0u;
    };

    // One-pass-ahead shade cache over the visible band (+1 row each way, so a
    // top/bottom-row tile still finds its corner neighbours). Sized to the whole
    // raster and reused across frames; only the band is written each frame, and
    // only the band is read.
    static std::vector<tile_shade> shade_cache;
    shade_cache.assign(static_cast<std::size_t>(gw) * gh, tile_shade{});
    const int row_cache_lo = std::max(0,      row_lo - 1);
    const int row_cache_hi = std::min(gh - 1, row_hi + 1);

    // COLUMN CULL for the band passes (the 60 fps budget, PLANETARY.md
    // § Draw-loop cost model). The tile loop has always skipped a column with no
    // visible wrap copy, but the passes that run one ahead of it — this shade
    // cache — walked every column of the band, and even at the widest rung the
    // body is wider than the canvas. A column is live when either row parity of
    // it has a copy on screen; the mask is then widened by the one-tile
    // neighbourhood the passes read (the blend corners, the border rule's
    // neighbour test). An unmasked column falls back to the lookup.
    // THE STATIC STROKE CACHE (BL-1260; PLANETARY.md § Draw-loop cost model).
    // The border rule, the Throughput lens's road and lane network and its
    // anchors do not move while the player pans: they are rebuilt
    // only when what they draw from moves. Ground on, no god view (whose lifted
    // fills draw over strokes in the loop), a full raster.
    constexpr int k_static_block = 16; // columns per cached bucket
    const bool static_cache_on = ground_on && !god_view_lift && raster_ok;
    static std::vector<uint8_t> col_live;
    col_live.assign(static_cast<std::size_t>(std::max(gw, 0)), 0u);
    {
        static std::vector<uint8_t> col_seen;
        col_seen.assign(col_live.size(), 0u);
        for (int cc = 0; cc < gw; ++cc)
            for (int parity = 0; parity < 2; ++parity)
            {
                const float sx = to_screen(hex_local_centre(cc, parity, hex_size)).x;
                const int k_lo = (period_px > 0.0f)
                    ? static_cast<int>(std::ceil((visible_left  - sx) / period_px)) : 0;
                const int k_hi = (period_px > 0.0f)
                    ? static_cast<int>(std::floor((visible_right - sx) / period_px)) : 0;
                if (k_lo <= k_hi)
                    col_seen[static_cast<std::size_t>(cc)] = 1u;
            }
        // The static stroke cache (below) builds and hashes whole column blocks,
        // so a block with any column on screen is live in full.
        if (static_cache_on)
            for (int b0 = 0; b0 < gw; b0 += k_static_block)
            {
                const int b1 = std::min(gw, b0 + k_static_block);
                bool any = false;
                for (int cc = b0; cc < b1 && !any; ++cc)
                    any = col_seen[static_cast<std::size_t>(cc)] != 0u;
                if (any)
                    for (int cc = b0; cc < b1; ++cc)
                        col_seen[static_cast<std::size_t>(cc)] = 1u;
            }
        const int margin = 1;
        for (int cc = 0; cc < gw; ++cc)
        {
            if (!col_seen[static_cast<std::size_t>(cc)])
                continue;
            for (int d = -margin; d <= margin; ++d)
                col_live[static_cast<std::size_t>(((cc + d) % gw + gw) % gw)] = 1u;
        }
    }
    const bool lens_blends = lens_blend_mode(state.overlay);
    // The same band's tile records and nation owners, looked up ONCE a frame:
    // the passes below read a tile's neighbours again and again (the border
    // rule, the road and lane chains), and at the widest rung
    // that was ~30k tiles x six hash lookups per pass (the 60 fps budget,
    // PLANETARY.md § Draw-loop cost model). Rows outside the band fall back to
    // the lookup (tile_rc / nation_rc below).
    static std::vector<const tile_component*> tile_cache;
    tile_cache.assign(static_cast<std::size_t>(gw) * gh, nullptr);
    static std::vector<entity_id> nation_cache;
    const bool cache_nations = state.overlay == overlay_mode::none
                            && !state.dbg_hide_border_band;
    if (cache_nations)
        nation_cache.assign(static_cast<std::size_t>(gw) * gh, null_entity);
    static std::vector<std::uint32_t> route_levels; // road_edges | lane << 16, the band only
    route_levels.resize(static_cast<std::size_t>(gw) * gh);
    for (int cr = row_cache_lo; cr <= row_cache_hi; ++cr)
    for (int cc = 0; cc < gw; ++cc)
    {
        if (!col_live[static_cast<std::size_t>(cc)])
            continue;
        const std::size_t ci = static_cast<std::size_t>(cr) * gw + cc;
        const entity_id cid  = raster_ok ? raster[ci] : null_entity;
        if (cid == null_entity)
            continue;
        const tile_component& ct = w.tiles.at(cid);
        tile_cache[ci] = &ct;
        // The two route levels the static stroke cache hashes, read while the
        // record is in cache (BL-1260): a later read of a tile record is a miss.
        // BL-1340: the whole six-side road mask, so a stroke cache keyed on this invalidates
        // when ANY crossing of the tile moves — a max-over-sides reading would miss a new
        // Track beside a Highway. THE LAYOUT, which the neighbour signature below shares
        // and must not overlap: bits 0-11 the road mask (two a side), bits 12-19 the lane
        // tier, bit 20 survey visibility, bits 24+ the vision fold. The road mask needs
        // twelve bits where `road_level` needed two, so the lane sits at 12 and the survey
        // bit moved clear of it (review of 0831de6d: at 16 the lane and the survey bit
        // overlapped, and a lane tile's signature stopped moving when its visibility
        // flipped — the stroke cache then never invalidated).
        // Bit 21: rail track, which the Logistics lens draws itself (lp_track is empty
        // under every other lens, so the bit is 0 there and nothing re-keys).
        route_levels[ci] = static_cast<std::uint32_t>(
            ct.road_edges | (static_cast<std::uint32_t>(ct.lane_level) << 12)
            | ((ci < state.lp_track.size() && state.lp_track[ci] != 0) ? (1u << 21) : 0u));
        if (cache_nations)
            nation_cache[ci] = nation_of(cid);
        tile_shade& sh = shade_cache[ci];
        // On the baked ground a surveyed tile's fill is never drawn (the loop's
        // on_bake branch) — skip the derivation, the costliest per-tile work at
        // the wide rungs, and leave the province to be looked up where a pass
        // asks for it. The god view keeps both: there a lifted tile beside a
        // surveyed one blends with its fill. (The raster IS the grid, so the
        // survey test reads (cc, cr), not the record.)
        if (ground_on && !god_view_lift
            && survey_tile_visible(body.survey, gw, gh, cc, cr))
        {
            sh.blend = false;
            continue;
        }
        sh.province       = w.provinces.province_of(cid);
        sh.province_known = true;
        sh.fill        = compute_tile_fill(cid, ct);
        // A tile joins the blend only when it is ordinary ground under a lens
        // whose field is continuous. A survey-masked tile is excluded: the lock
        // fill is a statement about knowledge, not terrain, and smearing it would
        // leak the shape of ground the player has not surveyed.
        //
        // A BUILT tile used to be excluded here as well, and BL-596 dropped that.
        // The exclusion's whole argument was the plate — "smearing a corp identity
        // across unbuilt ground would put ownership on land nobody owns" — and the
        // plate is gone. A built tile's fill is now terrain, so blending it is
        // blending terrain. Keeping the exclusion would have left the built hex as
        // the one crisp, 1 px-bordered cell inside an otherwise seamless province:
        // a plate-shaped hole where the plate used to be.
        const bool ct_seen  = survey_tile_visible(body.survey, gw, gh, ct.grid_x, ct.grid_y)
                              || god_view_lift;
        //
        // WATER IS EXCLUDED EXPLICITLY (BL-516). It used to fall out of
        // `province != 0` for free, because the partition covered land only —
        // and that accident is what has been keeping the coastline crisp. Sea
        // tiles carry provinces now, so the exclusion has to be stated. It is
        // stated rather than dropped deliberately: a province never spans land
        // and water, so blending water WOULD still leave the shoreline hard, but
        // it would change how the sea reads, and that is a look nobody has seen
        // yet. This change ships the pre-BL-516 rendering unchanged; softening
        // the sea is a separate, visually-reviewed call.
        sh.blend = lens_blends && ct_seen && sh.province != 0
                   && !is_water(ct.substrate);
    }
    pm.mark(canvas_pass_meter::shade, dl);

    // The band caches with their fallback (a row outside the band, or a lens up).
    const auto in_cache = [&](int row) { return row >= row_cache_lo && row <= row_cache_hi; };
    const auto tile_rc = [&](int col, int row) -> const tile_component* {
        if (!raster_ok || col < 0 || col >= gw || row < 0 || row >= gh)
            return nullptr;
        const std::size_t ci = static_cast<std::size_t>(row) * gw + col;
        if (in_cache(row) && tile_cache[ci])
            return tile_cache[ci];
        const auto it = w.tiles.find(raster[ci]);
        return it != w.tiles.end() ? &it->second : nullptr;
    };
    const auto nation_rc = [&](int col, int row) -> entity_id {
        if (!raster_ok || col < 0 || col >= gw || row < 0 || row >= gh)
            return null_entity;
        const std::size_t ci = static_cast<std::size_t>(row) * gw + col;
        return (cache_nations && in_cache(row) && col_live[static_cast<std::size_t>(col)])
            ? nation_cache[ci] : nation_of(raster[ci]);
    };

    // --- BL-601: the national border band ------------------------------------
    // SUPPRESSED UNDER EVERY LENS (Ben, 2026-08-28). The band is chrome on the
    // plain canvas — that is what BL-601 made it, and it is why the default view
    // IS the country view. But a lens is a question about one subject, and a
    // national border over a corporate or resource read competes with the
    // answer. Ben, on the Corporation lens: "we will not display country borders
    // when displaying that lens. This will bring focus on to corporations" —
    // extended to all lenses on the same instruction.
    //
    // The band is the inset rule alone (BL-1292, hard edges only): the per-tile
    // frontier depth and its inward wash are retired, so there is no pass here —
    // the rule's own neighbour test (emit_routes) is the frontier test.
    const bool draw_border_band = (state.overlay == overlay_mode::none)
                               && !state.dbg_hide_border_band;
    // BL-1657 (SDF borders): where the renderer runs Io's shaders, the rule is drawn
    // per pixel by border_band from an OWNER TABLE, at the stroke's width in screen
    // pixels at every zoom; the vector pass below then registers the click corridors
    // and draws no line. The table holds the rows on screen and one past each edge.
    // Byte layout: rgb the muted colour; alpha bit 7 "draws", bits 0-6 the owner key
    // (0 unclaimed, 127 no tile, 1-126 a nation). A table that cannot be made falls
    // back to the vector rule for good.
    // BL-1660 (shader water): which visible tiles are water, for the glint shader.
    water_gpu = ground_on && raster_ok && !water_table_failed && !state.fixed_frame_clock
             && gfx::available(gfx::effect::water_glint) && gw > 0 && gh > 0;
    if (water_gpu)
    {
        water_table.assign(static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh), 0u);
        for (int r = std::max(0, row_lo - 1); r <= std::min(gh - 1, row_hi + 1); ++r)
            for (int c = 0; c < gw; ++c)
            {
                const std::size_t ci = static_cast<std::size_t>(r) * gw + c;
                if (raster[ci] == null_entity || !survey_tile_visible(body.survey, gw, gh, c, r))
                    continue;
                const tile_component* t = tile_rc(c, r);
                if (t && placement_rules::is_water_tile(t->substrate))
                    water_table[ci] = IM_COL32(255, 0, 0, 255);
            }
    }
    // BL-1661 (far-zoom cartographic map): the map's weight, fading in below the
    // map rung, so a zoom glide brings it in smoothly.
    {
        const float r_px = hex_size * zoom;
        const float m = std::clamp((k_map_r_none - r_px) / (k_map_r_none - k_map_r_full), 0.0f, 1.0f);
        map_w = m * m * (3.0f - 2.0f * m);
    }
    // THE 3D GROUND's inputs: every surveyed tile's height and family, the chunks, the
    // backdrop, the detail layer's tables and constants (apply_camera adds the drape).
    if (g3d)
    {
        // Every surveyed tile's height and family (the tile table's packing), for the
        // backdrop as well as the chunks; hidden ground stays flat at zero.
        static std::vector<std::uint32_t> slice_tiles;
        slice_tiles.assign(static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh), 0u);
        for (int r = 0; r < gh; ++r)
            for (int c = 0; c < gw; ++c)
            {
                const std::size_t ci = static_cast<std::size_t>(r) * gw + c;
                if (raster[ci] == null_entity || !survey_tile_visible(body.survey, gw, gh, c, r))
                    continue;
                const tile_component* t = tile_rc(c, r);
                if (!t)
                    continue;
                const int ha = static_cast<int>(std::lround(std::clamp(t->height, 0.0f, 1.0f) * 255.0f));
                if (t->substrate == terrain_substrate::ocean || t->substrate == terrain_substrate::coast
                    || t->substrate == terrain_substrate::lake)
                    slice_tiles[ci] = IM_COL32(0, 0, 0, ha);
                else
                    slice_tiles[ci] = IM_COL32(255, detail_family(*t),
                                               t->landform == terrain_landform::mountain ? 255 : 0, ha);
            }
        gfx::slice::set_tiles(slice_tiles.data(), gw, gh);
        // The far map's table (BL-1661), while the map shows.
        if (map_w > 0.0f)
        {
            map_table.assign(static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh), 0u);
            for (int r = 0; r < gh; ++r)
                for (int c = 0; c < gw; ++c)
                {
                    const std::size_t ci = static_cast<std::size_t>(r) * gw + c;
                    if (raster[ci] == null_entity || !survey_tile_visible(body.survey, gw, gh, c, r))
                        continue;
                    const tile_component* t = tile_rc(c, r);
                    if (!t)
                        continue;
                    ImU32 col = k_map_paper;
                    if ((slice_tiles[ci] & 0xFFu) == 0u)
                        col = k_map_water;
                    // Under the Market lens the far map paints no nation (Ben, 2026-11-20): the
                    // nation hue under the catchment wash read as many more markets than exist.
                    else if (const entity_id nat = nation_rc(c, r);
                             nat != null_entity && state.overlay != overlay_mode::market)
                        col = lerp_colour(k_map_paper, palette::nation_colour(nat), k_map_nation_share);
                    const unsigned a = 128u | (static_cast<unsigned>(t->river_edges) & 0x3Fu);
                    map_table[ci] = (col & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
                }
        }
        static std::vector<gfx::slice::chunk> slice_chunks;
        slice_chunks.clear();
        for (const ground_chunk_view& cv : gview.chunks)
            slice_chunks.push_back({ cv.x0, cv.y0, cv.x1, cv.y1, static_cast<SDL_Texture*>(cv.tex) });
        slice_in.chunks     = slice_chunks.data();
        slice_in.n_chunks   = static_cast<int>(slice_chunks.size());
        slice_in.lift_gamma = ui::ground::land_lift_gamma(gview.draw_lift);
        slice_in.far        = { gview.far.x0, gview.far.y0, gview.far.x1, gview.far.y1,
                                static_cast<SDL_Texture*>(gview.far.tex) };
        slice_in.src        = gview.src;
        gfx::slice::detail& d = slice_in.det;
        d.tiles   = gfx::table_texture(3, gw, gh, slice_tiles.data());
        d.map     = map_w > 0.0f ? gfx::table_texture(4, gw, gh, map_table.data()) : nullptr;
        d.coarse  = gfx::detail_texture(0);
        d.fine    = gfx::detail_texture(1);
        d.rolling = gfx::detail_texture(2);
        d.strength = k_detail_strength;           d.period = k_detail_period;
        d.fine_strength = k_detail_fine_strength; d.fine_period = k_detail_fine_period;
        d.r_none = k_detail_r_none;   d.r_full = k_detail_r_full;
        d.map_r_none = k_map_r_none;  d.map_r_full = k_map_r_full;
        d.coast_px = k_map_coast_half_px * fb_scale.x;
        d.river_px = k_map_river_half_px * fb_scale.x;
        d.edge_band = k_lift_edge_band;       d.tone_swing = k_tile_tone_swing;
        d.mountain_mul = k_bump_mountain_mul; d.fine_bump_share = k_bump_fine_share;
        d.gust = k_gust_brighten; d.flutter = k_blade_flutter; d.creep = k_sand_creep;
        d.bump[0] = k_bump_vegetation; d.bump[1] = k_bump_forest; d.bump[2] = k_bump_arid; d.bump[3] = k_bump_rock;
        d.famk[0] = k_fam_vegetation;  d.famk[1] = k_fam_forest;  d.famk[2] = k_fam_arid;  d.famk[3] = k_fam_rock;
        d.wind[0] = k_wind_vegetation; d.wind[1] = k_wind_forest; d.wind[2] = 0.0f;        d.wind[3] = 0.0f;
        d.time = state.fixed_frame_clock ? 0.0f : static_cast<float>(ImGui::GetTime());
        if (state.show_frame_hud)
            gfx::slice::draw_panel();
    }
    border_gpu = draw_border_band && ground_on && raster_ok && !border_table_failed
              && gfx::available(gfx::effect::border_band) && gw > 0 && gh > 0;
    if (border_gpu)
    {
        border_table.assign(static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh), 0u);
        for (int r = std::max(0, row_lo - 1); r <= std::min(gh - 1, row_hi + 1); ++r)
            for (int c = 0; c < gw; ++c)
            {
                const std::size_t ci = static_cast<std::size_t>(r) * gw + c;
                if (raster[ci] == null_entity)
                {
                    border_table[ci] = IM_COL32(0, 0, 0, 127);
                    continue;
                }
                const entity_id nat = nation_rc(c, r);
                if (nat == null_entity)
                    continue; // unclaimed: key 0, draws nothing
                const ImU32 mc = muted_nation_colour(palette::nation_colour(nat));
                const unsigned key  = 1u + static_cast<unsigned>(nat % 126u);
                const unsigned draw = survey_tile_visible(body.survey, gw, gh, c, r) ? 128u : 0u;
                border_table[ci] = (mc & ~IM_COL32_A_MASK) | ((key | draw) << IM_COL32_A_SHIFT);
            }
    }
    // ---- The static stroke layer of one tile copy ---------------------------
    // Two pieces, each drawn into @p out at the tile centre (cx, cy): the drawn
    // road/lane network (the Throughput lens's) with the border rule, and the
    // Throughput anchor ring. The tile loop calls them in place when the
    // static cache is off; the cache calls them once per bucket build, at the
    // view origin (0, 0) and copy 0, and re-emits the result with the pan.
    // `vo` is the view origin the neighbour centres are placed against, `k` the
    // wrap copy — so the same code serves both.
    const auto to_scr = [&](ImVec2 vo, ImVec2 lp) -> ImVec2 {
        return { vo.x + (lp.x - grid_cx) * zoom, vo.y + (lp.y - grid_cy) * zoom };
    };
    // The road and lane network and the border rule of one tile copy.
    // The Logistics lens's colour for the road on raster cell (col, row), or 0 where
    // the lens does not colour it: the lens is off, or the cell is not a road of the
    // player's own nation (DISCOVERY.md § Competitor visibility) - those keep the
    // ordinary road colour.
    const auto lens_road_colour = [&](int col, int row) -> ImU32 {
        if (state.overlay != overlay_mode::throughput || state.lp_on_road.empty()
            || col < 0 || row < 0 || col >= state.lp_reaching_gw || row >= state.lp_reaching_gh)
            return 0u;
        const std::size_t i = static_cast<std::size_t>(row)
                            * static_cast<std::size_t>(state.lp_reaching_gw)
                            + static_cast<std::size_t>(col);
        // A rail or sea leg is stroked along its own run (the leg pass); a road tile a
        // leg also crosses (a station's, a landing's) takes the link's state.
        if (i >= state.lp_on_road.size() || state.lp_on_road[i] == 0)
            return 0u;
        const std::uint8_t chain = i < state.lp_chain.size() ? state.lp_chain[i] : 2;
        return logistics_link_colour(chain, state.lp_supplied[i], state.lp_requested[i]);
    };
    // Rail track on cell (col, row), for the lens's own drawing of the line (the bake
    // paints none under it). Columns wrap; rows do not.
    const auto track_rc = [&](int col, int row) -> bool {
        if (state.lp_track.empty() || row < 0 || row >= gh || gw <= 0)
            return false;
        col = ((col % gw) + gw) % gw;
        const std::size_t i = static_cast<std::size_t>(row) * static_cast<std::size_t>(gw)
                            + static_cast<std::size_t>(col);
        return i < state.lp_track.size() && state.lp_track[i] != 0;
    };
    // THE LOGISTICS LENS RIDES THE PAINTED ROAD (BL-1730; Ben, 2026-11-22: "keep the drawn
    // road, but make sure to paint the logistics highlighted roads directly on top of drawn
    // roads, with the same deviations"). ONE PATH SOURCE: the bake's own route pieces
    // (route_paint.hpp route_piece - the hashed crossing points, the bows round ground and
    // clusters, the forecourt spurs), read off the snapshot the active body's ground was
    // baked from. Pieces are tile-relative canonical units (hex circumradius 1), so a
    // piece point lands at the tile's drawn centre plus the point times the drawn radius.
    // Null off the lens, off a baked tile's snapshot, or on a snapshot of another grid:
    // the drawn network (the vector fallback) then draws as it always has.
    const ui::ground::bake_source* lens_src =
        (state.overlay == overlay_mode::throughput && gview.src && gview.body == state.active_body
         && gview.src->gw == gw && gview.src->gh == gh
         && gview.src->route_first.size() == static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh)
         && gview.src->route_count.size() == gview.src->route_first.size())
            ? gview.src.get() : nullptr;
    const float piece_px = hex_size * zoom; // screen px per canonical unit
    // Stroke one piece into @p out at tile centre (cx, cy). A curve whose two halves carry
    // different tiers (BL-1390) splits at its apex, each half at its own weight.
    const auto stroke_piece = [&](ImDrawList* out, const ui::ground::route_piece& pc, float cx, float cy,
                                  auto colour_of, auto thick_of) {
        constexpr int np = ui::ground::route_piece::k_pts;
        ImVec2 p[np + 1];
        for (int q = 0; q < np; ++q)
            p[q] = { cx + pc.x[q] * piece_px, cy + pc.y[q] * piece_px };
        const ImU32 ca = colour_of(pc.tier);
        const float ta = thick_of(pc.tier);
        if (pc.kind == ui::ground::route_piece::yard)
        {
            out->AddCircleFilled(p[0], std::max(1.0f, ta * 0.75f), ca);
            return;
        }
        if (pc.tier_b == pc.tier || pc.tier_b == 0 || pc.split <= 0.0f)
            out->AddPolyline(p, np, ca, ImDrawFlags_None, ta);
        else
        {
            int q = 1;
            while (q < np - 1 && pc.cum[q] < pc.split)
                ++q;
            const float seg = pc.cum[q] - pc.cum[q - 1];
            const float f = seg > 0.0f ? (pc.split - pc.cum[q - 1]) / seg : 0.0f;
            const ImVec2 m = { p[q - 1].x + (p[q].x - p[q - 1].x) * f, p[q - 1].y + (p[q].y - p[q - 1].y) * f };
            ImVec2 a[np + 1];
            int na = 0;
            for (int i = 0; i < q; ++i) a[na++] = p[i];
            a[na++] = m;
            out->AddPolyline(a, na, ca, ImDrawFlags_None, ta);
            ImVec2 b[np + 1];
            int nb = 0;
            b[nb++] = m;
            for (int i = q; i < np; ++i) b[nb++] = p[i];
            const ImU32 cb = colour_of(pc.tier_b);
            const float tb = thick_of(pc.tier_b);
            out->AddPolyline(b, nb, cb, ImDrawFlags_None, tb);
            const bool heavy_a = ta >= tb;
            out->AddCircleFilled(m, (heavy_a ? ta : tb) * 0.5f, heavy_a ? ca : cb);
        }
        // A spoke's free end (x[0]) and a spur's ends are capped, so an end or a forecourt
        // reads rounded rather than cut; a curve's ends meet the neighbour at the crossing.
        if (pc.kind == ui::ground::route_piece::spoke || pc.kind == ui::ground::route_piece::spur)
            out->AddCircleFilled(p[0], std::max(1.0f, ta * 0.5f), ca);
    };
    // A SEA LANE'S ENDS GO INTO THE PORT (Ben, 2026-10-26; RENDERING.md § Roads and sea
    // lanes, "A lane ends in its port"). A port lays its lanes from the water on its six
    // sides (lay_port_lanes), so a lane used to stop on the sea tile BESIDE the port and
    // read as unconnected to it. Per raster cell, the hex sides (bit = side) along which
    // that LANE tile draws its curve on into a standing port's tile centre. Which lane
    // tiles join a port: every lane END beside it (one cardinal lane neighbour or none);
    // a port no lane ends beside but a lane runs past joins the lowest-index lane tile
    // beside it, so a lane hugging the coast is not fanned into the port three times.
    // Held on the body's frame stamp (buildings, day tick for a completed port, the
    // logistics generation that a lane laid bumps).
    static body_frame_stamp           s_port_stamp;
    static std::vector<std::uint8_t>  s_port_sides;
    static int                        s_port_joins = 0; // set bits over s_port_sides
    {
        const body_frame_stamp ps = make_body_frame_stamp(w, state.active_body);
        if (ps != s_port_stamp || s_port_sides.size() != static_cast<std::size_t>(gw) * gh)
        {
            s_port_stamp = ps;
            s_port_sides.assign(static_cast<std::size_t>(std::max(0, gw)) * std::max(0, gh), 0u);
            const auto lane_at = [&](int c, int r) -> bool {
                if (r < 0 || r >= gh || gw <= 0) return false;
                const tile_component* t = tile_rc(((c % gw) + gw) % gw, r);
                return t && t->lane_level > 0;
            };
            std::vector<entity_id> port_tiles;
            for (const auto& [bid, b] : w.buildings)
            {
                (void)bid;
                if (b.type != building_type::port || b.ticks_remaining > 0 || b.decommissioned)
                    continue;
                const auto tit = w.tiles.find(b.tile);
                if (tit != w.tiles.end() && tit->second.body == state.active_body)
                    port_tiles.push_back(b.tile);
            }
            std::sort(port_tiles.begin(), port_tiles.end()); // determinism: buildings is unordered
            port_tiles.erase(std::unique(port_tiles.begin(), port_tiles.end()), port_tiles.end());
            for (const entity_id pt : port_tiles)
            {
                const tile_component& p = w.tiles.at(pt);
                struct beside { int idx; int side_to_port; bool end; };
                std::vector<beside> beside_port;
                for (int side = 0; side < 6; ++side)
                {
                    const hex_neighbors::coord nb = hex_neighbors::neighbour(p.grid_x, p.grid_y, side);
                    if (!lane_at(nb.gx, nb.gy))
                        continue;
                    const int lc = ((nb.gx % gw) + gw) % gw, lr = nb.gy;
                    // The side of the LANE tile that faces the port.
                    int back = -1;
                    for (int s2 = 0; s2 < 6; ++s2)
                    {
                        const hex_neighbors::coord bb = hex_neighbors::neighbour(lc, lr, s2);
                        if (((bb.gx % gw) + gw) % gw == p.grid_x && bb.gy == p.grid_y) { back = s2; break; }
                    }
                    if (back < 0)
                        continue;
                    const int deg = (lane_at(lc + 1, lr) ? 1 : 0) + (lane_at(lc - 1, lr) ? 1 : 0)
                                  + (lane_at(lc, lr + 1) ? 1 : 0) + (lane_at(lc, lr - 1) ? 1 : 0);
                    beside_port.push_back({ lr * gw + lc, back, deg <= 1 });
                }
                if (beside_port.empty())
                    continue;
                const bool any_end = std::any_of(beside_port.begin(), beside_port.end(), [](const beside& b) { return b.end; });
                if (any_end)
                {
                    for (const beside& b : beside_port)
                        if (b.end)
                            s_port_sides[static_cast<std::size_t>(b.idx)] |= static_cast<std::uint8_t>(1u << b.side_to_port);
                }
                else
                {
                    const auto lo = std::min_element(beside_port.begin(), beside_port.end(),
                                                     [](const beside& a, const beside& b) { return a.idx < b.idx; });
                    s_port_sides[static_cast<std::size_t>(lo->idx)] |= static_cast<std::uint8_t>(1u << lo->side_to_port);
                }
            }
            s_port_joins = 0;
            for (const std::uint8_t m : s_port_sides)
                for (std::uint8_t b = m; b != 0; b &= static_cast<std::uint8_t>(b - 1))
                    ++s_port_joins;
        }
    }
    // Published for the verify census: how many lane-to-port joins this body draws.
    state.lane_port_joins = s_port_joins;
    const auto port_sides_rc = [&](int col, int row) -> std::uint8_t {
        if (row < 0 || row >= gh || gw <= 0) return 0u;
        const std::size_t i = static_cast<std::size_t>(row) * gw + static_cast<std::size_t>(((col % gw) + gw) % gw);
        return i < s_port_sides.size() ? s_port_sides[i] : 0u;
    };
    const auto emit_routes =[&](ImDrawList* out, int t_col, int t_row, const tile_component& tile,
                                 float cx, float cy, ImVec2 vo, int k, bool on_bake, float vision,
                                 std::vector<structure_hit_zone>& zones)
    {
        const bool metered = (out == dl);
        // ROADS AND SEA LANES AS SMOOTH CURVES (Ben, 2026-10-03: "render [roads] as
        // curves rather than lines, and make them thinner"; "sea lanes should always go
        // over ocean, never over ground"; RENDERING.md § Roads and sea lanes). Both are
        // tile fields on the cardinal grid the traversal walk uses, so both draw the same
        // way: a tile joined to exactly TWO network neighbours draws ONE quadratic from
        // the midpoint of the first shared edge, through its own centre as the control
        // point, to the midpoint of the second. Consecutive tiles' curves meet at those
        // midpoints along the centre-to-centre line, so the run is tangent-continuous —
        // the quadratic B-spline of the tile-centre chain — and each curve stays inside
        // the triangle (midpoint, centre, midpoint), so a lane never leaves the sea tiles
        // it was stamped on. A junction pairs its neighbours into through-curves (most
        // opposite first); an end, or a three-way junction's odd branch, is a straight
        // spoke, so a fork still reads as a fork. The half-edge symmetry of
        // BL-172 is unchanged: the halves still meet at the shared midpoint, and each
        // half takes its own edge's fog (BL-185, max of the pair).
        //
        // At the coarse LOD (draw_r <= 7 px) the curve is invisible at a few pixels a
        // tile, so the quadratic is drawn as its two straight chords.
        // Is (col, row) on the network? Raw field, columns wrapping, rows not — the
        // rung test below reads it, and must read the same from either end.
        const auto on_network = [&](auto level_of, int col, int row) -> bool
        {
            if (row < 0 || row >= gh)
                return false;
            col %= gw;
            if (col < 0)
                col += gw;
            const tile_component* at = tile_rc(col, row);
            return at && level_of(*at) != 0;
        };
        // @p skip_rungs: a link between two tiles that BOTH run straight through
        // along the other axis is a RUNG between two parallel runs, not a route —
        // two lanes laid on adjacent rows touch tile to tile, and drawing every
        // touch hatched the sea between them. Symmetric (the same test from either
        // end), so the half-edges still meet. A crossing is kept: the cross run's
        // tile does not run straight through along the other axis. Lanes only; a
        // road lattice's rungs are real roads.
        // BL-1340: `link_of(self, dc, dr)` is the per-DIRECTION rung — non-zero only where
        // the step actually crosses something laid. A road reads its edge mask there (a run
        // draws across the boundary it crosses, RENDERING.md § Roads draw across the edge
        // they cross); a sea lane, still a tile field, reads the neighbour's own level.
        // BL-1390: @p weight_of / @p thick_of turn ONE DIRECTION's link value into the
        // colour and width drawn across it, with the passed col/thick as the fallback for
        // a network whose value carries no tier (a sea lane, which is a tile field).
        // @p port_mask (Ben, 2026-10-26): the hex sides along which this LANE tile's
        // curve runs on into a port tile's centre (s_port_sides); 0 for every other network.
        const auto draw_network = [&](auto level_of, auto link_of, ImU32 col, float thick,
                                      bool skip_rungs, auto weight_of, auto thick_of,
                                      std::uint8_t port_mask)
        {
            static const int card_off[4][2] = {{+1, 0}, {-1, 0}, {0, +1}, {0, -1}};
            const auto through = [&](int c, int r, bool horizontal) {
                return horizontal
                    ? (on_network(level_of, c + 1, r) && on_network(level_of, c - 1, r))
                    : (on_network(level_of, c, r + 1) && on_network(level_of, c, r - 1));
            };
            // Four cardinal links and up to six port ends (a lane tile can face more than
            // one port; in practice it is one or two).
            ImVec2 mids[10];
            float  vis[10];
            ImU32  ecol[10];   // BL-1390: this DIRECTION's colour...
            float  ethick[10]; // ...and its width, from the edge's own tier
            int    deg = 0;
            for (int n = 0; n < 4; ++n)
            {
                const int nrow = t_row + card_off[n][1];
                if (nrow < 0 || nrow >= gh)
                    continue;
                const int raw_col = t_col + card_off[n][0];
                int ncol = raw_col % gw;
                if (ncol < 0)
                    ncol += gw;

                const entity_id nb_id = tile_at_rc(ncol, nrow);
                if (nb_id == null_entity)
                    continue;
                const tile_component* nb_tile = tile_rc(ncol, nrow);
                if (!nb_tile || level_of(*nb_tile) == 0)
                    continue;
                const int link_tier = link_of(tile, card_off[n][0], card_off[n][1]);
                if (link_tier == 0)
                    continue; // nothing is laid across THIS boundary (BL-1340)
                if (!(survey_tile_visible(body.survey, gw, gh, ncol, nrow) || god_view_lift))
                    continue; // BL-408: god view draws into the masked region too
                if (skip_rungs)
                {
                    const bool other_axis_horizontal = (n >= 2); // a row step's rung runs E-W
                    if (through(t_col, t_row, other_axis_horizontal)
                        && through(ncol, nrow, other_axis_horizontal))
                        continue;
                }

                ImVec2 nb_sc = to_scr(vo, hex_local_centre(ncol, nrow, hex_size));
                nb_sc.x += static_cast<float>(k) * period_px;
                if (raw_col >= gw)      nb_sc.x += period_px; // east across the cylinder seam
                else if (raw_col < 0)   nb_sc.x -= period_px; // west across the seam

                mids[deg] = {(cx + nb_sc.x) * 0.5f, (cy + nb_sc.y) * 0.5f};
                vis[deg]  = std::max(vision, vision_rc(ncol, nrow));
                // BL-1390: A ROAD IS AN EDGE, SO THE WEIGHT IS THE EDGE'S. This used to
                // style every half of the tile by `max_road_tier(tile)` - one weight for
                // the whole cell - so a tile carrying a Track one way and a Highway the
                // other drew both halves as Highway. Measured on the shipped 1960 start:
                // 845 tiles carry two different tiers, about one roaded tile in six. The
                // curve below was ALREADY split at its apex so each half could take its
                // own edge's fog; the tier rides the same seam.
                ecol[deg]   = weight_of(link_tier, col);
                ethick[deg] = thick_of(link_tier, thick);
                ++deg;
            }

            // THE PORT ENDS. Each joins the tile's curve like a link - its mid is the
            // shared edge's midpoint - and the half on the PORT's side, edge to port
            // centre, is drawn here, since the port tile carries no lane of its own.
            for (int side = 0; side < 6 && port_mask != 0; ++side)
            {
                if (!(port_mask & (1u << side)))
                    continue;
                const hex_neighbors::coord nb = hex_neighbors::neighbour(t_col, t_row, side);
                if (nb.gy < 0 || nb.gy >= gh)
                    continue;
                const int pc = ((nb.gx % gw) + gw) % gw;
                if (!(survey_tile_visible(body.survey, gw, gh, pc, nb.gy) || god_view_lift))
                    continue;
                // The raw column places the centre across the seam on its own.
                ImVec2 p_sc = to_scr(vo, hex_local_centre(nb.gx, nb.gy, hex_size));
                p_sc.x += static_cast<float>(k) * period_px;
                const ImVec2 m = { (cx + p_sc.x) * 0.5f, (cy + p_sc.y) * 0.5f };
                const float  pv = std::max(vision, vision_rc(pc, nb.gy));
                const ImU32  pcol = fog_dim(col, pv);
                out->AddLine(m, p_sc, pcol, thick);
                out->AddCircleFilled(p_sc, std::max(1.0f, thick * 0.75f), pcol);
                mids[deg]   = m;
                vis[deg]    = pv;
                ecol[deg]   = col;
                ethick[deg] = thick;
                ++deg;
            }

            // The junction cap takes the brightest edge meeting at this centre, so it
            // never reads as a dark blot on the end of a lit span.
            float cap_vision = vision;
            for (int i = 0; i < deg; ++i)
                cap_vision = std::max(cap_vision, vis[i]);

            // One quadratic mids[a] -> (centre) -> mids[b], split at its apex so each
            // half carries its own edge's fog. Apex = (ma + 2c + mb) / 4; each half's
            // control is the midpoint of its end and the centre.
            const auto curve = [&](int a, int b) -> ImVec2
            {
                const ImVec2 apex = {(mids[a].x + 2.0f * cx + mids[b].x) * 0.25f,
                                     (mids[a].y + 2.0f * cy + mids[b].y) * 0.25f};
                // THE WIDE-RUNG LOD (drawn radius under k_route_lod_radius_px;
                // RENDERING.md § Roads and sea lanes). The whole curve is ONE
                // stroke when both halves fog alike (nearly always), so it
                // needs no round joint at the apex; each half is tessellated
                // at two segments, and at the coarse fill (<= 7 px) at one —
                // its two chords. At these radii the curve spans a dozen
                // pixels: six segments a half and a joint fan were most of
                // the road layer's vertices for a shape no one could see.
                if (draw_r < k_route_lod_radius_px)
                {
                    const ImU32 ea = fog_dim(ecol[a], vis[a]);
                    const ImU32 eb = fog_dim(ecol[b], vis[b]);
                    const float ta = ethick[a], tb = ethick[b];
                    const ImVec2 ctl_a = {(mids[a].x + cx) * 0.5f, (mids[a].y + cy) * 0.5f};
                    const ImVec2 ctl_b = {(mids[b].x + cx) * 0.5f, (mids[b].y + cy) * 0.5f};
                    const int segs = coarse_fill ? 1 : 2;
                    // Continue the open path along one half, to @p to.
                    const auto half = [&](ImVec2 ctl, ImVec2 to) {
                        if (segs == 1)
                            out->PathLineTo(to);
                        else
                            out->PathBezierQuadraticCurveTo(ctl, to, segs);
                    };
                    // One stroke only when the two halves agree in BOTH colour and width
                    // (BL-1390 added the width half of that test).
                    if (ea == eb && ta == tb)
                    {
                        out->PathLineTo(mids[a]);
                        half(ctl_a, apex);
                        half(ctl_b, mids[b]); // the b half, walked apex-outward
                        out->PathStroke(ea, ImDrawFlags_None, ta);
                    }
                    else
                    {
                        out->PathLineTo(mids[a]);
                        half(ctl_a, apex);
                        out->PathStroke(ea, ImDrawFlags_None, ta);
                        out->PathLineTo(apex);
                        half(ctl_b, mids[b]);
                        out->PathStroke(eb, ImDrawFlags_None, tb);
                    }
                    return apex;
                }
                for (const int i : {a, b})
                {
                    const ImU32 ec = fog_dim(ecol[i], vis[i]);
                    const ImVec2 ctl = {(mids[i].x + cx) * 0.5f, (mids[i].y + cy) * 0.5f};
                    out->AddBezierQuadratic(mids[i], ctl, apex, ec, ethick[i], 6);
                }
                // A round joint at the apex hides the seam between the two halves. It takes
                // the HEAVIER half, so a Track meeting a Highway is capped by the highway
                // and the taper reads at the midpoint rather than as a notch (BL-1390).
                const int heavy = (ethick[a] >= ethick[b]) ? a : b;
                out->AddCircleFilled(apex, ethick[heavy] * 0.5f,
                                     fog_dim(ecol[heavy], std::max(vis[a], vis[b])));
                return apex;
            };

            // THROUGH-ROUTES. The neighbours pair off, most-opposite first (the pair
            // whose directions from the centre have the most negative dot product),
            // and each pair is one curve — so a junction reads as two crossing runs,
            // not a star of spokes, and a dense city lattice curves as a run does.
            // Deterministic: ties keep the first pair in the fixed E, W, S, N order.
            bool   used[10] = {};
            ImVec2 hub     = {cx, cy}; // where an odd branch joins: the last curve's apex
            for (int left = deg; left >= 2; left -= 2)
            {
                int   pa = -1, pb = -1;
                float best = 2.0f;
                for (int i = 0; i < deg; ++i)
                {
                    if (used[i]) continue;
                    for (int j = i + 1; j < deg; ++j)
                    {
                        if (used[j]) continue;
                        const float ax = mids[i].x - cx, ay = mids[i].y - cy;
                        const float bx = mids[j].x - cx, by = mids[j].y - cy;
                        const float la = std::sqrt(ax * ax + ay * ay), lb = std::sqrt(bx * bx + by * by);
                        const float d  = (la > 0.0f && lb > 0.0f) ? (ax * bx + ay * by) / (la * lb) : 1.0f;
                        if (d < best) { best = d; pa = i; pb = j; }
                    }
                }
                if (pa < 0) break;
                used[pa] = used[pb] = true;
                hub = curve(pa, pb);
            }

            // An end (one neighbour, or none: a lone / just-placed tile), or a
            // three-way junction's odd branch: a straight spoke from the hub — the
            // centre, or the through-curve's apex so the branch meets the curve —
            // to its shared-edge midpoint, with a cap that rounds the join and keeps
            // a lone tile visible. Four neighbours pair off whole and need neither.
            if (deg == 2 || deg == 4)
                return;
            float cap_thick = 0.0f; ImU32 cap_col = col;
            for (int i = 0; i < deg; ++i)
            {
                if (!used[i])
                    out->AddLine(hub, mids[i], fog_dim(ecol[i], vis[i]), ethick[i]);
                if (ethick[i] > cap_thick) { cap_thick = ethick[i]; cap_col = ecol[i]; }
            }
            // The cap is the heaviest edge meeting here (BL-1390), and falls back to the
            // passed weight for a lone tile with no edge at all.
            if (cap_thick <= 0.0f) { cap_thick = thick; cap_col = col; }
            out->AddCircleFilled(hub, std::max(1.0f, cap_thick * 0.75f),
                                 fog_dim(cap_col, cap_vision));
        };

        // Road network (BL-146/BL-172 generated + BL-147/BL-172 player-placed). Always-on
        // under every lens (roads are terrain, not an overlay), drawn only toward roaded,
        // survey-revealed cardinal neighbours (the 4 directions the intra-body A* actually
        // traverses; ocean is never roaded, so "land" is implicit). Styled by THIS tile's
        // tier — Track(1) thin/dim, Road(2) medium, Highway(3) thick/bright — so a tier
        // change reads as a taper at the midpoint. The width is ONE named constant per
        // tier (k_road_width_*: the stroke as a fraction of the drawn hex radius, which is
        // floored at 10 px so the tiers stay apart on the whole-grid view).
        //
        // BL-185: roads dim with the intra-body reach fog, through the same fog_dim wash
        // the lens fill takes, so an unreached road recedes with the ground under it rather
        // than reading as brightly as one on your own corridor. A road edge spans two tiles,
        // so the pair's vision is combined with MAX — a road is lit if EITHER end is reached.
        // Max is the choice for two reasons: it is SYMMETRIC, so both tiles' halves fog to the
        // same value and the span stays one continuous weight (the BL-172 no-from/to-asymmetry
        // property the geometry already guarantees); and reach is a flood outward from where
        // the player operates, so an edge touching a reached tile is inside that reach — a
        // corridor's roads should not darken one hop early at its rim. Survey (BL-067) still
        // owns genuinely unrevealed tiles; this is only the commercial-reach fog.
        //
        // PAINTED, NOT DRAWN, ON THE PLAIN CANVAS AT EVERY RUNG (BL-1253, BL-1292;
        // RENDERING.md § Roads and sea lanes). Roads and lanes are painted into the baked
        // ground (ui/route_paint.cpp), with a surface per tier, and the plain canvas draws
        // no network over them at any rung (Ben, 2026-10-10: the drawn web drew too much
        // attention zoomed out). A tile whose ground is not yet baked (the vector fallback)
        // has no painted road, so it keeps the drawn network.
        //
        // THE THROUGHPUT LENS DRAWS THE NETWORK AT EVERY RUNG (BL-1257; Ben, 2026-10-10;
        // LENSES.md § Throughput lens). On the ground a road is a thin pale thread of the
        // land (0.015-0.03 of a hex, route_paint.hpp k_route_width); the network AS
        // LOGISTICS — every road by tier at the 1 : 1.5 : 2 weights below, every lane in its
        // blue — is read through this lens, over the reach-cost field it produces.
        const bool route_lens  = state.overlay == overlay_mode::throughput;
        const bool route_drawn = !on_bake || route_lens;
        const float route_r = std::max(10.0f, draw_r) * state.dbg_route_width_scale;
        // BL-1730: on baked ground the lens strokes the bake's own pieces of this tile -
        // road, rail and lane alike, one colour per tile - and only where the tile is a
        // link of the player's chain. Every other route keeps its painted surface, which
        // the bake no longer takes off under this lens.
        if (on_bake && lens_src != nullptr)
        {
            const ImU32 lc = lens_road_colour(t_col, t_row);
            const std::size_t ri = static_cast<std::size_t>(t_row) * static_cast<std::size_t>(gw)
                                 + static_cast<std::size_t>(t_col);
            if (lc != 0u && ri < lens_src->route_first.size())
            {
                const auto colour_of = [&](int tier) -> ImU32 {
                    unsigned a = 230u;
                    if (tier & 0x80) a = 190u; // a lane
                    else if (tier == 1) a = 205u;
                    else if (tier == 2) a = 225u;
                    else if (tier == 3) a = 238u;
                    return fog_dim((lc & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT), vision);
                };
                const auto thick_of = [&](int tier) -> float {
                    if (tier & 0x80) return route_r * k_lane_width;
                    switch (tier)
                    {
                        case 1:  return route_r * k_road_width_track;
                        case 3:  return route_r * k_road_width_highway;
                        default: return route_r * k_road_width_road; // a Road; rail at a Road's weight
                    }
                };
                const int first = lens_src->route_first[ri];
                const int count = lens_src->route_count[ri];
                for (int j = 0; j < count; ++j)
                {
                    const std::size_t pi = static_cast<std::size_t>(first + j);
                    if (first < 0 || pi >= lens_src->route_pieces.size())
                        break;
                    const ui::ground::route_piece& pc = lens_src->route_pieces[pi];
                    // BL-1732: the network view strokes its own network; lanes ride every view.
                    const bool rail_piece = pc.tier == ui::ground::k_route_rail;
                    const bool road_piece = (pc.tier & 0x80u) == 0 && !rail_piece;
                    if ((state.lp_network_view == 1 && road_piece) || (state.lp_network_view == 2 && rail_piece))
                        continue;
                    stroke_piece(out, pc, cx, cy, colour_of, thick_of);
                }
                // A lane's end runs on into its port's centre (RENDERING.md § Roads and sea
                // lanes, "A lane ends in its port"): the wake stays on the water, so the
                // lens carries the join from the tile centre across the shared edge.
                const std::uint8_t pm = tile.lane_level > 0 ? port_sides_rc(t_col, t_row) : 0u;
                for (int side = 0; side < 6 && pm != 0; ++side)
                {
                    if (!(pm & (1u << side)))
                        continue;
                    const hex_neighbors::coord nb = hex_neighbors::neighbour(t_col, t_row, side);
                    if (nb.gy < 0 || nb.gy >= gh)
                        continue;
                    ImVec2 p_sc = to_scr(vo, hex_local_centre(nb.gx, nb.gy, hex_size));
                    p_sc.x += static_cast<float>(k) * period_px;
                    out->AddLine({ cx, cy }, p_sc, colour_of(0x80), thick_of(0x80));
                    out->AddCircleFilled(p_sc, std::max(1.0f, thick_of(0x80) * 0.75f), colour_of(0x80));
                }
            }
        }
        else if (route_drawn && tile_has_road(tile))
        {
            // The run's weight is the best tier meeting at this centre; which boundaries it
            // crosses is the edge mask's (BL-1340).
            // BL-1353: UNDER THIS LENS THE ROADS GO BRIGHTER WHITE (Ben, 2026-10-16:
            // "instead let's recolour the roads to be a brighter white"). The vector
            // pass already redraws the network under this lens alone, so the recolour
            // is three constants here and the BAKE IS NOT TOUCHED - bake_params carries
            // no lens and region_hash keys only tile fields, so brightening the painted
            // asphalt per lens would re-bake every visible chunk on every toggle. The
            // sand tones stay for the plain canvas, where a road is part of the land.
            //
            // THE LOGISTICS LENS COLOURS THE ROAD BY SUPPLIED OVER REQUESTED (Ben,
            // 2026-10-24), replacing the brighter white: green where what the routed
            // requests were granted is at least double them, yellow at half or less
            // (logistics_road_colour). Only the player nation's roads; every other road
            // keeps its ordinary colour. The tier still sets the weight, and the tier's
            // alpha ladder is kept, so Track, Road and Highway still read apart.
            const ImU32 lens_col = route_lens ? lens_road_colour(t_col, t_row) : 0u;
            const auto lens_tint = [lens_col](ImU32 ordinary) -> ImU32 {
                return lens_col == 0u ? ordinary
                                      : ((lens_col & ~IM_COL32_A_MASK) | (ordinary & IM_COL32_A_MASK));
            };
            ImU32 col; float thick;
            switch (max_road_tier(tile))
            {
                case 1:  col = lens_tint(IM_COL32(175, 158, 120, 205));
                         thick = route_r * k_road_width_track;   break;
                case 2:  col = lens_tint(IM_COL32(205, 188, 140, 225));
                         thick = route_r * k_road_width_road;    break;
                default: col = lens_tint(IM_COL32(225, 205, 150, 238));
                         thick = route_r * k_road_width_highway; break;
            }
            draw_network([](const tile_component& t) { return max_road_tier(t); },
                         [&](const tile_component& self, int dc, int dr) {
                             return road_tier_on_side(
                                 self, hex_side_for_offset(dc, dr, (t_row & 1) != 0));
                         },
                         col, thick, false,
                         // BL-1390: the EDGE's tier decides its half's weight, not the
                         // tile's best. The ladder is the same one the legend and the bake
                         // use - Track thin/dim, Road medium, Highway thick/bright.
                         // This per-edge colour is what reaches the screen for every
                         // tiered half, so the lens's colour has to live HERE too, or the
                         // sand wins under the lens (BL-1353).
                         [lens_tint](int tier, ImU32 fallback) -> ImU32 {
                             switch (tier)
                             {
                                 case 1:  return lens_tint(IM_COL32(175, 158, 120, 205));
                                 case 2:  return lens_tint(IM_COL32(205, 188, 140, 225));
                                 case 3:  return lens_tint(IM_COL32(225, 205, 150, 238));
                                 default: return fallback;
                             }
                         },
                         [route_r](int tier, float fallback) -> float {
                             switch (tier)
                             {
                                 case 1:  return route_r * k_road_width_track;
                                 case 2:  return route_r * k_road_width_road;
                                 case 3:  return route_r * k_road_width_highway;
                                 default: return fallback;
                             }
                         },
                         std::uint8_t{0});
        }

        if (metered)
            pm.mark(canvas_pass_meter::roads, dl);
        // Sea lanes (BL-1098, LOGISTICS.md § 4b): the stamped `lane_level` field, drawn
        // along the lane's own water tiles — never between its ends — as the same smooth
        // curve, in the soft sea blue the wizard's lapse draws a lane in. Always-on like
        // roads: a lane is part of the network a convoy rides, not an overlay.
        // ONE COLOUR PER TILE (Ben, 2026-10-26): under the Logistics lens a lane tile of
        // the player's chain takes the tile's own colour, as its road and its leg do, so
        // no tile reads in two.
        const ImU32 lane_lens = route_lens ? lens_road_colour(t_col, t_row) : 0u;
        const bool pieces_drawn = on_bake && lens_src != nullptr; // BL-1730: the pieces above
        if (route_drawn && !pieces_drawn && tile.lane_level > 0)
            draw_network([](const tile_component& t) { return t.lane_level; },
                         [](const tile_component&, int, int) { return 1; }, // a lane is a tile field
                         lane_lens != 0u ? ((lane_lens & ~IM_COL32_A_MASK) | (190u << IM_COL32_A_SHIFT))
                                         : IM_COL32(140, 200, 245, 190),
                         route_r * k_lane_width, true,
                         // A lane carries no tier, so every half keeps the lane's own weight.
                         [](int, ImU32 fallback) { return fallback; },
                         [](int, float fallback) { return fallback; },
                         port_sides_rc(t_col, t_row));

        // RAIL UNDER THE LOGISTICS LENS, OFF THE BAKE. On baked ground the painted rail
        // bed stays and the pieces above colour it (BL-1730); a tile whose ground is not
        // yet baked has no painted bed, so the line is drawn here - every track tile, on
        // the four-cardinal grid the rail walk steps on, in a dark ballast tone at a
        // Road's weight. A leg of the player's chain is stroked over it by the leg pass.
        // On a tile of the player's chain the track takes the tile's one colour (Ben,
        // 2026-10-26: "one colour per tile"), so a road and a line on one tile never read
        // as two networks in two colours; elsewhere it keeps the ballast tone.
        if (route_lens && !pieces_drawn && track_rc(t_col, t_row))
            draw_network([&](const tile_component& t) { return track_rc(t.grid_x, t.grid_y) ? 1 : 0; },
                         [](const tile_component&, int, int) { return 1; }, // track is a tile field
                         lane_lens != 0u ? ((lane_lens & ~IM_COL32_A_MASK) | (230u << IM_COL32_A_SHIFT))
                                         : IM_COL32(92, 86, 80, 230),
                         route_r * k_road_width_road, false,
                         [](int, ImU32 fallback) { return fallback; },
                         [](int, float fallback) { return fallback; },
                         std::uint8_t{0});

        if (metered)
            pm.mark(canvas_pass_meter::lanes, dl);
        // Rivers draw nothing here: they bake into the ground as carved courses along
        // river_edges, widening downstream (ground_bake.cpp bake_rivers; RENDERING.md
        // § Mountains, rivers and terrain variety). The width gradient says which way
        // the water flows, so the stroke and its chevrons are retired.

        // National borders - the coloured rule (BL-601), the whole of the
        // band since BL-1292 (hard edges only: no inward wash). It says WHICH
        // frontier and whose, and it is what carries the hit corridor.
        //
        // ON THE PLAIN CANVAS ONLY (Ben, 2026-08-28). It was "always on,
        // under every lens" from BL-601 until now - the national read became
        // chrome on the same footing as roads and rivers. Ben, reviewing the
        // lens sweep: "All: We can still see nation borders."
        //
        // The hit corridor goes with it, deliberately: it is built inside this
        // same loop, and a border that is invisible but still clickable is a
        // worse outcome than either state. Under a lens the lens's own subject
        // is what hover and selection pivot to (BL-603).
        //
        // THE STROKE IS INSET, not laid along the shared edge, and that is
        // the whole answer to "borders should not diffuse together". A
        // shared edge can only carry one colour, so two neighbours would
        // fight for it and whichever drew last would win - or, worse, be
        // averaged into a third nation's hue. Inset toward the drawing
        // tile's own centre, each nation paints a rule just inside its own
        // side: the pair reads as two parallel coloured lines with the
        // frontier between them, and no pixel ever belongs to a colour that
        // is neither neighbour's.
        // Each edge whose neighbour has a different owner draws a rule; an
        // interior tile draws none. On the baked ground this runs only when a
        // static bucket rebuilds, not per frame.
        if (draw_border_band)
        {
            const entity_id own_nation = nation_rc(t_col, t_row);
            if (own_nation != null_entity)
            {
                // Muted (2026-09-01): the identity colour desaturated, so
                // the claim reads without shouting over the painterly ground.
                const ImU32 border_col = muted_nation_colour(palette::nation_colour(own_nation));

                // Standard odd-r neighbour offsets (col, row deltas; canonical table, BL-363).
                const int (*off)[2] = hex_neighbors::offsets(t_row);

                for (int n = 0; n < 6; ++n)
                {
                    const int nrow = t_row + off[n][1];
                    if (nrow < 0 || nrow >= gh)
                        continue; // Off the top/bottom edge: no neighbour tile.

                    // Columns wrap on the horizontal cylinder.
                    int ncol = (t_col + off[n][0]) % gw;
                    if (ncol < 0)
                        ncol += gw;

                    const entity_id nb_id = tile_at_rc(ncol, nrow);
                    if (nb_id == null_entity)
                        continue;
                    const entity_id nb_nation = nation_rc(ncol, nrow);
                    if (nb_nation == own_nation)
                        continue; // Same owner: interior edge, no border.

                    // An edge facing UNCLAIMED ground is drawn lighter and
                    // thinner than one facing another nation (Ben,
                    // 2026-08-24), per EDGE — so a headland that faces the
                    // sea on three sides and a neighbour on the fourth draws
                    // three light rules and one full one.
                    const bool  political  = (nb_nation != null_entity);
                    const float edge_scale = political ? 1.0f : k_border_unclaimed_scale;

                    // The shared edge via the midpoint-perpendicular method:
                    // place the segment at the midpoint of the centre-to-centre
                    // line, perpendicular to it, with length equal to one hex side
                    // (== circumradius draw_r for a regular hexagon). This avoids
                    // mapping neighbour directions to per-vertex pairs, which the
                    // offset-row vertex ordering makes error-prone. The neighbour's
                    // screen centre is taken at the SAME wrap offset k as this tile.
                    const ImVec2 nb_lc = hex_local_centre(ncol, nrow, hex_size);
                    ImVec2 nb_sc = to_scr(vo, nb_lc);
                    nb_sc.x += static_cast<float>(k) * period_px;

                    float dirx = nb_sc.x - cx;
                    float diry = nb_sc.y - cy;
                    const float len = std::sqrt(dirx * dirx + diry * diry);
                    if (len <= 0.0f)
                        continue;
                    dirx /= len;
                    diry /= len;

                    // Pulled back along the centre line by the inset, so the
                    // rule sits inside this tile rather than on the seam.
                    const float inset = draw_r * k_border_stroke_inset;
                    const float mx = (cx + nb_sc.x) * 0.5f - dirx * inset;
                    const float my = (cy + nb_sc.y) * 0.5f - diry * inset;
                    const float px = -diry; // perpendicular to the centre line
                    const float py =  dirx;
                    const float half = draw_r * 0.5f;

                    const ImVec2 e0 { mx - px * half, my - py * half };
                    const ImVec2 e1 { mx + px * half, my + py * half };
                    const ImU32 edge_col =
                        political ? border_col
                                  : IM_COL32((border_col >> IM_COL32_R_SHIFT) & 0xFFu,
                                             (border_col >> IM_COL32_G_SHIFT) & 0xFFu,
                                             (border_col >> IM_COL32_B_SHIFT) & 0xFFu,
                                             static_cast<int>(255.0f * k_border_unclaimed_scale));
                    if (!border_gpu) // BL-1657: the shader draws the rule
                        out->AddLine(e0, e1, edge_col,
                                     std::max(1.0f, k_border_stroke_px * edge_scale));

                    // The hit corridor (BL-601, and the general structure-grain
                    // case BL-603 builds on). Registered per DRAWN segment, so
                    // it follows the wrap copies and the survey mask for free -
                    // a border the player cannot see is a border they cannot
                    // click. Coarse zoom registers nothing: at draw_r <= 7 px
                    // a tile is barely wider than the corridor, and the whole
                    // canvas would resolve to a nation.
                    //
                    // Zones live in GROUND space (pre-squash), and the click
                    // asks with the ground-space cursor, as hover does. A
                    // single-building tile's hex OUTRANKS this corridor with no
                    // lens (SELECTION.md § Multi-building tiles; BL-1241): the
                    // press resolves its building before the band is asked, so
                    // the band is reached from the unbuilt or stacked side of a
                    // border there — and from either side under a lens.
                    if (!coarse_fill)
                    {
                        structure_hit_zone sz;
                        sz.id         = own_nation;
                        sz.kind       = structure_kind::nation;
                        sz.a          = e0;
                        sz.b          = e1;
                        sz.half_width = std::min(k_border_hit_px,
                                                 draw_r * k_border_hit_frac);
                        zones.push_back(sz);
                    }
                }
            }
        }
        if (metered)
            pm.mark(canvas_pass_meter::border_rule, dl);
    };

    // Throughput lens (BL-606): the MAGNITUDE half. LP is generated at
    // anchors — cities, built-and-active ports and inland hubs — and
    // nowhere else, so the quantity is drawn where it exists rather than
    // smeared over the tiles it might serve. Shading every tile by "the
    // throughput serving it" would need a per-tile nearest-anchor
    // attribution the engine does not have; deriving one would be the
    // second distance model BL-325 ruling 3 forbids outright.
    //
    // Radius and hue both carry the anchor's share of the body's largest
    // pool, so a thin anchor reads small AND dim.
    //
    // NOT vision-fogged, which is the value-mark / building-glyph
    // convention rather than the road-span one: the survey mask already
    // owns this mark (the `!revealed` gate is upstream of it), and an
    // anchor is a city or a completed port — as public as the building
    // glyph beside it. It was fogged in the first cut and the mark vanished
    // into the wash, which is how the convention was settled here rather
    // than guessed. Returns the anchor's share, or -1 where none stands.
    const auto anchor_share = [&](entity_id id) -> float {
        if (state.overlay != overlay_mode::throughput || state.lp_anchors.empty())
            return -1.0f;
        const auto ait = std::lower_bound(
            state.lp_anchors.begin(), state.lp_anchors.end(), id,
            [](const ui_state::lp_anchor& a, entity_id t) { return a.tile < t; });
        if (ait == state.lp_anchors.end() || ait->tile != id || state.lp_anchor_max <= 0.0f)
            return -1.0f;
        // A uniform authored rate makes every share 1.0, and that is
        // the honest reading: every anchor generates the same, full
        // amount. The ramp is here for the moment the rate stops being
        // uniform, not to manufacture variation that is not there.
        return std::clamp(ait->lp / state.lp_anchor_max, 0.0f, 1.0f);
    };
    const auto emit_anchor = [&](ImDrawList* out, float t, float cx, float cy)
    {
        // A RING, not a disc. Every anchor is a city, a port or a hub,
        // so the anchor tile ALREADY carries a settlement or building
        // marker. A filled disc is simply hidden by it (measured: the
        // first cut drew correctly at every one of the 57 anchors and was
        // invisible at all of them). A ring sits outside the marker and
        // reads as a capacity halo around the generator.
        const float ar = std::max(3.0f, draw_r * 0.66f);
        const float th = std::max(1.5f, draw_r * (0.10f + 0.13f * t));
        out->AddCircle({cx, cy}, ar, IM_COL32(10, 18, 30, 220), 18, th + 2.0f);
        out->AddCircle({cx, cy}, ar, throughput_anchor_colour(t), 18, th);
    };

    // ---- The static stroke cache (BL-1260) ----------------------------------
    // Content-addressed, per bucket of k_static_block columns of one row. A
    // bucket's hash folds in every input its strokes read — each tile's road
    // and lane levels, survey bit, vision and nation over the bucket widened by
    // two columns and two rows (the lane rung test reads two steps out), and
    // each own tile's anchor share — so a bucket
    // rebuilds exactly when something it draws from moved, and never on a pan.
    // The geometry is stored at the view origin and copy 0 and re-emitted per
    // visible copy with the pan added: the vertices are the same, only their
    // tessellation is saved. The record is kept per frame on a memo, so the
    // hash costs array reads (the tile records and nations are the band
    // caches above). Draw ORDER: the cached strokes emit before the tile loop's
    // per-tile marks (player ring, rims, markers, highlights), so a neighbour's
    // road or rule sits under a tile's ring rather than over it.
    if (static_cache_on)
    {
        struct static_bucket
        {
            std::uint64_t hash = 0;
            bool          built = false;
            bool          direct = false; ///< too large to re-base: drawn in place
            std::uint32_t v0 = 0, vn = 0, i0 = 0, in = 0, z0 = 0, zn = 0;
            std::uint32_t t0 = 0; ///< first of (columns + 1) per-tile offsets in s_tofs
        };
        // Where each tile's strokes start inside its bucket, so a copy emits
        // only the tiles on screen (a bucket straddling the canvas edge would
        // otherwise submit its off-screen half).
        struct tile_ofs { std::uint32_t v = 0, i = 0; };
        struct static_key
        {
            const world* wp = nullptr;
            entity_id    body = null_entity;
            int          gw_ = 0, gh_ = 0, overlay = -1;
            float        zoom_ = 0.0f, hex = 0.0f, route_scale = 0.0f, fringe = 0.0f;
            float        uv_x = 0.0f, uv_y = 0.0f;
            const void*  uv_lines = nullptr;
            int          flags = 0;
            bool         band = false;
            bool operator==(const static_key&) const = default;
        };
        static static_key                       s_key;
        static std::vector<static_bucket>       s_buckets;
        static std::vector<ImDrawVert>          s_vtx;
        static std::vector<ImDrawIdx>           s_idx;
        static std::vector<structure_hit_zone>  s_zones;
        static std::vector<tile_ofs>            s_tofs;
        static std::vector<std::uint64_t>       s_nsig;
        static std::vector<uint8_t>             s_sig_col;
        static ImDrawList*                      s_scratch = nullptr;
        if (!s_scratch)
            s_scratch = IM_NEW(ImDrawList)(ImGui::GetDrawListSharedData());
        s_scratch->_Data = ImGui::GetDrawListSharedData(); // this context's, every frame

        const int n_blocks = (gw + k_static_block - 1) / k_static_block;
        const static_key key{ &w, state.active_body, gw, gh, static_cast<int>(state.overlay),
                              zoom, hex_size, state.dbg_route_width_scale, dl->_FringeScale,
                              dl->_Data->TexUvWhitePixel.x, dl->_Data->TexUvWhitePixel.y,
                              static_cast<const void*>(dl->_Data->TexUvLines),
                              static_cast<int>(dl->Flags), draw_border_band };
        // A changed key, or pools grown well past a whole body's worth of
        // rebuilt buckets (a whole body is a few hundred thousand vertices; a
        // rebuilt bucket appends and leaves its old run behind), start over.
        if (!(key == s_key) || s_vtx.size() > (std::size_t{1} << 20))
        {
            s_key = key;
            s_buckets.assign(static_cast<std::size_t>(gh) * n_blocks, static_bucket{});
            s_vtx.clear();
            s_idx.clear();
            s_zones.clear();
            s_tofs.clear();
        }
        // Each step is a bijection of the running hash (xor, odd multiply,
        // xorshift), so any one changed input always changes the result.
        const auto mix = [](std::uint64_t h, std::uint64_t v) -> std::uint64_t {
            h = (h ^ v) * 0x9E3779B97F4A7C15ull;
            return h ^ (h >> 31);
        };
        const auto fbits = [](float f) -> std::uint64_t {
            std::uint32_t u;
            std::memcpy(&u, &f, sizeof u);
            return u;
        };
        // What a NEIGHBOUR contributes to a tile's strokes, laid out once a
        // frame over the rows and columns the bucket hashes read: the visible
        // band plus two rows, the live columns (the visible blocks plus one)
        // plus one more.
        const int hr_lo = std::max(0, row_lo - 2);
        const int hr_hi = std::min(gh - 1, row_hi + 2);
        s_sig_col.assign(static_cast<std::size_t>(gw), 0u);
        for (int cc = 0; cc < gw; ++cc)
            if (col_live[static_cast<std::size_t>(cc)])
                for (int d = -1; d <= 1; ++d)
                    s_sig_col[static_cast<std::size_t>(((cc + d) % gw + gw) % gw)] = 1u;
        s_nsig.resize(static_cast<std::size_t>(std::max(0, hr_hi - hr_lo + 1)) * gw);
        for (int rr = hr_lo; rr <= hr_hi; ++rr)
        for (int cc = 0; cc < gw; ++cc)
        {
            if (!s_sig_col[static_cast<std::size_t>(cc)])
                continue;
            const std::size_t ci = static_cast<std::size_t>(rr) * gw + cc;
            std::uint64_t v = 0x51u;
            if (raster[ci] != null_entity)
            {
                if (in_cache(rr) && tile_cache[ci])
                    v = route_levels[ci]; // laid by the shade pass
                else
                {
                    const tile_component* t = tile_rc(cc, rr);
                    v = t ? (std::uint64_t{ t->road_edges } | (std::uint64_t{ t->lane_level } << 12)
                             | ((ci < state.lp_track.size() && state.lp_track[ci] != 0)
                                    ? (std::uint64_t{1} << 21) : 0u))
                          : 0xFFFFFFu;
                }
                // Bit 20: clear of the road mask (0-11) and the lane (12-19). See the
                // layout note in the shade pass above.
                v |= std::uint64_t{ survey_tile_visible(body.survey, gw, gh, cc, rr) } << 20;
                v ^= fbits(vision_rc(cc, rr)) << 24;
                if (draw_border_band)
                    v = mix(v, nation_rc(cc, rr));
            }
            s_nsig[static_cast<std::size_t>(rr - hr_lo) * gw + cc] = v;
        }
        const auto wrap_col = [gw](int c) {
            return c < 0 ? ((c % gw) + gw) % gw : (c >= gw ? c % gw : c);
        };
        // One hash per (row, block) over the block widened by two columns:
        // each feeds the five buckets above and below it, so the window is
        // read once rather than five times.
        static std::vector<std::uint64_t> s_seg;
        s_seg.resize(static_cast<std::size_t>(std::max(0, hr_hi - hr_lo + 1)) * n_blocks);
        for (int rr = hr_lo; rr <= hr_hi; ++rr)
        for (int b = 0; b < n_blocks; ++b)
        {
            const int c0 = b * k_static_block;
            if (!col_live[static_cast<std::size_t>(c0)])
                continue; // not on screen (a block on screen is live whole)
            const int c1 = std::min(gw, c0 + k_static_block);
            const std::uint64_t* row_sig = s_nsig.data() + static_cast<std::size_t>(rr - hr_lo) * gw;
            std::uint64_t h = 0x5E6ull;
            for (int cc = c0 - 2; cc < c1 + 2; ++cc)
                h = mix(h, row_sig[(cc >= 0 && cc < gw) ? cc : wrap_col(cc)]);
            s_seg[static_cast<std::size_t>(rr - hr_lo) * n_blocks + b] = h;
        }

        static std::vector<structure_hit_zone> build_zones;
        ImDrawList& sc = *s_scratch;
        for (int r = row_lo; r <= row_hi; ++r)
        for (int b = 0; b < n_blocks; ++b)
        {
            const int c0 = b * k_static_block;
            const int c1 = std::min(gw, c0 + k_static_block); // exclusive
            // The copies on screen: the same centre test the tile loop culls by,
            // over the block's extreme centres.
            const float x_min = to_screen(hex_local_centre(c0, r, hex_size)).x;
            const float x_max = to_screen(hex_local_centre(c1 - 1, r, hex_size)).x;
            const int kb_lo = (period_px > 0.0f)
                ? static_cast<int>(std::ceil((visible_left  - x_max) / period_px)) : 0;
            const int kb_hi = (period_px > 0.0f)
                ? static_cast<int>(std::floor((visible_right - x_min) / period_px)) : 0;
            if (kb_lo > kb_hi)
                continue;

            // The bucket's content hash.
            std::uint64_t h = 0xC0FFEEull;
            // BL-1353: THE LENS IS PART OF THIS BUCKET'S IDENTITY. The strokes are
            // built once per geometry hash and re-emitted with the pan, so a bucket
            // built under one lens is reused under another - and the Throughput lens
            // draws the same roads in a different colour and weight (and the plain
            // canvas draws none of this at all). Without the overlay in the key the
            // recoloured network simply never appeared: the colours were changed in
            // the emitter and the cache kept handing back the old vertices.
            h = mix(h, static_cast<std::uint64_t>(state.overlay) + 1ull);
            h = mix(h, static_cast<std::uint64_t>(state.lp_network_view) + 0x1732ull); // BL-1732
            // BL-1657: a bucket built with the vector rule is not one built without it.
            h = mix(h, border_gpu ? 0xB0D3ull : 0x0ull);
            for (int rr = r - 2; rr <= r + 2; ++rr)
                h = mix(h, (rr < 0 || rr >= gh)
                               ? 0xEDull
                               : s_seg[static_cast<std::size_t>(rr - hr_lo) * n_blocks + b]);
            for (int cc = c0; cc < c1; ++cc)
            {
                const std::size_t ci = static_cast<std::size_t>(r) * gw + cc;
                std::uint64_t own = 0x0Bull;
                if (tile_flags[ci] & 16u)
                    own ^= fbits(anchor_share(raster[ci])) << 16;
                // The Logistics lens's road colour is per tile and moves with the
                // routed flow, not with the geometry: it is part of the bucket too.
                own = mix(own, lens_road_colour(cc, r));
                // A lane tile's port ends (Ben, 2026-10-26) move when a port stands or goes.
                own = mix(own, static_cast<std::uint64_t>(port_sides_rc(cc, r)) + 0x51ull);
                // BL-1730: under the lens the strokes are the snapshot's route pieces, which
                // move when a road is built or re-planned - the tile's pieces are its identity.
                if (lens_src != nullptr && ci < lens_src->route_first.size())
                {
                    const int pf = lens_src->route_first[ci], pn = lens_src->route_count[ci];
                    own = mix(own, static_cast<std::uint64_t>(pn) + 0x7A0ull);
                    for (int j = 0; j < pn && pf >= 0; ++j)
                    {
                        const std::size_t pi = static_cast<std::size_t>(pf + j);
                        if (pi >= lens_src->route_pieces.size()) break;
                        const ui::ground::route_piece& pc = lens_src->route_pieces[pi];
                        own = mix(own, fbits(pc.x[6]) ^ (fbits(pc.y[6]) << 1) ^ pc.tier ^ (pc.tier_b << 8));
                    }
                }
                h = mix(h, own);
            }

            // This block's strokes, drawn into @p out with view origin @p vo at
            // copy @p k: the build (scratch list, origin 0, copy 0), and the
            // direct path for a bucket too large to re-base.
            const auto draw_block = [&](ImDrawList* out, ImVec2 vo, int k,
                                        std::vector<structure_hit_zone>& zones,
                                        std::vector<tile_ofs>* ofs) {
                for (int cc = c0; cc <= c1; ++cc)
                {
                    if (ofs)
                        ofs->push_back({ static_cast<std::uint32_t>(out->VtxBuffer.Size),
                                         static_cast<std::uint32_t>(out->IdxBuffer.Size) });
                    if (cc == c1)
                        break;
                    const std::size_t ci = static_cast<std::size_t>(r) * gw + cc;
                    if (raster[ci] == null_entity
                        || !survey_tile_visible(body.survey, gw, gh, cc, r))
                        continue; // the mask owns it: no route or rule
                    const tile_component* t = tile_rc(cc, r);
                    if (!t)
                        continue;
                    ImVec2 tc = to_scr(vo, hex_local_centre(cc, r, hex_size));
                    tc.x += static_cast<float>(k) * period_px;
                    emit_routes(out, cc, r, *t, tc.x, tc.y, vo, k,
                                /*on_bake=*/true, vision_rc(cc, r), zones);
                    if (tile_flags[ci] & 16u)
                        if (const float as = anchor_share(raster[ci]); as >= 0.0f)
                            emit_anchor(out, as, tc.x, tc.y);
                }
            };

            static_bucket& bk = s_buckets[static_cast<std::size_t>(r) * n_blocks + b];
            if (!bk.built || bk.hash != h)
            {
                // Build: this block's strokes at the view origin, copy 0.
                sc._ResetForNewFrame();
                sc.Flags        = dl->Flags;
                sc._FringeScale = dl->_FringeScale;
                sc.PushClipRectFullScreen();
                sc.PushTextureID(dl->_CmdHeader.TextureId);
                build_zones.clear();
                bk.t0 = static_cast<std::uint32_t>(s_tofs.size());
                draw_block(&sc, { 0.0f, 0.0f }, 0, build_zones, &s_tofs);
                // Re-basing needs one draw command whose indices start at 0 —
                // under 64k vertices with 16-bit indices. A 16-column bucket is
                // a few thousand at most; were one ever larger it is drawn
                // directly each frame instead (bk.direct), never dropped.
                bk.direct = sc.VtxBuffer.Size >= 65536 || sc.CmdBuffer.Size > 1;
                bk.v0 = static_cast<std::uint32_t>(s_vtx.size());
                bk.i0 = static_cast<std::uint32_t>(s_idx.size());
                bk.z0 = static_cast<std::uint32_t>(s_zones.size());
                bk.vn = bk.direct ? 0u : static_cast<std::uint32_t>(sc.VtxBuffer.Size);
                bk.in = bk.direct ? 0u : static_cast<std::uint32_t>(sc.IdxBuffer.Size);
                bk.zn = bk.direct ? 0u : static_cast<std::uint32_t>(build_zones.size());
                if (!bk.direct)
                {
                    s_vtx.insert(s_vtx.end(), sc.VtxBuffer.Data, sc.VtxBuffer.Data + sc.VtxBuffer.Size);
                    s_idx.insert(s_idx.end(), sc.IdxBuffer.Data, sc.IdxBuffer.Data + sc.IdxBuffer.Size);
                    s_zones.insert(s_zones.end(), build_zones.begin(), build_zones.end());
                }
                if (pm.on)
                    ++pm.static_builds;
                bk.hash  = h;
                bk.built = true;
            }

            // Re-emit at each visible copy, with the pan.
            for (int k = kb_lo; k <= kb_hi; ++k)
            {
                if (bk.direct)
                {
                    draw_block(dl, view_origin, k, state.structure_hit_zones, nullptr);
                    continue;
                }
                const ImVec2 off = { view_origin.x + static_cast<float>(k) * period_px,
                                     view_origin.y };
                // The tiles of this copy whose centres are on screen — the
                // tile loop's own cull, solved for the column range.
                const float sx0  = to_screen(hex_local_centre(0, r, hex_size)).x
                                 + static_cast<float>(k) * period_px;
                const float step = col_step * zoom;
                const int   ca   = std::max(c0, static_cast<int>(std::ceil((visible_left  - sx0) / step)));
                const int   cb   = std::min(c1 - 1, static_cast<int>(std::floor((visible_right - sx0) / step)));
                const tile_ofs* to = s_tofs.data() + bk.t0;
                const std::uint32_t va = (ca <= cb) ? to[ca - c0].v     : 0u;
                const std::uint32_t vb = (ca <= cb) ? to[cb - c0 + 1].v : 0u;
                const std::uint32_t ia = (ca <= cb) ? to[ca - c0].i     : 0u;
                const std::uint32_t ib = (ca <= cb) ? to[cb - c0 + 1].i : 0u;
                if (vb > va && ib > ia)
                {
                    const int nv = static_cast<int>(vb - va), ni = static_cast<int>(ib - ia);
                    dl->PrimReserve(ni, nv);
                    const unsigned int base = dl->_VtxCurrentIdx; // after a possible new VtxOffset
                    ImDrawVert*       vw = dl->_VtxWritePtr;
                    const ImDrawVert* vs = s_vtx.data() + bk.v0 + va;
                    for (int i = 0; i < nv; ++i)
                    {
                        vw[i]        = vs[i];
                        vw[i].pos.x += off.x;
                        vw[i].pos.y += off.y;
                    }
                    // A tile's indices name only its own vertices, so a run of
                    // whole tiles re-bases by its first vertex.
                    ImDrawIdx*       iw = dl->_IdxWritePtr;
                    const ImDrawIdx* is = s_idx.data() + bk.i0 + ia;
                    for (int i = 0; i < ni; ++i)
                        iw[i] = static_cast<ImDrawIdx>(base + (is[i] - va));
                    dl->_VtxWritePtr   += nv;
                    dl->_IdxWritePtr   += ni;
                    dl->_VtxCurrentIdx += static_cast<unsigned int>(nv);
                }
                for (std::uint32_t z = 0; z < bk.zn; ++z)
                {
                    structure_hit_zone sz = s_zones[bk.z0 + z];
                    sz.a.x += off.x; sz.a.y += off.y;
                    sz.b.x += off.x; sz.b.y += off.y;
                    state.structure_hit_zones.push_back(sz);
                }
            }
        }
        pm.mark(canvas_pass_meter::stat, dl);
    }

    // Unit counters, standing and marching, are collected where they are resolved and
    // drawn after the capital star, so the star sits UNDER them (Ben, 2026-11-09:
    // "render the capital icon below units"). Their hit zones are pushed in place.
    struct deferred_counter
    {
        ImVec2 pos; float r; ImU32 fill; int count; float hp, ready; bool bars, hovered;
    };
    std::vector<deferred_counter> unit_counters_drawn;
    // BL-1750: the battle marks, drawn after the tile pass (see the tile loop's battle mark).
    struct deferred_battle_mark
    {
        ImVec2 pos; float r; ImU32 col; const active_battle* b; bool mine;
    };
    std::vector<deferred_battle_mark> battle_marks_drawn;

    // The two provinces the outline can light (BL-511): selected and hovered.
    const province* sel_prov = state.selected_province != 0
                             ? w.provinces.find(state.selected_province) : nullptr;
    const province* hov_prov = state.hovered_province != 0
                             ? w.provinces.find(state.hovered_province) : nullptr;
    // Zoomed out a press selects the nation (Ben, 2026-11-20), so the hover lights
    // the whole hovered nation in place of the province, with no lens, as the
    // province hover does.
    const bool far_hover = map_w >= 0.5f && state.overlay == overlay_mode::none
                        && state.hovered_far_nation != null_entity;
    for (int t_row = row_lo; t_row <= row_hi; ++t_row)
    for (int t_col = 0; t_col < gw; ++t_col)
    {
        // col_live is every column with a copy on screen, widened: a column
        // outside it cannot pass the wrap-window cull below, so skip it first.
        if (!col_live[static_cast<std::size_t>(t_col)])
            continue;
        const entity_id id = raster[static_cast<std::size_t>(t_row) * gw + t_col];
        if (id == null_entity)
            continue;
        // The raster is row-major on the grid, so (t_col, t_row) IS the tile's
        // grid position: the cull below needs no tile record.
        const ImVec2 lc   = hex_local_centre(t_col, t_row, hex_size);
        const ImVec2 sc   = to_screen(lc);

        // Column cull: the horizontal wrap-window (computed once here, reused by
        // the draw below). No wrap copy of this tile lands inside the canvas —
        // skip before the built/owner/lens work, which is the expensive part.
        const int k_min = (period_px > 0.0f)
            ? static_cast<int>(std::ceil((visible_left  - sc.x) / period_px)) : 0;
        const int k_max = (period_px > 0.0f)
            ? static_cast<int>(std::floor((visible_right - sc.x) / period_px)) : 0;
        if (k_min > k_max)
            continue;
        // The tile record, fetched only when a pass on this tile asks for it: on
        // the baked ground under no lens nothing in the loop does (the static
        // strokes are cached), and the lookup was the loop's largest cost.
        const tile_component* tile_p = nullptr;
        const auto tile_of = [&]() -> const tile_component& {
            if (!tile_p)
                tile_p = tile_rc(t_col, t_row);
            return *tile_p;
        };

        // Does this tile carry a building, and who owns it? Resolved once here so the
        // marker pass below reuses the one lookup. It no longer feeds the FILL — since
        // BL-596 a built tile fills as terrain like any other.
        const uint8_t tflags    = tile_flags[static_cast<std::size_t>(t_row) * gw + t_col];
        const bool   built      = (tflags & 1u) != 0;
        const auto   corp_it    = (tflags & 2u) ? tile_to_corp.find(id) : tile_to_corp.end();
        const bool   has_owner  = corp_it != tile_to_corp.end();
        // (BL-1241: the marker's owner colour and type identity retired with the
        // marker — the structure is baked into the ground, keyed by the bake.)

        // Fill starts as the tile's terrain colour, on EVERY tile (BL-596 retired the
        // built tile's owner plate). Lens tints then composite over it — a lens is a
        // mode the player chose, so suppressing it where the player's own assets sit
        // would blind it where it matters most.
        //
        // Under the Faction lens a tile owned by a nation is tinted that nation's
        // identity colour. The tint is a direct replacement (no blend); unclaimed
        // tiles — absent from tile_to_nation, e.g. ocean — keep their terrain hue so
        // the political map still reads as terrain underneath.
        // Fill comes from the province shade cache (BL-511), computed one pass
        // ahead so a tile's neighbours' colours are in hand for the blend. The
        // three scalars the rest of the loop still needs are recomputed here:
        // they are map lookups, not the colour derivation.
        const bool is_player_tile = has_owner && (corp_it->second == player_owner
                                                  || corp_it->second == w.player_entity);
        const bool selected       = is_selected_ground(id);
        const bool surveyed = survey_tile_visible(body.survey, gw, gh, t_col, t_row);
        const bool revealed = surveyed || god_view_lift;
        const float vision  = vision_rc(t_col, t_row);

        const std::size_t shade_idx = static_cast<std::size_t>(t_row) * gw + t_col;
        const tile_shade& shade     = shade_cache[shade_idx];
        const ImU32       fill      = shade.fill;
        // The province, looked up only when a pass asks (the bake skips it).
        uint32_t prov_id_v     = shade.province;
        bool     prov_id_known = shade.province_known;
        const auto prov_id_of  = [&]() -> uint32_t {
            if (!prov_id_known)
            {
                prov_id_v     = w.provinces.province_of(id);
                prov_id_known = true;
            }
            return prov_id_v;
        };

        // BL-732: this tile's ground is carried by the baked texture drawn
        // before the loop — skip the per-tile fill and texture emit (the
        // no-grid rule), and re-express the washes compute_tile_fill folded
        // into the fill as translucent overlays instead. A survey-masked tile
        // keeps the old path (the lock fill is knowledge, not terrain), which
        // also keeps the god-view tell byte-identical.
        const bool on_bake = ground_on && surveyed;

        // Corner colours for the blend. Each hex corner is shared with two of the
        // six neighbours (k_corner_sides); a corner takes the MEAN of this tile's
        // fill and those of its corner-sharing neighbours that are in the SAME
        // province AND themselves blending. An out-of-province neighbour
        // contributes nothing, so the province boundary keeps its colour step
        // while every seam inside the province vanishes — which is the whole
        // effect. A tile that does not blend (built, masked, or under a lens whose
        // field is categorical or sparse — see PLANETARY.md's reduction table)
        // renders exactly as it did before this item.
        ImU32 corner_col[6] = { fill, fill, fill, fill, fill, fill };
        if (shade.blend && !on_bake) // on the bake the fill is not drawn at all
        {
            for (int v = 0; v < 6; ++v)
            {
                ImU32 acc[3] = { fill, 0u, 0u };
                int   n      = 1;
                for (int s = 0; s < 2; ++s)
                {
                    const int side = k_corner_sides[v][s];
                    const auto nc  = hex_neighbors::neighbour(t_col, t_row, side);
                    const int  ncol = ((nc.gx % gw) + gw) % gw; // cylinder wrap
                    const int  nrow = nc.gy;
                    if (nrow < row_cache_lo || nrow > row_cache_hi)
                        continue;
                    const tile_shade& ns =
                        shade_cache[static_cast<std::size_t>(nrow) * gw + ncol];
                    // BL-514 (Ben, 2026-08-22): the blend CROSSES province
                    // borders. The province-match term that used to stand here
                    // is deliberately gone — land is one continuous field now,
                    // and a province edge is drawn only as the selection outline.
                    // `ns.blend` still carries the two exclusions that remain:
                    // ocean never sets it (it needs province != 0) and built
                    // tiles never set it, so installations and coastline stay
                    // crisp exactly as before.
                    if (!ns.blend || prov_id_of() == 0)
                        continue;
                    acc[n++] = ns.fill;
                }
                // BL-597: the corner does not take the flat mean any more — it
                // travels from the tile's OWN fill toward that mean by
                // k_land_blend_strength. At 1.0 lerp_colour returns the mean
                // unchanged (u = 0, and an 8-bit channel round-trips a float
                // multiply by 1.0 exactly), so the constant's top of range is the
                // pre-BL-597 render byte for byte — the guard the item names.
                corner_col[v] = lerp_colour(fill, mean_colour(acc, n),
                                            k_land_blend_strength);
            }
        }


        pm.mark(canvas_pass_meter::tile_misc, dl);
        // The lens wash (BL-1250), derived once per tile, not once per wrap copy.
        ImU32 lens_wc      = 0u;
        bool  lens_wc_done = false;
        // Wrap copies inside the canvas: k_min/k_max were computed at the top of
        // the loop body (BL-268), where they double as the column cull.
        for (int k = k_min; k <= k_max; ++k)
        {
            const float cx = sc.x + static_cast<float>(k) * period_px;
            const float cy = sc.y;

            // The vertices are still needed below — hover and selection outline this
            // hex, and those read as hexes at any zoom. Computing them is arithmetic;
            // it is EMITTING them as a filled 6-gon that costs.
            ImVec2 verts[6];
            hex_verts_fast(verts, cx, cy, draw_r);

            // A BLENDING tile is drawn at the FULL circumradius, not at draw_r.
            // draw_r is `hex_size * zoom - 1`, and that 1 px is the whole reason a
            // hex grid reads as a grid — the background showing through as a
            // border. Softening the province means giving that gap up INSIDE the
            // province: adjacent blended hexes share their edges exactly, the
            // corner colours already agree there, and the seam stops existing.
            // Every non-blending tile keeps draw_r and its 1 px border, so a built
            // installation and a categorical lens block stay crisp.
            ImVec2 blend_verts[6];
            if (shade.blend)
                hex_verts_fast(blend_verts, cx, cy, draw_r + 1.0f);

            // Coarse fill below the LOD threshold (BL-269): a rect instead of a
            // 6-gon, ~4 vertices against ~10 and no AA fringe.
            //
            // SIZED TO THE GRID STEP, not to the hex radius. Rows step by
            // 1.5 * hex_size while a hex is 2 * hex_size tall — consecutive rows
            // OVERLAP. A rect built from the radius is shorter than the row pitch and
            // the terrain renders as horizontal stripes, which is exactly what the
            // first attempt did. Because odd rows are offset by half a column, rects
            // of (col_step x row_step) brick-lay and tile the plane exactly.
            //
            // `hex_size * zoom` is recovered as `draw_r + 1` (draw_r is that minus the
            // 1 px border shrink), and the same 1 px is taken back off each axis so the
            // background still shows through as the grid texture the hexes give.
            if (on_bake)
            {
                // The baked ground already carries terrain, relief and grain.
                // What the fill path also carried — the construction-
                // suitability washes and the vision fog (the player-identity
                // wash is retired, BL-1416) — draws
                // as translucent full-radius washes over the bake, at the
                // same strengths compute_tile_fill blends them in at.
                //
                // Collected, not drawn here: they emit into the wash channel
                // once the loop is done (emit_ground). At the coarse fill they
                // are the grid-step rect (the fill LOD), and the FOG — the one
                // wash on nearly every tile — joins equal neighbours in a row
                // into one rect: a few hundred quads for the whole body where
                // it was 15k anti-aliased hexes (PLANETARY.md § Draw-loop cost
                // model, the 60 fps budget).
                const float step = draw_r + 1.0f; // hex_size * zoom
                const float whw  = kSqrt3 * step * 0.5f;
                const float whh  = 0.75f  * step;
                const auto wash = [&](ImU32 c) {
                    if (coarse_fill)
                        washes.push_back({ {}, 0.0f, { cx - whw, cy - whh },
                                           { cx + whw, cy + whh }, c, false });
                    else
                        washes.push_back({ { cx, cy }, step, {}, {}, c, true });
                };
                // The lens's answer (BL-1250): a wash of its own list, joined
                // along a row at the coarse fill exactly as the fog is (a
                // catchment or a plate is long runs of one colour).
                if (state.overlay != overlay_mode::none)
                {
                    resource_type on_tile[ui_state::k_lens_resource_cap];
                    const int n_res = (state.overlay == overlay_mode::resource && !coarse_fill)
                        ? lens_resources_on_tile(prospect, state, tile_of(), on_tile) : 0;
                    if (n_res >= 2)
                    {
                        // A split tile: equal wedges, each at the wash strength.
                        ground_wedges wg{ { cx, cy }, step, {}, n_res };
                        for (int q = 0; q < n_res; ++q)
                            wg.cols[q] = with_alpha(presentation_of(on_tile[q]).colour,
                                                    k_lens_wash_categorical);
                        lens_wedges.push_back(wg);
                    }
                    else if (const ImU32 lc = lens_wc_done
                                 ? lens_wc
                                 : (lens_wc_done = true,
                                    lens_wc = lens_wash_of(id, tile_of()));
                             (lc & IM_COL32_A_MASK) != 0u)
                    {
                        if (lens_gpu)
                            lens_table[static_cast<std::size_t>(t_row) * gw + t_col] = lc;
                        else
                        {
                        // The run is per wrap COPY: with two copies on screen the
                        // list's back is the other copy's rect, never a neighbour.
                        int& run = lens_run[static_cast<unsigned>(k) & 3u];
                        ground_wash* last = (run >= 0 && run < static_cast<int>(lens_washes.size()))
                                                ? &lens_washes[static_cast<std::size_t>(run)] : nullptr;
                        if (coarse_fill && last && !last->hex && last->col == lc
                            && last->p0.y == cy - whh
                            && std::fabs(last->p1.x - (cx - whw)) < 0.01f)
                            last->p1.x = cx + whw;
                        else if (coarse_fill)
                        {
                            run = static_cast<int>(lens_washes.size());
                            lens_washes.push_back({ {}, 0.0f, { cx - whw, cy - whh },
                                                    { cx + whw, cy + whh }, lc, false });
                        }
                        else
                            lens_washes.push_back({ { cx, cy }, step, {}, {}, lc, true });
                        }
                    }
                }
                // The close-zoom seam: sides 0-2 (E, NE, NW) of every tile on
                // the bake — each shared edge is exactly one tile's side in that
                // set and the other's side + 3, so every edge draws once.
                if (seam_on)
                {
                    ImVec2 sv[6];
                    hex_verts_fast(sv, cx, cy, step);
                    for (int side = 0; side < 3; ++side)
                    {
                        const auto nc = hex_neighbors::neighbour(t_col, t_row, side);
                        if (nc.gy < 0 || nc.gy >= gh)
                            continue; // off the pole: no neighbour, no seam
                        seam_segs.push_back(sv[k_side_verts[side][0]]);
                        seam_segs.push_back(sv[k_side_verts[side][1]]);
                    }
                }
                // The player-identity wash RETIRED here (Ben, 2026-10-24): the default
                // view marks none of the player's own buildings, and under a lens the
                // fill path never washed them either (the outline carries ownership).
                if (suitability_active && !selected)
                {
                    const bool placeable = suitability_placeable(
                        w, id, tile_of(), suitability_btype, suitability_target);
                    if (!placeable)
                        wash(IM_COL32(0, 0, 0, 90)); // 0.35
                    else if (suitability_affine_kind)
                    {
                        bool any_dep = false;
                        const resource_type best =
                            placement_rules::richest_extractable(tile_of(), any_dep);
                        if (any_dep && best == suitability_target)
                            wash(IM_COL32(100, 200, 100, 61)); // 0.24
                    }
                }
                // The placement lens (Ben, 2026-10-25): compute_tile_fill's
                // strengths as alpha washes over the bake.
                // The selected tile keeps it (Ben, 2026-10-26), under the mark.
                if (site_active)
                {
                    const std::uint8_t sc = site_class(t_col, t_row);
                    if (selected)
                        state.site_finder.selected_wash = sc;
                    wash(sc == 0 ? with_alpha(palette::site_dim, 0.45f)
                         : sc == 1 ? with_alpha(palette::site_valid, 0.30f)
                                   : with_alpha(palette::site_no_logistics, 0.40f));
                }
                // BL-1610: the second step of the survey mask — mapped ground the
                // player has not prospected (prospect_view.hpp), under its wash.
                if (!prospect.all && !prospect.readable(t_col, t_row))
                {
                    wash(with_alpha(palette::unprospected, palette::unprospected_alpha));
                    ++state.prospect_drawn.washed;
                }
                if (vision < 1.0f)
                {
                    // fog_dim's wash (lerp toward (8,10,16) by k_fog_strength*(1-vision)),
                    // as an alpha overlay over the baked ground.
                    const int fa = static_cast<int>(std::lround(255.0f * k_fog_strength * (1.0f - vision)));
                    if (fa > 0)
                    {
                        const ImU32 fc = IM_COL32(8, 10, 16, fa);
                        // Join the previous rect when it is this row's left
                        // neighbour in the same copy, in the same colour, and
                        // nothing was washed between them (so order holds).
                        ground_wash* last = washes.empty() ? nullptr : &washes.back();
                        if (coarse_fill && last && !last->hex && last->col == fc
                            && last->p0.y == cy - whh
                            && std::fabs(last->p1.x - (cx - whw)) < 0.01f)
                            last->p1.x = cx + whw;
                        else
                            wash(fc);
                    }
                }
            }
            else if (coarse_fill)
            {
                const float step = draw_r + 1.0f; // hex_size * zoom
                const float hw   = kSqrt3 * step * 0.5f - 0.5f;
                const float hh   = 1.5f   * step * 0.5f - 0.5f;
                dl->AddRectFilled({ cx - hw, cy - hh }, { cx + hw, cy + hh }, fill);
            }
            else if (shade.blend)
                prim_blended_hex(dl, blend_verts, { cx, cy }, fill, corner_col);
            else
                dl->AddConvexPolyFilled(verts, 6, fill);
            // BL-1610: the off-bake path's half of the second survey step — the
            // same wash over a mapped, unprospected tile's fill (the bake's is in
            // its wash list above). Unmapped ground keeps its locked fill alone.
            if (!on_bake && surveyed && !prospect.all && !prospect.readable(t_col, t_row))
            {
                const ImU32 uw = with_alpha(palette::unprospected, palette::unprospected_alpha);
                ++state.prospect_drawn.washed;
                if (coarse_fill)
                {
                    const float step = draw_r + 1.0f;
                    const float hw   = kSqrt3 * step * 0.5f - 0.5f;
                    const float hh   = 1.5f   * step * 0.5f - 0.5f;
                    dl->AddRectFilled({ cx - hw, cy - hh }, { cx + hw, cy + hh }, uw);
                }
                else
                    dl->AddConvexPolyFilled(verts, 6, uw);
            }

            // Resource lens split (Ben, 2026-10-04): a surveyed tile carrying two or
            // more toggled resources is cut into equal pie wedges from the centre,
            // one per resource in toggle order. Below the coarse LOD the hex is a
            // few pixels across and the rect keeps the first resource's colour.
            // (On the bake the wedges are washes, collected above.)
            if (state.overlay == overlay_mode::resource && surveyed && !coarse_fill && !on_bake)
            {
                resource_type on_tile[ui_state::k_lens_resource_cap];
                const int n = lens_resources_on_tile(prospect, state, tile_of(), on_tile);
                if (n >= 2)
                {
                    ImU32 cols[ui_state::k_lens_resource_cap];
                    for (int q = 0; q < n; ++q)
                        cols[q] = presentation_of(on_tile[q]).colour | IM_COL32_A_MASK;
                    draw_lens_wedges(dl, { cx, cy }, shade.blend ? draw_r + 1.0f : draw_r, cols, n);
                }
            }

            // Terrain texture (BL-520). Immediately after the fill and BEFORE the
            // province edge stroke, so the stroke stays the topmost ground mark
            // and a province border is never broken up by a canopy tick.
            //
            // Gated on `revealed`: a cover pattern IS terrain information, and
            // drawing it through the survey mask would leak the shape of ground
            // the player has not paid to survey (DISCOVERY.md's geographic fog).
            // BL-596 dropped the `!built` gate. It said a built hex is not ground —
            // true while the plate stood, false now that the hex under a building is
            // ordinary terrain. Ben's ruling is that terrain, texture and the live
            // lens wash all keep showing under the glyph.
            // Never drawn under `coarse_fill`, which is implied: coarse_fill needs
            // draw_r <= 7 and texture_strength is 0 below draw_r 14.
            if (revealed && texture_strength > 0.0f && !on_bake)
                draw_tile_texture(dl, { cx, cy }, draw_r, t_col, t_row,
                                  tile_of().substrate, tile_of().cover, tile_of().cover_density,
                                  fill, texture_strength);

            pm.mark(canvas_pass_meter::fill, dl);
            // Province edge: NOT DRAWN. BL-511 stroked every side facing a
            // different province at alpha 105, and NR-417 called that alpha the
            // one dial to move. Ben moved it to zero (BL-514, 2026-08-22):
            // "blur should cross province borders". Since the fill now blends
            // across the boundary as well, a stroke here would be the only thing
            // left asserting a cell — drawing it at any alpha would defeat the
            // change rather than soften it, so the pass is gone rather than
            // dialled down. The crisp affordance is unchanged and still on
            // demand: the hover/selection outline below.

            // Masked region: locked fill only — no borders, markers, selection, or
            // hit-testing for this copy. This single gate also *is* the rival-marker
            // visibility rule (BL-068): a marker — yours or a rival's — shows iff its
            // tile sits in a survey-revealed region, so no separate per-owner gate is
            // needed on the marker pass below. The competitor information asymmetry
            // lives at read time in the hover card and selection panel, not here.
            if (!revealed)
                continue;

            // BL-1406: the owner multi-select rim (BL-1240) retired with its lenses.

            // Resource lens deposit outline (Ben, 2026-10-04: "push up the contrast").
            // Pale identities (silica, sand, rare earth) sit close to the white wash, so
            // every deposit blob is ringed with a DARK stroke on each side facing ground
            // that carries no toggled good. Colour-independent, and it draws the
            // deposit's SHAPE, which is the lens.
            if (state.overlay == overlay_mode::resource && surveyed && !coarse_fill && raster_ok)
            {
                resource_type tmp[ui_state::k_lens_resource_cap];
                if (lens_resources_on_tile(prospect, state, tile_of(), tmp) > 0)
                {
                    const ImVec2* ev = shade.blend ? blend_verts : verts;
                    const float   lw = std::max(1.5f, draw_r * 0.16f);
                    for (int side = 0; side < 6; ++side)
                    {
                        const auto nc = hex_neighbors::neighbour(t_col, t_row, side);
                        bool nb_on = false;
                        if (nc.gy >= 0 && nc.gy < gh)
                        {
                            const int ncol = ((nc.gx % gw) + gw) % gw; // cylinder wrap
                            const entity_id nid =
                                raster[static_cast<std::size_t>(nc.gy) * gw + ncol];
                            if (nid != null_entity)
                            {
                                const auto nit = w.tiles.find(nid);
                                nb_on = nit != w.tiles.end()
                                     && lens_resources_on_tile(prospect, state, nit->second, tmp) > 0;
                            }
                        }
                        if (!nb_on)
                            dl->AddLine(ev[k_side_verts[side][0]], ev[k_side_verts[side][1]],
                                        IM_COL32(28, 30, 36, 230), lw);
                    }
                }
            }


            // BL-603: the hovered STRUCTURE lights whole. Ben, 2026-08-24 — "the
            // entire market gets highlighted on mouse over". One frame behind, as
            // the province outline already is (see where it is written, below the
            // loop): the loop cannot know the answer before it has drawn the tile
            // that produces it.
            //
            // A wash rather than an outline, deliberately. Outlining a catchment
            // means walking its boundary every frame to find which edges face out;
            // a wash is per tile and costs one test, and it is the truer read
            // anyway — the claim is "all of THIS is one thing", which is an area
            // statement, not an edge one.
            if (state.hovered_structure != null_entity)
            {
                entity_id      tile_struct = null_entity;
                structure_kind sk          = structure_kind::none;
                if (memo_markets)
                {
                    // lens_structure_of_tile's Market/Scarcity case, on the memo.
                    tile_struct = market_of(id, tile_of());
                    sk = (tile_struct != null_entity) ? structure_kind::market
                                                      : structure_kind::none;
                }
                else
                    sk = lens_structure_of_tile(w, state, id, tile_to_corp, &tile_struct,
                                                plates, gw);
                // A deposit lights by MEMBERSHIP: a split tile resolves to one wedge,
                // but it belongs to every toggled deposit it carries.
                const bool member =
                    (state.hovered_structure_kind == structure_kind::deposit)
                        ? [&] {
                              const std::size_t ri =
                                  static_cast<std::size_t>(state.hovered_structure - 1u);
                              return ri < std::size(tile_of().resource_deposit)
                                  && tile_of().resource_deposit[ri] > 0.0f
                                  && prospect.readable(t_col, t_row); // BL-1610
                          }()
                        : (sk == state.hovered_structure_kind
                           && tile_struct == state.hovered_structure);
                if (member)
                {
                    constexpr ImU32 lit = IM_COL32(255, 255, 255, 34);
                    if (on_bake)
                    {
                        // Over the bake it is a wash like the lens's own (BL-1250):
                        // full radius, in the wash channel, so a lit catchment does
                        // not draw a 1 px grid of unlit gaps across the ground.
                        const float step = draw_r + 1.0f;
                        if (coarse_fill)
                            washes.push_back({ {}, 0.0f,
                                               { cx - kSqrt3 * step * 0.5f, cy - 0.75f * step },
                                               { cx + kSqrt3 * step * 0.5f, cy + 0.75f * step },
                                               lit, false });
                        else
                            washes.push_back({ { cx, cy }, step, {}, {}, lit, true });
                    }
                    else if (coarse_fill)
                    {
                        const float step = draw_r + 1.0f;
                        const float hw   = kSqrt3 * step * 0.5f - 0.5f;
                        const float hh   = 1.5f   * step * 0.5f - 0.5f;
                        dl->AddRectFilled({ cx - hw, cy - hh }, { cx + hw, cy + hh }, lit);
                    }
                    else
                    {
                        dl->AddConvexPolyFilled(verts, 6, lit);
                    }
                }
            }

            pm.mark(canvas_pass_meter::lens_marks, dl);
            // The road and lane network and the border rule (emit_routes above).
            // From the static cache when it is on, drawn before this loop.
            if (!static_cache_on)
                emit_routes(dl, t_col, t_row, tile_of(), cx, cy, view_origin, k, on_bake, vision,
                            state.structure_hit_zones);

            // Persistent player footprint: outline the player's own tiles under
            // EVERY lens, so "these are mine" never
            // disappears when a lens is picked. Under the Corporation lens the fill
            // is already the player colour, so the bright selection accent keeps the
            // edge visible; elsewhere the player identity colour reads as ownership
            // against terrain and value fills. Rival tiles carry no ring.
            //
            // NOT ON THE DEFAULT VIEW (Ben, 2026-10-24): with no lens the player's own
            // buildings are drawn and nothing more - no ring, no wash. A lens the player
            // picked keeps the outline.
            if (is_player_tile && state.overlay != overlay_mode::none)
            {
                const ImU32 ring = corp_identity(w.player_entity);
                dl->AddPolyline(verts, 6, ring, ImDrawFlags_Closed, 2.0f);
            }

            pm.mark(canvas_pass_meter::player_ring, dl);
            if (built)
            {
                // BL-1241 (structures baked): NO building mark draws here. What
                // stands on the tile is a structure baked into the ground art —
                // a cluster of up to three, one per stack (RENDERING.md
                // § Installations; ui/structure_stamps.cpp). The silhouette
                // glyph, the crane, the stacked-tile ring, the corp emblem tag and
                // the "+N" badge all retired from this canvas with it; the count
                // and each stack's state are the Selection element's, ownership
                // the hover card's and the owner lenses'.
                //
                // The HIT ZONE stays exactly as it was: the hex, not the stamp,
                // is what a press lands on (SELECTION.md § Multi-building tiles).
                // `mr` is the legacy marker radius, kept solely as its scale.
                const float mr = std::max(2.0f, draw_r * 0.22f);

                // Register hit zone (BL-059). Only the k==0 copy per tile so
                // wrap copies don't produce duplicate zones; the single zone
                // records the canonical screen position for this frame.
                if (k == 0)
                {
                    const auto bld_it = tile_to_bld.find(id);
                    if (bld_it != tile_to_bld.end())
                    {
                        // BL-367: a tile with more than one building does not
                        // assume the whole hex is one installation — the click
                        // lands on the TILE (grouped stack list) instead of
                        // jumping into whichever building sorts lowest-id.
                        const int count = tile_bld_count.count(id) ? tile_bld_count.at(id) : 1;
                        marker_hit_zone hz;
                        hz.id     = (count > 1) ? id : bld_it->second;
                        hz.kind   = marker_hit_zone::kind::building;
                        hz.centre = {cx, cy};
                        hz.radius = mr * 2.0f;
                        state.marker_hit_zones.push_back(hz);
                    }
                }
            }

            // Landforms draw nothing here: the dramatic set (mountain, canyon, crater,
            // rift) bakes its own relief form into the ground, a bridged run as one
            // form (ground_bake.cpp bake_landforms; RENDERING.md § Mountains, rivers and
            // terrain variety). The hover card still names the landform and its cost.

            // The Workforce (Population) lens's per-tile DOT used to be drawn here
            // (BL-135's value mark). It is gone: the lens tints the tile itself now
            // (see compute_tile_fill), so the mark it drew "instead of the building
            // glyph" has nothing left to stand in for. With it go the two
            // suppressions it needed — the stack ring and the landform glyph both
            // draw under this lens exactly as they do under every other one.

            // Throughput lens (BL-606): the anchor ring (anchor_share / emit_anchor
            // above). From the static cache when it is on, drawn before this loop.
            if (!static_cache_on && (tflags & 16u))
                if (const float as = anchor_share(id); as >= 0.0f)
                    emit_anchor(dl, as, cx, cy);

            // Supply lens: draw a convoy glyph on every tile when the active body
            // has a player convoy passing through it. supply_active is false when
            // no player convoy touches this body.
            if (supply_active)
            {
                constexpr ImU32 supply_col = IM_COL32(80, 200, 255, 200);
                const float gr = std::max(2.0f, draw_r * 0.28f);
                const int u0 = dl->VtxBuffer.Size;
                icons::convoy(dl, {cx, cy}, gr, supply_col);
                upright({cx, cy}, u0);
            }

            // BATTLE MARKER (BL-469). Drawn on the battle's DEFENDED TILE, its
            // `ground_tile` (BL-1443, tile contact orders: a battle is fought over
            // the tile the defender stands on — MILITARY.md § Battles — so the
            // province-anchor placement the old envelope wanted is overturned).
            //
            // It is an alert rather than a label, which is what earns it a place
            // the deleted unit chevron (BL-294) did not have: a battle is
            // time-limited AND reversible by a decision, so a fight the player
            // never notices is a decision they never got to make.
            //
            // VISIBILITY (BL-068): a rival-vs-rival fight shows the marker — WHERE
            // fighting is happening is public, the way a rival's buildings are —
            // and the card withholds the internals. Tinted by whether it is yours,
            // so the two read apart at a glance.
            //
            // ON THE CONTACT EDGE (Ben, 2026-11-25; SELECTION.md § The battle element): at
            // the midpoint of the edge between the attacking stack's tile and the defended
            // tile, since an attack never sets out and both stacks stand at their centres.
            // Drawn after the tile pass (`battle_marks_drawn`), so the neighbouring hex never
            // paints over its half, and registered for the press that opens the viewer.
            if ((tflags & 8u) && !w.battles.empty() && draw_r >= 6.0f)
            {
                if (const auto bm = battle_mark.find(id); bm != battle_mark.end())
                    for (const active_battle* b : bm->second)
                    {
                        const bool mine = (b->attacker == player_owner
                                        || b->defender == player_owner
                                        || b->attacker == w.player_entity
                                        || b->defender == w.player_entity); // BL-1406
                        ImVec2 at{ cx, cy };
                        entity_id from = null_entity; // the attacking stack's tile
                        for (const std::vector<entity_id>* side : { &b->attacking_units, &b->attacker_units })
                        {
                            for (const entity_id uid : *side)
                                if (const auto uu = w.units.find(uid);
                                    uu != w.units.end() && uu->second.count > 0 && uu->second.position != id)
                                { from = uu->second.position; break; }
                            if (from != null_entity) break;
                        }
                        if (const auto ft = w.tiles.find(from);
                            ft != w.tiles.end() && ft->second.body == state.active_body)
                        {
                            const ImVec2 dl_c = hex_local_centre(t_col, t_row, hex_size);
                            ImVec2 al = hex_local_centre(ft->second.grid_x, ft->second.grid_y, hex_size);
                            const float lp = static_cast<float>(gw) * col_step; // the short way round
                            if (al.x - dl_c.x > lp * 0.5f)      al.x -= lp;
                            else if (dl_c.x - al.x > lp * 0.5f) al.x += lp;
                            at = { cx + (al.x - dl_c.x) * 0.5f * zoom, cy + (al.y - dl_c.y) * 0.5f * zoom };
                        }
                        const ImU32 col = mine ? IM_COL32(255, 120, 90, 235)
                                               : IM_COL32(190, 170, 160, 190);
                        battle_marks_drawn.push_back({ at, std::max(3.0f, draw_r * 0.42f), col, b, mine });
                    }
            }

            // UNIT COUNTERS (BL-1425; MILITARY.md § Land — on the canvas). One
            // counter per (tile, owner): the units of one owner standing on this
            // tile, their count, HP and readiness. Offset BELOW the hex centre so
            // it never sits directly under the battle glyph, which claims the
            // centre when a fight is live here — the two can both be true at once,
            // since a battle needs forces present. Several owners on one tile
            // stand side by side.
            if ((tflags & 4u) && draw_r >= 6.0f && !tile_units.empty() && prov_id_of() != 0)
            {
                {
                    const auto pu_it = tile_units.find(id);
                    if (pu_it != tile_units.end() && !pu_it->second.empty())
                    {
                        const std::vector<unit_marker_summary>& groups = pu_it->second;
                        // BL-1425: a COUNTER per (tile, owner) — 2.2ur wide, 1.5ur
                        // tall — WITHIN the tile (Ben, 2026-10-26: "rectangles within
                        // tiles"): at ur = 0.36 r, centred half a radius below the
                        // hex centre, its lower corners meet the hex's slanted sides
                        // (half-width 0.40 r at 0.77 r down). Several owners on one
                        // tile stand side by side and may then overhang it.
                        //
                        // A FLOOR OF 9 PX (Ben, 2026-10-27: "I'm not seeing the hp /
                        // readiness"): below a hex radius of 25 px the counter would
                        // shrink until its bars were a pixel or two, so at play zoom
                        // it keeps a 20 x 14 px plate — bars and count readable — and
                        // overhangs its hex rather than vanishing.
                        const float ur      = std::max(9.0f, draw_r * 0.36f);
                        const float spacing = ur * 2.45f;
                        const float uy      = cy + draw_r * 0.50f;
                        const float start_x = cx - spacing * (static_cast<float>(groups.size() - 1) * 0.5f);
                        for (std::size_t gi = 0; gi < groups.size(); ++gi)
                        {
                            const unit_marker_summary& grp = groups[gi];
                            const ImVec2 mpos{ start_x + spacing * static_cast<float>(gi), uy };
                            const ImU32  fill = corp_identity(grp.owner);
                            // HP is men over establishment; readiness men-weighted.
                            // The bars are the player's own units', and a rival's once
                            // every unit of it is SEEN (Ben, 2026-11-28; military.md
                            // § The stat grid) — unseen, its internals stay private (BL-068).
                            const float hp = grp.establishment > 0
                                ? static_cast<float>(grp.men) / static_cast<float>(grp.establishment) : 0.0f;
                            const float ready = grp.men > 0
                                ? static_cast<float>(grp.ready_men) / static_cast<float>(grp.men) / 1000.0f : 0.0f;
                            // Hover (Ben, 2026-10-27): the counter the pointer resolves
                            // to — the hover pass's own answer (resolve_marker_hit),
                            // one frame behind as every hover read here is. Under a
                            // lens a marker takes no part in hover (BL-664), and the
                            // hovered entity is then never a unit.
                            const bool hovered = state.overlay == overlay_mode::none
                                              && state.hovered_entity == grp.sample_unit;
                            unit_counters_drawn.push_back({ mpos, ur, fill, grp.count, hp, ready,
                                                            /*bars=*/grp.owner == player_owner || grp.seen, hovered });

                            // Hit zone (BL-031/BL-059/BL-575): the group's LOWEST-id
                            // unit is the click/hover target — same "lowest id wins"
                            // idiom as the building stack above.
                            marker_hit_zone hz;
                            hz.id     = grp.sample_unit;
                            hz.kind   = marker_hit_zone::kind::unit;
                            hz.centre = mpos;
                            hz.radius = ur * 1.3f; // BL-1425: the counter's half-width, and a little over
                            stand_zone(mpos, hz.stands, hz.shift);
                            state.marker_hit_zones.push_back(hz);
                        }
                    }
                }
            }

            // AIR WINGS (BL-1450): the player's wings based on this tile, one round
            // marker carrying their count. Its press selects a wing; a repeat press
            // walks to the next wing based here, so every wing is reachable from the
            // map. The hit zone carries the wing the press would select.
            if ((tflags & 2u) && draw_r >= 6.0f && !tile_wings.empty())
            {
                if (const auto tw = tile_wings.find(id); tw != tile_wings.end() && !tw->second.empty())
                {
                    const std::vector<entity_id>& ws = tw->second;
                    const float  wr   = std::max(8.0f, draw_r * 0.26f);
                    const ImVec2 wpos { cx + draw_r * 0.48f, cy - draw_r * 0.46f };
                    entity_id    next = ws.front();
                    for (std::size_t wi = 0; wi < ws.size(); ++wi)
                        if (ws[wi] == state.selected_entity)
                            next = ws[(wi + 1) % ws.size()];
                    const bool hovered = state.overlay == overlay_mode::none
                                      && std::find(ws.begin(), ws.end(), state.hovered_entity) != ws.end();
                    const bool lit = std::find(ws.begin(), ws.end(), state.selected_entity) != ws.end();
                    const int u0 = dl->VtxBuffer.Size;
                    icons::wing_marker(dl, wpos, wr, corp_identity(player_owner),
                                       static_cast<int>(ws.size()), hovered || lit);
                    upright({cx, cy}, u0);
                    marker_hit_zone hz;
                    hz.id     = next;
                    hz.kind   = marker_hit_zone::kind::unit; // a marker the player aimed at, ahead of the ground
                    hz.centre = wpos;
                    hz.radius = wr * 1.25f;
                    stand_zone({cx, cy}, hz.stands, hz.shift);
                    state.marker_hit_zones.push_back(hz);
                    state.wing.markers.push_back({next, wpos.x, wpos.y, static_cast<int>(ws.size())});
                    ++state.wing.markers_drawn;
                }
            }

            // SHIPS (BL-1534): the ships on this tile, one diamond carrying their count. Its
            // press selects a ship; a repeat press walks to the next ship here.
            if (draw_r >= 6.0f && revealed && !tile_ships.empty())
            {
                if (const auto ts = tile_ships.find(id); ts != tile_ships.end() && !ts->second.empty())
                {
                    const std::vector<entity_id>& ss = ts->second;
                    const float sr = std::max(9.0f, draw_r * 0.42f);
                    const ImVec2 spos{cx, cy};
                    entity_id next  = ss.front();
                    entity_id shown = ss.front();
                    for (std::size_t si = 0; si < ss.size(); ++si)
                        if (ss[si] == state.selected_entity)
                        {
                            next  = ss[(si + 1) % ss.size()];
                            shown = ss[si];
                        }
                    const sea_ship& sh = w.ships.at(shown);
                    const bool hovered = state.overlay == overlay_mode::none
                                      && std::find(ss.begin(), ss.end(), state.hovered_entity) != ss.end();
                    const bool lit = std::find(ss.begin(), ss.end(), state.selected_entity) != ss.end();
                    const int u0 = dl->VtxBuffer.Size;
                    icons::ship_marker(dl, spos, sr, ship_class_of(sh), corp_identity(sh.owner),
                                       static_cast<int>(ss.size()), hovered || lit);
                    upright({cx, cy}, u0);
                    marker_hit_zone hz;
                    hz.id     = next;
                    hz.kind   = marker_hit_zone::kind::unit; // a marker the player aimed at, ahead of the ground
                    hz.centre = spos;
                    hz.radius = sr * 1.1f;
                    stand_zone({cx, cy}, hz.stands, hz.shift);
                    state.marker_hit_zones.push_back(hz);
                    state.ship.markers.push_back({next, spos.x, spos.y, static_cast<int>(ss.size()),
                                                  is_player_side(w, sh.owner)});
                }
            }
            // A CLOSED PORT (BL-1534): the blockade is public, as the port's trade stopping is.
            if (draw_r >= 6.0f && revealed && !w.closed_ports.empty() && w.closed_ports.count(id) != 0)
            {
                const int u0 = dl->VtxBuffer.Size;
                icons::closed_port_mark(dl, {cx - draw_r * 0.46f, cy - draw_r * 0.46f}, std::max(6.0f, draw_r * 0.22f));
                upright({cx, cy}, u0);
                ++state.ship.closed_marks;
            }
            // WHERE A CARGO WAS TAKEN (BL-1534): for the few ticks the Convoys ledger states it.
            if (draw_r >= 6.0f && revealed && !loss_tiles.empty())
                if (const auto lt = loss_tiles.find(id); lt != loss_tiles.end())
                {
                    const int u0 = dl->VtxBuffer.Size;
                    icons::interception_mark(dl, {cx + draw_r * 0.46f, cy + draw_r * 0.40f}, std::max(6.0f, draw_r * 0.22f),
                                             lt->second ? palette::air_refused : palette::selection);
                    upright({cx, cy}, u0);
                    ++state.ship.loss_marks;
                }
            if (id == landing_mark && landing_mark != null_entity)
                for (int s = 0; s < 6; ++s)
                    dl->AddLine(verts[s], verts[(s + 1) % 6], palette::sea_assigned, 3.0f);

            pm.mark(canvas_pass_meter::markers, dl);
            // Selection outline is drawn on every visible copy of the selected
            // tile; hover is deferred to a single nearest copy, resolved below.
            // A hovered Buildings-roster row rings its tile on every copy: the
            // pointer is in the ledger, so there is no nearest copy to prefer.
            const bool row_hovered = (row_hover_tile != null_entity && id == row_hover_tile);
            if (row_hovered)
                state.construction_ui.row_hover_drawn = id;
            if (selected && id == selected_building_tile && selected_building_tile != null_entity)
                state.construction_ui.building_ring_drawn = true;
            draw_hex_highlight(dl, verts,
                resolve_highlight(selected, row_hovered, /*pinned=*/false));

            // BL-1370: A LEGAL CROSSING, OFFERED. While a road row is armed every
            // tile the rules admit a crossing to is outlined in the road ladder's
            // own tone, with a faint wash so the OFFER reads as ground you may
            // press rather than as a selection. The refusal is the absence of this
            // mark: a tile with nowhere left to go simply has no target to press.
            if (!road_arm_targets.empty())
            {
                bool is_target = false;
                for (const road_target& rt : road_arm_targets)
                    if (rt.tile == id) { is_target = true; break; }
                if (is_target)
                {
                    dl->AddConvexPolyFilled(verts, 6, IM_COL32(205, 188, 140, 48));
                    dl->AddPolyline(verts, 6, IM_COL32(225, 205, 150, 255),
                                    ImDrawFlags_Closed, 2.5f);
                    ++state.construction_ui.road_drawn;
                }
            }

            // BL-1797: a nation's ground off the home world, lit in its colour.
            if (light_offworld_territory && revealed)
                if (const auto nit = w.tile_to_nation.find(id);
                    nit != w.tile_to_nation.end() && nit->second != null_entity)
                    dl->AddConvexPolyFilled(verts, 6, with_alpha(palette::nation_colour(nit->second), 0.35f));

            // BL-1797: THE CANDIDATE SITES of an armed Found base (resolved above).
            if (!found_sites.empty() && revealed)
                if (const uint32_t fpid = w.provinces.province_of(id); fpid != 0)
                    if (const auto fs = found_sites.find(fpid); fs != found_sites.end())
                    {
                        const bool chosen = fpid == found_chosen_pid;
                        dl->AddConvexPolyFilled(verts, 6, chosen ? IM_COL32(140, 220, 160, 90)
                                                                 : IM_COL32(140, 220, 160, 40));
                        if (fs->second == id)
                            dl->AddPolyline(verts, 6, chosen ? palette::selection : IM_COL32(150, 235, 170, 255),
                                            ImDrawFlags_Closed, chosen ? 3.0f : 2.0f);
                        ++state.fleet.candidate_tiles_drawn;
                    }

            // THE NO-LOGISTICS FLAG (Ben, 2026-10-25): a site the chosen building
            // could take but no Logistic Point source reaches carries the struck
            // truck, so the amber wash is never the only channel saying it. Only
            // where the glyph has room to read; below that the wash carries it.
            if (site_active && revealed && draw_r >= 8.0f && site_class(t_col, t_row) == 2)
            {
                const int u0 = dl->VtxBuffer.Size;
                icons::no_logistics(dl, {cx, cy}, std::min(draw_r * 0.42f, 11.0f),
                                    palette::site_no_logistics);
                upright({cx, cy}, u0);
                ++state.site_finder.map_marks;
            }
            // THE RETURN OVER THE TILE (Ben, 2026-11-09): the table's Net, collected here
            // and drawn after the tile pass outside the camera squash, so the figure stays
            // upright on the tilted rungs.
            if (site_active && revealed && draw_r >= k_site_net_min_r)
            {
                const float net = site_f.cell_net[static_cast<std::size_t>(t_row) * static_cast<std::size_t>(gw)
                                                  + static_cast<std::size_t>(t_col)];
                if (!std::isnan(net))
                    site_net_labels.push_back({cx, cy, net});
            }

            // Province outline (BL-511). The OUTER boundary of the cell, drawn
            // edge by edge on every side facing a different province, never the
            // interior seams. This is the crisp affordance the faint always-on
            // edge deliberately is not. Hover uses the same shape at the hover
            // colour and yields to selection, per the highlight convention.
            //
            // BL-598: a click no longer selects the province — it selects the
            // TILE, whose element carries the province as a set of sections. So
            // the outline now reads as "the ground your Deposits / Buildings /
            // Population sections are about", drawn around the selected tile's
            // own cell. `selected_province` is the derived mirror that says which.
            // (A province lights only when one is selected or hovered, so the
            // test is membership of THOSE two — a binary search of their sorted
            // tile lists, not a province lookup on every tile.)
            // BL-1450: the selected wing's provinces, outlined on their outer edge,
            // so the player sees what it flies over beside the card's list.
            if (revealed && !wing_assigned.empty())
            {
                const uint32_t wp = prov_id_of();
                if (wp != 0 && std::binary_search(wing_assigned.begin(), wing_assigned.end(), wp))
                    for (int s = 0; s < 6; ++s)
                    {
                        const auto nc   = hex_neighbors::neighbour(t_col, t_row, s);
                        const int  ncol = ((nc.gx % gw) + gw) % gw;
                        const entity_id nid = tile_at_rc(ncol, nc.gy);
                        if (nid != null_entity && w.provinces.province_of(nid) == wp)
                            continue;
                        dl->AddLine(verts[k_side_verts[s][0]], verts[k_side_verts[s][1]],
                                    zone_colour, 2.5f);
                    }
            }
            // While declaring, a possible goal's own outline is its highlight: the
            // province hover/selection edge below would paint over it.
            bool goal_cand_tile = false;
            if (revealed && declaring && !goal_cands.empty())
            {
                const uint32_t gp = prov_id_of();
                if (gp != 0 && std::binary_search(goal_cands.begin(), goal_cands.end(), gp))
                {
                    goal_cand_tile = true;
                    const bool  chosen = std::binary_search(goal_chosen.begin(), goal_chosen.end(), gp);
                    const ImU32 gc     = chosen ? palette::war_goal_chosen : palette::war_goal_candidate;
                    const float gw_px  = chosen ? 3.0f : 1.5f;
                    for (int s = 0; s < 6; ++s)
                    {
                        const auto nc   = hex_neighbors::neighbour(t_col, t_row, s);
                        const int  ncol = ((nc.gx % gw) + gw) % gw;
                        const entity_id nid = tile_at_rc(ncol, nc.gy);
                        if (nid != null_entity && w.provinces.province_of(nid) == gp)
                            continue;
                        dl->AddLine(verts[k_side_verts[s][0]], verts[k_side_verts[s][1]], gc, gw_px);
                    }
                }
            }
            const bool in_sel_prov = sel_prov
                && std::binary_search(sel_prov->tiles.begin(), sel_prov->tiles.end(), id);
            if (far_hover && revealed && !in_sel_prov
                && nation_rc(t_col, t_row) == state.hovered_far_nation)
            {
                for (int s = 0; s < 6; ++s)
                {
                    const auto nc   = hex_neighbors::neighbour(t_col, t_row, s);
                    const int  ncol = ((nc.gx % gw) + gw) % gw;
                    if (nation_rc(ncol, nc.gy) == state.hovered_far_nation)
                        continue;
                    dl->AddLine(verts[k_side_verts[s][0]], verts[k_side_verts[s][1]],
                                palette::hover, 2.0f);
                }
            }
            const bool in_hov_prov = !in_sel_prov && hov_prov && !far_hover
                && std::binary_search(hov_prov->tiles.begin(), hov_prov->tiles.end(), id);
            if (revealed && (in_sel_prov || in_hov_prov) && !goal_cand_tile)
            {
                const uint32_t prov_id = in_sel_prov ? state.selected_province
                                                     : state.hovered_province;
                const bool prov_selected = (prov_id == state.selected_province);
                // Hover only with NO lens, for the reason recorded at the tile
                // ring below (Ben's "stop dual hover", 2026-08-28): under a lens
                // the resolved thing is the lens's structure, and a province edge
                // lighting inside it is a second answer to a question that has one.
                // SELECTION is untouched — `selected_province` is non-zero only on
                // the tile rung, which a lens cannot reach anyway, so it needs no
                // guard of its own.
                const bool prov_hovered  = (prov_id == state.hovered_province)
                                           && state.overlay == overlay_mode::none;
                const highlight ph = resolve_highlight(prov_selected,
                                                       prov_hovered, /*pinned=*/false);
                if (ph != highlight::none)
                {
                    // March-picking mode (BL-575) no longer greens the province: a
                    // march goes to a TILE (BL-1443), so the green destination cue
                    // is the hovered hex's own outline (the unit-order preview below
                    // the tile loop), and the province keeps its ordinary hover.
                    const ImU32 pc = (ph == highlight::selected) ? palette::selection
                                                                 : palette::hover;
                    for (int s = 0; s < 6; ++s)
                    {
                        const auto nc   = hex_neighbors::neighbour(t_col, t_row, s);
                        const int  ncol = ((nc.gx % gw) + gw) % gw;
                        const entity_id nid = tile_at_rc(ncol, nc.gy);
                        if (nid != null_entity && w.provinces.province_of(nid) == prov_id)
                            continue;
                        dl->AddLine(verts[k_side_verts[s][0]], verts[k_side_verts[s][1]],
                                    pc, 2.0f);
                    }
                }
            }

            // Hit-test: distance to hex centre < circumradius (approximate,
            // sufficient for usability). Scoped per wrap copy so the highlight
            // lands on the copy actually under the cursor; nearest centre wins.
            if (input_enabled)
            {
                const float dx = mouse_g.x - cx;
                const float dy = mouse_g.y - cy; // ground-space cursor (BL-737)
                const float d2 = dx * dx + dy * dy;
                const bool in_area = mouse.x >= grid_area_origin.x &&
                                     mouse.x <= grid_area_origin.x + grid_area_size.x &&
                                     mouse.y >= grid_area_origin.y &&
                                     mouse.y <= grid_area_origin.y + grid_area_size.y;
                if (in_area && d2 <= hit_r * hit_r && d2 < best_d2)
                {
                    best_d2          = d2;
                    hovered_tile     = id;
                    hover_offset     = { dx, dy };
                    hovered_selected = selected;
                    have_hover       = true;
                    std::copy(std::begin(verts), std::end(verts), std::begin(hover_verts));
                }
            }
            pm.mark(canvas_pass_meter::outline, dl);
        }
    }

    // Hover outline for the single resolved copy. Skipped when the hovered tile is
    // also the selection — selection outranks hover, and its ring is already drawn.
    //
    // AND SKIPPED UNDER A LENS (Ben, 2026-08-28: "we want to stop dual hover —
    // right now if I hover a market, the province/tile also gets highlighted").
    // Three hover marks could fire on one pointer position: this tile ring, the
    // province edge below, and the lens structure's own wash. Under a lens the
    // structure is the ONLY thing the pointer resolves to (BL-664), so it is the
    // only thing that may light — a tile ring inside a lit catchment says the
    // pointer is on two things at once, and one of them is not selectable.
    //
    // With no lens the tile IS the resolved thing, so the ring is the right mark
    // and is unchanged.
    if (have_hover && !hovered_selected && state.overlay == overlay_mode::none && !far_hover)
        draw_hex_highlight(dl, hover_verts, highlight::hovered);

    // BL-511: the hovered PROVINCE, for the outline the tile loop draws. Written
    // after the loop resolved the hovered tile, so the outline it feeds is one
    // frame behind — the same lag `state.hovered_entity` already carries, and
    // invisible at any frame rate the canvas runs at.
    state.hovered_province = (hovered_tile != null_entity)
                             ? w.provinces.province_of(hovered_tile) : 0u;
    state.hovered_far_nation = (map_w >= 0.5f && hovered_tile != null_entity)
                             ? nation_of(hovered_tile) : null_entity;

    // BL-603: and the hovered STRUCTURE, on the same one-frame lag and for the
    // same reason. Cleared when the pointer leaves the canvas or the lens has no
    // structure, so a stale region cannot stay lit after a lens switch.
    {
        entity_id sid = null_entity;
        const structure_kind sk =
            lens_structure_of_tile(w, state, hovered_tile, tile_to_corp, &sid, plates, gw,
                                   &hover_offset);
        state.hovered_structure      = sid;
        state.hovered_structure_kind = sk;
    }

    // --- CONVOYS (BL-1506; SELECTION.md § The convoy element) --- a marker at each lane's
    // head, gliding with the beam's clock. A press selects it; markers do not outrank a
    // lens, so under one it takes no press (BL-664). A rival's draws only on ground the
    // player's own vision lights (DISCOVERY.md), with the Resource lens's lifted fog not
    // counting. A marker is its glyph and count in one box, a lone convoy's reading 1 (Ben,
    // 2026-11-10); several on one tile draw as ONE marker, the clutter guard: the press
    // walks them, as the wing marker walks its wings. The marker and its box grow with the zoom (Ben, 2026-11-09). Off below the counters' zoom.
    // THE DRAWN POINT CHASES ITS TARGET AT A CAPPED PACE (Ben, 2026-11-10, second live
    // check: "units and convoys still jump when they move"). Keeping a share of last
    // frame's OFFSET smoothed only a change of anchor; a jump in a mover's own point -
    // a tick that lands it somewhere the glide did not predict, a new leg, the order
    // day's stretch ending, several sim steps in one frame at speed - had no offset to
    // keep, so it drew as a jump. Now the drawn point steps toward the target by at most
    // twice the target's own step this frame, and never less than a twelfth of a hex,
    // so a mover in steady motion tracks its point exactly and a jump of any cause
    // slides over a few frames. A gap of more than four hexes snaps (a re-route or a
    // seam the chase should not crawl across). @p prev_drawn / @p prev_target are last
    // frame's, already unwrapped near @p target. View state only.
    const auto chase_point = [&](ImVec2 prev_drawn, ImVec2 prev_target, ImVec2 target) -> ImVec2 {
        const float gx = target.x - prev_drawn.x, gy = target.y - prev_drawn.y;
        const float gap = std::sqrt(gx * gx + gy * gy);
        if (gap < 0.2f || gap > hex_size * 4.0f * 1.7320508f)
            return target;
        const float sx = target.x - prev_target.x, sy = target.y - prev_target.y;
        const float step = std::sqrt(sx * sx + sy * sy);
        const float cap = std::max(2.0f * step, hex_size * 1.7320508f / 12.0f);
        if (gap <= cap)
            return target;
        return { prev_drawn.x + gx * (cap / gap), prev_drawn.y + gy * (cap / gap) };
    };
    state.convoy_zones.clear();
    // BL-1729 (Ben, 2026-11-22: "hide convoy movement unless the trade flow lens is turned
    // on"): the markers draw only under the Trade Flow and Supply lenses - the two that
    // answer what is moving (LENSES.md § Convoys draw under the convoy lenses).
    const bool convoy_lens = state.overlay == overlay_mode::trade_flow
                          || state.overlay == overlay_mode::supply;
    if (convoy_lens && draw_r >= 6.0f && !state.convoy_markers.empty())
    {
        const float frac = static_cast<float>(
            std::fmod(std::max(0.0, state.sim_now_days), static_cast<double>(k_econ_tick_days)) / static_cast<double>(k_econ_tick_days)); // BL-1642: a month
        const float local_period = static_cast<float>(gw) * col_step;
        struct head_mark { const ui_state::convoy_marker* m; float p; };
        std::map<entity_id, std::vector<head_mark>> by_tile; // ascending: a stable pick
        for (const ui_state::convoy_marker& m : state.convoy_markers)
        {
            const int n = static_cast<int>(m.path.size());
            const float p = std::clamp(m.progress + m.speed * frac, 0.0f, 1.0f);
            const int head = std::clamp(convoy_lane_index(m.at, p), 0, n - 1);
            const entity_id ht = m.path[static_cast<std::size_t>(head)];
            const auto tit = w.tiles.find(ht);
            if (tit == w.tiles.end())
                continue;
            const int col = tit->second.grid_x, row = tit->second.grid_y;
            if (!(survey_tile_visible(body.survey, gw, gh, col, row) || god_view_lift))
                continue;
            if (!m.mine && !god_view_lift)
            {
                if (!raster_ok || col < 0 || col >= gw || row < 0 || row >= gh
                    || !(vision_raster[static_cast<std::size_t>(row) * gw + col] > 0.0f))
                    continue;
            }
            by_tile[ht].push_back({ &m, p });
        }
        // THE MARKER NEVER JUMPS (Ben, 2026-11-09 and 2026-11-10: "the box tracks the
        // furthest back convoy in that tile, so when a convoy merges or splits the box
        // jumps"). A tile's one marker is drawn at its ANCHOR convoy: the selected one,
        // else the convoy it anchored last frame while that one is still on the tile,
        // else the player's own before a rival's, then the most advanced along its lane
        // (lowest id on a tie). And every convoy
        // carries a TRAIL: where it was drawn and where its lane put it last frame. A
        // frame draws the anchor by chase_point from where it was drawn toward its lane
        // point - so a convoy moving on its lane tracks it with no lag, and a change of
        // anchor, a merge, a split or a jump in the lane point slides over a few frames
        // instead of snapping. A convoy hidden in a shared marker is
        // drawn AT the marker, so when it leaves it sets out from there. View state only.
        struct convoy_trail { ImVec2 drawn{}, target{}; };
        static std::unordered_map<std::uint32_t, convoy_trail> s_convoy_trail;
        static entity_id s_convoy_trail_body = null_entity;
        if (s_convoy_trail_body != state.active_body)
        {
            s_convoy_trail.clear();
            s_convoy_trail_body = state.active_body;
        }
        std::unordered_map<std::uint32_t, convoy_trail> trail_now;
        static std::unordered_map<entity_id, std::uint32_t> s_convoy_lead;
        std::unordered_map<entity_id, std::uint32_t> convoy_lead_now;
        const auto unwrap_near = [&](ImVec2 v, ImVec2 ref) {
            while (v.x - ref.x > local_period * 0.5f) v.x -= local_period;
            while (ref.x - v.x > local_period * 0.5f) v.x += local_period;
            return v;
        };
        // The point along the lane, in ground space: between the two tiles whose clock
        // brackets p.
        const auto lane_point = [&](const head_mark& hm, ImVec2& out) -> bool {
            const ui_state::convoy_marker& cm = *hm.m;
            const std::size_t n = cm.path.size();
            const std::size_t hi = std::min<std::size_t>(
                static_cast<std::size_t>(std::lower_bound(cm.at.begin(), cm.at.end(), hm.p) - cm.at.begin()),
                n - 1);
            const std::size_t lo = hi > 0 ? hi - 1 : 0;
            const auto ta = w.tiles.find(cm.path[lo]);
            const auto tb = w.tiles.find(cm.path[hi]);
            if (ta == w.tiles.end() || tb == w.tiles.end())
                return false;
            const float span = cm.at[hi] - cm.at[lo];
            const float t = span > 0.0f ? std::clamp((hm.p - cm.at[lo]) / span, 0.0f, 1.0f) : 1.0f;
            const ImVec2 a = hex_local_centre(ta->second.grid_x, ta->second.grid_y, hex_size);
            const ImVec2 b = unwrap_near(hex_local_centre(tb->second.grid_x, tb->second.grid_y, hex_size), a);
            out = { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t };
            return true;
        };
        const float cr = std::max(6.0f, draw_r * 0.24f);
        // The count reads at the marker's scale, and never below legible.
        const float count_font = std::max(ImGui::GetFontSize() * 0.75f, cr * 1.1f);
        for (auto& [tile, marks] : by_tile)
        {
            std::sort(marks.begin(), marks.end(), [](const head_mark& a, const head_mark& b) {
                return a.m->id < b.m->id;
            });
            std::size_t lead = 0;
            std::uint32_t next = marks.front().m->id;
            bool selected = false, hovered = false;
            for (std::size_t i = 0; i < marks.size(); ++i)
            {
                if (marks[i].m->id == state.selected_convoy)
                {
                    selected = true;
                    lead = i;
                    next = marks[(i + 1) % marks.size()].m->id;
                }
                hovered = hovered || marks[i].m->id == state.hovered_convoy;
            }
            if (!selected)
            {
                bool kept = false;
                if (const auto pl = s_convoy_lead.find(tile); pl != s_convoy_lead.end())
                    for (std::size_t i = 0; i < marks.size(); ++i)
                        if (marks[i].m->id == pl->second)
                        {
                            lead = i;
                            kept = true;
                        }
                // Else the player's own before a rival's, so a shared marker wears the
                // player's colour, then the most advanced; marks are in ascending id, so
                // a tie keeps the lowest.
                if (!kept)
                    for (std::size_t i = 1; i < marks.size(); ++i)
                        if (marks[i].m->mine != marks[lead].m->mine ? marks[i].m->mine
                                                                    : marks[i].p > marks[lead].p)
                            lead = i;
            }
            convoy_lead_now[tile] = marks[lead].m->id;
            const ui_state::convoy_marker& m = *marks[lead].m;
            ImVec2 target{};
            if (!lane_point(marks[lead], target))
                continue;
            ImVec2 drawn = target;
            if (const auto tr = s_convoy_trail.find(m.id); tr != s_convoy_trail.end())
                drawn = chase_point(unwrap_near(tr->second.drawn, target),
                                    unwrap_near(tr->second.target, target), target);
            for (const head_mark& hm : marks)
            {
                ImVec2 own = target;
                if (hm.m != &m)
                    (void)lane_point(hm, own);
                trail_now[hm.m->id] = { drawn, own };
            }
            const ImVec2 sc = to_screen(drawn);
            if (sc.y < mark_top - cr * 2.0f
                || sc.y > mark_bot + cr * 2.0f)
                continue;
            const ImU32 col = corp_identity(m.owner);
            const ImU32 edge_col = selected ? palette::selection : hovered ? palette::hover : col;
            // A lone convoy reads as a stack of one (Ben, 2026-11-10): the same box, a 1.
            char num[12] = "";
            std::snprintf(num, sizeof num, "%d", static_cast<int>(marks.size()));
            const ImVec2 count_size = ImGui::GetFont()->CalcTextSizeA(count_font, FLT_MAX, 0.0f, num);
            const int k_min = (period_px > 0.0f)
                ? static_cast<int>(std::ceil((visible_left  - sc.x) / period_px)) : 0;
            const int k_max = (period_px > 0.0f)
                ? static_cast<int>(std::floor((visible_right - sc.x) / period_px)) : 0;
            for (int k = k_min; k <= k_max; ++k)
            {
                const ImVec2 mp{ sc.x + static_cast<float>(k) * period_px, sc.y };
                ui_state::convoy_zone z;
                // One box holds the glyph and the count together (Ben, 2026-11-09), so
                // the number reads as the marker's and the press answers on all of it.
                const float pad_x = std::max(3.0f, count_font * 0.3f);
                const float pad_y = std::max(1.0f, count_font * 0.1f);
                const float half_h = std::max(cr + 1.0f, count_size.y * 0.5f + pad_y);
                const ImVec2 bmin{ mp.x - cr - 2.0f, mp.y - half_h };
                const ImVec2 bmax{ mp.x + cr + 2.0f + count_size.x + pad_x, mp.y + half_h };
                const int u0 = dl->VtxBuffer.Size;
                dl->AddRectFilled(bmin, bmax, IM_COL32(14, 18, 26, 215), 3.0f);
                dl->AddRect(bmin, bmax, edge_col, 3.0f, 0, (selected || hovered) ? 2.0f : 1.0f);
                icons::convoy(dl, mp, cr * 0.72f, col);
                dl->AddText(ImGui::GetFont(), count_font,
                            { mp.x + cr + 2.0f, mp.y - count_size.y * 0.5f },
                            IM_COL32(236, 240, 248, 255), num); // fit-exempt: the box is measured from this text
                upright(mp, u0);
                z.box_min = bmin;
                z.box_max = bmax;
                z.id     = next;
                z.centre = mp;
                z.radius = cr * 1.25f;
                stand_zone(mp, z.stands, z.shift);
                const ImVec2 zv = view_pt(mp);
                z.x      = zv.x;
                z.y      = zv.y;
                z.count  = static_cast<int>(marks.size());
                z.mine   = m.mine;
                state.convoy_zones.push_back(z);
            }
        }
        s_convoy_lead.swap(convoy_lead_now);
        s_convoy_trail.swap(trail_now);
    }
    {
        // Hover: the nearest marker under the pointer. One frame behind, as every hover
        // read here is. BL-1729: the markers draw only under the convoy lenses, so that
        // is where they answer - the one exception to BL-664's "a marker takes no press
        // under a lens", since a marker that only shows under a lens must be pressable there.
        state.hovered_convoy = 0;
        if (convoy_lens)
        {
            float best = std::numeric_limits<float>::max();
            for (const ui_state::convoy_zone& z : state.convoy_zones)
            {
                const ImVec2 zm = zone_cursor(z.stands, z.shift);
                const float dx = zm.x - z.centre.x, dy = zm.y - z.centre.y;
                const float d2 = dx * dx + dy * dy;
                // The press answers on everything drawn: the circle, or the box that holds both.
                const bool on_box = z.box_max.x > z.box_min.x
                    && zm.x >= z.box_min.x && zm.x <= z.box_max.x
                    && zm.y >= z.box_min.y && zm.y <= z.box_max.y;
                if ((d2 <= z.radius * z.radius || on_box) && d2 < best)
                {
                    best = d2;
                    state.hovered_convoy = z.id;
                }
            }
        }
    }

    // --- MARCHING COUNTERS (BL-1507) --- drawn over the tile pass, each at its point on
    // the hop, with the counter's own anchor below the centre so a march starts and ends
    // on the spot a standing counter holds. The hit zone follows the drawn point. A march
    // past the survey is not drawn. Where its own side still stands on the tile it left,
    // the counter opens a third of a hop ahead so the two never sit one on the other.
    //
    // THE OPENING EASES (Ben, 2026-11-09: "jitter ... when stacking / unstacking"). It
    // was a step: a third of a hop added the frame a stack stood behind and taken away
    // the frame it went, so the counter leapt whenever the stack it left changed - and a
    // march leaving a stack opened a third of a hop away from it in one frame. Each
    // marching unit now carries an opening weight that walks toward 1 (a stack behind)
    // or 0 (none) by a fixed share a frame, so the counter slides. View state only.
    static std::unordered_map<entity_id, float> s_glide_open;
    // AND ITS TRAIL (Ben, 2026-11-10): where each marching unit was drawn and where its
    // march put it last frame. A frame draws by chase_point toward the march's point, so
    // a re-routed order, a corrected hop or a day tick the glide did not predict slides
    // over a few frames, and a counter moving with its march tracks it with no lag.
    struct glide_trail { ImVec2 drawn{}, target{}; };
    static std::unordered_map<entity_id, glide_trail> s_glide_trail;
    {
        std::unordered_map<entity_id, float> kept;
        std::unordered_map<entity_id, glide_trail> kept_trail;
        for (const unit_glide& g : state.unit_glides)
            for (const entity_id uid : g.ids)
            {
                if (const auto it = s_glide_open.find(uid); it != s_glide_open.end())
                    kept.emplace(uid, it->second);
                if (const auto it = s_glide_trail.find(uid); it != s_glide_trail.end())
                    kept_trail.emplace(uid, it->second);
            }
        s_glide_open.swap(kept); // a unit that stopped marching starts afresh next time
        s_glide_trail.swap(kept_trail);
    }
    if (draw_r >= 6.0f)
    {
        const float local_period = static_cast<float>(gw) * col_step;
        const float ur = std::max(9.0f, draw_r * 0.36f);
        for (unit_glide& g : state.unit_glides)
        {
            const auto ta = w.tiles.find(g.from);
            const auto tb = w.tiles.find(g.to);
            if (ta == w.tiles.end() || tb == w.tiles.end())
                continue;
            if (!(survey_tile_visible(body.survey, gw, gh, ta->second.grid_x, ta->second.grid_y)
                  || god_view_lift))
                continue;
            bool stack_behind = false;
            if (const auto st = tile_units.find(g.from); st != tile_units.end())
                for (const unit_marker_summary& s : st->second)
                    if (s.owner == g.owner) stack_behind = true;
            constexpr float k_open_step = 0.08f; // of the opening, per frame: ~12 frames
            float open = 0.0f;
            if (const auto it = s_glide_open.find(g.ids.front()); it != s_glide_open.end())
                open = it->second;
            open += std::clamp((stack_behind ? 1.0f : 0.0f) - open, -k_open_step, k_open_step);
            for (const entity_id uid : g.ids)
                s_glide_open[uid] = open;
            const float t = g.t + 0.35f * (1.0f - g.t) * open;
            const ImVec2 a = hex_local_centre(ta->second.grid_x, ta->second.grid_y, hex_size);
            ImVec2       b = hex_local_centre(tb->second.grid_x, tb->second.grid_y, hex_size);
            // The hop across the seam goes the short way round the cylinder.
            if (b.x - a.x > local_period * 0.5f)       b.x -= local_period;
            else if (a.x - b.x > local_period * 0.5f)  b.x += local_period;
            const ImVec2 target{ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t };
            ImVec2 drawn = target;
            if (const auto tr = s_glide_trail.find(g.ids.front()); tr != s_glide_trail.end())
            {
                const auto near_target = [&](ImVec2 v) {
                    while (v.x - target.x > local_period * 0.5f) v.x -= local_period;
                    while (target.x - v.x > local_period * 0.5f) v.x += local_period;
                    return v;
                };
                drawn = chase_point(near_target(tr->second.drawn), near_target(tr->second.target), target);
            }
            for (const entity_id uid : g.ids)
                s_glide_trail[uid] = { drawn, target };
            const ImVec2 sc = to_screen(drawn);
            const float  uy = sc.y + draw_r * 0.50f;
            if (uy < mark_top - ur * 2.0f
                || uy > mark_bot + ur * 2.0f)
                continue;
            int men = 0;
            long long est = 0, ready = 0;
            bool seen = true;
            for (const entity_id uid : g.ids)
            {
                const unit_component& uc = w.units.at(uid);
                if (seen && !is_player_side(w, uc.owner))
                    seen = unit_seen_by_player(w, uid);
                men   += uc.count;
                est   += unit_establishment(uc);
                ready += static_cast<long long>(uc.count) * uc.readiness_permille;
            }
            const float hp = est > 0 ? static_cast<float>(men) / static_cast<float>(est) : 0.0f;
            const float rd = men > 0 ? static_cast<float>(ready) / static_cast<float>(men) / 1000.0f : 0.0f;
            const bool hovered = state.overlay == overlay_mode::none
                              && state.hovered_entity == g.ids.front();
            const int k_min = (period_px > 0.0f)
                ? static_cast<int>(std::ceil((visible_left  - sc.x) / period_px)) : 0;
            const int k_max = (period_px > 0.0f)
                ? static_cast<int>(std::floor((visible_right - sc.x) / period_px)) : 0;
            for (int k = k_min; k <= k_max; ++k)
            {
                const ImVec2 mpos{ sc.x + static_cast<float>(k) * period_px, uy };
                unit_counters_drawn.push_back({ mpos, ur, corp_identity(g.owner),
                                                static_cast<int>(g.ids.size()), hp, rd,
                                                /*bars=*/g.owner == player_owner || seen, hovered });
                marker_hit_zone hz;
                hz.id     = g.ids.front();
                hz.kind   = marker_hit_zone::kind::unit;
                hz.centre = mpos;
                hz.radius = ur * 1.3f;
                stand_zone(mpos, hz.stands, hz.shift);
                state.marker_hit_zones.push_back(hz);
                if (k == k_min)
                {
                    const ImVec2 gv = view_pt(mpos); // the camera's: a screen point
                    g.x = gv.x;
                    g.y = gv.y;
                }
            }
        }
    }

    // The units one counter stands for (BL-1508): the marching counter's own, or the
    // owner's standing units on the tile. Ascending.
    const auto counter_units = [&](entity_id sample) {
        std::vector<entity_id> out;
        for (const unit_glide& g : state.unit_glides)
            if (g.ids.front() == sample)
                return g.ids;
        const auto sit = w.units.find(sample);
        if (sit == w.units.end())
            return out;
        for (const auto& [uid, uc] : w.units)
            if (uc.count > 0 && uc.position == sit->second.position
                && uc.owner == sit->second.owner && gliding.count(uid) == 0)
                out.push_back(uid);
        std::sort(out.begin(), out.end());
        return out;
    };

    // THE DRAGGED GROUP, ON THE MAP (BL-1508): every counter holding one of its units
    // carries the selection's outline, so a group across tiles reads where it stands.
    if (!state.selected_units.empty())
    {
        for (const marker_hit_zone& hz : state.marker_hit_zones)
        {
            if (hz.kind != marker_hit_zone::kind::unit || w.units.count(hz.id) == 0)
                continue;
            bool lit = false;
            for (const entity_id uid : counter_units(hz.id))
                lit = lit || std::binary_search(state.selected_units.begin(),
                                                state.selected_units.end(), uid);
            if (!lit)
                continue;
            const float ur = hz.radius / 1.3f;
            dl->AddRect({ hz.centre.x - ur * 1.1f - 2.0f, hz.centre.y - ur * 0.75f - 2.0f },
                        { hz.centre.x + ur * 1.1f + 2.0f, hz.centre.y + ur * 0.75f + 2.0f },
                        palette::selection, 2.0f, 0, 2.0f);
        }
    }

    // --- FRONTS (BL-1427; MILITARY.md § Fronts, SELECTION.md § The front element) ---
    // The PLAYER's fronts: a line along every shared hex edge between a span tile
    // and the neighbour's ground, in the colour of the player's stance toward that
    // neighbour, with the number of units assigned to it on a small plate at the
    // span's middle edge. On the plain canvas only, as the border band is: under a
    // lens the lens owns the pointer (BL-664). The fronts are the world's answer
    // (`derive_fronts`), cached per tick and territory change in front_view.cpp,
    // never derived here. Hover lights the line under the pointer; the click path
    // below selects it. Per frame, not baked: a hover and a count both move.
    state.hovered_front_key = null_entity;
    state.fronts_drawn      = 0;
    if (state.overlay == overlay_mode::none && player_owner != null_entity)
    {
        const std::vector<front_view>& fronts = fronts_of(w, player_owner);

        // The corridor a press takes the line by: the edge's own half of the
        // border corridor (the nation rule sits 0.18 r inside each side, so the
        // edge owns the first 0.09 r), with a 3 px floor so it stays aimable.
        const float hit_hw = std::max(3.0f, std::min(5.0f, draw_r * 0.09f));
        const float stroke = std::max(2.0f, draw_r * 0.14f);

        auto seg_d2 = [](ImVec2 p, ImVec2 a, ImVec2 b) {
            const float abx = b.x - a.x, aby = b.y - a.y;
            const float len2 = abx * abx + aby * aby;
            float t = len2 > 0.0f ? ((p.x - a.x) * abx + (p.y - a.y) * aby) / len2 : 0.0f;
            t = std::clamp(t, 0.0f, 1.0f);
            const float dx = p.x - (a.x + abx * t), dy = p.y - (a.y + aby * t);
            return dx * dx + dy * dy;
        };

        // A counter outranks the line (a marker is a thing the player aimed at,
        // as it outranks the border band); a building zone does not, because a
        // press there falls through to the ground anyway (BL-1312).
        const entity_id over_marker =
            resolve_marker_hit(state.marker_hit_zones, mouse_g, mouse);
        const bool pointer_free = hovered_tile != null_entity
                               && (over_marker == null_entity || (w.units.count(over_marker) == 0 && w.wings.count(over_marker) == 0 && w.ships.count(over_marker) == 0));

        // Pass 1: geometry per wrap copy, and the hover.
        struct seg { ImVec2 a, b; std::size_t front; std::size_t edge; };
        static std::vector<seg> segs;
        segs.clear();
        float best = hit_hw * hit_hw;
        for (std::size_t fi = 0; fi < fronts.size(); ++fi)
        {
            const front_view& fv = fronts[fi];
            if (fv.body != state.active_body)
                continue;
            for (std::size_t ei = 0; ei < fv.edges.size(); ++ei)
            {
                const front_edge& e = fv.edges[ei];
                const ImVec2 ca = to_screen(hex_local_centre(e.a_col, e.a_row, hex_size));
                const ImVec2 cb = to_screen(hex_local_centre(e.b_col, e.b_row, hex_size));
                float dx = cb.x - ca.x, dy = cb.y - ca.y;
                const float len = std::sqrt(dx * dx + dy * dy);
                if (len <= 0.0f)
                    continue;
                dx /= len;
                dy /= len;
                // The shared side: at the midpoint, perpendicular to the centre
                // line, one hex side long (the border band's construction).
                const ImVec2 m{ (ca.x + cb.x) * 0.5f, (ca.y + cb.y) * 0.5f };
                const float  half = hit_r * 0.5f;
                const ImVec2 a{ m.x + dy * half, m.y - dx * half };
                const ImVec2 b{ m.x - dy * half, m.y + dx * half };
                if (m.y < clip_top_g || m.y > clip_bot_g) // ground-space row band (BL-737)
                    continue;
                const int k_lo = (period_px > 0.0f)
                    ? static_cast<int>(std::ceil((visible_left - m.x) / period_px)) : 0;
                const int k_hi = (period_px > 0.0f)
                    ? static_cast<int>(std::floor((visible_right - m.x) / period_px)) : 0;
                for (int k = k_lo; k <= k_hi; ++k)
                {
                    const float off = static_cast<float>(k) * period_px;
                    const seg s{ { a.x + off, a.y }, { b.x + off, b.y }, fi, ei };
                    segs.push_back(s);
                    if (pointer_free)
                    {
                        const float d2 = seg_d2(mouse_g, s.a, s.b);
                        if (d2 <= best)
                        {
                            best = d2;
                            state.hovered_front_key = fv.f.key;
                        }
                    }
                }
            }
        }

        // Pass 2: the lines, a dark casing under each so it holds on any ground.
        for (const seg& s : segs)
        {
            const front_view& fv = fronts[s.front];
            const bool lit = fv.f.key == state.hovered_front_key
                          || (state.has_front_selection() && state.selected_front_key == fv.f.key
                              && state.selected_front_nation == player_owner);
            const ImU32 col = front_stance_colour(stance_toward(w, player_owner, fv.f.neighbour));
            const float wd  = lit ? stroke + 1.5f : stroke;
            dl->AddLine(s.a, s.b, IM_COL32(16, 16, 20, 200), wd + 2.0f);
            dl->AddLine(s.a, s.b, lit ? lerp_colour(col, IM_COL32(255, 255, 255, 255), 0.35f) : col, wd);
        }

        // Pass 3: the assigned count, once per front per wrap copy, at the span's
        // middle edge. A dark plate in the stance colour; the same 9 px floor the
        // unit counter keeps, so the number reads at play zoom.
        for (std::size_t fi = 0; fi < fronts.size(); ++fi)
            if (fronts[fi].body == state.active_body && !fronts[fi].edges.empty())
                ++state.fronts_drawn;
        for (const seg& s : segs)
        {
            const front_view& fv = fronts[s.front];
            if (s.edge != fv.edges.size() / 2)
                continue;
            const int n = static_cast<int>(front_units(w, player_owner, fv.f.key).size());
            char txt[16];
            std::snprintf(txt, sizeof txt, "%d", n);
            const ImU32  col = front_stance_colour(stance_toward(w, player_owner, fv.f.neighbour));
            const ImVec2 m{ (s.a.x + s.b.x) * 0.5f, (s.a.y + s.b.y) * 0.5f };
            {
                const float  fs = std::max(9.0f, ImGui::GetFontSize() * 0.85f);
                const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(fs, std::numeric_limits<float>::max(), 0.0f, txt);
                const float  ph = std::max(9.0f, ts.y + 2.0f);
                const float  pw = std::max(ph, ts.x + 6.0f);
                const ImVec2 tl{ m.x - pw * 0.5f, m.y - ph * 0.5f };
                const ImVec2 br{ m.x + pw * 0.5f, m.y + ph * 0.5f };
                const bool lit = fv.f.key == state.hovered_front_key;
                dl->AddRectFilled(tl, br, IM_COL32(18, 18, 24, 235), 3.0f);
                dl->AddRect(tl, br, col, 3.0f, 0, lit ? 2.0f : 1.2f);
                dl->AddText(ImGui::GetFont(), fs, { m.x - ts.x * 0.5f, m.y - ts.y * 0.5f },
                            IM_COL32(236, 236, 240, 255), txt); // fit-exempt: the plate is sized to its measured text
            }
        }
    }

    // No market-centre marker (Ben, 2026-10-10: "We should remove the HQ glyph
    // and market center glyphs"). A market is selected through the MARKET LENS —
    // a press on its catchment, SELECTION.md § A lens collapses selection to ONE
    // TIER — or from the Market ledger; with no lens a press on a centre tile
    // resolves as any other tile or building press.

    // Population centres (BL-083; BL-1241, structures baked). Every generated
    // settlement is a STRUCTURE baked into the ground art — footprint and height
    // stepping with its scale, a razed centre as a ruin (RENDERING.md
    // § Installations; ui/structure_stamps.cpp) — so the skyline glyph, the ruin
    // glyph and the far-zoom density dot all retired from this canvas. Far-zoom
    // legibility is the art's job now: a scale >= 3 centre bakes as a pale paved
    // patch with a dark core at the far page.
    //
    // What remains here is the NAME: only City+ centres (scale >= 4, not razed)
    // carry a label, placed where the old skyline's edge stood.
    //
    // MARKET LABELS (BL-1316; PLANETARY.md § Market labels). A market is named for
    // a city (market_city_name's rule, BL-1315), and that city's label IS the
    // market's label: the market glyph drawn before the name. So a centre that
    // names a market is labelled whatever its scale -- a market's naming centre can
    // be a town (the carve admits scale 2 at a trade junction), and without the
    // label the market's name would be drawn nowhere on the map. Same layer, same
    // vertical culling and horizontal wrap as every other settlement label.
    if (!w.population_centres.empty())
    {
        const float visible_top    = mark_top - hit_r;
        const float visible_bottom = mark_bot + hit_r;

        // Sorted gather: the store is an unordered_map, and overlapping labels
        // must overdraw in one deterministic order for the capture harness.
        struct pop_centre { int col; int row; int scale; entity_id centre; bool market; };
        std::vector<pop_centre> pcs;
        for (const auto& [pid, pc] : w.population_centres)
        {
            if (pc.razed)
                continue;
            // The market glyph, and a label for a town only because it names a
            // market, show ONLY under the Market lens (Ben, 2026-10-13); off it a
            // market city wears its plain label by the scale rule like any other.
            const bool names_market = state.overlay == overlay_mode::market
                                   && centre_named_market(w, pid) != null_entity;
            if (pc.scale < 4 && !names_market)
                continue;
            const auto tit = w.population_centre_tile.find(pid);
            if (tit == w.population_centre_tile.end())
                continue;
            const auto til = w.tiles.find(tit->second);
            if (til == w.tiles.end() || til->second.body != state.active_body)
                continue;
            pcs.push_back({ til->second.grid_x, til->second.grid_y,
                            std::clamp(pc.scale, 1, 5), pid, names_market });
        }
        std::sort(pcs.begin(), pcs.end(),
                  [](const pop_centre& a, const pop_centre& b) { return a.centre < b.centre; });

        for (const pop_centre& a : pcs)
        {
            const ImVec2 lc = hex_local_centre(a.col, a.row, hex_size);
            const ImVec2 sc = to_screen(lc);
            if (sc.y < visible_top || sc.y > visible_bottom)
                continue;

            // The label's offset from the centre: the old skyline radius, so
            // names sit where players learned to look for them.
            const float sr = std::max(3.0f, draw_r * (0.30f + 0.11f * static_cast<float>(a.scale)));

            // The PERSISTED name — generated by the seeded tongue system
            // (generate_city_name, BL-290) and re-named to the settling culture's
            // speech in name_population_centres, so the label is deterministic
            // per campaign and speaks the world's own language.
            const auto name_it = w.population_centre_name.find(a.centre);
            if (name_it == w.population_centre_name.end() || name_it->second.empty())
                continue;
            const char* name = name_it->second.c_str();

            const int k_min = (period_px > 0.0f)
                ? static_cast<int>(std::ceil((visible_left  - sc.x) / period_px)) : 0;
            const int k_max = (period_px > 0.0f)
                ? static_cast<int>(std::floor((visible_right - sc.x) / period_px)) : 0;
            for (int k = k_min; k <= k_max; ++k)
            {
                const ImVec2 mc = { sc.x + static_cast<float>(k) * period_px, sc.y };
                const int u0 = dl->VtxBuffer.Size;
                ImVec2 tp{ mc.x + sr + 3.0f, mc.y - sr };
                if (a.market)
                {
                    // The market glyph sits on the name's line, its own width
                    // ahead of it, shadowed as the name is so it reads on any ground.
                    const float  gr = ImGui::GetFontSize() * 0.40f;
                    const ImVec2 gc{ tp.x + gr, tp.y + ImGui::GetFontSize() * 0.5f };
                    icons::market(dl, { gc.x + 1.0f, gc.y + 1.0f }, gr, IM_COL32(20, 22, 28, 200));
                    icons::market(dl, gc, gr, IM_COL32(236, 230, 214, 255));
                    tp.x += 2.0f * gr + 3.0f;
                }
                dl->AddText({ tp.x + 1.0f, tp.y + 1.0f }, IM_COL32(20, 22, 28, 200), name); // shadow // fit-exempt: legend box sized to its measured entries (container 2)
                dl->AddText(tp, IM_COL32(236, 230, 214, 255), name); // fit-exempt: legend box sized to its measured entries (container 2)
                upright(mc, u0);
            }
        }
    }

    // --- EVERY LINK OF THE CHAIN: the rail and sea legs (Ben, 2026-10-25) ------
    //
    // "A lens that shows each chain link": a station's points run station to station
    // and a port's across water, so before this the two groups of the nation a line or
    // a crossing joins read as cut apart. Each leg is stroked along its own run -
    // track centre to track centre, or down the port field's water - in the link's
    // state: the traffic ramp where a routed request crosses it, connected-idle steel
    // where none does (LENSES.md § Logistics lens, "Every link of the chain"). A dark
    // casing under it so it holds on the sea's blue and the ballast's grey alike. Per
    // frame and not cached: a few legs of a few dozen tiles each.
    state.lp_leg_cells_drawn = 0;
    state.lp_leg_pieces_drawn = 0;
    if (state.overlay == overlay_mode::throughput && !state.lp_legs.empty() && raster_ok
        && state.lp_reaching_gw == gw)
    {
        const float leg_r  = std::max(10.0f, draw_r) * state.dbg_route_width_scale;
        static std::vector<ImVec2> pts;
        for (const ui_state::lp_leg_view& leg : state.lp_legs)
        {
            if (leg.cells.size() < 2)
                continue;
            const float thick = leg_r * (leg.network == 2 ? k_lane_width : k_road_width_highway);
            pts.clear();
            float min_x = std::numeric_limits<float>::max(), max_x = -min_x;
            bool  shown = true;
            for (const int ci : leg.cells)
            {
                const int col_i = ci % gw, row_i = ci / gw;
                if (!(survey_tile_visible(body.survey, gw, gh, col_i, row_i) || god_view_lift))
                {
                    shown = false; // the survey mask owns it: no leg through unseen ground
                    break;
                }
                ImVec2 p = to_screen(hex_local_centre(col_i, row_i, hex_size));
                // Unwrap across the cylinder seam so the run stays one stroke.
                if (!pts.empty() && period_px > 0.0f)
                {
                    while (p.x - pts.back().x >  0.5f * period_px) p.x -= period_px;
                    while (pts.back().x - p.x >  0.5f * period_px) p.x += period_px;
                }
                pts.push_back(p);
                min_x = std::min(min_x, p.x);
                max_x = std::max(max_x, p.x);
            }
            if (!shown)
                continue;
            const int k_lo = (period_px > 0.0f)
                ? static_cast<int>(std::ceil((visible_left  - max_x) / period_px)) : 0;
            const int k_hi = (period_px > 0.0f)
                ? static_cast<int>(std::floor((visible_right - min_x) / period_px)) : 0;
            // ONE COLOUR PER TILE (Ben, 2026-10-26: "go with one colour per tile, showing
            // both networks added together"). The leg is stroked tile by tile, each tile's
            // stretch - from the midpoint shared with the tile before to the one shared
            // with the tile after - in THAT TILE's colour: the networks' summed figures,
            // the same colour its road and its track take. So a tile where a road and a
            // line meet is one colour, and the leg's colour steps at tile edges exactly
            // where its road's would.
            const std::size_t ncell = pts.size();
            state.lp_leg_cells_drawn += static_cast<int>(ncell);
            // BL-1730: ONE PATH SOURCE. On baked ground each cell strokes the bake's own
            // pieces of the leg's network - the track's or the lane's - that run toward the
            // cells before and after it, so the leg lies on the painted line, bends and all.
            // A piece is the leg's when each of its ends is a crossing toward a leg
            // neighbour or no crossing at all (a station's spoke end); a junction paired so
            // that no piece qualifies falls back to every piece touching a leg crossing.
            if (lens_src != nullptr)
            {
                const int net = leg.network == 2 ? 2 : 1;
                const auto want_tier = [&](std::uint8_t t) {
                    return net == 2 ? (t & 0x80u) != 0 : t == ui::ground::k_route_rail;
                };
                struct cell_pieces { int ids[8]; int n = 0; };
                static std::vector<cell_pieces> sel;
                sel.assign(ncell, cell_pieces{});
                const auto link_to = [&](int from, int to) -> int { // E, W, S, N = 0-3, or -1
                    const int fc = from % gw, fr = from / gw, tc = to % gw, tr = to / gw;
                    if (tr == fr && (((fc + 1) % gw) == tc)) return 0;
                    if (tr == fr && (((fc - 1 + gw) % gw) == tc)) return 1;
                    if (tc == fc && tr == fr + 1) return 2;
                    if (tc == fc && tr == fr - 1) return 3;
                    return -1;
                };
                for (std::size_t c = 0; c < ncell; ++c)
                {
                    const int ci = leg.cells[c];
                    const std::size_t ri = static_cast<std::size_t>(ci);
                    if (ri >= lens_src->route_first.size())
                        continue;
                    double xs[2], ys[2];
                    int nx = 0;
                    for (const std::size_t o : { c - 1, c + 1 })
                    {
                        if (o >= ncell) continue; // c - 1 wraps past zero for the first cell
                        const int n = link_to(ci, leg.cells[o]);
                        if (n < 0) continue;
                        double tx, ty;
                        ui::ground::route_crossing(gw, ci % gw, ci / gw, n, net, xs[nx], ys[nx], tx, ty);
                        ++nx;
                    }
                    const auto is_crossing = [&](float x, float y) {
                        // Every crossing of the four edges sits on its edge, 0.5 * sqrt(3)
                        // or more from the centre's axis; a free end lies well inside.
                        for (int n = 0; n < 4; ++n)
                        {
                            double cx2, cy2, tx, ty;
                            ui::ground::route_crossing(gw, ci % gw, ci / gw, n, net, cx2, cy2, tx, ty);
                            if (std::fabs(cx2 - x) < 1e-3 && std::fabs(cy2 - y) < 1e-3) return true;
                        }
                        return false;
                    };
                    const auto on_leg = [&](float x, float y) {
                        for (int q = 0; q < nx; ++q)
                            if (std::fabs(xs[q] - x) < 1e-3 && std::fabs(ys[q] - y) < 1e-3) return true;
                        return false;
                    };
                    const int first = lens_src->route_first[ri], count = lens_src->route_count[ri];
                    cell_pieces strict, loose;
                    for (int j = 0; j < count && first >= 0; ++j)
                    {
                        const std::size_t pi = static_cast<std::size_t>(first + j);
                        if (pi >= lens_src->route_pieces.size()) break;
                        const ui::ground::route_piece& pc = lens_src->route_pieces[pi];
                        if (!want_tier(pc.tier)) continue;
                        constexpr int L = ui::ground::route_piece::k_pts - 1;
                        const bool a_leg = on_leg(pc.x[0], pc.y[0]), b_leg = on_leg(pc.x[L], pc.y[L]);
                        const bool a_ok = a_leg || !is_crossing(pc.x[0], pc.y[0]);
                        const bool b_ok = b_leg || !is_crossing(pc.x[L], pc.y[L]);
                        if (a_ok && b_ok && strict.n < 8) strict.ids[strict.n++] = static_cast<int>(pi);
                        if ((a_leg || b_leg) && loose.n < 8) loose.ids[loose.n++] = static_cast<int>(pi);
                    }
                    sel[c] = strict.n > 0 ? strict : loose;
                    state.lp_leg_pieces_drawn += sel[c].n;
                }
                const auto casing = [](int) -> ImU32 { return IM_COL32(12, 16, 24, 170); };
                for (int k = k_lo; k <= k_hi; ++k)
                {
                    const float off = static_cast<float>(k) * period_px;
                    for (int pass = 0; pass < 2; ++pass)
                        for (std::size_t c = 0; c < ncell; ++c)
                        {
                            const std::size_t ci = static_cast<std::size_t>(leg.cells[c]);
                            const std::uint8_t chain = ci < state.lp_chain.size() ? state.lp_chain[ci] : 2;
                            const ImU32 cell_col = ci < state.lp_supplied.size()
                                ? logistics_link_colour(chain, state.lp_supplied[ci], state.lp_requested[ci])
                                : logistics_link_colour(leg.chain, leg.available, leg.requested);
                            const auto fill = [cell_col](int) { return cell_col; };
                            const auto w_case = [thick](int) { return thick + 2.0f; };
                            const auto w_fill = [thick](int) { return thick; };
                            for (int q = 0; q < sel[c].n; ++q)
                            {
                                const ui::ground::route_piece& pc =
                                    lens_src->route_pieces[static_cast<std::size_t>(sel[c].ids[q])];
                                if (pass == 0)
                                    stroke_piece(dl, pc, pts[c].x + off, pts[c].y, casing, w_case);
                                else
                                    stroke_piece(dl, pc, pts[c].x + off, pts[c].y, fill, w_fill);
                            }
                        }
                }
                continue;
            }
            for (int k = k_lo; k <= k_hi; ++k)
            {
                const float off = static_cast<float>(k) * period_px;
                for (ImVec2& p : pts) p.x += off;
                dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), IM_COL32(12, 16, 24, 170),
                                ImDrawFlags_None, thick + 2.0f);
                for (std::size_t c = 0; c < ncell; ++c)
                {
                    const std::size_t ci = static_cast<std::size_t>(leg.cells[c]);
                    const std::uint8_t chain = ci < state.lp_chain.size() ? state.lp_chain[ci] : 2;
                    const ImU32 cell_col = ci < state.lp_supplied.size()
                        ? logistics_link_colour(chain, state.lp_supplied[ci], state.lp_requested[ci])
                        : logistics_link_colour(leg.chain, leg.available, leg.requested);
                    ImVec2 seg[3];
                    int    ns = 0;
                    if (c > 0)
                        seg[ns++] = { (pts[c - 1].x + pts[c].x) * 0.5f, (pts[c - 1].y + pts[c].y) * 0.5f };
                    seg[ns++] = pts[c];
                    if (c + 1 < ncell)
                        seg[ns++] = { (pts[c].x + pts[c + 1].x) * 0.5f, (pts[c].y + pts[c + 1].y) * 0.5f };
                    if (ns >= 2)
                        dl->AddPolyline(seg, ns, cell_col, ImDrawFlags_None, thick);
                }
                for (ImVec2& p : pts) p.x -= off;
            }
        }
    }

    // --- BL-1456: THE OFF-ROAD LEG, dashed ------------------------------------
    //
    // LENSES.md § Logistics lens, "A unit off the road is joined to it by a dashed line"
    // (Ben, 2026-10-29): from the centre of the road tile a player unit's supply is
    // paid at to the centre of the unit's tile, coloured by its granted share linearly -
    // or, past its 8 tiles, red in the SHORT rhythm to the nearest road its network
    // reaches. Dashes are cut by hand (ImGui strokes no dashed line, `stroke_dashed`)
    // and SCALE WITH THE HEX so the rhythm reads the same at every rung of the zoom
    // ladder: the long dash 0.40 hex radius with a 0.25 gap (floors 5 px / 3 px), the
    // short dash 0.12 with a 0.14 gap (floors 2 px / 3 px); a width of 0.10 hex radius,
    // never under 2 px; a dark casing 2 px wider under each dash, as the legs have, so it
    // holds over any ground. Per frame and not cached: a handful of short lines.
    state.lp_dashes_drawn = state.lp_dashes_red_drawn = 0;
    for (ui_state::lp_dash_view& d : state.lp_dashes)
        d.drawn = 0;
    if (state.overlay == overlay_mode::throughput && !state.lp_dashes.empty() && raster_ok
        && state.lp_reaching_gw == gw)
    {
        const float width = std::max(2.0f, 0.10f * draw_r);
        for (ui_state::lp_dash_view& d : state.lp_dashes)
        {
            const int rc = d.road_cell % gw, rr = d.road_cell / gw;
            const int uc = d.unit_cell % gw, ur = d.unit_cell / gw;
            if (!god_view_lift && !(survey_tile_visible(body.survey, gw, gh, rc, rr)
                                    && survey_tile_visible(body.survey, gw, gh, uc, ur)))
                continue; // the survey mask owns unseen ground
            ImVec2 a = to_screen(hex_local_centre(rc, rr, hex_size));
            const ImVec2 b = to_screen(hex_local_centre(uc, ur, hex_size));
            // Unwrap across the cylinder seam so the leg is the short way round.
            if (period_px > 0.0f)
            {
                while (a.x - b.x >  0.5f * period_px) a.x -= period_px;
                while (b.x - a.x >  0.5f * period_px) a.x += period_px;
            }
            const float dash = d.red ? std::max(2.0f, k_dash_short_len * draw_r)
                                     : std::max(5.0f, k_dash_long_len * draw_r);
            const float gap  = d.red ? std::max(3.0f, k_dash_short_gap * draw_r)
                                     : std::max(3.0f, k_dash_long_gap * draw_r);
            const ImU32 col = d.red ? k_logistics_road_red : logistics_ramp_colour(d.t);
            const float min_x = std::min(a.x, b.x), max_x = std::max(a.x, b.x);
            const int k_lo = (period_px > 0.0f)
                ? static_cast<int>(std::ceil((visible_left  - max_x) / period_px)) : 0;
            const int k_hi = (period_px > 0.0f)
                ? static_cast<int>(std::floor((visible_right - min_x) / period_px)) : 0;
            for (int k = k_lo; k <= k_hi; ++k)
            {
                const float off = static_cast<float>(k) * period_px;
                stroke_dashed(dl, {a.x + off, a.y}, {b.x + off, b.y}, col, width, dash, gap);
                ++d.drawn;
                ++state.lp_dashes_drawn;
                if (d.red)
                    ++state.lp_dashes_red_drawn;
            }
        }
    }

    // --- BL-1353: NUMBERS ON EVERY TILE, under the Logistics lens -------------
    //
    // Ben, 2026-10-16: "give a number to each tile, so we can see exactly how many
    // points we have", absolute (Ben, 2026-10-24: "absolute numbers rather than a
    // percentage"). The nation's generated / consumed totals are in the key.
    //
    // ONLY WHERE THE TEXT FITS. Below the floor the digits do not fit in a hex and
    // the map turns into a smear, so the numbers appear as the camera comes in and
    // the road colour carries the read before that. Same
    // vertical culling and horizontal wrap as every settlement label above, and the
    // same shadow, so a number over pale ground stays legible.
    //
    // TWO NUMBERS, STACKED (Ben, 2026-10-24): SUPPLIED over REQUESTED, both LP/tick.
    // On a road of the player's nation they are the routed flow through it - what
    // the requests routed across it were granted, over those requests - the pair
    // its colour is the ratio of. On any other tile of the nation, the points
    // reaching it over its own buildings' need. Two lines want a taller hex, so the
    // floor is 20 px where one line took 18.
    if (state.overlay == overlay_mode::throughput && !state.lp_supplied.empty()
        && hit_r >= 20.0f && raster_ok)
    {
        const float visible_top    = mark_top - hit_r;
        const float visible_bottom = mark_bot + hit_r;
        const float line_h         = ImGui::GetTextLineHeight();
        for (int row = 0; row < state.lp_reaching_gh; ++row)
            for (int col = 0; col < state.lp_reaching_gw; ++col)
            {
                const std::size_t ci = static_cast<std::size_t>(row)
                                     * static_cast<std::size_t>(state.lp_reaching_gw)
                                     + static_cast<std::size_t>(col);
                if (ci >= state.lp_supplied.size() || ci >= state.lp_requested.size())
                    continue;
                const float sup = state.lp_supplied[ci];
                if (sup < 0.0f)
                    continue; // not the player's ground: not this lens's subject
                // REACH APART FROM TRAFFIC (Ben, 2026-10-25): a link carrying a routed
                // request reads its PAIR, supplied over requested; a CONNECTED, IDLE
                // link reads ONE number, what it could carry, so it never reads 0 over
                // 0; a road off the chain reads none - its colour says why.
                const std::uint8_t chain = ci < state.lp_chain.size() ? state.lp_chain[ci] : 2;
                if (chain == 0)
                    continue;
                const bool pair = chain >= 2;
                const float req = state.lp_requested[ci];
                const ImVec2 sc = to_screen(hex_local_centre(col, row, hex_size));
                if (sc.y < visible_top || sc.y > visible_bottom)
                    continue;
                if (!(survey_tile_visible(body.survey, gw, gh, col, row) || god_view_lift))
                    continue; // a sea leg's water can lie past the survey: the mask owns it
                char top[12], bot[12];
                std::snprintf(top, sizeof top, "%d",
                              static_cast<int>(std::lround(std::clamp(sup, 0.0f, 99999.0f))));
                std::snprintf(bot, sizeof bot, "%d",
                              static_cast<int>(std::lround(std::clamp(req, 0.0f, 99999.0f))));
                const ImVec2 ts = ImGui::CalcTextSize(top);
                const ImVec2 bs = ImGui::CalcTextSize(bot);
                const int k_min = (period_px > 0.0f)
                    ? static_cast<int>(std::ceil((visible_left  - sc.x) / period_px)) : 0;
                const int k_max = (period_px > 0.0f)
                    ? static_cast<int>(std::floor((visible_right - sc.x) / period_px)) : 0;
                for (int k = k_min; k <= k_max; ++k)
                {
                    const float x = sc.x + static_cast<float>(k) * period_px;
                    if (!pair)
                    {
                        // One centred figure, in the idle steel.
                        const ImVec2 op{ x - ts.x * 0.5f, sc.y - line_h * 0.5f };
                        dl->AddText({ op.x + 1.0f, op.y + 1.0f }, IM_COL32(12, 16, 24, 210), top); // shadow // fit-exempt: a per-tile figure, sized against the hex it sits in
                        dl->AddText(op, k_logistics_idle, top); // fit-exempt: a per-tile figure, sized against the hex it sits in
                        continue;
                    }
                    const ImVec2 tp{ x - ts.x * 0.5f, sc.y - line_h };
                    const ImVec2 bp{ x - bs.x * 0.5f, sc.y };
                    dl->AddText({ tp.x + 1.0f, tp.y + 1.0f }, IM_COL32(12, 16, 24, 210), top); // shadow // fit-exempt: a per-tile figure, sized against the hex it sits in
                    dl->AddText(tp, IM_COL32(236, 244, 252, 255), top); // fit-exempt: a per-tile figure, sized against the hex it sits in
                    dl->AddText({ bp.x + 1.0f, bp.y + 1.0f }, IM_COL32(12, 16, 24, 210), bot); // shadow // fit-exempt: a per-tile figure, sized against the hex it sits in
                    dl->AddText(bp, IM_COL32(190, 200, 214, 255), bot); // fit-exempt: a per-tile figure, sized against the hex it sits in
                }
            }
    }

    // No HQ star, the player's or anyone's, plain or under a lens (Ben,
    // 2026-10-10: "We should remove the HQ glyph"); the HQ retired with the
    // corporation.
    //
    // --- THE CAPITAL STAR (Ben, 2026-10-25: "render the capital with a star for
    // most lenses") ------------------------------------------------------------
    //
    // Every nation's capital (`nation_component::capital_tile`), not only the
    // player's: a capital is public, as the border band already is. The star is the
    // nation's identity colour, the player's drawn larger and ringed in pale so the
    // seat reads first (PLANETARY.md § The capital star). Shown on the plain canvas
    // and under every lens whose subject is not the ground itself - hidden under
    // Resource, Continent and Population, where a political mark competes with the
    // field the lens is about. Sized to the drawn hex but floored, so it stays a star
    // at the widest rung, and capped, so it never swallows the city it marks.
    // Not vision-fogged (a public mark, the source ring's convention); the survey
    // mask owns it.
    state.capital_stars_drawn = 0;
    state.capital_star_player = false;
    if (raster_ok && state.overlay != overlay_mode::resource
        && state.overlay != overlay_mode::continent && state.overlay != overlay_mode::population)
    {
        const entity_id pn_star = player_nation(w);
        const float visible_top    = mark_top - hit_r;
        const float visible_bottom = mark_bot + hit_r;
        const float base_r = std::clamp(hit_r * 0.42f, 7.0f, 14.0f);
        // Sorted (ascending nation id, the player's last so it draws on top), so
        // overlapping stars overdraw in one order for the capture harness.
        struct capital_mark { entity_id nation; int col, row; };
        std::vector<capital_mark> caps;
        for (const auto& [nid, nc] : w.nations)
        {
            if (nc.capital_tile == null_entity)
                continue;
            const auto ct = w.tiles.find(nc.capital_tile);
            if (ct == w.tiles.end() || ct->second.body != state.active_body)
                continue;
            if (!(survey_tile_visible(body.survey, gw, gh, ct->second.grid_x, ct->second.grid_y)
                  || god_view_lift))
                continue;
            caps.push_back({ nid, ct->second.grid_x, ct->second.grid_y });
        }
        std::sort(caps.begin(), caps.end(), [&](const capital_mark& a, const capital_mark& b) {
            // The player's last, so it draws on top.
            const bool ap = a.nation == pn_star, bp = b.nation == pn_star;
            return ap != bp ? bp : a.nation < b.nation;
        });
        for (const capital_mark& cm : caps)
        {
            const ImVec2 sc = to_screen(hex_local_centre(cm.col, cm.row, hex_size));
            if (sc.y < visible_top || sc.y > visible_bottom)
                continue;
            const bool  mine = cm.nation == pn_star;
            const float sr   = mine ? base_r * 1.3f : base_r;
            const ImU32 col  = palette::nation_colour(cm.nation);
            const int k_min = (period_px > 0.0f)
                ? static_cast<int>(std::ceil((visible_left  - sc.x - sr) / period_px)) : 0;
            const int k_max = (period_px > 0.0f)
                ? static_cast<int>(std::floor((visible_right - sc.x + sr) / period_px)) : 0;
            for (int k = k_min; k <= k_max; ++k)
            {
                const ImVec2 c{ sc.x + static_cast<float>(k) * period_px, sc.y };
                const int u0 = dl->VtxBuffer.Size;
                if (mine)
                {
                    // The seat's ring: a pale halo over a dark casing, outside the star.
                    dl->AddCircle(c, sr * 1.32f, IM_COL32(12, 16, 24, 200), 24, 3.5f);
                    dl->AddCircle(c, sr * 1.32f, IM_COL32(246, 240, 222, 255), 24, 1.8f);
                }
                // A PALE CASING, star-shaped, under the coloured one: many identity
                // colours are dark, and the glyph's dark outline alone vanished on dark
                // ground at the widest rung (measured in the first capture). The casing
                // is the outline rule's second ring, not a plate - it follows the star.
                icons::capital(dl, c, sr * 1.22f, IM_COL32(246, 240, 222, 235));
                icons::capital(dl, c, sr, col);
                upright(c, u0);
                ++state.capital_stars_drawn;
                state.capital_star_player = state.capital_star_player || mine;
            }
        }
    }

    // THE BUILD-PROGRESS CIRCLE (Ben, 2026-10-26; construction.md § The progress
    // circle): over every one of the player's sites under construction, a ring
    // filling clockwise from twelve o'clock with the days built over the days the
    // build takes, coloured by the quarter's rate (on schedule / stretched /
    // paused). Hovering it opens the site card (construction_panel.cpp), the
    // materials still to draw with "!" on a short good. Drawn whatever lens is up:
    // it is the site's own mark, not a lens. Sites walk in building-id order.
    //
    // UNITS DRAW OVER IT (Ben, 2026-11-22, BL-1722 (units over construction wheel)):
    // the circle draws here, before the unit counters, so a unit standing on a site
    // stays visible; and a counter under the pointer takes the hover from the circle,
    // so what is on top is what the pointer reads and what the press selects (a unit
    // marker already outranks everything else in the press path).
    state.construction_ui.site_marks.clear();
    entity_id site_circle_hover = null_entity;
    if (draw_r >= 5.0f)
    {
        const entity_id over_counter = state.overlay == overlay_mode::none
            ? resolve_marker_hit(state.marker_hit_zones, mouse_g, mouse) : null_entity;
        const bool counter_under_pointer = over_counter != null_entity
            && (w.units.count(over_counter) != 0 || w.wings.count(over_counter) != 0
                || w.ships.count(over_counter) != 0);
        std::vector<entity_id> sites;
        for (const auto& [bid, b] : w.buildings)
            if (b.ticks_remaining > 0 && is_player_owned(w, bid))
                sites.push_back(bid);
        std::sort(sites.begin(), sites.end());
        const float cr = std::clamp(draw_r * 0.42f, 5.0f, 13.0f);
        const float th = std::max(2.0f, cr * 0.32f);
        float best_d2 = (cr + 3.0f) * (cr + 3.0f);
        for (const entity_id bid : sites)
        {
            const building_component& b = w.buildings.at(bid);
            const auto tit = w.tiles.find(b.tile);
            if (tit == w.tiles.end() || tit->second.body != state.active_body)
                continue;
            const construction_site_reading rd = read_construction_site(w, reg, b);
            const ImU32 ink = ImGui::ColorConvertFloat4ToU32(construction_status_colour(rd.rd));
            const ImVec2 c0 = to_screen(hex_local_centre(tit->second.grid_x, tit->second.grid_y, hex_size));
            const int k_min = (period_px > 0.0f)
                ? static_cast<int>(std::ceil((visible_left  - c0.x) / period_px)) : 0;
            const int k_max = (period_px > 0.0f)
                ? static_cast<int>(std::floor((visible_right - c0.x) / period_px)) : 0;
            for (int k = k_min; k <= k_max; ++k)
            {
                const ImVec2 c{ c0.x + static_cast<float>(k) * period_px, c0.y };
                const int u0 = dl->VtxBuffer.Size;
                dl->AddCircleFilled(c, cr + th * 0.5f, IM_COL32(10, 12, 18, 200), 24);
                dl->AddCircle(c, cr, IM_COL32(70, 74, 86, 255), 24, th);
                if (rd.frac > 0.0f)
                {
                    constexpr float k_top = -1.5707964f; // twelve o'clock
                    dl->PathArcTo(c, cr, k_top, k_top + 6.2831853f * rd.frac,
                                  std::max(4, static_cast<int>(24.0f * rd.frac)));
                    dl->PathStroke(ink, ImDrawFlags_None, th);
                }
                upright(c, u0);
                const float dx = mouse_g.x - c.x, dy = mouse_g.y - c.y;
                if (!counter_under_pointer && dx * dx + dy * dy <= best_d2)
                {
                    best_d2 = dx * dx + dy * dy;
                    site_circle_hover = bid;
                }
                construction_controls::site_mark m;
                m.building   = bid;
                m.col        = tit->second.grid_x;
                m.row        = tit->second.grid_y;
                m.days_done  = rd.days_done;
                m.days_total = rd.days_total;
                const ImVec2 mv = view_pt(c); // after the camera
                m.x          = mv.x;
                m.y          = mv.y;
                m.r          = cr;
                state.construction_ui.site_marks.push_back(m);
            }
        }
    }

    // The unit counters, standing then marching, over the capital star and the
    // build-progress circle (BL-1722 (units over construction wheel)).
    for (const deferred_counter& uc : unit_counters_drawn)
    {
        const int u0 = dl->VtxBuffer.Size;
        icons::unit_counter(dl, uc.pos, uc.r, uc.fill, uc.count, uc.hp, uc.ready, uc.bars, uc.hovered);
        upright(uc.pos, u0);
    }

    // BL-1750: THE BATTLE MARKS, on their contact edges, over the counters either side.
    // A dark disc behind the blades so the mark reads as a press on any ground; a ring
    // when its viewer is open. Registered for the press (ground space, as hover asks).
    state.battle_marks.clear();
    for (const deferred_battle_mark& m : battle_marks_drawn)
    {
        const battle_viewer_state& bv = state.battle_viewer;
        const bool viewing = bv.open && bv.tile == m.b->tile && bv.attacker == m.b->attacker
                          && bv.defender == m.b->defender;
        const int u0 = dl->VtxBuffer.Size;
        dl->AddCircleFilled(m.pos, m.r * 1.25f, IM_COL32(14, 14, 18, 200));
        if (viewing)
            dl->AddCircle(m.pos, m.r * 1.25f, IM_COL32(255, 255, 255, 230), 0, 2.0f);
        icons::battle(dl, m.pos, m.r, m.col);
        upright(m.pos, u0);
        battle_mark_drawn bm;
        bm.pos      = m.pos;
        bm.screen   = view_pt(m.pos); // the camera's: a screen point
        stand_zone(m.pos, bm.stands, bm.shift);
        bm.r        = m.r * 1.3f;
        bm.tile     = m.b->tile;
        bm.attacker = m.b->attacker;
        bm.defender = m.b->defender;
        bm.province = m.b->province;
        bm.mine     = m.mine;
        state.battle_marks.push_back(bm);
    }

    // Trade-flow lens (BL-1222; LENSES.md § Trade-flow lens). Reads only the
    // player's own dispatcher record (`w.player_trade_flow`, written by
    // dispatch_convoys for the player corporation alone), so no rival shipment,
    // shelf export or refusal can appear (DISCOVERY.md § Competitor visibility).
    //
    // FLOWS: one arrow per (source market, destination market, good) the player
    // shipped within the trailing window, both ends on this body; width from the
    // window's mean units per tick. REFUSALS: a marker beside each market of this
    // body short of a good the player held in surplus and did not ship there,
    // coloured by the best class over its goods (the closest any good came).
    // The hover reads are resolved here and drawn after the input early-out.
    struct tf_arrow
    {
        entity_id     src, dest;
        std::uint16_t good;
        float         rate;   // mean units per tick over the window
        float         price;  // newest pass's destination price
    };
    struct tf_marker
    {
        entity_id market;
        std::vector<std::pair<std::uint16_t, trade_refusal>> goods; // best class per good
    };
    std::vector<tf_arrow>  tf_arrows;
    std::vector<tf_marker> tf_markers;
    float                  tf_max_rate = 0.0f;
    int                    tf_hover_arrow  = -1;
    int                    tf_hover_marker = -1;
    // THE HELD CORPORATION'S PASSES ONLY. Each pass is tagged with the corp it was
    // taken for; after a seat change the window still holds the corporation left
    // behind (now a rival), and drawing it would show that rival's flows as the
    // player's. So the lens reads nothing until the held corp's first pass.
    std::vector<const trade_flow_pass*> tf_passes;
    state.trade_flow_routed = state.trade_flow_unrouted = 0;
    state.tf_heads_drawn = state.tf_heads_in_dest_hex = state.tf_routes_end_at_centre = 0;
    state.tf_head_worst_r = 0.0f;
    if (state.overlay == overlay_mode::trade_flow)
        for (const trade_flow_pass& p : w.player_trade_flow)
            if ((p.corp == w.player_entity || p.corp == player_owner) && p.corp != null_entity) // BL-1406
                tf_passes.push_back(&p);
    if (state.overlay == overlay_mode::trade_flow && !tf_passes.empty())
    {
        const auto on_body = [&](entity_id m) {
            const auto it = w.markets.find(m);
            return it != w.markets.end() && it->second.body == state.active_body
                   && it->second.centre_tile != null_entity
                   && w.tiles.find(it->second.centre_tile) != w.tiles.end();
        };
        const auto centre_of = [&](entity_id m) {
            const tile_component& t = w.tiles.at(w.markets.at(m).centre_tile);
            return to_screen(hex_local_centre(t.grid_x, t.grid_y, hex_size));
        };

        // Aggregate the window, in a std::map so the draw order is fixed.
        const float passes = static_cast<float>(tf_passes.size());
        std::map<std::tuple<entity_id, entity_id, std::uint16_t>, std::pair<float, float>> agg;
        for (const trade_flow_pass* p : tf_passes)
            for (const trade_flow_shipment& s : p->shipments)
            {
                if (!on_body(s.source) || !on_body(s.dest))
                    continue;
                auto& e = agg[{s.source, s.dest, s.good}];
                e.first += s.units;
                e.second = s.price_d; // later passes overwrite: the newest price
            }
        for (const auto& [key, v] : agg)
        {
            const float rate = v.first / passes;
            tf_arrows.push_back({std::get<0>(key), std::get<1>(key), std::get<2>(key), rate,
                                 v.second});
            tf_max_rate = std::max(tf_max_rate, rate);
        }

        // Refusals from the NEWEST matching pass: "why not this pass", not a blend.
        {
            std::map<entity_id, tf_marker> by_market;
            for (const auto& [key, cls] : tf_passes.back()->best)
            {
                if (!on_body(key.first))
                    continue;
                tf_marker& m = by_market[key.first];
                m.market = key.first;
                m.goods.push_back({key.second, cls});
            }
            for (auto& [mid, m] : by_market)
            {
                // A market only carries a marker if some good there was NOT sent.
                const bool refused = std::any_of(m.goods.begin(), m.goods.end(), [](const auto& g) {
                    return g.second != trade_refusal::sent;
                });
                if (!refused)
                    continue;
                std::stable_sort(m.goods.begin(), m.goods.end(), [](const auto& a, const auto& b) {
                    return static_cast<int>(a.second) > static_cast<int>(b.second);
                });
                tf_markers.push_back(std::move(m));
            }
        }

        const float mkt_r   = std::max(3.0f, draw_r * 0.28f);
        const float inset   = mkt_r * 1.8f;
        const auto  seg_d2  = [](ImVec2 p, ImVec2 a, ImVec2 b) {
            const float vx = b.x - a.x, vy = b.y - a.y;
            const float l2 = vx * vx + vy * vy;
            float t = (l2 > 0.0f) ? ((p.x - a.x) * vx + (p.y - a.y) * vy) / l2 : 0.0f;
            t = std::clamp(t, 0.0f, 1.0f);
            const float dx = p.x - (a.x + t * vx), dy = p.y - (a.y + t * vy);
            return dx * dx + dy * dy;
        };
        float best_arrow_d2 = std::numeric_limits<float>::max();

        // ROUTED PATHS (Ben, 2026-10-26): a flow is drawn along the tiles its newest
        // shipment rides (state.tf_routes, update_trade_flow_routes) - its roads, its
        // lane, its rail - a few px right of the route so A->B and B->A read as two,
        // with chevrons down its length for direction and the head at the destination.
        // A flow with no route known keeps the straight arrow below, the fallback.
        const auto route_of = [&](const tf_arrow& f) -> const ui_state::trade_flow_route* {
            const auto it = std::lower_bound(
                state.tf_routes.begin(), state.tf_routes.end(), f,
                [](const ui_state::trade_flow_route& r, const tf_arrow& a) {
                    return std::tie(r.src, r.dest, r.good) < std::tie(a.src, a.dest, a.good);
                });
            return (it != state.tf_routes.end() && it->src == f.src && it->dest == f.dest
                    && it->good == f.good) ? &*it : nullptr;
        };
        std::vector<ImVec2> rpts, opts, shaft;
        // Trim @p len px off the END of polyline @p v, walking back along it.
        const auto trim_end = [](std::vector<ImVec2>& v, float len) {
            while (v.size() >= 2 && len > 0.0f)
            {
                ImVec2& b = v.back();
                const ImVec2 a = v[v.size() - 2];
                const float dx = b.x - a.x, dy = b.y - a.y;
                const float l = std::sqrt(dx * dx + dy * dy);
                if (l > len) { b = { b.x - dx / l * len, b.y - dy / l * len }; return; }
                len -= l;
                v.pop_back();
            }
        };
        for (std::size_t i = 0; i < tf_arrows.size(); ++i)
        {
            const tf_arrow& f = tf_arrows[i];
            if (f.src == f.dest)
                continue;
            const ui_state::trade_flow_route* rt = route_of(f);
            if (rt != nullptr)
            {
                // Tile centres, columns unwrapped tile to tile so a route across the
                // cylinder seam stays one continuous line.
                rpts.clear();
                int prev_col = 0;
                for (const entity_id tid : rt->tiles)
                {
                    const auto tit = w.tiles.find(tid);
                    if (tit == w.tiles.end())
                        continue;
                    int col = tit->second.grid_x;
                    if (!rpts.empty() && gw > 0)
                    {
                        while (col - prev_col > gw / 2) col -= gw;
                        while (prev_col - col > gw / 2) col += gw;
                    }
                    prev_col = col;
                    const ImVec2 p = to_screen(hex_local_centre(col, tit->second.grid_y, hex_size));
                    if (!rpts.empty() && std::fabs(p.x - rpts.back().x) + std::fabs(p.y - rpts.back().y) < 0.5f)
                        continue;
                    rpts.push_back(p);
                }
                if (rpts.size() >= 2)
                {
                    // One Chaikin pass: the centre chain rounds toward the curve the roads draw.
                    if (rpts.size() >= 3)
                    {
                        opts.clear();
                        opts.push_back(rpts.front());
                        for (std::size_t q = 0; q + 1 < rpts.size(); ++q)
                        {
                            const ImVec2 a = rpts[q], b = rpts[q + 1];
                            opts.push_back({ a.x * 0.75f + b.x * 0.25f, a.y * 0.75f + b.y * 0.25f });
                            opts.push_back({ a.x * 0.25f + b.x * 0.75f, a.y * 0.25f + b.y * 0.75f });
                        }
                        opts.push_back(rpts.back());
                        rpts.swap(opts);
                    }
                    const float wpx  = trade_flow_width(f.rate, tf_max_rate);
                    const float side = 2.0f + wpx * 0.5f;
                    // Offset right of travel, per vertex by its neighbours' direction -
                    // TAPERED TO NOTHING OVER THE LAST HOP AND A HALF (Ben, 2026-10-26:
                    // arrowheads ended on ordinary tiles). The head used to sit at the
                    // offset path's end trimmed back by the glyph inset: half a hex back
                    // and up to five px aside, so on the whole-body view - a hex a few
                    // px across - it landed on the tile before the market centre. Now
                    // the path runs into the centre tile's own centre.
                    const std::size_t n = rpts.size();
                    std::vector<float> to_end(n, 0.0f); // px along the path to its end
                    for (std::size_t q = n - 1; q-- > 0;)
                    {
                        const float dx = rpts[q + 1].x - rpts[q].x, dy = rpts[q + 1].y - rpts[q].y;
                        to_end[q] = to_end[q + 1] + std::sqrt(dx * dx + dy * dy);
                    }
                    const float taper = std::max(1.0f, hit_r * 1.5f * 1.732f);
                    opts.assign(n, ImVec2{});
                    for (std::size_t q = 0; q < n; ++q)
                    {
                        const ImVec2 a = rpts[q > 0 ? q - 1 : q], b = rpts[q + 1 < n ? q + 1 : q];
                        const float vx = b.x - a.x, vy = b.y - a.y;
                        const float l = std::sqrt(vx * vx + vy * vy);
                        const float nx = l > 0.0f ? -vy / l : 0.0f, ny = l > 0.0f ? vx / l : 0.0f;
                        const float sd = side * std::clamp(to_end[q] / taper, 0.0f, 1.0f);
                        opts[q] = { rpts[q].x + nx * sd, rpts[q].y + ny * sd };
                    }
                    // Trim the START clear of the source market; the END is not trimmed,
                    // so the tip is the destination centre.
                    std::reverse(opts.begin(), opts.end());
                    trim_end(opts, inset);
                    std::reverse(opts.begin(), opts.end());
                }
                if (rpts.size() >= 2 && opts.size() >= 2)
                {
                    const float wpx  = trade_flow_width(f.rate, tf_max_rate);
                    // The head is sized to the drawn hex as well as the width, so all of it
                    // - tip on the centre, base 0.7 of a radius back - is inside that tile.
                    const float head = std::min(5.0f + wpx, 0.7f * hit_r);
                    const ImVec2 tip = opts.back();
                    shaft = opts;
                    trim_end(shaft, head);
                    if (shaft.size() < 2)
                        shaft = { opts.front(), opts.back() };
                    const ImVec2 se = shaft.back();
                    float hx = tip.x - se.x, hy = tip.y - se.y;
                    const float hl = std::sqrt(hx * hx + hy * hy);
                    if (hl > 0.0f) { hx /= hl; hy /= hl; } else { hx = 1.0f; hy = 0.0f; }
                    const float hnx = -hy, hny = hx;

                    // WHERE THE HEAD LANDED, for the verify hook: its tip and the middle
                    // of its base against the destination centre's hex (inside the
                    // inscribed circle, 0.866 of the drawn hex radius).
                    {
                        ImVec2 dc = centre_of(f.dest);
                        if (period_px > 0.0f)
                            dc.x += period_px * std::round((tip.x - dc.x) / period_px);
                        const auto in_r = [&](ImVec2 q) {
                            const float dx = q.x - dc.x, dy = q.y - dc.y;
                            return std::sqrt(dx * dx + dy * dy) / std::max(1.0f, hit_r);
                        };
                        const float tr = in_r(tip), br = in_r(se);
                        ++state.tf_heads_drawn;
                        if (tr <= 0.866f && br <= 0.866f)
                            ++state.tf_heads_in_dest_hex;
                        state.tf_head_worst_r = std::max(state.tf_head_worst_r, std::max(tr, br));
                        if (!rt->tiles.empty() && rt->tiles.back() == w.markets.at(f.dest).centre_tile)
                            ++state.tf_routes_end_at_centre;
                    }

                    float lo = opts[0].x, hi = opts[0].x;
                    for (const ImVec2& p : opts) { lo = std::min(lo, p.x); hi = std::max(hi, p.x); }
                    const int k_min = (period_px > 0.0f)
                        ? static_cast<int>(std::ceil((visible_left  - hi) / period_px)) : 0;
                    const int k_max = (period_px > 0.0f)
                        ? static_cast<int>(std::floor((visible_right - lo) / period_px)) : 0;
                    const float every = std::max(36.0f, wpx * 10.0f); // a chevron every ~10 widths
                    const float cs    = 2.5f + wpx * 0.6f;
                    const float hit   = std::max(5.0f, wpx * 0.5f + 3.0f);
                    for (int k = k_min; k <= k_max; ++k)
                    {
                        const float off = static_cast<float>(k) * period_px;
                        for (ImVec2& p : shaft) p.x += off; // this copy, put back below
                        dl->AddPolyline(shaft.data(), static_cast<int>(shaft.size()),
                                        IM_COL32(10, 12, 18, 170), ImDrawFlags_None, wpx + 2.0f);
                        dl->AddPolyline(shaft.data(), static_cast<int>(shaft.size()),
                                        palette::trade_flow_arrow, ImDrawFlags_None, wpx);
                        // DIRECTION DOWN THE LENGTH: dark chevrons on the shaft.
                        float run = every * 0.5f;
                        for (std::size_t q = 0; q + 1 < shaft.size(); ++q)
                        {
                            const ImVec2 a = shaft[q], b = shaft[q + 1];
                            const float dx = b.x - a.x, dy = b.y - a.y;
                            const float l = std::sqrt(dx * dx + dy * dy);
                            if (!(l > 0.0f))
                                continue;
                            const float ux = dx / l, uy = dy / l;
                            while (run <= l)
                            {
                                const ImVec2 c{ a.x + ux * run, a.y + uy * run };
                                const ImVec2 chev[3] = {
                                    { c.x - ux * cs - uy * cs, c.y - uy * cs + ux * cs },
                                    { c.x + ux * cs * 0.4f,    c.y + uy * cs * 0.4f },
                                    { c.x - ux * cs + uy * cs, c.y - uy * cs - ux * cs } };
                                dl->AddPolyline(chev, 3, IM_COL32(10, 12, 18, 210), ImDrawFlags_None, 1.6f);
                                run += every;
                            }
                            run -= l;
                        }
                        const ImVec2 t2{ tip.x + off, tip.y };
                        const ImVec2 e2{ se.x + off, se.y };
                        const float hw = std::max(head * 0.6f, wpx * 0.75f);
                        dl->AddTriangleFilled(t2, { e2.x + hnx * hw, e2.y + hny * hw },
                                              { e2.x - hnx * hw, e2.y - hny * hw }, palette::trade_flow_arrow);
                        for (std::size_t q = 0; q + 1 < shaft.size(); ++q)
                        {
                            const float d2 = seg_d2(mouse_g, shaft[q], shaft[q + 1]);
                            if (d2 <= hit * hit && d2 < best_arrow_d2)
                            {
                                best_arrow_d2  = d2;
                                tf_hover_arrow = static_cast<int>(i);
                            }
                        }
                        for (ImVec2& p : shaft) p.x -= off;
                    }
                    ++state.trade_flow_routed;
                    continue;
                }
            }
            ++state.trade_flow_unrouted;
            const ImVec2 a0 = centre_of(f.src);
            ImVec2       b0 = centre_of(f.dest);
            if (period_px > 0.0f)
            {
                float dx = b0.x - a0.x;
                dx -= period_px * std::round(dx / period_px);
                b0.x = a0.x + dx;
            }
            const float vx = b0.x - a0.x, vy = b0.y - a0.y;
            const float len = std::sqrt(vx * vx + vy * vy);
            if (len <= 2.0f * inset)
                continue;
            const float ux = vx / len, uy = vy / len;
            const float nx = -uy, ny = ux;
            const float wpx  = trade_flow_width(f.rate, tf_max_rate);
            const float side = 2.0f + wpx * 0.5f;
            const float head = 5.0f + wpx;

            const float lo = std::min(a0.x, b0.x), hi = std::max(a0.x, b0.x);
            const int k_min = (period_px > 0.0f)
                ? static_cast<int>(std::ceil((visible_left  - hi) / period_px)) : 0;
            const int k_max = (period_px > 0.0f)
                ? static_cast<int>(std::floor((visible_right - lo) / period_px)) : 0;
            for (int k = k_min; k <= k_max; ++k)
            {
                const float  off = static_cast<float>(k) * period_px;
                const ImVec2 a{ a0.x + off + ux * inset + nx * side, a0.y + uy * inset + ny * side };
                const ImVec2 b{ b0.x + off - ux * inset + nx * side, b0.y - uy * inset + ny * side };
                const ImVec2 shaft_end{ b.x - ux * head, b.y - uy * head };
                dl->AddLine(a, shaft_end, IM_COL32(10, 12, 18, 170), wpx + 2.0f);
                dl->AddLine(a, shaft_end, palette::trade_flow_arrow, wpx);
                const float hw = head * 0.6f;
                dl->AddTriangleFilled(b,
                                      { shaft_end.x + nx * hw, shaft_end.y + ny * hw },
                                      { shaft_end.x - nx * hw, shaft_end.y - ny * hw },
                                      palette::trade_flow_arrow);
                const float d2 = seg_d2(mouse_g, a, b);
                const float hit = std::max(5.0f, wpx * 0.5f + 3.0f);
                if (d2 <= hit * hit && d2 < best_arrow_d2)
                {
                    best_arrow_d2  = d2;
                    tf_hover_arrow = static_cast<int>(i);
                }
            }
        }

        // Refusal markers, up-right of the market glyph so the glyph stays legible.
        const float mr = std::max(4.0f, mkt_r * 0.9f);
        for (std::size_t i = 0; i < tf_markers.size(); ++i)
        {
            const tf_marker& m = tf_markers[i];
            int best = -1;
            for (const auto& g : m.goods)
                if (g.second != trade_refusal::sent)
                    best = std::max(best, static_cast<int>(g.second));
            if (best < 0 || best >= k_trade_refusal_count)
                continue;
            const ImVec2 c0 = centre_of(m.market);
            const ImVec2 at0{ c0.x + mkt_r * 1.7f, c0.y - mkt_r * 1.7f };
            const int k_min = (period_px > 0.0f)
                ? static_cast<int>(std::ceil((visible_left  - at0.x) / period_px)) : 0;
            const int k_max = (period_px > 0.0f)
                ? static_cast<int>(std::floor((visible_right - at0.x) / period_px)) : 0;
            for (int k = k_min; k <= k_max; ++k)
            {
                const ImVec2 at{ at0.x + static_cast<float>(k) * period_px, at0.y };
                dl->AddCircleFilled(at, mr + 1.5f, IM_COL32(10, 12, 18, 235), 14);
                dl->AddCircleFilled(at, mr, palette::trade_refusal_colour[best], 14);
                const float dx = mouse_g.x - at.x, dy = mouse_g.y - at.y;
                if (dx * dx + dy * dy <= (mr + 3.0f) * (mr + 3.0f))
                    tf_hover_marker = static_cast<int>(i);
            }
        }
        // A marker is the smaller target, so it wins a tie with an arrow under it.
        if (tf_hover_marker >= 0)
            tf_hover_arrow = -1;
    }
    state.trade_flow_arrows  = static_cast<int>(tf_arrows.size());
    state.trade_flow_markers = static_cast<int>(tf_markers.size());
    state.trade_flow_passes  = static_cast<int>(tf_passes.size());

    // UNIT ORDERS (BL-1443; SELECTION.md § Right-click orders). With the player's
    // own unit or group selected, the hovered hex says what a right-click would
    // do: a green outline to move, a red one with the battle glyph to attack, an
    // orange one to declare hostility and attack — and a line at the cursor says
    // it in words. The armed March pick (BL-575) shows the same green outline,
    // since its click now names the tile too. Reads only; the press is below.
    const std::vector<entity_id> order_units =
        (state.construction.active || state.construction.road_arm_tile != null_entity)
            ? std::vector<entity_id>{}
            : order_units_of(w, state);
    unit_order_target order_target;
    if (have_hover && hovered_tile != null_entity)
    {
        if (state.pending_march_unit != null_entity)
        {
            const std::vector<entity_id> armed{ state.pending_march_unit };
            order_target = resolve_unit_order(w, armed, hovered_tile);
            if (order_target.kind != 0)
                order_target.kind = 1; // the pick's own green: the card press marches
        }
        else
        {
            order_target = resolve_unit_order(w, order_units, hovered_tile);
        }
    }
    // While the declaration is open it owns the canvas's clicks: no order preview.
    if (state.diplomacy.declare_target != null_entity)
        order_target = unit_order_target{};
    // The goal pick's hover: a possible goal says what a click does.
    uint32_t goal_hover = 0;
    if (state.diplomacy.declare_target != null_entity && have_hover && hovered_tile != null_entity)
    {
        const uint32_t gp = w.provinces.province_of(hovered_tile);
        const auto& cands = state.diplomacy.goal_candidates;
        if (gp != 0 && std::binary_search(cands.begin(), cands.end(), gp))
        {
            goal_hover = gp;
            const auto& goals = state.diplomacy.goals;
            const bool on   = std::find(goals.begin(), goals.end(), gp) != goals.end();
            const bool full = !on && goals.size() >= k_war_goals_max;
            const char* line = on ? "Click: remove this goal"
                             : full ? "Three goals already: remove one first"
                                    : "Click: make this province a goal";
            const ImU32 oc = on ? palette::war_goal_chosen : palette::war_goal_candidate;
            ImDrawList* fdl = ImGui::GetForegroundDrawList();
            const ImVec2 ts  = ImGui::CalcTextSize(line);
            const float  pad = 4.0f;
            const ImVec2 tl { mouse.x + 16.0f, mouse.y + 16.0f };
            const ImVec2 br { tl.x + ts.x + pad * 2.0f, tl.y + ts.y + pad * 2.0f };
            fdl->AddRectFilled(tl, br, IM_COL32(18, 18, 24, 235), 3.0f);
            fdl->AddRect(tl, br, oc, 3.0f, 0, 1.5f);
            fdl->AddText({ tl.x + pad, tl.y + pad }, IM_COL32(230, 230, 235, 255), line); // fit-exempt: the card is sized to its measured text
        }
    }
    state.unit_order_hover = order_target.kind;
    if (order_target.kind != 0)
    {
        const ImU32 oc = (order_target.kind == 1 || order_target.kind == 4) ? palette::order_move
                       : order_target.kind == 2 ? palette::order_attack
                                                : palette::order_declare;
        for (int s = 0; s < 6; ++s)
            dl->AddLine(hover_verts[s], hover_verts[(s + 1) % 6], oc, 3.0f);
        if (order_target.kind == 2 || order_target.kind == 3)
        {
            float gx = 0.0f, gy = 0.0f;
            for (const ImVec2& v : hover_verts) { gx += v.x; gy += v.y; }
            icons::battle(dl, {gx / 6.0f, gy / 6.0f - draw_r * 0.30f},
                          std::max(4.0f, draw_r * 0.34f), oc);
        }

        char line[160];
        const char* who = (order_target.nation != null_entity)
                        ? owner_display_name(w, order_target.nation) : nullptr;
        if (who == nullptr) who = "them";
        if (state.pending_march_unit != null_entity)
            std::snprintf(line, sizeof line, "Click: march here");
        else if (order_target.kind == 1)
            std::snprintf(line, sizeof line, "Right-click: move");
        else if (order_target.kind == 4)
            std::snprintf(line, sizeof line, "Right-click: break off, back aboard");
        else if (order_target.kind == 2)
            std::snprintf(line, sizeof line, "Right-click: attack %s", who);
        else
            std::snprintf(line, sizeof line, "Right-click: declare hostility and attack %s", who);
        ImDrawList* fdl = ImGui::GetForegroundDrawList();
        const ImVec2 ts  = ImGui::CalcTextSize(line);
        const float  pad = 4.0f;
        const ImVec2 tl { mouse.x + 16.0f, mouse.y + 16.0f };
        const ImVec2 br { tl.x + ts.x + pad * 2.0f, tl.y + ts.y + pad * 2.0f };
        fdl->AddRectFilled(tl, br, IM_COL32(18, 18, 24, 235), 3.0f);
        fdl->AddRect(tl, br, oc, 3.0f, 0, 1.5f);
        fdl->AddText({ tl.x + pad, tl.y + pad }, IM_COL32(230, 230, 235, 255), line); // fit-exempt: the card is sized to its measured text
    }

    // WING ASSIGNMENT (BL-1450; military.md § Grouped by theatre). With the
    // player's own wing selected, the hovered province says what a right-click
    // would do: assign it on the wing's current mission (its outline in the air
    // colour), or why the seam refuses — out of range with the distance and the
    // wing's range, not hostile for a bombing mission, eight already assigned.
    // `preview_wing_assign` reads `air_mission_check`, so the line cannot
    // disagree with the press. Reads only; the press is below.
    state.wing.hover_kind     = 0;
    state.wing.hover_province = 0;
    state.wing.hover_text.clear();
    wing_assign_preview wing_preview;
    const bool wing_orders = !state.construction.active
                          && state.construction.road_arm_tile == null_entity
                          && state.pending_march_unit == null_entity
                          && state.overlay == overlay_mode::none
                          && wing_is_players(w, state.selected_entity);
    if (wing_orders && have_hover && hovered_tile != null_entity)
    {
        const uint32_t pid = w.provinces.province_of(hovered_tile);
        wing_preview = preview_wing_assign(w, reg, state, state.selected_entity, pid);
        state.wing.hover_kind     = wing_preview.kind;
        state.wing.hover_province = pid;
        state.wing.hover_text     = wing_preview.text;
    }
    // SHIP ORDERS (BL-1534; military.md § Ships on the map): the same line for the selected
    // ship: a sea province joins a warship's zone, a coast is where a transport lands.
    // `preview_ship_order` reads the seam's own checks. Reads only; the press is below.
    state.ship.hover_kind = 0;
    state.ship.hover_text.clear();
    ship_order_preview ship_preview;
    if (!state.construction.active && state.construction.road_arm_tile == null_entity
        && state.pending_march_unit == null_entity && state.overlay == overlay_mode::none
        && ship_is_players(w, state.selected_entity) && have_hover && hovered_tile != null_entity)
    {
        ship_preview = preview_ship_order(w, reg, state, state.selected_entity, hovered_tile);
        state.ship.hover_kind = ship_preview.kind;
        state.ship.hover_text = ship_preview.text;
    }
    if (wing_preview.kind != 0 || ship_preview.kind != 0)
    {
        const bool  is_ship = ship_preview.kind != 0;
        const bool  order   = (is_ship ? ship_preview.kind : wing_preview.kind) == 1;
        const ImU32 oc = !order ? palette::air_refused : is_ship ? palette::sea_assigned : palette::air_assigned;
        for (int s = 0; s < 6; ++s)
            dl->AddLine(hover_verts[s], hover_verts[(s + 1) % 6], oc, 3.0f);
        ImDrawList*  fdl = ImGui::GetForegroundDrawList();
        const char*  txt = is_ship ? ship_preview.text.c_str() : wing_preview.text.c_str();
        const ImVec2 ts  = ImGui::CalcTextSize(txt);
        const float  pad = 4.0f;
        const ImVec2 tl { mouse.x + 16.0f, mouse.y + 16.0f };
        const ImVec2 br { tl.x + ts.x + pad * 2.0f, tl.y + ts.y + pad * 2.0f };
        fdl->AddRectFilled(tl, br, IM_COL32(18, 18, 24, 235), 3.0f);
        fdl->AddRect(tl, br, oc, 3.0f, 0, 1.5f);
        fdl->AddText({ tl.x + pad, tl.y + pad }, IM_COL32(230, 230, 235, 255), txt); // fit-exempt: the card is sized to its measured text
    }

    // Building-placement ghost preview. When construction mode is active and a tile
    // is hovered, draw a translucent-intent marker of the chosen building type at the
    // hovered copy's centre, tinted green when the placement-rules seam accepts the
    // tile and red when it rejects it. The marker reads placement_rules::can_place
    // and mutates nothing — the click below is what enqueues the build. The
    // hovered copy's centre is the centroid of its six vertices (the wrap copy the
    // cursor actually resolved to); the marker radius mirrors the built-marker pass.
    if (have_hover && state.construction.active)
    {
        float gx = 0.0f, gy = 0.0f;
        for (const ImVec2& v : hover_verts)
        {
            gx += v.x;
            gy += v.y;
        }
        gx /= 6.0f;
        gy /= 6.0f;

        const float mr = std::max(3.0f, draw_r * kBuiltSilhouetteScale);

        // Full world-level check (coastal / launchpad, not just terrain) so the
        // ghost is red — and the reason legible — *before* the click, not after
        // construct_building refuses it (BL-071).
        const placement_rules::placement_result pr = placement_rules::can_place_in_world(
            w, hovered_tile, state.construction.type, state.construction.target,
            // BL-1406: the player's actor is named, so the own-ground gate (NATIONS.md
            // § Own ground) and the tech gate turn the ghost red before the click.
            state.max_logistics_reach, player_actor(w),
            reg.placement_gate_for(state.construction.type, state.construction.pending_recipe));
        const ImU32 ghost_col = pr ? palette::positive : palette::negative;

        // BL-429: only the extraction target is known here (armed placement mode
        // carries no recipe field, verify_api.cpp being its one setter today) — a
        // processing ghost falls through to the generic square, same as before
        // this item.
        icons::building(dl, {gx, gy}, mr, state.construction.type, state.construction.target, ghost_col);

        // 'Why not here': the rejection reason follows the cursor while build mode
        // is armed, sat just below the ghost with a dark backdrop for contrast.
        if (!pr)
        {
            const char* why = pr.message();
            const ImVec2 tsz = ImGui::CalcTextSize(why);
            const ImVec2 tp{gx - tsz.x * 0.5f, gy + mr + 3.0f};
            dl->AddRectFilled({tp.x - 3.0f, tp.y - 1.0f},
                              {tp.x + tsz.x + 3.0f, tp.y + tsz.y + 1.0f},
                              IM_COL32(0, 0, 0, 180), 2.0f);
            dl->AddText(tp, palette::negative, why); // fit-exempt: legend box sized to its measured entries (container 2)
        }
    }

    if (g3d)
        dl->PopClipRect();
    dl->PopClipRect();

    // The active lens's key, in the ONE lens chrome region (BL-602): the minimap's
    // header, top right. Drawn unclipped and BEFORE the input early-out, so it shows in
    // headless captures too.
    //
    // Neither family takes a position argument any more, and that is the change. Every
    // key asks `ui::lens_chrome_rect` where it goes, so there is nothing here for a
    // future edit to leave un-updated — the same rule shell_metrics.hpp exists to
    // enforce on the rest of the shell. The Continent key drops its foreground-list
    // special case with the move (see begin_lens_key).
    //
    // The Country row is absent rather than pending: BL-601 retired that lens in the
    // same sprint, and its key with it.
    //
    // The key is screen chrome on the canvas's own draw list: its vertices
    // are cut out of the camera (the 3D finish leaves them where they are).
    v_key_start = dl->VtxBuffer.Size;
    // THE RETURN OVER THE TILE (Ben, 2026-11-09): the table's own Net, in green, in the
    // chrome range so the camera leaves the digits upright. Only where the figure
    // fits the hex: at a coarser rung the wash alone reads.
    state.site_finder.net_labels.clear();
    for (const site_net_label& lab : site_net_labels)
    {
        const std::string txt = fmt::abbreviate(static_cast<double>(lab.net));
        const ImVec2 ts = ImGui::CalcTextSize(txt.c_str());
        if (ts.x + 4.0f > draw_r * 1.73f)
            continue;
        state.site_finder.net_labels.push_back(txt); // the text as drawn, never where
        const ImVec2 lp = view_pt({ lab.x, lab.y });
        if (g3d && !gfx::slice::in_sight(canon_of_flat({ lab.x, lab.y }).x, canon_of_flat({ lab.x, lab.y }).y))
            continue;
        const float y = lp.y - draw_r * 0.42f;
        const ImVec2 at{lp.x - ts.x * 0.5f, y - ts.y * 0.5f};
        dl->AddRectFilled({at.x - 2.0f, at.y}, {at.x + ts.x + 2.0f, at.y + ts.y}, IM_COL32(8, 14, 10, 170), 2.0f);
        dl->AddText(at, palette::positive, txt.c_str()); // fit-exempt: the guard above is the fit
    }
    if (state.overlay == overlay_mode::resource)
        draw_resource_key(w, state);
    else if (state.overlay == overlay_mode::market)
        draw_market_key(w, state, market_catchment_colour);
    else if (state.overlay == overlay_mode::population)
        draw_population_key(dl, state);
    else if (state.overlay == overlay_mode::scarcity)
        draw_scarcity_key(dl, state);
    else if (state.overlay == overlay_mode::continent)
        draw_continent_key(dl, state, plates);
    else if (state.overlay == overlay_mode::nations)
        draw_nations_key(w, state, raster);
    // BL-606's key joins the same one chrome home. It was authored against the
    // old flush-left anchor and needed the FOREGROUND draw list plus an opaque
    // fill to float over the always-open Selection band; Sprint 17b's minimap-
    // header region removes the collision the workaround existed for, so the
    // key draws on the ordinary list like every other legend.
    else if (state.overlay == overlay_mode::throughput)
    {
        ImVec2 tat{ -1.0f, -1.0f };
        float  tw = 0.0f;
        draw_throughput_key(dl, state, &tat, &tw);
        if (tw > 0.0f)
            draw_logistics_network_toggle(state, tat, tw);
    }
    else if (state.overlay == overlay_mode::reach)
        draw_reach_key(w, reach_links, state);
    else if (state.overlay == overlay_mode::supply_routes)
        draw_supply_routes_key(w, supply_edges, state);
    else if (state.overlay == overlay_mode::trade_flow)
        draw_trade_flow_key(dl, state, tf_max_rate, static_cast<int>(tf_arrows.size()),
                            static_cast<int>(tf_markers.size()));
    v_key_end = dl->VtxBuffer.Size;

    // THE DECLARE CONFIRM RETIRED (ledgers/diplomacy.md § The declaration): a
    // right-click attack on a nation the player is not hostile to now opens the
    // Diplomacy ledger's declaration with the attacked province chosen - goals,
    // justifications and the price before anything is sent - rather than a
    // one-line confirm that declared blind. See the right-click block below.

    // THE DRAG (BL-1508; SELECTION.md § The dragged group). The press that opens it is in
    // the click path below; here it is drawn and ended, ahead of the input gate, so a band
    // let go over a panel still ends. Every own counter inside the box joins the group;
    // Shift adds to the group already held, and a shift-press with no drag adds the own
    // counter under it. A drag over nothing of the player's leaves what the press selected.
    if (state.unit_drag.pressed)
    {
        const ImVec2 g0 = ground_pt({ state.unit_drag.x0, state.unit_drag.y0 });
        const float mdx = mouse.x - state.unit_drag.x0, mdy = mouse.y - state.unit_drag.y0;
        if (mdx * mdx + mdy * mdy > 36.0f)
            state.unit_drag.band = true; // six pixels: a shaky press stays a press
        const ImVec2 bmin{ std::min(g0.x, mouse_g.x), std::min(g0.y, mouse_g.y) };
        const ImVec2 bmax{ std::max(g0.x, mouse_g.x), std::max(g0.y, mouse_g.y) };
        if (state.unit_drag.band)
        {
            dl->AddRectFilled(bmin, bmax, IM_COL32(120, 190, 255, 36));
            dl->AddRect(bmin, bmax, palette::selection, 0.0f, 0, 1.5f);
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            std::set<entity_id> gathered;
            bool any = false;
            for (const marker_hit_zone& hz : state.marker_hit_zones)
            {
                if (hz.kind != marker_hit_zone::kind::unit)
                    continue;
                const auto uit = w.units.find(hz.id);
                if (uit == w.units.end() || !is_player_side(w, uit->second.owner))
                    continue;
                bool in = false;
                if (state.unit_drag.band)
                    in = hz.centre.x >= bmin.x && hz.centre.x <= bmax.x
                      && hz.centre.y >= bmin.y && hz.centre.y <= bmax.y;
                else if (state.unit_drag.shift)
                {
                    const ImVec2 zm = zone_cursor(hz.stands, hz.shift);
                    const float dx = zm.x - hz.centre.x, dy = zm.y - hz.centre.y;
                    in = dx * dx + dy * dy <= hz.radius * hz.radius;
                }
                if (!in)
                    continue;
                any = true;
                const std::vector<entity_id> members = counter_units(hz.id);
                gathered.insert(members.begin(), members.end());
            }
            if (any)
            {
                if (state.unit_drag.shift)
                    for (const entity_id uid : order_units_of(w, state))
                        gathered.insert(uid);
                state.clear_battle_selection();
                state.clear_lens_region_selection();
                state.clear_front_selection();
                state.selected_province    = 0u;
                state.selection_cycle_tile = null_entity;
                state.selected_units.assign(gathered.begin(), gathered.end());
                state.selection_army_group = null_entity; // BL-1737: a drag is not an army group
                state.selected_entity      = state.selected_units.front();
                state.selection_unit_group = state.selected_units.size() > 1;
                state.province_sync_entity = state.selected_entity;
                if (state.selected_units.size() < 2)
                    state.selected_units.clear();
            }
            state.unit_drag = {};
        }
    }

    if (!input_enabled)
    {
        apply_camera();
        return;
    }

    // Trade-flow lens hover (BL-1222). An immediate read at the cursor, like the
    // border band's below: an arrow or a marker is not an entity, so the
    // entity-keyed glance card has nothing to hold; under this lens the ground
    // carries no structure, so that card never competes for the slot.
    if (tf_hover_arrow >= 0 || tf_hover_marker >= 0)
    {
        std::string text;
        char line[160];
        if (tf_hover_arrow >= 0)
        {
            const tf_arrow& f = tf_arrows[static_cast<std::size_t>(tf_hover_arrow)];
            const char* good = presentation_of(static_cast<resource_type>(f.good)).name;
            std::snprintf(line, sizeof line, "%s  %.3g units/tick\nlanded price %.2f\n%s -> %s",
                          good, f.rate, f.price, market_city_name(w, f.src).c_str(),
                          market_city_name(w, f.dest).c_str());
            text = line;
        }
        else
        {
            const tf_marker& m = tf_markers[static_cast<std::size_t>(tf_hover_marker)];
            text = market_city_name(w, m.market) + " - short; your surplus:";
            for (const auto& [good, cls] : m.goods)
            {
                const char* gname = presentation_of(static_cast<resource_type>(good)).name;
                const char* cname = (cls == trade_refusal::sent)
                                        ? "sent"
                                        : k_trade_refusal_name[static_cast<int>(cls)];
                std::snprintf(line, sizeof line, "\n%s: %s", gname, cname);
                text += line;
            }
        }
        ImDrawList* fdl = ImGui::GetForegroundDrawList();
        const ImVec2 ts  = ImGui::CalcTextSize(text.c_str());
        const float  pad = 5.0f;
        const ImVec2 tip = g3d ? mouse : mouse_g;
        const ImVec2 tl { tip.x + 14.0f, tip.y + 14.0f };
        const ImVec2 br { tl.x + ts.x + pad * 2.0f, tl.y + ts.y + pad * 2.0f };
        const ImU32  edge = (tf_hover_marker >= 0) ? palette::neutral : palette::trade_flow_arrow;
        fdl->AddRectFilled(tl, br, IM_COL32(18, 18, 24, 235), 3.0f);
        fdl->AddRect(tl, br, edge, 3.0f, 0, 1.5f);
        fdl->AddText({ tl.x + pad, tl.y + pad }, IM_COL32(230, 230, 235, 255), text.c_str()); // fit-exempt: the card is sized to its measured text
    }

    // The progress circle's site card (Ben, 2026-10-26), at once, like the
    // trade-flow read above: the circle is the site's mark, and the materials it
    // still needs are what pointing at it asks.
    if (site_circle_hover != null_entity && mouse.x >= grid_area_origin.x
        && mouse.x <= grid_area_origin.x + grid_area_size.x
        && mouse.y >= grid_area_origin.y && mouse.y <= grid_area_origin.y + grid_area_size.y)
        construction_site_card(w, reg, site_circle_hover, state);
    else
        site_circle_hover = null_entity;

    // The border band's hover read (BL-601). Ben's ruling asked for a read that
    // NAMES the nation before the click commits - a corridor the player cannot
    // see is a click they cannot predict, and the band's own colour says "a
    // nation" without saying which.
    //
    // Deliberately NOT the glance-then-stick hover card below: that card waits
    // out an appear delay by design, and a target that only announces itself
    // after a dwell fails the "before the click commits" test. This is an
    // immediate label at the cursor, on the foreground list so the always-open
    // Selection band cannot bury it.
    //
    // Written against the general resolver, so a second structure kind names
    // itself here by extending the switch, not by adding a branch.
    {
        structure_kind hk = structure_kind::nation;
        const entity_id hovered_structure =
            resolve_structure_hit(state.structure_hit_zones, mouse_g.x, mouse_g.y, &hk);
        const char* label = nullptr;
        ImU32       label_col = palette::neutral;
        // A FRONT under the pointer names itself instead (BL-1427): the press
        // there takes the front, so the read says so before the click commits.
        std::string front_label;
        if (state.hovered_front_key != null_entity)
        {
            if (const front_view* fv = front_by_key(w, player_owner, state.hovered_front_key))
            {
                const int n = static_cast<int>(front_units(w, player_owner, fv->f.key).size());
                front_label = "Front: " + fv->label + " \xc2\xb7 " + std::to_string(n)
                            + (n == 1 ? " unit" : " units");
                label       = front_label.c_str();
                label_col   = front_stance_colour(stance_toward(w, player_owner, fv->f.neighbour));
            }
        }
        else if (hovered_structure != null_entity && hk == structure_kind::nation)
        {
            if (const auto nit = w.nations.find(hovered_structure); nit != w.nations.end())
            {
                label     = nit->second.name.c_str();
                label_col = palette::nation_colour(hovered_structure);
            }
        }
        if (label != nullptr && label[0] != '\0')
        {
            ImDrawList* fdl = ImGui::GetForegroundDrawList();
            const ImVec2 ts  = ImGui::CalcTextSize(label);
            const float  pad = 5.0f;
            // Positioned at the GROUND-space cursor: the camera squash maps it
            // back onto the real one (BL-737).
            const ImVec2 tl { (g3d ? mouse : mouse_g).x + 14.0f, (g3d ? mouse : mouse_g).y + 14.0f };
            const ImVec2 br { tl.x + ts.x + pad * 2.0f, tl.y + ts.y + pad * 2.0f };
            fdl->AddRectFilled(tl, br, IM_COL32(18, 18, 24, 235), 3.0f);
            fdl->AddRect(tl, br, label_col, 3.0f, 0, 1.5f);
            fdl->AddText({ tl.x + pad, tl.y + pad }, IM_COL32(230, 230, 235, 255), label);
        }
    }

    // Hover-card (BL-060, BL-020). Resolve the hovered entity in marker-priority
    // order (unit > building > tile — mirroring click priority). Track
    // stable hover ticks and show the lens-contextual "why not what" card after
    // kHoverAppearDelaySec of rest on the same entity.
    {
        // Resolve the highest-priority entity under the cursor (shared with the
        // click path below — resolve_marker_hit, BL-362).
        const entity_id marker_hover =
            resolve_marker_hit(state.marker_hit_zones, mouse_g, mouse);

        // A built tile resolves to its BUILDING across the whole hex, not just inside
        // the glyph's radius: once a tile carries an installation, the installation is
        // what is there. The tile beneath it is no longer separately reachable.
        entity_id tile_bld = null_entity;
        if (hovered_tile != null_entity)
            if (const auto tb = tile_to_bld.find(hovered_tile); tb != tile_to_bld.end())
                tile_bld = tb->second;
        // ...and on a tile standing several stacks, to the stack whose STRUCTURE stands
        // nearest the pointer (TOOLTIP.md, Ben 2026-11-20): the slot layout the bake
        // stood them by, read off the same snapshot, so each structure can be hovered.
        // `hover_offset` is the cursor less the hex centre in ground px, and `hit_r` the
        // hex circumradius there - one canonical unit.
        if (tile_bld != null_entity && gview.src && gview.body == state.active_body && hit_r > 0.0f)
        {
            const tile_component& ht = w.tiles.at(hovered_tile);
            const std::size_t ri = static_cast<std::size_t>(ht.grid_y) * static_cast<std::size_t>(gw)
                                 + static_cast<std::size_t>(ht.grid_x);
            ui::ground::stack_spot spots[ui::ground::tile_installation::k_max_stacks];
            const int n = ui::ground::installation_stack_spots(*gview.src, ri, spots);
            if (n > 1)
            {
                const double px = hover_offset.x / hit_r, py = hover_offset.y / hit_r;
                double best = std::numeric_limits<double>::max();
                for (int j = 0; j < n; ++j)
                {
                    const double dx = px - spots[j].x, dy = py - spots[j].y;
                    const double d2 = dx * dx + dy * dy;
                    if (spots[j].building != null_entity && w.buildings.count(spots[j].building)
                        && d2 < best)
                    {
                        best     = d2;
                        tile_bld = spots[j].building;
                    }
                }
            }
        }

        entity_id hover_eid = null_entity;
        if (state.overlay != overlay_mode::none)
        {
            // BL-664, the hover half of the same rule. Under a lens the pointer
            // resolves to the lens's structure or to nothing, so:
            //
            //  - a MARKER takes no part. The card's subject is the ground, not
            //    the glyph standing on it, because the lens is what the player is
            //    asking about ("markers do not outrank lenses", Ben 2026-08-28).
            //  - where the lens has NO STRUCTURE for this ground there is NO CARD
            //    AT ALL ("for lenses which return none, just don't surface a
            //    hover"). Population draws a value field
            //    with no structure grain, so the card is absent across the whole
            //    body while it is active. Throughput resolves its own
            //    nation's ground to `structure_kind::ground` and so shows a card,
            //    but takes no click (BL-1353; Ben, 2026-10-20).
            //
            // `hovered_structure_kind` was resolved by the tile loop earlier in
            // THIS frame (it is written well above this read), so this costs a
            // read rather than a second resolve and hover cannot disagree with the
            // click about what the ground resolved to.
            //
            // WHAT THE CARD IS ABOUT IS STILL THE TILE, not the structure -- so a
            // press and a hover at the same pixel agree on the KIND and differ on
            // the SUBJECT. Deliberate and bounded: `draw_hover_content` has no
            // branch for a corporation, a company, a catchment or a plate, and
            // writing four is content work rather than the resolution rule this
            // item is about. Recorded as owed rather than done (NR-701).
            hover_eid = (state.hovered_structure_kind != structure_kind::none)
                        ? hovered_tile : null_entity;
        }
        // A stacked tile's own hit zone (BL-367) names the TILE so a PRESS lands on its
        // building grid; the hover skips it so the structure under the pointer is what
        // the card is about (TOOLTIP.md, Ben 2026-11-20).
        else if (marker_hover != null_entity && marker_hover != hovered_tile)
            hover_eid = marker_hover;
        else if (tile_bld != null_entity)
            hover_eid = tile_bld;
        else
            hover_eid = hovered_tile;

        if (hover_eid != state.hovered_entity)
        {
            state.hovered_entity = hover_eid;
            state.hover_seconds  = 0.0f;
        }
        else if (hover_eid != null_entity)
        {
            // Interactive deltas are clamped: one long stall (world gen, alt-tab)
            // would otherwise dump seconds into the accumulator in a single frame
            // and snap a card straight to stuck.
            state.hover_seconds += state.fixed_frame_clock
                                       ? kVerifyFrameSeconds
                                       : std::min(ImGui::GetIO().DeltaTime, kHoverMaxFrameSeconds);
        }

        // Glance-then-stick hover (BL-228/230, retires BL-200's dwell-to-open).
        //
        // Hovering no longer OPENS the Selection band. Opening is the click's job
        // alone — one gesture, one meaning.
        //
        // What hover does now, in two phases: past kHoverAppearDelaySec the card
        // appears as a GLANCE and tracks the live cursor like an ordinary
        // tooltip, so it does not yet own the pointer. Past kHoverStickDelaySec it
        // STICKS — freezes at its current position, stops following the cursor,
        // and stays up until the pointer leaves its bounds. That makes a long
        // line readable (it cannot slide away mid-read) while still letting a
        // player who is only passing through dismiss it by moving on normally.
        if (state.hover_card_entity != null_entity && state.hover_card_stuck)
        {
            // Stuck: dismiss only when the pointer leaves the rect. The pad spans
            // the gap between the anchor and the card drawn above it, so the
            // card does not dismiss itself the frame it freezes.
            const bool inside =
                mouse.x >= state.hover_card_min.x - kHoverCardExitPadPx &&
                mouse.x <= state.hover_card_max.x + kHoverCardExitPadPx &&
                mouse.y >= state.hover_card_min.y - kHoverCardExitPadPx &&
                mouse.y <= state.hover_card_max.y + kHoverCardExitPadPx;

            if (!inside)
            {
                state.hover_card_entity = null_entity;
                state.hover_card_stuck  = false;
            }
        }
        else if (state.hover_card_entity != null_entity)
        {
            // Glancing: the card is not yet stuck, so it lives only as long as
            // the cursor keeps hovering the same entity that summoned it.
            if (hover_eid != state.hover_card_entity)
                state.hover_card_entity = null_entity;
        }

        // Summon a new glance card once the appear delay is met over an entity —
        // but never while one is already up (a glance or stuck card owns the slot
        // until dismissed), and never mid-placement, where a floating card would
        // sit over the ghost.
        if (state.hover_card_entity == null_entity &&
            hover_eid != null_entity &&
            !state.construction.active &&
            site_circle_hover == null_entity && // the site card owns the slot (2026-10-26)
            state.hover_seconds >= kHoverAppearDelaySec - kHoverThresholdEpsilon)
        {
            state.hover_card_entity = hover_eid;
            state.hover_card_stuck  = false;
        }

        // Promote glance -> stuck once the stick delay elapses, freezing the
        // card at its current (live-cursor) position.
        if (state.hover_card_entity != null_entity &&
            !state.hover_card_stuck &&
            state.hover_seconds >= kHoverStickDelaySec - kHoverThresholdEpsilon)
        {
            state.hover_card_stuck  = true;
            state.hover_card_anchor = { mouse.x, mouse.y };
            // Seed the rect around the anchor so the first frame's hit-test (which
            // runs before the card has been drawn at this position) cannot
            // dismiss it early.
            state.hover_card_min = { mouse.x, mouse.y };
            state.hover_card_max = { mouse.x, mouse.y };
        }

        // While glancing (not yet stuck), the card tracks the live cursor.
        if (state.hover_card_entity != null_entity && !state.hover_card_stuck)
            state.hover_card_anchor = { mouse.x, mouse.y };

        if (state.hover_card_entity != null_entity)
        {
            const entity_id card_eid = state.hover_card_entity;
            draw_hover_card(state.hover_card_anchor, [&]() {
                draw_hover_content(w, state, card_eid, &reg, &report);
            }, &state.hover_card_min, &state.hover_card_max);
        }
    }

    // Click handling. The surface is the bottom rung, so there is nothing to
    // descend into: a single left-click simply selects the hovered tile (null
    // clears the selection on empty space) and fills the Selection info element.
    // No view change; the player ascends via the minimap. See SELECTION.md.
    // Construction mode suppresses selection: in placement mode a left-click is a
    // construction gesture, not a selection one, so it must not retarget the
    // Selection info element.
    // BL-031: marker hit zones take priority over tile selection (unit >
    // building; closest-wins tie-break within a kind).
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        // March-picking mode (BL-575) outranks everything below, exactly as
        // construction placement mode does: the unit card's March press ARMED
        // `pending_march_unit`, so this click's whole job is to name a
        // destination province, not to select or build anything.
        // app::render reads both fields once `pending_march_dest_tile` is
        // non-zero, dispatches `corp_verb::march_unit`, and clears both — the
        // same deferred-mutation path every other canvas gesture takes (this
        // canvas holds only `const world&`). A click that misses every
        // province (open ocean, off-body) is simply ignored: the mode stays
        // armed for the next try rather than silently cancelling on a stray
        // miss.
        //
        // BL-1406: the owner lenses' shift-click picker (BL-1240) retired with them.

        // BL-1370: THE SECOND PRESS. While a road row is armed this click's whole
        // job is to name the neighbour the crossing runs to, exactly as march-pick
        // and placement mode claim their own click. A press on a highlighted tile
        // resolves the SIDE and enqueues the one crossing (app::render runs
        // place_road and charges it once); a press anywhere else disarms, which is
        // the cancel. Either way the click is consumed, so a stray press cannot
        // retarget the Selection element and leave the player armed.
        if (goal_hover != 0)
        {
            // THE DECLARATION'S PICK (ledgers/diplomacy.md § The declaration): a
            // click on one of the target's provinces toggles it as a goal, at most
            // three. The click is consumed; a press anywhere else falls through to
            // the ordinary rules below and leaves the declaration open.
            auto& goals = state.diplomacy.goals;
            const auto it = std::find(goals.begin(), goals.end(), goal_hover);
            if (it != goals.end())
                goals.erase(it);
            else if (goals.size() < k_war_goals_max)
                goals.push_back(goal_hover);
        }
        else if (state.construction.road_arm_tile != null_entity)
        {
            int chosen = -1;
            for (const road_target& rt : road_arm_targets)
                if (rt.tile == hovered_tile) { chosen = rt.side; break; }
            if (chosen >= 0)
            {
                state.construction.pending_road_tile = state.construction.road_arm_tile;
                state.construction.pending_road_side = static_cast<std::uint8_t>(chosen);
                state.construction.pending_road_tier = state.construction.road_arm_tier;
            }
            state.construction.road_arm_tile = null_entity;
        }
        else if (state.pending_march_unit != null_entity)
        {
            // BL-1443: the pick names the hovered TILE (every march goes to a
            // tile). Land only: a press on water stays armed, as a miss did.
            const std::vector<entity_id> armed{ state.pending_march_unit };
            if (hovered_tile != null_entity && resolve_unit_order(w, armed, hovered_tile).kind != 0)
            {
                state.pending_march_dest_tile = hovered_tile;
            }
        }
        else if (state.fleet.candidate_provinces_drawn >= 0)
        {
            // BL-1797 (moon base siting): AN ARMED FOUND BASE claims the click, as the
            // march pick does. A press on a candidate province picks its site (a
            // toggle: the chosen one un-picks), for the card's Confirm found base; a
            // press anywhere else does nothing and leaves the Lander selected, so the
            // card stays up. Found base on the card disarms.
            const uint32_t fpid = hovered_tile != null_entity ? w.provinces.province_of(hovered_tile) : 0u;
            if (const auto fs = found_sites.find(fpid); fpid != 0 && fs != found_sites.end())
                state.fleet.found_tile = state.fleet.found_tile == fs->second ? null_entity : fs->second;
        }
        else if (site_active && site_f.armed)
        {
            // THE FINDER'S PRESS (Ben, 2026-11-09: "Clicking on a tile with the building
            // selected should construct there rather than cycling through selection").
            // A marked tile queues the build; app::render runs the same construct_nation
            // the Build door does, and the choice stays armed so several can be placed
            // (Esc or a second press on the cell disarms). Any other tile places nothing
            // and says why, in the finder, without touching the selection.
            if (hovered_tile != null_entity)
            {
                const tile_component& ht = w.tiles.at(hovered_tile);
                if (site_class(ht.grid_x, ht.grid_y) != 0)
                {
                    state.construction.pending_tile   = hovered_tile;
                    state.construction.pending_type   = site_f.choice.type;
                    state.construction.pending_target = site_f.choice.target;
                    state.construction.pending_recipe = site_f.choice.recipe;
                }
                else
                {
                    state.construction.last_message = site_press_refusal(w, reg, state, hovered_tile);
                }
            }
        }
        else if (const battle_mark_drawn* mark =
                     (!state.construction.active && state.overlay == overlay_mode::none && !declaring)
                         ? battle_mark_under(mouse_g) : nullptr;
                 mark != nullptr)
        {
            // BL-1750 (SELECTION.md § The battle viewer): A PRESS ON THE BATTLE MARK selects
            // the battle (the card) and toggles its viewer - a second press on the same mark
            // closes it. The viewer opens only on a fight the player is in; a rival-vs-rival
            // mark opens the card alone, unless the spectator god view lifts that.
            state.selected_units.clear();
            state.selected_entity       = null_entity;
            state.selected_province     = 0;
            state.province_sync_entity  = null_entity;
            state.selection_cycle_stage = 0;
            state.clear_front_selection();
            state.clear_lens_region_selection();
            state.clear_battle_selection();
            state.selected_battle_province = mark->province;
            state.selected_battle_attacker = mark->attacker;
            state.selected_battle_defender = mark->defender;
            if (mark->mine || (state.spectating && state.god_view))
                toggle_battle_viewer(state, mark->tile, mark->attacker, mark->defender,
                                     mark->screen);
        }
        else if (!state.construction.active && ImGui::GetIO().KeyShift
                 && state.overlay == overlay_mode::none && !declaring)
        {
            // BL-1508: a shift-press holds the selection for the drag or the add to
            // come, at the release above. It selects nothing itself.
            state.unit_drag = { true, true, false, mouse.x, mouse.y };
        }
        else if (!state.construction.active)
        {
            // BL-1508: any press retires the dragged group, and may open the next drag.
            // Armed picks took their branches above, and a lens collapses selection to
            // one tier, so neither ever gathers units.
            state.selected_units.clear();
            if (state.overlay == overlay_mode::none && !declaring)
                state.unit_drag = { true, false, false, mouse.x, mouse.y };

            // WHICH RULE APPLIES IS DECIDED FIRST (BL-664, Ben 2026-08-28),
            // because these are two different resolutions rather than one with an
            // exception. SELECTION.md § A lens collapses selection to ONE TIER is
            // the authority.
            //
            //   NO LENS — the marker/tile stack, most-specific first, with the
            //             four-rung repeat-click cycle over it.
            //   A LENS  — the lens's structure, or NOTHING. "Markers do not
            //             outrank lenses": inside a lens the marker is only
            //             ground that happens to be built on, and the lens is the
            //             question the player is asking. A lens with no answer
            //             for this ground selects nothing at all.
            //
            // THE BORDER BAND IS OUTSIDE THE SPLIT. A nation is reached by
            // clicking its border under EVERY lens (BL-601) because the band is
            // always-on chrome rather than any lens's own structure, so the
            // boundary resolver runs in both branches and outranks both. That is
            // also why the boundary is asked BEFORE the lens's area: a border is
            // a thing the player aimed at, a catchment is ground they happen to
            // be over (the BL-603 ordering, unchanged).
            const bool lensed = (state.overlay != overlay_mode::none);

            // Resolve marker hit zones in priority order (BL-031): unit
            // outranks building; both outrank tile. Shared with hover.
            // Suppressed entirely under a lens by the rule above.
            //
            // GROUND-SPACE CURSOR (BL-1241 fix round): the zones are registered
            // in flat ground space and the camera squash maps them onto the
            // screen, so the press asks with `mouse_g` exactly as hover does.
            // Asking with the screen `mouse` missed off-centre presses on every
            // tilted rung — the hover named one thing and the press took another.
            // On the 3D ground an upright zone is asked with the screen cursor less
            // its stand shift instead; the press still asks exactly as hover does.
            entity_id marker_hit =
                lensed ? null_entity
                       : resolve_marker_hit(state.marker_hit_zones, mouse_g, mouse);

            // A CANVAS PRESS SELECTS THE TILE (BL-1312 round 2; SELECTION.md
            // § Multi-building tiles — Ben, 2026-10-13: "default tile selection
            // to the list of buildings rather than any individual building").
            // This REVERSES the 2026-07-22 rule that a press on a single-building
            // hex lands on the installation: a building marker resolves to the
            // tile it stands on, so the band opens the tile's building grid, one
            // press from any building on it. A unit marker still outranks the
            // tile (a unit standing on built ground stays reachable on the first
            // press). The repeat-click cycle's Building rung, ledger rows and the
            // grid's own buttons still select a building. Hover is untouched: it
            // reads the same zones and still names the installation.
            if (marker_hit != null_entity && w.buildings.count(marker_hit) != 0)
                marker_hit = null_entity; // the press falls through to the tile below
            else if (marker_hit != null_entity && w.tiles.count(marker_hit) != 0)
                marker_hit = null_entity; // a stacked hex's zone carries its tile: same fall-through

            // BL-1506: A CONVOY MARKER. A counter stands in front of it; it stands in
            // front of the front line and the ground. Non-entity, in its own field.
            const std::uint32_t convoy_hit =
                (marker_hit == null_entity) ? state.hovered_convoy : 0u; // BL-1729: hover is gated to the convoy lenses
            state.selected_convoy = 0; // every press retires the channel; the hit sets it below

            // STRUCTURE-GRAIN selection (BL-601), between the markers and the
            // tile/province fallback. With no lens a marker is a specific thing
            // the player aimed at and still outranks a boundary; a boundary in
            // turn outranks the ground it runs across, because inside the
            // corridor the border IS what the pointer is on.
            //
            // This is the route the retired Country lens used to own - LENSES.md
            // sent a hovered tile under that lens to its owning nation. Ben's
            // ruling of 2026-08-24 moved it onto the band: "click the border
            // itself". The border is what carries the nation on screen now, so
            // it is the thing that opens it; a rail slot would have put a nation
            // behind a menu while its territory sat under the pointer.
            //
            // Written against the general resolver, not against nations: a plate
            // rim or a catchment edge routes through this same branch once it
            // produces zones, which is what BL-603 generalises.
            // A FRONT LINE (BL-1427; SELECTION.md § The front element), between
            // the markers and the border band: a counter outranks it, and inside
            // its corridor the front is what the pointer is on — the border rule
            // sits further in, so the band is still reached a little inside each
            // side. The front pass set `hovered_front_key` only on the plain canvas
            // and only where no counter is under the pointer.
            const bool front_press = !lensed && marker_hit == null_entity && convoy_hit == 0u
                                  && state.hovered_front_key != null_entity;
            if (!front_press)
                state.clear_front_selection(); // every other press clears the channel

            structure_kind struct_kind = structure_kind::nation;
            entity_id structure_hit =
                (marker_hit == null_entity && !front_press && convoy_hit == 0u)
                    ? resolve_structure_hit(state.structure_hit_zones, mouse_g.x, mouse_g.y,
                                            &struct_kind) // ground space, as hover asks
                    : null_entity;

            // Set when the click resolved to a NON-ENTITY structure (a deposit or
            // a plate). Those take their own selection channels, so both the
            // entity-structure branch and the tile fallback must stand down —
            // without this the fallback would immediately select the tile under
            // the pointer and overwrite the region the player just picked.
            bool non_entity_structure = false;

            // Set when a lens was active and had NOTHING to say about this
            // ground — BL-664's rule 3. Distinct from `structure_hit ==
            // null_entity`, which under no lens simply means "fall through to
            // the tile". Here there is no falling through: the click selects
            // nothing and the band returns to resting.
            bool lens_answered_nothing = false;
            // Set when the Logistics lens's press lands on a tile (Ben, 2026-10-26).
            bool logistics_tile_press = false;

            // The hand-wired Corporation-lens pivot that used to sit here — a
            // clicked BUILDING resolving through to its owning corporation — is
            // GONE, folded into `lens_structure_of_tile`'s own corporation case
            // (BL-665). It existed only because a marker outranked a structure,
            // so the lens could not reach its owner from the ground; BL-664
            // removed that precedence and the area resolver answers on owned
            // ground whether or not a glyph sits on it. One resolver, not two.

            // BL-603: the AREA structure, if the boundary one did not answer. The
            // boundary resolver wins where both do, and that ordering is the whole
            // reason a border is still clickable under a lens: a nation's rule is a
            // thing the player AIMED at, a catchment is the ground they happen to be
            // over. Same branch, same mutual exclusion, one resolver later.
            if (lensed && structure_hit == null_entity)
            {
                entity_id area_id = null_entity;
                const structure_kind area_kind =
                    lens_structure_of_tile(w, state, hovered_tile, tile_to_corp, &area_id,
                                           plates, gw, &hover_offset);
                // A DEPOSIT AND A PLATE ARE NOT ENTITIES, so they never reach
                // `structure_hit` — that variable feeds `selected_entity` a few
                // lines down, and a synthetic key landing there would read as a
                // real entity to every surface that later resolves it. They are
                // dispatched here instead, into their own fields (BL-659/BL-660,
                // Ben's option A), and the entity path is skipped entirely.
                if (area_kind == structure_kind::deposit || area_kind == structure_kind::plate)
                {
                    state.clear_lens_region_selection();
                    state.clear_battle_selection();
                    state.selected_entity      = null_entity;
                    state.selected_province    = 0u;
                    state.province_sync_entity = null_entity;
                    state.selection_cycle_tile = null_entity;
                    non_entity_structure = true;

                    if (area_kind == structure_kind::deposit)
                    {
                        // "select a deposit going to the market ledger for this
                        // item" (Ben, 2026-08-28). The resource is the key, and
                        // the Market ledger already follows a selected resource,
                        // so this opens the panel and the existing route aims it.
                        state.selected_deposit_resource = static_cast<int>(area_id) - 1;
                        close_all_panels(state);
                        state.show_market_ledger = true;
                        // ...ON THE PRICES VIEW (BL-659). Opening the ledger on
                        // whichever tab was last used answers a different question
                        // from the one the press asked: a deposit's question is
                        // "what is this worth", and Prices is the view that says
                        // so. The view then highlights the pressed resource's own
                        // sparkline, which is what "aimed at that resource" means
                        // in a view that lists every traded good.
                        state.market_ledger_view = 0;
                    }
                    else
                    {
                        // "click to the relevant history section, describing
                        // collisions and the opposite" (Ben, 2026-08-28). The
                        // History ledger is the destination; aiming it AT the
                        // plate's own collision/rift record is BL-660's second
                        // half and is not built — see PLACEHOLDER below.
                        state.selected_plate = static_cast<int>(area_id) - 1;

                        // Cache what the Selection element will say about it, here
                        // and only here — the band cannot reach the generation
                        // report, and this pass already holds it (BL-671; the
                        // field's own comment carries the reasoning).
                        state.selected_plate_facts = {};
                        if (plates != nullptr && gw > 0)
                        {
                            const int pid = state.selected_plate;
                            const std::size_t n = plates->plate_id.size();
                            const bool have_conv = plates->convergent.size() == n;
                            const bool have_div  = plates->divergent.size() == n;
                            for (std::size_t k = 0; k < n; ++k)
                            {
                                if (plates->plate_id[k] != pid)
                                    continue;
                                ++state.selected_plate_facts.tiles;
                                if (have_conv && plates->convergent[k] != 0u)
                                    ++state.selected_plate_facts.convergent_tiles;
                                if (have_div && plates->divergent[k] != 0u)
                                    ++state.selected_plate_facts.divergent_tiles;
                            }
                            if (pid >= 0 && static_cast<std::size_t>(pid) < plates->plates.size())
                            {
                                const tectonic_plate& tp =
                                    plates->plates[static_cast<std::size_t>(pid)];
                                state.selected_plate_facts.oceanic   = tp.oceanic;
                                state.selected_plate_facts.drift_col = tp.drift_col;
                                state.selected_plate_facts.drift_row = tp.drift_row;
                            }
                        }

                        close_all_panels(state);
                        state.show_tile_ledger = true;
                        // ...ON THE TECTONICS VIEW (BL-660). Opening the History
                        // ledger on whichever view was last used answers a
                        // different question from the one the press asked.
                        state.history_view = history_view_tectonics;
                    }
                }
                else if (area_kind != structure_kind::none && area_kind != structure_kind::ground
                         && area_id != null_entity)
                {
                    structure_hit = area_id;
                    struct_kind   = area_kind;
                }
                // UNDER THE LOGISTICS LENS A PRESS SELECTS THE TILE (Ben, 2026-10-26,
                // overturning 2026-10-20's "a click stays inert"). The lens is a value
                // field with no structure, so before this the press answered nothing
                // and cleared the band to RESTING - the player's own nation - which
                // read as "a click selects the nation". Any tile, the player's or
                // not: the tile card is what the press is for. Below, no cycle.
                else if (state.overlay == overlay_mode::throughput && hovered_tile != null_entity)
                {
                    logistics_tile_press = true;
                }
                else
                {
                    lens_answered_nothing = true;
                }
            }

            if (convoy_hit != 0u)
            {
                // The convoy: every other channel cleared, the cycle anchor dropped.
                state.selected_entity       = null_entity;
                state.selected_province     = 0u;
                state.province_sync_entity  = null_entity;
                state.selection_cycle_tile  = null_entity;
                state.selection_unit_group  = false;
                state.clear_battle_selection();
                state.clear_lens_region_selection();
                state.selected_convoy       = convoy_hit;
            }
            else if (front_press)
            {
                // The front is a non-entity selection: (nation, key) in its own
                // fields, every other channel cleared, the cycle anchor dropped.
                state.selected_entity       = null_entity;
                state.selected_province     = 0u;
                state.province_sync_entity  = null_entity;
                state.selection_cycle_tile  = null_entity;
                state.selection_unit_group  = false;
                state.clear_battle_selection();
                state.clear_lens_region_selection();
                state.selected_front_nation = player_owner;
                state.selected_front_key    = state.hovered_front_key;
            }
            else if (non_entity_structure)
            {
                // Already dispatched into its own field above; nothing further.
            }
            else if (logistics_tile_press)
            {
                // The tile, as the no-lens fallback selects it, but ONE TIER: the
                // repeat-click cycle is a no-lens gesture (SELECTION.md), so the
                // cycle anchor is dropped and a second press re-selects the tile.
                state.selected_entity      = hovered_tile;
                state.selected_province    = w.provinces.province_of(hovered_tile);
                state.province_sync_entity = hovered_tile;
                state.selection_cycle_tile = null_entity;
                state.clear_battle_selection();
                state.clear_lens_region_selection();
            }
            else if (lens_answered_nothing)
            {
                // BL-664 rule 3: the active lens has no answer for this ground, so
                // the click does nothing to the canvas and the Selection band
                // CLEARS TO RESTING (Ben, 2026-08-28). It does not fall through to
                // the tile and it does not fall through to a marker.
                //
                // Clearing rather than leaving the previous selection standing is
                // the ruled half and the one worth stating: a band still showing
                // the last thing selected asserts something the player did not
                // just click and cannot connect to the pointer — the failure
                // NR-697 recorded, arriving here by a different route.
                state.selected_entity      = null_entity;
                state.selected_province    = 0u;
                state.province_sync_entity = null_entity;
                state.selection_cycle_tile = null_entity;
                state.clear_battle_selection();
                state.clear_lens_region_selection();
            }
            else if (structure_hit != null_entity)
            {
                // A structure is an ENTITY selection, so it takes the same
                // mutual exclusion every marker hit does: the province clears,
                // the battle clears, and the repeat-click cycle's tile anchor is
                // dropped so the next click on the ground starts a fresh cycle
                // rather than resuming one this selection interrupted.
                state.selected_entity      = structure_hit;
                state.selected_province    = 0u;
                state.province_sync_entity = structure_hit;
                state.selection_cycle_tile = null_entity;
                state.clear_battle_selection();
                state.clear_lens_region_selection();

                // "Clicking opens up our market ledger for THAT market" (Ben,
                // 2026-08-24). The ledger already follows the selection - BL-159
                // wired `draw_market_ledger` to jump its body/market combos to a
                // market selected anywhere - so this opens the panel and the
                // existing route aims it. Nothing new is invented to point it.
                if (struct_kind == structure_kind::market)
                {
                    close_all_panels(state);
                    state.show_market_ledger = true;
                }
                // BL-1511 (LENSES.md § The Nations lens): under that lens a press on a
                // nation also navigates the Diplomacy ledger to it, opening it if closed.
                if (struct_kind == structure_kind::nation && state.overlay == overlay_mode::nations)
                    navigate_diplomacy_to(w, state, structure_hit);
                // BL-1406: the corporation and company destinations (the stance
                // table, the Acquisitions ledger) retired with the firms.
            }
            else
            {

            // Falling through to the tile means the click hit no unit marker. A
            // built tile selects the TILE too (BL-1312 round 2, reversing the
            // 2026-07-22 whole-hex-is-the-installation call): the tile element
            // opens on its building grid.
            //
            // BL-511 made the fallback the hovered tile's PROVINCE rather than
            // the tile; BL-598 puts it back on the tile. The province folded
            // into the tile Selection element as a set of accordion sections, so
            // selecting the tile IS selecting the province — with the tile's own
            // deposits, terrain and Construct door still reachable, which the
            // province-only selection cost a press each. `hovered_prov` survives
            // as the MIRROR (`selected_province`) the province outline reads.
            const uint32_t hovered_prov = (hovered_tile != null_entity)
                                          ? w.provinces.province_of(hovered_tile) : 0u;
            // BL-1312 round 2: the fallback is ALWAYS the tile — a built hex
            // opens on its building grid, never on a lone building.
            const entity_id fallback = hovered_tile;

            // Placeholder unit-cycle scaffolding: a REPEAT click on the same tile the
            // selection already sits on cycles Soldier -> Building -> Tile -> Soldier
            // (skipping any stage with nothing there), instead of re-resolving the
            // same marker/fallback every click. Deliberately checked BEFORE consulting
            // marker_hit at all: on a built tile the building's marker zone covers
            // nearly the whole hex (BL-367), so gating this on "marker_hit missed"
            // meant the cycle almost never fired there — every click just re-hit the
            // marker and reselected the same building, which read as "selection
            // depends on where I click" rather than as a cycle. Once we already know
            // this is the anchored tile, what to select next is fully determined by
            // the stage table below; marker position no longer matters. A click that
            // lands on a FRESH tile still goes through the marker-hit / fallback
            // precedence untouched, below. Units mostly don't exist yet in the live
            // economy (BL-393); this is built ahead of that on purpose (Ben's direction).
            // A counter stands below its hex centre and can overhang the hex
            // beneath (BL-1425), so the pointer can be on a unit of ANOTHER tile
            // than the one it hovers. That press is aimed at the counter, not a
            // cycle step on the ground under it (Ben, 2026-10-27).
            bool unit_of_other_tile = false;
            if (marker_hit != null_entity)
                if (const auto mu = w.units.find(marker_hit); mu != w.units.end())
                    unit_of_other_tile = (mu->second.position != hovered_tile);
            // BL-1450: a wing marker is aimed at too — a press on it selects a wing,
            // never a cycle step on the airbase tile under it.
            if (marker_hit != null_entity && (w.wings.count(marker_hit) != 0 || w.ships.count(marker_hit) != 0))
                unit_of_other_tile = true;
            // ZOOMED OUT, A PRESS ON GROUND SELECTS ITS NATION (Ben, 2026-11-20). Once the
            // far map is the main read (its fade past half), the map answers "whose", so a
            // press does too; a counter is still aimed at. Unclaimed ground keeps the tile.
            entity_id far_nation = null_entity;
            if (map_w >= 0.5f && marker_hit == null_entity && hovered_tile != null_entity)
                if (const auto tn = w.tile_to_nation.find(hovered_tile); tn != w.tile_to_nation.end())
                    far_nation = tn->second;
            if (far_nation != null_entity && w.nations.count(far_nation) != 0)
            {
                state.selected_entity      = far_nation;
                state.selected_province    = 0u;
                state.province_sync_entity = far_nation;
                state.selection_cycle_tile = null_entity;
                state.selection_unit_group = false;
                state.clear_battle_selection();
                state.clear_lens_region_selection();
            }
            else if (hovered_tile != null_entity && state.selection_cycle_tile == hovered_tile
                && !unit_of_other_tile)
            {
                entity_id unit_here = null_entity;
                for (const auto& [uid, uc] : w.units)
                    if (uc.position == hovered_tile) { unit_here = uid; break; } // first match; no ordering guarantee needed here

                entity_id building_here = null_entity;
                if (const auto tb2 = tile_to_bld.find(hovered_tile); tb2 != tile_to_bld.end())
                    building_here = tb2->second;

                // Cycle order, ruled by Ben 2026-08-24 (BL-598): BATTLE > UNIT >
                // BUILDING > TILE. FOUR rungs. The province rung sat between unit
                // and building until that ruling dissolved it: the province folded
                // into the tile Selection element as a set of sections, so the
                // tile rung reaches it and a rung of its own selected the same
                // ground twice.
                //
                // This is the CYCLE order only. The first press lands on the tile
                // (BL-1312 round 2); the building rung is reached by the repeat
                // press or by the tile card's own building buttons.
                //
                // Rungs 1..3 are entities, so a null check is their liveness test.
                // Rung 0 is not — a battle has no entity id — so `stage_live`
                // stays, carrying that one rung's test rather than a null check
                // standing in for it.
                //
                // On bare ground with no unit, no building and no battle exactly
                // ONE rung is live and a repeat click re-selects the same tile.
                // That is the honest reading: there is nothing else there.
                const active_battle* battle_here =
                    (hovered_prov != 0) ? first_battle_in(w, hovered_prov) : nullptr;

                const entity_id stages[4] = { null_entity,      // battle rung
                                              unit_here,
                                              building_here,
                                              hovered_tile };
                const bool stage_live[4] = { battle_here != nullptr,
                                             unit_here != null_entity,
                                             building_here != null_entity,
                                             hovered_tile != null_entity };
                int stage = state.selection_cycle_stage;
                for (int i = 0; i < 4; ++i)
                {
                    stage = (stage + 1) % 4;
                    if (stage_live[stage])
                        break;
                }
                state.selection_cycle_stage = stage;
                state.selected_entity       = stages[stage];
                // A unit chosen on the canvas opens its tile's GROUP when it
                // stands with others of its owner (Ben, 2026-10-27; SELECTION.md
                // § The unit group element). The band decides the count.
                state.selection_unit_group  = w.units.count(state.selected_entity) != 0;
                // The mirror: the province of the selection, which is non-zero
                // only on the TILE rung — the one card that has province sections
                // to show, and so the only one whose outline says anything.
                state.selected_province     = (stage == 3) ? hovered_prov : 0u;
                state.province_sync_entity  = state.selected_entity;
                if (stage == 0 && battle_here != nullptr)
                {
                    state.selected_battle_province = battle_here->province;
                    state.selected_battle_attacker = battle_here->attacker;
                    state.selected_battle_defender = battle_here->defender;
                }
                else
                {
                    state.clear_battle_selection();
                state.clear_lens_region_selection();
                }
            }
            else
            {
                state.selected_entity = (marker_hit != null_entity) ? marker_hit : fallback;
                // A press on a counter opens the GROUP it draws (Ben, 2026-10-27;
                // SELECTION.md § The unit group element); one unit, its card.
                state.selection_unit_group = w.units.count(state.selected_entity) != 0;
                // BL-1507: a marching counter stands for its own units, not the stack
                // it has left on the tile.
                for (const unit_glide& g : state.unit_glides)
                    if (g.ids.front() == state.selected_entity)
                        state.selection_unit_group = false;
                // BL-598: the mirror, not a rival selection. A click that lands
                // on the TILE carries its province (the tile element has the
                // sections that read it); a marker hit does not, because a
                // building or unit card has no province section for the outline
                // to be about.
                state.selected_province =
                    (marker_hit == null_entity) ? hovered_prov : 0u;
                state.province_sync_entity = state.selected_entity;

                // Seed/reset the cycle anchor so a follow-up repeat click on this
                // SAME tile knows where to advance from next time.
                if (hovered_tile != null_entity)
                {
                    entity_id unit_here = null_entity;
                    for (const auto& [uid, uc] : w.units)
                        if (uc.position == hovered_tile) { unit_here = uid; break; }
                    entity_id building_here = null_entity;
                    if (const auto tb2 = tile_to_bld.find(hovered_tile); tb2 != tile_to_bld.end())
                        building_here = tb2->second;

                    state.selection_cycle_tile  = hovered_tile;
                    // Seed the anchor at the rung this click actually landed on,
                    // in the FOUR-rung order above, so the NEXT repeat click
                    // advances from the right place rather than replaying a rung.
                    // These indices must track `stages[4]` exactly: BATTLE 0,
                    // UNIT 1, BUILDING 2, TILE 3. (Getting this wrong is not a
                    // compile error and not a visual one either — it reads as
                    // "the cycle does not fire", which is how NR-504 was found.)
                    // The fallback is the tile itself since BL-598, so a plain
                    // click on ground seeds the TILE rung.
                    // A building marker never survives to here (BL-1312 round 2:
                    // the press lands on the tile), so the only marker rung is the
                    // unit; everything else seeds the TILE rung, and a repeat
                    // click advances to the battle / unit / building rungs.
                    (void)building_here;
                    state.selection_cycle_stage = (marker_hit != null_entity && unit_here == marker_hit) ? 1
                                                                               : 3;  // the tile
                }
                else
                {
                    state.selection_cycle_tile = null_entity;
                }
            }
            } // else: the click missed every structure boundary
        }
        else if (hovered_tile != null_entity)
        {
            // Placement mode: queue a construction request on the hovered tile.
            // app::render executes it against the mutable world (this canvas holds
            // only const world&) and clears it. See SELECTION.md / construction.hpp.
            state.construction.pending_tile   = hovered_tile;
            state.construction.pending_type   = state.construction.type;
            state.construction.pending_target = state.construction.target;
        }
    }

    // RIGHT-CLICK ORDERS (BL-1443; SELECTION.md § Right-click orders). With the
    // player's own unit or group selected, a right-click on land is the order the
    // hover preview above named: a march there for every unit of the selection
    // (a front-assigned unit is unassigned first — app::render does it), the
    // attack when another nation's hostile stack holds the tile, or the declare
    // confirm when the player is not hostile to it. Anything else — nothing of
    // the player's selected, water, the units' own tile — is ignored. A canvas
    // press while the confirm is up closes it.
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && state.pending_march_unit == null_entity
        && order_target.kind != 0 && !order_units.empty())
    {
        if (order_target.kind == 3)
        {
            // The declare-and-attack opens the declaration (diplomacy.md § The
            // declaration), the attacked province chosen; Declare there files the
            // war and then this selection's attack, through app's unit-order block.
            open_declaration(w, state, order_target.nation, hovered_tile, order_units);
        }
        else
        {
            state.pending_unit_order_units    = order_units;
            state.pending_unit_order_tile     = hovered_tile;
            state.pending_unit_order_declare  = null_entity;
            state.pending_unit_order_attack   = (order_target.kind == 2);
        }
    }

    // The wing's right-click (BL-1450): only a press the preview named an assign
    // queues anything; a refused one does nothing but what the hover already said.
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && wing_preview.kind == 1)
    {
        state.wing.pending_wing      = state.selected_entity;
        state.wing.pending_mission   = static_cast<std::uint8_t>(wing_preview.mission);
        state.wing.pending_provinces = wing_preview.provinces;
    }
    // The ship's right-click (BL-1534), on the same rule.
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && ship_preview.kind == 1)
        state.ship.pending.push_back(ship_preview.cmd);

    // The camera: the 3D finish over every map-space vertex emitted since v_map_start
    // (drape or stand upright). Chrome drawn before the marker, the lens key, ImGui
    // windows (hover card, ledgers) and the foreground list are untouched.
    apply_camera();

    // Pan and zoom. Middle mouse button pans; scroll wheel zooms, anchored at
    // the cursor so the point under the mouse stays fixed.
    {
        ImGuiIO& io = ImGui::GetIO();

        if (ImGui::IsMouseDown(ImGuiMouseButton_Middle))
        {
            // A pan ends a glide at its rung (BL-1653): the drag moves the state's
            // pan, and the view must follow the hand, not an anchor.
            if (glide.active && (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f))
                glide.active = false;
            state.planetary_pan_x += io.MouseDelta.x;
            state.planetary_pan_y += io.MouseDelta.y;
        }

        // Keep horizontal pan bounded to one grid period. The grid wraps, so
        // this is visually identical but stops pan_x growing without limit.
        // The state's pan is at the RUNG's zoom, so it wraps by the rung's period,
        // not the period drawn mid-glide (BL-1653).
        const float target_period_px = (zoom > 0.0f) ? period_px * (target_zoom / zoom) : 0.0f;
        if (target_period_px > 0.0f)
            state.planetary_pan_x = std::fmod(state.planetary_pan_x, target_period_px);

        if (io.MouseWheel != 0.0f)
            state.planetary_wheel_accum += io.MouseWheel;
        // STEPPED (Ben, 2026-09-01): one wheel NOTCH = one x2 ladder rung, so
        // each zoom level pairs with a bake tier and the ground stays crisp at
        // every step. Deltas accumulate first — a notched mouse sends ±1 and
        // steps immediately; a precision wheel/trackpad sends fractions that
        // must add up to a notch before a rung fires (review fleet,
        // 2026-09-01). A fast multi-notch burst still steps one rung per
        // frame, deliberately: rungs are x2 apart and skipping two in one
        // frame reads as a teleport. The cursor-anchor math is unchanged.
        if (std::fabs(state.planetary_wheel_accum) >= 0.99f)
        {
            const int dir = state.planetary_wheel_accum > 0.0f ? +1 : -1;
            state.planetary_wheel_accum = 0.0f;
            // Step from the RUNG, not the zoom drawn, so a notch mid-glide goes one
            // rung past the glide's target (BL-1653). The world point is read at
            // what is drawn — what is actually under the cursor.
            const float new_zoom = planetary_zoom_stepped(target_zoom, dir);
            // World point under the cursor, kept fixed across the zoom change.
            // 3D: the ground point under the cursor keeps its flat place, which the camera
            // (scaled with the zoom) shows at nearly the same screen point; a cursor over
            // no ground anchors the view's centre.
            const bool   g3d_hit = g3d && mouse_g.x > -1e5f;
            const ImVec2 anchor  = g3d ? (g3d_hit ? mouse_g : canvas_centre) : mouse;
            const ImVec2 wp = { (anchor.x - view_origin.x) / zoom + grid_cx,
                                (anchor.y - view_origin.y) / zoom + grid_cy };
            const float target_gy = anchor.y;
            const float anchor_x  = anchor.x;
            state.planetary_pan_x = anchor_x - (wp.x - grid_cx) * new_zoom - canvas_centre.x;
            state.planetary_pan_y = target_gy - (wp.y - grid_cy) * new_zoom - canvas_centre.y;
            state.planetary_zoom  = new_zoom;
            if (!state.fixed_frame_clock && new_zoom != zoom)
            {
                glide.active   = true;
                glide.anchored = true;
                glide.z0  = zoom;
                glide.z1  = new_zoom;
                glide.t   = 0.0f;
                glide.wx  = wp.x;
                glide.wy  = wp.y;
                glide.ax  = anchor_x;
                glide.agy = target_gy;
            }
        }
    }
    // What the next frame compares against to see a rung change it did not start.
    glide.seen       = true;
    glide.last_zoom  = std::clamp(state.planetary_zoom, kMinZoom, kMaxZoom);
    glide.last_pan_x = state.planetary_pan_x;
    glide.last_pan_y = state.planetary_pan_y;
    glide.last_drawn = zoom;
}

float planetary_zoom_stepped(float current, int direction)
{
    // A zoom that sits between rungs (verify's free-form set_zoom, an old
    // save's value) steps to the next rung IN THE DIRECTION OF TRAVEL, never
    // rounds first — stepping down from 3.0 lands on 2.5, not 1.25.
    constexpr float eps = 0.01f;
    const float k_exact = std::log2(std::max(current, kMinZoom) / kMinZoom);
    const int   k = direction > 0
        ? static_cast<int>(std::floor(k_exact + eps)) + 1
        : static_cast<int>(std::ceil (k_exact - eps)) - 1;
    const int   kc = std::clamp(k, 0, k_zoom_rungs - 1);
    return std::min(kMinZoom * static_cast<float>(1 << kc), kMaxZoom);
}

} // namespace ui
