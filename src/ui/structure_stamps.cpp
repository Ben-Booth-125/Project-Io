#include "structure_stamps.hpp"
#include "town_forms.hpp"
#include "tile_assets.hpp"
#include "world/hex_neighbors.hpp"

#include "ground_bake.hpp"
#include "terrain_palette.hpp"
#include "world/recipe_registry.hpp"
#include "world/world.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

// BL-1241 (structures baked) — see structure_stamps.hpp and docs/ui/RENDERING.md
// § Installations. Everything here is pure: a function of the source snapshot,
// the geometry and the window, so two chunks overlapping one structure agree
// and every wrap copy agrees.

namespace ui::ground {

namespace {

constexpr double kSqrt3 = 1.7320508075688772;

// --- Projection constants ---------------------------------------------------
// The installation pass draws in the same axonometric the stepped tilt uses:
// ground in plan, verticals rising straight up the image. On the FLAT tiers a
// structure still stands (half height on screen) — a pure plan view of a roof
// is a coloured rectangle, and the structure has to read by silhouette. On the
// OBLIQUE tiers the verticals are pre-stretched by 1/cos(tilt) like the trees,
// so the camera squash returns them to proportion.
constexpr double k_flat_vertical  = 0.50; ///< Screen height per unit height, flat tiers.
constexpr double k_tilt_vertical  = 1.00; ///< ... at the 45-degree rung.
/// Verticals lean a touch east so a box shows its east wall as well as its
/// south one — the depth cue a pure front elevation lacks. Fraction of the
/// vertical extent; 0 would be a true front elevation.
constexpr double k_shear          = 0.20;
/// The SE drop shadow: ground offset per unit height (canonical units), the
/// direction every other pass lights from (NW).
constexpr double k_shadow_x       = 0.55;
constexpr double k_shadow_y       = 0.40;
constexpr float  k_shadow_dark    = 0.42f; ///< Ground darkening at full shadow.
constexpr float  k_ink_alpha      = 0.62f; ///< Silhouette contact line strength.
/// Tallest structure, canonical units — bounds the walk margin and the hash ring.
constexpr double k_max_height     = 1.25;

/// Deterministic lattice hash -> [0, 1). The same FNV idiom as the base bake's
/// hash01 (its own copy: that one lives in ground_bake.cpp's anonymous namespace).
float h01(int x, int y, std::uint32_t salt)
{
    std::uint32_t h = 2166136261u;
    auto mix = [&h](std::uint32_t v) { h ^= v; h *= 16777619u; h ^= h >> 13; };
    mix(static_cast<std::uint32_t>(x) * 73856093u);
    mix(static_cast<std::uint32_t>(y) * 19349663u);
    mix(salt * 83492791u);
    h ^= h >> 16;
    return static_cast<float>(h & 0x00FFFFFFu) / 16777216.0f;
}

struct rgb { float r, g, b; };
constexpr rgb operator*(rgb c, float m) { return { c.r * m, c.g * m, c.b * m }; }
constexpr rgb mix(rgb a, rgb b, float t)
{
    return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t };
}

// --- The house palette for structures (pre-grade: the grade desaturates and
// cools these exactly as it does the ground). No owner colour, ever.
constexpr rgb C_concrete   { 178, 172, 160 };
constexpr rgb C_concrete_d { 132, 128, 120 };
constexpr rgb C_plaster    { 200, 188, 164 };
constexpr rgb C_brick      { 150,  88,  64 };
constexpr rgb C_tile       { 170,  96,  66 };
constexpr rgb C_slate      {  88,  94, 106 };
constexpr rgb C_metal      { 128, 136, 142 };
constexpr rgb C_rust       { 140,  86,  58 };
constexpr rgb C_soot       {  58,  54,  52 };
constexpr rgb C_steel      { 152, 158, 164 };
constexpr rgb C_white      { 224, 224, 218 };
constexpr rgb C_timber     { 116,  86,  58 };
constexpr rgb C_timber_d   {  80,  60,  42 };
constexpr rgb C_log_end    { 176, 140,  96 };
constexpr rgb C_thatch     { 172, 152,  98 };
constexpr rgb C_glass      { 118, 146, 166 };
constexpr rgb C_dirt       { 128, 112,  88 };
constexpr rgb C_paved      { 150, 142, 128 };
constexpr rgb C_spoil      {  72,  66,  62 };
constexpr rgb C_stone_pale { 190, 182, 164 };
constexpr rgb C_clay       { 172, 112,  76 };
constexpr rgb C_field_a    { 160, 150,  86 };
constexpr rgb C_field_b    { 118, 132,  72 };
constexpr rgb C_field_c    { 176, 156, 100 };
constexpr rgb C_bush       {  44,  76,  40 };
constexpr rgb C_peat       {  62,  46,  34 };
constexpr rgb C_water      {  58,  92, 112 };
constexpr rgb C_olive      { 106, 110,  82 };
constexpr rgb C_khaki      { 156, 146, 110 };
constexpr rgb C_lawn       {  98, 128,  74 };
constexpr rgb C_crane      { 198, 162,  70 };
constexpr rgb C_ink        {  22,  20,  18 };
constexpr rgb C_ruin       { 116, 108,  98 };
constexpr rgb C_char       {  52,  46,  42 };

// =============================================================================
// Rasteriser — convex polygons, ellipses and capsules with ~1 px analytic AA,
// into the window buffer, honouring the tag mask.
// =============================================================================

struct raster
{
    std::uint32_t*      out = nullptr;
    const std::uint8_t* tag = nullptr;
    const std::uint8_t* cover = nullptr; ///< Per pixel, 100 on a water tile; null: not asked.
    const std::uint8_t* wet = nullptr;   ///< Per pixel, how far it is water, rivers and pools too; null: not asked.
    int keep = 0;                 ///< 1: leave the sea alone; 2: every water.
    int pw = 0, ph = 0;
    int px0 = 0, py0 = 0;
    int W = 1;                    ///< Whole-image width: grain wraps on it.
    std::vector<float> shadow;    ///< Union of every shadow, max-combined.
    /// BOUNDS MODE (BL-1246, the partial re-bake): nothing is written; every
    /// pixel a primitive would touch (coverage > 0, any mode) grows the box
    /// [bx0, bx1] x [by0, by1], window pixels.
    bool bounds = false;
    int  bx0 = 1 << 30, by0 = 1 << 30, bx1 = -(1 << 30), by1 = -(1 << 30);
    void grow(int x, int y)
    {
        bx0 = std::min(bx0, x); bx1 = std::max(bx1, x);
        by0 = std::min(by0, y); by1 = std::max(by1, y);
    }
};

/// A linear shade ramp across the primitive: multiplier m0 at (x0, y0), m1 at
/// (x0 + dx, y0 + dy), clamped either side. dx = dy = 0 is flat m0.
struct shade
{
    float x0 = 0, y0 = 0, dx = 0, dy = 0, m0 = 1, m1 = 1;
    float at(float x, float y) const
    {
        const float l2 = dx * dx + dy * dy;
        if (l2 <= 1e-6f)
            return m0;
        const float t = std::clamp(((x - x0) * dx + (y - y0) * dy) / l2, 0.0f, 1.0f);
        return m0 + (m1 - m0) * t;
    }
};

enum class mode : std::uint8_t { colour, ink, shadow };

/// Blend @p c into pixel (x, y) at coverage alpha @p a, with a fine painterly
/// grain keyed on the ABSOLUTE bake pixel (wrapped on W), so it never crawls.
inline void put(raster& R, int x, int y, rgb c, float a, bool grain, float tint = 0.0f)
{
    const std::size_t idx = static_cast<std::size_t>(y) * R.pw + x;
    if (!R.tag[idx] || a <= 0.0f)
        return;
    if (R.keep && ((R.cover && R.cover[idx] == 100) || (R.keep == 2 && R.wet && R.wet[idx] >= 128u)))
        return;
    if (grain)
    {
        const int wx = (((R.px0 + x) % R.W) + R.W) % R.W;
        const float n = 0.94f + 0.12f * h01(wx >> 1, (R.py0 + y) >> 1, 0x5A7Bu);
        c = c * n;
    }
    std::uint32_t& dst = R.out[idx];
    const float ir = static_cast<float>(palette::col_r(dst));
    const float ig = static_cast<float>(palette::col_g(dst));
    const float ib = static_cast<float>(palette::col_b(dst));
    a = std::min(a, 1.0f);
    if (tint > 0.0f) // BL-1962: a works' ground is the tile set's ground, worn - its light and dark
    {                // kept, its colour moved part way to the paint's; a yard (1) more than a track (0.5)
        const float L = 0.30f * ir + 0.59f * ig + 0.11f * ib, Lc = std::max(8.0f, 0.30f * c.r + 0.59f * c.g + 0.11f * c.b);
        const float kb = 0.75f - 0.4f * tint, share = 0.81f - 0.26f * tint;
        const float k = std::clamp(kb + (1.0f - kb) * L / Lc, 0.55f, 1.35f);
        c = rgb{ share * c.r * k + (1 - share) * ir, share * c.g * k + (1 - share) * ig, share * c.b * k + (1 - share) * ib };
        a *= 0.92f;
    }
    dst = palette::col32(
        std::clamp(static_cast<int>(ir + (c.r - ir) * a + 0.5f), 0, 255),
        std::clamp(static_cast<int>(ig + (c.g - ig) * a + 0.5f), 0, 255),
        std::clamp(static_cast<int>(ib + (c.b - ib) * a + 0.5f), 0, 255), 255);
}

/// The per-pixel sink a primitive's coverage lands in, by mode.
struct sink
{
    raster& R;
    mode    m;
    rgb     c{};
    float   alpha = 1.0f;
    shade   sh{};
    float   tint = 0.0f;  ///< How far paint tints the ground beneath rather than covers it (put's tint).
    void operator()(int x, int y, float cov) const
    {
        if (cov <= 0.0f)
            return;
        if (R.bounds)
        {
            R.grow(x, y);
            return;
        }
        if (m == mode::shadow)
        {
            float& s = R.shadow.data()[static_cast<std::size_t>(y) * R.pw + x]; // unchecked (BL-1311)
            s = std::max(s, cov * alpha);
            return;
        }
        if (m == mode::ink)
        {
            put(R, x, y, C_ink, cov * alpha, false);
            return;
        }
        put(R, x, y, c * sh.at(x + 0.5f, y + 0.5f), cov * alpha, tint <= 0.0f, tint);
    }
};

struct pt { float x, y; };

/// A window-independent offset (BL-1246, found by the partial re-bake's P24):
/// window coordinates are exact multiples of 1/256 px (proj), but a point
/// DERIVED from one by a float offset (a shade origin, a lip ellipse) rounded
/// differently with the window origin's magnitude, and the shade moved one
/// pixel's colour by a level. Offsets snapped to the same 1/256 grid keep every
/// derived point exact, so any window rasterises a structure identically.
inline float q256(float v) { return std::round(v * 256.0f) / 256.0f; }

/// Convex polygon, AA by the minimum signed edge distance. @p dil grows it by
/// that many pixels (the ink outline). Works for either winding.
void cover_poly(raster& R, const pt* p, int n, float dil, const sink& out)
{
    if (n < 3)
        return;
    float minx = p[0].x, maxx = p[0].x, miny = p[0].y, maxy = p[0].y;
    for (int i = 0; i < n; ++i)
    {
        minx = std::min(minx, p[i].x); maxx = std::max(maxx, p[i].x);
        miny = std::min(miny, p[i].y); maxy = std::max(maxy, p[i].y);
    }
    const int x0 = std::max(0, static_cast<int>(std::floor(minx - dil - 1.0f)));
    const int x1 = std::min(R.pw - 1, static_cast<int>(std::ceil(maxx + dil + 1.0f)));
    const int y0 = std::max(0, static_cast<int>(std::floor(miny - dil - 1.0f)));
    const int y1 = std::min(R.ph - 1, static_cast<int>(std::ceil(maxy + dil + 1.0f)));
    if (x0 > x1 || y0 > y1)
        return;
    // Edge normals, oriented inward by the centroid — computed about a WHOLE-PIXEL
    // local origin, so the edge constants (and so the coverage) do not depend on
    // where the window starts: translation-invariant across chunk seams.
    const float ox = std::floor(p[0].x), oy = std::floor(p[0].y);
    // The centroid is summed in the LOCAL frame too (BL-1246, found by the
    // partial re-bake's P24): summed in window coordinates its rounding moved
    // with the window origin, and on a near-degenerate sliver (a face seen
    // edge-on, its centroid on its own edge lines) that flipped an edge's
    // orientation in one window and not another — one pixel's coverage.
    float cx = 0.0f, cy = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        cx += p[i].x - ox;
        cy += p[i].y - oy;
    }
    cx /= n; cy /= n;
    float nx[160], ny[160], nc[160];
    int   ne = 0;
    for (int i = 0; i < n && ne < 160; ++i)
    {
        const pt a{ p[i].x - ox, p[i].y - oy }, b{ p[(i + 1) % n].x - ox, p[(i + 1) % n].y - oy };
        const float ex = b.x - a.x, ey = b.y - a.y;
        const float len = std::sqrt(ex * ex + ey * ey);
        if (len < 1e-4f)
            continue;
        float ux = -ey / len, uy = ex / len;
        float c  = -(ux * a.x + uy * a.y);
        if (ux * cx + uy * cy + c < 0.0f)
        {
            ux = -ux; uy = -uy; c = -c;
        }
        nx[ne] = ux; ny[ne] = uy; nc[ne] = c; ++ne;
    }
    if (ne < 3)
        return;
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
        {
            const float sx = (x - ox) + 0.5f, sy = (y - oy) + 0.5f;
            float d = 1e9f;
            for (int k = 0; k < ne; ++k)
                d = std::min(d, nx[k] * sx + ny[k] * sy + nc[k]);
            const float cov = std::clamp(d + 0.5f + dil, 0.0f, 1.0f);
            if (cov > 0.0f)
                out(x, y, cov);
        }
}

/// Axis ellipse, AA in pixels; @p feather > 1 softens the edge over that many px.
void cover_ellipse(raster& R, float cx, float cy, float rx, float ry, float dil, float feather,
                   const sink& out)
{
    rx += dil; ry += dil;
    if (rx <= 0.05f || ry <= 0.05f)
        return;
    const float f  = std::max(1.0f, feather);
    const int x0 = std::max(0, static_cast<int>(std::floor(cx - rx - f)));
    const int x1 = std::min(R.pw - 1, static_cast<int>(std::ceil(cx + rx + f)));
    const int y0 = std::max(0, static_cast<int>(std::floor(cy - ry - f)));
    const int y1 = std::min(R.ph - 1, static_cast<int>(std::ceil(cy + ry + f)));
    const float rm = std::min(rx, ry);
    // Sub-pixel ellipses still register, at reduced weight.
    const float wsmall = std::min(1.0f, rm * 1.6f);
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
        {
            const float dx = (x + 0.5f - cx) / rx, dy = (y + 0.5f - cy) / ry;
            const float dn = std::sqrt(dx * dx + dy * dy);
            const float d  = (1.0f - dn) * rm; // approx px inside the rim
            const float cov = std::clamp(d / f + 0.5f, 0.0f, 1.0f) * wsmall;
            if (cov > 0.0f)
                out(x, y, cov);
        }
}

/// An uneven patch: an ellipse whose rim wanders by @p rough of its radius, in lobes
/// placed by @p phase, soft over @p feather px inside it.
void cover_blob(raster& R, pt c, float rx, float ry, float feather, float rough, float phase, const sink& out)
{
    if (rx <= 0.05f || ry <= 0.05f)
        return;
    const float over = 1.0f + 1.35f * rough, f = std::max(1.0f, feather), rm = std::min(rx, ry);
    const int x0 = std::max(0, static_cast<int>(std::floor(c.x - rx * over - f)));
    const int x1 = std::min(R.pw - 1, static_cast<int>(std::ceil(c.x + rx * over + f)));
    const int y0 = std::max(0, static_cast<int>(std::floor(c.y - ry * over - f)));
    const int y1 = std::min(R.ph - 1, static_cast<int>(std::ceil(c.y + ry * over + f)));
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
        {
            const float dx = (x + 0.5f - c.x) / rx, dy = (y + 0.5f - c.y) / ry, e = std::sqrt(dx * dx + dy * dy);
            float rim = 1.0f;
            if (rough > 0.0f && std::fabs(e - 1.0f) * rm < 1.35f * rough * rm + f)
            {
                const float t = std::atan2(dy, dx);
                rim += rough * (std::sin(t * 3 + phase) + 0.7f * std::sin(t * 5 + phase * 2) + 0.4f * std::sin(t * 9 + phase * 3)) / 1.6f;
            }
            const float cov = std::clamp((rim - e) * rm / f + 0.5f, 0.0f, 1.0f) * std::min(1.0f, rm * 1.6f);
            if (cov > 0.0f)
                out(x, y, cov);
        }
}

/// Capsule (thick segment) of half-width @p hw px.
void cover_capsule(raster& R, pt a, pt b, float hw, float dil, const sink& out_)
{
    sink out = out_;
    if (hw < 0.5f)
    {
        out.alpha *= std::max(0.15f, hw * 2.0f); // a hairline is a faint line, not a thick one
        hw = 0.5f;
    }
    hw += dil;
    const int x0 = std::max(0, static_cast<int>(std::floor(std::min(a.x, b.x) - hw - 1.0f)));
    const int x1 = std::min(R.pw - 1, static_cast<int>(std::ceil(std::max(a.x, b.x) + hw + 1.0f)));
    const int y0 = std::max(0, static_cast<int>(std::floor(std::min(a.y, b.y) - hw - 1.0f)));
    const int y1 = std::min(R.ph - 1, static_cast<int>(std::ceil(std::max(a.y, b.y) + hw + 1.0f)));
    const float ex = b.x - a.x, ey = b.y - a.y;
    const float l2 = std::max(1e-6f, ex * ex + ey * ey);
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
        {
            const float sx = x + 0.5f - a.x, sy = y + 0.5f - a.y;
            const float t  = std::clamp((sx * ex + sy * ey) / l2, 0.0f, 1.0f);
            const float qx = sx - ex * t, qy = sy - ey * t;
            const float d  = hw - std::sqrt(qx * qx + qy * qy);
            const float cov = std::clamp(d + 0.5f, 0.0f, 1.0f);
            if (cov > 0.0f)
                out(x, y, cov);
        }
}

