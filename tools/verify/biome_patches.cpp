// ---------------------------------------------------------------------------
// biome_patches — how the home body's ground lies: regions, or a mix of single tiles.
//
// docs/generation/TILE_GENERATION.md § Pass 4, "Regions, not single tiles". Ben,
// 2026-12-20: ground reads best in many-tile groups. Prints, per seed, for the home
// body's land by (substrate, cover): its share of the land, the number of patches
// (connected tiles of one ground), and the share of it in patches of six tiles or
// fewer; then the whole map's like sides. It REPORTS and never gates: run it on the
// tree before and after a change to the composition passes and compare.
//
// Usage: biome_patches [--ppm <dir>] [seed ...]   (default 0 28 46)
// Headless: world/* logic only, no SDL and no Lua.
// ---------------------------------------------------------------------------

#include "world/hard_coded_world.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {

const char* ground_name(terrain_substrate s, terrain_cover c)
{
    switch (c)
    {
        case terrain_cover::grass:  return "grass";
        case terrain_cover::forest: return s == terrain_substrate::sedimentary ? "forest" : "forest on rock";
        case terrain_cover::marsh:  return "marsh";
        case terrain_cover::scrub:  return s == terrain_substrate::sedimentary ? "tundra" : "scrub on rock";
        case terrain_cover::snow:   return "snow";
        case terrain_cover::dunes:  return "dunes";
        case terrain_cover::ash:    return "ash";
        case terrain_cover::salt:   return "salt";
        case terrain_cover::urban:  return "urban";
        case terrain_cover::none:   break;
    }
    switch (s)
    {
        case terrain_substrate::barren:   return "barren";
        case terrain_substrate::rocky:    return "rocky";
        case terrain_substrate::volcanic: return "volcanic";
        case terrain_substrate::icy:      return "ice";
        case terrain_substrate::regolith: return "regolith";
        case terrain_substrate::metallic: return "metallic";
        default:                          return "other";
    }
}

std::uint32_t ground_colour(const std::string& n)
{
    static const std::map<std::string, std::uint32_t> k = {
        { "grass", 0x7da04b }, { "forest", 0x2f5a2c }, { "forest on rock", 0x4d6b45 }, { "marsh", 0x3f7f78 },
        { "tundra", 0x9c9a6a }, { "scrub on rock", 0x8b8757 }, { "snow", 0xf2f4f7 }, { "dunes", 0xe6c878 },
        { "ash", 0x4a4448 }, { "salt", 0xe9dfd2 }, { "barren", 0xb58a5c }, { "rocky", 0x8d8a86 },
        { "volcanic", 0x7c2f24 }, { "ice", 0xbfdcea }, { "urban", 0xff00ff },
    };
    const auto it = k.find(n);
    return it == k.end() ? 0xff00ffu : it->second;
}

void write_map(const std::string& path, const std::vector<const tile_component*>& at, int gw, int gh)
{
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) { std::printf("cannot write %s\n", path.c_str()); return; }
    constexpr int px = 6;
    std::fprintf(f, "P6\n%d %d\n255\n", gw * px, gh * px);
    for (int y = 0; y < gh * px; ++y)
        for (int x = 0; x < gw * px; ++x)
        {
            const int r = y / px, c = std::clamp((x - ((r & 1) ? px / 2 : 0)) / px, 0, gw - 1);
            const tile_component* t = at[static_cast<std::size_t>(r * gw + c)];
            const std::uint32_t v = !t || is_water(t->substrate) ? 0x1d3550u : ground_colour(ground_name(t->substrate, t->cover));
            const unsigned char b[3] = { static_cast<unsigned char>(v >> 16), static_cast<unsigned char>(v >> 8), static_cast<unsigned char>(v) };
            std::fwrite(b, 1, 3, f);
        }
    std::fclose(f);
}

} // namespace

