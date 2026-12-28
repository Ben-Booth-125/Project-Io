#include "ground_slice_3d.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>

#include "ui/ground_bake.hpp"
#include "ui/land_forms.hpp"
#include "ui/png_decode.hpp"
#include "ui/structure_stamps.hpp"
#include "ui/tile_assets.hpp"
#include "ui/tile_sets.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <execution>
#include <fstream>
#include <iterator>
#include <string>
#include <unordered_map>
#include <vector>

// The DXIL headers DXC writes at build time (CMakeLists.txt § Fragment shaders, and its
// vertex-shader rule). Without them the 3D ground reports that it cannot run.
#if __has_include("shaders/slice3d_vert.dxil.h") && __has_include("shaders/slice3d.dxil.h") \
    && __has_include("shaders/slice3d_shadow.dxil.h") && __has_include("shaders/slice3d_pre.dxil.h") \
    && __has_include("shaders/slice3d_full_vert.dxil.h") && __has_include("shaders/slice3d_ao.dxil.h") \
    && __has_include("shaders/slice3d_post.dxil.h") && __has_include("shaders/slice3d_tree_vert.dxil.h")
#define IO_HAVE_SLICE_DXIL 1
#include "shaders/slice3d_vert.dxil.h"
#include "shaders/slice3d.dxil.h"
#include "shaders/slice3d_shadow.dxil.h"
#include "shaders/slice3d_pre.dxil.h"
#include "shaders/slice3d_full_vert.dxil.h"
#include "shaders/slice3d_ao.dxil.h"
#include "shaders/slice3d_post.dxil.h"
#include "shaders/slice3d_tree_vert.dxil.h"
#endif

namespace gfx::slice {
namespace {

constexpr float k_s3 = 1.7320508f;
constexpr float k_d2r = 3.14159265f / 180.0f;
constexpr int   k_grid = 48;          // quads per chunk side
constexpr int   k_grid_fine = 96;     // and of a close chunk with mesas on it, whose cliffs are narrow
constexpr float k_fine_max_chunk = 7.0f; // canonical width: the closest chunks only
constexpr Uint32 grid_n_index(int grid) { return static_cast<Uint32>(grid) * static_cast<Uint32>(grid) * 6u; }
constexpr Uint32 grid_first_index(int grid) { return grid == k_grid ? 0u : grid_n_index(k_grid); }
constexpr int   k_far = 96;           // the backdrop's quads per side
constexpr int   k_shadow_n = 2048;    // the shadow map's side
constexpr int   k_mesh_budget_us = 4000; // chunk meshes built per frame, by time
constexpr int   k_mesh_keep_frames = 240; // a mesh unused this long is released
constexpr float k_building_max_chunk = 24.0f; // canonical width: coarser chunks stand nothing
// The bake's light (the ground shader's k_light), in world axes (x east, y up, z south):
// from the north-west, about 40 degrees up. The sun sliders turn and raise it from here.
constexpr float k_bake_light[3] = { -0.54167f, 0.64279f, -0.54167f };
// The ground shader's calibration (body_surface_canvas.cpp, BL-1658 (close-zoom detail
// layer)), so the mesh's bumps are the detail layer's own.
constexpr float k_bump[4]       = { 0.04f, 0.08f, 0.03f, 0.10f }; // vegetation, forest, arid, rock
constexpr float k_mountain_mul  = 2.5f;
constexpr float k_detail_period = 4.0f;
constexpr float k_rolling_swing = 0.25f;
constexpr float k_rolling_period = 12.0f;
constexpr float k_wind[2] = { 0.94299f, 0.33282f }; // where the wind blows to (slice3d.frag.hlsl's k_wind_dir)
constexpr float k_strand = 0.075f; // canonical units: the flat strip between water and shore
constexpr float k_sky[3] = { 0.50f, 0.57f, 0.64f }; // the haze's colour, and the backdrop's
constexpr float k_contact_reach = 0.16f; // canonical units: the contact shade's reach
constexpr float k_open_sky = 1e6f;       // the geometry pass's distance where no ground drew
// The colour pass's target: ten bits a channel holding half the light, so a highlight up to
// twice white reaches the finishing pass.
constexpr SDL_GPUTextureFormat k_light_fmt = SDL_GPU_TEXTUREFORMAT_R10G10B10A2_UNORM;
constexpr SDL_GPUTextureFormat k_dist_fmt  = SDL_GPU_TEXTUREFORMAT_R32_FLOAT;

struct vertex
{
    float x, y, z;
    float u, v;
    float nx, ny, nz;
    std::uint8_t r, g, b, a; // a = 255 on a building (its own colour; a tree is 204, slice3d_tree.vert.hlsl), 0 on the ground (the bake)
};

/// One tree (slice3d_tree.vert.hlsl), an instance of its species' crown mesh.
struct tree
{
    float x, y, z, h;                 // its root, absolute canonical, and its height
    std::uint8_t r, g, b, wide;       // its crown's colour; its radius as a share of its height
    std::uint8_t rank, town, pad[2];  // which share of the wood it stands in; 1 among a town's lots
};

struct mat4 { float m[16]; }; // column-major: m[c * 4 + r]

mat4 mul(const mat4& a, const mat4& b)
{
    mat4 o{};
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
        {
            float s = 0;
            for (int k = 0; k < 4; ++k)
                s += a.m[k * 4 + r] * b.m[c * 4 + k];
            o.m[c * 4 + r] = s;
        }
    return o;
}

struct settings
{
    float tilt_deg = 50.0f;  // from straight down, at the closest rung; the tilt follows zoom
    float fov_deg  = 35.0f;
    float height   = 4.0f;   // canonical units of rise per unit of tile height
    float bumps    = 2.0f;   // multiple of the detail layer's bump heights
    float rolling  = 1.0f;   // multiple of the rolling ground's swing
    float sun_deg  = 40.0f;  // the sun's height above the horizon (the bake's is 40)
    float sun_turn = 0.0f;   // its turn from the bake's north-west (degrees)
    float shadow   = 0.5f;   // how far a full shadow darkens (0 off)
    float buildings = 1.0f;  // multiple of the structures' authored heights
    float bump_light = 1.0f; // the detail's per-pixel relief on the mesh's light
    float trees = 1.0f;      // multiple of the trees a tile's cover density stands (0 none)
    float sky = 1.0f;        // the sky light on slopes and walls the sun does not reach
    float contact = 1.0f;    // the contact shade where solids and ground meet (0 off)
    float haze = 0.45f;      // the most the haze covers the farthest ground (0 off)
    float clouds = 0.18f;    // how much sun a drifting cloud takes (0 off)
    float waves = 2.0f;      // the water's ripples: the sky in them and the sun on them (0 off)
    float surf = 1.0f;       // foam along the shore and down a steep river (0 off)
    float rock = 1.0f;       // bare rock on ground too steep to hold soil (0 off)
    float level = 1.0f;      // each tile at one height, cliffs between (0: the sloping ground)
    float tile_bumps = 0.12f; // the most a level tile's ground stands over or under its height
    float landforms = 1.0f;  // how much of a landform's own relief stands on its level tiles
};

/// One chunk's mesh: its ground grid (drawn through the shared index buffer) and its
/// buildings (a plain triangle list), absolute canonical coordinates.
struct chunk_mesh
{
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    SDL_GPUBuffer* vbuf = nullptr;
    int grid = k_grid;            // quads per side in vbuf
    SDL_GPUBuffer* bbuf = nullptr;
    Uint32 n_building_vertices = 0;
    SDL_GPUBuffer* tbuf = nullptr;   // its trees: the conifers, then the broadleaves
    Uint32 n_trees[3] = { 0, 0, 0 };
    bool built = false;           // its buffers hold a mesh (perhaps a stale one)
    std::uint64_t built_key = 0;  // the heights it was built at: tiles and sliders
    std::uint64_t built_inst = 0; // the installations it stood
    std::uint64_t want_inst = 0;  // the installations the current source holds
    const void* src_seen = nullptr;
    int last_used = 0;
    SDL_Texture* tex = nullptr;   // this frame's bake
    float dx = 0;                 // this frame's wrap shift (canonical x)
};

struct camera
{
    bool ok = false;
    float ox = 0, oy = 0;      // canonical origin of the world frame
    float ex = 0, ey = 0, ez = 0; // eye
    float tx = 0, ty = 0, tz = 0; // target
    float fx = 0, fy = 0, fz = 0; // forward
    float sx = 0, sy = 0, sz = 0; // right
    float ux = 0, uy = 0, uz = 0; // up
    float tan_half = 0.3f, aspect = 1.0f, dist = 10.0f;
    float near_z = 0.1f, far_z = 100.0f;
    mat4 mvp{};
    view v;
};

struct state
{
    bool tried = false, ok = false;
    std::string why; // why it cannot run
    SDL_Renderer*  renderer = nullptr;
    SDL_GPUDevice* device   = nullptr;
    SDL_GPUGraphicsPipeline* pipe_chunk = nullptr; // writes the stencil
    SDL_GPUGraphicsPipeline* pipe_back  = nullptr; // draws only where no chunk drew
    SDL_GPUGraphicsPipeline* pipe_shadow = nullptr;
    SDL_GPUGraphicsPipeline* pipe_pre_chunk = nullptr; // the geometry pass, as the two above
    SDL_GPUGraphicsPipeline* pipe_pre_back  = nullptr;
    SDL_GPUGraphicsPipeline* pipe_tree = nullptr;        // the trees, in each of the three passes
    SDL_GPUGraphicsPipeline* pipe_pre_tree = nullptr;
    SDL_GPUGraphicsPipeline* pipe_shadow_tree = nullptr;
    SDL_GPUBuffer* crown_vbuf = nullptr;                 // the crown meshes: conifer, broadleaf, crag
    SDL_GPUBuffer* crown_ibuf = nullptr;
    Uint32 crown_n[3] = { 0, 0, 0 };                      // each one's indices
    // Every built tile's standing parts, as the current source lays them out: a tile's
    // buildings, and the trees of each chunk that meets it, read one layout.
    std::shared_ptr<const ui::ground::bake_source> solids_src; // held, so its address is its own
    std::unordered_map<std::size_t, std::vector<ui::ground::structure_solid>> solids;
    SDL_GPUGraphicsPipeline* pipe_ao   = nullptr;      // the contact shade
    SDL_GPUGraphicsPipeline* pipe_post = nullptr;      // the finishing pass
    SDL_GPUSampleCount samples = SDL_GPU_SAMPLECOUNT_1; // the colour pass's, what the device holds
    SDL_GPUSampler* s_clamp = nullptr;
    SDL_GPUSampler* s_near  = nullptr;
    SDL_GPUSampler* s_wrap  = nullptr; // wraps both ways: the detail textures
    SDL_GPUSampler* s_far   = nullptr; // wraps east-west: the far page is the whole body
    SDL_GPUTextureFormat depth_fmt = SDL_GPU_TEXTUREFORMAT_D16_UNORM;
    bool stencil = false;
    int target_w = 0, target_h = 0;
    bool rendered = false;
    bool active = false;
    int frame_no = 0;
    SDL_GPUTexture* shadow_map = nullptr;
    SDL_GPUTextureFormat shadow_fmt = SDL_GPU_TEXTUREFORMAT_D16_UNORM;
    SDL_GPUTexture* colour  = nullptr; // the finished frame
    SDL_GPUTexture* depth   = nullptr; // the colour pass's, at its sample count
    SDL_GPUTexture* light_ms = nullptr; // the colour pass's target; null at one sample a pixel
    SDL_GPUTexture* light   = nullptr; // ... resolved to one sample a pixel
    SDL_GPUTexture* depth1  = nullptr; // the geometry pass's depth buffer
    SDL_GPUTexture* dist    = nullptr; // each pixel's distance along the view
    SDL_GPUTexture* shut    = nullptr; // the contact shade
    SDL_Texture*    shown   = nullptr; // `colour`, wrapped for ImGui
    SDL_GPUTexture* coord   = nullptr; // each pixel's place in the drape (drape.frag.hlsl)
    SDL_Texture*    coord_shown = nullptr; // `coord`, wrapped for the renderer
    SDL_Texture*    drape   = nullptr;
    int drape_w = 0, drape_h = 0;
    int drape_gen = 0; // bumped on every new drape texture: a binding holds the old one
    SDL_GPUBuffer*  grid_ibuf = nullptr; // the k_grid index list every chunk shares, then the k_grid_fine one
    std::vector<chunk_mesh> meshes;
    // The backdrop: its own vertices and indices, around the view.
    SDL_GPUBuffer* far_vbuf = nullptr;
    SDL_GPUBuffer* far_ibuf = nullptr;
    Uint32 far_n_index = 0;
    std::uint64_t far_key = 0;
    SDL_Texture* far_tex = nullptr;
    std::size_t n_vertices = 0, n_triangles = 0, n_building_tris = 0, n_trees = 0;
    double build_ms = 0, submit_ms = 0;
    int built_this_frame = 0, pending = 0;
    bool unbudgeted = false; // set_unbudgeted: no mesh time budget (--verify)
    // The textures the heights read: the coarse detail (one channel per family) and the
    // rolling ground, CPU copies.
    int det_n = 0, roll_n = 0;
    std::vector<float> det[4];
    std::vector<float> roll;
    // The tile table, for heights.
    std::vector<std::uint32_t> tiles;
    int gw = 0, gh = 0;
    std::uint64_t tiles_hash = 0;
    std::shared_ptr<const ui::ground::bake_source> forms_src; // where the landforms, roads and rivers lie
    std::uint64_t forms_hash = 0;
    std::uint32_t height_age = 1;      // moves whenever the height field may have (height_kept)
    std::uint64_t height_age_key = 0;
    // What each tile's centre stands at in the height field, and how wide its shore is
    // (lay_shores); and whether a coast can pass within reach of the tile.
    std::vector<float> level; // the height each tile lies at (level_of)
    std::vector<float> stand_h, shore_w;
    std::vector<float> offing, fetch; // a water tile's way out from land, and the open water upwind of it: 0..1
    std::vector<float> land_by; // how far over a water tile's level the land beside it stands
    std::vector<std::uint8_t> by_coast;
    float sea = 0.0f; // the sea's level, 0..1
    camera cam;
    settings s;
};

state g;

// The sliders persist in the working directory (Ben, 2026-11-16: "decide on the default
// settings") - read at start, written on every change, one "name value" per line.
constexpr const char* k_settings_file = "ground3d_settings.txt";

struct named { const char* name; float settings::* f; };
constexpr named k_named[] = {
    { "tilt_deg", &settings::tilt_deg }, { "fov_deg", &settings::fov_deg },
    { "height", &settings::height },     { "bumps", &settings::bumps },
    { "rolling", &settings::rolling },   { "sun_deg", &settings::sun_deg },
    { "sun_turn", &settings::sun_turn }, { "shadow", &settings::shadow },
    { "buildings", &settings::buildings }, { "bump_light", &settings::bump_light },
    { "trees", &settings::trees },       { "sky", &settings::sky },
    { "contact", &settings::contact },   { "haze", &settings::haze },
    { "clouds", &settings::clouds },     { "waves", &settings::waves },
    { "surf", &settings::surf },         { "rock", &settings::rock },
    { "level", &settings::level },       { "landforms", &settings::landforms },
    { "tile_bumps", &settings::tile_bumps },
};

void load_settings()
{
    std::ifstream f(k_settings_file);
    std::string name;
    float v = 0;
    while (f >> name >> v)
        for (const named& n : k_named)
            if (name == n.name && std::isfinite(v))
                g.s.*(n.f) = v;
}

void save_settings()
{
    std::ofstream f(k_settings_file, std::ios::trunc);
    for (const named& n : k_named)
        f << n.name << ' ' << g.s.*(n.f) << std::endl;
}

bool load_grey(const char* path, int& n, std::vector<float>& out)
{
    std::ifstream f(path, std::ios::binary);
    if (!f)
        return false;
    const std::vector<std::uint8_t> file{ std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>() };
    int w = 0, h = 0;
    std::vector<std::uint8_t> rgba;
    std::string err;
    if (!ui::png_decode_rgba(file, w, h, rgba, err) || w != h || w <= 0)
        return false;
    n = w;
    out.resize(static_cast<std::size_t>(w) * h);
    for (std::size_t i = 0; i < out.size(); ++i)
        out[i] = rgba[i * 4] / 255.0f;
    return true;
}

float sample_wrap(const std::vector<float>& t, int n, float u, float v) // bilinear, wrapped
{
    u = u - std::floor(u);
    v = v - std::floor(v);
    const float fx = u * n - 0.5f, fy = v * n - 0.5f;
    const int x0 = static_cast<int>(std::floor(fx)), y0 = static_cast<int>(std::floor(fy));
    const float ax = fx - x0, ay = fy - y0;
    auto at = [&](int x, int y) {
        x = ((x % n) + n) % n;
        y = ((y % n) + n) % n;
        return t[static_cast<std::size_t>(y) * n + x];
    };
    return (at(x0, y0) * (1 - ax) + at(x0 + 1, y0) * ax) * (1 - ay)
         + (at(x0, y0 + 1) * (1 - ax) + at(x0 + 1, y0 + 1) * ax) * ay;
}

void centre_of(int c, int r, float& x, float& y)
{
    x = k_s3 * (c + 0.5f * (r & 1));
    y = 1.5f * r;
}

void nearest_cell(float px, float py, int& bc, int& br)
{
    const int r0 = static_cast<int>(std::floor(py / 1.5f));
    float bd = 1e30f;
    bc = 0; br = r0;
    for (int k = 0; k < 2; ++k)
    {
        const int r = r0 + k;
        const int c = static_cast<int>(std::lround(px / k_s3 - 0.5f * (r & 1)));
        float cx, cy;
        centre_of(c, r, cx, cy);
        const float dd = (px - cx) * (px - cx) + (py - cy) * (py - cy);
        if (dd < bd) { bd = dd; bc = c; br = r; }
    }
}

std::uint32_t tile_at(int c, int r)
{
    if (r < 0 || r >= g.gh || g.gw <= 0)
        return 0u;
    c = ((c % g.gw) + g.gw) % g.gw;
    return g.tiles[static_cast<std::size_t>(r) * g.gw + c];
}

// Level tiles: no height kept yet, and half the width of a cliff and of a road's ramp.
constexpr float k_no_level = 1e8f, k_cliff_half = 0.085f, k_ramp_half = 0.30f;
float tile_height(std::uint32_t t) { return static_cast<float>(t >> 24) / 255.0f; }
bool is_land(std::uint32_t t) { return (t & 0xFFu) != 0u; }
// A land tile's third byte: 255 a mountain, else the thirds of its set's height it takes, and
// 4 more where something is built and 8 where a landform stands (land_forms.hpp).
bool is_mountain(std::uint32_t t) { return is_land(t) && ((t >> 16) & 0xFFu) == 255u; }
std::uint8_t set_of(std::uint32_t t) { return is_land(t) ? static_cast<std::uint8_t>(255u - (t & 0xFFu)) : std::uint8_t{0}; }
bool is_water(std::uint32_t t) { return !is_land(t) && ((t >> 8) & 0xFFu) == 255u; }

std::size_t tile_index(int c, int r) // r on the grid
{
    return static_cast<std::size_t>(r) * g.gw + static_cast<std::size_t>(((c % g.gw) + g.gw) % g.gw);
}

// Where a point lies against the painted coast.
struct coast
{
    float d = 9.0f;     // canonical units from it: above zero on land, below on water
    float level = 0.0f; // the level of the water there (tile height units)
    std::uint32_t tile = 0; // the tile that owns the point's paint
};

coast coast_at(float px, float py, int c0, int r0)
{
    coast o;
    o.tile = tile_at(c0, r0);
    o.level = g.sea;
    if (r0 < 0 || r0 >= g.gh || g.by_coast.empty())
        return o;
    if (!g.by_coast[tile_index(c0, r0)])
    {
        if (is_water(o.tile))
        { o.d = -9.0f; o.level = g.stand_h[tile_index(c0, r0)]; }
        return o;
    }
    double wx, wy;
    ui::ground::coast_warp(g.gw, px, py, wx, wy);
    int c, r;
    nearest_cell(static_cast<float>(wx), static_cast<float>(wy), c, r);
    o.tile = tile_at(c, r);
    const bool land = is_land(o.tile), water = is_water(o.tile);
    if (!land && !water)
        return o;
    if (water)
        o.level = g.stand_h[tile_index(c, r)];
    float cx, cy;
    centre_of(c, r, cx, cy);
    const float vx = static_cast<float>(wx) - cx, vy = static_cast<float>(wy) - cy;
    const float own = vx * vx + vy * vy;
    float best = 9.0f;
    for (int k = 0; k < 6; ++k)
    {
        constexpr float sixth = 1.0471976f;
        const float ex = k_s3 * std::cos(k * sixth), ey = k_s3 * std::sin(k * sixth);
        int nc, nr;
        nearest_cell(cx + ex, cy + ey, nc, nr);
        const std::uint32_t t = tile_at(nc, nr);
        if (land ? !is_water(t) : !is_land(t))
            continue;
        const float d = ((vx - ex) * (vx - ex) + (vy - ey) * (vy - ey) - own) / (2.0f * k_s3);
        if (d < best)
        {
            best = d;
            if (land)
                o.level = g.stand_h[tile_index(nc, nr)];
        }
    }
    o.d = land ? best : -best;
    return o;
}

// Water lies level, and land stands over it (RENDERING.md § The 3D ground, "Water lies
// level"): the sea at its one level, a lake at its lowest tile's; and each tile's shore, wide
// and low on soft ground, narrow and tall on rock.
void lay_shores()
{
    const std::size_t n = g.tiles.size();
    g.stand_h.assign(n, g.sea);
    g.shore_w.assign(n, 0.4f);
    g.by_coast.assign(n, 0);
    const auto ring = [&](int c, int r, auto&& f) {
        float cx, cy;
        centre_of(c, r, cx, cy);
        for (int k = 0; k < 6; ++k)
        {
            int nc, nr;
            nearest_cell(cx + k_s3 * std::cos(k * 1.0471976f), cy + k_s3 * std::sin(k * 1.0471976f), nc, nr);
            if (nr >= 0 && nr < g.gh)
                f(tile_index(nc, nr), nc, nr);
        }
    };
    const auto lake = [&](std::size_t i) { return is_water(g.tiles[i]) && ((g.tiles[i] >> 16) & 0xFFu) != 0u; };
    std::vector<std::uint8_t> seen(n, 0);
    std::vector<std::size_t> body;
    for (int r = 0; r < g.gh; ++r)
        for (int c = 0; c < g.gw; ++c)
        {
            const std::size_t i = tile_index(c, r);
            const std::uint32_t t = g.tiles[i];
            if (is_land(t))
            {
                g.stand_h[i] = std::max(tile_height(t), g.sea);
                const std::uint32_t fam = (t >> 8) & 0xFFu;
                g.shore_w[i] = is_mountain(t) ? 0.13f : fam == 3u ? 0.17f : fam == 1u ? 0.30f : 0.42f;
            }
            else if (lake(i) && !seen[i])
            {
                // A lake is one sheet, at its lowest tile; one that meets the sea is the sea's.
                body.assign(1, i);
                seen[i] = 1;
                float low = tile_height(t);
                bool sea = false;
                for (std::size_t k = 0; k < body.size(); ++k)
                    ring(static_cast<int>(body[k] % g.gw), static_cast<int>(body[k] / g.gw), [&](std::size_t j, int, int) {
                        if (lake(j) && !seen[j])
                        { seen[j] = 1; body.push_back(j); low = std::min(low, tile_height(g.tiles[j])); }
                        else if (is_water(g.tiles[j]) && !lake(j))
                            sea = true;
                    });
                for (const std::size_t j : body)
                    g.stand_h[j] = sea ? g.sea : std::max(low, g.sea);
            }
        }
    g.land_by.assign(n, 0.0f);
    for (int r = 0; r < g.gh; ++r)
        for (int c = 0; c < g.gw; ++c)
        {
            const std::size_t i = tile_index(c, r);
            if (!is_water(g.tiles[i]))
                continue;
            float rise = 0.0f, wide = 0.0f;
            int k = 0;
            ring(c, r, [&](std::size_t j, int, int) {
                if (!is_land(g.tiles[j]))
                    return;
                const float w = g.shore_w[j], keep = std::clamp(1.1f - 1.8f * w, 0.3f, 0.9f);
                rise += std::max(0.0f, g.stand_h[j] - g.stand_h[i]) * keep;
                wide += w;
                ++k;
            });
            if (k > 0)
            { g.land_by[i] = rise / k; g.shore_w[i] = wide / k; }
        }
    // How far out each tile lies, in rings from the nearest land, and how far the wind has run
    // over open water to reach it: the sea's depth of colour and its roughness.
    constexpr int k_out = 9, k_fetch = 7;
    g.offing.assign(n, 1.0f);
    g.fetch.assign(n, 1.0f);
    std::vector<std::size_t> front, next;
    for (std::size_t i = 0; i < n; ++i)
        if (is_land(g.tiles[i]))
        { g.offing[i] = g.fetch[i] = 0.0f; front.push_back(i); }
    for (int step = 1; step < k_out && !front.empty(); ++step, front.swap(next))
    {
        next.clear();
        for (const std::size_t i : front)
            ring(static_cast<int>(i % g.gw), static_cast<int>(i / g.gw), [&](std::size_t j, int, int) {
                if (g.offing[j] == 1.0f)
                { g.offing[j] = static_cast<float>(step) / k_out; next.push_back(j); }
            });
    }
    for (int r = 0; r < g.gh; ++r)
        for (int c = 0; c < g.gw; ++c)
        {
            const std::size_t i = tile_index(c, r);
            if (is_land(g.tiles[i]))
                continue;
            float cx, cy;
            centre_of(c, r, cx, cy);
            for (int k = 1; k <= k_fetch; ++k)
            {
                int uc, ur;
                nearest_cell(cx - k_wind[0] * k_s3 * k, cy - k_wind[1] * k_s3 * k, uc, ur);
                if (is_land(tile_at(uc, ur)))
                { g.fetch[i] = static_cast<float>(k - 1) / k_fetch; break; }
            }
        }
    for (std::vector<float>* f : { &g.offing, &g.fetch, &g.fetch }) // no hex steps in either
    {
        const std::vector<float> was = *f;
        for (int r = 0; r < g.gh; ++r)
            for (int c = 0; c < g.gw; ++c)
            {
                const std::size_t i = tile_index(c, r);
                float sum = 2.0f * was[i], w = 2.0f;
                ring(c, r, [&](std::size_t j, int, int) { sum += was[j]; w += 1.0f; });
                (*f)[i] = sum / w;
            }
    }
    // A coast passes within the paint's warp and blend of a tile: two rings.
    for (int r = 0; r < g.gh; ++r)
        for (int c = 0; c < g.gw; ++c)
        {
            const std::size_t i = tile_index(c, r);
            if (!is_water(g.tiles[i]))
                continue;
            bool shore = false;
            ring(c, r, [&](std::size_t j, int, int) { shore = shore || is_land(g.tiles[j]); });
            if (!shore)
                continue;
            g.by_coast[i] = 1;
            ring(c, r, [&](std::size_t j, int nc, int nr) {
                g.by_coast[j] = 1;
                ring(nc, nr, [&](std::size_t m, int, int) { g.by_coast[m] = 1; });
            });
        }
}

// The sea's offing and fetch at a canonical point, smooth across tiles.
void sea_smooth(float px, float py, float& offing, float& fetch)
{
    offing = fetch = 0.0f;
    if (g.offing.empty())
        return;
    int c0, r0;
    nearest_cell(px, py, c0, r0);
    float w = 0.0f;
    for (int r = std::max(0, r0 - 1); r <= std::min(g.gh - 1, r0 + 1); ++r)
        for (int c = c0 - 2; c <= c0 + 2; ++c)
        {
            float cx, cy;
            centre_of(c, r, cx, cy);
            const float k = 1.0f - ((px - cx) * (px - cx) + (py - cy) * (py - cy)) / (2.0f * 2.0f);
            if (k <= 0.0f)
                continue;
            const std::size_t i = tile_index(c, r);
            offing += k * k * g.offing[i];
            fetch += k * k * g.fetch[i];
            w += k * k;
        }
    if (w > 0.0f)
    { offing /= w; fetch /= w; }
}

// The height a tile's centre gives the land around it. A water tile beside land stands as its
// shore does, so rock keeps its height to the brink and soft ground falls away toward it.
float land_stand(int c, int r, float& shore)
{
    const std::uint32_t t = tile_at(c, r);
    shore = 0.4f;
    if (r < 0 || r >= g.gh || g.stand_h.empty())
        return g.sea;
    const std::size_t i = tile_index(c, r);
    shore = g.shore_w[i];
    if (!is_water(t))
        return g.stand_h[i];
    return g.stand_h[i] + g.land_by[i];
}

// What the tile sets raise the ground by at a point whose three nearest tiles weigh @p w. A
// set's share runs out across the side it shares with other ground; under a works or a town
// the ground is level, at the height it has at the tile's middle.
float sets_rise(float px, float py, const int (&c)[3], const int (&r)[3], const float (&w)[3], bool forms)
{
    namespace ts = ui::ground::sets;
    std::uint32_t t[3];
    bool any = false;
    for (int i = 0; i < 3; ++i)
    {
        t[i] = tile_at(c[i], r[i]);
        any = any || (set_of(t[i]) != ts::k_none && !is_mountain(t[i]) && ((t[i] >> 16) & 3u) != 0u);
    }
    const ui::ground::bake_source* const src = g.forms_src.get();
    namespace fm = ui::ground::forms;
    if (!any && !src)
        return 0.0f;
    const auto raised = [&](float x, float y) {
        fm::relief o = src ? fm::relief_at(*src, x, y, false) : fm::relief{};
        if (!forms && src)
            o.rise -= fm::relief_at(*src, x, y, false, false).rise;
        if (!any)
            return o.rise;
        ts::spot shared = ts::spot_at(g.gw, x, y);
        shared.a.ease = shared.b.ease = o.ease;
        float sum = o.rise;
        for (int i = 0; i < 3; ++i)
        {
            const std::uint8_t kind = set_of(t[i]);
            const bool one = src && ts::one_form(kind) && c[i] + g.gw * 2 >= 0 && r[i] >= 0 && r[i] < g.gh;
            if (kind == ts::k_none || is_mountain(t[i]))
                continue;
            float share = 0.0f; // of this kind, over the three; counted at its first tile
            bool first = true;
            for (int j = 0; j < 3; ++j)
                if (set_of(t[j]) == kind && (!one || src->seat[tile_index(c[j], r[j])] == src->seat[tile_index(c[i], r[i])]))
                {
                    first = first && j >= i;
                    share += w[j] * (is_mountain(t[j]) ? 0.0f : static_cast<float>((t[j] >> 16) & 3u) / 3.0f);
                }
            if (first && share > 0.0f)
                sum += share * ts::rise(kind, one ? fm::spot_for(*src, kind, static_cast<int>(tile_index(c[i], r[i])), shared, x, y) : shared);
        }
        return sum;
    };
    const float h = raised(px, py);
    const bool built = is_mountain(t[0]) ? src && r[0] >= 0 && r[0] < g.gh && src->inst.of_tile.size() == g.tiles.size()
                                               && src->inst.of_tile[tile_index(c[0], r[0])] >= 0
                                         : ((t[0] >> 18) & 1u) != 0u;
    if (!built)
        return h;
    float cx, cy;
    centre_of(c[0], r[0], cx, cy);
    const float k = ts::step3(0.82f, 0.50f, std::hypot(px - cx, py - cy));
    return k <= 0.0f ? h : h + (std::clamp(raised(cx, cy), -0.25f, 0.35f) - h) * k;
}

// The sloping ground at canonical (px, py), before it is levelled: the plane through the three nearest tile
// centres, the rolling ground and what the sets and (@p forms) the landforms raise. @p wide
// gets the width of the shore there.
float sloped_at(float px, float py, int c0, int r0, bool forms, float& wide)
{
    float x0, y0;
    centre_of(c0, r0, x0, y0);
    const float vx = px - x0, vy = py - y0;
    const float sixth = 1.0471976f;
    const float ka = std::atan2(vy, vx) / sixth;
    const float k = std::round(ka);
    const float k2 = (ka - k) >= 0.0f ? k + 1.0f : k - 1.0f;
    int c1, r1, c2, r2;
    nearest_cell(x0 + k_s3 * std::cos(k * sixth), y0 + k_s3 * std::sin(k * sixth), c1, r1);
    nearest_cell(x0 + k_s3 * std::cos(k2 * sixth), y0 + k_s3 * std::sin(k2 * sixth), c2, r2);
    const float hs = g.s.height;
    float w0, w1, w2;
    const float h0 = land_stand(c0, r0, w0) * hs, h1 = land_stand(c1, r1, w1) * hs,
                h2 = land_stand(c2, r2, w2) * hs;
    float x1, y1, x2, y2;
    centre_of(c1, r1, x1, y1);
    centre_of(c2, r2, x2, y2);
    const float e1x = x1 - x0, e1y = y1 - y0, e2x = x2 - x0, e2y = y2 - y0;
    const float det = e1x * e2y - e1y * e2x;
    float h = h0;
    wide = w0;
    if (std::fabs(det) > 1e-4f)
    {
        const float gx = ((h1 - h0) * e2y - (h2 - h0) * e1y) / det;
        const float gy = ((h2 - h0) * e1x - (h1 - h0) * e2x) / det;
        h += gx * vx + gy * vy;
        const float b1 = (vx * e2y - vy * e2x) / det, b2 = (e1x * vy - e1y * vx) / det;
        h += sets_rise(px, py, { c0, c1, c2 }, { r0, r1, r2 }, { 1.0f - b1 - b2, b1, b2 }, forms) * std::min(1.0f, hs * 0.25f);
        wide += (((w1 - w0) * e2y - (w2 - w0) * e1y) * vx + ((w2 - w0) * e1x - (w1 - w0) * e2x) * vy) / det;
    }
    if (g.roll_n > 0)
        h += (sample_wrap(g.roll, g.roll_n, px / k_rolling_period, py / k_rolling_period) - 0.5f)
           * k_rolling_swing * g.s.rolling;
    return h;
}

// The one height a tile's ground lies at: the mean of the sloping ground over it. A water
// tile takes its land neighbours' mean, so a shore keeps its land's height. Kept until the
// height field moves; every core may ask at once, since each would work out the same value.
float level_of(int c, int r)
{
    if (r < 0 || r >= g.gh || g.level.empty())
        return g.sea * g.s.height;
    const std::size_t i = tile_index(c, r);
    std::atomic_ref<float> kept(g.level[i]);
    float v = kept.load(std::memory_order_relaxed);
    if (v < k_no_level)
        return v;
    float x0, y0;
    centre_of(c, r, x0, y0);
    constexpr float sixth = 1.0471976f;
    float sum = 0.0f, n = 0.0f, wide;
    if (is_water(g.tiles[i]))
    {
        for (int k = 0; k < 6; ++k)
        {
            int nc, nr;
            nearest_cell(x0 + k_s3 * std::cos(k * sixth), y0 + k_s3 * std::sin(k * sixth), nc, nr);
            if (nr >= 0 && nr < g.gh && !is_water(tile_at(nc, nr)))
            { sum += level_of(nc, nr); n += 1.0f; }
        }
        v = n > 0.0f ? sum / n : g.stand_h[i] * g.s.height;
    }
    else
    {
        for (int k = 0; k < 13; ++k)
        {
            const float d = k == 0 ? 0.0f : k < 7 ? 0.42f : 0.74f, a = (k + (k < 7 ? 0.0f : 0.5f)) * sixth;
            sum += sloped_at(x0 + d * std::cos(a), y0 + d * std::sin(a), c, r, g.s.landforms <= 0.0f, wide);
        }
        v = sum / 13.0f;
    }
    kept.store(v, std::memory_order_relaxed);
    return v;
}

// What the ground at @p sloped stands at in tile (c, r): its own relief, held to within the
// bumps' limit of the tile's height. A volcano's cone is a landform, and keeps its height.
float held_at(float sloped, int c, int r)
{
    const float own = level_of(c, r);
    const std::uint32_t t = tile_at(c, r);
    const float most = std::max(g.s.tile_bumps, set_of(t) == ui::ground::sets::k_cone && !is_mountain(t) ? g.s.landforms : 0.0f);
    return most <= 0.0f ? own : own + most * std::tanh((sloped - own) / most);
}

// Near-level ground at canonical (px, py) in tile (c0, r0): gentle relief about the tile's
// height, and a cliff to a neighbour's across the side between them where they stand far
// apart. Where a river crosses, a ramp; a road crosses on a viaduct.
float stepped_at(float px, float py, int c0, int r0)
{
    float x0, y0;
    centre_of(c0, r0, x0, y0);
    float wide;
    const float sloped = sloped_at(px, py, c0, r0, false, wide);
    const float own = held_at(sloped, c0, r0);
    const ui::ground::bake_source* const src = g.forms_src.get();
    float half = -1.0f; // the cliff's half-width, asked for only beside one
    float sum = own, all = 1.0f;
    for (int k = 0; k < 6; ++k)
    {
        constexpr float sixth = 1.0471976f;
        const float ex = std::cos(k * sixth), ey = std::sin(k * sixth);
        const float d = 0.5f * k_s3 - ((px - x0) * ex + (py - y0) * ey); // to the side
        if (d >= k_ramp_half)
            continue;
        int nc, nr;
        nearest_cell(x0 + k_s3 * ex, y0 + k_s3 * ey, nc, nr);
        if (half < 0.0f)
        {
            // A river eases the cliff into a ramp; a road crosses it on a viaduct (build_routes).
            const float by = 1.0f - (src ? ui::ground::forms::relief_at(*src, px, py, false).wet_ease : 1.0f);
            // Marsh, salt and ice hold still water across their sides: no cliff cuts one.
            float wet = 0.0f;
            for (int j = -1; j < 6; ++j)
            {
                const float qx = j < 0 ? x0 : x0 + k_s3 * std::cos(j * sixth), qy = j < 0 ? y0 : y0 + k_s3 * std::sin(j * sixth);
                int qc, qr;
                nearest_cell(qx, qy, qc, qr);
                const std::uint8_t kind = set_of(tile_at(qc, qr));
                if (kind == ui::ground::sets::k_pools || kind == ui::ground::sets::k_salt || kind == ui::ground::sets::k_ice)
                    wet = std::max(wet, ui::ground::sets::step3(1.35f, 1.0f, std::hypot(px - qx, py - qy)));
            }
            half = k_cliff_half + (k_ramp_half - k_cliff_half) * std::max(by * by * by, wet);
        }
        const float t = 0.5f - 0.5f * std::max(d, 0.0f) / half;
        if (t <= 0.0f)
            continue;
        const float f = t * t * (3.0f - 2.0f * t), u = f / (1.0f - f);
        sum += u * held_at(sloped, nc, nr);
        all += u;
    }
    return sum / all;
}

// The height field at canonical (px, py): each tile level at its mean height with cliffs
// between (RENDERING.md § Level tiles), the landforms' own relief, and the shore.
float height_at(float px, float py, bool bumps = true, float* shore = nullptr)
{
    if (shore)
        *shore = 9.0f;
    if (g.gw <= 0)
        return 0.0f;
    int c0, r0;
    nearest_cell(px, py, c0, r0);
    const coast co = coast_at(px, py, c0, r0);
    if (shore)
        *shore = co.d;
    if (co.d < 0.0f)
        return co.level * g.s.height; // water lies level
    const float hs = g.s.height;
    float h, wide = 0.2f;
    if (g.s.level > 0.0f)
    {
        h = stepped_at(px, py, c0, r0);
        if (g.s.landforms > 0.0f && g.forms_src)
            h += ui::ground::forms::relief_at(*g.forms_src, px, py, false, false).rise * g.s.landforms * std::min(1.0f, hs * 0.25f);
        bumps = false;
    }
    else
        h = sloped_at(px, py, c0, r0, true, wide);
    const std::uint32_t t0 = co.tile;
    if (g.forms_src && r0 >= 0 && r0 < g.gh && g.forms_src->inst.of_tile.size() == g.tiles.size())
        if (const std::size_t at = tile_index(c0, r0); g.forms_src->inst.of_tile[at] >= 0) // a pit, or a town sunk in a crater
        {
            float cx, cy;
            centre_of(c0, r0, cx, cy);
            h -= ui::ground::installation_dug(*g.forms_src, at, px - cx, py - cy) * std::min(1.0f, hs * 0.25f);
        }
    if (bumps && g.det_n > 0 && is_land(t0)) // land only
    {
        const int fam = std::clamp(static_cast<int>((t0 >> 8) & 0xFFu), 0, 3);
        const bool mountain = is_mountain(t0);
        const float amp = (ui::ground::sets::narrow_forms(set_of(t0)) ? 0.3f : 1.0f) * k_bump[fam] * (mountain ? k_mountain_mul : 1.0f) * g.s.bumps;
        h += (sample_wrap(g.det[fam], g.det_n, px / k_detail_period, py / k_detail_period) - 0.5f) * amp;
    }
    if (co.d < 2.0f)
    {
        // The shore: a narrow flat strand at the water's edge, then up to the land's own
        // height, which near the water never drops under it.
        wide = std::clamp(wide, 0.12f, 0.45f);
        const float lo = co.level * hs + 0.008f;
        const float up = std::clamp((co.d - k_strand) / wide, 0.0f, 1.0f);
        h = lo + (std::max(h, lo + 0.04f) - lo) * up * up * (3.0f - 2.0f * up);
    }
    return h;
}

float max_height() { return g.s.height + 0.5f * k_rolling_swing * g.s.rolling + 0.5f * 0.25f * g.s.bumps + 0.05f + std::max(ui::ground::sets::k_rise_max, ui::ground::forms::k_rise_max); }
float min_height() { return -0.5f * k_rolling_swing * g.s.rolling - 0.5f * 0.25f * g.s.bumps - 0.08f + std::min(ui::ground::sets::k_rise_min, ui::ground::forms::k_rise_min); }

bool fail(const char* what)
{
    g.why = std::string(what) + ": " + SDL_GetError();
    SDL_Log("ground_slice_3d: %s", g.why.c_str());
    return false;
}

// The colour and depth targets at w x h, remade when the size changes, the colour one
// wrapped as an SDL_Texture for ImGui.
bool ensure_target(int w, int h)
{
    w = std::clamp(w, 64, 7680);
    h = std::clamp(h, 64, 4320);
    if (g.colour && w == g.target_w && h == g.target_h)
        return true;
    if (g.shown)  { SDL_DestroyTexture(g.shown); g.shown = nullptr; }
    if (g.colour) { SDL_ReleaseGPUTexture(g.device, g.colour); g.colour = nullptr; }
    if (g.coord_shown) { SDL_DestroyTexture(g.coord_shown); g.coord_shown = nullptr; }
    if (g.coord)  { SDL_ReleaseGPUTexture(g.device, g.coord); g.coord = nullptr; }
    for (SDL_GPUTexture** t : { &g.depth, &g.light_ms, &g.light, &g.depth1, &g.dist, &g.shut })
        if (*t) { SDL_ReleaseGPUTexture(g.device, *t); *t = nullptr; }
    g.target_w = g.target_h = 0;
    SDL_GPUTextureCreateInfo tci{};
    tci.type = SDL_GPU_TEXTURETYPE_2D;
    tci.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    tci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    tci.width = static_cast<Uint32>(w);
    tci.height = static_cast<Uint32>(h);
    tci.layer_count_or_depth = 1;
    tci.num_levels = 1;
    g.colour = SDL_CreateGPUTexture(g.device, &tci);
    if (!g.colour)
        return fail("colour target");
    g.coord = SDL_CreateGPUTexture(g.device, &tci);
    if (!g.coord)
        return fail("drape coordinate target");
    tci.format = k_light_fmt;
    g.light = SDL_CreateGPUTexture(g.device, &tci);
    tci.format = k_dist_fmt;
    g.dist = SDL_CreateGPUTexture(g.device, &tci);
    tci.format = SDL_GPU_TEXTUREFORMAT_R8_UNORM;
    g.shut = SDL_CreateGPUTexture(g.device, &tci);
    if (!g.light || !g.dist || !g.shut)
        return fail("finishing targets");
    tci.format = g.depth_fmt;
    tci.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
    g.depth1 = SDL_CreateGPUTexture(g.device, &tci);
    tci.sample_count = g.samples;
    g.depth = SDL_CreateGPUTexture(g.device, &tci);
    if (!g.depth || !g.depth1)
        return fail("depth target");
    if (g.samples != SDL_GPU_SAMPLECOUNT_1)
    {
        tci.format = k_light_fmt;
        tci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        g.light_ms = SDL_CreateGPUTexture(g.device, &tci);
        if (!g.light_ms)
            return fail("anti-aliased target");
    }
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, SDL_PIXELFORMAT_ABGR8888);
    SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_ACCESS_NUMBER, SDL_TEXTUREACCESS_STATIC);
    SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, w);
    SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, h);
    SDL_SetPointerProperty(props, SDL_PROP_TEXTURE_CREATE_GPU_TEXTURE_POINTER, g.colour);
    g.shown = SDL_CreateTextureWithProperties(g.renderer, props);
    SDL_SetPointerProperty(props, SDL_PROP_TEXTURE_CREATE_GPU_TEXTURE_POINTER, g.coord);
    g.coord_shown = SDL_CreateTextureWithProperties(g.renderer, props);
    SDL_DestroyProperties(props);
    if (!g.shown)
        return fail("wrapping the frame for ImGui");
    if (!g.coord_shown)
        return fail("wrapping the drape coordinates");
    // Read texel for texel, and the drape it fetches is premultiplied.
    SDL_SetTextureScaleMode(g.coord_shown, SDL_SCALEMODE_NEAREST);
    SDL_SetTextureBlendMode(g.coord_shown, SDL_BLENDMODE_BLEND_PREMULTIPLIED);
    g.target_w = w;
    g.target_h = h;
    return true;
}

