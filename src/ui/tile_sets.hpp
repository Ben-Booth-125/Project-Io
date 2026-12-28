#pragma once

// TILE SETS (RENDERING.md § Tile sets: each group is its own place; BL-1959 (tile groups),
// BL-1960 (open ground)). What a group of tiles is, and what each set paints and raises.
//
// One body of pure functions read by both halves of the ground: the bake (ground_bake.cpp)
// takes the colour, the 3D ground (ground_slice_3d.cpp) the rise, the crags and where trees
// stand. Both ask about the same canonical point, so a mesa's painted cliff lies on the
// mesh's. SDL-free and world-free, as the bake is.
//
// A group needs no flood fill and no table. The body carries a lattice of group seeds, and a
// point belongs to the nearest one, measured from a warped point so the line between two
// groups wanders. A group is therefore the tiles of one kind round one seed. It does not
// move when a tile beside it changes, it says nothing about unsurveyed ground, and its
// patterns run in coordinates from its own seed, so none of them meets the world's wrap.

#include "world/components.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ui::ground::sets {

/// The set a tile's ground draws. `none`: the family's own ground, as the bake has it.
enum kind : std::uint8_t
{
    k_none = 0,
    k_fields, ///< Grassland: patchwork farms.
    k_crags,  ///< Rocky: crags in turf.
    k_mesas,  ///< Barren: low mesas.
    k_savanna, ///< Grassland in the warm bands.
    k_gullies, ///< Scrub: bushy gullies.
    k_oldwood, ///< Forest: old woodland, with glades and a tarn.
    k_jungle,  ///< Forest in the tropical band.
    k_pools,   ///< Marsh: pools and reedbeds.
    k_dunes,   ///< Crescent dunes.
    k_salt,    ///< Salt flat: a shrinking lake.
    k_cone,    ///< Volcanic: a cone and its flow.
    k_ash,     ///< Gullied ash.
    k_nodules, ///< Metallic: a nodule field.
    k_craters, ///< Regolith: a cratered plain.
    k_snow,    ///< Snow, rock and firs.
    k_ice,     ///< Melt pools on ice.
    k_kinds
};

/// @p warm: the tile lies in a subtropical or tropical band; @p tropical: in the latter.
inline std::uint8_t kind_of(terrain_substrate sub, terrain_cover cov, bool warm, bool tropical)
{
    switch (cov)
    {
    case terrain_cover::grass:  return warm ? k_savanna : k_fields;
    case terrain_cover::forest: return tropical ? k_jungle : k_oldwood;
    case terrain_cover::scrub:  return k_gullies;
    case terrain_cover::marsh:  return k_pools;
    case terrain_cover::snow:   return k_snow;
    case terrain_cover::dunes:  return k_dunes;
    case terrain_cover::ash:    return k_ash;
    case terrain_cover::salt:   return k_salt;
    case terrain_cover::urban:  return k_none;
    case terrain_cover::none:   break;
    }
    switch (sub)
    {
    case terrain_substrate::rocky:       return k_crags;
    case terrain_substrate::volcanic:    return k_cone;
    case terrain_substrate::metallic:    return k_nodules;
    case terrain_substrate::regolith:    return k_craters;
    case terrain_substrate::icy:         return k_ice;
    case terrain_substrate::barren:
    case terrain_substrate::sedimentary: return k_mesas;
    default:                             return k_none;
    }
}

/// The set @p k becomes on a space body: no set with turf, bushes, fields or
/// woods in its paint or its drawings (Ben, 2026-12-28).
inline std::uint8_t lifeless_set(std::uint8_t k)
{
    switch (k)
    {
    case k_crags: case k_gullies: return k_mesas;
    case k_fields: case k_savanna: case k_oldwood: case k_jungle: case k_pools: return k_craters;
    default: return k;
    }
}

/// The draw-time detail texture a set's ground takes (0 vegetation, 1 forest, 2 arid, 3 rock).
inline int detail_family(std::uint8_t k)
{
    switch (k)
    {
    case k_oldwood: case k_jungle: return 1;
    case k_dunes: return 2;
    case k_fields: case k_savanna: case k_crags: case k_gullies: case k_pools: return 0;
    default: return 3;
    }
}

/// Whether a set's forms are too narrow for the common mesh grid.
inline bool narrow_forms(std::uint8_t k)
{
    return k == k_mesas || k == k_dunes || k == k_cone || k == k_ash || k == k_snow || k == k_salt || k == k_craters;
}

/// How much of a set's height a landform takes, in thirds: the dramatic forms raise their own.
inline std::uint8_t landform_share(std::uint8_t lf)
{
    switch (static_cast<terrain_landform>(lf))
    {
    case terrain_landform::plains:
    case terrain_landform::valley:   return 3;
    case terrain_landform::highland: return 2;
    default:                         return 0;
    }
}

// ---- Noise, in a group's own coordinates ------------------------------------------

inline std::uint32_t mix32(std::uint32_t h)
{
    h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16;
    return h;
}
inline std::uint32_t cell_hash(int x, int y, std::uint32_t salt)
{
    return mix32(static_cast<std::uint32_t>(x) * 73856093u ^ static_cast<std::uint32_t>(y) * 19349663u ^ salt * 83492791u);
}
inline float unit(std::uint32_t h) { return static_cast<float>(h >> 8) * (1.0f / 16777216.0f); }
inline float rnd(int x, int y, std::uint32_t salt) { return unit(cell_hash(x, y, salt)); }
inline int   ifl(float v) { const int i = static_cast<int>(v); return i - (v < static_cast<float>(i) ? 1 : 0); }
inline float step3(float a, float b, float x)
{
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
inline float mixf(float a, float b, float t) { return a + (b - a) * t; }

inline float noise(float x, float y, std::uint32_t salt)
{
    const int ix = ifl(x), iy = ifl(y);
    float fx = x - ix, fy = y - iy;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    const float a = mixf(rnd(ix, iy, salt), rnd(ix + 1, iy, salt), fx);
    const float b = mixf(rnd(ix, iy + 1, salt), rnd(ix + 1, iy + 1, salt), fx);
    return mixf(a, b, fy);
}
/// @p n octaves, turned and doubled; 0..1, centred on a half.
inline float fbm(float x, float y, std::uint32_t salt, int n = 4)
{
    float s = 0.0f, a = 0.5f, w = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        s += a * noise(x, y, salt + static_cast<std::uint32_t>(i));
        w += a;
        const float nx = (0.80903f * x - 0.58779f * y) * 2.03f + 17.1f;
        y = (0.58779f * x + 0.80903f * y) * 2.03f + 17.1f;
        x = nx;
        a *= 0.5f;
    }
    return s / w;
}
/// Sharp crests where the noise crosses its middle; 0..~1.
inline float ridge(float x, float y, std::uint32_t salt, int n = 4)
{
    float s = 0.0f, a = 0.5f, w = 1.0f;
    for (int i = 0; i < n; ++i)
    {
        float v = 1.0f - std::fabs(2.0f * noise(x, y, salt + static_cast<std::uint32_t>(i)) - 1.0f);
        v *= v * w;
        w = std::clamp(v * 1.8f, 0.0f, 1.0f);
        s += a * v;
        const float nx = (0.76484f * x - 0.64422f * y) * 2.07f + 9.7f;
        y = (0.64422f * x + 0.76484f * y) * 2.07f + 9.7f;
        x = nx;
        a *= 0.5f;
    }
    return s;
}

// ---- Groups -----------------------------------------------------------------------

constexpr float k_seed_gap = 8.0f;  ///< Canonical units between group seeds, about.
constexpr float k_seam     = 0.45f; ///< How far two groups of one kind run into each other.
constexpr int   k_looks    = 4;     ///< Palettes a kind carries.

struct group
{
    float x = 0, y = 0;    ///< The point, from the group's seed.
    std::uint32_t seed = 0;
    int   look = 0;        ///< Which palette: no two seeds side by side share one.
    float ca = 1, sa = 0;  ///< The group's direction.
    float ease = 1;        ///< 0 beside a road or a river, where steep ground gives way.
    float size = 4;        ///< Tiles in the run, for a kind that has one form to a run.
    bool  march = false;   ///< The nearest side of this field is another group's: a double hedge.
    bool  waste = false;   ///< Between two groups' fields, in neither: a copse.
    /// The point in the group's own turned frame.
    float u() const { return ca * x + sa * y; }
    float v() const { return ca * y - sa * x; }
};

/// The group a point lies in, and the next one where they meet: @p t its share, 0..0.5.
/// @p gap is the way to the line between them; @c b is filled within k_reach of it.
struct spot { group a, b; float t = 0.0f, gap = 1e9f; };
constexpr float k_reach = 1.25f; ///< Past this from the line, every field is its own group's.

