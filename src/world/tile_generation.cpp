#include "tile_generation.hpp"

#include "continents.hpp"
#include "planetology.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr double k_two_pi = 6.283185307179586;

// Finite-deposit reserve size: resource_remaining is seeded to richness × this
// factor. With extraction at ~base_rate × richness per tick, the reserve lasts on
// the order of (factor / base_rate / workforce) ticks before depletion tapers in
// (see economy_system.cpp). A hard-coded sensible estimate, iterated by playtest.
constexpr float deposit_reserve_factor = 400.0f;

// ---------------------------------------------------------------------------
// Seedable 3D simplex noise
//
// A minimal single-file port of Stefan Gustavson's public-domain simplex noise.
// 3D is used so the heightmap can be sampled on a cylinder — wrapping the column
// axis around a circle — which makes the surface seamless across the horizontal
// wrap with no antimeridian seam. The permutation table is derived from the body
// seed, so each body gets an independent but reproducible field.
// ---------------------------------------------------------------------------

struct simplex_noise
{
    std::array<uint8_t, 512> perm{};

    explicit simplex_noise(uint32_t seed)
    {
        std::array<uint8_t, 256> p{};
        for (int i = 0; i < 256; ++i)
            p[i] = static_cast<uint8_t>(i);

        // Fisher–Yates shuffle of 0..255 keyed by the body seed.
        std::mt19937 rng(seed);
        for (int i = 255; i > 0; --i)
        {
            std::uniform_int_distribution<int> pick(0, i);
            std::swap(p[i], p[static_cast<std::size_t>(pick(rng))]);
        }
        for (int i = 0; i < 512; ++i)
            perm[i] = p[i & 255];
    }

    static int fast_floor(float v)
    {
        const int i = static_cast<int>(v);
        return (v < static_cast<float>(i)) ? i - 1 : i;
    }

    static float grad(int hash, float x, float y, float z)
    {
        const int   h = hash & 15;
        const float u = h < 8 ? x : y;
        const float v = h < 4 ? y : (h == 12 || h == 14 ? x : z);
        return ((h & 1) ? -u : u) + ((h & 2) ? -v : v);
    }

    /// 3D simplex noise in approximately [-1, 1].
    float noise(float x, float y, float z) const
    {
        constexpr float f3 = 1.0f / 3.0f;
        constexpr float g3 = 1.0f / 6.0f;

        const float s  = (x + y + z) * f3;
        const int   i  = fast_floor(x + s);
        const int   j  = fast_floor(y + s);
        const int   k  = fast_floor(z + s);
        const float t  = static_cast<float>(i + j + k) * g3;
        const float x0 = x - (static_cast<float>(i) - t);
        const float y0 = y - (static_cast<float>(j) - t);
        const float z0 = z - (static_cast<float>(k) - t);

        int i1, j1, k1, i2, j2, k2;
        if (x0 >= y0)
        {
            if (y0 >= z0)      { i1 = 1; j1 = 0; k1 = 0; i2 = 1; j2 = 1; k2 = 0; }
            else if (x0 >= z0) { i1 = 1; j1 = 0; k1 = 0; i2 = 1; j2 = 0; k2 = 1; }
            else               { i1 = 0; j1 = 0; k1 = 1; i2 = 1; j2 = 0; k2 = 1; }
        }
        else
        {
            if (y0 < z0)       { i1 = 0; j1 = 0; k1 = 1; i2 = 0; j2 = 1; k2 = 1; }
            else if (x0 < z0)  { i1 = 0; j1 = 1; k1 = 0; i2 = 0; j2 = 1; k2 = 1; }
            else               { i1 = 0; j1 = 1; k1 = 0; i2 = 1; j2 = 1; k2 = 0; }
        }

        const float x1 = x0 - static_cast<float>(i1) + g3;
        const float y1 = y0 - static_cast<float>(j1) + g3;
        const float z1 = z0 - static_cast<float>(k1) + g3;
        const float x2 = x0 - static_cast<float>(i2) + 2.0f * g3;
        const float y2 = y0 - static_cast<float>(j2) + 2.0f * g3;
        const float z2 = z0 - static_cast<float>(k2) + 2.0f * g3;
        const float x3 = x0 - 1.0f + 3.0f * g3;
        const float y3 = y0 - 1.0f + 3.0f * g3;
        const float z3 = z0 - 1.0f + 3.0f * g3;

        const int ii = i & 255;
        const int jj = j & 255;
        const int kk = k & 255;

        auto corner = [&](float xc, float yc, float zc, int gi) -> float {
            float tt = 0.6f - xc * xc - yc * yc - zc * zc;
            if (tt < 0.0f)
                return 0.0f;
            tt *= tt;
            return tt * tt * grad(gi, xc, yc, zc);
        };

        const float n0 = corner(x0, y0, z0, perm[ii      + perm[jj      + perm[kk]]]);
        const float n1 = corner(x1, y1, z1, perm[ii + i1 + perm[jj + j1 + perm[kk + k1]]]);
        const float n2 = corner(x2, y2, z2, perm[ii + i2 + perm[jj + j2 + perm[kk + k2]]]);
        const float n3 = corner(x3, y3, z3, perm[ii + 1  + perm[jj + 1  + perm[kk + 1]]]);

        return 32.0f * (n0 + n1 + n2 + n3);
    }
};

/// Fractal-Brownian-motion sample on a cylinder, so the column axis wraps cleanly.
///
/// `base_cycles` is the number of full noise cycles around the equator at the
/// lowest octave; it is resolution-independent, so the same value yields the same
/// feature *scale relative to the globe* regardless of grid width. The row axis is
/// scaled to match the column arc length, keeping features isotropic.
float fbm_cylinder(const simplex_noise& s, int col, int row, int gw,
                   float base_cycles, int octaves)
{
    constexpr float lacunarity = 2.0f;
    constexpr float gain       = 0.5f;

    const double theta = k_two_pi * static_cast<double>(col) / static_cast<double>(gw);
    const double ct    = std::cos(theta);
    const double st    = std::sin(theta);

    double amp = 1.0, freq = 1.0, sum = 0.0, norm = 0.0;
    for (int o = 0; o < octaves; ++o)
    {
        const double cycles = static_cast<double>(base_cycles) * freq;
        const double radius = cycles / k_two_pi;
        const double npt    = cycles / static_cast<double>(gw); // noise units per tile (row)
        const double nx     = radius * ct;
        const double ny     = radius * st;
        const double nz     = static_cast<double>(row) * npt;
        sum  += amp * static_cast<double>(s.noise(static_cast<float>(nx),
                                                  static_cast<float>(ny),
                                                  static_cast<float>(nz)));
        norm += amp;
        amp  *= gain;
        freq *= lacunarity;
    }
    return static_cast<float>(sum / norm);
}

/// Normalise a field in place to [0, 1] by remapping its observed min/max.
void normalise(std::vector<float>& field)
{
    float lo = field.empty() ? 0.0f : field[0];
    float hi = lo;
    for (float v : field) { lo = std::min(lo, v); hi = std::max(hi, v); }
    const float inv = (hi > lo) ? 1.0f / (hi - lo) : 1.0f;
    for (float& v : field) v = (v - lo) * inv;
}

// ---------------------------------------------------------------------------
// Hex grid helpers
// ---------------------------------------------------------------------------

// The 6 hex neighbours of (col, row) in odd-r offset coordinates. Column wraps at
// gw; rows outside [0, gh) are omitted (the poles are open edges).
void hex_neighbours(int col, int row, int gw, int gh,
                    std::pair<int, int> out[6], int& count)
{
    static constexpr int even_dc[6] = {  0, -1,  1, -1,  0, -1 };
    static constexpr int even_dr[6] = { -1, -1,  0,  0,  1,  1 };
    static constexpr int odd_dc[6]  = {  0,  1,  1, -1,  0, -1 };
    static constexpr int odd_dr[6]  = { -1, -1,  0,  0,  1,  1 };

    const int* dc = (row & 1) ? odd_dc : even_dc;
    const int* dr = (row & 1) ? odd_dr : even_dr;

    count = 0;
    for (int i = 0; i < 6; ++i)
    {
        const int nr = row + dr[i];
        if (nr < 0 || nr >= gh)
            continue;
        const int nc = ((col + dc[i]) % gw + gw) % gw;
        out[count++] = { nc, nr };
    }
}

// ---------------------------------------------------------------------------
// Pass 4e (BL-516) — WATER KINDS. Lake, coast and ocean, decided structurally
// ---------------------------------------------------------------------------
// Runs on the finished water mask and NOTHING ELSE: no RNG stream is touched,
// no threshold is invented, and the answer is a pure function of which tiles
// are water and how they are joined. Three rules, in order:
//
//   1. Flood-fill the water into connected components on the same odd-r hex
//      adjacency (columns wrap) every other body-grid pass walks.
//   2. THE SEA is the LARGEST component; ties break on the lowest tile index,
//      so no container or scan order reaches the decision. Every other
//      component of at least `lake_size_cap` tiles is ALSO sea (BL-1200; Ben
//      2026-10-05, NR-974): a lake is an enclosed body BELOW the cap, because
//      a lakeshore now gives a Well fresh water and a second salt basin must
//      not. Only the smaller enclosed components are LAKES. The cap's value
//      and its reason (Ben's ruling): `lake_size_cap_default`, world_gen_config.hpp.
//   3. Within any sea component: a tile with at least one LAND neighbour is
//      COAST (the shoreline ring); a tile with none is OPEN OCEAN.
//
// A body with no water leaves the output untouched. A body that is ALL water
// has one component, no land neighbours anywhere, and is therefore all ocean —
// which is the right answer rather than a special case.
//
// IT SITS AFTER PASS 4D, and it holds 4c/4d's own contract: no RNG stream is
// touched, so every downstream draw is the draw it was before. It goes further
// and writes to a SEPARATE array (`reported_sub`) rather than refining `sub[]`
// in place, so Passes 5 and 6 — clusters, deposits, derived environment — are
// still handed the coarse `ocean` they were written against. Only what the tile
// REPORTS about its water changed, which is what makes the generated surface
// bit-identical to the pre-BL-516 build rather than merely intended to be.
void classify_water_kinds(const std::vector<bool>& is_ocean, int gw, int gh, int lake_size_cap,
                          std::vector<terrain_substrate>& reported_sub)
{
    // Rejected, never clamped: an out-of-domain cap is a caller's error, and a
    // nudged one would move every coastline without saying so.
    if (!lake_size_cap_valid(lake_size_cap))
        throw std::invalid_argument("classify_water_kinds: lake_size_cap "
                                    + std::to_string(lake_size_cap) + " out of domain");

    const int total = gw * gh;
    if (total <= 0)
        return;

    std::vector<int> component(static_cast<std::size_t>(total), -1);
    std::vector<int> sizes;
    std::vector<int> stack;

    for (int start = 0; start < total; ++start)
    {
        if (!is_ocean[static_cast<std::size_t>(start)]
            || component[static_cast<std::size_t>(start)] >= 0)
            continue;

        const int id = static_cast<int>(sizes.size());
        int       n  = 0;
        stack.clear();
        stack.push_back(start);
        component[static_cast<std::size_t>(start)] = id;
        while (!stack.empty())
        {
            const int cur = stack.back();
            stack.pop_back();
            ++n;
            const int col = cur % gw;
            const int row = cur / gw;
            std::pair<int, int> nbrs[6];
            int                 cnt = 0;
            hex_neighbours(col, row, gw, gh, nbrs, cnt);
            for (int k = 0; k < cnt; ++k)
            {
                const int nidx = nbrs[k].first + nbrs[k].second * gw;
                if (!is_ocean[static_cast<std::size_t>(nidx)]
                    || component[static_cast<std::size_t>(nidx)] >= 0)
                    continue;
                component[static_cast<std::size_t>(nidx)] = id;
                stack.push_back(nidx);
            }
        }
        sizes.push_back(n);
    }

    if (sizes.empty())
        return; // a dry body

    // The sea: largest component, lowest id on a tie. Component ids are handed
    // out in ascending start-tile order, so "lowest id" IS "lowest tile index".
    int sea = 0;
    for (int i = 1; i < static_cast<int>(sizes.size()); ++i)
        if (sizes[static_cast<std::size_t>(i)] > sizes[static_cast<std::size_t>(sea)])
            sea = i;

    for (int idx = 0; idx < total; ++idx)
    {
        if (!is_ocean[static_cast<std::size_t>(idx)])
            continue;
        const int comp = component[static_cast<std::size_t>(idx)];
        if (comp != sea && sizes[static_cast<std::size_t>(comp)] < lake_size_cap)
        {
            reported_sub[static_cast<std::size_t>(idx)] = terrain_substrate::lake;
            continue;
        }
        const int col = idx % gw;
        const int row = idx / gw;
        std::pair<int, int> nbrs[6];
        int                 cnt = 0;
        hex_neighbours(col, row, gw, gh, nbrs, cnt);
        bool touches_land = false;
        for (int k = 0; k < cnt && !touches_land; ++k)
            touches_land = !is_ocean[static_cast<std::size_t>(nbrs[k].first + nbrs[k].second * gw)];
        reported_sub[static_cast<std::size_t>(idx)] =
            touches_land ? terrain_substrate::coast : terrain_substrate::ocean;
    }
}

// ---------------------------------------------------------------------------
// Pass 3 — latitude bands
// ---------------------------------------------------------------------------

// `lat_band` and the two band functions now live in tile_generation.hpp (BL-764):
// paleo latitude is the same question asked at a past epoch, and it is asked from
// continents.cpp. The promotion is linkage only — the boundary table below is the
// one Pass 3 always used, unmoved and unretuned.

} // namespace

// Latitude band for a distance from the equator, with boundaries shifted by
// temperature class. `d` is distance from the equator in [0, 1] (0 at the
// equator, 1 at a pole). Boundaries follow the row-percent table in
// TILE_GENERATION.md § Pass 3.
lat_band band_for_distance(double d, temperature_class temp)
{
    switch (temp)
    {
        case temperature_class::frozen:
            return lat_band::polar;

        case temperature_class::cold:
            // Tuned 2026-06-14: polar boundary tightened from d >= 0.50 to
            // d >= 0.70 (outer 30% of rows instead of outer 50%). At 0.50 the
            // polar band covered half the grid and every polar-band row on a
            // polar_frozen body (Selene) received icy composition, yielding ~52%
            // icy coverage. At 0.70 the cap should fall to roughly ~30%, which
            // reads as a credible but not dominant polar feature. The subpolar
            // boundary is also shifted out (0.30 → 0.10 retained) to keep the
            // subpolar belt proportionally sized.
            if (d >= 0.70) return lat_band::polar;
            if (d >= 0.30) return lat_band::subpolar;
            return lat_band::temperate;

        case temperature_class::scorching:
        case temperature_class::hot:
            if (d >= 0.60) return lat_band::temperate;
            if (d >= 0.20) return lat_band::subtropical;
            return lat_band::tropical;

        case temperature_class::temperate:
        default:
            // Tuned 2026-09-10 (BL-888): polar boundary widened from d >= 0.80
            // to d >= 0.88 and subpolar from d >= 0.56 to d >= 0.72, shrinking
            // the combined cold band (where refine_cover can place snow, and
            // where substrate can generate icy) from the outer 44% of rows to
            // the outer 28%. colonisation_harness's per-farm-class census had
            // boreal at 24-30% of all land and 35-45% of all UNFARMED land —
            // the polar caps of the homeworld grid — per Ben's redirect of
            // BL-859 (docs/generation/PLANETOLOGY.md is silent on the exact
            // row-percent table; TILE_GENERATION.md Pass 3 owns it). The
            // subtropical/tropical boundaries (0.16, 0.06) are untouched.
            if (d >= 0.88) return lat_band::polar;
            if (d >= 0.72) return lat_band::subpolar;
            if (d >= 0.16) return lat_band::temperate;
            if (d >= 0.06) return lat_band::subtropical;
            return lat_band::tropical;
    }
}

lat_band band_for_row(int row, int gh, temperature_class temp)
{
    const double p = (gh > 1) ? static_cast<double>(row) / static_cast<double>(gh - 1) : 0.5;
    return band_for_distance(std::abs(p - 0.5) * 2.0, temp);
}

