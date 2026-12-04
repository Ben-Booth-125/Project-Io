// ---------------------------------------------------------------------------
// tools/verify/rival_road_census.cpp - BL-1837 (RIVAL_ROADS_INVESTIGATE).
//
// REPORTS; it does not gate. Why do rival nations lay no roads? Over N live months
// from the seat (the rival_research_order loop: build_app_start_world, the
// validation settle, seat the player, then run_settle_tick a month at a time with
// nobody spectating), per seed and per nation:
//
//   ROADS  road tiles and roaded sides on its own ground at the seat and at the end,
//          and the road_placed agency events it issued (the verb's applied lays).
//   FUNNEL the road block's funnel in corp_ai.cpp (nation_build_tally::road_trace,
//          armed through proc_trace_armed): evaluations, site visits and the stage
//          that dropped each, candidates emitted, and the greedy walk's fate for
//          each (solvency-gated, applied, refused by result).
//   REACH  at the end, the ground a road would OPEN, read by this harness from the
//          placement rules (not by the scorer): own deposit tiles with no road (the
//          scorer's site list drops every one, corp_ai.cpp rank_extraction_sites),
//          how many sit one legal crossing from the nation's road net, and the
//          same for neutral deposit tiles (the claim grant's ground).
//
// The player is seated but never acts in a harness, so its column reads what
// generation laid and nothing else.
//
// Usage: build_gen/verify/rival_road_census.exe [--seeds a,b] [--months N]
// Build: bash tools/verify/build_lua_harness.sh rival_road_census
// ---------------------------------------------------------------------------

#include "scripting/lua_state.hpp"
#include "harness_params.hpp"
#include "world/campaign_settle.hpp"

#include "world/components.hpp"
#include "world/corp_ai.hpp"
#include "world/economy_system.hpp"
#include "world/finish_campaign_world.hpp"
#include "world/logistics.hpp"
#include "world/orbital_system.hpp"
#include "world/placement_rules.hpp"
#include "world/recipe_registry.hpp"
#include "world/spawn_seat.hpp"
#include "world/survey_system.hpp"
#include "world/world.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace {

struct road_count { int tiles = 0; int sides = 0; };

road_count own_roads(const world& w, const nation_component& n)
{
    road_count rc;
    for (const entity_id tid : n.tiles)
    {
        const auto t = w.tiles.find(tid);
        if (t == w.tiles.end() || !tile_has_road(t->second)) continue;
        ++rc.tiles;
        for (int s = 0; s < 6; ++s)
            if (road_tier_on_side(t->second, s) > 0) ++rc.sides;
    }
    return rc;
}

bool has_deposit(const tile_component& tc)
{
    for (const resource_type rt : placement_rules::k_extractable)
        if (tc.resource_deposit[static_cast<std::size_t>(rt)] > 0.0f) return true;
    return false;
}

/// A legal tier-1 crossing from a roaded tile of @p nid's into @p tile (what the road
/// block's else-branch asks), or false.
bool one_crossing_away(const world& w, entity_id tile, entity_id nid)
{
    const auto t = w.tiles.find(tile);
    if (t == w.tiles.end()) return false;
    for (int sd = 0; sd < 6; ++sd)
    {
        if (!road_side_is_crossable(sd, t->second.grid_y)) continue;
        const entity_id nb = road_edge_neighbour(w, tile, sd);
        const auto nit = w.tiles.find(nb);
        if (nit == w.tiles.end() || !tile_has_road(nit->second)) continue;
        const int back = road_side_between(w, nb, tile);
        if (back < 0) continue;
        if (placement_rules::can_place_road(w, nb, back, 1, nid)) return true;
    }
    return false;
}

struct reach_row { int own_unroaded_dep = 0, own_one_step = 0, neutral_land_adjacent = 0, neutral_dep_adjacent = 0, neutral_dep_one_step = 0; };

reach_row reach_census(const world& w, entity_id nid, const nation_component& n)
{
    reach_row r;
    for (const entity_id tid : n.tiles)
    {
        const auto t = w.tiles.find(tid);
        if (t == w.tiles.end() || tile_has_road(t->second) || placement_rules::is_water_tile(t->second.substrate)) continue;
        if (!has_deposit(t->second)) continue;
        ++r.own_unroaded_dep;
        if (one_crossing_away(w, tid, nid)) ++r.own_one_step;
    }
    // Neutral deposit tiles next to this nation's ground.
    std::map<entity_id, bool> seen;
    for (const entity_id tid : n.tiles)
        for (int sd = 0; sd < 6; ++sd)
        {
            const entity_id nb = road_edge_neighbour(w, tid, sd);
            if (nb == null_entity || seen.count(nb)) continue;
            seen[nb] = true;
            const auto nt = w.tiles.find(nb);
            if (nt == w.tiles.end() || placement_rules::is_water_tile(nt->second.substrate)) continue;
            if (w.tile_controller(nb) != null_entity) continue;
            ++r.neutral_land_adjacent;
            if (!has_deposit(nt->second)) continue;
            ++r.neutral_dep_adjacent;
            if (one_crossing_away(w, nb, nid)) ++r.neutral_dep_one_step;
        }
    return r;
}

