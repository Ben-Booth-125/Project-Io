// Headless harness for the Survey system (BL-067) — no SDL / Lua / ImGui.
// Builds a tiny world by hand and asserts: deterministic raster region partition
// + reveal (R3) and home starts surveyed (R4). The dispatched probe's rows - its
// cost and schedule (R2), concurrent probes (R5), dispatch guards and the debit
// (R6) - retired with the probe (BL-1639 (retire survey probe)); mapping and
// prospecting are prospecting_harness's. Kept outside src/ so the CMake glob
// does not pull it in.
//
// Build (from repo root):
//   g++ -std=c++20 -I src tools/verify/survey_harness.cpp \
//       src/world/world.cpp src/world/survey_system.cpp -o survey_harness
//   ./survey_harness

#include "world/components.hpp"
#include "world/survey_system.hpp"
#include "world/world.hpp"

#include <cmath>
#include <cstdio>

static int g_failures = 0;

static void check(bool cond, const char* what, double got = 0.0, double want = 0.0)
{
    if (cond) std::printf("  PASS  %s\n", what);
    else { std::printf("  FAIL  %s   (got %.3f, want %.3f)\n", what, got, want); ++g_failures; }
}

static entity_id add_body(world& w, float radius_au, int gw, int gh, entity_id parent = null_entity)
{
    const entity_id id = w.create_entity();
    body_component b{};
    b.type = body_type::planet;
    b.parent = parent;
    b.orbital_radius_au = radius_au;
    b.grid_width = gw;
    b.grid_height = gh;
    w.bodies[id] = b;
    return id;
}

int main()
{
    std::printf("Survey system harness (BL-067)\n");

    world w;
    const entity_id home = add_body(w, 1.0f, 40, 40);
    const entity_id near_small = add_body(w, 1.2f,  8,  8);   // D=0.2, 64 tiles, 1 region
    const entity_id far_large  = add_body(w, 5.0f, 80, 80);   // D=4.0, 6400 tiles, 100 regions
    w.home_body = home;

    init_survey_states(w);

    // --- R4: home starts surveyed; others hidden ---
    std::printf("\nR4 — home surveyed, others hidden\n");
    check(w.bodies[home].survey.phase == survey_phase::surveyed, "home phase == surveyed");
    check(survey_tile_visible(w.bodies[home].survey, 40, 40, 0, 0),   "home tile (0,0) visible");
    check(survey_tile_visible(w.bodies[home].survey, 40, 40, 39, 39), "home tile (39,39) visible");
    check(w.bodies[near_small].survey.phase == survey_phase::hidden, "near body hidden");
    check(!survey_tile_visible(w.bodies[near_small].survey, 8, 8, 0, 0), "hidden body tile masked");
    check(w.bodies[far_large].survey.phase == survey_phase::hidden, "far body hidden");

    // --- R3: deterministic raster partition ---
    std::printf("\nR3 — deterministic raster region partition\n");
    check(survey_region_count(80, 80) == 100, "region_count(80,80) == 100", survey_region_count(80,80), 100);
    check(survey_region_count(8, 8)   == 1,   "region_count(8,8) == 1",     survey_region_count(8,8), 1);
    check(survey_region_count(20, 20) == 9,   "region_count(20,20) == 9 (3x3)", survey_region_count(20,20), 9);
    check(survey_region_of(80, 80, 0, 0)   == 0,  "region_of(0,0) == 0");
    check(survey_region_of(80, 80, 8, 0)   == 1,  "region_of(8,0) == 1 (next col)");
    check(survey_region_of(80, 80, 0, 8)   == 10, "region_of(0,8) == 10 (next row, 10 cols)");
    check(survey_region_of(80, 80, 79, 79) == 99, "region_of(79,79) == 99 (last)");
    // pure: identical results on a second call
    check(survey_region_of(80, 80, 33, 41) == survey_region_of(80, 80, 33, 41), "region_of is pure/deterministic");
    // tile visibility tracks regions_done: regions 0..4 visible at regions_done=5
    survey_state ss; ss.phase = survey_phase::scanning; ss.regions_total = 100; ss.regions_done = 5;
    check( survey_tile_visible(ss, 80, 80, 0, 0),   "region 0 visible at regions_done=5");
    check(!survey_tile_visible(ss, 80, 80, 8, 24),  "region 31 (tile 8,24) masked at regions_done=5");
    check(!survey_tile_visible(ss, 80, 80, 40, 0),  "region 5 masked at regions_done=5 (boundary)");
    check( survey_tile_visible(ss, 80, 80, 32, 0),  "region 4 visible at regions_done=5 (boundary)");

    std::printf("\n%s — %d failure(s)\n", g_failures ? "FAILED" : "PASSED", g_failures);
    return g_failures ? 1 : 0;
}
