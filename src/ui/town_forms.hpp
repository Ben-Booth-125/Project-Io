#pragma once

// ---------------------------------------------------------------------------
// Town and building forms for the 3D ground (RENDERING.md § Installations, the
// looks by ground). A plan is one tile's whole layout: the paint it lays on the
// ground, the solids that stand on it, the trees it plants and the pits it digs.
// The layouts are the ruled mocks of tools/art/town_mocks, ported shape for shape.
//
// Coordinates are TILE-RELATIVE canonical units (hex circumradius 1, x east,
// y south); a plan is a pure function of the ground, the size and a seed, so the
// ground pass and the mesh, which each ask for it, always agree.
// Included by structure_stamps.cpp alone.
// ---------------------------------------------------------------------------

#include "structure_stamps.hpp"
#include "tile_sets.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

namespace ui::ground::tile_assets { struct image; }

namespace ui::ground::towns {

using col = std::uint32_t; // 0xRRGGBB
using sets::rgb;
using solid = structure_solid;

struct vec { float x = 0, y = 0; };
using path = std::vector<vec>;

/// Paint laid on the ground, in the order it is laid.
struct paint
{
    enum kind_t : std::uint8_t { quad, blob, line, image };
    kind_t kind = quad;
    float x = 0, y = 0;    ///< Centre; a line's first end.
    float hw = 0, hd = 0;  ///< Half extents; a blob's radii; a line's half-width in hw.
    float x2 = 0, y2 = 0;  ///< A line's far end.
    float rot = 0;         ///< A quad's turn.
    float feather = 0;     ///< A blob's soft edge.
    float rough = 0, phase = 0; ///< How far a blob's edge wanders, and where its lobes lie.
    float alpha = 1;
    float tint = 0;        ///< A works' paint: how far it takes the tile set's ground (0 covers it, 1 a yard).
    rgb   c;
    const tile_assets::image* img = nullptr; ///< An image: laid over the square of half-side hw, turned by rot (tile_assets.hpp).
    bool  flip = false;    ///< An image: mirrored across its east-west line before the turn.
    bool  hexclip = false; ///< An image: kept to the tile's hex, feathered just past its edge.
};

struct pit { float x = 0, y = 0, r = 0, sx = 1, sy = 1, deep = 0, phase = 0; int steps = 1; };

struct plan
{
    std::vector<paint> ground;
    std::vector<solid> solids; ///< Trees among them (structure_solid::tree).
    std::vector<pit>   pits;
    float clear = 0.5f;        ///< Inside this radius the country stands no tree of its own.
    bool  tint = false;        ///< A works' ground: its paint tints the tile set's ground, keeping its grain (BL-1955).
};

/// What a tile's country lends its town.
struct country
{
    std::uint8_t set = sets::k_none;
    std::vector<path> roads;  ///< The real roads crossing the tile, tile-relative.
    std::vector<path> rivers; ///< Its rivers' courses: nothing stands in one.
    std::uint8_t      sea = 0; ///< Sides with open water beyond (hex_neighbors order): the town stops short.
};

constexpr float k_pi = 3.14159265f, k_tau = 6.2831853f, k_quarter = 1.5707963f;

inline rgb hex(col c) { return { static_cast<float>(c >> 16 & 255u), static_cast<float>(c >> 8 & 255u), static_cast<float>(c & 255u) }; }
inline rgb tint(rgb c, float k) { return sets::scale(c, k); }
inline rgb tint(col c, float k) { return sets::scale(hex(c), k); }

inline path ring(float x, float y, float r, int n, float off = 0.0f, bool closed = true)
{
    path o;
    for (int i = 0; i < n + (closed ? 1 : 0); ++i)
        o.push_back({ x + std::cos(off + i * k_tau / n) * r, y + std::sin(off + i * k_tau / n) * r });
    return o;
}

/// A turned frame about a point.
struct frame
{
    float x, y, c, s;
    frame(float x_, float y_, float r) : x(x_), y(y_), c(std::cos(r)), s(std::sin(r)) {}
    vec operator()(float u, float v) const { return { x + u * c - v * s, y + u * s + v * c }; }
};

struct look_colours { std::vector<col> roof, wall; };

struct opts
{
    float rot = 0, z0 = 0;
    rgb   roof = { 108, 102, 96 }, wall = { 154, 146, 132 };
    float st = 0, rim = 0, eave = 0.008f;
};

enum tree_kind : std::uint8_t { t_round, t_fir, t_snowfir, t_palm, t_acacia, t_olive, t_fruit };

struct kit
{
    plan&          p;
    const country& land;
    std::uint32_t  s;
    std::vector<std::array<float, 3>> taken;

    kit(plan& plan_, const country& land_, std::uint32_t seed) : p(plan_), land(land_), s(seed)
    {
        for (const path& q : land.roads)
            keep_off(q, 0.020f);
        for (const path& q : land.rivers)
            keep_off(q, 0.11f);
    }
    /// The heading of hex side @p k: 0 east, then counter-clockwise seen from above.
    static float heading(int k) { return -k * k_pi / 3.0f; }

    float R()
    {
        s += 0x6D2B79F5u;
        std::uint32_t t = (s ^ (s >> 15)) * (1u | s);
        t = (t + ((t ^ (t >> 7)) * (61u | t))) ^ t;
        return static_cast<float>((t ^ (t >> 14)) >> 8) / 16777216.0f;
    }
    float rr(float a, float b) { return a + (b - a) * R(); }
    template <typename T> const T& pick(const std::vector<T>& a) { return a[std::min(a.size() - 1, static_cast<std::size_t>(R() * a.size()))]; }
    col pick(std::initializer_list<col> a) { return a.begin()[std::min(a.size() - 1, static_cast<std::size_t>(R() * a.size()))]; }

    // ---- Ground
    static path smooth(const path& q, int n = 8)
    {
        path o;
        const int m = static_cast<int>(q.size());
        for (int i = 0; i + 1 < m; ++i)
        {
            const vec a = q[std::max(0, i - 1)], b = q[i], c = q[i + 1], d = q[std::min(m - 1, i + 2)];
            for (int k = 0; k < n; ++k)
            {
                const float t = static_cast<float>(k) / n;
                const auto f = [&](float A, float B, float C, float D) {
                    return 0.5f * (2 * B + (C - A) * t + (2 * A - 5 * B + 4 * C - D) * t * t + (3 * B - A - 3 * C + D) * t * t * t);
                };
                o.push_back({ f(a.x, b.x, c.x, d.x), f(a.y, b.y, c.y, d.y) });
            }
        }
        if (m > 0)
            o.push_back(q.back());
        return o;
    }
    void keep_off(const path& q, float half)
    {
        for (std::size_t i = 0; i + 1 < q.size(); ++i)
        {
            const float l = std::hypot(q[i + 1].x - q[i].x, q[i + 1].y - q[i].y);
            const int   n = static_cast<int>(std::ceil(l / 0.05f));
            for (int k = 0; k <= n && n > 0; ++k)
                taken.push_back({ q[i].x + (q[i + 1].x - q[i].x) * k / n, q[i].y + (q[i + 1].y - q[i].y) * k / n, half });
        }
    }
    void line(vec a, vec b, float w, rgb c, float alpha)
    {
        paint q; q.kind = paint::line; q.x = a.x; q.y = a.y; q.x2 = b.x; q.y2 = b.y; q.hw = w * 0.5f; q.c = c; q.alpha = alpha;
        p.ground.push_back(q);
    }
    /// A lane of the town's own. Returns its line, for houses to stand along.
    path road(const path& pts, float w, col c, bool straight = false, bool marked = false)
    {
        const path q = straight ? pts : smooth(pts);
        for (std::size_t i = 0; i + 1 < q.size(); ++i)
            line(q[i], q[i + 1], w * 1.35f, sets::lerp3(hex(c), hex(0x4a4238), 0.45f), 0.55f);
        for (std::size_t i = 0; i + 1 < q.size(); ++i)
            line(q[i], q[i + 1], w, hex(c), 0.95f);
        if (marked)
            for (std::size_t i = 0; i + 1 < q.size(); ++i)
                for (float t = 0.0f; t < 1.0f; t += 0.08f)
                    line({ q[i].x + (q[i + 1].x - q[i].x) * t, q[i].y + (q[i + 1].y - q[i].y) * t },
                         { q[i].x + (q[i + 1].x - q[i].x) * (t + 0.03f), q[i].y + (q[i + 1].y - q[i].y) * (t + 0.03f) }, w * 0.08f, hex(0xd8d2c0), 0.55f);
        keep_off(q, w * 0.5f);
        return q;
    }
    /// The streets a town stands on: the real roads, and from @p arms (lines out from the
    /// middle) those toward a side no real road takes.
    std::vector<path> mains(const std::vector<path>& arms, float w, col c, float reach, bool straight = false, bool marked = false)
    {
        std::vector<path> o = land.roads;
        for (const path& a : arms)
        {
            const float at = std::atan2(a.back().y, a.back().x);
            bool own = true;
            for (const path& q : land.roads)
                for (const vec& v : q)
                    if (std::hypot(v.x, v.y) > 0.35f && std::fabs(std::remainder(std::atan2(v.y, v.x) - at, k_tau)) < 0.75f)
                        own = false;
            for (int k = 0; k < 6; ++k)
                if ((land.sea >> k & 1) && std::fabs(std::remainder(heading(k) - at, k_tau)) < 0.55f)
                    own = false;
            if (!own)
                continue;
            path q = straight ? a : smooth(a);
            path in;
            for (std::size_t i = 0; i < q.size(); ++i)
            {
                const float d = std::hypot(q[i].x, q[i].y);
                if (d <= reach)
                { in.push_back(q[i]); continue; }
                if (i > 0) // ends where the town does
                {
                    const float b = std::hypot(q[i - 1].x, q[i - 1].y), t = std::clamp((reach - b) / std::max(1e-4f, d - b), 0.0f, 1.0f);
                    in.push_back({ q[i - 1].x + (q[i].x - q[i - 1].x) * t, q[i - 1].y + (q[i].y - q[i - 1].y) * t });
                }
                break;
            }
            if (in.size() > 1)
                o.push_back(road(in, w, c, true, marked));
        }
        return o;
    }
    void blob(float x, float y, float r, col c, float alpha = 0.9f, float rough = 0.14f, float edge = 0.04f, float sx = 1.0f, float sy = 1.0f)
    {
        paint q; q.kind = paint::blob; q.x = x; q.y = y; q.hw = r * sx; q.hd = r * sy; q.c = hex(c); q.alpha = alpha;
        q.rough = rough; q.feather = edge * 2.0f; q.phase = rr(0, 9);
        p.ground.push_back(q);
    }
    void rect(float x, float y, float hw, float hd, float rot, rgb c, float alpha = 0.9f)
    {
        paint q; q.x = x; q.y = y; q.hw = hw; q.hd = hd; q.rot = rot; q.c = c; q.alpha = alpha;
        p.ground.push_back(q);
    }
    void rect(vec v, float hw, float hd, float rot, col c, float alpha = 0.9f) { rect(v.x, v.y, hw, hd, rot, hex(c), alpha); }
    void edged(float x, float y, float hw, float hd, float rot, col c, col edge, float w = 0.012f)
    {
        rect(x, y, hw + w * 0.5f, hd + w * 0.5f, rot, hex(edge), 0.9f);
        rect(x, y, hw - w * 0.5f, hd - w * 0.5f, rot, hex(c), 1.0f);
    }
    void rows(float x, float y, float hw, float hd, float rot, col a, col b, int n)
    {
        const frame T(x, y, rot);
        rect(x, y, hw, hd, rot, hex(a), 1.0f);
        for (int i = 0; i < n; ++i)
            rect(T(0.0f, -hd + (i + 0.5f) / n * 2 * hd), hw, hd / n * 0.5f, rot, b, 0.8f);
    }
    void pond(float x, float y, float r, float sy = 0.8f)
    {
        blob(x, y, r * 1.2f, 0x6a6a44, 0.6f, 0.14f, 0.02f, 1.0f, sy);
        blob(x, y, r, 0x34545c, 1.0f, 0.14f, 0.006f, 1.0f, sy);
        take(x, y, r);
    }
    void dig(float x, float y, float r, float deep, int steps, float sx = 1.0f, float sy = 0.9f)
    {
        p.pits.push_back({ x, y, r, sx, sy, deep, rr(0, 9), steps });
        take(x, y, r);
    }

    // ---- Where things may stand
    bool free(float x, float y, float r) const
    {
        for (const auto& t : taken)
            if ((t[0] - x) * (t[0] - x) + (t[1] - y) * (t[1] - y) <= (t[2] + r) * (t[2] + r))
                return false;
        for (int k = 0; k < 6; ++k)
            if ((land.sea >> k & 1) && x * std::cos(heading(k)) + y * std::sin(heading(k)) + r > 0.76f)
                return false;
        return true;
    }
    void take(float x, float y, float r) { taken.push_back({ x, y, r }); }