int main(int argc, char** argv)
{
    std::vector<uint32_t> seeds;
    std::string ppm;
    for (int i = 1; i < argc; ++i)
    {
        if (std::string(argv[i]) == "--ppm" && i + 1 < argc) { ppm = argv[++i]; continue; }
        seeds.push_back(static_cast<uint32_t>(std::strtoul(argv[i], nullptr, 10)));
    }
    if (seeds.empty()) seeds = { 0u, 28u, 46u };

    for (uint32_t seed : seeds)
    {
        world_params wp;
        wp.seed = seed;
        const world w = make_hard_coded_world(wp);
        const body_component& b = w.bodies.at(w.home_body);
        const int gw = b.grid_width, gh = b.grid_height, n = gw * gh;
        std::vector<const tile_component*> at(static_cast<std::size_t>(n), nullptr);
        for (const auto& [id, t] : w.tiles)
            if (t.body == w.home_body)
                at[static_cast<std::size_t>(t.grid_y * gw + t.grid_x)] = &t;

        const auto land = [&](int i) { return at[static_cast<std::size_t>(i)] && !is_water(at[static_cast<std::size_t>(i)]->substrate); };
        const auto name = [&](int i) { return std::string(ground_name(at[static_cast<std::size_t>(i)]->substrate, at[static_cast<std::size_t>(i)]->cover)); };
        const auto beside = [&](int i, int k) { // odd-r offset
            static const int dr[6] = { 0, 0, -1, -1, 1, 1 };
            const int c = i % gw, r = i / gw, nr = r + dr[k];
            const int nc = k == 0 ? c + 1 : k == 1 ? c - 1 : c - 1 + (r & 1) + (k & 1);
            return nr < 0 || nr >= gh ? -1 : nr * gw + ((nc % gw) + gw) % gw;
        };

        struct row { long tiles = 0, small = 0; std::vector<int> patches; };
        std::map<std::string, row> rows;
        std::vector<char> seen(static_cast<std::size_t>(n), 0);
        long lands = 0, sides = 0, like = 0, alone = 0, small = 0;
        for (int i = 0; i < n; ++i)
        {
            if (!land(i)) continue;
            ++lands;
            const std::string mine = name(i);
            int same = 0;
            for (int k = 0; k < 6; ++k)
            {
                const int j = beside(i, k);
                if (j < 0 || !land(j)) continue;
                ++sides;
                same += name(j) == mine;
            }
            like  += same;
            alone += same == 0;
            if (seen[static_cast<std::size_t>(i)]) continue;
            std::vector<int> open{ i };
            seen[static_cast<std::size_t>(i)] = 1;
            int size = 0;
            while (!open.empty())
            {
                const int q = open.back();
                open.pop_back();
                ++size;
                for (int k = 0; k < 6; ++k)
                {
                    const int j = beside(q, k);
                    if (j < 0 || !land(j) || seen[static_cast<std::size_t>(j)] || name(j) != mine) continue;
                    seen[static_cast<std::size_t>(j)] = 1;
                    open.push_back(j);
                }
            }
            row& o = rows[mine];
            o.tiles += size;
            o.patches.push_back(size);
            if (size <= 6) { o.small += size; small += size; }
        }
        std::printf("ROW seed=%u land=%ld like_sides=%.1f%% alone=%.1f%% in_patches_of_6_or_fewer=%.1f%%\n", seed, lands,
                    100.0 * like / std::max(1L, sides), 100.0 * alone / std::max(1L, lands), 100.0 * small / std::max(1L, lands));
        for (auto& [k, o] : rows)
        {
            std::sort(o.patches.begin(), o.patches.end());
            std::printf("  seed=%u %-15s share=%5.1f%% patches=%4zu largest=%5d small=%5.1f%%\n", seed, k.c_str(),
                        100.0 * o.tiles / lands, o.patches.size(), o.patches.back(), 100.0 * o.small / std::max(1L, o.tiles));
        }
        if (!ppm.empty())
            write_map(ppm + "/ground_" + std::to_string(seed) + ".ppm", at, gw, gh);
        std::fflush(stdout);
    }
    return 0;
}
