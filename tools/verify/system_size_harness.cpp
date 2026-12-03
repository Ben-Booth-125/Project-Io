// ---------------------------------------------------------------------------
// System size harness (BL-1822 solar system size; BL-1821 off-world province
// size). Headless; Lua for the works table, so the worlds are the shipped ones.
// ---------------------------------------------------------------------------
// Builds the shipped world (world_params{}, prehistory on, the real works table)
// at one seed in each of the three presets, twice each, and asserts the design
// in PLANETOLOGY.md § The system's size and PROVINCES.md § Off-world provinces:
//
//   Z1  each preset builds byte-identically twice (a whole-system digest:
//       every body's record, every tile, the partition);
//   Z2  the homeworld's digest is identical across the three presets, and so
//       are the reference moon's, the inner rock's and the belt's notable
//       asteroid's -- adding bodies never moves them;
//   Z3  each preset holds the body and landable counts the menu names
//       (system_size_body_count / system_size_landable_count);
//   Z4  every giant is orbit-only: no grid, no tile, no province, no surface
//       node, and it still has its orbital nodes and slots;
//   Z5  every grid other than the homeworld's is smaller than it: an outer
//       rock at most ~half its tiles, a giant's moon at most ~a third, an
//       added asteroid the reference asteroid's size;
//   Z6  order follows S0: the outer rock inside the belt, the giants beyond
//       it, each giant beyond the last; a moon's parent exists;
//   Z7  every body's name is unique and non-empty;
//   Z8  the off-world mean province size is within 25% of the homeworld's
//       (tiles in provinces / provinces, every domain, on both sides);
//   Z9  Standard's added bodies are identical in an Expansive world.
//
// Prints, per preset, the body list, the tiles added and the generation time
// (the [gen budget] total off the fixture). Timings are REPORTED, never asserted.
//
// Build: bash tools/verify/build_lua_harness.sh system_size_harness
// Run from the repo root: build_gen/verify/system_size_harness.exe [seed]

#include "world/components.hpp"
#include "world/era_minus_one.hpp"
#include "world/hard_coded_world.hpp"
#include "world/orbital_graph.hpp"
#include "world/province.hpp"
#include "world/system_composition.hpp"
#include "world/world.hpp"
#include "world/works_roster.hpp"
#include "harness_params.hpp"
#include "scripting/lua_state.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool ok, const std::string& label)
{
    std::printf("%s: %s\n", ok ? "PASS" : "FAIL", label.c_str());
    if (!ok)
        ++failures;
}

struct fnv
{
    uint64_t h = 1469598103934665603ull;
    void bytes(const void* p, std::size_t n)
    {
        const auto* b = static_cast<const unsigned char*>(p);
        for (std::size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 1099511628211ull; }
    }
    template <class T> void pod(const T& v) { bytes(&v, sizeof v); }
    void str(const std::string& s) { pod(s.size()); bytes(s.data(), s.size()); }
};

/// One body's digest: its record (no entity ids beyond its own grid), every
/// tile in raster order, and its partition as (tile position -> province's
/// lowest-tile position), so the digest reads the shape and not the ids.
uint64_t body_digest(const world& w, entity_id body)
{
    fnv f;
    const body_component& b = w.bodies.at(body);
    f.str(b.name);
    f.pod(b.type);
    f.pod(b.orbital_radius_au);
    f.pod(b.orbital_angle_rad);
    f.pod(b.grid_width);
    f.pod(b.grid_height);
    f.pod(b.mass_earths);
    f.pod(b.atmosphere);

    std::vector<std::pair<std::pair<int, int>, entity_id>> tiles;
    for (const auto& [tid, tc] : w.tiles)
        if (tc.body == body)
            tiles.push_back({{tc.grid_y, tc.grid_x}, tid});
    std::sort(tiles.begin(), tiles.end());
    std::map<entity_id, std::pair<int, int>> pos;
    for (const auto& [p, tid] : tiles)
        pos[tid] = p;
    for (const auto& [p, tid] : tiles)
    {
        const tile_component& tc = w.tiles.at(tid);
        f.pod(p);
        f.pod(tc.substrate);
        f.pod(tc.cover);
        f.pod(tc.cover_density);
        f.pod(tc.landform);
        f.pod(tc.resource_deposit);
        f.pod(tc.hazard_level);
        f.pod(tc.habitability);
        f.pod(tc.height);
        f.pod(tc.river_edges);
        f.pod(tc.road_edges);
        const uint32_t pid = w.provinces.province_of(tid);
        const auto pit = pos.find(static_cast<entity_id>(pid));
        f.pod(pit != pos.end() ? pit->second : std::pair<int, int>{-1, -1});
    }
    return f.h;
}