    /// Houses both sides of a street: f(x, y, turn, side) stands one, or says no.
    template <typename F> void along(const path& q, float w, float gap, float off, float size, F&& f)
    {
        float d = gap * rr(0.2f, 0.8f);
        const float least = std::max(off, w * 0.5f + size * 1.03f);
        for (std::size_t i = 0; i + 1 < q.size(); ++i)
        {
            const vec a = q[i], b = q[i + 1];
            const float L = std::hypot(b.x - a.x, b.y - a.y);
            if (L < 1e-5f)
                continue;
            const float ux = (b.x - a.x) / L, uy = (b.y - a.y) / L;
            while (d < L)
            {
                for (const float sd : { -1.0f, 1.0f })
                {
                    const float o = least * rr(1.0f, 1.14f), x = a.x + ux * d - uy * o * sd, y = a.y + uy * d + ux * o * sd;
                    if (free(x, y, size) && f(x, y, std::atan2(uy, ux), sd))
                        take(x, y, size);
                }
                d += gap * rr(0.85f, 1.2f);
            }
            d -= L;
        }
    }
    template <typename F> void scatter(int n, float r, float size, F&& f, float in = 0.0f, float sy = 0.95f, float x0 = 0.0f, float y0 = 0.0f)
    {
        for (int i = 0, g = 0; i < n && g < n * 8; ++g)
        {
            const float t = R() * k_tau, d = r * std::sqrt(rr(in * in, 1.0f)), x = x0 + std::cos(t) * d, y = y0 + std::sin(t) * d * sy;
            if (free(x, y, size) && f(x, y))
            { take(x, y, size); ++i; }
        }
    }
    /// A street grid: f(x, y, hw, hd, d, turn) per lot, d 0 at the heart and 1 at the edge.
    template <typename F> void grid(float Rr, float P, float st, float rot, col street, float alpha, F&& f)
    {
        const frame W(0, 0, rot);
        const int   n = static_cast<int>(std::ceil(Rr / P)) + 1;
        const float h = (P - st) / 4.0f;
        for (int j = -n; j < n; ++j)
            for (int i = -n; i < n; ++i)
            {
                const float u = (i + 0.5f) * P, v = (j + 0.5f) * P, d = std::hypot(u, v) / Rr + rr(-0.07f, 0.07f);
                if (d > 1.0f)
                    continue;
                if (alpha > 0.0f)
                    rect(W(u, v), P / 2 + st / 2, P / 2 + st / 2, rot, street, alpha);
                for (int k = 0; k < 4; ++k)
                {
                    const vec l = W(u + ((k & 1) ? h : -h), v + ((k & 2) ? h : -h));
                    if (free(l.x, l.y, h * 0.8f))
                        f(l.x, l.y, h, h, std::max(0.0f, d), rot);
                }
                const vec m = W(u, v);
                take(m.x, m.y, P * 0.5f);
            }
    }

    // ---- Standing parts
    solid& add(solid::kind_t k, float x, float y, rgb roof, rgb wall)
    {
        solid q;
        q.kind = k; q.x = x; q.y = y;
        const auto put = [](rgb c, float* o) { o[0] = std::min(1.0f, c.r / 255.0f); o[1] = std::min(1.0f, c.g / 255.0f); o[2] = std::min(1.0f, c.b / 255.0f); };
        put(roof, q.roof); put(wall, q.wall);
        p.solids.push_back(q);
        return p.solids.back();
    }
    void body(solid::kind_t k, float x, float y, float hw, float hd, float h, float rh, const opts& o)
    {
        solid& q = add(k, x, y, o.roof, o.wall);
        q.hw = hw; q.hd = hd; q.h = h; q.rh = rh; q.z0 = o.z0; q.rot = o.rot; q.storey = o.st;
        q.eave = k == solid::box ? 0.0f : o.eave; q.rim = k == solid::box ? o.rim : 0.0f;
    }
    void box(float x, float y, float hw, float hd, float h, const opts& o) { body(solid::box, x, y, hw, hd, h, 0, o); }
    void box(vec v, float hw, float hd, float h, const opts& o) { box(v.x, v.y, hw, hd, h, o); }
    void gable(float x, float y, float hw, float hd, float h, float rh, const opts& o) { body(solid::gable, x, y, hw, hd, h, rh, o); }
    void gable(vec v, float hw, float hd, float h, float rh, const opts& o) { gable(v.x, v.y, hw, hd, h, rh, o); }
    void hip(float x, float y, float hw, float hd, float h, float rh, const opts& o) { body(solid::hip, x, y, hw, hd, h, rh, o); }
    /// cap: 0 flat, 1 dome, 2 cone, 3 open.
    void cyl(float x, float y, float r, float h, int cap, float rh, rgb roof, rgb wall, float r2 = -1, float z0 = 0, int sides = 0, float eave = 1)
    {
        solid& q = add(solid::cyl, x, y, roof, wall);
        q.hw = r; q.hd = r2 < 0 ? r : r2; q.h = h; q.cap = static_cast<std::uint8_t>(cap); q.rh = rh; q.z0 = z0;
        q.sides = static_cast<std::uint8_t>(sides); q.eave = eave;
    }
    void dome(float x, float y, float r, float h, rgb c, float z0 = 0)
    {
        cyl(x, y, r, 0.004f, 1, h, c, c, -1, z0);
    }
    void heap(float x, float y, float r, float h, col c)
    {
        blob(x, y, r * 1.15f, c, 0.8f, 0.06f);
        solid& q = add(solid::heap, x, y, hex(c), hex(c));
        q.hw = r; q.h = h; q.sides = 18;
    }
    /// A square bar, @p w half across; @p wz flattens it.
    void beam(vec a, float za, vec b, float zb, float w, rgb c, float wz = -1)
    {
        solid& q = add(solid::beam, a.x, a.y, c, c);
        q.z0 = za; q.x2 = b.x; q.y2 = b.y; q.z2 = zb; q.w = 2 * w; q.rim = wz < 0 ? 0.0f : 2 * wz;
    }
    void tree(float x, float y, float r, std::uint8_t kind = t_round)
    {
        solid& q = add(solid::tree, x, y, {}, {});
        q.hw = r; q.cap = kind; q.h = R();
    }
    void trees(int n, float r, float lo, float hi, std::uint8_t a, std::uint8_t b, float in, float sy = 0.95f)
    {
        scatter(n, r, hi * 0.8f, [&](float x, float y) { tree(x, y, rr(lo, hi), R() < 0.5f ? a : b); return true; }, in, sy);
    }
    void wall(const path& q, float h, float w, col roof, col face)
    {
        for (std::size_t i = 0; i + 1 < q.size(); ++i)
        {
            opts o; o.rot = std::atan2(q[i + 1].y - q[i].y, q[i + 1].x - q[i].x); o.roof = hex(roof); o.wall = hex(face);
            box((q[i].x + q[i + 1].x) / 2, (q[i].y + q[i + 1].y) / 2, std::hypot(q[i + 1].x - q[i].x, q[i + 1].y - q[i].y) / 2 + w, w, h, o);
        }
    }