SDL_GPUBuffer* make_buffer(SDL_GPUBufferUsageFlags usage, Uint32 bytes)
{
    SDL_GPUBufferCreateInfo bci{};
    bci.usage = usage;
    bci.size = std::max<Uint32>(bytes, 16);
    return SDL_CreateGPUBuffer(g.device, &bci);
}

// Uploads @p n blocks into their buffers in one copy pass.
struct upload_item { SDL_GPUBuffer* buf; const void* data; Uint32 bytes; };
bool upload(const upload_item* items, int n)
{
    Uint32 total = 0;
    for (int i = 0; i < n; ++i)
        total += items[i].bytes;
    if (total == 0)
        return true;
    SDL_GPUTransferBufferCreateInfo tbi{};
    tbi.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tbi.size = total;
    SDL_GPUTransferBuffer* tb = SDL_CreateGPUTransferBuffer(g.device, &tbi);
    if (!tb)
        return fail("transfer buffer");
    auto* dst = static_cast<std::uint8_t*>(SDL_MapGPUTransferBuffer(g.device, tb, false));
    if (!dst)
    {
        SDL_ReleaseGPUTransferBuffer(g.device, tb);
        return fail("mapping the transfer buffer");
    }
    Uint32 off = 0;
    for (int i = 0; i < n; ++i)
    {
        std::memcpy(dst + off, items[i].data, items[i].bytes);
        off += items[i].bytes;
    }
    SDL_UnmapGPUTransferBuffer(g.device, tb);
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(g.device);
    if (!cmd)
    {
        SDL_ReleaseGPUTransferBuffer(g.device, tb);
        return fail("command buffer");
    }
    SDL_GPUCopyPass* cp = SDL_BeginGPUCopyPass(cmd);
    off = 0;
    for (int i = 0; i < n; ++i)
    {
        if (items[i].bytes == 0)
            continue;
        SDL_GPUTransferBufferLocation src{ tb, off };
        SDL_GPUBufferRegion reg{ items[i].buf, 0, items[i].bytes };
        SDL_UploadToGPUBuffer(cp, &src, &reg, false);
        off += items[i].bytes;
    }
    SDL_EndGPUCopyPass(cp);
    SDL_SubmitGPUCommandBuffer(cmd);
    SDL_ReleaseGPUTransferBuffer(g.device, tb);
    return true;
}

// What a mesh pipeline draws into: the sun's depth, the geometry pass's drape coordinate
// and distance, or the colour pass's light.
enum class pass_kind { shadow, geometry, light };