const char* result_name(int r)
{
    switch (static_cast<corp_command_result>(r))
    {
        case corp_command_result::rejected_invalid:   return "invalid";
        case corp_command_result::rejected_placement: return "placement";
        case corp_command_result::rejected_funds:     return "funds";
        case corp_command_result::rejected_state:     return "state";
        case corp_command_result::rejected_tech_locked: return "tech";
        default: return "other";
    }
}

int run(std::uint32_t seed, int months)
{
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

    std::vector<entity_id> ids;
    for (const auto& kv : w.nations) ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());
    std::map<entity_id, road_count> at_seat;
    for (const entity_id nid : ids) at_seat[nid] = own_roads(w, w.nations.at(nid));
    int neutral_road_tiles0 = 0;
    for (const auto& [tid, tc] : w.tiles)
        if (tile_has_road(tc) && w.tile_controller(tid) == null_entity) ++neutral_road_tiles0;

    nation_build_tally_log().clear();
    proc_trace_armed() = true;
    std::map<entity_id, int> lays;
    std::map<entity_id, int> evaluated;
    const int first = k_app_validation_ticks;
    for (int m = 1; m <= months; ++m)
    {
        const int day = m * k_econ_tick_days;
        advance_orbits(w, static_cast<double>(k_econ_tick_days));
        advance_surveys(w, k_econ_tick_days);
        w.current_day_tick = day;
        const settle_tick_result r = run_settle_tick(w, reg, first + (m - 1), day, /*spectating=*/false);
        for (const agency_event& ev : r.report.agency_events)
            if (ev.what == agency_event::kind::road_placed) ++lays[ev.corp];
        for (const entity_id c : r.report.corps_evaluated) ++evaluated[c];
    }
    proc_trace_armed() = false;

    int neutral_road_tiles1 = 0;
    for (const auto& [tid, tc] : w.tiles)
        if (tile_has_road(tc) && w.tile_controller(tid) == null_entity) ++neutral_road_tiles1;
    std::printf("# seed %u: %d months, player nation %u, neutral road tiles %d -> %d\n", seed, months,
                static_cast<unsigned>(seat.seated), neutral_road_tiles0, neutral_road_tiles1);

    for (const entity_id nid : ids)
    {
        const nation_component& n = w.nations.at(nid);
        if (n.tiles.empty()) continue;
        const road_count a = at_seat[nid], b = own_roads(w, n);
        const auto lt = lays.find(nid);
        const auto ev = evaluated.find(nid);
        std::printf("ROADS seed=%u nation=%u player=%d major=%d evals=%d tiles=%zu road_tiles=%d->%d road_sides=%d->%d lays=%d\n",
                    seed, static_cast<unsigned>(nid), nid == seat.seated ? 1 : 0, n.is_major ? 1 : 0,
                    ev == evaluated.end() ? 0 : ev->second, n.tiles.size(), a.tiles, b.tiles, a.sides, b.sides,
                    lt == lays.end() ? 0 : lt->second);
        const auto bt = nation_build_tally_log().find(nid);
        if (bt != nation_build_tally_log().end())
        {
            const auto& rt = bt->second.road;
            std::string refused;
            for (const auto& [k, v] : rt.refused_by)
                refused += std::string(result_name(k)) + ":" + std::to_string(v) + " ";
            std::printf("FUNNEL seed=%u nation=%u evals=%d sites=%d unplaceable=%d reachable=%d no_field=%d net=%d"
                        " no_from=%d door=%d kept=%d cands=%d gated=%d applied=%d refused=%d [%s] mean_score=%.4f"
                        " mean_spend=%.1f | builds: cands=%d applied=%d floor=%d room=%d refused=%d\n",
                        seed, static_cast<unsigned>(nid), rt.evals, rt.sites, rt.unplaceable, rt.reachable,
                        rt.no_field, rt.net, rt.no_from, rt.door, rt.kept, rt.cands, rt.gated, rt.applied,
                        rt.refused, refused.c_str(), rt.cands ? rt.score / rt.cands : 0.0,
                        rt.cands ? rt.spend / rt.cands : 0.0, bt->second.cands, bt->second.applied,
                        bt->second.floor_gated, bt->second.room_gated, bt->second.refused);
        }
        const reach_row rr = reach_census(w, nid, n);
        std::printf("REACH seed=%u nation=%u own_unroaded_deposit_tiles=%d own_one_crossing=%d neutral_deposit_one_crossing=%d\n",
                    seed, static_cast<unsigned>(nid), rr.own_unroaded_dep, rr.own_one_step, rr.neutral_land_adjacent, rr.neutral_dep_adjacent, rr.neutral_dep_one_step);
    }
    std::fflush(stdout);
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    std::vector<std::uint32_t> seeds{0u, 46u, 7u, 3u, 29u, 92u};
    int months = 60;
    for (int i = 1; i < argc; ++i)
    {
        const bool more = i + 1 < argc;
        if (!std::strcmp(argv[i], "--months") && more)
            months = std::atoi(argv[++i]);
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
        bad += run(s, months);
    return bad;
}