    // ---- Shared pieces
    void house(float x, float y, float rot, const look_colours& P, float k = 1.0f, int n = 0, float rh = 0.036f, float turn = 0.25f)
    {
        const float size = k * rr(0.85f, 1.2f);
        const int   st = n > 0 ? n : R() < 0.4f ? 2 : 1;
        opts o;
        o.rot = rot + (R() < turn ? k_quarter : 0.0f) + rr(-0.06f, 0.06f);
        o.roof = tint(pick(P.roof), rr(0.88f, 1.1f)); o.wall = tint(pick(P.wall), rr(0.92f, 1.06f)); o.st = 0.034f;
        gable(x, y, 0.052f * size, 0.034f * size, 0.034f * st, rh * size, o);
    }
    /// A city block; returns its height.
    float block(float x, float y, float hw, float hd, float d, float rot, const look_colours& P, float lo, float hi, float rim = 0.0f)
    {
        const int n = std::max(1, static_cast<int>(std::lround((lo + (hi - lo) * std::pow(std::max(0.0f, 1 - d), 1.2f)) * rr(0.65f, 1.2f))));
        opts o; o.rot = rot; o.st = 0.036f; o.rim = rim;
        o.roof = tint(pick(P.roof), rr(0.88f, 1.1f)); o.wall = tint(pick(P.wall), rr(0.9f, 1.06f));
        box(x, y, hw * 0.94f, hd * 0.94f, n * 0.036f, o);
        if (R() > 0.7f && n > 2)
        {
            opts u; u.rot = rot; u.z0 = n * 0.036f; u.roof = hex(0xa8a298); u.wall = hex(0x8e887e);
            box(x + hw * 0.2f, y, hw * 0.3f, hd * 0.3f, 0.022f, u);
        }
        return n * 0.036f;
    }
    void spire(float x, float y, float rot, col roof, col wallc)
    {
        const float a = x - 0.125f * std::cos(rot), b = y - 0.125f * std::sin(rot);
        opts o; o.rot = rot; o.roof = hex(roof); o.wall = hex(wallc); o.st = 0.06f;
        gable(x, y, 0.10f, 0.045f, 0.085f, 0.06f, o);
        o.st = 0.05f;
        box(a, b, 0.032f, 0.032f, 0.17f, o);
        cyl(a, b, 0.045f, 0.001f, 2, 0.14f, hex(roof), hex(roof), -1, 0.17f, 4);
    }
    void garden(float x, float y, float rot, col c) { edged(x, y, 0.075f, 0.06f, rot, c, 0x35421f); }
    void windmill(float x, float y)
    {
        cyl(x, y, 0.055f, 0.17f, 2, 0.045f, hex(0x5a4a3c), hex(0xe2dccb), 0.038f);
        for (int i = 0; i < 4; ++i)
        {
            const float t = 0.5f + i * k_quarter;
            beam({ x + 0.01f, y + 0.062f }, 0.175f, { x + 0.01f + std::cos(t) * 0.15f, y + 0.062f }, 0.175f + std::sin(t) * 0.15f, 0.010f, hex(0xd8cdb4), 0.003f);
        }
        take(x, y, 0.12f);
    }
    void orchard(float x, float y, int nx, int ny, float rot, std::uint8_t kind = t_fruit, float g = 0.085f)
    {
        const float size = static_cast<float>(std::max(nx, ny)) * g / 2;
        if (!free(x, y, size * 0.8f))
            return;
        const frame T(x, y, rot);
        edged(x, y, nx * g / 2 + 0.03f, ny * g / 2 + 0.03f, rot, 0x70803c, 0x3a4822);
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i)
            {
                const vec v = T((i - (nx - 1) / 2.0f) * g, (j - (ny - 1) / 2.0f) * g);
                tree(v.x, v.y, rr(0.022f, 0.03f), kind);
            }
        take(x, y, size);
    }
    void silo(float x, float y, float r, float h) { cyl(x, y, r, h, 1, r * 0.8f, hex(0xb9b8b2), hex(0xcfccc2)); }
    void barn(float x, float y, float rot, col c = 0x8c3f30)
    {
        if (!free(x, y, 0.14f))
            return;
        rect(x, y + 0.02f, 0.18f, 0.13f, rot, hex(0x9a8a68), 0.85f);
        opts o; o.rot = rot; o.roof = hex(0x6b6762); o.wall = hex(c);
        gable(x, y, 0.10f, 0.05f, 0.06f, 0.055f, o);
        silo(x + 0.135f * std::cos(rot), y + 0.135f * std::sin(rot), 0.028f, 0.13f);
        take(x, y, 0.16f);
    }
    void stack(float x, float y, float h, float r = 0.02f, col c = 0x8f5442) { cyl(x, y, r, h, 3, 0, hex(0x1c1a19), hex(c), r * 0.72f); }
    void saw(float x, float y, float hw, float hd, float h, int n, float rot, col wallc = 0x8a5a48)
    {
        const frame T(x, y, rot);
        const float d = hw / n;
        for (int i = 0; i < n; ++i)
        {
            opts o; o.rot = rot + k_quarter; o.roof = hex(i % 2 ? 0x7c8288 : 0x868c92); o.wall = hex(wallc); o.st = 0.05f; o.eave = 0.002f;
            gable(T(-hw + d * (2 * i + 1), 0), hd, d, h, 0.045f, o);
        }
    }
    void boat(float x, float y, float rot)
    {
        opts o; o.rot = rot; o.roof = tint(0x6e5238, 1.3f); o.wall = hex(0x6e5238);
        box(x, y, 0.035f, 0.012f, 0.014f, o);
    }
    void logs(float x, float y, int n = 5, float len = 0.055f, float rot = 0)
    {
        if (!free(x, y, 0.05f))
            return;
        const frame T(x, y, rot);
        for (int j = 0; j < 3; ++j)
            for (int i = 0; i < n - j; ++i)
            {
                const float v = (i + j * 0.5f) * 0.018f, z = 0.009f + j * 0.015f;
                beam(T(-len, v), z, T(len, v), z, 0.0085f, tint(0xa07c50, rr(0.85f, 1.15f)));
            }
        take(x, y, 0.07f);
    }
    void lattice(float x, float y, float w, float h, float t, col c, int n = 5)
    {
        static constexpr float X[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
        const auto at = [&](int i, float f) { return vec{ x + X[i][0] * (w + (t - w) * f), y + X[i][1] * (w + (t - w) * f) }; };
        for (int i = 0; i < 4; ++i)
        {
            beam(at(i, 0), 0, at(i, 1), h, 0.006f, hex(c));
            for (int k = 0; k < n; ++k)
            {
                const float a = static_cast<float>(k) / n, b = static_cast<float>(k + 1) / n;
                beam(at(i, a), h * a, at((i + 1) % 4, b), h * b, 0.003f, hex(c));
                beam(at(i, b), h * b, at((i + 1) % 4, b), h * b, 0.003f, hex(c));
            }
        }
    }
};

// ---- Palettes ------------------------------------------------------------------

inline const look_colours& red()    { static const look_colours P{ { 0xa65a3c, 0x955038, 0xb26a44, 0x8a5644 }, { 0xd9cdb2, 0xcbb995, 0xe0d8c6 } }; return P; }
inline const look_colours& thatch() { static const look_colours P{ { 0xa58c52, 0x927a46, 0xb29a60 }, { 0xe0d6bd, 0xcfc0a0, 0x9c7f5c } }; return P; }
inline const look_colours& grey()   { static const look_colours P{ { 0x6f6d6a, 0x8d877e, 0x5f5d5c }, { 0xc7c2b6, 0xa8a296, 0xd6d2c8 } }; return P; }
inline const look_colours& timber() { static const look_colours P{ { 0x5f5a4c, 0x6b5a44, 0x4f5548 }, { 0x8a6644, 0x765538, 0x9c7a54 } }; return P; }
inline const look_colours& civic()  { static const look_colours P{ { 0xb9b2a4, 0x9d968a, 0x7f7a72, 0xc8c2b4 }, { 0xb0a99c, 0x97907f, 0xc9c1b0, 0x8c6a58 } }; return P; }

// ---- Villages and towns --------------------------------------------------------
// @p r is how far the place reaches: about 0.62 a village, 1 a town.

inline void market_cross(kit& K, float r)
{
    K.blob(0, 0, 0.42f * r, 0x93866a, 0.8f);
    const std::vector<path> rs = K.mains({ { { 0, 0 }, { -1.0f, 0.30f } }, { { 0, 0 }, { 1.1f, -0.35f } }, { { 0, 0 }, { 0.12f, -1.0f } },
                                           { { 0, 0 }, { -0.25f, 1.0f } }, { { 0, 0 }, { 0.55f, 0.42f }, { 1.0f, 0.75f } } }, 0.05f, 0xa79c86, 0.96f * r);
    std::vector<path> ln;
    if (r > 0.8f)
    {
        ln.push_back(K.road({ { -0.45f, 0.12f }, { -0.38f, -0.28f }, { -0.02f, -0.46f }, { 0.42f, -0.36f }, { 0.62f, -0.18f } }, 0.035f, 0x9c917a));
        ln.push_back(K.road({ { -0.42f, 0.14f }, { -0.30f, 0.46f }, { 0.06f, 0.56f }, { 0.42f, 0.33f } }, 0.035f, 0x9c917a));
    }
    K.blob(0.02f, 0, 0.12f, 0xb8ad96, 1.0f);
    K.take(0, 0, 0.11f);
    K.spire(0.02f, -0.19f, 0.1f, 0x5c626c, 0xcfc7b4); K.take(-0.02f, -0.19f, 0.13f);
    K.barn(-0.80f * r, -0.35f * r, 0.35f); K.barn(0.76f * r, 0.12f * r, -0.3f);
    K.orchard(-0.70f * r, 0.58f * r, 5, 3, 0.35f); K.orchard(0.58f * r, -0.70f * r, 4, 4, 0.1f);
    const auto put = [&](float m) {
        return [&K, m](float x, float y, float t, float sd) {
            if (std::hypot(x, y) > m)
                return false;
            K.garden(x - std::sin(t) * 0.085f * sd, y + std::cos(t) * 0.085f * sd, t, K.pick({ 0x66763a, 0x7a7f40, 0x5a6c34 }));
            K.house(x, y, t, red());
            return true;
        };
    };
    for (const path& q : rs) K.along(q, 0.05f, 0.115f, 0.08f, 0.048f, put(0.95f * r));
    for (const path& q : ln) K.along(q, 0.035f, 0.115f, 0.07f, 0.048f, put(0.8f * r));
    K.trees(static_cast<int>(50 * r), 0.96f, 0.026f, 0.045f, t_round, t_round, 0.35f * r);
    K.p.clear = 0.80f * r;
}

inline void green_village(kit& K, float r)
{
    const float g0 = 0.30f + 0.12f * r;
    K.blob(0, 0, 0.62f * r, 0x7c8444, 0.5f);
    const path g = K.road({ { -g0, 0 }, { -g0 * 0.4f, -0.22f }, { g0 * 0.6f, -0.21f }, { g0, 0.02f }, { g0 * 0.5f, 0.22f }, { -g0 * 0.5f, 0.21f }, { -g0, 0 } }, 0.04f, 0xa8987a);
    K.blob(0, 0, 0.17f, 0x74893f, 1.0f, 0.14f, 0.02f, 1.5f);
    K.pond(-0.10f, 0.05f, 0.07f); K.take(0, 0, 0.19f);
    const std::vector<path> rs = K.mains({ { { 0, 0 }, { -1.0f, -0.15f } }, { { 0, 0 }, { 1.0f, 0.2f } }, { { 0, 0 }, { -0.3f, -1.0f } }, { { 0, 0 }, { 0.35f, 1.0f } } },
                                         0.04f, 0xa8987a, 0.94f * r);
    K.windmill(0.78f * r, -0.50f * r); K.windmill(-0.82f * r, 0.42f * r);
    if (K.land.roads.empty())
        K.spire(0.13f, -0.06f, 0, 0x8a6a48, 0xd8cfba);
    K.orchard(-0.56f * r, 0.70f * r, 5, 4, -0.2f); K.orchard(0.66f * r, 0.62f * r, 4, 4, 0.3f); K.orchard(-0.74f * r, -0.60f * r, 5, 3, 0.5f);
    K.barn(0.44f * r, -0.78f * r, 0.2f, 0x7a5a3c);
    const auto f = [&](float x, float y, float t, float sd) {
        if (std::hypot(x, y) > 0.94f * r)
            return false;
        const float a = x - std::sin(t) * 0.10f * sd, b = y + std::cos(t) * 0.10f * sd;
        K.garden(a, b, t, K.pick({ 0x6a7c3a, 0x84803f }));
        if (K.R() < 0.7f)
            K.tree(a + K.rr(-0.04f, 0.04f), b + K.rr(-0.03f, 0.03f), K.rr(0.03f, 0.042f), K.R() < 0.5f ? t_round : t_fruit);
        K.house(x, y, t, thatch(), 1.15f, 1, 0.054f);
        return true;
    };
    K.along(g, 0.04f, 0.14f, 0.09f, 0.056f, f);
    for (const path& q : rs) K.along(q, 0.04f, 0.15f, 0.085f, 0.056f, f);
    K.trees(static_cast<int>(60 * r), 0.96f, 0.03f, 0.05f, t_round, t_round, 0.4f * r);
    K.p.clear = 0.78f * r;
}

inline void county_town(kit& K)
{
    const std::vector<path> rs = K.mains({ { { 0, 0 }, { -1.0f, 0 } }, { { 0, 0 }, { 1.0f, 0 } }, { { 0, 0 }, { 0, -1.0f } }, { { 0, 0 }, { 0, 1.0f } } }, 0.05f, 0x77756f, 0.68f, true, true);
    if (K.free(0.80f, -0.24f, 0.17f))
    {
        K.rect(0.80f, -0.24f, 0.20f, 0.13f, 0, hex(0xa8a49a), 1);
        opts o; o.roof = hex(0xb9bcbc); o.wall = hex(0x9aa2a6); K.box(0.74f, -0.27f, 0.10f, 0.07f, 0.075f, o);
        o.roof = hex(0xa4a8a8); o.wall = hex(0x8f979b); K.box(0.91f, -0.22f, 0.06f, 0.08f, 0.06f, o);
        K.take(0.80f, -0.24f, 0.20f);
    }
    if (K.free(-0.80f, -0.19f, 0.14f))
    {
        K.rect(-0.80f, -0.19f, 0.18f, 0.08f, 0, hex(0xa8a49a), 1);
        for (int i = 0; i < 4; ++i)
            K.cyl(-0.91f + i * 0.075f, -0.19f, 0.033f, 0.17f, 2, 0.03f, hex(0xb4b5b0), hex(0xc9c9c2));
        K.take(-0.80f, -0.19f, 0.16f);
    }
    K.grid(0.50f, 0.25f, 0.045f, 0, 0x8a8274, 0.85f, [&](float x, float y, float w, float d, float e, float t) { K.block(x, y, w, d, e, t, civic(), 1, 4.5f); });
    for (int i = 0; i < 4; ++i)
    {
        const float x = i & 1 ? 0.55f : -0.55f, y = i & 2 ? 0.42f : -0.46f;
        for (const path& l : { path{ { x - 0.24f, y }, { x + 0.24f, y } }, path{ { x, y - 0.26f }, { x, y + 0.26f } } })
        {
            const path q = K.road(l, 0.03f, 0x86837b, true);
            K.along(q, 0.03f, 0.105f, 0.07f, 0.042f, [&](float a, float b, float t, float sd) {
                if (std::hypot(a, b) > 0.94f)
                    return false;
                K.garden(a - std::sin(t) * 0.05f * sd, b + std::cos(t) * 0.05f * sd, t, 0x6f8442);
                K.house(a, b, t, grey(), 0.9f, 1, 0.036f, 0);
                return true;
            });
        }
    }
    for (const path& q : rs)
        K.along(q, 0.05f, 0.11f, 0.065f, 0.022f, [&](float x, float y, float, float) { if (std::hypot(x, y) < 0.45f) return false; K.tree(x, y, 0.024f); return true; });
    K.trees(40, 0.96f, 0.025f, 0.04f, t_round, t_round, 0.5f);
    K.p.clear = 0.82f;
}

inline void hill_town(kit& K, float r)
{
    const float w = r > 0.8f ? 0.56f : 0.40f;
    K.blob(0, 0, w + 0.05f, 0x9a8e78, 0.95f, 0.05f, 0.03f);
    path W = ring(0, 0, w, r > 0.8f ? 11 : 8, 0.2f);
    // The wall stands open where a real road comes through.
    for (std::size_t i = 0; i + 1 < W.size(); ++i)
    {
        const float mx = (W[i].x + W[i + 1].x) / 2, my = (W[i].y + W[i + 1].y) / 2;
        if (K.free(mx, my, 0.13f))
            K.wall({ W[i], W[i + 1] }, 0.085f, 0.016f, 0xa99a82, 0x8d7d68);
        else // two stubs and a gate between
            for (int e = 0; e < 2; ++e)
            {
                const vec a = W[i + e];
                K.wall({ a, { a.x + (mx - a.x) * 0.42f, a.y + (my - a.y) * 0.42f } }, 0.085f, 0.016f, 0xa99a82, 0x8d7d68);
            }
        if (K.free(W[i].x, W[i].y, 0.02f))
            K.cyl(W[i].x, W[i].y, 0.042f, 0.13f, 2, 0.06f, hex(0x8a5a44), hex(0x9a8a74), -1, 0, 0, 1.15f);
    }
    // The keep stands beside the road that takes the middle.
    vec k{ 0, -0.02f };
    for (int i = 0; i < 12 && !K.free(k.x, k.y, 0.13f); ++i)
        k = { std::cos(-k_quarter + i * k_tau / 12) * 0.20f, std::sin(-k_quarter + i * k_tau / 12) * 0.20f };
    opts o; o.roof = hex(0xa09078); o.wall = hex(0x93846e); o.st = 0.05f; o.rim = 0.02f;
    K.box(k.x, k.y, 0.10f, 0.08f, 0.17f, o);
    for (int i = 0; i < 4; ++i)
        K.cyl(k.x + (i & 1 ? 0.10f : -0.10f), k.y + (i & 2 ? 0.08f : -0.08f), 0.026f, 0.22f, 2, 0.05f, hex(0x7d4e3c), hex(0x93846e), -1, 0, 0, 1.15f);
    K.take(k.x, k.y, 0.15f);
    std::vector<path> rs = K.mains({ { { 0, 0.22f }, { 0.02f, 0.6f }, { -0.1f, 1.0f } }, { { -0.22f, -0.05f }, { -1.0f, -0.3f } } }, 0.04f, 0xa89a82, 0.92f * r);
    std::vector<path> in{ K.road(ring(0, 0, w > 0.5f ? 0.25f : 0.26f, 24), 0.032f, 0xa89a82, true) };
    if (w > 0.5f)
        in.push_back(K.road(ring(0, 0, 0.43f, 30), 0.03f, 0xa89a82, true));
    static const look_colours P{ { 0x9c5c42, 0x8a5444, 0xa86c4c }, { 0xb8a88c, 0xa3937a, 0xc6b89e } };
    for (const path& q : in)
        K.along(q, 0.032f, 0.086f, 0.058f, 0.038f, [&](float x, float y, float t, float) {
            if (std::hypot(x, y) > w - 0.05f) return false;
            K.house(x, y, t, P, 0.9f, 0, 0.036f, 0.35f); return true; });
    for (const path& q : rs)
        K.along(q, 0.04f, 0.13f, 0.07f, 0.045f, [&](float x, float y, float t, float) {
            const float d = std::hypot(x, y);
            if (d < w + 0.07f || d > 0.92f * r || K.R() < 0.35f) return false;
            K.house(x, y, t, P, 1.0f, 1); return true; });
    K.scatter(static_cast<int>(10 * r), 0.90f * r, 0.07f, [&](float x, float y) { K.house(x, y, K.rr(0, 3), P, 1.0f, 1); return true; }, 0.72f);
    K.trees(static_cast<int>(40 * r), 0.94f, 0.02f, 0.032f, t_olive, t_olive, 0.65f * r);
    K.p.clear = w + 0.10f;
}

inline void mudbrick_town(kit& K, float r)
{
    K.blob(0, 0, 0.94f * r, 0xa08a4c, 0.65f, 0.2f, 0.12f);
    K.blob(0, 0, 0.70f * r, 0xab744c, 0.95f, 0.1f);
    static const look_colours P{ { 0xc08e62, 0xb27f55, 0xcd9d70 }, { 0xb47a50, 0xa56c45, 0xc28a5e } };
    K.mains({ { { 0, 0 }, { -1.0f, 0.1f } }, { { 0, 0 }, { 1.0f, -0.15f } }, { { 0, 0 }, { -0.1f, -1.0f } }, { { 0, 0 }, { 0.2f, 1.0f } } }, 0.05f, 0xb98258, 0.94f * r);
    K.blob(0, 0, 0.12f, 0xc79468, 1); K.take(0, 0, 0.10f);
    for (const vec v : { vec{ -0.15f, -0.17f }, vec{ 0.16f, 0.15f } })
    {
        if (!K.free(v.x, v.y, 0.03f))
            continue;
        opts o; o.roof = hex(0xb98258); o.wall = hex(0xac7349); o.rim = 0.014f;
        K.box(v.x, v.y, 0.035f, 0.035f, 0.26f, o);
        for (int i = 1; i < 4; ++i)
            for (const float q : { -0.02f, 0.02f })
                K.beam({ v.x + q, v.y + 0.030f }, 0.06f * i, { v.x + q, v.y + 0.052f }, 0.06f * i, 0.003f, hex(0x4f3a28));
        K.take(v.x, v.y, 0.04f);
    }
    K.grid(0.66f * r, r > 0.8f ? 0.215f : 0.19f, 0.028f, 0.12f, 0xb27c54, 0.85f, [&](float x, float y, float w, float d, float e, float t) {
        if (K.R() < 0.10f + 0.25f * e) // a walled yard
        {
            K.wall({ { x - w * 0.8f, y - d * 0.8f }, { x + w * 0.8f, y - d * 0.8f }, { x + w * 0.8f, y + d * 0.8f }, { x - w * 0.8f, y + d * 0.8f }, { x - w * 0.8f, y - d * 0.8f } },
                   0.026f, 0.005f, 0xb88258, 0xa87048);
            if (K.R() < 0.6f)
                K.tree(x, y, 0.03f, t_acacia);
            return;
        }
        const float h = K.block(x, y, w * K.rr(0.8f, 1), d * K.rr(0.8f, 1), e, t, P, 1, 3, 0.008f);
        if (K.R() < 0.12f)
            K.dome(x, y, 0.03f, 0.03f, hex(0xd9b48c), h);
    });
    K.scatter(static_cast<int>(9 * r), 0.92f * r, 0.06f, [&](float x, float y) { K.cyl(x, y, 0.034f, 0.05f, 2, 0.045f, hex(0xb89a5e), hex(0xb07a50), -1, 0, 0, 1.25f); return true; }, 0.74f * r);
    K.trees(14, 0.96f, 0.05f, 0.07f, t_acacia, t_acacia, 0.72f * r);
    K.p.clear = 0.74f * r;
}

inline void mound_town(kit& K, float r)
{
    std::vector<std::array<float, 3>> M{ { 0, 0, 0.30f }, { -0.60f, 0.22f, 0.19f }, { 0.58f, -0.14f, 0.21f } };
    if (r > 0.8f)
        M.insert(M.end(), { { -0.22f, -0.60f, 0.18f }, { 0.28f, 0.58f, 0.19f } });
    const std::size_t homes = M.size();
    M.insert(M.end(), { { -0.70f, -0.34f, 0.12f }, { 0.72f, 0.40f, 0.12f } });
    for (const auto& m : M)
    {
        K.blob(m[0], m[1], m[2] * 1.12f, 0x7b8445, 1, 0.05f, 0.02f);
        K.blob(m[0], m[1], m[2] * 0.85f, 0x948766, 0.9f, 0.05f);
    }
    const auto way = [&](std::size_t a, std::size_t b) {
        K.road({ { M[a][0], M[a][1] }, { (M[a][0] + M[b][0]) / 2, (M[a][1] + M[b][1]) / 2 + 0.04f }, { M[b][0], M[b][1] } }, 0.04f, 0xa3966f);
    };
    way(0, 1); way(0, 2); way(1, M.size() - 2); way(2, M.size() - 1);
    if (homes > 3) { way(0, 3); way(0, 4); }
    const std::vector<path> rs = K.mains({ { { 0, 0 }, { -1.0f, 0.36f } }, { { 0, 0 }, { 1.0f, -0.24f } } }, 0.04f, 0xa3966f, 0.95f);
    K.windmill(0.72f, 0.40f); K.windmill(-0.70f, -0.34f);
    if (K.free(0.0f, -0.10f, 0.07f))
    { K.spire(0.04f, -0.10f, 0, 0x5c626c, 0xa8705a); K.take(0, -0.10f, 0.13f); }
    static const look_colours P{ { 0x9c5a42, 0x7d4a3c, 0x6f6660 }, { 0x9a5c48, 0xb07058, 0xd8d0bc } };
    for (std::size_t i = 0; i < homes; ++i)
    {
        const float x = M[i][0], y = M[i][1], m = M[i][2];
        const path q = K.road(ring(x, y, m * (i ? 0.48f : 0.62f), 18, static_cast<float>(i)), 0.024f, 0x9c9070, true);
        K.along(q, 0.024f, 0.092f, 0.058f, 0.041f, [&](float a, float b, float t, float) {
            if (std::hypot(a - x, b - y) > m * 0.98f) return false;
            K.house(a, b, t, P, 0.95f, 0, 0.05f, 0.5f); return true; });
    }
    K.scatter(static_cast<int>(12 * r), 0.95f, 0.05f, [&](float x, float y) {
        for (const auto& m : M)
            if (std::hypot(x - m[0], y - m[1]) < m[2] * 1.2f) return false;
        K.blob(x, y, 0.065f, 0x34545c, 0.9f, 0.1f, 0.012f, 1.2f);
        K.boat(x, y, K.rr(0, 3)); return true; }, 0.35f);
    K.trees(26, 0.94f, 0.022f, 0.038f, t_round, t_olive, 0.2f);
    K.p.clear = 0.36f;
}

inline void snow_town(kit& K, float r)
{
    static const look_colours P{ { 0xe9eef2, 0xdde4ea, 0xf2f5f7 }, { 0x6a4a34, 0x7a573c, 0x553c2c } };
    std::vector<path> rs = K.mains({ { { 0, 0 }, { -1.0f, 0.15f } }, { { 0, 0 }, { 1.0f, -0.2f } }, { { 0, 0 }, { -0.1f, -1.0f } }, { { 0, 0 }, { 0.2f, 1.0f } } }, 0.05f, 0x6f6a66, 0.90f * r);
    if (r > 0.8f)
    {
        rs.push_back(K.road({ { -0.6f, 0.10f }, { -0.5f, -0.4f }, { 0, -0.52f }, { 0.55f, -0.35f }, { 0.6f, -0.1f } }, 0.035f, 0x6f6a66));
        rs.push_back(K.road({ { -0.5f, 0.08f }, { -0.35f, 0.42f }, { 0.15f, 0.5f }, { 0.5f, 0.3f }, { 0.5f, -0.1f } }, 0.035f, 0x6f6a66));
    }
    K.blob(0, 0, 0.12f, 0x77716c, 0.9f);
    if (K.free(-0.02f, -0.19f, 0.08f))
    { K.spire(0.02f, -0.19f, 0.2f, 0xe6ebef, 0x7a573c); K.take(-0.02f, -0.19f, 0.13f); }
    K.logs(0.32f * r, 0.3f * r); K.logs(-0.36f * r, 0.30f * r); K.logs(-0.30f * r, -0.28f * r);
    for (const path& q : rs)
        K.along(q, 0.045f, 0.125f, 0.08f, 0.052f, [&](float x, float y, float t, float) {
            if (std::hypot(x, y) > 0.90f * r) return false;
            K.blob(x, y, 0.07f, 0xdfe5ea, 0.9f, 0.14f, 0.02f);
            K.house(x, y, t, P, 1.05f, 1, 0.066f);
            if (K.R() < 0.5f)
            { opts o; o.wall = hex(0x5a4c44); o.roof = hex(0x2a2624); K.box(x + 0.02f, y - 0.012f, 0.006f, 0.006f, 0.10f, o); }
            return true; });
    K.trees(static_cast<int>(100 * r), 0.97f, 0.032f, 0.05f, t_fir, t_snowfir, 0.35f * r);
    K.p.clear = 0.62f * r;
}

inline void clearing_town(kit& K, float r)
{
    K.blob(0, 0, 0.78f * r, 0x7f7f4a, 0.9f, 0.16f, 0.06f);
    std::vector<path> rs = K.mains({ { { 0, 0 }, { -1.0f, -0.1f } }, { { 0, 0 }, { 1.0f, 0.25f } }, { { 0, 0 }, { 0.15f, -0.95f } } }, 0.042f, 0x9a8462, 0.93f);
    if (r > 0.8f)
        rs.push_back(K.road({ { -0.5f, -0.05f }, { -0.4f, 0.4f }, { 0.1f, 0.52f }, { 0.55f, 0.14f } }, 0.038f, 0x9a8462));
    K.logs(0.36f * r, -0.36f * r); K.logs(0.52f * r, -0.30f * r); K.logs(-0.52f * r, 0.50f * r);
    if (K.free(-0.28f * r, -0.40f * r, 0.11f))
    {
        opts o; o.rot = 0.1f; o.roof = hex(0x7d7a70); o.wall = hex(0x7d5c3c);
        K.gable(-0.28f * r, -0.40f * r, 0.12f, 0.055f, 0.06f, 0.045f, o); K.take(-0.28f * r, -0.4f * r, 0.13f);
    }
    for (const path& q : rs)
        K.along(q, 0.042f, 0.125f, 0.078f, 0.05f, [&](float x, float y, float t, float sd) {
            if (std::hypot(x, y) > 0.70f * r) return false;
            K.garden(x - std::sin(t) * 0.085f * sd, y + std::cos(t) * 0.085f * sd, t, 0x6c7c3c);
            K.house(x, y, t, timber(), 1, 1, 0.05f); return true; });
    K.trees(static_cast<int>(26 * r), 0.74f * r, 0.04f, 0.06f, t_round, t_round, 0.45f * r);
    K.scatter(static_cast<int>(30 * r), 0.78f * r, 0.02f, [&](float x, float y) { K.cyl(x, y, 0.009f, 0.012f, 0, 0, hex(0xb89462), hex(0x6a4e34), -1, 0, 6); return true; }, 0.6f * r);
    K.p.clear = 0.76f * r;
}

inline void canopy_town(kit& K, float r)
{
    K.blob(0, 0, 0.94f * r, 0x4f5a2c, 0.7f, 0.2f, 0.1f);
    std::vector<path> rs = K.mains({ { { 0, 0 }, { -1.0f, 0.2f } }, { { 0, 0 }, { 1.0f, -0.15f } }, { { 0, 0 }, { 0.1f, -0.95f } } }, 0.034f, 0x8a7654, 0.93f);
    rs.push_back(K.road({ { -0.6f * r, 0.12f }, { -0.45f * r, -0.42f * r }, { 0.1f, -0.55f * r }, { 0.6f * r, -0.1f } }, 0.03f, 0x8a7654));
    rs.push_back(K.road({ { -0.2f, 0.06f }, { 0, 0.55f * r }, { 0.5f * r, 0.5f * r }, { 0.8f * r, -0.1f } }, 0.03f, 0x8a7654));
    K.blob(0, 0, 0.13f, 0x8a7a54, 0.9f);
    if (K.free(0, -0.02f, 0.05f))
    { opts o; o.roof = hex(0x5a5542); o.wall = hex(0x7a5c3e); o.st = 0.04f; K.hip(0, -0.02f, 0.07f, 0.07f, 0.05f, 0.07f, o); K.take(0, 0, 0.1f); }
    for (const path& q : rs)
        K.along(q, 0.034f, 0.15f, 0.08f, 0.05f, [&](float x, float y, float t, float) {
            if (std::hypot(x, y) > 0.92f * r) return false;
            K.blob(x, y, 0.078f, 0x6a6a3c, 0.8f, 0.14f, 0.02f);
            K.house(x, y, t, timber(), 1, 1, 0.052f); return true; });
    K.trees(static_cast<int>(230 * r * r), 0.95f * r, 0.045f, 0.065f, t_round, t_round, 0.12f);
    K.p.clear = 0.90f * r;
}

inline void mill_street(kit& K, float r)
{
    const std::vector<path> rs = K.mains({ { { 0, 0 }, { -1.0f, 0.10f } }, { { 0, 0 }, { 1.0f, -0.10f } } }, 0.06f, 0x938a78, 0.95f);
    for (const path& q : rs)
        for (std::size_t i = 0; i < q.size(); i += 3)
            if (std::hypot(q[i].x, q[i].y) < 0.9f * r)
                K.blob(q[i].x, q[i].y, 0.26f, 0x857a4e, 0.45f, 0.2f, 0.08f);
    for (const path& q : rs) // the street again, over its verges
        for (std::size_t i = 0; i + 1 < q.size(); ++i)
            K.line(q[i], q[i + 1], 0.05f, hex(0x938a78), 0.95f);
    float mx = 0.34f * r, my = -0.36f;
    for (int i = 0; i < 12 && !K.free(mx, my, 0.16f); ++i)
        mx = std::cos(i * k_tau / 12 - 0.8f) * 0.50f, my = std::sin(i * k_tau / 12 - 0.8f) * 0.50f;
    K.rect(mx, my, 0.30f, 0.14f, -0.08f, hex(0x8b7f66), 1);
    opts o; o.rot = -0.08f; o.roof = hex(0x868c90); o.wall = hex(0x9a7650); o.st = 0.06f;
    K.gable(mx - 0.06f, my - 0.05f, 0.18f, 0.065f, 0.085f, 0.05f, o);
    K.stack(mx + 0.18f, my - 0.06f, 0.30f, 0.02f, 0x77736c);
    for (int k = 0; k < 3; ++k)
        K.logs(mx - 0.17f + k * 0.15f, my + 0.065f, 4, 0.05f, -0.08f);
    K.take(mx, my, 0.26f);
    static const look_colours P{ { 0x6d6a66, 0x8a5440, 0x5d625c }, { 0xd0c6ae, 0x8d6a4a, 0xb9a888 } };
    for (const path& q : rs)
        K.along(q, 0.055f, 0.115f, 0.085f, 0.05f, [&](float x, float y, float t, float) {
            if (std::hypot(x, y) > 0.94f * r) return false;
            K.house(x, y, t, P, 1, 0, 0.036f, 0.4f); return true; });
    K.p.clear = 0.26f;
}

inline void stone_town(kit& K, float r)
{
    K.blob(0, 0, 0.70f * r, 0xb5966c, 0.95f, 0.12f);
    static const look_colours P{ { 0xd6bd92, 0xc9ac80, 0xe0cba4 }, { 0xc9a878, 0xb8956a, 0xd8ba8c } };
    K.mains({ { { 0, 0.05f }, { -1.0f, 0.15f } }, { { 0, 0.05f }, { 1.0f, -0.1f } }, { { 0, 0.05f }, { -0.1f, 1.0f } } }, 0.042f, 0xc2a478, 0.93f);
    vec m{ 0.02f, -0.14f };
    for (int i = 0; i < 12 && !K.free(m.x, m.y, 0.10f); ++i)
        m = { std::cos(-k_quarter + i * k_tau / 12) * 0.22f, std::sin(-k_quarter + i * k_tau / 12) * 0.22f };
    opts o; o.rot = -0.2f; o.roof = hex(0xe0cba4); o.wall = hex(0xd8ba8c); o.st = 0.05f; o.rim = 0.012f;
    K.box(m.x, m.y, 0.10f, 0.08f, 0.10f, o);
    K.dome(m.x, m.y, 0.068f, 0.072f, hex(0x6fa3a0), 0.10f);
    for (const vec v : { vec{ -0.13f, 0.03f }, vec{ 0.11f, -0.03f } })
        K.cyl(m.x + v.x, m.y + v.y, 0.02f, 0.27f, 1, 0.03f, hex(0xe9dcc0), hex(0xd3b588), 0.015f);
    K.take(m.x, m.y, 0.13f);
    K.grid(0.64f * r, 0.18f, 0.016f, -0.2f, 0xa88a62, 0.85f, [&](float x, float y, float w, float d, float e, float t) {
        const float h = K.block(x, y, w * K.rr(0.9f, 1.04f), d * K.rr(0.9f, 1.04f), e, t, P, 1, 3.2f, 0.010f), q = K.R();
        if (q < 0.10f)
            K.dome(x, y, w * 0.7f, 0.045f, hex(K.pick({ 0xe9dcc0, 0x6fa3a0, 0xe9dcc0 })), h);
        else if (q < 0.25f)
        { opts u; u.rot = t; u.z0 = h; u.roof = hex(0xd6bd92); u.wall = hex(0xc9a878); K.box(x, y, w * 0.5f, d * 0.5f, 0.03f, u); }
    });
    K.trees(static_cast<int>(24 * r), 0.92f, 0.03f, 0.042f, t_palm, t_palm, 0.7f * r);
    K.p.clear = 0.70f * r;
}

inline void walled_oasis(kit& K, float r)
{
    K.blob(0, 0.02f, 0.82f * r, 0xb59a62, 0.8f, 0.06f, 0.1f);
    path W{ { -0.55f, -0.36f }, { 0.12f, -0.50f }, { 0.56f, -0.22f }, { 0.50f, 0.26f }, { -0.02f, 0.42f }, { -0.50f, 0.24f }, { -0.55f, -0.36f } };
    for (vec& v : W) { v.x *= r; v.y *= r; }
    static const look_colours P{ { 0xd6bd92, 0xe4d2ae }, { 0xc7a273, 0xd8ba8c } };
    K.mains({ { { -0.50f * r, -0.08f }, { -1.0f, -0.2f } }, { { 0.50f * r, -0.1f }, { 1.0f, -0.3f } } }, 0.042f, 0xd0b07c, 0.95f);
    for (std::size_t i = 0; i + 1 < W.size(); ++i)
    {
        const int n = 5; // in lengths, so a road leaves a gate and not a gap
        for (int k = 0; k < n; ++k)
        {
            const vec a{ W[i].x + (W[i + 1].x - W[i].x) * k / n, W[i].y + (W[i + 1].y - W[i].y) * k / n };
            const vec b{ W[i].x + (W[i + 1].x - W[i].x) * (k + 1) / n, W[i].y + (W[i + 1].y - W[i].y) * (k + 1) / n };
            if (K.free((a.x + b.x) / 2, (a.y + b.y) / 2, 0.035f))
                K.wall({ a, b }, 0.075f, 0.016f, 0xd3b584, 0xbf9a68);
        }
        opts o; o.roof = hex(0xd8bc8c); o.wall = hex(0xbf9a68); o.rim = 0.012f;
        if (K.free(W[i].x, W[i].y, 0.02f))
            K.box(W[i].x, W[i].y, 0.036f, 0.036f, 0.115f, o);
    }
    const auto inside = [&](float x, float y) {
        bool c = false;
        for (std::size_t i = 0; i + 1 < W.size(); ++i)
            if ((W[i].y > y) != (W[i + 1].y > y) && x < (W[i + 1].x - W[i].x) * (y - W[i].y) / (W[i + 1].y - W[i].y) + W[i].x)
                c = !c;
        return c;
    };
    vec m{ 0.04f, 0 };
    for (int i = 0; i < 12 && !K.free(m.x, m.y, 0.10f); ++i)
        m = { std::cos(i * k_tau / 12 + 0.8f) * 0.22f * r, std::sin(i * k_tau / 12 + 0.8f) * 0.22f * r };
    K.blob(m.x, m.y, 0.14f, 0x7f8444, 0.9f, 0.1f, 0.02f);
    K.pond(m.x, m.y, 0.08f);
    for (const vec& v : ring(m.x, m.y, 0.115f, 9, 0, false))
        K.tree(v.x, v.y, 0.034f, t_palm);
    K.take(m.x, m.y, 0.14f);
    K.grid(0.62f * r, 0.17f, 0.022f, 0.1f, 0xb0925f, 0.0f, [&](float x, float y, float w, float d, float e, float t) {
        if (inside(x * 1.14f, y * 1.16f))
            K.block(x, y, w, d, e, t, P, 1, 2.4f, 0.008f); });
    for (const auto& f : std::initializer_list<std::array<float, 5>>{ { -0.76f, 0.12f, 0.11f, 0.16f, 0.1f }, { -0.60f, 0.52f, 0.16f, 0.11f, -0.3f }, { 0.02f, 0.66f, 0.20f, 0.12f, 0 },
                                                                       { 0.62f, 0.48f, 0.14f, 0.12f, 0.4f }, { 0.76f, 0.06f, 0.10f, 0.16f, 0 } })
    {
        const float x = f[0] * r, y = f[1] * r;
        if (!K.free(x, y, 0.10f))
            continue;
        K.rows(x, y, f[2], f[3], f[4], K.pick({ 0x6f7f3c, 0x8a8c44, 0x5f7434 }), 0x47592c, 7);
        for (int i = 0; i < 9; ++i)
            K.tree(x + K.rr(-f[2], f[2]), y + K.rr(-f[3], f[3]), K.rr(0.03f, 0.042f), t_palm);
    }
    K.p.clear = 0.80f * r;
}

inline void camp_town(kit& K, float r)
{
    const float t = -0.12f, R = 0.84f * r;
    const frame T(0, 0, t);
    K.blob(0, 0, R + 0.06f, 0xa47a55, 0.75f, 0.06f, 0.10f, 1.0f, 0.66f);
    K.mains({ { T(0, 0), T(-1.0f, 0) }, { T(0, 0), T(1.0f, 0) } }, 0.06f, 0xbf8e66, 0.95f, true);
    K.road({ T(0, -0.5f * r), T(0, 0.5f * r) }, 0.045f, 0xbf8e66, true);
    for (const float v : { -0.44f, -0.32f, -0.20f, 0.20f, 0.32f, 0.44f })
        for (float u = -0.78f; u < 0.38f; u += 0.135f)
        {
            const vec q = T(u, v);
            if (std::fabs(v) > 0.5f * r || std::fabs(u) > R || !K.free(q.x, q.y, 0.034f) || K.R() < 0.06f)
                continue;
            opts o; o.rot = t; o.roof = hex(K.pick({ 0xe9e6dc, 0xd9d5c8, 0xbfc4c4 })); o.wall = hex(K.pick({ 0xd8d2c2, 0xc9c2b0, 0x8fa4a8 })); o.st = 0.034f;
            K.box(q, 0.052f, 0.024f, 0.036f, o);
        }
    for (int j = 0; j < 4; ++j)
        for (int i = 0; i < 3; ++i)
        {
            const vec q = T(0.48f * r + i * 0.115f, (-0.46f + j * 0.095f) * r);
            if (K.free(q.x, q.y, 0.03f))
                K.beam({ q.x - 0.048f, q.y + 0.005f }, 0.016f, { q.x + 0.048f, q.y }, 0.016f, 0.026f, hex(0x2b3c5c), 0.003f);
        }
    for (int i = 0; i < 2; ++i)
    {
        const vec q = T((0.54f + i * 0.13f) * r, 0.22f * r);
        if (K.free(q.x, q.y, 0.05f))
            K.cyl(q.x, q.y, 0.05f, 0.075f, 1, 0.015f, hex(0xe4e0d4), hex(0xd4cfc0));
    }
    opts o; o.rot = t; o.roof = hex(0xc9ccca); o.wall = hex(0xa8b0b0);
    const vec h = T(0.60f * r, 0.42f * r);
    if (K.free(h.x, h.y, 0.08f))
        K.gable(h, 0.15f, 0.06f, 0.06f, 0.035f, o);
    K.p.clear = 0.6f;
}

// ---- Airless ground, every size ------------------------------------------------

inline void dome_town(kit& K, float r, int scale)
{
    std::vector<std::array<float, 3>> D{ { 0, 0, 0.20f }, { -0.42f, 0.10f, 0.13f }, { 0.40f, -0.06f, 0.14f }, { -0.16f, -0.38f, 0.12f }, { 0.16f, 0.40f, 0.12f }, { 0.64f, 0.26f, 0.10f }, { -0.64f, -0.22f, 0.10f } };
    D.resize(std::min<std::size_t>(D.size(), static_cast<std::size_t>(1 + 2 * scale)));
    if (scale >= 4)
        D.insert(D.end(), { { 0.50f, -0.50f, 0.15f }, { -0.50f, 0.52f, 0.15f } });
    if (scale >= 5)
        D.insert(D.end(), { { -0.06f, 0.74f, 0.12f }, { 0.10f, -0.72f, 0.12f } });
    const std::vector<path> rs = K.mains({ { { 0.1f, 0 }, { 1.0f, 0.35f } } }, 0.045f, 0xa4a4a6, 0.95f);
    const auto tube = [&](std::size_t a, std::size_t b) {
        if (a < D.size() && b < D.size())
            K.beam({ D[a][0], D[a][1] }, 0.02f, { D[b][0], D[b][1] }, 0.02f, 0.025f, hex(0x8f9094));
    };
    for (std::size_t b = 1; b < 5; ++b) tube(0, b);
    tube(2, 5); tube(1, 6); tube(2, 7); tube(1, 8); tube(4, 9); tube(3, 10);
    for (std::size_t i = 0; i < D.size(); ++i)
    {
        const float x = D[i][0], y = D[i][1], q = D[i][2];
        K.blob(x, y, q * 1.35f, 0x9a9a9e, 0.8f);
        K.dome(x, y, q * 1.05f, q * 0.46f, hex(0x8d8d92));
        K.dome(x, y, q * 0.62f, q * 0.60f, hex(i % 3 ? 0xd9e2e6 : 0xa9d0d8), q * 0.20f);
        for (int k = 0; k < 4; ++k)
        {
            const float t = k * k_quarter + 0.6f;
            opts o; o.rot = t; o.roof = hex(0xd98a3c); o.wall = hex(0xc9ced2);
            K.box(x + std::cos(t) * q * 1.02f, y + std::sin(t) * q * 1.02f, 0.020f, 0.012f, 0.022f, o);
        }
        K.take(x, y, q * 1.1f);
    }
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 5; ++i)
            if (K.free(-0.50f + i * 0.10f, 0.50f + j * 0.08f, 0.04f) && r > 0.8f)
                K.beam({ -0.55f + i * 0.10f, 0.50f + j * 0.08f }, 0.022f, { -0.46f + i * 0.10f, 0.50f + j * 0.08f }, 0.022f, 0.024f, hex(0x2b3c5c), 0.003f);
    K.blob(0.74f, -0.36f, 0.13f, 0xb4b4b6, 0.9f, 0.02f, 0.01f); // the pad
    const path c = ring(0.74f, -0.36f, 0.09f, 24);
    for (std::size_t i = 0; i + 1 < c.size(); ++i)
        K.line(c[i], c[i + 1], 0.010f, hex(0xd98a3c), 0.95f);
    K.beam({ 0.74f, -0.36f }, 0, { 0.74f, -0.36f }, 0.14f, 0.018f, hex(0xd9dcdc));
    K.p.clear = 0.7f;
}