namespace {

// ---------------------------------------------------------------------------
// Pass 4 — biome, then the two axes it decomposes into (BL-519)
// ---------------------------------------------------------------------------
//
// BL-519 split `terrain_composition` into `terrain_substrate` × `terrain_cover`.
// This pass is where the split is PRODUCED, and its structure is chosen to make
// the change auditable rather than merely correct:
//
//   4a  BIOME. The (band, moisture) tables below return an internal `biome`, a
//       twelve-valued vocabulary that is not itself an axis. Where a cell lists
//       two, a smooth regional field picks (regional_place), so neighbours pick
//       together (Ben, 2026-12-20). No RNG stream: the later passes hold seeds of
//       their own and see the draws they always saw.
//
//   4b  DRAINAGE (BL-338, pre-existing). Still operates on the biome, so it is
//       unchanged: it converts lowland grassland/forest to wetland before the
//       axes are derived, which is the same decision it always made.
//
//   4c  DECOMPOSE. `decompose_biome` maps each biome to (substrate, cover,
//       density). It consumes NO RNG — density varies per tile through a
//       stateless fold of (seed, index, moisture), the same idiom province.cpp
//       uses for its edge jitter. A graded cover (Ben's call, 2026-08-21) that
//       cost a new random stream would have perturbed every later pass for a
//       cosmetic gain; a fold costs nothing and is just as varied.
//
//   4d  REFINE. `refine_cover` is the only genuinely NEW terrain behaviour, and
//       it is what Ben's brief asked for: "a mountain might have a forest or
//       not". It may add cover to ground the biome table left bare — a forest on
//       a wet rocky upland, snow on cold high ground, dunes on dry barren — and
//       it NEVER touches the substrate. Also stateless; also no stream.
//
// The invariant that makes 4d safe: it only writes where `cover == none`. A tile
// the biome table gave a cover to keeps it.
// ---------------------------------------------------------------------------

// The twelve-value vocabulary the (band, moisture) tables speak. Internal to this
// pass: it is what the world model USED to store, and it survives only as the
// intermediate the tables produce before decomposition. Nothing outside this file
// sees it.
enum class biome : uint8_t
{
    barren, rocky, volcanic, icy, tundra, grassland,
    forest, wetland, ocean, regolith, metallic
};


// Tuned 2026-06-14 (Kepler biome balance): the high-moisture cutoff was lowered
// from 0.65 to 0.55 so more tiles reach the wet (mc==2) branches of
// biome_atmospheric() that produce forest and wetland — these stayed sparse
// (~1% / ~0.5%) on Kepler even after the Pass 2 ocean-bias reduction.
int moisture_column(float m) { return m < 0.35f ? 0 : (m < 0.55f ? 1 : 2); }

// A pick resolves against the tile's PLACE in its region (regional_place below): 0..1,
// alike between neighbours, spread evenly over the ground the pick covers. So a pick
// keeps its weights over the body and falls in regions, never tile by tile.

// 60/40 weighting toward `a`.
biome pick_60_40(float place, biome a, biome b) { return place < 0.6f ? a : b; }

biome pick_weighted2(float place, biome a, int wa, biome b, int wb)
{
    return place * static_cast<float>(wa + wb) < static_cast<float>(wa) ? a : b;
}

biome pick_weighted3(float place, biome a, int wa, biome b, int wb, biome c, int wc)
{
    const float r = place * static_cast<float>(wa + wb + wc);
    if (r < static_cast<float>(wa))      return a;
    if (r < static_cast<float>(wa + wb)) return b;
    return c;
}

constexpr float k_region_tiles = 26.0f; ///< One region of ground and the next, in tiles.
constexpr float k_band_wander  = 0.07f; ///< How far a climate's edge strays, of the body's height.

/// Where each tile lies in a smooth regional field, as its rank among the tiles of its
/// own `group` (-1: none, left at 0): 0..1, evenly spread within every group. Ranking is
/// what keeps a table's weights exact however few regions a group holds.
/// Pure: the field is (seed, position), ties fall to the lower tile.
std::vector<float> regional_place(uint32_t seed, int gw, int gh, const std::vector<int>& group)
{
    const std::size_t total = group.size();
    const simplex_noise noise(seed);
    const float cycles = std::max(2.0f, static_cast<float>(gw) / k_region_tiles);
    std::vector<float> field(total, 0.0f), place(total, 0.0f);
    std::vector<int>   order;
    order.reserve(total);
    for (int row = 0; row < gh; ++row)
        for (int col = 0; col < gw; ++col)
        {
            const std::size_t i = static_cast<std::size_t>(col + row * gw);
            if (group[i] < 0)
                continue;
            field[i] = fbm_cylinder(noise, col, row, gw, cycles, /*octaves=*/2);
            order.push_back(static_cast<int>(i));
        }
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        const std::size_t x = static_cast<std::size_t>(a), y = static_cast<std::size_t>(b);
        if (group[x] != group[y]) return group[x] < group[y];
        if (field[x] != field[y]) return field[x] < field[y];
        return a < b;
    });
    for (std::size_t lo = 0; lo < order.size();)
    {
        std::size_t hi = lo;
        while (hi < order.size() && group[static_cast<std::size_t>(order[hi])] == group[static_cast<std::size_t>(order[lo])])
            ++hi;
        for (std::size_t k = lo; k < hi; ++k)
            place[static_cast<std::size_t>(order[k])] = (static_cast<float>(k - lo) + 0.5f) / static_cast<float>(hi - lo);
        lo = hi;
    }
    return place;
}

// The abiotic partner of the same (band, moisture) cell, for a world that HELD an
// atmosphere but whose biosphere never reached land (BL-167).
//
// Deliberately not a substitution table applied after the fact: tundra's abiotic
// partner is rocky, not icy, so a blanket "replace tundra with icy" would repaint
// every subpolar band. Each cell falls back to its own inorganic member instead —
// rocky in the cool bands, barren in the warm ones.
//
// Reads the same regional place as biome_atmospheric, so a world's regions lie
// where they would have had it lived.
biome biome_abiotic(lat_band band, float moisture, float place)
{
    using tc = biome;
    const int mc = moisture_column(moisture);
    switch (band)
    {
        case lat_band::polar:
            return tc::icy;
        case lat_band::subpolar:
            if (mc == 0) return tc::rocky;
            if (mc == 1) return pick_60_40(place, tc::rocky, tc::rocky);
            return tc::rocky;
        case lat_band::temperate:
            if (mc == 0) return pick_60_40(place, tc::barren, tc::rocky);
            if (mc == 1) return pick_60_40(place, tc::rocky, tc::barren);
            return pick_60_40(place, tc::rocky, tc::barren);
        case lat_band::subtropical:
            if (mc == 0) return tc::barren;
            if (mc == 1) return pick_60_40(place, tc::barren, tc::rocky);
            return pick_60_40(place, tc::barren, tc::rocky);
        case lat_band::tropical:
            if (mc == 0) return tc::barren;
            if (mc == 1) return tc::barren;
            return pick_60_40(place, tc::barren, tc::rocky);
    }
    return tc::barren;
}

// Atmosphere-present composition from the (band, moisture) table. Only reached on
// bodies that support biology (atmosphere moderate or thick).
biome biome_atmospheric(lat_band band, float moisture, float place)
{
    using tc = biome;
    const int mc = moisture_column(moisture);
    switch (band)
    {
        case lat_band::polar:
            return tc::icy;
        case lat_band::subpolar:
            if (mc == 0) return tc::rocky;
            if (mc == 1) return pick_60_40(place, tc::rocky, tc::tundra);
            return tc::tundra;
        case lat_band::temperate:
            if (mc == 0) return pick_60_40(place, tc::barren, tc::rocky);
            if (mc == 1) return pick_60_40(place, tc::rocky, tc::grassland);
            return pick_60_40(place, tc::grassland, tc::forest);
        case lat_band::subtropical:
            if (mc == 0) return tc::barren;
            if (mc == 1) return pick_60_40(place, tc::barren, tc::grassland);
            return pick_60_40(place, tc::grassland, tc::wetland);
        case lat_band::tropical:
            if (mc == 0) return tc::barren;
            if (mc == 1) return tc::barren;
            return pick_60_40(place, tc::forest, tc::wetland);
    }
    return tc::barren;
}

// ---------------------------------------------------------------------------
// Pass 4c/4d — the axes (BL-519)
// ---------------------------------------------------------------------------

/// One tile's terrain on the three axes, as this pass produces it.
struct tile_axes
{
    terrain_substrate substrate = terrain_substrate::barren;
    terrain_cover     cover     = terrain_cover::none;
    std::uint8_t      density   = 0;
};

/// Stateless per-tile fold in [0, 1). NO RNG STREAM IS CONSUMED — this is the
/// campaign_battle / province.cpp idiom, and using it here is what lets a graded
/// cover and a whole new cover pass land WITHOUT perturbing a single downstream
/// draw. `salt` mixes two independent uses of the fold on the same tile apart.
float axis_fold(uint32_t seed, int idx, uint32_t salt)
{
    uint32_t h = seed ^ (static_cast<uint32_t>(idx) * 2654435761u) ^ (salt * 2246822519u);
    h ^= h >> 15; h *= 2246822519u;
    h ^= h >> 13; h *= 3266489917u;
    h ^= h >> 16;
    return static_cast<float>(h & 0xFFFFFFu) / static_cast<float>(0x1000000u);
}

/// Grade a cover: a centre value for the kind, spread by moisture and the fold.
/// Density is 0 if and only if the cover is `none` — the invariant
/// `tile_axes_harness` asserts.
std::uint8_t grade_cover(terrain_cover c, float moisture, uint32_t seed, int idx)
{
    if (c == terrain_cover::none)
        return 0;

    // Centre and half-spread per cover kind, in density units. Urban is pinned at
    // full: a paved tile is not "sparsely paved", and BL-520 must not draw it as
    // a thinning pattern.
    int centre = 128, spread = 40;
    switch (c)
    {
        case terrain_cover::forest: centre = 205; spread = 45; break;
        case terrain_cover::marsh:  centre = 170; spread = 50; break;
        case terrain_cover::grass:  centre = 150; spread = 55; break;
        case terrain_cover::scrub:  centre =  75; spread = 40; break;
        case terrain_cover::snow:   centre = 160; spread = 60; break;
        case terrain_cover::dunes:  centre = 140; spread = 60; break;
        case terrain_cover::ash:    centre = 110; spread = 50; break;
        case terrain_cover::salt:   centre = 120; spread = 45; break;
        case terrain_cover::urban:  return k_cover_density_max;
        case terrain_cover::none:   return 0;
    }

    // Moisture pushes a biotic cover thicker and a dry cover thinner, so the two
    // families grade in opposite directions off the same field. Half the
    // variation is terrain-driven and half is the fold, which keeps a wet region
    // visibly denser than a dry one instead of dissolving into noise.
    const float wet  = std::clamp(moisture, 0.0f, 1.0f);
    const float lean = is_biotic_cover(c) ? (wet - 0.5f) : (0.5f - wet);
    const float f    = axis_fold(seed, idx, 0x0C0FFEEu) * 2.0f - 1.0f;
    const int   v    = centre + static_cast<int>(static_cast<float>(spread) * (0.5f * f + lean));
    return static_cast<std::uint8_t>(std::clamp(v, 1, static_cast<int>(k_cover_density_max)));
}

/// Pass 4c — map the biome the (band, moisture) table drew onto the two axes.
///
/// This is the whole of the OLD model expressed in the NEW one, and every row is
/// a 1:1 restatement rather than a re-tuning. The four biotic biomes all sit on
/// `sedimentary` — which is the finding the item turned on: grassland, forest,
/// wetland and tundra were never four kinds of GROUND, they were one kind of
/// ground under four kinds of cover, and spending the slot on the cover is what
/// made "a rocky mountain that happens to be forested" inexpressible.
///
/// `sedimentary + scrub` is exactly the old `tundra`, and nothing else produces
/// that pair (refinement only writes where cover is `none`, and sedimentary
/// always carries a cover from this table). Deposit rules that used to key on
/// tundra key on the pair, and stay bit-identical.
tile_axes decompose_biome(biome b, float moisture, uint32_t seed, int idx)
{
    using su = terrain_substrate;
    using cv = terrain_cover;

    tile_axes a;
    switch (b)
    {
        case biome::barren:    a.substrate = su::barren;      a.cover = cv::none;   break;
        case biome::rocky:     a.substrate = su::rocky;       a.cover = cv::none;   break;
        case biome::volcanic:  a.substrate = su::volcanic;    a.cover = cv::none;   break;
        case biome::icy:       a.substrate = su::icy;         a.cover = cv::none;   break;
        case biome::regolith:  a.substrate = su::regolith;    a.cover = cv::none;   break;
        case biome::metallic:  a.substrate = su::metallic;    a.cover = cv::none;   break;
        case biome::ocean:     a.substrate = su::ocean;       a.cover = cv::none;   break;
        case biome::tundra:    a.substrate = su::sedimentary; a.cover = cv::scrub;  break;
        case biome::grassland: a.substrate = su::sedimentary; a.cover = cv::grass;  break;
        case biome::forest:    a.substrate = su::sedimentary; a.cover = cv::forest; break;
        case biome::wetland:   a.substrate = su::sedimentary; a.cover = cv::marsh;  break;
    }
    a.density = grade_cover(a.cover, moisture, seed, idx);
    return a;
}

/// Pass 4d — THE NEW BEHAVIOUR, and the only part of this pass that says
/// something the old model could not.
///
/// Ben's brief: "a mountain might have a forest or not." A mountain WITH a forest
/// was always expressible; a ROCKY mountain that happens to be forested was not,
/// because the single slot had been spent. This pass is where that tile now comes
/// from — it dresses bare ground with what the climate would actually put there,
/// and it never rewrites the geology underneath.
///
/// THE GUARD THAT KEEPS IT HONEST: it writes only where `cover == none`. A tile
/// the biome table already dressed is left exactly as it was, so this pass can
/// add tiles to a cover class but can never take one away — which is why the
/// old biotic distributions are a floor rather than a moving target.
///
/// Latitude, moisture, the retained height (BL-517) and the tile's regional place
/// among ground of its own substrate, so a cover lies in woods and dune fields. No
/// RNG stream, so it perturbs nothing downstream.
void refine_cover(tile_axes& a, lat_band band, float moisture, float height,
                  bool biotic, float place, uint32_t seed, int idx)
{
    using su = terrain_substrate;
    using cv = terrain_cover;

    if (a.cover != cv::none || a.substrate == su::ocean)
        return;

    const float f    = place;
    const bool  cold = band == lat_band::polar || band == lat_band::subpolar;

    // SNOW — lying snow on cold high ground. Reads latitude × BL-517's retained
    // height and needs no generation input of its own, which is the reason it
    // was worth admitting to the roster at all. Checked before the biotic cases:
    // a snowline is above a treeline, not beside it.
    if (cold && height > 0.62f && f < 0.75f)
    {
        a.cover   = cv::snow;
        a.density = grade_cover(cv::snow, moisture, seed, idx);
        return;
    }
    if (a.substrate == su::icy && f < 0.45f)
    {
        a.cover   = cv::snow;
        a.density = grade_cover(cv::snow, moisture, seed, idx);
        return;
    }

    // ASH — volcanic fall. A hazard reading rather than a resource one, so it is
    // common on volcanic ground and appears nowhere else. GATED ON DRYNESS so it
    // does not pre-empt the vegetation case below: wet volcanic ground is some of
    // the most fertile there is, and ash claiming every volcanic tile would have
    // made that unreachable.
    if (a.substrate == su::volcanic && moisture < 0.45f && f < 0.55f)
    {
        a.cover   = cv::ash;
        a.density = grade_cover(cv::ash, moisture, seed, idx);
        return;
    }

    // THE CASE BEN ASKED FOR — vegetation on ground that is not soil. Needs a
    // biosphere (a dead world grows nothing, however wet), and it grades with
    // moisture: woodland where it is wet enough, scrub as the half-step that
    // makes a treeline gradual instead of an edge.
    //
    // THE THRESHOLD IS 0.45, NOT 0.55, AND THAT NUMBER IS THE WHOLE FEATURE.
    // Measured first: at 0.55 this branch fired ZERO times on a homeworld, and
    // the reason is structural rather than a tuning miss. The biome table routes
    // ground by moisture, so `rocky` is only ever drawn in the dry and middling
    // columns (mc 0 and 1, i.e. moisture below 0.55) — wet rocky ground does not
    // exist for the branch to find. Reading the top half of the middling column
    // instead is both reachable and the honest claim: 0.55 is the moisture at
    // which SOIL grows a forest, and a slope is not soil.
    if (biotic && !cold && (a.substrate == su::rocky || a.substrate == su::volcanic))
    {
        if (moisture >= 0.45f && f < 0.35f)
        {
            a.cover   = cv::forest;
            a.density = grade_cover(cv::forest, moisture, seed, idx);
            return;
        }
        if (moisture >= 0.30f && f < 0.50f)
        {
            a.cover   = cv::scrub;
            a.density = grade_cover(cv::scrub, moisture, seed, idx);
            return;
        }
    }
    // Cold rocky ground gets scrub rather than forest — the tundra-as-cover case,
    // reached from the substrate side now that tundra is no longer a terrain of
    // its own (Ben, 2026-08-21).
    if (biotic && cold && a.substrate == su::rocky && moisture >= 0.45f && f < 0.40f)
    {
        a.cover   = cv::scrub;
        a.density = grade_cover(cv::scrub, moisture, seed, idx);
        return;
    }

    // DUNES and SALT — the dry pair on barren ground, and the reason two barren
    // tiles can now read differently. Dunes are wind-blown sand and want the
    // driest ground; salt is a dry-basin crust and wants a LOW dry basin, which
    // is why it reads height as well as moisture.
    if (a.substrate == su::barren && moisture < 0.30f)
    {
        if (height < 0.42f && f > 0.86f)
        {
            a.cover   = cv::salt;
            a.density = grade_cover(cv::salt, moisture, seed, idx);
            return;
        }
        if (f < 0.42f)
        {
            a.cover   = cv::dunes;
            a.density = grade_cover(cv::dunes, moisture, seed, idx);
            return;
        }
    }
    // Everything else stays BARE, and that is a real answer rather than a gap —
    // `none` being first-class is half the point of the axis.
}

