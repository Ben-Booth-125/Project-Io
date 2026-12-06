// ---------------------------------------------------------------------------
// tools/verify/province_centre_census.cpp - BL-1745 (labour per province), MEASURE FIRST.
//
// Ben, 2026-12-06: "a province with buildings but no centre has no labour" - and before the
// pool's grain moves to the province, measure how many generated buildings stand in a
// province holding no population centre, across the library seeds. If the count is large,
// Ben may prefer founding centres at generation instead.
//
// Builds the app's opening world (build_app_start_world: generation, the fold, the seat;
// no settle tick) and reads, per seed: every building (the centre works excluded, as the
// province ceiling excludes them), split producers / infrastructure, and how many stand in
// a province with no population centre on any of its tiles - those would get no labour.
// Majors and minors apart; the provinces themselves counted too. Reported, never gated:
// exits 0 always.
//
// Usage: build_gen/verify/province_centre_census.exe [--seeds a,b,...]   (default: seed 0)
// Build: bash tools/verify/build_lua_harness.sh province_centre_census
// ---------------------------------------------------------------------------
#include "harness_params.hpp"
#include "scripting/lua_state.hpp"
#include "world/components.hpp"
#include "world/province.hpp"
#include "world/world.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

struct tally
{
    long long buildings = 0, producers = 0, infra = 0;
    long long dark_buildings = 0, dark_producers = 0, dark_infra = 0;
    long long dark_major = 0, dark_minor = 0, dark_unowned = 0;
    long long provinces_with_buildings = 0, centreless_with_buildings = 0;
};

tally run_seed(lua_state& lua, std::uint32_t seed)
{
    world_params params = arc_params(world_arc::shipped);
    params.seed = seed;
    app_start_world out;
    build_app_start_world(lua, params, out);
    const world& w = out.w;

    std::set<std::uint32_t> with_centre;
    for (const auto& [cid, tile] : w.population_centre_tile)
        if (const auto pit = w.population_centres.find(cid);
            pit != w.population_centres.end() && pit->second.population > 0)
            if (const std::uint32_t pid = w.provinces.province_of(tile); pid != 0)
                with_centre.insert(pid);

    tally t;
    std::map<std::uint32_t, int> built_in;
    std::map<std::uint32_t, int> dark_in;
    for (const auto& [bid, bc] : w.buildings)
    {
        (void)bid;
        if (bc.type == building_type::centre_works)
            continue;
        const std::uint32_t pid = w.provinces.province_of(bc.tile);
        const bool producer = !is_infrastructure(bc.type);
        ++t.buildings;
        (producer ? t.producers : t.infra) += 1;
        ++built_in[pid];
        if (pid != 0 && with_centre.count(pid) != 0)
            continue;
        ++t.dark_buildings;
        (producer ? t.dark_producers : t.dark_infra) += 1;
        ++dark_in[pid];
        const auto nit = w.tile_to_nation.find(bc.tile);
        if (nit == w.tile_to_nation.end())
            ++t.dark_unowned;
        else if (const auto nc = w.nations.find(nit->second); nc != w.nations.end() && nc->second.is_major)
            ++t.dark_major;
        else
            ++t.dark_minor;
    }
    t.provinces_with_buildings  = static_cast<long long>(built_in.size());
    t.centreless_with_buildings = static_cast<long long>(dark_in.size());
    std::printf("CENSUS seed %u: %lld buildings (%lld producers, %lld infrastructure) in %lld provinces; "
                "%lld in %lld centreless province(s) (%.1f%%): %lld producers, %lld infrastructure; "
                "on majors' ground %lld, minors' %lld, unowned %lld; provinces holding a centre %zu\n",
                static_cast<unsigned>(seed), t.buildings, t.producers, t.infra, t.provinces_with_buildings,
                t.dark_buildings, t.centreless_with_buildings,
                t.buildings > 0 ? 100.0 * static_cast<double>(t.dark_buildings) / static_cast<double>(t.buildings) : 0.0,
                t.dark_producers, t.dark_infra, t.dark_major, t.dark_minor, t.dark_unowned, with_centre.size());
    std::fflush(stdout);
    return t;
}

} // namespace

int main(int argc, char** argv)
{
    std::vector<std::uint32_t> seeds;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--seeds") == 0 && i + 1 < argc)
        {
            const std::string list = argv[++i];
            std::size_t p = 0;
            while (p < list.size())
            {
                const std::size_t q = list.find(',', p);
                seeds.push_back(static_cast<std::uint32_t>(std::strtoul(list.substr(p, q - p).c_str(), nullptr, 10)));
                if (q == std::string::npos) break;
                p = q + 1;
            }
        }
    }
    if (seeds.empty())
        seeds.push_back(0);
    lua_state lua;
    tally all;
    for (const std::uint32_t s : seeds)
    {
        const tally t = run_seed(lua, s);
        all.buildings += t.buildings;
        all.dark_buildings += t.dark_buildings;
        all.dark_producers += t.dark_producers;
        all.dark_infra += t.dark_infra;
        all.dark_major += t.dark_major;
        all.dark_minor += t.dark_minor;
    }
    std::printf("POOLED %zu seed(s): %lld of %lld buildings (%.1f%%) stand in a centreless province "
                "(%lld producers, %lld infrastructure; majors %lld, minors %lld)\n",
                seeds.size(), all.dark_buildings, all.buildings,
                all.buildings > 0 ? 100.0 * static_cast<double>(all.dark_buildings) / static_cast<double>(all.buildings) : 0.0,
                all.dark_producers, all.dark_infra, all.dark_major, all.dark_minor);
    return 0;
}