SDL_GPUGraphicsPipeline* make_pipeline(SDL_GPUShader* vsh, SDL_GPUShader* fsh, pass_kind kind, int stencil_mode,
                                       bool trees = false)
{
    SDL_GPUVertexBufferDescription vbd[2]{};
    vbd[0].slot = 0;
    vbd[0].pitch = sizeof(vertex);
    vbd[0].input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
    vbd[1].slot = 1;
    vbd[1].pitch = sizeof(tree);
    vbd[1].input_rate = SDL_GPU_VERTEXINPUTRATE_INSTANCE;
    SDL_GPUVertexAttribute attrs[7]{};
    attrs[0].location = 0; attrs[0].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3; attrs[0].offset = offsetof(vertex, x);
    attrs[1].location = 1; attrs[1].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2; attrs[1].offset = offsetof(vertex, u);
    attrs[2].location = 2; attrs[2].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3; attrs[2].offset = offsetof(vertex, nx);
    attrs[3].location = 3; attrs[3].format = SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM; attrs[3].offset = offsetof(vertex, r);
    attrs[4] = { 4, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(tree, x) };
    attrs[5] = { 5, 1, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(tree, r) };
    attrs[6] = { 6, 1, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(tree, rank) };
    SDL_GPUColorTargetDescription ctd[2]{};
    ctd[0].format = kind == pass_kind::light ? k_light_fmt : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ctd[1].format = k_dist_fmt;
    if (trees && kind == pass_kind::geometry)
        // A tree takes the drape of the ground behind it: a border or a wash then crosses a
        // wood unbroken, not stepped from crown to crown.
        ctd[0].blend_state.enable_color_write_mask = true; // its mask stays empty
    SDL_GPUGraphicsPipelineCreateInfo pci{};
    pci.vertex_shader = vsh;
    pci.fragment_shader = fsh;
    pci.vertex_input_state.vertex_buffer_descriptions = vbd;
    pci.vertex_input_state.num_vertex_buffers = trees ? 2 : 1;
    pci.vertex_input_state.vertex_attributes = attrs;
    pci.vertex_input_state.num_vertex_attributes = trees ? 7 : 4;
    pci.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pci.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    pci.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pci.depth_stencil_state.enable_depth_test = true;
    pci.depth_stencil_state.enable_depth_write = true;
    pci.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS;
    if (kind != pass_kind::shadow)
    {
        pci.target_info.color_target_descriptions = ctd;
        pci.target_info.num_color_targets = kind == pass_kind::geometry ? 2 : 1;
        if (kind == pass_kind::light)
            pci.multisample_state.sample_count = g.samples;
        pci.target_info.depth_stencil_format = g.depth_fmt;
        if (g.stencil && stencil_mode != 0)
        {
            SDL_GPUStencilOpState so{};
            so.fail_op = SDL_GPU_STENCILOP_KEEP;
            so.depth_fail_op = SDL_GPU_STENCILOP_KEEP;
            if (stencil_mode == 1) // the chunks mark where they drew
            {
                so.pass_op = SDL_GPU_STENCILOP_REPLACE;
                so.compare_op = SDL_GPU_COMPAREOP_ALWAYS;
                so.depth_fail_op = SDL_GPU_STENCILOP_REPLACE;
            }
            else // the backdrop draws only where none did
            {
                so.pass_op = SDL_GPU_STENCILOP_KEEP;
                so.compare_op = SDL_GPU_COMPAREOP_NOT_EQUAL;
            }
            pci.depth_stencil_state.enable_stencil_test = true;
            pci.depth_stencil_state.front_stencil_state = so;
            pci.depth_stencil_state.back_stencil_state = so;
            pci.depth_stencil_state.compare_mask = 0xFF;
            pci.depth_stencil_state.write_mask = 0xFF;
        }
    }
    else
        pci.target_info.depth_stencil_format = g.shadow_fmt;
    pci.target_info.has_depth_stencil_target = true;
    return SDL_CreateGPUGraphicsPipeline(g.device, &pci);
}

// A pipeline over the whole target: slice3d_full's triangle, no buffers, no depth.
SDL_GPUGraphicsPipeline* make_full_pipeline(SDL_GPUShader* vsh, SDL_GPUShader* fsh, SDL_GPUTextureFormat format)
{
    SDL_GPUColorTargetDescription ctd{};
    ctd.format = format;
    SDL_GPUGraphicsPipelineCreateInfo pci{};
    pci.vertex_shader = vsh;
    pci.fragment_shader = fsh;
    pci.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pci.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    pci.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pci.target_info.color_target_descriptions = &ctd;
    pci.target_info.num_color_targets = 1;
    return SDL_CreateGPUGraphicsPipeline(g.device, &pci);
}

// The crown meshes every tree is an instance of, one unit tall and one in radius: a
// conifer of two tiers, and a broadleaf's crown of faceted leaf clumps on a trunk. The conifer's
// normals round it as a whole; uv.x shades the crown
// from its foot to its tip. The third is a crag: a split, slanting rock with flat faces.
bool make_crowns()
{
    std::vector<vertex> v;
    struct ring { float y, r, shade; };
    const auto turn = [&](const ring* rings, int n_rings, int sides, float lobes, float ny0, float ny1) {
        const auto put = [&](const ring& q, int i, float ny) {
            const float a = 6.2831853f * static_cast<float>(i % sides) / static_cast<float>(sides);
            const float rr = q.r * (1.0f + ((i % sides) & 1 ? -lobes : lobes));
            vertex o{};
            o.x = rr * std::cos(a); o.y = q.y; o.z = rr * std::sin(a);
            o.u = q.shade;
            const float l = std::sqrt(1.0f + ny * ny);
            o.nx = std::cos(a) / l; o.ny = ny / l; o.nz = std::sin(a) / l;
            if (q.r <= 0.0f) { o.nx = 0; o.ny = 1; o.nz = 0; }
            v.push_back(o);
        };
        for (int k = 0; k + 1 < n_rings; ++k)
        {
            const float n0 = ny0 + (ny1 - ny0) * static_cast<float>(k) / static_cast<float>(n_rings - 1);
            const float n1 = ny0 + (ny1 - ny0) * static_cast<float>(k + 1) / static_cast<float>(n_rings - 1);
            for (int i = 0; i < sides; ++i)
            {
                if (rings[k].r > 0.0f)
                { put(rings[k], i, n0); put(rings[k], i + 1, n0); put(rings[k + 1], i, n1); }
                if (rings[k + 1].r > 0.0f)
                { put(rings[k], i + 1, n0); put(rings[k + 1], i + 1, n1); put(rings[k + 1], i, n1); }
            }
        }
    };
    const ring low[2] = { { 0.10f, 1.0f, 0.62f }, { 0.66f, 0.0f, 1.00f } };
    const ring top[2] = { { 0.46f, 0.68f, 0.80f }, { 1.00f, 0.0f, 1.18f } };
    turn(low, 2, 7, 0.10f, 0.45f, 0.45f);
    turn(top, 2, 7, 0.10f, 0.45f, 0.45f);
    const std::size_t n_conifer = v.size();
    {
        // THE BROADLEAF (Ben, 2026-12-21: "sharpen the oak trees and give them some leaves"):
        // a trunk under a crown of six faceted leaf clumps - one high in the middle, four round
        // it, one on top - each an icosahedron pulled out of round. A facet's normal leans
        // only part way toward its clump's middle, and each facet takes its own shade, so the
        // crown reads as clusters of leaves catching the light, not one smooth ball.
        const auto hsh = [](std::uint32_t x) {
            x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; x ^= x >> 16;
            return static_cast<float>(x & 0xFFFFu) / 65535.0f;
        };
        const auto tri = [&](const float (&a)[3], const float (&b)[3], const float (&c)[3], const float (&mid)[3],
                             float lean, float shade) {
            float n[3] = { (b[1] - a[1]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[1] - a[1]),
                           (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]),
                           (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]) };
            const float fx = (a[0] + b[0] + c[0]) / 3.0f - mid[0], fy = (a[1] + b[1] + c[1]) / 3.0f - mid[1],
                        fz = (a[2] + b[2] + c[2]) / 3.0f - mid[2];
            float l = std::max(1e-6f, std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]));
            if (n[0] * fx + n[1] * fy + n[2] * fz < 0.0f)
                l = -l;
            const float fl = std::max(1e-6f, std::sqrt(fx * fx + fy * fy + fz * fz));
            float m[3] = { (1.0f - lean) * n[0] / l + lean * fx / fl, (1.0f - lean) * n[1] / l + lean * fy / fl,
                           (1.0f - lean) * n[2] / l + lean * fz / fl };
            const float ml = std::max(1e-6f, std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]));
            for (const float* p : { a, b, c })
            {
                vertex o{};
                o.x = p[0]; o.y = p[1]; o.z = p[2];
                o.nx = m[0] / ml; o.ny = m[1] / ml; o.nz = m[2] / ml;
                o.u = shade;
                v.push_back(o);
            }
        };
        // The trunk: a six-sided post, dark.
        for (int i = 0; i < 6; ++i)
        {
            const float a0 = 6.2831853f * i / 6.0f, a1 = 6.2831853f * (i + 1) / 6.0f;
            const float p0[3] = { 0.07f * std::cos(a0), 0.0f, 0.07f * std::sin(a0) }, p1[3] = { 0.07f * std::cos(a1), 0.0f, 0.07f * std::sin(a1) };
            const float q0[3] = { 0.05f * std::cos(a0), 0.36f, 0.05f * std::sin(a0) }, q1[3] = { 0.05f * std::cos(a1), 0.36f, 0.05f * std::sin(a1) };
            const float mid[3] = { 0.0f, 0.18f, 0.0f };
            tri(p0, p1, q0, mid, 1.0f, 0.30f);
            tri(p1, q1, q0, mid, 1.0f, 0.30f);
        }
        // The icosahedron's twelve corners and twenty faces.
        const float t = 1.6180340f;
        const float ico[12][3] = { { -1, t, 0 }, { 1, t, 0 }, { -1, -t, 0 }, { 1, -t, 0 }, { 0, -1, t }, { 0, 1, t },
                                   { 0, -1, -t }, { 0, 1, -t }, { t, 0, -1 }, { t, 0, 1 }, { -t, 0, -1 }, { -t, 0, 1 } };
        static constexpr int faces[20][3] = { { 0, 11, 5 }, { 0, 5, 1 }, { 0, 1, 7 }, { 0, 7, 10 }, { 0, 10, 11 },
                                              { 1, 5, 9 }, { 5, 11, 4 }, { 11, 10, 2 }, { 10, 7, 6 }, { 7, 1, 8 },
                                              { 3, 9, 4 }, { 3, 4, 2 }, { 3, 2, 6 }, { 3, 6, 8 }, { 3, 8, 9 },
                                              { 4, 9, 5 }, { 2, 4, 11 }, { 6, 2, 10 }, { 8, 6, 7 }, { 9, 8, 1 } };
        struct clump { float x, y, z, rx, ry; };
        static constexpr clump clumps[6] = { { 0.00f, 0.64f, 0.00f, 0.52f, 0.33f },
                                             { 0.50f, 0.50f, 0.08f, 0.42f, 0.28f }, { -0.10f, 0.56f, 0.50f, 0.42f, 0.29f },
                                             { -0.50f, 0.48f, -0.06f, 0.42f, 0.27f }, { 0.06f, 0.54f, -0.50f, 0.42f, 0.29f },
                                             { 0.10f, 0.84f, -0.06f, 0.34f, 0.16f } };
        const float il = std::sqrt(1.0f + t * t);
        for (int k = 0; k < 6; ++k)
        {
            const clump& q = clumps[k];
            float pts[12][3];
            for (int i = 0; i < 12; ++i)
            {
                const float j = 0.86f + 0.28f * hsh(static_cast<std::uint32_t>(k * 31 + i * 7 + 1)); // out of round
                pts[i][0] = q.x + q.rx * j * ico[i][0] / il;
                pts[i][1] = q.y + q.ry * j * ico[i][1] / il;
                pts[i][2] = q.z + q.rx * j * ico[i][2] / il;
            }
            const float mid[3] = { q.x, q.y, q.z };
            for (int f = 0; f < 20; ++f)
            {
                const float* a = pts[faces[f][0]];
                const float* b = pts[faces[f][1]];
                const float* c = pts[faces[f][2]];
                const float cy = (a[1] + b[1] + c[1]) / 3.0f;
                // Dark low in the crown, bright at its crest; each facet its own leaves.
                const float shade = (0.50f + 0.62f * std::clamp((cy - 0.22f) / 0.78f, 0.0f, 1.0f))
                                  * (0.82f + 0.36f * hsh(static_cast<std::uint32_t>(k * 97 + f * 13 + 5)));
                const float A[3] = { a[0], a[1], a[2] }, B[3] = { b[0], b[1], b[2] }, C[3] = { c[0], c[1], c[2] };
                tri(A, B, C, mid, 0.45f, shade);
            }
        }
    }
    g.crown_n[0] = static_cast<Uint32>(n_conifer);
    g.crown_n[1] = static_cast<Uint32>(v.size() - n_conifer);
    const std::size_t n_leaf = v.size();
    {
        // Three rings of six corners, each pushed in or out, under a slanted top.
        constexpr int k_sides = 6;
        static constexpr float k_out[3][k_sides] = { { 1.00f, 0.80f, 0.95f, 0.74f, 1.00f, 0.86f },
                                                     { 0.82f, 0.70f, 0.88f, 0.60f, 0.78f, 0.80f },
                                                     { 0.50f, 0.58f, 0.46f, 0.34f, 0.40f, 0.56f } };
        static constexpr float k_up[3][k_sides] = { { -0.15f, -0.15f, -0.15f, -0.15f, -0.15f, -0.15f },
                                                    { 0.58f, 0.46f, 0.40f, 0.52f, 0.66f, 0.70f },
                                                    { 0.96f, 0.84f, 0.72f, 0.74f, 0.88f, 1.00f } };
        const auto at = [&](int q, int i, float (&p)[3]) {
            const float a = 6.2831853f * (static_cast<float>(i % k_sides) + 0.22f * static_cast<float>(q)) / k_sides;
            p[0] = k_out[q][i % k_sides] * std::cos(a);
            p[1] = k_up[q][i % k_sides];
            p[2] = k_out[q][i % k_sides] * std::sin(a);
        };
        const auto face = [&](const float (&a)[3], const float (&b)[3], const float (&c)[3]) {
            float n[3] = { (b[1] - a[1]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[1] - a[1]),
                           (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]),
                           (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]) };
            float l = std::max(1e-6f, std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]));
            if (n[0] * (a[0] + b[0] + c[0]) + n[2] * (a[2] + b[2] + c[2]) + n[1] * 2.0f < 0.0f)
                l = -l;
            for (const float* p : { a, b, c })
            {
                vertex o{};
                o.x = p[0]; o.y = p[1]; o.z = p[2];
                o.nx = n[0] / l; o.ny = n[1] / l; o.nz = n[2] / l;
                o.u = 0.80f + 0.22f * std::max(0.0f, p[1]);
                v.push_back(o);
            }
        };
        float a[3], b[3], c[3], d[3];
        for (int q = 0; q < 2; ++q)
            for (int i = 0; i < k_sides; ++i)
            {
                at(q, i, a); at(q, i + 1, b); at(q + 1, i, c); at(q + 1, i + 1, d);
                face(a, b, c);
                face(b, d, c);
            }
        at(2, 0, a);
        for (int i = 1; i + 1 < k_sides; ++i)
        {
            at(2, i, b); at(2, i + 1, c);
            face(a, b, c);
        }
    }
    g.crown_n[2] = static_cast<Uint32>(v.size() - n_leaf);
    // Shared corners once each: the crown is drawn tens of thousands of times a frame.
    std::vector<vertex> corners;
    std::vector<Uint32> idx;
    for (const vertex& q : v)
    {
        std::size_t k = 0;
        while (k < corners.size() && std::memcmp(&corners[k], &q, sizeof q) != 0)
            ++k;
        if (k == corners.size())
            corners.push_back(q);
        idx.push_back(static_cast<Uint32>(k));
    }
    g.crown_vbuf = make_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, static_cast<Uint32>(corners.size() * sizeof(vertex)));
    g.crown_ibuf = make_buffer(SDL_GPU_BUFFERUSAGE_INDEX, static_cast<Uint32>(idx.size() * sizeof(Uint32)));
    const upload_item items[2] = {
        { g.crown_vbuf, corners.data(), static_cast<Uint32>(corners.size() * sizeof(vertex)) },
        { g.crown_ibuf, idx.data(), static_cast<Uint32>(idx.size() * sizeof(Uint32)) } };
    return g.crown_vbuf && g.crown_ibuf && upload(items, 2);
}