/// Monotone-chain convex hull, in place; returns the hull size (<= n).
int hull(pt* p, int n)
{
    if (n < 3)
        return n;
    std::sort(p, p + n, [](const pt& a, const pt& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    pt h[300];
    int k = 0;
    const auto cross = [](pt o, pt a, pt b) {
        return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
    };
    for (int i = 0; i < n && k < 298; ++i)
    {
        while (k >= 2 && cross(h[k - 2], h[k - 1], p[i]) <= 0.0f) --k;
        h[k++] = p[i];
    }
    for (int i = n - 2, t = k + 1; i >= 0 && k < 298; --i)
    {
        while (k >= t && cross(h[k - 2], h[k - 1], p[i]) <= 0.0f) --k;
        h[k++] = p[i];
    }
    const int m = std::max(0, k - 1);
    std::copy(h, h + m, p);
    return m;
}

// =============================================================================
// Parts — the 3-D vocabulary every procedural form is composed of. A part is
// in CANONICAL ground units (x, y) plus height z above its structure's ground.
// =============================================================================

enum class pk : std::uint8_t
{
    box,      ///< Flat-roofed block.
    gable,    ///< Pitched roof, ridge along x.
    saw,      ///< Sawtooth-roofed hall.
    cyl,      ///< Vertical cylinder / frustum; top flat, dome or cone.
    dome,     ///< Hemispherical mound (kiln, observatory).
    heap,     ///< Conical pile (spoil, ore, stone).
    sphere,   ///< Raised spherical tank.
    beam,     ///< Thick 3-D segment (lattice members, poles, jibs).
    ring,     ///< Vertical wheel in the x-z plane (head-frame sheave).
    gell,     ///< Ground ellipse (pad, pit terrace, basin): no height, no shadow.
    grect,    ///< Ground rectangle (field strip, yard, trench): no height, no shadow.
    gline,    ///< Ground paint: a thick line, w across.
    gquad,    ///< Ground paint: a turned rectangle.
    gblob,    ///< Ground paint: an uneven patch.
    gimage,   ///< Ground paint: an authored image (tile_assets.hpp), a turned square.
};
inline bool is_paint(pk k) { return k >= pk::gell; }

enum class top : std::uint8_t { flat, dome, cone, open };

struct part
{
    pk     k   = pk::box;
    double x = 0, y = 0;   ///< Footprint centre (canonical).
    float  hw = 0, hd = 0; ///< Half extents x / y; cylinders: hw = base radius, hd = top radius.
    float  z0 = 0, h = 0;  ///< Base height and body height.
    float  rh = 0;         ///< Roof rise (gable ridge, dome, cone), or saw teeth count.
    rgb    roof{}, wall{};
    double x2 = 0, y2 = 0; ///< Beam far end.
    float  z2 = 0;
    float  rot = 0;        ///< Ground paint: a rectangle's turn.
    float  w  = 0;         ///< Beam / ring thickness, canonical.
    float  alpha = 1.0f;
    float  feather = 0.0f; ///< Ground shapes: soft-edge width, canonical.
    top    cap = top::flat;
    bool   cast = true;    ///< Casts a shadow.
    bool   inked = true;   ///< Takes the silhouette contact line.
    bool   wet = false;    ///< A plan's paint that covers standing water (a marsh's pools); else water stays.
    float  tint = 0.0f;    ///< A works plan's paint: how far it tints the tile set's ground rather than covers it.
    /// BL-1258: a flat-roofed box's storey height (canonical); > 0 draws a
    /// dark window band per storey on its south and east walls where a storey
    /// is tall enough in nominal pixels to carry one.
    float  storey = 0.0f;
    /// BL-1258: draws in the PREVIOUS part's instance (a roof unit on its
    /// block, a tower's setback on its tower), so the painter's sort never
    /// puts it behind what it stands on.
    bool   attach = false;
    const tile_assets::image* img = nullptr; ///< gimage: what it lays.
    bool   flip = false;    ///< gimage: mirrored across its east-west line before the turn.
    bool   hexclip = false; ///< gimage: kept to its tile's hex (centred on it), feathered just past the edge.
};

struct view
{
    double s = 1, y_min = 0;
    double ss = 1; ///< The bake's supersample factor (BL-1244): ink widths are in NOMINAL pixels.
    int    px0 = 0, py0 = 0;
    double vz = 0.5;   ///< Bake px per unit height = vz * s.
    double sh = 0.1;   ///< East lean px per unit height = sh * s.
};

/// One placed structure: its parts, the ground lift of its tile and a sort key.
struct instance
{
    double sort_y = 0, sort_x = 0;
    int    tie = 0;
    double lift = 0; ///< Canonical ground displacement (oblique tiers).
    std::size_t first = 0, count = 0; ///< Range into the shared part list.
};

/// Project canonical (x, y, z) to window pixels. The ABSOLUTE bake coordinate
/// is snapped to a 1/256 px grid before the window offset comes off, so a point's
/// window-relative position is exact in every chunk that draws it and two chunks
/// sharing an edge rasterise it identically (the chunk-seam rule, ground_bake_check
/// P11; found by BL-1243's variant pass).
inline pt proj(const view& v, double lift, double x, double y, double z)
{
    const double ax = std::round((x * v.s + z * v.sh * v.s) * 256.0) / 256.0;
    const double ay = std::round(((y - lift - v.y_min) * v.s - z * v.vz * v.s) * 256.0) / 256.0;
    return { static_cast<float>(ax - v.px0), static_cast<float>(ay - v.py0) };
}

/// Ground point under (x, y, z)'s shadow.
inline pt shadow_proj(const view& v, double lift, double x, double y, double z)
{
    return proj(v, lift, x + z * k_shadow_x, y + z * k_shadow_y, 0.0);
}

/// Sample a part's 3-D silhouette points (for hull-based ink and shadow).
int silhouette(const part& p, pt* out, int cap, const view& v, double lift, bool shadow_pts)
{
    int n = 0;
    const auto add = [&](double x, double y, double z) {
        if (n < cap)
            out[n++] = shadow_pts ? shadow_proj(v, lift, x, y, z) : proj(v, lift, x, y, z);
    };
    switch (p.k)
    {
        case pk::box:
        case pk::saw:
        case pk::gable:
        {
            const float zt = p.z0 + p.h;
            for (int c = 0; c < 4; ++c)
            {
                const double xx = p.x + ((c & 1) ? p.hw : -p.hw);
                const double yy = p.y + ((c & 2) ? p.hd : -p.hd);
                add(xx, yy, p.z0);
                add(xx, yy, zt);
            }
            if (p.k == pk::gable)
            {
                add(p.x - p.hw, p.y, zt + p.rh);
                add(p.x + p.hw, p.y, zt + p.rh);
            }
            if (p.k == pk::saw)
                for (int c = 0; c < 2; ++c)
                {
                    add(p.x + (c ? p.hw : -p.hw), p.y - p.hd, zt + p.hd * 0.35f);
                }
            break;
        }
        case pk::cyl:
        {
            const float zt = p.z0 + p.h;
            for (int i = 0; i < 16; ++i)
            {
                const double a = i * (6.283185307 / 16.0);
                add(p.x + p.hw * std::cos(a), p.y + p.hw * std::sin(a), p.z0);
                add(p.x + p.hd * std::cos(a), p.y + p.hd * std::sin(a), zt);
            }
            if (p.cap == top::cone)
                add(p.x, p.y, zt + p.rh);
            if (p.cap == top::dome)
                for (int i = 0; i < 8; ++i)
                {
                    const double a = i * (6.283185307 / 8.0);
                    add(p.x + p.hd * 0.7 * std::cos(a), p.y + p.hd * 0.7 * std::sin(a), zt + p.rh * 0.72);
                }
            if (p.cap == top::dome)
                add(p.x, p.y, zt + p.rh);
            break;
        }
        case pk::dome:
        case pk::heap:
        {
            for (int j = 0; j <= 4; ++j)
            {
                const double ph = j * (1.5707963 / 4.0);
                double rr, zz;
                if (p.k == pk::dome) { rr = p.hw * std::cos(ph); zz = p.z0 + p.h * std::sin(ph); }
                else                 { rr = p.hw * (1.0 - j / 4.0) * (j ? 0.85 : 1.0); zz = p.z0 + p.h * (j / 4.0); }
                const int ring_n = j == 4 ? 1 : 12;
                for (int i = 0; i < ring_n; ++i)
                {
                    const double a = i * (6.283185307 / ring_n);
                    add(p.x + rr * std::cos(a), p.y + rr * std::sin(a) * 0.95, zz);
                }
            }
            break;
        }
        case pk::sphere:
            for (int i = 0; i < 12; ++i)
            {
                const double a = i * (6.283185307 / 12.0);
                add(p.x + p.hw * std::cos(a), p.y, p.z0 + p.hw + p.hw * std::sin(a));
                add(p.x + p.hw * std::cos(a), p.y + p.hw * std::sin(a), p.z0 + p.hw);
            }
            break;
        default:
            break;
    }
    return n;
}

/// An authored image laid flat (BL-1957): each pixel of the turned square's box asks the image at
/// its own ground point, by the ABSOLUTE bake pixel, so every chunk lays the same pixel alike (P11).
/// Straight alpha, filtered premultiplied; the part's tint takes the set's ground as put() does.
void draw_image(raster& R, const view& v, double lift, const part& p)
{
    const tile_assets::image* im = p.img;
    if (!im || im->w < 2 || im->h < 2)
        return;
    const double e = p.hw, ext = e * 1.41422;
    const pt a = proj(v, lift, p.x - ext, p.y - ext, 0.0), b = proj(v, lift, p.x + ext, p.y + ext, 0.0);
    const int x0 = std::max(0, static_cast<int>(std::floor(std::min(a.x, b.x)))), x1 = std::min(R.pw - 1, static_cast<int>(std::ceil(std::max(a.x, b.x))));
    const int y0 = std::max(0, static_cast<int>(std::floor(std::min(a.y, b.y)))), y1 = std::min(R.ph - 1, static_cast<int>(std::ceil(std::max(a.y, b.y))));
    if (x0 > x1 || y0 > y1)
        return;
    const double c = std::cos(p.rot), s = std::sin(p.rot);
    const double kx = 0.5 * im->w / e, ky = 0.5 * im->h / e;
    const std::uint8_t* px = im->rgba.data();
    for (int y = y0; y <= y1; ++y)
    {
        const double gy = (R.py0 + y + 0.5) / v.s + lift + v.y_min - p.y;
        for (int x = x0; x <= x1; ++x)
        {
            const double gx = (R.px0 + x + 0.5) / v.s - p.x;
            // Into the image's frame: undo the turn.
            const double u = gx * c + gy * s, w = p.flip ? gx * s - gy * c : -gx * s + gy * c;
            float clip = 1.0f;
            if (p.hexclip)
            {
                // Pointy-top hex of radius 1: full inside, gone k_feather past the edge, so two drawn
                // tiles overlap and one drawn beside the bake's own ground runs into it.
                constexpr double k_feather = 0.08;
                const double ax = std::fabs(gx), d = 0.8660254 - std::max(ax, 0.5 * ax + 0.8660254 * std::fabs(gy));
                if (d <= -k_feather)
                    continue;
                clip = static_cast<float>(std::min(1.0, 1.0 + d / k_feather));
            }
            if (std::fabs(u) >= e || std::fabs(w) >= e)
                continue;
            const double fx = (u + e) * kx - 0.5, fy = (w + e) * ky - 0.5;
            const int ix = std::clamp(static_cast<int>(std::floor(fx)), 0, im->w - 2), iy = std::clamp(static_cast<int>(std::floor(fy)), 0, im->h - 2);
            const float tx = static_cast<float>(std::clamp(fx - ix, 0.0, 1.0)), ty = static_cast<float>(std::clamp(fy - iy, 0.0, 1.0));
            float acc[4] = { 0, 0, 0, 0 };
            for (int k = 0; k < 4; ++k)
            {
                const int qx = ix + (k & 1), qy = iy + (k >> 1);
                const float wt = ((k & 1) ? tx : 1.0f - tx) * ((k >> 1) ? ty : 1.0f - ty);
                const std::uint8_t* q = px + (static_cast<std::size_t>(qy) * im->w + qx) * 4;
                const float al = q[3] * wt;
                acc[0] += q[0] * al; acc[1] += q[1] * al; acc[2] += q[2] * al; acc[3] += al;
            }
            if (acc[3] <= 0.5f)
                continue;
            if (R.bounds)
            {
                R.grow(x, y);
                continue;
            }
            const rgb col{ acc[0] / acc[3], acc[1] / acc[3], acc[2] / acc[3] };
            put(R, x, y, col, clip * p.alpha * acc[3] / 255.0f, false, p.tint);
        }
    }
}

/// Draw one part in one mode.
void draw_part(raster& R, const view& v, double lift, const part& p, mode m)
{
    const float px_per = static_cast<float>(v.s);
    if (m == mode::shadow)
    {
        if (!p.cast)
            return;
        sink sk{ R, mode::shadow };
        sk.alpha = p.alpha;
        if (p.k == pk::beam)
        {
            const pt a = shadow_proj(v, lift, p.x, p.y, p.z0);
            const pt b = shadow_proj(v, lift, p.x2, p.y2, p.z2);
            cover_capsule(R, a, b, p.w * px_per * 0.5f, 0.0f, sk);
            return;
        }
        if (p.k == pk::ring)
        {
            const pt c = shadow_proj(v, lift, p.x, p.y, p.z0);
            sk.alpha *= 0.5f;
            cover_ellipse(R, c.x, c.y, p.hw * px_per, p.hw * px_per * 0.4f, 0.0f, 1.0f, sk);
            return;
        }
        if (is_paint(p.k))
            return;
        pt pts[128];
        int n = silhouette(p, pts, 120, v, lift, true);
        // The footprint itself is under the structure: include it so the
        // shadow joins the base rather than floating off it.
        part base = p; base.h = 0; base.rh = 0;
        if (p.k == pk::sphere) { base.k = pk::cyl; base.hd = base.hw * 0.5f; base.hw *= 0.5f; base.z0 = 0; }
        const int nb = silhouette(base, pts + n, 120 - n, v, lift, false);
        // base pts are projected at z0 by silhouette(); for a raised part
        // those sit above the ground — use them only when z0 == 0.
        if (p.z0 <= 0.0f)
            n += nb;
        n = hull(pts, n);
        cover_poly(R, pts, n, 0.0f, sk);
        return;
    }

    if (m == mode::ink)
    {
        if (!p.inked)
            return;
        sink sk{ R, mode::ink };
        sk.alpha = k_ink_alpha * p.alpha;
        const float dil = 0.75f * static_cast<float>(v.ss); // one nominal ink width under a 2x bake (BL-1244)
        if (p.k == pk::beam)
        {
            cover_capsule(R, proj(v, lift, p.x, p.y, p.z0), proj(v, lift, p.x2, p.y2, p.z2),
                          p.w * px_per * 0.5f, dil * 0.6f, sk);
            return;
        }
        if (p.k == pk::ring || p.k == pk::grect || p.k == pk::gimage)
            return;
        if (p.k == pk::gell)
        {
            const pt c = proj(v, lift, p.x, p.y, 0.0);
            cover_ellipse(R, c.x, c.y, p.hw * px_per, p.hd * px_per, dil, 1.0f, sk);
            return;
        }
        pt pts[128];
        int n = silhouette(p, pts, 128, v, lift, false);
        n = hull(pts, n);
        cover_poly(R, pts, n, dil, sk);
        return;
    }

    // --- colour ---
    sink sk{ R, mode::colour };
    sk.alpha = p.alpha;
    sk.tint = is_paint(p.k) ? p.tint : 0.0f;
    const auto P = [&](double x, double y, double z) { return proj(v, lift, x, y, z); };
    const auto quad = [&](pt a, pt b, pt c, pt d, rgb col, shade sh) {
        pt q[4] = { a, b, c, d };
        sink s2 = sk; s2.c = col; s2.sh = sh;
        cover_poly(R, q, 4, 0.0f, s2);
    };
    const auto vramp = [](pt top_, pt bot_, float mt, float mb) {
        shade s; s.x0 = top_.x; s.y0 = top_.y; s.dx = bot_.x - top_.x; s.dy = bot_.y - top_.y;
        s.m0 = mt; s.m1 = mb; return s;
    };
    const auto flat = [](float m) { shade s; s.m0 = s.m1 = m; return s; };

    switch (p.k)
    {
        case pk::gell:
        {
            const pt c = P(p.x, p.y, 0.0);
            sink s2 = sk; s2.c = p.roof; s2.sh = flat(1.0f);
            cover_ellipse(R, c.x, c.y, p.hw * px_per, p.hd * px_per, 0.0f,
                          std::max(1.0f, p.feather * px_per), s2);
            return;
        }
        case pk::gline:
        {
            sink s2 = sk; s2.c = p.roof; s2.sh = flat(1.0f);
            cover_capsule(R, P(p.x, p.y, 0.0), P(p.x2, p.y2, 0.0), p.w * px_per * 0.5f, 0.0f, s2);
            return;
        }
        case pk::gquad:
        {
            const double c = std::cos(p.rot), s = std::sin(p.rot);
            const auto at = [&](double u, double w) { return P(p.x + u * c - w * s, p.y + u * s + w * c, 0.0); };
            if (p.feather <= 0.0f)
            {
                quad(at(-p.hw, -p.hd), at(p.hw, -p.hd), at(p.hw, p.hd), at(-p.hw, p.hd), p.roof, flat(1.0f));
                return;
            }
            // A soft yard (BL-1962): nested quads, widest first, so its edge fades into the
            // ground over its feather instead of stopping on a line. Ring k ends at coverage
            // alpha * (k + 1) / n; each quad lays what takes the ring below it there.
            constexpr int n = 6;
            float below = 0.0f;
            for (int k = 0; k < n; ++k)
            {
                const float want = p.alpha * (k + 1) / n;
                const float a4 = 1.0f - (1.0f - want) / std::max(1e-4f, 1.0f - below);
                below = want;
                const double e = p.feather * (0.5 - k / (n - 1.0));
                const double hw = std::max(0.0, p.hw + e), hd = std::max(0.0, p.hd + e);
                pt q[4] = { at(-hw, -hd), at(hw, -hd), at(hw, hd), at(-hw, hd) };
                sink s2 = sk; s2.c = p.roof; s2.sh = flat(1.0f); s2.alpha = a4;
                cover_poly(R, q, 4, 0.0f, s2);
            }
            return;
        }
        case pk::gimage:
            draw_image(R, v, lift, p);
            return;
        case pk::gblob:
        {
            sink s2 = sk; s2.c = p.roof; s2.sh = flat(1.0f);
            cover_blob(R, P(p.x, p.y, 0.0), p.hw * px_per, p.hd * px_per, std::max(1.0f, p.feather * px_per), p.rh, p.z0, s2);
            return;
        }
        case pk::grect:
        {
            const pt a = P(p.x - p.hw, p.y - p.hd, 0.0), b = P(p.x + p.hw, p.y - p.hd, 0.0);
            const pt c = P(p.x + p.hw, p.y + p.hd, 0.0), d = P(p.x - p.hw, p.y + p.hd, 0.0);
            quad(a, b, c, d, p.roof, flat(1.0f));
            return;
        }
        case pk::beam:
        {
            sink s2 = sk; s2.c = p.wall;
            const pt a = P(p.x, p.y, p.z0), b = P(p.x2, p.y2, p.z2);
            // Lit along its length from the NW end.
            s2.sh = vramp(a, b, 1.08f, 0.82f);
            cover_capsule(R, a, b, p.w * px_per * 0.5f, 0.0f, s2);
            return;
        }
        case pk::ring:
        {
            sink s2 = sk; s2.c = p.wall; s2.sh = flat(1.0f);
            pt prev = P(p.x + p.hw, p.y, p.z0);
            for (int i = 1; i <= 20; ++i)
            {
                const double a = i * (6.283185307 / 20.0);
                const pt cur = P(p.x + p.hw * std::cos(a), p.y, p.z0 + p.hw * std::sin(a));
                cover_capsule(R, prev, cur, p.w * px_per * 0.5f, 0.0f, s2);
                prev = cur;
            }
            return;
        }
        case pk::box:
        case pk::saw:
        case pk::gable:
        {
            const float zt = p.z0 + p.h;
            const double xl = p.x - p.hw, xr = p.x + p.hw, yb = p.y - p.hd, yf = p.y + p.hd;
            // East wall, south wall (front), then the roof over them.
            if (p.k == pk::gable)
            {
                // Back slope first: it faces the NW light.
                quad(P(xl, yb, zt), P(xr, yb, zt), P(xr, p.y, zt + p.rh), P(xl, p.y, zt + p.rh),
                     p.roof, vramp(P(xl, yb, zt), P(xr, p.y, zt + p.rh), 1.30f, 1.12f));
                pt pent[5] = { P(xr, yf, p.z0), P(xr, yb, p.z0), P(xr, yb, zt),
                               P(xr, p.y, zt + p.rh), P(xr, yf, zt) };
                sink s2 = sk; s2.c = p.wall; s2.sh = vramp(pent[4], pent[0], 0.62f, 0.48f);
                cover_poly(R, pent, 5, 0.0f, s2);
            }
            else
            {
                quad(P(xr, yf, p.z0), P(xr, yb, p.z0), P(xr, yb, zt), P(xr, yf, zt),
                     p.wall, vramp(P(xr, yf, zt), P(xr, yf, p.z0), 0.62f, 0.48f));
            }
            quad(P(xl, yf, p.z0), P(xr, yf, p.z0), P(xr, yf, zt), P(xl, yf, zt),
                 p.wall, vramp(P(xl, yf, zt), P(xl, yf, p.z0), 0.86f, 0.62f));
            // BL-1258: storey bands — a dark window row per storey on the
            // south and east walls, so a block reads as multi-storey. Every
            // point goes through P (the 1/256 grid): window-invariant.
            if (p.k == pk::box && p.storey > 0.0f
                && p.storey * v.vz * (v.s / v.ss) >= 2.2) // nominal px per storey (BL-1244)
            {
                const int floors = static_cast<int>(p.h / p.storey + 0.01f);
                const double inx = p.hw * 0.10, iny = p.hd * 0.12;
                for (int f = 0; f < floors && f < 40; ++f)
                {
                    const double za = p.z0 + (f + 0.30) * p.storey, zb = p.z0 + (f + 0.66) * p.storey;
                    quad(P(xl + inx, yf, za), P(xr - inx, yf, za), P(xr - inx, yf, zb), P(xl + inx, yf, zb),
                         p.wall * 0.46f, flat(1.0f));
                    quad(P(xr, yf - iny, za), P(xr, yb + iny, za), P(xr, yb + iny, zb), P(xr, yf - iny, zb),
                         p.wall * 0.30f, flat(1.0f));
                }
            }
            if (p.k == pk::gable)
            {
                quad(P(xl, p.y, zt + p.rh), P(xr, p.y, zt + p.rh), P(xr, yf, zt), P(xl, yf, zt),
                     p.roof, vramp(P(xl, p.y, zt + p.rh), P(xr, yf, zt), 0.82f, 0.64f));
                // A lit ridge line: the crease is what makes a pitch read as one.
                if ((v.s / v.ss) * p.hd > 3.0) // nominal px (BL-1244)
                {
                    sink s2 = sk; s2.c = p.roof * 1.35f; s2.sh = flat(1.0f); s2.alpha *= 0.8f;
                    cover_capsule(R, P(xl, p.y, zt + p.rh), P(xr, p.y, zt + p.rh), 0.5f * static_cast<float>(v.ss), 0.0f, s2);
                }
                return;
            }
            quad(P(xl, yb, zt), P(xr, yb, zt), P(xr, yf, zt), P(xl, yf, zt),
                 p.roof, vramp(P(xl, yb, zt), P(xr, yf, zt), 1.14f, 0.96f));
            if (p.k == pk::saw)
            {
                // Sawtooth: north-light glazing strips + sloped roof panels,
                // back to front so each tooth overlaps the one behind it.
                const int   teeth = std::max(2, static_cast<int>(p.rh));
                const double step = (2.0 * p.hd) / teeth;
                const float th = static_cast<float>(step * 0.55);
                for (int t = 0; t < teeth; ++t)
                {
                    const double y0 = yb + step * t, y1 = y0 + step;
                    quad(P(xl, y0, zt), P(xr, y0, zt), P(xr, y0, zt + th), P(xl, y0, zt + th),
                         C_glass, flat(1.10f));
                    quad(P(xl, y0, zt + th), P(xr, y0, zt + th), P(xr, y1, zt), P(xl, y1, zt),
                         p.roof, vramp(P(xl, y0, zt + th), P(xl, y1, zt), 1.00f, 0.80f));
                }
            }
            return;
        }
        case pk::cyl:
        {
            const float zt = p.z0 + p.h;
            pt pts[40];
            int n = 0;
            for (int i = 0; i < 16; ++i)
            {
                const double a = i * (6.283185307 / 16.0);
                pts[n++] = P(p.x + p.hw * std::cos(a), p.y + p.hw * std::sin(a), p.z0);
                pts[n++] = P(p.x + p.hd * std::cos(a), p.y + p.hd * std::sin(a), zt);
            }
            n = hull(pts, n);
            const pt lft = P(p.x - p.hw, p.y, p.z0), rgt = P(p.x + p.hw, p.y, p.z0);
            shade body; body.x0 = lft.x; body.y0 = lft.y; body.dx = rgt.x - lft.x; body.dy = 0;
            body.m0 = 1.12f; body.m1 = 0.52f;
            sink s2 = sk; s2.c = p.wall; s2.sh = body;
            cover_poly(R, pts, n, 0.0f, s2);
            const pt tc = P(p.x, p.y, zt);
            const float tr = p.hd * px_per;
            if (p.cap == top::flat || p.cap == top::open)
            {
                sink s3 = sk; s3.c = p.cap == top::open ? C_soot : p.roof;
                shade ts; ts.x0 = tc.x - q256(tr); ts.y0 = tc.y - q256(tr); ts.dx = 2 * tr; ts.dy = 2 * tr;
                ts.m0 = p.cap == top::open ? 0.8f : 1.16f; ts.m1 = p.cap == top::open ? 1.1f : 0.92f;
                s3.sh = ts;
                cover_ellipse(R, tc.x, tc.y, tr, tr, 0.0f, 1.0f, s3);
                if (p.cap == top::open && tr > 2.0f)
                {
                    // A lip ring so an open cooling-tower mouth reads as a rim.
                    sink s4 = sk; s4.c = p.wall; s4.sh = flat(1.05f);
                    s4.alpha *= 0.85f;
                    cover_ellipse(R, tc.x, tc.y, tr, tr, 0.0f, 1.0f, s4);
                    sink s5 = sk; s5.c = C_soot; s5.sh = flat(0.75f);
                    cover_ellipse(R, tc.x, tc.y + q256(tr * 0.06f), tr * 0.82f, tr * 0.82f, 0.0f, 1.0f, s5);
                }
            }
            else
            {
                pt cp[40];
                int m2 = 0;
                for (int i = 0; i < 16; ++i)
                {
                    const double a = i * (6.283185307 / 16.0);
                    cp[m2++] = P(p.x + p.hd * std::cos(a), p.y + p.hd * std::sin(a), zt);
                }
                if (p.cap == top::cone)
                    cp[m2++] = P(p.x, p.y, zt + p.rh);
                else
                    for (int i = 0; i < 12; ++i)
                    {
                        const double a = i * (6.283185307 / 12.0);
                        cp[m2++] = P(p.x + p.hd * 0.72 * std::cos(a), p.y + p.hd * 0.72 * std::sin(a),
                                     zt + p.rh * 0.70);
                    }
                if (p.cap == top::dome)
                    cp[m2++] = P(p.x, p.y, zt + p.rh);
                m2 = hull(cp, m2);
                const pt ap = P(p.x - p.hd, p.y - p.hd, zt + p.rh);
                const pt bp = P(p.x + p.hd, p.y + p.hd, zt);
                shade cs; cs.x0 = ap.x; cs.y0 = ap.y; cs.dx = bp.x - ap.x; cs.dy = bp.y - ap.y;
                cs.m0 = 1.24f; cs.m1 = 0.70f;
                sink s3 = sk; s3.c = p.roof; s3.sh = cs;
                cover_poly(R, cp, m2, 0.0f, s3);
            }
            return;
        }
        case pk::dome:
        case pk::heap:
        {
            pt pts[128];
            int n = silhouette(p, pts, 128, v, lift, false);
            n = hull(pts, n);
            const pt ap = P(p.x - p.hw, p.y - p.hw, p.z0 + p.h);
            const pt bp = P(p.x + p.hw, p.y + p.hw, p.z0);
            shade cs; cs.x0 = ap.x; cs.y0 = ap.y; cs.dx = bp.x - ap.x; cs.dy = bp.y - ap.y;
            cs.m0 = p.k == pk::dome ? 1.30f : 1.22f; cs.m1 = 0.58f;
            sink s2 = sk; s2.c = p.roof; s2.sh = cs;
            cover_poly(R, pts, n, 0.0f, s2);
            return;
        }
        case pk::sphere:
        {
            const pt c = P(p.x, p.y, p.z0 + p.hw);
            const float r = p.hw * px_per;
            sink s2 = sk; s2.c = p.roof;
            shade cs; cs.x0 = c.x - q256(r * 0.8f); cs.y0 = c.y - q256(r * 0.8f); cs.dx = r * 1.6f; cs.dy = r * 1.6f;
            cs.m0 = 1.30f; cs.m1 = 0.60f;
            s2.sh = cs;
            cover_ellipse(R, c.x, c.y, r, r, 0.0f, 1.0f, s2);
            return;
        }
    }
}

// =============================================================================
// Forms — one procedural form per depicted subject. A form is authored in
// LOCAL units (the slot radius = 1, heights in the same unit) and placed by a
// builder that scales by the slot size and mirrors by the stamp's hash.
// =============================================================================

struct builder
{
    std::vector<part>& out;
    double ax = 0, ay = 0; ///< Anchor (canonical).
    float  k  = 0.5f;      ///< Slot size: local unit -> canonical.
    float  mx = 1.0f;      ///< +1 / -1: the hash mirror.
    bool   fine = true;    ///< Resolution admits fine members (lattice braces, racks).

    static float f(double v) { return static_cast<float>(v); }

    part& add(pk kind, double x, double y)
    {
        part p;
        p.k = kind;
        p.x = ax + x * mx * k;
        p.y = ay + y * k;
        out.push_back(p);
        return out.back();
    }
    void box(double x, double y, double hw, double hd, double h, rgb roof, rgb wall, double z0 = 0)
    {
        part& p = add(pk::box, x, y);
        p.hw = f(hw * k); p.hd = f(hd * k); p.h = f(h * k); p.z0 = f(z0 * k); p.roof = roof; p.wall = wall;
    }
    void gable(double x, double y, double hw, double hd, double h, double rh, rgb roof, rgb wall)
    {
        part& p = add(pk::gable, x, y);
        p.hw = f(hw * k); p.hd = f(hd * k); p.h = f(h * k); p.rh = f(rh * k); p.roof = roof; p.wall = wall;
    }
    void saw(double x, double y, double hw, double hd, double h, int teeth, rgb roof, rgb wall)
    {
        part& p = add(pk::saw, x, y);
        p.hw = f(hw * k); p.hd = f(hd * k); p.h = f(h * k); p.rh = f(static_cast<float>(teeth));
        p.roof = roof; p.wall = wall;
    }
    void cyl(double x, double y, double r, double h, top cap, double rh, rgb roof, rgb wall,
             double z0 = 0, double r_top = -1)
    {
        part& p = add(pk::cyl, x, y);
        p.hw = f(r * k); p.hd = f((r_top < 0 ? r : r_top) * k); p.h = f(h * k); p.z0 = f(z0 * k);
        p.rh = f(rh * k); p.cap = cap; p.roof = roof; p.wall = wall;
    }
    void dome(double x, double y, double r, double h, rgb col)
    {
        part& p = add(pk::dome, x, y);
        p.hw = f(r * k); p.h = f(h * k); p.roof = col;
    }
    void heap(double x, double y, double r, double h, rgb col)
    {
        part& p = add(pk::heap, x, y);
        p.hw = f(r * k); p.h = f(h * k); p.roof = col;
    }
    void sphere(double x, double y, double z0, double r, rgb col)
    {
        part& p = add(pk::sphere, x, y);
        p.hw = f(r * k); p.z0 = f(z0 * k); p.roof = col;
    }
    void beam(double x1, double y1, double z1, double x2, double y2, double z2, double w, rgb col,
              bool essential = true)
    {
        if (!essential && !fine)
            return;
        part& p = add(pk::beam, x1, y1);
        p.z0 = f(z1 * k);
        p.x2 = ax + x2 * mx * k; p.y2 = ay + y2 * k; p.z2 = f(z2 * k);
        p.w = f(w * k); p.wall = col;
    }
    void ring(double x, double y, double z, double r, double w, rgb col)
    {
        part& p = add(pk::ring, x, y);
        p.z0 = f(z * k); p.hw = f(r * k); p.w = f(w * k); p.wall = col;
    }
    void gell(double x, double y, double rx, double ry, rgb col, double alpha, double feather = 0.0f)
    {
        part& p = add(pk::gell, x, y);
        p.hw = f(rx * k); p.hd = f(ry * k); p.roof = col; p.alpha = f(alpha); p.feather = f(feather * k);
        p.cast = false; p.inked = false;
    }
    void grect(double x, double y, double hw, double hd, rgb col, double alpha)
    {
        part& p = add(pk::grect, x, y);
        p.hw = f(hw * k); p.hd = f(hd * k); p.roof = col; p.alpha = f(alpha);
        p.cast = false; p.inked = false;
    }
    /// A four-legged lattice tower from footprint half-width @p b to @p t at height @p h.
    void lattice(double x, double y, double b, double t, double h, int bays, double w, rgb col)
    {
        beam(x - b, y, 0, x - t, y, h, w, col);
        beam(x + b, y, 0, x + t, y, h, w, col);
        for (int i = 1; i <= bays; ++i)
        {
            const double z  = h * i / bays;
            const double zp = h * (i - 1) / bays;
            const double wi = b + (t - b) * (z / h), wp = b + (t - b) * (zp / h);
            beam(x - wi, y, z, x + wi, y, z, w * 0.7f, col, i == bays);
            beam(x - wp, y, zp, x + wi, y, z, w * 0.55f, col, false);
        }
    }
};

/// The house dirt / paving / lawn pads and pits are ground; everything else stands.

void form_extraction(builder& b, extraction_family f, std::uint32_t seed)
{
    switch (f)
    {
        case extraction_family::mine:
            b.heap(0.55, -0.40, 0.42, 0.42, C_spoil);
            b.gable(-0.45, 0.05, 0.34, 0.22, 0.30, 0.14, C_metal, C_brick);
            // Head-frame: twin legs over the shaft, a back-stay to the winding
            // house, the sheave wheel on top.
            b.beam(-0.30, 0.15, 0.0, 0.05, 0.22, 1.30, 0.07, C_rust);
            b.lattice(0.12, 0.25, 0.22, 0.07, 1.40, 3, 0.07, C_rust);
            b.box(0.12, 0.25, 0.12, 0.08, 0.06, C_soot, C_rust, 1.40f);
            b.ring(0.12, 0.25, 1.52f, 0.16f, 0.05f, C_soot);
            b.box(0.52, 0.48, 0.13, 0.10, 0.20, C_soot, C_timber_d);
            break;
        case extraction_family::quarry:
        {
            const rgb st = mix(C_stone_pale, C_clay, (seed & 1) ? 0.0f : 0.15f);
            b.gell(0.0, 0.0, 0.92f, 0.70f, st * 0.96f, 0.95f, 0.06f);
            b.gell(0.04, 0.05, 0.74f, 0.54f, st * 0.80f, 1.0f);
            b.gell(0.07, 0.08, 0.56f, 0.40f, st * 0.94f, 0.9f);
            b.gell(0.09, 0.10, 0.52f, 0.36f, st * 0.66f, 1.0f);
            b.gell(0.11, 0.12, 0.34f, 0.23f, st * 0.78f, 0.9f);
            b.gell(0.12, 0.13, 0.30f, 0.20f, st * 0.52f, 1.0f);
            b.gable(-0.72, 0.62, 0.18, 0.12, 0.14, 0.07, C_metal, C_timber);
            b.box(0.62, 0.62, 0.10, 0.08, 0.10, st * 1.05f, st * 0.85f);
            b.box(0.80, 0.70, 0.08, 0.07, 0.08, st * 1.05f, st * 0.85f);
            break;
        }
        case extraction_family::oil_well:
            b.cyl(-0.60, -0.35, 0.22, 0.30, top::flat, 0, C_white, C_white * 0.92f);
            b.cyl(0.62, -0.30, 0.20, 0.26, top::flat, 0, C_white, C_white * 0.92f);
            b.lattice(0.0, 0.05, 0.26, 0.05, 1.80, 4, 0.06, C_steel * 0.8f);
            b.box(0.0, 0.05, 0.07, 0.05, 0.06, C_soot, C_steel, 1.80f);
            b.box(0.0, 0.38, 0.30, 0.10, 0.10, C_steel, C_metal * 0.8f);
            b.box(0.55, 0.50, 0.15, 0.10, 0.16, C_metal, C_concrete_d);
            break;
        case extraction_family::water_well:
            // Water tower behind, then the well housing — the read the spec names.
            b.beam(0.40, -0.30, 0.0, 0.46, -0.30, 0.95, 0.06, C_steel * 0.8f);
            b.beam(0.70, -0.30, 0.0, 0.64, -0.30, 0.95, 0.06, C_steel * 0.8f);
            b.cyl(0.55, -0.30, 0.20, 0.30, top::cone, 0.10, C_slate, C_steel, 0.95f);
            b.gell(-0.10, 0.12, 0.46f, 0.40f, C_water * 0.9f, 0.55f, 0.08f);
            b.cyl(-0.10, 0.10, 0.30, 0.30, top::cone, 0.28, C_slate, C_plaster);
            b.box(-0.55, 0.52, 0.14, 0.10, 0.16, C_tile, C_plaster);
            break;
        case extraction_family::timber:
            b.gable(0.05, -0.30, 0.55, 0.22, 0.22, 0.12, C_metal, C_timber);
            b.box(-0.40, 0.30, 0.34, 0.11, 0.12, C_log_end, C_timber);
            b.box(-0.40, 0.52, 0.30, 0.10, 0.10, C_log_end, C_timber);
            b.box(0.40, 0.42, 0.30, 0.12, 0.13, C_log_end, C_timber * 0.9f);
            break;
        case extraction_family::farm:
        {
            const bool across = (seed >> 3) & 1;
            for (int s = -3; s <= 3; ++s)
            {
                const rgb c = (s & 1) ? C_field_a : ((s % 3 == 0) ? C_field_b : C_field_c);
                if (across) b.grect(0.10, s * 0.25, 0.95f, 0.11f, c, 0.62f);
                else        b.grect(s * 0.27, 0.10, 0.12f, 0.92f, c, 0.62f);
            }
            b.cyl(0.25, -0.22, 0.13, 0.62, top::dome, 0.10, C_steel, C_concrete);
            b.gable(-0.20, 0.0, 0.32, 0.21, 0.22, 0.17, C_slate, C_brick * 0.95f);
            break;
        }
        case extraction_family::plantation:
            for (int r = -3; r <= 3; ++r)
                for (int c = -4; c <= 4; ++c)
                {
                    const double x = c * 0.21, y = r * 0.24;
                    if (std::fabs(x) < 0.42 && std::fabs(y + 0.05) < 0.30)
                        continue; // the shed's yard
                    if (x * x + y * y > 0.95)
                        continue;
                    b.sphere(x, y, 0.0f, 0.075f, C_bush);
                }
            b.gable(0.0, -0.05, 0.32, 0.18, 0.16, 0.12, C_thatch, C_timber);
            break;
        case extraction_family::peat:
            for (int s = -3; s <= 2; ++s)
                b.grect(0.05, s * 0.24 + 0.05, 0.78f, 0.055f, C_peat, 0.85f);
            b.heap(0.45, 0.55, 0.14, 0.12, C_peat * 1.4f);
            b.heap(0.70, 0.45, 0.12, 0.10, C_peat * 1.4f);
            b.gable(-0.55, -0.55, 0.20, 0.14, 0.14, 0.10, C_thatch, C_timber_d);
            break;
        case extraction_family::trapping:
            b.gable(-0.15, -0.05, 0.32, 0.20, 0.18, 0.15, C_timber_d * 1.15f, C_timber_d);
            for (int r = 0; r < 2; ++r)
            {
                const double y = 0.30 + r * 0.25, x = 0.50 - r * 0.15;
                b.beam(x - 0.18, y, 0.0, x - 0.18, y, 0.30, 0.04, C_timber_d);
                b.beam(x + 0.18, y, 0.0, x + 0.18, y, 0.30, 0.04, C_timber_d);
                b.beam(x - 0.20, y, 0.30, x + 0.20, y, 0.30, 0.04, C_timber_d);
                b.box(x - 0.07, y, 0.06, 0.01, 0.16, C_log_end, C_log_end * 0.9f, 0.12f);
                b.box(x + 0.08, y, 0.06, 0.01, 0.14, C_log_end, C_log_end * 0.85f, 0.14f);
            }
            break;
        default:
            break;
    }
}

void form_processing(builder& b, processing_family f, std::uint32_t /*seed*/)
{
    switch (f)
    {
        case processing_family::metal_foundry:
            b.cyl(-0.45, -0.40, 0.07, 1.30, top::open, 0, C_soot, C_brick * 0.85f);
            b.cyl(-0.22, -0.42, 0.07, 1.15, top::open, 0, C_soot, C_brick * 0.85f);
            b.cyl(0.52, -0.25, 0.19, 0.78, top::cone, 0.22, C_soot, C_rust);
            b.gable(-0.15, -0.02, 0.56, 0.30, 0.26, 0.24, C_rust * 0.85f, C_brick * 0.75f);
            b.heap(0.55, 0.48, 0.20, 0.15, C_rust * 0.8f);
            break;
        case processing_family::fuel_production:
            b.box(-0.10, -0.45, 0.40, 0.10, 0.14, C_log_end, C_timber);
            b.cyl(0.55, -0.40, 0.05, 0.62, top::open, 0, C_soot, C_brick);
            b.dome(-0.48, 0.08, 0.21, 0.26, C_brick * 1.05f);
            b.dome(0.00, 0.14, 0.23, 0.29, C_brick * 1.05f);
            b.dome(0.48, 0.08, 0.21, 0.26, C_brick * 1.05f);
            b.heap(0.10, 0.55, 0.18, 0.10, C_soot);
            break;
        case processing_family::construction_materials:
            b.box(0.45, -0.38, 0.07, 0.07, 1.20, C_soot, C_brick);
            b.gable(-0.05, -0.08, 0.60, 0.22, 0.20, 0.17, C_tile, C_brick);
            for (int i = 0; i < 3; ++i)
                b.box(-0.45 + i * 0.30, 0.45, 0.10, 0.08, 0.12, C_tile * 1.1f, C_tile * 0.9f);
            b.heap(0.62, 0.45, 0.18, 0.13, C_clay);
            break;
        case processing_family::construction:
            b.grect(0.0, 0.10, 0.80f, 0.55f, C_concrete * 0.9f, 0.55f);
            b.gable(-0.45, -0.40, 0.30, 0.16, 0.20, 0.10, C_metal, C_concrete_d);
            b.box(0.20, 0.05, 0.22, 0.06, 0.08, C_steel, C_steel * 0.8f);
            b.box(0.20, 0.22, 0.22, 0.06, 0.08, C_log_end, C_timber);
            b.box(-0.30, 0.35, 0.16, 0.12, 0.10, C_concrete, C_concrete_d);
            // Gantry: two legs and a beam — a fixed yard crane, not the
            // construction-site tower crane (which means "being built").
            b.beam(-0.05, 0.45, 0.0, -0.05, 0.45, 0.62, 0.07, C_steel * 0.7f);
            b.beam(0.62, 0.45, 0.0, 0.62, 0.45, 0.62, 0.07, C_steel * 0.7f);
            b.beam(-0.10, 0.45, 0.62, 0.67, 0.45, 0.62, 0.08, C_steel * 0.7f);
            break;
        case processing_family::artisan_goods:
            b.grect(0.0, 0.0, 0.62f, 0.50f, C_paved, 0.55f);
            b.gable(-0.40, -0.30, 0.26, 0.17, 0.18, 0.13, C_tile, C_plaster);
            b.gable(0.36, -0.32, 0.24, 0.16, 0.20, 0.12, C_tile * 0.9f, C_plaster * 0.95f);
            b.gable(0.00, 0.32, 0.30, 0.17, 0.18, 0.13, C_slate, C_plaster);
            break;
        case processing_family::food_processing:
            for (int i = 0; i < 3; ++i)
                b.cyl(-0.34 + i * 0.30, -0.32, 0.14, 0.78, top::dome, 0.10, C_steel, C_concrete);
            b.box(0.0, 0.22, 0.56, 0.22, 0.28, C_metal, C_plaster);
            break;
        case processing_family::chemical_works:
            b.cyl(0.55, -0.42, 0.05, 0.95, top::open, 0, C_soot, C_steel);
            b.beam(-0.50, -0.30, 0.0, -0.50, -0.30, 0.10, 0.08, C_steel * 0.7f);
            b.sphere(-0.50, -0.30, 0.10f, 0.24f, C_white);
            b.beam(0.02, -0.25, 0.0, 0.02, -0.25, 0.10, 0.08, C_steel * 0.7f);
            b.sphere(0.02, -0.25, 0.10f, 0.20f, C_white);
            b.beam(-0.75, 0.12, 0.20, 0.75, 0.12, 0.20, 0.05, C_rust);
            b.beam(-0.75, 0.16, 0.12, 0.75, 0.16, 0.12, 0.04, C_steel * 0.8f);
            b.box(0.25, 0.42, 0.34, 0.14, 0.20, C_metal, C_concrete);
            break;
        case processing_family::refinery:
            b.cyl(0.58, -0.45, 0.035, 1.30, top::flat, 0, C_soot, C_steel * 0.8f);
            b.cyl(-0.22, -0.22, 0.08, 1.05, top::cone, 0.06, C_steel, C_steel);
            b.cyl(0.02, -0.26, 0.10, 1.35, top::cone, 0.07, C_steel, C_steel);
            b.cyl(0.24, -0.18, 0.07, 0.90, top::cone, 0.05, C_steel, C_steel);
            b.beam(-0.70, 0.10, 0.25, 0.70, 0.10, 0.25, 0.05, C_rust);
            b.cyl(-0.52, 0.42, 0.25, 0.22, top::flat, 0, C_white, C_white * 0.9f);
            b.cyl(0.08, 0.50, 0.25, 0.22, top::flat, 0, C_white, C_white * 0.9f);
            b.cyl(0.62, 0.40, 0.20, 0.20, top::flat, 0, C_white, C_white * 0.9f);
            break;
        case processing_family::power_generation:
            b.cyl(0.62, -0.42, 0.05, 1.40, top::open, 0, C_soot, C_concrete);
            b.cyl(-0.28, -0.18, 0.40, 0.95, top::open, 0, C_soot, C_concrete * 1.05f, 0.0f, 0.29f);
            b.box(0.38, 0.28, 0.34, 0.22, 0.36, C_slate, C_concrete_d);
            break;
        case processing_family::computers:
            b.box(0.0, 0.0, 0.62, 0.40, 0.12, C_concrete, C_glass);
            b.box(0.0, 0.0, 0.62, 0.40, 0.20, C_white, C_white * 0.92f, 0.12f);
            b.box(-0.30, -0.15, 0.08, 0.06, 0.06, C_steel, C_steel * 0.8f, 0.32f);
            b.box(0.10, -0.12, 0.10, 0.07, 0.07, C_steel, C_steel * 0.8f, 0.32f);
            b.box(0.38, -0.18, 0.07, 0.06, 0.05, C_steel, C_steel * 0.8f, 0.32f);
            break;
        case processing_family::advanced_fabrication:
            b.saw(-0.05, -0.08, 0.66, 0.40, 0.30, 4, C_metal, C_concrete);
            b.box(0.58, 0.48, 0.18, 0.12, 0.40, C_concrete, C_glass);
            break;
        case processing_family::welfare_goods:
            b.cyl(-0.48, -0.42, 0.05, 0.80, top::open, 0, C_soot, C_brick);
            b.beam(0.40, -0.40, 0.0, 0.44, -0.40, 0.85, 0.05, C_steel * 0.8f);
            b.beam(0.66, -0.40, 0.0, 0.62, -0.40, 0.85, 0.05, C_steel * 0.8f);
            b.cyl(0.53, -0.40, 0.17, 0.26, top::cone, 0.08, C_slate, C_steel, 0.85f);
            b.box(-0.05, 0.08, 0.52, 0.30, 0.28, C_metal, C_brick);
            break;
        case processing_family::general:
        default:
            b.cyl(0.45, -0.40, 0.06, 0.95, top::open, 0, C_soot, C_brick);
            b.gable(-0.05, 0.0, 0.52, 0.28, 0.22, 0.22, C_metal, C_plaster * 0.9f);
            break;
    }
}

/// Port: quay + jetty toward the water, warehouse inland, a gantry on the quay.
/// (@p wx, @p wy) is the unit water direction on a cardinal axis.
void form_port(builder& b, int wx, int wy)
{
    // Author in a frame where the water is +u; map (u, v) to (x, y).
    const auto X = [&](double u, double v) { return wx != 0 ? u * wx : v; };
    const auto Y = [&](double u, double v) { return wx != 0 ? v : u * wy; };
    const auto HX = [&](float hu, float hv) { return wx != 0 ? hu : hv; };
    const auto HY = [&](float hu, float hv) { return wx != 0 ? hv : hu; };
    const float saved = b.mx;
    b.mx = 1.0f; // the water side fixes the layout; no hash mirror
    // Back-to-front order depends on orientation: build a small list and sort by y.
    std::vector<part> local;
    builder lb{ local, b.ax, b.ay, b.k, 1.0f, b.fine };
    lb.box(X(0.30, 0.0), Y(0.30, 0.0), HX(0.28f, 0.70f), HY(0.28f, 0.70f), 0.05f, C_concrete, C_concrete_d);
    lb.box(X(0.95, 0.12), Y(0.95, 0.12), HX(0.42f, 0.07f), HY(0.42f, 0.07f), 0.04f, C_timber * 1.2f, C_timber_d);
    lb.gable(X(-0.30, -0.15), Y(-0.30, -0.15), HX(0.20f, 0.42f), HY(0.20f, 0.42f), 0.26f, 0.10f,
             C_metal, C_brick);
    lb.box(X(0.28, 0.38), Y(0.28, 0.38), HX(0.08f, 0.10f), HY(0.08f, 0.10f), 0.10f, C_rust, C_rust * 0.8f, 0.05f);
    lb.box(X(0.22, -0.40), Y(0.22, -0.40), HX(0.09f, 0.12f), HY(0.09f, 0.12f), 0.10f, C_steel, C_steel * 0.8f, 0.05f);
    // Gantry crane on the quay edge, boom over the water.
    lb.beam(X(0.40, 0.20), Y(0.40, 0.20), 0.05f, X(0.40, 0.20), Y(0.40, 0.20), 0.85f, 0.06f, C_crane * 0.85f);
    lb.beam(X(0.40, 0.20), Y(0.40, 0.20), 0.85f, X(0.95, 0.20), Y(0.95, 0.20), 0.70f, 0.05f, C_crane * 0.85f);
    lb.beam(X(0.40, 0.20), Y(0.40, 0.20), 0.85f, X(0.10, 0.20), Y(0.10, 0.20), 0.75f, 0.05f, C_crane * 0.85f);
    std::stable_sort(local.begin(), local.end(), [](const part& a, const part& c) {
        const auto front = [](const part& p) { return p.k == pk::beam ? std::max(p.y, p.y2) : p.y + p.hd; };
        return front(a) < front(c);
    });
    for (const part& p : local)
        b.out.push_back(p);
    b.mx = saved;
}

void form_other(builder& b, building_type t, std::uint32_t seed)
{
    switch (t)
    {
        case building_type::launchpad:
            b.grect(0.0, 0.05, 0.85f, 0.72f, C_concrete, 0.85f);
            b.gell(-0.05, 0.05, 0.30f, 0.22f, C_soot, 0.9f);
            b.lattice(0.28, -0.20, 0.12, 0.08, 1.55, 5, 0.06, C_rust);
            b.beam(0.20, -0.20, 1.10, -0.02, -0.15, 1.10, 0.05, C_rust);
            b.cyl(-0.08, -0.15, 0.09, 1.30, top::cone, 0.28, C_white, C_white);
            b.box(-0.60, 0.55, 0.15, 0.10, 0.12, C_concrete_d, C_concrete_d * 0.8f);
            break;
        case building_type::inland_logistics_hub:
        {
            b.grect(0.05, 0.25, 0.80f, 0.45f, C_concrete * 0.88f, 0.6f);
            b.gable(-0.30, -0.45, 0.42, 0.16, 0.22, 0.08, C_metal, C_concrete_d);
            b.gable(0.48, -0.40, 0.30, 0.16, 0.22, 0.08, C_metal * 0.92f, C_concrete_d);
            const rgb boxes[4] = { C_rust, C_steel * 0.8f, { 92, 110, 120 }, { 140, 120, 70 } };
            for (int r = 0; r < 2; ++r)
                for (int c = 0; c < 4; ++c)
                {
                    const rgb col = boxes[(c + r + seed) & 3];
                    const float h = ((c * 7 + r * 3 + seed) % 3 == 0) ? 0.18f : 0.10f;
                    b.box(-0.45 + c * 0.27, 0.12 + r * 0.22, 0.11, 0.07, h, col * 1.05f, col * 0.8f);
                }
            b.beam(-0.70, 0.20, 0.0, -0.70, 0.20, 0.55, 0.06, C_crane * 0.8f);
            b.beam(0.62, 0.20, 0.0, 0.62, 0.20, 0.55, 0.06, C_crane * 0.8f);
            b.beam(-0.75, 0.20, 0.55, 0.67, 0.20, 0.55, 0.07, C_crane * 0.8f);
            break;
        }
        case building_type::military_base:
            b.grect(0.0, 0.0, 0.78f, 0.70f, C_khaki, 0.55f);
            b.box(0.0, -0.75, 0.82, 0.03, 0.10, C_concrete_d, C_concrete_d * 0.8f);
            b.box(-0.80, 0.0, 0.03, 0.75, 0.10, C_concrete_d, C_concrete_d * 0.8f);
            b.box(0.80, 0.0, 0.03, 0.75, 0.10, C_concrete_d, C_concrete_d * 0.8f);
            b.gable(-0.32, -0.42, 0.30, 0.12, 0.16, 0.08, C_olive, C_khaki * 0.85f);
            b.gable(0.32, -0.42, 0.30, 0.12, 0.16, 0.08, C_olive, C_khaki * 0.85f);
            b.gable(-0.32, -0.08, 0.30, 0.12, 0.16, 0.08, C_olive, C_khaki * 0.85f);
            b.gable(0.32, -0.08, 0.30, 0.12, 0.16, 0.08, C_olive, C_khaki * 0.85f);
            b.box(0.62, 0.55, 0.08, 0.08, 0.55, C_olive, C_concrete_d);
            b.box(0.0, 0.75, 0.82, 0.03, 0.10, C_concrete_d, C_concrete_d * 0.8f);
            break;
        case building_type::research_institute:
            b.box(-0.22, 0.10, 0.46, 0.28, 0.30, C_white, C_glass);
            b.cyl(0.45, -0.30, 0.22, 0.24, top::dome, 0.22, { 206, 210, 214 }, C_concrete);
            break;
        case building_type::schooling:
            b.grect(0.0, 0.45, 0.55f, 0.20f, C_paved, 0.6f);
            b.gable(-0.10, -0.05, 0.42, 0.24, 0.22, 0.16, C_slate, C_plaster);
            b.cyl(0.48, -0.15, 0.08, 0.62, top::cone, 0.22, C_slate, C_plaster);
            break;
        case building_type::university:
            b.grect(0.0, 0.0, 0.40f, 0.38f, C_lawn, 0.8f);
            b.box(0.0, -0.55, 0.66, 0.15, 0.32, C_slate, C_stone_pale);
            b.cyl(0.0, -0.55, 0.12, 0.62, top::dome, 0.16, { 150, 160, 150 }, C_stone_pale);
            b.box(-0.56, 0.0, 0.14, 0.40, 0.28, C_slate, C_stone_pale);
            b.box(0.56, 0.0, 0.14, 0.40, 0.28, C_slate, C_stone_pale);
            b.box(0.0, 0.55, 0.42, 0.12, 0.22, C_slate, C_stone_pale);
            break;
        default:
            b.gable(0.0, 0.0, 0.45, 0.26, 0.26, 0.12, C_metal, C_concrete);
            break;
    }
}

/// A site under construction: a low raw base, a scaffold cage, a tower crane.
void form_scaffold(builder& b, std::uint32_t /*seed*/)
{
    const float hw = 0.52f, hd = 0.30f, top = 0.48f;
    b.grect(0.0, 0.05, 0.70f, 0.48f, C_dirt * 0.9f, 0.6f);
    b.box(0.0, 0.0, hw, hd, 0.12, C_concrete_d, C_concrete * 0.9f);
    const rgb pole { 176, 170, 152 };
    // Back face first, then the front cage over it.
    for (int face = 0; face < 2; ++face)
    {
        const double y = face == 0 ? -hd : hd;
        for (int i = 0; i <= 3; ++i)
        {
            const double x = -hw + i * (2.0 * hw / 3.0);
            b.beam(x, y, 0.0, x, y, top, 0.035, pole);
        }
        for (int l = 1; l <= 3; ++l)
            b.beam(-hw, y, top * l / 3.0f, hw, y, top * l / 3.0f, 0.03, pole, l == 3 || face == 1);
        if (face == 1)
            b.beam(-hw, y, 0.0, hw, y, top, 0.025, pole, false);
    }
    // Tower crane: mast at the back right, jib across the site.
    b.beam(0.62, -0.42, 0.0, 0.62, -0.42, 1.35, 0.06, C_crane);
    b.beam(-0.45, -0.42, 1.30, 0.86, -0.42, 1.30, 0.05, C_crane);
    b.box(0.80, -0.42, 0.07, 0.05, 0.08, C_concrete_d, C_concrete_d, 1.22f);
    b.beam(-0.05, -0.42, 1.30, -0.05, -0.42, 0.62, 0.012, C_soot, false);
}

/// BL-1258 (towns denser) — RENDERING.md § Art direction and palette (the
/// towns bullet) and § Installations. A settlement is a street grid of
/// compact blocks whose footprint, block count and height step with scale:
/// grey and warm-grey stone and concrete, lit roofs, shaded sides, storey
/// bands, chimney stacks in a works quarter, a landmark at the heart.
struct town_form
{
    float R;           ///< Field radius (canonical): a ragged blend of disc and hex.
    float pitch;       ///< Street-grid pitch: one block plus its street.
    float street;      ///< A side street's half-width.
    float main;        ///< The main streets' half-width: the E-W spine at y = 0, the N-S at the grid origin.
    int   fmin, fmax;  ///< Storeys of an ordinary block, field edge to heart.
    int   ftower;      ///< Storeys of a heart tower (0: none).
    int   stacks;      ///< Chimney stacks in the works quarter.
};
// BL-1711 (Ben, 2026-11-19; RENDERING.md § Installations, the band table): each
// size band draws a different group on its one tile, and each band's tallest
// standing thing clears the band below's - village houses ~0.05, a town's spire
// ~0.24, a city's stacks ~0.45, a metropolis's towers ~0.50+, a megacity's
// skyline ~0.86 - so the bands part by silhouette at any camera.
constexpr town_form k_town[6] = {
    { 0, 0, 0, 0, 0, 0, 0, 0 },
    { 0.30f, 0.00f, 0.000f, 0.000f, 1,  1,  0, 0 }, // Village: pitched houses round a yard
    { 0.46f, 0.20f, 0.024f, 0.034f, 1,  2,  0, 0 }, // Town: a loose pitched-roof grid, a spire
    { 0.62f, 0.22f, 0.026f, 0.040f, 2,  4,  0, 1 }, // City: flat-roofed blocks, works, a civic dome
    { 0.80f, 0.23f, 0.027f, 0.042f, 3,  6, 14, 2 }, // Metropolis: mid-rise, a tower cluster
    { 0.92f, 0.24f, 0.028f, 0.044f, 4,  8, 24, 3 }, // Megacity: built to the edge, a skyline
};
constexpr float k_storey = 0.036f; ///< One storey, canonical.

/// A settlement: a paved footprint, a street grid of blocks that steps with scale.
void form_settlement(builder& b, int scale, std::uint32_t seed, int cw, int r,
                     const double* avoid, int n_avoid, double s_px,
                     const bake_source* roads = nullptr)
{
    scale = std::clamp(scale, 1, 5);
    const town_form& T = k_town[scale];
    const float R = T.R;
    // BL-1253: a road through a town is its street. The town is not
    // re-planned (tile_road_plan leaves it alone); its blocks keep off the
    // road and its verges (route_clearance) — a lot the road would cross is
    // trimmed back toward its block's interior, so the frontage still lines
    // the road, and dropped only when no trim clears it. The E-W main street
    // lies on y = 0, the line an E-W road takes through the tile, so such a
    // road runs down the town's spine. Clearance is asked at the WRAPPED tile
    // centre, so every wrap copy lays the town identically. b.k is 1 here:
    // local units are canonical.
    const double wcx = kSqrt3 * (cw + ((r & 1) ? 0.5 : 0.0)), wcy = 1.5 * r;
    const auto clear_of_road = [&](double x, double y, double hw, double hd) {
        if (!roads)
            return true;
        const double xs[3] = { x - hw, x, x + hw }, ys[3] = { y - hd, y, y + hd };
        for (const double xx : xs)
            for (const double yy : ys)
                if (route_clearance(*roads, wcx + xx, wcy + yy) < 0.006)
                    return false;
        return true;
    };
    const auto clear_of_works = [&](double x, double y, double hw, double hd) {
        for (int a = 0; a < n_avoid; ++a)
        {
            const double dx = std::max(0.0, std::fabs(x - avoid[3 * a]) - hw);
            const double dy = std::max(0.0, std::fabs(y - avoid[3 * a + 1]) - hd);
            if (dx * dx + dy * dy < avoid[3 * a + 2] * avoid[3 * a + 2])
                return false;
        }
        return true;
    };
    struct lot
    {
        double x, y;
        float  hw, hd;
        float  d;             ///< Field distance (0 heart, 1 edge).
        std::uint32_t salt;
        std::uint8_t  kind;   ///< 0 block, 1 tower, 2 works hall, 3 landmark, 4 house (outpost)
    };
    // Trim a lot off the road toward one of its corners; false = no fit.
    const auto fit = [&](lot& L) {
        bool ok = clear_of_road(L.x, L.y, L.hw, L.hd);
        for (int t = 0; t < 2 && !ok; ++t)
        {
            const float sc = t == 0 ? 0.66f : 0.42f;
            for (int k = 0; k < 4 && !ok; ++k)
            {
                const float nhw = L.hw * sc, nhd = L.hd * sc;
                const double nx = L.x + ((k & 1) ? 1.0 : -1.0) * (L.hw - nhw);
                const double ny = L.y + ((k & 2) ? 1.0 : -1.0) * (L.hd - nhd);
                if (clear_of_road(nx, ny, nhw, nhd))
                {
                    L.x = nx; L.y = ny; L.hw = nhw; L.hd = nhd;
                    ok = true;
                }
            }
        }
        return ok && clear_of_works(L.x, L.y, L.hw, L.hd);
    };
    const auto field = [&](double x, double y) {
        const double ax = std::fabs(x), ay = std::fabs(y);
        const double hexd = std::max(ax, 0.5 * ax + 0.8660254 * ay) / (0.8660254 * R);
        return static_cast<float>(0.5 * hexd + 0.5 * std::sqrt(x * x + y * y) / R);
    };

    const bool coarse = s_px < 12.0;
    if (coarse)
    {
        // The far page: a pale paved patch with a dark core of massing — how a
        // city reads from orbit — so a scale >= 3 centre is several pixels
        // across where the old density dot stood.
        b.gell(0.0, 0.0, R * 1.20f, R * 1.08f, C_paved * 1.12f, std::min(0.95f, 0.50f + 0.12f * scale), R * 0.30f);
        b.gell(0.0, -0.04, R * 0.66f, R * 0.56f, C_soot * 1.15f, std::min(0.90f, 0.25f + 0.14f * scale), R * 0.25f);
    }
    else
        // Worn ground under the whole town, gone by its edge: the streets and the lots laid
        // over it below are what end the town, so its edge is its own plan and not a disc.
        b.gell(0.0, 0.0, R * 1.04f, R * 0.96f, mix(C_dirt, C_paved, 0.15f * scale) * 0.80f,
               std::min(0.80f, 0.34f + 0.08f * scale), R * 0.50f);
    // A lot's open ground: gardens in a village and round a town's edge, yards and paving
    // toward a city's heart.
    const auto lot_ground = [&](float d, float h) {
        const float built = std::clamp(0.16f * (scale - 1) + 0.75f * (1.0f - d) + 0.35f * (h - 0.5f), 0.0f, 1.0f);
        return mix(mix(C_lawn, C_dirt, 0.35f + 0.4f * h) * 0.66f, C_paved * 0.66f, built);
    };

    std::vector<lot> lots;
    lots.reserve(256);
    if (scale == 1)
    {
        // An outpost: a handful of pitched houses and a barn round a yard.
        const int n = 4 + static_cast<int>(seed % 3u);
        for (int k = 0; k < n; ++k)
        {
            const std::uint32_t s = 0x5E90u + static_cast<std::uint32_t>(k) * 11u;
            const double a = (k + 0.5 * h01(cw, r, s)) * (6.283185307 / n);
            const double rad = k == 0 ? 0.02 : 0.10 + 0.12 * h01(cw, r, s + 1);
            float hw = (k == 0 ? 0.070f : 0.042f) + 0.018f * h01(cw, r, s + 2);
            float hd = (k == 0 ? 0.046f : 0.030f) + 0.010f * h01(cw, r, s + 3);
            if (k != 0 && h01(cw, r, s + 4) > 0.5f)
                std::swap(hw, hd);
            lot L{ q256(static_cast<float>(rad * std::cos(a))), q256(static_cast<float>(rad * std::sin(a))),
                   hw, hd, static_cast<float>(rad / R), 0x5EA0u + static_cast<std::uint32_t>(k), 4 };
            if (fit(L))
                lots.push_back(L);
        }
    }
    else
    {
        const float P = std::max(T.pitch, static_cast<float>(2.6 / std::max(1.0, s_px)));
        const float ox = q256((h01(cw, r, 0x5E70u) - 0.5f) * P * 0.6f);
        const int   n = static_cast<int>(std::ceil(R * 1.2f / P)) + 1;
        const auto half_w = [&](int line) { return line == 0 ? T.main : T.street; };
        const float empty = scale == 2 ? 0.16f : scale == 3 ? 0.08f : 0.04f;
        struct block { double x, y; float hw, hd, d, h; };
        std::vector<block> blocks;
        for (int j = -n; j < n; ++j)
            for (int i = -n; i < n; ++i)
            {
                const double bx0 = ox + i * P + half_w(i), bx1 = ox + (i + 1) * P - half_w(i + 1);
                const double by0 = j * P + half_w(j), by1 = (j + 1) * P - half_w(j + 1);
                const double bcx = 0.5 * (bx0 + bx1), bcy = 0.5 * (by0 + by1);
                const float  bd  = field(bcx, bcy);
                if (bd > 1.25f)
                    continue;
                const std::uint32_t bsalt = static_cast<std::uint32_t>((j + 64) * 131 + (i + 64));
                const float bh = h01(cw * 131 + i, r * 97 + j, 0x5E72u + bsalt);
                if (!coarse && bd < 1.02f + 0.16f * (bh - 0.5f))
                {
                    // The block's streets, then the block itself over them.
                    const float worn = std::clamp(0.80f - 0.36f * bd, 0.34f, 0.80f);
                    b.grect(ox + (i + 0.5) * P, (j + 0.5) * P, P * 0.5 + T.street * 0.5, P * 0.5 + T.street * 0.5,
                            C_paved * 0.82f, worn);
                    blocks.push_back({ bcx, bcy, static_cast<float>(0.5 * (bx1 - bx0)), static_cast<float>(0.5 * (by1 - by0)), bd, bh });
                }
                // A heart tower: one tall block standing back from its block's edges.
                // BL-1711: a metropolis's towers cluster at the heart; a megacity's
                // skyline spreads over a wide core.
                if (T.ftower > 0 && bd < (scale >= 5 ? 0.62f : 0.40f) && bh > (scale >= 5 ? 0.30f : 0.50f))
                {
                    lot L{ bcx, bcy, static_cast<float>((bx1 - bx0) * 0.5 * 0.78),
                           static_cast<float>((by1 - by0) * 0.5 * 0.78), bd, bsalt, 1 };
                    if (fit(L))
                        lots.push_back(L);
                    continue;
                }
                // Otherwise a compact block: one mass, or split into two or
                // four lots of differing height that share their walls.
                const int nx = bh > 0.55f ? 2 : 1, ny = (scale <= 2 || bh < 0.25f) ? 2 : 1;
                const double lw = (bx1 - bx0) / nx, ld = (by1 - by0) / ny;
                for (int v = 0; v < ny; ++v)
                    for (int u = 0; u < nx; ++u)
                    {
                        const std::uint32_t salt = bsalt * 4u + static_cast<std::uint32_t>(v * 2 + u);
                        const double x = bx0 + (u + 0.5) * lw, y = by0 + (v + 0.5) * ld;
                        const float d = field(x, y);
                        if (d > 1.0f + 0.16f * (h01(cw, r, 0x5E86u + salt) - 0.5f))
                            continue;
                        if (h01(cw, r, 0x5E87u + salt) < empty * (1.0f + d))
                            continue; // a yard, a square, a garden
                        lot L{ x, y, static_cast<float>(lw * 0.5 - 0.0015), static_cast<float>(ld * 0.5 - 0.0015),
                               d, salt, 0 };
                        if (fit(L))
                            lots.push_back(L);
                    }
            }
        for (const block& q : blocks)
            b.grect(q.x, q.y, q.hw, q.hd, lot_ground(q.d, q.h), 0.92f);
        // Houses past the last block, each on its own garden: a town thins into its country.
        const int outer = scale >= 5 ? 0 : 6 + 3 * scale;
        for (int k = 0; k < outer && !coarse; ++k)
        {
            const std::uint32_t s = 0x5EB0u + static_cast<std::uint32_t>(k) * 13u;
            const double a = (k + 0.9 * h01(cw, r, s)) * (6.283185307 / outer);
            const double rad = std::min(0.84, R * (1.04 + 0.24 * h01(cw, r, s + 1)));
            float hw = 0.034f + 0.012f * h01(cw, r, s + 2), hd = 0.024f + 0.008f * h01(cw, r, s + 3);
            if (h01(cw, r, s + 4) > 0.5f)
                std::swap(hw, hd);
            lot L{ q256(static_cast<float>(rad * std::cos(a))), q256(static_cast<float>(rad * std::sin(a))),
                   hw, hd, 1.0f, 0x5ED0u + static_cast<std::uint32_t>(k), 4 };
            if (!fit(L))
                continue;
            b.grect(L.x, L.y, L.hw + 0.022, L.hd + 0.022, lot_ground(1.0f, h01(cw, r, s + 5)), 0.60f);
            lots.push_back(L);
        }
        // The works quarter: the ordinary lot nearest a hashed point toward
        // the edge stands a sawtooth hall and the town's chimney stacks.
        const auto nearest = [&](double tx, double ty) {
            int best = -1;
            double bd2 = 1e9;
            for (std::size_t q = 0; q < lots.size(); ++q)
            {
                if (lots[q].kind != 0)
                    continue;
                const double dx = lots[q].x - tx, dy = lots[q].y - ty, d2 = dx * dx + dy * dy;
                if (d2 < bd2) { bd2 = d2; best = static_cast<int>(q); }
            }
            return best;
        };
        if (T.stacks > 0)
        {
            const double th = h01(cw, r, 0x5E88u) * 6.283185307;
            const int w = nearest(0.68 * R * std::cos(th), 0.68 * R * std::sin(th));
            if (w >= 0)
                lots[static_cast<std::size_t>(w)].kind = 2;
        }
        // The landmark at the heart: a town's spire, a city's civic dome (BL-1711).
        if (scale >= 2)
        {
            const int l = nearest(ox + P * 0.5, -P * 0.5);
            if (l >= 0)
                lots[static_cast<std::size_t>(l)].kind = 3;
        }
    }

    // --- The palette: grey and warm-grey stone and concrete, never coloured.
    const rgb pitched[3] = { mix(C_tile, C_concrete_d, 0.70f), rgb{ 96, 97, 100 }, rgb{ 104, 98, 90 } };
    const rgb flat_roof[3] = { rgb{ 196, 190, 176 }, rgb{ 156, 151, 142 }, rgb{ 108, 104, 98 } };
    const rgb walls[4] = { rgb{ 128, 122, 114 }, rgb{ 110, 106, 100 }, mix(C_brick, C_concrete_d, 0.62f) * 0.9f,
                           C_stone_pale * 0.78f };
    const rgb tower_wall = mix(C_glass, C_concrete_d, 0.70f);
    const int dom = static_cast<int>((seed >> 1) % 3u);
    const bool detail = s_px >= 30.0; // roof units: nominal-keyed like `fine` (BL-1244)

    for (const lot& L : lots)
    {
        const float hr = h01(cw, r, 0x5E84u + L.salt);
        const float pick = h01(cw, r, 0x5E85u + L.salt);
        const float central = std::clamp(1.0f - L.d, 0.0f, 1.0f);
        const rgb wall = walls[static_cast<int>(h01(cw, r, 0x5E83u + L.salt) * 4.0f) & 3];
        switch (L.kind)
        {
            case 4: // an outpost house or barn
            {
                const rgb roof = pick < 0.6f ? pitched[dom] : pitched[static_cast<int>(pick * 7.0f) % 3];
                const float h = 0.040f + 0.012f * hr;
                b.gable(L.x, L.y, L.hw, L.hd, h, std::min(0.032f, L.hd * 0.8f), roof, wall);
                b.out.back().storey = k_storey;
                break;
            }
            case 2: // the works hall and its stacks
            {
                b.saw(L.x, L.y, L.hw, L.hd, 0.075f, 3, C_metal * 0.88f, walls[2]);
                const rgb stack = mix(C_brick, C_concrete_d, 0.45f);
                for (int k = 0; k < T.stacks; ++k)
                {
                    const double sx = L.x - L.hw * 0.55 + k * std::min(0.05, L.hw * 0.55);
                    const double sy = L.y - L.hd * 0.55 + (k & 1) * 0.02;
                    b.cyl(sx, sy, 0.024, 0.40 + 0.09 * k + 0.05 * hr, top::open, 0.0, C_soot, stack, 0.0, 0.019);
                }
                break;
            }
            case 3: // the landmark
            {
                const float rr = std::min(L.hw, L.hd);
                if (scale >= 3) // BL-1711: a city and up keep a civic dome; a town a spire
                {
                    b.box(L.x, L.y, L.hw, L.hd, 0.06f + 0.01f * scale, C_stone_pale, C_stone_pale * 0.92f);
                    b.out.back().storey = k_storey;
                    part& dome = b.add(pk::cyl, L.x, L.y - L.hd * 0.1);
                    dome.hw = dome.hd = rr * 0.80f; dome.z0 = 0.06f + 0.01f * scale; dome.h = 0.05f;
                    dome.rh = rr * 0.80f; dome.cap = top::dome;
                    dome.roof = { 140, 150, 146 }; dome.wall = C_stone_pale;
                    dome.attach = true;
                }
                else
                {
                    b.gable(L.x, L.y + L.hd * 0.3, L.hw, L.hd * 0.6, 0.10, 0.05, C_slate, C_stone_pale);
                    // The spire tops out ~0.24: over the town's two storeys, under a city's stacks.
                    b.cyl(L.x - L.hw * 0.4, L.y - L.hd * 0.4, rr * 0.36, 0.24, top::cone,
                          0.14, C_slate, C_stone_pale);
                }
                break;
            }
            case 1: // a heart tower
            {
                const int st = std::max(T.fmax + 1, static_cast<int>(T.ftower * (0.45f + 0.30f * central + 0.25f * hr)));
                const float h = st * k_storey;
                b.box(L.x, L.y, L.hw, L.hd, h, C_concrete * 1.02f, tower_wall);
                b.out.back().storey = k_storey;
                if (h > 0.45f && detail)
                {
                    // A setback crown: the tower's top storeys stepped in.
                    b.box(L.x - L.hw * 0.12, L.y - L.hd * 0.12, L.hw * 0.62f, L.hd * 0.62f, 2 * k_storey,
                          C_concrete * 0.92f, tower_wall, h);
                    b.out.back().storey = k_storey;
                    b.out.back().attach = true;
                }
                break;
            }
            default: // an ordinary block
            {
                const float t = std::pow(central, 1.3f) * (0.45f + 0.55f * hr);
                int st = T.fmin + static_cast<int>(std::lround((T.fmax - T.fmin) * t));
                // The frontage south of the E-W spine stays low: its walls
                // rise over the street (and any road on it) in the one angle.
                if (L.y > 0.0 && L.y - L.hd < T.main + 0.012)
                    st = std::min(st, 2);
                const float h = st * k_storey;
                const bool gabled = scale == 2 ? hr < 0.75f || st <= 1
                                  : scale == 3 ? st <= 2 && L.d > 0.80f && hr < 0.30f // BL-1711: a city is flat-roofed
                                               : st <= 3 && L.d > 0.75f && hr < 0.45f;
                if (gabled)
                {
                    const rgb roof = pick < 0.65f ? pitched[dom] : pitched[static_cast<int>(pick * 7.0f) % 3];
                    b.gable(L.x, L.y, L.hw, L.hd, h * 0.85f, std::min(0.034f, L.hd * 0.7f), roof, wall);
                    b.out.back().storey = k_storey;
                    break;
                }
                const rgb roof = pick < 0.45f ? flat_roof[dom % 2] : flat_roof[static_cast<int>(pick * 9.0f) % 3];
                b.box(L.x, L.y, L.hw, L.hd, h, roof, wall);
                b.out.back().storey = k_storey;
                const float ru = h01(cw, r, 0x5E89u + L.salt);
                if (detail && L.hw > 0.03f && ru > 0.74f)
                {
                    // A roof unit: plant room or stair head, lit on the roof.
                    const double ux = (ru - 0.87f) * 3.0f * L.hw, uy = (hr - 0.5f) * 0.8f * L.hd;
                    b.box(L.x + ux, L.y + uy, L.hw * 0.28f, L.hd * 0.30f, 0.020f,
                          C_concrete * 0.94f, C_concrete_d, h);
                    b.out.back().attach = true;
                }
                break;
            }
        }
    }
}

/// A razed centre: broken walls, rubble, scorched ground. Never roofed.
void form_ruin(builder& b, int cw, int r)
{
    b.gell(0.0, 0.0, 0.52f, 0.46f, C_char, 0.55f, 0.18f);
    for (int k = 0; k < 7; ++k)
    {
        const std::uint32_t s = 0xD400u + static_cast<std::uint32_t>(k) * 7u;
        const double cx = (h01(cw, r, s) - 0.5) * 0.80;
        const double cy = (h01(cw, r, s + 1) - 0.5) * 0.70;
        const float  w  = 0.06f + 0.06f * h01(cw, r, s + 2);
        const float  d  = 0.05f + 0.05f * h01(cw, r, s + 3);
        // A house outline with walls missing: back, sides, maybe the front.
        const float hb = 0.03f + 0.07f * h01(cw, r, s + 4);
        b.box(cx, cy - d, w, 0.012f, hb, C_ruin * 0.8f, C_ruin);
        if (h01(cw, r, s + 5) > 0.35f)
            b.box(cx - w, cy, 0.012f, d, hb * 0.7f, C_ruin * 0.8f, C_ruin);
        if (h01(cw, r, s + 6) > 0.55f)
            b.box(cx + w, cy, 0.012f, d, hb * 0.5f, C_ruin * 0.8f, C_ruin * 0.9f);
        b.heap(cx + w * 0.4, cy + d * 0.8, w * 0.7f, 0.025f, C_ruin * 0.75f);
    }
}

// --- Families --------------------------------------------------------------

extraction_family family_of_target(resource_type t)
{
    switch (t)
    {
        case resource_type::stone:
        case resource_type::sand:
        case resource_type::clay:
        case resource_type::silica:
        case resource_type::regolith:            return extraction_family::quarry;
        case resource_type::petroleum:           return extraction_family::oil_well;
        case resource_type::water:               return extraction_family::water_well;
        case resource_type::timber:              return extraction_family::timber;
        case resource_type::agricultural_produce:
        case resource_type::fibre:               return extraction_family::farm;
        case resource_type::tobacco:
        case resource_type::spices:
        case resource_type::coffee:              return extraction_family::plantation;
        case resource_type::peat:                return extraction_family::peat;
        case resource_type::hides:
        case resource_type::furs:                return extraction_family::trapping;
        default:                                 return extraction_family::mine;
    }
}

/// What a power station runs on, as its look tells it apart.
enum class power_look : std::uint8_t { other, burner, sun, wind };
power_look power_of(const std::string& recipe_name)
{
    if (recipe_name == "coal_power_plant" || recipe_name == "oil_power_plant") return power_look::burner;
    if (recipe_name == "solar_array" || recipe_name == "solar_array_storage") return power_look::sun;
    if (recipe_name == "wind_turbine") return power_look::wind;
    return power_look::other;
}

processing_family family_of_group(const std::string& g)
{
    // ONE BUILDING PER PRODUCT (Ben, 2026-11-11): `g` names a product building now,
    // and each takes the form of the family it always stood in - a Copper Refinery is
    // a foundry, a Computer Works is computers. The Arms Works goods keep the
    // general form they had as one Arms Works.
    struct row { const char* name; processing_family f; };
    static constexpr row rows[] = {
        { "Steel Mill",                processing_family::metal_foundry },
        { "Copper Refinery",           processing_family::metal_foundry },
        { "Bloomery",                  processing_family::metal_foundry },
        { "Toolmaker",                 processing_family::metal_foundry },
        { "Charcoal Works",            processing_family::fuel_production },
        { "Potter's Kiln",             processing_family::construction_materials },
        { "Stonemason",                processing_family::construction_materials },
        { "Sawmill",                   processing_family::construction_materials },
        { "Construction",              processing_family::construction },
        { "Trade Goods Workshop",      processing_family::artisan_goods },
        { "Tannery",                   processing_family::artisan_goods },
        { "Weaver",                    processing_family::artisan_goods },
        { "Food Processor",            processing_family::food_processing },
        { "Hydroponics Bay",           processing_family::food_processing },
        { "Propellant Plant",          processing_family::chemical_works },
        { "Fuel Refinery",             processing_family::refinery },
        { "Power Plant",               processing_family::power_generation },
        { "Silicon Works",             processing_family::computers },
        { "Rare Earth Refinery",       processing_family::computers },
        { "Computer Works",           processing_family::computers },
        { "Machine Works",             processing_family::advanced_fabrication },
        { "Alloy Works",               processing_family::advanced_fabrication },
        { "Spacecraft Assembly Plant", processing_family::advanced_fabrication },
        { "Ordnance Works",            processing_family::advanced_fabrication },
        { "Shipwright",                processing_family::advanced_fabrication },
        { "Water Treatment Plant",     processing_family::welfare_goods },
        { "Consumer Goods Factory",    processing_family::welfare_goods },
        { "Pharmaceutical Lab",        processing_family::welfare_goods },
    };
    for (const row& r : rows)
        if (g == r.name)
            return r.f;
    return processing_family::general;
}

/// Where the one building shown stands: its centre (canonical, from the tile centre)
/// and size.
struct slot { double x, y; float size; };
constexpr slot k_slot{ 0.00, 0.08, 0.84f };

/// Beside a ruin the works step to the tile's south-east.
constexpr slot k_slot_settled{ 0.42, 0.36, 0.50f };

const slot& slot_for(bool settled) { return settled ? k_slot_settled : k_slot; }

/// Vertical screen factor for a geometry (flat: k_flat_vertical; oblique:
/// stepping up to k_tilt_vertical at 45 degrees, then pre-stretched 1/cos).
double vertical_factor(const geometry& g)
{
    const double t = std::clamp((1.0 - g.tilt_sy) / (1.0 - 0.70710678), 0.0, 1.0);
    const double v_screen = k_flat_vertical + (k_tilt_vertical - k_flat_vertical) * t;
    return v_screen / g.tilt_sy;
}

/// The canonical reach of the pass around a window: tiles whose structures
/// (or shadows) can land in it. Shared by the stamp walk and the hash, so the
/// hash covers exactly what the pass reads.
struct reach { int r_lo, r_hi; double wx0, wx1; };
reach window_reach(const bake_source& src, const geometry& g, int px0, int py0, int pw, int ph)
{
    // The window grown by the inverse of one tile's extent: a structure SOUTH
    // of the window rising into it (up), one NORTH whose base or shadow falls
    // in (down), one WEST whose shadow and east lean reach in (right).
    const structure_extent e = installation_extent(g);
    const double wx0 = px0 / g.s - e.right;
    const double wx1 = (px0 + pw) / g.s + e.left;
    const double wy0 = py0 / g.s + g.y_min - e.down;
    const double wy1 = (py0 + ph) / g.s + g.y_min + e.up;
    reach rr;
    rr.r_lo = std::max(0, static_cast<int>(std::floor(wy0 / 1.5)));
    rr.r_hi = std::min(src.gh - 1, static_cast<int>(std::ceil(wy1 / 1.5)));
    rr.wx0 = wx0; rr.wx1 = wx1;
    return rr;
}

/// The cardinal water direction from a port's tile (most-water axis), or
/// (0, 1) when it has none — a port inland of the snapshot still faces south.
void water_dir(const bake_source& src, int cw, int r, int& wx, int& wy)
{
    double sx = 0, sy = 0;
    const bool odd = (r & 1) != 0;
    // Pointy-top offset neighbours (odd rows shift right).
    const int dcs_even[6][2] = { {1,0}, {-1,0}, {0,-1}, {-1,-1}, {0,1}, {-1,1} };
    const int dcs_odd [6][2] = { {1,0}, {-1,0}, {1,-1}, {0,-1}, {1,1}, {0,1} };
    const auto& d = odd ? dcs_odd : dcs_even;
    for (int k = 0; k < 6; ++k)
    {
        const int nr = r + d[k][1];
        if (nr < 0 || nr >= src.gh)
            continue;
        const int nc = ((cw + d[k][0]) % src.gw + src.gw) % src.gw;
        const std::size_t j = static_cast<std::size_t>(nr) * src.gw + nc;
        if (src.cls[j] != static_cast<std::uint8_t>(bake_source::tile_class::water))
            continue;
        // Neighbour centre offset, canonical: its column plus its row's shift,
        // minus ours.
        sx += (d[k][0] + ((nr & 1) ? 0.5 : 0.0) - (odd ? 0.5 : 0.0)) * kSqrt3;
        sy += d[k][1] * 1.5;
    }
    if (std::fabs(sx) < 1e-9 && std::fabs(sy) < 1e-9)
    {
        wx = 0; wy = 1;
        return;
    }
    if (std::fabs(sx) >= std::fabs(sy)) { wx = sx > 0 ? 1 : -1; wy = 0; }
    else                                 { wx = 0; wy = sy > 0 ? 1 : -1; }
}

} // namespace

// =============================================================================
// Snapshot
// =============================================================================

void extract_installations(const world& w, entity_id body, const recipe_registry* reg,
                           bake_source& s)
{
    const std::size_t n = static_cast<std::size_t>(s.gw) * s.gh;
    s.inst.of_tile.assign(n, -1);
    s.inst.list.clear();
    if (n == 0)
        return;

    const auto raster_of = [&](entity_id tile) -> long long {
        const auto it = w.tiles.find(tile);
        if (it == w.tiles.end() || it->second.body != body)
            return -1;
        const tile_component& t = it->second;
        if (t.grid_x < 0 || t.grid_x >= s.gw || t.grid_y < 0 || t.grid_y >= s.gh)
            return -1;
        const std::size_t i = static_cast<std::size_t>(t.grid_y) * s.gw + t.grid_x;
        const auto c = static_cast<bake_source::tile_class>(s.cls[i]);
        // Survey mask: nothing on a masked tile is recorded, so a rival's works
        // cannot leak through the lock fill.
        if (c != bake_source::tile_class::land && c != bake_source::tile_class::water)
            return -1;
        return static_cast<long long>(i);
    };
    const auto slot_of = [&](std::size_t i) -> std::size_t {
        if (s.inst.of_tile[i] < 0)
        {
            s.inst.of_tile[i] = static_cast<std::int32_t>(s.inst.list.size());
            s.inst.list.emplace_back();
        }
        return static_cast<std::size_t>(s.inst.of_tile[i]);
    };

    // --- Buildings: grouped per tile into stacks ---------------------------
    struct rec { std::size_t tile; entity_id id; const building_component* b; };
    std::vector<rec> recs;
    recs.reserve(w.buildings.size());
    for (const auto& [bid, bc] : w.buildings)
    {
        const long long i = raster_of(bc.tile);
        if (i >= 0)
            recs.push_back({ static_cast<std::size_t>(i), bid, &bc });
    }
    // Ascending (tile, id): stacks then appear in order of their LOWEST member,
    // so stack 0 is the dominant one — placement_rules::stack_members' order.
    std::sort(recs.begin(), recs.end(), [](const rec& a, const rec& b) {
        return a.tile != b.tile ? a.tile < b.tile : a.id < b.id;
    });
    for (std::size_t a = 0; a < recs.size();)
    {
        std::size_t e = a;
        while (e < recs.size() && recs[e].tile == recs[a].tile)
            ++e;
        struct stk { building_type type; resource_type target; const std::string* product;
                     const building_component* rep; bool all_building; entity_id rep_id; int sum, tier; };
        std::vector<stk> stacks;
        for (std::size_t k = a; k < e; ++k)
        {
            const building_component& bc = *recs[k].b;
            // stack_members' grouping: (type, target), target only for extraction -
            // and, A METHOD IS A BUILDING (Ben, 2026-12-17), a processing stack is one
            // method: a Steel Mill, a Bessemer Converter and a Copper Refinery on one tile
            // stand as three structures, never folded into the oldest one's.
            const bool ext = bc.type == building_type::extraction_site;
            const recipe* prc = (bc.type == building_type::processing_facility && reg)
                                    ? reg->get_recipe(bc.recipe) : nullptr;
            const std::string* product = prc ? &prc->name : nullptr;
            // A building's levels: one, and none while it is a site. (PRODUCTION.md § Building
            // levels: a level is a building's worth, so a stack counts as its members' sum.)
            const int level = bc.ticks_remaining > 0 ? 0 : 1;
            bool found = false;
            for (stk& st : stacks)
                if (st.type == bc.type && (!ext || st.target == bc.target_resource)
                    && (st.product == product || (st.product && product && *st.product == *product)))
                {
                    st.all_building = st.all_building && bc.ticks_remaining > 0;
                    if (level > 0 && st.sum == 0) // the first finished one stands for a site
                    { st.rep = &bc; st.rep_id = recs[k].id; }
                    st.sum += level;
                    found = true;
                    break;
                }
            if (!found)
                stacks.push_back({ bc.type, bc.target_resource, product, &bc, bc.ticks_remaining > 0,
                                   recs[k].id, level, prc ? reg->building_tier(bc.recipe) : 1 });
        }
        // The building with the most levels is the one shown.
        std::stable_sort(stacks.begin(), stacks.end(), [](const stk& x, const stk& y) {
            return x.sum != y.sum ? x.sum > y.sum : x.tier > y.tier; });
        tile_installation& ti = s.inst.list[slot_of(recs[a].tile)];
        ti.n_stacks = static_cast<std::uint8_t>(
            std::min<std::size_t>(stacks.size(), tile_installation::k_max_stacks));
        for (int j = 0; j < ti.n_stacks; ++j)
        {
            const stk& st = stacks[static_cast<std::size_t>(j)];
            stamp_key key;
            // A stack stands as scaffolding only while EVERY member is still a
            // site: once one is finished the structure stands.
            key.subject = st.all_building ? stamp_subject::scaffold : stamp_subject::building;
            key.type    = static_cast<std::uint8_t>(st.type);
            if (st.type == building_type::extraction_site)
                key.family = static_cast<std::uint8_t>(family_of_target(st.target));
            else if (st.type == building_type::processing_facility)
            {
                const recipe* rc = reg ? reg->get_recipe(st.rep->recipe) : nullptr;
                key.family = static_cast<std::uint8_t>(
                    rc ? family_of_group(rc->group) : processing_family::general);
                if (rc && static_cast<processing_family>(key.family) == processing_family::power_generation)
                    key.scale = static_cast<std::uint8_t>(power_of(rc->name));
            }
            ti.stacks[j] = key;
            ti.rep[j]    = st.rep_id;
        }
        a = e;
    }

    // --- Population centres ------------------------------------------------
    std::vector<entity_id> centres;
    centres.reserve(w.population_centres.size());
    for (const auto& [pid, pc] : w.population_centres)
        centres.push_back(pid);
    std::sort(centres.begin(), centres.end()); // lowest id wins a shared tile
    for (const entity_id pid : centres)
    {
        const auto tit = w.population_centre_tile.find(pid);
        if (tit == w.population_centre_tile.end())
            continue;
        const long long i = raster_of(tit->second);
        if (i < 0)
            continue;
        tile_installation& ti = s.inst.list[slot_of(static_cast<std::size_t>(i))];
        if (ti.settlement.subject != stamp_subject::none)
            continue;
        const population_centre_component& pc = w.population_centres.at(pid);
        ti.settlement.subject = pc.razed ? stamp_subject::ruin : stamp_subject::settlement;
        ti.settlement.scale   = static_cast<std::uint8_t>(std::clamp(pc.scale, 1, 5));
        if (!pc.razed) // a settled tile always looks like its town (Ben, 2026-12-20)
            ti.n_stacks = 0;
    }
}

// =============================================================================
// The pass
// =============================================================================

namespace {

/// The ruled look of a building (RENDERING.md § Installations); none: its own silhouette.
towns::work work_of(const stamp_key& k)
{
    using towns::work;
    if (k.subject != stamp_subject::building)
        return work::none;
    const auto bt = static_cast<building_type>(k.type);
    if (bt == building_type::extraction_site)
        switch (static_cast<extraction_family>(k.family))
        {
        case extraction_family::mine:       return work::pit;
        case extraction_family::quarry:     return work::quarry;
        case extraction_family::oil_well:   return work::oil;
        case extraction_family::water_well: return work::water;
        case extraction_family::timber:     return work::timber;
        case extraction_family::farm:       return work::farm;
        case extraction_family::plantation: return work::plantation;
        case extraction_family::peat:       return work::peat;
        case extraction_family::trapping:   return work::trapping;
        default:                            return work::none;
        }
    switch (bt) // BL-1962: every other type has its look too
    {
    case building_type::port:                      return work::port;
    case building_type::launchpad:                 return work::launchpad;
    case building_type::inland_logistics_hub:      return work::depot;
    case building_type::military_base:             return work::base;
    case building_type::research_institute:        return work::research;
    case building_type::schooling:                 return work::school;
    case building_type::university:                return work::university;
    case building_type::planetary_marketplace:     return work::market;
    case building_type::railway_station:           return work::rail;
    case building_type::airbase:                   return work::airbase;
    case building_type::bunker:                    return work::bunker;
    case building_type::astronaut_training_centre: return work::astro;
    case building_type::orbital_defence_battery:   return work::battery;
    case building_type::missile_silo:              return work::silo;
    case building_type::centre_works:              return work::centre_works;
    default: break;
    }
    if (bt != building_type::processing_facility)
        return work::none;
    switch (static_cast<processing_family>(k.family))
    {
    case processing_family::fuel_production:      return work::fuel;
    case processing_family::construction:         return work::construction;
    case processing_family::chemical_works:       return work::chemical;
    case processing_family::refinery:             return work::refinery;
    case processing_family::computers:            return work::computers;
    case processing_family::advanced_fabrication: return work::fabrication;
    case processing_family::metal_foundry: return work::smelter;
    case processing_family::construction_materials: case processing_family::artisan_goods: return work::brick_works;
    case processing_family::general: case processing_family::food_processing: case processing_family::welfare_goods: return work::sheds;
    case processing_family::power_generation:
        switch (static_cast<power_look>(k.scale))
        {
        case power_look::burner: return work::cooling;
        case power_look::sun:    return work::panels;
        case power_look::wind:   return work::turbines;
        default:                 return work::fusion;
        }
    default: return work::none;
    }
}

} // namespace

// Its side tiers, rivers, set, settlement and works.
bool tile_drawing(const bake_source& src, std::size_t i, tile_assets::drawing& d)
{
    if (i >= src.cls.size() || src.set.size() != src.cls.size()
        || src.cls[i] != static_cast<std::uint8_t>(bake_source::tile_class::land))
        return false;
    std::uint8_t tiers[6];
    tile_side_tiers(src, i, tiers);
    const std::int32_t li = i < src.inst.of_tile.size() ? src.inst.of_tile[i] : -1;
    int scale = 0;
    bool works = false;
    if (li >= 0)
    {
        const tile_installation& ti = src.inst.list[static_cast<std::size_t>(li)];
        if (ti.settlement.subject == stamp_subject::ruin)
            return false;
        if (ti.settlement.subject == stamp_subject::settlement)
            scale = std::clamp<int>(ti.settlement.scale, 1, 5);
        else
            works = ti.n_stacks > 0 && work_of(ti.stacks[0]) != towns::work::none;
    }
    const std::uint8_t set = src.set[i]; // the tile's own set: its drawing is its ground, as the bake paints it
    const std::uint8_t rivers = (i < src.river_in.size() ? src.river_in[i] : 0) | (i < src.river_out.size() ? src.river_out[i] : 0);
    return tile_assets::plan_drawing(tiers, rivers, set, scale, works, d);
}

namespace
{

/// The 3D ground's plan of raster tile @p i, tile-relative; false where the tile stands
/// nothing with a look by ground. A pure function of the source, so the ground pass, the
/// mesh, the trees and the height field each lay the same town.
bool tile_plan(const bake_source& src, std::size_t i, towns::plan& out)
{
    const std::int32_t li = i < src.inst.of_tile.size() ? src.inst.of_tile[i] : -1;
    tile_assets::drawing drawn;
    const bool has_drawing = tile_drawing(src, i, drawn);
    if (li < 0 || src.set.size() != src.cls.size())
    {
        if (!has_drawing)
            return false;
        tile_assets::lay(out, drawn);
        return true;
    }
    const tile_installation& ti = src.inst.list[static_cast<std::size_t>(li)];
    const int cw = static_cast<int>(i % static_cast<std::size_t>(src.gw)), r = static_cast<int>(i / static_cast<std::size_t>(src.gw));
    const std::uint32_t seed = static_cast<std::uint32_t>(h01(cw, r, 0x70B4u) * 16777216.0f) * 2654435761u + 7u;
    towns::country land;
    land.set = src.set[i];
    if (static_cast<terrain_landform>(src.landform[i]) == terrain_landform::mountain && !towns::airless(land.set))
        land.set = sets::k_crags; // a town on a mountain is a hill town, whatever grows below it
    const std::uint8_t rivers = (i < src.river_in.size() ? src.river_in[i] : 0) | (i < src.river_out.size() ? src.river_out[i] : 0);
    towns::path mouths;
    for (int side = 0; side < 6; ++side)
    {
        const hex_neighbors::coord nb = hex_neighbors::neighbour(cw, r, side);
        if (nb.gy >= 0 && nb.gy < src.gh)
            if (const std::size_t j = static_cast<std::size_t>(nb.gy) * src.gw + ((nb.gx % src.gw) + src.gw) % src.gw;
                src.cls[j] == static_cast<std::uint8_t>(bake_source::tile_class::water))
                land.sea |= static_cast<std::uint8_t>(1u << side);
        if (rivers >> side & 1)
            mouths.push_back({ 0.866f * std::cos(towns::kit::heading(side)), 0.866f * std::sin(towns::kit::heading(side)) });
    }
    // A river bends from side to side about the middle; one that ends here ends there.
    for (std::size_t a = 0; a < mouths.size(); ++a)
    {
        const towns::vec m = mouths[a], n = mouths.size() > 1 ? mouths[(a + 1) % mouths.size()] : towns::vec{};
        towns::path q;
        for (int k = 0; k <= 8; ++k)
        {
            const float t = k / 8.0f;
            q.push_back({ (1 - t) * (1 - t) * m.x + t * t * n.x, (1 - t) * (1 - t) * m.y + t * t * n.y });
        }
        land.rivers.push_back(std::move(q));
        if (mouths.size() == 2)
            break;
    }
    if (has_drawing && !drawn.plot)
        tile_assets::lay(out, drawn);
    if (ti.settlement.subject == stamp_subject::settlement)
    {
        if (drawn.town)
            return true; // the settlement's own layer
        if (i < src.route_first.size() && src.route_first[i] >= 0)
            for (int k = 0; k < src.route_count[i]; ++k)
            {
                const route_piece& q = src.route_pieces[static_cast<std::size_t>(src.route_first[i]) + k];
                if (q.tier & 0x80u)
                    continue;
                towns::path way;
                for (int n = 0; n < route_piece::k_pts; ++n)
                    way.push_back({ q.x[n], q.y[n] });
                land.roads.push_back(std::move(way));
            }
        towns::settle(out, land, ti.settlement.scale, seed);
        return true;
    }
    if (ti.n_stacks == 0)
        return false;
    const towns::work w = work_of(ti.stacks[0]);
    if (w == towns::work::none)
        return false;
    if (has_drawing && drawn.plot)
    {
        // BL-1957: the works stands in the plot its road layout's drawing leaves it.
        tile_assets::lay(out, drawn);
        if (!tile_assets::raise_on_plot(out, land, w, seed, drawn))
            towns::raise(out, land, w, seed, drawn.bx, drawn.by, 0.6f);
        return true;
    }
    if (has_drawing)
        return true; // works with no look of its own on a drawn tile: the drawing alone
    const road_plan plan = tile_road_plan(src, i);
    // BL-1957: a works with its authored assets stands in its set's plot, its front to the road.
    if (ti.settlement.subject != stamp_subject::ruin)
    {
        const float ox = plan.roaded ? static_cast<float>(plan.kx) : 0.0f, oy = plan.roaded ? static_cast<float>(plan.ky) : 0.0f;
        const float k = plan.roaded ? static_cast<float>(plan.scale) : 1.0f;
        const float fx = plan.roaded ? static_cast<float>(-plan.fx) : 0.0f, fy = plan.roaded ? static_cast<float>(-plan.fy) : 1.0f;
        if (tile_assets::raise(out, land, w, seed, ox, oy, k, fx, fy))
            return true;
    }
    if (ti.settlement.subject == stamp_subject::ruin)
        towns::raise(out, land, w, seed, 0.42f, 0.36f, 0.45f);
    else if (plan.roaded)
        towns::raise(out, land, w, seed, static_cast<float>(plan.kx), static_cast<float>(plan.ky), static_cast<float>(plan.scale));
    else
        towns::raise(out, land, w, seed, 0.0f, 0.0f, 1.0f);
    return true;
}

/// Every instance and part tile (@p c unwrapped, @p r) stands — its pad, its
/// settlement or ruin, its stack structures — appended for the painter's sort.
/// The pass and the partial re-bake's bounds (installation_tile_bounds) build
/// a tile identically through this one function.
void build_tile(const bake_source& src, const geometry& g, const bake_params& p, int c, int r,
                bool fine, std::vector<part>& parts, std::vector<instance>& inst)
{
    const double odd = (r & 1) ? 0.5 : 0.0;
    const int cw = ((c % src.gw) + src.gw) % src.gw;
    const std::size_t i = static_cast<std::size_t>(r) * src.gw + cw;
    const std::int32_t li = src.inst.of_tile[i];
    if (li < 0 && p.standing)
        return;
    static const tile_installation k_bare{};
    const tile_installation& ti = li >= 0 ? src.inst.list[static_cast<std::size_t>(li)] : k_bare;
    // Hashes on the WRAPPED coordinate, positions on the UNWRAPPED centre.
    const double hx = kSqrt3 * (c + odd);
    const double hy = 1.5 * r;
    const double lift = src.height[i] * g.lift;
    // BL-1253: THE ROADED VARIANT. One plan, shared with the route pass
    // (route_paint.hpp tile_road_plan): where a road meets these works, the
    // cluster steps to the tile's free side and shrinks, the road bends round
    // it, and a forecourt apron stands where the road arrives.
    const road_plan plan = tile_road_plan(src, i);
    const double ckx = plan.roaded ? plan.kx : 0.0, cky = plan.roaded ? plan.ky : 0.0;
    const float  csc = plan.roaded ? static_cast<float>(plan.scale) : 1.0f;

    const auto begin_instance = [&](double sy, double sx, int tie) {
        instance in;
        in.sort_y = sy; in.sort_x = sx; in.tie = tie; in.lift = lift;
        in.first = parts.size();
        inst.push_back(in);
    };
    const auto end_instance = [&]() { inst.back().count = parts.size() - inst.back().first; };

    // The 3D ground lays a town, and a work with a look by ground, by its plan: here its paint
    // alone (installation_solids hands over what stands).
    bool planned = false;
    if (!p.standing)
    {
        towns::plan tp;
        planned = tile_plan(src, i, tp);
        if (planned)
        {
            begin_instance(hy - 8.0, hx, 0);
            for (const towns::paint& q : tp.ground)
            {
                part t;
                t.k = q.kind == towns::paint::blob ? pk::gblob : q.kind == towns::paint::line ? pk::gline : q.kind == towns::paint::image ? pk::gimage : pk::gquad;
                t.img = q.img;
                t.x = hx + q.x; t.y = hy + q.y; t.x2 = hx + q.x2; t.y2 = hy + q.y2;
                t.hw = q.hw; t.hd = q.hd; t.w = 2.0f * q.hw; t.rot = q.rot; t.z0 = q.phase; t.rh = q.rough;
                t.feather = q.feather; t.alpha = q.alpha; t.roof = { q.c.r, q.c.g, q.c.b };
                if (t.k != pk::gimage && t.roof.g > t.roof.r) // greens sit among the country's, which are darker than a roof's
                    t.roof = t.roof * 0.74f;
                t.cast = t.inked = false;
                t.wet = src.set[i] == sets::k_pools;
                t.tint = tp.tint ? q.tint : 0.0f;
                t.flip = q.flip;
                t.hexclip = q.hexclip;
                if (q.hexclip) // a drawing is the tile's ground: it covers whatever the ground holds
                    t.wet = true;
                parts.push_back(t);
            }
            end_instance();
            if (ti.settlement.subject != stamp_subject::ruin)
                return;
        }
        if (li < 0)
            return;
    }

    // The pad: cleared ground under the works, so a tile with something
    // on it reads as WORKED at distance (footprint contrast).
    if (ti.n_stacks > 0 && ti.settlement.subject == stamp_subject::none)
    {
        begin_instance(hy - 9.0, hx, 0); // pads sort first: ground
        builder pb{ parts, hx, hy, 1.0f, 1.0f, fine };
        const float pr = (0.66f + 0.06f * (ti.n_stacks - 1)) * csc;
        pb.gell(ckx, cky + 0.10 * csc, pr * 1.12f, pr * 0.92f, C_dirt, 0.58f, 0.26f * csc);
        if (plan.roaded)
        {
            // The forecourt / yard / loading apron the road arrives at, in the
            // dominant stack's material: a yard of packed dirt for extraction,
            // a concrete apron for works that load and ship, paving otherwise.
            const stamp_key& k0 = ti.stacks[0];
            const auto bt = static_cast<building_type>(k0.type);
            const rgb apron = bt == building_type::extraction_site ? C_dirt * 1.08f
                            : (bt == building_type::processing_facility || bt == building_type::port
                               || bt == building_type::inland_logistics_hub
                               || bt == building_type::launchpad || bt == building_type::military_base)
                                  ? C_concrete * 0.92f
                                  : C_paved;
            // A hard-standing rectangle, wider than it is deep, its far edge
            // on the road.
            pb.grect(plan.apx, plan.apy, 0.24f * csc, 0.13f * csc, apron, 0.88f);
        }
        end_instance();
    }

    // Slots the stack structures take — a settlement's blocks keep off
    // them, and on a settled tile the works step aside to its edge.
    const bool settled = ti.settlement.subject != stamp_subject::none;
    double avoid[9];
    int    n_avoid = 0;
    const int ns = ti.n_stacks;
    for (int j = 0; j < ns; ++j)
    {
        const slot& sl = slot_for(settled);
        avoid[3 * n_avoid]     = sl.x;
        avoid[3 * n_avoid + 1] = sl.y;
        avoid[3 * n_avoid + 2] = sl.size * 0.80;
        ++n_avoid;
    }

    if (ti.settlement.subject == stamp_subject::settlement)
    {
        // Each block is its own instance, so blocks interleave
        // back-to-front with the stack structures on the tile.
        std::vector<part> blocks;
        builder sb{ blocks, hx, hy, 1.0f, 1.0f, fine };
        form_settlement(sb, ti.settlement.scale,
                        static_cast<std::uint32_t>(h01(cw, r, 0x5E7Au) * 65535.0f),
                        cw, r, avoid, n_avoid, nominal_s(g), &src);
        for (std::size_t q = 0; q < blocks.size(); ++q)
        {
            const part& bp = blocks[q];
            if (bp.attach && q > 0)
            {
                // BL-1258: a roof unit / setback rides its block's instance.
                parts.push_back(bp);
                end_instance();
                continue;
            }
            const bool ground = is_paint(bp.k);
            // Ground parts lie in the order the form lays them, streets under lots.
            begin_instance(ground ? hy - 8.0 : bp.y + bp.hd, ground ? hx : bp.x, 10 + static_cast<int>(q));
            parts.push_back(bp);
            end_instance();
        }
    }
    else if (ti.settlement.subject == stamp_subject::ruin)
    {
        std::vector<part> bits;
        builder rb{ bits, hx, hy, 1.0f, 1.0f, fine };
        form_ruin(rb, cw, r);
        for (std::size_t q = 0; q < bits.size(); ++q)
        {
            const part& bp = bits[q];
            const bool ground = is_paint(bp.k);
            begin_instance(ground ? hy - 8.0 : bp.y + bp.hd, bp.x, 10 + static_cast<int>(q));
            parts.push_back(bp);
            end_instance();
        }
    }

    for (int j = 0; j < ns && !planned; ++j)
    {
        const stamp_key& key = ti.stacks[j];
        const slot& sl = slot_for(settled);
        const std::uint32_t seed = static_cast<std::uint32_t>(
            h01(cw, r, 0xB1D0u + static_cast<std::uint32_t>(j)) * 16777216.0f);
        const double ax = hx + ckx + sl.x * csc, ay = hy + cky + sl.y * csc;
        const float  ssz = sl.size * csc;
        // Ground features (fields, pits, yards) of a form sort as
        // ground; the standing structure sorts at its slot's front.
        std::vector<part> fp;
        builder b{ fp, ax, ay, ssz, (seed & 0x100u) ? -1.0f : 1.0f, fine };

        const authored_stamp* art = p.stamps ? p.stamps->find(key) : nullptr;
        if (art)
        {
            // The authored half of the seam: a raster replaces the
            // procedural form for this key. Drawn as a ground-anchored
            // sprite in the same instance order.
            // (No sheet ships yet; see stamp_sheet.)
            begin_instance(ay + ssz * 0.6, ax, 1 + j);
            end_instance();
            // Blit below, in the draw loop, keyed by this instance's tie.
            inst.back().tie = -(1 + j) * 1000 - static_cast<int>(art - p.stamps->stamps.data());
            continue;
        }

        if (key.subject == stamp_subject::scaffold)
            form_scaffold(b, seed);
        else
        {
            const auto bt = static_cast<building_type>(key.type);
            if (bt == building_type::extraction_site)
                form_extraction(b, static_cast<extraction_family>(key.family), seed);
            else if (bt == building_type::processing_facility)
                form_processing(b, static_cast<processing_family>(key.family), seed);
            else if (bt == building_type::port)
            {
                int wx = 0, wy = 1;
                water_dir(src, cw, r, wx, wy);
                form_port(b, wx, wy);
            }
            else
                form_other(b, bt, seed);
        }
        // Ground parts first (as one ground instance), standing parts after.
        begin_instance(hy - 7.0 + 0.01 * j, ax, 2 + j);
        for (const part& q : fp)
            if (is_paint(q.k))
                parts.push_back(q);
        end_instance();
        begin_instance(ay + ssz * 0.55, ax, 5 + j);
        for (const part& q : fp)
            if (!is_paint(q.k))
                parts.push_back(q);
        end_instance();
    }
}

} // namespace


void stamp_installations(const bake_source& src, const geometry& g, const bake_params& p,
                         int px0, int py0, int pw, int ph, std::uint32_t* out,
                         const std::uint8_t* tag,
                         void (*between)(void*), void* between_ctx, const std::uint8_t* cover, const std::uint8_t* wet)
{
    const auto run_between = [&]() { if (between) between(between_ctx); };
    if (src.inst.list.empty() || src.inst.of_tile.size() != src.cls.size())
    {
        run_between();
        return;
    }

    raster R;
    R.out = out; R.tag = tag; R.pw = pw; R.ph = ph; R.px0 = px0; R.py0 = py0;
    R.cover = cover; R.wet = wet;
    R.W = std::max(1, g.W);

    view v;
    v.s = g.s; v.ss = g.ss; v.y_min = g.y_min; v.px0 = px0; v.py0 = py0;
    v.vz = vertical_factor(g);
    v.sh = k_shear * v.vz * g.tilt_sy; // the lean is a screen-space cue: unstretched

    const reach rr = window_reach(src, g, px0, py0, pw, ph);
    const bool fine = nominal_s(g) >= 30.0; // nominal: a 2x bake must not switch detail on (BL-1244)

    std::vector<part>     parts;
    std::vector<instance> inst;
    parts.reserve(512);

    for (int r = rr.r_lo; r <= rr.r_hi; ++r)
    {
        const double odd = (r & 1) ? 0.5 : 0.0;
        const int c_lo = static_cast<int>(std::floor(rr.wx0 / kSqrt3 - odd)) - 1;
        const int c_hi = static_cast<int>(std::ceil (rr.wx1 / kSqrt3 - odd)) + 1;
        for (int c = c_lo; c <= c_hi; ++c)
            build_tile(src, g, p, c, r, fine, parts, inst);
    }
    if (inst.empty())
    {
        run_between();
        return;
    }

    // Painter's order: ground first, then back (north) to front (south). The
    // sort key is the UNWRAPPED position, so a wrap copy orders identically.
    std::stable_sort(inst.begin(), inst.end(), [](const instance& a, const instance& b) {
        if (a.sort_y != b.sort_y) return a.sort_y < b.sort_y;
        if (a.sort_x != b.sort_x) return a.sort_x < b.sort_x;
        return a.tie < b.tie;
    });

    // 1. Ground parts (pads, fields, pits) — every instance that is ground.
    const auto is_ground = [&](const instance& in) {
        for (std::size_t q = in.first; q < in.first + in.count; ++q)
            if (!is_paint(parts[q].k))
                return false;
        return in.count > 0;
    };
    for (const instance& in : inst)
        if (is_ground(in))
            for (std::size_t q = in.first; q < in.first + in.count; ++q)
            {
                R.keep = parts[q].k < pk::gline ? 0 : parts[q].wet ? 1 : 2;
                draw_part(R, v, in.lift, parts[q], mode::colour);
            }
    R.keep = 0;

    // 1b. Roads and sea lanes (BL-1253): over the ground, under the rest.
    run_between();
    // The 3D ground stands the structures up as geometry (BL-1670): no shadow, no standing
    // part is painted - installation_solids hands them over instead.
    if (!p.standing)
        return;

    // 2. Shadows: one union over every standing part, applied once — two
    // overlapping shadows never double-darken.
    R.shadow.assign(static_cast<std::size_t>(pw) * ph, 0.0f);
    for (const instance& in : inst)
        for (std::size_t q = in.first; q < in.first + in.count; ++q)
            draw_part(R, v, in.lift, parts[q], mode::shadow);
    for (std::size_t q = 0; q < R.shadow.size(); ++q)
    {
        const float sh = R.shadow[q];
        if (sh <= 0.0f || !tag[q])
            continue;
        const float m = 1.0f - k_shadow_dark * std::min(1.0f, sh);
        std::uint32_t& d = out[q];
        d = palette::col32(static_cast<int>(palette::col_r(d) * m * 0.97f),
                           static_cast<int>(palette::col_g(d) * m * 0.99f),
                           static_cast<int>(palette::col_b(d) * m), 255);
    }

    // 3. Standing structures, back to front.
    for (const instance& in : inst)
    {
        if (in.tie <= -1000)
        {
            // Authored stamp: bilinear-free nearest blit, alpha = coverage.
            const int idx = (-in.tie) % 1000;
            const authored_stamp& a = p.stamps->stamps[static_cast<std::size_t>(idx)];
            if (a.w <= 0 || a.h <= 0 || a.px.size() < static_cast<std::size_t>(a.w) * a.h)
                continue;
            // The instance's anchor is its sort position (slot front).
            const double wcan = a.width_canonical;
            const double hcan = wcan * a.h / a.w;
            const pt base = proj(v, in.lift, in.sort_x, in.sort_y, 0.0);
            const float sw = static_cast<float>(wcan * v.s);
            const float shp = static_cast<float>(hcan * v.s * v.vz);
            const float ox = base.x - q256(a.anchor_x * sw), oy = base.y - q256(a.anchor_y * shp);
            for (int y = std::max(0, static_cast<int>(oy)); y < std::min(ph, static_cast<int>(oy + shp) + 1); ++y)
                for (int x = std::max(0, static_cast<int>(ox)); x < std::min(pw, static_cast<int>(ox + sw) + 1); ++x)
                {
                    const int sx = std::clamp(static_cast<int>((x + 0.5f - ox) / sw * a.w), 0, a.w - 1);
                    const int sy = std::clamp(static_cast<int>((y + 0.5f - oy) / shp * a.h), 0, a.h - 1);
                    const std::uint32_t c = a.px[static_cast<std::size_t>(sy) * a.w + sx];
                    const float al = palette::col_a(c) / 255.0f;
                    if (al > 0.0f)
                        put(R, x, y, { static_cast<float>(palette::col_r(c)),
                                       static_cast<float>(palette::col_g(c)),
                                       static_cast<float>(palette::col_b(c)) }, al, false);
                }
            continue;
        }
        if (is_ground(in))
            continue;
        // Per part: its ink then its faces, so every member outlines itself
        // over whatever stands behind it.
        for (std::size_t q = in.first; q < in.first + in.count; ++q)
        {
            draw_part(R, v, in.lift, parts[q], mode::ink);
            draw_part(R, v, in.lift, parts[q], mode::colour);
        }
    }
}

bool installation_tile_bounds(const bake_source& src, const geometry& g, const bake_params& p,
                              int c, int r, int& x0, int& y0, int& x1, int& y1)
{
    if (src.gw <= 0 || r < 0 || r >= src.gh || src.inst.of_tile.size() != src.cls.size())
        return false;
    const std::size_t i = static_cast<std::size_t>(r) * src.gw + ((c % src.gw) + src.gw) % src.gw;
    if (src.inst.of_tile[i] < 0 && (p.standing || !tile_drawn(src, i)))
        return false;
    // A raster window around the tile one canonical unit wider than the
    // pass's own reach every way: a primitive touching its border means the
    // form outgrew the extent, and the caller is told to fall back.
    const structure_extent e = installation_extent(g);
    const double hx = kSqrt3 * (c + ((r & 1) ? 0.5 : 0.0)), hy = 1.5 * r;
    const int wx0 = static_cast<int>(std::floor((hx - e.left - 1.0) * g.s));
    const int wx1 = static_cast<int>(std::ceil ((hx + e.right + 1.0) * g.s));
    const int wy0 = static_cast<int>(std::floor((hy - e.up - 1.0 - g.y_min) * g.s));
    const int wy1 = static_cast<int>(std::ceil ((hy + e.down + 1.0 - g.y_min) * g.s));
    raster R;
    R.bounds = true;
    R.pw = wx1 - wx0; R.ph = wy1 - wy0; R.px0 = wx0; R.py0 = wy0;
    R.W = std::max(1, g.W);
    view v;
    v.s = g.s; v.ss = g.ss; v.y_min = g.y_min; v.px0 = wx0; v.py0 = wy0;
    v.vz = vertical_factor(g);
    v.sh = k_shear * v.vz * g.tilt_sy;
    const bool fine = nominal_s(g) >= 30.0;
    std::vector<part>     parts;
    std::vector<instance> inst;
    build_tile(src, g, p, c, r, fine, parts, inst);
    for (const instance& in : inst)
    {
        if (in.tie <= -1000 && p.stamps)
        {
            // An authored sprite: its blit rectangle, as the pass draws it.
            const authored_stamp& a = p.stamps->stamps[static_cast<std::size_t>((-in.tie) % 1000)];
            if (a.w <= 0 || a.h <= 0)
                continue;
            const double wcan = a.width_canonical, hcan = wcan * a.h / a.w;
            const pt base = proj(v, in.lift, in.sort_x, in.sort_y, 0.0);
            const float sw = static_cast<float>(wcan * v.s), shp = static_cast<float>(hcan * v.s * v.vz);
            const float ox = base.x - q256(a.anchor_x * sw), oy = base.y - q256(a.anchor_y * shp);
            R.grow(static_cast<int>(std::floor(ox)) - 1, static_cast<int>(std::floor(oy)) - 1);
            R.grow(static_cast<int>(ox + sw) + 1, static_cast<int>(oy + shp) + 1);
            continue;
        }
        for (std::size_t q = in.first; q < in.first + in.count; ++q)
        {
            draw_part(R, v, in.lift, parts[q], mode::shadow);
            draw_part(R, v, in.lift, parts[q], mode::ink);
            draw_part(R, v, in.lift, parts[q], mode::colour);
        }
    }
    if (R.bx0 > R.bx1)
        return false; // stands nothing that draws
    if (R.bx0 <= 0 || R.by0 <= 0 || R.bx1 >= R.pw - 1 || R.by1 >= R.ph - 1)
    {
        // Outgrew the extent (cannot happen while the extent bounds every
        // form): the whole extent window, which is always safe.
        x0 = wx0; y0 = wy0; x1 = wx1; y1 = wy1;
        return true;
    }
    x0 = wx0 + R.bx0; x1 = wx0 + R.bx1 + 1;
    y0 = wy0 + R.by0; y1 = wy0 + R.by1 + 1;
    return true;
}

std::uint64_t installation_hash(const bake_source& src, const geometry& g,
                                int px0, int py0, int pw, int ph)
{
    std::uint64_t h = 0x9E3779B97F4A7C15ull;
    auto mix = [&h](std::uint64_t v) { h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2); };
    // BL-1253: the route half rides the installation half (route_paint.hpp).
    const std::uint64_t routes = route_hash(src, g, px0, py0, pw, ph);
    if (routes != 0) // a source with no route keeps its pre-BL-1253 hash
        mix(routes);
    if (src.inst.list.empty() || src.inst.of_tile.size() != src.cls.size())
        return h;
    const reach rr = window_reach(src, g, px0, py0, pw, ph);
    for (int r = rr.r_lo; r <= rr.r_hi; ++r)
    {
        const double odd = (r & 1) ? 0.5 : 0.0;
        const int c_lo = static_cast<int>(std::floor(rr.wx0 / kSqrt3 - odd)) - 1;
        const int c_hi = static_cast<int>(std::ceil (rr.wx1 / kSqrt3 - odd)) + 1;
        for (int c = c_lo; c <= c_hi; ++c)
        {
            const int cw = ((c % src.gw) + src.gw) % src.gw;
            const std::size_t i = static_cast<std::size_t>(r) * src.gw + cw;
            const std::int32_t li = src.inst.of_tile[i];
            if (li < 0)
            {
                // BL-1957: a drawn tile lays its set's drawing of its roads and rivers.
                if (i < src.near_route.size() && (src.near_route[i] & 1u))
                {
                    mix(i ^ 0xD4A3u);
                    mix(src.set[i]);
                    mix((i < src.river_in.size() ? src.river_in[i] : 0u) | (i < src.river_out.size() ? src.river_out[i] : 0u) << 8);
                }
                continue;
            }
            const tile_installation& ti = src.inst.list[static_cast<std::size_t>(li)];
            mix(i);
            mix(src.set.size() == src.cls.size() ? src.set[i] : 0u);
            mix(ti.n_stacks);
            for (int j = 0; j < ti.n_stacks; ++j)
                mix(ti.stacks[j].packed());
            mix(ti.settlement.packed());
        }
    }
    return h;
}