inline spot spot_at(int gw, double px, double py)
{
    const double period = 1.7320508075688772 * std::max(1, gw);
    const int    nx = std::max(4, static_cast<int>(std::lround(period / k_seed_gap / 4.0)) * 4); // whole rounds of looks
    const double gx = period / nx, gy = k_seed_gap * 0.88;
    // The line between two groups wanders. The warp's lattice meets the wrap whole.
    const auto wander = [&](std::uint32_t salt) {
        const int    n  = nx * 3;
        const double fx = px / (period / n), fy = py / (k_seed_gap / 3.0);
        const int    ix = static_cast<int>(std::floor(fx)), iy = static_cast<int>(std::floor(fy));
        float tx = static_cast<float>(fx - ix), ty = static_cast<float>(fy - iy);
        tx = tx * tx * (3.0f - 2.0f * tx);
        ty = ty * ty * (3.0f - 2.0f * ty);
        const int x0 = ((ix % n) + n) % n, x1 = (x0 + 1) % n;
        return mixf(mixf(rnd(x0, iy, salt), rnd(x1, iy, salt), tx),
                    mixf(rnd(x0, iy + 1, salt), rnd(x1, iy + 1, salt), tx), ty) - 0.5f;
    };
    const double wx = px + 3.4 * wander(0x6E1u), wy = py + 3.4 * wander(0x6E2u);
    const int i0 = static_cast<int>(std::floor(wx / gx)), j0 = static_cast<int>(std::floor(wy / gy));
    double d1 = 1e30, d2 = 1e30;
    int    b1[2] = { 0, 0 }, b2[2] = { 0, 0 };
    double c1[2] = { 0, 0 }, c2[2] = { 0, 0 };
    for (int j = j0 - 1; j <= j0 + 1; ++j)
        for (int i = i0 - 2; i <= i0 + 1; ++i)
        {
            // Rows stagger by half, so a seed has six neighbours and not eight.
            const int iw = ((i % nx) + nx) % nx;
            const double sx = (i + 0.5 + 0.5 * (j & 1) + 0.36 * (rnd(iw, j, 0x6E3u) - 0.5f)) * gx;
            const double sy = (j + 0.5 + 0.36 * (rnd(iw, j, 0x6E4u) - 0.5f)) * gy;
            const double dd = (wx - sx) * (wx - sx) + (wy - sy) * (wy - sy);
            if (dd < d1)
            {
                d2 = d1; b2[0] = b1[0]; b2[1] = b1[1]; c2[0] = c1[0]; c2[1] = c1[1];
                d1 = dd; b1[0] = iw; b1[1] = j; c1[0] = sx; c1[1] = sy;
            }
            else if (dd < d2)
            {
                d2 = dd; b2[0] = iw; b2[1] = j; c2[0] = sx; c2[1] = sy;
            }
        }
    const auto fill = [&](const int* b, const double* c) {
        group g;
        g.x = static_cast<float>(px - c[0]);
        g.y = static_cast<float>(py - c[1]);
        g.seed = cell_hash(b[0], b[1], 0x6E5u);
        // Four looks over the six-neighbour lattice, none beside its own.
        g.look = (((b[0] - ((b[1] - (b[1] & 1)) / 2) + 2 * b[1]) % k_looks) + k_looks) % k_looks;
        const float a = 6.2831853f * unit(mix32(g.seed));
        g.ca = std::cos(a);
        g.sa = std::sin(a);
        return g;
    };
    spot s;
    s.a = fill(b1, c1);
    s.gap = static_cast<float>(0.5 * (std::sqrt(d2) - std::sqrt(d1)));
    if (s.gap < k_reach)
    {
        s.b = fill(b2, c2);
        s.t = 0.5f * (1.0f - step3(0.0f, 0.5f * k_seam, s.gap));
    }
    return s;
}

// ---- What a set paints ------------------------------------------------------------

/// The kinds of which a run of tiles holds one form, laid out round the run's middle.
inline bool one_form(std::uint8_t k) { return k == k_cone || k == k_salt; }

struct rgb { float r = 0, g = 0, b = 0, water = 0; }; ///< @c water: 1 where the set draws open water.
constexpr rgb ink(std::uint32_t v, float k = 0.64f)
{
    return { static_cast<float>((v >> 16) & 255u) * k, static_cast<float>((v >> 8) & 255u) * k, static_cast<float>(v & 255u) * k };
}
inline rgb lerp3(const rgb& a, const rgb& b, float t) { return { mixf(a.r, b.r, t), mixf(a.g, b.g, t), mixf(a.b, b.b, t), mixf(a.water, b.water, t) }; }
/// @p c with no green in it: an olive or a green goes brown, a teal goes grey, and a grey, a
/// tan or a blue stays. What a space body's ground and boulders are drawn in.
inline rgb without_green(rgb c)
{
    const float top = std::max({ c.r, c.g, c.b, 1.0f });
    const float sat = (top - std::min({ c.r, c.g, c.b })) / top;
    c.g = std::min(c.g, std::max(c.b, c.r * (1.0f - 0.35f * sat)));
    if (c.g > c.r)
        c.g = std::min(c.g, 0.5f * (c.r + c.b));
    return c;
}

inline rgb scale(const rgb& a, float k) { return { a.r * k, a.g * k, a.b * k, a.water }; }

/// Grassland. Where a point lies in the patchwork: its field, the way to the field's edge.
struct field
{
    int   ix = 0, iy = 0;   ///< The field.
    float edge = 1.0f;      ///< Canonical units to its bound.
    float along = 0.0f;     ///< Across its rows.
    float wood = 0.0f;      ///< 0..1 how far inside one of the group's small woods.
    float mx = 0, my = 0;   ///< Its middle, in the bent patchwork.
    float ox = 0, oy = 0;   ///< The way out over its nearest side, in the bent patchwork.
};

/// The shape of each look's fields: their size, how far the patchwork bends, and the share
/// of the group its woods cover.
struct field_look { float w, h, bend, wood; rgb a, b, odd, dark; };
inline constexpr field_look k_fields_look[k_looks] = {
    // golden strips
    { 1.05f, 0.36f, 0.5f, 0.00f, { 118, 96, 48 }, { 94, 88, 44 }, { 78, 62, 41 }, { 62, 74, 34 } },
    // green pasture, small and bent, with woods
    { 0.66f, 0.56f, 1.3f, 0.62f, { 53, 77, 29 }, { 74, 95, 38 }, { 92, 100, 54 }, { 50, 66, 32 } },
    // broad stubble and plough
    { 0.92f, 0.70f, 0.4f, 0.70f, { 114, 84, 56 }, { 86, 58, 42 }, { 126, 104, 66 }, { 66, 72, 38 } },
    // olive strips and hay
    { 0.80f, 0.30f, 1.0f, 0.66f, { 102, 94, 72 }, { 86, 84, 66 }, { 122, 108, 80 }, { 74, 60, 40 } },
};

inline field field_at(const group& g)
{
    const field_look& L = k_fields_look[g.look];
    field f;
    float x = g.u(), y = g.v();
    x += L.bend * (fbm(g.x * 0.55f, g.y * 0.55f, g.seed + 11u, 2) - 0.5f);
    y += L.bend * (fbm(g.x * 0.55f, g.y * 0.55f, g.seed + 23u, 2) - 0.5f);
    float qx = x / L.w;
    const float qy = y / L.h;
    f.iy = ifl(qy);
    qx += 3.0f * rnd(f.iy, 5, g.seed);
    f.ix = ifl(qx);
    const float fx = qx - f.ix;
    float fy = qy - f.iy, h = L.h;
    f.mx = (f.ix + 0.5f - 3.0f * rnd(f.iy, 5, g.seed)) * L.w;
    f.my = (f.iy + 0.5f) * L.h;
    if (rnd(f.ix, f.iy, g.seed + 3u) > 0.6f) // a field cut in two
    {
        const int half = fy > 0.5f ? 1 : 0;
        fy = 2.0f * fy - half;
        h *= 0.5f;
        f.ix = f.ix * 2 + half + 4096;
        f.my += (half - 0.5f) * h;
    }
    const float ex = std::min(fx, 1.0f - fx) * L.w, ey = std::min(fy, 1.0f - fy) * h;
    (ex < ey ? f.ox : f.oy) = (ex < ey ? fx : fy) < 0.5f ? -1.0f : 1.0f;
    f.edge = std::min(ex, ey);
    f.along = rnd(f.ix, f.iy, g.seed + 5u) > 0.62f ? (fx - 0.5f) * L.w : (fy - 0.5f) * h;
    if (L.wood > 0.0f)
        f.wood = step3(L.wood - 0.04f, L.wood + 0.02f, fbm(g.x * 0.62f, g.y * 0.62f, g.seed + 31u, 3));
    return f;
}

