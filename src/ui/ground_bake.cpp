#include "ground_bake.hpp"
#include "land_forms.hpp"

#include "terrain_palette.hpp"
#include "tile_sets.hpp"
#include "world/world.hpp"
#include "core/viewer.hpp" // BL-1882: the viewing seat's fog
#include "world/survey_system.hpp" // survey_tile_visible — the region mask (BL-067)
#include "world/tile_generation.hpp" // band_for_row: which grassland is savanna
#include "world/hex_neighbors.hpp" // the shared odd-r side table — landform runs, river chains

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace ui::ground {

pass_clock& thread_pass_clock()
{
    thread_local pass_clock c;
    return c;
}

// --- Packed chunks (BL-1311). Words are ABGR (little-endian bytes R, G, B,
// A); RGB holds the first three bytes and implies A = 255. Raw pointers: these
// run on every upload and landing, in a Debug build too. -------------------
namespace {
bool all_opaque(const std::uint32_t* px, std::size_t n)
{
    for (std::size_t i = 0; i < n; ++i)
        if ((px[i] >> 24) != 0xFFu)
            return false;
    return true;
}
void put_rgb(std::uint8_t* d, const std::uint32_t* s, std::size_t n)
{
    for (std::size_t i = 0; i < n; ++i, d += 3)
    {
        const std::uint32_t v = s[i];
        d[0] = static_cast<std::uint8_t>(v);
        d[1] = static_cast<std::uint8_t>(v >> 8);
        d[2] = static_cast<std::uint8_t>(v >> 16);
    }
}
void get_rgb(std::uint32_t* d, const std::uint8_t* s, std::size_t n)
{
    for (std::size_t i = 0; i < n; ++i, s += 3)
        d[i] = static_cast<std::uint32_t>(s[0]) | (static_cast<std::uint32_t>(s[1]) << 8)
             | (static_cast<std::uint32_t>(s[2]) << 16) | 0xFF000000u;
}
} // namespace

void pack_px(const std::uint32_t* px, int n, packed_px& out)
{
    const std::size_t m = static_cast<std::size_t>(std::max(0, n));
    out.n   = static_cast<std::int32_t>(m);
    out.rgb = all_opaque(px, m);
    std::vector<std::uint8_t> b(m * (out.rgb ? 3u : 4u));
    if (out.rgb)
        put_rgb(b.data(), px, m);
    else if (m)
        std::memcpy(b.data(), px, m * 4u);
    out.b.swap(b);
}

void alloc_transparent(packed_px& p, int n)
{
    p.n   = std::max(0, n);
    p.rgb = false;
    std::vector<std::uint8_t>(static_cast<std::size_t>(p.n) * 4u, 0u).swap(p.b);
}

void unpack_px(const packed_px& p, std::uint32_t* out)
{
    const std::size_t m = static_cast<std::size_t>(p.n);
    if (p.rgb)
        get_rgb(out, p.b.data(), m);
    else if (m)
        std::memcpy(out, p.b.data(), m * 4u);
}

void read_rect(const packed_px& p, int w, int x0, int y0, int rw, int rh, std::uint32_t* out)
{
    for (int y = 0; y < rh; ++y)
    {
        const std::size_t at = static_cast<std::size_t>(y0 + y) * w + x0;
        std::uint32_t* d = out + static_cast<std::size_t>(y) * rw;
        if (p.rgb)
            get_rgb(d, p.b.data() + at * 3u, static_cast<std::size_t>(rw));
        else
            std::memcpy(d, p.b.data() + at * 4u, static_cast<std::size_t>(rw) * 4u);
    }
}

void write_rect(packed_px& p, int w, int x0, int y0, int rw, int rh, const std::uint32_t* src)
{
    if (p.rgb && !all_opaque(src, static_cast<std::size_t>(rw) * rh))
    {
        // Widen to RGBA (alpha 255 everywhere it was implied), then write.
        std::vector<std::uint8_t> wide(static_cast<std::size_t>(p.n) * 4u);
        get_rgb(reinterpret_cast<std::uint32_t*>(wide.data()), p.b.data(), static_cast<std::size_t>(p.n));
        p.b.swap(wide);
        p.rgb = false;
    }
    for (int y = 0; y < rh; ++y)
    {
        const std::size_t at = static_cast<std::size_t>(y0 + y) * w + x0;
        const std::uint32_t* s = src + static_cast<std::size_t>(y) * rw;
        if (p.rgb)
            put_rgb(p.b.data() + at * 3u, s, static_cast<std::size_t>(rw));
        else
            std::memcpy(p.b.data() + at * 4u, s, static_cast<std::size_t>(rw) * 4u);
    }
}

bool narrow_if_opaque(packed_px& p)
{
    if (p.rgb || p.b.empty())
        return false;
    const std::uint32_t* px = reinterpret_cast<const std::uint32_t*>(p.b.data());
    const std::size_t m = static_cast<std::size_t>(p.n);
    if (!all_opaque(px, m))
        return false;
    std::vector<std::uint8_t> b(m * 3u);
    put_rgb(b.data(), px, m);
    p.b.swap(b);
    p.rgb = true;
    return true;
}

namespace {

/// Times one pass into the calling thread's pass_clock (BL-1311, a reading).
struct pass_timer
{
    bake_pass k;
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    ~pass_timer()
    {
        thread_pass_clock().ms[k] +=
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    }
};

constexpr double kSqrt3 = 1.7320508075688772;

/// Lock fill for survey-masked ground — PLANETARY.md's flat dark "locked" value.
constexpr std::uint32_t k_lock_colour = palette::col32(12, 14, 20, 255);

/// Deterministic 2-D lattice hash → [0, 1). FNV-1a over the lattice coords plus
/// a salt — the same spatial idiom the tile texture pass uses (grid-keyed,
/// never screen-keyed), so nothing in the bake can crawl or disagree between
/// wrap copies.
float hash01(int x, int y, std::uint32_t salt)
{
    std::uint32_t h = 2166136261u;
    auto mix = [&h](std::uint32_t v) { h ^= v; h *= 16777619u; h ^= h >> 13; };
    mix(static_cast<std::uint32_t>(x) * 73856093u);
    mix(static_cast<std::uint32_t>(y) * 19349663u);
    mix(salt * 83492791u);
    h ^= h >> 16;
    return static_cast<float>(h & 0x00FFFFFFu) / 16777216.0f;
}

/// floor() to int without the library call (BL-1254: the noise runs a dozen
/// times a pixel). The same integer as static_cast<int>(std::floor(v)) for
/// every v in int range, so every field is byte-identical.
inline int ifloor(double v)
{
    const int i = static_cast<int>(v);
    return v < static_cast<double>(i) ? i - 1 : i;
}

/// ceil() to int, likewise (ceil(v) = -floor(-v) exactly).
inline int iceil(double v)
{
    return -ifloor(-v);
}

/// One octave of value noise on a lattice of @p cell canonical units, bilinear,
/// wrap-periodic in x with period @p period_cells lattice cells. Smoothstep on
/// the fractions keeps it C1 — a hard lattice reads as a grid, which is the one
/// thing the ground must never do again.
float value_noise(double x, double y, double cell, int period_cells, std::uint32_t salt)
{
    const double fx = x / cell, fy = y / cell;
    int ix = ifloor(fx);
    int iy = ifloor(fy);
    float tx = static_cast<float>(fx - ix);
    float ty = static_cast<float>(fy - iy);
    tx = tx * tx * (3.0f - 2.0f * tx);
    ty = ty * ty * (3.0f - 2.0f * ty);
    // The wrapped column and its east neighbour, with one integer division
    // (BL-1254: the bake calls this a dozen times a pixel, and four
    // double-modulo wraps were most of its cost). The same integers as
    // ((v % p) + p) % p, so the field is byte-identical.
    int x0w = ix % period_cells;
    if (x0w < 0)
        x0w += period_cells;
    const int x1w = x0w + 1 == period_cells ? 0 : x0w + 1;
    const float v00 = hash01(x0w, iy,     salt);
    const float v10 = hash01(x1w, iy,     salt);
    const float v01 = hash01(x0w, iy + 1, salt);
    const float v11 = hash01(x1w, iy + 1, salt);
    const float a = v00 + (v10 - v00) * tx;
    const float b = v01 + (v11 - v01) * tx;
    return a + (b - a) * ty; // [0, 1)
}

/// Two octaves of value_noise at one point and one lattice, different salts —
/// the lattice position, fractions and wrap computed once. Byte-identical to
/// two value_noise calls (BL-1254: the domain warp asks for pairs, per pixel).
inline void value_noise2(double x, double y, double cell, int period_cells,
                         std::uint32_t salt_a, std::uint32_t salt_b, float& a_out, float& b_out)
{
    const double fx = x / cell, fy = y / cell;
    const int ix = ifloor(fx);
    const int iy = ifloor(fy);
    float tx = static_cast<float>(fx - ix);
    float ty = static_cast<float>(fy - iy);
    tx = tx * tx * (3.0f - 2.0f * tx);
    ty = ty * ty * (3.0f - 2.0f * ty);
    int x0w = ix % period_cells;
    if (x0w < 0)
        x0w += period_cells;
    const int x1w = x0w + 1 == period_cells ? 0 : x0w + 1;
    const auto lerp2 = [&](std::uint32_t salt) -> float
    {
        const float v00 = hash01(x0w, iy,     salt);
        const float v10 = hash01(x1w, iy,     salt);
        const float v01 = hash01(x0w, iy + 1, salt);
        const float v11 = hash01(x1w, iy + 1, salt);
        const float a = v00 + (v10 - v00) * tx;
        const float b = v01 + (v11 - v01) * tx;
        return a + (b - a) * ty;
    };
    a_out = lerp2(salt_a);
    b_out = lerp2(salt_b);
}

inline double sq(double v) { return v * v; }

inline float height_at(const bake_source& s, int c, int r)
{
    const int cw = ((c % s.gw) + s.gw) % s.gw;
    const int rc = std::clamp(r, 0, s.gh - 1);
    const std::size_t i = static_cast<std::size_t>(rc) * s.gw + cw;
    // Water flattens to its own height so a shoreline's slope lives on the land
    // side; a void tile contributes the clamped neighbour instead.
    return s.height[i];
}

// ---------------------------------------------------------------------------
// Landform and river features (BL-1242) — shared geometry.
// ---------------------------------------------------------------------------

/// Centre-to-centre offset to the neighbour across hex side i, canonical units
/// (pointy-top, odd-r; side order 0=E, 1=NE, 2=NW, 3=W, 4=SW, 5=SE — the
/// hex_neighbors table). Row-parity independent, which is what lets a pass
/// carry a pixel's tile-relative position from one tile to the next exactly.
constexpr double kNbDx[6] = { kSqrt3, kSqrt3 * 0.5, -kSqrt3 * 0.5, -kSqrt3, -kSqrt3 * 0.5, kSqrt3 * 0.5 };
constexpr double kNbDy[6] = { 0.0, -1.5, -1.5, 0.0, 1.5, 1.5 };

constexpr std::uint8_t k_near_river    = 1u;
constexpr std::uint8_t k_near_landform = 2u;

/// Raster index of the neighbour across @p side of tile @p i, or -1 past the
/// top/bottom row. Columns wrap (the cylinder).
inline int nb_index(const bake_source& s, int i, int side)
{
    const int r = i / s.gw, c = i % s.gw;
    const hex_neighbors::coord nb = hex_neighbors::neighbour(c, r, side);
    if (nb.gy < 0 || nb.gy >= s.gh)
        return -1;
    const int cw = ((nb.gx % s.gw) + s.gw) % s.gw;
    return nb.gy * s.gw + cw;
}

/// The four landforms that bake a form of their own (the dramatic set,
/// PLANETARY.md § Terrain channels).
inline bool dramatic(std::uint8_t lf)
{
    const auto l = static_cast<terrain_landform>(lf);
    return l == terrain_landform::mountain || l == terrain_landform::canyon
        || l == terrain_landform::crater   || l == terrain_landform::rift;
}

/// The runs of which each holds one form (land_forms.hpp): connected tiles of one kind, in lots
/// of at most @p most, each with a seat at its middle and a look no touching lot shares.
void seat_runs(const bake_source& s, const std::vector<std::uint8_t>& kind, const int (&most)[256],
               std::vector<std::int32_t>& seat, std::vector<std::uint8_t>& count, std::vector<std::uint8_t>& look)
{
    const int n = s.gw * s.gh;
    seat.assign(static_cast<std::size_t>(n), -1);
    count.assign(static_cast<std::size_t>(n), 0);
    look.assign(static_cast<std::size_t>(n), 0);
    std::vector<int> lot;
    for (int root = 0; root < n; ++root)
    {
        const std::uint8_t k = kind[root];
        if (most[k] <= 0 || seat[root] >= 0)
            continue;
        lot.assign(1, root);
        seat[root] = root;
        unsigned taken = 0;
        for (std::size_t q = 0; q < lot.size(); ++q)
            for (int side = 0; side < 6; ++side)
            {
                const int j = nb_index(s, lot[q], side);
                if (j < 0 || kind[j] != k)
                    continue;
                if (seat[j] >= 0)
                {
                    if (seat[j] != root)
                        taken |= 1u << look[j];
                }
                else if (static_cast<int>(lot.size()) < most[k])
                {
                    seat[j] = root;
                    lot.push_back(j);
                }
            }
        // The middle: the tile nearest the lot's mean, taken from the first across the wrap.
        const auto at = [&](int t, double& x, double& y) {
            x = kSqrt3 * (t % s.gw + ((t / s.gw & 1) ? 0.5 : 0.0)) - kSqrt3 * (root % s.gw);
            x -= s.gw * kSqrt3 * std::round(x / (s.gw * kSqrt3));
            y = 1.5 * (t / s.gw);
        };
        double mx = 0.0, my = 0.0, x, y, best = 1e30;
        for (const int t : lot)
        {
            at(t, x, y);
            mx += x / lot.size();
            my += y / lot.size();
        }
        int mid = root;
        for (const int t : lot)
        {
            at(t, x, y);
            const double d = sq(x - mx) + sq(y - my);
            if (d < best - 1e-9)
            {
                best = d;
                mid = t;
            }
        }
        int pick = static_cast<int>(sets::cell_hash(mid % s.gw, mid / s.gw, 0x5EA8u) % sets::k_looks);
        for (int tries = 0; tries < sets::k_looks && (taken >> pick & 1u); ++tries)
            pick = (pick + 1) % sets::k_looks;
        for (const int t : lot)
        {
            seat[t] = mid;
            count[t] = static_cast<std::uint8_t>(lot.size());
            look[t] = static_cast<std::uint8_t>(pick);
        }
    }
}

/// What the 3D ground raises, per tile, and the runs it raises it by.
void derive_forms(bake_source& s)
{
    const int n = s.gw * s.gh;
    s.form.assign(static_cast<std::size_t>(n), forms::f_none);
    s.near_form.assign(static_cast<std::size_t>(n), 0);
    s.form_links = s.lf_links;
    for (int i = 0; i < n; ++i)
        for (int side = 0; side < 6; ++side)
        {
            if (!(s.lf_links[i] & (1u << side)))
                continue;
            const int j = nb_index(s, i, side);
            // The two tiles beside both ends: the side between two that meet a lower one goes.
            for (const int by : { (side + 1) % 6, (side + 5) % 6 })
                if ((s.lf_links[i] & (1u << by)) && nb_index(s, i, by) < std::min(i, j))
                    s.form_links[i] &= static_cast<std::uint8_t>(~(1u << side));
        }
    for (int i = 0; i < n; ++i)
    {
        if (s.cls[i] != static_cast<std::uint8_t>(bake_source::tile_class::land))
            continue;
        switch (static_cast<terrain_landform>(s.landform[i]))
        {
        case terrain_landform::mountain: s.form[i] = forms::f_mountain; break;
        case terrain_landform::canyon:   s.form[i] = forms::f_canyon; break;
        case terrain_landform::crater:   s.form[i] = forms::f_crater; break;
        case terrain_landform::rift:     s.form[i] = forms::f_rift; break;
        case terrain_landform::highland:
            switch (s.set[i]) // the other grounds have steps, dunes or ribs of their own
            {
            case sets::k_fields: case sets::k_savanna: case sets::k_gullies: case sets::k_oldwood: case sets::k_jungle: case sets::k_crags:
                s.form[i] = forms::f_table; break;
            default: break;
            }
            break;
        default: break;
        }
    }
    int most[256] = {};
    most[forms::f_mountain] = 7;
    most[forms::f_crater] = 5;
    most[forms::f_canyon] = most[forms::f_rift] = 12;
    seat_runs(s, s.form, most, s.form_seat, s.form_n, s.form_look);
    std::fill(std::begin(most), std::end(most), 0);
    most[sets::k_cone] = 9;
    most[sets::k_salt] = 19;
    seat_runs(s, s.set, most, s.seat, s.seat_n, s.seat_look);
    for (int i = 0; i < n; ++i)
        for (int side = -1; side < 6; ++side)
        {
            const int j = side < 0 ? i : nb_index(s, i, side);
            if (j >= 0)
                s.near_form[i] |= static_cast<std::uint8_t>((s.form[j] ? 1u : 0u) | ((s.river_in[j] | s.river_out[j]) ? 2u : 0u));
        }
}

/// Bridged-run links, accumulated river flow and the per-tile feature cull,
/// derived once per source. Pure function of the tile arrays.
void derive_features(bake_source& s, const std::vector<std::uint8_t>& raw_in,
                     const std::vector<std::uint8_t>& raw_out)
{
    const int n = s.gw * s.gh;
    const auto land = static_cast<std::uint8_t>(bake_source::tile_class::land);

    // Same-landform links. Crater never spans: a basin is a blob, not a line.
    for (int i = 0; i < n; ++i)
    {
        if (s.cls[i] != land || !dramatic(s.landform[i])
            || static_cast<terrain_landform>(s.landform[i]) == terrain_landform::crater)
            continue;
        std::uint8_t links = 0;
        for (int side = 0; side < 6; ++side)
        {
            const int j = nb_index(s, i, side);
            if (j >= 0 && s.cls[j] == land && s.landform[j] == s.landform[i])
                links |= static_cast<std::uint8_t>(1u << side);
        }
        s.lf_links[i] = links;
    }

    // Accumulated flow over the whole river graph: flow(t) = 1 + sum of the
    // flows of the tiles draining into it. The graph is a forest (the
    // generator lays it as a strictly-descending walk), walked iteratively in
    // post-order so a long river cannot blow the stack. Raster-order roots
    // make it deterministic.
    std::vector<std::uint8_t> state(static_cast<std::size_t>(n), 0); // 0 new, 1 open, 2 done
    std::vector<int> stack;
    for (int root = 0; root < n; ++root)
    {
        if (!(raw_in[root] | raw_out[root]) || state[root])
            continue;
        stack.push_back(root);
        while (!stack.empty())
        {
            const int t = stack.back();
            if (state[t] == 0)
            {
                state[t] = 1;
                for (int side = 0; side < 6; ++side)
                    if (raw_in[t] & (1u << side))
                    {
                        const int u = nb_index(s, t, side);
                        if (u >= 0 && state[u] == 0)
                            stack.push_back(u);
                    }
                continue;
            }
            stack.pop_back();
            if (state[t] == 2)
                continue;
            float f = 1.0f;
            for (int side = 0; side < 6; ++side)
                if (raw_in[t] & (1u << side))
                {
                    const int u = nb_index(s, t, side);
                    if (u >= 0 && state[u] == 2)
                        f += s.river_flow[u];
                }
            s.river_flow[t] = f;
            state[t] = 2;
        }
    }

    // The cull: a pixel only pays for a pass when its owner tile or one of its
    // neighbours carries the feature (every form stays within one tile of its
    // skeleton, so this is exact, not a heuristic).
    for (int i = 0; i < n; ++i)
    {
        std::uint8_t bits = 0;
        const auto mark = [&](int j)
        {
            if (j < 0)
                return;
            if (s.river_in[j] | s.river_out[j])
                bits |= k_near_river;
            if (s.cls[j] == land && dramatic(s.landform[j]))
                bits |= k_near_landform;
        };
        mark(i);
        for (int side = 0; side < 6; ++side)
            mark(nb_index(s, i, side));
        s.near_feature[i] = bits;
    }
}

/// Anisotropic value noise (BL-1243): cell @p cu along the periodic coordinate
/// u (@p period_cells lattice cells per wrap) and @p cv along v. A streak
/// field along direction (k, 1) samples u = x - k*y, v = y: the shear moves
/// only u's offset, so the field stays exactly periodic in x.
float value_noise_aniso(double u, double v, double cu, int period_cells, double cv,
                        std::uint32_t salt)
{
    const double fu = u / cu, fv = v / cv;
    const int iu = ifloor(fu);
    const int iv = ifloor(fv);
    float tu = static_cast<float>(fu - iu);
    float tv = static_cast<float>(fv - iv);
    tu = tu * tu * (3.0f - 2.0f * tu);
    tv = tv * tv * (3.0f - 2.0f * tv);
    int u0w = iu % period_cells; // one division, as value_noise (byte-identical)
    if (u0w < 0)
        u0w += period_cells;
    const int u1w = u0w + 1 == period_cells ? 0 : u0w + 1;
    const float v00 = hash01(u0w, iv,     salt);
    const float v10 = hash01(u1w, iv,     salt);
    const float v01 = hash01(u0w, iv + 1, salt);
    const float v11 = hash01(u1w, iv + 1, salt);
    const float a = v00 + (v10 - v00) * tu;
    const float b = v01 + (v11 - v01) * tu;
    return a + (b - a) * tv;
}

// ---------------------------------------------------------------------------
// Terrain variant families (BL-1243, RENDERING.md § Mountains, rivers and
// terrain variety — "More tile sets"). A family is a substrate x cover pair
// grouped by how its ground reads; each carries k_variant_count procedural
// variants. A variant is a VECTOR of character — a tonal and hue shift, and a
// mix over a small bank of shared texture fields (broad patches, three
// directions of streak, crack lines, close-tier stipple), plus the relief
// roughness and the rock threshold. Because the fields are shared and only
// their mix varies, a pixel blends the vectors of the tiles around it (the
// same interpolation the colour uses, with a softer, wider falloff) and the
// variants CROSS-FADE: no variant edge is ever drawn, and the cost is fixed
// whatever the number of variants a pixel sees.
// ---------------------------------------------------------------------------

enum vfam : std::uint8_t
{
    vf_grass = 0, vf_scrub, vf_forest, vf_marsh, vf_bare, vf_sand, vf_volcanic, vf_snow, vf_urban,
    vf_count,
    vf_none = 255 ///< Water, masked, void: the neutral vector.
};

enum vparam_slot : int
{
    vp_tone = 0,   ///< Luminance offset.
    vp_warm,       ///< Warm (+) / cool (-) hue drift.
    vp_patch,      ///< Broad tonal patches (clearings, thickets, damp hollows).
    vp_patch_hue,  ///< How far the patches shift hue (greener + / drier -).
    vp_streak_h,   ///< Streaks along x (strata, wind-combed sward, sastrugi).
    vp_streak_a,   ///< Streaks along (+0.577, 1) — gullies, ripples, flows.
    vp_streak_b,   ///< Streaks along (-0.577, 1).
    vp_crack,      ///< Crack lines (plates, crevasses, fissured ash). Never on a vegetated
                   ///< family: on grass a crack reads as contour ink.
    vp_stipple,    ///< Close-tier stipple (gravel, tussock, undergrowth).
    vp_detail,     ///< Relief roughness multiplier (1 = the family's base).
    vp_rock,       ///< Rock-exposure threshold shift (+ = rock shows sooner).
};
static_assert(vp_rock + 1 == k_vparam_count, "vparam slots and k_vparam_count disagree");

/// The neutral vector: what a tile bakes with variant_strength 0.
constexpr float k_vneutral[k_vparam_count] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0 };

/// [family][variant][slot]. Set by eye against the terrain_variants captures.
/// Amplitudes are luminance fractions; the tonal swing is held to a few
/// percent so a variant reads as the same terrain, never as another one.
constexpr float k_vtable[vf_count][k_variant_count][k_vparam_count] = {
    //  tone     warm   patch  phue    st_h   st_a   st_b   crack  stip   detail rock
    { // grass — meadow, dry steppe (wind-combed), hummocky, tussock sward
        {  0.050f, -1.0f, 0.12f,  1.2f,  0.00f, 0.00f, 0.00f, 0.00f, 0.04f, 0.55f, 0.00f },
        {  0.070f,  2.0f, 0.06f, -1.0f,  0.06f, 0.00f, 0.00f, 0.00f, 0.05f, 0.45f, 0.00f },
        { -0.060f,  0.0f, 0.16f,  0.6f,  0.00f, 0.00f, 0.00f, 0.00f, 0.12f, 1.80f, 0.05f },
        { -0.015f,  0.8f, 0.10f, -0.4f,  0.00f, 0.05f, 0.00f, 0.00f, 0.08f, 1.25f, 0.03f },
    },
    { // scrub — heath, thicket, dry brush with gullies, combed scrub
        {  0.035f,  0.9f, 0.12f, -0.5f,  0.00f, 0.00f, 0.00f, 0.00f, 0.08f, 0.80f, 0.00f },
        { -0.050f, -0.4f, 0.15f,  0.8f,  0.00f, 0.00f, 0.00f, 0.00f, 0.10f, 1.30f, 0.00f },
        {  0.050f,  1.4f, 0.09f, -0.6f,  0.00f, 0.00f, 0.06f, 0.00f, 0.06f, 0.90f, 0.05f },
        {  0.000f,  0.0f, 0.10f,  0.3f,  0.045f,0.00f, 0.00f, 0.00f, 0.12f, 1.10f, 0.00f },
    },
    { // forest — dense dark stand, mixed (warm-tinged), glades, young stand
        { -0.060f, -0.8f, 0.07f,  0.5f,  0.00f, 0.00f, 0.00f, 0.00f, 0.06f, 1.00f, 0.00f },
        {  0.000f,  1.3f, 0.11f, -0.8f,  0.00f, 0.00f, 0.00f, 0.00f, 0.08f, 1.15f, 0.00f },
        {  0.045f,  0.2f, 0.17f,  0.9f,  0.00f, 0.00f, 0.00f, 0.00f, 0.05f, 0.85f, 0.00f },
        {  0.015f, -0.2f, 0.09f,  0.3f,  0.00f, 0.00f, 0.00f, 0.00f, 0.12f, 1.20f, 0.00f },
    },
    { // marsh — pools and channels, reedbed, sedge flats, fen
        { -0.045f, -0.5f, 0.17f,  0.8f,  0.045f,0.00f, 0.00f, 0.00f, 0.04f, 0.70f, 0.00f },
        {  0.030f,  0.9f, 0.12f, -0.6f,  0.00f, 0.00f, 0.00f, 0.00f, 0.08f, 0.85f, 0.00f },
        { -0.015f,  0.0f, 0.15f,  0.3f,  0.00f, 0.045f,0.00f, 0.00f, 0.06f, 0.75f, 0.00f },
        {  0.015f, -1.0f, 0.13f,  0.9f,  0.00f, 0.00f, 0.045f,0.00f, 0.05f, 0.80f, 0.00f },
    },
    { // bare ground (rocky, barren, sedimentary, metallic) — cracked plates, strata, gullied, weathered
        {  0.000f, -0.4f, 0.07f,  0.0f,  0.00f, 0.00f, 0.00f, 0.14f, 0.06f, 1.00f, 0.05f },
        {  0.030f,  0.9f, 0.06f,  0.0f,  0.11f, 0.00f, 0.00f, 0.00f, 0.05f, 1.15f, 0.00f },
        { -0.045f,  0.0f, 0.07f,  0.0f,  0.00f, 0.10f, 0.00f, 0.04f, 0.05f, 1.45f, 0.15f },
        {  0.045f,  1.2f, 0.13f,  0.0f,  0.00f, 0.00f, 0.03f, 0.00f, 0.08f, 0.70f, -0.05f },
    },
    { // sand (dunes, salt, regolith) — ripples three ways, a flat pan
        {  0.030f,  0.7f, 0.06f,  0.0f,  0.00f, 0.09f, 0.00f, 0.00f, 0.04f, 0.85f, 0.00f },
        {  0.000f,  0.2f, 0.06f,  0.0f,  0.00f, 0.00f, 0.09f, 0.00f, 0.04f, 0.85f, 0.00f },
        { -0.030f,  1.0f, 0.07f,  0.0f,  0.08f, 0.00f, 0.00f, 0.00f, 0.05f, 1.00f, 0.00f },
        {  0.045f, -0.4f, 0.11f,  0.0f,  0.00f, 0.00f, 0.00f, 0.06f, 0.07f, 0.65f, 0.00f },
    },
    { // volcanic (volcanic substrate, ash) — flows, cinder field, ash plain, fissured
        { -0.055f, -0.3f, 0.07f,  0.0f,  0.00f, 0.10f, 0.00f, 0.00f, 0.05f, 1.15f, 0.00f },
        {  0.000f,  0.6f, 0.06f,  0.0f,  0.00f, 0.00f, 0.00f, 0.08f, 0.14f, 1.30f, 0.05f },
        {  0.045f, -0.5f, 0.11f,  0.0f,  0.00f, 0.00f, 0.00f, 0.00f, 0.05f, 0.80f, 0.00f },
        { -0.030f,  0.2f, 0.07f,  0.0f,  0.00f, 0.00f, 0.06f, 0.14f, 0.06f, 1.20f, 0.10f },
    },
    { // snow and ice — sastrugi, drift, crevassed (blue), smooth
        {  0.030f, -0.4f, 0.06f,  0.0f,  0.07f, 0.00f, 0.00f, 0.00f, 0.03f, 0.85f, 0.00f },
        {  0.040f, -0.1f, 0.05f,  0.0f,  0.00f, 0.06f, 0.00f, 0.00f, 0.03f, 1.00f, 0.00f },
        { -0.030f, -1.0f, 0.07f,  0.0f,  0.00f, 0.00f, 0.00f, 0.08f, 0.04f, 1.15f, 0.05f },
        {  0.000f, -0.3f, 0.08f,  0.0f,  0.00f, 0.00f, 0.045f,0.00f, 0.03f, 0.75f, 0.00f },
    },
    { // urban — the structures carry the read; only a whisper of tone
        {  0.015f,  0.2f, 0.03f,  0.0f,  0.00f, 0.00f, 0.00f, 0.00f, 0.03f, 1.00f, 0.00f },
        { -0.015f, -0.2f, 0.03f,  0.0f,  0.00f, 0.00f, 0.00f, 0.00f, 0.03f, 1.00f, 0.00f },
        {  0.000f,  0.4f, 0.04f,  0.0f,  0.00f, 0.00f, 0.00f, 0.00f, 0.03f, 1.00f, 0.00f },
        {  0.010f, -0.4f, 0.03f,  0.0f,  0.00f, 0.00f, 0.00f, 0.00f, 0.03f, 1.00f, 0.00f },
    },
};

/// Which family a revealed land tile's ground belongs to.
std::uint8_t variant_family(terrain_substrate sub, terrain_cover cov)
{
    switch (cov)
    {
    case terrain_cover::grass:  return vf_grass;
    case terrain_cover::scrub:  return vf_scrub;
    case terrain_cover::forest: return vf_forest;
    case terrain_cover::marsh:  return vf_marsh;
    case terrain_cover::snow:   return vf_snow;
    case terrain_cover::dunes:
    case terrain_cover::salt:   return vf_sand;
    case terrain_cover::ash:    return vf_volcanic;
    case terrain_cover::urban:  return vf_urban;
    default: break;
    }
    switch (sub)
    {
    case terrain_substrate::icy:      return vf_snow;
    case terrain_substrate::regolith: return vf_sand;
    case terrain_substrate::volcanic: return vf_volcanic;
    default:                          return vf_bare;
    }
}

/// Eight rotations over a quarter turn (cos, sin): the angular dots' frames.
constexpr double k_rot8[8][2] = {
    { 1.0, 0.0 }, { 0.98078528, 0.19509032 }, { 0.92387953, 0.38268343 }, { 0.83146961, 0.55557023 },
    { 0.70710678, 0.70710678 }, { 0.55557023, 0.83146961 }, { 0.38268343, 0.92387953 }, { 0.19509032, 0.98078528 },
};

/// Fine-grain multiplier per family (BL-1251, "more texture per family"):
/// rough ground (scrub, bare, volcanic) carries a coarser, higher-contrast
/// grain than a meadow; snow is smoother.
constexpr float k_fam_grain[vf_count] = {
    1.25f, // grass
    1.35f, // scrub
    1.00f, // forest (its canopy carries the read)
    1.25f, // marsh
    1.50f, // bare
    1.15f, // sand
    1.45f, // volcanic
    0.80f, // snow
    1.00f, // urban
};

/// Tree scatter per forest/scrub variant: {count multiplier, clumping toward a
/// grove centre (glades open where it pulls the trees away), canopy size,
/// warm tint}. Row 0 of a neutral tile is {1, 0, 1, 0}.
constexpr float k_tree_var[k_variant_count][4] = {
    { 1.15f, 0.00f, 1.00f, -0.4f }, // dense dark stand
    { 1.00f, 0.15f, 1.08f,  0.8f }, // mixed, warm-tinged
    { 0.75f, 0.45f, 1.00f,  0.1f }, // glades
    { 1.25f, 0.10f, 0.82f, -0.1f }, // young stand
};

/// The landform forms' variants: five floats each, read per landform —
///   mountain {crest mix (broad -> close-set peaks), spur, crag, rock tint (-grey/+warm), rock cover}
///   canyon   {strata bands, warm rock, floor depth, rim height, -}
///   rift     {fissure width, scorch, -, -, -}
///   crater   {ejecta, bowl depth, rim height, -, -}
/// k_lf_neutral is the BL-1242 form exactly (variant_strength 0).
constexpr int k_lf_params = 5;
constexpr float k_lf_neutral[4][k_lf_params] = {
    { 0.0f, 1.0f, 1.0f, 0.0f, 1.0f },
    { 5.0f, 1.0f, 1.0f, 1.0f, 0.0f },
    { 1.0f, 1.0f, 0.0f, 0.0f, 0.0f },
    { 1.0f, 1.0f, 1.0f, 0.0f, 0.0f },
};
constexpr float k_lf_var[4][k_variant_count][k_lf_params] = {
    { { 0.0f, 1.00f, 1.0f,  0.0f, 1.00f },   // mountain: alpine
      { 1.0f, 1.40f, 1.5f, -0.6f, 1.10f },   //           jagged, grey
      { 0.3f, 0.55f, 0.5f,  0.7f, 0.80f },   //           worn, warm
      { 0.6f, 1.10f, 0.9f,  0.2f, 1.00f } }, //           broken
    { { 5.0f, 1.00f, 1.0f,  1.0f, 0.0f },    // canyon: banded
      { 3.5f, 1.25f, 1.1f,  1.2f, 0.0f },    //         broad red beds
      { 7.0f, 0.80f, 0.9f,  0.8f, 0.0f },    //         fine pale beds
      { 4.2f, 1.10f, 1.2f,  1.0f, 0.0f } },  //         deep
    { { 1.00f, 1.00f, 0, 0, 0 },             // rift
      { 1.25f, 1.20f, 0, 0, 0 },
      { 0.80f, 0.85f, 0, 0, 0 },
      { 1.10f, 1.35f, 0, 0, 0 } },
    { { 1.00f, 1.00f, 1.00f, 0, 0 },         // crater
      { 1.40f, 0.90f, 1.10f, 0, 0 },
      { 0.70f, 1.20f, 0.90f, 0, 0 },
      { 1.15f, 1.05f, 1.25f, 0, 0 } },
};

/// The grid's variant colouring: raster order, each tile taking its hashed
/// preference unless an already-assigned neighbour holds it (W, NW, NE; on
/// the last column also E, across the wrap), else the next free index — so
/// no two neighbours share a variant (bar the rare wrap-corner case where all
/// four are taken). A pure function of the grid dimensions: it never moves
/// with terrain or the survey, and carries no information about either.
void assign_variants(bake_source& s)
{
    const int n = s.gw * s.gh;
    s.variant.assign(static_cast<std::size_t>(n), 0);
    for (int r = 0; r < s.gh; ++r)
        for (int c = 0; c < s.gw; ++c)
        {
            const int i = r * s.gw + c;
            const auto held = [&](int side) -> unsigned
            {
                const int j = nb_index(s, i, side);
                return j >= 0 ? 1u << s.variant[static_cast<std::size_t>(j)] : 0u;
            };
            // W (unassigned on column 0 — its west is the last column), NW
            // and NE (the row above: always assigned). Three neighbours, four
            // indices: a free one always exists.
            const unsigned used  = (c > 0 ? held(3) : 0u) | held(2) | held(1);
            // The last column also meets column 0 across the wrap; honour it
            // when an index is left, else the wrap seam is the one place a
            // pair may share.
            const unsigned used_e = c == s.gw - 1 ? (used | held(0)) : used;
            const int pref = static_cast<int>(hash01(c, r, 0x7A41u) * k_variant_count) % k_variant_count;
            const auto first_free = [&](unsigned mask) -> int
            {
                for (int k = 0; k < k_variant_count; ++k)
                {
                    const int v = (pref + k) % k_variant_count;
                    if (!(mask & (1u << v)))
                        return v;
                }
                return -1;
            };
            int pick = first_free(used_e);
            if (pick < 0)
                pick = first_free(used);
            s.variant[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(pick);
        }
}

// ---------------------------------------------------------------------------
// Border sets (BL-1251, RENDERING.md § Tiles hold their own ground). Every
// edge between two DIFFERENT terrain families bakes a natural transition
// chosen by the pair. The families group into border classes by how their
// edge reads; the pair's set is the higher-priority class's own set, and the
// other tile is its RECEIVING side (the open ground a fringe steps into):
//
//   forest  > scrub > rock > grass > marsh > sand > snow > urban
//   forest  fringe: trees and undergrowth stepping out
//   scrub   fringe: bushes stepping out
//   rock    scree lip: broken stones spilling onto the soil, a pale lip
//   grass   field edge: a hedge or a furrowed headland on the grass side
//   marsh   reed fringe: damp ground and reed flecks
//   sand    drift lip: pale sand tongues
//   snow    snow drift: white patches
//   (urban is never a source: its neighbours' sets carry its edges)
//   any land against water: the shore shelf, baked from the land|water class
//   boundary itself (bake_window), not from this table.
// Same class, no set (bare against volcanic is rock against rock).
// ---------------------------------------------------------------------------

/// Border class of a variant family: its priority rank (lower = source) and
/// the set it bakes as a source.
struct bclass { std::uint8_t rank; std::uint8_t set; };
inline bclass border_class(std::uint8_t fam)
{
    switch (fam)
    {
    case vf_forest:   return { 0, bs_forest };
    case vf_scrub:    return { 1, bs_scrub };
    case vf_bare:
    case vf_volcanic: return { 2, bs_scree };
    case vf_grass:    return { 3, bs_field };
    case vf_marsh:    return { 4, bs_reed };
    case vf_sand:     return { 5, bs_drift };
    case vf_snow:     return { 6, bs_snow };
    case vf_urban:    return { 7, bs_none };
    default:          return { 255, bs_none };
    }
}

/// Per tile and side, the border set and role; per tile, which RECEIVING
/// sets lie on it or a neighbour (bit = set id) — the scatter pass's cull.
/// A pure function of class and family.
void derive_border_sets(bake_source& s)
{
    const int n = s.gw * s.gh;
    const auto land = static_cast<std::uint8_t>(bake_source::tile_class::land);
    s.bset.assign(static_cast<std::size_t>(n) * 6u, 0u);
    s.near_border.assign(static_cast<std::size_t>(n), 0u);
    // Each field's furrow direction: a pure function of the grid position.
    s.furrow_cs.assign(static_cast<std::size_t>(n) * 2u, 0.0f);
    for (int i = 0; i < n; ++i)
    {
        const double ang = 3.14159265358979 * hash01(i % s.gw, i / s.gw, 0x5F01u);
        s.furrow_cs[2u * i]      = static_cast<float>(std::cos(ang));
        s.furrow_cs[2u * i + 1u] = static_cast<float>(std::sin(ang));
    }
    for (int i = 0; i < n; ++i)
    {
        if (s.cls[i] != land)
            continue;
        const bclass a = border_class(s.family[i]);
        for (int side = 0; side < 6; ++side)
        {
            const int j = nb_index(s, i, side);
            if (j < 0 || s.cls[j] != land)
                continue;
            const bclass b = border_class(s.family[j]);
            if (a.rank == b.rank || a.rank == 255 || b.rank == 255)
                continue;
            const bool src_here = a.rank < b.rank;
            const std::uint8_t set = src_here ? a.set : b.set;
            if (set == bs_none)
                continue;
            s.bset[static_cast<std::size_t>(i) * 6u + side] =
                static_cast<std::uint8_t>(set | (src_here ? 0u : k_bs_recv));
        }
    }
    // Which scatter kinds can stand on each tile (a receiving side of the
    // set; scree also spills a little on its source side), and the same for
    // the neighbour across each side — the scatter pass's per-pixel cull.
    s.border_pts.assign(static_cast<std::size_t>(n), 0u);
    for (int i = 0; i < n; ++i)
        for (int side = 0; side < 6; ++side)
        {
            const std::uint8_t b = s.bset[static_cast<std::size_t>(i) * 6u + side];
            if ((b & k_bs_recv) || (b & k_bs_mask) == bs_scree)
                s.border_pts[i] |= static_cast<std::uint8_t>(1u << (b & k_bs_mask));
        }
    // Land beside water and water beside land: the shore shelf's cull.
    s.coastal.assign(static_cast<std::size_t>(n), 0u);
    const auto water = static_cast<std::uint8_t>(bake_source::tile_class::water);
    for (int i = 0; i < n; ++i)
    {
        if (s.cls[i] != land && s.cls[i] != water)
            continue;
        const std::uint8_t other = s.cls[i] == land ? water : land;
        for (int side = 0; side < 6; ++side)
        {
            const int j = nb_index(s, i, side);
            if (j >= 0 && s.cls[j] == other)
                s.coastal[i] = 1u;
        }
    }
    s.nb_border_pts.assign(static_cast<std::size_t>(n) * 6u, 0u);
    for (int i = 0; i < n; ++i)
        for (int side = 0; side < 6; ++side)
        {
            const int j = nb_index(s, i, side);
            if (j >= 0)
                s.nb_border_pts[static_cast<std::size_t>(i) * 6u + side] = s.border_pts[j];
        }
    for (int i = 0; i < n; ++i)
    {
        std::uint8_t bits = 0;
        const auto mark = [&](int j)
        {
            if (j < 0)
                return;
            for (int side = 0; side < 6; ++side)
            {
                const std::uint8_t b = s.bset[static_cast<std::size_t>(j) * 6u + side];
                if (b & k_bs_recv)
                    bits |= static_cast<std::uint8_t>(1u << (b & k_bs_mask));
            }
        };
        mark(i);
        for (int side = 0; side < 6; ++side)
            mark(nb_index(s, i, side));
        s.near_border[i] = bits;
    }
}

} // namespace

void rederive_border_sets(bake_source& s)
{
    derive_border_sets(s);
}

geometry make_geometry(int gw, int gh, double target_px_per_r, double tilt_sy)
{
    geometry g;
    g.gw = gw;
    g.gh = gh;
    const double period = gw * kSqrt3; // canonical wrap period
    g.W = std::max(1, static_cast<int>(std::lround(period * target_px_per_r)));
    g.s = g.W / period; // re-derived so wrap copies abut exactly
    g.tilt_sy = std::clamp(tilt_sy, 0.3, 1.0);
    if (g.tilt_sy < 1.0)
    {
        const double tilt = std::acos(g.tilt_sy);
        g.lift = 0.9 * std::tan(tilt);
    }
    // Vertical extent: hex tops of row 0 reach y = -1, hex bottoms of the last
    // row reach 1.5 * (gh - 1) + 1. A tilted bake additionally holds displaced
    // peaks and standing trees above row 0 (lift + tree headroom).
    g.y_min = -1.0 - (g.tilt_sy < 1.0 ? g.lift + 0.5 / g.tilt_sy : 0.0);
    const double y_max = 1.5 * (gh - 1) + 1.0;
    g.H = std::max(1, static_cast<int>(std::ceil((y_max - g.y_min) * g.s)));
    return g;
}

bake_source prepare_source(const world& w, entity_id body, bool reveal_all,
                           const recipe_registry* reg)
{
    bake_source s;
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end())
        return s;
    const body_component& b = bit->second;
    // BL-1882: the fog of the seat this client looks from (src/core/viewer.hpp).
    const survey_state fog = seat_survey_of(w, viewing_seat(w), body);
    s.gw = b.grid_width;
    s.gh = b.grid_height;
    const std::size_t n = static_cast<std::size_t>(s.gw) * s.gh;
    s.cls.assign(n, static_cast<std::uint8_t>(bake_source::tile_class::void_));
    s.colour.assign(n, 0u);
    s.height.assign(n, 0.0f);
    s.grad_x.assign(n, 0.0f);
    s.grad_y.assign(n, 0.0f);
    s.relief_bias.assign(n, 0.0f);
    s.roll.assign(n, 0.0f);
    s.jitter.assign(n, 0.0f);
    s.cover.assign(n, static_cast<std::uint8_t>(terrain_cover::none));
    s.density.assign(n, 0);
    s.treeless.assign(n, 0);
    // Only the home world shows greenery (Ben, 2026-12-28). A space body can carry a little grass
    // cover of its own, and is drawn bare all the same.
    const bool living = body == w.home_body || w.home_body == null_entity;
    s.lifeless = !living;
    s.set.assign(n, 0);
    s.landform.assign(n, static_cast<std::uint8_t>(terrain_landform::plains));
    s.lf_links.assign(n, 0);
    s.river_in.assign(n, 0);
    s.river_out.assign(n, 0);
    s.river_flow.assign(n, 0.0f);
    s.near_feature.assign(n, 0);
    // BL-1243: the variant colouring is the grid's alone; family and vector
    // are filled per revealed land tile below (everything else stays neutral).
    assign_variants(s);
    s.family.assign(n, static_cast<std::uint8_t>(vf_none));
    s.vparam.resize(n * k_vparam_count);
    for (std::size_t i = 0; i < n; ++i)
        std::memcpy(&s.vparam[i * k_vparam_count], k_vneutral, sizeof k_vneutral);
    // The river graph whole, mask-blind: accumulated flow is a property of the
    // river, and a visible reach's width must not change when ground upstream
    // is surveyed.
    std::vector<std::uint8_t> raw_in(n, 0), raw_out(n, 0);
    // BL-1253: road and lane tiers, read in this same pass over the tiles.
    s.road.assign(n, 0);
    s.road_sides.assign(n, 0); // BL-1340: which boundaries the roads cross
    s.lane.assign(n, 0);

    for (const auto& [id, t] : w.tiles)
    {
        if (t.body != body)
            continue;
        if (t.grid_x < 0 || t.grid_x >= s.gw || t.grid_y < 0 || t.grid_y >= s.gh)
            continue;
        const std::size_t i = static_cast<std::size_t>(t.grid_y) * s.gw + t.grid_x;
        raw_in[i]  = static_cast<std::uint8_t>(t.river_edges & ~t.river_downstream & 0x3Fu);
        raw_out[i] = static_cast<std::uint8_t>(t.river_edges &  t.river_downstream & 0x3Fu);

        const bool water = t.substrate == terrain_substrate::ocean
                        || t.substrate == terrain_substrate::coast
                        || t.substrate == terrain_substrate::lake;
        const bool seen  = reveal_all
                        || survey_tile_visible(fog, s.gw, s.gh, t.grid_x, t.grid_y);

        if (!seen)
        {
            // Masked ground bakes as the flat lock colour and joins no blend:
            // the lock fill is a statement about knowledge, not terrain, and an
            // interpolated lock edge would leak the shape of unsurveyed ground.
            s.cls[i]    = static_cast<std::uint8_t>(bake_source::tile_class::masked);
            s.colour[i] = k_lock_colour;
            continue;
        }

        s.cls[i]    = static_cast<std::uint8_t>(water ? bake_source::tile_class::water
                                                      : bake_source::tile_class::land);
        // BL-1253: a revealed tile's route (a masked one carries none). Roads
        // on land, lanes on water, as the world lays them; rail (k_route_rail)
        // from the world's track field (BL-1255), over any road on the tile.
        // BL-1375: a road edge may have a WATER end and a run of them IS a bridge
        // (../economy/LOGISTICS.md § 4), so a water tile that carries a crossing is baked
        // like any other: its tier and its side mask are the DECK's. Gating this on land
        // (the pre-bridge guard) left such a tile off the network entirely — so the deck
        // drew nothing, and the LAND side of a shore crossing drew nothing either, because
        // road_links_of asks whether the neighbour is on the network before it sets a link
        // bit. Rail stays a land field (it has no bridge rung yet).
        if (tile_has_road(t))
        {
            // BL-1340: the tile's own tier is the best crossing meeting at it (the weight
            // its run draws at); the mask says which boundaries that run crosses.
            s.road[i] = static_cast<std::uint8_t>(std::min<int>(max_road_tier(t), k_route_highway));
            s.road_sides[i] = t.road_edges;
        }
        if (water && t.lane_level > 0)
            s.lane[i] = t.lane_level;
        if (!water && w.rail_track.count(id) != 0) // BL-1255: the track field draws as rail
            s.road[i] = k_route_rail;
        // BL-1256: the baked ground's own khaki / olive-grey palette (the
        // identity fill, palette::tile_colour, stays the vector fallback's).
        // A space body's plant cover is drawn as the bare ground under it.
        const bool plants = t.cover == terrain_cover::grass || t.cover == terrain_cover::scrub
                         || t.cover == terrain_cover::forest || t.cover == terrain_cover::marsh;
        const terrain_cover cover = plants && !living ? terrain_cover::none : t.cover;
        s.colour[i] = palette::ground_tile_colour(t.substrate, cover, t.cover_density);
        s.height[i] = t.height;
        s.relief_bias[i] = palette::relief_amount(t.landform);
        s.roll[i] = landform_roll(static_cast<std::uint8_t>(t.landform)); // flat land renders flat
        s.jitter[i] = hash01(t.grid_x, t.grid_y, 0xB732u) * 2.0f - 1.0f;
        s.cover[i]   = static_cast<std::uint8_t>(cover);
        s.density[i] = t.cover_density;
        s.treeless[i] = t.substrate == terrain_substrate::icy || !living;
        s.landform[i]  = static_cast<std::uint8_t>(t.landform);
        s.river_in[i]  = raw_in[i];
        s.river_out[i] = raw_out[i];
        if (!water)
        {
            const std::uint8_t fam = variant_family(t.substrate, cover);
            s.family[i] = fam;
            // The world keeps no temperature class; ground that grows grass is temperate.
            // Its edge wanders by column, whole at the wrap, as the climate's own does.
            const float turn = 6.2831853f * t.grid_x / s.gw, ring = s.gw / 56.0f;
            const float stray = sets::fbm(ring * std::cos(turn) + 40.0f, ring * std::sin(turn) + 40.0f, 0xBA4Du, 3) - 0.5f;
            const int   row = std::clamp(t.grid_y + static_cast<int>(std::lround(stray * 0.14f * s.gh)), 0, s.gh - 1);
            const lat_band band = band_for_row(row, s.gh, temperature_class::temperate);
            s.set[i] = sets::kind_of(t.substrate, cover, band == lat_band::subtropical || band == lat_band::tropical,
                                      band == lat_band::tropical);
            if (!living)
                s.set[i] = sets::lifeless_set(s.set[i]);
            if (s.set[i] == sets::k_none) // a tile set has its group's character, not a variant's
                std::memcpy(&s.vparam[i * k_vparam_count], k_vtable[fam][s.variant[i]],
                            sizeof(float) * k_vparam_count);
        }
    }
    // A town's tile keeps the ground of the country round it (RENDERING.md § Installations):
    // the set most of its land neighbours have, the lowest on a tie. Read from a copy, so the
    // order tiles are walked in cannot matter.
    const std::vector<std::uint8_t> country = s.set;
    for (std::size_t i = 0; i < country.size(); ++i)
    {
        if (s.cover[i] != static_cast<std::uint8_t>(terrain_cover::urban) || country[i] != sets::k_none
            || s.cls[i] != static_cast<std::uint8_t>(bake_source::tile_class::land))
            continue;
        int votes[256] = {};
        for (int side = 0; side < 6; ++side)
            if (const int j = nb_index(s, static_cast<int>(i), side); j >= 0)
                ++votes[country[static_cast<std::size_t>(j)]];
        int best = sets::k_fields;
        for (int k = 1; k < 256; ++k)
            if (votes[k] > votes[best] || (votes[k] == votes[best] && k < best && votes[k] > 0))
                best = k;
        // A volcano or a salt lake is one landform, and its town stands on its skirts.
        s.set[i] = static_cast<std::uint8_t>(best == sets::k_cone ? sets::k_ash : best == sets::k_salt ? sets::k_mesas : best);
        if (!living)
            s.set[i] = sets::lifeless_set(s.set[i]);
    }
    derive_features(s, raw_in, raw_out);
    derive_forms(s);
    derive_border_sets(s); // BL-1251

    // Height gradient from neighbour differences — symmetric central
    // differences over the raster (columns wrap, rows clamp). Computed on the
    // tile grain and interpolated per pixel, which is both cheaper and smoother
    // than per-pixel finite differences of the interpolated field.
    for (int r = 0; r < s.gh; ++r)
        for (int c = 0; c < s.gw; ++c)
        {
            const std::size_t i = static_cast<std::size_t>(r) * s.gw + c;
            // col_step is sqrt(3) canonical units; row_step 1.5.
            s.grad_x[i] = static_cast<float>(
                (height_at(s, c + 1, r) - height_at(s, c - 1, r)) / (2.0 * kSqrt3));
            s.grad_y[i] = static_cast<float>(
                (height_at(s, c, r + 1) - height_at(s, c, r - 1)) / (2.0 * 1.5));
        }
    extract_installations(w, body, reg, s); // BL-1241 (structures baked)
    rederive_routes(s); // BL-1253 (roads painted): after the installations, whose plan the pieces read
    return s;
}

