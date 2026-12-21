#pragma once
// The landforms of the 3D ground (RENDERING.md § Tile sets): one mountain, one crater or one
// volcano to a run of tiles, a gorge or a fissure along its run, and wooded tables on highland.
//
// Read by the bake, for the colour, and by the ground mesh, for the height, at the same
// canonical point, so a painted cliff is where the ground falls. Pure functions of the bake
// source, which holds no form on ground that is not surveyed.

#include "ground_bake.hpp"
#include "tile_sets.hpp"

namespace ui::ground::forms
{

using sets::rgb;

enum : std::uint8_t { f_none = 0, f_table, f_mountain, f_canyon, f_crater, f_rift };

constexpr float k_rise_max = 1.45f;  ///< No form raises the ground higher than this,
constexpr float k_rise_min = -0.80f; ///< nor sinks it lower.

struct relief
{
    float rise = 0.0f;  ///< Added to the ground's height, canonical units.
    float ease = 1.0f;  ///< 0 beside a road or a river: steep ground gives way to it.
    /// The rivers' share alone: a cliff between level tiles gives way to a river, and a road
    /// crosses one on a viaduct (RENDERING.md § Routes as built things, Ben 2026-12-21).
    float wet_ease = 1.0f;
    float bare = 0.0f;  ///< How far a form keeps its ground clear of what grows there.
    float wood = 0.0f;  ///< The share of places a table's woods stand on.
    int   look = 0;     ///< The look of the table they stand on.
    rgb   c;            ///< The form's own colour...
    float w = 0.0f;     ///< ...and how far it covers the ground's.
    float glow = 0.0f;  ///< Lava: lit by itself.
};

constexpr float k_s3 = 1.7320508f;

struct cell { int c, r; };
inline cell cell_at(double x, double y)
{
    const int r0 = static_cast<int>(std::lround(y / 1.5));
    cell  best{ 0, 0 };
    double bd = 1e30;
    for (int r = r0 - 1; r <= r0 + 1; ++r)
    {
        const double off = (r & 1) ? 0.5 : 0.0;
        const int    c = static_cast<int>(std::lround(x / 1.7320508075688772 - off));
        const double dx = x - 1.7320508075688772 * (c + off), dy = y - 1.5 * r;
        if (dx * dx + dy * dy < bd)
        {
            bd = dx * dx + dy * dy;
            best = { c, r };
        }
    }
    return best;
}

/// The tiles round a point: its own and the six beside it.
struct ring
{
    int   n = 0;
    int   i[7];         ///< Tile index.
    float x[7], y[7];   ///< The point, from the tile's centre.
};
inline ring ring_at(const bake_source& s, double px, double py)
{
    ring o;
    const cell q = cell_at(px, py);
    for (int k = 0; k < 7; ++k)
    {
        static constexpr int dr[7] = { 0, 0, 0, -1, -1, 1, 1 };
        const int r = q.r + dr[k];
        if (r < 0 || r >= s.gh)
            continue;
        const int odd = q.r & 1;
        const int c = k == 0 ? q.c : k == 1 ? q.c + 1 : k == 2 ? q.c - 1 : q.c - 1 + odd + ((k - 3) & 1);
        o.i[o.n] = r * s.gw + ((c % s.gw) + s.gw) % s.gw;
        o.x[o.n] = static_cast<float>(px - 1.7320508075688772 * (c + ((r & 1) ? 0.5 : 0.0)));
        o.y[o.n] = static_cast<float>(py - 1.5 * r);
        ++o.n;
    }
    return o;
}

inline constexpr float k_side_x[6] = { 0.8660254f, 0.4330127f, -0.4330127f, -0.8660254f, -0.4330127f, 0.4330127f };
inline constexpr float k_side_y[6] = { 0.0f, -0.75f, -0.75f, 0.0f, 0.75f, 0.75f };

inline float seg_d2(float x, float y, float ax, float ay, float bx, float by)
{
    const float ex = bx - ax, ey = by - ay, l2 = ex * ex + ey * ey;
    const float t = l2 > 1e-8f ? std::clamp(((x - ax) * ex + (y - ay) * ey) / l2, 0.0f, 1.0f) : 0.0f;
    const float dx = x - ax - t * ex, dy = y - ay - t * ey;
    return dx * dx + dy * dy;
}
/// Squared distance from a tile-relative point to the lines from its middle to the sides in @p bits.
inline float spokes_d2(float x, float y, std::uint8_t bits)
{
    float d = 1e9f;
    for (int k = 0; k < 6; ++k)
        if (bits & (1u << k))
            d = std::min(d, seg_d2(x, y, 0.0f, 0.0f, k_side_x[k], k_side_y[k]));
    return d;
}

/// How far steep ground gives way to the roads and rivers round a point: 0 on them, 1 clear.
inline float ease_at(const bake_source& s, const ring& o, float* wet = nullptr)
{
    float river = 1e9f, road = 1e9f;
    for (int k = 0; k < o.n; ++k)
    {
        const std::size_t i = static_cast<std::size_t>(o.i[k]);
        if (const std::uint8_t bits = static_cast<std::uint8_t>(s.river_in[i] | s.river_out[i]))
            river = std::min(river, spokes_d2(o.x[k], o.y[k], bits));
        if (i < s.route_first.size() && s.road[i] != 0)
            for (int q = 0; q < s.route_count[i]; ++q)
            {
                const route_piece& p = s.route_pieces[static_cast<std::size_t>(s.route_first[i] + q)];
                if ((p.tier & 0x80u) || o.x[k] < p.bx0 - 0.7f || o.x[k] > p.bx1 + 0.7f || o.y[k] < p.by0 - 0.7f || o.y[k] > p.by1 + 0.7f)
                    continue;
                for (int j = 0; j + 3 < route_piece::k_pts; j += 3)
                    road = std::min(road, seg_d2(o.x[k], o.y[k], p.x[j], p.y[j], p.x[j + 3], p.y[j + 3]));
            }
    }
    const float a = river < 0.8f ? sets::step3(0.28f, 0.85f, std::sqrt(river)) : 1.0f;
    if (wet)
        *wet = a;
    return road < 0.5f ? a * sets::step3(0.10f, 0.65f, std::sqrt(road)) : a;
}

/// A group whose middle is the seat of the run @p tile belongs to: what a volcano or a salt
/// lake, of which a run has one, is laid out round.
inline sets::group seat_group(const bake_source& s, int tile, double px, double py)
{
    const int    seat = s.seat[static_cast<std::size_t>(tile)] >= 0 ? s.seat[static_cast<std::size_t>(tile)] : tile;
    const int    r = seat / s.gw, c = seat % s.gw;
    const double period = 1.7320508075688772 * s.gw;
    double dx = px - 1.7320508075688772 * (c + ((r & 1) ? 0.5 : 0.0));
    dx -= period * std::round(dx / period);
    sets::group g;
    g.x = static_cast<float>(dx);
    g.y = static_cast<float>(py - 1.5 * r);
    g.seed = sets::cell_hash(c, r, 0x5EA7u);
    g.look = s.seat_look[static_cast<std::size_t>(tile)];
    g.size = static_cast<float>(s.seat_n[static_cast<std::size_t>(tile)]);
    const float a = 6.2831853f * sets::unit(sets::mix32(g.seed));
    g.ca = std::cos(a);
    g.sa = std::sin(a);
    return g;
}
/// The spot a tile's set is read at: its group's, or its run's where a run has one form.
inline sets::spot spot_for(const bake_source& s, std::uint8_t kind, int tile, const sets::spot& shared, double px, double py)
{
    if (!sets::one_form(kind) || s.seat.empty())
        return shared;
    sets::spot o;
    o.a = seat_group(s, tile, px, py);
    o.a.ease = shared.a.ease;
    return o;
}

inline void cover_with(relief& o, const rgb& c, float w)
{
    if (w <= 0.0f)
        return;
    const float keep = o.w * (1.0f - w), all = keep + w;
    o.c = sets::lerp3(o.c, c, all > 0.0f ? w / all : 1.0f);
    o.w = all;
}

struct rock_look { rgb a, b; };
inline constexpr rock_look k_rock[sets::k_looks] = { { { 84, 82, 80 }, { 142, 137, 130 } }, { { 104, 70, 52 }, { 160, 118, 86 } },
                                                     { { 78, 80, 87 }, { 134, 136, 141 } }, { { 106, 92, 68 }, { 156, 139, 108 } } };
inline constexpr rock_look k_gorge[sets::k_looks] = { { { 112, 60, 40 }, { 150, 112, 76 } }, { { 96, 82, 60 }, { 142, 126, 96 } },
                                                      { { 98, 54, 44 }, { 132, 86, 62 } }, { { 78, 72, 62 }, { 126, 116, 96 } } };

/// Everything the landforms do at canonical (@p px, @p py). @p paint asks for the colour too.
/// @p tables false leaves the highland's tables out: ground that stands level to a tile.
inline relief relief_at(const bake_source& s, double px, double py, bool paint, bool tables = true)
{
    using namespace sets;
    relief o;
    if (s.near_form.empty() || s.gw <= 0)
        return o;
    const cell q0 = cell_at(px, py);
    if (q0.r < 0 || q0.r >= s.gh)
        return o;
    const std::size_t own = static_cast<std::size_t>(q0.r) * s.gw + ((q0.c % s.gw) + s.gw) % s.gw;
    const std::uint8_t near = s.near_form[own];
    const bool routed = (near & 2u) || (own < s.near_route.size() && (s.near_route[own] & 1u));
    if (near == 0 && !routed)
        return o;
    const ring R = ring_at(s, px, py);
    if (routed)
        o.ease = ease_at(s, R, &o.wet_ease);
    if (!(near & 1u))
        return o;

    // ---- Highland: wooded tables.
    float tab = 0.0f, all = 0.0f;
    for (int k = 0; tables && k < R.n; ++k)
    {
        const float d = 2.25f - R.x[k] * R.x[k] - R.y[k] * R.y[k];
        if (d <= 0.0f)
            continue;
        all += d * d;
        if (s.form[static_cast<std::size_t>(R.i[k])] == f_table)
            tab += d * d;
    }
    if (tab > 0.0f)
    {
        const spot  sp = spot_at(s.gw, px, py);
        const group& g = sp.a;
        const auto  lie = [](const group& q) { return fbm(q.x * 0.36f, q.y * 0.36f, q.seed + 221u, 3); };
        const float f = (0.5f * step3(0.15f, 0.95f, tab / all) + 0.5f * (sp.t > 0.0f ? mixf(lie(g), lie(sp.b), sp.t) : lie(g)))
                      * mixf(0.55f, 1.0f, o.ease);
        const float m1 = step3(0.50f, 0.535f, f), m2 = step3(0.80f, 0.825f, f);
        o.rise += 0.21f * m1 + 0.16f * m2;
        o.look = g.look;
        // Trees stand along the brinks and at the cliffs' feet.
        o.wood = 0.62f * std::max(step3(0.535f, 0.55f, f) * step3(0.62f, 0.57f, f), step3(0.825f, 0.84f, f) * step3(0.92f, 0.86f, f))
               * step3(0.35f, 0.55f, noise(g.x * 2.3f, g.y * 2.3f, g.seed + 223u));
        const float face = std::min(1.0f, 4.0f * std::max(m1 * (1.0f - m1), m2 * (1.0f - m2)));
        o.bare = face;
        if (paint && face > 0.0f)
        {
            const rock_look& L = k_rock[g.look];
            const float bed = noise(o.rise * 34.0f, 0.4f * (g.x + g.y), g.seed + 225u);
            cover_with(o, scale(lerp3(L.a, L.b, bed), 0.95f + 0.4f * noise(g.x * 14.0f, g.y * 14.0f, g.seed + 227u)), 0.6f * face);
        }
    }

    // ---- Mountain and crater: one to a run.
    int done[7], nd = 0;
    for (int k = 0; k < R.n; ++k)
    {
        const std::size_t t = static_cast<std::size_t>(R.i[k]);
        const std::uint8_t lf = s.form[t];
        if (lf != f_mountain && lf != f_crater)
            continue;
        const int seat = s.form_seat[t];
        bool seen = false;
        for (int j = 0; j < nd; ++j)
            seen = seen || done[j] == seat;
        if (seen)
            continue;
        done[nd++] = seat;
        float near_d2 = 1e9f;
        for (int j = k; j < R.n; ++j)
            if (s.form_seat[static_cast<std::size_t>(R.i[j])] == seat && s.form[static_cast<std::size_t>(R.i[j])] == lf)
                near_d2 = std::min(near_d2, R.x[j] * R.x[j] + R.y[j] * R.y[j]);
        const int    sr = seat / s.gw, sc = seat % s.gw, look = s.form_look[t];
        const double period = 1.7320508075688772 * s.gw;
        double dx = px - 1.7320508075688772 * (sc + ((sr & 1) ? 0.5 : 0.0));
        dx -= period * std::round(dx / period);
        const float x = static_cast<float>(dx), y = static_cast<float>(py - 1.5 * sr);
        const std::uint32_t seed = cell_hash(sc, sr, 0x3F0u + lf);
        const float n = static_cast<float>(s.form_n[t]);
        const float nd1 = std::sqrt(near_d2);
        if (lf == f_mountain)
        {
            const float env = step3(1.22f, 0.45f, nd1 + 0.16f * (fbm(x * 1.5f, y * 1.5f, seed + 1u, 2) - 0.5f)) * mixf(0.25f, 1.0f, o.ease);
            if (env <= 0.0f)
                continue;
            const float d = std::sqrt(x * x + y * y), inv = 1.0f / std::max(d, 0.02f);
            const float fall = std::max(0.0f, 1.0f - d / (0.95f + 0.62f * std::sqrt(n)));
            const float turn = 1.7f + 0.5f * d;
            const float spur = ridge(x * inv * turn, y * inv * turn, seed + 3u, 3);
            const float crag = ridge(x * 1.9f, y * 1.9f, seed + 7u, 4);
            const float tall = 1.0f + 0.12f * std::min(n, 3.0f);
            const float h = env * (0.06f + tall * fall * std::sqrt(fall) * (0.62f + 0.55f * spur) + 0.20f * crag);
            o.rise += h;
            const float up = step3(0.12f, 0.36f, h);
            o.bare = std::max(o.bare, up);
            if (paint)
            {
                const rock_look& L = k_rock[look];
                rgb c = scale(lerp3(L.a, L.b, 0.6f * crag + 0.4f * spur), 1.0f + 0.45f * fbm(x * 7.0f, y * 7.0f, seed + 11u, 3));
                const float line = look & 1 ? 0.95f : 0.56f;
                c = lerp3(c, { 206, 209, 212 }, step3(line, line + 0.12f, h + 0.30f * (fbm(x * 3.2f, y * 3.2f, seed + 13u, 3) - 0.5f)));
                cover_with(o, c, up);
            }
        }
        else
        {
            const float rad = std::min(1.45f, 0.50f + 0.28f * std::sqrt(n));
            const float d = std::sqrt(x * x + y * y), r = d + 0.16f * rad * (fbm(x * 1.6f, y * 1.6f, seed + 1u, 2) - 0.5f), u = r / rad;
            const float env = step3(1.75f, 1.0f, nd1);
            if (u > 2.0f || env <= 0.0f)
                continue;
            const float lip = u < 1.0f ? 1.0f : std::exp(-(u - 1.0f) * 5.5f);
            const float wall = step3(0.42f, 1.0f, u);
            float h = u < 1.0f ? mixf(-0.36f, 0.24f, wall) : 0.24f * lip;
            if (u < 1.0f && u > 0.5f)
                h += 0.030f * std::sin(u * 44.0f);
            if (look == 0 || look == 2)
                h += 0.26f * step3(0.26f, 0.02f, u) * (0.7f + 0.5f * ridge(x * 4.0f, y * 4.0f, seed + 3u, 2));
            o.rise = mixf(o.rise, 0.0f, env * step3(1.5f, 1.0f, u)) + h * rad * env * mixf(0.35f, 1.0f, u < 1.0f ? 1.0f : o.ease);
            o.bare = std::max(o.bare, step3(1.25f, 1.02f, u));
            if (paint)
            {
                const rock_look& L = k_rock[look];
                rgb c = lerp3(L.a, L.b, 0.25f + 0.75f * wall * step3(1.5f, 1.0f, u));
                c = scale(c, 0.80f + 0.36f * fbm(x * 7.0f, y * 7.0f, seed + 5u, 3));
                if (u > 0.5f && u < 1.0f)
                    c = scale(c, 1.0f + 0.14f * std::sin(u * 44.0f + 1.2f));
                if (look & 1)
                    c = lerp3(c, { 36, 32, 32 }, 0.85f * step3(0.52f, 0.46f, u)); // a dark lava floor
                cover_with(o, c, env * step3(1.55f, 1.02f, u));
            }
        }
    }

    // ---- Canyon and rift: along the run.
    float dc = 1e9f, dr = 1e9f;
    int   tc = -1, tr = -1;
    bool  cut = false;
    for (int k = 0; k < R.n; ++k)
        cut = cut || s.form[static_cast<std::size_t>(R.i[k])] == f_canyon || s.form[static_cast<std::size_t>(R.i[k])] == f_rift;
    if (!cut)
        return o;
    // The course wanders off the lines between the tiles' middles.
    const spot  sp = spot_at(s.gw, px, py);
    const group& g = sp.a;
    const auto  stray = [&](std::uint32_t salt) {
        const auto one = [salt](const group& q) { return fbm(q.x * 0.95f, q.y * 0.95f, q.seed + salt, 2) - 0.5f; };
        return 1.15f * (sp.t > 0.0f ? mixf(one(g), one(sp.b), sp.t) : one(g));
    };
    const float wx = stray(237u), wy = stray(239u);
    for (int k = 0; k < R.n; ++k)
    {
        const std::size_t t = static_cast<std::size_t>(R.i[k]);
        const std::uint8_t lf = s.form[t];
        if (lf != f_canyon && lf != f_rift)
            continue;
        std::uint8_t bits = static_cast<std::uint8_t>(s.river_in[t] | s.river_out[t]);
        const bool   river = lf == f_canyon && bits != 0;
        if (!river)
            bits = s.form_links[t];
        if (bits == 0)
            bits = static_cast<std::uint8_t>(9u << (cell_hash(R.i[k] % s.gw, R.i[k] / s.gw, 0xA7u) % 3u)); // across, along one axis
        // A river keeps the course it is painted on.
        const float d = river ? spokes_d2(R.x[k], R.y[k], bits) : spokes_d2(R.x[k] + wx, R.y[k] + wy, bits);
        if (lf == f_canyon ? d < dc : d < dr)
        {
            (lf == f_canyon ? dc : dr) = d;
            (lf == f_canyon ? tc : tr) = static_cast<int>(t);
        }
    }
    if (tc >= 0 || tr >= 0)
    {
        const auto  wander = [](const group& q) { return fbm(q.x * 2.4f, q.y * 2.4f, q.seed + 231u, 4) - 0.5f; };
        const float rough = sp.t > 0.0f ? mixf(wander(g), wander(sp.b), sp.t) : wander(g);
        if (tc >= 0 && dc < 1.0f)
        {
            const std::size_t t = static_cast<std::size_t>(tc);
            const bool  river = (s.river_in[t] | s.river_out[t]) != 0;
            const float d = std::max(0.0f, std::sqrt(dc) + 0.24f * rough * step3(0.02f, 0.2f, std::sqrt(dc)));
            const float x = step3(0.07f, 0.62f, d);
            // Five steps from the bed to the brink.
            const float st = x * 5.0f, fl = static_cast<float>(ifl(st)), up = std::min(1.0f, (fl + step3(0.45f, 1.0f, st - fl)) / 5.0f);
            const float h = -0.62f * (1.0f - up);
            o.rise = mixf(o.rise, 0.0f, 1.0f - up) + h;
            o.bare = std::max(o.bare, step3(1.0f, 0.97f, up));
            if (paint && up < 1.0f)
            {
                const rock_look& L = k_gorge[s.form_look[t]];
                const float bed = rnd(ifl(h * 30.0f + 0.5f * rough), 3, 0x6027u);
                rgb c = scale(lerp3(L.a, L.b, bed), (0.80f + 0.36f * noise(g.x * 12.0f, g.y * 12.0f, g.seed + 233u)) * mixf(0.72f, 1.0f, up));
                if (!river && d < 0.045f)
                    c = { 38, 76, 78, 1.0f };
                cover_with(o, c, step3(1.0f, 0.97f, up));
            }
        }
        if (tr >= 0 && dr < 0.64f)
        {
            const std::size_t t = static_cast<std::size_t>(tr);
            const float d = std::max(0.0f, std::sqrt(dr) + 0.18f * rough * step3(0.02f, 0.12f, std::sqrt(dr)));
            float up = 0.0f;
            for (int k = 1; k <= 3; ++k)
                up += step3(0.075f * k, 0.075f * k + 0.05f, d) / 3.0f;
            o.rise = mixf(o.rise, 0.0f, 1.0f - up) - 0.58f * (1.0f - up);
            o.bare = std::max(o.bare, step3(0.32f, 0.28f, d));
            if (paint && up < 1.0f)
            {
                rgb c = scale(lerp3({ 48, 42, 40 }, { 116, 99, 86 }, up), 0.8f + 0.4f * noise(g.x * 13.0f, g.y * 13.0f, g.seed + 235u));
                if (d < 0.045f)
                {
                    if (s.form_look[t] & 1)
                        c = { 34, 70, 74, 1.0f };
                    else
                    {
                        c = { 250, 116, 32 };
                        o.glow = 1.0f;
                    }
                }
                cover_with(o, c, step3(1.0f, 0.93f, up));
            }
        }
    }
    return o;
}

} // namespace ui::ground::forms