constexpr float k_hedge = 0.030f; ///< A hedge's half-width, canonical units.

/// Whether @p f, a field of group @p g, is that group's to draw: its middle lies in the group.
/// One answer for the whole field, so a border between two groups runs along hedges and
/// never through a crop. @p px, @p py is any point of it, @p g the group as seen from there.
inline bool holds_field(int gw, double px, double py, const group& g, const field& f)
{
    struct kept { std::uint64_t key = ~0ull; bool own = false; };
    static thread_local kept memo[1024];
    const std::uint64_t key = (static_cast<std::uint64_t>(g.seed) << 32)
                            ^ (static_cast<std::uint64_t>(static_cast<std::uint16_t>(f.ix)) << 16)
                            ^ static_cast<std::uint16_t>(f.iy) ^ (static_cast<std::uint64_t>(gw) << 50);
    kept& k = memo[mix32(static_cast<std::uint32_t>(key ^ (key >> 32))) & 1023u];
    if (k.key == key)
        return k.own;
    // The bend undone, a few steps from the middle itself.
    const float bend = k_fields_look[g.look].bend;
    float gx = 0.0f, gy = 0.0f;
    for (int i = 0; i < 4; ++i)
    {
        const float u = f.mx - (i ? bend * (fbm(gx * 0.55f, gy * 0.55f, g.seed + 11u, 2) - 0.5f) : 0.0f);
        const float v = f.my - (i ? bend * (fbm(gx * 0.55f, gy * 0.55f, g.seed + 23u, 2) - 0.5f) : 0.0f);
        gx = g.ca * u - g.sa * v;
        gy = g.sa * u + g.ca * v;
    }
    k.key = key;
    k.own = spot_at(gw, px - g.x + gx, py - g.y + gy).a.seed == g.seed;
    return k.own;
}

/// Farmland where groups meet: every field whole, and one group's. Where the two patchworks
/// overlap the same group always wins; ground in neither's fields is a copse.
inline spot whole_fields(int gw, double px, double py, const spot& s)
{
    if (s.gap >= k_reach)
        return s;
    spot o = s;
    o.t = 0.0f;
    const field fa = field_at(s.a), fb = field_at(s.b);
    const bool  a = holds_field(gw, px, py, s.a, fa), b = holds_field(gw, px, py, s.b, fb);
    if (!a && !b)
    {
        o.a.waste = true;
        return o;
    }
    const bool   take_b = b && (!a || s.b.seed > s.a.seed);
    const field& f = take_b ? fb : fa;
    o.a = take_b ? s.b : s.a;
    if (f.edge < 3.0f * k_hedge)
    {
        // Whose field lies over the nearest side.
        group       n = o.a;
        const float d = f.edge + 0.04f, dx = d * (n.ca * f.ox - n.sa * f.oy), dy = d * (n.sa * f.ox + n.ca * f.oy);
        n.x += dx;
        n.y += dy;
        o.a.march = !holds_field(gw, px + dx, py + dy, n, field_at(n));
    }
    return o;
}
/// The spot a kind draws at: farmland's groups share no field, a marsh's pools end in a
/// shore at the line (half a pool is no colour of water), the others run together.
inline spot drawn_at(std::uint8_t kind, int gw, double px, double py, const spot& s)
{
    if (kind == k_fields)
        return whole_fields(gw, px, py, s);
    spot o = s;
    if (kind == k_pools && o.t > 0.0f)
        o.t = 0.5f * (1.0f - step3(0.0f, 0.04f, s.gap));
    return o;
}

/// @p w one baked pixel, canonical units: the rows ease to an even tone as they near it.
inline rgb paint_fields(const group& g, float w)
{
    const field_look& L = k_fields_look[g.look];
    const field f = field_at(g);
    const float v = rnd(f.ix, f.iy, g.seed + 7u), v2 = rnd(f.ix, f.iy, g.seed + 9u);
    rgb c = v2 > 0.80f ? L.odd : v2 < 0.16f ? L.dark : lerp3(L.a, L.b, v);
    constexpr float row = 0.052f;
    const float p = f.along / row, tri = std::fabs(p - ifl(p) - 0.5f) * 2.0f;
    const float rows = (tri - 0.5f) * 0.34f * step3(0.5f, 0.2f, w / row);
    c = scale(c, 1.0f + rows + 0.20f * (noise(g.x * 13.0f, g.y * 13.0f, g.seed + 13u) - 0.5f)
                      + 0.16f * (noise(g.x * 1.7f, g.y * 1.7f, g.seed + 15u) - 0.5f));
    // The hedge and the rough strip along it.
    const float soft = std::max(0.010f, w);
    const float thick = g.march ? 1.9f * k_hedge : k_hedge;
    const float hedge = g.waste ? 1.0f : step3(thick + soft, thick - soft * 0.5f, f.edge);
    const float verge = step3(thick * 2.4f + soft, thick, f.edge);
    c = lerp3(c, { 58, 64, 32 }, 0.55f * verge);
    c = lerp3(c, { 30, 40, 19 }, 0.85f * hedge);
    return lerp3(c, { 34, 43, 21 }, 0.9f * f.wood);
}

/// THE GROUND'S OWN GRAIN (Ben, 2026-12-21: no draw-time detail on land, so a set paints
/// its close-up texture itself). Scattered dots on a grid of @p cell: in @p share of the
/// cells one of radius @p r0..r1, lit on one side and shaded on the other, toward @p ink by
/// @p amt. Each dot fades out as it nears one baked pixel @p w, so far rungs read an even tone.
inline rgb dots(rgb c, const group& g, float w, float cell, float share, float r0, float r1, rgb tint, float amt,
                std::uint32_t salt)
{
    const float fade = step3(1.6f, 0.8f, w / r1); // gone once a dot is under ~a pixel across
    if (fade <= 0.0f)
        return c;
    const int ix = ifl(g.x / cell), iy = ifl(g.y / cell);
    for (int j = iy - 1; j <= iy + 1; ++j)
        for (int i = ix - 1; i <= ix + 1; ++i)
        {
            const std::uint32_t h = cell_hash(i, j, g.seed + salt);
            if (unit(h) >= share)
                continue;
            const float r = r0 + (r1 - r0) * unit(mix32(h + 1u));
            const float dx = g.x - (i + 0.15f + 0.7f * unit(mix32(h + 2u))) * cell;
            const float dy = g.y - (j + 0.15f + 0.7f * unit(mix32(h + 3u))) * cell;
            const float d = std::sqrt(dx * dx + dy * dy);
            const float in = std::clamp((r - d) / std::max(w, 1e-4f) + 0.5f, 0.0f, 1.0f);
            if (in <= 0.0f)
                continue;
            const float lit = std::clamp(-(dx + dy) / (1.4f * r), -1.0f, 1.0f); // lit to the upper left
            c = lerp3(c, scale(tint, 1.0f + 0.22f * lit), amt * in * fade);
        }
    return c;
}
/// Fine grain: tone at blade scale, streaked along @p sx by @p sy, fading toward one pixel.
inline float grain(const group& g, float w, float sx, float sy, std::uint32_t salt)
{
    const float f = step3(0.9f, 0.45f, w * std::max(sx, sy) / 2.0f);
    return f * (noise(g.u() * sx, g.v() * sy, g.seed + salt) - 0.5f);
}

/// Savanna: streaked dry grass, with bare red earth.
struct dry_look { float stretch, earth; rgb a, b, soil; };
inline constexpr dry_look k_dry_look[k_looks] = {
    { 3.2f, 0.62f, { 112, 92, 46 }, { 140, 118, 64 }, { 108, 66, 42 } },
    { 2.2f, 0.56f, { 92, 80, 38 }, { 118, 102, 54 }, { 124, 78, 46 } },
    { 4.0f, 0.70f, { 132, 112, 62 }, { 154, 134, 82 }, { 120, 92, 60 } },
    { 2.6f, 0.60f, { 84, 82, 40 }, { 112, 100, 50 }, { 96, 60, 40 } },
};