float volcanic_probability(geological_activity g)
{
    switch (g)
    {
        case geological_activity::high:     return 0.375f;
        case geological_activity::moderate: return 0.125f;
        case geological_activity::low:      return 0.04f;
        case geological_activity::none:     return 0.0f;
    }
    return 0.0f;
}

// ---------------------------------------------------------------------------
// Pass 5 — landform clusters
// ---------------------------------------------------------------------------

enum class feature_kind : uint8_t { mountain, rift, crater };

struct cluster_shape { int max_ring; float decay; };

cluster_shape shape_of(feature_kind kind)
{
    // Tuned 2026-06-14: increased max_ring and decay to make landform clusters
    // more prominent. Old values: mountain {2, 0.55}, rift {2, 0.55},
    // crater {1, 0.45}. Mountains and rifts now reach a 4th ring (0-indexed),
    // decay raised so the BFS frontier survives further from the seed. Craters
    // gain a second ring so they read as actual impact features rather than
    // single-tile stamps. Conservative step — integrator should histogram and
    // adjust further if coverage is still too sparse or overshoots plains.
    switch (kind)
    {
        // Mountains reach further than the other two (2026-08-04, T3 calibration).
        // The tile census measured relief — mountain plus highland — at 6.8% of
        // land against Earth's ~24% mountainous land, i.e. roughly 3.5x short.
        // Grown rather than seeded more thickly: Earth's relief is a few long
        // chains (Andes, Himalaya, Rockies), not many small blobs, so a larger
        // cluster is the more Earth-like lever than a higher seed count.
        case feature_kind::mountain: return { 5, 0.72f };
        case feature_kind::rift:     return { 3, 0.60f };
        case feature_kind::crater:   return { 2, 0.55f };
    }
    return { 1, 0.5f };
}

// Landform assigned to a cluster tile at ring distance `ring` from the seed. The
// frontier transitions follow TILE_GENERATION.md § Pass 5.
terrain_landform landform_at_ring(feature_kind kind, int ring, std::mt19937& rng)
{
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    switch (kind)
    {
        // A range should read as peaks with shoulders, not one peak with a wide
        // plain around it. Ring 1 used to be 70% highland and rings 2+ half
        // plains, so a cluster contributed barely more than a single mountain
        // tile — the reason the census measured mountain at 1.0% of land. Ring 1
        // is now mountain-dominant, ring 2 mixes, and the outer rings stay
        // highland rather than dissolving straight back into plains.
        case feature_kind::mountain:
            if (ring == 0) return terrain_landform::mountain;
            if (ring == 1) return (u(rng) < 0.55f) ? terrain_landform::mountain : terrain_landform::highland;
            if (ring == 2) return (u(rng) < 0.25f) ? terrain_landform::mountain : terrain_landform::highland;
            return (u(rng) < 0.65f) ? terrain_landform::highland : terrain_landform::plains;
        case feature_kind::rift:
            if (ring == 0) return terrain_landform::rift;
            if (ring == 1) return (u(rng) < 0.6f) ? terrain_landform::canyon : terrain_landform::rift;
            return (u(rng) < 0.3f) ? terrain_landform::canyon : terrain_landform::plains;
        case feature_kind::crater:
            if (ring == 0) return terrain_landform::crater;
            if (ring == 1) return (u(rng) < 0.5f) ? terrain_landform::crater : terrain_landform::highland;
            return terrain_landform::plains;
    }
    return terrain_landform::plains;
}

// Grow one cluster outward from a seed by ring-layered BFS, claiming land tiles
// and stamping their landform. Ocean (already claimed) tiles block growth.
void grow_cluster(feature_kind kind, int seed_col, int seed_row, int gw, int gh,
                  std::vector<terrain_landform>& land, std::vector<bool>& claimed,
                  std::mt19937& rng)
{
    const cluster_shape shape = shape_of(kind);
    std::uniform_real_distribution<float> u(0.0f, 1.0f);

    std::vector<std::pair<int, int>> frontier{ { seed_col, seed_row } };
    for (int ring = 0; ring <= shape.max_ring && !frontier.empty(); ++ring)
    {
        std::vector<std::pair<int, int>> next;
        for (const auto& [col, row] : frontier)
        {
            const int idx = col + row * gw;
            if (claimed[idx])
                continue;
            claimed[idx] = true;
            land[idx]    = landform_at_ring(kind, ring, rng);

            if (ring == shape.max_ring)
                continue;

            std::pair<int, int> nbrs[6];
            int n = 0;
            hex_neighbours(col, row, gw, gh, nbrs, n);
            for (int i = 0; i < n; ++i)
            {
                const int nidx = nbrs[i].first + nbrs[i].second * gw;
                if (claimed[nidx])
                    continue;
                // Rifts grow weakly east–west to read as linear features: the two
                // purely vertical neighbours (same column) are damped.
                float p = shape.decay;
                if (kind == feature_kind::rift && nbrs[i].first == col)
                    p *= 0.5f;
                if (u(rng) < p)
                    next.push_back(nbrs[i]);
            }
        }
        frontier.swap(next);
    }
}

// Pick up to `n_seeds` cluster seeds preferring `kind`-appropriate tiles, falling
// back to any non-ocean tile when the preferred pool is too small.
std::vector<int> pick_seeds(feature_kind kind, int n_seeds, int gw, int gh,
                            const std::vector<float>& height,
                            const std::vector<terrain_substrate>& sub,
                            const std::vector<lat_band>& band,
                            const std::vector<bool>& is_ocean,
                            std::mt19937& rng,
                            const std::vector<uint8_t>* convergent)
{
    using su = terrain_substrate;
    std::vector<int> preferred;
    std::vector<int> any_land;
    // Tiles on a classified convergent plate boundary — where mountains actually
    // form. Tried BEFORE the height/substrate rule for mountains, so a range
    // follows the collision that raised it. Seeding on "already high and rocky"
    // instead is what made ranges pool into blobs: every extra seed landed in
    // the same uplands and overlapped a range already there, which is why raising
    // the seed count returned sublinearly (1.5x seeds bought 1.13x relief).
    std::vector<int> on_boundary;
    const bool have_boundary = (kind == feature_kind::mountain)
                               && convergent != nullptr
                               && convergent->size() == static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh);
    const int total = gw * gh;
    for (int idx = 0; idx < total; ++idx)
    {
        if (is_ocean[idx])
            continue;
        any_land.push_back(idx);
        if (have_boundary && (*convergent)[static_cast<std::size_t>(idx)] != 0u)
            on_boundary.push_back(idx);

        bool ok = false;
        switch (kind)
        {
            case feature_kind::mountain:
                // Landform clustering reads the SUBSTRATE alone (BL-519): a range
                // is raised by geology, and whether a forest happens to be growing
                // on it is not a fact about where mountains form.
                ok = height[idx] > 0.65f && (sub[idx] == su::rocky || sub[idx] == su::barren);
                break;
            case feature_kind::rift:
                ok = (sub[idx] == su::volcanic || sub[idx] == su::barren)
                     && (band[idx] == lat_band::subtropical || band[idx] == lat_band::tropical);
                break;
            case feature_kind::crater:
                ok = (sub[idx] == su::regolith || sub[idx] == su::barren);
                break;
        }
        if (ok)
            preferred.push_back(idx);
    }

    // Three tiers, most-meaningful first: the collision zone, then merely-high
    // rocky ground, then anywhere on land. A body with no classified convergent
    // boundary (stagnant lid, or a draw where no pair closed) simply falls
    // through to the old behaviour.
    std::vector<int>& pool =
        (static_cast<int>(on_boundary.size()) >= n_seeds)  ? on_boundary
      : (static_cast<int>(preferred.size()) >= n_seeds)    ? preferred
                                                           : any_land;
    std::shuffle(pool.begin(), pool.end(), rng);

    std::vector<int> seeds;
    const int take = std::min(n_seeds, static_cast<int>(pool.size()));
    seeds.assign(pool.begin(), pool.begin() + take);
    return seeds;
}

// The design tables give seed counts for a reference-scale globe; taken as
// absolutes they collapse to near-zero coverage on the prototype's large grids.
// Scale a base count up with grid area so feature *density* stays consistent
// across body sizes, never below the authored count (so small bodies are
// unaffected).
//
// Tuned 2026-06-14: reference_tiles lowered from 1800 to 1200 to yield a
// higher seed count on the 180×84 prototype grids (~15k tiles). Old reference
// gave a ~8.4× scale factor; new gives ~12.6×. Pairs with the larger
// shape_of() clusters to produce more prominent and more numerous features.
// Integrator should re-histogram and back this off if density overshoots.
int scale_to_area(int base, int total_tiles)
{
    if (base <= 0)
        return base;
    constexpr int reference_tiles = 1200;
    const long scaled = std::lround(static_cast<double>(base)
                                    * static_cast<double>(total_tiles)
                                    / static_cast<double>(reference_tiles));
    return std::max(base, static_cast<int>(scaled));
}

// ---------------------------------------------------------------------------
// ore fields (PLANETOLOGY.md § Open calls 4)
// ---------------------------------------------------------------------------
// "A body-level 1.4x copper smears evenly and reads as noise. Real ore is
// region-scale — the Hamersley is ONE basin, a handful of tiles at any
// resolution."
//
// The planetology endowment says how much of a resource a world's HISTORY
// produced; it says nothing about where. Applied as a flat multiplier it makes
// every eligible tile equally rich, so a biosphere history that the model
// computes in real detail arrives on the map as uniform grey. A region field
// puts it somewhere: the oil in the basin that was an anoxic sea, the porphyry
// copper along the boundary that was subducting.
//
// CONCENTRATE, DO NOT INFLATE. Each field is normalised to mean 1.0 over the
// tiles that bear the resource, so a region moves ore around the body without
// changing how much of it the world has. The endowment stays the sole authority
// on quantity; regions are purely a redistribution. That keeps this pass
// orthogonal to S8 and to BL-114's deposit_scalar, both of which own magnitude.
struct ore_field { int centre; float radius; };

// Where each region-forming resource actually forms. Anything not listed here
// keeps the flat endowment — a region model is only honest for resources with
// a real concentrating mechanism.
/// @param bearing Optional per-tile mask, 1 where this resource is actually
///                placed. Required for the BIOLOGICAL specs (coal, petroleum)
///                since BL-765: their placement is no longer a rule this
///                function could restate, it is the palaeo record, so the only
///                honest candidate set is the one the Life phase produced. A
///                candidate test that restated the rule from the PRESENT map was
///                exactly the thing BL-765 exists to remove — and it would now
///                centre a coal region on ground the finished world gives no
///                coal to.
std::vector<ore_field> ore_fields_for(resource_type res, int n, int gw, int gh,
                                        const std::vector<float>& height,
                                        const std::vector<bool>& is_ocean,
                                        const std::vector<uint8_t>* convergent,
                                        const std::vector<uint8_t>* bearing,
                                        std::mt19937& rng)
{
    const int total = gw * gh;
    const bool have_conv = convergent != nullptr
                           && convergent->size() == static_cast<std::size_t>(total);

    // "Low-lying" has to be a percentile of the LAND range, not an absolute
    // height. Pass 2 puts the ocean threshold at the water_fraction percentile of
    // the height field, so EVERY land tile sits above it — on a 55%-ocean world
    // an absolute cutoff like 0.45 selects nothing at all. That was exactly the
    // bug the regions-off comparison caught: petroleum and iron concentration
    // came back bit-identical because no region ever formed.
    std::vector<float> land_h;
    land_h.reserve(static_cast<std::size_t>(total));
    for (int idx = 0; idx < total; ++idx)
        if (!is_ocean[idx]) land_h.push_back(height[idx]);
    if (land_h.empty()) return {};
    std::sort(land_h.begin(), land_h.end());
    const auto land_pct = [&](float q) {
        const std::size_t k = static_cast<std::size_t>(q * static_cast<float>(land_h.size() - 1));
        return land_h[k];
    };
    const float marine_cut = land_pct(0.40f); // lowest 40% of land: old shelf and basin

    std::vector<int> cand;
    for (int idx = 0; idx < total; ++idx)
    {
        if (is_ocean[idx]) continue;
        bool ok = false;
        switch (res)
        {
            // Porphyry sits over a subduction arc. S8 already says so in prose
            // ("porphyry needs sustained subduction"); this is the same claim
            // made spatial, using the boundary mask the continents pass records.
            case resource_type::copper_ore:
                ok = have_conv && (*convergent)[static_cast<std::size_t>(idx)] != 0u;
                break;
            // Banded iron is a MARINE legacy: it wants ground that sat low —
            // a shelf or an epicontinental basin — not today's uplands.
            case resource_type::iron_ore:
                ok = height[idx] <= marine_cut;
                break;
            // BL-765: coal and petroleum are placed by the Life phase from the
            // palaeo record, so their regions form where that record put them.
            // The old tests restated the rule here from the PRESENT map — a
            // swamp cut plus a marsh/forest/grass cover for coal, the marine cut
            // for petroleum — and a restated rule is a rule that drifts.
            case resource_type::coal:
            case resource_type::petroleum:
                ok = bearing != nullptr && (*bearing)[static_cast<std::size_t>(idx)] != 0u;
                break;
            default: break;
        }
        if (ok) cand.push_back(idx);
    }
    if (static_cast<int>(cand.size()) < n * 4) return {}; // too few sites to be a region

    std::shuffle(cand.begin(), cand.end(), rng);
    std::uniform_real_distribution<float> rad(5.0f, 11.0f);
    std::vector<ore_field> out;
    out.reserve(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i)
        out.push_back(ore_field{ cand[static_cast<std::size_t>(i)], rad(rng) });
    return out;
}