inline void glass_streets(kit& K, int scale)
{
    const auto bar = [&](vec a, vec b, float q, col c) {
        const float L = std::hypot(b.x - a.x, b.y - a.y), rot = std::atan2(b.y - a.y, b.x - a.x);
        const frame T((a.x + b.x) / 2, (a.y + b.y) / 2, rot);
        K.rect(T(0, 0), L / 2 + 0.03f, q + 0.03f, rot, 0xb0a48e, 0.9f);
        const int n = 8, N = std::max(1, static_cast<int>(std::lround(L / 0.06f)));
        for (int i = 0; i < N; ++i)
            for (int k = 0; k < n; ++k)
            {
                const float t = (k + 0.5f) / n * k_pi, u = -L / 2 + i * L / N;
                K.beam(T(u, std::cos(t) * q), std::sin(t) * q * 0.9f, T(u + L / N, std::cos(t) * q), std::sin(t) * q * 0.9f, q * 0.20f, hex(i % 4 == 0 ? 0xe4e6e6 : c), 0.004f);
            }
        K.take(T(0, 0).x, T(0, 0).y, L / 2);
    };
    const int n = std::min(3, scale);
    const float l = 0.30f * n;
    bar({ -l, 0.02f }, { l, 0.02f }, 0.10f, 0xb9d6da);
    for (int i = -(n - 1); i <= n - 1; ++i)
    {
        const float x = i * 0.30f;
        bar({ x, -0.11f }, { x, -0.46f }, 0.055f, 0xd8d4c8);
        bar({ x, 0.15f }, { x, 0.46f }, 0.055f, i == 0 ? 0x9cc49a : 0xd8d4c8);
        if (i == n - 1)
            continue;
        K.cyl(x + 0.15f, 0.34f, 0.035f, 0.06f, 1, 0.02f, hex(0xe4e6e6), hex(0xc9ced2));
        opts o; o.roof = hex(0xc4c8c6); o.wall = hex(0x9aa2a6); o.st = 0.034f;
        K.box(x + 0.15f, -0.30f, 0.04f, 0.07f, 0.04f, o);
    }
    if (scale >= 4)
        for (const float y : { -0.60f, 0.60f })
            bar({ -0.55f, y }, { 0.55f, y }, 0.08f, 0xb9d6da);
    for (const float y : { -0.2f, 0.24f })
    { K.lattice(-l - 0.14f, y, 0.03f, 0.30f, 0.008f, 0xb4b8b8, 5); K.dome(-l - 0.14f, y, 0.05f, 0.02f, hex(0xe9ecee), 0.30f); }
    K.p.clear = 0.75f;
}