inline rgb paint_savanna(const group& g, float w)
{
    const dry_look& L = k_dry_look[g.look];
    const float sw = fbm(g.u() * 1.1f, g.v() * 1.1f * L.stretch, g.seed + 91u, 4);
    rgb c = lerp3(L.a, L.b, step3(0.3f, 0.7f, sw));
    c = scale(c, 0.92f + 0.16f * noise(g.u() * 12.0f, g.v() * 34.0f, g.seed + 93u));
    const float e = fbm(g.x * 1.1f, g.y * 1.1f, g.seed + 95u, 4);
    c = lerp3(c, scale(L.soil, 0.85f + 0.3f * noise(g.x * 16.0f, g.y * 16.0f, g.seed + 97u)), 0.7f * step3(L.earth, L.earth + 0.08f, e));
    // Game trails.
    const float q = std::fabs(fbm(g.x * 0.8f, g.y * 0.8f, g.seed + 99u, 3) - 0.5f);
    c = lerp3(c, scale(L.soil, 1.15f), 0.55f * step3(0.011f, 0.003f, q));
    // Close up: dry blades streaked one way, tussocks, and bare earth between them.
    c = scale(c, 1.0f + 0.26f * grain(g, w, 70.0f, 22.0f, 81u) + 0.12f * grain(g, w, 30.0f, 30.0f, 83u));
    c = dots(c, g, w, 0.050f, 0.30f, 0.008f, 0.014f, scale(L.soil, 1.05f), 0.55f, 85u);
    return dots(c, g, w, 0.060f, 0.55f, 0.011f, 0.020f, { 70, 66, 30 }, 0.75f, 87u);
}

/// Rocky. 0..1 how far inside a cluster of crags.
struct crag_look { float scale, share, tall, wide; rgb turf_a, turf_b, rock_a, rock_b; };
inline constexpr crag_look k_crags_look[k_looks] = {
    // grey spires on olive turf
    { 0.62f, 0.54f, 0.38f, 0.100f, { 68, 66, 42 }, { 84, 78, 52 }, { 92, 90, 86 }, { 118, 114, 106 } },
    // broad brown blocks on dry grass
    { 0.50f, 0.55f, 0.26f, 0.150f, { 92, 78, 46 }, { 108, 92, 56 }, { 82, 73, 64 }, { 106, 95, 82 } },
    // pale stone on green
    { 0.80f, 0.57f, 0.22f, 0.100f, { 58, 66, 38 }, { 72, 76, 46 }, { 118, 112, 96 }, { 142, 135, 116 } },
    // dark slabs on rust heath
    { 0.55f, 0.53f, 0.36f, 0.110f, { 84, 62, 42 }, { 70, 60, 40 }, { 60, 58, 54 }, { 82, 79, 72 } },
};

inline float crags_at(const group& g)
{
    const crag_look& L = k_crags_look[g.look];
    const float n = fbm(g.x * L.scale * 1.6f, g.y * L.scale * 1.6f, g.seed + 41u, 3);
    return step3(L.share, L.share + 0.13f, n);
}

inline rgb paint_crags(const group& g, float w)
{
    const crag_look& L = k_crags_look[g.look];
    const float tor = crags_at(g);
    rgb c = lerp3(L.turf_a, L.turf_b, fbm(g.x * 1.3f, g.y * 1.3f, g.seed + 43u, 3));
    c = scale(c, 0.90f + 0.22f * noise(g.x * 24.0f, g.y * 24.0f, g.seed + 45u));
    c = scale(c, 1.0f + 0.22f * grain(g, w, 56.0f, 56.0f, 55u)); // close up, the turf's grain
    c = dots(c, g, w, 0.045f, 0.40f, 0.007f, 0.013f, scale(L.turf_a, 0.62f), 0.7f, 57u);
    // Bare stone and gravel round the crags' feet, and loose stones out on the turf.
    const float bare = tor * step3(0.30f, 0.62f, noise(g.x * 5.0f, g.y * 5.0f, g.seed + 47u) * 0.6f + 0.5f * tor);
    const rgb rock = scale(lerp3(L.rock_a, L.rock_b, noise(g.x * 3.0f, g.y * 3.0f, g.seed + 49u)),
                           0.72f + 0.36f * fbm(g.x * 8.0f, g.y * 8.0f, g.seed + 51u, 3));
    c = lerp3(c, rock, 0.8f * bare);
    constexpr float gap = 0.16f;
    const int ix = ifl(g.x / gap), iy = ifl(g.y / gap);
    const std::uint32_t h = cell_hash(ix, iy, g.seed + 53u);
    if ((h & 255u) < 80u && w < 0.03f)
    {
        const float r = 0.016f + 0.022f * unit(mix32(h + 1u));
        const float dx = g.x - (ix + 0.3f + 0.4f * unit(mix32(h + 2u))) * gap, dy = g.y - (iy + 0.3f + 0.4f * unit(mix32(h + 3u))) * gap;
        const float d = std::sqrt(dx * dx + dy * dy), d2 = std::sqrt((dx - 0.4f * r) * (dx - 0.4f * r) + (dy - 0.4f * r) * (dy - 0.4f * r));
        c = scale(c, 1.0f - 0.4f * std::clamp((r - d2) / w + 0.5f, 0.0f, 1.0f));
        c = lerp3(c, scale(lerp3(L.rock_a, L.rock_b, unit(mix32(h + 4u))), 1.0f - 0.35f * (dx + dy) / r), std::clamp((r - d) / w + 0.5f, 0.0f, 1.0f));
    }
    return c;
}

/// Barren. Where a point stands on the group's mesas.
struct mesa_look { float scale, pull, line, low, high; rgb flat, top, band_a, band_b; };
inline constexpr mesa_look k_mesas_look[k_looks] = {
    // one broad red mesa, stepped
    { 0.32f, 0.30f, 0.66f, 0.36f, 0.20f, { 104, 78, 52 }, { 148, 102, 66 }, { 116, 62, 36 }, { 142, 104, 66 } },
    // several low tan ones
    { 0.50f, 0.08f, 0.60f, 0.22f, 0.12f, { 100, 82, 54 }, { 142, 122, 84 }, { 92, 70, 48 }, { 132, 110, 74 } },
    // a pale cream table on ochre
    { 0.36f, 0.24f, 0.65f, 0.30f, 0.14f, { 112, 86, 50 }, { 158, 140, 104 }, { 150, 132, 96 }, { 112, 86, 54 } },
    // umber hills
    { 0.44f, 0.12f, 0.61f, 0.26f, 0.16f, { 84, 66, 48 }, { 114, 90, 64 }, { 76, 52, 38 }, { 110, 78, 54 } },
};

struct mesa { float rise = 0, skirt = 0, face = 0, top = 0; };
inline mesa mesa_at(const group& g)
{
    const mesa_look& L = k_mesas_look[g.look];
    const float mid = std::max(0.0f, 1.0f - (g.x * g.x + g.y * g.y) / (3.6f * 3.6f));
    float f = fbm(g.x * L.scale * 1.7f, g.y * L.scale * 1.7f, g.seed + 61u, 3) + L.pull * mid * mid
            + 0.012f * (noise(g.x * 7.0f, g.y * 7.0f, g.seed + 63u) - 0.5f);
    f = mixf(std::min(f, L.line - 0.16f), f, g.ease); // no cliff stands across a road or a river
    // A cliff climbs about a tenth of a hex, whatever the field's scale.
    const float cliff = 0.05f * L.scale * 1.7f;
    mesa m;
    m.skirt = step3(L.line - 0.14f, L.line, f);
    const float one = step3(L.line, L.line + cliff, f), two = step3(L.line + 0.13f, L.line + 0.13f + cliff, f);
    m.top  = one;
    m.face = std::max(4.0f * one * (1.0f - one), 4.0f * two * (1.0f - two));
    m.rise = 0.10f * m.skirt * m.skirt + L.low * one + L.high * two;
    return m;
}