// Per-tile multiplier for one resource's regions, normalised to mean 1.0 over
// the tiles that can bear it. Falls off smoothly from each centre so a region
// reads as a basin with margins rather than a stamped disc.
/// @param share Fraction of the world's total that should end up inside the
///              regions. This, not a peak multiplier, is the honest control:
///              normalising a peak to mean 1.0 sounds like concentration but is
///              not. With regions covering ~5% of land, a mean-1.0 field
///              leaves every tile outside them at ~0.97 — measurably identical
///              to no regions at all, which is what the first version did.
///              Fixing the share instead makes the statement directly: "most of
///              this world's copper is in two places."
/// @param bears 1 on tiles that actually carry this resource. The budget MUST be
///              conserved over these, not over all land: a region that lands on
///              ground which cannot bear the resource wastes its boost while the
///              reduction outside still applies, and the world quietly loses ore.
///              Measured at -47% petroleum, -19% copper, -17% coal, -10% iron
///              before this was keyed to the bearing set.
std::vector<float> ore_field_map(const std::vector<ore_field>& prov,
                                  int gw, int gh, const std::vector<uint8_t>& bears,
                                  float share)
{
    const int total = gw * gh;
    std::vector<float> f(static_cast<std::size_t>(total), 1.0f);
    if (prov.empty()) return f;

    // Raw shape: t^2 inside a region (a core with margins, not a stamped disc),
    // zero outside.
    std::vector<float> shape(static_cast<std::size_t>(total), 0.0f);
    for (int idx = 0; idx < total; ++idx)
    {
        if (!bears[static_cast<std::size_t>(idx)]) continue;
        const int c = idx % gw, r = idx / gw;
        float best = 0.0f;
        for (const ore_field& p : prov)
        {
            const int pc = p.centre % gw, pr = p.centre / gw;
            int dc = std::abs(c - pc);
            if (dc > gw / 2) dc = gw - dc;          // columns wrap
            const int dr = std::abs(r - pr);
            const float d = std::sqrt(static_cast<float>(dc * dc + dr * dr));
            if (d < p.radius)
            {
                const float t = 1.0f - d / p.radius; // 1 at centre, 0 at rim
                best = std::max(best, t * t);
            }
        }
        shape[static_cast<std::size_t>(idx)] = best;
    }

    // Split the land budget: `share` of it distributed by shape, the rest spread
    // evenly over the tiles the regions do not reach. Land-only, because ocean
    // tiles carry no land deposits and would otherwise make region strength
    // depend on how wet the world happens to be.
    double shape_sum = 0.0;
    int n_land = 0, n_outside = 0;
    for (int idx = 0; idx < total; ++idx)
    {
        if (!bears[static_cast<std::size_t>(idx)]) continue;
        ++n_land;
        const float s = shape[static_cast<std::size_t>(idx)];
        shape_sum += s;
        if (s <= 0.0f) ++n_outside;
    }
    if (shape_sum <= 0.0 || n_outside == 0) return f; // degenerate: leave it flat

    // Total land budget is n_land (mean 1.0), so the sum is conserved exactly.
    const double in_budget  = share * static_cast<double>(n_land);
    const double out_budget = (1.0 - share) * static_cast<double>(n_land);
    const float  out_value  = static_cast<float>(out_budget / static_cast<double>(n_outside));
    const float  in_scale   = static_cast<float>(in_budget / shape_sum);

    for (int idx = 0; idx < total; ++idx)
    {
        const float s = shape[static_cast<std::size_t>(idx)];
        f[static_cast<std::size_t>(idx)] = (s > 0.0f) ? s * in_scale : out_value;
    }
    return f;
}

int seed_count(feature_kind kind, geological_activity g, bool airless, int total_tiles)
{
    int base = 0;
    switch (kind)
    {
        case feature_kind::mountain:
            // Raised 2026-08-04 alongside the larger clusters in shape_of. Growing
            // the clusters alone took relief from 6.8% to 15.5% of land against
            // Earth's ~24%; the remaining shortfall is range COUNT, not range
            // size — going further on max_ring would produce blobs rather than
            // the chains the shapes are meant to read as.
            base = g == geological_activity::high ? 13
                 : g == geological_activity::moderate ? 11
                 : g == geological_activity::low ? 5 : 0;
            break;
        case feature_kind::rift:
            base = g == geological_activity::high ? 3
                 : g == geological_activity::moderate ? 1 : 0;
            break;
        case feature_kind::crater:
        {
            const int atmospheric = g == geological_activity::high ? 1
                                  : g == geological_activity::moderate ? 2
                                  : g == geological_activity::low ? 1 : 0;
            const int airless_bonus = !airless ? 0
                                    : g == geological_activity::high ? 2
                                    : g == geological_activity::moderate ? 3
                                    : g == geological_activity::low ? 3 : 4;
            base = atmospheric + airless_bonus;
            break;
        }
    }
    return scale_to_area(base, total_tiles);
}

// ---------------------------------------------------------------------------
// Pass 6 — deposits and derived environment
// ---------------------------------------------------------------------------

float roll(std::mt19937& rng, float lo, float hi)
{
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    return lo + u(rng) * (hi - lo);
}

// Modifiers apply multiplicatively to the upper bound of the base range, leaving
// the lower bound fixed (TILE_GENERATION.md § Pass 6).
float roll_mod(std::mt19937& rng, float lo, float hi, float upper_mod)
{
    return roll(rng, lo, hi * upper_mod);
}

// BL-040 — per-resource rarity scalar [0, 1], raw-tier resources only (refined and
// product goods are made, not mined). Seeded so a campaign's exact distribution
// varies, but each resource's BASE rarity is fixed and ordered to match its
// RESOURCES.md base-price rarity, so rare goods stay rare across seeds.
//
// The v0.0.4 seven-resource subset is pinned at 1.0 — the "near-universal ambient
// floor" end of the scale the design describes — so its hand-calibrated authoring
// (and the economy tuned on it) is left bit-for-bit unchanged. The scalar's
// behavioural modulation (frequency gate + magnitude scale) is realised on the
// resources this pass adds to complete the full raw set.
// See docs/economy/RESOURCES.md § Deposit rarity & scarcity.
std::array<float, resource_count> build_rarity_profile(uint32_t seed)
{
    using r = resource_type;
    std::array<float, resource_count> rarity{}; // 0 for non-raw / unauthored slots
    auto set = [&](resource_type res, float v) { rarity[static_cast<std::size_t>(res)] = v; };

    // Subset commons — pinned at the floor; authoring below is unchanged (×1.0).
    set(r::iron_ore, 1.0f); set(r::petroleum, 1.0f); set(r::water, 1.0f);
    set(r::agricultural_produce, 1.0f); set(r::regolith, 1.0f);
    set(r::stone, 1.0f); set(r::timber, 1.0f); set(r::sand, 1.0f);
    set(r::clay, 1.0f); set(r::peat, 1.0f);

    // Full-set additions — fixed base rarity, ordered by base-price rarity, plus a
    // small seeded jitter that varies the campaign without disturbing the ordering.
    struct base_rarity { resource_type res; float val; };
    static constexpr base_rarity bases[] = {
        { r::silica,                0.65f },
        { r::coal,                  0.60f },
        { r::iron_nickel_ore,       0.55f },
        { r::copper_ore,            0.50f },
        { r::rare_earth_ore,        0.30f },
        { r::platinum_group_metals, 0.15f }, // ultra-rare belt good
    };
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> jitter(-0.06f, 0.06f);
    for (const base_rarity& b : bases)
        set(b.res, std::clamp(b.val + jitter(rng), 0.05f, 1.0f));

    return rarity;
}

// Deposits, keyed on the axis that actually decides each one (BL-519).
//
// THIS SPLIT IS THE ITEM PAYING FOR ITSELF. Ore follows the SUBSTRATE, timber and
// produce follow the COVER, and separating them is what makes a forested metallic
// mountain carry both — which the single overloaded slot made impossible, since
// naming the forest cost you the metal.
//
// Every row below is the old table restated, not re-tuned: each old composition
// maps to exactly one (substrate, cover) pair, the draws happen in the same order
// with the same magnitudes, and the tiles that were bearing before are bearing
// now. What is genuinely new is that MORE tiles reach the biotic rows, because
// Pass 4d can dress rocky and volcanic ground the biome table left bare.
//
// ---------------------------------------------------------------------------
// BL-762 — THE OUTPUT IS SPLIT BY ORIGIN, THE STREAM IS NOT
// ---------------------------------------------------------------------------
//
// Ben's reorder (point 1) puts metals with the body and the biosphere's residue
// with Life. The obvious way to build that — two functions, geology first, life
// second — is WRONG HERE, and the reason is the whole hazard on this item:
// `tile_rng` runs on past this call into the endemic amount draw and into
// derive_environment's hazard/habitability jitter. The rows below are
// interleaved (timber is drawn between stone and sand), so cutting them into two
// sequential passes reorders the stream and moves hazard and habitability on
// every tile of every world — a world change dressed as a refactor.
//
// So the traversal is untouched, draw for draw, and what changed is the
// DESTINATION: `put` and `put_rare` dispatch on `resource_origin_of`, so a
// resource lands in the body phase's array or the life phase's array according
// to the origin table rather than according to which line writes it. Two
// consequences worth naming. The split cannot be wrong by omission — the origin
// table is total over `resource_type` and static_asserted complete, so a new
// resource is classified or the build fails. And the body phase's output is now
// PROVABLY free of biological deposits, which is a structural fact a harness can
// read (generation_record::body_phase_placed) rather than a claim in a comment.
//
// ---------------------------------------------------------------------------
// BL-765 — AND NOW IT WRITES THROUGH IT: THE BODY PHASE PLACES NOTHING BIOTIC
// ---------------------------------------------------------------------------
//
// `put` below still receives every biological row, and the draw behind each one
// still HAPPENS — `roll(rng, ...)` is evaluated in the argument, before the
// lambda body runs — but the value is discarded. That is deliberate and it is
// the whole reason this shape was chosen over deleting the rows: `tile_rng` runs
// on past this function into the endemic amount draw and into
// derive_environment's hazard/habitability jitter, so a deleted draw would move
// hazard and habitability on every tile of every world. Drawn, consumed,
// discarded keeps this stream exactly where BL-762 left it, and the movement in
// the digests is then attributable to PLACEMENT rather than to stream drift —
// two different findings that must not be allowed to blur into one.
//
// Where the biological half is placed instead: `generate_life_deposits` below,
// on its own per-tile stream, from the palaeo record.
struct tile_deposits
{
    /// Phase 1, the body: the lithosphere's — ores, aggregates, ice.
    std::array<float, resource_count> geological{};
    /// Phase 2, life: the biosphere's residue, fossil and living alike.
    std::array<float, resource_count> biological{};

    /// The two halves as one array. They are DISJOINT by construction — a
    /// resource has exactly one origin — so the sum is a union, not a blend.
    std::array<float, resource_count> merged() const
    {
        std::array<float, resource_count> out{};
        for (std::size_t i = 0; i < resource_count; ++i)
            out[i] = geological[i] + biological[i];
        return out;
    }
};

void generate_deposits(terrain_substrate sub, terrain_cover cov, std::uint8_t density,
                       terrain_landform lf,
                       tile_deposits& dep, std::mt19937& rng,
                       std::mt19937& rare_rng,
                       const std::array<float, resource_count>& rarity)
{
    using su = terrain_substrate;
    using cv = terrain_cover;
    using r  = resource_type;
    // THE ORIGIN TABLE DECIDES, NOT THE CALL SITE. Every `put` below reads
    // exactly as it did; the routing is a property of the resource.
    auto put = [&](resource_type res, float v)
    {
        // BL-765: the body phase writes ONLY the lithosphere's. `v` has already
        // been drawn by the time we get here, which is the point — see the
        // header comment above. The origin table decides, not the call site.
        if (is_biological_resource(res)) return;
        dep.geological[static_cast<std::size_t>(res)] = v;
    };

    const bool mountain = lf == terrain_landform::mountain;
    const bool rift     = lf == terrain_landform::rift;
    const bool valley   = lf == terrain_landform::valley;
    const bool plains   = lf == terrain_landform::plains;
    const bool canyon   = lf == terrain_landform::canyon;

    // Cover thickness as a yield scalar, 0.6x at the sparse end to 1.15x at
    // closed canopy. This is the second consumer `cover_density` was added for
    // (BL-520's texture is the first): a wood that LOOKS thin should CUT thin,
    // and one number is what keeps those two from drifting apart. Centred so the
    // typical forest (density ~205) lands near 1.0 and the old magnitudes stand.
    const float thickness = 0.6f + 0.55f * cover_fraction(density);

    // --- ambient resources (guarantee at least one extractable per tile) ---
    if (sub != su::ocean && sub != su::icy)
        put(r::stone, roll(rng, 10.0f, 30.0f));
    // TIMBER FOLLOWS THE COVER, not the ground. The old rule read
    // `forest || wetland`; those are covers, and saying so is what admits a
    // forested rocky upland to the timber set.
    if (cov == cv::forest || cov == cv::marsh)
        put(r::timber, roll(rng, 15.0f, 40.0f) * thickness);
    if (sub == su::barren && (plains || canyon))
        put(r::sand, roll(rng, 10.0f, 25.0f));
    if (cov == cv::marsh || valley)
        put(r::clay, roll(rng, 8.0f, 20.0f));
    // PEAT is the old `tundra` row, and `sedimentary + scrub` is exactly that
    // biome — nothing else produces the pair, because Pass 4c writes only onto
    // bare ground and sedimentary always leaves the biome table dressed.
    if (sub == su::sedimentary && cov == cv::scrub && (plains || valley))
        put(r::peat, roll(rng, 5.0f, 15.0f));

    // --- primary deposits (prototype subset; other resources stay zero) ---
    // ORE FOLLOWS THE SUBSTRATE. Every mineral row keys on the ground alone, so
    // dressing a tile with vegetation no longer costs it its geology.
    switch (sub)
    {
        case su::barren:
            put(r::iron_ore,  roll_mod(rng, 0.0f, 150.0f, mountain ? 1.4f : rift ? 1.2f : 1.0f));
            put(r::petroleum, roll_mod(rng, 0.0f, 120.0f, valley ? 1.2f : 1.0f));
            break;
        case su::rocky:
            put(r::iron_ore,  roll_mod(rng, 0.0f, 200.0f, mountain ? 1.5f : 1.0f));
            break;
        case su::volcanic:
            put(r::iron_ore,  roll_mod(rng, 0.0f, 150.0f, rift ? 1.3f : 1.0f));
            break;
        case su::icy:
            put(r::water,     roll(rng, 0.0f, 400.0f));
            break;
        case su::metallic:
            // Prototype maps the metallic primary to iron_ore (the 7-resource
            // subset); iron-nickel ore and PGM are authored in a later pass.
            put(r::iron_ore, roll(rng, 50.0f, 250.0f));
            put(r::regolith, roll(rng, 20.0f, 50.0f));
            break;
        case su::regolith:
            put(r::regolith, roll(rng, 20.0f, 50.0f));
            break;
        // SEDIMENTARY is the one substrate whose primary is decided by what grows
        // on it — which is the honest reading of the old table, where grassland,
        // forest, wetland and tundra were four covers on one kind of ground.
        case su::sedimentary:
            switch (cov)
            {
                case cv::grass:
                    put(r::agricultural_produce,
                        roll_mod(rng, 40.0f, 180.0f, valley ? 1.3f : 1.0f) * thickness);
                    // BL-586 slice 2 (2026-08-24): fibre is the ordinary case —
                    // a grass/marsh crop grown by this SAME cover-based
                    // ambient/biotic mechanic, ADDITIVE with agricultural
                    // produce (a pasture crop tile can carry ordinary produce
                    // too), not gated behind planetology endowment or
                    // endemics like `hides` below. Similar magnitude to
                    // agricultural produce, same tier as timber/clay.
                    put(r::fibre,
                        roll_mod(rng, 30.0f, 140.0f, valley ? 1.3f : 1.0f) * thickness);
                    break;
                case cv::forest:
                    put(r::agricultural_produce,
                        roll_mod(rng, 10.0f, 80.0f, valley ? 1.15f : 1.0f) * thickness);
                    break;
                case cv::marsh:
                    put(r::agricultural_produce, roll(rng, 40.0f, 200.0f) * thickness);
                    // Fibre also grows on marsh, same as grass above.
                    put(r::fibre, roll(rng, 30.0f, 150.0f) * thickness);
                    break;
                case cv::scrub:
                    // The old `tundra` row: thin ground with surface iron.
                    put(r::iron_ore, roll_mod(rng, 0.0f, 60.0f, mountain ? 1.3f : 1.0f));
                    break;
                default:
                    break;
            }
            break;
        case su::ocean:
        case su::coast: // BL-516: unreachable — Pass 4e refines the water kinds
        case su::lake:  // into `reported_sub` after this pass reads `sub`.
            break;
    }

    // --- full raw-set deposits (BL-040) ---
    // The raw resources beyond the v0.0.4 subset, authored here so the map carries
    // the complete Tier-1 set. Drawn from an INDEPENDENT rng stream (rare_rng) so
    // the calibrated block above — and derive_environment's draws, which share the
    // tile rng — stay bit-for-bit unchanged. Each resource's seeded rarity scalar
    // gates presence (frequency) and scales magnitude on top of terrain affinity;
    // affinities follow docs/economy/RESOURCES.md Tier 1.
    std::uniform_real_distribution<float> gate(0.0f, 1.0f);
    auto put_rare = [&](resource_type res, float lo, float hi)
    {
        const float s = rarity[static_cast<std::size_t>(res)];
        if (gate(rare_rng) >= s) return;            // frequency: sparse when rare
        put(res, roll(rare_rng, lo, hi) * s);       // magnitude: small when rare
    };

    switch (sub)
    {
        case su::barren:
            put_rare(r::coal,   30.0f, 140.0f);     // buried carbon
            put_rare(r::silica, 20.0f,  90.0f);
            break;
        case su::rocky:
            put_rare(r::silica,         20.0f, 100.0f);
            put_rare(r::copper_ore,     30.0f, 160.0f);
            put_rare(r::rare_earth_ore, 10.0f,  70.0f);
            break;
        case su::volcanic:
            put_rare(r::copper_ore,     30.0f, 180.0f);
            put_rare(r::rare_earth_ore, 20.0f, 100.0f);
            break;
        case su::metallic:
            put_rare(r::iron_nickel_ore,       60.0f, 260.0f);
            put_rare(r::platinum_group_metals, 20.0f, 120.0f);
            break;
        default:
            break;
    }
}