inline void crater_town(kit& K, int scale)
{
    const float R = 0.46f + 0.08f * std::min(5, scale);
    K.blob(0, 0, R * 1.05f, 0x77777b, 0.7f, 0.06f, 0.04f);
    K.blob(0, 0, R * 0.80f, 0x97979b, 0.8f, 0.04f, 0.03f);
    K.dig(0, 0, R, 0.10f + 0.04f * std::min(3, scale), 3, 1, 0.92f);
    for (int i = 0; i < 3; ++i)
    {
        const float r = R * (0.76f - 0.24f * i);
        const int   n = static_cast<int>(std::lround(r * 40));
        int k = 0;
        for (const vec& v : ring(0, 0, r, n, static_cast<float>(i), false))
        {
            if (k++ % 6 == 5) // a way through
                continue;
            opts o; o.rot = std::atan2(v.y, v.x); o.roof = tint(K.pick({ 0xd9dcdc, 0xc4c8c6, 0xd98a3c, 0x8fa4a8 }), K.rr(0.85f, 1.05f)); o.wall = hex(0xb4b8ba); o.st = 0.036f;
            const int st = std::max(1, scale - i + (k % 3 == 0 ? 0 : 1));
            K.box(v.x, v.y * 0.92f, 0.034f, 0.036f, 0.036f * st, o);
        }
    }
    K.dome(0, 0, 0.13f, 0.12f, hex(0xa9d0d8));
    for (int i = 0; i < 5; ++i)
    {
        const float t = i * k_tau / 5;
        K.beam({ std::cos(t) * 0.14f, std::sin(t) * 0.13f }, 0.03f, { std::cos(t) * R * 0.9f, std::sin(t) * R * 0.83f }, 0.12f, 0.014f, hex(0xa4a6aa));
    }
    for (int i = 0; i < 3; ++i)
        K.cyl(-0.86f + i * 0.02f, -0.30f + i * 0.13f, 0.045f, 0.07f, 1, 0.02f, hex(0xe4e6e6), hex(0xc9ced2));
    K.p.clear = 0.9f;
}