inline rgb paint_mesas(const group& g, float w)
{
    const mesa_look& L = k_mesas_look[g.look];
    const mesa m = mesa_at(g);
    const float broad = fbm(g.x * 0.9f, g.y * 0.9f, g.seed + 71u, 3);
    rgb c = lerp3(L.flat, L.top, m.top);
    c = lerp3(c, L.band_b, 0.30f * broad);
    // The beds in the cliff, by height.
    const float bed = m.rise * 26.0f + 0.5f * broad;
    const float tri = std::fabs(bed - ifl(bed) - 0.5f) * 2.0f;
    c = lerp3(c, scale(lerp3(L.band_a, L.band_b, step3(0.25f, 0.75f, tri)), 0.78f), std::min(1.0f, 1.4f * m.face));
    c = lerp3(c, scale(L.band_a, 0.9f), 0.45f * m.skirt * (1.0f - m.top)); // scree at the foot
    c = scale(c, 0.84f + 0.32f * fbm(g.x * 6.0f, g.y * 6.0f, g.seed + 73u, 3));
    // Fallen blocks below the cliffs.
    const float low = m.skirt * (1.0f - m.top);
    constexpr float gap = 0.13f;
    const int ix = ifl(g.x / gap), iy = ifl(g.y / gap);
    const std::uint32_t h = cell_hash(ix, iy, g.seed + 75u);
    if (low > 0.1f && w < 0.03f && unit(h) < 0.7f * low)
    {
        const float r = 0.016f + 0.026f * unit(mix32(h + 1u));
        const float dx = g.x - (ix + 0.3f + 0.4f * unit(mix32(h + 2u))) * gap, dy = g.y - (iy + 0.3f + 0.4f * unit(mix32(h + 3u))) * gap;
        const float d = std::sqrt(dx * dx + dy * dy), d2 = std::sqrt((dx - 0.4f * r) * (dx - 0.4f * r) + (dy - 0.4f * r) * (dy - 0.4f * r));
        c = scale(c, 1.0f - 0.4f * std::clamp((r - d2) / w + 0.5f, 0.0f, 1.0f));
        c = lerp3(c, scale(L.band_a, 1.0f - 0.35f * (dx + dy) / r), std::clamp((r - d) / w + 0.5f, 0.0f, 1.0f));
    }
    // Close up, on the flats and the tops: gravel grain, pebbles and a few dry shrubs.
    const float flat = 1.0f - std::min(1.0f, 1.4f * m.face);
    c = scale(c, 1.0f + 0.34f * flat * grain(g, w, 56.0f, 56.0f, 77u));
    c = dots(c, g, w, 0.040f, 0.40f * flat, 0.006f, 0.011f, scale(L.band_a, 0.72f), 0.7f, 79u);
    return dots(c, g, w, 0.070f, 0.40f * flat * (1.0f - m.top), 0.010f, 0.017f, { 74, 70, 40 }, 0.8f, 81u);
}

/// Scrub: how near a point is to a gully's bed, 0 in it.
struct pair_look { rgb a, b, c, d; };
inline constexpr pair_look k_gully_look[k_looks] = { // ground, ground, bed, bush
    { ink(0x9a8050), ink(0xb59a64), ink(0xc9b489), ink(0x6a7038) }, { ink(0x8a6a4c), ink(0xa67a56), ink(0xc4a07a), ink(0x767040) },
    { ink(0x7f8050), ink(0x989660), ink(0xbab28c), ink(0x55662f) }, { ink(0xa89468), ink(0xc2b080), ink(0xd8ccaa), ink(0x7c8450) } };
inline float gully_at(const group& g)
{
    const float squeeze = g.look == 1 || g.look == 3 ? 1.9f : 1.35f;
    return 2.0f * std::fabs(fbm(g.u() * 0.62f, g.v() * squeeze, g.seed + 101u, 4) - 0.5f);
}
inline rgb paint_gullies(const group& g, float w)
{
    const pair_look& L = k_gully_look[g.look];
    const float q = gully_at(g);
    rgb c = lerp3(L.a, L.b, fbm(g.x * 2.2f, g.y * 2.2f, g.seed + 103u, 3));
    c = scale(c, 0.88f + 0.22f * noise(g.x * 26.0f, g.y * 26.0f, g.seed + 105u));
    c = lerp3(c, scale(L.d, 0.8f), 0.55f * step3(0.26f, 0.12f, q));
    c = lerp3(c, L.c, 0.85f * step3(0.055f, 0.02f, q));
    // Close up: grain, and low bushes dark against the dry ground, thicker in the gullies.
    c = scale(c, 1.0f + 0.22f * grain(g, w, 48.0f, 48.0f, 107u));
    c = dots(c, g, w, 0.050f, q < 0.3f ? 0.75f : 0.40f, 0.010f, 0.019f, scale(L.d, 0.55f), 0.8f, 109u);
    return dots(c, g, w, 0.032f, 0.25f, 0.005f, 0.009f, scale(L.c, 1.1f), 0.5f, 117u);
}

/// Forest: glades, and one tarn to a group. @c glade 1 open ground; @c lake 1 in the tarn.
struct glade { float open = 0, lake = 0, rim = 0; };
inline glade glade_at(const group& g)
{
    glade o;
    o.open = step3(0.60f, 0.65f, fbm(g.x * 0.85f, g.y * 0.85f, g.seed + 111u, 3));
    const float tx = 1.6f * (unit(mix32(g.seed + 1u)) - 0.5f), ty = 1.6f * (unit(mix32(g.seed + 2u)) - 0.5f);
    const float dx = g.x - tx, dy = (g.y - ty) * 1.35f;
    if (dx * dx + dy * dy < 1.4f)
    {
        const float d = std::sqrt(dx * dx + dy * dy) + 0.35f * (fbm(g.x * 2.2f, g.y * 2.2f, g.seed + 113u, 2) - 0.5f);
        const float r = 0.34f + 0.16f * unit(mix32(g.seed + 3u));
        o.lake = d < r ? 1.0f : 0.0f;
        o.rim = step3(r + 0.16f, r + 0.03f, d);
        o.open = std::max(o.open, o.rim);
    }
    return o;
}
inline constexpr rgb k_glade_ink[k_looks] = { ink(0x6f7d3c), ink(0x86843a), ink(0x5c7a3a), ink(0x8a8a50) };
/// From far out no tree is drawn, and the floor takes the canopy's colour.
inline float far_out(float w) { return step3(0.03f, 0.08f, w); }
inline rgb paint_oldwood(const group& g, float w)
{
    const glade o = glade_at(g);
    if (o.lake > 0.5f)
        return { 26, 44, 46, 1.0f };
    static constexpr rgb canopy[k_looks] = { { 33, 46, 23 }, { 52, 57, 27 }, { 40, 56, 27 }, { 32, 44, 30 } };
    rgb c = lerp3(lerp3({ 26, 31, 15 }, canopy[g.look], far_out(w)), k_glade_ink[g.look], o.open);
    return scale(c, 0.84f + 0.32f * noise(g.x * 22.0f, g.y * 22.0f, g.seed + 115u));
}
inline rgb paint_jungle(const group& g, float w)
{
    const float v = fbm(g.x * 1.2f, g.y * 1.2f, g.seed + 121u, 3);
    static constexpr rgb canopy[k_looks] = { { 28, 52, 20 }, { 54, 66, 24 }, { 20, 46, 30 }, { 38, 64, 12 } };
    return scale(lerp3(lerp3({ 16, 26, 11 }, { 30, 42, 18 }, v), canopy[g.look], far_out(w)), 0.85f + 0.3f * noise(g.x * 20.0f, g.y * 20.0f, g.seed + 123u));
}

/// Marsh. @c f over @c line is open water.
struct marsh_look { float line; rgb a, b, water; };
inline constexpr marsh_look k_marsh_look[k_looks] = {
    { 0.59f, ink(0x9a8a4a), ink(0xb7a25c), { 26, 44, 48 } }, { 0.63f, ink(0x5a7036), ink(0x7c8a42), { 24, 38, 33 } },
    { 0.61f, ink(0x9a6038), ink(0xb47850), { 30, 44, 40 } }, { 0.58f, ink(0x74866a), ink(0x9aa684), { 22, 46, 52 } } };
inline float marsh_at(const group& g) { return fbm(g.x * 1.15f, g.y * 1.15f, g.seed + 131u, 4); }
inline rgb paint_pools(const group& g, float w)
{
    const marsh_look& L = k_marsh_look[g.look];
    const float f = marsh_at(g);
    if (f > L.line)
    {
        // Lily pads by the edge.
        rgb w = L.water;
        w.water = 1.0f;
        const int ix = ifl(g.x / 0.075f), iy = ifl(g.y / 0.075f);
        const std::uint32_t h = cell_hash(ix, iy, g.seed + 133u);
        if (f < L.line + 0.06f && (h & 255u) < 110u)
        {
            const float dx = g.x - (ix + 0.5f) * 0.075f, dy = g.y - (iy + 0.5f) * 0.075f, r = 0.015f + 0.016f * unit(mix32(h + 1u));
            if (dx * dx + dy * dy < r * r)
                return (h & 0x700u) == 0u ? ink(0xd6b8c4, 0.8f) : ink(0x6b8a42);
        }
        return w;
    }
    const float reed = noise(g.x * 40.0f, g.y * 24.0f, g.seed + 135u);
    rgb c = lerp3(L.a, L.b, noise(g.x * 4.0f, g.y * 4.0f, g.seed + 137u));
    c = lerp3(c, ink(0x47592c), step3(0.40f, 0.28f, f));
    c = lerp3(c, { 34, 36, 22 }, 0.7f * step3(L.line - 0.022f, L.line, f)); // wet mud at the water
    c = scale(c, 0.68f + 0.56f * reed);
    return dots(c, g, w, 0.045f, 0.45f, 0.008f, 0.015f, ink(0x3f5226), 0.7f, 139u); // reed clumps
}