namespace {

/// Stamp individual tree canopies over the baked ground (the close tiers'
/// "individual trees"). Forest and scrub tiles scatter hash-positioned
/// canopies — count from cover density, positions/sizes/tints per-tile-hashed
/// so every wrap copy and every chunk agrees; the window is walked with a
/// margin so a canopy spanning a chunk edge renders identically in both
/// chunks. Each tree is a soft drop shadow toward the SE plus a canopy blob
/// lit from the NW — the same light every other pass uses. Stamps respect the
/// tag buffer: a lock-fill or transparent pixel is never painted, so nothing
/// leaks through the survey mask.
///
/// BL-1253: @p which splits the stand around the painted roads. A tree whose
/// standing canopy (or its shadow) would overlap a road's painted reach is
/// drawn AFTER the route pass (which = 2), so a tree in front of a road hides
/// it rather than being painted over; every other tree draws here (which = 1).
/// 0 = every tree, no split. With no road near, 1 draws exactly what 0 does.
enum class tree_set : std::uint8_t { all = 0, clear_of_roads = 1, over_roads = 2 };

/// A forest tree's standing form, in crowns (its crown radius; verticals before
/// the 1/tilt_sy pre-stretch): a pointed crown, wide at its foot, rising from a
/// short trunk (Ben, 2026-11-05). Scrub keeps the round form below. stamp_trees,
/// tree_patch_boxes and the partial re-bake's reach all read these, so the
/// taller crown stays bounded: the crown's tip stands 3.5 crowns above its root
/// in the bake, ~3.8 of the tree's own ground north once the pre-stretch is
/// counted.
inline constexpr float k_conifer_trunk   = 0.50f; ///< Trunk visible below the crown's middle.
inline constexpr float k_conifer_foot    = 0.35f; ///< The crown's foot above the root.
inline constexpr float k_conifer_top     = 3.50f; ///< The crown's tip above the root.
inline constexpr float k_conifer_halfw   = 1.08f; ///< The crown's half-width at its foot.
inline constexpr int   k_conifer_tiers   = 3;     ///< Bough tiers: the silhouette's steps.
/// The round form's top above its root, in crowns (trunk 1.1 + canopy 1.75).
inline constexpr float k_round_top       = 2.85f;

/// One tree of a tile's stand: its root (tile-relative) and crown radius, and
/// whether the stand keeps it (a works' cleared ground thins it). stamp_trees
/// and tree_patch_boxes (BL-1291) share it, so the partial re-bake bounds
/// exactly the trees the stamp draws.
struct stand_tree_t { double ox, oy; float cr; bool kept; };
inline stand_tree_t stand_tree(int cw, int r, int k, float v_clump, float v_size, double g_x, double g_y,
                               float clear_r, bool forest)
{
    stand_tree_t t{};
    const float a1 = hash01(cw, r, 0x7E00u + static_cast<std::uint32_t>(k) * 3u);
    const float a2 = hash01(cw, r, 0x7E01u + static_cast<std::uint32_t>(k) * 3u);
    const float a3 = hash01(cw, r, 0x7E02u + static_cast<std::uint32_t>(k) * 3u);
    const double ang = a1 * 6.283185307;
    const double rad = 0.82 * std::sqrt(a2);
    t.kept = !(rad < clear_r);
    double ox_ = rad * std::cos(ang);
    double oy_ = rad * std::sin(ang) * 0.9;
    if (v_clump > 0.0f)
    {
        // Pull toward the grove: the stand gathers, a glade opens.
        ox_ += (g_x + 0.45 * ox_ - ox_) * v_clump;
        oy_ += (g_y + 0.45 * oy_ - oy_) * v_clump;
        if (std::sqrt(ox_ * ox_ + (oy_ / 0.9) * (oy_ / 0.9)) < clear_r)
            t.kept = false; // the grove still keeps clear of the works
    }
    t.ox = ox_;
    t.oy = oy_;
    t.cr = (0.085f + 0.055f * a3) * (forest ? 1.0f : 0.62f) * v_size;
    return t;
}

/// A tile's stand parameters (its count and its variant's character).
struct stand_t { int n; float v_clump, v_size, v_warm; double g_x, g_y; bool forest; };
inline bool stand_of(const bake_source& src, const bake_params& p, std::size_t i, int cw, int r, stand_t& st)
{
    if (src.cls[i] != static_cast<std::uint8_t>(bake_source::tile_class::land))
        return false;
    const auto cov = static_cast<terrain_cover>(src.cover[i]);
    st.forest = cov == terrain_cover::forest;
    if (!st.forest && cov != terrain_cover::scrub)
        return false;
    const float dens = src.density[i] / 255.0f;
    const float* tv = k_tree_var[src.variant[i]];
    const float  vs = p.variant_strength;
    const float  v_count = 1.0f + (tv[0] - 1.0f) * vs;
    st.v_clump = tv[1] * vs;
    st.v_size  = 1.0f + (tv[2] - 1.0f) * vs;
    st.v_warm  = tv[3] * vs;
    st.n = static_cast<int>(std::lround(
        (st.forest ? 6.0f + 13.0f * dens : 2.0f + 4.0f * dens) * p.tree_density * v_count));
    const double g_ang = hash01(cw, r, 0x7E90u) * 6.283185307;
    const double g_rad = 0.45 * hash01(cw, r, 0x7E91u);
    st.g_x = g_rad * std::cos(g_ang);
    st.g_y = g_rad * std::sin(g_ang) * 0.9;
    return true;
}

/// Whether the flat bake paints ground point (@p x, @p y) as a water tile's.
bool painted_water(const bake_source& src, double x, double y)
{
    double wx, wy;
    coast_warp(src.gw, x, y, wx, wy);
    const int r0 = ifloor(wy / 1.5);
    double best = 1e30;
    bool water = false;
    for (int r = std::max(0, r0); r <= std::min(src.gh - 1, r0 + 1); ++r)
    {
        const double odd = (r & 1) ? 0.5 : 0.0;
        const int c = static_cast<int>(std::lround(wx / kSqrt3 - odd));
        const double d2 = sq(wx - kSqrt3 * (c + odd)) + sq(wy - 1.5 * r);
        if (d2 >= best)
            continue;
        best = d2;
        water = src.cls[static_cast<std::size_t>(r) * src.gw + ((c % src.gw) + src.gw) % src.gw]
             == static_cast<std::uint8_t>(bake_source::tile_class::water);
    }
    return water;
}

void stamp_trees(const bake_source& src, const geometry& g, const bake_params& p,
                 int px0, int py0, int pw, int ph, std::uint32_t* out,
                 const std::uint8_t* tag, tree_set which = tree_set::all)
{
    // An (optionally elliptical) soft blob: bry > brx bakes the pre-stretched
    // verticals an oblique geometry needs, so a canopy squashes back to round
    // under the camera. The distance metric scales dy into the x radius, so
    // the AA edge stays ~1 px on every axis.
    //
    // The centre (bx, by) is in ABSOLUTE bake pixels, and each pixel's offset
    // from it is taken from its absolute index (BL-1243): a centre held
    // relative to the window origin rounds differently in two windows, which
    // moved a canopy's anti-aliased rim by a level across a chunk edge.
    const auto blob = [&](double bx, double by, float brx, float bry,
                          float cr2, float cg2, float cb2, float alpha, bool lit)
    {
        const double lbx = bx - px0, lby = by - py0; // window-local, bounds only
        const int x0i = std::max(0, static_cast<int>(std::floor(lbx - brx - 1.0)));
        const int x1i = std::min(pw - 1, static_cast<int>(std::ceil(lbx + brx + 1.0)));
        const int y0i = std::max(0, static_cast<int>(std::floor(lby - bry - 1.0)));
        const int y1i = std::min(ph - 1, static_cast<int>(std::ceil(lby + bry + 1.0)));
        if (bry <= 0.0f || brx <= 0.0f)
            return;
        const float yscale = brx / bry;
        for (int py_ = y0i; py_ <= y1i; ++py_)
            for (int px_ = x0i; px_ <= x1i; ++px_)
            {
                const std::size_t idx = static_cast<std::size_t>(py_) * pw + px_;
                if (tag[idx] != 1u)
                    continue; // lock fill / transparent margin stays untouched, and a set's water
                const float dx = static_cast<float>((px0 + px_ + 0.5) - bx);
                const float dy = static_cast<float>((py0 + py_ + 0.5) - by) * yscale;
                const float d  = std::sqrt(dx * dx + dy * dy);
                if (d >= brx + 0.8f)
                    continue;
                const float a = alpha * std::clamp((brx + 0.8f - d) / 1.6f, 0.0f, 1.0f);
                float rr = cr2, gg = cg2, bb = cb2;
                if (lit)
                {
                    // Highlight offset toward the NW light, shadowed SE rim.
                    const float lx = dx + brx * 0.35f, ly = dy + brx * 0.35f;
                    const float lt = std::clamp(
                        1.28f - 0.75f * std::sqrt(lx * lx + ly * ly) / brx, 0.55f, 1.28f);
                    rr *= lt; gg *= lt; bb *= lt;
                }
                std::uint32_t& dst = out[idx];
                const float ir = static_cast<float>(palette::col_r(dst));
                const float ig = static_cast<float>(palette::col_g(dst));
                const float ib = static_cast<float>(palette::col_b(dst));
                dst = palette::col32(
                    std::clamp(static_cast<int>(ir + (rr - ir) * a + 0.5f), 0, 255),
                    std::clamp(static_cast<int>(ig + (gg - ig) * a + 0.5f), 0, 255),
                    std::clamp(static_cast<int>(ib + (bb - ib) * a + 0.5f), 0, 255), 255);
            }
    };

    // A pointed crown: tip at (bx, tip_y), its foot at base_y, half_w across
    // there. It narrows to the tip in k_conifer_tiers bough tiers, each flaring
    // toward its foot, so the silhouette steps like a fir; the foot bows like the
    // near rim of a disc seen from the camera. Lit from the NW as blob is: the
    // west flank bright, the east in shade, each tier brighter at its top where
    // the bough catches the sun. Offsets come from absolute pixel indices, so a
    // crown's rim agrees across a chunk edge, like blob's.
    const auto cone = [&](double bx, double tip_y, double base_y, float half_w,
                          float cr2, float cg2, float cb2, float alpha)
    {
        const float span = static_cast<float>(base_y - tip_y);
        if (span <= 0.0f || half_w <= 0.0f)
            return;
        const double lbx = bx - px0;
        const int x0i = std::max(0, static_cast<int>(std::floor(lbx - half_w - 1.0)));
        const int x1i = std::min(pw - 1, static_cast<int>(std::ceil(lbx + half_w + 1.0)));
        const int y0i = std::max(0, static_cast<int>(std::floor(tip_y - py0 - 1.0)));
        const int y1i = std::min(ph - 1, static_cast<int>(std::ceil(base_y - py0 + 1.0)));
        const float tiers = static_cast<float>(k_conifer_tiers);
        for (int py_ = y0i; py_ <= y1i; ++py_)
        {
            const float t = static_cast<float>(((py0 + py_ + 0.5) - tip_y) / span);
            if (t * span < -0.5f)
                continue;
            const float tc   = std::clamp(t, 0.0f, 1.0f);
            const float ft   = tc * tiers;
            const float tier = ft - std::floor(ft);        // 0 at a tier's top, 1 at its foot
            const float w    = half_w * tc * (0.80f + 0.20f * tier);
            for (int px_ = x0i; px_ <= x1i; ++px_)
            {
                const std::size_t idx = static_cast<std::size_t>(py_) * pw + px_;
                if (tag[idx] != 1u)
                    continue; // lock fill / transparent margin stays untouched, and a set's water
                const float dx = static_cast<float>((px0 + px_ + 0.5) - bx);
                const float u0 = dx / half_w;
                const float foot = (1.0f - t) * span - 0.20f * half_w * u0 * u0;
                const float a_x  = std::clamp(w - std::fabs(dx) + 0.5f, 0.0f, 1.0f);
                const float a_y  = std::clamp(foot + 0.5f, 0.0f, 1.0f);
                const float a    = alpha * a_x * a_y;
                if (a <= 0.0f)
                    continue;
                const float u  = std::clamp(dx / std::max(w, 1.0f), -1.0f, 1.0f);
                const float lt = std::clamp((0.90f - 0.34f * u) * (1.12f - 0.26f * tier) * (1.06f - 0.12f * tc),
                                            0.55f, 1.28f);
                std::uint32_t& dst = out[idx];
                const float ir = static_cast<float>(palette::col_r(dst));
                const float ig = static_cast<float>(palette::col_g(dst));
                const float ib = static_cast<float>(palette::col_b(dst));
                dst = palette::col32(
                    std::clamp(static_cast<int>(ir + (cr2 * lt - ir) * a + 0.5f), 0, 255),
                    std::clamp(static_cast<int>(ig + (cg2 * lt - ig) * a + 0.5f), 0, 255),
                    std::clamp(static_cast<int>(ib + (cb2 * lt - ib) * a + 0.5f), 0, 255), 255);
            }
        }
    };

    // Max canopy + shadow reach, canonical units; a tilted bake's standing
    // trees additionally rise by the height displacement plus their own
    // stretched height, so the walk margin grows with them.
    const double margin = 0.6 + (g.lift > 0.0 ? g.lift + 1.4 / g.tilt_sy : 0.0);
    const double wx0 = px0 / g.s - margin, wx1 = (px0 + pw) / g.s + margin;
    const double wy0 = py0 / g.s + g.y_min - margin;
    const double wy1 = (py0 + ph) / g.s + g.y_min + margin;
    const int r_lo = std::max(0, static_cast<int>(std::floor(wy0 / 1.5)));
    const int r_hi = std::min(src.gh - 1, static_cast<int>(std::ceil(wy1 / 1.5)));
    for (int r = r_lo; r <= r_hi; ++r)
    {
        const double odd = (r & 1) ? 0.5 : 0.0;
        const int c_lo = static_cast<int>(std::floor(wx0 / kSqrt3 - odd)) - 1;
        const int c_hi = static_cast<int>(std::ceil (wx1 / kSqrt3 - odd)) + 1;
        for (int c = c_lo; c <= c_hi; ++c)
        {
            const int cw = ((c % src.gw) + src.gw) % src.gw;
            const std::size_t i = static_cast<std::size_t>(r) * src.gw + cw;
            if (src.cls[i] != static_cast<std::uint8_t>(bake_source::tile_class::land))
                continue;
            const auto cov = static_cast<terrain_cover>(src.cover[i]);
            const bool forest = cov == terrain_cover::forest;
            const bool scrub  = cov == terrain_cover::scrub;
            if (!forest && !scrub)
                continue;
            const float dens = src.density[i] / 255.0f;
            // BL-1243: the tile's variant scatters its own stand — denser or
            // sparser, groved around a clearing, larger or younger crowns,
            // warmer or darker leaf. variant_strength 0 is the neutral stand.
            const float* tv = k_tree_var[src.variant[i]];
            const float  vs = p.variant_strength;
            const float  v_count = 1.0f + (tv[0] - 1.0f) * vs;
            const float  v_clump = tv[1] * vs;
            const float  v_size  = 1.0f + (tv[2] - 1.0f) * vs;
            const float  v_warm  = tv[3] * vs;
            const int   n = static_cast<int>(std::lround(
                (forest ? 6.0f + 13.0f * dens : 2.0f + 4.0f * dens) * p.tree_density * v_count));
            // The grove centre a clumped stand gathers around (tile-relative).
            const double g_ang = hash01(cw, r, 0x7E90u) * 6.283185307;
            const double g_rad = 0.45 * hash01(cw, r, 0x7E91u); // off-centre, so groves do not sit on the lattice
            const double g_x = g_rad * std::cos(g_ang), g_y = g_rad * std::sin(g_ang) * 0.9;
            // Hashes key on the WRAPPED coordinate, positions on the unwrapped
            // centre: every wrap copy grows the same trees in the same places.
            const double hx = kSqrt3 * (c + odd);
            const double hy = 1.5 * r;
            const std::uint32_t tc = src.colour[i];
            const float clear_r = installation_clear_radius(src, i); // BL-1241: works stand on cleared ground
            const road_plan plan = tile_road_plan(src, i);           // BL-1253: where a roaded cluster stands
            for (int k = 0; k < n; ++k)
            {
                const stand_tree_t st = stand_tree(cw, r, k, v_clump, v_size, g_x, g_y, clear_r, forest);
                if (!st.kept)
                    continue;
                const double ox_ = st.ox, oy_ = st.oy;
                const double tx  = hx + ox_;
                const double ty  = hy + oy_;
                const float  cr  = st.cr;
                if (!p.standing && src.coastal[i] && painted_water(src, tx, ty))
                    continue; // the coast wandered in past it
                // The 3D ground's woods thin where their group has a glade, and where a form is bare.
                if (!p.standing && src.set[i] != sets::k_none
                    && (sets::growth_at(src.set[i], sets::drawn_at(src.set[i], src.gw, tx, ty, sets::spot_at(src.gw, tx, ty)).a, dens).share < 0.12f
                        || forms::relief_at(src, tx, ty, false).bare > 0.5f))
                    continue;
                // BL-1253: no tree stands on a road or its verges, nor inside a
                // roaded cluster that stepped off the tile centre.
                if (route_clearance(src, tx, ty) < cr + 0.02)
                    continue;
                if (plan.roaded && std::hypot(ox_ - plan.kx, oy_ - plan.ky) < plan.radius + cr)
                    continue;
                if (which != tree_set::all)
                {
                    // The ground points the tree's pixels stand over: its root,
                    // up its standing canopy (~3.1 crowns north once squashed, a
                    // forest tree's pointed crown ~3.8), across its crown and down
                    // its SE shadow.
                    bool over = false;
                    for (int sy = 0; sy < 5 && !over; ++sy)
                        for (int sx = 0; sx < 3 && !over; ++sx)
                        {
                            static constexpr double dyk[5] = { -3.1, -2.0, -1.0, 0.0, 0.85 };
                            static constexpr double dxk[3] = { -1.0, 0.0, 1.3 };
                            const double up = forest && dyk[sy] < 0.0 ? static_cast<double>(k_conifer_top / k_round_top) : 1.0;
                            const double wd = forest && dxk[sx] < 0.0 ? static_cast<double>(k_conifer_halfw) : 1.0;
                            over = route_clearance(src, tx + dxk[sx] * wd * cr, ty + dyk[sy] * up * cr) < 0.0;
                        }
                    if (over != (which == tree_set::over_roads))
                        continue;
                }
                const double pxc = tx * g.s;               // absolute bake pixels
                const double pyc = (ty - g.y_min) * g.s;
                const float  pr  = cr * static_cast<float>(g.s);
                // Canopy ink: the tile's own colour pushed toward deep leaf,
                // varied per tree so a wood is a crowd, not a pattern.
                const float vr = 0.86f + 0.28f * hash01(cw, r, 0x7F00u + static_cast<std::uint32_t>(k));
                // (BL-1256: the leaf a rich green, as it1's stands.)
                const float ts_ = palette::k_tree_tile_share, ls_ = 1.0f - ts_;
                const float cr_ = (palette::col_r(tc) * ts_ + palette::k_tree_leaf.r * ls_) * vr * (1.0f + 0.10f * v_warm);
                const float cg_ = (palette::col_g(tc) * ts_ + palette::k_tree_leaf.g * ls_) * vr * (1.0f + 0.01f * v_warm);
                const float cb_ = (palette::col_b(tc) * ts_ + palette::k_tree_leaf.b * ls_) * vr * (1.0f - 0.08f * v_warm);
                const palette::tree_rgb& shd = palette::k_tree_shadow;
                const palette::tree_rgb& trk = palette::k_tree_trunk;
                if (g.lift > 0.0)
                {
                    // OBLIQUE: the tree STANDS. Its ground point rides the
                    // height displacement; the trunk and canopy bake with
                    // verticals stretched by 1/tilt_sy so the camera squash
                    // returns them to true proportion. Shadow stays on the
                    // ground plane — the depth cue that sells the tilt.
                    const float invsy = static_cast<float>(1.0 / g.tilt_sy);
                    const double ygr  = (ty - src.height[i] * g.lift - g.y_min) * g.s;
                    const float th = pr * (forest ? k_conifer_trunk : 1.1f) * invsy; // trunk height, px
                    blob(pxc + pr * 0.35f, ygr + pr * 0.22f, pr * 0.95f, pr * 0.62f,
                         shd.r, shd.g, shd.b, 0.30f, false);         // ground shadow
                    blob(pxc, ygr - th * 0.5f, std::max(1.2f, pr * 0.16f), th * 0.5f,
                         trk.r, trk.g, trk.b, 0.90f, false);         // trunk
                    if (forest)
                        cone(pxc, ygr - pr * invsy * k_conifer_top, ygr - pr * invsy * k_conifer_foot,
                             pr * k_conifer_halfw, cr_, cg_, cb_, 0.95f); // pointed crown, upright
                    else
                        blob(pxc, ygr - th - pr * invsy * 0.75f, pr, pr * invsy,
                             cr_, cg_, cb_, 0.95f, true);            // scrub's round head, upright
                }
                else
                {
                    // A plan view (the Selection band's page) looks straight down
                    // on a crown, so even a pointed one is round from here.
                    blob(pxc + pr * 0.45f, pyc + pr * 0.42f, pr * 1.0f, pr * 1.0f,
                         shd.r, shd.g, shd.b, 0.30f, false);         // drop shadow, SE
                    blob(pxc, pyc, pr, pr, cr_, cg_, cb_, 0.94f, true); // canopy, lit NW
                }
            }
        }
    }
}

} // namespace

