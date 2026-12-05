// ---------------------------------------------------------------------------
// tools/verify/road_cache_audit.cpp - the road lay's cache clear, checked against a
// rebuild at every lay.
//
// GATES. place_road no longer drops every logistics cache: it keeps what one crossing
// provably cannot move and clears the reach fields as before
// (invalidate_logistics_caches_after_road, logistics.hpp). This harness drives the
// rival_road_census loop (build_app_start_world, the validation settle, seat the
// player, then run_settle_tick a month at a time, nobody spectating) with a hook armed
// on every road lay. The hook rebuilds every cached flood field (unconfined and leg),
// re-derives every pair path, rebuilds every reach field and the power grid from
// scratch, and counts each that differs from what the cache holds, bit for bit
// (audit_logistics_caches). Any mismatch fails the run.
//
// It also prints the world's state hash at the end, so a run with the hook armed and
// one with --no-audit can be compared: the audit leaves the caches holding the same
// values, so arming it must move nothing.
//
// Usage: build_gen/verify/road_cache_audit.exe [--seeds a,b] [--months N] [--no-audit]
// Build: bash tools/verify/build_lua_harness.sh road_cache_audit
// ---------------------------------------------------------------------------

#include "scripting/lua_state.hpp"
#include "harness_params.hpp"
#include "world/campaign_settle.hpp"

#include "world/components.hpp"
#include "world/economy_system.hpp"
#include "world/finish_campaign_world.hpp"
#include "world/logistics.hpp"
#include "world/market_clearing.hpp"
#include "world/orbital_system.hpp"
#include "world/recipe_registry.hpp"
#include "world/spawn_seat.hpp"
#include "world/survey_system.hpp"
#include "world/world.hpp"

#include <algorithm>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace {

struct audit_tally
{
    long long lays = 0, fields = 0, pairs = 0, reach = 0, power = 0, catchments = 0, mismatches = 0;
    int first_bad_lay = -1;
};
audit_tally g_tally;

void on_lay(world& w)
{
    const logistics_cache_audit_result r = audit_logistics_caches(w);
    ++g_tally.lays;
    g_tally.fields += r.fields;
    g_tally.pairs += r.pairs;
    g_tally.reach += r.reach_fields;
    g_tally.power += r.power_grids;
    g_tally.mismatches += r.mismatches;
    if (r.mismatches > 0)
        std::printf("# lay %lld: unconfined=%d leg=%d pairs=%d reach=%d power=%d (of %d fields, %d pairs)\n",
                    g_tally.lays, r.bad_unconfined, r.bad_leg, r.bad_pairs, r.bad_reach, r.bad_power,
                    r.fields, r.pairs);
    if (!r.first_bad.empty())
        std::printf("#   first: %s\n", r.first_bad.c_str());
    std::fflush(stdout);
    // THE CATCHMENT (market_for_tile's raster): a road lay moves it, and its rebuild now
    // repairs the kept per-centre costs. Asked now on every body with a market (a read of
    // a pure function of the state, so asking early moves nothing), then compared cell for
    // cell with the serial REFERENCE field.
    std::map<entity_id, entity_id> centre_of_body; // body -> lowest market's centre tile
    for (const auto& [mid, m] : w.markets)
    {
        const auto it = centre_of_body.find(m.body);
        if (it == centre_of_body.end() || mid < it->second)
            centre_of_body[m.body] = mid;
    }
    for (const auto& [body, mid] : centre_of_body)
    {
        (void)market_for_tile(w, w.markets.at(mid).centre_tile);
        const auto rit = w.body_route_index.find(body);
        if (rit == w.body_route_index.end() || rit->second.route.empty())
            continue; // one market, nothing folded: no raster
        int gw = 0, gh = 0;
        const std::vector<entity_id> ref = market_catchment_field_reference(w, body, gw, gh);
        ++g_tally.catchments;
        if (ref != rit->second.route)
        {
            ++g_tally.mismatches;
            std::printf("# catchment mismatch at lay %lld on body %u\n", g_tally.lays,
                        static_cast<unsigned>(body));
        }
    }
    if (g_tally.mismatches > 0 && g_tally.first_bad_lay < 0)
        g_tally.first_bad_lay = static_cast<int>(g_tally.lays);
}

int run(std::uint32_t seed, int months, bool audit)
{
    g_tally = audit_tally{};
    lua_state lua;
    world_params wp;
    wp.seed = seed;
    auto start = std::make_unique<app_start_world>();
    build_app_start_world(lua, wp, *start);
    world& w = start->w;
    recipe_registry& reg = start->reg;
    run_app_validation_settle(w, reg);
    const spawn_seat_result seat = seat_player_corporation(w, seed, start->land.search.winner_score);
    if (seat.seated == null_entity)
    {
        std::printf("# seed %u: no seat\n", seed);
        return 1;
    }
    set_logistics_road_lay_hook(audit ? &on_lay : nullptr);
    long long road_events = 0;
    const int first = k_app_validation_ticks;
    for (int m = 1; m <= months; ++m)
    {
        const int day = m * k_econ_tick_days;
        advance_orbits(w, static_cast<double>(k_econ_tick_days));
        advance_surveys(w, k_econ_tick_days);
        w.current_day_tick = day;
        const settle_tick_result r = run_settle_tick(w, reg, first + (m - 1), day, /*spectating=*/false);
        for (const agency_event& ev : r.report.agency_events)
            if (ev.what == agency_event::kind::road_placed) ++road_events;
    }
    set_logistics_road_lay_hook(nullptr);
    const std::uint64_t h = w.state_hash(first + months);
    std::printf("AUDIT seed=%u months=%d audit=%d road_events=%lld lays_audited=%lld fields=%lld pairs=%lld"
                " reach_fields=%lld power_grids=%lld catchments=%lld mismatches=%lld first_bad_lay=%d state_hash=%016" PRIx64 " %s\n",
                seed, months, audit ? 1 : 0, road_events, g_tally.lays, g_tally.fields, g_tally.pairs,
                g_tally.reach, g_tally.power, g_tally.catchments, g_tally.mismatches, g_tally.first_bad_lay, h,
                !audit ? "UNCHECKED" : (g_tally.mismatches == 0 ? "PASS" : "FAIL"));
    std::fflush(stdout);
    return (audit && g_tally.mismatches != 0) ? 1 : 0;
}

} // namespace

int main(int argc, char** argv)
{
    std::vector<std::uint32_t> seeds{0u, 46u};
    int months = 60;
    bool audit = true;
    for (int i = 1; i < argc; ++i)
    {
        const bool more = i + 1 < argc;
        if (!std::strcmp(argv[i], "--months") && more)
            months = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--no-audit"))
            audit = false;
        else if (!std::strcmp(argv[i], "--seeds") && more)
        {
            seeds.clear();
            const std::string s(argv[++i]);
            std::size_t at = 0;
            while (at <= s.size())
            {
                const std::size_t c = std::min(s.find(',', at), s.size());
                seeds.push_back(static_cast<std::uint32_t>(std::strtoul(s.substr(at, c - at).c_str(), nullptr, 10)));
                at = c + 1;
            }
        }
    }
    int bad = 0;
    for (const std::uint32_t s : seeds)
        bad += run(s, months, audit);
    std::printf("%s\n", bad == 0 ? "ALL PASS" : "FAILED");
    return bad;
}