// ---- Cities, on any ground ------------------------------------------------------
// Scale 3, 4, 5. Each band reaches further and stands well above the one below.

struct city_size { float r, hi, tower; int towers; };
inline constexpr city_size k_city[3] = { { 0.74f, 5.0f, 0.0f, 0 }, { 0.88f, 8.0f, 0.50f, 12 }, { 1.00f, 11.0f, 0.86f, 24 } };

/// The green a city's gardens and verges take from its country, and its tree.
struct greens { col lawn, verge; std::uint8_t tree; float many; };
inline greens greens_of(std::uint8_t set)
{
    switch (set)
    {
    case sets::k_savanna: return { 0x8e8746, 0x9b8a4e, t_acacia, 0.5f };
    case sets::k_mesas: case sets::k_dunes: case sets::k_salt: return { 0x8a8a4a, 0xb99c68, t_palm, 0.5f };
    case sets::k_snow: case sets::k_ice: return { 0xd3dae0, 0xc9d1d7, t_fir, 0.7f };
    case sets::k_jungle: case sets::k_oldwood: return { 0x56682f, 0x55662e, t_round, 1.4f };
    case sets::k_crags: case sets::k_cone: case sets::k_ash: case sets::k_nodules: return { 0x7d7c50, 0x847c60, t_olive, 0.6f };
    default: return { 0x66763a, 0x74893f, t_round, 1.0f };
    }
}

inline void towers(kit& K, const city_size& z, float spread)
{
    for (int i = 0, n = 0; i < 400 && n < z.towers; ++i)
    {
        const float a = K.rr(-spread, spread), b = K.rr(-spread, spread), w = K.rr(0.032f, 0.045f);
        if (!K.free(a, b, 0.045f))
            continue;
        const float h = z.tower * K.rr(0.45f, 1.0f) * (1.15f - 0.9f * std::hypot(a, b) / std::max(0.2f, spread) * 0.6f);
        opts o; o.roof = hex(0x9fb0b8); o.wall = hex(K.pick({ 0x7f949e, 0x93a3a9, 0xa8a296 })); o.st = 0.038f;
        K.box(a, b, w, w, h, o);
        o.z0 = h; o.st = 0; o.roof = hex(0xb9bcbc); o.wall = hex(0x8f979b);
        K.box(a, b, w * 0.5f, w * 0.5f, 0.03f, o);
        K.take(a, b, 0.045f);
        ++n;
    }
}

inline void tower_heart(kit& K, int scale)
{
    const city_size& z = k_city[scale - 3];
    const greens G = greens_of(K.land.set);
    K.blob(0, 0, 0.45f * z.r, 0x9d988c, 0.8f);
    K.mains({ { { 0, 0 }, { -1.0f, 0.2f } }, { { 0, 0 }, { 1.0f, -0.3f } }, { { 0, 0 }, { 0.15f, -1.0f } }, { { 0, 0 }, { -0.2f, 1.0f } }, { { 0, 0 }, { 0.8f, 0.62f } }, { { 0, 0 }, { -0.75f, -0.6f } } },
            0.05f, 0x8b8880, 0.82f * z.r);
    towers(K, z, 0.32f * z.r);
    static const look_colours P{ { 0xb9b2a4, 0x9d968a, 0x8f897e, 0xc8c2b4 }, { 0xc9c1b0, 0xb0a99c, 0xd9cdb2, 0x9a6a54 } };
    K.grid(0.84f * z.r, 0.20f, 0.032f, 0.1f, 0x86837b, 0.85f, [&](float x, float y, float w, float d, float e, float t) {
        if (e > 0.62f && K.R() < (e - 0.55f) * 1.6f)
        {
            K.rect(x, y, w * 1.05f, d * 1.05f, t, hex(G.lawn), 0.9f);
            if (K.R() < 0.4f * G.many)
                K.tree(x + w * 0.5f, y + d * 0.5f, 0.026f, G.tree);
            K.block(x, y, w * 0.75f, d * 0.6f, 1, t, P, 2, 3);
        }
        else
            K.block(x, y, w, d, e, t, P, 2, z.hi * 0.8f + 1.0f);
    });
    K.trees(static_cast<int>(50 * G.many), 0.97f, 0.025f, 0.040f, G.tree, G.tree, 0.6f * z.r);
    K.p.clear = 0.86f * z.r;
}

inline void green_fingers(kit& K, int scale)
{
    const city_size& z = k_city[scale - 3];
    const greens G = greens_of(K.land.set);
    const float L = 0.97f * z.r;
    K.blob(0, 0, 0.95f * z.r, G.verge, 0.55f, 0.12f, 0.08f);
    const path arms = ring(0, 0, L, 5, 0.35f, false);
    for (const vec& a : arms)
        if (K.free(a.x * 0.8f, a.y * 0.8f, 0.0f))
            K.road({ { 0, 0 }, { a.x * 0.5f - a.y * 0.06f, a.y * 0.5f + a.x * 0.06f }, a }, 0.05f, 0x97948a);
    K.road(ring(0, 0, 0.32f * z.r + 0.04f, 40), 0.045f, 0x97948a, true);
    if (z.towers)
        towers(K, { z.r, z.hi, z.tower * 0.85f, z.towers / 2 }, 0.36f * z.r);
    else if (K.free(0.05f, 0.03f, 0.06f))
        K.pond(0.05f, 0.03f, 0.07f);
    static const look_colours P{ { 0xd6d2c8, 0x8f9f62, 0xc8c2b4, 0x7f8f56 }, { 0xd9d5c8, 0xc9c1b0, 0xe4e0d4 } };
    for (const vec& a : arms)
    {
        const float ux = a.x / L, uy = a.y / L, t = std::atan2(uy, ux);
        for (float d = 0.20f; d < L; d += 0.105f)
            for (const float sd : { -2.45f, -1.55f, -0.62f, 0.62f, 1.55f, 2.45f })
            {
                if (std::fabs(sd) > 2 && d < 0.45f * z.r)
                    continue;
                const float x = ux * d - uy * 0.10f * sd - uy * 0.05f, y = uy * d + ux * 0.10f * sd + ux * 0.05f;
                if (std::hypot(x, y) > z.r || !K.free(x, y, 0.040f))
                    continue;
                K.rect(x, y, 0.055f, 0.055f, t, hex(0xa8a290), 0.9f);
                K.block(x, y, 0.044f, 0.044f, std::max(0.0f, d / z.r - 0.2f), t, P, 2, z.hi);
                K.take(x, y, 0.042f);
            }
    }
    K.trees(static_cast<int>(150 * G.many * z.r), 0.97f, 0.028f, 0.046f, G.tree, G.tree, 0.2f);
    K.p.clear = 0.88f * z.r;
}