// ---------------------------------------------------------------------------
// BL-765 — THE LIFE PHASE. Coal where the ancient swamps were, oil where the
// ancient seas were, timber where the forest stands NOW.
// ---------------------------------------------------------------------------
//
// THE CROSSING THIS MAKES. BL-762 gave the deposit pass two destinations decided
// by the origin table; it did not change where anything was PLACED, and said so.
// The consequence was that a coal seam landed wherever the ground happens to be
// barren today, which is a statement about the modern map and not about the
// carboniferous. BL-763 gave drift a clock and BL-764 gave the ground a frame,
// and this is the pass that reads them: a tile is asked where it SAT when its
// fossils formed, and the fossil is placed from the climate it sat in.
//
// THE FOSSIL / LIVING SPLIT IS THE SAME ONE PLANETOLOGY S8 ALREADY ENCODES.
// There, fossils key off `st.peak` (a dead world keeps its coal) and living
// resources off `st.stage` (a dead world loses its forests). Here the same line
// falls between the epoch each row reads: coal and petroleum read the PAST;
// timber, produce, fibre and peat read the PRESENT — because that is where they
// are, not where they were.
//
// IT IS A CONSEQUENCE, NOT A ROLL (Ben, standing). The palaeo-climate predicate
// REPLACES the rarity gate that used to decide whether a tile carried coal at
// all: presence is now a fact about the world's history. The per-body rarity
// scalar survives only as a magnitude term, which is what keeps the
// rare-stays-rare ordering `build_rarity_profile` exists for.
//
// ITS OWN STREAM, for the reason BL-040's rare_rng has its own: `tile_rng` is
// consumed past the deposit call by the endemic draw and by
// derive_environment's jitter, so the life rows could not be re-cut in place
// without moving hazard and habitability everywhere.

/// What the palaeo record says about one tile, reduced to the two numbers the
/// Life phase actually consumes. Computed once per tile, before the ore-field
/// pre-pass replays the deposit rules, from two frames (`paleo_frame_at`, one
/// per fossil epoch) built exactly once for the whole generation.
struct life_site
{
    /// How readily an everwet mire stacked here at the land-burial epoch.
    /// 0 where no mire stacks: dry ground, ground off the grid (drifted over a
    /// pole, where the moisture sample would be a guess), or a belt too cold.
    float coal_belt = 0.0f;

    /// How productive the shallow sea over this ground was at the marine-anoxic
    /// epoch. 0 on ground that never sat low enough to be a shelf or a basin.
    float oil_belt = 0.0f;
};

/// The mire term for one palaeo-climate. Everwet is the binding condition — ~90%
/// of Earth's coal comes from one window whose cause is climate x tectonics, and
/// the wet cutoff here is `moisture_column`'s own, not a second copy of it.
/// The belt weighting says the rest: equatorial everwet mires are the type
/// locality, the cool-temperate measures are real but thinner, and nothing
/// stacks under a subpolar or polar sky.
float coal_belt_of(const paleo_frame& past, std::size_t idx, bool basin)
{
    // THE BASIN IS HALF THE MECHANISM, and S7 already says so: the coal window
    // is `greened_at x subsidence x climate`, and a world with no mobile lid
    // gets a quarter of it because nothing subsides. That is the term stated
    // per-body; this is the same term stated per-tile. Mires that do not stack
    // over a subsiding basin rot rather than becoming a seam, which is why the
    // ore-field candidate test has always wanted low ground for coal too.
    if (!basin) return 0.0f;
    if (!past.on_grid[idx]) return 0.0f;                        // no honest climate sample
    if (past.moisture.empty()) return 0.0f;                     // no field to be everwet in
    if (moisture_column(past.moisture[idx]) != 2) return 0.0f;  // not everwet
    switch (past.band[idx])
    {
        case lat_band::tropical:    return 1.00f;
        case lat_band::subtropical: return 0.85f;
        case lat_band::temperate:   return 0.55f;
        case lat_band::subpolar:
        case lat_band::polar:       break;
    }
    return 0.0f;
}

/// The shelf term. Petroleum is a MARINE legacy — Type I/II kerogen under anoxic
/// bottom water, which is why S8 gates it on oxygenation and not on land life —
/// so the ground has to have sat low (a shelf or an epicontinental basin, the
/// same reading `ore_fields_for` already uses for its regions) and under a
/// productive sky. Warm water is the productive water; a polar shelf is not.
float oil_belt_of(const paleo_frame& past, std::size_t idx, bool shelf)
{
    if (!shelf || !past.on_grid[idx]) return 0.0f;
    switch (past.band[idx])
    {
        case lat_band::tropical:
        case lat_band::subtropical: return 1.00f;
        case lat_band::temperate:   return 0.80f;
        case lat_band::subpolar:    return 0.45f;
        case lat_band::polar:       break;
    }
    return 0.0f;
}

/// Which drift epoch a fossil's window sits at, derived from the biosphere
/// history rather than authored per resource.
///
/// Two facts set it, and both come out of the chain rather than out of this
/// file. (1) WHICH window: coal is laid in the land-burial window and petroleum
/// in the marine-anoxic one — `land_burial_gyr` and `marine_anoxia_gyr`, the two
/// durations S7/S8 already compute and already spend on the endowment. (2) HOW
/// DEEP in the drift record it sits: a window that ran long is one whose
/// deposits reach further back, so the depth is the window's share of its own
/// chain ceiling, mapped across the `continent_drift_epochs` the record spans.
///
/// The ordering falls out of the chain too, and the caller enforces it: marine
/// anoxia opens at oxygenation, land burial only after land is colonised, so the
/// oil epoch is never SHALLOWER than the coal epoch on the same body.
///
/// Past `continent_drift_epochs` a single straight-line drift vector stops being
/// a reconstruction (CONTINENTS.md § The drift clock), so the depth is clamped
/// there rather than extrapolated — the query answers at any depth and the
/// caller owns it, and this is the caller.
int epoch_for_window(float window_gyr, float ceiling_gyr)
{
    if (!(ceiling_gyr > 0.0f) || !(window_gyr > 0.0f)) return 0;
    const float share = std::clamp(window_gyr / ceiling_gyr, 0.0f, 1.0f);
    const int e = static_cast<int>(std::lround(share * static_cast<float>(continent_drift_epochs)));
    return std::clamp(e, 0, continent_drift_epochs);
}

/// The Life phase's deposits for one tile. The mirror of `generate_deposits`:
/// that one writes only the lithosphere's, this one only the biosphere's, and
/// the origin table enforces both ends.
void generate_life_deposits(terrain_substrate sub, terrain_cover cov, std::uint8_t density,
                            terrain_landform lf, const life_site& site,
                            tile_deposits& dep, std::mt19937& rng,
                            const std::array<float, resource_count>& rarity)
{
    using su = terrain_substrate;
    using cv = terrain_cover;
    using r  = resource_type;

    auto put = [&](resource_type res, float v)
    {
        // The mirror of the body phase's guard. Both ends are decided by the
        // origin table, so the partition cannot be wrong by omission.
        if (!is_biological_resource(res)) return;
        dep.biological[static_cast<std::size_t>(res)] = v;
    };

    const bool valley = lf == terrain_landform::valley;
    const bool plains = lf == terrain_landform::plains;
    const float thickness = 0.6f + 0.55f * cover_fraction(density);

    // --- LIVING: what grows here NOW ---------------------------------------
    // Magnitudes and predicates carried over unchanged from the body phase's
    // rows, so the world still feeds itself at the same scale. What moved is
    // which stream they draw from, not what they say.
    if (cov == cv::forest || cov == cv::marsh)
        put(r::timber, roll(rng, 15.0f, 40.0f) * thickness);

    // PEAT KEEPS THE RULE RESOURCES.md AUTHORS: a PAIR, scrub cover on
    // sedimentary substrate, on plains or valley. Living resource, read from the
    // present cover — only the stream it draws from moved.
    //
    // THE MOVE TO MARSH-ONLY WAS A NARROWING THE TABLE DOES NOT SANCTION
    // (re-examined on Ben's call, 2026-09-06). It was a defensible reading of the
    // prose — a peat bog is a marsh — but § Ambient goods states the rule as a
    // pair on scrub, and marsh is rarer than scrub, so the change cost 58% of the
    // world's peat (7792 -> 3307 raw) as a side effect of a comment rather than a
    // decision. The docs are the authority: where code and doc disagree one of
    // them is wrong, and the fix is work rather than a footnote. If peat should
    // come from marsh, RESOURCES.md's Peat row changes first.
    if (sub == su::sedimentary && cov == cv::scrub && (plains || valley))
        put(r::peat, roll(rng, 5.0f, 15.0f));

    if (sub == su::sedimentary)
    {
        switch (cov)
        {
            case cv::grass:
                put(r::agricultural_produce,
                    roll_mod(rng, 40.0f, 180.0f, valley ? 1.3f : 1.0f) * thickness);
                put(r::fibre,
                    roll_mod(rng, 30.0f, 140.0f, valley ? 1.3f : 1.0f) * thickness);
                break;
            case cv::forest:
                put(r::agricultural_produce,
                    roll_mod(rng, 10.0f, 80.0f, valley ? 1.15f : 1.0f) * thickness);
                break;
            case cv::marsh:
                put(r::agricultural_produce, roll(rng, 40.0f, 200.0f) * thickness);
                put(r::fibre, roll(rng, 30.0f, 150.0f) * thickness);
                break;
            default:
                break;
        }
    }

    // --- FOSSIL: what stood here THEN --------------------------------------
    // Presence is the palaeo predicate, not a draw. The magnitude keeps the old
    // range and the per-body rarity scalar, so a coal-poor campaign is still a
    // coal-poor campaign; what changed is WHERE the seams are.
    if (site.coal_belt > 0.0f)
        put(r::coal, roll(rng, 30.0f, 140.0f)
                     * rarity[static_cast<std::size_t>(r::coal)] * site.coal_belt);

    if (site.oil_belt > 0.0f)
        put(r::petroleum, roll_mod(rng, 0.0f, 120.0f, valley ? 1.2f : 1.0f)
                          * rarity[static_cast<std::size_t>(r::petroleum)] * site.oil_belt);
}

// Hazard and habitability are not authored in the design tables; they are derived
// here from the SUBSTRATE (a base ceiling), the COVER (what living there is
// actually like) and the landform (a slope/exposure modifier).
//
// BL-519 split the first of those in two, and the split is legible in the numbers:
// the old table's four biotic rows differed from each other by the cover, not the
// ground — grassland and forest scored identically at 0.80, wetland a little lower
// for the mire, tundra much lower for the cold. So the substrate row now carries
// the geology's contribution and the cover row carries the rest, and each old
// composition reproduces its old pair exactly.
void derive_environment(terrain_substrate sub, terrain_cover cov, terrain_landform lf,
                        float& hazard, float& habitability, std::mt19937& rng)
{
    using su = terrain_substrate;
    using cv = terrain_cover;

    float base_haz = 0.25f;
    float base_hab = 0.25f;
    switch (sub)
    {
        // Sedimentary is the settlement substrate; its cover decides how much of
        // that potential is realised, immediately below.
        case su::sedimentary: base_haz = 0.15f; base_hab = 0.80f; break;
        case su::barren:      base_haz = 0.25f; base_hab = 0.25f; break;
        case su::rocky:       base_haz = 0.35f; base_hab = 0.25f; break;
        case su::icy:         base_haz = 0.40f; base_hab = 0.20f; break;
        case su::regolith:    base_haz = 0.30f; base_hab = 0.20f; break;
        case su::metallic:    base_haz = 0.30f; base_hab = 0.10f; break;
        case su::volcanic:    base_haz = 0.70f; base_hab = 0.10f; break;
        case su::ocean:
        case su::coast:       // BL-516: unreachable here — Pass 4e refines the water
        case su::lake:        base_haz = 0.10f; base_hab = 0.50f; break;
                              // kinds into `reported_sub` AFTER this pass reads `sub`.
    }

    // The cover's own contribution. On sedimentary ground these reproduce the old
    // per-composition numbers exactly (grass/forest 0.80, marsh 0.65, scrub — the
    // old tundra — 0.40 at a raised hazard); elsewhere they modulate a substrate
    // that used to have no way to say a cover was there at all.
    switch (cov)
    {
        case cv::marsh: base_hab = std::min(base_hab, 0.65f); break;
        case cv::scrub: base_hab = std::min(base_hab, 0.40f); base_haz = std::max(base_haz, 0.30f); break;
        case cv::snow:  base_hab *= 0.55f; base_haz += 0.10f; break;
        case cv::dunes: base_hab *= 0.60f; base_haz += 0.05f; break;
        case cv::ash:   base_hab *= 0.70f; base_haz += 0.10f; break;
        case cv::salt:  base_hab *= 0.55f; break;
        // Vegetation on ground that is not soil is a mild IMPROVEMENT — shelter,
        // fuel and forage where there was none. It cannot lift a tile past the
        // sedimentary ceiling, so a forested crag stays worse than a meadow.
        case cv::forest:
        case cv::grass: if (sub != su::sedimentary) base_hab = std::min(0.80f, base_hab * 1.30f); break;
        // Urban: the BL-366 ceiling is applied by maybe_transform_to_urban at the
        // moment of transform, not here — no tile generates urban.
        case cv::urban:
        case cv::none:  break;
    }

    switch (lf)
    {
        case terrain_landform::mountain: base_haz += 0.25f; base_hab *= 0.70f; break;
        case terrain_landform::rift:     base_haz += 0.30f; base_hab *= 0.60f; break;
        case terrain_landform::canyon:   base_haz += 0.10f; break;
        case terrain_landform::crater:   base_haz += 0.05f; break;
        case terrain_landform::valley:   base_hab *= 1.15f; break;
        case terrain_landform::highland: base_hab *= 0.90f; break;
        case terrain_landform::plains:   break;
    }

    std::uniform_real_distribution<float> jitter(-0.05f, 0.05f);
    hazard       = std::clamp(base_haz + jitter(rng), 0.0f, 1.0f);
    habitability = std::clamp(base_hab + jitter(rng), 0.0f, 1.0f);
}

} // namespace