struct built
{
    world w;
    int64_t ms = 0;
};

works_registry g_works;

built build(uint32_t seed, int size)
{
    world_params p{};
    p.seed        = seed;
    p.system_size = size;
    era_minus_one_fixture fx;
    const auto t0 = std::chrono::steady_clock::now();
    built out{ make_hard_coded_world(p, nullptr, {}, nullptr, &g_works, &fx), 0 };
    out.ms = fx.ms_world_total > 0
        ? fx.ms_world_total
        : std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    return out;
}

/// Sorted body ids, so every walk is in creation order.
std::vector<entity_id> body_ids(const world& w)
{
    std::vector<entity_id> ids;
    for (const auto& [id, b] : w.bodies) ids.push_back(id);
    std::sort(ids.begin(), ids.end());
    return ids;
}

uint64_t system_digest(const world& w)
{
    fnv f;
    for (const entity_id id : body_ids(w))
        f.pod(body_digest(w, id));
    return f.h;
}

/// The reference bodies by role: the inner rock, the homeworld, its moon and
/// the first asteroid -- the four the reference system holds, by creation order.
struct roles { entity_id inner = null_entity, home = null_entity, moon = null_entity, asteroid = null_entity; };
roles find_roles(const world& w)
{
    roles r;
    r.home = w.home_body;
    for (const entity_id id : body_ids(w))
    {
        const body_component& b = w.bodies.at(id);
        if (r.inner == null_entity && b.type == body_type::planet && id != w.home_body) r.inner = id;
        if (r.moon == null_entity && b.type == body_type::moon && b.parent == w.home_body) r.moon = id;
        if (r.asteroid == null_entity && b.type == body_type::asteroid) r.asteroid = id;
    }
    return r;
}

struct prov_stats { std::size_t provinces = 0, tiles = 0; };
std::map<entity_id, prov_stats> province_stats(const world& w)
{
    std::map<entity_id, prov_stats> out;
    for (const province& pr : w.provinces.provinces)
    {
        out[pr.body].provinces += 1;
        out[pr.body].tiles     += pr.tiles.size();
    }
    return out;
}

} // namespace