structure_extent installation_extent(const geometry& g)
{
    const double vz = vertical_factor(g);
    structure_extent e;
    e.left  = 1.2;
    e.right = 1.2 + k_max_height * (k_shadow_x + k_shear * vz);
    e.up    = 1.1 + g.lift + k_max_height * vz;
    e.down  = 1.1 + k_max_height * k_shadow_y;
    return e;
}

namespace {
bool same_installation(const bake_source& a, const bake_source& b, std::size_t i)
{
    const std::int32_t la = i < a.inst.of_tile.size() ? a.inst.of_tile[i] : -1;
    const std::int32_t lb = i < b.inst.of_tile.size() ? b.inst.of_tile[i] : -1;
    static const tile_installation none{};
    const tile_installation& x = la >= 0 ? a.inst.list[static_cast<std::size_t>(la)] : none;
    const tile_installation& y = lb >= 0 ? b.inst.list[static_cast<std::size_t>(lb)] : none;
    if (x.n_stacks != y.n_stacks || !(x.settlement == y.settlement))
        return false;
    for (int j = 0; j < x.n_stacks; ++j)
        if (!(x.stacks[j] == y.stacks[j]))
            return false;
    return true;
}
} // namespace

int changed_installation_tiles(const bake_source& a, const bake_source& b, const geometry& g,
                               int px0, int py0, int pw, int ph, std::vector<grid_cell>& out)
{
    if (a.gw != b.gw || a.gh != b.gh || a.gw <= 0)
        return -1;
    // The same walk the pass and installation_hash make: every tile that can
    // reach the window, columns UNWRAPPED (positions near the window).
    const reach rr = window_reach(b, g, px0, py0, pw, ph);
    int n = 0;
    for (int r = rr.r_lo; r <= rr.r_hi; ++r)
    {
        const double odd = (r & 1) ? 0.5 : 0.0;
        const int c_lo = static_cast<int>(std::floor(rr.wx0 / kSqrt3 - odd)) - 1;
        const int c_hi = static_cast<int>(std::ceil (rr.wx1 / kSqrt3 - odd)) + 1;
        for (int c = c_lo; c <= c_hi; ++c)
        {
            const int cw = ((c % b.gw) + b.gw) % b.gw;
            const std::size_t i = static_cast<std::size_t>(r) * b.gw + cw;
            if (same_installation(a, b, i))
                continue;
            out.push_back({ c, r });
            ++n;
        }
    }
    return n;
}