// ---------------------------------------------------------------------------
// BL-965 — THE BODY HALF. Passes 1-5 (with 4b-4e) and the BODY phase of Pass 6.
// ---------------------------------------------------------------------------
//
// `generate_body_tiles` used to be one function running every pass, so tuning
// a coal or peat rule cost a full regeneration of the surface above it — and
// the census that shows the effect runs 120 of them. The pipeline is cut at the
// Body/Life boundary into two callable halves with the `generation_record` as
// the seam: this half owns everything that is a fact about the GROUND (the
// heightmap, the ocean, the climate, the composition, the landforms, the
// lithosphere's deposits, the environment), `generate_life_deposits_over` owns
// everything that is a fact about what LIVED on it, and `generate_body_tiles`
// is the two called in order. The whole is bit-identical to the monolith; the
// halves exist so the second can be re-run over a cached first.
std::vector<entity_id> generate_body_surface(
    world& w,
    entity_id body_id,
    int gw, int gh,
    const body_profile& profile,
    uint32_t seed,
    const planetology_state* pl,
    generation_record& record,
    const std::vector<float>* continent_bias,
    const std::vector<uint8_t>* convergent,
    const continent_state* continents,
    int lake_size_cap)
{
    const int total = gw * gh;

    // Distinct prime-ish seed offsets keep each stochastic pass independent, so
    // pass order does not bleed into another pass's draws.
    const uint32_t seed_height   = seed ^ 0x9E3779B1u;
    const uint32_t seed_moisture = seed ^ 0x85EBCA6Bu;
    const uint32_t seed_comp     = seed ^ 0xC2B2AE35u;
    const uint32_t seed_cluster  = seed ^ 0x27D4EB2Fu;
    const uint32_t seed_deposit  = seed ^ 0x165667B1u;

    // --- Pass 1: heightmap ---
    simplex_noise height_noise(seed_height);
    std::vector<float> height(total);
    for (int row = 0; row < gh; ++row)
        for (int col = 0; col < gw; ++col)
            height[col + row * gw] = fbm_cylinder(height_noise, col, row, gw, /*base_cycles=*/4.0f, /*octaves=*/5);

    // Continents/Drift (BL-210): plate-boundary uplift/rift is a CONSEQUENCE of
    // Planetology's S3 Engine output, added before normalisation so it shapes
    // the same heightmap a pure-noise pass would otherwise produce, not a
    // second competing terrain source.
    if (continent_bias && continent_bias->size() == static_cast<std::size_t>(total))
    {
        for (int idx = 0; idx < total; ++idx)
            height[static_cast<std::size_t>(idx)] += (*continent_bias)[static_cast<std::size_t>(idx)];
    }

    normalise(height);

    // Moisture (Pass 3's second axis): independent of latitude.
    simplex_noise moisture_noise(seed_moisture);
    std::vector<float> moisture(total);
    for (int row = 0; row < gh; ++row)
        for (int col = 0; col < gw; ++col)
            moisture[col + row * gw] = fbm_cylinder(moisture_noise, col, row, gw, /*base_cycles=*/3.0f, /*octaves=*/4);
    normalise(moisture);

    // The three terrain axes as parallel arrays (BL-519). `bio` is the internal
    // Pass 4a intermediate; `sub`/`cov`/`dens` are what the tiles are built from.
    std::vector<biome>             bio(total, biome::barren);
    std::vector<terrain_substrate> sub(total, terrain_substrate::barren);
    std::vector<terrain_cover>     cov(total, terrain_cover::none);
    std::vector<std::uint8_t>      dens(total, 0u);
    std::vector<terrain_landform>    land(total, terrain_landform::plains);
    std::vector<bool>                is_ocean(total, false);

    // --- Pass 2: ocean placement ---
    float ocean_threshold = 0.0f;
    int   ocean_tiles     = 0;
    // The biased heights the threshold is tested against, kept only when a record
    // was asked for (BL-303). Stays empty on a body with no ocean pass.
    std::vector<float> ocean_score;
    // Poorly-drained ground: the lowest slice of LAND, measured against this
    // body's own sea level rather than an absolute height. Filled by Pass 2 and
    // consumed by Pass 4b (drainage). Empty on a body with no standing water,
    // which is exactly the case where "poorly drained" has no meaning.
    std::vector<uint8_t> lowland(total, 0u);
    if (profile.hydrology == hydrological_state::liquid && profile.water_fraction > 0.0f)
    {
        // Bias the heightmap downward toward the equator so ocean concentrates
        // there without enforcing a uniform band; the noise keeps the coastline
        // irregular.
        //
        // Tuned 2026-06-14: bias_amp lowered 0.15 → 0.07 → 0.05. The old value
        // drowned most tropical/subtropical land, collapsing forest (~1%) and
        // wetland (~0%) on Kepler. Reducing the bias widens the equatorial
        // landmass belt and lets high-moisture tropical/subtropical tiles reach
        // the forest/wetland branches of biome_atmospheric(). Total ocean
        // fraction is still set by the percentile threshold against water_fraction
        // (0.60 for Kepler), so ocean coverage stays correct; only the
        // land-to-water *distribution* across latitudes changes.
        constexpr float bias_amp = 0.05f;
        std::vector<float> biased(total);
        for (int row = 0; row < gh; ++row)
        {
            const float lat  = (gh > 1)
                ? (static_cast<float>(row) - static_cast<float>(gh - 1) * 0.5f) / (static_cast<float>(gh - 1) * 0.5f)
                : 0.0f;
            const float bias = bias_amp * (1.0f - lat * lat);
            for (int col = 0; col < gw; ++col)
            {
                const int idx = col + row * gw;
                biased[idx] = height[idx] - bias;
            }
        }

        std::vector<float> sorted = biased;
        std::sort(sorted.begin(), sorted.end());
        const int k = std::clamp(static_cast<int>(profile.water_fraction * static_cast<float>(total)), 0, total - 1);
        ocean_threshold = sorted[static_cast<std::size_t>(k)];

        for (int idx = 0; idx < total; ++idx)
        {
            if (biased[idx] < ocean_threshold)
            {
                is_ocean[idx] = true;
                bio[idx]      = biome::ocean;
                ++ocean_tiles;
            }
        }

        // Land elevation runs from `ocean_threshold` (the shoreline) up to
        // sorted.back(). Take the bottom `lowland_share` of that ordering — a
        // PERCENTILE, like the ocean threshold above it, so the coastal-plain
        // slice exists on every seed instead of depending on where a noise blob
        // happened to land. An absolute cut cannot do this job: the Pass 5 valley
        // fill uses height < 0.35 and finds literally zero Kepler tiles, because
        // the ocean already took the bottom 60% of the heightmap.
        //
        // 0.15 is the ground genuinely near base level — coastal plain and delta,
        // where water has nowhere further to go. Widening it to 0.20-0.25 starts
        // taking ordinary inland plain that drains perfectly well, which is not
        // what this pass is for; measured, those values push Kepler's wetland to
        // 3.2%/4.0% of land by marshing ground that has no reason to be marsh.
        constexpr float lowland_share = 0.15f;
        if (k < total - 1)
        {
            const int lk = k + static_cast<int>(lowland_share * static_cast<float>(total - 1 - k));
            const float lowland_threshold = sorted[static_cast<std::size_t>(std::clamp(lk, k, total - 1))];
            for (int idx = 0; idx < total; ++idx)
                if (!is_ocean[idx] && biased[idx] <= lowland_threshold)
                    lowland[static_cast<std::size_t>(idx)] = 1u;
        }

        // Last use of `biased`, so the capture costs a move rather than a copy.
        // Always taken since BL-965: the record is the seam, and is always built.
        ocean_score = std::move(biased);
    }

    // --- Pass 3: latitude bands ---
    //
    // BL-963: THE PRESENT IS THE FRAME AT EPOCH 0. The band raster is read from
    // each tile's plate-carried position through the same frame the Life phase
    // reads the fossil epochs from, not from the raster row — the row is where
    // the ground IS, and at epoch 0 that is also where the frame puts it, so
    // the two agree bit for bit (continent_drift P1b/P7 hold them to each
    // other). The difference is what the present now IS: one member of a
    // family indexed by epoch, rather than a separate lookup the palaeo query
    // had to be proved equal to.
    //
    // A null continents result leaves the ground stationary at every epoch —
    // the frame with an empty plate set returns the present, which is the
    // honest answer for a body with no drift history rather than a degraded
    // one. The same reference serves the Life phase's fossil epochs below.
    static const continent_state k_no_drift{};
    const continent_state& cs = continents ? *continents : k_no_drift;
    std::vector<lat_band> band =
        paleo_frame_at(cs, gw, gh, /*epochs_back=*/0, profile.temperature).band;

    // A climate's edge wanders: each tile reads the raster a few rows north or south,
    // by a smooth field, so no ground ends along a line of latitude (Ben, 2026-12-20).
    {
        const std::vector<lat_band> straight = band;
        const simplex_noise bend(seed_comp ^ 0x42454E44u);
        const float cycles = std::max(2.0f, static_cast<float>(gw) / k_region_tiles);
        for (int row = 0; row < gh; ++row)
            for (int col = 0; col < gw; ++col)
            {
                const float stray = fbm_cylinder(bend, col, row, gw, cycles, /*octaves=*/3);
                const int   at = row + static_cast<int>(std::lround(stray * k_band_wander * static_cast<float>(gh)));
                band[static_cast<std::size_t>(col + row * gw)] =
                    straight[static_cast<std::size_t>(col + std::clamp(at, 0, gh - 1) * gw)];
            }
    }

    // --- Pass 4: composition ---
    const bool  airless = profile.atmosphere == atmosphere_class::none
                       || profile.atmosphere == atmosphere_class::thin;
    const float volc_p  = volcanic_probability(profile.geology);
    // BL-167: a world whose biosphere never reached land cannot carry grassland,
    // forest, wetland or tundra. This one condition is what makes a dead world
    // LOOK dead on the canvas rather than merely reading poorer in a ledger.
    const bool  biotic  = (pl == nullptr) || pl->stage >= life_stage::land;
    const auto warm = [&](int idx) { return band[idx] == lat_band::subtropical || band[idx] == lat_band::tropical; };

    // Each choice is read off its own regional field, ranked over the ground it covers:
    // a table cell's weights hold over that cell, volcanic ground over the warm bands.
    std::vector<int> cell(static_cast<std::size_t>(total), -1), hot(static_cast<std::size_t>(total), -1);
    const bool tabled = !airless && profile.bias != composition_bias::metallic;
    for (int idx = 0; idx < total; ++idx)
    {
        if (is_ocean[idx])
            continue;
        cell[idx] = tabled ? static_cast<int>(band[idx]) * 3 + moisture_column(moisture[idx]) : 0;
        if (tabled && warm(idx) && volc_p > 0.0f)
            hot[idx] = 0;
    }
    const std::vector<float> place_c = regional_place(seed_comp, gw, gh, cell);
    const std::vector<float> place_v = regional_place(seed_comp ^ 0x564F4C43u, gw, gh, hot);

    for (int idx = 0; idx < total; ++idx)
    {
        if (is_ocean[idx])
            continue;

        const lat_band b = band[idx];
        const float place = place_c[idx];
        biome c;

        if (profile.bias == composition_bias::metallic)
        {
            c = pick_weighted3(place, biome::metallic, 55,
                                         biome::rocky,    30,
                                         biome::regolith, 15);
        }
        else if (airless)
        {
            if (profile.hydrology == hydrological_state::polar_frozen && b == lat_band::polar)
            {
                c = biome::icy; // polar override for frozen-pole moons
            }
            else if (profile.temperature == temperature_class::scorching
                  || profile.temperature == temperature_class::hot)
            {
                c = pick_weighted3(place, biome::volcanic, 45,
                                             biome::barren,   40,
                                             biome::rocky,    15);
            }
            else
            {
                c = pick_weighted2(place, biome::regolith, 65,
                                             biome::rocky,    30);
            }
        }
        else
        {
            if (hot[idx] == 0 && place_v[idx] < volc_p)
                c = biome::volcanic;
            else
                c = biotic ? biome_atmospheric(b, moisture[idx], place)
                           : biome_abiotic(b, moisture[idx], place);
        }

        bio[idx] = c;
    }

    // --- Pass 4b: drainage (BL-338) ---
    //
    // Wetland is a DRAINAGE feature, not a climate zone. Until now it was
    // reachable only from two cells of the (band, moisture) table — subtropical
    // and tropical at high moisture — which on Kepler is 16% of rows, the same
    // rows the equatorial ocean bias drowns hardest. Moisture is latitude-blind
    // noise, so whether the home planet has any wetland at all was decided by
    // where one noise blob happened to sit. On the shipped seed it sat off the
    // equator: the subtropical/tropical bands came out DRY (437 of 624 land tiles
    // in the lowest moisture column) and the world generated 12 wetland tiles.
    // Meanwhile the wet ground the world does have — 2,332 high-moisture land
    // tiles in the temperate and subpolar bands — could not produce a marsh,
    // because latitude forbade it.
    //
    // Marshes form where low ground cannot drain: coastal plains, deltas, the
    // ground a river has nowhere to leave. That is height + water + moisture, and
    // height had no say in composition at all. So: low-lying, high-moisture ground
    // carrying an already-biotic cover becomes wetland.
    //
    // EXTENDS the table rather than contradicting it. The override adds the axis
    // the table lacks (elevation) to the two bands whose wet cell the table leaves
    // as ordinary vegetation, and stays out of the cells where the table has
    // already NAMED what wet ground is:
    //   - polar wet ground is icy, and a cap does not thaw because it is low;
    //   - subpolar wet ground is TUNDRA, which the table states deliberately.
    // Peat bog is a real subpolar landform and arguably belongs here, but taking
    // tundra would overrule the table's own answer for that band — and tundra
    // scores 9 for farm quality against wetland's 58 (settlement.cpp), so
    // converting it swings habitability hard enough to redraw the region map.
    // Left alone; if subpolar peatland is wanted it should be the table's call.
    //
    // Deliberately an OVERRIDE applied after the table, drawing no RNG of its own
    // — the same shape as the deposit_scalar / endowment post-multiplies in Pass
    // 6. It cannot shift any later draw, and Pass 5 is unchanged (pick_seeds prefers rocky/barren/regolith
    // on HIGH ground; this converts only biotic cover on the lowest ground).
    if (biotic && !airless && ocean_tiles > 0)
    {
        for (int idx = 0; idx < total; ++idx)
        {
            if (is_ocean[idx] || lowland[static_cast<std::size_t>(idx)] == 0u)
                continue;
            if (moisture_column(moisture[idx]) < 2)
                continue;
            const lat_band b = band[idx];
            if (b == lat_band::polar || b == lat_band::subpolar)
                continue;
            // Only ground that already carries a land biosphere: a marsh needs
            // vegetation. Barren, rocky and volcanic are excluded on their own
            // terms, and grassland/forest are the two covers the warm bands' wet
            // cells actually produce.
            const biome c = bio[idx];
            if (c == biome::grassland || c == biome::forest)
                bio[idx] = biome::wetland;
        }
    }

    // --- Pass 4c: decompose the biome onto the two axes (BL-519) ---
    //
    // No RNG stream is touched here or in Pass 4d, and that is the property the
    // whole change was structured around: every downstream pass — clusters,
    // deposits, environment, rivers, roads, nations, provinces — sees the same
    // draws it saw before, so any measurement that moved is attributable to the
    // new cover axis rather than to stream drift.
    for (int idx = 0; idx < total; ++idx)
    {
        const tile_axes a = decompose_biome(bio[idx], moisture[idx], seed_comp, idx);
        sub[idx]  = a.substrate;
        cov[idx]  = a.cover;
        dens[idx] = a.density;
    }

    // --- Pass 4d: cover refinement — Ben's "a mountain might have a forest" ---
    //
    // The only genuinely new terrain behaviour in BL-519. It dresses ground the
    // biome table left BARE and never rewrites a substrate, so it can add tiles
    // to a cover class but never remove one: the pre-split biotic distributions
    // are a floor, not a moving target.
    for (int idx = 0; idx < total; ++idx)
        cell[idx] = is_ocean[idx] || cov[idx] != terrain_cover::none ? -1 : static_cast<int>(sub[idx]);
    const std::vector<float> place_r = regional_place(seed_comp ^ 0x434F5645u, gw, gh, cell);
    for (int idx = 0; idx < total; ++idx)
    {
        if (is_ocean[idx])
            continue;
        tile_axes a{ sub[idx], cov[idx], dens[idx] };
        refine_cover(a, band[idx], moisture[idx], height[idx], biotic, place_r[idx], seed_comp, idx);
        cov[idx]  = a.cover;
        dens[idx] = a.density;
    }

    // --- Pass 4e: water kinds — lake, coast and ocean (BL-516) ---
    //
    // `sub` itself is left alone, deliberately: Passes 5 and 6 below still see
    // the coarse `ocean`, so no cluster, deposit or environment draw moves.
    // `reported_sub` is what the tile carries. See classify_water_kinds.
    std::vector<terrain_substrate> reported_sub = sub;
    classify_water_kinds(is_ocean, gw, gh, lake_size_cap, reported_sub);

    // --- Pass 5: landform clusters ---
    std::mt19937 cluster_rng(seed_cluster);
    std::vector<bool> claimed(total, false);
    for (int idx = 0; idx < total; ++idx)
        if (is_ocean[idx])
            claimed[idx] = true; // ocean blocks clusters and the valley fill

    for (feature_kind kind : { feature_kind::mountain, feature_kind::rift, feature_kind::crater })
    {
        const int n = seed_count(kind, profile.geology, airless, total);
        const std::vector<int> seeds = pick_seeds(kind, n, gw, gh, height, sub, band, is_ocean,
                                                  cluster_rng, convergent);
        for (int idx : seeds)
            grow_cluster(kind, idx % gw, idx / gw, gw, gh, land, claimed, cluster_rng);
    }

    // Remaining low ground becomes valley; everything else stays plains.
    for (int idx = 0; idx < total; ++idx)
        if (!claimed[idx] && !is_ocean[idx] && height[idx] < 0.35f)
        {
            land[idx]    = terrain_landform::valley;
            claimed[idx] = true;
        }

    // --- Pass 6, BODY phase: the lithosphere's deposits, the environment, the tiles ---
    //
    // BL-965 — THE CUT. This is the last thing the Body half does, and the seam
    // it leaves is exactly two things the Life half cannot read off a tile or
    // recompute without re-running the passes above: the raw geological deposit
    // per tile, and the endemic amounts drawn below. Everything else the Life
    // half needs is either on the tile it is handed (the three axes, the water
    // kind) or already in the record (height, moisture).
    //
    // THE ONE STREAM THAT CROSSES THE CUT. `tile_rng` is consumed by three things
    // in order: the body deposit block, the endemic amount draw, and
    // derive_environment's hazard/habitability jitter. The middle one is
    // Life-phase OUTPUT (an endemic good is biosphere by origin, and it is
    // accounted in `life_phase_placed`) sitting on a Body-phase STREAM, and it
    // cannot move to the other side of the cut without re-cutting the stream and
    // moving hazard and habitability on every tile of every world — the hazard
    // BL-762 and BL-765 both name. So this half DRAWS it, keeping every draw
    // exactly where they left it, and records each amount for the Life half to
    // PLACE. The accounting stays with the placement.
    //
    // Per-body rarity field (BL-040): one seeded draw, stable across the body's
    // tiles, so each campaign varies while the rare-stays-rare ordering holds.
    // A pure function of the seed, so the Life half re-derives the same profile
    // rather than carrying it.
    const std::array<float, resource_count> rarity = build_rarity_profile(seed ^ 0x68E31DA4u);

    // BL-762: what the body phase PLACED, summed over the body. Accumulated in
    // raster order out of one traversal, so the sum is order-independent in fact
    // and order-fixed in form — no map walk, no float ordering surprise.
    std::array<double, resource_count> body_placed{};

    record.body_deposits.assign(static_cast<std::size_t>(total), std::array<float, resource_count>{});
    record.endemic_draws.clear();

    std::vector<entity_id> tile_ids(total, null_entity);
    for (int row = 0; row < gh; ++row)
    {
        for (int col = 0; col < gw; ++col)
        {
            const int idx = col + row * gw;

            // Per-tile RNG keyed on body seed + tile index: deposits are stable
            // across runs and independent of neighbouring tiles.
            std::mt19937 tile_rng(seed_deposit ^ (static_cast<uint32_t>(idx) * 2654435761u));
            // Independent stream for the full raw-set additions, so they cannot
            // perturb the calibrated subset draws or derive_environment (BL-040).
            std::mt19937 rare_rng(seed_deposit ^ (static_cast<uint32_t>(idx) * 40503u) ^ 0x5BD1E995u);

            // BL-762/BL-765: the body traversal is untouched draw-for-draw (it
            // still draws every biological row and discards it). Only its
            // geological half is kept; the life half is placed by
            // generate_life_deposits_over on its own stream.
            tile_deposits phases{};
            if (!is_ocean[idx])
                generate_deposits(sub[idx], cov[idx], dens[idx], land[idx], phases, tile_rng, rare_rng, rarity);

            for (std::size_t r = 0; r < resource_count; ++r)
                body_placed[r] += static_cast<double>(phases.geological[r]);
            record.body_deposits[static_cast<std::size_t>(idx)] = phases.geological;

            // C -> D: endemic trade goods (BL-191) — the DRAW only; the Life half
            // places it. A tile qualifies only if it is inside the good's
            // latitude band AND its longitude sector AND carries a composition
            // the crop can grow on. The sector test is what makes it endemic
            // rather than merely climatic, and it wraps, since the surface does.
            if (pl && !pl->endemics.empty() && !is_ocean[idx])
            {
                const float lat = std::fabs(static_cast<float>(row) / static_cast<float>(gh - 1) - 0.5f) * 2.0f;
                const float lon = static_cast<float>(col) / static_cast<float>(gw);

                for (const endemic_good& e : pl->endemics)
                {
                    if (lat < e.lat_lo || lat > e.lat_hi)
                        continue;

                    // Wrapped angular separation from the origin region's centre.
                    float d = std::fabs(lon - e.sector_centre);
                    if (d > 0.5f) d = 1.0f - d;
                    if (d > e.sector_width * 0.5f)
                        continue;

                    // Composition the crop actually grows on. All of these are
                    // biotic, so they only exist on a world that reached a land
                    // biosphere in the first place — which is the same gate the
                    // endemic set itself sits behind.
                    // CROPS FOLLOW THE COVER (BL-519). Each of these is a
                    // claim about what grows here, not about the geology — which
                    // is why the old list had to name compositions to say it.
                    const terrain_cover c = cov[idx];
                    bool suitable = false;
                    switch (e.good)
                    {
                        case resource_type::tobacco: suitable = (c == terrain_cover::grass); break;
                        case resource_type::spices:  suitable = (c == terrain_cover::marsh
                                                             || c == terrain_cover::forest); break;
                        case resource_type::coffee:  suitable = (c == terrain_cover::forest); break;
                        // Furs were the old `tundra` row. Tundra is gone as a
                        // terrain (Ben, 2026-08-21) and its ground is scrub, which
                        // is where the trapping actually happens.
                        case resource_type::furs:    suitable = (c == terrain_cover::scrub); break;
                        // BL-586 slice 2 (2026-08-24). Hides are pastured /
                        // hunted livestock and game, the literal reading of
                        // grazing ground — `grass`, shared with tobacco's
                        // cover exactly as `furs`/`scrub` already stands
                        // alone: the two are differentiated by latitude band
                        // and sector, not by cover.
                        case resource_type::hides:    suitable = (c == terrain_cover::grass); break;
                        default: break;
                    }
                    if (!suitable)
                        continue;

                    // Densest at the heart of the range, thinning toward its edge —
                    // so a origin region has a centre worth holding rather than a
                    // hard border.
                    const float falloff = 1.0f - (d / std::max(e.sector_width * 0.5f, 1e-4f));
                    std::uniform_real_distribution<float> u(0.0f, 1.0f);
                    const float amount = (30.0f + 90.0f * u(tile_rng)) * e.richness * falloff;
                    // The `> 1` gate is a pure function of the amount, so the
                    // draws that fail it are dropped here rather than carried:
                    // the Life half sees exactly the writes the monolith made,
                    // in the order it made them (raster, then endemic order).
                    if (amount > 1.0f)
                        record.endemic_draws.push_back(
                            generation_record::endemic_draw{ idx, e.good, amount });
                }
            }

            float hazard = 0.0f, habitability = 0.0f;
            derive_environment(sub[idx], cov[idx], land[idx], hazard, habitability, tile_rng);

            // The deposit arrays are left value-initialised here and written by
            // the Life half; the finished tile is identical to the one the
            // monolith assembled in a single initialiser.
            const entity_id tile_id = w.create_entity();
            w.tiles[tile_id] = tile_component{
                .body               = body_id,
                .grid_x             = col,
                .grid_y             = row,
                .substrate          = reported_sub[idx], // BL-516 water kind; == sub[idx] on land
                .cover              = cov[idx],
                .cover_density      = dens[idx],
                .landform           = land[idx],
                .resource_deposit   = {},
                .resource_remaining = {},
                .hazard_level       = hazard,
                .habitability       = habitability,
                // BL-517: retain Pass 1's heightmap value. A pure CAPTURE of the float
                // this function already computed — the same element that goes on to fill
                // generation_record::height below. It reads no RNG, derives nothing, and
                // changes no terrain, deposit or placement rule, so the generated surface
                // is bit-identical to the pre-BL-517 build.
                .height             = height[static_cast<std::size_t>(idx)],
            };
            tile_ids[idx] = tile_id;
        }
    }

    record.gw = gw;
    record.gh = gh;
    record.height   = std::move(height);
    record.moisture = std::move(moisture);
    record.band.resize(static_cast<std::size_t>(total));
    for (int idx = 0; idx < total; ++idx)
        record.band[static_cast<std::size_t>(idx)] = static_cast<uint8_t>(band[idx]);
    record.ocean_score     = std::move(ocean_score);
    record.ocean_threshold = ocean_threshold;
    record.ocean_tiles     = ocean_tiles;
    record.body_phase_placed = body_placed;
    // The Life half owns this; cleared so a record that was filled by the Body
    // half and never finished reads as such rather than carrying a stale sum.
    record.life_phase_placed = {};

    return tile_ids;
}