/// Dunes: crescents, all facing the group's wind. The height of the dune at a point.
struct dune_look { float cell, tall; rgb low, high, floor; };
inline constexpr dune_look k_dune_look[k_looks] = {
    { 1.20f, 0.36f, ink(0xb08d5c), ink(0xe0c084), ink(0x97795a) }, { 0.78f, 0.34f, ink(0xa86f48), ink(0xcf9a63), ink(0x86583f) },
    { 0.95f, 0.30f, ink(0xc0a67c), ink(0xe8d8b0), ink(0xa08c68) }, { 1.45f, 0.36f, ink(0xb07c50), ink(0xdba968), ink(0x8f6a48) } };
inline float dune_at(const group& g)
{
    const dune_look& L = k_dune_look[g.look];
    const float qx = g.u(), qy = g.v();
    const int nx = ifl(qx / L.cell), ny = ifl(qy / L.cell);
    float top = 0.0f;
    for (int j = ny - 1; j <= ny + 1; ++j)
        for (int i = nx - 1; i <= nx + 1; ++i)
        {
            const std::uint32_t h = cell_hash(i, j, g.seed + 141u);
            const float sz = L.cell * (0.42f + 0.35f * unit(h));
            const float dx = (qx - (i + 0.5f + 0.6f * (unit(mix32(h + 1u)) - 0.5f)) * L.cell) / sz;
            const float dy = (qy - (j + 0.5f + 0.6f * (unit(mix32(h + 2u)) - 0.5f)) * L.cell) / sz;
            const float r2 = 0.5625f * dx * dx + 0.9025f * dy * dy;
            if (r2 >= 1.5625f)
                continue;
            const float y = dx - 0.85f * dy * dy;
            const float lee = y < 0.0f ? step3(-1.5f, 0.0f, y) : step3(0.42f, 0.0f, y);
            top = std::max(top, step3(1.25f, 0.2f, std::sqrt(r2)) * lee * sz * L.tall);
        }
    return top;
}
inline rgb paint_dunes(const group& g, float w)
{
    const dune_look& L = k_dune_look[g.look];
    const float h = dune_at(g);
    rgb c = lerp3(L.low, L.high, step3(0.0f, 0.5f * L.cell * L.tall, h));
    c = lerp3(c, scale(L.floor, 0.85f + 0.3f * noise(g.x * 16.0f, g.y * 16.0f, g.seed + 143u)), 0.7f * step3(0.02f, 0.0f, h));
    c = scale(c, 0.94f + 0.12f * fbm(g.x * 2.0f, g.y * 2.0f, g.seed + 145u, 2));
    // Close up: wind ripples across the group's wind, wavering, and fading out near a pixel.
    constexpr float wave = 0.040f;
    const float fade = step3(0.6f, 0.3f, w / wave);
    if (fade > 0.0f)
    {
        const float ph = g.u() / wave + 2.2f * noise(g.u() * 9.0f, g.v() * 4.0f, g.seed + 147u);
        // A ripple's long windward face lit, its short lee face shaded.
        const float fr = ph - ifl(ph);
        const float face = fr < 0.75f ? fr / 0.75f : (1.0f - fr) / 0.25f;
        c = scale(c, 1.0f + fade * 0.34f * (face - 0.55f) * (0.6f + 0.4f * step3(0.0f, 0.02f, h)));
    }
    return scale(c, 1.0f + 0.10f * grain(g, w, 70.0f, 70.0f, 149u));
}

/// Salt: 0 at the lake's middle, 1 far out.
inline float salt_at(const group& g)
{
    const float r = 0.75f + 0.85f * std::sqrt(g.size);
    return std::sqrt(g.x * g.x + 1.5f * g.y * g.y) / r + 0.42f * (fbm(g.x * 0.9f, g.y * 0.9f, g.seed + 151u, 4) - 0.5f);
}
inline constexpr rgb k_brine[k_looks] = { { 52, 94, 96, 1 }, { 94, 108, 92, 1 }, { 118, 78, 80, 1 }, { 64, 100, 84, 1 } };
inline rgb paint_salt(const group& g, float w)
{
    const float x = salt_at(g);
    if (x < 0.20f)
        return lerp3(scale(k_brine[g.look], 0.72f), k_brine[g.look], step3(0.02f, 0.20f, x));
    const float r = x * 15.0f, fr = r - ifl(r), v = rnd(ifl(r), 3, g.seed);
    rgb c = lerp3(ink(0xa8977a), ink(0xe9e5da, 0.78f), step3(0.95f, 0.25f, x));
    c = scale(c, 0.82f + 0.22f * v);
    return lerp3(c, ink(0xf4f1ea, 0.82f), 0.55f * step3(0.70f, 0.9f, fr) * step3(1.1f, 0.8f, x) * step3(0.06f, 0.02f, w));
}

/// Volcanic: a cone, a crater in it, and a flow down one side. Distances from the cone's middle.
struct volcano { float cone = 0, vent = 0, flow = 0, hot = 0, rough = 0, q = 0, size = 1; };
inline constexpr float k_cone_tall[k_looks] = { 0.95f, 0.55f, 0.75f, 0.50f };
inline volcano volcano_at(const group& g)
{
    volcano o;
    const float vx = g.x, vy = g.y, R = std::min(1.7f, 0.50f + 0.48f * std::sqrt(g.size));
    const float d = std::sqrt(vx * vx + vy * vy) + 0.16f * (fbm(g.x * 1.6f, g.y * 1.6f, g.seed + 161u, 3) - 0.5f);
    const float t = std::max(0.0f, 1.0f - d / R);
    o.cone = t * std::sqrt(t);
    o.vent = step3(0.19f * R, 0.10f * R, d);
    const float qx = g.ca * vx + g.sa * vy, qy = g.ca * vy - g.sa * vx;
    if (qx > 0.0f && qx < 2.1f * R)
    {
        const float off = std::fabs(qy + 0.22f * std::sin(qx * 2.6f + 6.0f * unit(g.seed)) * qx) - 0.08f * qx;
        o.flow = step3(0.20f * R, 0.11f * R, off) * step3(2.1f * R, 1.4f * R, qx);
        o.hot = g.look == 0 || g.look == 2 ? o.flow * step3(0.07f, 0.01f, off + 0.08f * qx)
                * step3(0.35f, 0.6f, noise(g.x * 5.0f, g.y * 5.0f, g.seed + 163u)) * step3(1.5f * R, 0.3f, qx) : 0.0f;
    }
    if (g.look == 0)
        o.hot = std::max(o.hot, step3(0.085f * R, 0.03f * R, d));
    o.size = R;
    o.rough = ridge(g.x * 3.2f, g.y * 3.2f, g.seed + 165u, 3);
    o.q = fbm(g.x * 2.6f, g.y * 2.6f, g.seed + 167u, 4);
    return o;
}
inline constexpr pair_look k_lava_look[k_looks] = { // ground, ground, cone, shrub
    { { 36, 32, 30 }, { 56, 47, 41 }, { 84, 48, 36 }, {} }, { { 46, 42, 30 }, { 66, 60, 40 }, { 76, 52, 40 }, ink(0x55662f) },
    { { 46, 30, 30 }, { 78, 47, 42 }, { 92, 40, 34 }, {} }, { { 36, 48, 30 }, { 50, 72, 40 }, { 48, 46, 36 }, ink(0x4a6234) } };
inline rgb paint_cone(const group& g)
{
    const pair_look& L = k_lava_look[g.look];
    const volcano v = volcano_at(g);
    rgb c = scale(lerp3(L.a, L.b, v.q), 0.82f + 0.36f * noise(g.x * 18.0f, g.y * 18.0f, g.seed + 169u));
    c = lerp3(c, scale(L.c, 0.75f + 0.5f * v.q), 0.75f * step3(0.12f, 0.6f, v.cone));
    c = lerp3(c, scale({ 22, 20, 21 }, 0.7f + 1.1f * v.rough), 0.9f * v.flow);
    return lerp3(c, { 252, 118, 34 }, v.hot * step3(0.35f, 0.9f, g.ease));
}

/// Ash: ribs and gullies, 0 in a gully.
inline float ash_at(const group& g) { return ridge(g.u() * 0.60f, g.v() * 1.35f, g.seed + 171u, 4); }
inline constexpr pair_look k_ash_look[k_looks] = {
    { { 36, 35, 36 }, { 98, 94, 90 }, { 22, 21, 22 }, {} }, { { 50, 32, 27 }, { 114, 82, 68 }, { 32, 21, 18 }, {} },
    { { 50, 50, 54 }, { 112, 112, 114 }, { 30, 30, 34 }, {} }, { { 40, 36, 28 }, { 92, 84, 66 }, { 25, 22, 17 }, {} } };
