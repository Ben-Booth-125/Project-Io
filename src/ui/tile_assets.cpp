#include "ui/tile_assets.hpp"

#include "ui/png_decode.hpp"
#include "ui/tile_sets.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>

namespace ui::ground::tile_assets
{
namespace
{

constexpr const char* k_look_key[] = {
    "", "bfarm_a", "bfarm_b", "bfarm_c", "fac_a", "fac_b", "fac_c", "mine_a", "mine_b", "mine_c", "pow_a", "pow_b", "pow_c",
    "x_quarry", "x_oil", "x_water", "x_timber", "x_plantation", "x_peat", "x_trapping", "x_fuel", "x_construction",
    "x_chemical", "x_refinery", "x_computers", "x_fabrication", "x_fusion", "x_port", "x_launchpad", "x_depot",
    "x_market", "x_rail", "x_astro", "x_research", "x_school", "x_university", "x_works", "x_base", "x_airbase",
    "x_bunker", "x_silo", "x_odb" };
static_assert(sizeof(k_look_key) / sizeof(k_look_key[0]) == static_cast<std::size_t>(look::count));

/// The plot assets' file names, by tile set (tile_sets.hpp kind order).
constexpr const char* k_set_key[sets::k_kinds] = { "", "fields", "crags", "mesas", "savanna", "gullies", "oldwood", "jungle", "pools",
                                        "dunes", "salt", "cone", "ash", "nodules", "craters", "snow", "ice" };

// The image covers the building's plot (0.74 by 0.66 half-extents) out to its long half-extent, and
// a set's plot out to 0.80 so its edge fits (tools/art/road_mocks/bexport.js).
constexpr float k_building_extent = 0.74f, k_plot_extent = 0.80f;
// What a file may hold: it is input the game did not write.
constexpr int k_max_side = 1024;
constexpr std::size_t k_max_solids = 4096;
constexpr float k_max_coord = 8.0f;

bool read_file(const std::string& path, std::vector<std::uint8_t>& out)
{
    std::ifstream f(path, std::ios::binary);
    if (!f)
        return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return !out.empty();
}

/// <key>.solids: one structure_solid a line (tools/art/road_mocks/solids.mjs gives the columns).
bool read_solids(const std::string& path, std::vector<structure_solid>& out)
{
    std::ifstream f(path);
    if (!f)
        return false;
    std::string line;
    while (std::getline(f, line))
    {
        if (line.empty())
            continue;
        std::istringstream in(line);
        float v[24];
        int n = 0;
        while (n < 24 && in >> v[n])
            ++n;
        if (n != 24 || out.size() >= k_max_solids)
            return false;
        for (float x : v)
            if (!std::isfinite(x) || std::fabs(x) > 1e4f)
                return false;
        const int kind = static_cast<int>(v[0]);
        if (kind != structure_solid::box && kind != structure_solid::gable && kind != structure_solid::cyl &&
            kind != structure_solid::beam && kind != structure_solid::hip && kind != structure_solid::tree)
            return false;
        if (std::fabs(v[2]) > k_max_coord || std::fabs(v[3]) > k_max_coord)
            return false;
        structure_solid s;
        s.kind = static_cast<structure_solid::kind_t>(kind);
        s.cap = static_cast<std::uint8_t>(std::clamp(static_cast<int>(v[1]), 0, 6));
        s.x = v[2]; s.y = v[3]; s.hw = v[4]; s.hd = v[5]; s.z0 = v[6]; s.h = v[7]; s.rh = v[8];
        s.x2 = v[9]; s.y2 = v[10]; s.z2 = v[11]; s.w = v[12]; s.storey = v[13]; s.rot = v[14];
        s.eave = v[15]; s.rim = v[16]; s.sides = static_cast<std::uint8_t>(std::clamp(static_cast<int>(v[17]), 0, 64));
        for (int k = 0; k < 3; ++k)
        {
            s.roof[k] = std::clamp(v[18 + k], 0.0f, 1.0f);
            s.wall[k] = std::clamp(v[21 + k], 0.0f, 1.0f);
        }
        out.push_back(s);
    }
    return true;
}

void load(asset& a, const std::string& stem, float extent)
{
    std::vector<std::uint8_t> bytes;
    std::string err;
    if (!read_file(stem + ".png", bytes) || !ui::png_decode_rgba(bytes, a.yard.w, a.yard.h, a.yard.rgba, err) ||
        a.yard.w <= 0 || a.yard.h <= 0 || a.yard.w > k_max_side || a.yard.h > k_max_side ||
        a.yard.rgba.size() != static_cast<std::size_t>(a.yard.w) * a.yard.h * 4)
    {
        a = asset{};
        return;
    }
    if (!read_solids(stem + ".solids", a.solids))
    {
        a = asset{};
        return;
    }
    a.extent = extent;
    a.ok = true;
}

library load_all(const std::string& root)
{
    library L;
    for (int i = 1; i < static_cast<int>(look::count); ++i)
    {
        load(L.buildings[i], root + "/buildings/" + k_look_key[i], k_building_extent);
        L.loaded += L.buildings[i].ok;
    }
    for (int s = 1; s < sets::k_kinds; ++s)
    {
        load(L.plots[s], root + "/plots/plot_" + k_set_key[s], k_plot_extent);
        L.loaded += L.plots[s].ok;
    }
    return L;
}

/// Lay one asset's solids into the plan: plot units scaled by @p u, turned by (@p c, @p s), at (ox, oy).
void stand(towns::plan& p, const asset& a, float u, float c, float s, float ox, float oy, float rot)
{
    const auto at = [&](float& x, float& y) { const float X = x * u, Y = y * u; x = ox + X * c - Y * s; y = oy + X * s + Y * c; };
    for (structure_solid q : a.solids)
    {
        at(q.x, q.y);
        if (q.kind == structure_solid::beam)
            at(q.x2, q.y2);
        for (float* f : { &q.hw, &q.hd, &q.z0, &q.rh, &q.z2, &q.w, &q.storey, &q.rim })
            *f *= u;
        if (q.kind != structure_solid::tree) // a tree's h is its seed, not a height
            q.h *= u;
        if (q.kind == structure_solid::gable || q.kind == structure_solid::hip)
            q.eave *= u;
        q.rot += rot;
        p.solids.push_back(q);
    }
}

towns::paint flat(const asset& a, float u, float ox, float oy, float rot, float tint)
{
    towns::paint q;
    q.kind = towns::paint::image;
    q.x = ox; q.y = oy;
    q.hw = q.hd = a.extent * u;
    q.rot = rot;
    q.tint = tint;
    q.img = &a.yard;
    return q;
}

} // namespace

const library& shared(const std::string& root)
{
    static const library L = load_all(root);
    return L;
}

look look_of(towns::work w, std::uint8_t set, std::uint32_t seed)
{
    const bool dry = set == sets::k_dunes || set == sets::k_mesas || set == sets::k_salt || towns::airless(set);
    switch (w)
    {
    case towns::work::pit:          return look::mine_a;
    case towns::work::farm:         return dry ? look::bfarm_c : ((seed >> 9) & 1u) ? look::bfarm_a : look::bfarm_b;
    case towns::work::brick_works:  return look::fac_a;
    case towns::work::sheds:        return look::fac_b;
    case towns::work::smelter:      return look::fac_c;
    case towns::work::cooling:      return look::pow_a;
    case towns::work::panels:       return look::pow_b;
    case towns::work::turbines:     return look::pow_c;
    case towns::work::quarry:       return look::x_quarry;
    case towns::work::oil:          return look::x_oil;
    case towns::work::water:        return look::x_water;
    case towns::work::timber:       return look::x_timber;
    case towns::work::plantation:   return look::x_plantation;
    case towns::work::peat:         return look::x_peat;
    case towns::work::trapping:     return look::x_trapping;
    case towns::work::fuel:         return look::x_fuel;
    case towns::work::construction: return look::x_construction;
    case towns::work::chemical:     return look::x_chemical;
    case towns::work::refinery:     return look::x_refinery;
    case towns::work::computers:    return look::x_computers;
    case towns::work::fabrication:  return look::x_fabrication;
    case towns::work::fusion:       return look::x_fusion;
    case towns::work::port:         return look::x_port;
    case towns::work::launchpad:    return look::x_launchpad;
    case towns::work::depot:        return look::x_depot;
    case towns::work::market:       return look::x_market;
    case towns::work::rail:         return look::x_rail;
    case towns::work::astro:        return look::x_astro;
    case towns::work::research:     return look::x_research;
    case towns::work::school:       return look::x_school;
    case towns::work::university:   return look::x_university;
    case towns::work::centre_works: return look::x_works;
    case towns::work::base:         return look::x_base;
    case towns::work::airbase:      return look::x_airbase;
    case towns::work::bunker:       return look::x_bunker;
    case towns::work::silo:         return look::x_silo;
    case towns::work::battery:      return look::x_odb;
    case towns::work::none:         break;
    }
    return look::none;
}

bool raise(towns::plan& p, const towns::country& land, towns::work w, std::uint32_t seed,
           float ox, float oy, float k, float fx, float fy)
{
    const library& L = shared();
    const look lk = look_of(w, land.set, seed);
    const std::uint8_t set = land.set >= 1 && land.set < sets::k_kinds ? land.set : static_cast<std::uint8_t>(sets::k_fields);
    if (lk == look::none || !L.buildings[static_cast<int>(lk)].ok || !L.plots[set].ok)
        return false;
    // A port faces its sea and steps toward the shore; anything else faces the way it is reached.
    if (w == towns::work::port && land.sea)
    {
        int side = 0;
        while (!(land.sea >> side & 1)) ++side;
        const float h = towns::kit::heading(side);
        fx = std::cos(h); fy = std::sin(h);
        ox += 0.22f * fx; oy += 0.22f * fy;
    }
    const float n = std::hypot(fx, fy);
    if (n > 1e-6f) { fx /= n; fy /= n; } else { fx = 0.0f; fy = 1.0f; }
    // The front (+y) turned onto (fx, fy): (-sin, cos)(rot) = (fx, fy).
    const float rot = std::atan2(-fx, fy), c = std::cos(rot), s = std::sin(rot);
    const float u = k_plot_unit * k;
    const asset& plot = L.plots[set];
    const asset& b = L.buildings[static_cast<int>(lk)];
    p.ground.push_back(flat(plot, u, ox, oy, rot, 1.0f)); // the yard is the set's ground, worn
    p.ground.push_back(flat(b, u, ox, oy, rot, 0.5f));    // what is drawn on it keeps more of its own
    stand(p, plot, u, c, s, ox, oy, rot);
    stand(p, b, u, c, s, ox, oy, rot);
    p.clear = 1.0f * u; // the plot's corners: the country stands no tree inside them
    p.tint = true;
    return true;
}

// ---- The tile drawings and layers (BL-1957; Ben, 2026-12-22: "Build it all").

namespace
{
constexpr const char* k_tier_key[5] = { "", "track", "road", "hwy", "rail" };
// The canonical layouts (tools/art/road_mocks/layouts.js LAYOUTS), fewest sides first: every six-side
// mask is one of these turned and mirrored.
constexpr std::uint8_t k_layouts[13] = { 0, 1, 3, 5, 9, 7, 11, 21, 15, 23, 27, 31, 63 };
// Where each layout's plot form stands its plot (layouts.js fitPlot): centre, turn, hex units.
constexpr float k_plot_fit[13][3] = { { 0.0f, 0.0f, 0.0f }, { -0.12f, 0.0f, -1.5708f }, { -0.1559f, 0.09f, 4.1888f },
    { -0.09f, 0.1559f, 3.6652f }, { 0.0f, 0.18f, 3.1416f }, { -0.09f, 0.1559f, 3.6652f }, { 0.0f, 0.18f, 3.1416f },
    { 0.16f, 0.2771f, 2.618f }, { 0.0f, 0.18f, 3.1416f }, { 0.16f, 0.2771f, 2.618f }, { 0.16f, 0.2771f, 2.618f },
    { 0.16f, 0.2771f, 2.618f }, { 0.3984f, 0.23f, 2.0944f } };
constexpr float k_plot_s = 0.45f; // layouts.js PLOT_S: hex units a plot unit
constexpr float k_pi3 = 1.04719755f;

std::uint8_t turned(std::uint8_t m, int rot, bool flip)
{
    std::uint8_t o = 0;
    for (int k = 0; k < 6; ++k)
        if (m >> k & 1)
            o |= static_cast<std::uint8_t>(1u << (((flip ? (6 - k) % 6 : k) + rot) % 6));
    return o;
}

/// The layout a six-side mask draws with, and the turn (sides) and mirror that lay it on the tile.
bool match(std::uint8_t m, int& L, int& rot, bool& flip)
{
    for (int f = 0; f < 2; ++f)
        for (int r = 0; r < 6; ++r)
            for (int l = 0; l < 13; ++l)
                if (turned(k_layouts[l], r, f != 0) == (m & 63u))
                {
                    L = l; rot = r; flip = f != 0;
                    return true;
                }
    return false;
}

std::string two(int n) { return std::string(1, static_cast<char>('0' + n / 10)) + static_cast<char>('0' + n % 10); }

struct cache
{
    std::mutex m;
    std::map<std::string, std::unique_ptr<asset>> by_key;
    std::string root = "assets/tiles";
};
cache& the_cache() { static cache c; return c; }

/// Lay one hex layer's solids: mirror (y), then turn by @p rot, at the tile centre.
void stand_hex(towns::plan& p, const asset& a, float rot, bool flip)
{
    const float c = std::cos(rot), s = std::sin(rot);
    const auto at = [&](float& x, float& y) { const float X = x, Y = flip ? -y : y; x = X * c - Y * s; y = X * s + Y * c; };
    for (structure_solid q : a.solids)
    {
        at(q.x, q.y);
        if (q.kind == structure_solid::beam)
            at(q.x2, q.y2);
        q.rot = (flip ? -q.rot : q.rot) + rot;
        p.solids.push_back(q);
    }
}

void lay_one(towns::plan& p, const asset* a, float rot, bool flip)
{
    if (!a)
        return;
    towns::paint q;
    q.kind = towns::paint::image;
    q.hw = q.hd = a->extent;
    q.rot = rot;
    q.flip = flip;
    q.hexclip = true;
    q.img = &a->yard;
    p.ground.push_back(q);
    stand_hex(p, *a, rot, flip);
}
} // namespace

const asset* find(const std::string& key)
{
    cache& c = the_cache();
    const std::lock_guard<std::mutex> lock(c.m);
    auto it = c.by_key.find(key);
    if (it == c.by_key.end())
    {
        auto a = std::make_unique<asset>();
        const bool layer = key.rfind("gnd_", 0) != 0;
        load(*a, c.root + (layer ? "/layers/" : "/ground/") + key, 1.0f);
        it = c.by_key.emplace(key, std::move(a)).first;
    }
    return it->second->ok ? it->second.get() : nullptr;
}

bool plan_drawing(const std::uint8_t (&tiers)[6], std::uint8_t rivers, std::uint8_t set, int scale, bool works, drawing& d)
{
    d = drawing{};
    if (set < 1 || set >= sets::k_kinds)
        return false;
    for (int k = 0; k < 6; ++k)
        d.tiers[k] = tiers[k];
    const std::string sk = k_set_key[set];
    std::uint8_t all = 0, lo = 0, hi = 0;
    for (int k = 0; k < 6; ++k)
        if (tiers[k] >= 1 && tiers[k] <= 4)
        {
            all |= static_cast<std::uint8_t>(1u << k);
            lo = lo ? std::min(lo, tiers[k]) : tiers[k];
            hi = std::max(hi, tiers[k]);
        }
    int L = 0, rot = 0;
    bool flip = false;
    const auto angle = [](int r) { return -r * k_pi3; };
    if (works)
    {
        // A works stands in the plot form at its heaviest tier: its arms bend round the plot, which
        // an overlay's straight arms would cross; a river through it keeps the game's own ground.
        if (!all || (rivers & 63u) || !match(all, L, rot, flip))
            return false;
        d.ground = find("gnd_" + std::string(k_tier_key[hi]) + "_" + sk + "_" + two(L) + "_plot");
        if (!d.ground)
            return false;
        d.g_rot = angle(rot); d.g_flip = flip;
        // The plot, turned and mirrored with the drawing; the building faces the plot's front.
        const float* f = k_plot_fit[L];
        const float c = std::cos(d.g_rot), s = std::sin(d.g_rot), y = flip ? -f[1] : f[1];
        d.plot = true;
        d.bx = f[0] * c - y * s; d.by = f[0] * s + y * c;
        float fx = -std::sin(f[2]), fy = std::cos(f[2]);
        if (flip) fy = -fy;
        const float gx = fx * c - fy * s, gy = fx * s + fy * c;
        d.brot = std::atan2(-gx, gy);
        return true;
    }
    if (all && match(all, L, rot, flip))
    {
        d.ground = find("gnd_" + std::string(k_tier_key[lo]) + "_" + sk + "_" + two(L) + "_open");
        if (d.ground)
        {
            d.g_rot = angle(rot); d.g_flip = flip;
            int rl = 0, rr = 0;
            bool rf = false;
            if ((rivers & 63u) && match(rivers & 63u, rl, rr, rf))
                if ((d.river = find("riv_" + sk + "_" + two(rl))))
                {
                    d.r_rot = angle(rr); d.r_flip = rf;
                }
            // Each heavier tier's arms over the lower tier's drawing; over a river every tier's, so
            // the road crosses the water it was laid under.
            for (std::uint8_t t = d.river ? lo : static_cast<std::uint8_t>(lo + 1); t <= hi && d.n_over < 4; ++t)
            {
                std::uint8_t m = 0;
                for (int k = 0; k < 6; ++k)
                    if (tiers[k] == t)
                        m |= static_cast<std::uint8_t>(1u << k);
                int ol = 0, orot = 0;
                bool of = false;
                if (m && match(m, ol, orot, of))
                    if (const asset* o = find("ovl_" + std::string(k_tier_key[t]) + "_" + sk + "_" + two(ol)))
                    {
                        d.over[d.n_over] = o; d.o_rot[d.n_over] = angle(orot); d.o_flip[d.n_over] = of; ++d.n_over;
                    }
            }
        }
    }
    if (scale >= 1 && scale <= 5)
    {
        int tl = 0, tr = 0;
        bool tf = false;
        if (match(all, tl, tr, tf))
            if ((d.town = find("twn_" + sk + "_" + std::to_string(scale) + "_" + two(tl))))
            {
                d.t_rot = angle(tr); d.t_flip = tf;
            }
    }
    return d.ground || d.town;
}

namespace
{
/// Whether the river layer @p a, laid turned @p rot and mirrored @p flip, holds water at (x, y).
bool water_at(const asset& a, float rot, bool flip, float x, float y)
{
    const float c = std::cos(rot), s = std::sin(rot);
    float u = x * c + y * s, w = -x * s + y * c; // undo the turn
    if (flip)
        w = -w;
    const image& im = a.yard;
    const int ix = static_cast<int>((u + 1.0f) * 0.5f * im.w), iy = static_cast<int>((w + 1.0f) * 0.5f * im.h);
    if (ix < 0 || iy < 0 || ix >= im.w || iy >= im.h)
        return false;
    const std::uint8_t* q = im.rgba.data() + (static_cast<std::size_t>(iy) * im.w + ix) * 4;
    // The exporter writes water opaque in one colour (tools/art/road_mocks/bexport.js).
    return q[3] > 200 && std::abs(q[0] - 38) < 14 && std::abs(q[1] - 66) < 14 && std::abs(q[2] - 74) < 14;
}

structure_solid beam_of(float x0, float y0, float z0, float x1, float y1, float z1, float w, float depth, const float (&col)[3])
{
    structure_solid q;
    q.kind = structure_solid::beam;
    q.x = x0; q.y = y0; q.z0 = z0; q.x2 = x1; q.y2 = y1; q.z2 = z1; q.w = w; q.rim = depth;
    for (int k = 0; k < 3; ++k)
        q.roof[k] = q.wall[k] = col[k];
    return q;
}

/// A bridge on each arm that crosses the river's water: the arm runs straight from its side's edge
/// midpoint to the tile's centre, as the drawings lay it (tools/art/road_mocks/presets.js arms).
void bridges(towns::plan& p, const drawing& d)
{
    if (!d.river)
        return;
    constexpr float k_width[5] = { 0.0f, 0.075f, 0.09f, 0.2f, 0.09f }; // presets.js TIERS w
    constexpr int k_steps = 48;
    constexpr float k_deck = 0.026f, k_slab = 0.009f;
    for (int k = 0; k < 6; ++k)
    {
        const std::uint8_t t = d.tiers[k];
        if (t < 1 || t > 4)
            continue;
        const float h = towns::kit::heading(k), ex = 0.8660254f * std::cos(h), ey = 0.8660254f * std::sin(h);
        int first = -1, last = -1;
        for (int n = 0; n <= k_steps; ++n)
        {
            const float f = static_cast<float>(n) / k_steps;
            if (water_at(*d.river, d.r_rot, d.r_flip, ex * (1.0f - f), ey * (1.0f - f)))
            {
                if (first < 0)
                    first = n;
                last = n;
            }
        }
        if (first < 0)
            continue;
        // The span: the water and a bank's width either side, never past the edge or the centre.
        const float pad = 0.05f / 0.8660254f;
        const float f0 = std::max(0.0f, static_cast<float>(first) / k_steps - pad), f1 = std::min(1.0f, static_cast<float>(last) / k_steps + pad);
        const float ax = ex * (1.0f - f0), ay = ey * (1.0f - f0), bx = ex * (1.0f - f1), by = ey * (1.0f - f1);
        const float w = k_width[t], nx = -std::sin(h), ny = std::cos(h);
        const bool rail = t == 4, track = t == 1;
        const float deck[3] = { rail ? 0.42f : track ? 0.46f : 0.64f, rail ? 0.41f : track ? 0.37f : 0.61f, rail ? 0.38f : track ? 0.27f : 0.56f };
        const float side[3] = { deck[0] * 0.86f, deck[1] * 0.86f, deck[2] * 0.86f };
        p.solids.push_back(beam_of(ax, ay, k_deck, bx, by, k_deck, w * 1.05f, k_slab, deck));
        for (float sd : { -1.0f, 1.0f })
        {
            const float ox = nx * w * 0.5f * sd, oy = ny * w * 0.5f * sd;
            p.solids.push_back(beam_of(ax + ox, ay + oy, k_deck + 0.008f, bx + ox, by + oy, k_deck + 0.008f, 0.006f, 0.008f, side));
        }
        // Piers: one pair a third of the way in from each end, under the deck's edges.
        for (float u : { 1.0f / 3.0f, 2.0f / 3.0f })
        {
            const float px = ax + (bx - ax) * u, py = ay + (by - ay) * u;
            for (float sd : { -0.35f, 0.35f })
                p.solids.push_back(beam_of(px + nx * w * sd, py + ny * w * sd, 0.0f, px + nx * w * sd + 1e-4f, py + ny * w * sd, k_deck - k_slab * 0.5f, 0.014f, 0.014f, side));
        }
    }
}
} // namespace

void lay(towns::plan& p, const drawing& d)
{
    lay_one(p, d.ground, d.g_rot, d.g_flip);
    lay_one(p, d.river, d.r_rot, d.r_flip);
    for (int k = 0; k < d.n_over; ++k)
        lay_one(p, d.over[k], d.o_rot[k], d.o_flip[k]);
    lay_one(p, d.town, d.t_rot, d.t_flip);
    bridges(p, d);
}

bool raise_on_plot(towns::plan& p, const towns::country& land, towns::work w, std::uint32_t seed, const drawing& d)
{
    const library& L = shared();
    const look lk = look_of(w, land.set, seed);
    if (!d.plot || lk == look::none || !L.buildings[static_cast<int>(lk)].ok)
        return false;
    const asset& b = L.buildings[static_cast<int>(lk)];
    const float c = std::cos(d.brot), s = std::sin(d.brot);
    p.ground.push_back(flat(b, k_plot_s, d.bx, d.by, d.brot, 0.5f));
    stand(p, b, k_plot_s, c, s, d.bx, d.by, d.brot);
    p.clear = 1.0f;
    p.tint = true;
    return true;
}

} // namespace ui::ground::tile_assets