bool init(SDL_Renderer* renderer)
{
    g.tried = true;
    load_settings();
    g.renderer = renderer;
    g.device = renderer ? SDL_GetGPURendererDevice(renderer) : nullptr;
    if (!g.device)
    {
        g.why = "not the GPU renderer";
        return false;
    }
#if !defined(IO_HAVE_SLICE_DXIL)
    g.why = "built without the 3D ground's shaders (no DXC)";
    return false;
#else
    if (!(SDL_GetGPUShaderFormats(g.device) & SDL_GPU_SHADERFORMAT_DXIL))
    {
        g.why = "the device takes no DXIL";
        return false;
    }
    SDL_GPUShaderCreateInfo vs{};
    vs.code = reinterpret_cast<const Uint8*>(g_slice3d_vert_dxil);
    vs.code_size = sizeof(g_slice3d_vert_dxil);
    vs.entrypoint = "main";
    vs.format = SDL_GPU_SHADERFORMAT_DXIL;
    vs.stage = SDL_GPU_SHADERSTAGE_VERTEX;
    vs.num_uniform_buffers = 1;
    SDL_GPUShader* vsh = SDL_CreateGPUShader(g.device, &vs);
    if (!vsh)
        return fail("vertex shader");
    SDL_GPUShaderCreateInfo fs{};
    fs.code = reinterpret_cast<const Uint8*>(g_slice3d_dxil);
    fs.code_size = sizeof(g_slice3d_dxil);
    fs.entrypoint = "main";
    fs.format = SDL_GPU_SHADERFORMAT_DXIL;
    fs.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    fs.num_samplers = 8;
    fs.num_uniform_buffers = 1;
    SDL_GPUShader* fsh = SDL_CreateGPUShader(g.device, &fs);
    if (!fsh)
    {
        SDL_ReleaseGPUShader(g.device, vsh);
        return fail("fragment shader");
    }
    SDL_GPUShaderCreateInfo ss{};
    ss.code = reinterpret_cast<const Uint8*>(g_slice3d_shadow_dxil);
    ss.code_size = sizeof(g_slice3d_shadow_dxil);
    ss.entrypoint = "main";
    ss.format = SDL_GPU_SHADERFORMAT_DXIL;
    ss.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    SDL_GPUShader* ssh = SDL_CreateGPUShader(g.device, &ss);
    if (!ssh)
    {
        SDL_ReleaseGPUShader(g.device, vsh);
        SDL_ReleaseGPUShader(g.device, fsh);
        return fail("shadow fragment shader");
    }
    const auto make_shader = [](const void* code, std::size_t bytes, SDL_GPUShaderStage stage, Uint32 samplers,
                                Uint32 uniforms) {
        SDL_GPUShaderCreateInfo si{};
        si.code = static_cast<const Uint8*>(code);
        si.code_size = bytes;
        si.entrypoint = "main";
        si.format = SDL_GPU_SHADERFORMAT_DXIL;
        si.stage = stage;
        si.num_samplers = samplers;
        si.num_uniform_buffers = uniforms;
        return SDL_CreateGPUShader(g.device, &si);
    };
    SDL_GPUShader* const psh = make_shader(g_slice3d_pre_dxil, sizeof g_slice3d_pre_dxil, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
    SDL_GPUShader* const full = make_shader(g_slice3d_full_vert_dxil, sizeof g_slice3d_full_vert_dxil, SDL_GPU_SHADERSTAGE_VERTEX, 0, 0);
    SDL_GPUShader* const aosh = make_shader(g_slice3d_ao_dxil, sizeof g_slice3d_ao_dxil, SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);
    SDL_GPUShader* const post = make_shader(g_slice3d_post_dxil, sizeof g_slice3d_post_dxil, SDL_GPU_SHADERSTAGE_FRAGMENT, 3, 1);
    SDL_GPUShader* const tree_vs = make_shader(g_slice3d_tree_vert_dxil, sizeof g_slice3d_tree_vert_dxil, SDL_GPU_SHADERSTAGE_VERTEX, 1, 1);
    const auto release_all = [&] {
        for (SDL_GPUShader* s : { vsh, fsh, ssh, psh, full, aosh, post, tree_vs })
            if (s) SDL_ReleaseGPUShader(g.device, s);
    };
    if (!psh || !full || !aosh || !post || !tree_vs)
    {
        release_all();
        return fail("finishing shaders");
    }
    // The shadow map: 32-bit float depth where the device can sample it, 16-bit otherwise.
    const SDL_GPUTextureUsageFlags su = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    g.shadow_fmt = SDL_GPUTextureSupportsFormat(g.device, SDL_GPU_TEXTUREFORMAT_D32_FLOAT, SDL_GPU_TEXTURETYPE_2D, su)
                 ? SDL_GPU_TEXTUREFORMAT_D32_FLOAT : SDL_GPU_TEXTUREFORMAT_D16_UNORM;
    // The frame's depth: with a stencil where the device has one, so the backdrop draws
    // only where no chunk did (it never rises through the loaded ground).
    const SDL_GPUTextureUsageFlags du = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
    if (SDL_GPUTextureSupportsFormat(g.device, SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT, SDL_GPU_TEXTURETYPE_2D, du))
    { g.depth_fmt = SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT; g.stencil = true; }
    else if (SDL_GPUTextureSupportsFormat(g.device, SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT, SDL_GPU_TEXTURETYPE_2D, du))
    { g.depth_fmt = SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT; g.stencil = true; }
    else
    { g.depth_fmt = SDL_GPU_TEXTUREFORMAT_D16_UNORM; g.stencil = false; }

    // Four samples a pixel where the device holds both targets at four.
    g.samples = SDL_GPUTextureSupportsSampleCount(g.device, k_light_fmt, SDL_GPU_SAMPLECOUNT_4)
             && SDL_GPUTextureSupportsSampleCount(g.device, g.depth_fmt, SDL_GPU_SAMPLECOUNT_4)
              ? SDL_GPU_SAMPLECOUNT_4 : SDL_GPU_SAMPLECOUNT_1;

    g.pipe_chunk  = make_pipeline(vsh, fsh, pass_kind::light, 1);
    g.pipe_back   = make_pipeline(vsh, fsh, pass_kind::light, 2);
    g.pipe_pre_chunk = make_pipeline(vsh, psh, pass_kind::geometry, 1);
    g.pipe_pre_back  = make_pipeline(vsh, psh, pass_kind::geometry, 2);
    g.pipe_shadow = make_pipeline(vsh, ssh, pass_kind::shadow, 0);
    g.pipe_tree        = make_pipeline(tree_vs, fsh, pass_kind::light, 1, true);
    g.pipe_pre_tree    = make_pipeline(tree_vs, psh, pass_kind::geometry, 1, true);
    g.pipe_shadow_tree = make_pipeline(tree_vs, ssh, pass_kind::shadow, 0, true);
    g.pipe_ao   = make_full_pipeline(full, aosh, SDL_GPU_TEXTUREFORMAT_R8_UNORM);
    g.pipe_post = make_full_pipeline(full, post, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    release_all();
    if (!g.pipe_chunk || !g.pipe_back || !g.pipe_pre_chunk || !g.pipe_pre_back || !g.pipe_ao || !g.pipe_post
        || !g.pipe_tree || !g.pipe_pre_tree || !g.pipe_shadow_tree)
        return fail("pipeline");
    if (!g.pipe_shadow)
        return fail("shadow pipeline");

    SDL_GPUSamplerCreateInfo sci{};
    sci.min_filter = SDL_GPU_FILTER_LINEAR;
    sci.mag_filter = SDL_GPU_FILTER_LINEAR;
    sci.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
    sci.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sci.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sci.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    g.s_clamp = SDL_CreateGPUSampler(g.device, &sci);
    sci.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    g.s_far = SDL_CreateGPUSampler(g.device, &sci);
    sci.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    g.s_wrap = SDL_CreateGPUSampler(g.device, &sci);
    sci.min_filter = SDL_GPU_FILTER_NEAREST;
    sci.mag_filter = SDL_GPU_FILTER_NEAREST;
    sci.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    sci.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sci.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    g.s_near = SDL_CreateGPUSampler(g.device, &sci);
    if (!g.s_clamp || !g.s_far || !g.s_wrap || !g.s_near)
        return fail("samplers");

    SDL_GPUTextureCreateInfo tci{};
    tci.type = SDL_GPU_TEXTURETYPE_2D;
    tci.layer_count_or_depth = 1;
    tci.num_levels = 1;
    tci.format = g.shadow_fmt;
    tci.usage = su;
    tci.width = k_shadow_n;
    tci.height = k_shadow_n;
    g.shadow_map = SDL_CreateGPUTexture(g.device, &tci);
    if (!g.shadow_map)
        return fail("shadow map");

    // The index list every chunk's grid shares.
    {
        std::vector<Uint32> idx;
        idx.reserve(grid_n_index(k_grid) + grid_n_index(k_grid_fine));
        for (const int grid : { k_grid, k_grid_fine })
            for (int y = 0; y < grid; ++y)
                for (int x = 0; x < grid; ++x)
                {
                    const int n = grid + 1;
                    const Uint32 a = static_cast<Uint32>(y * n + x), b = a + 1, c = a + n, d = c + 1;
                    idx.insert(idx.end(), { a, c, b, b, c, d });
                }
        g.grid_ibuf = make_buffer(SDL_GPU_BUFFERUSAGE_INDEX, static_cast<Uint32>(idx.size() * sizeof(Uint32)));
        const upload_item it{ g.grid_ibuf, idx.data(), static_cast<Uint32>(idx.size() * sizeof(Uint32)) };
        if (!g.grid_ibuf || !upload(&it, 1))
            return fail("grid indices");
    }

    if (!make_crowns())
        return fail("tree meshes");

    static const char* const k_names[4] = { "vegetation", "forest", "arid", "rock" };
    for (int f = 0; f < 4; ++f)
    {
        const std::string path = std::string("assets/detail/") + k_names[f] + ".png";
        int n = 0;
        if (!load_grey(path.c_str(), n, g.det[f]) || (f > 0 && n != g.det_n))
        {
            g.det_n = 0;
            break;
        }
        g.det_n = n;
    }
    if (!load_grey("assets/detail/rolling.png", g.roll_n, g.roll))
        g.roll_n = 0;
    return true;
#endif
}

std::uint64_t fnv(std::uint64_t h, const void* p, std::size_t n)
{
    const auto* b = static_cast<const std::uint8_t*>(p);
    for (std::size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 1099511628211ull; }
    return h;
}

// What a chunk's heights depend on, beyond its rectangle: the tiles and the sliders.
std::uint64_t height_key()
{
    std::uint64_t h = 1469598103934665603ull;
    h = fnv(h, &g.tiles_hash, sizeof g.tiles_hash);
    h = fnv(h, &g.s.height, sizeof(float));
    h = fnv(h, &g.s.bumps, sizeof(float));
    h = fnv(h, &g.s.rolling, sizeof(float));
    h = fnv(h, &g.s.buildings, sizeof(float));
    h = fnv(h, &g.s.trees, sizeof(float));
    h = fnv(h, &g.s.level, sizeof(float));
    h = fnv(h, &g.s.landforms, sizeof(float));
    h = fnv(h, &g.s.tile_bumps, sizeof(float));
    return h;
}

// The tiles whose centres lie in [x0, x1) x [y0, y1): their raster cells, columns
// unwrapped as the rectangle has them.
template <class F> void for_tiles_in(float x0, float y0, float x1, float y1, F&& f)
{
    const int r_lo = std::max(0, static_cast<int>(std::ceil(y0 / 1.5f)));
    const int r_hi = std::min(g.gh - 1, static_cast<int>(std::ceil(y1 / 1.5f)) - 1);
    for (int r = r_lo; r <= r_hi; ++r)
    {
        const float odd = (r & 1) ? 0.5f : 0.0f;
        const int c_lo = static_cast<int>(std::ceil(x0 / k_s3 - odd));
        const int c_hi = static_cast<int>(std::ceil(x1 / k_s3 - odd)) - 1;
        for (int c = c_lo; c <= c_hi; ++c)
            f(c, r);
    }
}

std::uint64_t installations_hash(const ui::ground::bake_source* src, float x0, float y0, float x1, float y1)
{
    std::uint64_t h = 1469598103934665603ull;
    if (!src || src->gw <= 0)
        return h;
    // A margin of two tiles: a tree reads the tile it stands on, its neighbours and the town
    // whose lots it keeps off.
    for_tiles_in(x0 - 2.0f * k_s3, y0 - 3.0f, x1 + 2.0f * k_s3, y1 + 3.0f, [&](int c, int r) {
        const int cw = ((c % src->gw) + src->gw) % src->gw;
        const std::size_t i = static_cast<std::size_t>(r) * src->gw + cw;
        // The trees' inputs: cover, density, class, the ground's colour.
        if (i < src->cover.size())
        {
            const std::uint8_t st = i < src->set.size() ? src->set[i] : std::uint8_t{0};
            h = fnv(h, &st, sizeof st);
            const std::uint8_t bare = i < src->treeless.size() ? src->treeless[i] : std::uint8_t{0};
            h = fnv(h, &bare, sizeof bare);
            const std::uint8_t cv[3] = { src->cover[i], i < src->density.size() ? src->density[i] : std::uint8_t{0},
                                         i < src->cls.size() ? src->cls[i] : std::uint8_t{0} };
            h = fnv(h, cv, sizeof cv);
            if (i < src->colour.size())
                h = fnv(h, &src->colour[i], sizeof(std::uint32_t));
            // A road through a town trims the town's lots.
            const std::uint16_t rs = i < src->road_sides.size() ? src->road_sides[i] : std::uint16_t{0};
            h = fnv(h, &rs, sizeof rs);
            // A route's tier: its hedges, walls, lamps, masts, bridges and viaducts (build_routes).
            const std::uint8_t rt = i < src->road.size() ? src->road[i] : std::uint8_t{0};
            h = fnv(h, &rt, sizeof rt);
        }
        if (i >= src->inst.of_tile.size())
            return;
        const std::int32_t li = src->inst.of_tile[i];
        if (li < 0)
            return;
        const ui::ground::tile_installation& ti = src->inst.list[static_cast<std::size_t>(li)];
        h = fnv(h, &i, sizeof i);
        for (int j = 0; j < ti.n_stacks; ++j)
        {
            const std::uint32_t p = ti.stacks[j].packed();
            h = fnv(h, &p, sizeof p);
        }
        const std::uint32_t p = ti.settlement.packed();
        h = fnv(h, &p, sizeof p);
    });
    return h;
}

// ---- Buildings (BL-1670) --------------------------------------------------------
// Low-poly solids from the installation pass's own parts, flat-shaded, standing on the
// lowest ground under their footprint. World axes: x east, y up, z south (canonical y).

struct solid_builder
{
    std::vector<vertex>& out;
    std::uint8_t col[3] = { 200, 200, 200 };
    float storey = 0.0f; // > 0: the walls raised now carry window rows, one to a storey

    void tri(const float* a, const float* b, const float* c)
    {
        const float e1[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
        const float e2[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
        float n[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
        const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (l < 1e-9f)
            return;
        n[0] /= l; n[1] /= l; n[2] /= l;
        if (n[1] < -0.2f) { n[0] = -n[0]; n[1] = -n[1]; n[2] = -n[2]; } // no culling: face up/out
        for (const float* p : { a, b, c })
        {
            vertex v{};
            v.x = p[0]; v.y = p[1]; v.z = p[2];
            v.nx = n[0]; v.ny = n[1]; v.nz = n[2];
            v.r = col[0]; v.g = col[1]; v.b = col[2]; v.a = 255;
            out.push_back(v);
        }
    }
    void quad(const float* a, const float* b, const float* c, const float* d) { tri(a, b, c); tri(a, c, d); }
    void set(const float* c)
    {
        for (int i = 0; i < 3; ++i)
            col[i] = static_cast<std::uint8_t>(std::clamp(c[i], 0.0f, 1.0f) * 255.0f + 0.5f);
    }
    // An outward normal for a wall: the face's own, flipped away from (cx, cz).
    void wall(const float* a, const float* b, const float* c, const float* d, float cx, float cz)
    {
        const std::size_t first = out.size();
        quad(a, b, c, d);
        const float mx = (a[0] + c[0]) * 0.5f - cx, mz = (a[2] + c[2]) * 0.5f - cz;
        for (std::size_t i = first; i < out.size(); ++i)
            if (out[i].nx * mx + out[i].nz * mz < 0.0f)
            { out[i].nx = -out[i].nx; out[i].ny = -out[i].ny; out[i].nz = -out[i].nz; }
        if (storey <= 0.0f)
            return;
        // Where a point lies on the wall, for the shader's windows: whole bays along it and
        // storeys up it, both from 1 (a wall without windows holds 0).
        const float run = std::sqrt((b[0] - a[0]) * (b[0] - a[0]) + (b[2] - a[2]) * (b[2] - a[2]));
        const float bays = std::max(1.0f, std::round(run / (storey * 0.95f)));
        const float rise = std::max(1.0f, std::round((d[1] - a[1]) / storey));
        for (std::size_t i = first; i < out.size(); ++i)
        {
            const float along = std::sqrt((out[i].x - a[0]) * (out[i].x - a[0]) + (out[i].z - a[2]) * (out[i].z - a[2]));
            out[i].u = 1.0f + bays * along / std::max(run, 1e-6f);
            out[i].v = 1.0f + rise * (out[i].y - a[1]) / std::max(d[1] - a[1], 1e-6f);
        }
    }
    void box(float cx, float cz, float hw, float hd, float y0, float y1, const float* roof, const float* wallc)
    {
        const float p[8][3] = {
            { cx - hw, y0, cz - hd }, { cx + hw, y0, cz - hd }, { cx + hw, y0, cz + hd }, { cx - hw, y0, cz + hd },
            { cx - hw, y1, cz - hd }, { cx + hw, y1, cz - hd }, { cx + hw, y1, cz + hd }, { cx - hw, y1, cz + hd } };
        set(wallc);
        wall(p[0], p[1], p[5], p[4], cx, cz);
        wall(p[1], p[2], p[6], p[5], cx, cz);
        wall(p[2], p[3], p[7], p[6], cx, cz);
        wall(p[3], p[0], p[4], p[7], cx, cz);
        set(roof);
        quad(p[4], p[5], p[6], p[7]);
    }
    void gable(float cx, float cz, float hw, float hd, float y0, float y1, float rise, const float* roof, const float* wallc)
    {
        box(cx, cz, hw, hd, y0, y1, wallc, wallc);
        const float a[3] = { cx - hw, y1, cz - hd }, b[3] = { cx + hw, y1, cz - hd };
        const float c[3] = { cx + hw, y1, cz + hd }, d[3] = { cx - hw, y1, cz + hd };
        const float r0[3] = { cx - hw, y1 + rise, cz }, r1[3] = { cx + hw, y1 + rise, cz };
        set(roof);
        quad(a, b, r1, r0);
        quad(d, c, r1, r0);
        set(wallc);
        tri(a, d, r0);
        tri(b, c, r1);
    }
    /// A pitched roof over a box, its eaves out by @p eave; hipped, its ends slope too.
    void pitched(float cx, float cz, float hw, float hd, float y0, float y1, float rise, float eave, bool hipped,
                 const float* roof, const float* wallc)
    {
        box(cx, cz, hw, hd, y0, y1, wallc, wallc);
        const float drop = rise * eave / std::max(hd, 1e-4f), A = hw + eave, D = hd + eave, yl = y1 - drop, yr = y1 + rise;
        const float k = hipped ? std::max(0.0f, hw - hd) : A;
        const float a[3] = { cx - A, yl, cz - D }, b[3] = { cx + A, yl, cz - D }, c[3] = { cx + A, yl, cz + D }, d[3] = { cx - A, yl, cz + D };
        const float r0[3] = { cx - k, yr, cz }, r1[3] = { cx + k, yr, cz };
        set(roof);
        quad(a, b, r1, r0);
        quad(d, c, r1, r0);
        if (hipped)
        { tri(a, d, r0); tri(b, c, r1); return; }
        set(wallc);
        const float e0[3] = { cx - hw, y1, cz - hd }, e1[3] = { cx - hw, y1, cz + hd }, et[3] = { cx - hw, yr, cz };
        const float f0[3] = { cx + hw, y1, cz - hd }, f1[3] = { cx + hw, y1, cz + hd }, ft[3] = { cx + hw, yr, cz };
        tri(e0, e1, et);
        tri(f0, f1, ft);
    }
    /// A parapet round a flat roof at @p y1.
    void parapet(float cx, float cz, float hw, float hd, float y1, float rim, const float* wallc)
    {
        const float q = std::min(hw, hd) * 0.16f, y = y1 + rim;
        const float sx[4] = { -1, 1, 1, -1 }, sz[4] = { -1, -1, 1, 1 };
        storey = 0.0f;
        for (int i = 0; i < 4; ++i)
        {
            const int j = (i + 1) % 4;
            const float o0[3] = { cx + sx[i] * hw, y1, cz + sz[i] * hd }, o1[3] = { cx + sx[j] * hw, y1, cz + sz[j] * hd };
            const float t0[3] = { o0[0], y, o0[2] }, t1[3] = { o1[0], y, o1[2] };
            const float n0[3] = { cx + sx[i] * (hw - q), y, cz + sz[i] * (hd - q) }, n1[3] = { cx + sx[j] * (hw - q), y, cz + sz[j] * (hd - q) };
            const float m0[3] = { n0[0], y1, n0[2] }, m1[3] = { n1[0], y1, n1[2] };
            set(wallc);
            wall(o0, o1, t1, t0, cx, cz);
            const std::size_t first = out.size();
            wall(m0, m1, n1, n0, cx, cz);
            for (std::size_t v = first; v < out.size(); ++v) // its inner face looks in
            { out[v].nx = -out[v].nx; out[v].nz = -out[v].nz; }
            quad(t0, t1, n1, n0);
        }
    }
    void frustum(float cx, float cz, float rb, float rt, float y0, float y1, int cap, float rise,
                 const float* roof, const float* wallc, int n = 12, float eave = 1.0f)
    {
        set(wallc);
        for (int i = 0; i < n; ++i)
        {
            const float a0 = 6.2831853f * i / n, a1 = 6.2831853f * (i + 1) / n;
            const float p0[3] = { cx + rb * std::cos(a0), y0, cz + rb * std::sin(a0) };
            const float p1[3] = { cx + rb * std::cos(a1), y0, cz + rb * std::sin(a1) };
            const float q1[3] = { cx + rt * std::cos(a1), y1, cz + rt * std::sin(a1) };
            const float q0[3] = { cx + rt * std::cos(a0), y1, cz + rt * std::sin(a0) };
            wall(p0, p1, q1, q0, cx, cz);
        }
        if (cap == 3) // open
            return;
        set(roof);
        rt *= eave; // the cap's own rim
        const float apex = cap == 0 ? y1 : y1 + std::max(rise, cap == 1 ? rt * 0.6f : rt * 0.8f);
        for (int i = 0; i < n; ++i)
        {
            const float a0 = 6.2831853f * i / n, a1 = 6.2831853f * (i + 1) / n;
            const float q0[3] = { cx + rt * std::cos(a0), y1, cz + rt * std::sin(a0) };
            const float q1[3] = { cx + rt * std::cos(a1), y1, cz + rt * std::sin(a1) };
            const float t[3] = { cx, apex, cz };
            if (cap == 1) // a dome: one ring between
            {
                const float mr = rt * 0.72f, my = y1 + (apex - y1) * 0.7f;
                const float m0[3] = { cx + mr * std::cos(a0), my, cz + mr * std::sin(a0) };
                const float m1[3] = { cx + mr * std::cos(a1), my, cz + mr * std::sin(a1) };
                quad(q0, q1, m1, m0);
                tri(m0, m1, t);
            }
            else
                tri(q0, q1, t);
        }
    }
    void sphere(float cx, float cy, float cz, float r, const float* c, int n = 10)
    {
        set(c);
        for (int j = 0; j < n / 2; ++j)
        {
            const float b0 = -1.5707963f + 3.1415927f * j / (n / 2), b1 = -1.5707963f + 3.1415927f * (j + 1) / (n / 2);
            for (int i = 0; i < n; ++i)
            {
                const float a0 = 6.2831853f * i / n, a1 = 6.2831853f * (i + 1) / n;
                const float p00[3] = { cx + r * std::cos(b0) * std::cos(a0), cy + r * std::sin(b0), cz + r * std::cos(b0) * std::sin(a0) };
                const float p10[3] = { cx + r * std::cos(b0) * std::cos(a1), cy + r * std::sin(b0), cz + r * std::cos(b0) * std::sin(a1) };
                const float p11[3] = { cx + r * std::cos(b1) * std::cos(a1), cy + r * std::sin(b1), cz + r * std::cos(b1) * std::sin(a1) };
                const float p01[3] = { cx + r * std::cos(b1) * std::cos(a0), cy + r * std::sin(b1), cz + r * std::cos(b1) * std::sin(a0) };
                const std::size_t first = out.size();
                quad(p00, p10, p11, p01);
                for (std::size_t k = first; k < out.size(); ++k) // smooth: the radial normal
                {
                    float nx = out[k].x - cx, ny = out[k].y - cy, nz = out[k].z - cz;
                    const float l = std::max(1e-6f, std::sqrt(nx * nx + ny * ny + nz * nz));
                    out[k].nx = nx / l; out[k].ny = ny / l; out[k].nz = nz / l;
                }
            }
        }
    }
    void beam(const float* a, const float* b, float w, const float* c, float wz = 0.0f)
    {
        // A square prism along a-b, w across.
        float d[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
        const float l = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (l < 1e-5f)
            return;
        d[0] /= l; d[1] /= l; d[2] /= l;
        float u[3] = { 0, 1, 0 };
        if (std::fabs(d[1]) > 0.9f) { u[0] = 1; u[1] = 0; }
        float s1[3] = { d[1] * u[2] - d[2] * u[1], d[2] * u[0] - d[0] * u[2], d[0] * u[1] - d[1] * u[0] };
        const float sl = std::sqrt(s1[0] * s1[0] + s1[1] * s1[1] + s1[2] * s1[2]);
        for (float& v : s1) v /= sl;
        const float s2[3] = { d[1] * s1[2] - d[2] * s1[1], d[2] * s1[0] - d[0] * s1[2], d[0] * s1[1] - d[1] * s1[0] };
        const float hw = std::max(0.003f, w * 0.5f), hz = wz > 0.0f ? wz * 0.5f : hw;
        float ca[4][3], cb[4][3];
        const float sg[4][2] = { { 1, 1 }, { -1, 1 }, { -1, -1 }, { 1, -1 } };
        for (int k = 0; k < 4; ++k)
            for (int i = 0; i < 3; ++i)
            {
                ca[k][i] = a[i] + s1[i] * sg[k][0] * hw + s2[i] * sg[k][1] * hz;
                cb[k][i] = b[i] + s1[i] * sg[k][0] * hw + s2[i] * sg[k][1] * hz;
            }
        set(c);
        if (wz > 0.0f) // a panel: a face each way, not four walls about a middle
        {
            for (int k = 0; k < 4; ++k)
                quad(ca[k], ca[(k + 1) % 4], cb[(k + 1) % 4], cb[k]);
            return;
        }
        const float mx = (a[0] + b[0]) * 0.5f, mz = (a[2] + b[2]) * 0.5f;
        for (int k = 0; k < 4; ++k)
            wall(ca[k], ca[(k + 1) % 4], cb[(k + 1) % 4], cb[k], mx, mz);
    }
};

/// The standing parts of raster tile (@p c, @p r), laid out at column @p c wrapped: a caller
/// shifts them east by the column it asked for less that one.
const std::vector<ui::ground::structure_solid>& solids_of(const ui::ground::bake_source& src, int c, int r, float& shift)
{
    const int cw = ((c % src.gw) + src.gw) % src.gw;
    shift = k_s3 * static_cast<float>(c - cw);
    const auto [it, fresh] = g.solids.try_emplace(static_cast<std::size_t>(r) * src.gw + cw);
    if (fresh)
        ui::ground::installation_solids(src, cw, r, it->second);
    return it->second;
}

void build_buildings(const ui::ground::bake_source& src, float x0, float y0, float x1, float y1,
                     std::vector<vertex>& out)
{
    std::vector<ui::ground::structure_solid> solids;
    for_tiles_in(x0, y0, x1, y1, [&](int c, int r) {
        const std::size_t i = static_cast<std::size_t>(r) * src.gw + ((c % src.gw) + src.gw) % src.gw;
        if (i >= src.inst.of_tile.size() || (src.inst.of_tile[i] < 0 && !ui::ground::tile_drawn(src, i))) // BL-1957: a drawing stands its own
            return;
        float shift = 0.0f;
        const std::vector<ui::ground::structure_solid>& own = solids_of(src, c, r, shift);
        const std::size_t first = solids.size();
        solids.insert(solids.end(), own.begin(), own.end());
        for (std::size_t k = first; k < solids.size(); ++k)
        { solids[k].x += shift; solids[k].x2 += shift; }
    });
    solid_builder b{ out };
    const float hs = std::max(0.05f, g.s.buildings);
    // A wide chunk is seen only from far out: what would not cover a pixel there is left off.
    const float least = x1 - x0 > 16.0f ? 0.022f : x1 - x0 > 8.0f ? 0.010f : 0.0f;
    for (const ui::ground::structure_solid& q : solids)
    {
        if (q.kind == ui::ground::structure_solid::tree) // the tree pass stands these
            continue;
        if (least > 0.0f && (q.kind == ui::ground::structure_solid::beam ? 0.5f * q.w : std::max(q.hw, 0.15f * q.h)) < least)
            continue;
        const std::size_t first = out.size();
        // Ground: the lowest under the footprint, so nothing floats on a slope.
        const float rx = std::max(q.hw, 0.02f), rz = std::max(q.kind == ui::ground::structure_solid::cyl ? q.hw : q.hd, 0.02f);
        float base = height_at(q.x, q.y);
        base = std::min(base, height_at(q.x - rx, q.y - rz));
        base = std::min(base, height_at(q.x + rx, q.y - rz));
        base = std::min(base, height_at(q.x - rx, q.y + rz));
        base = std::min(base, height_at(q.x + rx, q.y + rz));
        const float y0b = base + q.z0 * hs, y1b = base + (q.z0 + q.h) * hs;
        using K = ui::ground::structure_solid;
        b.storey = q.storey * hs;
        switch (q.kind)
        {
        case K::box:
            b.box(q.x, q.y, q.hw, q.hd, q.z0 > 0.0f ? y0b : base - 0.02f, y1b, q.roof, q.wall);
            if (q.rim > 0.0f && least <= 0.0f)
                b.parapet(q.x, q.y, q.hw, q.hd, y1b, q.rim * hs, q.wall);
            break;
        case K::gable:
        case K::hip:
            b.pitched(q.x, q.y, q.hw, q.hd, q.z0 > 0.0f ? y0b : base - 0.02f, y1b, q.rh * hs, q.eave, q.kind == K::hip, q.roof, q.wall);
            break;
        case K::tree:
            break;
        case K::saw:
            b.gable(q.x, q.y, q.hw, q.hd, base - 0.02f, y1b, q.h * 0.25f * hs, q.roof, q.wall);
            break;
        case K::cyl:
            b.frustum(q.x, q.y, q.hw, q.hd, y0b - (q.z0 > 0 ? 0.0f : 0.02f), y1b, q.cap, q.rh * hs, q.roof, q.wall,
                      q.sides ? q.sides : 12, q.eave > 0.0f ? q.eave : 1.0f);
            break;
        case K::dome:
            b.frustum(q.x, q.y, q.hw, q.hw * 0.98f, base - 0.02f, base + 0.01f, 1, q.h * hs, q.roof, q.roof);
            break;
        case K::heap:
            b.frustum(q.x, q.y, q.hw, 0.001f, base - 0.02f, base + q.h * hs, 0, 0.0f, q.roof, q.roof, q.sides ? q.sides : 10);
            break;
        case K::sphere:
            b.sphere(q.x, base + (q.z0 + q.hw) * hs, q.y, q.hw, q.roof);
            break;
        case K::beam:
        {
            const float a[3] = { q.x, y0b, q.y };
            const float c[3] = { q.x2, base + q.z2 * hs, q.y2 };
            b.beam(a, c, q.w, q.wall, q.rim);
            break;
        }
        case K::ring:
        {
            constexpr int n = 10;
            for (int i = 0; i < n; ++i)
            {
                const float a0 = 6.2831853f * i / n, a1 = 6.2831853f * (i + 1) / n;
                const float p0[3] = { q.x + q.hw * std::cos(a0), y0b + q.hw * std::sin(a0) * hs, q.y };
                const float p1[3] = { q.x + q.hw * std::cos(a1), y0b + q.hw * std::sin(a1) * hs, q.y };
                b.beam(p0, p1, q.w, q.wall);
            }
            break;
        }
        }
        if (q.rot != 0.0f) // turned about its centre, normals and all
        {
            const float c = std::cos(q.rot), s = std::sin(q.rot);
            for (std::size_t k = first; k < out.size(); ++k)
            {
                vertex& v = out[k];
                const float dx = v.x - q.x, dz = v.z - q.y, nx = v.nx, nz = v.nz;
                v.x = q.x + dx * c - dz * s; v.z = q.y + dx * s + dz * c;
                v.nx = nx * c - nz * s; v.nz = nx * s + nz * c;
            }
        }
    }
}

// ---- Routes as built things (Ben, 2026-12-21; RENDERING.md § Roads and sea lanes) -----
// The bake paints each route's surface; this stands what rises off it. Close up only: a
// Track's hedges, a Road's dry-stone walls, a Highway's barriers and median lamps, a railway's
// masts and wires. At any distance: a bridge of one of three kinds over a water tile, the
// approach that rises to it on an embankment, and a viaduct where a route meets a cliff.

namespace route3d {

using ui::ground::route_piece;

constexpr float k_hedge[3]    = { 0.16f, 0.25f, 0.11f };
constexpr float k_wall[3]     = { 0.54f, 0.52f, 0.47f };
constexpr float k_steel[3]    = { 0.33f, 0.36f, 0.40f };
constexpr float k_lamp[3]     = { 0.40f, 0.41f, 0.43f };
constexpr float k_stone[3]    = { 0.60f, 0.56f, 0.48f };
constexpr float k_concrete[3] = { 0.64f, 0.64f, 0.61f };
constexpr float k_timber[3]   = { 0.36f, 0.26f, 0.16f };
constexpr float k_bank[3]     = { 0.34f, 0.40f, 0.22f };

// The top of a route on a bridge, an embankment or a viaduct: its surface's colour.
const float* top_of(std::uint8_t tier)
{
    static constexpr float c[5][3] = { { 0.5f, 0.5f, 0.5f }, { 0.49f, 0.40f, 0.29f }, { 0.59f, 0.58f, 0.55f },
                                       { 0.30f, 0.31f, 0.33f }, { 0.44f, 0.41f, 0.38f } };
    return c[std::min<int>(tier, 4)];
}

struct walk
{
    const route_piece& p;
    float cx, cy; // the tile's centre (canonical, the column as asked)
    // Position and unit tangent at arclength @p s from the start.
    void at(float s, float& x, float& y, float& tx, float& ty) const
    {
        int j = 0;
        while (j + 2 < route_piece::k_pts && p.cum[j + 1] < s)
            ++j;
        const float l = std::max(1e-6f, p.cum[j + 1] - p.cum[j]);
        const float u = std::clamp((s - p.cum[j]) / l, 0.0f, 1.0f);
        const float dx = p.x[j + 1] - p.x[j], dy = p.y[j + 1] - p.y[j];
        x = cx + p.x[j] + dx * u;
        y = cy + p.y[j] + dy * u;
        const float dl = std::max(1e-6f, std::hypot(dx, dy));
        tx = dx / dl; ty = dy / dl;
    }
    float length() const { return p.cum[route_piece::k_pts - 1]; }
};

std::uint32_t hash3(int a, int b, std::uint32_t salt)
{
    std::uint32_t h = static_cast<std::uint32_t>(a) * 0x9E3779B1u ^ static_cast<std::uint32_t>(b) * 0x85EBCA77u ^ salt;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}
float unit(std::uint32_t h) { return static_cast<float>(h & 0xFFFFFFu) / 16777216.0f; }

float sea_y() { return g.sea * g.s.height; }

// A run of quads along a raised route between arclengths s0 and s1, its top at top(s): the top
// in the route's colour, its sides down to the ground (a bank's grass, or masonry).
template <class Top>
void raised(solid_builder& b, const walk& w, float s0, float s1, float half, Top&& top, const float* side, std::uint8_t tier,
            float batter, float depth = 0.0f)
{
    const int n = std::max(2, static_cast<int>((s1 - s0) / 0.03f) + 1);
    float pl[3], pr[3], gl[3], gr[3];
    for (int k = 0; k <= n; ++k)
    {
        const float s = s0 + (s1 - s0) * k / n;
        float x, y, tx, ty;
        w.at(s, x, y, tx, ty);
        const float nx = -ty, ny = tx, t = top(s);
        // A bank runs down to the ground; a deck (depth > 0) is a slab of its own thickness.
        const float gy = depth > 0.0f ? t - depth : std::min(height_at(x, y), t - 0.002f);
        const float spread = half + batter * (t - gy);
        const float ql[3] = { x + nx * half, t, y + ny * half }, qr[3] = { x - nx * half, t, y - ny * half };
        const float foot = depth > 0.0f ? gy : gy - 0.01f;
        const float hl[3] = { x + nx * spread, foot, y + ny * spread }, hr[3] = { x - nx * spread, foot, y - ny * spread };
        if (k > 0)
        {
            b.set(top_of(tier));
            b.quad(pl, ql, qr, pr);
            b.set(side);
            b.quad(gl, hl, ql, pl);
            b.quad(pr, qr, hr, gr);
        }
        std::copy(ql, ql + 3, pl); std::copy(qr, qr + 3, pr);
        std::copy(hl, hl + 3, gl); std::copy(hr, hr + 3, gr);
    }
}

// A deck on piers between arclengths s0 and s1, its top at top(s). @p kind 0 a plain deck on
// concrete piers, 1 stone arches, 2 the kind the route suits (timber for a Track, stone piers
// for a Road, a steel truss for rail; a Highway's is a plain deck).
template <class Top>
void deck(solid_builder& b, const walk& w, float s0, float s1, float half, Top&& top, std::uint8_t tier, int kind)
{
    using ui::ground::k_route_track; using ui::ground::k_route_road; using ui::ground::k_route_rail;
    const bool timber = kind == 2 && tier == k_route_track, truss = kind == 2 && tier == k_route_rail;
    const bool stone = kind == 1 || (kind == 2 && tier == k_route_road);
    const float thick = stone ? 0.024f : timber ? 0.008f : 0.012f;
    const float span = timber ? 0.07f : stone ? (kind == 1 ? 0.13f : 0.20f) : 0.24f;
    const float* body = timber ? k_timber : stone ? k_stone : truss ? k_steel : k_concrete;
    // The deck: a slab in the body's colour, its top the route's.
    raised(b, w, s0, s1, half, [&](float s) { return top(s); }, body, tier, 0.0f, thick);
    const int n = std::max(2, static_cast<int>((s1 - s0) / 0.03f) + 1);
    float prev[2][3] = {}, prevt[2][3] = {};
    for (int k = 0; k <= n; ++k)
    {
        const float s = s0 + (s1 - s0) * k / n;
        float x, y, tx, ty;
        w.at(s, x, y, tx, ty);
        const float nx = -ty, ny = tx, t = top(s);
        for (int e = 0; e < 2; ++e)
        {
            const float sg = e ? -1.0f : 1.0f;
            const float px = x + nx * half * sg, py = y + ny * half * sg;
            // A parapet along each edge (a timber rail on a trestle); a truss's top chord.
            const float rail[3] = { px, t + 0.005f, py }, up[3] = { px, t + 0.045f, py };
            if (k > 0)
            {
                b.beam(prev[e], rail, timber ? 0.002f : 0.003f, body, timber ? 0.003f : 0.008f);
                if (truss)
                {
                    b.beam(prevt[e], up, 0.004f, k_steel);
                    b.beam(k & 1 ? prev[e] : prevt[e], k & 1 ? up : rail, 0.003f, k_steel);
                }
            }
            if (truss)
                b.beam(rail, up, 0.003f, k_steel);
            std::copy(rail, rail + 3, prev[e]);
            std::copy(up, up + 3, prevt[e]);
        }
    }
    // Piers (or a timber trestle's bents) at a whole number of spans, standing from the water or
    // the ground under the deck.
    const int np = std::max(1, static_cast<int>(std::round((s1 - s0) / span)));
    for (int k = 0; k <= np; ++k)
    {
        const float s = s0 + (s1 - s0) * k / np;
        float x, y, tx, ty;
        w.at(s, x, y, tx, ty);
        const float t = top(s) - thick;
        const float gy = std::min(height_at(x, y), sea_y()) - 0.02f;
        if (t - gy < 0.01f)
            continue;
        const float nx = -ty, ny = tx;
        if (timber)
        {
            for (int e = 0; e < 2; ++e)
            {
                const float sg = e ? -0.8f : 0.8f;
                const float a[3] = { x + nx * half * sg, gy, y + ny * half * sg }, c[3] = { x + nx * half * sg, t, y + ny * half * sg };
                b.beam(a, c, 0.005f, k_timber);
            }
            const float a[3] = { x + nx * half * 0.8f, gy + 0.2f * (t - gy), y + ny * half * 0.8f };
            const float c[3] = { x - nx * half * 0.8f, t, y - ny * half * 0.8f };
            b.beam(a, c, 0.003f, k_timber);
        }
        else
        {
            const float pw = stone ? (kind == 1 ? 0.022f : 0.03f) : 0.016f;
            b.set(body);
            const float a[3] = { x, gy, y };
            // A pier: a slab across the deck, as wide as the deck, pw along it.
            const float hx = tx * pw * 0.5f, hy = ty * pw * 0.5f, wx = nx * half * 0.9f, wy = ny * half * 0.9f;
            const float q[8][3] = { { a[0] - hx - wx, gy, a[2] - hy - wy }, { a[0] + hx - wx, gy, a[2] + hy - wy },
                                    { a[0] + hx + wx, gy, a[2] + hy + wy }, { a[0] - hx + wx, gy, a[2] - hy + wy },
                                    { a[0] - hx - wx, t, a[2] - hy - wy }, { a[0] + hx - wx, t, a[2] + hy - wy },
                                    { a[0] + hx + wx, t, a[2] + hy + wy }, { a[0] - hx + wx, t, a[2] - hy + wy } };
            b.wall(q[0], q[1], q[5], q[4], a[0], a[2]);
            b.wall(q[1], q[2], q[6], q[5], a[0], a[2]);
            b.wall(q[2], q[3], q[7], q[6], a[0], a[2]);
            b.wall(q[3], q[0], q[4], q[7], a[0], a[2]);
        }
    }
}

// Which tile lies across the end of a piece, heading out along (tx, ty) from (x, y).
std::size_t across(const ui::ground::bake_source& src, float x, float y, float tx, float ty, int& nc, int& nr)
{
    nearest_cell(x + tx * 0.25f, y + ty * 0.25f, nc, nr);
    if (nr < 0 || nr >= src.gh)
        return static_cast<std::size_t>(-1);
    return static_cast<std::size_t>(nr) * src.gw + ((nc % src.gw) + src.gw) % src.gw;
}

// The height a bridge's end stands at, the same from either side of it: a little over the
// water, and up to the bank's ground where a bank stands higher.
float end_height(const ui::ground::bake_source& src, float x, float y, float tx, float ty, bool land_ahead)
{
    (void)src;
    const float clear = sea_y() + 0.06f;
    return land_ahead ? std::max(clear, height_at(x + tx * 0.15f, y + ty * 0.15f)) : clear;
}

} // namespace route3d

void build_routes(const ui::ground::bake_source& src, float x0, float y0, float x1, float y1,
                  std::vector<vertex>& out)
{
    using namespace route3d;
    using ui::ground::k_route_track; using ui::ground::k_route_road; using ui::ground::k_route_highway;
    using ui::ground::k_route_rail;
    if (src.route_first.empty() || src.route_pieces.empty())
        return;
    const auto water_cls = static_cast<std::uint8_t>(ui::ground::bake_source::tile_class::water);
    const bool close = x1 - x0 <= 8.0f; // poles, lamps, fences and walls stand close up only
    const float hs = std::max(0.05f, g.s.buildings);
    solid_builder b{ out };
    for_tiles_in(x0, y0, x1, y1, [&](int c, int r) {
        const int cw = ((c % src.gw) + src.gw) % src.gw;
        const std::size_t i = static_cast<std::size_t>(r) * src.gw + cw;
        if (i >= src.route_first.size() || src.route_count[i] == 0 || src.road[i] == 0)
            return;
        if (ui::ground::tile_drawn(src, i)) // BL-1957: a drawn tile's roads and bridges are its drawing's
            return;
        float cx, cy;
        centre_of(c, r, cx, cy);
        const bool built = i < src.inst.of_tile.size() && src.inst.of_tile[i] >= 0;
        // BL-1954 (motorway junctions): a route crossing a motorway goes over it on a deck,
        // rising from the ground either side, so the motorway runs on beneath.
        float over_s = -1.0f, over_span = 0.0f;
        int over_q = -1;
        if (src.road[i] == k_route_highway)
        {
            const float hwy_half = 0.5f * ui::ground::k_route_width[k_route_highway];
            for (int q = 0; q < src.route_count[i] && over_q < 0; ++q)
            {
                const route_piece& p = src.route_pieces[static_cast<std::size_t>(src.route_first[i] + q)];
                if (p.kind != route_piece::curve || (p.tier & 0x80u))
                    continue;
                const bool lesser = std::max(p.tier, p.tier_b) < k_route_highway;
                for (int o = 0; o < src.route_count[i]; ++o)
                {
                    const route_piece& m = src.route_pieces[static_cast<std::size_t>(src.route_first[i] + o)];
                    if (o == q || m.kind != route_piece::curve || m.tier != k_route_highway || m.tier_b != k_route_highway)
                        continue;
                    if (!lesser && o > q)
                        continue; // two motorways crossing: the later one goes over
                    // The nearest approach of the lesser route to the motorway's line.
                    float best = 1e9f, at = 0.0f;
                    for (int k = 0; k < route_piece::k_pts; ++k)
                        for (int j = 1; j < route_piece::k_pts; ++j)
                        {
                            const float vx = m.x[j] - m.x[j - 1], vy = m.y[j] - m.y[j - 1];
                            const float l2 = vx * vx + vy * vy;
                            const float u = l2 > 0.0f ? std::clamp(((p.x[k] - m.x[j - 1]) * vx + (p.y[k] - m.y[j - 1]) * vy) / l2, 0.0f, 1.0f) : 0.0f;
                            const float d = std::hypot(p.x[k] - m.x[j - 1] - vx * u, p.y[k] - m.y[j - 1] - vy * u);
                            if (d < best) { best = d; at = p.cum[k]; }
                        }
                    if (best < hwy_half)
                    {
                        over_q = q; over_s = at; over_span = hwy_half + 0.16f;
                        break;
                    }
                }
            }
        }
        for (int q = 0; q < src.route_count[i]; ++q)
        {
            const route_piece& p = src.route_pieces[static_cast<std::size_t>(src.route_first[i] + q)];
            if ((p.tier & 0x80u) || p.kind == route_piece::yard || p.kind == route_piece::spur || p.kind == route_piece::slip)
                continue;
            const walk w{ p, cx, cy };
            const float len = w.length();
            if (len < 0.02f)
                continue;
            const std::uint8_t tier = std::max(p.tier, p.tier_b);
            const float half = 0.5f * ui::ground::k_route_width[std::min<int>(tier, k_route_rail)];
            // Both ends: a spoke's first end is its free one, inside the tile.
            float ex[2], ey[2], etx[2], ety[2];
            {
                float tx, ty;
                w.at(0.0f, ex[0], ey[0], tx, ty); etx[0] = -tx; ety[0] = -ty;
                w.at(len, ex[1], ey[1], tx, ty);  etx[1] = tx;  ety[1] = ty;
            }
            const int first_end = p.kind == route_piece::spoke ? 1 : 0;
            if (q == over_q)
            {
                const float s0 = std::max(0.0f, over_s - over_span), s1 = std::min(len, over_s + over_span);
                const float flat = over_span - 0.16f + 0.015f;
                deck(b, w, s0, s1, half + 0.003f, [&](float s) {
                    float x, y, tx, ty;
                    w.at(s, x, y, tx, ty);
                    const float d = std::fabs(s - over_s);
                    const float u = std::clamp((over_span - d) / std::max(1e-3f, over_span - flat), 0.0f, 1.0f);
                    return height_at(x, y) + 0.05f * u * u * (3.0f - 2.0f * u);
                }, tier, 0);
            }

            if (p.flags & route_piece::f_deck)
            {
                // A bridge over this water tile: its ends' heights as either side agrees them.
                float eh[2];
                for (int e = 0; e < 2; ++e)
                {
                    int nc, nr;
                    const std::size_t j = across(src, ex[e], ey[e], etx[e], ety[e], nc, nr);
                    const bool land = j < src.cls.size() && src.cls[j] != water_cls;
                    eh[e] = end_height(src, ex[e], ey[e], etx[e], ety[e], land);
                }
                const int kind = static_cast<int>(hash3(cw, r, 0xB21D6Eu) % 3u);
                deck(b, w, 0.0f, len, half + 0.004f, [&](float s) {
                    const float u = s / len;
                    return eh[0] + (eh[1] - eh[0]) * u * u * (3.0f - 2.0f * u);
                }, tier, kind);
                continue;
            }

            // On land: an approach rising to a bridge, or a viaduct off a cliff, at either end.
            bool raised_end[2] = { false, false };
            for (int e = first_end; e < 2; ++e)
            {
                int nc, nr;
                const std::size_t j = across(src, ex[e], ey[e], etx[e], ety[e], nc, nr);
                if (j >= src.cls.size())
                    continue;
                const float run = std::min(len, 0.45f);
                const auto from_end = [&](float s) { return e == 0 ? s : len - s; }; // arclength from end e
                if (src.cls[j] == water_cls && src.road[j] != 0)
                {
                    // The approach: an embankment from the bridge's end down to the ground.
                    const float top0 = end_height(src, ex[e], ey[e], -etx[e], -ety[e], true);
                    const float s0 = e == 0 ? 0.0f : len - run, s1 = e == 0 ? run : len;
                    raised(b, w, s0, s1, half + 0.003f, [&](float s) {
                        float x, y, tx, ty;
                        w.at(s, x, y, tx, ty);
                        const float u = std::clamp(from_end(s) / run, 0.0f, 1.0f), f = 1.0f - u * u * (3.0f - 2.0f * u);
                        return std::max(height_at(x, y) + 0.001f, height_at(x, y) + (top0 - height_at(x, y)) * f);
                    }, k_bank, tier, 1.4f);
                    raised_end[e] = true;
                    continue;
                }
                if (src.cls[j] == water_cls)
                    continue;
                {
                    int oc, orr;
                    nearest_cell(ex[e] - etx[e] * 0.25f, ey[e] - ety[e] * 0.25f, oc, orr);
                    const std::uint32_t ta = tile_at(nc, nr), tb = tile_at(oc, orr);
                    const auto shaped = [](std::uint32_t t) {
                        namespace st = ui::ground::sets;
                        const std::uint8_t k = set_of(t);
                        return is_mountain(t) || k == st::k_cone || k == st::k_craters || k == st::k_mesas;
                    };
                    if (shaped(ta) || shaped(tb))
                        continue; // a landform keeps its own shape, and a road climbs it as painted
                }
                // A cliff: the neighbour's ground stands well above this tile's at the crossing.
                const float h_here = height_at(ex[e] - etx[e] * 0.16f, ey[e] - ety[e] * 0.16f);
                const float h_there = height_at(ex[e] + etx[e] * 0.16f, ey[e] + ety[e] * 0.16f);
                if (h_there - h_here < 0.035f)
                    continue;
                // The viaduct: level with the high tile at the cliff's top, then down on arches
                // to meet this tile's ground. A short straight stub carries it over the cliff.
                const float vrun = std::min(len, std::clamp((h_there - h_here) * 6.0f, 0.30f, 0.60f));
                const float s0 = e == 0 ? 0.0f : len - vrun, s1 = e == 0 ? vrun : len;
                const auto top = [&](float s) {
                    float x, y, tx, ty;
                    w.at(s, x, y, tx, ty);
                    const float u = std::clamp(from_end(s) / vrun, 0.0f, 1.0f), f = 1.0f - u * u;
                    return std::max(height_at(x, y) + 0.002f, h_here + (h_there + 0.004f - h_here) * f);
                };
                deck(b, w, s0, s1, half + 0.004f, top, tier, 1);
                // The stub over the cliff's face, from the end into the high tile.
                const float a[3] = { ex[e], h_there + 0.004f, ey[e] };
                const float z[3] = { ex[e] + etx[e] * 0.10f, h_there + 0.004f, ey[e] + ety[e] * 0.10f };
                b.beam(a, z, 2.0f * half, top_of(tier), 0.012f);
                raised_end[e] = true;
            }

            // Close up, what stands along the route.
            if (!close || built || (p.flags & route_piece::f_street))
                continue;
            const float out_w = half + static_cast<float>(ui::ground::route_piece_out(p));
            const float step = tier == k_route_rail ? 0.12f : tier == k_route_highway ? 0.10f : 0.03f;
            const int n = std::max(1, static_cast<int>(len / step));
            for (int k = 0; k < n; ++k)
            {
                const float sa = len * k / n, sb2 = len * (k + 1) / n;
                // Leave the raised ends bare: a bank or a deck carries its own edge.
                if ((raised_end[0] && sa < 0.45f) || (raised_end[1] && sb2 > len - 0.45f))
                    continue;
                float xa, ya, ta, tya, xb, yb, tb, tyb;
                w.at(sa, xa, ya, ta, tya);
                w.at(sb2, xb, yb, tb, tyb);
                const std::uint32_t hh = hash3(static_cast<int>(xa * 997.0f), static_cast<int>(ya * 991.0f), 0x7E1Du);
                for (int e = 0; e < 2; ++e)
                {
                    const float sg = e ? -1.0f : 1.0f;
                    if (tier == k_route_track || tier == k_route_road)
                    {
                        const bool hedge = tier == k_route_track;
                        const float thick = hedge ? 0.022f : 0.010f;
                        const float o = out_w + 0.5f * thick; // just past the lane's banks or the verge
                        const float ax = xa - tya * o * sg, ay = ya + ta * o * sg, bx = xb - tyb * o * sg, by = yb + tb * o * sg;
                        // No hedge or wall across another route (a junction, a crossing).
                        if (ui::ground::route_clearance(src, 0.5 * (ax + bx), 0.5 * (ay + by)) < -0.002)
                            continue;
                        if (unit(hh ^ (e ? 0x55u : 0xAAu)) < (tier == k_route_track ? 0.10f : 0.06f))
                            continue; // a gap: a gate, a field's opening
                        const float ht = (hedge ? 0.024f : 0.016f) * hs;
                        const float pa[3] = { ax, height_at(ax, ay) + 0.5f * ht, ay }, pb[3] = { bx, height_at(bx, by) + 0.5f * ht, by };
                        b.beam(pa, pb, thick, hedge ? k_hedge : k_wall, ht);
                    }
                }
                if (tier == k_route_highway)
                {
                    // Crash barriers each side of the median, a lamp on it.
                    for (int e = 0; e < 2; ++e)
                    {
                        const float o = half * 0.17f * (e ? -1.0f : 1.0f);
                        const float pa[3] = { xa - tya * o, height_at(xa, ya) + 0.004f * hs, ya + ta * o };
                        const float pb[3] = { xb - tyb * o, height_at(xb, yb) + 0.004f * hs, yb + tb * o };
                        b.beam(pa, pb, 0.002f, k_steel, 0.004f * hs);
                    }
                    const float gy = height_at(xa, ya);
                    const float la[3] = { xa, gy, ya }, lb[3] = { xa, gy + 0.075f * hs, ya };
                    b.beam(la, lb, 0.004f, k_lamp);
                    for (int e = 0; e < 2; ++e)
                    {
                        const float o = half * 0.35f * (e ? -1.0f : 1.0f);
                        const float lc[3] = { xa - tya * o, gy + 0.075f * hs, ya + ta * o };
                        b.beam(lb, lc, 0.0035f, k_lamp);
                    }
                }
                else if (tier == k_route_rail)
                {
                    // A portal of masts across the bed, the wires along each line to the next.
                    const float o = half + 0.006f, hgt = 0.07f * hs;
                    float top_a[2][3], top_b[2][3];
                    for (int e = 0; e < 2; ++e)
                    {
                        const float sg = e ? -1.0f : 1.0f;
                        const float mx = xa - tya * o * sg, my = ya + ta * o * sg;
                        const float gy = height_at(mx, my);
                        const float m0[3] = { mx, gy, my }, m1[3] = { mx, gy + hgt, my };
                        b.beam(m0, m1, 0.005f, k_steel);
                        std::copy(m1, m1 + 3, top_a[e]);
                    }
                    b.beam(top_a[0], top_a[1], 0.004f, k_steel);
                    const float ga = height_at(xa, ya), gb = height_at(xb, yb);
                    for (int e = 0; e < 2; ++e)
                    {
                        const float o2 = half * 0.48f * (e ? -1.0f : 1.0f);
                        top_a[e][0] = xa - tya * o2; top_a[e][1] = ga + hgt * 0.85f; top_a[e][2] = ya + ta * o2;
                        top_b[e][0] = xb - tyb * o2; top_b[e][1] = gb + hgt * 0.85f; top_b[e][2] = yb + tb * o2;
                        b.beam(top_a[e], top_b[e], 0.002f, k_steel);
                    }
                }
            }
        }
    });
}

// ---- Trees (BL-1672; RENDERING.md § The 3D ground, "Forests are massed trees") ------
// One lattice of standing places covers the body, k_tree_n across a tile, each place jittered
// by a seed of its own: the same wood always stands the same, with no seam at a hex or a
// chunk. The cover of the tile a place falls on says how likely a tree stands there, running
// into the neighbour's across the side they share, so a wood's edge thins out. Where the land
// ends and where a road or a works runs is the bake's own painted mark, read by the shader.

constexpr int   k_tree_n   = 16; // places across a tile, and rows down one (even: rows stagger)
constexpr float k_tree_dx  = k_s3 / k_tree_n;
constexpr float k_tree_dy  = 1.5f / k_tree_n;
constexpr float k_canopy[3] = { 0.155f, 0.25f, 0.115f };

float rnd01(std::uint32_t& s)
{
    s = s * 1664525u + 1013904223u;
    return static_cast<float>(s >> 8) / 16777216.0f;
}

// The share of the trees a chunk this wide keeps: a wide one is seen only from far out.
float share_held(float width) { return width > 16.0f ? 0.30f : width > 8.0f ? 0.60f : 1.0f; }

float smooth(float a, float b, float x)
{
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Runs @p row for each of @p n rows, over the machine's cores: the height field is a pure
// function of the tiles, read only.
template <typename F>
void over_rows(int n, F&& row)
{
    static const std::array<int, 1024> k_rows = [] {
        std::array<int, 1024> a{};
        for (int i = 0; i < 1024; ++i)
            a[static_cast<std::size_t>(i)] = i;
        return a;
    }();
    std::for_each(std::execution::par, k_rows.begin(), k_rows.begin() + std::min(n, 1024), row);
}

void build_trees(const ui::ground::bake_source& src, float x0, float y0, float x1, float y1,
                 std::vector<tree>& out, Uint32 (&count)[3])
{
    using K = ui::ground::structure_solid;
    count[0] = count[1] = count[2] = 0;
    if (g.s.trees <= 0.0f || src.gw <= 0 || src.cover.size() != src.cls.size())
        return;
    const auto index = [&](int c, int r) {
        return static_cast<std::size_t>(r) * src.gw + static_cast<std::size_t>(((c % src.gw) + src.gw) % src.gw);
    };
    const auto is_land = [&](int c, int r) {
        return r >= 0 && r < src.gh
            && src.cls[index(c, r)] == static_cast<std::uint8_t>(ui::ground::bake_source::tile_class::land);
    };
    // The share of a tile's places that stand a tree.
    const auto stocked = [&](int c, int r) {
        if (!is_land(c, r))
            return 0.0f;
        const std::size_t i = index(c, r);
        const float dens = i < src.density.size() ? src.density[i] / 255.0f : 1.0f;
        switch (src.cover[i])
        {
        case 3u: return 0.55f + 0.45f * dens; // forest
        case 2u: return 0.07f + 0.12f * dens; // scrub
        case 1u: return 0.006f;               // open grass: a lone tree here and there
        default: return 0.0f;
        }
    };
    namespace ta = ui::ground::tile_assets;
    struct town
    {
        int c, r; const std::vector<K>* lots; float shift;
        bool drawn = false;                        // BL-1957: laid from a drawing,
        ta::drawing d;                             // this one,
        std::vector<ui::ground::road_path> roads;  // its roads as painted
    };
    std::vector<town> towns; // the settled tiles this chunk's places fell on
    const auto town_of = [&](int c, int r) -> const town& {
        for (const town& t : towns)
            if (t.c == c && t.r == r)
                return t;
        town t{ c, r, nullptr, 0.0f };
        t.lots = &solids_of(src, c, r, t.shift);
        t.drawn = ui::ground::tile_drawing(src, index(c, r), t.d) && t.d.ground;
        if (t.drawn)
            ta::road_paths(t.d, t.roads);
        towns.push_back(std::move(t));
        return towns.back();
    };
    namespace ts = ui::ground::sets;
    const bool has_sets = src.set.size() == src.cls.size();
    std::vector<tree> kinds[3];
    const float rank_max = share_held(x1 - x0);
    const int period = src.gw * k_tree_n;
    const int j0 = static_cast<int>(std::floor(y0 / k_tree_dy)) - 1, j1 = static_cast<int>(std::ceil(y1 / k_tree_dy)) + 1;
    const int i0 = static_cast<int>(std::floor(x0 / k_tree_dx)) - 2, i1 = static_cast<int>(std::ceil(x1 / k_tree_dx)) + 1;
    // The towns first, so the rows below only read them.
    for_tiles_in(x0 - 2.0f * k_s3, y0 - 3.0f, x1 + 2.0f * k_s3, y1 + 3.0f, [&](int c, int r) {
        if (r < 0 || r >= src.gh || !is_land(c, r))
            return;
        const std::size_t at = index(c, r);
        const std::int32_t li = at < src.inst.of_tile.size() ? src.inst.of_tile[at] : -1;
        if (li >= 0 || ui::ground::tile_drawn(src, at)) // BL-1957: a drawn tile plants its drawing's trees
            town_of(c, r);
    });
    const auto drawn_at = [&](int c, int r) -> const town* { // read only: the rows run together
        for (const town& t : towns)
            if (t.c == c && t.r == r)
                return t.drawn ? &t : nullptr;
        return nullptr;
    };
    std::vector<std::array<std::vector<tree>, 3>> rows(static_cast<std::size_t>(std::max(0, j1 - j0 + 1)));
    over_rows(static_cast<int>(rows.size()), [&](int row)
    {
        const int j = j0 + row;
        std::array<std::vector<tree>, 3>& kinds = rows[static_cast<std::size_t>(row)];
        for (int i = i0; i <= i1; ++i)
        {
            const int iw = ((i % period) + period) % period;
            std::uint32_t s = static_cast<std::uint32_t>(iw) * 73856093u ^ static_cast<std::uint32_t>(j + 64) * 19349663u ^ 0x9e3779b9u;
            s ^= s >> 13; s *= 0x5bd1e995u; s ^= s >> 15;
            const float rank = rnd01(s);
            if (rank > rank_max)
                continue;
            const float px = (i + 0.5f * (j & 1) + 0.8f * (rnd01(s) - 0.5f)) * k_tree_dx;
            const float py = (j + 0.8f * (rnd01(s) - 0.5f)) * k_tree_dy;
            const float chance = rnd01(s), u0 = rnd01(s), u1 = rnd01(s), u2 = rnd01(s);
            if (px < x0 || px >= x1 || py < y0 || py >= y1)
                continue;
            int c, r;
            nearest_cell(px, py, c, r);
            if (!is_land(c, r))
                continue;
            const std::size_t at = index(c, r);
            const bool barren = at < src.treeless.size() && src.treeless[at]; // only stones stand here
            float cx, cy;
            centre_of(c, r, cx, cy);
            const float vx = px - cx, vy = py - cy;
            float p = 0.0f;
            bool own_set = false, scrub = src.cover[at] == 2u;
            ui::ground::sets::growth gr;
            const std::int32_t li = at < src.inst.of_tile.size() ? src.inst.of_tile[at] : -1;
            const float clear_r = li >= 0 ? ui::ground::installation_clear_radius(src, at) : 0.0f;
            // A drawing is painted as ground throughout, so the bake's structure mark covers its whole
            // hex: what grows there is kept off its roads, plot and layers here, and passes the mark.
            const town* const dr = drawn_at(c, r);
            bool past_mark = false;
            if (dr)
            {
                if (!has_sets || !ta::grows(src.set[at]))
                    continue;
                past_mark = true;
            }
            if (li >= 0) // a town or a work plants its own ground (town_forms.hpp)
            {
                // A works with a look by ground blends: the country's trees stand between its
                // buildings, kept off them by its lots and off its yards by the structure mark.
                if (!dr && vx * vx + vy * vy < clear_r * clear_r && !ui::ground::installation_blends(src, at))
                    continue;
                bool hit = false;
                const town& t = town_of(c, r);
                for (const K& q : *t.lots)
                {
                    const float ex = std::max(q.hw, 0.01f) + 0.026f;
                    const float ey = std::max(q.kind == K::cyl ? q.hw : q.hd, 0.01f) + 0.026f;
                    const float e = q.rot != 0.0f ? std::max(ex, ey) : 0.0f;
                    if (std::fabs(px - q.x - t.shift) < std::max(ex, e) && std::fabs(py - q.y) < std::max(ey, e))
                    { hit = true; break; }
                }
                if (hit)
                    continue;
            }
            {
                // The nearest side, and the neighbour's share past it.
                const float k = std::round(std::atan2(vy, vx) / 1.0471976f);
                const float dx = std::cos(k * 1.0471976f), dy = std::sin(k * 1.0471976f);
                int nc, nr;
                nearest_cell(cx + k_s3 * dx, cy + k_s3 * dy, nc, nr);
                float d = 0.5f * k_s3 - (vx * dx + vy * dy);
                // A drawing's feathered edge marks a strip of the tile beside it, which grows on regardless.
                if (!dr && li < 0 && d < 0.13f && drawn_at(nc, nr)
                    && !(at < src.river_in.size() && src.river_in[at]) && !(at < src.river_out.size() && src.river_out[at]))
                    past_mark = true;
                // The side wanders, so a wood is not cut to its hex.
                if (g.roll_n > 0)
                    d += 0.45f * (sample_wrap(g.roll, g.roll_n, px / 3.1f, py / 3.1f) - 0.5f);
                const float own = stocked(c, r), other = is_land(nc, nr) ? stocked(nc, nr) : own;
                const float t = 1.0f - smooth(-0.14f, 0.14f, d);
                p = own + (other - own) * t * 0.85f;
                const std::uint8_t kind = has_sets ? src.set[at] : std::uint8_t{0};
                if (kind != ts::k_none)
                {
                    // What its group stands on this ground (tile_sets.hpp), thinning into the
                    // neighbour's across the side they share.
                    const float dens = at < src.density.size() ? src.density[at] / 255.0f : 1.0f;
                    const ts::spot sp = ts::spot_at(src.gw, px, py);
                    gr = ts::growth_at(kind, ts::drawn_at(kind, src.gw, px, py, ui::ground::forms::spot_for(src, kind, static_cast<int>(at), sp, px, py)).a, dens);
                    own_set = true;
                    p = gr.share;
                    if (chance < std::max(p, 0.65f) && src.near_form[at] & 1u)
                    {
                        // A landform keeps its faces bare, and its tables' brinks wooded.
                        const ui::ground::forms::relief o = ui::ground::forms::relief_at(src, px, py, false);
                        if (!barren && o.wood > p && !(src.near_route[at] & 1u && ui::ground::route_clearance(src, px, py) < 0.08))
                        {
                            p = o.wood;
                            gr = ts::growth_at(ts::k_oldwood, sp.a, dens);
                            gr.conifer = o.look & 1 ? 0.15f : 0.85f;
                        }
                        p *= 1.0f - o.bare;
                    }
                    const std::uint8_t nk = is_land(nc, nr) ? src.set[index(nc, nr)] : kind;
                    if (nk != kind && !(kind == ts::k_oldwood && nk == ts::k_jungle) && !(kind == ts::k_jungle && nk == ts::k_oldwood))
                        p *= 1.0f - 0.85f * t;
                    if (gr.stone)
                    {
                        if (chance >= p || (dr && !ta::ground_open(dr->d, dr->roads, vx, vy)))
                            continue;
                        tree q{};
                        q.x = px; q.z = py;
                        q.y = height_at(px, py) - 0.01f;
                        q.h = gr.h + gr.dh * u2 * u2;
                        q.wide = static_cast<std::uint8_t>(255.0f * std::clamp(gr.wide + gr.dwide * u1, 0.05f, 1.0f));
                        const bool odd = std::fmod(u0 * 7.31f, 1.0f) < gr.odd_share;
                        ts::rgb k3 = ts::scale(odd ? gr.odd : ts::lerp3(gr.a, gr.b, u0), 0.85f + 0.30f * u1);
                        if (src.lifeless)
                            k3 = ts::without_green(k3);
                        q.r = static_cast<std::uint8_t>(std::min(255.0f, k3.r));
                        q.g = static_cast<std::uint8_t>(std::min(255.0f, k3.g));
                        q.b = static_cast<std::uint8_t>(std::min(255.0f, k3.b));
                        q.rank = static_cast<std::uint8_t>(rank * 255.0f);
                        q.town = past_mark ? 255 : 0;
                        kinds[2].push_back(q);
                        continue;
                    }
                }
                else if (own > 0.4f && g.roll_n > 0) // glades
                    p *= 1.0f - 0.55f * smooth(0.68f, 0.78f, sample_wrap(g.roll, g.roll_n, px / 5.3f + 0.4f, py / 5.3f));
            }
            if (barren || chance >= p * g.s.trees || (dr && !ta::ground_open(dr->d, dr->roads, vx, vy)))
                continue;
            if (i1 > i0 && is_mountain(tile_at(c, r)))
            {
                // On a mountain a face too steep to hold soil stands bare.
                const float gx = height_at(px + 0.06f, py) - height_at(px - 0.06f, py);
                const float gy = height_at(px, py + 0.06f) - height_at(px, py - 0.06f);
                if (gx * gx + gy * gy > 0.12f * 0.12f * 1.1f)
                    continue;
            }
            // The tile's ground colour (ABGR), pulled toward the canopy green.
            const std::uint32_t col = at < src.colour.size() ? src.colour[at] : 0u;
            const float tc[3] = { (col & 0xFFu) / 255.0f, ((col >> 8) & 0xFFu) / 255.0f, ((col >> 16) & 0xFFu) / 255.0f };
            const float jit = at < src.jitter.size() ? src.jitter[at] : 0.0f;
            const float stand = g.roll_n > 0 ? sample_wrap(g.roll, g.roll_n, px / 7.0f, py / 7.0f + 0.3f) - 0.5f : 0.0f;
            const bool conifer = own_set ? u0 < gr.conifer : !scrub && u0 < std::clamp(0.52f + 0.25f * jit + 1.9f * stand, 0.08f, 0.94f);
            tree t{};
            t.x = px; t.z = py;
            t.y = height_at(px, py) - 0.012f;
            t.h = own_set ? (gr.h + gr.dh * u2) * (conifer && gr.conifer < 1.0f ? 1.25f : 1.0f) : scrub ? 0.035f + 0.030f * u2
                : conifer ? 0.110f + 0.080f * u2 * u2 : 0.080f + 0.060f * u2;
            t.wide = static_cast<std::uint8_t>(255.0f * (conifer ? 0.32f + 0.10f * u1 : own_set ? std::min(1.0f, gr.wide + gr.dwide * u1) : scrub ? 0.60f : 0.46f + 0.16f * u1));
            const float tone = (conifer ? 0.72f : 0.84f) + 0.42f * u1;
            const float warm = conifer ? -0.02f : 0.05f * (u2 - 0.35f); // some crowns turn, pines stand blue
            const float own = 0.32f;
            const float rgb[3] = { (tc[0] * own + k_canopy[0] * (1.0f - own) + warm) * tone,
                                   (tc[1] * own + k_canopy[1] * (1.0f - own)) * tone,
                                   (tc[2] * own + k_canopy[2] * (1.0f - own) - 0.5f * warm) * tone };
            t.r = static_cast<std::uint8_t>(std::clamp(rgb[0], 0.0f, 1.0f) * 255.0f);
            t.g = static_cast<std::uint8_t>(std::clamp(rgb[1], 0.0f, 1.0f) * 255.0f);
            t.b = static_cast<std::uint8_t>(std::clamp(rgb[2], 0.0f, 1.0f) * 255.0f);
            if (own_set) // its group's own leaf
            {
                const float pick = std::fmod(u2 * 9.17f, 1.0f);
                const bool  odd  = !conifer && std::fmod(u1 * 7.31f, 1.0f) < gr.odd_share;
                const ts::rgb leaf = ts::scale(odd ? gr.odd : ts::lerp3(gr.a, gr.b, pick), (conifer && gr.conifer < 1.0f ? 0.74f : 0.86f) + 0.28f * u1);
                t.r = static_cast<std::uint8_t>(std::min(255.0f, leaf.r));
                t.g = static_cast<std::uint8_t>(std::min(255.0f, leaf.g));
                t.b = static_cast<std::uint8_t>(std::min(255.0f, leaf.b));
            }
            t.rank = static_cast<std::uint8_t>(rank * 255.0f);
            t.town = past_mark ? 255 : 0;
            kinds[conifer ? 0 : 1].push_back(t);
        }
    });
    for (const std::array<std::vector<tree>, 3>& row : rows)
        for (int k = 0; k < 3; ++k)
            kinds[k].insert(kinds[k].end(), row[static_cast<std::size_t>(k)].begin(), row[static_cast<std::size_t>(k)].end());
    // The towns' own gardens, orchards and street trees.
    for (const town& t : towns)
        for (const K& q : *t.lots)
        {
            const float px = q.x + t.shift, py = q.y;
            if (q.kind != K::tree || px < x0 || px >= x1 || py < y0 || py >= y1)
                continue;
            // Leaf dark and light, height and half-width in crowns, by kind: round, fir, snowy
            // fir, palm, acacia, olive, fruit.
            struct leaf { float a[3], b[3], tall, wide; };
            static constexpr leaf k_leaf[7] = {
                { { 43, 60, 28 }, { 78, 94, 46 }, 2.1f, 0.48f }, { { 24, 38, 28 }, { 50, 74, 54 }, 3.2f, 0.32f }, { { 70, 88, 86 }, { 190, 202, 208 }, 3.2f, 0.33f },
                { { 56, 78, 38 }, { 112, 134, 62 }, 3.4f, 0.30f }, { { 58, 66, 32 }, { 112, 116, 56 }, 1.5f, 0.85f }, { { 62, 72, 46 }, { 118, 124, 84 }, 1.8f, 0.55f },
                { { 60, 78, 36 }, { 122, 136, 62 }, 1.8f, 0.52f } };
            const leaf& L = k_leaf[std::min<int>(q.cap, 6)];
            const float u = q.h, u2 = std::fmod(u * 7.31f, 1.0f), tone = 0.86f + 0.28f * std::fmod(u * 13.7f, 1.0f);
            tree n{};
            n.x = px; n.z = py; n.y = height_at(px, py) - 0.008f;
            n.h = q.hw * L.tall * (0.85f + 0.3f * u);
            n.wide = static_cast<std::uint8_t>(255.0f * L.wide);
            n.r = static_cast<std::uint8_t>(std::min(255.0f, (L.a[0] + (L.b[0] - L.a[0]) * u2) * tone));
            n.g = static_cast<std::uint8_t>(std::min(255.0f, (L.a[1] + (L.b[1] - L.a[1]) * u2) * tone));
            n.b = static_cast<std::uint8_t>(std::min(255.0f, (L.a[2] + (L.b[2] - L.a[2]) * u2) * tone));
            n.rank = static_cast<std::uint8_t>(u * 255.0f);
            n.town = 255;
            if (u <= rank_max)
                kinds[q.cap == 1 || q.cap == 2 ? 0 : 1].push_back(n);
        }
    // Lowest rank first, so a wide zoom draws only the head of each list.
    for (int k = 0; k < 3; ++k)
    {
        std::stable_sort(kinds[k].begin(), kinds[k].end(), [](const tree& a, const tree& b) { return a.rank < b.rank; });
        count[k] = static_cast<Uint32>(kinds[k].size());
        out.insert(out.end(), kinds[k].begin(), kinds[k].end());
    }
}

// Builds one chunk's ground grid (and its buildings), absolute canonical coordinates.
// The ground's distance from the painted coast in a vertex's red, for the shader's surf and
// shallows: 128 on the coast, a canonical unit 127, less than 128 on water.
// On water, green is the way out from land and blue the open water upwind.
void sea_bytes(vertex& v, float d)
{
    if (d > 0.3f)
        return;
    float out, fetch;
    sea_smooth(v.x, v.z, out, fetch);
    v.g = static_cast<std::uint8_t>(std::lround(255.0f * std::clamp(out, 0.0f, 1.0f)));
    v.b = static_cast<std::uint8_t>(std::lround(255.0f * std::clamp(fetch, 0.0f, 1.0f)));
}
std::uint8_t coast_byte(float d) { return static_cast<std::uint8_t>(std::lround(128.0f + 127.0f * std::clamp(d, -1.0f, 1.0f))); }

bool build_chunk(chunk_mesh& m, const ui::ground::bake_source* src)
{
    int grid = k_grid;
    if (g.s.level > 0.0f && m.x1 - m.x0 <= 2.0f * k_fine_max_chunk)
        grid = k_grid_fine; // cliffs on every side
    else if (m.x1 - m.x0 <= k_fine_max_chunk)
        for_tiles_in(m.x0 - k_s3, m.y0 - 1.5f, m.x1 + k_s3, m.y1 + 1.5f, [&](int c, int r) {
            if (ui::ground::sets::narrow_forms(set_of(tile_at(c, r)))
                || (g.forms_src && r >= 0 && r < g.gh && g.forms_src->form[tile_index(c, r)] != 0))
                grid = k_grid_fine;
        });
    if (m.vbuf && m.grid != grid)
    {
        SDL_ReleaseGPUBuffer(g.device, m.vbuf);
        m.vbuf = nullptr;
    }
    m.grid = grid;
    const int n = grid + 1;
    const float dx = (m.x1 - m.x0) / grid, dy = (m.y1 - m.y0) / grid;
    std::vector<float> hgt(static_cast<std::size_t>(n + 2) * (n + 2)), cst(hgt.size());
    over_rows(n + 2, [&](int row) {
        const int y = row - 1;
        for (int x = -1; x <= n; ++x)
            hgt[static_cast<std::size_t>(y + 1) * (n + 2) + (x + 1)] = height_at(m.x0 + x * dx, m.y0 + y * dy, true,
                &cst[static_cast<std::size_t>(y + 1) * (n + 2) + (x + 1)]);
    });
    if (grid != k_grid)
    {
        // The edge keeps to the coarse grid's line, so no gap opens beside a coarse chunk.
        const auto at = [&](std::vector<float>& f, int x, int y) -> float& { return f[static_cast<std::size_t>(y + 1) * (n + 2) + (x + 1)]; };
        for (std::vector<float>* f : { &hgt, &cst })
            for (int k = 1; k < n - 1; k += 2)
                for (const int e : { 0, n - 1 })
                {
                    at(*f, k, e) = 0.5f * (at(*f, k - 1, e) + at(*f, k + 1, e));
                    at(*f, e, k) = 0.5f * (at(*f, e, k - 1) + at(*f, e, k + 1));
                }
    }
    auto H = [&](int x, int y) { return hgt[static_cast<std::size_t>(y + 1) * (n + 2) + (x + 1)]; };
    std::vector<vertex> verts;
    verts.reserve(static_cast<std::size_t>(n) * n);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
        {
            vertex v{};
            v.x = m.x0 + x * dx;
            v.z = m.y0 + y * dy;
            v.y = H(x, y);
            v.u = static_cast<float>(x) / grid;
            v.v = static_cast<float>(y) / grid;
            v.r = coast_byte(cst[static_cast<std::size_t>(y + 1) * (n + 2) + (x + 1)]);
            sea_bytes(v, cst[static_cast<std::size_t>(y + 1) * (n + 2) + (x + 1)]);
            // Normal of the height surface y = h(x, z): (-dh/dx, 1, -dh/dz).
            const float gx = (H(x + 1, y) - H(x - 1, y)) / (2.0f * dx);
            const float gz = (H(x, y + 1) - H(x, y - 1)) / (2.0f * dy);
            const float len = std::sqrt(gx * gx + 1.0f + gz * gz);
            v.nx = -gx / len; v.ny = 1.0f / len; v.nz = -gz / len;
            verts.push_back(v);
        }
    std::vector<vertex> bverts;
    std::vector<tree> trees;
    m.n_trees[0] = m.n_trees[1] = m.n_trees[2] = 0;
    if (src && m.x1 - m.x0 <= k_building_max_chunk)
    {
        build_buildings(*src, m.x0, m.y0, m.x1, m.y1, bverts);
        build_routes(*src, m.x0, m.y0, m.x1, m.y1, bverts);
        build_trees(*src, m.x0, m.y0, m.x1, m.y1, trees, m.n_trees);
    }
    if (!m.vbuf)
        m.vbuf = make_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, static_cast<Uint32>(verts.size() * sizeof(vertex)));
    if (m.bbuf)
    {
        SDL_ReleaseGPUBuffer(g.device, m.bbuf);
        m.bbuf = nullptr;
    }
    if (m.tbuf)
    {
        SDL_ReleaseGPUBuffer(g.device, m.tbuf);
        m.tbuf = nullptr;
    }
    if (!trees.empty())
        m.tbuf = make_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, static_cast<Uint32>(trees.size() * sizeof(tree)));
    m.n_building_vertices = 0;
    if (!bverts.empty())
        m.bbuf = make_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, static_cast<Uint32>(bverts.size() * sizeof(vertex)));
    if (!m.vbuf)
        return fail("chunk mesh");
    upload_item items[3] = {
        { m.vbuf, verts.data(), static_cast<Uint32>(verts.size() * sizeof(vertex)) },
        { m.bbuf, bverts.data(), m.bbuf ? static_cast<Uint32>(bverts.size() * sizeof(vertex)) : 0u },
        { m.tbuf, trees.data(), m.tbuf ? static_cast<Uint32>(trees.size() * sizeof(tree)) : 0u } };
    if (!upload(items, 3))
        return false;
    if (m.bbuf)
        m.n_building_vertices = static_cast<Uint32>(bverts.size());
    return true;
}

// The backdrop: the far page as a coarse mesh around the view, without the bumps, a little
// below the chunks. Where the stencil runs it draws only where no chunk did.
void build_far(const chunk& far, float cx, float cy, float half)
{
    const float fx0 = cx - half, fy0 = std::max(far.y0, cy - half);
    const float fy1 = std::min(far.y1, cy + half);
    if (fy1 <= fy0)
    {
        g.far_n_index = 0;
        return;
    }
    const float dx = 2.0f * half / k_far, dy = (fy1 - fy0) / k_far;
    const int nf = k_far + 1;
    std::vector<float> fh(static_cast<std::size_t>(nf + 2) * (nf + 2)), fc(fh.size());
    over_rows(nf + 2, [&](int row) {
        const int y = row - 1;
        for (int x = -1; x <= nf; ++x)
            fh[static_cast<std::size_t>(y + 1) * (nf + 2) + (x + 1)] = height_at(fx0 + x * dx, fy0 + y * dy, false,
                &fc[static_cast<std::size_t>(y + 1) * (nf + 2) + (x + 1)]);
    });
    auto F = [&](int x, int y) { return fh[static_cast<std::size_t>(y + 1) * (nf + 2) + (x + 1)]; };
    std::vector<vertex> verts;
    verts.reserve(static_cast<std::size_t>(nf) * nf);
    for (int y = 0; y < nf; ++y)
        for (int x = 0; x < nf; ++x)
        {
            vertex v{};
            const float px = fx0 + x * dx, py = fy0 + y * dy;
            v.x = px;
            v.z = py;
            v.y = F(x, y) - (g.stencil ? 0.0f : 0.15f);
            v.r = coast_byte(fc[static_cast<std::size_t>(y + 1) * (nf + 2) + (x + 1)]);
            sea_bytes(v, fc[static_cast<std::size_t>(y + 1) * (nf + 2) + (x + 1)]);
            v.u = (px - far.x0) / (far.x1 - far.x0);
            v.v = (py - far.y0) / (far.y1 - far.y0);
            const float gx = (F(x + 1, y) - F(x - 1, y)) / (2.0f * dx);
            const float gz = (F(x, y + 1) - F(x, y - 1)) / (2.0f * dy);
            const float len = std::sqrt(gx * gx + 1.0f + gz * gz);
            v.nx = -gx / len; v.ny = 1.0f / len; v.nz = -gz / len;
            verts.push_back(v);
        }
    std::vector<Uint32> idx;
    idx.reserve(static_cast<std::size_t>(k_far) * k_far * 6);
    for (int y = 0; y < k_far; ++y)
        for (int x = 0; x < k_far; ++x)
        {
            const Uint32 a = static_cast<Uint32>(y * nf + x), b = a + 1, c = a + nf, d = c + 1;
            idx.insert(idx.end(), { a, c, b, b, c, d });
        }
    if (!g.far_vbuf)
        g.far_vbuf = make_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, static_cast<Uint32>(verts.size() * sizeof(vertex)));
    if (!g.far_ibuf)
        g.far_ibuf = make_buffer(SDL_GPU_BUFFERUSAGE_INDEX, static_cast<Uint32>(idx.size() * sizeof(Uint32)));
    const upload_item items[2] = {
        { g.far_vbuf, verts.data(), static_cast<Uint32>(verts.size() * sizeof(vertex)) },
        { g.far_ibuf, idx.data(), static_cast<Uint32>(idx.size() * sizeof(Uint32)) } };
    g.far_n_index = (g.far_vbuf && g.far_ibuf && upload(items, 2)) ? static_cast<Uint32>(idx.size()) : 0u;
}

// ---- The camera (BL-1669) ---------------------------------------------------------

void set_camera(const view& v)
{
    camera& c = g.cam;
    c.v = v;
    c.ox = v.cx;
    c.oy = v.cy;
    // The tilt follows zoom (RENDERING.md § The camera): straight down at the 12 px rung and
    // wider, rising on a log scale to the setting at the 96 px rung. No turn.
    const float k = std::clamp(std::log2(std::max(v.draw_r, 1.0f) / 12.0f) / 3.0f, 0.0f, 1.0f);
    const float tilt = g.s.tilt_deg * k * k * (3.0f - 2.0f * k) * k_d2r;
    c.tan_half = std::tan(0.5f * g.s.fov_deg * k_d2r);
    c.aspect = std::max(0.1f, v.w / std::max(1.0f, v.h));
    // The distance at which the view's height fills the frame looking straight down, so the
    // zoom is the canvas's.
    c.dist = std::max(0.5f, v.view_h / (2.0f * c.tan_half));
    c.tx = 0.0f;
    c.tz = 0.0f;
    c.ty = height_at(v.cx, v.cy, false);
    c.ex = c.tx;
    c.ey = c.ty + c.dist * std::cos(tilt);
    c.ez = c.tz + c.dist * std::sin(tilt);
    float fx = c.tx - c.ex, fy = c.ty - c.ey, fz = c.tz - c.ez;
    const float fl = std::sqrt(fx * fx + fy * fy + fz * fz);
    fx /= fl; fy /= fl; fz /= fl;
    // Up: world up, or north when looking straight down.
    float ux = 0, uy = 1, uz = 0;
    if (std::fabs(fy) > 0.999f) { ux = 0; uy = 0; uz = -1; }
    float sx = fy * uz - fz * uy, sy = fz * ux - fx * uz, sz = fx * uy - fy * ux;
    const float sl = std::sqrt(sx * sx + sy * sy + sz * sz);
    sx /= sl; sy /= sl; sz /= sl;
    const float vx = sy * fz - sz * fy, vy = sz * fx - sx * fz, vz = sx * fy - sy * fx;
    c.fx = fx; c.fy = fy; c.fz = fz;
    c.sx = sx; c.sy = sy; c.sz = sz;
    c.ux = vx; c.uy = vy; c.uz = vz;
    mat4 vw{};
    vw.m[0] = sx;  vw.m[4] = sy;  vw.m[8]  = sz;  vw.m[12] = -(sx * c.ex + sy * c.ey + sz * c.ez);
    vw.m[1] = vx;  vw.m[5] = vy;  vw.m[9]  = vz;  vw.m[13] = -(vx * c.ex + vy * c.ey + vz * c.ez);
    vw.m[2] = -fx; vw.m[6] = -fy; vw.m[10] = -fz; vw.m[14] = (fx * c.ex + fy * c.ey + fz * c.ez);
    vw.m[15] = 1.0f;
    c.near_z = std::max(0.05f, c.dist * 0.02f);
    c.far_z = c.dist * 12.0f + 60.0f;
    const float f = 1.0f / c.tan_half;
    mat4 pr{};
    pr.m[0] = f / c.aspect;
    pr.m[5] = f;
    pr.m[10] = c.far_z / (c.near_z - c.far_z);
    pr.m[11] = -1.0f;
    pr.m[14] = c.near_z * c.far_z / (c.near_z - c.far_z);
    c.mvp = mul(pr, vw);
    c.ok = true;
}

// The view ray through a screen point (logical px): origin the eye, world axes.
void ray_of(float sx, float sy, float& dx, float& dy, float& dz)
{
    const camera& c = g.cam;
    const float nx = ((sx - c.v.x) / c.v.w) * 2.0f - 1.0f;
    const float ny = 1.0f - ((sy - c.v.y) / c.v.h) * 2.0f;
    dx = c.fx + (nx * c.tan_half * c.aspect) * c.sx + (ny * c.tan_half) * c.ux;
    dy = c.fy + (nx * c.tan_half * c.aspect) * c.sy + (ny * c.tan_half) * c.uy;
    dz = c.fz + (nx * c.tan_half * c.aspect) * c.sz + (ny * c.tan_half) * c.uz;
    const float l = std::sqrt(dx * dx + dy * dy + dz * dz);
    dx /= l; dy /= l; dz /= l;
}

// Where the ray through a screen point meets the plane y = h (world), canonical. False when
// it never does.
bool ray_plane(float sx, float sy, float h, float& cx, float& cy)
{
    const camera& c = g.cam;
    float dx, dy, dz;
    ray_of(sx, sy, dx, dy, dz);
    if (dy > -1e-4f)
        return false;
    const float t = (h - c.ey) / dy;
    cx = c.ex + dx * t + c.ox;
    cy = c.ez + dz * t + c.oy;
    return true;
}

} // namespace

void set_tiles(const std::uint32_t* tiles, int gw, int gh, float sea, std::shared_ptr<const ui::ground::bake_source> src)
{
    if (!tiles || gw <= 0 || gh <= 0)
        return;
    const std::size_t n = static_cast<std::size_t>(gw) * gh;
    g.gw = gw;
    g.gh = gh;
    g.tiles.assign(tiles, tiles + n);
    const std::uint64_t was = g.tiles_hash;
    g.sea = sea;
    if (src && (src->gw != gw || src->gh != gh || src->form.size() != n))
        src = nullptr;
    if (src != g.forms_src)
    {
        // Its roads are not in this: a chunk near a changed road finds it by its own hash.
        g.forms_hash = 0;
        if (src)
            for (const std::vector<std::uint8_t>* v : { &src->form, &src->form_n, &src->form_look, &src->seat_n, &src->seat_look,
                                                        &src->form_links, &src->river_in, &src->river_out })
                g.forms_hash = fnv(g.forms_hash + 1469598103934665603ull, v->data(), v->size());
        g.forms_src = std::move(src);
        ++g.height_age;
        g.level.clear();
    }
    g.tiles_hash = fnv(fnv(1469598103934665603ull, g.tiles.data(), n * sizeof(std::uint32_t)), &sea, sizeof sea);
    g.tiles_hash = fnv(g.tiles_hash, &g.forms_hash, sizeof g.forms_hash);
    if (g.tiles_hash != was || g.stand_h.size() != n)
    {
        lay_shores();
        g.level.clear();
    }
    if (g.level.size() != n)
        g.level.assign(n, 2.0f * k_no_level);
}

bool begin_frame(SDL_Renderer* renderer, const view& v)
{
    g.active = false;
    g.rendered = false;
    if (!renderer)
        return false;
    if (!g.tried)
        g.ok = init(renderer);
    if (!g.ok)
        return false;
    if (const std::uint64_t key = height_key(); key != g.height_age_key)
    {
        g.height_age_key = key;
        ++g.height_age;
        g.level.assign(g.tiles.size(), 2.0f * k_no_level);
    }
    set_camera(v);
    if (!ensure_target(static_cast<int>(std::lround(v.w * v.fb)), static_cast<int>(std::lround(v.h * v.fb))))
        return false;
    g.active = true;
    ++g.frame_no;
    return true;
}

bool active() { return g.active; }
void set_unbudgeted(bool on) { g.unbudgeted = on; }

namespace {

// The height at a point the overlays ask for, kept: borders, roads and labels ask for the
// same thousands of points every frame. Main thread only.
float height_kept(float cx, float cy)
{
    struct kept { float x, y, h; std::uint32_t at; };
    static std::vector<kept> all(std::size_t{1} << 17, kept{ 0.0f, 0.0f, 0.0f, 0u });
    std::uint32_t a, b;
    std::memcpy(&a, &cx, 4);
    std::memcpy(&b, &cy, 4);
    std::uint32_t h = a * 2654435761u ^ (b * 2246822519u + 0x9E3779B9u);
    h ^= h >> 15;
    kept& k = all[h & (all.size() - 1)];
    if (k.at != g.height_age || k.x != cx || k.y != cy)
        k = { cx, cy, height_at(cx, cy), g.height_age };
    return k.h;
}

// The height read between kept points a fifth of a unit apart: what a march along a line of
// sight needs at most of its steps.
float height_rough(float cx, float cy)
{
    constexpr float gap = 0.2f;
    const float fx = cx / gap, fy = cy / gap, x0 = std::floor(fx), y0 = std::floor(fy);
    const float tx = fx - x0, ty = fy - y0;
    const float a = height_kept(x0 * gap, y0 * gap), b = height_kept((x0 + 1.0f) * gap, y0 * gap);
    const float c = height_kept(x0 * gap, (y0 + 1.0f) * gap), d = height_kept((x0 + 1.0f) * gap, (y0 + 1.0f) * gap);
    return (a + (b - a) * tx) * (1.0f - ty) + (c + (d - c) * tx) * ty;
}

} // namespace

bool project(float cx, float cy, float& sx, float& sy)
{
    const camera& c = g.cam;
    if (!c.ok)
        return false;
    const float x = cx - c.ox, z = cy - c.oy, y = height_kept(cx, cy);
    const float* m = c.mvp.m;
    const float px = m[0] * x + m[4] * y + m[8] * z + m[12];
    const float py = m[1] * x + m[5] * y + m[9] * z + m[13];
    const float pw = m[3] * x + m[7] * y + m[11] * z + m[15];
    if (pw <= 1e-4f)
        return false;
    sx = c.v.x + (px / pw * 0.5f + 0.5f) * c.v.w;
    sy = c.v.y + (0.5f - py / pw * 0.5f) * c.v.h;
    return true;
}

bool in_sight(float cx, float cy)
{
    const camera& c = g.cam;
    if (!c.ok)
        return true;
    const float x = cx - c.ox, z = cy - c.oy, y = height_kept(cx, cy) + 0.03f;
    float dx = c.ex - x, dy = c.ey - y, dz = c.ez - z;
    const float l = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (l < 1e-4f)
        return true;
    dx /= l; dy /= l; dz /= l;
    // Out to where the ray clears the highest ground.
    const float top = max_height();
    const float reach = dy > 1e-4f ? std::min(l, (top - y) / dy) : l;
    constexpr int k_steps = 24;
    for (int i = 1; i <= k_steps; ++i)
    {
        const float t = reach * static_cast<float>(i) / k_steps;
        const float px = x + dx * t, py = y + dy * t, pz = z + dz * t;
        if (height_rough(px + c.ox, pz + c.oy) > py + 0.03f)
            return false;
    }
    return true;
}

bool pick(float sx, float sy, float& cx, float& cy)
{
    const camera& c = g.cam;
    if (!c.ok)
        return false;
    float dx, dy, dz;
    ray_of(sx, sy, dx, dy, dz);
    if (dy > -1e-4f)
        return false;
    // From where the ray drops below the highest ground to where it drops below the lowest.
    const float top = max_height(), bot = min_height();
    const float t0 = std::max(0.0f, (top - c.ey) / dy);
    const float t1 = (bot - c.ey) / dy;
    const float step = std::max(0.01f, (t1 - t0) / 160.0f);
    float prev_t = t0, prev_d = 0.0f;
    bool have_prev = false;
    for (float t = t0; t <= t1 + step; t += step)
    {
        const float px = c.ex + dx * t, py = c.ey + dy * t, pz = c.ez + dz * t;
        const float rough = py - height_rough(px + c.ox, pz + c.oy);
        const float d = rough > 0.2f ? rough : py - height_at(px + c.ox, pz + c.oy);
        if (d <= 0.0f)
        {
            float lo = have_prev ? prev_t : t, hi = t;
            for (int i = 0; i < 12 && have_prev; ++i)
            {
                const float mid = 0.5f * (lo + hi);
                const float qx = c.ex + dx * mid, qy = c.ey + dy * mid, qz = c.ez + dz * mid;
                if (qy - height_at(qx + c.ox, qz + c.oy) > 0.0f) lo = mid; else hi = mid;
            }
            cx = c.ex + dx * hi + c.ox;
            cy = c.ez + dz * hi + c.oy;
            return true;
        }
        prev_t = t;
        prev_d = d;
        have_prev = true;
    }
    (void)prev_d;
    return ray_plane(sx, sy, 0.0f, cx, cy);
}

void footprint(float& x0, float& y0, float& x1, float& y1)
{
    const camera& c = g.cam;
    const view& v = c.v;
    x0 = y0 = 1e30f;
    x1 = y1 = -1e30f;
    const float lo = min_height(), hi = max_height();
    // The corners and edge midpoints, met with the lowest and the highest ground: whatever
    // the terrain, what is seen lies between.
    const float pts[8][2] = { { v.x, v.y }, { v.x + v.w * 0.5f, v.y }, { v.x + v.w, v.y },
                              { v.x + v.w, v.y + v.h * 0.5f }, { v.x + v.w, v.y + v.h },
                              { v.x + v.w * 0.5f, v.y + v.h }, { v.x, v.y + v.h }, { v.x, v.y + v.h * 0.5f } };
    const float reach = c.dist * 6.0f;
    for (const auto& p : pts)
        for (const float h : { lo, hi })
        {
            float cx, cy;
            if (!ray_plane(p[0], p[1], h, cx, cy))
            {
                // Above the horizon: as far as the frame reaches.
                float dx, dy, dz;
                ray_of(p[0], p[1], dx, dy, dz);
                const float l = std::max(1e-4f, std::sqrt(dx * dx + dz * dz));
                cx = c.ex + dx / l * reach + c.ox;
                cy = c.ez + dz / l * reach + c.oy;
            }
            const float ddx = cx - (c.ex + c.ox), ddy = cy - (c.ez + c.oy);
            const float d = std::sqrt(ddx * ddx + ddy * ddy);
            if (d > reach)
            {
                cx = c.ex + c.ox + ddx / d * reach;
                cy = c.ez + c.oy + ddy / d * reach;
            }
            x0 = std::min(x0, cx); x1 = std::max(x1, cx);
            y0 = std::min(y0, cy); y1 = std::max(y1, cy);
        }
}

float height(float cx, float cy) { return height_kept(cx, cy); }

SDL_Texture* frame() { return g.active ? g.shown : nullptr; }

SDL_Texture* drape_coords() { return g.active ? g.coord_shown : nullptr; }

int drape_generation() { return g.drape_gen; }

SDL_Texture* drape_target(int w, int h)
{
    if (!g.ok || !g.renderer)
        return nullptr;
    w = std::clamp(w, 16, 8192);
    h = std::clamp(h, 16, 8192);
    if (g.drape && g.drape_w >= w && g.drape_h >= h)
        return g.drape;
    if (g.drape)
        SDL_DestroyTexture(g.drape);
    const int nw = std::max(w, g.drape_w), nh = std::max(h, g.drape_h);
    g.drape = SDL_CreateTexture(g.renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, nw, nh);
    ++g.drape_gen;
    g.drape_w = g.drape ? nw : 0;
    g.drape_h = g.drape ? nh : 0;
    if (g.drape)
        SDL_SetTextureBlendMode(g.drape, SDL_BLENDMODE_NONE);
    return g.drape;
}

namespace {

SDL_GPUTexture* gpu_of(SDL_Texture* t)
{
    if (!t)
        return nullptr;
    return static_cast<SDL_GPUTexture*>(SDL_GetPointerProperty(
        SDL_GetTextureProperties(t), SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, nullptr));
}

// Keeps a mesh for every chunk in view (building within the frame's budget, nearest the
// view first), releases what has gone unused.
void update_meshes(const inputs& in)
{
    const Uint64 t0 = SDL_GetPerformanceCounter();
    const double freq = static_cast<double>(SDL_GetPerformanceFrequency());
    const std::uint64_t hk = height_key();
    const float period = k_s3 * static_cast<float>(std::max(1, g.gw));
    const camera& c = g.cam;
    struct want { int i; float d; };
    std::vector<want> todo;
    g.built_this_frame = 0;
    if (g.solids_src != in.src)
    {
        g.solids.clear();
        g.solids_src = in.src;
    }
    for (chunk_mesh& m : g.meshes)
        m.tex = nullptr;
    for (int i = 0; i < in.n_chunks; ++i)
    {
        const chunk& ch = in.chunks[i];
        if (!ch.tex || ch.x1 <= ch.x0 || ch.y1 <= ch.y0)
            continue;
        chunk_mesh* m = nullptr;
        for (chunk_mesh& q : g.meshes)
            if (q.x0 == ch.x0 && q.y0 == ch.y0 && q.x1 == ch.x1 && q.y1 == ch.y1)
            { m = &q; break; }
        if (!m)
        {
            g.meshes.push_back(chunk_mesh{});
            m = &g.meshes.back();
            m->x0 = ch.x0; m->y0 = ch.y0; m->x1 = ch.x1; m->y1 = ch.y1;
        }
        m->tex = ch.tex;
        m->last_used = g.frame_no;
        // The wrap copy nearest the view.
        const float mid = 0.5f * (ch.x0 + ch.x1);
        m->dx = period * std::round((c.ox - mid) / period);
        const void* sp = in.src.get();
        if (m->src_seen != sp)
        {
            m->src_seen = sp;
            m->want_inst = (m->x1 - m->x0 <= k_building_max_chunk)
                ? installations_hash(in.src.get(), m->x0, m->y0, m->x1, m->y1) : 0u;
        }
        if (!m->built || m->built_key != hk || m->built_inst != m->want_inst)
        {
            const float ddx = mid + m->dx - c.ox, ddy = 0.5f * (ch.y0 + ch.y1) - c.oy;
            // A chunk with nothing to show yet goes first; a stale one keeps drawing.
            todo.push_back({ static_cast<int>(&*m - g.meshes.data()),
                             (m->built ? 1e6f : 0.0f) + ddx * ddx + ddy * ddy });
        }
    }
    std::sort(todo.begin(), todo.end(), [](const want& a, const want& b) { return a.d < b.d; });
    for (const want& w : todo)
    {
        const double used_us = static_cast<double>(SDL_GetPerformanceCounter() - t0) * 1e6 / freq;
        if (!g.unbudgeted && g.built_this_frame > 0 && used_us > k_mesh_budget_us)
            break;
        chunk_mesh& m = g.meshes[static_cast<std::size_t>(w.i)];
        if (build_chunk(m, in.src.get()))
        {
            m.built = true;
            m.built_key = hk;
            m.built_inst = m.want_inst;
        }
        ++g.built_this_frame;
    }
    g.pending = 0;
    for (const chunk_mesh& m : g.meshes)
        if (m.tex && (!m.built || m.built_key != hk || m.built_inst != m.want_inst))
            ++g.pending;
    // Release what has gone unused.
    for (std::size_t i = 0; i < g.meshes.size();)
    {
        chunk_mesh& m = g.meshes[i];
        if (g.frame_no - m.last_used > k_mesh_keep_frames)
        {
            if (m.vbuf) SDL_ReleaseGPUBuffer(g.device, m.vbuf);
            if (m.bbuf) SDL_ReleaseGPUBuffer(g.device, m.bbuf);
            if (m.tbuf) SDL_ReleaseGPUBuffer(g.device, m.tbuf);
            m = g.meshes.back();
            g.meshes.pop_back();
            continue;
        }
        ++i;
    }
    // The backdrop, around the view in half-view steps.
    if (in.far.tex && in.far.x1 > in.far.x0 && in.far.y1 > in.far.y0)
    {
        const float half = std::max(40.0f, c.dist * 6.0f);
        const float step = std::max(4.0f, c.v.view_h * 0.5f);
        const float qx = step * std::floor(c.ox / step), qy = step * std::floor(c.oy / step);
        std::uint64_t fk = fnv(hk, &qx, sizeof qx);
        fk = fnv(fk, &qy, sizeof qy);
        fk = fnv(fk, &half, sizeof half);
        fk = fnv(fk, &in.far, sizeof(chunk));
        if (fk != g.far_key)
        {
            g.far_key = fk;
            build_far(in.far, qx, qy, half);
        }
        g.far_tex = in.far.tex;
    }
    else
        g.far_tex = nullptr;
    g.build_ms = static_cast<double>(SDL_GetPerformanceCounter() - t0) * 1000.0 / freq;
}

} // namespace

void render(const inputs& in)
{
    if (!g.active)
        return;
    update_meshes(in);
    const Uint64 t0 = SDL_GetPerformanceCounter();
    const camera& c = g.cam;

    // The sun: the bake's light turned and raised by the sliders.
    const float az0 = std::atan2(k_bake_light[2], k_bake_light[0]);
    const float az = az0 + g.s.sun_turn * k_d2r, el = g.s.sun_deg * k_d2r;
    const float lx = std::cos(el) * std::cos(az), ly = std::sin(el), lz = std::cos(el) * std::sin(az);
    // An orthographic box from the sun over the ground in view.
    float fx0, fy0, fx1, fy1;
    footprint(fx0, fy0, fx1, fy1);
    const float half = std::clamp(std::max({ std::fabs(fx0 - c.ox), std::fabs(fx1 - c.ox),
                                             std::fabs(fy0 - c.oy), std::fabs(fy1 - c.oy) }) + 1.0f, 2.0f, 400.0f);
    const float reach = half + g.s.height * 2.0f + 10.0f;
    const float sx_ = c.tx + lx * reach, sy_ = c.ty + ly * reach, sz_ = c.tz + lz * reach;
    float bfx = -lx, bfy = -ly, bfz = -lz;
    float bux = 0, buy = 1, buz = 0;
    if (std::fabs(bfy) > 0.999f) { bux = 0; buy = 0; buz = -1; }
    float bsx = bfy * buz - bfz * buy, bsy = bfz * bux - bfx * buz, bsz = bfx * buy - bfy * bux;
    const float bsl = std::sqrt(bsx * bsx + bsy * bsy + bsz * bsz);
    bsx /= bsl; bsy /= bsl; bsz /= bsl;
    const float bvx = bsy * bfz - bsz * bfy, bvy = bsz * bfx - bsx * bfz, bvz = bsx * bfy - bsy * bfx;
    mat4 sview{};
    sview.m[0] = bsx;  sview.m[4] = bsy;  sview.m[8]  = bsz;  sview.m[12] = -(bsx * sx_ + bsy * sy_ + bsz * sz_);
    sview.m[1] = bvx;  sview.m[5] = bvy;  sview.m[9]  = bvz;  sview.m[13] = -(bvx * sx_ + bvy * sy_ + bvz * sz_);
    sview.m[2] = -bfx; sview.m[6] = -bfy; sview.m[10] = -bfz; sview.m[14] = (bfx * sx_ + bfy * sy_ + bfz * sz_);
    sview.m[15] = 1.0f;
    const float snear = 0.0f, sfar = reach * 2.0f;
    mat4 sproj{};
    sproj.m[0] = 1.0f / half;
    sproj.m[5] = 1.0f / half;
    sproj.m[10] = 1.0f / (snear - sfar);
    sproj.m[14] = snear / (snear - sfar);
    sproj.m[15] = 1.0f;
    const mat4 sun = mul(sproj, sview);

    // The renderer's pending work (chunk uploads, the tables, the drape) goes first, so the
    // mesh samples it.
    SDL_FlushRenderer(g.renderer);
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(g.device);
    if (!cmd)
    {
        fail("command buffer");
        return;
    }
    const float bl = std::sqrt(k_bake_light[0] * k_bake_light[0] + k_bake_light[1] * k_bake_light[1]
                               + k_bake_light[2] * k_bake_light[2]);
    const detail& d = in.det;
    // The drape is composited after this pass, in SDL's queue (drape.frag.hlsl); this pass
    // only needs its placement, so it writes each pixel's drape coordinate.
    const bool has_drape = in.drape_ax != 0.0f && in.drape_ay != 0.0f;
    // The atmosphere and the contact shade belong to the close, tilted view: none at the
    // flat map's rungs, whole from the 48 px rung in.
    const float ck = std::clamp((c.v.draw_r - 16.0f) / 32.0f, 0.0f, 1.0f);
    const float close = ck * ck * (3.0f - 2.0f * ck);
    struct
    {
        float light[4], sky[4], eye[4], shade[4], org[4], det[4], detr[4], ink[4];
        float bump[4], famk[4], wind[4], anim[4], drape[4], misc[4];
        float fwd[4], atm[4], water[4];
    } fsu = {
        { lx, ly, lz, in.lift_gamma },
        { k_sky[0], k_sky[1], k_sky[2], std::max(4.0f, c.dist) },
        { c.ex, c.ey, c.ez, k_bake_light[1] / bl },
        { g.s.shadow, 0.0015f, 1.0f / k_shadow_n, 0.0f },
        { c.ox, c.oy, d.time, 1.0f / std::max(0.25f, c.v.fb) },
        { d.coarse ? d.strength : 0.0f, d.period, d.fine ? d.fine_strength : 0.0f, d.fine_period },
        { d.r_none, d.r_full, d.map ? d.map_r_none : 0.0f, d.map_r_full },
        { d.coast_px, d.river_px, d.edge_band, d.tone_swing },
        { d.bump[0], d.bump[1], d.bump[2], d.bump[3] },
        { d.famk[0], d.famk[1], d.famk[2], d.famk[3] },
        { d.wind[0], d.wind[1], d.wind[2], d.wind[3] },
        { d.mountain_mul, d.gust, d.flutter, d.creep },
        { in.drape_ax, in.drape_ay, in.drape_bx, in.drape_by },
        { has_drape ? 1.0f : 0.0f, d.fine_bump_share, g.s.bump_light, d.tiles ? 1.0f : 0.0f },
        { c.fx, c.fy, c.fz, g.s.sky },
        { g.s.haze * close, d.rolling ? g.s.clouds * close : 0.0f, std::max(0.1f, g.s.height), 0.0f },
        { d.rolling ? g.s.waves * close : 0.0f, d.rolling ? g.s.surf * close : 0.0f, d.rolling ? g.s.rock * close : 0.0f, 0.0f } };

    struct { float mvp[16]; float sun[16]; float off[4]; float rect[4]; float stand[4]; } vsu{};
    std::memcpy(vsu.sun, sun.m, sizeof sun.m);
    // A wood stands whole at the 96 px rung; further out fewer trees stand, each wider.
    const float stand = std::clamp(std::pow(c.v.draw_r / 96.0f, 1.3f), 0.10f, 1.0f);
    vsu.stand[0] = stand;
    vsu.stand[1] = std::pow(stand, -0.38f);
    std::size_t n_trees = 0;
    // The trees of every chunk in view, in pass @p pass; the caller has pushed its uniforms.
    const auto draw_trees = [&](SDL_GPURenderPass* pass, SDL_GPUGraphicsPipeline* pipe,
                                const SDL_GPUTextureSamplerBinding* frag, bool counted) {
        bool bound = false;
        for (const chunk_mesh& m : g.meshes)
        {
            if (!m.tex || !m.tbuf || !m.built || m.n_trees[0] + m.n_trees[1] + m.n_trees[2] == 0)
                continue;
            SDL_GPUTexture* const gt = gpu_of(m.tex);
            if (!gt)
                continue;
            if (!bound)
            {
                SDL_BindGPUGraphicsPipeline(pass, pipe);
                if (g.stencil && pipe != g.pipe_shadow_tree)
                    SDL_SetGPUStencilReference(pass, 1);
                if (frag)
                    SDL_BindGPUFragmentSamplers(pass, 0, frag, 8);
                const SDL_GPUBufferBinding ib{ g.crown_ibuf, 0 };
                SDL_BindGPUIndexBuffer(pass, &ib, SDL_GPU_INDEXELEMENTSIZE_32BIT);
                bound = true;
            }
            const SDL_GPUTextureSamplerBinding marks{ gt, g.s_near };
            SDL_BindGPUVertexSamplers(pass, 0, &marks, 1);
            vsu.off[0] = m.dx - c.ox; vsu.off[1] = 0.0f; vsu.off[2] = -c.oy; vsu.off[3] = 0.0f;
            vsu.rect[0] = m.x0; vsu.rect[1] = m.y0;
            vsu.rect[2] = 1.0f / (m.x1 - m.x0); vsu.rect[3] = 1.0f / (m.y1 - m.y0);
            SDL_PushGPUVertexUniformData(cmd, 0, &vsu, sizeof vsu);
            Uint32 first = 0;
            for (int k = 0; k < 3; ++k)
            {
                // The lists run in rank order, ranks evenly spread; the shader trims the rest.
                const float held = share_held(m.x1 - m.x0);
                const Uint32 n = std::min(m.n_trees[k], static_cast<Uint32>(m.n_trees[k] * std::min(1.0f, stand * 1.2f / held)) + 8u);
                if (n > 0)
                {
                    const SDL_GPUBufferBinding b2[2] = {
                        { g.crown_vbuf, 0 },
                        { m.tbuf, static_cast<Uint32>(first * sizeof(tree)) } };
                    SDL_BindGPUVertexBuffers(pass, 0, b2, 2);
                    SDL_DrawGPUIndexedPrimitives(pass, g.crown_n[k], n, k == 0 ? 0u : k == 1 ? g.crown_n[0] : g.crown_n[0] + g.crown_n[1], 0, 0);
                    if (counted)
                        n_trees += n;
                }
                first += m.n_trees[k];
            }
        }
    };

    // The shadow pass: depth from the sun - the chunks and their buildings.
    std::size_t n_tris = 0, n_btris = 0;
    if (g.s.shadow > 0.0f)
    {
        SDL_GPUDepthStencilTargetInfo sdt{};
        sdt.texture = g.shadow_map;
        sdt.clear_depth = 1.0f;
        sdt.load_op = SDL_GPU_LOADOP_CLEAR;
        sdt.store_op = SDL_GPU_STOREOP_STORE;
        sdt.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
        sdt.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
        SDL_GPURenderPass* sp = SDL_BeginGPURenderPass(cmd, nullptr, 0, &sdt);
        if (sp)
        {
            SDL_BindGPUGraphicsPipeline(sp, g.pipe_shadow);
            std::memcpy(vsu.mvp, sun.m, sizeof sun.m);
            for (const chunk_mesh& m : g.meshes)
            {
                if (!m.tex || !m.vbuf || !m.built)
                    continue;
                vsu.off[0] = m.dx - c.ox; vsu.off[1] = 0.0f; vsu.off[2] = -c.oy; vsu.off[3] = 0.0f;
                SDL_PushGPUVertexUniformData(cmd, 0, &vsu, sizeof vsu);
                const SDL_GPUBufferBinding vb{ m.vbuf, 0 };
                SDL_BindGPUVertexBuffers(sp, 0, &vb, 1);
                const SDL_GPUBufferBinding ib{ g.grid_ibuf, 0 };
                SDL_BindGPUIndexBuffer(sp, &ib, SDL_GPU_INDEXELEMENTSIZE_32BIT);
                SDL_DrawGPUIndexedPrimitives(sp, grid_n_index(m.grid), 1, grid_first_index(m.grid), 0, 0);
                if (m.bbuf && m.n_building_vertices)
                {
                    const SDL_GPUBufferBinding bb{ m.bbuf, 0 };
                    SDL_BindGPUVertexBuffers(sp, 0, &bb, 1);
                    SDL_DrawGPUPrimitives(sp, m.n_building_vertices, 1, 0, 0);
                }
            }
            draw_trees(sp, g.pipe_shadow_tree, nullptr, false);
            SDL_EndGPURenderPass(sp);
        }
    }

    std::memcpy(vsu.mvp, c.mvp.m, sizeof c.mvp.m);
    // Samplers: 0 the bake, 1 the shadow map, 2 the tile table, 3 coarse detail, 4 fine
    // detail, 5 the rolling ground, 6 the map table, 7 unused here (the drape shader reads
    // the drape). A missing table binds the shadow map in its place (the shader leaves it
    // unread).
    SDL_GPUTexture* t_tiles = gpu_of(d.tiles);
    SDL_GPUTexture* t_coarse = gpu_of(d.coarse);
    SDL_GPUTexture* t_fine = gpu_of(d.fine);
    SDL_GPUTexture* t_roll = gpu_of(d.rolling);
    SDL_GPUTexture* t_map = gpu_of(d.map);
    SDL_GPUTextureSamplerBinding sb[8] = {
        { nullptr, g.s_clamp }, { g.shadow_map, g.s_near },
        { t_tiles ? t_tiles : g.shadow_map, g.s_near },
        { t_coarse ? t_coarse : g.shadow_map, g.s_wrap },
        { t_fine ? t_fine : g.shadow_map, g.s_wrap },
        { t_roll ? t_roll : g.shadow_map, g.s_wrap },
        { t_map ? t_map : g.shadow_map, g.s_near },
        { g.shadow_map, g.s_clamp } };
    if (!t_coarse || !t_fine || !t_roll) fsu.det[0] = fsu.det[2] = 0.0f;
    if (!t_roll) fsu.atm[1] = fsu.water[0] = fsu.water[1] = fsu.water[2] = 0.0f;
    if (!t_map) fsu.detr[2] = 0.0f;
    if (!t_tiles) { fsu.misc[3] = 0.0f; fsu.det[0] = fsu.det[2] = 0.0f; fsu.detr[2] = 0.0f; }

    // The chunks, what stands on them, and the backdrop where no chunk drew: drawn by the
    // geometry pass and by the colour pass alike, so the two agree pixel for pixel.
    const auto draw_ground = [&](SDL_GPURenderPass* pass, SDL_GPUGraphicsPipeline* chunk_pipe,
                                 SDL_GPUGraphicsPipeline* back_pipe, bool textured) {
        fsu.shade[3] = 0.0f;
        SDL_PushGPUFragmentUniformData(cmd, 0, &fsu, sizeof fsu);
        SDL_BindGPUGraphicsPipeline(pass, chunk_pipe);
        if (g.stencil)
            SDL_SetGPUStencilReference(pass, 1);
        for (const chunk_mesh& m : g.meshes)
        {
            if (!m.tex || !m.vbuf || !m.built)
                continue;
            SDL_GPUTexture* gt = gpu_of(m.tex);
            if (!gt)
                continue;
            if (textured)
            {
                sb[0] = { gt, g.s_clamp };
                SDL_BindGPUFragmentSamplers(pass, 0, sb, 8);
            }
            vsu.off[0] = m.dx - c.ox; vsu.off[1] = 0.0f; vsu.off[2] = -c.oy; vsu.off[3] = 0.0f;
            SDL_PushGPUVertexUniformData(cmd, 0, &vsu, sizeof vsu);
            const SDL_GPUBufferBinding vb{ m.vbuf, 0 };
            SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
            const SDL_GPUBufferBinding ib{ g.grid_ibuf, 0 };
            SDL_BindGPUIndexBuffer(pass, &ib, SDL_GPU_INDEXELEMENTSIZE_32BIT);
            SDL_DrawGPUIndexedPrimitives(pass, grid_n_index(m.grid), 1, grid_first_index(m.grid), 0, 0);
            if (m.bbuf && m.n_building_vertices)
            {
                const SDL_GPUBufferBinding bb{ m.bbuf, 0 };
                SDL_BindGPUVertexBuffers(pass, 0, &bb, 1);
                SDL_DrawGPUPrimitives(pass, m.n_building_vertices, 1, 0, 0);
            }
            if (textured)
            {
                n_tris += grid_n_index(m.grid) / 3;
                n_btris += m.bbuf ? m.n_building_vertices / 3 : 0;
            }
        }
        draw_trees(pass, textured ? g.pipe_tree : g.pipe_pre_tree, textured ? sb : nullptr, textured);
        SDL_GPUTexture* const ft = g.far_n_index && g.far_tex ? gpu_of(g.far_tex) : nullptr;
        if (!ft)
            return;
        SDL_BindGPUGraphicsPipeline(pass, back_pipe);
        if (g.stencil)
            SDL_SetGPUStencilReference(pass, 1);
        if (textured)
        {
            sb[0] = { ft, g.s_far };
            SDL_BindGPUFragmentSamplers(pass, 0, sb, 8);
            n_tris += g.far_n_index / 3;
        }
        fsu.shade[3] = 1.0f; // the backdrop: no cast shadows reach it
        SDL_PushGPUFragmentUniformData(cmd, 0, &fsu, sizeof fsu);
        vsu.off[0] = -c.ox; vsu.off[1] = 0.0f; vsu.off[2] = -c.oy; vsu.off[3] = 0.0f;
        SDL_PushGPUVertexUniformData(cmd, 0, &vsu, sizeof vsu);
        const SDL_GPUBufferBinding vb{ g.far_vbuf, 0 };
        SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
        const SDL_GPUBufferBinding ib{ g.far_ibuf, 0 };
        SDL_BindGPUIndexBuffer(pass, &ib, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(pass, g.far_n_index, 1, 0, 0, 0);
    };
    SDL_GPUDepthStencilTargetInfo dt{};
    dt.clear_depth = 1.0f;
    dt.clear_stencil = 0;
    dt.load_op = SDL_GPU_LOADOP_CLEAR;
    dt.store_op = SDL_GPU_STOREOP_DONT_CARE;
    dt.stencil_load_op = SDL_GPU_LOADOP_CLEAR;
    dt.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;

    // The geometry pass, one sample a pixel: the drape coordinates and the distances, which
    // an average across an edge would spoil.
    {
        SDL_GPUColorTargetInfo ct[2]{};
        ct[0].texture = g.coord;
        ct[0].load_op = SDL_GPU_LOADOP_CLEAR;
        ct[0].store_op = SDL_GPU_STOREOP_STORE;
        ct[1].texture = g.dist;
        ct[1].clear_color = SDL_FColor{ k_open_sky, 0.0f, 0.0f, 0.0f };
        ct[1].load_op = SDL_GPU_LOADOP_CLEAR;
        ct[1].store_op = SDL_GPU_STOREOP_STORE;
        dt.texture = g.depth1;
        if (SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, ct, 2, &dt))
        {
            draw_ground(pass, g.pipe_pre_chunk, g.pipe_pre_back, false);
            SDL_EndGPURenderPass(pass);
        }
    }
    // The colour pass, several samples a pixel, resolved into `light`.
    {
        SDL_GPUColorTargetInfo ct{};
        ct.clear_color = SDL_FColor{ k_sky[0] * 0.5f, k_sky[1] * 0.5f, k_sky[2] * 0.5f, 1.0f };
        ct.load_op = SDL_GPU_LOADOP_CLEAR;
        ct.texture = g.light_ms ? g.light_ms : g.light;
        ct.resolve_texture = g.light_ms ? g.light : nullptr;
        ct.store_op = g.light_ms ? SDL_GPU_STOREOP_RESOLVE : SDL_GPU_STOREOP_STORE;
        dt.texture = g.depth;
        if (SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &ct, 1, &dt))
        {
            draw_ground(pass, g.pipe_chunk, g.pipe_back, true);
            SDL_EndGPURenderPass(pass);
        }
    }
    // The contact shade, then the finishing pass into the frame the canvas shows.
    {
        const struct { float view[4], ao[4]; } pu = {
            { c.tan_half * c.aspect, c.tan_half, static_cast<float>(g.target_w), static_cast<float>(g.target_h) },
            { k_contact_reach, g.s.contact * close, k_open_sky * 0.5f, 0.0f } };
        const auto full = [&](SDL_GPUTexture* target, SDL_GPUGraphicsPipeline* pipe,
                              const SDL_GPUTextureSamplerBinding* in_, Uint32 n) {
            SDL_GPUColorTargetInfo ct{};
            ct.texture = target;
            ct.load_op = SDL_GPU_LOADOP_DONT_CARE;
            ct.store_op = SDL_GPU_STOREOP_STORE;
            if (SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &ct, 1, nullptr))
            {
                SDL_BindGPUGraphicsPipeline(pass, pipe);
                SDL_BindGPUFragmentSamplers(pass, 0, in_, n);
                SDL_PushGPUFragmentUniformData(cmd, 0, &pu, sizeof pu);
                SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
                SDL_EndGPURenderPass(pass);
            }
        };
        const SDL_GPUTextureSamplerBinding shut_in[1] = { { g.dist, g.s_near } };
        full(g.shut, g.pipe_ao, shut_in, 1);
        const SDL_GPUTextureSamplerBinding post_in[3] = {
            { g.light, g.s_near }, { g.shut, g.s_near }, { g.dist, g.s_near } };
        full(g.colour, g.pipe_post, post_in, 3);
    }
    SDL_SubmitGPUCommandBuffer(cmd);
    g.n_triangles = n_tris;
    g.n_building_tris = n_btris;
    g.n_trees = n_trees;
    g.submit_ms = static_cast<double>(SDL_GetPerformanceCounter() - t0) * 1000.0
                / static_cast<double>(SDL_GetPerformanceFrequency());
    g.rendered = true;
}