inline void dense_city(kit& K, int scale)
{
    const city_size& z = k_city[scale - 3];
    K.mains({ { { 0, 0 }, { -1.0f, 0 } }, { { 0, 0 }, { 1.0f, 0 } }, { { 0, 0 }, { 0, -1.0f } }, { { 0, 0 }, { 0, 1.0f } } }, 0.06f, 0x77756f, 0.88f * z.r, true, true);
    if (scale >= 4)
        K.road(ring(0, 0, 0.92f * z.r, 48), 0.05f, 0x77756f, true);
    static const look_colours P{ { 0xb9b2a4, 0x9d968a, 0x7f7a72, 0xc8c2b4, 0x8f979b }, { 0xb0a99c, 0x8f9aa0, 0xc9c1b0, 0x7f8c94 } };
    towers(K, { z.r, z.hi, z.tower, z.towers / 2 }, 0.30f * z.r);
    K.grid(0.90f * z.r, 0.225f, 0.040f, 0, 0x7d7a72, 0.9f, [&](float x, float y, float w, float d, float e, float t) {
        K.block(x, y, w, d, e, t, P, 3, z.hi * 1.15f); });
    for (const auto& f : std::initializer_list<std::array<float, 4>>{ { 0.95f, -0.32f, 0.10f, 0.13f }, { -0.95f, 0.30f, 0.10f, 0.12f }, { 0.42f, 0.95f, 0.13f, 0.07f }, { -0.45f, -0.95f, 0.13f, 0.07f } })
    {
        const float x = f[0] * z.r, y = f[1] * z.r;
        if (!K.free(x, y, 0.09f))
            continue;
        K.rect(x, y, f[2] + 0.03f, f[3] + 0.03f, 0, hex(0xa8a49a), 1);
        opts o; o.roof = hex(0xb9bcbc); o.wall = hex(0x9aa2a6);
        K.box(x, y, f[2], f[3], 0.07f, o);
        K.take(x, y, 0.12f);
    }
    const greens G = greens_of(K.land.set);
    K.trees(static_cast<int>(26 * G.many), 0.98f, 0.024f, 0.036f, G.tree, G.tree, 0.8f * z.r);
    K.p.clear = 0.92f * z.r;
}

// ---- Which town stands on which ground -------------------------------------------

inline bool airless(std::uint8_t set) { return set == sets::k_craters || set == sets::k_nodules; }

inline void settle(plan& p, const country& land, int scale, std::uint32_t seed)
{
    kit K(p, land, seed);
    const int   look = static_cast<int>(K.R() * 12.0f);
    const float r = scale <= 1 ? 0.62f : 1.0f;
    if (airless(land.set))
    {
        if (look % 3 == 0)      dome_town(K, r, scale);
        else if (look % 3 == 1) glass_streets(K, scale);
        else                    crater_town(K, scale);
        return;
    }
    if (scale >= 3)
    {
        if (land.set == sets::k_pools) // a city drains its marsh
            K.blob(0, 0, k_city[std::min(5, scale) - 3].r, 0x6f6e48, 1.0f, 0.10f, 0.05f);
        if (look % 3 == 0)      tower_heart(K, std::min(5, scale));
        else if (look % 3 == 1) green_fingers(K, std::min(5, scale));
        else                    dense_city(K, std::min(5, scale));
        return;
    }
    switch (land.set)
    {
    case sets::k_crags: case sets::k_cone: case sets::k_ash:
        return hill_town(K, r);
    case sets::k_savanna:
        return mudbrick_town(K, r);
    case sets::k_pools:
        return mound_town(K, r);
    case sets::k_snow: case sets::k_ice:
        return snow_town(K, r);
    case sets::k_oldwood: case sets::k_jungle:
        return look % 3 == 0 ? clearing_town(K, r) : look % 3 == 1 ? canopy_town(K, r) : mill_street(K, r);
    case sets::k_mesas: case sets::k_dunes: case sets::k_salt: // A and B are the good ones; a camp is rare
        return look < 5 ? stone_town(K, r) : look < 10 ? walled_oasis(K, r) : camp_town(K, r);
    default:
        return scale >= 2 ? county_town(K) : look % 2 ? market_cross(K, r) : green_village(K, r);
    }
}

// ---- Buildings ------------------------------------------------------------------

/// The ruled building looks. none: the type keeps its own silhouette.
enum class work : std::uint8_t
{
    none, pit, farm, brick_works, sheds, smelter, cooling, panels, turbines,
    // BL-1955: the remaining types (town_works.hpp)
    quarry, oil, water, timber, plantation, peat, trapping,
    fuel, construction, chemical, refinery, computers, fabrication, fusion,
    port, launchpad, depot, market, rail, astro,
    research, school, university, centre_works,
    base, airbase, bunker, silo, battery,
};

inline void open_pit(kit& K)
{
    K.blob(0, 0.05f, 0.74f, 0xa5835f, 0.9f, 0.08f, 0.04f);
    const float r = 0.50f, cx = -0.12f;
    K.dig(cx, 0, r, 0.30f, 6);
    for (int i = 0; i < 6; ++i) // the benches, each a lit tread and a dark face
    {
        const float k = r * (1 - i / 6.0f * 0.78f);
        K.blob(cx, 0, k, i % 2 ? 0x7d5c40 : 0x6d4f38, 1, 0.0f, 0.004f, 1, 0.9f);
        K.blob(cx, 0, k - 0.022f, i % 2 ? 0xb08a62 : 0x9d7852, 1, 0.0f, 0.004f, 1, 0.9f);
    }
    const path way = K.smooth({ { 0.30f, 0.20f }, { 0.12f, 0.36f }, { -0.16f, 0.34f }, { -0.36f, 0.18f }, { -0.34f, -0.06f }, { -0.18f, -0.14f } });
    for (std::size_t i = 0; i + 1 < way.size(); ++i)
        K.line(way[i], way[i + 1], 0.035f, hex(0xc0a078), 0.9f);
    for (const auto& h : std::initializer_list<std::pair<vec, col>>{ { { 0.56f, -0.36f }, 0x8c5a3c }, { { 0.72f, -0.18f }, 0x96643f }, { { -0.58f, 0.50f }, 0x7d6a58 } })
        K.heap(h.first.x, h.first.y, 0.14f, 0.10f, h.second);
    opts o; o.roof = hex(0x9aa0a2); o.wall = hex(0x8a6a4a); o.st = 0.05f;
    K.box(0.60f, 0.10f, 0.09f, 0.06f, 0.10f, o);
    K.beam({ 0.51f, 0.08f }, 0.09f, { 0.28f, -0.02f }, 0.02f, 0.014f, hex(0x6f7478), 0.006f);
    K.beam({ 0.66f, 0.06f }, 0.10f, { 0.72f, -0.14f }, 0.12f, 0.010f, hex(0x6f7478));
    o.roof = hex(0xd9d5c8); o.wall = hex(0xb9a888); o.st = 0.034f;
    for (int i = 0; i < 5; ++i)
        K.box(-0.2f + i * 0.10f, 0.60f, 0.04f, 0.025f, 0.034f, o);
    o.rot = 0.3f; o.roof = hex(0xd9a03c); o.wall = hex(0xc98f30); o.st = 0;
    for (const vec v : { vec{ 0.40f, 0.28f }, vec{ 0.52f, 0.36f } })
        K.box(v.x, v.y, 0.022f, 0.014f, 0.022f, o);
}

inline void farmstead(kit& K)
{
    K.blob(0, 0, 0.26f, 0xa3926c, 0.9f);
    opts o; o.rot = 0.1f; o.roof = hex(0x6b6762); o.wall = hex(0x8c3f30);
    K.gable(-0.10f, -0.10f, 0.13f, 0.06f, 0.07f, 0.07f, o);
    o.roof = hex(0x77706a); K.gable(0.14f, -0.04f, 0.05f, 0.10f, 0.05f, 0.05f, o);
    K.house(-0.12f, 0.13f, 0.1f, red(), 1.4f, 2, 0.036f, 0);
    K.silo(0.05f, -0.15f, 0.034f, 0.17f); K.silo(-0.30f, -0.10f, 0.034f, 0.15f);
    K.orchard(0.50f, 0.06f, 5, 5, 0.1f);
    K.edged(-0.48f, 0.16f, 0.16f, 0.14f, 0.1f, 0x8c9a4c, 0x6d5236);
    o.roof = hex(0xe6e0d0); o.wall = hex(0x6d5a48);
    for (int i = 0; i < 10; ++i)
    { o.rot = K.rr(0, 3); K.box(-0.48f + K.rr(-0.13f, 0.13f), 0.16f + K.rr(-0.1f, 0.1f), 0.010f, 0.005f, 0.012f, o); }
    K.take(0, 0, 0.3f); K.take(-0.48f, 0.16f, 0.18f);
    K.trees(20, 0.66f, 0.03f, 0.05f, t_round, t_round, 0.4f);
}

inline void grain_estate(kit& K)
{
    K.rect(0.02f, -0.04f, 0.62f, 0.24f, 0, hex(0xa8a08a), 0.95f);
    for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 5; ++i)
            K.cyl(-0.46f + i * 0.115f, -0.14f + j * 0.115f, 0.05f, 0.19f, 2, 0.035f, hex(0xb9bcba), hex(0xc8cac6));
    opts o; o.roof = hex(0x9aa0a2); o.wall = hex(0xa8aeb0); K.box(0.16f, -0.08f, 0.05f, 0.05f, 0.34f, o);
    K.beam({ -0.46f, -0.14f }, 0.235f, { 0.16f, -0.10f }, 0.30f, 0.009f, hex(0x8a8f92));
    o.roof = hex(0xb4bcc0); o.wall = hex(0x9aa89a);
    for (int i = 0; i < 3; ++i) K.gable(0.40f, -0.16f + i * 0.11f, 0.16f, 0.045f, 0.05f, 0.025f, o);
    o.roof = hex(0x4f7a3c); o.wall = hex(0x3f6a30);
    for (int j = 0; j < 3; ++j) K.box(-0.1f + j * 0.09f, 0.12f, 0.03f, 0.014f, 0.022f, o);
}

inline void watered_circles(kit& K)
{
    int i = 0;
    for (const auto& f : std::initializer_list<std::pair<std::array<float, 3>, col>>{ { { -0.42f, -0.22f, 0.26f }, 0x6f8a3c }, { { 0.12f, -0.34f, 0.23f }, 0x8a9a44 }, { { -0.28f, 0.38f, 0.24f }, 0x5f7a34 }, { { 0.56f, -0.08f, 0.20f }, 0x9a9a4c } })
    {
        const float x = f.first[0], y = f.first[1], r = f.first[2], a = 1.7f * i++;
        for (int k = 6; k > 0; --k)
        {
            K.blob(x, y, r * k / 6, f.second, 1, 0, 0.003f);
            if (k > 1)
            { K.blob(x, y, r * (k - 1) / 6 + 0.005f, f.second, 1, 0, 0.002f); K.p.ground.back().c = tint(f.second, 0.72f); }
        }
        K.beam({ x, y }, 0.035f, { x + std::cos(a) * r, y + std::sin(a) * r }, 0.035f, 0.005f, hex(0xd8dcdc));
    }
    opts o; o.roof = hex(0xc6dcdc); o.wall = hex(0xa9c4c6); o.eave = 0;
    for (int j = 0; j < 4; ++j)
        for (int k = 0; k < 2; ++k)
            K.gable(0.22f + k * 0.27f, 0.26f + j * 0.085f, 0.12f, 0.034f, 0.035f, 0.025f, o);
    K.cyl(0.03f, 0.28f, 0.05f, 0.10f, 2, 0.02f, hex(0xe4e0d4), hex(0xd4cfc0));
}

inline void brick_works(kit& K)
{
    K.blob(0, 0, 0.56f, 0x857c68, 0.95f, 0.08f, 0.04f, 1, 0.7f);
    K.saw(-0.12f, -0.08f, 0.28f, 0.12f, 0.09f, 6, 0);
    opts o; o.roof = hex(0x6f6660); o.wall = hex(0x8a5a48); o.st = 0.04f; o.rim = 0.01f;
    K.box(0.28f, -0.06f, 0.08f, 0.14f, 0.16f, o);
    K.stack(-0.46f, -0.14f, 0.42f, 0.028f); K.stack(-0.46f, -0.02f, 0.38f, 0.026f);
    o.roof = hex(0x6f6d6a); o.wall = hex(0x9a6a54); K.gable(-0.14f, 0.14f, 0.16f, 0.05f, 0.06f, 0.04f, o);
    o.st = 0; o.rim = 0; o.wall = hex(0x77583e);
    for (int i = 0; i < 5; ++i) { o.roof = hex(K.pick({ 0x8a6a48, 0x9c8058 })); K.box(0.14f + i * 0.06f, 0.17f, 0.022f, 0.03f, 0.02f, o); }
}

inline void shed_yard(kit& K)
{
    K.edged(0, 0, 0.64f, 0.38f, 0, 0xb3a584, 0x7d705a);
    opts o; o.eave = 0.002f;
    for (int i = 0; i < 3; ++i)
    { o.roof = hex(i == 1 ? 0xb4bcc0 : 0xc4c8c6); o.wall = hex(i == 1 ? 0x9aa4a8 : 0x6f8a96); K.gable(-0.36f + i * 0.30f, -0.16f, 0.13f, 0.17f, 0.10f, 0.03f, o); }
    o.roof = hex(0xd6d2c8); o.wall = hex(0xc9c1b0); o.st = 0.04f; K.box(-0.40f, 0.18f, 0.10f, 0.05f, 0.08f, o);
    o.st = 0;
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 6; ++i)
            if (K.R() < 0.85f)
            {
                o.roof = hex(K.pick({ 0xb0523a, 0x3f6a8a, 0xc98f30, 0x8a9a8a })); o.wall = hex(K.pick({ 0x9c4632, 0x355c7a }));
                K.box(i * 0.085f, 0.12f + j * 0.06f, 0.036f, 0.018f, K.R() < 0.33f ? 0.06f : 0.03f, o);
            }
    for (int i = 0; i < 2; ++i) K.silo(0.54f, -0.24f + i * 0.12f, 0.045f, 0.14f);
}