inline rgb paint_ash(const group& g)
{
    const pair_look& L = k_ash_look[g.look];
    const float q = ash_at(g);
    rgb c = lerp3(L.a, L.b, step3(0.10f, 0.65f, q));
    c = scale(c, 0.9f + 0.18f * noise(g.x * 24.0f, g.y * 24.0f, g.seed + 173u));
    return lerp3(c, L.c, 0.7f * step3(0.12f, 0.03f, q));
}

/// Metallic: how thick the nodules lie.
inline float nodules_at(const group& g) { return step3(0.42f, 0.62f, fbm(g.x * 0.8f, g.y * 0.8f, g.seed + 181u, 3)); }
inline constexpr pair_look k_metal_look[k_looks] = { // ground, ground, nodule, nodule
    { ink(0x55483f), ink(0x77604e), ink(0x8f6344), ink(0x8a8c94) }, { ink(0x444a52), ink(0x62686e), ink(0x9598a0), ink(0x5c6068) },
    { ink(0x5c4434), ink(0x80583c), ink(0x96603c), ink(0x7a4e38) }, { ink(0x4c4c44), ink(0x6c6a58), ink(0xa09a70), ink(0x6e7078) } };
inline rgb paint_nodules(const group& g)
{
    const pair_look& L = k_metal_look[g.look];
    const rgb c = scale(lerp3(L.a, L.b, fbm(g.x * 1.6f, g.y * 1.6f, g.seed + 183u, 3)), 0.84f + 0.3f * noise(g.x * 24.0f, g.y * 24.0f, g.seed + 185u));
    return lerp3(c, scale(L.c, 0.6f), 0.35f * nodules_at(g));
}

/// Regolith: craters in four sizes. Their height, and what their slopes take of the light.
struct pits { float h = 0, light = 0; };
inline constexpr float k_pit_share[k_looks] = { 0.55f, 0.30f, 0.42f, 0.65f };
inline pits pits_at(const group& g, int sizes)
{
    pits o;
    float cell = 1.7f;
    for (int l = 0; l < sizes; ++l, cell *= 0.5f)
    {
        const int nx = ifl(g.x / cell), ny = ifl(g.y / cell);
        for (int j = ny - 1; j <= ny + 1; ++j)
            for (int i = nx - 1; i <= nx + 1; ++i)
            {
                const std::uint32_t h = cell_hash(i, j, g.seed + 191u + static_cast<std::uint32_t>(l));
                if (unit(h) > k_pit_share[g.look])
                    continue;
                const float R = cell * (0.16f + 0.20f * unit(mix32(h + 1u)));
                const float dx = g.x - (i + 0.5f + 0.6f * (unit(mix32(h + 2u)) - 0.5f)) * cell;
                const float dy = g.y - (j + 0.5f + 0.6f * (unit(mix32(h + 3u)) - 0.5f)) * cell;
                const float d = std::sqrt(dx * dx + dy * dy), x = d / R;
                if (x > 2.0f)
                    continue;
                const float out = x < 1.0f ? 0.0f : 0.3f * std::exp(-(x - 1.0f) * 4.0f);
                o.h += R * 0.36f * (x < 1.0f ? x * x * 1.3f - 1.0f : out);
                const float slope = x < 1.0f ? 2.6f * x : -4.0f * out; // along the way out
                if (d > 1e-5f)
                    o.light += (l == 0 ? 0.10f : l == 1 ? 0.16f : 0.24f) * slope * (dx * 0.5547f + dy * 0.83205f) / d;
            }
    }
    return o;
}
inline constexpr pair_look k_moon_look[k_looks] = {
    { ink(0x6a696c), ink(0x8b898a), {}, {} }, { ink(0x72685a), ink(0x968878), {}, {} },
    { ink(0x5a5c62), ink(0x787a80), {}, {} }, { ink(0x7c7a78), ink(0x9c9a96), {}, {} } };
inline rgb paint_craters(const group& g)
{
    const pair_look& L = k_moon_look[g.look];
    const rgb c = lerp3(L.a, L.b, fbm(g.x * 1.1f, g.y * 1.1f, g.seed + 195u, 4));
    return scale(c, std::clamp(0.94f + pits_at(g, 4).light, 0.5f, 1.5f) * (0.94f + 0.12f * noise(g.x * 26.0f, g.y * 26.0f, g.seed + 197u)));
}

/// Snow: bare rock on its ridges, firs in its hollows.
struct snow { float rock = 0, crest = 0, wood = 0; };
inline constexpr float k_snow_scale[k_looks] = { 0.62f, 0.95f, 0.78f, 0.50f };
inline constexpr float k_snow_wood[k_looks]  = { 0.22f, 0.62f, 0.06f, 0.40f };
inline snow snow_at(const group& g)
{
    snow o;
    o.crest = ridge(g.x * k_snow_scale[g.look], g.y * k_snow_scale[g.look], g.seed + 201u, 4);
    o.rock = step3(0.58f, 0.68f, o.crest + 0.22f * (fbm(g.x * 4.6f, g.y * 4.6f, g.seed + 203u, 2) - 0.5f));
    o.wood = k_snow_wood[g.look] * step3(0.48f, 0.58f, fbm(g.x * 0.9f, g.y * 0.9f, g.seed + 205u, 3)) * (1.0f - o.rock);
    return o;
}
inline rgb paint_snow(const group& g)
{
    const snow s = snow_at(g);
    rgb c = lerp3({ 160, 168, 178 }, { 204, 207, 209 }, fbm(g.x * 1.6f, g.y * 1.6f, g.seed + 207u, 3));
    return lerp3(c, lerp3({ 50, 48, 48 }, { 84, 81, 77 }, noise(g.x * 11.0f, g.y * 11.0f, g.seed + 209u)), s.rock);
}

/// Ice: 1 in a melt pool or its stream; @c blue the wet ice round it.
struct melt { float pool = 0, blue = 0, depth = 0; };
inline melt melt_at(const group& g)
{
    const float n = fbm(g.x * 0.8f, g.y * 0.8f, g.seed + 211u, 4);
    const float st = std::fabs(fbm(g.u() * 0.55f, g.v() * 1.25f, g.seed + 213u, 3) - 0.5f);
    const float line = g.look == 2 ? 0.36f : g.look == 1 ? 0.43f : 0.40f;
    melt o;
    o.pool = n < line || st < 0.010f ? 1.0f : 0.0f;
    o.blue = std::max(step3(line + 0.05f, line, n), step3(0.035f, 0.012f, st));
    o.depth = step3(line, line - 0.09f, n);
    return o;
}
inline rgb paint_ice(const group& g)
{
    const melt m = melt_at(g);
    if (m.pool > 0.5f)
        return lerp3({ 44, 112, 134, 1.0f }, { 20, 74, 102, 1.0f }, m.depth);
    rgb c = lerp3({ 172, 184, 190 }, { 206, 210, 211 }, fbm(g.x * 2.2f, g.y * 2.2f, g.seed + 215u, 3));
    c = lerp3(c, { 132, 170, 182 }, 0.75f * m.blue);
    return lerp3(c, { 118, 119, 120 }, 0.35f * step3(0.58f, 0.68f, fbm(g.x * 1.4f, g.y * 1.4f, g.seed + 217u, 3)));
}

// ---- What stands on a set -----------------------------------------------------------

/// What may stand at one place: the share of places that hold one, and what it is.
struct growth
{
    float share = 0.0f;
    float conifer = 0.0f;          ///< The share of them that are conifers.
    bool  stone = false;           ///< A rock, not a tree.
    float h = 0.05f, dh = 0.0f;    ///< Height: the least, and what the tallest adds.
    float wide = 0.5f, dwide = 0.1f; ///< Radius over height.
    rgb   a, b;                    ///< Its colours run between these...
    rgb   odd; float odd_share = 0.0f; ///< ...but a few take this one.
};