bool installation_blends(const bake_source& src, std::size_t i)
{
    if (i >= src.inst.of_tile.size() || src.inst.of_tile[i] < 0)
        return false;
    const tile_installation& ti = src.inst.list[static_cast<std::size_t>(src.inst.of_tile[i])];
    return ti.n_stacks > 0 && ti.settlement.subject == stamp_subject::none && work_of(ti.stacks[0]) != towns::work::none;
}

float installation_clear_radius(const bake_source& src, std::size_t i)
{
    if (i >= src.inst.of_tile.size())
        return 0.0f;
    const std::int32_t li = src.inst.of_tile[i];
    if (li < 0)
        return 0.0f;
    const tile_installation& ti = src.inst.list[static_cast<std::size_t>(li)];
    float r = 0.0f;
    if (ti.n_stacks > 0)
        r = 0.72f;
    if (ti.settlement.subject == stamp_subject::settlement) // BL-1258: the town's field and paving
        r = std::max(r, k_town[std::clamp<int>(ti.settlement.scale, 1, 5)].R * 1.12f + 0.04f);
    if (ti.settlement.subject == stamp_subject::ruin)
        r = std::max(r, 0.45f);
    return r;
}

void installation_solids(const bake_source& src, int c, int r, std::vector<structure_solid>& out)
{
    if (src.inst.of_tile.size() != src.cls.size() || src.gw <= 0 || r < 0 || r >= src.gh)
        return;
    towns::plan tp;
    if (const std::size_t i = static_cast<std::size_t>(r) * src.gw + ((c % src.gw) + src.gw) % src.gw; tile_plan(src, i, tp))
    {
        const float hx = static_cast<float>(kSqrt3 * (c + ((r & 1) ? 0.5 : 0.0))), hy = 1.5f * r;
        for (structure_solid& q : tp.solids)
        {
            q.x += hx; q.y += hy; q.x2 += hx; q.y2 += hy;
            out.push_back(q);
        }
        if (src.inst.of_tile[i] < 0
            || src.inst.list[static_cast<std::size_t>(src.inst.of_tile[i])].settlement.subject != stamp_subject::ruin)
            return;
    }
    geometry g;
    g.gw = src.gw; g.gh = src.gh; g.s = k_master_ppr; g.ss = 1.0; g.tilt_sy = 1.0; g.lift = 0.0;
    bake_params p;
    p.standing = false;
    std::vector<part>     parts;
    std::vector<instance> inst;
    build_tile(src, g, p, c, r, /*fine=*/true, parts, inst);
    const auto lin = [](const rgb& c_, float* o) {
        o[0] = std::clamp(c_.r / 255.0f, 0.0f, 1.0f);
        o[1] = std::clamp(c_.g / 255.0f, 0.0f, 1.0f);
        o[2] = std::clamp(c_.b / 255.0f, 0.0f, 1.0f);
    };
    for (const part& q : parts)
    {
        if (is_paint(q.k))
            continue;
        structure_solid s;
        switch (q.k)
        {
        case pk::box:    s.kind = structure_solid::box; break;
        case pk::gable:  s.kind = structure_solid::gable; break;
        case pk::saw:    s.kind = structure_solid::saw; break;
        case pk::cyl:    s.kind = structure_solid::cyl; break;
        case pk::dome:   s.kind = structure_solid::dome; break;
        case pk::heap:   s.kind = structure_solid::heap; break;
        case pk::sphere: s.kind = structure_solid::sphere; break;
        case pk::beam:   s.kind = structure_solid::beam; break;
        case pk::ring:   s.kind = structure_solid::ring; break;
        default: continue;
        }
        s.cap = static_cast<std::uint8_t>(q.cap);
        s.x = static_cast<float>(q.x);  s.y = static_cast<float>(q.y);
        s.hw = q.hw; s.hd = q.hd; s.z0 = q.z0; s.h = q.h; s.rh = q.rh;
        s.x2 = static_cast<float>(q.x2); s.y2 = static_cast<float>(q.y2); s.z2 = q.z2; s.w = q.w;
        s.storey = q.storey;
        lin(q.roof, s.roof);
        lin(q.wall, s.wall);
        out.push_back(s);
    }
}