// ---------------------------------------------------------------------------
// BL-965 — THE LIFE HALF. The LIFE phase of Pass 6 and the ore-field pre-pass.
// ---------------------------------------------------------------------------
//
// Runs over a tile set the Body half built and the record it left, and can run
// over them AGAIN: it reads the seam and the tiles' axes, writes only the two
// deposit arrays on each tile and `life_phase_placed` on the record, and
// mutates nothing it reads. That is what makes it the re-entry a tuning loop
// wants — one Body half per seed, then the Life half as many times as the rule
// under test changes.
//
// The ore-field pre-pass lives here rather than with the body because its four
// region-forming resources are two of each phase and its one `prov_rng` stream
// draws for them interleaved (copper, petroleum, iron, coal): it needs the
// Life phase's bearing set before it can draw at all, and it cannot draw for
// the body's two first without moving the stream.
void generate_life_deposits_over(
    world& w,
    const std::vector<entity_id>& tile_ids,
    generation_record& record,
    const body_profile& profile,
    uint32_t seed,
    float deposit_scalar,
    const planetology_state* pl,
    const std::vector<uint8_t>* convergent,
    const continent_state* continents)
{
    const int gw = record.gw, gh = record.gh;
    const int total = gw * gh;
    // A record the Body half did not fill is a caller error, not a surface to
    // guess at: nothing is written rather than reading past the end.
    if (total <= 0
        || tile_ids.size()           != static_cast<std::size_t>(total)
        || record.height.size()      != static_cast<std::size_t>(total)
        || record.moisture.size()    != static_cast<std::size_t>(total)
        || record.body_deposits.size() != static_cast<std::size_t>(total))
        return;

    // The same derived seeds the Body half used — the deposit stream key is what
    // ties `life_rng` to its tile, and the rarity profile is a pure draw off its
    // own salt, so re-deriving both here is exact.
    const uint32_t seed_deposit = seed ^ 0x165667B1u;
    const std::array<float, resource_count> rarity = build_rarity_profile(seed ^ 0x68E31DA4u);

    const std::vector<float>& height   = record.height;
    const std::vector<float>& moisture = record.moisture;

    // The three axes and the ocean mask, read back off the tiles. The tile
    // carries the BL-516 water kind (ocean/coast/lake) where the passes above
    // saw the coarse `ocean`; on land the two are the same value. The coarse
    // form is what the deposit rules below were written against, and on water
    // no deposit rule runs, so folding the kinds back to `ocean` reproduces
    // exactly the `sub` the monolith handed them.
    std::vector<terrain_substrate> sub(total, terrain_substrate::barren);
    std::vector<terrain_cover>     cov(total, terrain_cover::none);
    std::vector<std::uint8_t>      dens(total, 0u);
    std::vector<terrain_landform>  land(total, terrain_landform::plains);
    std::vector<bool>              is_ocean(total, false);
    std::vector<bool>              shelf(total, false);      // BL-1522: coast water
    std::vector<float>             shelf_oil(static_cast<std::size_t>(total), 0.0f);
    for (int idx = 0; idx < total; ++idx)
    {
        const tile_component& t = w.tiles.at(tile_ids[static_cast<std::size_t>(idx)]);
        const bool water = is_water(t.substrate);
        is_ocean[idx] = water;
        shelf[idx]    = is_coastal_water(t.substrate);
        sub[idx]      = water ? terrain_substrate::ocean : t.substrate;
        cov[idx]      = t.cover;
        dens[idx]     = t.cover_density;
        land[idx]     = t.landform;
    }

    // BL-765 — THE PALAEO PRE-PASS. Ask every tile where it SAT when its fossils
    // formed, once, and reduce the answer to the two terms the Life phase
    // consumes. Done here rather than inside the tile loop because the ore-field
    // pre-pass below REPLAYS the deposit rules to build its bearing mask, and
    // two of its four region-forming resources (coal, petroleum) are now placed
    // from these terms — so both readers need the same array, and neither should
    // pay for the query twice.
    //
    // CONSUMES NO RANDOMNESS. `paleo_frame_at` is `paleo_tile_at` over the
    // raster, and that is a pure function of the plate set and the tile's
    // present position — the property that let BL-764 add it at all; nothing
    // here can shift a stream.
    std::vector<life_site> sites(static_cast<std::size_t>(total));
    {
        // "Sat low" has to be a percentile of the LAND range, not an absolute
        // height, for exactly the reason ore_fields_for gives: Pass 2 puts the
        // ocean threshold at the water_fraction percentile, so every land tile
        // sits above it and an absolute cutoff selects nothing. Same 40th
        // percentile, same meaning — old shelf and epicontinental basin.
        std::vector<float> land_h;
        land_h.reserve(static_cast<std::size_t>(total));
        for (int idx = 0; idx < total; ++idx)
            if (!is_ocean[idx]) land_h.push_back(height[static_cast<std::size_t>(idx)]);
        // The same two percentiles `ore_fields_for` names, and the same
        // meanings: the lowest 40% of land is old shelf and epicontinental
        // basin, a little higher is where the coal measures sit.
        float marine_cut = 0.0f, swamp_cut = 0.0f;
        if (!land_h.empty())
        {
            std::sort(land_h.begin(), land_h.end());
            const auto pct = [&](float q) {
                return land_h[static_cast<std::size_t>(q * static_cast<float>(land_h.size() - 1))];
            };
            marine_cut = pct(0.40f);
            swamp_cut  = pct(0.55f);
        }

        // The two epochs, derived from the biosphere history. The ceilings are
        // the chain's own clamps: S7 clamps the land-burial window at 0.6 Gyr and
        // S6 clamps marine anoxia at 4.0 Gyr, so normalising against them asks
        // "how much of the window this world COULD have had did it get?" rather
        // than inventing a scale here.
        const float coal_window_ceiling_gyr   = 0.6f;
        const float marine_window_ceiling_gyr = 4.0f;
        int coal_epoch = 0, oil_epoch = 0;
        if (pl)
        {
            coal_epoch = epoch_for_window(pl->land_burial_gyr,   coal_window_ceiling_gyr);
            oil_epoch  = epoch_for_window(pl->marine_anoxia_gyr, marine_window_ceiling_gyr);
            // The chain's own ordering, made binding: marine anoxia opens at
            // oxygenation and land burial only after land is colonised, so the
            // oil is never YOUNGER than the coal on the same body.
            if (oil_epoch < coal_epoch) oil_epoch = coal_epoch;
        }

        // BL-961 — THE INTERIOR AS IT STOOD THEN. The basin half of the coal
        // term and the shelf half of the oil term are both subsidence, and
        // subsidence is driven by the thermal budget; S7 spends that budget on
        // the coal window as a present-day scalar, and until now this pass did
        // the same, implicitly. Planetology's thermal series carries theta at
        // every drift epoch on the drift clock, so the two terms are scaled by
        // the epoch's own budget relative to today's. Heat only falls, so the
        // ratio is >= 1 and small — about a percent over the record's whole
        // depth — and it is stated as that rather than inflated: the series
        // is honest about how little the interior moved in 100 My, and the
        // answer is now read from the record instead of proxied from the present.
        // A missing series (or a dead interior) reads the present, exactly as a
        // missing drift record does — the honest degraded answer, not a guess.
        float coal_thermal = 1.0f, oil_thermal = 1.0f;
        if (pl && !pl->thermal_series.empty() && pl->thermal_series[0] > 0.0f)
        {
            const auto at = [&](int epoch) {
                const std::size_t k = static_cast<std::size_t>(
                    std::clamp(epoch, 0, static_cast<int>(pl->thermal_series.size()) - 1));
                return pl->thermal_series[k] / pl->thermal_series[0];
            };
            coal_thermal = at(coal_epoch);
            oil_thermal  = at(oil_epoch);
        }

        // A null continents result leaves the ground stationary at every epoch —
        // `paleo_tile_at` with an empty plate set returns the present, which is
        // the honest answer for a body with no drift history rather than a
        // degraded one.
        static const continent_state k_no_drift{};
        const continent_state& cs = continents ? *continents : k_no_drift;

        // BL-963: the two fossil epochs are read as FRAMES — the same family
        // Pass 3 read the present from at epoch 0, here at the coal and oil
        // epochs. `cs` is the reference Pass 3 established: a null continents
        // result leaves the ground stationary at every epoch, so both frames
        // collapse to the present, which is the honest answer for a body with
        // no drift history rather than a degraded one.
        const paleo_frame coal_frame =
            paleo_frame_at(cs, gw, gh, coal_epoch, profile.temperature, &moisture);
        const paleo_frame oil_frame =
            paleo_frame_at(cs, gw, gh, oil_epoch, profile.temperature, &moisture);

        for (int idx = 0; idx < total; ++idx)
        {
            if (is_ocean[idx])
            {
                // BL-1522 (Ben, 2026-11-10; TILES.md § Shelf petroleum): SHELF SEA carries
                // petroleum - the one deposit water holds. Here only the shelf tile's own
                // palaeo belt, read from the oil epoch's frame like any land tile; WHERE it
                // bears is decided after the tile loop, off the oil fields on land beside
                // it (the shelf pass below). Open ocean and lakes carry nothing.
                if (!shelf[static_cast<std::size_t>(idx)]) continue;
                const std::size_t i = static_cast<std::size_t>(idx);
                shelf_oil[i] = oil_belt_of(oil_frame, i, true) * oil_thermal;
                continue; // no other deposit pass runs on water
            }
            const std::size_t i = static_cast<std::size_t>(idx);
            const float h = height[i];
            sites[i].coal_belt = coal_belt_of(coal_frame, i, h <= swamp_cut) * coal_thermal;
            sites[i].oil_belt  = oil_belt_of(oil_frame, i, h <= marine_cut) * oil_thermal;
        }
    }

    // ore fields (Open calls 4). Own RNG stream, so adding this pass leaves
    // every earlier draw untouched; skipped entirely without a planetology state,
    // which keeps the null-pl identity contract exact.
    std::vector<std::pair<resource_type, std::vector<float>>> ore_field_maps;
    if (pl)
    {
        std::mt19937 prov_rng(seed ^ 0x0BE0F1E1u);
        struct spec { resource_type res; int count; float share; };
        // Counts sit inside Open calls 4's "2-5 seeded region records" per
        // resource. `share` is the fraction of the world's total that ends up in
        // those regions, ordered by how region-bound the real material is:
        // porphyry copper is the extreme (a handful of districts supply most of
        // world production), coal the mildest (workable seams are widespread even
        // though the great basins dominate tonnage).
        static constexpr spec k_specs[] = {
            { resource_type::copper_ore, 2, 0.65f },
            { resource_type::petroleum,  2, 0.60f },
            { resource_type::iron_ore,   2, 0.55f },
            { resource_type::coal,       3, 0.45f },
        };
        // Which tiles will actually bear each of these. The region budget has to
        // be conserved over the BEARING set: normalising over all land instead
        // silently cost a world 10-47% of its ore wherever a region landed on
        // ground that carries none.
        //
        // BOTH PHASES, deliberately: two of the four specs are biological
        // (coal, petroleum) and two geological, and the region budget is
        // conserved over the BEARING set regardless of which phase placed it.
        // The body's half is read off the seam — what the Body half placed, not
        // a replay of it — and the life half is replayed here, because
        // `generate_life_deposits` is a pure function of (axes, site, per-tile
        // stream) and the replay is exact. BL-765 made the split literal: the
        // two biological specs are not written by the body phase at all, so a
        // mask built from the seam alone would hand the field builder an empty
        // coal and petroleum set and silently throw both regions away.
        std::array<std::vector<uint8_t>, 4> bears;
        for (auto& b : bears) b.assign(static_cast<std::size_t>(total), 0u);
        for (int idx = 0; idx < total; ++idx)
        {
            if (is_ocean[idx]) continue;
            std::mt19937 lr(seed_deposit ^ (static_cast<uint32_t>(idx) * 2246822519u) ^ 0x1EAF10DEu);
            tile_deposits td{};
            td.geological = record.body_deposits[static_cast<std::size_t>(idx)];
            generate_life_deposits(sub[idx], cov[idx], dens[idx], land[idx],
                                   sites[static_cast<std::size_t>(idx)], td, lr, rarity);
            const std::array<float, resource_count> d = td.merged();
            for (std::size_t k = 0; k < 4; ++k)
                if (d[static_cast<std::size_t>(k_specs[k].res)] > 0.0f)
                    bears[k][static_cast<std::size_t>(idx)] = 1u;
        }

        for (std::size_t k = 0; k < 4; ++k)
        {
            const spec& s = k_specs[k];
            if (pl->endowment[static_cast<std::size_t>(s.res)] <= 0.0f)
                continue; // the world's history never made this — nothing to place
            const auto prov = ore_fields_for(s.res, s.count, gw, gh, height, is_ocean,
                                            convergent, &bears[k], prov_rng);
            if (prov.empty()) continue;
            ore_field_maps.emplace_back(s.res, ore_field_map(prov, gw, gh, bears[k], s.share));
        }
    }

    // BL-762: what the life phase PLACED, summed over the body. Accumulated in
    // raster order out of one traversal, so the sum is order-independent in fact
    // and order-fixed in form — no map walk, no float ordering surprise.
    std::array<double, resource_count> life_placed{};

    // The endemic draws were recorded in raster order, then endemic order within
    // a tile; a cursor walks them in the same order the monolith wrote them.
    std::size_t endemic_cursor = 0;

    for (int row = 0; row < gh; ++row)
    {
        for (int col = 0; col < gw; ++col)
        {
            const int idx = col + row * gw;

            // BL-765: the LIFE phase's own stream, added for the reason rare_rng
            // was added — tile_rng is consumed past the deposit call by the
            // endemic draw and by derive_environment's jitter, so re-cutting the
            // biological rows in place would move hazard and habitability on
            // every tile of every world.
            std::mt19937 life_rng(seed_deposit ^ (static_cast<uint32_t>(idx) * 2246822519u) ^ 0x1EAF10DEu);

            // BL-762/BL-765: the two phases are separate destinations AND
            // separate rules. The body's half arrives through the seam; the life
            // traversal places the biosphere's residue from the palaeo record.
            tile_deposits phases{};
            phases.geological = record.body_deposits[static_cast<std::size_t>(idx)];
            if (!is_ocean[idx])
                generate_life_deposits(sub[idx], cov[idx], dens[idx], land[idx],
                                       sites[static_cast<std::size_t>(idx)], phases, life_rng, rarity);

            for (std::size_t r = 0; r < resource_count; ++r)
                life_placed[r] += static_cast<double>(phases.biological[r]);

            // Recombined for everything downstream. The halves are disjoint, so
            // this is a union and the tile carries exactly what it always did.
            std::array<float, resource_count> deposits = phases.merged();

            // BL-114: resource-abundance scalar. A pure post-multiply on the filled
            // deposit array — it draws no RNG, so deposit_scalar == 1.0f reproduces the
            // unscaled surface bit-for-bit. Earth-like is the ceiling (1.0); leaner
            // worlds pass a value below 1 (GENERATION_STRATEGY.md § The resource
            // ceiling). Applied before the reserve below so both scale consistently.
            for (std::size_t r = 0; r < resource_count; ++r)
                if (deposits[r] > 0.0f)
                    deposits[r] *= deposit_scalar;

            // BL-167: the Planetology endowment. Same pure post-multiply shape as
            // deposit_scalar above — it draws no RNG, so a null planetology state
            // reproduces the unscaled surface bit-for-bit. This is where "no life,
            // no coal" actually lands: a channel at 0.0 removes the resource
            // outright rather than merely thinning it.
            if (pl)
                for (std::size_t r = 0; r < resource_count; ++r)
                    if (deposits[r] > 0.0f)
                        deposits[r] *= pl->endowment[r];

            // ore fields: a third pure post-multiply in the same shape as the
            // two above, and equally RNG-free at this point (the placement drew
            // its randomness once, before the tile loop). The field is mean-1.0
            // over land, so this redistributes the endowment without changing
            // the world's total.
            for (const auto& [res, field] : ore_field_maps)
            {
                const std::size_t ri = static_cast<std::size_t>(res);
                if (deposits[ri] > 0.0f)
                    deposits[ri] *= field[static_cast<std::size_t>(idx)];
            }

            // C -> D: endemic trade goods (BL-191) — the PLACEMENT of the draws
            // the Body half made on `tile_rng`. Unlike the endowment above this
            // ADDS a deposit rather than scaling one, because an endemic good
            // has no base distribution to scale — it exists only where it evolved.
            for (; endemic_cursor < record.endemic_draws.size()
                   && record.endemic_draws[endemic_cursor].idx == idx; ++endemic_cursor)
            {
                const generation_record::endemic_draw& e = record.endemic_draws[endemic_cursor];
                deposits[static_cast<std::size_t>(e.good)] = e.amount * deposit_scalar;
                // BL-762: an endemic good is biosphere output, so it is the LIFE
                // phase that placed it. Every good in the endemic set is
                // `biological` by the origin table, and the set itself is empty
                // on a world that never reached a land biosphere — the
                // accounting and the gate agree.
                life_placed[static_cast<std::size_t>(e.good)] +=
                    static_cast<double>(e.amount * deposit_scalar);
            }

            // Seed the finite extraction reserve from richness. Richness stays the
            // rate multiplier; the reserve is what depletion (economy_system.cpp)
            // draws down. Scaled so a typical deposit lasts dozens of economy ticks.
            std::array<float, resource_count> remaining{};
            for (std::size_t r = 0; r < resource_count; ++r)
                if (deposits[r] > 0.0f)
                    remaining[r] = deposits[r] * deposit_reserve_factor;

            tile_component& t = w.tiles.at(tile_ids[static_cast<std::size_t>(idx)]);
            t.resource_deposit   = deposits;
            t.resource_remaining = remaining;
        }
    }

    // BL-1522: SHELF PETROLEUM (TILES.md § Shelf petroleum; calibrated 2026-11-11). An oil
    // FIELD on the shore runs out under the shelf, and nowhere else does the shelf bear.
    //   * A field is land oil in the top `k_shelf_field_quantile` of this body's bearing land
    //     - where the ore fields gathered it. Not any trace of oil: low coastal ground almost
    //     always bears some (the marine cut is the lowest 40% of land), and "touches land with
    //     oil" alone read as 84% of the shelf.
    //   * The field's EDGE: a shelf tile touching such land. Its PATCH: shelf tiles within
    //     `k_shelf_patch_steps` shelf steps of an edge tile.
    //   * Richness follows the field it extends: the richest field land an edge tile touches
    //     (a patch tile takes the richest edge beside it), times a draw in [0.4, 0.8], times the
    //     shelf tile's own palaeo belt (a polar shelf bears nothing), the patch at half. The
    //     land value already carries the body's scalars, so none is applied again.
    // Read after the tile loop, off the land's final deposits. ITS OWN STREAM per tile, so no
    // land tile's draw moves. Raster order throughout: deterministic.
    {
        constexpr float k_shelf_field_quantile = 0.91f;
        constexpr int   k_shelf_patch_steps    = 1;
        constexpr float k_shelf_patch_scale    = 0.5f;
        constexpr std::size_t rp = static_cast<std::size_t>(resource_type::petroleum);
        const auto oil_at = [&](int idx) {
            return w.tiles.at(tile_ids[static_cast<std::size_t>(idx)]).resource_deposit[rp];
        };
        float field_cut = 0.0f;
        {
            std::vector<float> bearing;
            for (int idx = 0; idx < total; ++idx)
                if (!is_ocean[idx] && oil_at(idx) > 0.0f)
                    bearing.push_back(oil_at(idx));
            if (!bearing.empty())
            {
                std::sort(bearing.begin(), bearing.end());
                field_cut = bearing[static_cast<std::size_t>(k_shelf_field_quantile
                                                             * static_cast<float>(bearing.size() - 1))];
            }
        }
        // step: 0 on an edge tile, s on the patch's ring s, -1 elsewhere. source: the field
        // richness the tile extends.
        std::vector<int>   step(static_cast<std::size_t>(total), -1);
        std::vector<float> source(static_cast<std::size_t>(total), 0.0f);
        std::vector<int>   frontier;
        std::pair<int, int> nb[6];
        int nc = 0;
        for (int idx = 0; idx < total; ++idx)
        {
            if (!shelf[static_cast<std::size_t>(idx)]) continue;
            hex_neighbours(idx % gw, idx / gw, gw, gh, nb, nc);
            float best = 0.0f;
            for (int k = 0; k < nc; ++k)
            {
                const int j = nb[k].first + nb[k].second * gw;
                if (!is_ocean[j] && oil_at(j) > 0.0f && oil_at(j) >= field_cut && oil_at(j) > best)
                    best = oil_at(j);
            }
            if (best > 0.0f)
            {
                step[static_cast<std::size_t>(idx)]   = 0;
                source[static_cast<std::size_t>(idx)] = best;
                frontier.push_back(idx);
            }
        }
        for (int s = 1; s <= k_shelf_patch_steps; ++s)
        {
            std::vector<int> next;
            for (const int idx : frontier) // ascending: raster order within each ring
            {
                hex_neighbours(idx % gw, idx / gw, gw, gh, nb, nc);
                for (int k = 0; k < nc; ++k)
                {
                    const int j = nb[k].first + nb[k].second * gw;
                    const std::size_t sj = static_cast<std::size_t>(j);
                    if (!shelf[sj] || (step[sj] >= 0 && step[sj] < s))
                        continue;
                    if (step[sj] < 0)
                    {
                        step[sj] = s;
                        next.push_back(j);
                    }
                    // The richest edge beside it - a max, so the walk order cannot matter.
                    source[sj] = std::max(source[sj], source[static_cast<std::size_t>(idx)]);
                }
            }
            std::sort(next.begin(), next.end());
            frontier = std::move(next);
        }
        const float scalars = deposit_scalar * (pl ? pl->endowment[rp] : 1.0f);
        for (int idx = 0; idx < total; ++idx)
        {
            const std::size_t i = static_cast<std::size_t>(idx);
            if (step[i] < 0 || !(shelf_oil[i] > 0.0f) || !(source[i] > 0.0f)) continue;
            std::mt19937 sea_rng(seed_deposit ^ (static_cast<uint32_t>(idx) * 2246822519u) ^ 0x5EA0F11Eu);
            float v = source[i] * roll(sea_rng, 0.4f, 0.8f) * shelf_oil[i];
            if (step[i] > 0) v *= k_shelf_patch_scale;
            if (!(v > 0.0f) || !std::isfinite(v)) continue;
            // The life phase's ledger is kept before the body scalars, as every row's is.
            if (scalars > 0.0f)
                life_placed[rp] += static_cast<double>(v / scalars);
            tile_component& t = w.tiles.at(tile_ids[i]);
            t.resource_deposit[rp]   = v;
            t.resource_remaining[rp] = v * deposit_reserve_factor;
        }
    }

    record.life_phase_placed = life_placed;
}