int main(int argc, char** argv)
{
    const uint32_t seed = argc > 1 ? static_cast<uint32_t>(std::strtoul(argv[1], nullptr, 0)) : 0u;

    lua_state lua;
    lua.load("scripts/works.lua");
    g_works.load_from_lua(lua);
    check(g_works.size() > 0, "the works table is loaded (the worlds are the shipped ones)");

    uint64_t ref_digest[4][3] = {}; // [inner, home, moon, asteroid][preset]
    std::vector<uint64_t> added_digest[3]; // the added bodies, creation order, per preset
    std::size_t home_tiles = 0;

    for (int s = 0; s < system_size_count; ++s)
    {
        const system_size sz = system_size_from_int(s);
        const char* nm = system_size_name(sz);
        std::printf("\n=== %s (seed %u) ===\n", nm, seed);
        built a = build(seed, s);
        built b = build(seed, s);
        const world& w = a.w;

        // Z1
        const uint64_t da = system_digest(a.w), db = system_digest(b.w);
        check(da == db, std::string("Z1 ") + nm + ": built twice -> the same system digest");
        std::printf("     digest %016llx, gen %lld ms / %lld ms\n",
                    static_cast<unsigned long long>(da), static_cast<long long>(a.ms),
                    static_cast<long long>(b.ms));

        // Z2 (recorded; compared after the loop)
        const roles r = find_roles(w);
        const entity_id rl[4] = { r.inner, r.home, r.moon, r.asteroid };
        for (int k = 0; k < 4; ++k)
            ref_digest[k][s] = rl[k] != null_entity ? body_digest(w, rl[k]) : 0;
        {
            const std::vector<entity_id> ids = body_ids(w);
            for (std::size_t k = 5; k < ids.size(); ++k) // past the reference system's five
                added_digest[s].push_back(body_digest(w, ids[k]));
        }

        // Z3
        int bodies = 0, landable = 0;
        for (const auto& [id, bc] : w.bodies)
        {
            ++bodies;
            if (bc.grid_width > 0 && bc.grid_height > 0) ++landable;
        }
        check(bodies == system_size_body_count(sz) && landable == system_size_landable_count(sz),
              std::string("Z3 ") + nm + ": " + std::to_string(bodies) + " bodies, "
                  + std::to_string(landable) + " landable == the menu's "
                  + std::to_string(system_size_body_count(sz)) + " / "
                  + std::to_string(system_size_landable_count(sz)));

        // The body list, and the per-body province sizes.
        const std::map<entity_id, prov_stats> ps = province_stats(w);
        std::map<entity_id, std::size_t> tiles_on;
        for (const auto& [tid, tc] : w.tiles) ++tiles_on[tc.body];
        home_tiles = tiles_on[w.home_body];
        std::size_t added_tiles = 0;
        const std::size_t ref_tiles_total = static_cast<std::size_t>(31581 + 15120 + 3780 + 420);
        std::size_t total_tiles = 0;
        for (const auto& [b2, n] : tiles_on) total_tiles += n;
        added_tiles = total_tiles > ref_tiles_total ? total_tiles - ref_tiles_total : 0;
        std::printf("     %-24s %-10s %7s %9s %8s %6s %8s %8s\n", "body", "type", "AU", "grid", "tiles",
                    "provs", "mean", "mass");
        for (const entity_id id : body_ids(w))
        {
            const body_component& bc = w.bodies.at(id);
            const auto pit = ps.find(id);
            const std::size_t np = pit != ps.end() ? pit->second.provinces : 0;
            const std::size_t nt = pit != ps.end() ? pit->second.tiles : 0;
            char grid[32];
            std::snprintf(grid, sizeof grid, "%dx%d", bc.grid_width, bc.grid_height);
            const char* type = bc.type == body_type::star ? "star"
                             : bc.type == body_type::planet ? "planet"
                             : bc.type == body_type::moon ? "moon"
                             : bc.type == body_type::asteroid ? "asteroid"
                             : bc.type == body_type::gas_giant ? "gas giant"
                             : bc.type == body_type::ice_giant ? "ice giant" : "?";
            std::printf("     %-24s %-10s %7.2f %9s %8zu %6zu %8.1f %8.3f%s\n", bc.name.c_str(), type,
                        static_cast<double>(bc.orbital_radius_au), grid, tiles_on[id], np,
                        np > 0 ? static_cast<double>(nt) / static_cast<double>(np) : 0.0,
                        static_cast<double>(bc.mass_earths),
                        bc.parent != null_entity ? "  (moon)" : "");
        }
        std::printf("     total tiles %zu, added over the reference system %zu\n", total_tiles, added_tiles);

        // Z4
        bool giants_ok = true;
        int  giants    = 0;
        for (const auto& [id, bc] : w.bodies)
        {
            if (!body_type_is_giant(bc.type)) continue;
            ++giants;
            const bool no_grid  = bc.grid_width == 0 && bc.grid_height == 0 && tiles_on[id] == 0;
            const bool no_prov  = ps.find(id) == ps.end();
            const bool no_surf  = !orbital_node_valid(w, { id, orbital_node_kind::surface });
            const bool has_low  = orbital_node_valid(w, { id, orbital_node_kind::low_orbit })
                               && orbital_slot_capacity(w, { id, orbital_node_kind::low_orbit }) > 0;
            if (!(no_grid && no_prov && no_surf && has_low)) giants_ok = false;
        }
        check(giants_ok, std::string("Z4 ") + nm + ": " + std::to_string(giants)
                             + " giant(s) orbit-only (no grid, tile, province or surface node; low orbit has slots)");

        // Z5
        bool smaller = true;
        std::string worst;
        for (const auto& [id, bc] : w.bodies)
        {
            if (id == w.home_body || bc.grid_width <= 0) continue;
            const std::size_t n = static_cast<std::size_t>(bc.grid_width) * static_cast<std::size_t>(bc.grid_height);
            bool ok = n < home_tiles;
            const bool giant_moon = bc.type == body_type::moon && bc.parent != null_entity
                                 && w.bodies.count(bc.parent) && body_type_is_giant(w.bodies.at(bc.parent).type);
            if (giant_moon) ok = ok && n * 3 <= home_tiles + home_tiles / 100;      // ~a third
            if (bc.type == body_type::planet) ok = ok && n * 2 <= home_tiles + home_tiles / 50; // ~half
            if (bc.type == body_type::asteroid) ok = ok && n == 420;
            if (!ok) { smaller = false; worst = bc.name; }
        }
        check(smaller, std::string("Z5 ") + nm + ": every other grid smaller than the homeworld's ("
                           + std::to_string(home_tiles) + " tiles; rock <= ~1/2, giant moon <= ~1/3, asteroid 420)"
                           + (worst.empty() ? "" : " -- breach on " + worst));

        // Z6
        bool order_ok = true;
        float last_giant = 0.0f;
        for (const entity_id id : body_ids(w))
        {
            const body_component& bc = w.bodies.at(id);
            if (bc.parent != null_entity && w.bodies.count(bc.parent) == 0) order_ok = false;
            if (body_type_is_giant(bc.type))
            {
                if (!(bc.orbital_radius_au > w.belt.outer_radius_au && bc.orbital_radius_au > last_giant))
                    order_ok = false;
                last_giant = bc.orbital_radius_au;
            }
            if (bc.type == body_type::planet && bc.parent == null_entity && id > w.home_body
                && !(bc.orbital_radius_au < w.belt.inner_radius_au))
                order_ok = false;
        }
        check(order_ok, std::string("Z6 ") + nm + ": rocks inside the belt, giants beyond it in order, moons' parents exist");

        // Z7
        std::set<std::string> names;
        bool names_ok = true;
        for (const auto& [id, bc] : w.bodies)
            if (bc.name.empty() || !names.insert(bc.name).second) names_ok = false;
        check(names_ok, std::string("Z7 ") + nm + ": every body name unique and non-empty");

        // Z8
        std::size_t off_p = 0, off_t = 0;
        for (const auto& [id, st] : ps)
            if (id != w.home_body) { off_p += st.provinces; off_t += st.tiles; }
        const auto hp = ps.find(w.home_body);
        const double home_mean = hp != ps.end() && hp->second.provinces > 0
            ? static_cast<double>(hp->second.tiles) / static_cast<double>(hp->second.provinces) : 0.0;
        const double off_mean  = off_p > 0 ? static_cast<double>(off_t) / static_cast<double>(off_p) : 0.0;
        char buf[200];
        std::snprintf(buf, sizeof buf,
                      "Z8 %s: off-world mean province %.1f tiles (%zu provinces) within 25%% of the homeworld's %.1f",
                      nm, off_mean, off_p, home_mean);
        check(home_mean > 0.0 && off_mean >= home_mean * 0.75 && off_mean <= home_mean * 1.25, buf);
    }

    std::printf("\n");
    const char* role_name[4] = { "inner rock", "homeworld", "home moon", "notable asteroid" };
    for (int k = 0; k < 4; ++k)
    {
        const bool same = ref_digest[k][0] != 0 && ref_digest[k][0] == ref_digest[k][1]
                       && ref_digest[k][1] == ref_digest[k][2];
        char buf[200];
        std::snprintf(buf, sizeof buf, "Z2 the %s's digest is identical in all three presets (%016llx)",
                      role_name[k], static_cast<unsigned long long>(ref_digest[k][0]));
        check(same, buf);
    }

    // Z9 -- the roster is read as a prefix: Standard's added bodies are an
    // Expansive world's first added bodies, name, orbit, tiles and partition.
    {
        bool prefix = added_digest[1].size() <= added_digest[2].size() && !added_digest[1].empty();
        for (std::size_t k = 0; prefix && k < added_digest[1].size(); ++k)
            prefix = added_digest[1][k] == added_digest[2][k];
        check(prefix, "Z9 Standard's " + std::to_string(added_digest[1].size())
                          + " added bodies are identical in the Expansive world (the roster is a prefix)");
    }

    std::printf("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASS" : "FAILED", failures,
                failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
