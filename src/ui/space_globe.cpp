#include "space_globe.hpp"
#include "core/viewer.hpp" // BL-1899: the viewing nation (app-side)

#include "core/gpu_effects.hpp" // gfx::renderer: the renderer textures are made on
#include "terrain_palette.hpp"

#include "world/survey_system.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace ui {

namespace {

constexpr float k_pi = 3.14159265f;
constexpr int   k_map_w = 128;
constexpr int   k_map_h = 64;
constexpr int   k_max_tex = 256;
/// The globe's pole leans toward the eye by this much, whatever the plane's tilt, so a globe
/// always reads as a turning world rather than a disc spun about its pole.
constexpr float k_pole_lean = 22.0f * k_pi / 180.0f;

std::uint32_t hash32(std::uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

float hash01(std::uint32_t a, std::uint32_t b, std::uint32_t c)
{
    return static_cast<float>(hash32(a * 0x9E3779B1u ^ hash32(b * 0x85EBCA77u ^ hash32(c + 0x27d4eb2fu))) & 0xFFFFFF)
         / 16777215.0f;
}

/// Wrapping value noise on the map grid, period @p cells across.
float value_noise(std::uint32_t seed, float u, float v, int cells)
{
    const float x = u * static_cast<float>(cells), y = v * static_cast<float>(cells) * 0.5f;
    const int   x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    const float fx = x - static_cast<float>(x0), fy = y - static_cast<float>(y0);
    auto at = [&](int xi, int yi) {
        xi = ((xi % cells) + cells) % cells;
        return hash01(seed, static_cast<std::uint32_t>(xi), static_cast<std::uint32_t>(yi + 4096));
    };
    const float sx = fx * fx * (3 - 2 * fx), sy = fy * fy * (3 - 2 * fy);
    const float a = at(x0, y0) + (at(x0 + 1, y0) - at(x0, y0)) * sx;
    const float b = at(x0, y0 + 1) + (at(x0 + 1, y0 + 1) - at(x0, y0 + 1)) * sx;
    return a + (b - a) * sy;
}

struct rgb { float r, g, b; };

rgb type_colour(body_type t)
{
    switch (t)
    {
        case body_type::planet:    return { 80, 120, 180 };
        case body_type::moon:      return { 148, 145, 140 };
        case body_type::asteroid:  return { 140, 110, 80 };
        case body_type::station:   return { 80, 180, 160 };
        case body_type::star:      return { 255, 220, 80 };
        case body_type::gas_giant: return { 196, 160, 112 };
        case body_type::ice_giant: return { 120, 176, 200 };
        default:                   return { 200, 200, 200 };
    }
}

struct surface
{
    std::uint64_t key = 0;
    std::vector<rgb> px; // k_map_w x k_map_h, equirectangular, row 0 the north
    rgb mean { 128, 128, 128 };
};

struct globe_tex
{
    SDL_Texture*  tex  = nullptr;
    int           size = 0;
    int           used = 0; // ImGui frame it was last drawn in
    std::uint64_t key  = 0;
};

std::unordered_map<entity_id, surface>   g_surfaces;
// One texture per (body, drawn size): a body drawn on the primary rung and in the minimap
// inset in one frame must not overwrite the texture the other has queued.
std::unordered_map<std::uint64_t, globe_tex> g_textures;
SDL_Renderer*                            g_renderer = nullptr;
int                                      g_shaded   = 0;
std::vector<std::uint32_t>               g_pixels;

std::uint64_t mix64(std::uint64_t h, std::uint64_t v)
{
    h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
    return h;
}

/// The body's seeded own ground: its type's colour, mottled.
rgb seeded_ground(const body_component& b, entity_id id, float u, float v)
{
    const rgb   c = type_colour(b.type);
    const float n = 0.6f * value_noise(id, u, v, 8) + 0.4f * value_noise(id + 77u, u, v, 24);
    const float k = 0.72f + 0.5f * n;
    return { c.r * k, c.g * k, c.b * k };
}

rgb banded(const body_component& b, entity_id id, float u, float v)
{
    const rgb   c   = type_colour(b.type);
    const float lat = (0.5f - v) * k_pi;
    const bool  ice = b.type == body_type::ice_giant;
    float band = 0.0f;
    for (int i = 0; i < 4; ++i)
    {
        const float f  = 3.0f + 4.0f * hash01(id, 11u, static_cast<std::uint32_t>(i)) + static_cast<float>(i) * 2.5f;
        const float ph = 6.2831853f * hash01(id, 13u, static_cast<std::uint32_t>(i));
        band += std::sin(lat * f + ph + 0.25f * std::sin(u * 6.2831853f * 2.0f + lat * 3.0f)) / (1.0f + i);
    }
    band *= ice ? 0.35f : 0.6f;
    const float swirl = 0.08f * (value_noise(id + 5u, u, v, 16) - 0.5f);
    const float k = 0.92f + 0.22f * band + swirl;
    return { c.r * k, c.g * k * (1.0f + 0.04f * band), c.b * k * (1.0f - 0.05f * band) };
}

const surface& surface_of(const world& w, entity_id id, const body_component& b)
{
    const entity_id me = viewing_nation(w);
    const body_survey_knowledge* k = survey_knowledge_of(w, me, id);
    const bool home   = id == w.home_body;
    const bool gridded = !body_type_is_giant(b.type) && b.type != body_type::star && b.grid_width > 0
                         && b.grid_height > 0;
    std::uint64_t key = 1469598103934665603ull;
    key = mix64(key, reinterpret_cast<std::uintptr_t>(&w));
    key = mix64(key, w.tiles.size());
    key = mix64(key, static_cast<std::uint64_t>(b.type));
    key = mix64(key, static_cast<std::uint64_t>(b.grid_width) * 65536u + static_cast<std::uint64_t>(b.grid_height));
    key = mix64(key, home ? 0xFFFFFFFFull : (k ? static_cast<std::uint64_t>(k->regions_mapped) : 0ull));
    key = mix64(key, std::hash<std::string>{}(b.name));
    surface& s = g_surfaces[id];
    if (s.key == key && !s.px.empty())
        return s;
    s.key = key;
    s.px.assign(static_cast<std::size_t>(k_map_w) * k_map_h, rgb{ 0, 0, 0 });
    std::vector<int> count(s.px.size(), 0);

    // A gridded body: its mapped tiles' terrain colours, binned onto the map.
    if (gridded && (home || (k && k->regions_mapped > 0)))
    {
        for (const auto& [tid, t] : w.tiles)
        {
            if (t.body != id)
                continue;
            if (!home && !survey_tile_mapped(w, me, id, t.grid_x, t.grid_y))
                continue;
            const int mx = std::clamp(t.grid_x * k_map_w / b.grid_width, 0, k_map_w - 1);
            const int my = std::clamp(t.grid_y * k_map_h / b.grid_height, 0, k_map_h - 1);
            const palette::colour32 c = palette::tile_colour(t.substrate, t.cover, t.cover_density);
            rgb& p = s.px[static_cast<std::size_t>(my * k_map_w + mx)];
            p.r += static_cast<float>(palette::col_r(c));
            p.g += static_cast<float>(palette::col_g(c));
            p.b += static_cast<float>(palette::col_b(c));
            ++count[static_cast<std::size_t>(my * k_map_w + mx)];
        }
    }
    double mr = 0, mg = 0, mb = 0;
    for (int y = 0; y < k_map_h; ++y)
        for (int x = 0; x < k_map_w; ++x)
        {
            const std::size_t i = static_cast<std::size_t>(y * k_map_w + x);
            const float u = (static_cast<float>(x) + 0.5f) / k_map_w, v = (static_cast<float>(y) + 0.5f) / k_map_h;
            rgb& p = s.px[i];
            if (count[i] > 0)
            {
                const float n = static_cast<float>(count[i]);
                p = { p.r / n, p.g / n, p.b / n };
            }
            else if (body_type_is_giant(b.type))
                p = banded(b, id, u, v);
            else
                p = seeded_ground(b, id, u, v);
            mr += p.r; mg += p.g; mb += p.b;
        }
    const double n = static_cast<double>(s.px.size());
    s.mean = { static_cast<float>(mr / n), static_cast<float>(mg / n), static_cast<float>(mb / n) };
    return s;
}

std::uint8_t to8(float v) { return static_cast<std::uint8_t>(std::min(255.0f, std::max(0.0f, v) + 0.5f)); }

} // namespace

float body_prospected_share(const world& w, entity_id body)
{
    const auto it = w.bodies.find(body);
    if (it == w.bodies.end())
        return 0.0f;
    const body_component& b = it->second;
    if (body == w.home_body || b.type == body_type::star || body_type_is_giant(b.type) || b.grid_width <= 0)
        return 1.0f;
    const body_survey_knowledge* k = survey_knowledge_of(w, viewing_nation(w), body);
    int total = 0, done = 0;
    for (const province& pr : w.provinces.provinces)
    {
        if (pr.body != body)
            continue;
        ++total;
        if (k && std::binary_search(k->provinces.begin(), k->provinces.end(), pr.id))
            ++done;
    }
    return total > 0 ? static_cast<float>(done) / static_cast<float>(total) : 0.0f;
}

float body_prospect_brightness(const world& w, entity_id body)
{
    return k_globe_brightness_floor + (1.0f - k_globe_brightness_floor) * body_prospected_share(w, body);
}

ImU32 space_globe_mean_colour(const world& w, entity_id body)
{
    const auto it = w.bodies.find(body);
    if (it == w.bodies.end())
        return IM_COL32(200, 200, 200, 255);
    if (it->second.type == body_type::star)
        return IM_COL32(255, 220, 80, 255);
    const surface& s = surface_of(w, body, it->second);
    return IM_COL32(to8(s.mean.r), to8(s.mean.g), to8(s.mean.b), 255);
}

void draw_space_globe(ImDrawList* dl, const world& w, entity_id body, ImVec2 centre, float r, const globe_look& look)
{
    const auto it = w.bodies.find(body);
    if (it == w.bodies.end() || r <= 0.0f)
        return;
    const body_component& b = it->second;
    const bool star = b.type == body_type::star;
    const float bright = std::clamp(look.brightness, 0.0f, 1.0f);

    if (star)
    {
        // The star: emissive, a soft corona under the disc.
        for (int i = 4; i >= 1; --i)
            dl->AddCircleFilled(centre, r * (1.0f + 0.35f * static_cast<float>(i)),
                                IM_COL32(255, 210, 90, 14 + 6 * (4 - i)), 48);
    }

    SDL_Renderer* rr = gfx::renderer();
    if (rr != g_renderer)
    {
        space_globe_release();
        g_renderer = rr;
    }
    const float fb   = ImGui::GetIO().DisplayFramebufferScale.x > 0.0f ? ImGui::GetIO().DisplayFramebufferScale.x : 1.0f;
    const int   size = std::clamp(static_cast<int>(std::ceil(2.0f * r * fb)) + 2, 8, k_max_tex);

    // The light, in view space: the star's plane direction seen through the camera's tilt,
    // and a little from the viewer so a far side is never wholly black.
    float lx = look.light_x, lz = look.light_y;
    const float ll = std::sqrt(lx * lx + lz * lz);
    float L[3] = { 0.0f, 0.0f, 1.0f };
    if (ll > 1e-5f)
    {
        lx /= ll; lz /= ll;
        const float ct = std::cos(look.tilt), st = std::sin(look.tilt);
        L[0] = lx;
        L[1] = -lz * ct;
        L[2] = lz * st + 0.15f;
        const float n = std::sqrt(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]);
        L[0] /= n; L[1] /= n; L[2] /= n;
    }
    const double turns = look.days + static_cast<double>(hash01(body, 3u, 9u));
    const float  spin  = static_cast<float>(turns - std::floor(turns));