std::vector<entity_id> generate_body_tiles(
    world& w,
    entity_id body_id,
    int gw, int gh,
    const body_profile& profile,
    uint32_t seed,
    float deposit_scalar,
    const planetology_state* pl,
    generation_record* record,
    const std::vector<float>* continent_bias,
    const std::vector<uint8_t>* convergent,
    const continent_state* continents,
    int lake_size_cap)
{
    // BL-965: the two halves in order, over one record. A caller that asked for
    // no record still needs the seam between them, so a local one is built and
    // dropped; what the caller sees is unchanged — nothing.
    generation_record local;
    generation_record& seam = record ? *record : local;

    // The body's generated atmosphere becomes world state here, where its
    // profile is applied (world_save_version 41): the propellant routes read it
    // (PRODUCTION.md § Chemical Plant). A scratch world with no body record —
    // the wizard's probes, the ledger's regenerations — has nothing to carry it.
    if (const auto bit = w.bodies.find(body_id); bit != w.bodies.end())
        bit->second.atmosphere = profile.atmosphere;

    std::vector<entity_id> tile_ids =
        generate_body_surface(w, body_id, gw, gh, profile, seed, pl, seam, continent_bias, convergent,
                              continents, lake_size_cap);
    generate_life_deposits_over(w, tile_ids, seam, profile, seed, deposit_scalar, pl, convergent, continents);
    return tile_ids;
}

std::vector<entity_id> first_land_tiles(const std::vector<entity_id>& tile_ids,
                                        const world& w, int gw, int gh, int n)
{
    std::vector<entity_id> result;
    result.reserve(static_cast<std::size_t>(n));
    for (int row = 0; row < gh && static_cast<int>(result.size()) < n; ++row)
        for (int col = 0; col < gw && static_cast<int>(result.size()) < n; ++col)
        {
            const entity_id id = tile_ids[col + row * gw];
            if (id != null_entity && !is_water(w.tiles.at(id).substrate))
                result.push_back(id);
        }
    return result;
}