/// @p dens the tile's cover density, 0..1.
inline growth growth_at(std::uint8_t k, const group& g, float dens)
{
    growth o;
    switch (k)
    {
    case k_fields:
    {
        const field f = field_at(g);
        o.a = { 38, 50, 25 }; o.b = { 58, 74, 36 };
        if (f.wood > 0.5f || g.waste)
        { o.share = 0.80f; o.h = 0.085f; o.dh = 0.060f; o.wide = 0.46f; o.dwide = 0.16f; o.conifer = 0.25f; }
        else
        {
            const float thick = g.march ? 1.9f * k_hedge : k_hedge;
            o.share = f.edge < 0.8f * thick ? 0.85f : f.edge < 1.3f * thick ? 0.25f : 0.0f;
            o.h = g.march ? 0.050f : 0.034f; o.dh = g.march ? 0.045f : 0.026f; o.wide = g.march ? 0.62f : 0.80f;
        }
        return o;
    }
    case k_savanna:
        o.share = 0.012f + 0.16f * step3(0.50f, 0.72f, fbm(g.x * 0.7f, g.y * 0.7f, g.seed + 33u, 3));
        o.a = { 46, 58, 28 }; o.b = { 72, 84, 38 };
        o.h = 0.085f; o.dh = 0.040f; o.wide = 0.85f; o.dwide = 0.15f;
        return o;
    case k_crags:
    {
        const crag_look& L = k_crags_look[g.look];
        const float tor = crags_at(g);
        o.stone = true;
        o.share = 0.40f * tor;
        o.h = 0.28f * L.tall; o.dh = 0.72f * L.tall * tor;
        o.wide = 0.9f * L.wide / L.tall; o.dwide = 0.7f * L.wide / L.tall;
        o.a = L.rock_a; o.b = L.rock_b;
        return o;
    }
    case k_gullies:
    {
        const float q = gully_at(g);
        o.share = (0.05f + 0.62f * step3(0.30f, 0.12f, q) * step3(0.03f, 0.07f, q)) * (0.6f + 0.6f * dens);
        o.b = k_gully_look[g.look].d; o.a = scale(o.b, 0.62f);
        o.h = 0.036f; o.dh = 0.040f; o.wide = 0.62f; o.dwide = 0.2f;
        return o;
    }
    case k_oldwood:
    {
        static constexpr float pines[k_looks] = { 0.62f, 0.10f, 0.35f, 0.82f };
        static constexpr pair_look leaf[k_looks] = { { { 26, 40, 20 }, { 52, 72, 34 }, {}, {} }, { { 46, 58, 26 }, { 84, 84, 38 }, {}, {} },
                                                     { { 32, 52, 24 }, { 60, 82, 40 }, {}, {} }, { { 28, 42, 30 }, { 48, 64, 42 }, {}, {} } };
        const glade c = glade_at(g);
        o.share = c.lake > 0.5f ? 0.0f : (0.55f + 0.45f * dens) * (1.0f - 0.97f * c.open);
        o.conifer = pines[g.look];
        o.a = leaf[g.look].a; o.b = leaf[g.look].b;
        o.h = 0.085f; o.dh = 0.065f; o.wide = 0.46f; o.dwide = 0.18f;
        return o;
    }
    case k_jungle:
    {
        static constexpr pair_look leaf[k_looks] = { { { 20, 42, 16 }, { 46, 78, 28 }, {}, {} }, { { 34, 46, 16 }, { 78, 92, 34 }, {}, {} },
                                                     { { 18, 38, 22 }, { 38, 70, 36 }, {}, {} }, { { 30, 50, 16 }, { 58, 82, 24 }, {}, {} } };
        o.share = 0.97f;
        o.a = leaf[g.look].a; o.b = leaf[g.look].b;
        o.odd = g.look & 1 ? rgb{ 122, 98, 38 } : rgb{ 120, 52, 38 }; o.odd_share = 0.022f;
        o.h = 0.085f; o.dh = 0.115f; o.wide = 0.50f; o.dwide = 0.20f;
        return o;
    }
    case k_pools:
    {
        const marsh_look& L = k_marsh_look[g.look];
        const float f = marsh_at(g);
        if (f > L.line - 0.004f)
            return o;
        o.share = 0.60f * step3(L.line - 0.10f, L.line - 0.02f, f) + 0.02f;
        o.a = scale(L.a, 0.75f); o.b = L.b;
        o.h = 0.026f; o.dh = 0.030f; o.wide = 0.55f; o.dwide = 0.25f;
        return o;
    }
    case k_cone:
        if (g.look == 1 || g.look == 3)
        {
            const volcano v = volcano_at(g);
            o.share = 0.30f * step3(0.12f, 0.02f, v.cone) * (1.0f - v.flow);
            o.b = k_lava_look[g.look].d; o.a = scale(o.b, 0.6f);
            o.h = 0.045f; o.dh = 0.045f; o.wide = 0.6f; o.dwide = 0.2f;
        }
        return o;
    case k_nodules:
        o.stone = true;
        o.share = 0.10f + 0.34f * nodules_at(g);
        o.a = k_metal_look[g.look].c; o.b = scale(o.a, 1.25f);
        o.odd = k_metal_look[g.look].d; o.odd_share = 0.45f;
        o.h = 0.030f; o.dh = 0.095f; o.wide = 0.75f; o.dwide = 0.25f;
        return o;
    case k_snow:
        o.share = snow_at(g).wood;
        o.conifer = 1.0f;
        o.a = { 58, 70, 68 }; o.b = { 120, 132, 136 };
        o.h = 0.080f; o.dh = 0.070f; o.wide = 0.32f; o.dwide = 0.10f;
        return o;
    default:
        return o;
    }
}

/// The colour a set paints at a point, before the bake's relief shading and its grade.
inline rgb paint(std::uint8_t k, const spot& s, float w)
{
    const auto one = [&](const group& g) {
        switch (k)
        {
        case k_fields:  return paint_fields(g, w);
        case k_savanna: return paint_savanna(g, w);
        case k_crags:   return paint_crags(g, w);
        case k_mesas:   return paint_mesas(g, w);
        case k_gullies: return paint_gullies(g, w);
        case k_oldwood: return paint_oldwood(g, w);
        case k_jungle:  return paint_jungle(g, w);
        case k_pools:   return paint_pools(g, w);
        case k_dunes:   return paint_dunes(g, w);
        case k_salt:    return paint_salt(g, w);
        case k_cone:    return paint_cone(g);
        case k_ash:     return paint_ash(g);
        case k_nodules: return paint_nodules(g);
        case k_craters: return paint_craters(g);
        case k_snow:    return paint_snow(g);
        default:        return paint_ice(g);
        }
    };
    const rgb a = one(s.a);
    return s.t > 0.0f ? lerp3(a, one(s.b), s.t) : a;
}

/// What a set raises the ground by at a point, canonical units.
inline float rise(std::uint8_t k, const spot& s)
{
    const auto swell = [](const group& g, float tall) { return tall * (fbm(g.x * 0.45f, g.y * 0.45f, g.seed + 81u, 2) - 0.5f); };
    const auto one = [&](const group& g) {
        switch (k)
        {
        case k_mesas:   return mesa_at(g).rise;
        case k_crags:   return 0.09f * crags_at(g);
        case k_fields:
        case k_savanna: return swell(g, 0.16f);
        case k_gullies: return swell(g, 0.16f) - 0.17f * step3(0.26f, 0.0f, gully_at(g));
        case k_oldwood: return swell(g, 0.20f) * (1.0f - glade_at(g).rim);
        case k_jungle:  return swell(g, 0.28f);
        case k_pools:   return -0.035f * step3(k_marsh_look[g.look].line - 0.03f, k_marsh_look[g.look].line + 0.01f, marsh_at(g));
        case k_dunes:   return dune_at(g);
        case k_salt:
        {
            const float x = std::max(0.20f, salt_at(g));
            return -0.20f * step3(0.95f, 0.20f, x);
        }
        case k_cone:
        {
            const volcano v = volcano_at(g);
            return v.size * (0.80f * k_cone_tall[g.look] * v.cone - 0.17f * v.vent) + 0.05f * v.flow * (0.6f + 0.8f * v.rough) + 0.05f * v.q;
        }
        case k_ash:     return 0.34f * ash_at(g);
        case k_nodules: return swell(g, 0.18f);
        case k_craters: return pits_at(g, 2).h + swell(g, 0.12f);
        case k_snow:    return 0.36f * snow_at(g).crest;
        case k_ice:     return swell(g, 0.16f) - 0.04f * melt_at(g).blue;
        default:        return 0.0f;
        }
    };
    // Steep ground gives way to the roads and rivers that cross it; a mesa's cliffs do so themselves.
    const float give = k == k_dunes || k == k_ash || k == k_snow ? mixf(0.35f, 1.0f, s.a.ease) : k == k_cone ? mixf(0.15f, 1.0f, s.a.ease) : 1.0f;
    const float a = one(s.a) * give;
    return s.t > 0.0f ? mixf(a, one(s.b) * give, s.t) : a;
}

constexpr float k_rise_max = 1.05f; ///< No set raises its ground higher than this,
constexpr float k_rise_min = -0.40f; ///< nor sinks it lower than this.

} // namespace ui::ground::sets