namespace {

/// Where a baked pixel stands on the ground (BL-1242): its owner tile and its
/// position relative to that tile's centre, canonical units, at the WARPED and
/// (on an oblique tier) height-displaced sample point — so a feature pass draws
/// on the same organic edges the ground resolved, rides the lifted terrain, and
/// is wrap-exact (relative to a wrapped owner, never an absolute x).
struct feature_px
{
    float rx = 0.0f, ry = 0.0f;
    std::int32_t owner = -1; ///< -1: no ground here (margin, lock fill).
    float lift = 0.0f;       ///< BL-1253: the oblique displacement the ground here was resolved at (the route pass rides it).
};

// ---------------------------------------------------------------------------
// BL-1256 (ground look C-F) — shared pieces of the relief, water and shadow
// passes. RENDERING.md § Art direction and palette.
// ---------------------------------------------------------------------------

inline float sst01(float e0, float e1, float v)
{
    const float t = std::clamp((v - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

/// The fold field's amplitude: roll_floor and the altitude's share on
/// ROLLING ground (flat land renders flat, Ben 2026-10-10: @p roll, the
/// interpolated roll weight, is 0 on plains and valleys, 1 on highland and
/// the dramatic forms), plus the landform accent from @p shape_bias — the
/// interpolated bias of the rolling tiles only, so a valley adds none. One
/// formula for the base hillshade, the cast-shadow height field and the
/// route pass's slope, so the three agree.
inline float relief_amp(const bake_params& p, float detail_mul, float shape_bias, float h, float swell, float roll)
{
    return p.detail_amp * detail_mul
         * (roll * (p.roll_floor * swell + 0.35f * h) + p.landform_accent * std::fabs(shape_bias));
}

/// The roll's own swell: a low-frequency field (~2.4 canonical, a hex and a
/// half) that lifts some country into hills and lets other country lie
/// nearly flat, so the folds are not one even ripple from coast to coast.
/// Continuous across tiles; sampled at the ground point.
inline float roll_swell(double x, double y, double cell, int cells)
{
    const float n = value_noise(x, y, cell, cells, 0xD381u);
    return 0.30f + 1.40f * n * n * (3.0f - 2.0f * n);
}

/// How far the fold field turns ridged (a range's creases) for a shape bias.
inline float ridge_weight0(const bake_params& p, float shape_bias)
{
    return std::min(1.0f, std::fabs(shape_bias) * p.landform_accent) * p.ridge_strength;
}

/// The fold field's ridged mix: the landform's own (ridge_weight0), then
/// every ground toward roll_ridge — eroded folds with creases, not blobs —
/// or BL-1254's light master fold where that is more.
inline float fold_ridge(const bake_params& p, float rw0, float ck)
{
    return rw0 + (1.0f - rw0) * std::max(0.15f * ck, p.roll_ridge);
}

/// The fold field's noise (BL-1256): two sheared octaves, so the folds of
/// a rolling plain meander in every direction rather than lining up with
/// the lattice (one axis-aligned octave read as rows of bars). Shear keeps
/// it periodic in x (only u's offset moves). In [0, 1], centred on 0.5.
inline float fold_noise(double x, double y, double ca, int na, double cb, int nb)
{
    return 0.62f * value_noise_aniso(x - 0.42 * y, y, ca, na, ca, 0xD371u)
         + 0.38f * value_noise_aniso(x + 0.58 * y, y, cb, nb, cb, 0xD373u);
}

/// value_noise_aniso with its analytic gradient (d/du, d/dv) — the same
/// lattice, fade and wrap, so the value is byte-identical to the plain call.
inline float value_noise_aniso_d(double u, double v, double cu, int period_cells, double cv,
                                 std::uint32_t salt, float& du, float& dv)
{
    const double fu = u / cu, fv = v / cv;
    const int iu = ifloor(fu);
    const int iv = ifloor(fv);
    const float ru = static_cast<float>(fu - iu);
    const float rv = static_cast<float>(fv - iv);
    const float tu = ru * ru * (3.0f - 2.0f * ru);
    const float tv = rv * rv * (3.0f - 2.0f * rv);
    int u0w = iu % period_cells;
    if (u0w < 0)
        u0w += period_cells;
    const int u1w = u0w + 1 == period_cells ? 0 : u0w + 1;
    const float v00 = hash01(u0w, iv,     salt);
    const float v10 = hash01(u1w, iv,     salt);
    const float v01 = hash01(u0w, iv + 1, salt);
    const float v11 = hash01(u1w, iv + 1, salt);
    const float a = v00 + (v10 - v00) * tu;
    const float b = v01 + (v11 - v01) * tu;
    du = ((v10 - v00) * (1.0f - tv) + (v11 - v01) * tv) * 6.0f * ru * (1.0f - ru) / static_cast<float>(cu);
    dv = (b - a) * 6.0f * rv * (1.0f - rv) / static_cast<float>(cv);
    return a + (b - a) * tv;
}

/// The hills under the folds (BL-1256): a broad, smooth field (~1.15 and
/// ~0.75 canonical, sheared both ways) whose long lit and shaded faces give the
/// country its mass — the folds ripple across it. In [0, 1], centred on 0.5.
/// @p gx, @p gy receive its gradient (analytic: the field is smooth, so the
/// exact slope is what a finite difference would approach, at a quarter of
/// the cost).
inline float hill_noise(double x, double y, double ca, int na, double cb, int nb, float& gx, float& gy)
{
    float ua, va, ub, vb;
    const float a = value_noise_aniso_d(x - 0.30 * y, y, ca, na, ca, 0xD391u, ua, va);
    const float b = value_noise_aniso_d(x + 0.70 * y, y, cb, nb, cb, 0xD393u, ub, vb);
    gx = 0.62f * ua + 0.38f * ub;
    gy = 0.62f * (va - 0.30f * ua) + 0.38f * (vb + 0.70f * ub);
    return 0.62f * a + 0.38f * b;
}

/// Periodic lattices of the water's glints (every cell divides the wrap).
struct glint_fields
{
    double sheen_u = 1.0, sheen_v = 1.0, spark = 1.0, swell = 1.0;
    int    sheen_n = 1, spark_n = 1, swell_n = 1;
};

glint_fields make_glint_fields(double period)
{
    glint_fields f;
    const auto cell = [&](double target, int& n) { n = std::max(1, static_cast<int>(std::lround(period / target))); return period / n; };
    f.sheen_u = cell(0.55, f.sheen_n);
    f.sheen_v = 0.045;
    f.spark   = cell(0.030, f.spark_n);
    f.swell   = cell(0.70, f.swell_n);
    return f;
}

/// Specular glints on water at canonical point (x, y): a wind-combed sheen
/// (long streaks, the low sun skimming the swell) and, at the close tiers,
/// sparse sparkles where the swell field turns toward the light. Wrap-exact:
/// every lattice is periodic in x, the streaks' shear moves only u.
void water_glint(double x, double y, const glint_fields& f, float k, bool fine,
                 float& r, float& g, float& b)
{
    const float sw = value_noise(x, y, f.swell, f.swell_n, 0x61A0u);
    const float sh = value_noise_aniso(x - 0.18 * y, y, f.sheen_u, f.sheen_n, f.sheen_v, 0x61A1u);
    const float sheen = (sh - 0.5f) * 2.0f * (0.35f + 0.65f * sw);
    const float m = 1.0f + 0.10f * k * sheen;
    r *= m; g *= m; b *= m;
    if (fine)
    {
        const float n = value_noise(x, y, f.spark, f.spark_n, 0x61A2u);
        const float s = sst01(0.88f, 0.94f, n) * sst01(0.62f, 0.90f, sw) * 0.45f * k;
        r += (206.0f - r) * s;
        g += (202.0f - g) * s;
        b += (188.0f - b) * s;
    }
}

/// The per-pixel base bake for one window: interpolated colour, hillshade,
/// grain, mottle — UNGRADED, stamps and post passes are the orchestrator's
/// (bake_region below). Fills @p tag (1 = a terrain pixel later passes may
/// touch; 0 = transparent margin or the survey lock fill, which must stay
/// EXACT) and @p cover_out (0 = untouchable; 100 = water; 1+cover = land
/// cover class — the edge-ink pass reads it, and because it is resolved at
/// the WARPED sample point, an inked boundary follows the organic edge for
/// free).
void bake_window(const bake_source& src, const geometry& g, const bake_params& p,
                 int px0, int py0, int pw, int ph, std::uint32_t* out,
                 std::uint8_t* tag, std::uint8_t* cover_out, feature_px* fpx)
{
    const double period   = g.gw * kSqrt3;
    const bool   narrow_grid = src.gw < 5; // the gather's wrap round can be non-zero (see there)
    // Resolution-adaptive character (wave 2). The interpolation radius and the
    // detail amplitudes are CANONICAL-scale, so the same numbers that read as
    // painterly at the 24 px tier read as plain blur up close — a colour field
    // 1.4 tiles soft is 70 px soft at 48. As the bake resolution grows past
    // the play tier, tighten the field and lift the detail: res_t is 0 at
    // 24 px/r and 1 from 72 (so the 96 px master takes it whole).
    const float  res_t = static_cast<float>(std::clamp((nominal_s(g) - 24.0) / 48.0, 0.0, 1.0));
    const double R     = p.blend_radius * (1.0 - 0.22 * res_t); // stays > 1 (corner coverage)
    const double R2    = R * R;
    const float  detail_mul = 1.0f + 1.1f * res_t;
    const float  noise_mul  = 1.0f + 1.2f * res_t;
    // Weight EXPONENT sharpening: the coverage radius cannot drop below one
    // tile, so patch crispness at the close tiers comes from steepening the
    // falloff instead — a higher power hands the pixel to its nearest centre
    // and the colour field stops reading as mist without losing coverage.
    const int wpow = 2 + static_cast<int>(std::lround(5.0f * res_t));
    // Light from the north-west, the hillshade convention every panel-C read
    // leans on (and the same warm-up/cool-down direction the relief tint set).
    const float Lx = -0.554700196f, Ly = -0.832050323f;

    // Noise lattices must divide the wrap period EXACTLY or the grain carries a
    // seam at the cylinder join: pick the cell count nearest the target size,
    // then re-derive the cell from the period.
    const auto periodic_cell = [&](double target, int& cells_out) -> double
    {
        cells_out = std::max(1, static_cast<int>(std::lround(period / target)));
        return period / cells_out;
    };
    int noise_cells_a, noise_cells_b, warp_cells, warp_cells2, detail_cells, detail_cells2;
    const double noise_cell_a = periodic_cell(0.90, noise_cells_a);
    const double noise_cell_b = periodic_cell(0.37, noise_cells_b);
    const double warp_cell    = periodic_cell(p.warp_cell, warp_cells);
    const double warp_cell2   = periodic_cell(p.warp_cell * 0.29, warp_cells2);
    const double detail_cell  = periodic_cell(p.detail_cell, detail_cells);
    const double detail_cell2 = periodic_cell(p.detail_cell * 0.41, detail_cells2);
    int detail_cells_b, swell_cells;
    const double detail_cell_b = periodic_cell(p.detail_cell * 0.62, detail_cells_b); // BL-1256: the fold's second octave
    const double swell_cell    = periodic_cell(2.4, swell_cells);                     // BL-1256: the roll's swell
    int hill_cells_a, hill_cells_b;
    const double hill_cell_a   = periodic_cell(1.15, hill_cells_a);                   // BL-1256: the hills
    const double hill_cell_b   = periodic_cell(0.75, hill_cells_b);
    // Close-tier grain: at high bake resolutions (>= 40 px/r: the master) the
    // standard octaves span many texels and the ground reads under-detailed up
    // close — one finer octave keys in on resolution alone.
    int fine_cells = 1;
    const double fine_cell = periodic_cell(0.155, fine_cells);
    const bool   fine_on   = nominal_s(g) >= 40.0;
    // BL-1254 (ground crisper): the crisp key, nominal-keyed — 0 below 40 px
    // per hex (the far page bakes as before), full from 80 px (the 96 px
    // master). A fleck lattice of ~6 px at the master: sub-tile marks, close only.
    const float  ck = p.crisp * static_cast<float>(std::clamp((nominal_s(g) - 40.0) / 40.0, 0.0, 1.0));
    int fleck_cells = 1;
    const double fleck_cell = periodic_cell(0.045, fleck_cells);
    // A cubic soft clip on [-1, 1]: S(+-1) = +-1, slope 1.5 at 0 — a field
    // passed through it keeps its range but firms its transitions. Cheap on
    // purpose: it runs per pixel.
    const auto firm = [](float x) -> float
    {
        x = std::clamp(x, -1.0f, 1.0f);
        return x * (1.5f - 0.5f * x * x);
    };
    const auto sstf = [](float e0, float e1, float v) -> float
    {
        const float t = std::clamp((v - e0) / (e1 - e0), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    };

    // Terrain variant families (BL-1243) and tiles holding their own ground
    // (BL-1251). A land pixel's MATERIAL — colour, per-tile tone, landform
    // accent, the variant vector, the family pattern — comes from the tiles
    // whose centres are nearest a lightly frayed material point, weighted by
    // the pixel's distance e from the bisector to the nearest one: weight 1
    // for the nearest, smoothstep(1 - e / edge_band) for a neighbour, 0 past
    // the band. So a tile is undiluted across its body, a shared edge is a
    // 50/50 mix, and the weights are continuous everywhere (e is a continuous
    // function of the point). Height and slope keep the wide interpolation
    // above. The class gather still reaches 1.5 when the shore shelf or the
    // variants need the far side of a boundary (candidates past R carry no
    // colour weight, and only a centre inside R can own a pixel, so the
    // grid's silhouette is untouched).
    const float  vs    = p.variant_strength;
    const bool   vary  = vs > 0.0f;
    const float  ns    = static_cast<float>(nominal_s(g));
    const bool   band_on = p.edge_band > 0.0f;
    const double band    = std::max(1e-3, static_cast<double>(p.edge_band));
    const double inv2s3  = 1.0 / (2.0 * kSqrt3); // (d_j^2 - d_i^2) / (2 sqrt3): distance to the i|j bisector
    const bool   borders = p.border_strength > 0.0f && ns >= 12.0f
                        && src.bset.size() == src.cls.size() * 6u;
    const bool   items    = borders && fine_on;   // scattered trees, bushes, stones: sub-tile, close only
    const bool   patterns = p.pattern_strength > 0.0f && fine_on;
    const double Rg    = (vary || borders) ? std::max(R, 1.5) : R;
    const double Rg2   = Rg * Rg;
    // Border-set and pattern lattices (all periodic in x, so wrap-exact).
    int ug_cells, hedge_cells, reed_cells, drift_cells, tuss_cells, tuss2_cells;
    const double ug_cell     = periodic_cell(0.085, ug_cells);    // undergrowth patches
    const double hedge_cell  = periodic_cell(0.040, hedge_cells); // hedge clumps
    const double reed_cell   = periodic_cell(0.025, reed_cells);  // reed flecks (across)
    const double drift_cell  = periodic_cell(0.110, drift_cells); // drift / snow tongues
    const double tuss_cell   = periodic_cell(0.070, tuss_cells);  // grass tussocks
    const double tuss2_cell  = periodic_cell(0.085, tuss2_cells); // scrub tussocks
    int ripple_n;
    const double ripple_l    = periodic_cell(0.045, ripple_n);    // dune ripple wavelength
    int scree_n;
    const double scree_cell  = periodic_cell(0.070, scree_n);     // scree stones (pattern)
    struct scatter_kind { int set; double cell; int cells; float rmin, rmax, peak; std::uint32_t salt; double reach; };
    scatter_kind sk[3];
    {
        int c0, c1, c2;
        const double t = periodic_cell(0.16, c0), b = periodic_cell(0.11, c1), st = periodic_cell(0.065, c2);
        sk[0] = { bs_forest, t,  c0, 0.040f, 0.075f, 0.39f, 0x9A10u, 1.3 * 0.50 + 0.12 };
        sk[1] = { bs_scrub,  b,  c1, 0.030f, 0.055f, 0.45f, 0x9A20u, 1.3 * 0.30 + 0.12 };
        sk[2] = { bs_scree,  st, c2, 0.016f, 0.034f, 0.45f, 0x9A30u, 1.3 * 0.34 + 0.12 };
    }
    // Streaks and cracks are sub-tile line work: they would alias on the far
    // tiers, so they fade in from 12 to 24 (streaks) and 16 to 32 (cracks)
    // nominal px per hex; the stipple is close-tier only, like the fine octave.
    const float  streak_gate = std::clamp((ns - 12.0f) / 12.0f, 0.0f, 1.0f);
    const float  crack_gate  = std::clamp((ns - 16.0f) / 16.0f, 0.0f, 1.0f);
    int patch_cells, patch_cells2, streak_cells_l, streak_cells_s, crack_cells, stip_cells;
    const double patch_cell    = periodic_cell(0.85, patch_cells);
    const double patch_cell2   = periodic_cell(0.33, patch_cells2);
    const double streak_long   = periodic_cell(0.50, streak_cells_l);
    const double streak_short  = periodic_cell(0.12, streak_cells_s);
    const double crack_cell    = periodic_cell(0.30, crack_cells);
    const double stip_cell     = periodic_cell(0.10, stip_cells); // finer reads as a value-noise checker
    const glint_fields glint_f = make_glint_fields(period);       // BL-1256: water glints
    constexpr double kStreakK  = 0.57735026918962576; // tan 30 degrees: the two oblique streak directions
    constexpr double kInR      = 0.86602540378443865; // hex inradius: centre to edge midpoint

    const auto sst = [](double e0, double e1, double v) -> double
    {
        const double t = std::clamp((v - e0) / (e1 - e0), 0.0, 1.0);
        return t * t * (3.0 - 2.0 * t);
    };

    // ---- BL-1251: family patterns. A tile's own pattern, in its own frame
    // (rx, ry from its centre — wrap-exact) or on a periodic lattice (q).
    // ---- BL-1251: scattered border items — trees and bushes stepping out
    // of a wood, stones spilling off rock. A jittered periodic lattice; a
    // point EXISTS when its hash falls under the density its own tile's
    // receiving (or source) edges give it, so a point's existence is a
    // function of the point alone: every pixel, window and wrap copy agrees.
    const auto tile_at = [&](double x, double y, int& ti, double& rx, double& ry) -> bool
    {
        const int rc = static_cast<int>(std::lround(y / 1.5));
        double best = 1e30;
        ti = -1;
        for (int r = rc - 1; r <= rc + 1; ++r)
        {
            if (r < 0 || r >= src.gh)
                continue;
            const double odd = (r & 1) ? 0.5 : 0.0;
            const int c0 = static_cast<int>(std::floor(x / kSqrt3 - odd));
            for (int dc = 0; dc <= 1; ++dc)
            {
                const int c = c0 + dc;
                const double dx = x - kSqrt3 * (c + odd), dy = y - 1.5 * r;
                const double d2 = dx * dx + dy * dy;
                if (d2 < best)
                {
                    best = d2;
                    ti = r * src.gw + ((c % src.gw) + src.gw) % src.gw;
                    rx = dx;
                    ry = dy;
                }
            }
        }
        return ti >= 0;
    };
    // Along an edge the scatter comes and goes: a low-frequency field gates
    // the density (gaps, clumps) and stretches the reach, so a receiving tile
    // ringed by its source reads as ground, not as a dotted outline.
    int scat_cells;
    const double scat_cell = periodic_cell(0.32, scat_cells);
    const auto point_density = [&](int set, double x, double y, std::uint32_t& scol) -> float
    {
        // The 3D ground stands a wood's fringe itself (RENDERING.md § The 3D ground).
        if (set == bs_forest && !p.standing)
            return 0.0f;
        int ti; double rx = 0.0, ry = 0.0;
        if (!tile_at(x, y, ti, rx, ry))
            return 0.0f;
        const std::uint8_t* bsp = &src.bset[static_cast<std::size_t>(ti) * 6u];
        // Early out before the noise: no side of this set, or every one
        // beyond the longest reach the stretch below can give.
        {
            const double longest = 1.3 * (set == bs_forest ? 0.50 : set == bs_scrub ? 0.30 : 0.34) + 0.12;
            bool near = false;
            for (int side = 0; side < 6 && !near; ++side)
                near = (bsp[side] & k_bs_mask) == set
                    && kInR - (rx * kNbDx[side] + ry * kNbDy[side]) / kSqrt3 < longest;
            if (!near)
                return 0.0f;
        }
        // Runs with nothing, runs with a little more; the band's inner limit
        // meanders, so the scatter never traces the straight hex edge.
        const float  gate  = 1.6f * static_cast<float>(sst(0.40, 0.80,
                                 value_noise(x, y, scat_cell, scat_cells, 0x9B01u + static_cast<std::uint32_t>(set))));
        if (gate <= 0.0f)
            return 0.0f;
        const double reach = 0.7 + 0.6 * value_noise(x, y, scat_cell, scat_cells, 0x9B11u + static_cast<std::uint32_t>(set));
        const double wander = 0.12 * (value_noise(x, y, scat_cell, scat_cells, 0x9B21u + static_cast<std::uint32_t>(set)) - 0.5) * 2.0;
        float best = 0.0f;
        for (int side = 0; side < 6; ++side)
        {
            if ((bsp[side] & k_bs_mask) != set)
                continue;
            const double e = std::max(0.0, kInR - (rx * kNbDx[side] + ry * kNbDy[side]) / kSqrt3 + wander) / reach;
            const bool recv = (bsp[side] & k_bs_recv) != 0;
            float d = 0.0f;
            if (set == bs_forest)
                d = recv && e < 0.50 ? 0.24f * static_cast<float>(1.0 - e / 0.50) : 0.0f;
            else if (set == bs_scrub)
                d = recv && e < 0.30 ? 0.28f * static_cast<float>(1.0 - e / 0.30) : 0.0f;
            else if (set == bs_scree)
            {
                // Scree falls: it spills from the higher tile onto the lower,
                // and barely at all uphill.
                const int j = nb_index(src, ti, side);
                const float dh = j >= 0 ? (recv ? src.height[j] - src.height[ti] : src.height[ti] - src.height[j]) : 0.0f;
                const float fall = std::clamp(0.25f + 20.0f * dh, 0.0f, 1.0f);
                d = recv ? (e < 0.34 ? 0.28f * fall * static_cast<float>(1.0 - e / 0.34) : 0.0f)
                         : (e < 0.08 ? 0.18f * fall * static_cast<float>(1.0 - e / 0.08) : 0.0f);
            }
            d *= gate;
            if (d > best)
            {
                best = d;
                // The source's ground colours the item: the neighbour across
                // a receiving side, the tile itself on the source side.
                const int j = recv ? nb_index(src, ti, side) : ti;
                scol = j >= 0 ? src.colour[static_cast<std::size_t>(j)] : src.colour[static_cast<std::size_t>(ti)];
            }
        }
        return best;
    };
    // ---- BL-1251: jittered lattices, evaluated ONCE per window. A lattice
    // point (its existence, position, size, turn, colour) is a pure function of
    // (lattice, ix, iy) — hashed from the wrapped cell index, periodic in x —
    // so a window computes each once into an array and every pixel reads it;
    // a point outside the array (it cannot happen inside the margins below,
    // but the rule must not depend on that) is evaluated directly. Window-
    // invariant and wrap-exact by construction.
    // Compact (32 bytes: a window's lattices stay in cache). The position
    // stays double: it is unwrapped, and a float would round a point one
    // period east differently from its copy (the wrap must stay exact).
    struct lpt { double x = 0.0, y = 0.0; float r = 0.0f, var = 1.0f; std::uint32_t col = 0u;
                 std::uint8_t rot = 0, on = 0; };
    struct lattice
    {
        double cell; int cells; std::uint32_t salt;
        int    set;        // > 0: a border scatter, gated by its edge density; 0: a pattern dot field
        float  keep;       // pattern: a dot where hash < keep; scatter: the density's peak
        double rlo, rhi;   // pattern: radius as a fraction of the cell; scatter: canonical units
        int ix0 = 0, iy0 = 0, nx = 0, ny = 0;
        bool built = false;
        std::vector<lpt> pt;
    };
    const auto eval_point = [&](const lattice& L, int ix, int iy) -> lpt
    {
        lpt q;
        const int ixw = ((ix % L.cells) + L.cells) % L.cells;
        const float h0 = hash01(ixw, iy, L.salt);
        if (L.set == 0)
        {
            if (h0 >= L.keep)
                return q;
            q.x   = (ix + 0.15 + 0.7 * hash01(ixw, iy, L.salt + 1u)) * L.cell;
            q.y   = (iy + 0.15 + 0.7 * hash01(ixw, iy, L.salt + 2u)) * L.cell;
            q.r   = static_cast<float>((L.rlo + (L.rhi - L.rlo) * hash01(ixw, iy, L.salt + 3u)) * L.cell);
            q.rot = static_cast<std::uint8_t>(static_cast<int>(hash01(ixw, iy, L.salt + 4u) * 8.0f) & 7);
            q.on  = 1;
            return q;
        }
        if (h0 >= L.keep * p.border_strength)
            return q;
        q.x = (ix + 0.1 + 0.8 * hash01(ixw, iy, L.salt + 1u)) * L.cell;
        q.y = (iy + 0.1 + 0.8 * hash01(ixw, iy, L.salt + 2u)) * L.cell;
        std::uint32_t col = 0u;
        if (h0 >= point_density(L.set, q.x, q.y, col) * p.border_strength)
            return q;
        q.r   = static_cast<float>(L.rlo + (L.rhi - L.rlo) * hash01(ixw, iy, L.salt + 3u));
        q.var = 0.86f + 0.28f * hash01(ixw, iy, L.salt + 4u);
        q.rot = static_cast<std::uint8_t>(static_cast<int>(hash01(ixw, iy, L.salt + 5u) * 8.0f) & 7);
        q.col = col;
        q.on  = 1;
        return q;
    };
    // The window's ground extent, canonical: the pixels' x, and their y plus
    // the oblique lift a pixel's ground can ride (heights are normalised, so
    // lift x 1.5 is a safe bound), widened by two cells either way.
    const double win_x0 = px0 / g.s, win_x1 = (px0 + pw) / g.s;
    const double win_y0 = py0 / g.s + g.y_min, win_y1 = (py0 + ph) / g.s + g.y_min + 1.5 * g.lift;
    lpt spill; // a point outside a lattice's array, evaluated on demand
    const auto get_point = [&](lattice& L, int ix, int iy) -> const lpt&
    {
        if (!L.built)
        {
            L.built = true;
            L.ix0 = static_cast<int>(std::floor(win_x0 / L.cell)) - 2;
            L.iy0 = static_cast<int>(std::floor(win_y0 / L.cell)) - 2;
            L.nx  = static_cast<int>(std::floor(win_x1 / L.cell)) + 3 - L.ix0;
            L.ny  = static_cast<int>(std::floor(win_y1 / L.cell)) + 3 - L.iy0;
            L.pt.resize(static_cast<std::size_t>(L.nx) * L.ny);
            for (int j = 0; j < L.ny; ++j)
                for (int i = 0; i < L.nx; ++i)
                    L.pt[static_cast<std::size_t>(j) * L.nx + i] = eval_point(L, L.ix0 + i, L.iy0 + j);
        }
        const int i = ix - L.ix0, j = iy - L.iy0;
        if (i >= 0 && i < L.nx && j >= 0 && j < L.ny)
            return L.pt[static_cast<std::size_t>(j) * L.nx + i];
        spill = eval_point(L, ix, iy);
        return spill;
    };

    // A jittered-lattice dot field: tufts (round) or stones (angular, in a
    // per-dot rotated frame), lit from the NW with an SE shadow, anti-aliased
    // at the baked pixel. Returns a luminance delta. Cells whose hash is past
    // `keep` are gaps, so the ground between the dots stays calm.
    const double pxw_ = 1.0 / g.s;
    lattice L_tuss  { tuss_cell,  tuss_cells,  0x5F11u, 0, 0.65f, 0.25, 0.40 };
    lattice L_tuss2 { tuss2_cell, tuss2_cells, 0x5F21u, 0, 0.70f, 0.28, 0.45 };
    lattice L_scree { scree_cell, scree_n,     0x5C01u, 0, 0.45f, 0.22, 0.38 };
    const auto dots = [&](lattice& L, double qx, double qy, bool angular,
                          float base, float lit, float shade, float ink) -> float
    {
        const int ix0 = ifloor(qx / L.cell);
        const int iy0 = ifloor(qy / L.cell);
        const double bound = L.rhi * L.cell * 1.5 + pxw_; // the dot, its shadow and its rim
        float val = 0.0f, cov = 0.0f, shadow = 0.0f, rim = 0.0f;
        double front = -1e30;
        // A neighbour cell's dot sits in its middle 70%: skip the cells whose
        // dot cannot reach this point before fetching them.
        const double fx = qx / L.cell - ix0, fy = qy / L.cell - iy0, bc = bound / L.cell;
        for (int dy = -1; dy <= 1; ++dy)
        {
            if ((dy < 0 && fy + 0.15 > bc) || (dy > 0 && 1.15 - fy > bc))
                continue;
            for (int dx = -1; dx <= 1; ++dx)
            {
                if ((dx < 0 && fx + 0.15 > bc) || (dx > 0 && 1.15 - fx > bc))
                    continue;
                const lpt& pt = get_point(L, ix0 + dx, iy0 + dy);
                if (!pt.on)
                    continue;
                const double ddx = qx - pt.x, ddy = qy - pt.y;
                if (std::fabs(ddx) > bound || std::fabs(ddy) > bound)
                    continue;
                const double rr = pt.r;
                double d, ds;
                const double sx = ddx - 0.35 * rr, sy = ddy - 0.35 * rr;
                if (angular)
                {
                    const double ca = k_rot8[pt.rot][0], sa = k_rot8[pt.rot][1];
                    d  = std::max(std::fabs(ddx * ca + ddy * sa), std::fabs(-ddx * sa + ddy * ca));
                    ds = std::max(std::fabs(sx * ca + sy * sa), std::fabs(-sx * sa + sy * ca));
                }
                else
                {
                    d  = std::sqrt(ddx * ddx + ddy * ddy);
                    ds = std::sqrt(sx * sx + sy * sy);
                }
                const float c = static_cast<float>(std::clamp((rr - d) / pxw_ + 0.5, 0.0, 1.0));
                shadow = std::max(shadow, static_cast<float>(std::clamp((rr - ds) / pxw_ + 0.5, 0.0, 1.0)));
                if (c > 0.0f && pt.y > front)
                {
                    front = pt.y;
                    cov = c;
                    val = base + lit * static_cast<float>(std::clamp(-(ddx + ddy) / (2.0 * rr), -1.0, 1.0));
                    // BL-1254: contact ink — a ~1 px line on the dot's rim,
                    // full on its lower (SE, shadowed) half where it meets
                    // the ground, a trace on the lit half.
                    if (ink > 0.0f)
                        rim = static_cast<float>(std::clamp(1.0 - std::fabs(rr - d) / (1.2 * pxw_), 0.0, 1.0))
                            * (ddx + ddy > 0.0 ? 1.0f : 0.3f);
                }
            }
        }
        return cov * val - (1.0f - cov) * shadow * shade - rim * ink;
    };
    const auto family_pattern = [&](std::size_t t, double rx, double ry, double qx, double qy, double wob) -> float
    {
        switch (src.family[t])
        {
        case vf_grass:
            if (src.variant[t] < 2)
            {
                // Cultivated: furrows, one direction per field (tile).
                const double sv  = rx * src.furrow_cs[2 * t] + ry * src.furrow_cs[2 * t + 1];
                const double ph  = sv / 0.075 + 0.5 * wob; // a ploughed line wanders a little
                const double tri = std::fabs((ph - std::floor(ph)) - 0.5) * 2.0; // 0 furrow, 1 ridge
                // BL-1254: a firmer ridge profile, and a light contact ink
                // in the furrow's bottom (tri runs 0 -> 1 over ~3.6 px at the
                // master, so 0.28 is about a pixel).
                const double lo = 0.15 + 0.12 * ck, hi = 0.85 - 0.12 * ck;
                const double ink = ck * 0.05 * (1.0 - sst(0.0, 0.28, tri));
                return static_cast<float>(0.075 * (1.0 + 0.25 * ck) * (sst(lo, hi, tri) - 0.5) - ink);
            }
            // Grassland: tussocks.
            return dots(L_tuss, qx, qy, false, -0.02f, 0.08f, 0.05f, 0.07f * ck);
        case vf_scrub:
            return dots(L_tuss2, qx, qy, false, -0.04f, 0.09f, 0.06f, 0.08f * ck);
        case vf_bare:
        case vf_volcanic:
            // Scree: loose angular stones.
            return dots(L_scree, qx, qy, true, 0.04f, 0.07f, 0.05f, 0.09f * ck);
        case vf_sand:
        {
            // Ripples: a gentle windward slope and a steep lee, the crests
            // running along (0.35, 1), wobbling. x-periodic by construction.
            const double u_ = qx - 0.35 * qy + 0.04 * wob;
            const double ph = u_ / ripple_l;
            const double fr = ph - std::floor(ph);
            const double prof = fr < 0.72 ? fr / 0.72 : (1.0 - fr) / 0.28;
            // BL-1254: a light ink just over each crest, on the lee.
            const double ink = fr < 0.72 ? 0.0 : ck * 0.045 * (1.0 - sst(0.0, 0.22, fr - 0.72));
            return static_cast<float>(0.09 * (prof - 0.5) - ink);
        }
        default:
            return 0.0f;
        }
    };

    // ---- BL-1251: border-set fields. u is the signed distance across the
    // edge, + into the receiving tile, - into the source; every profile is
    // continuous at u = 0, so the two tiles' halves meet without a line.
    const auto border_field = [&](int set, bool recv, double e, std::size_t oi, int side,
                                  double qx, double qy, float& R, float& G, float& B)
    {
        const float  bs = p.border_strength;
        const double u  = recv ? e : -e;
        switch (set)
        {
        case bs_forest:
        case bs_scrub:
        {
            // Undergrowth stepping out of the wood, patchy; fading into it.
            const bool   f    = set == bs_forest;
            const double out  = f ? 0.20 : 0.16;
            const double cov  = (f ? 0.70 : 0.50)
                              * (u >= 0.0 ? 1.0 - sst(0.0, out, u) : 1.0 - sst(0.0, 0.10, -u));
            if (cov <= 0.0)
                return;
            const double patch = sst(0.38, 0.62, value_noise(qx, qy, ug_cell, ug_cells, f ? 0x8A01u : 0x8A02u));
            const float  a = static_cast<float>(cov * (0.25 + 0.55 * patch)) * bs;
            if (f) { R *= 1.0f - 0.42f * a; G *= 1.0f - 0.22f * a; B *= 1.0f - 0.40f * a; }
            else   { R *= 1.0f - 0.25f * a; G *= 1.0f - 0.18f * a; B *= 1.0f - 0.34f * a; }
            return;
        }
        case bs_scree:
        {
            // Gravel spilling onto the soil in drifts (the stones are the
            // scatter's); it fades into the rock without a rim.
            const double cov = 0.35 * (u >= 0.0 ? 1.0 - sst(0.0, 0.16, u) : 1.0 - sst(0.0, 0.06, -u));
            if (cov <= 0.0)
                return;
            const double patch = sst(0.30, 0.70, value_noise(qx, qy, drift_cell, drift_cells, 0x8A03u));
            const float  a = static_cast<float>(cov * patch) * bs;
            R += (138.0f - R) * a; G += (132.0f - G) * a; B += (122.0f - B) * a;
            return;
        }
        case bs_field:
        {
            if (recv || e >= 0.13)
                return; // the field edge is the grass side's, and narrow
            const int tr = static_cast<int>(oi) / src.gw, tc = static_cast<int>(oi) % src.gw;
            // A hand-laid line wanders: a fine wobble on the distance, so the
            // edge never reads as a ruled one.
            e += 0.014 * (value_noise(qx, qy, drift_cell, drift_cells, 0x8B11u) - 0.5) * 2.0;
            if (hash01(tc, tr, 0x5E00u + static_cast<std::uint32_t>(side)) < 0.6f)
            {
                // A hedge: a broken line of dark bushes a little inside the
                // field, its shadow falling inward.
                const double hb = std::max(0.0, 1.0 - sq((e - 0.045) / 0.022));
                const double sb = std::max(0.0, 1.0 - sq((e - 0.085) / 0.020));
                if (hb > 0.0)
                {
                    const double cl = sst(0.38, 0.60, value_noise(qx, qy, hedge_cell, hedge_cells, 0x8B01u));
                    const float  a  = static_cast<float>(hb * (0.15 + 0.85 * cl) * 0.9) * bs;
                    R *= 1.0f - 0.55f * a; G *= 1.0f - 0.35f * a; B *= 1.0f - 0.55f * a;
                }
                if (sb > 0.0)
                {
                    const float s = 1.0f - static_cast<float>(0.15 * sb) * bs;
                    R *= s; G *= s; B *= s;
                }
            }
            else
            {
                // A furrowed headland: furrows running along the edge.
                const double fade = sst(0.0, 0.015, e) * (1.0 - sst(0.06, 0.10, e));
                if (fade <= 0.0)
                    return;
                const double st = 0.5 + 0.5 * std::cos(6.283185307 * e / 0.03);
                const float  a  = static_cast<float>(fade) * bs;
                const float  l  = 1.0f - static_cast<float>(0.10 * st) * a;
                R += (120.0f - R) * 0.22f * a; G += (100.0f - G) * 0.22f * a; B += (70.0f - B) * 0.22f * a;
                R *= l; G *= l; B *= l;
            }
            return;
        }
        case bs_reed:
        {
            const double cov = 0.7 * (u >= 0.0 ? 1.0 - sst(0.0, 0.20, u) : 1.0 - sst(0.0, 0.05, -u));
            if (cov <= 0.0)
                return;
            const float d = 1.0f - static_cast<float>(0.18 * cov) * bs;
            R *= d; G *= d; B *= d;
            const double fl = sst(0.62, 0.75, value_noise_aniso(qx, qy, reed_cell, reed_cells, reed_cell * 3.2, 0x8C01u)) * cov;
            const float  a  = static_cast<float>(fl) * bs;
            R *= 1.0f - 0.35f * a; G *= 1.0f - 0.20f * a; B *= 1.0f - 0.35f * a;
            return;
        }
        case bs_drift:
        case bs_snow:
        {
            // Tongues of the source's ground lying out over the other.
            const bool   sn  = set == bs_snow;
            const double thr = (sn ? 0.35 : 0.40) + (u >= 0.0 ? (sn ? 2.4 : 2.0) * u : (sn ? 4.8 : 4.0) * -u);
            if (thr >= 1.0)
                return;
            const double cov = sst(thr, thr + (sn ? 0.10 : 0.12),
                                   value_noise(qx, qy, drift_cell, drift_cells, sn ? 0x8D02u : 0x8D01u));
            const float  a = static_cast<float>(cov * (sn ? 0.75 : 0.55)) * bs;
            if (sn) { R += (236.0f - R) * a; G += (240.0f - G) * a; B += (244.0f - B) * a; }
            else    { R += (204.0f - R) * a; G += (188.0f - G) * a; B += (148.0f - B) * a; }
            return;
        }
        default:
            return;
        }
    };

    lattice L_scat[3] = {
        { sk[0].cell, sk[0].cells, sk[0].salt, sk[0].set, sk[0].peak, sk[0].rmin, sk[0].rmax },
        { sk[1].cell, sk[1].cells, sk[1].salt, sk[1].set, sk[1].peak, sk[1].rmin, sk[1].rmax },
        { sk[2].cell, sk[2].cells, sk[2].salt, sk[2].set, sk[2].peak, sk[2].rmin, sk[2].rmax },
    };
    const float  sy_up = static_cast<float>(g.tilt_sy); // upright items pre-stretch by 1/tilt_sy
    const double pxw   = 1.0 / g.s;                     // one baked pixel, canonical
    const auto border_items = [&](std::uint8_t bits, double qx, double qy, float& r, float& g_, float& b)
    {
        for (int kk = 0; kk < 3; ++kk)
        {
            const scatter_kind& K = sk[kk];
            if (!(bits & (1u << K.set)))
                continue;
            lattice& L = L_scat[kk];
            const bool stone = K.set == bs_scree;
            const int ix0 = ifloor(qx / K.cell);
            const int iy0 = ifloor(qy / K.cell);
            float  a_top = 0.0f, shadow = 0.0f, cr = 0.0f, cg = 0.0f, cb = 0.0f;
            double front = -1e30;
            // Scatter points sit in a cell's middle 80%; an item reaches at
            // most 1.6 x its largest radius (x 1.2 vertically) plus a pixel.
            const double reach_max = (K.rmax * 1.6 + pxw) * 1.2;
            const double fx = qx / K.cell - ix0, fy = qy / K.cell - iy0, bc = reach_max / K.cell;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                {
                    if ((dy < 0 && fy + 0.1 > bc) || (dy > 0 && 1.1 - fy > bc)
                        || (dx < 0 && fx + 0.1 > bc) || (dx > 0 && 1.1 - fx > bc))
                        continue;
                    const lpt& pt = get_point(L, ix0 + dx, iy0 + dy);
                    if (!pt.on)
                        continue;
                    const double rr  = pt.r;
                    const double ddx = qx - pt.x, ddy = qy - pt.y;
                    const double reach = rr * 1.6 + pxw;
                    if (std::fabs(ddx) > reach || std::fabs(ddy) > reach * 1.2)
                        continue;
                    const float sr = static_cast<float>(palette::col_r(pt.col));
                    const float sg = static_cast<float>(palette::col_g(pt.col));
                    const float sb = static_cast<float>(palette::col_b(pt.col));
                    double d, ds;
                    // A fringe tree stepping out of a forest is that forest's
                    // pointed tree (Ben, 2026-11-05): a crown from 1.7 radii up to
                    // 0.8 down, its half-width growing to one radius at its foot.
                    // Scrub's bushes stay round.
                    const bool   conifer = K.set == bs_forest;
                    double cw_at = 0.0;
                    if (stone)
                    {
                        const double ca = k_rot8[pt.rot][0], sa = k_rot8[pt.rot][1];
                        d = std::max(std::fabs(ddx * ca + ddy * sa), std::fabs(-ddx * sa + ddy * ca));
                        const double sx = ddx - 0.35 * rr, syy = ddy - 0.35 * rr;
                        ds = std::max(std::fabs(sx * ca + syy * sa), std::fabs(-sx * sa + syy * ca));
                    }
                    else
                    {
                        const double vy = ddy * sy_up;
                        d = std::sqrt(ddx * ddx + vy * vy);
                        const double sx = ddx - 0.45 * rr, syy = ddy - 0.42 * rr;
                        ds = std::sqrt(sx * sx + syy * syy);
                    }
                    float a;
                    if (conifer)
                    {
                        const double cv = ddy * sy_up;
                        const double t = std::clamp((cv + 1.7 * rr) / (2.5 * rr), 0.0, 1.0);
                        cw_at = rr * t;
                        a = static_cast<float>(std::clamp((cw_at - std::fabs(ddx)) / pxw + 0.5, 0.0, 1.0)
                                             * std::clamp((0.8 * rr - cv) / pxw + 0.5, 0.0, 1.0)
                                             * std::clamp((cv + 1.7 * rr) / pxw + 0.5, 0.0, 1.0));
                    }
                    else
                        a = static_cast<float>(std::clamp((rr - d) / pxw + 0.5, 0.0, 1.0));
                    const float s = static_cast<float>(std::clamp((rr - ds) / pxw + 0.5, 0.0, 1.0))
                                  * (stone ? 0.30f : 0.32f);
                    shadow = std::max(shadow, s);
                    if (a > 0.0f && pt.y > front)
                    {
                        front = pt.y;
                        a_top = a * 0.95f;
                        float lt;
                        if (stone)
                            lt = 1.0f + 0.35f * static_cast<float>(std::clamp(-(ddx + ddy) / (2.0 * rr), -1.0, 1.0));
                        else if (conifer)
                            lt = std::clamp(0.90f - 0.34f * static_cast<float>(std::clamp(ddx / std::max(cw_at, pxw), -1.0, 1.0)),
                                            0.55f, 1.28f);
                        else
                        {
                            const double lx = ddx + rr * 0.35, ly = ddy * sy_up + rr * 0.35;
                            lt = static_cast<float>(std::clamp(1.28 - 0.75 * std::sqrt(lx * lx + ly * ly) / rr, 0.55, 1.28));
                        }
                        const float k = pt.var * lt;
                        // Coloured from the source's own ground: a stone is the
                        // rock it fell from, a tree the wood's leaf (the forest
                        // stamps' canopy ink), a bush the scrub's.
                        if (stone)                   { cr = sr * 1.10f * k; cg = sg * 1.10f * k; cb = sb * 1.10f * k; }
                        else if (K.set == bs_forest) { cr = (sr * 0.55f + palette::k_fringe_leaf.r) * k; cg = (sg * 0.55f + palette::k_fringe_leaf.g) * k; cb = (sb * 0.55f + palette::k_fringe_leaf.b) * k; }
                        else                         { cr = (sr * 0.70f + 22.0f) * k; cg = (sg * 0.70f + 22.0f) * k; cb = (sb * 0.70f + 10.0f) * k; }
                    }
                }
            if (shadow > 0.0f)
            {
                const float m = 1.0f - shadow;
                r *= m; g_ *= m; b *= m;
            }
            if (a_top > 0.0f)
            {
                r  += (cr - r)  * a_top;
                g_ += (cg - g_) * a_top;
                b  += (cb - b)  * a_top;
            }
        }
    };

    for (int py = 0; py < ph; ++py)
    {
        const double y0_ = (py0 + py + 0.5) / g.s + g.y_min;
        std::uint32_t* row_out = out + static_cast<std::size_t>(py) * pw;

        for (int px = 0; px < pw; ++px)
        {
            const double x0_ = (px0 + px + 0.5) / g.s;

            // Domain warp: displace the sample point by a two-octave vector
            // field BEFORE resolving the owning tile. A class boundary then
            // follows the warped field instead of the hex lattice — the big
            // octave meanders the coastline, the small one FRAYS the straight
            // hex edges the big one merely translates. Periodic in x like
            // every other lattice here. The warp applies to the TILE lookup
            // only; the detail and grain fields below sample unwarped
            // coordinates, so a strong warp cannot swirl the brushwork.
            const double uy = y0_ - g.y_min;
            // The small octave alone (+-1) is also the material's fray (BL-1251).
            float nfx, nfy, nwx, nwy; // each pair shares its lattice (BL-1254: cost)
            value_noise2(x0_, uy, warp_cell2, warp_cells2, 0xA21Cu, 0xB32Du, nfx, nfy);
            value_noise2(x0_, uy, warp_cell,  warp_cells,  0xA11Cu, 0xB22Du, nwx, nwy);
            const double fray_x = (nfx - 0.5) * 2.0;
            const double fray_y = (nfy - 0.5) * 2.0;
            const double wax = (nwx - 0.5) * 2.0 + fray_x * 0.45;
            const double way = (nwy - 0.5) * 2.0 + fray_y * 0.45;
            const double x = x0_ + wax * p.warp_amp;
            const double y = y0_ + way * p.warp_amp;

            // Gather tile-centre candidates within the blend radius of a
            // sample point. Weights are a Wendland-style (R² − d²)^wpow
            // falloff — smooth, compact, cheap; the OWNER (nearest centre)
            // decides the pixel's class, and only candidates of that class
            // blend, so a coastline and a mask edge stay hard while
            // everything inside a class is continuous. A lambda because an
            // oblique bake resolves TWICE: once flat to learn the height,
            // then again at the height-displaced point.
            double best_d2 = 1e30;
            int    owner   = -1;
            std::uint8_t owner_cls = 0;
            struct cand { std::size_t i; double w; double d2; };
            cand cands[24];
            int  ncand = 0;
            double last_sy = y; // the y the owner was resolved at (feature passes)
            const auto gather = [&](double sx, double sy_)
            {
                last_sy = sy_;
                best_d2 = 1e30;
                owner   = -1;
                ncand   = 0;
                const int r_lo = std::max(0, iceil((sy_ - Rg) / 1.5));
                const int r_hi = std::min(src.gh - 1,
                                          ifloor((sy_ + Rg) / 1.5));
                for (int r = r_lo; r <= r_hi; ++r)
                {
                    const double cy   = 1.5 * r;
                    const double dy   = sy_ - cy;
                    const double odd  = (r & 1) ? 0.5 : 0.0;
                    const int    c0   = ifloor(sx / kSqrt3 - odd);
                    // The wrapped column runs alongside c (one division a row,
                    // not two a candidate — BL-1254, cost; the same integers).
                    int cw_run = (c0 - 1) % src.gw;
                    if (cw_run < 0)
                        cw_run += src.gw;
                    for (int dc = -1; dc <= 2; ++dc, cw_run = cw_run + 1 == src.gw ? 0 : cw_run + 1)
                    {
                        const int c  = c0 + dc;
                        const double cx = kSqrt3 * (c + odd);
                        double dx = sx - cx;
                        // Cylinder wrap. c lies within two columns of sx, so
                        // |dx| <= 2 sqrt3 and the round is 0 on any grid of 5+
                        // columns: skipped there (byte-identical, BL-1254 cost).
                        if (narrow_grid)
                            dx -= period * std::round(dx / period);
                        const double d2 = dx * dx + dy * dy;
                        if (d2 >= Rg2)
                            continue;
                        const int cw = cw_run;
                        const std::size_t i = static_cast<std::size_t>(r) * src.gw + cw;
                        if (src.cls[i] == static_cast<std::uint8_t>(bake_source::tile_class::void_))
                            continue;
                        double wgt = 0.0; // past R: a variant neighbour only
                        if (d2 < R2)
                        {
                            const double t = R2 - d2;
                            wgt = t * t;
                            for (int e = 2; e < wpow; ++e)
                                wgt *= t;
                        }
                        if (ncand < 24)
                            cands[ncand++] = { i, wgt, d2 };
                        if (d2 < R2 && d2 < best_d2)
                        {
                            best_d2 = d2;
                            owner   = static_cast<int>(i);
                        }
                    }
                }
            };

            gather(x, y);
            if (owner < 0)
            {
                row_out[px] = 0u; // outside the grid: transparent, canvas bg shows
                continue;
            }
            owner_cls = src.cls[static_cast<std::size_t>(owner)];
            if (owner_cls == static_cast<std::uint8_t>(bake_source::tile_class::masked))
            {
                row_out[px] = k_lock_colour; // flat, unblended, no leak
                continue;
            }

            // OBLIQUE (BL-737): displace by the smoothed height at this point
            // and re-resolve — the ground the camera sees at this row is the
            // terrain standing lift·h higher, so hills grow real silhouettes.
            // A masked re-resolve locks (a peak truncates at the mask edge
            // rather than leaking); the lift is modest, so the projection
            // stays monotonic and needs no occlusion handling.
            double hlift = 0.0; // the oblique displacement the class resolve used
            if (g.lift > 0.0)
            {
                double hw = 0.0, ww = 0.0;
                for (int k = 0; k < ncand; ++k)
                    if (src.cls[cands[k].i] == owner_cls)
                    {
                        hw += cands[k].w * src.height[cands[k].i];
                        ww += cands[k].w;
                    }
                const double h_est = ww > 0.0
                    ? hw / ww
                    : src.height[static_cast<std::size_t>(owner)];
                hlift = h_est * g.lift;
                gather(x, y + hlift);
                if (owner < 0)
                {
                    row_out[px] = 0u;
                    continue;
                }
                owner_cls = src.cls[static_cast<std::size_t>(owner)];
                if (owner_cls == static_cast<std::uint8_t>(bake_source::tile_class::masked))
                {
                    row_out[px] = k_lock_colour;
                    continue;
                }
            }

            cover_out[static_cast<std::size_t>(py) * pw + px] =
                owner_cls == static_cast<std::uint8_t>(bake_source::tile_class::water)
                    ? 100
                    : static_cast<std::uint8_t>(1 + src.cover[static_cast<std::size_t>(owner)]);
            if (fpx)
            {
                // The owner's resolve point: (x, y) flat, or the displaced
                // re-resolve on an oblique tier (the last gather's point).
                const int    orow = owner / src.gw, ocol = owner % src.gw;
                const double ocx  = kSqrt3 * (ocol + ((orow & 1) ? 0.5 : 0.0));
                const double sy_  = last_sy;
                double rdx = x - ocx;
                rdx -= period * std::round(rdx / period);
                feature_px& f = fpx[static_cast<std::size_t>(py) * pw + px];
                f.rx    = static_cast<float>(rdx);
                f.ry    = static_cast<float>(sy_ - 1.5 * orow);
                f.owner = owner;
                f.lift  = static_cast<float>(hlift);
            }
            // The 3D ground's sea shades from shelf to deep across tiles, not tile by tile.
            if (!p.standing && owner_cls == static_cast<std::uint8_t>(bake_source::tile_class::water))
                for (int k = 0; k < ncand; ++k)
                    cands[k].w = sq(Rg2 - cands[k].d2);
            double wsum = 0.0, cr = 0.0, cg = 0.0, cb = 0.0;
            double hsum = 0.0, gx = 0.0, gy = 0.0, rb = 0.0, jt = 0.0, rl = 0.0, rsb = 0.0;

            for (int k = 0; k < ncand; ++k)
            {
                const std::size_t i = cands[k].i;
                if (src.cls[i] != owner_cls)
                    continue;
                const double wgt = cands[k].w;
                const std::uint32_t col = src.colour[i];
                wsum += wgt;
                cr += wgt * palette::col_r(col);
                cg += wgt * palette::col_g(col);
                cb += wgt * palette::col_b(col);
                hsum += wgt * src.height[i];
                gx   += wgt * src.grad_x[i];
                gy   += wgt * src.grad_y[i];
                rb   += wgt * src.relief_bias[i];
                jt   += wgt * src.jitter[i];
                rl   += wgt * src.roll[i];
                rsb  += wgt * src.roll[i] * src.relief_bias[i];
            }
            if (wsum <= 0.0)
            {
                const std::uint32_t col = src.colour[static_cast<std::size_t>(owner)];
                row_out[px] = col;
                tag[static_cast<std::size_t>(py) * pw + px] = 1;
                continue;
            }
            const double inv = 1.0 / wsum;
            float r_ = static_cast<float>(cr * inv);
            float g_ = static_cast<float>(cg * inv);
            float b_ = static_cast<float>(cb * inv);
            const float h    = static_cast<float>(hsum * inv);
            const float gxx  = static_cast<float>(gx * inv);
            const float gyy  = static_cast<float>(gy * inv);
            float bias = static_cast<float>(rb * inv);
            float jtt  = static_cast<float>(jt * inv);
            // BL-1256: the landform bias as terrain SHAPE — the wide smooth
            // interpolation, never the material's edge band — drives the
            // relief's amplitude and folding, so relief is continuous across
            // tiles (no hex-shaped relief) and matches the cast-shadow field.
            // Flat land renders flat (Ben, 2026-10-10): the shape reads the
            // ROLLING tiles' bias only (a valley is flat), and the roll
            // weight eases every rolling term out across the same wide
            // interpolation — never a step at a hex.
            const float shape_bias = static_cast<float>(rsb * inv);
            const float roll       = static_cast<float>(rl * inv);

            const bool land = owner_cls == static_cast<std::uint8_t>(bake_source::tile_class::land);
            bool set_water = false; // a pool or a lake a tile set draws

            // BL-1251: THE MATERIAL. Land candidates near the frayed material
            // point (it rides the same oblique lift as the class resolve), the
            // nearest weighted 1 and each neighbour by the edge band.
            struct mcand { std::size_t i; double d2, rx, ry; float w; };
            mcand mc[16];
            int   nmc = 0;
            int   mo  = -1;          // the material owner: the nearest land centre
            double mpx = x0_, mpy = y0_ + hlift;
            double frx = 0.0, fry = 0.0; // the fray (patterns sample the unfrayed ground point)
            if (land && band_on)
            {
                // The fray: the class warp's small octave, scaled down — the
                // material edge wanders a little, never off its hex.
                frx = fray_x * p.material_fray;
                fry = fray_y * p.material_fray;
                mpx += frx;
                mpy += fry;
                // FAST PATH: the hex the material point stands in (its nearest
                // centre lies in one of the two rows around it, at the rounded
                // column). When that tile is of the pixel's class it is the
                // owner, and only its six neighbours can lie within the band —
                // the distance to the shared edge is the bisector distance.
                {
                    const int r0 = std::clamp(ifloor(mpy / 1.5), 0, src.gh - 1);
                    int    br = -1, bc = 0;
                    double bd2 = 1e30, bdx = 0.0, bdy = 0.0;
                    for (int r = r0; r <= std::min(r0 + 1, src.gh - 1); ++r)
                    {
                        const double odd = (r & 1) ? 0.5 : 0.0;
                        const int    c   = ifloor(mpx / kSqrt3 - odd + 0.5);
                        const double dx  = mpx - kSqrt3 * (c + odd), dy = mpy - 1.5 * r;
                        const double d2  = dx * dx + dy * dy;
                        if (d2 < bd2) { bd2 = d2; br = r; bc = c; bdx = dx; bdy = dy; }
                    }
                    const std::size_t bi = static_cast<std::size_t>(br) * src.gw
                                         + static_cast<std::size_t>(((bc % src.gw) + src.gw) % src.gw);
                    if (br >= 0 && src.cls[bi] == owner_cls)
                    {
                        mc[nmc++] = { bi, bd2, bdx, bdy, 1.0f };
                        mo = 0;
                        for (int side = 0; side < 6; ++side)
                        {
                            const double e = std::max(0.0, 0.86602540378443865
                                           - (bdx * kNbDx[side] + bdy * kNbDy[side]) / kSqrt3);
                            if (e >= band)
                                continue;
                            const hex_neighbors::coord nb = hex_neighbors::neighbour(bc, br, side);
                            if (nb.gy < 0 || nb.gy >= src.gh)
                                continue;
                            const std::size_t j = static_cast<std::size_t>(nb.gy) * src.gw
                                                + static_cast<std::size_t>(((nb.gx % src.gw) + src.gw) % src.gw);
                            if (src.cls[j] != owner_cls)
                                continue;
                            const double t = 1.0 - e / band;
                            mc[nmc++] = { j, 0.0, bdx - kNbDx[side], bdy - kNbDy[side],
                                          static_cast<float>(t * t * (3.0 - 2.0 * t)) };
                        }
                    }
                }
                constexpr double MR = 1.55, MR2 = MR * MR; // past the farthest centre a band can reach (sqrt(1.07^2 + 2 sqrt3 * 0.13 + fray))
                const int r_lo = std::max(0, iceil((mpy - MR) / 1.5));
                const int r_hi = std::min(src.gh - 1, ifloor((mpy + MR) / 1.5));
                double dmin2 = 1e30;
                const bool slow = nmc == 0; // the class warp carried land into a non-land hex
                for (int r = r_lo; slow && r <= r_hi; ++r)
                {
                    const double odd = (r & 1) ? 0.5 : 0.0;
                    const double dy  = mpy - 1.5 * r;
                    const int    c0  = ifloor(mpx / kSqrt3 - odd);
                    for (int dc = -1; dc <= 2 && nmc < 16; ++dc)
                    {
                        const int c = c0 + dc; // unwrapped beside mpx: dx needs no wrap
                        const double dx = mpx - kSqrt3 * (c + odd);
                        const double d2 = dx * dx + dy * dy;
                        if (d2 >= MR2)
                            continue;
                        const int cw = ((c % src.gw) + src.gw) % src.gw;
                        const std::size_t i = static_cast<std::size_t>(r) * src.gw + cw;
                        if (src.cls[i] != owner_cls)
                            continue;
                        mc[nmc++] = { i, d2, dx, dy, 0.0f };
                        if (d2 < dmin2)
                        {
                            dmin2 = d2;
                            mo = nmc - 1;
                        }
                    }
                }
                if (!slow)
                {
                    // The fast path filled the candidates and weights.
                }
                else if (nmc == 0)
                {
                    // The class warp carried land past every land centre in
                    // reach: the class owner's material, alone.
                    const int orow = owner / src.gw, ocol = owner % src.gw;
                    double dx = mpx - kSqrt3 * (ocol + ((orow & 1) ? 0.5 : 0.0));
                    dx -= period * std::round(dx / period);
                    mc[nmc++] = { static_cast<std::size_t>(owner), 0.0, dx, mpy - 1.5 * orow, 1.0f };
                    mo = 0;
                }
                else
                {
                    int kept = 0;
                    for (int k = 0; k < nmc; ++k)
                    {
                        const double e = (mc[k].d2 - dmin2) * inv2s3;
                        if (e >= band)
                            continue;
                        const double t = 1.0 - e / band;
                        mcand m = mc[k];
                        m.w = static_cast<float>(t * t * (3.0 - 2.0 * t));
                        if (k == mo)
                            mo = kept;
                        mc[kept++] = m;
                    }
                    nmc = kept;
                }
                double mws = 0.0, mr = 0.0, mg = 0.0, mb = 0.0, mj = 0.0, mbias = 0.0;
                for (int k = 0; k < nmc; ++k)
                {
                    const double w = mc[k].w;
                    const std::uint32_t col = src.colour[mc[k].i];
                    mws   += w;
                    if (src.set[mc[k].i] == sets::k_none)
                    {
                        mr += w * palette::col_r(col);
                        mg += w * palette::col_g(col);
                        mb += w * palette::col_b(col);
                    }
                    mj    += w * src.jitter[mc[k].i];
                    mbias += w * src.relief_bias[mc[k].i];
                }
                const double mi = 1.0 / mws;
                // Tile sets (tile_sets.hpp): a set's tile takes its group's ground in place
                // of the flat colour, read at the canonical point the 3D ground raises.
                sets::spot sp;
                bool have_sp = false;
                double pool = 0.0; // the share of open water the sets draw here
                for (int k = 0; k < nmc; ++k)
                {
                    const std::uint8_t kind = src.set[mc[k].i];
                    if (kind == sets::k_none)
                        continue;
                    float w = mc[k].w;
                    bool done = false;
                    // Tiles of one kind share its group, or their run where a run has one form.
                    const auto same = [&](int q) {
                        return src.set[mc[q].i] == kind && (!sets::one_form(kind) || src.seat[mc[q].i] == src.seat[mc[k].i]);
                    };
                    for (int q = 0; q < k && !done; ++q)
                        done = same(q);
                    if (done)
                        continue;
                    for (int q = k + 1; q < nmc; ++q)
                        if (same(q))
                            w += mc[q].w;
                    if (!have_sp)
                    {
                        sp = sets::spot_at(src.gw, x0_, y0_ + hlift);
                        have_sp = true;
                        if (kind == sets::k_mesas || kind == sets::k_cone) // their paint follows their height round a road
                        {
                            sp.a.ease = forms::relief_at(src, x0_, y0_ + hlift, false).ease;
                            sp.b.ease = sp.a.ease;
                        }
                    }
                    const sets::rgb c = sets::paint(kind, sets::drawn_at(kind, src.gw, x0_, y0_ + hlift, forms::spot_for(src, kind, static_cast<int>(mc[k].i), sp, x0_, y0_ + hlift)),
                                                    static_cast<float>(1.0 / g.s));
                    mr += w * c.r;
                    mg += w * c.g;
                    mb += w * c.b;
                    pool += w * c.water;
                }
                set_water = pool * mi > 0.5;
                r_   = static_cast<float>(mr * mi);
                g_   = static_cast<float>(mg * mi);
                b_   = static_cast<float>(mb * mi);
                jtt  = static_cast<float>(mj * mi);
                bias = static_cast<float>(mbias * mi);
            }

            // BL-1243: this pixel's variant vector, scaled from neutral by
            // variant_strength. Blending the VECTOR (never picking one) is
            // the cross-fade: tone, hue and texture mix slide continuously
            // from one tile's variant to the next, so no variant edge exists
            // — now within the material's edge band (BL-1251), so a tile's
            // variant holds across its body.
            float vv[k_vparam_count];
            const bool vland = vary && land;
            if (vland)
            {
                double acc[k_vparam_count] = {};
                double vw = 0.0;
                if (band_on)
                {
                    for (int k = 0; k < nmc; ++k)
                    {
                        const double w = mc[k].w;
                        vw += w;
                        const float* vp = &src.vparam[mc[k].i * k_vparam_count];
                        for (int j = 0; j < k_vparam_count; ++j)
                            acc[j] += w * vp[j];
                    }
                }
                else
                {
                    // The pre-BL-1251 soft falloff, (1.5^2 - d^2)^2.
                    for (int k = 0; k < ncand; ++k)
                    {
                        if (src.cls[cands[k].i] != owner_cls || cands[k].d2 >= 2.25)
                            continue;
                        const double t = 2.25 - cands[k].d2;
                        const double w = t * t;
                        vw += w;
                        const float* vp = &src.vparam[cands[k].i * k_vparam_count];
                        for (int j = 0; j < k_vparam_count; ++j)
                            acc[j] += w * vp[j];
                    }
                }
                const double vinv = vw > 0.0 ? 1.0 / vw : 0.0;
                for (int j = 0; j < k_vparam_count; ++j)
                {
                    const float blended = vw > 0.0 ? static_cast<float>(acc[j] * vinv) : k_vneutral[j];
                    vv[j] = k_vneutral[j] + (blended - k_vneutral[j]) * vs;
                }
            }
            float vpatch = 0.0f; // the broad patch field, reused by the hue drift below

            // BL-1251: the families' grain and patterns, blended by the
            // material weights (a tile's own pattern across its body).
            float grain_mul = 1.0f, pat = 0.0f;
            if (land && band_on && patterns)
            {
                double gm = 0.0, pp = 0.0, ws = 0.0;
                for (int k = 0; k < nmc; ++k)
                {
                    const double w = mc[k].w;
                    ws += w;
                    if (src.set[mc[k].i] != sets::k_none)
                    {
                        gm += 0.6 * w; // its set paints its own pattern
                        continue;
                    }
                    const std::uint8_t fam = src.family[mc[k].i];
                    gm += w * (fam < vf_count ? k_fam_grain[fam] : 1.0f);
                    pp += w * family_pattern(mc[k].i, mc[k].rx - frx, mc[k].ry - fry, x0_, uy + hlift,
                                             0.25 * (fray_x + fray_y)); // +-0.5, the warp's small octave: free
                }
                grain_mul = 1.0f + (static_cast<float>(gm / ws) - 1.0f) * p.pattern_strength;
                pat       = static_cast<float>(pp / ws) * p.pattern_strength;
            }

            float lum = 1.0f;
            if (land)
            {
                // Fractal height detail: a noise field ADDED to the interpolated
                // tile height before shading, its amplitude growing with the
                // landform bias — plains stay calm, a range reads craggy. The
                // hillshade then runs on the combined gradient (tile gradient +
                // finite-difference gradient of the detail field), which is
                // what gives the ground painterly terrain texture at sub-tile
                // scale instead of a per-hex mosaic.
                // BL-1256: the amplitude's floor is roll_floor — on ROLLING
                // ground only (flat land renders flat, Ben 2026-10-10: the
                // roll weight is 0 on plains and valleys); it reads the SHAPE
                // bias, and a variant's roughness moves it only a third as
                // far as it did, so no tile's relief stops at its hex.
                const float amp = relief_amp(p, detail_mul, shape_bias, h,
                                             roll_swell(x0_, uy + hlift, swell_cell, swell_cells), roll)
                                * (vland ? 1.0f + (vv[vp_detail] - 1.0f) * 0.35f : 1.0f);
                // The GRADIENT reads the low octave only, central-differenced
                // at half a cell: a fine octave in the slope is per-pixel
                // speckle, not terrain. The fine octave still contributes to
                // the VALUE below, where it reads as surface variation.
                //
                // RIDGED MIX (the "sharper hills" ruling, Ben 2026-09-01): on
                // strongly-biased landforms the smooth field folds toward
                // ridged noise (0.25 − |n − 0.5|), whose |·| kink puts a hard
                // crease at every crest — a range then shades as ridge lines
                // instead of soft blobs. The finite differences pick the
                // crease up for free.
                const float ridge_w0 = ridge_weight0(p, shape_bias);
                // BL-1254: every ground folds a little at the master (a plain
                // gently, a range as before), so the relief has creases to
                // shade and ink rather than soft swells only.
                const float ridge_w = fold_ridge(p, ridge_w0, ck); // BL-1256: plains fold too
                const auto fold = [&](float n) -> float
                {
                    const float smooth = n - 0.5f;
                    const float ridged = (0.25f - std::fabs(n - 0.5f)) * 2.0f;
                    return smooth + (ridged - smooth) * ridge_w;
                };
                const auto detail_lo = [&](double sx, double sy) -> float
                {
                    return fold(fold_noise(sx, sy, detail_cell, detail_cells, detail_cell_b, detail_cells_b));
                };
                // BL-1256: the relief is sampled at the GROUND point (the
                // oblique lift included), so a fold rides its hill and the
                // cast-shadow pass reads the same field.
                const double gry = uy + hlift;
                // BL-1254: the gradient's span narrows at the master (half a
                // cell -> a fifth), so a fold resolves as a crease a few
                // pixels wide instead of a swell twenty wide.
                // Flat land renders flat: on wholly flat ground (roll 0, no
                // rolling bias) the fold field's amplitude and its crease
                // ink both weigh 0, so it is not sampled at all.
                float ddx = 0.0f, ddy = 0.0f, n_c = 0.0f, d0 = 0.0f;
                if (roll > 0.0f || shape_bias != 0.0f)
                {
                    const double eps = detail_cell * (0.5 - 0.3 * ck);
                    ddx = (detail_lo(x0_ + eps, gry) - detail_lo(x0_ - eps, gry))
                        / static_cast<float>(2.0 * eps);
                    ddy = (detail_lo(x0_, gry + eps) - detail_lo(x0_, gry - eps))
                        / static_cast<float>(2.0 * eps);
                    n_c = fold_noise(x0_, gry, detail_cell, detail_cells, detail_cell_b, detail_cells_b);
                    d0  = fold(n_c) * 0.7f
                        + (value_noise(x0_, gry, detail_cell2, detail_cells2, 0xD372u) - 0.5f) * 0.3f;
                }

                // Two shade terms with their own scales: tile slopes are tiny
                // (heights are 0-1 across a whole continent) and take the big
                // gain; the detail slope is order-1 and takes amp alone. The
                // clamp widens with resolution — a close tier is allowed
                // deeper shadow.
                // (BL-1254: the narrower gradient span reads a fold's slope
                // whole where the half-cell span averaged it across the crease;
                // the rock exposure keeps to the swell-scale slope it was
                // tuned on, or every fold on a grassy slope sheds to rock.)
                const float rock_k = 1.0f - 0.40f * ck;
                const float tgx = gxx + ddx * amp * rock_k;
                const float tgy = gyy + ddy * amp * rock_k;
                // BL-1254: at the master a plain's soft swells — the largest
                // soft blotches on the ground — ease, so its definition comes
                // from the creases, grain and patterns instead; a range keeps
                // its full shading (the narrower gradient span already
                // steepens its folds).
                // (BL-1256: plain_ease, 0 by default — plains roll.)
                const float soft_ease = 1.0f - p.plain_ease * ck * (1.0f - ridge_w0);
                const float dshade = (ddx * Lx + ddy * Ly) * amp * 0.75f * soft_ease;
                // BL-1256: the hills' long faces, under the folds.
                float hshade = 0.0f;
                if (p.hill_amp > 0.0f && roll > 0.0f)
                {
                    float hx, hy;
                    hill_noise(x0_, gry, hill_cell_a, hill_cells_a, hill_cell_b, hill_cells_b, hx, hy);
                    hshade = (hx * Lx + hy * Ly) * p.hill_amp * roll; // flat land: no hills
                }
                const float shade = p.hillshade_sign * ((gxx * Lx + gyy * Ly) * p.relief_gain * tilt_weight(p, roll)
                                                        + dshade + hshade);
                // BL-1256: a wide value range — lit slopes toward a warm
                // off-white, slopes turned from the light toward black (the
                // grade's S-curve then holds it). The clamp still widens with
                // resolution, as before.
                const float rk = 0.8f + 0.2f * res_t;
                lum += std::clamp(shade, -p.shade_lo * rk, p.shade_hi * rk);
                if (ck > 0.0f)
                {
                    // BL-1254: contact ink on the relief's creases — the fold
                    // line (n = 0.5, where the ridged mix kinks) inked ~1.5 px
                    // wide, full on the side turned from the light, a trace on
                    // the lit side; light on a plain, firmer on a range.
                    const float crease = 1.0f - std::fabs(2.0f * n_c - 1.0f);
                    const float line   = sstf(0.93f, 0.985f, crease);
                    if (line > 0.0f)
                        lum -= ck * line * (0.012f * roll + 0.16f * ridge_w0) // BL-1256: a fold, not a contour line; flat land has none
                             * (p.hillshade_sign * dshade < 0.0f ? 1.0f : 0.45f);
                }

                // Slope rock exposure: steep ground sheds its cover colour
                // toward bare rock, which is what makes a hillside read as a
                // HILL rather than as shaded grass. Strongest at close tiers.
                const float slope = std::sqrt(tgx * tgx + tgy * tgy);
                const float rock_t = std::clamp((slope - (0.55f - (vland ? vv[vp_rock] : 0.0f))) * 1.2f,
                                                0.0f, 1.0f)
                                   * p.rock_exposure * (0.35f + 0.65f * res_t);
                if (rock_t > 0.0f)
                {
                    r_ += (122.0f - r_) * rock_t;
                    g_ += (112.0f - g_) * rock_t;
                    b_ += (100.0f - b_) * rock_t;
                }
                // Altitude lift, the landform's own signed bias, and the detail
                // field's own value (a crag's top is lit even side-on).
                // (BL-1256: the detail's own value is a range's — on a rolling
                // plain it read as blotches, so it scales with the landform.)
                lum += (h - 0.45f) * p.altitude_gain + bias * 0.30f
                     + d0 * amp * 0.8f * soft_ease * (0.35f + 0.65f * std::min(1.0f, std::fabs(shape_bias) * p.landform_accent));
                // Painterly patchiness: a WHISPER of per-tile jitter (this is
                // the hex-mosaic dial — the detail field carries the texture
                // now), then fine grain.
                lum += jtt * p.jitter;
                // BL-1254: the broad octave (~35 px blobs at the master) is
                // the softest thing on the ground; it hands over to the crisp
                // grain below as the crisp key rises, and is not sampled at
                // all at the master (its cost pays for the flecks').
                if (ck < 1.0f)
                {
                    const float n2 = value_noise(x0_, uy, noise_cell_b, noise_cells_b, 0xFAB1u);
                    lum += (n2 - 0.5f) * 2.0f * p.noise_strength * noise_mul * grain_mul * (1.0f - ck);
                }
                if (fine_on)
                {
                    const float n3 = value_noise(x0_, uy, fine_cell, fine_cells, 0x51D3u);
                    float g3 = (n3 - 0.5f) * 2.0f;
                    if (ck > 0.0f)
                        g3 += (firm(g3) - g3) * ck; // firmer grain edges
                    lum += g3 * 0.5f * (1.2f + 2.2f * res_t) * p.noise_strength * grain_mul * (1.0f + 0.25f * ck);
                    if (ck > 0.0f)
                    {
                        // Flecks: the tails of a ~4 px lattice, cut with a
                        // firm edge — pale and dark marks, sparse, scaled by
                        // the family's grain.
                        const float n4 = value_noise(x0_, uy, fleck_cell, fleck_cells, 0x51E4u);
                        const float fl = sstf(0.66f, 0.72f, n4) - sstf(0.66f, 0.72f, 1.0f - n4);
                        lum += ck * 0.045f * grain_mul * fl;
                    }
                }
                lum += pat; // BL-1251: furrows, tussocks, scree, ripples
                if (vland)
                {
                    // The variant's texture: its tone, then its mix over the
                    // shared field bank. Each field is sampled only where the
                    // blended mix gives it weight, so a plain pays for its
                    // patches and stipple, never for a dune's ripples.
                    lum += vv[vp_tone];
                    vpatch = (value_noise(x0_, uy, patch_cell,  patch_cells,  0x7B01u) - 0.5f) * 1.6f
                           + (value_noise(x0_, uy, patch_cell2, patch_cells2, 0x7B02u) - 0.5f) * 0.6f;
                    // BL-1254: patches with a firmer edge (a brush's, not a
                    // blur's), the same range.
                    if (ck > 0.0f)
                        vpatch += (1.1f * firm(vpatch / 1.1f) - vpatch) * 0.5f * ck;
                    lum += vv[vp_patch] * vpatch * p.mottle; // BL-1256: the broad patches cut
                    // Streaks: a soft band plus a darker crease along each
                    // band's centre line — strata, gullies, ripples, combing.
                    const auto streak = [](float n) -> float
                    {
                        const float c  = 1.0f - std::fabs(2.0f * n - 1.0f);
                        const float c2 = c * c, c6 = c2 * c2 * c2;
                        return (n - 0.5f) * 1.5f - 0.8f * (c6 - 0.14f);
                    };
                    const float sh = vv[vp_streak_h] * streak_gate;
                    const float sa = vv[vp_streak_a] * streak_gate;
                    const float sb = vv[vp_streak_b] * streak_gate;
                    if (sh > 1e-4f)
                        lum += sh * streak(value_noise_aniso(x0_, uy, streak_long, streak_cells_l,
                                                             streak_short, 0x7B03u));
                    if (sa > 1e-4f)
                        lum += sa * streak(value_noise_aniso(x0_ - kStreakK * uy, uy, streak_short,
                                                             streak_cells_s, streak_long, 0x7B04u));
                    if (sb > 1e-4f)
                        lum += sb * streak(value_noise_aniso(x0_ + kStreakK * uy, uy, streak_short,
                                                             streak_cells_s, streak_long, 0x7B05u));
                    const float crk = vv[vp_crack] * crack_gate;
                    if (crk > 1e-4f)
                    {
                        // Crack lines: the n = 0.5 level set of a mid octave,
                        // a thin dark line wandering across the ground.
                        const float n  = value_noise(x0_, uy, crack_cell, crack_cells, 0x7B06u);
                        const float c  = 1.0f - std::fabs(2.0f * n - 1.0f);
                        const float c2 = c * c, c4 = c2 * c2, c8 = c4 * c4;
                        lum -= crk * (2.2f * c8 * c2 - 0.2f);
                    }
                    if (fine_on && vv[vp_stipple] > 1e-4f)
                    {
                        const float n = value_noise(x0_, uy, stip_cell, stip_cells, 0x7B07u);
                        lum += vv[vp_stipple] * (n - 0.5f) * 1.2f;
                    }
                }
            }
            else
            {
                // Water: keep it calm — depth already varies by kind (BL-516's
                // family), so only a whisper of grain so it does not read flat-shaded.
                const float n1 = value_noise(x0_, uy, noise_cell_a, noise_cells_a, 0x5EA0u);
                lum += (n1 - 0.5f) * 2.0f * p.water_noise;
                lum += (h - 0.45f) * 0.06f;
            }
            r_ *= lum; g_ *= lum; b_ *= lum;
            // BL-1256: specular glints on open water — wind-combed sheen and
            // sparse sparkles where the low sun catches the swell.
            if (!land && p.glint_strength > 0.0f && streak_gate > 0.0f)
                water_glint(x0_, uy, glint_f, p.glint_strength * streak_gate, fine_on, r_, g_, b_);

            if (land)
            {
                // Colour mottle: a mid-frequency warm/cool swing so ground
                // varies in HUE as well as luminance — luminance noise alone
                // reads as mist over the smooth colour field, most of all at
                // the close tiers (hence the res_t growth).
                const float mot = (value_noise(x0_, uy, noise_cell_a, noise_cells_a, 0xC01Au)
                                   - 0.5f) * (0.6f + 0.9f * res_t) * p.mottle; // BL-1256: cut
                r_ *= 1.0f + mot * 0.14f;
                g_ *= 1.0f + mot * 0.04f;
                b_ *= 1.0f - mot * 0.10f;
                if (vland)
                {
                    // The variant's hue: a warm/cool drift across the whole
                    // tile, and patches that green or dry within it.
                    const float wm = vv[vp_warm];
                    const float hp = vv[vp_patch_hue] * vpatch;
                    r_ *= (1.0f + 0.045f * wm) * (1.0f - 0.03f * hp);
                    g_ *= (1.0f + 0.010f * wm) * (1.0f + 0.06f * hp);
                    b_ *= (1.0f - 0.050f * wm) * (1.0f - 0.03f * hp);
                }
            }

            // BL-1251: the border sets, then the shore shelf.
            if (borders)
            {
                const double qx = x0_, qy = y0_ + hlift; // the ground point (canonical), unfrayed
                if (land && band_on && mo >= 0)
                {
                    const std::size_t oi = mc[mo].i;
                    const std::uint8_t* bs = &src.bset[oi * 6u];
                    const double rx = mc[mo].rx, ry = mc[mo].ry; // FRAYED: fields follow the material edge
                    for (int side = 0; side < 6; ++side)
                    {
                        if (!bs[side])
                            continue;
                        const double e = 0.86602540378443865
                                       - (rx * kNbDx[side] + ry * kNbDy[side]) / kSqrt3;
                        border_field(bs[side] & k_bs_mask, (bs[side] & k_bs_recv) != 0,
                                     std::max(0.0, e), oi, side, qx, qy, r_, g_, b_);
                    }
                    if (items && src.near_border[oi])
                    {
                        // Only the kinds whose points can reach this pixel: on
                        // this tile within a set side's reach, or across a side
                        // whose neighbour holds them, within an item's reach.
                        double es[6];
                        for (int side = 0; side < 6; ++side)
                            es[side] = 0.86602540378443865 - (rx * kNbDx[side] + ry * kNbDy[side]) / kSqrt3;
                        const std::uint8_t* nbp = &src.nb_border_pts[oi * 6u];
                        std::uint8_t need = 0;
                        for (int kk = 0; kk < 3; ++kk)
                        {
                            const int set = sk[kk].set;
                            const auto bit = static_cast<std::uint8_t>(1u << set);
                            if (!(src.near_border[oi] & bit) && !(src.border_pts[oi] & bit))
                                continue;
                            const double ir = (sk[kk].rmax * 1.6 + pxw) * 1.2 + 0.08; // + the fray
                            bool nd = false;
                            for (int side = 0; side < 6 && !nd; ++side)
                            {
                                const std::uint8_t b = bs[side];
                                if ((b & k_bs_mask) == set && ((b & k_bs_recv) || set == bs_scree)
                                    && es[side] < sk[kk].reach + ir)
                                    nd = true;
                                else if ((nbp[side] & bit) && es[side] < ir)
                                    nd = true;
                            }
                            if (nd)
                                need |= bit;
                        }
                        if (need)
                            border_items(need, qx, qy, r_, g_, b_);
                    }
                }
                // The shore shelf, on the land|water CLASS boundary (the warped
                // coast): e is the distance to the bisector with the nearest
                // centre of the other class, from the class gather.
                const auto other = land ? static_cast<std::uint8_t>(bake_source::tile_class::water)
                                        : static_cast<std::uint8_t>(bake_source::tile_class::land);
                double dmin_o = 1e30;
                // Only a tile with a neighbour of the other class can be within
                // the shelf's reach of it (a second-ring centre is past 1.45).
                for (int k = 0; src.coastal[static_cast<std::size_t>(owner)] && k < ncand; ++k)
                    if (src.cls[cands[k].i] == other)
                        dmin_o = std::min(dmin_o, cands[k].d2);
                if (dmin_o < 1e29)
                {
                    const double e  = std::max(0.0, (dmin_o - best_d2) * inv2s3);
                    const float  bs = p.border_strength;
                    if (land && e < 0.10)
                    {
                        // A pale wet margin, darkening to a wet line at the water.
                        const float t = static_cast<float>(1.0 - e / 0.10);
                        const float a = 0.40f * t * t * bs;
                        r_ += (150.0f - r_) * a; // BL-1256: a khaki wet margin
                        g_ += (140.0f - g_) * a;
                        b_ += (108.0f - b_) * a;
                        if (e < 0.022)
                        {
                            const float wl = 1.0f - 0.20f * static_cast<float>(1.0 - e / 0.022) * bs;
                            r_ *= wl; g_ *= wl; b_ *= wl;
                        }
                    }
                    else if (!land && e < 0.32)
                    {
                        // The shallows, paling toward the shore, a thin foam line.
                        const float t = static_cast<float>(1.0 - e / 0.32);
                        const float a = 0.60f * t * t * bs;
                        r_ += (62.0f - r_) * a;  // BL-1256: blue-green shallows (it1)
                        g_ += (98.0f - g_) * a;
                        b_ += (94.0f - b_) * a;
                        if (e < 0.02)
                        {
                            const float f = 0.35f * static_cast<float>(1.0 - e / 0.02) * bs;
                            r_ += (186.0f - r_) * f;
                            g_ += (190.0f - g_) * f;
                            b_ += (184.0f - b_) * f;
                        }
                    }
                }
            }

            // UNGRADED write: the near-future grade moved to a final buffer
            // sweep (below) so the feature stamps drawn between base and
            // grade take the grade exactly as the ground under them does —
            // the grade stays a separable pass, per the settled ruling.
            row_out[px] = palette::col32(
                std::clamp(static_cast<int>(r_ + 0.5f), 0, 255),
                std::clamp(static_cast<int>(g_ + 0.5f), 0, 255),
                std::clamp(static_cast<int>(b_ + 0.5f), 0, 255), 255);
            tag[static_cast<std::size_t>(py) * pw + px] = set_water ? 2 : 1; // 2: no tree stamps on it
        }
    }
}

/// Darken the pixel where its right/down neighbour resolves a different cover
/// class — a deterministic 1 px ink line on every cover boundary and shoreline.
/// Runs on the apron buffer, so a line never breaks at a chunk edge; class 0
/// (lock fill / transparent) never inks and is never inked against.
void edge_ink(std::uint32_t* buf, const std::uint8_t* cover, int pw, int ph,
              float cover_k, float shore_k)
{
    for (int y = 0; y < ph; ++y)
        for (int x = 0; x < pw; ++x)
        {
            const std::size_t i = static_cast<std::size_t>(y) * pw + x;
            const std::uint8_t id = cover[i];
            if (!id)
                continue;
            float k = 0.0f;
            const std::uint8_t right = x + 1 < pw ? cover[i + 1] : id;
            const std::uint8_t down  = y + 1 < ph ? cover[i + pw] : id;
            if (right && right != id)
                k = std::max(k, (id == 100 || right == 100) ? shore_k : cover_k);
            if (down && down != id)
                k = std::max(k, (id == 100 || down == 100) ? shore_k : cover_k);
            if (k <= 0.0f)
                continue;
            const float m = 1.0f - k;
            buf[i] = palette::col32(
                static_cast<int>(palette::col_r(buf[i]) * m),
                static_cast<int>(palette::col_g(buf[i]) * m),
                static_cast<int>(palette::col_b(buf[i]) * m), 255);
        }
}

/// Unsharp mask: out += amount * (out − boxblur5(out)), applied only to tagged
/// pixels whose kernel reach is itself fully tagged — the lock fill and the
/// mask boundary stay byte-exact. Separable 5-tap box, run on the apron so
/// chunk edges cannot halo.
void unsharp(std::uint32_t* buf, const std::uint8_t* tag, int pw, int ph, float amount)
{
    const std::size_t n = static_cast<std::size_t>(pw) * ph;
    // Six planes in one allocation, read through raw pointers: the same
    // arithmetic in the same order (byte-identical), without a checked
    // vector index per tap in a Debug build's iterator-debugging library
    // (BL-1311: this pass ran ~2x its Release time there).
    std::vector<float> planes(n * 6);
    float* const br = planes.data();
    float* const bg = br + n;
    float* const bb = bg + n;
    float* const tr = bb + n;
    float* const tg = tr + n;
    float* const tb = tg + n;
    for (std::size_t i = 0; i < n; ++i)
    {
        br[i] = static_cast<float>(palette::col_r(buf[i]));
        bg[i] = static_cast<float>(palette::col_g(buf[i]));
        bb[i] = static_cast<float>(palette::col_b(buf[i]));
    }
    for (int y = 0; y < ph; ++y)
        for (int x = 0; x < pw; ++x)
        {
            const std::size_t i = static_cast<std::size_t>(y) * pw + x;
            float sr = 0, sg = 0, sb = 0;
            for (int d = -2; d <= 2; ++d)
            {
                const int xx = std::clamp(x + d, 0, pw - 1);
                const std::size_t j = static_cast<std::size_t>(y) * pw + xx;
                sr += br[j]; sg += bg[j]; sb += bb[j];
            }
            tr[i] = sr / 5.0f; tg[i] = sg / 5.0f; tb[i] = sb / 5.0f;
        }
    for (int y = 0; y < ph; ++y)
        for (int x = 0; x < pw; ++x)
        {
            const std::size_t i = static_cast<std::size_t>(y) * pw + x;
            if (!tag[i])
                continue;
            // Kernel-reach tag check: the blur below reads ±2 in both axes.
            const int xm = std::max(0, x - 2), xp = std::min(pw - 1, x + 2);
            const int ym = std::max(0, y - 2), yp = std::min(ph - 1, y + 2);
            if (!tag[static_cast<std::size_t>(y) * pw + xm]
                || !tag[static_cast<std::size_t>(y) * pw + xp]
                || !tag[static_cast<std::size_t>(ym) * pw + x]
                || !tag[static_cast<std::size_t>(yp) * pw + x])
                continue;
            float sr = 0, sg = 0, sb = 0;
            for (int d = -2; d <= 2; ++d)
            {
                const int yy = std::clamp(y + d, 0, ph - 1);
                const std::size_t j = static_cast<std::size_t>(yy) * pw + x;
                sr += tr[j]; sg += tg[j]; sb += tb[j];
            }
            const float mr = sr / 5.0f, mg = sg / 5.0f, mb = sb / 5.0f;
            buf[i] = palette::col32(
                std::clamp(static_cast<int>(br[i] + amount * (br[i] - mr) + 0.5f), 0, 255),
                std::clamp(static_cast<int>(bg[i] + amount * (bg[i] - mg) + 0.5f), 0, 255),
                std::clamp(static_cast<int>(bb[i] + amount * (bb[i] - mb) + 0.5f), 0, 255), 255);
        }
}

// ---------------------------------------------------------------------------
// BL-1242 — landform relief and carved rivers (RENDERING.md § Mountains,
// rivers and terrain variety). Both passes are ANALYTIC: each pixel asks how
// far it stands from a feature skeleton built out of its owner tile and that
// tile's six neighbours, in tile-relative coordinates (feature_px), so the
// result is pure, wrap-exact and chunk-seamless without an apron, and a
// masked tile (no landform, no river bits in the source) contributes nothing.
// ---------------------------------------------------------------------------

inline double smooth01(double e0, double e1, double x)
{
    const double t = std::clamp((x - e0) / (e1 - e0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

/// Distance from (px, py) to segment a-b; @p t receives the closest parameter.
inline double seg_dist(double px, double py, double ax, double ay, double bx, double by,
                       double& t)
{
    const double vx = bx - ax, vy = by - ay;
    const double l2 = vx * vx + vy * vy;
    t = l2 > 0.0 ? std::clamp(((px - ax) * vx + (py - ay) * vy) / l2, 0.0, 1.0) : 0.0;
    const double dx = px - (ax + vx * t), dy = py - (ay + vy * t);
    return std::sqrt(dx * dx + dy * dy);
}

/// Canonical-space centre of raster tile @p i (wrapped column).
inline void tile_centre(const bake_source& s, int i, double& cx, double& cy)
{
    const int r = i / s.gw, c = i % s.gw;
    cx = kSqrt3 * (c + ((r & 1) ? 0.5 : 0.0));
    cy = 1.5 * r;
}

inline void blend_px(std::uint32_t& dst, float r, float g, float b)
{
    dst = palette::col32(std::clamp(static_cast<int>(r + 0.5f), 0, 255),
                         std::clamp(static_cast<int>(g + 0.5f), 0, 255),
                         std::clamp(static_cast<int>(b + 0.5f), 0, 255), 255);
}

/// LANDFORM RELIEF. Each dramatic tile contributes a skeleton — its centre
/// plus its half of every shared edge to a same-landform neighbour (the
/// bridged run: the halves meet at the edge midpoint, so a run is one form) —
/// and the pass builds an analytic height field from the distance to it:
///   mountain — a massif tent along the ridge, its crest broken into peaks and
///              spurs by noise, rock-coloured toward the crest;
///   canyon   — a cut: a dark floor between steep walls, raised paired rims;
///   rift     — a near-black jagged fissure between raised, scorched lips;
///   crater   — a raised-rim bowl with a pale ejecta apron (never spans).
/// The field is shaded from the NW light by its own gradient. Widths floor at
/// a pixel scale so every form still reads on the far page.
void bake_landforms(const bake_source& src, const geometry& g, const bake_params& p,
                    int pw, int ph, std::uint32_t* out, const std::uint8_t* tag,
                    const std::uint8_t* cover, const feature_px* fpx)
{
    const double period = g.gw * kSqrt3;
    const auto periodic_cell = [&](double target, int& cells_out) -> double
    {
        cells_out = std::max(1, static_cast<int>(std::lround(period / target)));
        return period / cells_out;
    };
    int jag_n, fine_n, crest_n, spur_n;
    const double jag_c   = periodic_cell(0.55, jag_n);
    const double fine_c  = periodic_cell(0.17, fine_n);
    const double crest_c = periodic_cell(0.50, crest_n);
    const double spur_c  = periodic_cell(0.21, spur_n);
    int crag_n;
    const double crag_c  = periodic_cell(0.085, crag_n);
    int crest2_n;
    const double crest2_c = periodic_cell(0.30, crest2_n); // BL-1243: close-set peaks
    // Erosion gullies (Ben, 2026-11-16: mountains looked "very smooth compared to the
    // detail"): two octaves of channels running down each flank.
    int gully_n, gully2_n;
    const double gully_c  = periodic_cell(0.28, gully_n);
    const double gully2_c = periodic_cell(0.14, gully2_n);
    const float  vs = p.variant_strength;
    const bool   band_on = p.edge_band > 0.0f;   // BL-1251: the variant cross-fade narrows to the edge band
    const double band    = std::max(1e-3, static_cast<double>(p.edge_band));
    const bool   close   = nominal_s(g) >= 40.0; // the crag octave would alias below this (nominal: BL-1244)
    // The far tiers carry the read on fewer pixels: lift the form's light there
    // (x1.4 at the 6 px far page, easing to x1 by 24 px), so an expensive tile is
    // never an invisible one at the whole-grid view.
    const double far_boost = 1.0 + 0.4 * (1.0 - std::clamp((nominal_s(g) - 6.0) / 18.0, 0.0, 1.0));
    const double pxc = 1.0 / g.s;                      // one baked pixel, canonical (edge coverage)
    const double pxn = 1.0 / nominal_s(g);             // one NOMINAL pixel: width floors survive the 2x downsample
    const double eps = std::max(0.6 * pxc, 0.012);     // gradient step
    const float  Lx = -0.554700196f, Ly = -0.832050323f; // toward the NW light
    const float  k  = p.landform_strength;
    const auto   land = static_cast<std::uint8_t>(bake_source::tile_class::land);
    const auto   L_mountain = static_cast<std::uint8_t>(terrain_landform::mountain);
    const auto   L_canyon   = static_cast<std::uint8_t>(terrain_landform::canyon);
    const auto   L_rift     = static_cast<std::uint8_t>(terrain_landform::rift);
    const auto   L_crater   = static_cast<std::uint8_t>(terrain_landform::crater);

    struct seg { double ax, ay, bx, by; std::uint8_t lf; };
    struct bowl { double x, y, rc; };

    const std::size_t n = static_cast<std::size_t>(pw) * ph;
    for (std::size_t i = 0; i < n; ++i)
    {
        if (!tag[i] || cover[i] == 100)
            continue;
        const feature_px& f = fpx[i];
        if (f.owner < 0 || !(src.near_feature[f.owner] & k_near_landform))
            continue;
        const int o = f.owner;

        // Skeleton, owner-relative. Up to 7 tiles x 6 half-edges.
        seg  segs[48];
        int  nseg = 0;
        bowl bowls[7];
        int  nbowl = 0;
        bool has_m = false, has_c = false, has_r = false;
        // BL-1243: each form's variant parameters, cross-faded over the
        // dramatic tiles around the pixel by the same soft (Rv^2 - d^2)^2
        // falloff the ground's variants use, one blend per landform kind.
        double lacc[4][k_lf_params] = {};
        double lw[4] = {};
        struct lf_var { int grp; double d2; std::uint8_t var; };
        lf_var lv[7];
        int    nlv = 0;
        double gmin[4] = { 1e30, 1e30, 1e30, 1e30 };
        // BL-1256 (snowy peaks): the mountain ground's height at the pixel, a
        // weighted mean over the mountain tiles within one unit of it (each
        // weight falls to 0 at 1.0, the massif's own support). Every such tile
        // is in the owner's ring, so the mean is continuous across owners.
        double hm_acc = 0.0, hm_w = 0.0;
        for (int kk = -1; kk < 6; ++kk)
        {
            const int t = kk < 0 ? o : nb_index(src, o, kk);
            if (t < 0 || src.cls[t] != land || !dramatic(src.landform[t]))
                continue;
            const double ox = kk < 0 ? 0.0 : kNbDx[kk];
            const double oy = kk < 0 ? 0.0 : kNbDy[kk];
            const std::uint8_t lf = src.landform[t];
            if (lf == L_mountain)
            {
                const double w = sq(std::max(0.0, 1.0 - std::sqrt(sq(f.rx - ox) + sq(f.ry - oy))));
                hm_acc += w * src.height[t];
                hm_w   += w;
            }
            if (vs > 0.0f)
            {
                const double vd2 = sq(f.rx - ox) + sq(f.ry - oy);
                const int grp = lf == L_mountain ? 0 : lf == L_canyon ? 1 : lf == L_rift ? 2 : 3;
                if (band_on)
                {
                    lv[nlv++] = { grp, vd2, src.variant[t] };
                    gmin[grp] = std::min(gmin[grp], vd2);
                }
                else if (vd2 < 2.25)
                {
                    const double w = sq(2.25 - vd2);
                    lw[grp] += w;
                    for (int j = 0; j < k_lf_params; ++j)
                        lacc[grp][j] += w * k_lf_var[grp][src.variant[t]][j];
                }
            }
            const int tr = t / src.gw, tc = t % src.gw;
            if (lf == L_crater)
            {
                bowls[nbowl++] = { ox, oy, 0.44 + 0.14 * hash01(tc, tr, 0xC4A7u) };
                continue;
            }
            has_m |= lf == L_mountain;
            has_c |= lf == L_canyon;
            has_r |= lf == L_rift;
            const std::uint8_t links = src.lf_links[t];
            if (links)
            {
                for (int s = 0; s < 6; ++s)
                    if (links & (1u << s))
                        segs[nseg++] = { ox, oy, ox + 0.5 * kNbDx[s], oy + 0.5 * kNbDy[s], lf };
            }
            else if (lf == L_mountain)
            {
                segs[nseg++] = { ox, oy, ox, oy, lf }; // a lone peak: a cone
            }
            else
            {
                // A lone cut or fissure keeps a centred form along one of the
                // three hex axes, chosen by the tile's hash.
                const int ax_side = static_cast<int>(hash01(tc, tr, 0xA715u) * 3.0f) % 3;
                const double hl = 0.55;
                const double ux = kNbDx[ax_side] / kSqrt3, uy = kNbDy[ax_side] / kSqrt3;
                segs[nseg++] = { ox - hl * ux, oy - hl * uy, ox + hl * ux, oy + hl * uy, lf };
            }
        }
        if (nseg == 0 && nbowl == 0)
            continue;
        // BL-1251: a form's variant holds across its tile and cross-fades
        // only in the edge band, like the ground's (nearest weighted 1, a
        // neighbour by smoothstep(1 - e / band)).
        for (int k2 = 0; k2 < nlv; ++k2)
        {
            const double e = (lv[k2].d2 - gmin[lv[k2].grp]) / (2.0 * kSqrt3);
            if (e >= band)
                continue;
            const double t = 1.0 - e / band;
            const double w = t * t * (3.0 - 2.0 * t);
            lw[lv[k2].grp] += w;
            for (int j = 0; j < k_lf_params; ++j)
                lacc[lv[k2].grp][j] += w * k_lf_var[lv[k2].grp][lv[k2].var][j];
        }
        float lp[4][k_lf_params];
        for (int grp = 0; grp < 4; ++grp)
            for (int j = 0; j < k_lf_params; ++j)
            {
                const float neutral = k_lf_neutral[grp][j];
                lp[grp][j] = lw[grp] > 0.0
                    ? neutral + (static_cast<float>(lacc[grp][j] / lw[grp]) - neutral) * vs
                    : neutral;
            }
        const double m_crest_mix = lp[0][0], m_spur = lp[0][1], m_crag = lp[0][2];
        const float  m_tint = lp[0][3], m_cover = lp[0][4];
        const double c_bands = lp[1][0], c_warm = lp[1][1], c_floor = lp[1][2], c_rim = lp[1][3];
        const double r_width = lp[2][0], r_scorch = lp[2][1];
        const double k_ejecta = lp[3][0], k_bowl = lp[3][1], k_rim = lp[3][2];

        double ocx, ocy;
        tile_centre(src, o, ocx, ocy);
        const double abx = ocx + f.rx, aby = ocy + f.ry;
        // Organic displacement of the query point, sampled once per pixel: a
        // large octave bends the forms, a fine one roughens a fissure's edge.
        const double jx = (value_noise(abx, aby, jag_c,  jag_n,  0x1A61u) - 0.5) * 2.0;
        const double jy = (value_noise(abx, aby, jag_c,  jag_n,  0x1A62u) - 0.5) * 2.0;
        const double fx = (value_noise(abx, aby, fine_c, fine_n, 0x1A63u) - 0.5) * 2.0;
        const double fy = (value_noise(abx, aby, fine_c, fine_n, 0x1A64u) - 0.5) * 2.0;
        // Up close a fissure's edge cracks at a finer grain still.
        const double ux = close ? (value_noise(abx, aby, crag_c, crag_n, 0x1A69u) - 0.5) * 2.0 : 0.0;
        const double uy = close ? (value_noise(abx, aby, crag_c, crag_n, 0x1A6Au) - 0.5) * 2.0 : 0.0;
        const double rift_w = std::max((0.05 + 0.04 * value_noise(abx, aby, fine_c, fine_n, 0x1A67u)) * r_width,
                                       0.75 * pxn);
        const double fw = std::max(0.10, 0.9 * pxn); // canyon floor half-width
        const double ww = 0.20 + pxn;                // canyon wall run, rim to floor

        struct mat { double tm = 0, cut = 0, wall = 0, core = 0, scorch = 0, bowl = 0, ejecta = 0;
                     bool any = false; };
        const auto field = [&](double qx, double qy, mat* m) -> double
        {
            double dm = 1e9, dc = 1e9, dr = 1e9, tt;
            double nmx = 0.0, nmy = 0.0; // the mountain skeleton's nearest point
            const double mqx = qx + 0.14 * jx + 0.03 * fx, mqy = qy + 0.14 * jy + 0.03 * fy;
            for (int s = 0; s < nseg; ++s)
            {
                const seg& sg = segs[s];
                if (sg.lf == L_mountain)
                {
                    const double dd = seg_dist(mqx, mqy, sg.ax, sg.ay, sg.bx, sg.by, tt);
                    if (dd < dm)
                    {
                        dm  = dd;
                        nmx = sg.ax + (sg.bx - sg.ax) * tt;
                        nmy = sg.ay + (sg.by - sg.ay) * tt;
                    }
                }
                else if (sg.lf == L_canyon)
                    dc = std::min(dc, seg_dist(qx + 0.09 * jx + 0.025 * fx, qy + 0.09 * jy + 0.025 * fy,
                                               sg.ax, sg.ay, sg.bx, sg.by, tt));
                else
                    dr = std::min(dr, seg_dist(qx + 0.05 * jx + 0.05 * fx + 0.03 * ux,
                                               qy + 0.05 * jy + 0.05 * fy + 0.03 * uy,
                                               sg.ax, sg.ay, sg.bx, sg.by, tt));
            }
            double h = 0.0;
            // Support: past these distances every term below is zero (or under
            // 1e-5), so a pixel outside all of them skips the gradient and the
            // paint — the cull that keeps the pass cheap beside a feature.
            if (m)
            {
                m->any = dm < 1.05 || dc < fw + ww + 0.30 || dr < rift_w + 0.45;
                for (int b = 0; b < nbowl && !m->any; ++b)
                    m->any = std::sqrt(sq(qx - bowls[b].x) + sq(qy - bowls[b].y)) < bowls[b].rc + 0.85;
                if (!m->any)
                    return 0.0;
            }
            if (dm < 1e8)
            {
                // Concave flanks under a sharp crest (t^1.5 of a tent), the
                // crest broken into peaks, the flanks into spurs and, up
                // close, crags — sampled INSIDE the field so the gradient,
                // and so the light, sees them.
                const double t_ = std::max(0.0, 1.0 - dm / 1.0);
                if (t_ > 0.0)
                {
                    const double ax_ = ocx + qx, ay_ = ocy + qy;
                    double crest = value_noise(ax_, ay_, crest_c, crest_n, 0x1A65u);
                    if (m_crest_mix > 0.0) // a variant's close-set peaks
                        crest += (value_noise(ax_, ay_, crest2_c, crest2_n, 0x1A6Bu) - crest) * m_crest_mix;
                    const double spur  = 1.0 - std::fabs(
                        2.0 * value_noise(ax_, ay_, spur_c, spur_n, 0x1A66u) - 1.0);
                    double crag = 0.5;
                    if (close)
                        crag = 1.0 - std::fabs(
                            2.0 * value_noise(ax_, ay_, crag_c, crag_n, 0x1A68u) - 1.0);
                    // EROSION GULLIES (Ben, 2026-11-16): sampled at a point a fixed run
                    // from the ridge along the pixel's own downhill direction, so the
                    // value holds all the way down a flank and each channel runs
                    // straight downhill; sharp (ridged, to the fourth), deepest mid-flank.
                    double gully = 0.0;
                    if (dm > 1e-6)
                    {
                        const double ux_ = (mqx - nmx) / dm, uy_ = (mqy - nmy) / dm;
                        const double sx = ocx + nmx + 0.35 * ux_, sy = ocy + nmy + 0.35 * uy_;
                        const double g1 = 1.0 - std::fabs(2.0 * value_noise(sx, sy, gully_c, gully_n, 0x1A71u) - 1.0);
                        const double g2 = 1.0 - std::fabs(2.0 * value_noise(sx, sy, gully2_c, gully2_n, 0x1A72u) - 1.0);
                        gully = 0.65 * sq(sq(g1)) + 0.35 * sq(sq(g2));
                    }
                    h += std::pow(t_, 1.5) * (0.6 + 0.8 * crest)
                       + 0.11 * m_spur * t_ * (spur - 0.5) + 0.09 * m_crag * t_ * (crag - 0.5)
                       - 0.14 * 4.0 * t_ * (1.0 - t_) * gully;
                }
                if (m) m->tm = t_;
            }
            if (dc < 1e8)
            {
                const double cut = 1.0 - smooth01(fw, fw + ww, dc);
                const double rim = std::exp(-sq((dc - (fw + ww + 0.05)) / 0.07));
                h += -0.25 * cut + 0.04 * c_rim * rim;
                if (m)
                {
                    m->cut  = cut;
                    // Position up the wall, 0 at the floor, 1 at the rim — the
                    // strata banding reads it.
                    m->wall = std::clamp((dc - fw) / ww, 0.0, 1.0);
                }
            }
            if (dr < 1e8)
            {
                const double core = std::clamp((rift_w - dr) / pxc + 0.5, 0.0, 1.0);
                const double lips = std::exp(-sq((dr - rift_w - 0.09) / 0.08));
                h += 0.05 * lips; // the core is painted, not lit
                if (m)
                {
                    m->core   = core;
                    m->scorch = 1.0 - smooth01(rift_w, rift_w + 0.38, dr);
                }
            }
            for (int b = 0; b < nbowl; ++b)
            {
                const double d = std::sqrt(sq(qx + 0.03 * jx - bowls[b].x) + sq(qy + 0.03 * jy - bowls[b].y));
                const double rc = bowls[b].rc;
                const double in = std::max(0.0, 1.0 - sq(d / rc));
                h += 0.5 * k_rim * std::exp(-sq((d - rc) / 0.09)) - 0.55 * in;
                if (m)
                {
                    m->bowl   = std::max(m->bowl, in);
                    m->ejecta = std::max(m->ejecta, d > rc ? 0.5 * std::exp(-(d - rc) / 0.22) : 0.0);
                }
            }
            return h;
        };

        mat m;
        const double hf = field(f.rx, f.ry, &m);
        if (!m.any)
            continue;
        const double hx = (field(f.rx + eps, f.ry, nullptr) - field(f.rx - eps, f.ry, nullptr)) / (2.0 * eps);
        const double hy = (field(f.rx, f.ry + eps, nullptr) - field(f.rx, f.ry - eps, nullptr)) / (2.0 * eps);
        const float shade = static_cast<float>(
            std::clamp(-(hx * Lx + hy * Ly) * 0.50 * far_boost, -0.55, 0.50));

        std::uint32_t& dst = out[i];
        float r_ = static_cast<float>(palette::col_r(dst));
        float g_ = static_cast<float>(palette::col_g(dst));
        float b_ = static_cast<float>(palette::col_b(dst));
        // Mountain rock toward the crest, then the crest catches light.
        const float rock = static_cast<float>(std::min(1.0, m.tm * 1.3) * 0.62) * k * m_cover;
        r_ += (116.0f + 11.0f * m_tint - r_) * rock; // the variant's rock: greyer (-) or warmer (+)
        g_ += (109.0f +  2.0f * m_tint - g_) * rock; // (BL-1256: darker — the light makes the crags bright)
        b_ += ( 97.0f - 10.0f * m_tint - b_) * rock;
        // BL-1256 (colour from it1): white caps on the high mountain ground.
        // The snow line sits on the form's height and falls as the massif's
        // tile height rises past snow_line, broken by the form's own jag so
        // the snow runs down gullies rather than stopping at a contour.
        if (p.snow_caps > 0.0f && hm_w > 0.0 && m.tm > 0.0)
        {
            const double line = 0.95 - 1.6 * (hm_acc / hm_w - static_cast<double>(p.snow_line));
            const float  snow = static_cast<float>(smooth01(line, line + 0.18, hf + 0.30 * fx + 0.10 * jx))
                              * p.snow_caps * k;
            r_ += (202.0f - r_) * snow;
            g_ += (204.0f - g_) * snow;
            b_ += (202.0f - b_) * snow;
        }
        float lum = 1.0f + shade * k + static_cast<float>(0.05 * m.tm * m.tm) * k;
        // Canyon floor: deep, warm shadow. Crater bowl: shade. Ejecta: pale.
        lum *= 1.0f - static_cast<float>(0.30 * c_floor * m.cut + 0.16 * k_bowl * m.bowl
                                         + 0.24 * r_scorch * m.scorch) * k;
        if (close && m.cut > 0.0 && m.cut < 1.0)
        {
            // Canyon walls show their strata up close: banded light down the cut.
            const double strata = std::sin(m.wall * 3.14159265 * c_bands);
            lum *= 1.0f + static_cast<float>(0.10 * strata * 4.0 * m.cut * (1.0 - m.cut)) * k;
        }
        // A canyon's exposed rock runs warm: the floor and walls redden.
        {
            const float warm = static_cast<float>(0.45 * c_warm * m.cut) * k;
            r_ += (134.0f - r_) * warm; // BL-1256: an ochre, not a red
            g_ += (104.0f - g_) * warm;
            b_ += (80.0f - b_) * warm;
        }
        lum *= 1.0f + static_cast<float>(0.10 * k_ejecta * m.ejecta) * k;
        r_ *= lum;
        g_ *= lum;
        b_ *= lum;
        // Rift: the fissure itself, near-black.
        const float core = static_cast<float>(m.core) * k;
        r_ += (24.0f - r_) * core;
        g_ += (18.0f - g_) * core;
        b_ += (20.0f - b_) * core;
        blend_px(dst, r_, g_, b_);
    }
}

/// River half-width (canonical units) for an accumulated flow — the downstream
/// widening. sqrt so a long trunk widens without the headwaters vanishing.
inline double river_hw(float flow)
{
    return std::min(0.20, 0.028 + 0.026 * std::sqrt(static_cast<double>(std::max(1.0f, flow))));
}

/// CARVED RIVERS. A river tile draws, for each inflow, the quadratic from the
/// inflow edge midpoint to the outflow edge midpoint with its own centre as
/// control — the roads' B-spline rule, so consecutive tiles meet
/// tangent-continuous and a confluence's two curves converge into one. A
/// source is a tapering spoke from the centre; a mouth's sea tile extends the
/// course a little way into the water as a widening estuary (painted only
/// where it overlies land, so it closes any gap the warped coast leaves).
/// Width runs from the upstream tile's flow to this tile's along the curve:
/// the width gradient says which way the water goes. Around the water, a wet
/// margin darkens the ground into the bank; inside, the course shelves from
/// shallow at the edge to deep in the channel.
void bake_rivers(const bake_source& src, const geometry& g, const bake_params& p,
                 int pw, int ph, std::uint32_t* out, const std::uint8_t* tag,
                 const std::uint8_t* cover, const feature_px* fpx, std::uint8_t* wet)
{
    const double period = g.gw * kSqrt3;
    int mea_n = 1;
    mea_n = std::max(1, static_cast<int>(std::lround(period / 0.42)));
    const double mea_c = period / mea_n;
    const double pxc = 1.0 / g.s;            // one baked pixel (edge coverage)
    const double pxn = 1.0 / nominal_s(g);   // one nominal pixel: the width floor (BL-1244)
    const float  k   = p.river_strength;
    const auto   water = static_cast<std::uint8_t>(bake_source::tile_class::water);
    constexpr int kSeg = 10; // polyline steps per quadratic
    // BL-1256: water glints, white rapids where the river falls, rocky banks.
    const glint_fields glint_f = make_glint_fields(period);
    const bool   fine  = nominal_s(g) >= 40.0;
    const float  sgate = static_cast<float>(std::clamp((nominal_s(g) - 12.0) / 12.0, 0.0, 1.0));
    const int    foam_n  = std::max(1, static_cast<int>(std::lround(period / 0.020)));
    const int    foam_n2 = std::max(1, static_cast<int>(std::lround(period / 0.046)));
    const int    rock_n  = std::max(1, static_cast<int>(std::lround(period / 0.028)));
    const double foam_c = period / foam_n, foam_c2 = period / foam_n2, rock_c = period / rock_n;
    const float  Lx = -0.554700196f, Ly = -0.832050323f; // toward the NW light
    // A tile's fall: the height it drops to its downstream neighbour (0 at a
    // mouth or a sink). Heights are hashed (terrain_hash), so rapids move the
    // chunk hash with the terrain that makes them.
    const auto fall_out = [&](int t) -> float
    {
        for (int s = 0; s < 6; ++s)
            if (src.river_out[t] & (1u << s))
            {
                const int j = nb_index(src, t, s);
                return j >= 0 ? std::max(0.0f, src.height[t] - src.height[j]) : 0.0f;
            }
        return 0.0f;
    };

    struct curve { double p0x, p0y, p1x, p1y, p2x, p2y, hw0, hw1; float f0, f1; };

    const std::size_t n = static_cast<std::size_t>(pw) * ph;
    for (std::size_t i = 0; i < n; ++i)
    {
        if (!tag[i] || cover[i] == 100)
            continue;
        const feature_px& f = fpx[i];
        if (f.owner < 0 || !(src.near_feature[f.owner] & k_near_river))
            continue;
        const int o = f.owner;

        double ocx, ocy;
        tile_centre(src, o, ocx, ocy);
        const double abx = ocx + f.rx, aby = ocy + f.ry;
        // Meander: the query point wanders, so the course does.
        const double qx = f.rx + (value_noise(abx, aby, mea_c, mea_n, 0x21F1u) - 0.5) * 0.14;
        const double qy = f.ry + (value_noise(abx, aby, mea_c, mea_n, 0x21F2u) - 0.5) * 0.14;

        curve cv[48];
        int   ncv = 0;
        for (int kk = -1; kk < 6; ++kk)
        {
            const int t = kk < 0 ? o : nb_index(src, o, kk);
            if (t < 0 || !(src.river_in[t] | src.river_out[t]))
                continue;
            const double ox = kk < 0 ? 0.0 : kNbDx[kk];
            const double oy = kk < 0 ? 0.0 : kNbDy[kk];
            const double hw_t = river_hw(src.river_flow[t]);
            int out_side = -1;
            for (int s = 0; s < 6; ++s)
                if (src.river_out[t] & (1u << s)) { out_side = s; break; }
            const bool wet = src.cls[t] == water;
            bool any_in = false;
            for (int s = 0; s < 6 && ncv < 47; ++s)
            {
                if (!(src.river_in[t] & (1u << s)))
                    continue;
                any_in = true;
                const int u = nb_index(src, t, s);
                const double hw_u = u >= 0 ? river_hw(src.river_flow[u]) : hw_t;
                const double mx = ox + 0.5 * kNbDx[s], my = oy + 0.5 * kNbDy[s];
                const float fin = u >= 0 ? std::max(0.0f, src.height[u] - src.height[t]) : 0.0f;
                if (wet)
                {
                    // Estuary: on into the sea, widening.
                    const double ex = ox + 0.2 * kNbDx[s], ey = oy + 0.2 * kNbDy[s];
                    cv[ncv++] = { mx, my, (mx + ex) * 0.5, (my + ey) * 0.5, ex, ey, hw_u, hw_u * 1.8, 0.0f, 0.0f };
                }
                else if (out_side >= 0)
                {
                    cv[ncv++] = { mx, my, ox, oy,
                                  ox + 0.5 * kNbDx[out_side], oy + 0.5 * kNbDy[out_side], hw_u, hw_t,
                                  fin, fall_out(t) };
                }
                else
                {
                    cv[ncv++] = { mx, my, (mx + ox) * 0.5, (my + oy) * 0.5, ox, oy, hw_u, hw_u, fin, fin };
                }
            }
            if (!any_in && out_side >= 0 && !wet)
            {
                // Source: a spoke from the centre, tapering to its spring.
                const double ex = ox + 0.5 * kNbDx[out_side], ey = oy + 0.5 * kNbDy[out_side];
                const float fo = fall_out(t);
                cv[ncv++] = { ox, oy, (ox + ex) * 0.5, (oy + ey) * 0.5, ex, ey, hw_t * 0.35, hw_t, fo, fo };
            }
        }
        if (ncv == 0)
            continue;

        // Nearest point over every curve: signed distance to the bank e.
        double best_e = 1e9, best_hw = 0.0;
        float  best_fall = 0.0f;
        for (int c = 0; c < ncv; ++c)
        {
            const curve& q = cv[c];
            // The control hull bounds the curve: a pixel farther from it than the
            // widest bank can reach cannot be painted by this curve.
            {
                const double reach = std::max({ q.hw0, q.hw1, 0.6 * pxn }) * 1.6 + 0.06 + pxn;
                const double lo_x = std::min({ q.p0x, q.p1x, q.p2x }) - reach;
                const double hi_x = std::max({ q.p0x, q.p1x, q.p2x }) + reach;
                const double lo_y = std::min({ q.p0y, q.p1y, q.p2y }) - reach;
                const double hi_y = std::max({ q.p0y, q.p1y, q.p2y }) + reach;
                if (qx < lo_x || qx > hi_x || qy < lo_y || qy > hi_y)
                    continue;
            }
            double prx = q.p0x, pry = q.p0y;
            for (int sgi = 1; sgi <= kSeg; ++sgi)
            {
                const double t1 = static_cast<double>(sgi) / kSeg;
                const double a = (1.0 - t1) * (1.0 - t1), b = 2.0 * (1.0 - t1) * t1, cc = t1 * t1;
                const double nx = a * q.p0x + b * q.p1x + cc * q.p2x;
                const double ny = a * q.p0y + b * q.p1y + cc * q.p2y;
                double tt;
                const double d = seg_dist(qx, qy, prx, pry, nx, ny, tt);
                const double tc = (sgi - 1 + tt) / kSeg;
                const double hw = std::max(q.hw0 + (q.hw1 - q.hw0) * tc, 0.6 * pxn);
                const double e  = d - hw;
                if (e < best_e)
                {
                    best_e    = e;
                    best_hw   = hw;
                    best_fall = q.f0 + (q.f1 - q.f0) * static_cast<float>(tc);
                }
                prx = nx;
                pry = ny;
            }
        }
        const double bank = 0.05 + 0.6 * best_hw + pxn;
        if (best_e >= bank)
            continue;

        std::uint32_t& dst = out[i];
        float r_ = static_cast<float>(palette::col_r(dst));
        float g_ = static_cast<float>(palette::col_g(dst));
        float b_ = static_cast<float>(palette::col_b(dst));
        // Wet margin: the ground darkens and greens into the bank.
        const float mg = static_cast<float>(sq(std::clamp(1.0 - best_e / bank, 0.0, 1.0))) * k;
        r_ *= 1.0f - 0.34f * mg;
        g_ *= 1.0f - 0.26f * mg;
        b_ *= 1.0f - 0.30f * mg;
        // BL-1256: rapids where the river falls (the reach's height drop to
        // its downstream neighbour: p50 0.015, p90 0.04 on the home body).
        const float rs = sst01(0.020f, 0.060f, best_fall) * p.rapids_strength;
        // BL-1256: rocky banks - broken stones along the bank, lit from the
        // NW, more of them where the water runs fast.
        if (fine && p.bank_rocks > 0.0f && best_e > 0.0)
        {
            const double bt = 1.0 - best_e / bank;
            const float nr = value_noise(abx, aby, rock_c, rock_n, 0x21F5u);
            const float cr = sst01(0.64f - 0.08f * rs, 0.72f - 0.08f * rs, nr)
                           * static_cast<float>(smooth01(0.0, 0.45, bt)) * (0.55f + 0.45f * rs) * p.bank_rocks * k;
            if (cr > 0.0f)
            {
                const float nl  = value_noise(abx + Lx * 0.008, aby + Ly * 0.008, rock_c, rock_n, 0x21F5u);
                const float lit = 1.0f + std::clamp((nr - nl) * 20.0f, -0.35f, 0.35f);
                r_ += (96.0f * lit - r_) * cr;
                g_ += (92.0f * lit - g_) * cr;
                b_ += (84.0f * lit - b_) * cr;
            }
        }
        // The water: shelving from shallow at the bank to deep mid-channel -
        // grey-blue (BL-1256), glinting, white where it falls.
        const float a = static_cast<float>(std::clamp(0.5 - best_e / pxc, 0.0, 1.0)) * k;
        if (a > 0.0f)
        {
            const float depth = static_cast<float>(std::clamp(-best_e / best_hw, 0.0, 1.0));
            const float dd = std::sqrt(depth);
            float wr = 58.0f + (22.0f - 58.0f) * dd; // (BL-1256: it1's blue-green, not grey)
            float wg = 86.0f + (46.0f - 86.0f) * dd;
            float wb = 86.0f + (54.0f - 86.0f) * dd;
            if (p.glint_strength > 0.0f && sgate > 0.0f)
                water_glint(abx, aby, glint_f, p.glint_strength * sgate, fine, wr, wg, wb);
            if (rs > 0.0f)
            {
                const float n1 = value_noise(abx, aby, foam_c,  foam_n,  0x21F3u);
                const float n2 = value_noise(abx, aby, foam_c2, foam_n2, 0x21F4u);
                const float nf = 0.6f * n1 + 0.4f * n2;
                const float foam = rs * (0.20f + 0.70f * sst01(0.40f, 0.62f, nf));
                wr += (204.0f - wr) * foam;
                wg += (206.0f - wg) * foam;
                wb += (200.0f - wb) * foam;
            }
            r_ += (wr - r_) * a;
            g_ += (wg - g_) * a;
            b_ += (wb - b_) * a;
            // BL-1537: the river's water is water - the land lift leaves it be.
            if (wet)
                wet[i] = std::max(wet[i], static_cast<std::uint8_t>(std::min(1.0f, a) * 255.0f + 0.5f));
        }
        blend_px(dst, r_, g_, b_);
    }
}

// ---------------------------------------------------------------------------
// BL-1256 — CAST SHADOWS (RENDERING.md § Art direction and palette: "a
// low-sun shadow pass on the height field throws shadow across the ground
// behind ridges and hills, from the same NW light"). The hillshade lights a
// slope by its own facing; this pass asks whether anything UPSUN stands
// above the sun's ray, so relief reads as mass.
//
// The height field is the one the shading already reads, in its own units
// (shade = -(grad H . L), so a slope of 1 is a full stop of light): the tile
// height field times relief_gain, the fold field times 0.75 amp, and the
// dramatic landforms' forms times 0.5 — the same factors the base hillshade
// and the landform pass shade with, so a shadow falls behind exactly the
// slopes that read as lit.
//
// Window invariance and the wrap: H and the shadow are evaluated on a lattice
// fixed in canonical space (cells dividing the wrap period exactly, the
// column index wrapped before it becomes a coordinate), every lattice value a
// pure function of its index. A window builds the lattice over its own
// ground plus the reach upsun, and a pixel reads its shadow by bilinear
// interpolation at its ground point — so any window bakes the same pixel
// byte-identical, and a wrap copy reads the same lattice values.
//
// Reach: a point looks at most shadow_reach canonical units upsun (1.5 by
// default: a mountain's shadow at a 27 degree sun). What it reads: H at
// points within reach of the pixel's ground point, each from tiles within the
// domain warp (0.65) and the blend radius (1.45) of it, and a landform form
// from the owner's neighbours (<= 2.73) — inside terrain_hash's margin (6.0).
// Masked and void ground stands at height 0 (no shape leaks through the
// survey mask); the lock fill is never shadowed (the tag).
// ---------------------------------------------------------------------------

/// The constants of the shadow height field for one geometry.
struct shadow_field
{
    const bake_source& src;
    const geometry&    g;
    const bake_params& p;
    double period = 0.0;
    double R = 1.45, R2 = 2.1;
    int    wpow = 2;
    float  detail_mul = 1.0f, ck = 0.0f;
    double warp_c = 1.0, warp_c2 = 1.0, detail_c = 1.0, detail_cb = 1.0, swell_c = 1.0, hill_ca = 1.0, hill_cb = 1.0;
    int    warp_n = 1, warp_n2 = 1, detail_n = 1, detail_nb = 1, swell_n = 1, hill_na = 1, hill_nb = 1;
    double crest_c = 1.0, spur_c = 1.0, jag_c = 1.0, fine_c = 1.0;
    int    crest_n = 1, spur_n = 1, jag_n = 1, fine_n = 1;
    double pxn = 0.0;

    shadow_field(const bake_source& s, const geometry& gg, const bake_params& pp)
        : src(s), g(gg), p(pp)
    {
        period = g.gw * kSqrt3;
        const double ns = nominal_s(g);
        const float res_t = static_cast<float>(std::clamp((ns - 24.0) / 48.0, 0.0, 1.0));
        R  = p.blend_radius * (1.0 - 0.22 * res_t);
        R2 = R * R;
        wpow = 2 + static_cast<int>(std::lround(5.0f * res_t));
        detail_mul = 1.0f + 1.1f * res_t;
        ck = p.crisp * static_cast<float>(std::clamp((ns - 40.0) / 40.0, 0.0, 1.0));
        const auto cell = [&](double target, int& n) { n = std::max(1, static_cast<int>(std::lround(period / target))); return period / n; };
        warp_c   = cell(p.warp_cell, warp_n);
        warp_c2  = cell(p.warp_cell * 0.29, warp_n2);
        detail_c = cell(p.detail_cell, detail_n);
        detail_cb = cell(p.detail_cell * 0.62, detail_nb);
        swell_c   = cell(2.4, swell_n);
        hill_ca   = cell(1.15, hill_na);
        hill_cb   = cell(0.75, hill_nb);
        crest_c  = cell(0.50, crest_n);
        spur_c   = cell(0.21, spur_n);
        jag_c    = cell(0.55, jag_n);
        fine_c   = cell(0.17, fine_n);
        pxn      = 1.0 / ns;
    }

    /// The same-class Wendland gather the base bake runs, at (x, y): the
    /// interpolated height, the rolling tiles' landform bias (the base
    /// bake's shape_bias) and the roll weight of the owner's class, and the
    /// owner (-1: no ground; a masked owner reads as height 0, no bias).
    void gather(double x, double y, double& h, double& bias, double& roll, int& owner) const
    {
        h = 0.0; bias = 0.0; roll = 0.0; owner = -1;
        struct c_ { std::size_t i; double w; };
        c_ cs[24];
        int nc = 0;
        double best = 1e30;
        const int r_lo = std::max(0, iceil((y - R) / 1.5));
        const int r_hi = std::min(src.gh - 1, ifloor((y + R) / 1.5));
        for (int r = r_lo; r <= r_hi; ++r)
        {
            const double dy = y - 1.5 * r;
            const double odd = (r & 1) ? 0.5 : 0.0;
            const int c0 = ifloor(x / kSqrt3 - odd);
            for (int dc = -1; dc <= 2; ++dc)
            {
                const int c = c0 + dc;
                double dx = x - kSqrt3 * (c + odd);
                if (src.gw < 5)
                    dx -= period * std::round(dx / period);
                const double d2 = dx * dx + dy * dy;
                if (d2 >= R2)
                    continue;
                const std::size_t i = static_cast<std::size_t>(r) * src.gw + ((c % src.gw) + src.gw) % src.gw;
                if (src.cls[i] == static_cast<std::uint8_t>(bake_source::tile_class::void_))
                    continue;
                const double t = R2 - d2;
                double w = t * t;
                for (int e = 2; e < wpow; ++e)
                    w *= t;
                if (nc < 24)
                    cs[nc++] = { i, w };
                if (d2 < best) { best = d2; owner = static_cast<int>(i); }
            }
        }
        if (owner < 0)
            return;
        const std::uint8_t oc = src.cls[static_cast<std::size_t>(owner)];
        if (oc == static_cast<std::uint8_t>(bake_source::tile_class::masked))
            return;
        double ws = 0.0, hs = 0.0, bs = 0.0, rs = 0.0;
        for (int k = 0; k < nc; ++k)
            if (src.cls[cs[k].i] == oc)
            {
                ws += cs[k].w;
                hs += cs[k].w * src.height[cs[k].i];
                bs += cs[k].w * src.roll[cs[k].i] * src.relief_bias[cs[k].i];
                rs += cs[k].w * src.roll[cs[k].i];
            }
        if (ws > 0.0)
        {
            h = hs / ws;
            bias = bs / ws;
            roll = rs / ws;
        }
    }

    /// The dramatic landforms' height at absolute (wx, wy), whose owner is
    /// @p o — the landform pass's field at its neutral variant (mountain
    /// massif and crest, canyon cut and rim, crater rim and bowl; a rift's
    /// lips are too low to cast).
    double landform_h(int o, double wx, double wy) const
    {
        const auto land = static_cast<std::uint8_t>(bake_source::tile_class::land);
        double ocx, ocy;
        tile_centre(src, o, ocx, ocy);
        double qx = wx - ocx;
        qx -= period * std::round(qx / period);
        const double qy = wy - ocy;
        const double jx = (value_noise(wx, wy, jag_c, jag_n, 0x1A61u) - 0.5) * 2.0;
        const double jy = (value_noise(wx, wy, jag_c, jag_n, 0x1A62u) - 0.5) * 2.0;
        const double fx = (value_noise(wx, wy, fine_c, fine_n, 0x1A63u) - 0.5) * 2.0;
        const double fy = (value_noise(wx, wy, fine_c, fine_n, 0x1A64u) - 0.5) * 2.0;
        double dm = 1e9, dc = 1e9, tt;
        double h = 0.0;
        const auto L_mountain = static_cast<std::uint8_t>(terrain_landform::mountain);
        const auto L_canyon   = static_cast<std::uint8_t>(terrain_landform::canyon);
        const auto L_crater   = static_cast<std::uint8_t>(terrain_landform::crater);
        for (int kk = -1; kk < 6; ++kk)
        {
            const int t = kk < 0 ? o : nb_index(src, o, kk);
            if (t < 0 || src.cls[t] != land || !dramatic(src.landform[t]))
                continue;
            const double ox = kk < 0 ? 0.0 : kNbDx[kk];
            const double oy = kk < 0 ? 0.0 : kNbDy[kk];
            const std::uint8_t lf = src.landform[t];
            const int tr = t / src.gw, tc = t % src.gw;
            if (lf == L_crater)
            {
                const double rc = 0.44 + 0.14 * hash01(tc, tr, 0xC4A7u);
                const double d  = std::sqrt(sq(qx + 0.03 * jx - ox) + sq(qy + 0.03 * jy - oy));
                h += 0.5 * std::exp(-sq((d - rc) / 0.09)) - 0.55 * std::max(0.0, 1.0 - sq(d / rc));
                continue;
            }
            if (lf != L_mountain && lf != L_canyon)
                continue;
            const double mx = qx + (lf == L_mountain ? 0.14 * jx + 0.03 * fx : 0.09 * jx + 0.025 * fx);
            const double my = qy + (lf == L_mountain ? 0.14 * jy + 0.03 * fy : 0.09 * jy + 0.025 * fy);
            const std::uint8_t links = src.lf_links[t];
            const auto take = [&](double ax, double ay, double bx, double by)
            {
                const double d = seg_dist(mx, my, ax, ay, bx, by, tt);
                if (lf == L_mountain) dm = std::min(dm, d); else dc = std::min(dc, d);
            };
            if (links)
            {
                for (int s = 0; s < 6; ++s)
                    if (links & (1u << s))
                        take(ox, oy, ox + 0.5 * kNbDx[s], oy + 0.5 * kNbDy[s]);
            }
            else if (lf == L_mountain)
                take(ox, oy, ox, oy);
            else
            {
                const int ax_side = static_cast<int>(hash01(tc, tr, 0xA715u) * 3.0f) % 3;
                const double ux = kNbDx[ax_side] / kSqrt3, uy = kNbDy[ax_side] / kSqrt3;
                take(ox - 0.55 * ux, oy - 0.55 * uy, ox + 0.55 * ux, oy + 0.55 * uy);
            }
        }
        if (dm < 1.0)
        {
            const double t_ = 1.0 - dm;
            const double crest = value_noise(wx, wy, crest_c, crest_n, 0x1A65u);
            const double spur  = 1.0 - std::fabs(2.0 * value_noise(wx, wy, spur_c, spur_n, 0x1A66u) - 1.0);
            h += std::pow(t_, 1.5) * (0.6 + 0.8 * crest) + 0.11 * t_ * (spur - 0.5);
        }
        if (dc < 1e8)
        {
            const double fw = std::max(0.10, 0.9 * pxn), ww = 0.20 + pxn;
            h += -0.25 * (1.0 - smooth01(fw, fw + ww, dc)) + 0.04 * std::exp(-sq((dc - (fw + ww + 0.05)) / 0.07));
        }
        return h;
    }

    /// H at the GROUND point (gx, gy), canonical: the shading's height field.
    double height(double gx, double gy) const
    {
        // The base bake warps at the PIXEL (the ground point less its oblique
        // lift), so the lift is estimated first from the unwarped gather.
        double h0, b0, r0;
        int o0;
        gather(gx, gy, h0, b0, r0, o0);
        const double uy = gy - g.y_min - h0 * g.lift;
        float nfx, nfy, nwx, nwy;
        value_noise2(gx, uy, warp_c2, warp_n2, 0xA21Cu, 0xB32Du, nfx, nfy);
        value_noise2(gx, uy, warp_c,  warp_n,  0xA11Cu, 0xB22Du, nwx, nwy);
        const double wax = (nwx - 0.5) * 2.0 + (nfx - 0.5) * 2.0 * 0.45;
        const double way = (nwy - 0.5) * 2.0 + (nfy - 0.5) * 2.0 * 0.45;
        const double wx = gx + wax * p.warp_amp, wy = gy + way * p.warp_amp;
        double h, bias, roll;
        int o;
        gather(wx, wy, h, bias, roll, o);
        if (o < 0 || src.cls[static_cast<std::size_t>(o)] != static_cast<std::uint8_t>(bake_source::tile_class::land))
            return p.shadow_tile * p.relief_gain * h; // water, the mask, the margin: no relief of their own
        const float amp = relief_amp(p, detail_mul, static_cast<float>(bias), static_cast<float>(h),
                                     roll_swell(gx, gy - g.y_min, swell_c, swell_n), static_cast<float>(roll));
        const float rw0 = ridge_weight0(p, static_cast<float>(bias));
        const float rw  = fold_ridge(p, rw0, ck);
        const float n   = fold_noise(gx, gy - g.y_min, detail_c, detail_n, detail_cb, detail_nb);
        const float fold = (n - 0.5f) + (((0.25f - std::fabs(n - 0.5f)) * 2.0f) - (n - 0.5f)) * rw;
        double H = p.shadow_tile * p.relief_gain * h + p.shadow_fold * 0.75 * amp * fold;
        if (p.hill_amp > 0.0f && roll > 0.0)
        {
            float hgx, hgy;
            H += p.hill_amp * roll * (hill_noise(gx, gy - g.y_min, hill_ca, hill_na, hill_cb, hill_nb, hgx, hgy) - 0.5f);
        }
        if (p.landform_strength > 0.0f && (src.near_feature[static_cast<std::size_t>(o)] & k_near_landform))
            H += 0.5 * p.landform_strength * landform_h(o, wx, wy);
        return H;
    }
};

void bake_cast_shadows(const bake_source& src, const geometry& g, const bake_params& p,
                       int px0, int py0, int pw, int ph, std::uint32_t* out,
                       const std::uint8_t* tag, const feature_px* fpx)
{
    const shadow_field F(src, g, p);
    const double ns = nominal_s(g);
    // The lattice: ~4 px at the master, never finer than a pixel and a half
    // of the nominal tier (so the far page pays little). The penumbra is
    // wider than a cell, so the lattice never shows.
    const double target = std::max(0.045, 1.5 / ns);
    const int    nx = std::max(1, static_cast<int>(std::lround(F.period / target)));
    const double cx = F.period / nx, cy = target;
    const double Lx = -0.554700196, Ly = -0.832050323; // toward the NW light
    const double tanE  = std::tan(std::clamp(static_cast<double>(p.sun_elevation), 5.0, 85.0) * 3.14159265358979 / 180.0);
    const double reach = std::max(0.0, static_cast<double>(p.shadow_reach));
    const double step  = std::min(cx, cy);
    const int    K     = static_cast<int>(std::ceil(reach / step));

    // The window's ground: its pixels' x, their y plus the oblique lift.
    const double gx0 = px0 / g.s, gx1 = (px0 + pw) / g.s;
    const double gy0 = py0 / g.s + g.y_min, gy1 = (py0 + ph) / g.s + g.y_min + 1.5 * g.lift;
    const int si0 = ifloor(gx0 / cx) - 1, si1 = ifloor(gx1 / cx) + 2;
    const int sj0 = ifloor(gy0 / cy) - 1, sj1 = ifloor(gy1 / cy) + 2;
    const int hi0 = si0 - static_cast<int>(std::ceil(reach * -Lx / cx)) - 2, hi1 = si1 + 1;
    const int hj0 = sj0 - static_cast<int>(std::ceil(reach * -Ly / cy)) - 2, hj1 = sj1 + 1;
    const int hw = hi1 - hi0 + 1, hh = hj1 - hj0 + 1;
    const int sw = si1 - si0 + 1, sh = sj1 - sj0 + 1;

    // Skip the window when no pixel can take a shadow.
    bool any = false;
    for (std::size_t i = 0, n = static_cast<std::size_t>(pw) * ph; i < n && !any; ++i)
        any = tag[i] && fpx[i].owner >= 0;
    if (!any)
        return;

    // H on the lattice. Each value from its WRAPPED column index.
    const auto Hat = [&](int i, int j) -> double
    {
        int iw = i % nx;
        if (iw < 0)
            iw += nx;
        return F.height(iw * cx, j * cy);
    };
    std::vector<float> H(static_cast<std::size_t>(hw) * hh);
    for (int j = 0; j < hh; ++j)
        for (int i = 0; i < hw; ++i)
            H[static_cast<std::size_t>(j) * hw + i] = static_cast<float>(Hat(hi0 + i, hj0 + j));
    const auto Hget = [&](int i, int j) -> double
    {
        const int a = i - hi0, b = j - hj0;
        if (a >= 0 && a < hw && b >= 0 && b < hh)
            return H[static_cast<std::size_t>(b) * hw + a];
        return static_cast<float>(Hat(i, j)); // never inside the ranges above; kept exact anyway
    };

    // The march's per-step offsets in lattice units: the integer part and the
    // fraction from the OFFSET alone, so every lattice point (and its wrap
    // copy) reads the same samples.
    struct stp { int fi, fj; float ti, tj; float d; };
    std::vector<stp> steps(static_cast<std::size_t>(K));
    for (int k = 0; k < K; ++k)
    {
        const double d  = (k + 1) * step;
        const double di = d * Lx / cx, dj = d * Ly / cy;
        const int fi = ifloor(di), fj = ifloor(dj);
        steps[static_cast<std::size_t>(k)] = { fi, fj, static_cast<float>(di - fi), static_cast<float>(dj - fj),
                                               static_cast<float>(d) };
    }
    // The shadow on the lattice: how far the highest point upsun stands
    // above the sun's ray, over a penumbra that widens with distance.
    std::vector<float> S(static_cast<std::size_t>(sw) * sh);
    for (int j = 0; j < sh; ++j)
        for (int i = 0; i < sw; ++i)
        {
            const int li = si0 + i, lj = sj0 + j;
            const double h0 = Hget(li, lj);
            double m = 0.0;
            for (const stp& st : steps)
            {
                const int a = li + st.fi, b = lj + st.fj;
                const double h00 = Hget(a, b), h10 = Hget(a + 1, b), h01 = Hget(a, b + 1), h11 = Hget(a + 1, b + 1);
                const double hq = (h00 + (h10 - h00) * st.ti) + ((h01 + (h11 - h01) * st.ti) - (h00 + (h10 - h00) * st.ti)) * st.tj;
                const double over = (hq - h0 - st.d * tanE) / (0.03 + 0.16 * st.d);
                if (over > m)
                {
                    m = over;
                    if (m >= 1.0)
                        break;
                }
            }
            const double t = std::min(1.0, m);
            S[static_cast<std::size_t>(j) * sw + i] = static_cast<float>(t * t * (3.0 - 2.0 * t));
        }

    const float k = p.shadow_strength;
    for (int py = 0; py < ph; ++py)
    {
        const double y0_ = (py0 + py + 0.5) / g.s + g.y_min;
        for (int px = 0; px < pw; ++px)
        {
            const std::size_t idx = static_cast<std::size_t>(py) * pw + px;
            if (!tag[idx] || fpx[idx].owner < 0)
                continue;
            // The 3D ground's sea lies level under a real sun: no floor throws shade on it.
            if (!p.standing && src.cls[static_cast<std::size_t>(fpx[idx].owner)]
                                   == static_cast<std::uint8_t>(bake_source::tile_class::water))
                continue;
            const double fx = ((px0 + px + 0.5) / g.s) / cx;
            const double fy = (y0_ + fpx[idx].lift) / cy;
            const int i = ifloor(fx), j = ifloor(fy);
            const float ti = static_cast<float>(fx - i), tj = static_cast<float>(fy - j);
            const int a = std::clamp(i - si0, 0, sw - 2), b = std::clamp(j - sj0, 0, sh - 2);
            const float* s0 = &S[static_cast<std::size_t>(b) * sw + a];
            const float* s1 = s0 + sw;
            const float top = s0[0] + (s0[1] - s0[0]) * ti;
            const float bot = s1[0] + (s1[1] - s1[0]) * ti;
            const float sv  = top + (bot - top) * tj;
            if (sv <= 0.0f)
                continue;
            const float m = 1.0f - k * sv;
            std::uint32_t& dst = out[idx];
            dst = palette::col32(static_cast<int>(palette::col_r(dst) * m + 0.5f),
                                 static_cast<int>(palette::col_g(dst) * m + 0.5f),
                                 static_cast<int>(palette::col_b(dst) * m + 0.5f), 255);
        }
    }
}

/// The terrain-feature passes, in the bake's table order (RENDERING.md § The
/// bake, pass by pass): landform relief, then water and rivers — after the
/// biome brushes, before installations and the grade.
void bake_terrain_features(const bake_source& src, const geometry& g, const bake_params& p,
                           int pw, int ph, std::uint32_t* out, const std::uint8_t* tag,
                           const std::uint8_t* cover, const feature_px* fpx, std::uint8_t* wet)
{
    if (p.landform_strength > 0.0f && p.standing) // the 3D ground raises its own: bake_land_forms
        bake_landforms(src, g, p, pw, ph, out, tag, cover, fpx);
    if (p.river_strength > 0.0f)
        bake_rivers(src, g, p, pw, ph, out, tag, cover, fpx, wet);
}

/// The landforms of the 3D ground (land_forms.hpp), painted where its mesh raises them.
void bake_land_forms(const bake_source& src, const geometry& g, int px0, int py0, int pw, int ph,
                     std::uint32_t* out, std::uint8_t* tag, const std::uint8_t* cover, const feature_px* fpx, std::uint8_t* wet)
{
    for (int y = 0; y < ph; ++y)
        for (int x = 0; x < pw; ++x)
        {
            const std::size_t i = static_cast<std::size_t>(y) * pw + x;
            if (!tag[i] || cover[i] == 100 || fpx[i].owner < 0 || !(src.near_form[static_cast<std::size_t>(fpx[i].owner)] & 1u))
                continue;
            const forms::relief o = forms::relief_at(src, (px0 + x + 0.5) / g.s, (py0 + y + 0.5) / g.s + g.y_min, true);
            if (o.w <= 0.0f)
                continue;
            const std::uint32_t c = out[i];
            blend_px(out[i], sets::mixf(static_cast<float>(palette::col_r(c)), o.c.r, o.w),
                             sets::mixf(static_cast<float>(palette::col_g(c)), o.c.g, o.w),
                             sets::mixf(static_cast<float>(palette::col_b(c)), o.c.b, o.w));
            if (o.c.water > 0.5f && wet)
                wet[i] = 255u;
        }
}

/// One bake of a window at geometry @p g — which, under supersampling, is the
/// 2x geometry bake_region derives (g.ss > 1): every pass runs here at the
/// actual resolution, keyed on the NOMINAL one for its character. @p tag_out
/// (optional, pw*ph) receives the terrain tag of each output pixel.
void bake_region_at(const bake_source& src, const geometry& g, const bake_params& p,
                    int px0, int py0, int pw, int ph, std::uint32_t* out,
                    std::uint8_t* tag_out, std::uint8_t* land_out, std::uint8_t* mark_out = nullptr)
{
    const double ns = nominal_s(g);
    // APRON (BL-736): the post passes below read neighbours (ink 1 px,
    // unsharp ±2 px), so the window bakes with a margin and crops — a chunk
    // edge can then never seam or halo, because every chunk computed the same
    // overlap. Below 20 px/r no post pass runs and the apron is skipped.
    const int  A   = ns >= 20.0 ? 6 : 0;
    const int  apw = pw + 2 * A, aph = ph + 2 * A;
    const std::size_t an = static_cast<std::size_t>(apw) * aph;
    std::vector<std::uint32_t> abuf(an);
    std::vector<std::uint8_t>  atag(an, 0u), acov(an, 0u);
    std::vector<feature_px>    afpx(an);
    {
        const pass_timer pt{ bp_window };
        bake_window(src, g, p, px0 - A, py0 - A, apw, aph,
                    abuf.data(), atag.data(), acov.data(), afpx.data());
    }
    // BL-1537: the land lift's water mask - a water tile's ground, then (the
    // river pass) a river's water. Read only when the caller asks for the land
    // weight; the bake itself is unchanged by it.
    // The structure mark reads it too: a river is painted over the detail (Ben, 2026-11-16).
    std::vector<std::uint8_t> awet;
    if (land_out || mark_out)
    {
        awet.assign(an, 0u);
        for (std::size_t i = 0; i < an; ++i)
            awet[i] = acov[i] == 100 || atag[i] == 2u ? 255u : 0u;
    }

    // Cover-boundary ink BEFORE the stamps: a tree may straddle an inked
    // boundary and should occlude the line, never carry it.
    // Under supersampling the 1 px ink line is 1/ss of a nominal pixel after
    // the downsample, so its strength scales by ss to keep the same weight.
    if (A > 0)
    {
        const pass_timer pt{ bp_ink };
        edge_ink(abuf.data(), acov.data(), apw, aph,
                 std::min(0.9f, p.edge_ink  * static_cast<float>(g.ss)),
                 std::min(0.9f, p.shore_ink * static_cast<float>(g.ss)));
    }

    // BL-1253: a tree standing over a painted road draws after the road (the
    // route slot below); the rest of the stand draws here, as it always has.
    const bool trees = ns >= 40.0 && p.tree_density > 0.0f;
    const bool split = trees && !src.route_pieces.empty();
    if (trees)
    {
        const pass_timer pt{ bp_trees };
        stamp_trees(src, g, p, px0 - A, py0 - A, apw, aph, abuf.data(), atag.data(),
                    split ? tree_set::clear_of_roads : tree_set::all);
    }

    // Landform relief and carved rivers (BL-1242).
    {
        const pass_timer pt{ bp_features };
        if (!p.standing && p.landform_strength > 0.0f)
            bake_land_forms(src, g, px0 - A, py0 - A, apw, aph, abuf.data(), atag.data(), acov.data(), afpx.data(),
                            awet.empty() ? nullptr : awet.data());
        bake_terrain_features(src, g, p, apw, aph, abuf.data(), atag.data(), acov.data(), afpx.data(),
                              awet.empty() ? nullptr : awet.data());
    }
    // Roads and sea lanes (BL-1253, route_paint.hpp), then the installations
    // (BL-1241): the route pass runs INSIDE the installation pass, between its
    // ground parts (pads, yards, aprons, a town's paving) and its shadows and
    // standing structures — a road lies on the yard it arrives at, shadows
    // fall across it, and no roof is ever under it.
    struct route_call
    {
        const bake_source& src; const geometry& g; const bake_params& p;
        int x0, y0, w, h; std::uint32_t* buf; const std::uint8_t* tag; const std::uint8_t* cov;
        const feature_px* fpx;
        bool split_trees;
        static void run(void* ctx)
        {
            const route_call& c = *static_cast<const route_call*>(ctx);
            if (c.p.route_strength > 0.0f && !c.src.route_pieces.empty())
            {
                const std::size_t n = static_cast<std::size_t>(c.w) * c.h;
                std::vector<float> lift(n);
                for (std::size_t k = 0; k < n; ++k)
                    lift[k] = c.fpx[k].lift;
                paint_routes(c.src, c.g, c.p, c.x0, c.y0, c.w, c.h, c.buf, c.tag, c.cov, lift.data());
            }
            if (c.split_trees) // the trees that stand over a road, over it
                stamp_trees(c.src, c.g, c.p, c.x0, c.y0, c.w, c.h, c.buf, c.tag, tree_set::over_roads);
        }
    };
    route_call rc{ src, g, p, px0 - A, py0 - A, apw, aph, abuf.data(), atag.data(), acov.data(), afpx.data(),
                   split };
    // The structure mark (Ben, 2026-11-16; RENDERING.md § Level of detail, "Buildings and
    // roads draw over the detail"): every pixel this pass paints - a road, a pad, a yard,
    // a roof, a town's paving - is marked, so the draw-time detail leaves it as baked.
    std::vector<std::uint32_t> pre;
    if (mark_out)
        pre = abuf;
    {
        const pass_timer pt{ bp_install };
        if (p.installations)
            stamp_installations(src, g, p, px0 - A, py0 - A, apw, aph, abuf.data(), atag.data(),
                                &route_call::run, &rc, acov.data(), awet.empty() ? nullptr : awet.data());
        else
            route_call::run(&rc);
    }
    if (mark_out)
        for (int y = 0; y < ph; ++y)
            for (int x = 0; x < pw; ++x)
            {
                const std::size_t i = static_cast<std::size_t>(y + A) * apw + A + x;
                // A river's water (wet over ground that was not a water tile's) marks too.
                const bool river = awet[i] >= 128u && acov[i] != 100;
                mark_out[static_cast<std::size_t>(y) * pw + x] = abuf[i] != pre[i] || river ? 1u : 0u;
                // The 3D ground moves a river's water: a bridge over it is not water.
                if (river && !p.standing && abuf[i] != pre[i])
                    awet[i] = 0u;
            }

    // BL-1256: cast shadows from the low NW sun, over everything the ground
    // carries (a tree or a works in a ridge's shadow is in it too), before
    // the grade so the S-curve takes them toward black.
    if (p.shadow_strength > 0.0f)
    {
        const pass_timer pt{ bp_shadows };
        bake_cast_shadows(src, g, p, px0 - A, py0 - A, apw, aph, abuf.data(), atag.data(), afpx.data());
    }

    // The separable near-future grade. Its haze lift falls and its contrast
    // rises with resolution (BL-736): haze is blur-adjacent, and the close
    // tiers need their local contrast more than their atmosphere.
    if (p.grade_enabled)
    {
        const pass_timer pt{ bp_grade };
        const float res_t = static_cast<float>(std::clamp((ns - 24.0) / 48.0, 0.0, 1.0));
        const float lift     = p.grade_lift * (1.0f - 0.5f * res_t);
        const float haze_r = 15.0f, haze_g = 15.0f, haze_b = 20.0f;
        // BL-1256: the S-curve on luminance — two power halves meeting at the
        // pivot, so the shadows crush toward black and the lit slopes roll
        // into a shoulder rather than clip; tabulated once per bake (1024
        // steps, linear between), applied as a ratio so hue is kept. Then a
        // split tone: shadows cool, lit ground warm.
        const float c_  = std::max(0.2f, p.grade_contrast + 0.10f * res_t);
        const float pv  = std::clamp(p.grade_pivot, 0.05f, 0.95f);
        float curve[1025];
        for (int k = 0; k <= 1024; ++k)
        {
            const float t = k / 1024.0f;
            curve[k] = t < pv ? pv * std::pow(t / pv, c_)
                              : 1.0f - (1.0f - pv) * std::pow((1.0f - t) / (1.0f - pv), c_);
        }
        const float tone_split = p.grade_split;
        for (std::size_t i = 0; i < an; ++i)
        {
            if (!atag[i])
                continue;
            float r_ = static_cast<float>(palette::col_r(abuf[i]));
            float g_ = static_cast<float>(palette::col_g(abuf[i]));
            float b_ = static_cast<float>(palette::col_b(abuf[i]));
            if (src.lifeless)
            {
                const sets::rgb bare = sets::without_green({ r_, g_, b_ });
                r_ = bare.r; g_ = bare.g; b_ = bare.b;
            }
            const float luma = 0.2126f * r_ + 0.7152f * g_ + 0.0722f * b_;
            r_ = r_ + (luma - r_) * p.grade_desat;
            g_ = g_ + (luma - g_) * p.grade_desat;
            b_ = b_ + (luma - b_) * p.grade_desat;
            r_ *= p.grade_cool[0]; g_ *= p.grade_cool[1]; b_ *= p.grade_cool[2];
            r_ = r_ + (haze_r - r_) * lift;
            g_ = g_ + (haze_g - g_) * lift;
            b_ = b_ + (haze_b - b_) * lift;
            const float l2 = std::clamp((0.2126f * r_ + 0.7152f * g_ + 0.0722f * b_) / 255.0f, 0.0f, 1.0f);
            const float fk = l2 * 1024.0f;
            const int   k0 = std::min(1023, static_cast<int>(fk));
            const float y  = curve[k0] + (curve[k0 + 1] - curve[k0]) * (fk - k0);
            const float sc = l2 > 1e-4f ? y / l2 : 0.0f;
            r_ *= sc; g_ *= sc; b_ *= sc;
            if (tone_split > 0.0f)
            {
                const float sh = (1.0f - y) * (1.0f - y) * tone_split, hi = y * y * tone_split;
                r_ *= 1.0f - 0.05f * sh + 0.035f * hi;
                g_ *= 1.0f + 0.00f * sh + 0.010f * hi;
                b_ *= 1.0f + 0.03f * sh - 0.050f * hi;
            }
            abuf[i] = palette::col32(
                std::clamp(static_cast<int>(r_ + 0.5f), 0, 255),
                std::clamp(static_cast<int>(g_ + 0.5f), 0, 255),
                std::clamp(static_cast<int>(b_ + 0.5f), 0, 255), 255);
        }
    }

    // Unsharp last: it sees the graded, inked, stamped image — the thing the
    // player sees — and restores the edge contrast the interpolation lacks.
    // A supersampled bake defers it: bake_region runs it ONCE, at nominal
    // resolution, after the downsample (never stacked on both).
    if (g.ss <= 1.0 && ns >= 40.0 && p.unsharp_amount > 0.0f)
    {
        const pass_timer pt{ bp_unsharp };
        unsharp(abuf.data(), atag.data(), apw, aph, p.unsharp_amount);
    }

    for (int y = 0; y < ph; ++y)
    {
        std::memcpy(out + static_cast<std::size_t>(y) * pw,
                    abuf.data() + static_cast<std::size_t>(y + A) * apw + A,
                    static_cast<std::size_t>(pw) * 4u);
        if (tag_out)
            std::memcpy(tag_out + static_cast<std::size_t>(y) * pw,
                        atag.data() + static_cast<std::size_t>(y + A) * apw + A,
                        static_cast<std::size_t>(pw));
        if (land_out)
            for (int x = 0; x < pw; ++x)
            {
                const std::size_t i = static_cast<std::size_t>(y + A) * apw + A + x;
                land_out[static_cast<std::size_t>(y) * pw + x] =
                    atag[i] && acov[i] != 0 ? static_cast<std::uint8_t>(255u - awet[i]) : 0u;
            }
    }
}

/// THE LAND LIFT (BL-1537, RENDERING.md § Art direction and palette): the last
/// pass on the finished window. Land luminance rises on a gamma curve, applied
/// as a ratio of the pixel's own channels, so hue and saturation hold and the
/// top of the range (y -> 255) does not move; a ratio that would clip a
/// channel is held to the largest that does not, so a hue never bends at the
/// top either. Weighted by the land weight, so water - the sea, lakes, a
/// river's water - keeps its colour exactly and a shore pixel lifts by its
/// land share.
void apply_land_lift(std::uint32_t* px, const std::uint8_t* land, std::size_t n, int level)
{
    const float gamma = land_lift_gamma(level);
    if (gamma >= 1.0f)
        return;
    // ratio[k] = (y'/y) at luminance k: (k/255)^(gamma - 1), tabulated once.
    float ratio[257];
    for (int k = 0; k <= 256; ++k)
        ratio[k] = std::pow(std::clamp(std::max(k, 1) / 255.0f, 0.0f, 1.0f), gamma - 1.0f);
    for (std::size_t i = 0; i < n; ++i)
    {
        const int w = land[i];
        if (w == 0)
            continue;
        const std::uint32_t c = px[i];
        const float r = static_cast<float>(palette::col_r(c));
        const float g = static_cast<float>(palette::col_g(c));
        const float b = static_cast<float>(palette::col_b(c));
        const float y = 0.2126f * r + 0.7152f * g + 0.0722f * b;
        const float fk = std::clamp(y, 0.0f, 255.99f);
        const int   k0 = static_cast<int>(fk);
        float sc = ratio[k0] + (ratio[k0 + 1] - ratio[k0]) * (fk - k0);
        const float mx = std::max({ r, g, b });
        if (mx * sc > 255.0f)
            sc = std::max(1.0f, 255.0f / std::max(mx, 1.0f));
        sc = 1.0f + (sc - 1.0f) * (w / 255.0f);
        px[i] = palette::col32(std::clamp(static_cast<int>(r * sc + 0.5f), 0, 255),
                               std::clamp(static_cast<int>(g * sc + 0.5f), 0, 255),
                               std::clamp(static_cast<int>(b * sc + 0.5f), 0, 255), palette::col_a(c));
    }
}

} // namespace

void coast_warp(int gw, double x, double y, double& wx, double& wy)
{
    // bake_window's own domain warp, at the default dials and the flat bake's y_min.
    static const bake_params p;
    const double period = gw * kSqrt3;
    const int n1 = std::max(1, static_cast<int>(std::lround(period / p.warp_cell)));
    const int n2 = std::max(1, static_cast<int>(std::lround(period / (p.warp_cell * 0.29))));
    const double uy = y + 1.0;
    float nfx, nfy, nwx, nwy;
    value_noise2(x, uy, period / n2, n2, 0xA21Cu, 0xB32Du, nfx, nfy);
    value_noise2(x, uy, period / n1, n1, 0xA11Cu, 0xB22Du, nwx, nwy);
    wx = x + ((nwx - 0.5) * 2.0 + (nfx - 0.5) * 2.0 * 0.45) * p.warp_amp;
    wy = y + ((nwy - 0.5) * 2.0 + (nfy - 0.5) * 2.0 * 0.45) * p.warp_amp;
}

void apply_structure_mark(std::uint32_t* px, const std::uint8_t* mark, std::size_t n)
{
    for (std::size_t i = 0; i < n; ++i)
    {
        const std::uint32_t c = px[i];
        if (palette::col_a(c) == 0)
            continue; // the transparent margin stays exactly 0
        const int b = (palette::col_b(c) & ~1) | (mark[i] ? 1 : 0);
        px[i] = palette::col32(palette::col_r(c), palette::col_g(c), b, palette::col_a(c));
    }
}

void apply_land_mark(std::uint32_t* px, const std::uint8_t* land, std::size_t n)
{
    for (std::size_t i = 0; i < n; ++i)
    {
        const std::uint32_t c = px[i];
        if (palette::col_a(c) == 0)
            continue; // the transparent margin stays exactly 0
        const int r = (palette::col_r(c) & ~1) | (land[i] >= 128u ? 1 : 0);
        px[i] = palette::col32(r, palette::col_g(c), palette::col_b(c), palette::col_a(c));
    }
}

float land_lift_gamma(int level)
{
    // +15%, +30%, +45% on the home body's median land luminance (the shipped
    // look's p50); the gamma that lifts that median by the share, measured by
    // ground_bake_check --lift (RENDERING.md § Art direction and palette).
    // The off median is 59.3 over P35's windows; these give +15/+30/+45% there.
    static constexpr float k_gamma[k_land_lift_levels] = { 1.0f, 0.904f, 0.820f, 0.745f };
    return k_gamma[std::clamp(level, 0, k_land_lift_levels - 1)];
}

void bake_region(const bake_source& src, const geometry& g, const bake_params& p,
                 int px0, int py0, int pw, int ph, std::uint32_t* out, std::uint8_t* land_out)
{
    const std::size_t npx = static_cast<std::size_t>(pw) * ph;
    if (land_out)
        std::memset(land_out, 0, npx);
    if (src.gw <= 0 || src.gh <= 0)
    {
        std::memset(out, 0, static_cast<std::size_t>(pw) * ph * 4u);
        return;
    }
    const bool lift = src.land_lift > 0 && land_lift_gamma(src.land_lift) < 1.0f;
    // The land weight is always computed: the land mark (red's lowest bit) reads it
    // whether or not the lift does (BL-1721 (coast texture follows land)).
    std::vector<std::uint8_t> own_land;
    if (!land_out)
    {
        own_land.assign(npx, 0u);
        land_out = own_land.data();
    }
    // THE LOCK FAST PATH (BL-1246): a window every tile in reach of which is
    // survey-masked bakes as the flat lock fill and nothing else — the mask
    // joins no blend, carries no height, cover, feature or installation, and
    // no pass touches the lock fill (ground_bake_check P6) — so it is filled
    // directly instead of resolved pixel by pixel. Only well inside the grid's
    // vertical extent, where every pixel has an owner. Reach = region_hash's
    // margin, which covers everything any pass reads. Byte-identical to the
    // full bake (ground_bake_check P23); most of an unsurveyed body is this.
    if (p.fast_lock)
    {
        constexpr double margin = 4.5;
        const double y0 = py0 / g.s + g.y_min, y1 = (py0 + ph) / g.s + g.y_min;
        const double x0 = px0 / g.s, x1 = (px0 + pw) / g.s;
        if (y0 - 1.0 >= 0.0 && y1 + 1.0 <= 1.5 * (src.gh - 1))
        {
            const int r_lo = std::max(0, static_cast<int>(std::floor((y0 - margin) / 1.5)));
            const int r_hi = std::min(src.gh - 1, static_cast<int>(std::ceil((y1 + margin) / 1.5)));
            const int c_lo = static_cast<int>(std::floor((x0 - margin) / kSqrt3)) - 1;
            const int c_hi = static_cast<int>(std::ceil((x1 + margin) / kSqrt3)) + 1;
            bool all_masked = true;
            for (int r = r_lo; r <= r_hi && all_masked; ++r)
                for (int c = c_lo; c <= c_hi; ++c)
                {
                    const int cw = ((c % src.gw) + src.gw) % src.gw;
                    if (src.cls[static_cast<std::size_t>(r) * src.gw + cw]
                        != static_cast<std::uint8_t>(bake_source::tile_class::masked))
                    {
                        all_masked = false;
                        break;
                    }
                }
            if (all_masked)
            {
                std::fill(out, out + static_cast<std::size_t>(pw) * ph, k_lock_colour);
                return; // the lock fill: no land weight, no lift
            }
        }
    }

    const int ss = std::max(1, p.supersample);
    std::vector<std::uint8_t> mark(npx, 0u);
    if (ss == 1)
    {
        bake_region_at(src, g, p, px0, py0, pw, ph, out, nullptr, land_out, mark.data());
        if (lift)
            apply_land_lift(out, land_out, npx, src.land_lift);
        apply_structure_mark(out, mark.data(), npx);
        apply_land_mark(out, land_out, npx);
        return;
    }

    // SUPERSAMPLED (BL-1244): bake the same window at ss x the pixels per hex
    // — the ss geometry is the nominal one scaled exactly (W, H and s all x ss,
    // y_min and lift unchanged), so pixel (ss*x .. ss*x+ss-1) of it covers
    // nominal pixel x precisely and chunks stay seamless and wrap-exact —
    // then box-downsample to nominal. The unsharp pass runs once, on the
    // nominal result, inside a margin M it can read across without seaming.
    geometry gs = g;
    gs.s  = g.s * ss;
    gs.W  = g.W * ss;
    gs.H  = g.H * ss;
    gs.ss = g.ss * ss;
    const bool sharpen = nominal_s(g) >= 40.0 && p.unsharp_amount_ss > 0.0f;
    const int  M  = sharpen ? 3 : 0;
    const int  mw = pw + 2 * M, mh = ph + 2 * M;
    const int  hw = mw * ss,    hh = mh * ss;
    std::vector<std::uint32_t> hi(static_cast<std::size_t>(hw) * hh);
    std::vector<std::uint8_t>  htag(static_cast<std::size_t>(hw) * hh, 0u);
    std::vector<std::uint8_t>  hland(land_out ? static_cast<std::size_t>(hw) * hh : 0u, 0u);
    std::vector<std::uint8_t>  hmark(static_cast<std::size_t>(hw) * hh, 0u);
    bake_region_at(src, gs, p, (px0 - M) * ss, (py0 - M) * ss, hw, hh,
                   hi.data(), htag.data(), land_out ? hland.data() : nullptr, hmark.data());

    // Box downsample, alpha-weighted so the transparent margin never darkens
    // a grid edge. A nominal pixel is TAGGED only when every sub-sample is
    // terrain: the unsharp pass must leave a lock-fill or mask-edge pixel
    // exactly as averaged (a pixel wholly inside the lock fill averages to
    // the lock colour byte-exact).
    std::vector<std::uint32_t> lo(static_cast<std::size_t>(mw) * mh);
    std::vector<std::uint8_t>  ltag(static_cast<std::size_t>(mw) * mh);
    std::vector<std::uint8_t>  lland(land_out ? static_cast<std::size_t>(mw) * mh : 0u, 0u);
    std::vector<std::uint8_t>  lmark(static_cast<std::size_t>(mw) * mh, 0u);
    const int n = ss * ss;
    for (int y = 0; y < mh; ++y)
        for (int x = 0; x < mw; ++x)
        {
            int sr = 0, sg = 0, sb = 0, sa = 0, sl = 0, sm = 0;
            std::uint8_t all = 1;
            for (int dy = 0; dy < ss; ++dy)
            {
                const std::size_t row = static_cast<std::size_t>(y * ss + dy) * hw;
                for (int dx = 0; dx < ss; ++dx)
                {
                    const std::size_t i = row + static_cast<std::size_t>(x * ss + dx);
                    const std::uint32_t c = hi[i];
                    const int a = palette::col_a(c);
                    sr += palette::col_r(c) * a;
                    sg += palette::col_g(c) * a;
                    sb += palette::col_b(c) * a;
                    sa += a;
                    all &= htag[i];
                    sm += hmark[i];
                    if (land_out)
                        sl += hland[i];
                }
            }
            const std::size_t o = static_cast<std::size_t>(y) * mw + x;
            ltag[o] = all;
            lmark[o] = 2 * sm >= n ? 1u : 0u; // marked where half the sub-samples are
            if (land_out)
                lland[o] = static_cast<std::uint8_t>((sl + n / 2) / n);
            lo[o] = sa == 0 ? 0u
                  : palette::col32((sr + sa / 2) / sa, (sg + sa / 2) / sa,
                                   (sb + sa / 2) / sa, (sa + n / 2) / n);
        }

    if (sharpen)
        unsharp(lo.data(), ltag.data(), mw, mh, p.unsharp_amount_ss);

    for (int y = 0; y < ph; ++y)
    {
        std::memcpy(out + static_cast<std::size_t>(y) * pw,
                    lo.data() + static_cast<std::size_t>(y + M) * mw + M,
                    static_cast<std::size_t>(pw) * 4u);
        if (land_out)
            std::memcpy(land_out + static_cast<std::size_t>(y) * pw,
                        lland.data() + static_cast<std::size_t>(y + M) * mw + M,
                        static_cast<std::size_t>(pw));
        std::memcpy(mark.data() + static_cast<std::size_t>(y) * pw,
                    lmark.data() + static_cast<std::size_t>(y + M) * mw + M,
                    static_cast<std::size_t>(pw));
    }
    if (lift) // after the unsharp: the lift is the last pass on colour
        apply_land_lift(out, land_out, npx, src.land_lift);
    apply_structure_mark(out, mark.data(), npx);
    apply_land_mark(out, land_out, npx);
}

geometry make_master_geometry(int gw, int gh, double tilt_sy)
{
    geometry g = make_geometry(gw, gh, k_master_ppr, tilt_sy);
    const double period = gw * kSqrt3;
    // W to the nearest multiple of the alignment (s re-derived so wrap copies
    // still abut exactly), then H up to one: a few transparent rows of margin.
    const int A = k_master_align;
    g.W = std::max(A, static_cast<int>(std::lround(period * k_master_ppr / A)) * A);
    g.s = g.W / period;
    const double y_max = 1.5 * (gh - 1) + 1.0;
    const int    h     = std::max(1, static_cast<int>(std::ceil((y_max - g.y_min) * g.s)));
    g.H = (h + A - 1) / A * A;
    return g;
}

geometry level_geometry(const geometry& master, int level)
{
    geometry g = master;
    const int k = std::clamp(level, 0, k_level_count - 1);
    g.s = master.s / static_cast<double>(1 << k);
    g.W = master.W >> k;
    g.H = master.H >> k;
    return g;
}

int choose_level(double draw_r)
{
    for (int k = k_level_count - 1; k > 0; --k)
        if (k_level_ppr[k] >= draw_r)
            return k;
    return 0; // the master: minified up to 2:1, or magnified past 96 px
}

namespace {
// BL-1652 (gamma-correct mips), RENDERING.md § Level of detail: the chain averages in
// LINEAR light. sRGB byte -> linear light scaled to 0..65535, the IEC 61966-2-1 curve,
// generated once offline and embedded so no libm call can make two machines' chains
// differ. All 256 entries are distinct, so the inverse below is a pure search.
constexpr std::uint16_t k_srgb_to_lin[256] = {
    0, 20, 40, 60, 80, 99, 119, 139, 159, 179, 199, 219, 241, 264, 288, 313,
    340, 367, 396, 427, 458, 491, 526, 562, 599, 637, 677, 718, 761, 805, 851, 898,
    947, 997, 1048, 1101, 1156, 1212, 1270, 1330, 1391, 1453, 1517, 1583, 1651, 1720, 1790, 1863,
    1937, 2013, 2090, 2170, 2250, 2333, 2418, 2504, 2592, 2681, 2773, 2866, 2961, 3058, 3157, 3258,
    3360, 3464, 3570, 3678, 3788, 3900, 4014, 4129, 4247, 4366, 4488, 4611, 4736, 4864, 4993, 5124,
    5257, 5392, 5530, 5669, 5810, 5953, 6099, 6246, 6395, 6547, 6700, 6856, 7014, 7174, 7335, 7500,
    7666, 7834, 8004, 8177, 8352, 8528, 8708, 8889, 9072, 9258, 9445, 9635, 9828, 10022, 10219, 10417,
    10619, 10822, 11028, 11235, 11446, 11658, 11873, 12090, 12309, 12530, 12754, 12980, 13209, 13440, 13673, 13909,
    14146, 14387, 14629, 14874, 15122, 15371, 15623, 15878, 16135, 16394, 16656, 16920, 17187, 17456, 17727, 18001,
    18277, 18556, 18837, 19121, 19407, 19696, 19987, 20281, 20577, 20876, 21177, 21481, 21787, 22096, 22407, 22721,
    23038, 23357, 23678, 24002, 24329, 24658, 24990, 25325, 25662, 26001, 26344, 26688, 27036, 27386, 27739, 28094,
    28452, 28813, 29176, 29542, 29911, 30282, 30656, 31033, 31412, 31794, 32179, 32567, 32957, 33350, 33745, 34143,
    34544, 34948, 35355, 35764, 36176, 36591, 37008, 37429, 37852, 38278, 38706, 39138, 39572, 40009, 40449, 40891,
    41337, 41785, 42236, 42690, 43147, 43606, 44069, 44534, 45002, 45473, 45947, 46423, 46903, 47385, 47871, 48359,
    48850, 49344, 49841, 50341, 50844, 51349, 51858, 52369, 52884, 53401, 53921, 54445, 54971, 55500, 56032, 56567,
    57105, 57646, 58190, 58737, 59287, 59840, 60396, 60955, 61517, 62082, 62650, 63221, 63795, 64372, 64952, 65535,
};

/// Linear light (0..65535) -> the nearest sRGB byte: the byte whose table entry is
/// closest, a tie going to the lower byte. Integer only.
inline int lin_to_srgb(std::uint32_t v)
{
    int lo = 0, hi = 255;
    while (lo < hi) // the first byte whose entry is >= v
    {
        const int mid = (lo + hi) / 2;
        if (k_srgb_to_lin[mid] < v) lo = mid + 1; else hi = mid;
    }
    if (lo > 0 && v - k_srgb_to_lin[lo - 1] <= k_srgb_to_lin[lo] - v)
        return lo - 1;
    return lo;
}
} // namespace

void downsample_half(const std::uint32_t* src, int sw, int sh, std::uint32_t* dst)
{
    const int dw = sw / 2, dh = sh / 2;
    for (int y = 0; y < dh; ++y)
    {
        const std::uint32_t* r0 = src + static_cast<std::size_t>(2 * y) * sw;
        const std::uint32_t* r1 = r0 + sw;
        std::uint32_t*       o  = dst + static_cast<std::size_t>(y) * dw;
        for (int x = 0; x < dw; ++x)
        {
            const std::uint32_t q[4] = { r0[2 * x], r0[2 * x + 1], r1[2 * x], r1[2 * x + 1] };
            if (q[0] == q[1] && q[0] == q[2] && q[0] == q[3])
            {
                o[x] = q[0]; // flat run (lock fill, open sea, margin): exact
                continue;
            }
            // Alpha-weighted mean in linear light (BL-1652); alpha itself averages
            // as coverage, unchanged.
            std::uint64_t sr = 0, sg = 0, sb = 0;
            std::uint32_t sa = 0;
            for (const std::uint32_t c : q)
            {
                const std::uint32_t a = static_cast<std::uint32_t>(palette::col_a(c));
                sr += static_cast<std::uint64_t>(k_srgb_to_lin[palette::col_r(c)]) * a;
                sg += static_cast<std::uint64_t>(k_srgb_to_lin[palette::col_g(c)]) * a;
                sb += static_cast<std::uint64_t>(k_srgb_to_lin[palette::col_b(c)]) * a;
                sa += a;
            }
            const auto mean = [sa](std::uint64_t s) {
                return lin_to_srgb(static_cast<std::uint32_t>((s + sa / 2) / sa));
            };
            // The structure mark (blue's lowest bit) where at least two of the four
            // carry it; the mean's own lowest bit is replaced.
            // The land mark (red's lowest bit) the same way.
            int marks = 0, lands = 0;
            for (const std::uint32_t c : q)
            {
                marks += palette::col_a(c) != 0 && (palette::col_b(c) & 1) != 0 ? 1 : 0;
                lands += palette::col_a(c) != 0 && (palette::col_r(c) & 1) != 0 ? 1 : 0;
            }
            o[x] = sa == 0 ? 0u
                 : palette::col32((mean(sr) & ~1) | (lands >= 2 ? 1 : 0), mean(sg),
                                  (mean(sb) & ~1) | (marks >= 2 ? 1 : 0),
                                  static_cast<int>((sa + 2) / 4));
        }
    }
}

std::uint64_t terrain_hash(const bake_source& src, const geometry& g,
                           int px0, int py0, int pw, int ph)
{
    // FNV-1a 64 over the tile fields the bake reads, for every tile whose
    // centre could influence the window (the window rect grown by the blend
    // radius). Cheap: a few hundred tiles per chunk.
    std::uint64_t h = 14695981039346656037ull;
    auto mix = [&h](std::uint64_t v) { h ^= v; h *= 1099511628211ull; };
    if (src.gw <= 0 || src.gh <= 0)
        return h;
    // 4.5: the blend radius plus what the feature and structure passes read
    // beyond their owner tile — a river's neighbour-of-neighbour flow (BL-1242)
    // and a port's water-facing neighbours across the structure reach (BL-1241);
    // it also covers the variant falloff plus domain warp (~2.15, BL-1243).
    // 6.0 since BL-1256: the cast-shadow pass reads the height field up to
    // shadow_reach (1.5) upsun of a pixel's ground, each sample from tiles
    // within the warp and blend radius (~2.1) or a landform owner's
    // neighbours (<= 2.73) of it — 4.2 at most, with the lift and a tile's
    // rounding to spare.
    const double margin = 6.0;
    const double x0 = px0 / g.s - margin,            x1 = (px0 + pw) / g.s + margin;
    const double y0 = py0 / g.s + g.y_min - margin,  y1 = (py0 + ph) / g.s + g.y_min + margin;
    const int r_lo = std::max(0, static_cast<int>(std::floor(y0 / 1.5)));
    const int r_hi = std::min(src.gh - 1, static_cast<int>(std::ceil(y1 / 1.5)));
    const int c_lo = static_cast<int>(std::floor(x0 / kSqrt3)) - 1;
    const int c_hi = static_cast<int>(std::ceil(x1 / kSqrt3)) + 1;
    for (int r = r_lo; r <= r_hi; ++r)
        for (int c = c_lo; c <= c_hi; ++c)
        {
            const int cw = ((c % src.gw) + src.gw) % src.gw;
            const std::size_t i = static_cast<std::size_t>(r) * src.gw + cw;
            mix(src.cls[i]);
            if (src.lifeless)
                mix(0x11FE1E58ull); // moves with sets::without_green and lifeless_set, or saved chunks go stale
            // BL-1537: the land lift moves every window holding land, and only those.
            if (src.land_lift && src.cls[i] == static_cast<std::uint8_t>(bake_source::tile_class::land))
                mix(0x4C1F700ull + src.land_lift);
            mix(src.colour[i]);
            mix(src.cover[i]);   // the feature stamps read these two, so a
            mix(src.density[i]); // cover change must move the hash
            std::uint32_t hb; static_assert(sizeof(float) == 4);
            std::memcpy(&hb, &src.height[i], 4);       mix(hb);
            std::memcpy(&hb, &src.relief_bias[i], 4);  mix(hb);
            // BL-1242: the landform and river passes read these.
            mix(src.landform[i]);
            mix(src.lf_links[i]);
            mix(static_cast<std::uint64_t>(src.river_in[i]) | (static_cast<std::uint64_t>(src.river_out[i]) << 8));
            std::memcpy(&hb, &src.river_flow[i], 4);   mix(hb);
            // BL-1243: the variant passes read the family (a substrate change
            // can move it without moving the colour) and the variant index.
            mix(static_cast<std::uint64_t>(src.family[i]) | (static_cast<std::uint64_t>(src.variant[i]) << 8)
                | (static_cast<std::uint64_t>(src.set[i]) << 16) | (static_cast<std::uint64_t>(src.form[i]) << 24));
            // A run's middle and look move with any of its tiles, however far off.
            mix(static_cast<std::uint64_t>(static_cast<std::uint32_t>(src.form_seat[i])) | (static_cast<std::uint64_t>(static_cast<std::uint32_t>(src.seat[i])) << 32));
            mix(static_cast<std::uint64_t>(src.form_n[i]) | (static_cast<std::uint64_t>(src.seat_n[i]) << 8)
                | (static_cast<std::uint64_t>(src.form_look[i]) << 16) | (static_cast<std::uint64_t>(src.seat_look[i]) << 24));
        }
    return h;
}

std::uint64_t combine_region_hash(std::uint64_t terrain, std::uint64_t installations)
{
    // One more FNV-1a step: exactly what region_hash folded before the split.
    return (terrain ^ installations) * 1099511628211ull;
}

std::uint64_t region_hash(const bake_source& src, const geometry& g,
                          int px0, int py0, int pw, int ph)
{
    if (src.gw <= 0 || src.gh <= 0)
        return 14695981039346656037ull;
    // BL-1241: builds, razes, scale steps move the installation half.
    return combine_region_hash(terrain_hash(src, g, px0, py0, pw, ph),
                               installation_hash(src, g, px0, py0, pw, ph));
}

void derive_mip_pieces(const std::uint32_t* px, int w, int h,
                       std::vector<std::uint32_t> (&out)[k_level_count])
{
    const std::uint32_t* prev = px;
    int lw = w, lh = h;
    for (int l = 1; l < k_level_count; ++l)
    {
        out[l].assign(static_cast<std::size_t>(lw / 2) * (lh / 2), 0u);
        downsample_half(prev, lw, lh, out[l].data());
        lw /= 2; lh /= 2;
        prev = out[l].data();
    }
}

bool installation_patch_rects(const bake_source& old_src, const bake_source& new_src,
                              const geometry& g, const bake_params& p,
                              int px0, int py0, int pw, int ph,
                              std::vector<pixel_rect>& out, double max_fraction)
{
    out.clear();
    if (pw <= 0 || ph <= 0 || old_src.gw != new_src.gw || old_src.gh != new_src.gh
        || new_src.gw <= 0 || new_src.gh <= 0)
        return false;
    // Terrain first: any field the bake reads moved over the window -> whole.
    if (terrain_hash(old_src, g, px0, py0, pw, ph) != terrain_hash(new_src, g, px0, py0, pw, ph))
        return false;
    std::vector<grid_cell> tiles;
    if (changed_installation_tiles(old_src, new_src, g, px0, py0, pw, ph, tiles) < 0)
        return false;
    // BL-1253: a route change (a road built or upgraded, a lane stamped)
    // repaints its pieces, the pieces it re-pairs or bends next door, the trees
    // it clears and a re-planned cluster — boxes the route module draws.
    std::vector<pixel_rect> route_boxes;
    if (route_patch_boxes(old_src, new_src, g, p, px0, py0, pw, ph, route_boxes) < 0)
        return false;
    if (tiles.empty() && route_boxes.empty())
        return true;

    // One changed tile's reach, in pixels: every pixel its structures touch
    // before AND after the change — the pass itself rasterised in bounds mode
    // (installation_tile_bounds: pads, shadows, ink, overhang, authored
    // sprites) — and, on a forest or scrub tile whose cleared ground grew or
    // shrank, the trees that clearing removes or restores (stamp_trees:
    // canopies within 0.82 of the centre or pulled to a grove within 0.9,
    // crown <= 0.16, the SE shadow, a pointed crown 3.5 crowns tall above its
    // lifted ground point on an oblique bake). Then k_patch_pad pixels for
    // the post passes that read across a pixel.
    const int A = k_patch_align;
    const auto floor_a = [A](int v) { return v >= 0 ? v / A * A : -((-v + A - 1) / A) * A; };
    const auto ceil_a  = [&](int v) { return -floor_a(-v); };
    const int wx1 = px0 + pw, wy1 = py0 + ph;
    const bool trees = nominal_s(g) >= 40.0 && p.tree_density > 0.0f;
    // Pad, align outward (relative to the window origin, which the caller
    // keeps on the alignment lattice), clip, keep.
    const auto keep = [&](int x0, int y0, int x1, int y1) {
        if (x0 >= x1 || y0 >= y1)
            return;
        x0 -= k_patch_pad; y0 -= k_patch_pad;
        x1 += k_patch_pad; y1 += k_patch_pad;
        x0 = px0 + floor_a(x0 - px0); y0 = py0 + floor_a(y0 - py0);
        x1 = px0 + ceil_a(x1 - px0);  y1 = py0 + ceil_a(y1 - py0);
        x0 = std::max(x0, px0); y0 = std::max(y0, py0);
        x1 = std::min(x1, wx1); y1 = std::min(y1, wy1);
        if (x0 >= x1 || y0 >= y1)
            return; // its reach falls outside this window
        out.push_back({ x0, y0, x1 - x0, y1 - y0 });
    };
    for (const pixel_rect& b : route_boxes)
        keep(b.x0, b.y0, b.x0 + b.w, b.y0 + b.h);
    const auto land = static_cast<std::uint8_t>(bake_source::tile_class::land);
    for (const grid_cell& t : tiles)
    {
        int x0 = 1 << 30, y0 = 1 << 30, x1 = -(1 << 30), y1 = -(1 << 30);
        const auto grow = [&](int a0, int b0, int a1, int b1) {
            x0 = std::min(x0, a0); y0 = std::min(y0, b0);
            x1 = std::max(x1, a1); y1 = std::max(y1, b1);
        };
        int a0, b0, a1, b1;
        if (installation_tile_bounds(old_src, g, p, t.c, t.r, a0, b0, a1, b1))
            grow(a0, b0, a1, b1);
        if (installation_tile_bounds(new_src, g, p, t.c, t.r, a0, b0, a1, b1))
            grow(a0, b0, a1, b1);
        const std::size_t i = static_cast<std::size_t>(t.r) * new_src.gw
                            + ((t.c % new_src.gw) + new_src.gw) % new_src.gw;
        const auto cov = static_cast<terrain_cover>(new_src.cover[i]);
        if (trees && new_src.cls[i] == land
            && (cov == terrain_cover::forest || cov == terrain_cover::scrub)
            && installation_clear_radius(old_src, i) != installation_clear_radius(new_src, i))
        {
            const double hx = kSqrt3 * (t.c + ((t.r & 1) ? 0.5 : 0.0));
            const double hy = 1.5 * t.r;
            const double side = 0.9 + 0.16 * 1.5;
            const double up   = 0.9 + g.lift + static_cast<double>(k_conifer_top) * 0.16 / g.tilt_sy;
            const double down = 0.9 + 0.16 * 1.5;
            grow(static_cast<int>(std::floor((hx - side) * g.s)) - 2,
                 static_cast<int>(std::floor((hy - up - g.y_min) * g.s)) - 2,
                 static_cast<int>(std::ceil ((hx + side) * g.s)) + 2,
                 static_cast<int>(std::ceil ((hy + down - g.y_min) * g.s)) + 2);
        }
        keep(x0, y0, x1, y1); // nothing either side draws: an empty box, dropped
    }
    // Merge overlapping or touching rectangles into their bounding box until
    // none touch (a handful per chunk: quadratic is fine) — but only where the
    // box costs no more pixels than the two apart (BL-1253: a road crossing a
    // chunk diagonally is a chain of windows, and its bounding box was the
    // whole chunk). Two windows left overlapping bake the same pixels twice,
    // byte-identical (window invariance), so the blit order cannot matter.
    for (bool merged = true; merged;)
    {
        merged = false;
        for (std::size_t i = 0; i < out.size() && !merged; ++i)
            for (std::size_t j = i + 1; j < out.size(); ++j)
            {
                const pixel_rect& a = out[i];
                const pixel_rect& b = out[j];
                if (a.x0 > b.x0 + b.w || b.x0 > a.x0 + a.w || a.y0 > b.y0 + b.h || b.y0 > a.y0 + a.h)
                    continue;
                const int x0 = std::min(a.x0, b.x0), y0 = std::min(a.y0, b.y0);
                const int x1 = std::max(a.x0 + a.w, b.x0 + b.w), y1 = std::max(a.y0 + a.h, b.y0 + b.h);
                if (static_cast<long long>(x1 - x0) * (y1 - y0)
                    > static_cast<long long>(a.w) * a.h + static_cast<long long>(b.w) * b.h)
                    continue; // the box would bake more than the pair: keep both
                out[i] = { x0, y0, x1 - x0, y1 - y0 };
                out.erase(out.begin() + static_cast<std::ptrdiff_t>(j));
                merged = true;
                break;
            }
    }
    // Deterministic order (raster by origin).
    std::sort(out.begin(), out.end(), [](const pixel_rect& a, const pixel_rect& b) {
        return a.y0 != b.y0 ? a.y0 < b.y0 : a.x0 < b.x0;
    });
    long long area = 0;
    for (const pixel_rect& r : out)
        area += static_cast<long long>(r.w) * r.h;
    if (static_cast<double>(area) > max_fraction * static_cast<double>(pw) * ph)
    {
        out.clear();
        return false;
    }
    return true;
}

float hill_field(const bake_source& s, double x, double y, float& gx, float& gy)
{
    // The same periodic lattices bake_window derives (its period is the
    // geometry's gw * sqrt 3, and every geometry of a source shares s.gw).
    const double period = std::max(1, s.gw) * kSqrt3;
    const auto cell = [&](double target, int& n) {
        n = std::max(1, static_cast<int>(std::lround(period / target)));
        return period / n;
    };
    int na, nb;
    const double ca = cell(1.15, na), cb = cell(0.75, nb);
    return hill_noise(x, y, ca, na, cb, nb, gx, gy);
}

float landform_roll(std::uint8_t landform)
{
    // Flat land rolls gently (Ben, 2026-11-16, revising 2026-10-10's "flat land
    // renders flat"; RENDERING.md § Art direction and palette): plains and valleys
    // roll a quarter as much as highland, highland rolls, the dramatic forms keep
    // their folds under their own forms.
    switch (static_cast<terrain_landform>(landform))
    {
        case terrain_landform::plains:
        case terrain_landform::valley:   return 0.25f;
        case terrain_landform::highland:
        case terrain_landform::mountain:
        case terrain_landform::canyon:
        case terrain_landform::crater:
        case terrain_landform::rift:     return 1.0f;
    }
    return 0.0f;
}

void relief_slope(const bake_source& s, const geometry& g, const bake_params& p, double x, double y,
                  float shape_bias, float h, float roll, float& gx, float& gy)
{
    // bake_window's own fold and hill terms, as its hillshade reads them
    // (the variant's detail multiplier aside): the same lattices, the same
    // amplitude, the same narrowed gradient span.
    const double period = g.gw * kSqrt3;
    const auto cell = [&](double target, int& n) {
        n = std::max(1, static_cast<int>(std::lround(period / target)));
        return period / n;
    };
    const double ns = nominal_s(g);
    const float res_t = static_cast<float>(std::clamp((ns - 24.0) / 48.0, 0.0, 1.0));
    const float detail_mul = 1.0f + 1.1f * res_t;
    const float ck = p.crisp * static_cast<float>(std::clamp((ns - 40.0) / 40.0, 0.0, 1.0));
    int dc, dcb, swc;
    const double detail_cell   = cell(p.detail_cell, dc);
    const double detail_cell_b = cell(p.detail_cell * 0.62, dcb);
    const double swell_cell    = cell(2.4, swc);
    gx = gy = 0.0f;
    if (roll <= 0.0f && shape_bias == 0.0f)
        return; // flat land: no folds, no hills
    const float amp = relief_amp(p, detail_mul, shape_bias, h, roll_swell(x, y, swell_cell, swc), roll);
    const float rw0 = ridge_weight0(p, shape_bias);
    const float ridge_w = fold_ridge(p, rw0, ck);
    const auto fold = [&](float n) -> float {
        const float smooth = n - 0.5f;
        const float ridged = (0.25f - std::fabs(n - 0.5f)) * 2.0f;
        return smooth + (ridged - smooth) * ridge_w;
    };
    const auto lo = [&](double sx, double sy) {
        return fold(fold_noise(sx, sy, detail_cell, dc, detail_cell_b, dcb));
    };
    const double eps = detail_cell * (0.5 - 0.3 * ck);
    const float ddx = (lo(x + eps, y) - lo(x - eps, y)) / static_cast<float>(2.0 * eps);
    const float ddy = (lo(x, y + eps) - lo(x, y - eps)) / static_cast<float>(2.0 * eps);
    const float soft_ease = 1.0f - p.plain_ease * ck * (1.0f - rw0);
    gx = ddx * amp * 0.75f * soft_ease;
    gy = ddy * amp * 0.75f * soft_ease;
    if (p.hill_amp > 0.0f)
    {
        float hx, hy;
        hill_field(s, x, y, hx, hy);
        gx += hx * p.hill_amp * roll;
        gy += hy * p.hill_amp * roll;
    }
}

int tree_patch_boxes(const bake_source& src, const geometry& g, const bake_params& p, int c, int r,
                     double bx0, double by0, double bx1, double by1, std::vector<pixel_rect>& out)
{
    if (r < 0 || r >= src.gh || src.gw <= 0)
        return 0;
    const int cw = ((c % src.gw) + src.gw) % src.gw;
    const std::size_t i = static_cast<std::size_t>(r) * src.gw + cw;
    stand_t st;
    if (!stand_of(src, p, i, cw, r, st))
        return 0;
    const double hx = kSqrt3 * (c + ((r & 1) ? 0.5 : 0.0));
    const double hy = 1.5 * r;
    int n = 0;
    for (int k = 0; k < st.n; ++k)
    {
        // Every tree, kept or not: a works' clearing is the installation
        // rule's to bound, and a superset costs only pixels.
        const stand_tree_t t = stand_tree(cw, r, k, st.v_clump, st.v_size, st.g_x, st.g_y, 0.0f, st.forest);
        const double cr = t.cr;
        // A road change moves this tree only if the road's reach band takes
        // its root (within its crown and the 0.02 clearance) or one of the
        // points stamp_trees tests for "over a road" (up to 1.3 crowns
        // across, 3.1 north, a pointed crown 3.8, and 0.85 south of the root).
        const double north = st.forest ? 3.8 : 3.1;
        if (t.ox < bx0 - 1.3 * cr - 0.02 || t.ox > bx1 + 1.3 * cr + 0.02
            || t.oy < by0 - cr - 0.02 || t.oy > by1 + north * cr + 0.02)
            continue;
        // The tree's pixels (stamp_trees' blobs): its canopy, trunk and
        // shadow, with the anti-aliased rims.
        const double pxc = (hx + t.ox) * g.s;
        const double pr  = cr * g.s;
        double x0, x1, y0, y1;
        if (g.lift > 0.0)
        {
            const double invsy = 1.0 / g.tilt_sy;
            const double ygr = (hy + t.oy - src.height[i] * g.lift - g.y_min) * g.s;
            x0 = pxc - (st.forest ? static_cast<double>(k_conifer_halfw) : 1.0) * pr;
            x1 = pxc + 1.30 * pr;
            y0 = ygr - (st.forest ? static_cast<double>(k_conifer_top) : static_cast<double>(k_round_top)) * pr * invsy;
            y1 = ygr + 0.84 * pr;
        }
        else
        {
            const double pyc = (hy + t.oy - g.y_min) * g.s;
            x0 = pxc - pr;
            x1 = pxc + 1.45 * pr;
            y0 = pyc - pr;
            y1 = pyc + 1.42 * pr;
        }
        const int ix0 = static_cast<int>(std::floor(x0)) - 3, iy0 = static_cast<int>(std::floor(y0)) - 3;
        const int ix1 = static_cast<int>(std::ceil(x1)) + 3,  iy1 = static_cast<int>(std::ceil(y1)) + 3;
        out.push_back({ ix0, iy0, ix1 - ix0, iy1 - iy0 });
        ++n;
    }
    return n;
}

} // namespace ui::ground