float installation_dug(const bake_source& src, std::size_t i, float x, float y)
{
    // The height field asks at every vertex, from every core: what may be dug is told by the
    // key, and the last plan is kept by each thread.
    const std::int32_t li = i < src.inst.of_tile.size() ? src.inst.of_tile[i] : -1;
    if (li < 0)
        return 0.0f;
    const tile_installation& ti = src.inst.list[static_cast<std::size_t>(li)];
    const bool mine = ti.n_stacks > 0 && work_of(ti.stacks[0]) == towns::work::pit;
    const bool town = ti.settlement.subject == stamp_subject::settlement && src.set.size() == src.cls.size() && towns::airless(src.set[i]);
    if (!mine && !town)
        return 0.0f;
    thread_local const bake_source* of = nullptr;
    thread_local std::size_t        at = 0;
    thread_local std::uint64_t      key = 0;
    thread_local std::vector<towns::pit> pits;
    const std::uint64_t now = (static_cast<std::uint64_t>(ti.settlement.packed()) << 32 | ti.stacks[0].packed())
                            ^ (static_cast<std::uint64_t>(i < src.route_links.size() ? src.route_links[i] : 0) << 20);
    if (of != &src || at != i || key != now)
    {
        towns::plan tp;
        tile_plan(src, i, tp);
        pits = std::move(tp.pits);
        of = &src; at = i; key = now;
    }
    return towns::dug(pits, x, y);
}

