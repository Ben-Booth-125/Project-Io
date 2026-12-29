#include "space_camera.hpp"

#include <algorithm>
#include <cmath>

namespace ui {

namespace {
constexpr float k_pi  = 3.14159265f;
constexpr float k_d2r = k_pi / 180.0f;
} // namespace

bool space_camera::project(ImVec2 flat, ImVec2& out, float* scale) const
{
    const float x     = flat.x - pivot.x;
    const float z     = flat.y - pivot.y;
    const float depth = dist - z * sin_t;
    if (depth < dist * 0.05f)
        return false;
    const float s = dist / depth;
    out = { pivot.x + x * s, pivot.y + z * cos_t * s };
    if (scale)
        *scale = s;
    return true;
}

bool space_camera::unproject(ImVec2 screen, ImVec2& flat) const
{
    const float v   = (screen.y - pivot.y) / dist;
    const float den = cos_t + v * sin_t;
    if (den <= 1e-4f)
        return false;
    const float z     = v * dist / den;
    const float depth = dist - z * sin_t;
    const float x     = (screen.x - pivot.x) * depth / dist;
    flat = { pivot.x + x, pivot.y + z };
    return true;
}

ImVec2 space_camera::to_screen(ImVec2 flat) const
{
    ImVec2 out;
    return project(flat, out) ? out : flat;
}

float space_camera::scale_at(ImVec2 flat) const
{
    const float depth = dist - (flat.y - pivot.y) * sin_t;
    return std::clamp(dist / std::max(depth, dist * 0.05f), 0.4f, 2.5f);
}

float space_camera::tilt_deg() const { return tilt / k_d2r; }

float space_tilt_deg_for_zoom(float zoom)
{
    const float k = std::clamp(std::log2(std::max(zoom, 1e-3f) / k_space_tilt_zoom_lo)
                                   / std::log2(k_space_tilt_zoom_hi / k_space_tilt_zoom_lo),
                               0.0f, 1.0f);
    return k_space_tilt_max_deg * k * k * (3.0f - 2.0f * k);
}

float circum_zoom_max(float max_moon_au)
{
    return std::max(k_circum_zoom_ceiling, max_moon_au / 0.15f);
}

float solar_zoom_max(float max_radius_au)
{
    return std::max(20.0f, max_radius_au / (0.45f * k_solar_ceiling_span_au));
}

float solar_close_zoom(float max_radius_au)
{
    return std::max(1.0f, max_radius_au / (0.45f * k_solar_close_span_au));
}

space_camera make_space_camera(ImVec2 origin, ImVec2 size, float zoom, bool flat)
{
    space_camera c;
    c.pivot = { origin.x + size.x * 0.5f, origin.y + size.y * 0.5f };
    c.dist  = std::max(1.0f, size.y * 0.5f / std::tan(0.5f * k_space_fov_deg * k_d2r));
    c.tilt  = flat ? 0.0f : space_tilt_deg_for_zoom(zoom) * k_d2r;
    c.cos_t = std::cos(c.tilt);
    c.sin_t = std::sin(c.tilt);
    return c;
}

void draw_space_ring(ImDrawList* dl, const space_camera& cam, ImVec2 c, float r, ImU32 colour, float thickness,
                     int segments)
{
    if (r <= 0.0f)
        return;
    const int n = segments > 0 ? segments : std::clamp(static_cast<int>(r * cam.scale_at(c) * 0.5f), 24, 160);
    ImVec2 prev;
    bool   prev_ok = false;
    ImVec2 first;
    bool   first_ok = false;
    for (int i = 0; i <= n; ++i)
    {
        const float a = static_cast<float>(i) / static_cast<float>(n) * 2.0f * k_pi;
        ImVec2 p;
        const bool ok = cam.project({ c.x + std::cos(a) * r, c.y + std::sin(a) * r }, p);
        if (i == 0) { first = p; first_ok = ok; }
        if (i == n) { p = first; }
        const bool ok_i = i == n ? first_ok : ok;
        if (ok_i && prev_ok)
            dl->AddLine(prev, p, colour, thickness);
        prev = p;
        prev_ok = ok_i;
    }
}

void fill_space_band(ImDrawList* dl, const space_camera& cam, ImVec2 c, float r0, float r1, ImU32 colour)
{
    if (r1 <= r0 || r0 < 0.0f)
        return;
    const int n = std::clamp(static_cast<int>(r1 * cam.scale_at(c) * 0.5f), 24, 160);
    // Neighbouring pieces share edges: antialiased, every shared edge would draw as a seam.
    const ImDrawListFlags was = dl->Flags;
    dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;
    ImVec2 in, out;
    bool   prev_ok = false;
    for (int i = 0; i <= n; ++i)
    {
        const float a = static_cast<float>(i % n) / static_cast<float>(n) * 2.0f * k_pi;
        const float x = std::cos(a), y = std::sin(a);
        ImVec2 p, q;
        const bool ok_p = cam.project({ c.x + x * r0, c.y + y * r0 }, p);
        const bool ok   = cam.project({ c.x + x * r1, c.y + y * r1 }, q) && ok_p;
        if (ok && prev_ok)
            dl->AddQuadFilled(in, out, q, p, colour);
        in = p;
        out = q;
        prev_ok = ok;
    }
    dl->Flags = was;
}

ImVec2 space_ring_nearest(const space_camera& cam, ImVec2 c, float r, ImVec2 screen)
{
    ImVec2 m;
    if (!cam.unproject(screen, m))
        return { -1.0e6f, -1.0e6f };
    float dx = m.x - c.x, dy = m.y - c.y;
    const float l = std::sqrt(dx * dx + dy * dy);
    if (l < 1e-4f) { dx = 1.0f; dy = 0.0f; }
    else { dx /= l; dy /= l; }
    ImVec2 out;
    if (!cam.project({ c.x + dx * r, c.y + dy * r }, out))
        return { -1.0e6f, -1.0e6f };
    return out;
}

} // namespace ui