void draw_panel()
{
    ImGui::SetNextWindowSize({ 460.0f, 400.0f }, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("3D ground"))
    {
        ImGui::End();
        return;
    }
    if (!g.ok)
    {
        ImGui::TextWrapped("The 3D ground cannot run: %s.", g.why.empty() ? "not started" : g.why.c_str());
        ImGui::End();
        return;
    }
    ImGui::SliderFloat("Tilt at the closest zoom", &g.s.tilt_deg, 0.0f, 75.0f, "%.0f");
    ImGui::SliderFloat("Field of view", &g.s.fov_deg, 15.0f, 70.0f, "%.0f");
    ImGui::SliderFloat("Height", &g.s.height, 0.0f, 16.0f, "%.1f");
    ImGui::SliderFloat("Level tiles", &g.s.level, 0.0f, 1.0f, "%.0f");
    ImGui::SliderFloat("Tile bumps", &g.s.tile_bumps, 0.0f, 0.6f, "%.2f");
    ImGui::SliderFloat("Landform relief", &g.s.landforms, 0.0f, 1.0f, "%.2f");
    ImGui::SliderFloat("Bumps", &g.s.bumps, 0.0f, 8.0f, "%.1f");
    ImGui::SliderFloat("Rolling", &g.s.rolling, 0.0f, 4.0f, "%.1f");
    ImGui::SliderFloat("Detail relief", &g.s.bump_light, 0.0f, 4.0f, "%.1f");
    ImGui::SliderFloat("Building height", &g.s.buildings, 0.2f, 3.0f, "%.1f");
    ImGui::SliderFloat("Trees", &g.s.trees, 0.0f, 3.0f, "%.2f");
    ImGui::SliderFloat("Sun height (deg)", &g.s.sun_deg, 3.0f, 85.0f, "%.0f");
    ImGui::SliderFloat("Sun turn (deg)", &g.s.sun_turn, -180.0f, 180.0f, "%.0f");
    ImGui::SliderFloat("Shadow", &g.s.shadow, 0.0f, 0.9f, "%.2f");
    ImGui::SliderFloat("Sky light", &g.s.sky, 0.0f, 2.0f, "%.2f");
    ImGui::SliderFloat("Contact shade", &g.s.contact, 0.0f, 1.5f, "%.2f");
    ImGui::SliderFloat("Haze", &g.s.haze, 0.0f, 0.9f, "%.2f");
    ImGui::SliderFloat("Cloud shade", &g.s.clouds, 0.0f, 0.6f, "%.2f");
    ImGui::SliderFloat("Water ripples", &g.s.waves, 0.0f, 4.0f, "%.2f");
    ImGui::SliderFloat("Surf", &g.s.surf, 0.0f, 2.0f, "%.2f");
    ImGui::SliderFloat("Cliff rock", &g.s.rock, 0.0f, 1.0f, "%.2f");
    ImGui::TextDisabled("The bake's own shading keeps its light at 40 deg from the north-west.");
    ImGui::Text("%d meshes (%d pending, %d built this frame)  ·  %zu ground + %zu building triangles  ·  %zu trees",
                static_cast<int>(g.meshes.size()), g.pending, g.built_this_frame, g.n_triangles, g.n_building_tris, g.n_trees);
    ImGui::Text("mesh work %.1f ms  ·  record + submit %.2f ms (CPU)  ·  stencil %s  ·  %s a pixel",
                g.build_ms, g.submit_ms, g.stencil ? "on" : "off",
                g.samples == SDL_GPU_SAMPLECOUNT_1 ? "1 sample" : "4 samples");
    static settings saved_s = g.s;
    if (std::memcmp(&saved_s, &g.s, sizeof(settings)) != 0)
    {
        saved_s = g.s;
        save_settings();
    }
    ImGui::End();
}

