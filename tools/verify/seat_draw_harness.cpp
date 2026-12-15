// seat_draw_harness — BL-1901 (seats drawn at random), requirement group
// sprint-78-multiplayer-groundwork R5. STARTUP.md § The seat.
//
// The seat is drawn with the weighted, floor-shortlisted draw the seat has always
// used (rank_spawn_candidates + draw_spawn_seat), keyed by a DRAW SEED the session
// rolls at Begin rather than by the world seed, and taken at the point the majors
// are fixed -- finish_campaign_world's before-settle hook. This harness builds one
// world the way the app does up to that point (`build_app_start_world`, the mirror
// of the finish up to the settle) and asserts:
//
//   D1  the same world and the same draw seed draw the same major (the ranking is
//       rebuilt from scratch for the second draw, so this is the ranking's
//       determinism as well as the draw's);
//   D2  across 16 draw seeds on that one world at least two different majors are
//       drawn -- the world seed alone does not fix the seat;
//   D3  every drawn nation is a MAJOR, and is still a major once the settle has run,
//       so the seat the landing takes through `corp_verb::take_seat` is the one the
//       preview showed (a nation the settle unmade would force the landing's
//       fall-back draw, which the app says out loud);
//   D4  take_seat on a drawn major is applied by the seam (the recorded game act);
//   D5  THE AUTOSTART DRAW IS UNCHANGED: after the settle, `seat_player_corporation`
//       keyed by the world seed seats exactly `draw_spawn_seat` over the settled
//       ranking with the world seed -- the identity the app's autostart path relies
//       on to keep every pinned seat where it was.
//
//   node tools/verify/build_harness.js seat_draw_harness   (Lua-linked: use
//   tools/verify/build_lua_harness.bat seat_draw_harness)
//   seat_draw_harness [--seed N] [--draws N]

#include "scripting/lua_state.hpp"
#include "harness_params.hpp"
#include "world/campaign_settle.hpp"
#include "world/corp_command.hpp"
#include "world/spawn_seat.hpp"
#include "world/world.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

namespace {
int g_fail = 0;
void check(bool ok, const char* what)
{
    std::printf("  %s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++g_fail;
}
} // namespace

int main(int argc, char** argv)
{
    std::uint32_t seed  = 0;
    int           draws = 16;
    for (int i = 1; i < argc; ++i)
    {
        if (!std::strcmp(argv[i], "--seed") && i + 1 < argc)
            seed = static_cast<std::uint32_t>(std::strtoul(argv[++i], nullptr, 10));
        else if (!std::strcmp(argv[i], "--draws") && i + 1 < argc)
            draws = std::max(2, std::atoi(argv[++i]));
        else
        {
            std::fprintf(stderr, "usage: seat_draw_harness [--seed N] [--draws N]\n");
            return 2;
        }
    }
    std::printf("seat_draw_harness — BL-1901: world seed %u, %d draw seeds\n", seed, draws);

    lua_state    lua;
    world_params p;
    p.seed     = seed;
    auto start = std::make_unique<app_start_world>();
    try { build_app_start_world(lua, p, *start); }
    catch (const std::exception& e) { std::printf("FATAL build threw: %s\n", e.what()); return 1; }
    world& w = start->w;
    const landscape_score& score = start->land.search.winner_score;

    // --- the draw, at the hook's point (the majors fixed, the settle to come) ---
    const spawn_seat_result ranked = rank_spawn_candidates(w, score);
    std::printf("  ranking: %d majors, %d above the floor%s\n", ranked.major_count,
                ranked.shortlist_size, ranked.floor_unmet ? " (FLOOR UNMET)" : "");
    std::vector<entity_id> drawn;
    std::vector<entity_id> distinct;
    for (int s = 0; s < draws; ++s)
    {
        const entity_id e = draw_spawn_seat(ranked, static_cast<std::uint32_t>(s));
        drawn.push_back(e);
        if (std::find(distinct.begin(), distinct.end(), e) == distinct.end())
            distinct.push_back(e);
        std::printf("    draw seed %2d -> nation %u\n", s, static_cast<unsigned>(e));
    }

    // D1: a second ranking from scratch, the same draws.
    {
        const spawn_seat_result again = rank_spawn_candidates(w, score);
        bool same = true;
        for (int s = 0; s < draws; ++s)
            same = same && draw_spawn_seat(again, static_cast<std::uint32_t>(s)) == drawn[static_cast<std::size_t>(s)];
        check(same, "D1 the same world and draw seed draw the same major (ranking rebuilt)");
    }
    // D2
    {
        char msg[160];
        std::snprintf(msg, sizeof msg, "D2 %d draw seeds draw at least two different majors (%zu distinct)",
                      draws, distinct.size());
        check(distinct.size() >= 2, msg);
    }
    // D3 (before the settle)
    {
        bool majors = true;
        for (const entity_id e : distinct)
            majors = majors && is_major_nation(w, e);
        check(majors, "D3 every drawn nation is a major before the settle");
    }

    // --- the settle, in spectate, as the finish runs it ---
    for (int step = 0; step < k_campaign_settle_ticks; ++step)
        (void)run_settle_tick(w, start->reg, step, 0, /*spectating=*/true);

    {
        bool majors = true;
        for (const entity_id e : distinct)
            majors = majors && is_major_nation(w, e);
        check(majors, "D3 every drawn nation is still a major after the settle");
    }

    // D5 (on a copy, so D4's seam call reads the unseated settled world): the
    // autostart identity.
    {
        world copy = w;
        const spawn_seat_result post  = rank_spawn_candidates(copy, score);
        const entity_id         want  = draw_spawn_seat(post, seed);
        const spawn_seat_result seat  = seat_player_corporation(copy, seed, score);
        char msg[200];
        std::snprintf(msg, sizeof msg,
                      "D5 the autostart draw (world seed, after the settle) seats %u == draw_spawn_seat %u",
                      static_cast<unsigned>(seat.seated), static_cast<unsigned>(want));
        check(seat.seated == want && copy.player_entity == want, msg);
    }

    // D4: the seam takes the drawn major.
    {
        corp_command cmd;
        cmd.tick      = static_cast<int>(w.current_econ_tick);
        cmd.corp      = drawn.front();
        cmd.as_nation = drawn.front();
        cmd.verb      = corp_verb::take_seat;
        const corp_command_result r = apply_corp_command(w, start->reg, cmd);
        check(r == corp_command_result::applied && w.player_entity == drawn.front(),
              "D4 take_seat seats the major draw seed 0 drew");
    }

    std::printf("\n%s (%d failure(s))\n", g_fail == 0 ? "PASS" : "FAIL", g_fail);
    return g_fail == 0 ? 0 : 1;
}