const char* stamp_name(const stamp_key& k)
{
    switch (k.subject)
    {
        case stamp_subject::settlement: return "settlement";
        case stamp_subject::ruin:       return "ruin";
        case stamp_subject::scaffold:   return "scaffold";
        case stamp_subject::building:   return "building";
        default:                        return "none";
    }
}

int installation_stack_spots(const bake_source& src, std::size_t i,
                             stack_spot (&out)[tile_installation::k_max_stacks])
{
    if (i >= src.inst.of_tile.size())
        return 0;
    const std::int32_t li = src.inst.of_tile[i];
    if (li < 0)
        return 0;
    const tile_installation& ti = src.inst.list[static_cast<std::size_t>(li)];
    const int ns = ti.n_stacks;
    if (ns <= 0)
        return 0;
    // The same placement stamp_installations draws by: the slot table for this many
    // stacks (the settled one beside a town), shifted and scaled by the roaded plan.
    const bool settled = ti.settlement.subject != stamp_subject::none;
    const road_plan plan = tile_road_plan(src, i);
    const double ckx = plan.roaded ? plan.kx : 0.0, cky = plan.roaded ? plan.ky : 0.0;
    const double csc = plan.roaded ? plan.scale : 1.0;
    for (int j = 0; j < ns; ++j)
    {
        const slot& sl = slot_for(settled);
        out[j].x        = ckx + sl.x * csc;
        out[j].y        = cky + sl.y * csc;
        out[j].r        = 0.5 * sl.size * csc;
        out[j].building = ti.rep[j];
    }
    return ns;
}

bool tile_drawn(const bake_source& src, std::size_t i)
{
    tile_assets::drawing d;
    return tile_drawing(src, i, d) && d.ground;
}

bool tile_road_paths(const bake_source& src, std::size_t i, std::vector<road_path>& out)
{
    tile_assets::drawing d;
    if (!tile_drawing(src, i, d) || !d.ground)
        return false;
    tile_assets::road_paths(d, out);
    return true;
}

} // namespace ui::ground