    std::uint64_t key = 1469598103934665603ull;
    key = mix64(key, static_cast<std::uint64_t>(size));
    key = mix64(key, static_cast<std::uint64_t>(spin * 720.0f));
    key = mix64(key, static_cast<std::uint64_t>(bright * 128.0f));
    key = mix64(key, static_cast<std::uint64_t>((L[0] + 2.0f) * 200.0f) * 4096u
                         + static_cast<std::uint64_t>((L[1] + 2.0f) * 200.0f) * 7u
                         + static_cast<std::uint64_t>((L[2] + 2.0f) * 200.0f));

    if (rr == nullptr)
    {
        // No renderer to hold a texture: the flat disc, at the same brightness.
        const ImU32 c = space_globe_mean_colour(w, body);
        const float k = star ? 1.0f : bright;
        dl->AddCircleFilled(centre, r, IM_COL32(static_cast<int>(((c >> 0) & 0xFF) * k),
                                                static_cast<int>(((c >> 8) & 0xFF) * k),
                                                static_cast<int>(((c >> 16) & 0xFF) * k), 255));
        return;
    }

    const surface* surf = star ? nullptr : &surface_of(w, body, b);
    std::uint64_t full_key = mix64(key, surf ? surf->key : 7ull);
    // Textures no draw has used for a while (a size the zoom has left behind) are released.
    const int frame = ImGui::GetFrameCount();
    for (auto it = g_textures.begin(); it != g_textures.end();)
    {
        if (frame - it->second.used > 120)
        {
            if (it->second.tex)
                SDL_DestroyTexture(it->second.tex);
            it = g_textures.erase(it);
        }
        else
            ++it;
    }
    globe_tex& gt = g_textures[(static_cast<std::uint64_t>(body) << 12) | static_cast<std::uint64_t>(size)];
    gt.used = frame;
    if (gt.tex == nullptr || gt.size != size)
    {
        if (gt.tex)
            SDL_DestroyTexture(gt.tex);
        gt.tex  = SDL_CreateTexture(rr, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, size, size);
        gt.size = size;
        gt.key  = 0;
        if (gt.tex)
        {
            SDL_SetTextureScaleMode(gt.tex, SDL_SCALEMODE_LINEAR);
            SDL_SetTextureBlendMode(gt.tex, SDL_BLENDMODE_BLEND);
        }
    }
    if (gt.tex == nullptr)
    {
        const ImU32 c = space_globe_mean_colour(w, body);
        dl->AddCircleFilled(centre, r, c);
        return;
    }
    if (gt.key != full_key)
    {
        gt.key = full_key;
        ++g_shaded;
        g_pixels.assign(static_cast<std::size_t>(size) * size, 0u);
        const float R  = static_cast<float>(size) * 0.5f - 1.0f;
        const float cx = static_cast<float>(size) * 0.5f;
        const float ca = std::cos(k_pole_lean), sa = std::sin(k_pole_lean);
        // The body frame in view space: the pole, east at the facing meridian, and the facing
        // meridian itself.
        const float ax[3] = { 0.0f, ca, sa };
        const float e1[3] = { 1.0f, 0.0f, 0.0f };
        const float e3[3] = { 0.0f, -sa, ca };
        const bool  air = !atmosphere_is_airless(b.atmosphere) && !body_type_is_giant(b.type)
                          && b.type != body_type::asteroid;
        for (int j = 0; j < size; ++j)
            for (int i = 0; i < size; ++i)
            {
                const float x  = (static_cast<float>(i) + 0.5f - cx) / R;
                const float y  = -(static_cast<float>(j) + 0.5f - cx) / R;
                const float d2 = x * x + y * y;
                const float d  = std::sqrt(d2);
                const float alpha = std::clamp((1.0f - d) * R + 0.5f, 0.0f, 1.0f);
                if (alpha <= 0.0f)
                    continue;
                const float z = std::sqrt(std::max(0.0f, 1.0f - std::min(d2, 1.0f)));
                float cr, cg, cb;
                if (star)
                {
                    const float k = 0.78f + 0.22f * z;
                    cr = 255.0f * std::min(1.0f, k + 0.1f);
                    cg = 222.0f * k;
                    cb = 110.0f * k;
                }
                else
                {
                    const float nx = x, ny = y, nz = z;
                    const float sl = std::clamp(nx * ax[0] + ny * ax[1] + nz * ax[2], -1.0f, 1.0f);
                    const float lat = std::asin(sl);
                    const float lon = std::atan2(nx * e1[0] + ny * e1[1] + nz * e1[2],
                                                 nx * e3[0] + ny * e3[1] + nz * e3[2]);
                    float u = lon / (2.0f * k_pi) + 0.5f + spin;
                    u -= std::floor(u);
                    const float v = std::clamp(0.5f - lat / k_pi, 0.0f, 0.9999f);
                    const int mx = std::min(k_map_w - 1, static_cast<int>(u * k_map_w));
                    const int my = std::min(k_map_h - 1, static_cast<int>(v * k_map_h));
                    const rgb& p = surf->px[static_cast<std::size_t>(my * k_map_w + mx)];
                    const float lam = std::max(0.0f, nx * L[0] + ny * L[1] + nz * L[2]);
                    const float shade = (0.12f + 0.88f * lam) * (0.86f + 0.14f * z) * bright;
                    cr = p.r * shade; cg = p.g * shade; cb = p.b * shade;
                    if (air)
                    {
                        // A thin lit rim of air.
                        const float rim = std::pow(1.0f - z, 3.0f) * (0.25f + 0.75f * lam) * 0.8f * bright;
                        cr += 90.0f * rim; cg += 140.0f * rim; cb += 230.0f * rim;
                    }
                }
                g_pixels[static_cast<std::size_t>(j * size + i)] =
                    static_cast<std::uint32_t>(to8(cr)) | (static_cast<std::uint32_t>(to8(cg)) << 8)
                    | (static_cast<std::uint32_t>(to8(cb)) << 16)
                    | (static_cast<std::uint32_t>(to8(alpha * 255.0f)) << 24);
            }
        SDL_UpdateTexture(gt.tex, nullptr, g_pixels.data(), size * 4);
    }
    // The texture's disc is R texels of its size/2: scale so the disc is r px.
    const float half = r * (static_cast<float>(size) * 0.5f) / (static_cast<float>(size) * 0.5f - 1.0f);
    dl->AddImage((ImTextureID)(intptr_t)gt.tex, { centre.x - half, centre.y - half },
                 { centre.x + half, centre.y + half });
}

void space_globe_release()
{
    for (auto& [id, t] : g_textures)
        if (t.tex)
            SDL_DestroyTexture(t.tex);
    g_textures.clear();
}

int space_globe_take_shaded()
{
    const int n = g_shaded;
    g_shaded = 0;
    return n;
}

} // namespace ui