void shutdown()
{
    if (g.device)
    {
        if (g.shown)    SDL_DestroyTexture(g.shown);
        if (g.coord_shown) SDL_DestroyTexture(g.coord_shown);
        if (g.coord)    SDL_ReleaseGPUTexture(g.device, g.coord);
        if (g.drape)    SDL_DestroyTexture(g.drape);
        if (g.pipe_chunk) SDL_ReleaseGPUGraphicsPipeline(g.device, g.pipe_chunk);
        if (g.pipe_back)  SDL_ReleaseGPUGraphicsPipeline(g.device, g.pipe_back);
        for (SDL_GPUGraphicsPipeline* p : { g.pipe_shadow, g.pipe_pre_chunk, g.pipe_pre_back, g.pipe_ao, g.pipe_post,
                                              g.pipe_tree, g.pipe_pre_tree, g.pipe_shadow_tree })
            if (p) SDL_ReleaseGPUGraphicsPipeline(g.device, p);
        for (SDL_GPUSampler* s : { g.s_clamp, g.s_near, g.s_wrap, g.s_far })
            if (s) SDL_ReleaseGPUSampler(g.device, s);
        if (g.shadow_map) SDL_ReleaseGPUTexture(g.device, g.shadow_map);
        if (g.colour)   SDL_ReleaseGPUTexture(g.device, g.colour);
        for (SDL_GPUTexture* t : { g.depth, g.light_ms, g.light, g.depth1, g.dist, g.shut })
            if (t) SDL_ReleaseGPUTexture(g.device, t);
        if (g.crown_vbuf) SDL_ReleaseGPUBuffer(g.device, g.crown_vbuf);
        if (g.crown_ibuf) SDL_ReleaseGPUBuffer(g.device, g.crown_ibuf);
        if (g.grid_ibuf) SDL_ReleaseGPUBuffer(g.device, g.grid_ibuf);
        if (g.far_vbuf) SDL_ReleaseGPUBuffer(g.device, g.far_vbuf);
        if (g.far_ibuf) SDL_ReleaseGPUBuffer(g.device, g.far_ibuf);
        for (chunk_mesh& m : g.meshes)
        {
            if (m.vbuf) SDL_ReleaseGPUBuffer(g.device, m.vbuf);
            if (m.bbuf) SDL_ReleaseGPUBuffer(g.device, m.bbuf);
            if (m.tbuf) SDL_ReleaseGPUBuffer(g.device, m.tbuf);
        }
    }
    g = state{};
}

} // namespace gfx::slice