inline void smelter(kit& K)
{
    K.blob(0, 0, 0.58f, 0x75685a, 0.95f, 0.1f);
    K.blob(-0.50f, 0.20f, 0.13f, 0x2f2a28, 0.9f);
    opts o; o.roof = hex(0x5c5550); o.wall = hex(0x7a4a3a); o.st = 0.06f; o.rim = 0.01f;
    K.box(-0.10f, -0.10f, 0.22f, 0.09f, 0.17f, o);
    for (int i = 0; i < 3; ++i)
    {
        K.stack(-0.26f + i * 0.14f, -0.26f, 0.46f - i * 0.04f, 0.026f, 0x6d4234);
        K.cyl(-0.24f + i * 0.15f, 0.10f, 0.05f, 0.13f, 3, 0, hex(0x1c1a19), hex(0x8a5038), 0.036f);
        K.beam({ -0.24f + i * 0.15f, 0.05f }, 0.12f, { -0.24f + i * 0.15f, -0.02f }, 0.15f, 0.010f, hex(0x6f5a4c));
    }
    K.heap(0.40f, -0.14f, 0.15f, 0.11f, 0x8c5a3c); K.heap(0.46f, 0.10f, 0.12f, 0.08f, 0x3f3a38);
    K.beam({ 0.12f, -0.10f }, 0.15f, { 0.36f, -0.14f }, 0.10f, 0.012f, hex(0x6f6a64));
    o.roof = hex(0x8a8478); o.wall = hex(0x9a8a74); o.st = 0.04f; o.rim = 0; K.gable(0.16f, 0.22f, 0.10f, 0.045f, 0.05f, 0.03f, o);
}

inline void cooling_towers(kit& K)
{
    K.blob(0, 0, 0.58f, 0x8f8a78, 0.95f, 0.07f, 0.04f, 1, 0.8f);
    for (const float y : { -0.16f, 0.14f })
    {
        K.cyl(-0.34f, y, 0.125f, 0.20f, 0, 0, hex(0xc9c4b8), hex(0xcfcabe), 0.082f, 0, 24);
        K.cyl(-0.34f, y, 0.082f, 0.10f, 3, 0, hex(0x1c1a19), hex(0xcfcabe), 0.095f, 0.20f, 24);
    }
    opts o; o.roof = hex(0x8f979b); o.wall = hex(0xa8aeb0); o.st = 0.06f; o.rim = 0.01f; K.box(0.08f, -0.10f, 0.18f, 0.08f, 0.15f, o);
    o.roof = hex(0xa4a8a8); o.wall = hex(0x8f979b); o.st = 0.04f; o.rim = 0; K.box(0.14f, 0.06f, 0.10f, 0.05f, 0.08f, o);
    K.stack(0.34f, -0.14f, 0.52f, 0.024f, 0xc2b8aa);
    K.heap(0.44f, 0.10f, 0.14f, 0.08f, 0x2f2c2a);
    K.beam({ 0.40f, 0.04f }, 0.05f, { 0.24f, -0.08f }, 0.14f, 0.010f, hex(0x6f7478));
    for (int i = 0; i < 2; ++i) K.lattice(0.04f + i * 0.46f, 0.36f + i * 0.03f, 0.03f, 0.24f, 0.006f, 0x8a8f92, 4);
}

inline void panel_field(kit& K)
{
    K.rect(0, -0.04f, 0.72f, 0.44f, 0, hex(0xa89a70), 0.55f);
    for (int j = 0; j < 8; ++j)
        for (int i = 0; i < 9; ++i)
        {
            if (i == 4 || j == 4)
                continue;
            const float x = -0.62f + i * 0.155f, y = -0.40f + j * 0.102f;
            K.beam({ x - 0.068f, y }, 0.024f, { x + 0.068f, y }, 0.024f, 0.030f, hex((i + j) % 2 ? 0x2b3c5c : 0x32456a), 0.003f);
        }
    opts o; o.roof = hex(0xe4e0d4); o.wall = hex(0xd4cfc0); o.st = 0.04f; K.box(0, 0, 0.05f, 0.035f, 0.05f, o);
    o.roof = hex(0xe9e6dc); o.wall = hex(0xc4c0b4); o.st = 0;
    for (int i = 0; i < 4; ++i) K.box(-0.5f + i * 0.33f, 0.012f, 0.03f, 0.016f, 0.03f, o);
}

inline void turbine_ridge(kit& K)
{
    const vec at[8] = { { -0.66f, 0.02f }, { -0.42f, -0.30f }, { -0.10f, 0.02f }, { 0.20f, -0.32f }, { 0.48f, -0.02f }, { 0.68f, -0.30f }, { -0.34f, 0.42f }, { 0.28f, 0.44f } };
    const path track = K.smooth({ at[0], at[1], at[2], at[3], at[4], at[7], at[6] });
    for (std::size_t i = 0; i + 1 < track.size(); ++i)
        K.line(track[i], track[i + 1], 0.022f, hex(0xa39a86), 0.8f);
    int i = 0;
    for (const vec& v : at)
    {
        K.blob(v.x, v.y, 0.05f, 0xa8a290, 0.9f, 0.05f, 0.01f);
        K.cyl(v.x, v.y, 0.013f, 0.42f, 0, 0, hex(0xe9ecee), hex(0xe9ecee), 0.007f, 0, 8);
        opts o; o.z0 = 0.415f; o.roof = hex(0xe9ecee); o.wall = hex(0xd8dcde); K.box(v.x, v.y + 0.012f, 0.012f, 0.022f, 0.016f, o);
        for (int k = 0; k < 3; ++k)
        {
            const float a = i * 1.1f + k * k_tau / 3;
            K.beam({ v.x, v.y + 0.038f }, 0.425f, { v.x + std::cos(a) * 0.20f, v.y + 0.038f }, 0.425f + std::sin(a) * 0.20f, 0.008f, hex(0xf4f6f7), 0.003f);
        }
        ++i;
    }
    opts o; o.roof = hex(0xdfe5ea); o.wall = hex(0x8f979b); o.st = 0.04f; K.box(0.02f, 0.20f, 0.06f, 0.035f, 0.045f, o);
}

#include "ui/town_works.hpp"

/// A building's plan about (@p ox, @p oy) at @p k of its size: where a road leaves it room.
inline void raise(plan& p, const country& land, work w, std::uint32_t seed, float ox, float oy, float k)
{
    const country none{ land.set, {} };
    kit K(p, none, seed);
    if (land.set == sets::k_pools) // works in a marsh stand on made ground
        K.blob(0, 0, 0.76f, 0x66683c, 1.0f, 0.10f, 0.05f, 1.0f, 0.82f);
    const bool dry = land.set == sets::k_dunes || land.set == sets::k_mesas || land.set == sets::k_salt || airless(land.set);
    switch (w)
    {
    case work::pit:         open_pit(K); break;
    case work::farm:        dry ? watered_circles(K) : K.R() < 0.5f ? farmstead(K) : grain_estate(K); break;
    case work::brick_works: brick_works(K); break;
    case work::sheds:       shed_yard(K); break;
    case work::smelter:     smelter(K); break;
    case work::cooling:     cooling_towers(K); break;
    case work::panels:      panel_field(K); break;
    case work::turbines:    turbine_ridge(K); break;
    case work::quarry:      quarry(K); break;
    case work::oil:         oil_field(K); break;
    case work::water:       waterworks(K); break;
    case work::timber:      timber_camp(K); break;
    case work::plantation:  plantation(K); break;
    case work::peat:        peat_cutting(K); break;
    case work::trapping:    trapping_lodge(K); break;
    case work::fuel:        fuel_works(K); break;
    case work::construction: construction_yard(K); break;
    case work::chemical:    chemical_works(K); break;
    case work::refinery:    refinery(K); break;
    case work::computers:   electronics_campus(K); break;
    case work::fabrication: fabrication_hall(K); break;
    case work::fusion:      fusion_station(K); break;
    case work::port:        harbour(K); break;
    case work::launchpad:   launch_site(K); break;
    case work::depot:       truck_depot(K); break;
    case work::market:      marketplace(K); break;
    case work::rail:        railway_station(K); break;
    case work::astro:       astronaut_centre(K); break;
    case work::research:    research_institute(K); break;
    case work::school:      school(K); break;
    case work::university:  university(K); break;
    case work::centre_works: centre_site(K); break;
    case work::base:        military_base(K); break;
    case work::airbase:     airbase(K); break;
    case work::bunker:      bunker_line(K); break;
    case work::silo:        missile_silos(K); break;
    case work::battery:     orbital_battery(K); break;
    case work::none:        break;
    }
    // A port is drawn with its water to the south: turn it to its sea, and step it toward the shore.
    if (w == work::port && land.sea)
    {
        int side = 0;
        while (!(land.sea >> side & 1)) ++side;
        const float h = kit::heading(side), a = h - k_quarter, c = std::cos(a), s = std::sin(a);
        const float sx = 0.22f * std::cos(h), sy = 0.22f * std::sin(h);
        const auto turn = [&](float& x, float& y) { const float u = x, v = y; x = u * c - v * s + sx; y = u * s + v * c + sy; };
        for (paint& q : p.ground) { turn(q.x, q.y); turn(q.x2, q.y2); q.rot += a; }
        for (solid& q : p.solids) { turn(q.x, q.y); turn(q.x2, q.y2); q.rot += a; }
        for (pit& q : p.pits) turn(q.x, q.y);
    }
    // THE BLEND (Ben, 2026-12-21: "blend into the surrounding tiles, rather than paste directly on
    // top of them"): a yard's edge fades over a few hundredths of the tile, and the worn ground under
    // a works fades wider still, so the country runs in to meet it.
    bool worn = false;
    const paint* first_yard = nullptr;
    for (paint& q : p.ground)
    {
        if (q.kind == paint::quad)
        {
            q.feather = std::max(q.feather, std::min(0.16f, 0.5f * std::min(q.hw, q.hd)));
            if (!first_yard && q.hw > 0.3f && q.hd > 0.2f)
                first_yard = &q;
        }
        else if (q.kind == paint::blob && std::max(q.hw, q.hd) > 0.4f)
        {
            q.feather = std::max(q.feather, 0.16f);
            worn = true;
        }
    }
    if (!worn && first_yard) // a yard on open ground: worn ground runs out from it, and fades
    {
        paint q;
        q.kind = paint::blob; q.x = first_yard->x; q.y = first_yard->y;
        q.hw = first_yard->hw + 0.14f; q.hd = first_yard->hd + 0.16f;
        q.c = sets::lerp3(first_yard->c, rgb{ 128, 112, 84 }, 0.5f); q.alpha = 0.55f;
        q.rough = 0.16f; q.feather = 0.24f; q.phase = static_cast<float>(seed % 97u) * 0.1f; q.tint = 1.0f;
        p.ground.insert(p.ground.begin(), q);
    }
    const auto at = [&](float& x, float& y) { x = ox + x * k; y = oy + y * k; };
    for (paint& q : p.ground)
    { at(q.x, q.y); at(q.x2, q.y2); q.hw *= k; q.hd *= k; q.feather *= k; }
    for (solid& q : p.solids)
    {
        at(q.x, q.y); at(q.x2, q.y2);
        for (float* f : { &q.hw, &q.hd, &q.z0, &q.h, &q.rh, &q.z2, &q.w, &q.storey, &q.rim }) *f *= k;
        if (q.kind == solid::tree) q.h /= k; // a seed, not a height
        if (q.kind == solid::gable || q.kind == solid::hip) q.eave *= k;
    }
    for (pit& q : p.pits)
    { at(q.x, q.y); q.r *= k; q.deep *= k; }
    p.clear = 0.74f * k;
    p.tint = true;
    for (paint& q : p.ground) // a yard is the ground itself, worn; what is drawn on it keeps more of its own
        if (q.tint == 0.0f)
            q.tint = q.kind == paint::quad && q.hw > 0.12f && q.hd > 0.08f ? 1.0f : 0.5f;
}

/// How far the ground is dug down at tile-relative (x, y).
inline float dug(const std::vector<pit>& pits, float x, float y)
{
    float d = 0;
    for (const pit& q : pits)
    {
        const float u = (x - q.x) / (q.r * q.sx), v = (y - q.y) / (q.r * q.sy), e = std::hypot(u, v);
        if (e >= 1.0f)
            continue;
        const float t = (1.0f - e) / 0.78f * q.steps, whole = std::floor(t), part = std::clamp((t - whole) / 0.45f, 0.0f, 1.0f);
        d = std::max(d, q.deep * std::min(1.0f, (whole + part) / q.steps));
    }
    return d;
}

} // namespace ui::ground::towns
