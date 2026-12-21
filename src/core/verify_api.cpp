/// @file verify_api.cpp
/// The `verify` Lua API — app::run_verify and its script-facing bindings.
/// Extracted verbatim from app.cpp (BL-361); behaviour and registered function
/// names are unchanged (scripts/verify/*.lua call them by name).

#include <cfloat>
#include <cstdio>
#include <cstdlib> // std::getenv: IO_PLAY_LOG
#include <functional> // BL-1084: the staged-run hooks' wait
#include <iterator>
#include <chrono>
#include <thread>
#include "app.hpp"
#include "core/viewer.hpp" // BL-1899: the viewing nation (app-side)
#include "core/save_game.hpp" // BL-1901: the seat_draw_* kinds verify.seat_draw names
#include "world/army_groups.hpp" // BL-1737: verify.army_groups
#include "core/ground_slice_3d.hpp" // set_unbudgeted: whole 3D ground per capture
#include "world/nation_tech.hpp"
#include "world/economy_system.hpp" // BL-1453: advance_quarter_to for day_step
#include "core/session_history.hpp" // BL-1453: day_step posts battle dispatches
#include "ui/battle_viewer.hpp" // BL-1750: battle_viewer_note_dispatches, the viewer read
#include "ui/player_side.hpp"   // BL-1750: is_player_side, the viewer read

#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>
#include <SDL3/SDL.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <psapi.h> // BL-1084: K32GetProcessMemoryInfo, the autostart-adopt walk's memory line
#endif

#include "ui/pinned_panel.hpp"   // BL-1737: is_pinned - verify.army_groups
#include "ui/canvas_command.hpp"
#include "ui/generation_preview.hpp" // BL-1834: system_preview_last - verify.wizard_system
#include "ui/construction_panel.hpp"
#include "ui/construction_sites.hpp" // the site finder (Ben, 2026-10-25): construction_sites.lua
#include "ui/selection_panel.hpp"
#include "ui/space_lenses.hpp"   // BL-1808: verify.space_lens caption
#include "ui/rocket_panel.hpp"   // BL-1925: the rocket surfaces' reads
#include "world/rocket_flights.hpp"
#include "world/space_command.hpp"
#include "ui/prospect_view.hpp"  // BL-1610: verify.prospect_mask, the two-step survey mask as drawn
#include "world/offworld_base.hpp"   // BL-1610: the base fixture's dials
#include "world/space_tech_keys.hpp" // BL-1610: space_keys::base_founding
#include "ui/stat_grid.hpp"      // BL-1454: verify.stat_grids, the grids on screen
#include "ui/hover_card.hpp"     // freezable_tooltip_frozen: a Raise row's card frozen
#include "ui/alerts.hpp"        // BL-1515: verify.alerts
#include "ui/header_panel.hpp"   // BL-1472: verify.header_recruits, the header's readouts
#include "ui/corporation_dashboard.hpp"
// BL-1406: ui/corporation_panel.hpp retired with the corporation stance table.
#include "ui/detail_level.hpp"
#include "ui/foldout_column.hpp"
#include "ui/nav_pane.hpp"
#include "world/air_combat.hpp"    // BL-1450: wings, the air roster — the air readouts and stage_wing
#include "world/sea_combat.hpp"    // BL-1534: ships, the sea roster - the sea readouts and stage_ship
#include "ui/ship_card.hpp"       // BL-1534: ship_status_text
#include "core/session_history.hpp" // BL-1534: stage_interception
#include "world/unit_designs.hpp"  // BL-1450: air_design_of
#include "world/unit_roster.hpp"   // unit_roster_table — military_ledger() names its rows
#include "world/recruits.hpp"      // BL-1463: recruit_pools() / grant_recruits()
#include "world/fronts.hpp"       // war_fixture: derive_fronts, tile_hex_steps (twelfth grant)
#include "core/agent_protocol.hpp" // war_fixture: result_name
#include "world/unit_designs.hpp"  // set_kit_research_waived_for_harness — waive_kit_research()
#include "ui/fonts.hpp"
#include "ui/ui_scale.hpp"
#include "ui/frame_stats.hpp"
#include "ui/market_ledger.hpp"
#include "ui/nation_history.hpp" // BL-1295: the seat card's history read
#include "ui/tile_inspector.hpp"  // history_view_ages (the seat card's history link)
#include "ui/presentation.hpp"
#include "ui/selection.hpp"
#include "ui/tech_tree_panel.hpp" // BL-1276: research_player_nation, the queue readout
#include "ui/text_fit.hpp"
#include "world/era_timelapse.hpp" // BL-829: round 4's replay, for the history_* readouts
#include "ui/view_nav.hpp"
#include "world/construction.hpp"
#include "world/corporation_generation.hpp"
#include "world/logistics.hpp"
#include "world/hex_neighbors.hpp"    // the Logistics lens's chain fixture: a coast is six-sided
#include "world/logistic_points.hpp"  // lp_sea_walk: the chain fixture's far port
#include "world/state_industry.hpp" // BL-1255: state_uncommitted_treasury (rail_state)
#include "ui/rail_tool.hpp"          // BL-1255: rail_player_nation
#include "world/orbital_graph.hpp"   // BL-1590: orbital_slot_capacity - the near-space fixture
#include "ui/circum_units.hpp"      // BL-1609: space_hull_label, the fleet reads
#include "ui/space_design_canvas.hpp" // BL-1799: space_designer_open_hull, the canvas read
#include "world/space_units.hpp"     // BL-1609: the space fleet fixture
#include "world/market_clearing.hpp" // BL-1241: stage_one mirrors place_building's market emergence
#include "world/trade.hpp"           // BL-1516: market_trade_points, corp_trade_markets - the gate check
#include "world/placement_rules.hpp"
#include "world/road_generation.hpp" // BL-1347: lay_site_roads, after this path's own stamper
#include "world/river_generation.hpp" // BL-1375: hex_side_for_offset - the link-bit audit's own mapping
#include "ui/ground_bake.hpp"        // BL-1375: prepare_source, the bake the audit reads
#include "ui/route_paint.hpp"       // BL-1394: k_route_rail, the one tile-field rung
#include "ui/station_model.hpp"     // BL-1810: the station model the locator draws
#include "ui/space_camera.hpp"      // BL-1823: centre_space rebuilds the rung camera
#include "ui/ship_model.hpp"        // BL-1825: the ship model the locator draws
#include "world/stance.hpp"
#include "world/survey_system.hpp"
#include "world/stockpile_budget.hpp" // BL-1042: the budget this search-less path states
#include "world/resource_names.hpp" // resource_from_name(name, ok): the air-gate / sea-lane fixtures
#include "world/supply_system.hpp"  // price_convoy_leg: the sea-lane fixture prices as the dispatch does
#include "world/digitisation_tree_data.hpp" // space_ledger_fixture: hold every Digitisation node
#include "world/early_space_tree_data.hpp" // BL-1613: tech_tree_node / tech_tree_queue name Early Space ids
#include "world/space_tech_keys.hpp"        // space_ledger_fixture: keep far-space keys closed
#include "world/shq.hpp"                   // grant_stock: military goods go onto the capital SHQ (BL-1868)
#include "world/stations.hpp"               // space_ledger(): the designer's slot kinds

#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
#include <map>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// Verify captures render at a FIXED small size, independent of the interactive
// window default above, so goldens stay renderer-/machine-independent and match the
// documented 1280x720 standard even as the interactive default grows. Growing
// window_w/window_h must NOT silently move the golden resolution — that desynced the
// whole golden set in 6a04ec9 (captures 1720x1080 vs goldens 1280x720). run_verify
// forces the window to this size before capturing. See DEVELOPMENT_PRACTICES
// § Display environment.
static constexpr int verify_w = 1280;
static constexpr int verify_h = 720;

namespace {

/// Map a lens name (as used in the verify scripts) to its overlay_mode. Unknown
/// names fall back to overlay_mode::none.
overlay_mode overlay_from_name(const std::string& s)
{
    if (s == "supply")      return overlay_mode::supply;
    if (s == "market")      return overlay_mode::market;
    // "country" / "faction" ARE GONE (Ben, 2026-08-28), not aliased.
    //
    // They mapped to overlay_mode::none from BL-601 until now, on the reasoning
    // that a script naming the retired lens still captured the borders where they
    // had moved to. Measured on 2026-08-28, that was true of the PICTURE and false
    // of the CHECK: country_lens.lua went on asserting "the lens is named Country,
    // strip glyph = shield, territory tint identical to the prior Faction lens" —
    // three claims about a lens that no longer exists — and its two captures were
    // the plain canvas under a lens name (NR-690). Six more scripts swept
    // "country" as one leg and so captured the default view twice under two names.
    // An alias that silently answers a question nobody can ask any more is worse
    // than an error, so the name now takes the unknown-name fallback like any
    // other typo, and the scripts that used it are retired or re-pointed.
    // "corporation" / "company" ARE GONE (BL-1406, Ben 2026-10-23), by the same
    // rule: both lenses retired with the firms, so the names take the fallback.
    if (s == "resource")    return overlay_mode::resource;
    if (s == "population")  return overlay_mode::population;
    // "opportunity" and "production" were names here until BL-604 retired both
    // lenses. They now take the unknown-name fallback below, so a stale script
    // captures the plain canvas rather than failing to build.
    if (s == "scarcity")    return overlay_mode::scarcity;
    // "industry" is GONE (BL-1488, Ben 2026-11-04) by the same rule: the lens
    // retired, so the name takes the unknown-name fallback.
    // "reach" and "supply_routes" are GONE (BL-1831, Ben 2026-12-03, NR-1300) by
    // the same rule: both lenses retired, so the names take the fallback.
    if (s == "continent")   return overlay_mode::continent;
    // The lens is named Logistics (Ben, 2026-10-24); "throughput" stays an alias so an
    // older script still arms it. The enum keeps its old identifier.
    if (s == "logistics")   return overlay_mode::throughput;
    if (s == "throughput")  return overlay_mode::throughput;
    if (s == "trade_flow")  return overlay_mode::trade_flow;
    // BL-1323: a new name, not the retired "country" (see above).
    if (s == "nations")     return overlay_mode::nations;
    if (s == "survey")      return overlay_mode::survey; // BL-1808: the space rungs' Survey lens
    return overlay_mode::none;
}

/// The inverse of `overlay_from_name` — the SCRIPT's name for a lens, not the
/// display name. `overlay_mode_short_name` returns "Logistics" for the lens a
/// script arms as "logistics" or "throughput", and "Supply" for "supply", so a
/// check comparing against those display names would be comparing two different
/// vocabularies and would never match.
const char* overlay_script_name(overlay_mode m)
{
    switch (m)
    {
        case overlay_mode::supply:        return "supply";
        case overlay_mode::market:        return "market";
        case overlay_mode::resource:      return "resource";
        case overlay_mode::population:    return "population";
        case overlay_mode::scarcity:      return "scarcity";
        case overlay_mode::continent:     return "continent";
        case overlay_mode::throughput:    return "logistics";
        case overlay_mode::trade_flow:    return "trade_flow";
        case overlay_mode::nations:       return "nations";
        case overlay_mode::survey:        return "survey";
        default:                          return "none";
    }
}

/// Every `resource_type` as its enum slug, INDEXED BY THE ENUM VALUE — so this is a
/// positional transcription, not a lookup table that can quietly disagree. The
/// static_assert below is the tripwire: adding a resource to `resource_type` fails
/// this translation unit until the slug is appended here.
///
/// This table went stale once already (20 of 38 values, 2026-08-18), and the failure
/// was silent because `resource_from_name` fell back to `iron_ore`: a verify script
/// naming `ordnance` seeded an IRON ORE convoy and still passed. That is worse than
/// an error, because the check certifies the wrong good. Hence both the assert and
/// the warning on the fallback path.
constexpr const char* k_resource_slugs[] = {
    "iron_ore",                // 0
    "coal",                    // 1
    "petroleum",               // 2
    "silica",                  // 3
    "copper_ore",              // 4
    "rare_earth_ore",          // 5
    "agricultural_produce",    // 6
    "water",                   // 7
    "iron_nickel_ore",         // 8
    "platinum_group_metals",   // 9
    "regolith",                // 10
    "stone",                   // 11
    "timber",                  // 12
    "sand",                    // 13
    "clay",                    // 14
    "peat",                    // 15
    "tobacco",                 // 16
    "spices",                  // 17
    "coffee",                  // 18
    "furs",                    // 19
    "steel",                   // 20
    "refined_fuel",            // 21
    "food_rations",            // 22
    "charcoal",                // 23
    "iron_blooms",             // 24
    "trade_goods_misc",        // 25
    "propellant",              // 26
    "silicon",                 // 27
    "refined_copper",          // 28
    "ree_alloy",               // 29
    "machinery",               // 30
    "alloys",                  // 31
    "computers",             // 32
    "spacecraft_components",   // 33
    "clean_water",             // 34
    "consumer_goods",          // 35
    "medical_supplies",        // 36
    "ordnance",                // 37
    "ceramics",                // 38
    "dressed_stone",           // 39
    "planks",                  // 40
    "tools",                   // 41
    "hides",                   // 42
    "fibre",                   // 43
    "leather",                 // 44
    "cloth",                   // 45
    "rigging",                 // 46
    "power",                   // 47
    "construction_capacity",   // 48
    "small_arms",              // 49
    "armoured_vehicles",       // 50
    "artillery_pieces",        // 51
    "guided_weapons",          // 52
    "drones",                  // 53
    "airframes",               // 54 (BL-1436)
    "ship_hulls",              // 55 (BL-1527)
    "batteries",               // 56 (BL-1891)
    "solar_panels",            // 57 (BL-1891)
    "intelligence",            // 58 (BL-1892)
    "orbital_crystals",        // 59 (BL-1893)
    "superconductors",         // 60 (BL-1893)
    "helium_3",                // 61 (BL-1893)
    "nanomaterials",           // 62 (BL-1893)
    "quantum_processors",      // 63 (BL-1893)
    "fusion_cells",            // 64 (BL-1893)
    "antimatter",              // 65 (BL-1894)
    "rockets",                 // 66 (BL-1920)
    "engines",                 // 67 (BL-1867)
    "automobiles",             // 68 (BL-1867)
};
static_assert(std::size(k_resource_slugs) == static_cast<std::size_t>(resource_type::count),
              "resource_type grew - append its slug to k_resource_slugs (and keep the order)");

/// Map a resource enum-slug to its `resource_type`, for the verify lens hooks. The
/// full roster, so a check can name any good. An unknown name still falls back to
/// iron_ore (a script naming a good that does not exist should not abort a capture
/// run) but SAYS SO, because a silent fallback reads as a passing check.
resource_type resource_from_name(const std::string& s)
{
    for (std::size_t i = 0; i < std::size(k_resource_slugs); ++i)
        if (s == k_resource_slugs[i])
            return static_cast<resource_type>(i);

    SDL_Log("verify: unknown resource '%s' - falling back to iron_ore", s.c_str());
    return resource_type::iron_ore;
}

/// Find a body by ROLE, or failing that by case-insensitive name. Returns
/// null_entity when no match is found.
///
/// The roles are the stable handle (BL-257): body names are generated per seed,
/// so a verify script naming a body by its display string would break the moment
/// the seed changed. Every script should use a role; the name path remains for
/// interactive/ad-hoc use.
///
///   home     - the homeworld
///   star     - the central star
///   moon     - the lowest-id moon of the homeworld
///   asteroid - the lowest-id asteroid
///   inner    - the innermost planet that is not the homeworld
entity_id find_body(const world& w, const std::string& name)
{
    if (name == "home")
        return w.home_body;
    if (name == "star")
        return w.star_body;
    if (name == "moon" || name == "asteroid" || name == "inner")
    {
        entity_id best = null_entity;
        float     best_orbit = 0.0f;
        for (const auto& [id, body] : w.bodies)
        {
            const bool match =
                  (name == "moon")     ? (body.type == body_type::moon && body.parent == w.home_body)
                : (name == "asteroid") ? (body.type == body_type::asteroid)
                                       : (body.type == body_type::planet && id != w.home_body);
            if (!match) continue;
            // Lowest id wins for moon/asteroid (creation order is deterministic);
            // "inner" wants the smallest orbit, which is the meaningful ordering.
            if (best == null_entity
                || (name == "inner" ? body.orbital_radius_au < best_orbit : id < best))
            {
                best = id;
                best_orbit = body.orbital_radius_au;
            }
        }
        return best;
    }
    auto lower = [](std::string v) {
        for (char& c : v) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return v;
    };
    const std::string target = lower(name);
    for (const auto& [id, body] : w.bodies)
        if (lower(body.name) == target)
            return id;
    return null_entity;
}

/// Map a mouse-button name (as used in the verify scripts) to its ImGui button.
/// Unknown names fall back to the left button — the overwhelmingly common case,
/// and a typo that silently did nothing would be worse than one that clicks.
int mouse_button_from_name(const std::string& s)
{
    if (s == "right")  return ImGuiMouseButton_Right;
    if (s == "middle") return ImGuiMouseButton_Middle;
    return ImGuiMouseButton_Left;
}

} // namespace

int app::run_autostart()
{
    // Headless coverage for the path --verify has never reached.
    //
    // run_verify (below) calls setup_world + load_economy and stops. It never
    // calls start_new_game, so the landscape search and the winner's validation
    // run have NO automated coverage — which is how a crash in "placing
    // companies" reached a player build. This runs the real interactive tail,
    // headlessly, and reports which step it died on.
    // run() loads init.lua before anything else; start_new_game reads `config`
    // from it, so autostart has to do the same.
    m_lua.load("scripts/init.lua");
    // The play log (core/play_log.hpp) only on request here, so harness runs
    // of --autostart do not litter play_logs/: IO_PLAY_LOG=1 opts in.
    {
        const char* env = std::getenv("IO_PLAY_LOG");
        m_play_log_allowed = env && std::string(env) == "1";
    }

    std::printf("[autostart] step 1: generating world (this is the ~25s one)\n");
    std::fflush(stdout);
    m_pending_world_params = fresh_world_params();

    // Mirror the INTERACTIVE path, not a convenient synchronous stand-in.
    // The wizard leaves its own surface build in flight when the player presses
    // Begin, so generation runs alongside it — two concurrent world generations,
    // which is the one structural difference between this and a plain
    // setup_world call. Reproducing it here is the whole point.
    std::printf("[autostart] step 2: wizard surface build (concurrent, as in the app)\n");
    std::fflush(stdout);
    launch_wizard_surface_build();

    std::printf("[autostart] step 3: begin_new_game (async worker + poll)\n");
    std::fflush(stdout);
    begin_new_game();

    // Poll on a wall clock, not a spin count — the interactive app polls once
    // per frame, and a tight loop finishes 600k iterations long before a 25 s
    // generation does (which is exactly how the first cut of this reported a
    // false failure). The budget is the adopt path's (BL-1085): the cold
    // worker now runs the search and the twelve-tick settle after its build —
    // measured 2026-09-24 in Release at 85 s + 29 s + 114 s on seed 0 — and
    // the 300 s this once allowed reported that as a hang.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(900);
    while (m_screen != app_screen::in_game && !m_seat_pick_failed
           && std::chrono::steady_clock::now() < deadline)
    {
        // BL-630: no fork to take. poll_worldgen drives generation, then the
        // winner's validation run, then the seat, and lands on in_game by itself.
        poll_worldgen();
        std::this_thread::sleep_for(std::chrono::milliseconds(16)); // ~60 Hz, as the app polls
    }
    if (m_seat_pick_failed)
    {
        std::printf("[autostart] FAILED: the --seat pick was refused\n");
        return 1;
    }
    if (m_screen != app_screen::in_game)
    {
        std::printf("[autostart] FAILED: generation did not complete within 300s\n");
        return 1;
    }

    std::printf("[autostart] OK  bodies=%zu nations=%zu corps=%zu markets=%zu tiles=%zu\n",
                m_world.bodies.size(), m_world.nations.size(), std::size_t{0} /* BL-1407: no corporation */,
                m_world.markets.size(), m_world.tiles.size());
    // BL-1073: the cold-build half of the adopt check (tools/verify/
    // begin_adopts_check.js compares it against --autostart-adopt's line).
    std::printf("[autostart] state_hash=%016llX seed=%u\n",
                static_cast<unsigned long long>(m_world.state_hash(m_world.current_day_tick)),
                m_active_world_params.seed);
    std::fflush(stdout);
    return 0;
}

int app::run_autostart_adopt()
{
    // BL-1073, headless: the INTERACTIVE Begin, taken from the world the
    // wizard's last round built. The same tail as run_autostart, with one
    // difference -- the world is not built by begin_new_game but by round 6's
    // own launch (launch_wizard_history_run, a real async worker, exactly the
    // call the wizard makes on arriving at the round), and Begin adopts it.
    //
    // WHAT IT PROVES, and prints for tools/verify/begin_adopts_check.js:
    //   1. round 6's landing caches its world;
    //   2. an invalidation above the round (a reroll of Empires, a planetology
    //      move) releases the cache;
    //   3. Begin with a valid cache never calls make_hard_coded_world (the
    //      `[begin] adopted` line, and `[gen budget]` never printing);
    //   4. the campaign it opens has the SAME state hash as a cold
    //      `--autostart` of the same params -- the checker compares the two.
    m_lua.load("scripts/init.lua");
    m_pending_world_params = fresh_world_params();
    const int last = wizard_lapse_round_count - 1;

    // BL-1084: THE WORLD IS BUILT ONCE AND MOVED. The walk is the wizard's own:
    // the Life round builds the gate world (slot 0), and each pass round runs
    // ONLY its own stage on a copy of the round before's closing world,
    // launched only once that round has landed (Next waits). Every call below
    // is the one the wizard makes; the memory line after each landing is the
    // process working set, for the peak the item reports.
    const auto memory_line = [](const char* when) {
#ifdef _WIN32
        PROCESS_MEMORY_COUNTERS_EX pmc{};
        pmc.cb = sizeof(pmc);
        if (K32GetProcessMemoryInfo(GetCurrentProcess(),
                                    reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc)))
            std::printf("[autostart-adopt] memory %-32s working set %6.0f MB, peak %6.0f MB, "
                        "private %6.0f MB\n", when,
                        static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0),
                        static_cast<double>(pmc.PeakWorkingSetSize) / (1024.0 * 1024.0),
                        static_cast<double>(pmc.PrivateUsage) / (1024.0 * 1024.0));
#else
        (void)when;
#endif
        std::fflush(stdout);
    };
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(900);
    memory_line("before the wizard");

    std::printf("[autostart-adopt] step 1: the Life round's gate world (async worker)\n");
    std::fflush(stdout);
    launch_wizard_surface_build();
    while (m_wiz_surface_future.valid() && std::chrono::steady_clock::now() < deadline)
    {
        poll_wizard_surface();
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    if (m_wiz_slot[0] == nullptr)
    {
        std::printf("[autostart-adopt] FAILED: the Life round held no gate world\n");
        return 1;
    }
    memory_line("the Life gate held");

    for (int i = 0; i <= last; ++i)
    {
        const int round = i + wizard_first_pass_round + 1;
        std::printf("[autostart-adopt] step 1.%d: round %d on the round before's world\n", i + 1, round);
        std::fflush(stdout);
        const auto t0 = std::chrono::steady_clock::now();
        launch_wizard_history_run(i);
        if (!m_wiz_history_future[i].valid())
        {
            std::printf("[autostart-adopt] FAILED: round %d did not start\n", round);
            return 1;
        }
        long long record_ms = -1;
        while (m_wiz_history_future[i].valid() && std::chrono::steady_clock::now() < deadline)
        {
            poll_wizard_history();
            if (record_ms < 0 && m_wiz_record_landed[i])
                record_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now() - t0).count();
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }
        const long long land_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                      std::chrono::steady_clock::now() - t0).count();
        if (m_wiz_history_future[i].valid() || !m_wiz_record_landed[i]
            || (i < last && m_wiz_slot[i + 1] == nullptr))
        {
            std::printf("[autostart-adopt] FAILED: round %d did not land its record and world\n", round);
            return 1;
        }
        std::printf("[autostart-adopt] round %d landed: record at %lld ms, world at %lld ms\n",
                    round, record_ms, land_ms);
        char when[64];
        std::snprintf(when, sizeof when, "round %d landed", round);
        memory_line(when);

        if (i != 2) continue;

        // --- BL-1084 R6: THE REROLL PATH, ON ROUND 5 ------------------------
        // (1) The Reroll press (the button's own function) re-runs span 5
        //     alone from a fresh copy of round 4's held world: the record moves,
        //     round 4's does not, and the new record opens on round 4's close.
        // (2) A run that goes stale in flight drops its record AND its world.
        // (3) Back on the original seed, round 5 re-runs from a copy of the
        //     same held slot and reproduces the first record exactly -- the
        //     held predecessor was never consumed. The walk then goes on to
        //     round 6 on that world, so the opening state hash below still has
        //     to equal a cold build's.
        const auto wait_round = [&](int k) {
            while (m_wiz_history_future[k].valid() && std::chrono::steady_clock::now() < deadline)
            {
                poll_wizard_history();
                std::this_thread::sleep_for(std::chrono::milliseconds(16));
            }
        };
        const auto same_changes = [](const era_timelapse& a, const era_timelapse& b) {
            if (a.changes.size() != b.changes.size() || a.events.size() != b.events.size()
                || a.start_year != b.start_year || a.years != b.years)
                return false;
            for (std::size_t k = 0; k < a.changes.size(); ++k)
                if (a.changes[k].year != b.changes[k].year || a.changes[k].region != b.changes[k].region
                    || a.changes[k].owner != b.changes[k].owner)
                    return false;
            return true;
        };
        const era_timelapse first_r5 = m_wiz_history[2].lapse;
        const era_timelapse r4       = m_wiz_history[1].lapse;
        // THE FRAME READ, ASSERTED (the cold review): a round-5 record must open
        // on round 4's exact 1200 frame. A resumed span writes its opening
        // ownership first -- one change per owned region at its start year, in
        // ascending region order (history_sim.cpp, the change list's head) --
        // and only then the year's own events. So the record's leading changes
        // must be EXACTLY round 4's closing owners, region for region; the
        // span's own first-year changes after that prefix are allowed, and any
        // other difference fails. Tolerance: zero regions.
        const auto frame_read = [&](const era_timelapse& r5, const char* which) -> bool {
            const std::vector<uint16_t> close4 = owner_slice_at(r4, r4.start_year + r4.years);
            std::size_t k = 0, owned = 0, mismatched = 0;
            int first_bad = -1;
            for (std::size_t r = 0; r < close4.size(); ++r)
            {
                if (close4[r] == owner_none) continue;
                ++owned;
                const bool ok = k < r5.changes.size() && r5.changes[k].year == r5.start_year
                             && r5.changes[k].region == r && r5.changes[k].owner == close4[r];
                if (!ok) { ++mismatched; if (first_bad < 0) first_bad = static_cast<int>(r); }
                else ++k;
            }
            std::size_t first_year_after = 0;
            for (std::size_t j = k; j < r5.changes.size(); ++j)
                if (r5.changes[j].year == r5.start_year) ++first_year_after;
            const bool ok = mismatched == 0 && r5.start_year == r4.start_year + r4.years;
            std::printf("[autostart-adopt] %s  frame read: %s round 5 opens at %d on round 4's %d "
                        "close -- %zu of %zu owned regions open on round 4's owner (%zu differ"
                        "%s); then %zu of the span's own first-year changes\n",
                        ok ? "PASS" : "FAIL", which, r5.start_year, r4.start_year + r4.years,
                        k, owned, mismatched,
                        first_bad >= 0 ? (", first at region " + std::to_string(first_bad)).c_str() : "",
                        first_year_after);
            return ok;
        };
        const bool frame_first_ok = frame_read(first_r5, "the unrerolled");

        reroll_wizard_pass_round(2);
        wait_round(2);
        const bool rerolled_ok = m_wiz_record_landed[2] && m_wiz_slot[3] != nullptr
                              && m_pending_world_params.span_seed[2] == 1
                              && !same_changes(m_wiz_history[2].lapse, first_r5)
                              && same_changes(m_wiz_history[1].lapse, r4);
        const bool frame_reroll_ok = frame_read(m_wiz_history[2].lapse, "the rerolled");
        std::printf("[autostart-adopt] %s  a round-5 reroll re-runs span 5 alone, from a copy of "
                    "round 4's held world\n", rerolled_ok ? "PASS" : "FAIL");

        // (2) back to the original seed, and the run goes stale in flight: the
        // lean-change path (invalidate from round 4 down), then an invalidation
        // above it while it runs.
        --m_pending_world_params.span_seed[2];
        invalidate_wizard_rounds_below(wizard_first_pass_round + 1);
        launch_wizard_history_run(2);
        invalidate_wizard_rounds_below(wizard_first_pass_round + 1); // marks it stale
        wait_round(2);
        const bool stale_ok = !m_wiz_record_landed[2] && m_wiz_slot[3] == nullptr
                           && m_wiz_history[2].empty();
        std::printf("[autostart-adopt] %s  a run gone stale in flight lands with neither record "
                    "nor world\n", stale_ok ? "PASS" : "FAIL");

        // (3) the original seed again, for real.
        launch_wizard_history_run(2);
        wait_round(2);
        const bool again_ok = m_wiz_record_landed[2] && m_wiz_slot[3] != nullptr
                           && same_changes(m_wiz_history[2].lapse, first_r5);
        std::printf("[autostart-adopt] %s  back on its original seed, round 5 reproduces its "
                    "first record from the same held slot\n", again_ok ? "PASS" : "FAIL");
        memory_line("after round 5's rerolls");
        if (!rerolled_ok || !stale_ok || !again_ok || !frame_first_ok || !frame_reroll_ok) return 1;
    }
    if (!m_wiz_world || !m_wiz_world->ready)
    {
        std::printf("[autostart-adopt] FAILED: round 6 landed no world to cache\n");
        return 1;
    }
    std::printf("[autostart-adopt] CACHED  round 6 world held for Begin\n");

    // 2. The drop rule, on the real invalidation path. The handle is kept aside
    // (a second reference, not a copy of the world) so the same build can go
    // on to step 3 -- the question here is only whether the APP lets go of it.
    {
        const std::shared_ptr<wizard_world_cache> keep = m_wiz_world;
        // The held slots are kept aside the same way (BL-1084), so Begin below
        // is the step that releases them and the memory lines measure it.
        std::shared_ptr<wizard_slot> keep_slots[wizard_lapse_round_count];
        for (int k = 0; k < wizard_lapse_round_count; ++k) keep_slots[k] = m_wiz_slot[k];
        invalidate_wizard_rounds_below(wizard_first_pass_round + 1); // Empires rerolled
        const bool dropped_by_reroll = (m_wiz_world == nullptr);
        m_wiz_world = keep;
        invalidate_wizard_rounds_below(wizard_life_round); // a planetology move
        const bool dropped_by_chain = (m_wiz_world == nullptr);
        m_wiz_world = keep;
        std::printf("[autostart-adopt] %s  a reroll above round 6 drops the cache\n",
                    dropped_by_reroll ? "PASS" : "FAIL");
        std::printf("[autostart-adopt] %s  a planetology move drops the cache\n",
                    dropped_by_chain ? "PASS" : "FAIL");
        if (!dropped_by_reroll || !dropped_by_chain) return 1;
        for (int k = 0; k < wizard_lapse_round_count; ++k) m_wiz_slot[k] = std::move(keep_slots[k]);
    }

    int slots_held = 0;
    for (const auto& sl : m_wiz_slot) slots_held += (sl != nullptr) ? 1 : 0;
    char before_begin[64];
    std::snprintf(before_begin, sizeof before_begin, "before Begin (%d slots held)", slots_held);
    memory_line(before_begin);
    std::printf("[autostart-adopt] step 3: begin_new_game (adopts)\n");
    std::fflush(stdout);
    begin_new_game();
    // BL-1084 (the cold review): Begin commits, so the rounds' held worlds go.
    int slots_after = 0;
    for (const auto& sl : m_wiz_slot) slots_after += (sl != nullptr) ? 1 : 0;
    std::printf("[autostart-adopt] %s  Begin releases the rounds' held worlds (%d slots held "
                "before, %d after)\n",
                (slots_held == wizard_lapse_round_count && slots_after == 0) ? "PASS" : "FAIL",
                slots_held, slots_after);
    if (slots_after != 0) return 1;
    if (!m_worldgen_adopted)
    {
        std::printf("[autostart-adopt] FAILED: Begin did not adopt the cached world\n");
        return 1;
    }
    const auto deadline2 = std::chrono::steady_clock::now() + std::chrono::seconds(900);
    while (m_screen != app_screen::in_game && !m_seat_pick_failed
           && std::chrono::steady_clock::now() < deadline2)
    {
        poll_worldgen();
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    if (m_screen != app_screen::in_game)
    {
        std::printf("[autostart-adopt] FAILED: the tail did not reach play\n");
        return 1;
    }
    memory_line("in play (after Begin)");
    std::printf("[autostart-adopt] OK  bodies=%zu nations=%zu corps=%zu markets=%zu tiles=%zu\n",
                m_world.bodies.size(), m_world.nations.size(), std::size_t{0} /* BL-1407: no corporation */,
                m_world.markets.size(), m_world.tiles.size());
    std::printf("[autostart-adopt] state_hash=%016llX seed=%u\n",
                static_cast<unsigned long long>(m_world.state_hash(m_world.current_day_tick)),
                m_active_world_params.seed);
    std::fflush(stdout);
    return 0;
}

int app::run_verify(const std::string& script_path, bool bless)
{
    return run_verify_scripts({script_path}, bless);
}

int app::run_verify_all(const std::string& dir, bool bless)
{
    // Every committed check in one launch (BL-423). Sorted for a deterministic
    // run order; lib.lua is the helper library, not a check.
    namespace fs = std::filesystem;
    std::vector<std::string> scripts;
    for (const auto& e : fs::directory_iterator(dir))
    {
        if (!e.is_regular_file() || e.path().extension() != ".lua") continue;
        if (e.path().filename() == "lib.lua") continue;
        scripts.push_back(e.path().string());
    }
    std::sort(scripts.begin(), scripts.end());
    if (scripts.empty())
    {
        SDL_Log("verify-all: no scripts under %s", dir.c_str());
        return 1;
    }
    SDL_Log("verify-all: %zu script(s) under %s", scripts.size(), dir.c_str());
    return run_verify_scripts(scripts, bless);
}

void app::reset_verify_transients()
{
    m_last_econ_report = {};
    m_last_corp_standings.clear();
    m_last_econ_tick = 0;
    m_balance_history.clear();
    m_income_history.clear();
    m_expenditure_history.clear();
    m_market_history = {};
    m_building_rank_hist.clear();
    m_strategy_readout = {};
    m_last_orbit_days = 0.0;
    // BL-521: the synthetic cursor is per-script state. Left held, a click at the
    // end of one script would still be pinning the pointer during the next one's
    // captures — exactly the cross-script leak the pristine restore exists to stop.
    m_pointer_injected = false;
    m_pointer_x = 0.0f;
    m_pointer_y = 0.0f;
    m_inject_button = -1;
    m_inject_down = false;
    m_inject_shift = -1;
}

// --- Synthetic pointer input (BL-521) ---------------------------------------
//
// Why this exists: before it, the verify API could only WRITE ui_state, so a
// scripted check could stage a selection but never PRESS anything. Every
// interactive surface therefore shipped with its live half owed to a human
// (NR-416, NR-424 on BL-511 alone). These drive the real path instead — ImGui's
// event queue, the canvases' own hit-tests, the real click handlers — so
// "the press lands where the picture says it does" becomes checkable.
//
// Determinism is the binding constraint. The sequence is expressed entirely in
// FRAMES; nothing here reads a clock, and the one place ImGui itself would have
// (double-click promotion) is neutralised below.

void app::pump_injected_input()
{
    if (!m_pointer_injected)
        return;

    ImGuiIO& io = ImGui::GetIO();

    // Re-posted EVERY frame, not just on the frame that moved: the SDL3 backend
    // feeds the real OS cursor into the queue on any frame the window takes
    // focus, and ImGui applies queued events in order. Holding the position means
    // settle frames and captures see the same cursor the click did.
    io.AddMousePosEvent(m_pointer_x, m_pointer_y);

    // At most one button transition per frame. ImGui's trickling rule applies a
    // second change to the same button on the FOLLOWING frame anyway, so a
    // press+release pair queued together would silently become a two-frame
    // gesture with a frame of drawing between them that the script did not ask
    // for. Explicit is better: one transition, one frame, driven by the caller.
    if (m_inject_button >= 0)
    {
        io.AddMouseButtonEvent(m_inject_button, m_inject_down);
        m_inject_button = -1;
    }
    // BL-1276: the research panel's shift-click. A modifier, posted as its key
    // event so io.KeyShift reads it exactly as a held Shift would.
    if (m_inject_shift >= 0)
    {
        io.AddKeyEvent(ImGuiMod_Shift, m_inject_shift == 1);
        m_inject_shift = -1;
    }
}

ImVec2 app::resolve_tile_screen(int col, int row)
{
    if (m_ui.primary_level != canvas_level::planetary)
        return {-1.0f, -1.0f};
    m_ui.planetary_center_screen  = {-1.0f, -1.0f};
    m_ui.planetary_center_col     = col;
    m_ui.planetary_center_row     = row;
    m_ui.planetary_center_pending = true;
    render(); // the canvas consumes the request and publishes the screen point
    return m_ui.planetary_center_screen;
}

void app::inject_move(float x, float y, int frames)
{
    m_pointer_injected = true;
    m_pointer_x = x;
    m_pointer_y = y;
    // Both pointer sources, or the gesture disagrees with itself: the canvases
    // hit-test with ui_state.mouse (BL-061, and it is the only source that works
    // with a hidden window), while the shell decides minimap-vs-primary routing
    // and ImGui panel capture from io.MousePos.
    m_ui.mouse = {x, y, true};
    const int count = std::max(1, frames);
    for (int i = 0; i < count; ++i)
        render();
}

void app::inject_pointer(float x, float y, int button, int clicks)
{
    // Move and settle ONE frame before pressing. Two things resolve from the
    // position ImGui saw last frame — io.WantCaptureMouse (which decides whether
    // the canvas gets the click at all) and the canvas's own hovered_tile, which
    // the click handler consumes rather than re-deriving. A press in the same
    // frame as the move would be hit-tested against where the cursor used to be.
    inject_move(x, y, 1);

    ImGuiIO&    io                = ImGui::GetIO();
    const float saved_double_time = io.MouseDoubleClickTime;

    for (int c = 0; c < std::max(1, clicks); ++c)
    {
        // The one clock ImGui would consult, forced. UpdateMouseInputs promotes a
        // press to a repeat click by comparing g.Time (accumulated DeltaTime —
        // the wall clock) against MouseDoubleClickTime, so left alone, whether an
        // injected pair read as two singles or as one double would depend on how
        // long two frames took to render. That is precisely the non-determinism
        // this harness exists to exclude, and on a Debug build with a cold cache
        // it is not a theoretical margin. So the window is set per press: 0 can
        // never chain, FLT_MAX always does. The position is identical across the
        // pair by construction, so MouseDoubleClickMaxDist is satisfied.
        io.MouseDoubleClickTime = (c == 0) ? 0.0f : FLT_MAX;

        m_inject_button = button;
        m_inject_down   = true;
        render();               // press frame: IsMouseClicked fires here

        m_inject_button = button;
        m_inject_down   = false;
        render();               // release frame: IsMouseReleased, ImGui buttons fire
    }

    io.MouseDoubleClickTime = saved_double_time;
}

// The verified world's roster, laid as run_verify has always laid it -- the
// charter budget spent on the seed candidate, or world-gen's roster made
// chain-feasible with the background firms beside it. Shared with
// `verify.new_world` (BL-1281): a rebuilt world that skipped it carried no
// specialist at all, so the seat screen on it offered nothing (seat_pick.lua
// S5 compared two empty rankings, and nation_select.lua had no majors).
void app::verify_lay_roster()
{
    const seed_candidate_spend scs = spend_stockpile_on_seed_candidate(
        m_world, m_registry, m_active_world_params.seed, m_worldgen_cfg.corporation_count);
    if (!scs.spent)
    {
        if (scs.stockpile.rejected)
            std::printf("[stockpile_budget] run_verify: the stockpile budget was REJECTED (%s); "
                        "the pre-budget web is laid\n", scs.stockpile.rejection.c_str());
        // BL-1185: world-gen's roster was laid before the registry existed;
        // its processors are made chain-feasible now that it does.
        // The seat is redrawn (if it must be) on world-gen's own corp stream.
        const chain_roster_enforcement cre = enforce_chain_feasible_roster(
            m_world, m_registry, m_active_world_params.seed ^ 0x4A71012u);
        std::printf("[chain_roster] run_verify: %d processor(s) re-decided, %d unplaced, "
                    "%d specialist(s) holdless; seat %u%s\n",
                    cre.processors_redecided, cre.processors_unplaced, cre.holdless,
                    static_cast<unsigned>(cre.seat), cre.seat_redrawn ? " (redrawn)" : "");
        generate_background_firms(m_world, m_registry, /*seed=*/0x8A21F00Du);
        place_opening_stock(m_world); // BL-1265: the firms' opening stock goes on the shelves
    }
    else
    {
        place_opening_stock(m_world); // BL-1265: the spent roster's opening stock goes on the shelves
        // The spend replaced world-gen's roster: frame on the player it seated.
        frame_launch_view();
        // BL-1099: DATE THE CHARTERS as the worker's finish does
        // (`finish_campaign_world` -> `date_chartered_firms`, against the
        // cradle's Industrialisation record), and keep the dated report so the
        // adopted round-6 record can flash the close marks and the seat
        // briefing can read a founding year. Record-only writes onto the
        // firms' origin pair; nothing here re-runs the spend.
        {
            m_verify_charter = scs.report;
            const std::vector<lapse_event>* events = nullptr;
            for (const generation_report::body_entry& be : m_generation_report.bodies)
                if (!be.industrialisation_timelapse.events.empty())
                {
                    events = &be.industrialisation_timelapse.events;
                    break;
                }
            static const std::vector<lapse_event> none;
            date_chartered_firms(m_world, m_verify_charter, events ? *events : none,
                                 static_cast<int32_t>(m_active_world_params.epoch_year));
            // The dating, on the log, so a capture of the briefing can be read
            // against what the pairing actually wrote (verify-only).
            int dated = 0, lo = 0, hi = 0;
            for (const charter_record& r : m_verify_charter.charters)
            {
                if (r.founded_year == static_cast<int32_t>(m_active_world_params.epoch_year)) continue;
                if (dated == 0 || r.founded_year < lo) lo = r.founded_year;
                if (dated == 0 || r.founded_year > hi) hi = r.founded_year;
                ++dated;
            }
            std::printf("[charter dating] run_verify: %zu charters, %d dated in-span (%d -> %d), "
                        "%zu record events, epoch %lld\n",
                        m_verify_charter.charters.size(), dated, lo, hi, events ? events->size() : 0u,
                        static_cast<long long>(m_active_world_params.epoch_year));
        }
        std::printf("[stockpile_budget] run_verify: %lld points spent on the seed candidate "
                    "(%zu specialists, %zu firms)%s\n",
                    static_cast<long long>(scs.report.points_spent),
                    scs.report.specialists.size(), scs.report.firms.size(),
                    scs.report.refused     ? " — spend REFUSED, the no-budget world"
                    : scs.report.fell_back ? " — no specialist affordable, the no-budget world (NR-910)"
                                           : "");
    }

    // BL-1544 (the verify world's armies starved) -- THE ROADS, THEN THE LOGISTIC POINT
    // SOURCES, in `finish_campaign_world`'s order. This path is a third stamper of
    // generated buildings (the roster, or the charter web above), laid after generation's
    // own `lay_site_roads`, and it runs no seeding: measured on the unmodified world, 0 hubs
    // and one port, every pool 0, all 78 units past the draw, so every unit's share was 0
    // from the first resolve and the whole army was dead by the fourth quarter. The site
    // roads run first because the seeding covers only what a road reaches: seeded without
    // them it stands 319 hubs, against 96 with them, for the same armies.
    (void)lay_site_roads_every_body(m_world);
    print_lp_seed_report(seed_logistics_sources(m_world));
}

int app::run_verify_scripts(const std::vector<std::string>& scripts, bool bless)
{
    // BL-732: a capture must never race the ground cache's per-frame bake
    // budget — every chunk bakes synchronously for the whole batch.
    m_ground_bake_all = true;
    gfx::slice::set_unbudgeted(true); // and the 3D ground builds every chunk mesh in view

    // Deterministic, non-interactive setup: fixed window (resized to verify_w/
    // verify_h below), seeded world, sim left paused so orbits and ticks never
    // advance between captures. The script drives view/overlay state directly.
    //
    // Hide BEFORE the ~40 s synchronous generation, not after — hidden-after
    // meant the window sat on the desktop for exactly the generation, which is
    // both the annoyance and the hang-ghost exposure window.
    SDL_HideWindow(m_window);

    // Setup runs ONCE for the whole batch (BL-423) — make_hard_coded_world costs
    // ~38 s on the Debug build, which is the entire reason batch mode exists. The
    // pristine snapshot taken after setup is what makes once safe: it is restored
    // before every script, so script order cannot leak state.
    setup_world(fresh_world_params());
    load_economy();

    // BL-365's background firms belong in the verified world too (added 2026-08-13).
    //
    // Without this the harness renders a world with NO background corporations,
    // which is not the game — and it made the re-pointed Industry lens (BL-373)
    // capture a picture of an EMPTY map that a golden would then have blessed as
    // correct. A check that renders nothing still writes a PNG and still passes.
    //
    // Same ordering as start_new_game: after load_economy, because the firms' stop
    // condition reads real recipe outputs. The seed fold matches the interactive
    // path so the verified world is the world the player would get. NOT warmed up —
    // run_verify stays deterministically cold, as its own comment below says.
    // BL-1044 — THE CHARTER BUDGET, SPENT ON THE SEED CANDIDATE (Ben,
    // 2026-09-21, NR-909). This path does not search. The Industrialisation span
    // runs by default, so its world carries a stockpile budget, and a non-empty
    // one is spent as the harness's unsearched apply spends it — the search's
    // seed candidate, the budget world minus the search. An EMPTY budget (a
    // world the span did not run on, or a rejected one) lays exactly the call
    // below, byte for byte.
    verify_lay_roster();

    m_sim_loop.set_speed(0);

    // The harness renders the live world, not the main menu — flip past the launch
    // screen. A menu-verification script re-enters the menu with verify.show_menu.
    m_screen = app_screen::in_game;

    // BL-215: the text-overflow ledger records unconditionally under --verify,
    // whatever the build configuration.
    ui::set_overflow_recording(true);
    ui::clear_overflows();

    // BL-362: dwell clocks step a fixed 1/60 s per presentation frame here.
    // Scripts drive dwell by frame COUNT (verify.frames), and verify frames run
    // on the vsynced wall clock, so real deltas would put a seconds-based
    // threshold inside the jitter band and flake the hover goldens.
    m_ui.fixed_frame_clock = true;

    // Force the fixed verify capture size (verify_w × verify_h), decoupled from the
    // interactive window default (window_w × window_h) which is now larger. This
    // keeps captures + committed goldens at the 1280×720 standard regardless of the
    // interactive default. SyncWindow blocks until the resize is applied so the very
    // first capture already renders at the fixed size.
    SDL_SetWindowSize(m_window, verify_w, verify_h);

    // A verify run is headless work that happens to hold a window. It pumps no
    // events during the ~40 s synchronous generation and multi-second Debug
    // econ steps, so Windows declares it hung (five Application Hang 1002
    // events across 2026-08-14/15, one per silently truncated pass), ghosts
    // it, and the ghost's close path kills the whole batch. Three measures:
    // hide the window (nothing to click, nothing on the desktop while a pass
    // runs; captures read the render target, not the screen), stop the ghost
    // takeover outright on Windows, and pump events at every loop boundary we
    // control (per script, per econ tick — generation itself stays synchronous
    // and is covered by the first two).
    SDL_HideWindow(m_window);
#ifdef _WIN32
    DisableProcessWindowsGhosting();
#endif
    SDL_SyncWindow(m_window);
    // No vsync: a verify frame is counted, never timed (the fixed frame clock), and on the
    // GPU renderer (BL-1671 (flat ground retired)) a hidden window's swapchain would pace
    // every present to the display for nothing.
    SDL_SetRenderVSync(m_renderer, 0);

    m_verify_bless = bless;

    // The pristine state every script starts from (BL-423). Both are plain
    // value types (flat containers, entity ids, no pointers into each other),
    // so assignment is a complete, safe reset — the property the whole batch
    // rests on. Taken AFTER setup so the reach-budget mirror and window sizing
    // are part of what gets restored.
    const world    pristine_world = m_world;
    const ui_state pristine_ui    = m_ui;

    // Expose the `verify` API. Each function writes ui_state directly — the
    // "direct state manipulation" driver — so captures are reproducible without
    // any synthetic input. capture() renders one frame and saves it as a PNG.
    sol::state& L = m_lua.state();
    sol::table  v = L.create_named_table("verify");

    v.set_function("goto_surface", [this](const std::string& name) {
        const entity_id b = find_body(m_world, name);
        if (b != null_entity)
            ui::focus_on_surface(m_world, m_ui, b);
    });
    // The Selection panel's 'go to' path: routes a named body through the polymorphic
    // focus_on_entity dispatch (not focus_on_surface directly), so a capture proves
    // where 'go to' actually lands for that body — the durable check for the
    // "go to only works for Kepler" symptom.
    v.set_function("go_to", [this](const std::string& name) {
        const entity_id b = find_body(m_world, name);
        if (b != null_entity)
            ui::focus_on_entity(m_world, m_ui, b);
    });
    v.set_function("set_overlay", [this](const std::string& name) {
        m_ui.overlay = overlay_from_name(name);
    });
    // BL-1323: the bordering-colour rule, checked against the LIVE table every
    // surface reads. Returns { clashes, min_distance, pairs, threshold }.
    v.set_function("nation_colour_clashes", [this]() {
        double min_d = 0.0;
        int pairs = 0;
        const int clashes = ui::palette::nation_colour_clashes(&min_d, &pairs);
        sol::table t = m_lua.state().create_table();
        t["clashes"]      = clashes;
        t["min_distance"] = min_d;
        t["pairs"]        = pairs;
        t["threshold"]    = static_cast<double>(ui::palette::nation_min_colour_distance);
        return t;
    });
    // BL-732: bare-ground judgement captures — hide the national border band
    // (verify-only; the band's weight over painterly ground is BL-734's call).
    v.set_function("set_border_band", [this](bool on) {
        m_ui.dbg_hide_border_band = !on;
    });
    // A multiplier on the Planetary road / sea-lane stroke widths, so a capture
    // script can frame a width pick at several widths in one run (2026-10-03).
    // Rejected (returns false, nothing changed) outside (0, 4] or non-finite.
    v.set_function("set_route_width_scale", [this](double s) {
        if (!std::isfinite(s) || s <= 0.0 || s > 4.0) return false;
        m_ui.dbg_route_width_scale = static_cast<float>(s);
        return true;
    });
    // Drive the Market/Scarcity lens-local selector headlessly so a golden can pick
    // the displayed good. It also resets the Resource lens's toggled set to that one
    // good, so a script written for the single-select lens still shows one deposit.
    v.set_function("set_lens_resource", [this](const std::string& name) {
        m_ui.lens_resource  = resource_from_name(name);
        m_ui.lens_resources = { m_ui.lens_resource };
    });
    // The Resource lens's toggled set (Ben, 2026-10-04): toggle one good in or out,
    // as the legend checkbox does. Returns false (nothing changed) when adding past
    // the six-resource cap.
    v.set_function("toggle_lens_resource", [this](const std::string& name) {
        const resource_type r = resource_from_name(name);
        auto& set = m_ui.lens_resources;
        const auto it = std::find(set.begin(), set.end(), r);
        if (it != set.end()) { set.erase(it); return true; }
        if (static_cast<int>(set.size()) >= ui_state::k_lens_resource_cap) return false;
        set.push_back(r);
        return true;
    });
    v.set_function("clear_lens_resources", [this]() { m_ui.lens_resources.clear(); });
    // BL-1406: the owner multi-select's readers retired with the Corporation and
    // Company lenses (LENSES.md § Corporation and Company lenses — retired).
    // A SHIFT-held left click on Planetary tile (col, row), through the real input
    // path — the owner lenses' map picker. Same centring caveat as click_tile (the
    // view moves). Shift goes down on the settle frame before the press, because
    // ImGui trickles a key change queued behind a button change to the next frame.
    v.set_function("shift_click_tile", [this](int col, int row) -> bool {
        const ImVec2 p = resolve_tile_screen(col, row);
        if (p.x < 0.0f)
            return false;
        ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, true);
        inject_pointer(p.x, p.y, ImGuiMouseButton_Left, 1);
        ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, false);
        render(); // flush the release so the next gesture is unshifted
        return true;
    });
    v.set_function("set_lens_resource_filter", [this](const std::string& q) {
        std::snprintf(m_ui.lens_resource_filter, sizeof m_ui.lens_resource_filter, "%s", q.c_str());
    });
    // Obsolete since BL-019 (the Resource lens is always single-resource); retained
    // as a no-op so existing verify scripts that call it keep loading.
    v.set_function("set_resource_mode", [](bool) {});
    v.set_function("set_zoom", [this](float z) { m_ui.planetary_zoom = z; });
    // BL-1246 (ground one master): the frame HUD's ground line as data — the
    // drawn hex radius (hex_size * zoom, the ground quad's own scale — not the
    // polygon fills' 1 px border-inset, F34), the drawn LEVEL of the master
    // (`tier_ppr` keeps its old name: the level's px per hex), texel/px (>= 1
    // minified, < 1 magnified), the camera squash `sy` (the one angle), per-
    // slot cumulative bake ms / count since ground_stats_reset(), and per-slot
    // RAM and GPU bytes of the active body. Slot 0 = the far page, slot 1 + l
    // = level l (1 = the 128 px master: its chunk bakes; 2..5 = the 64/32/16/8
    // levels: mip pieces derived). `resident_bytes` = RAM + GPU, kept for old
    // scripts. Also: the active body's master progress, RAM across every
    // body, texture uploads since the reset, and the visible chunks still
    // waiting on the upload budget.
    v.set_function("ground_stats", [this]() {
        sol::state& lua = m_lua.state();
        const ground_layer::stats s = m_ground.stats_snapshot();
        sol::table t = lua.create_table();
        const float draw_r = m_ui.ground_req.draw_r;
        const double ppr = m_ui.ground.level_ppr > 0.0 ? m_ui.ground.level_ppr : 6.0;
        t["draw_r"]      = draw_r;
        t["tier_ppr"]    = ppr;
        t["level_ppr"]   = ppr;
        t["texel_per_px"] = draw_r > 0.0f ? ppr / draw_r : 0.0;
        t["sy"]          = m_ui.view_sy; // the 3D camera's, at the view centre
        t["chunks"]      = static_cast<int>(m_ui.ground.chunks.size());
        t["standin"]     = 0; // retired with the per-rung tiers (BL-1246)
        t["active_slot"] = s.active_slot;
        t["master_ready"] = s.master_ready;
        t["master_total"] = s.master_total;
        t["master_current"] = s.master_current;
        // Which --verify path the ground is on: true = the pool (IO_GROUND_BENCH,
        // the master fills by itself); false = synchronous (only what a frame
        // draws is baked — polling master_ready never completes; call
        // ground_complete_master).
        t["pool_path"] = ground_layer::pool_path_under_verify();
        // A monotonic wall clock (ms) for a script's time bound (the verify Lua
        // state has no `os`): a fill under load is bounded in seconds, not frames.
        t["clock_ms"] = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        t["ram_total"]    = static_cast<double>(s.ram_total);
        t["bodies_resident"] = s.bodies_resident;
        t["uploads"]      = static_cast<double>(s.uploads);
        t["pending_uploads"] = s.pending_uploads;
        t["view_final"]   = s.view_final; // BL-1259: the view's master chunks all landed, current, uploaded
        int ww = 0, wh = 0;
        SDL_GetWindowSize(m_window, &ww, &wh);
        t["window_w"] = ww;
        t["window_h"] = wh;
        sol::table slots = lua.create_table();
        for (int i = 0; i < ground_layer::k_stat_slots; ++i)
        {
            sol::table r = lua.create_table();
            r["ppr"]            = s.ppr[i];
            r["bake_ms"]        = s.bake_ms[i];
            r["bakes"]          = s.bakes[i];
            r["ram_bytes"]      = static_cast<double>(s.ram_bytes[i]);
            r["gpu_bytes"]      = static_cast<double>(s.gpu_bytes[i]);
            r["resident_bytes"] = static_cast<double>(s.ram_bytes[i] + s.gpu_bytes[i]);
            slots[i] = r;
        }
        t["slots"] = slots;
        return t;
    });
    v.set_function("ground_stats_reset", [this]() { m_ground.reset_stats(); });
    // BL-1246: bake the active body's WHOLE master now (blocking; the pool
    // bakes) and return once it is complete and current against this frame's
    // world, or after `timeout_s` (default 600). Works on both --verify paths;
    // the synchronous one never fills the master by itself. Returns
    // { ok, ready, total, current, ms }. A script that needs the whole master
    // calls this and errors on `not ok` — never a silent poll.
    v.set_function("ground_complete_master", [this](sol::optional<double> timeout_s) {
        const double t = timeout_s.value_or(600.0);
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = std::isfinite(t) && t > 0.0
                     && m_ground.complete_master(m_world, m_ui.active_body, t * 1000.0);
        int ready = 0, total = 0;
        m_ground.master_progress(m_ui.active_body, ready, total);
        sol::table r = m_lua.state().create_table();
        r["ok"]      = ok;
        r["ready"]   = ready;
        r["total"]   = total;
        r["current"] = m_ground.master_current(m_ui.active_body);
        r["ms"]      = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return r;
    });
    // BL-1311: the paint in miniature (ground_layer::bench_paint) — the active
    // body's whole master against a snapshot with every `drop_every`-th
    // installation stripped, then the true one: a first bake and a partial
    // re-bake, timed, with GROUND_PAINT lines per pass. A reading, no
    // assertion. Returns { ok, first_ms, rebake_ms, chunks, moved, dropped }.
    v.set_function("ground_paint_bench", [this](sol::optional<int> drop_every, sol::optional<double> timeout_s) {
        const ground_layer::paint_bench r =
            m_ground.bench_paint(m_world, m_ui.active_body, drop_every.value_or(3),
                                 timeout_s.value_or(1800.0) * 1000.0);
        sol::table t = m_lua.state().create_table();
        t["ok"]        = r.ok;
        t["first_ms"]  = r.first_ms;
        t["rebake_ms"] = r.rebake_ms;
        t["chunks"]    = r.chunks;
        t["moved"]     = r.moved;
        t["dropped"]   = r.dropped;
        return t;
    });
    // A part-baked frame: at most n master chunk bakes per tick (-1 =
    // unlimited, the --verify default) — a first visit caught mid-bake.
    v.set_function("ground_fill_limit", [this](int n) { m_ground.verify_fill_limit = n; });

    // BL-1259 (ground disk cache). A body is named as goto_surface names it
    // ("home", "moon", "inner", ...) or omitted for the active body.
    //
    //   ground_cache()            -> { root, cap, bytes, pending, live, bodies = { {body, bytes,
    //                                raw_bytes, files, pending, resident, pinned}, ... } }
    //   ground_spill([name])      -> { written, skipped } — the body's master to the cache, its RAM
    //                                freed. SYNCHRONOUS on the --verify synchronous path (written on
    //                                this thread, deterministic); queued to the writer on the pool
    //                                path (IO_GROUND_BENCH — the live path, a hitch can be measured).
    //   ground_cache_wait()       -> ms the writer took to go idle.
    //   ground_restore([name])    -> { ok, loaded, rebaked, failed, ms } — every spilled chunk back,
    //                                synchronously (loads; a moved hash or a bad file re-bakes).
    //   ground_master_digest([name]) -> { digest (hex string), chunks } over every READY chunk:
    //                                its master piece and its share of every mip level.
    //   ground_drop([name])       -> drop the master WITHOUT the cache (the re-bake baseline).
    //   ground_cache_corrupt([name]) -> the chunk index whose file was corrupted, or -1.
    //   ground_set_ram_budget(gb) -> the previous budget in GB (the non-home budget; forces a spill).
    //   ground_body_id([name])    -> the body's entity id.
    const auto ground_body = [this](const sol::optional<std::string>& name) {
        return name ? find_body(m_world, *name) : m_ui.active_body;
    };
    v.set_function("ground_body_id", [this, ground_body](sol::optional<std::string> name) {
        return static_cast<double>(ground_body(name));
    });
    v.set_function("ground_cache", [this]() {
        sol::state& lua = m_lua.state();
        const ground_layer::cache_info c = m_ground.cache_snapshot();
        sol::table t = lua.create_table();
        t["root"]    = c.root;
        t["cap"]     = static_cast<double>(c.cap);
        t["bytes"]   = static_cast<double>(c.bytes);
        t["pending"] = c.pending;
        t["live"]    = c.live;
        sol::table bodies = lua.create_table();
        int k = 1;
        for (const ground_layer::cache_body& b : c.bodies)
        {
            sol::table r = lua.create_table();
            r["body"]      = static_cast<double>(b.body);
            r["bytes"]     = static_cast<double>(b.bytes);
            r["raw_bytes"] = static_cast<double>(b.raw_bytes);
            r["files"]     = b.files;
            r["pending"]   = b.pending;
            r["resident"]  = b.resident;
            r["pinned"]    = b.pinned;
            bodies[k++] = r;
        }
        t["bodies"] = bodies;
        return t;
    });
    v.set_function("ground_spill", [this, ground_body](sol::optional<std::string> name) {
        int skipped = 0;
        const int n = m_ground.spill_body(ground_body(name), !ground_layer::pool_path_under_verify(),
                                          &skipped);
        sol::table r = m_lua.state().create_table();
        r["written"] = n;
        r["skipped"] = skipped;
        return r;
    });
    v.set_function("ground_cache_wait", [this]() {
        const auto t0 = std::chrono::steady_clock::now();
        m_ground.wait_cache_idle();
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    });
    v.set_function("ground_restore", [this, ground_body](sol::optional<std::string> name) {
        const ground_layer::restore_result rr = m_ground.restore_body(m_world, ground_body(name), 600000.0);
        sol::table r = m_lua.state().create_table();
        r["ok"]      = rr.ok;
        r["loaded"]  = rr.loaded;
        r["rebaked"] = rr.rebaked;
        r["failed"]  = rr.failed;
        r["ms"]      = rr.ms;
        return r;
    });
    v.set_function("ground_master_digest", [this, ground_body](sol::optional<std::string> name) {
        int n = 0;
        const std::uint64_t d = m_ground.master_digest(ground_body(name), &n);
        char hex[24];
        std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(d));
        sol::table r = m_lua.state().create_table();
        r["digest"] = std::string(hex);
        r["chunks"] = n;
        return r;
    });
    v.set_function("ground_drop", [this, ground_body](sol::optional<std::string> name) {
        m_ground.drop_body(ground_body(name));
    });
    v.set_function("ground_cache_corrupt", [this, ground_body](sol::optional<std::string> name) {
        return m_ground.corrupt_cached_chunk(ground_body(name));
    });
    v.set_function("ground_set_ram_budget", [this](double gb) {
        const double prev = static_cast<double>(m_ground.ram_budget) / 1073741824.0;
        if (std::isfinite(gb))   // a negative value restores the automatic budget
            m_ground.ram_budget = gb >= 0.0 ? static_cast<long long>(gb * 1073741824.0) : -1;
        return prev;
    });
    v.set_function("set_pan",  [this](float x, float y) {
        m_ui.planetary_pan_x = x;
        m_ui.planetary_pan_y = y;
    });
    v.set_function("add_pan",  [this](float dx, float dy) {
        m_ui.planetary_pan_x += dx;
        m_ui.planetary_pan_y += dy;
    });
    // Save / load (BL-536), exposed so a capture script can pay the ~30-45 s
    // cold start ONCE and then open from a snapshot on every later run --
    // which is the development motive that raised the item. `save` returns
    // true on success; `load` returns false rather than throwing when the file
    // is missing or rejected, so a script can branch on "generate or load"
    // in one line:
    //
    //   if not verify.load("golden.iosave") then verify.save("golden.iosave") end
    //
    v.set_function("save", [this](const std::string& path) {
        return save_game_to(path);
    });
    v.set_function("load", [this](const std::string& path) {
        return load_game_from(path);
    });

    // The BL-204 tick-boundary checksum, exposed so a script (or a batch-mode
    // equivalence hunt — how BL-423's restore was proven) can print whether two
    // runs hold the same world without comparing pixels.
    v.set_function("state_hash", [this]() {
        char buf[24];
        std::snprintf(buf, sizeof buf, "%016llX",
                      static_cast<unsigned long long>(
                          m_world.state_hash(m_world.current_day_tick)));
        return std::string(buf);
    });
    v.set_function("capture", [this](const std::string& name) { capture_frame(name); });
    // Render N frames WITHOUT capturing (BL-228). capture() composits exactly one
    // frame, so any UI gated on elapsed dwell — the hover-card delays
    // (0.5 s / 2.5 s, i.e. 30 / 150 frames at the fixed verify step), and anything animated —
    // could never be reached from a script, which is why hover behaviour had no
    // saved check at all. Deterministic: the sim stays paused, so these are pure
    // presentation frames.
    v.set_function("frames", [this](sol::optional<int> n) {
        const int count = std::max(1, n.value_or(1));
        for (int i = 0; i < count; ++i)
            render();
    });

    // Perf-measurement tap (BL-249's instrument, scripted): reset the retained
    // frame window, then dump it as CSV after a scripted pan, so pan cost is
    // measured on the real renderer with the build's real vsync setting rather
    // than eyeballed off the HUD. Not a golden check — no captures involved.
    v.set_function("frame_reset", []() { frame_stats_instance().reset(); });
    // The same retained window, summarised in-process for a script that prints a
    // cost (construction_sites.lua's frame-budget line): mean and worst of the frame
    // BUILD time (the CPU work of the UI pass) and of the whole frame.
    v.set_function("frame_summary", [this]() {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        const ui::frame_stats& fs = frame_stats_instance();
        double build_sum = 0.0, build_max = 0.0, total_sum = 0.0, total_max = 0.0;
        for (std::size_t i = 0; i < fs.count(); ++i)
        {
            const ui::frame_sample& s = fs.sample(i);
            build_sum += s.build_ms;
            total_sum += s.total_ms;
            build_max = std::max(build_max, static_cast<double>(s.build_ms));
            total_max = std::max(total_max, static_cast<double>(s.total_ms));
        }
        const double n = fs.count() > 0 ? static_cast<double>(fs.count()) : 1.0;
        out["frames"]     = static_cast<int>(fs.count());
        out["build_mean"] = build_sum / n;
        out["build_max"]  = build_max;
        out["total_mean"] = total_sum / n;
        out["total_max"]  = total_max;
        return out;
    });
    v.set_function("frame_csv", [](const std::string& out_path) {
        const ui::frame_stats& fs = frame_stats_instance();
        std::ofstream f(out_path);
        f << "total_ms,build_ms,submit_ms,present_ms,other_ms,work_ms,"
             "vertices,draw_cmds\n";
        for (std::size_t i = 0; i < fs.count(); ++i)
        {
            const ui::frame_sample& s = fs.sample(i);
            f << s.total_ms << ',' << s.build_ms << ',' << s.submit_ms << ','
              << s.present_ms << ',' << s.other_ms() << ',' << s.work_ms() << ','
              << s.vertices << ',' << s.draw_cmds << '\n';
        }
    });
    // Resize the live window mid-script, so a perf run can measure at the real
    // interactive resolution instead of the fixed verify capture size.
    //
    // COORDINATE SPACE (BL-904). `click(x, y)` feeds x/y straight into
    // io.AddMousePosEvent, which ImGui reads against io.DisplaySize -- and
    // DisplaySize tracks the SDL window's LOGICAL size every frame
    // (ImGui_ImplSDL3_NewFrame calls SDL_GetWindowSize, not the pixel size), the
    // same logical size `capture_frame` reads pixels back at. So a click
    // coordinate and a coordinate read off a capture ARE the same space, once
    // this call has actually taken effect -- SDL_SyncWindow above blocks until
    // it has. The one place they can appear to differ is the STARTUP log line
    // ("Display: window WxH...", app.cpp), which fires once at app construction
    // BEFORE any verify script's window() call runs; it is not a second
    // coordinate space, only an earlier size.
    v.set_function("window", [this](int w, int h) {
        SDL_SetWindowSize(m_window, w, h);
        SDL_SyncWindow(m_window);
    });

    // BL-061: scriptable cursor override — sets the app-owned mouse source so a
    // verify script can place the cursor at an exact screen position and trigger
    // hover highlights deterministically, without the OS cursor leaking into goldens.
    v.set_function("mouse", [this](float x, float y) {
        m_ui.mouse = {x, y, true};
    });
    // Convenience: position the cursor over a specific tile (col, row) — the
    // Planetary canvas computes the screen centre of that tile on its next draw,
    // so this is a best-effort "close enough to trigger hover" helper.
    v.set_function("hover_tile", [this](int col, int row) {
        // Request a centre-on-tile so the canvas knows the tile's screen position,
        // then place the mouse at approximately the grid centre. The canvas
        // corrects hover on the following frame once it knows the real position.
        m_ui.planetary_center_pending = true;
        m_ui.planetary_center_col     = col;
        m_ui.planetary_center_row     = row;
        // Approximate screen position: place mouse near the canvas centre so the
        // canvas' per-tile hit-test resolves it after the centre pan settles.
        m_ui.mouse = {ImGui::GetIO().DisplaySize.x * 0.5f,
                      ImGui::GetIO().DisplaySize.y * 0.5f, true};
    });

    // --- Click injection (BL-521) -------------------------------------------
    // The API above this line only WRITES state; these PRESS. A scripted check can
    // now perform the gesture a player performs and capture what it produced, so a
    // "live" requirement no longer has to wait on a human. Each of these renders
    // its own frames and returns with the gesture complete — a following
    // capture()/shot() shows the result, with no settle dance of the caller's own.
    //
    // Every one takes a screen position or a grid coordinate. None takes, returns
    // or exposes tile internals: the standing rule (no individual tile data in
    // Lua) is unaffected — click_tile below hands the canvas a (col,row) exactly
    // as center_tile and select_tile already do, and gets back nothing but "did it
    // land".

    // Move the synthetic cursor and dwell there for `frames` frames. The dwell is
    // the point: the hover card appears at 30 frames and sticks at 150 (the fixed
    // 1/60 s verify clock), so hover behaviour is reachable by COUNT, never by
    // sleeping. Equivalent to mouse() + frames(), except that it also moves
    // ImGui's own cursor, so panels and buttons hover too — not just canvases.
    v.set_function("hover", [this](float x, float y, sol::optional<int> frames) {
        inject_move(x, y, frames.value_or(1));
    });

    // A full press+release at a screen position, through the real input path.
    // Button: "left" (default), "right", "middle".
    v.set_function("click", [this](float x, float y, sol::optional<std::string> button) {
        inject_pointer(x, y, mouse_button_from_name(button.value_or("left")), 1);
    });

    // Two press+release pairs that ImGui is FORCED to read as one double-click
    // (see inject_pointer). This is the descend gesture on the Solar and
    // Circumplanetary canvases, which is otherwise reachable only by a human.
    v.set_function("double_click", [this](float x, float y, sol::optional<std::string> button) {
        inject_pointer(x, y, mouse_button_from_name(button.value_or("left")), 2);
    });

    // Click the Planetary tile at (col, row) — the gesture BL-511's province
    // selection is made of, and the one that had no headless equivalent.
    //
    // It centres the tile first and clicks the canvas centre, because the canvas
    // is the only honest source for "the screen point that is tile (col,row)": it
    // publishes that point (planetary_center_screen) at the moment it applies the
    // pan, so the harness never re-derives title_h / hex_size / pan in Lua. The
    // view therefore MOVES — that is a real pan, and a capture after this call
    // shows the tile centred. Use click(x, y) where the framing must not change.
    //
    // Returns false (clicking nothing) when the Planetary canvas is not the
    // primary rung, or when it has not yet resolved the request.
    v.set_function("click_tile", [this](int col, int row, sol::optional<std::string> button) -> bool {
        const ImVec2 p = resolve_tile_screen(col, row);
        if (p.x < 0.0f)
            return false;
        inject_pointer(p.x, p.y, mouse_button_from_name(button.value_or("left")), 1);
        return true;
    });

    // The screen point that IS tile (col, row), for a script that wants to hover
    // it, click it twice, or click a few pixels off it. Same centring caveat as
    // click_tile: asking MOVES the view. Returns { ok, x, y }; ok = false when the
    // Planetary canvas is not the primary rung / the request did not resolve.
    v.set_function("tile_screen", [this](int col, int row) {
        sol::state&  st = m_lua.state();
        const ImVec2 p  = resolve_tile_screen(col, row);
        sol::table out = st.create_table();
        out["ok"] = (p.x >= 0.0f);
        out["x"]  = p.x;
        out["y"]  = p.y;
        return out;
    });

    // WHERE a good is deposited on the active body — one tile, as coordinates.
    //
    // A DELIBERATE, RULED NARROWING of "do not expose individual tile data to
    // Lua" (Ben, 2026-08-28, answering NR-698). The rule stands; this is the one
    // hole cut in it, and the shape of the hole is the whole point:
    //
    //   * It returns a POSITION and nothing else. Not the deposit's magnitude,
    //     not terrain, not habitability, not ownership — a script learns where to
    //     put the cursor and learns nothing about what is there.
    //   * It returns ONE tile, the first in raster order. There is no enumeration
    //     and no count, so it cannot be walked into a map of the resource field.
    //   * It is scoped to the ACTIVE BODY, which the script already chose.
    //
    // WHY IT HAD TO EXIST. The Resource lens's deposit pivot is only reachable by
    // pressing ground that carries the selected good, and a script had no way to
    // find such ground — so the deposit half of every lens check either swept
    // blindly and reported a miss, or asserted nothing. NR-698 sat open through
    // three waves for exactly this. A check that cannot aim is not a check.
    //
    // Verify-only by construction: this whole API is bound behind --verify.
    v.set_function("find_deposit_tile", [this](const std::string& name) {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        out["ok"] = false;

        const resource_type rt = resource_from_name(name);
        const auto ri = static_cast<std::size_t>(rt);

        // RASTER ORDER, not w.tiles iteration order: the tile map is unordered, so
        // "the first tile carrying iron" would otherwise depend on hash layout and
        // the check would aim somewhere new on an unrelated change.
        const auto bit = m_world.bodies.find(m_ui.active_body);
        if (bit == m_world.bodies.end())
            return out;
        const body_component& body = bit->second;

        int best_col = -1, best_row = -1;
        std::size_t best_key = static_cast<std::size_t>(-1);
        for (const auto& [id, tile] : m_world.tiles)
        {
            if (tile.body != m_ui.active_body)
                continue;
            if (ri >= std::size(tile.resource_deposit)
                || tile.resource_deposit[ri] <= 0.0f)
                continue;
            const std::size_t key =
                static_cast<std::size_t>(tile.grid_y) * static_cast<std::size_t>(body.grid_width)
                + static_cast<std::size_t>(tile.grid_x);
            if (key < best_key)
            {
                best_key = key;
                best_col = tile.grid_x;
                best_row = tile.grid_y;
            }
        }
        if (best_col < 0)
            return out;   // the body carries none — the caller must say so, not pass

        out["ok"]  = true;
        out["x"]   = best_col;
        out["y"]   = best_row;
        return out;
    });

    // What the canvas's own hit-test currently resolves under the synthetic
    // cursor, as ids only — the province the last click would land on, and
    // whether anything is selected. The ASSERTION half of a live check: a capture
    // shows a card, this proves the click chose the subject the script meant.
    // Ids, not contents; no tile data crosses the seam.
    // The Logistics lens's KEY figures (BL-1843; LOGISTICS.md § Rules a cut keeps, 6:
    // "Surfaced"): the player nation's haul bill exactly as the key prints it - planned and
    // charged credits, buildings billed, and how many idled unpaid or with no route - plus
    // the depot levels it counts on this body. A nation total, never a tile's - the
    // standing rule on tile data is untouched. Zeros (and known=false) off the lens.
    v.set_function("throughput_key", [this]() {
        sol::table out = m_lua.state().create_table();
        out["known"]    = m_ui.lp_player_known;
        out["ready"]    = m_ui.lp_bill_ready;   // false before the first economy tick bills
        out["bill"]     = m_ui.lp_player_bill;
        out["charged"]  = m_ui.lp_player_charged;
        out["billed"]   = m_ui.lp_player_billed;
        out["unpaid"]   = m_ui.lp_player_unpaid;
        out["no_route"] = m_ui.lp_player_no_route;
        out["depots"]   = m_ui.lp_player_depots;
        out["marks"]    = static_cast<int>(m_ui.lp_anchors.size());
        return out;
    });

    // The Logistics lens's ROADS (BL-1843; LENSES.md § Logistics lens: "each road tile of
    // the player's nation coloured by its summed depot bonus, greener for more"): a census
    // of the colour the canvas draws, as COUNTS and TOTALS over the player nation's road
    // tiles on the active body - never a tile's position or figure, so the standing rule
    // on tile data is untouched. `stop1..stop4` count the ramp's stops (+50%, +100%,
    // +150%, +200% and more); `uncovered` the roads no depot covers. Zeros off the lens.
    v.set_function("logistics_roads", [this]() {
        sol::table out = m_lua.state().create_table();
        int roads = 0, covered = 0, uncovered = 0, ground = 0, rail = 0;
        int stop[4] = {0, 0, 0, 0};
        double bonus_sum = 0.0, bonus_max = 0.0;
        const std::size_t n = std::min(m_ui.lp_on_road.size(), m_ui.lp_bonus.size());
        for (std::size_t i = 0; i < n; ++i)
        {
            const float b = m_ui.lp_bonus[i];
            if (b < 0.0f)
                continue; // not the player nation's ground
            if (m_ui.lp_on_road[i] == 0)
            {
                ++ground;
                continue;
            }
            ++roads;
            if (!(b > 0.0f))
            {
                ++uncovered;
                continue;
            }
            ++covered;
            bonus_sum += b;
            bonus_max  = std::max(bonus_max, static_cast<double>(b));
            const int s = std::clamp(static_cast<int>(std::lround(b / 0.5f)) - 1, 0, 3);
            ++stop[s];
        }
        for (const std::uint8_t t : m_ui.lp_track)
            if (t != 0)
                ++rail;
        out["roads"]     = roads;      // the player nation's road tiles the lens colours
        out["covered"]   = covered;    // of them, covered by some depot
        out["uncovered"] = uncovered;  // of them, no depot covers it: the pale ash
        out["stop1"] = stop[0]; out["stop2"] = stop[1]; out["stop3"] = stop[2]; out["stop4"] = stop[3];
        out["bonus_sum"] = bonus_sum;  // summed over the covered roads
        out["bonus_max"] = bonus_max;
        out["ground"]    = ground;     // the nation's other (non-road) tiles
        out["rail"]      = rail;       // track cells the lens draws (none under Road)
        // BL-1732: the network view and its toggle's press centres (chrome positions).
        out["network_view"] = static_cast<int>(m_ui.lp_network_view);
        out["view_both_x"] = m_ui.lp_view_press[0].x; out["view_both_y"] = m_ui.lp_view_press[0].y;
        out["view_rail_x"] = m_ui.lp_view_press[1].x; out["view_rail_y"] = m_ui.lp_view_press[1].y;
        out["view_road_x"] = m_ui.lp_view_press[2].x; out["view_road_y"] = m_ui.lp_view_press[2].y;
        out["anchors"]      = static_cast<int>(m_ui.lp_anchors.size());
        // BL-1456: the off-road dashes - COUNTS ONLY, no position crosses the seam.
        // `dashes` / `dashes_red` are the player units the lens joins to a road (red:
        // past their reach); `dashes_drawn` / `dashes_red_drawn` what the canvas
        // stroked last frame, one per visible wrap copy.
        int dashes_red = 0;
        for (const auto& d : m_ui.lp_dashes)
            if (d.red) ++dashes_red;
        out["dashes"]           = static_cast<int>(m_ui.lp_dashes.size());
        out["dashes_red"]       = dashes_red;
        out["dashes_drawn"]     = m_ui.lp_dashes_drawn;
        out["dashes_red_drawn"] = m_ui.lp_dashes_red_drawn;
        return out;
    });

    // BL-1456: ONE UNIT'S DASH, by unit id - whether the lens joins it to a road, in
    // which rhythm (past its roads), whether its colour is a forecast, the share it is
    // coloured by, and how many wrap copies the canvas stroked last frame. Flags, a
    // share and a count: no position crosses the seam (the census rule above).
    v.set_function("logistics_dash", [this](unsigned unit) {
        sol::table out = m_lua.state().create_table();
        out["exists"] = false;
        for (const auto& d : m_ui.lp_dashes)
            if (d.unit == static_cast<entity_id>(unit))
            {
                out["exists"]   = true;
                out["past"]     = d.red;
                out["forecast"] = d.forecast;
                out["share"]    = d.t;
                out["drawn"]    = d.drawn;
                break;
            }
        return out;
    });

    // The capital star (Ben, 2026-10-25): what the Planetary canvas drew last frame -
    // a count of stars (one per visible wrap copy) and whether the player's was one.
    v.set_function("capital_stars", [this]() {
        sol::table out = m_lua.state().create_table();
        out["drawn"]  = m_ui.capital_stars_drawn;
        out["player"] = m_ui.capital_star_player;
        // Where the player nation's capital is, so a capture can aim at its star: the
        // nation's seat is public (the star marks it on the map), a position and no
        // tile data. has_capital false = the nation names no capital tile.
        const entity_id pn = viewing_nation(m_world);
        out["player_nation"] = static_cast<unsigned>(pn);
        out["has_capital"]   = false;
        if (const auto nit = m_world.nations.find(pn); nit != m_world.nations.end())
            if (const auto tit = m_world.tiles.find(nit->second.capital_tile); tit != m_world.tiles.end())
            {
                out["has_capital"] = true;
                out["body"] = static_cast<unsigned>(tit->second.body);
                out["x"]    = tit->second.grid_x;
                out["y"]    = tit->second.grid_y;
            }
        return out;
    });

    v.set_function("pointer_target", [this]() {
        sol::state& st = m_lua.state();
        sol::table  out = st.create_table();
        out["hovered_province"]  = static_cast<unsigned int>(m_ui.hovered_province);
        out["selected_province"] = static_cast<unsigned int>(m_ui.selected_province);
        out["has_selection"]     = (m_ui.selected_entity != null_entity);
        // WHAT is selected, not merely whether (added at Sprint 17b's integration).
        // `has_selection` cannot tell a nation from a building, and a structure
        // press and a marker press both clear the province mirror — so a check on
        // structure-grain selection (BL-601, and BL-603 after it) could assert the
        // side effect and never the subject. Exposed as the same word the Selection
        // element renders, so a script asserts on what the player reads.
        {
            const char* k = "none";
            switch (ui::selection_kind_of(m_world, m_ui.selected_entity))
            {
            case ui::selection_kind::body:        k = "body";        break;
            case ui::selection_kind::tile:        k = "tile";        break;
            case ui::selection_kind::building:    k = "building";    break;
            case ui::selection_kind::market:      k = "market";      break;
            case ui::selection_kind::unit:        k = "unit";        break;
            case ui::selection_kind::nation:      k = "nation";      break;
            case ui::selection_kind::corporation: k = "corporation"; break;
            case ui::selection_kind::wing:        k = "wing";        break; // BL-1450
            case ui::selection_kind::ship:        k = "ship";        break; // BL-1534
            case ui::selection_kind::space_asset: k = "space_asset"; break; // BL-1590
            case ui::selection_kind::space_unit:  k = "space_unit";  break; // BL-1609
            default:                              k = "none";        break;
            }
            // BL-1427: a front is a fourth non-entity channel; the band draws it
            // when it is set, so the word the script asserts on is the card's.
            if (m_ui.has_front_selection())
                k = "front";
            out["selection_kind"] = std::string(k);
        }
        // BL-1427 (fronts): whether the pointer is on one of the player's front
        // lines, and how many the canvas drew. UI state: booleans and a count —
        // no key, no tile, nothing a sweep could turn into a territory map.
        out["hovered_front"] = (m_ui.hovered_front_key != null_entity);
        out["fronts_drawn"]  = m_ui.fronts_drawn;
        // Ben, 2026-10-27 (unit counter hover and group): the KIND the pointer
        // resolved to (the hover pass's answer, so a script can aim at a counter
        // without being told where one is), and whether the band shows the
        // selected unit's group. UI state, no tile data.
        {
            const char* k = "none";
            switch (ui::selection_kind_of(m_world, m_ui.hovered_entity))
            {
            case ui::selection_kind::tile:     k = "tile";     break;
            case ui::selection_kind::building: k = "building"; break;
            case ui::selection_kind::unit:     k = "unit";     break;
            case ui::selection_kind::wing:     k = "wing";     break; // BL-1450: a wing marker
            case ui::selection_kind::ship:     k = "ship";     break; // BL-1534: a ship marker
            default:                           k = "none";     break;
            }
            out["hovered_kind"] = std::string(k);
            out["unit_group"]   = m_ui.selection_unit_group;
        }
        // BL-1443 (right-click orders): what a right-click on the hovered tile would
        // order — the canvas preview's own word — whether the declare confirm is up,
        // and the status line the last press wrote. UI state, no tile data.
        {
            static const char* k_order[] = { "none", "move", "attack", "declare" };
            const int ok = m_ui.unit_order_hover;
            out["unit_order"]     = std::string((ok >= 0 && ok <= 3) ? k_order[ok] : "none");
            // The declare-and-attack opens the Diplomacy ledger's declaration with
            // the attack attached (ledgers/diplomacy.md § The declaration); the old
            // one-line confirm retired, and this key names its successor.
            out["order_confirm"]  = (m_ui.diplomacy.declare_target != null_entity
                                     && !m_ui.diplomacy.attack_units.empty());
            out["status_message"] = m_ui.construction.last_message;
        }
        // THE TWO NON-ENTITY STRUCTURE CHANNELS (BL-664). `selection_kind` above
        // reports only what travels in `selected_entity`, and a deposit and a
        // plate deliberately do not (BL-659/BL-660, Ben's option A) — so a check
        // on either pivot could assert the side effect (a panel opened) and never
        // the subject (which deposit, which plate). These close that gap.
        //
        // `hovered_structure_kind` is the hover half, and it is what makes the
        // one-tier rule checkable at all: it says WHAT the active lens resolved
        // this ground to, including the answer "nothing", which is the whole
        // content of rule 3.
        //
        // THIS EXPOSES UI STATE, NOT TILE DATA. The standing rule is "do not
        // expose individual tile data to Lua", and nothing here lets a script ask
        // which tiles carry a resource — it can only read what the pointer it
        // already moved resolved to. NR-698's question (a script cannot FIND a
        // tile carrying resource X) is untouched and still open.
        {
            const char* k = "none";
            switch (m_ui.hovered_structure_kind)
            {
            case structure_kind::nation:      k = "nation";      break;
            case structure_kind::market:      k = "market";      break;
            case structure_kind::deposit:     k = "deposit";     break;
            case structure_kind::plate:       k = "plate";       break;
            case structure_kind::ground:      k = "ground";      break;
            default:                              k = "none";        break;
            }
            out["hovered_structure_kind"] = std::string(k);
        }
        // The structure's IDENTITY is deliberately not published on the hover
        // channel. `hovered_structure` under the Continent lens is
        // `plate_id + 1` for whatever tile the pointer is over, so a script
        // sweeping the pointer could reconstruct the plate map tile by tile --
        // individual tile generation data crossing the Lua seam, which is the
        // thing the standing rule forbids. The KIND is enough for every
        // assertion this seam exists to support, and it names no tile.
        out["selected_deposit_resource"] = m_ui.selected_deposit_resource;
        out["selected_plate"]            = m_ui.selected_plate;

        // BL-469: the battle selection is a third channel into the same element,
        // so the assertion half needs it too — without these every expect() about
        // a battle card would be a proxy for something else.
        out["selected_battle_province"] = static_cast<unsigned int>(m_ui.selected_battle_province);
        out["selected_battle_attacker"] = static_cast<unsigned int>(m_ui.selected_battle_attacker);
        out["selected_battle_defender"] = static_cast<unsigned int>(m_ui.selected_battle_defender);
        // The hover half of the same seam: dwell is reached by frame COUNT
        // (hover(x, y, frames)), and these say whether the glance card came up
        // and whether it has stuck. Booleans, not contents.
        // Which fold-out ledger is open (BL-603's other half: a structure click
        // must OPEN its ledger, not merely select the thing). One string rather
        // than a flag per panel, because the column shows one at a time.
        {
            const char* panel = "none";
            if (m_ui.show_market_ledger)           panel = "market";
            else if (m_ui.show_balance_ledger)     panel = "balance";
            // `show_corporation_panel` is the Nation overview (rail slot 1); the
            // all-corporations table it was once confused with retired (BL-1406).
            else if (m_ui.show_corporation_panel)  panel = "corporation";
            else if (m_ui.show_construction_panel) panel = "construction";
            else if (m_ui.show_tile_ledger)        panel = "tile";
            // Convoys (BL-689), and the three tail surfaces that had no name here
            // at all. The gap mattered the moment BL-689 renumbered seven slots:
            // a slot->surface check can only assert what this chain can name, so
            // an unnamed surface is a slot the renumber check cannot cover
            // (NR-716 is exactly this blindness one level up).
            else if (m_ui.show_convoys_ledger)      panel = "convoys";
            else if (m_ui.show_military_ledger)     panel = "military"; // slot 7
            else if (m_ui.show_diplomacy_ledger)    panel = "diplomacy"; // slot 8
            else if (m_ui.show_space_ledger)        panel = "space";     // slot 9
            else if (m_ui.show_generation_ledger)   panel = "generation_ledger";
            else if (m_ui.show_decision_feed)       panel = "decisions";
            else if (m_ui.show_strategy_readout)    panel = "strategy";
            else if (m_ui.show_tech_tree)           panel = "tech_tree";
            out["open_panel"] = std::string(panel);
        }
        out["hover_card"]        = (m_ui.hover_card_entity != null_entity);
        out["hover_card_stuck"]  = m_ui.hover_card_stuck;
        out["x"]                 = m_pointer_x;
        out["y"]                 = m_pointer_y;
        return out;
    });

    // Drive the economy headlessly: run N economy ticks (production → market →
    // budget) so a capture shows live, populated data. The durable way to reach
    // a world with goods produced, orders cleared and budgets settled.
    //
    // It opens NOTHING. It once force-opened a panel as a side effect, which
    // every calling script then had to close again on its next line; the panel
    // is gone and so is the side effect. A script that wants a surface on screen
    // opens it itself with show_panel.
    v.set_function("econ_step", [this](sol::optional<int> n) {
        const int steps = n.value_or(1);
        for (int i = 0; i < steps; ++i)
        {
            // Advance the day tick with the step. The interactive loop maintains
            // this from sim_loop (app.cpp), but --verify drives step_economy
            // directly with the sim paused, so without this the field stays 0 for
            // the whole session — and anything stamped on it (the BL-362 caches,
            // economy_system's own per-tick bookkeeping) silently never
            // invalidates, freezing derived values across every capture.
            ++m_world.current_day_tick;
            step_economy();
            // Heartbeat: a Debug econ tick runs seconds; without this the
            // window is hang-declared mid-script (see the run header above).
            SDL_PumpEvents();
        }
    });

    // BL-1453 (NR-587's shape): STEP DAYS, not quarters. One econ_step is a whole
    // quarter, ninety days, and a battle opens and closes inside it, so a capture
    // could never see one live. This walks @p n days (default 1) through the SAME
    // path the app's day loop uses - advance_quarter_to, construction's day then the
    // military's, stamped off military_quarter_day_base(m_econ_steps) - and posts the
    // day's battle dispatches to the Field channel as the day loop does. A day that
    // would pass the quarter's end first closes it with one economy step, exactly as
    // econ_step would. Returns the days advanced; reveals nothing the screen does not.
    // Verify-only, bound behind --verify.
    v.set_function("day_step", [this](sol::optional<int> n) {
        const int days = std::clamp(n.value_or(1), 0, 3650);
        int advanced = 0;
        for (int i = 0; i < days; ++i)
        {
            if (m_world.construction_quarter_day >= k_construction_quarter_days)
                step_economy(); // closes the quarter, as econ_step does
            // A day passes, as the live loop's day tick does (BL-1453 cold review).
            ++m_world.current_day_tick;
            std::vector<battle_dispatch> day_dispatches; // BL-1750: as the day loop hands them on
            std::vector<rocket_loss>     day_losses;
            advanced += advance_quarter_to(m_world, m_registry, m_world.construction_quarter_day + 1,
                                           military_quarter_day_base(static_cast<int>(m_econ_steps)),
                                           &day_dispatches, &day_losses);
            ui::battle_viewer_note_dispatches(m_ui, day_dispatches);
            ui::note_rocket_losses(m_world, day_losses, m_ui); // BL-1925
            SDL_PumpEvents(); // heartbeat, as econ_step's
        }
        // The clock walks with the days (BL-1791): the save's envelope and the time
        // panel read the sim loop's day tick, not the world's, so a script that ran a
        // year and saved opened a year early. Speed stays as it is.
        {
            const uint64_t d0 = m_sim_loop.day_tick();
            const uint64_t d1 = d0 + static_cast<uint64_t>(advanced);
            const uint64_t e  = static_cast<uint64_t>(sim_loop::econ_tick_days);
            m_sim_loop.restore(m_sim_loop.sim_tick() + static_cast<uint64_t>(advanced) * sim_loop::sim_ticks_per_day,
                               d1, m_sim_loop.econ_tick() + (d1 / e - d0 / e),
                               m_sim_loop.elapsed_days() + advanced, m_sim_loop.speed());
        }
        return advanced;
    });

    // BL-1406: FOLD THE VERIFY WORLD TO GROUND, as every campaign start does
    // (finish_campaign_world -> fold_to_ground). The --verify world is laid
    // unsearched and is NOT folded, so without this no capture can show the
    // surfaces as they read in play - the player acting as its NATION (header
    // treasury, Nation overview, own-ground gates). A staging call: it runs the
    // world's own fold, verbatim, and reports what it did plus who the player
    // now acts as. Verify-only, bound behind --verify.
    v.set_function("fold_world", [this]() {
        const fold_report r = fold_to_ground(m_world);
        print_fold(r);
        sol::table out = m_lua.state().create_table();
        out["buildings_folded"] = r.buildings_folded;
        out["units_reowned"]    = r.units_reowned;
        out["folded"]           = true; // BL-1407: every building is a nation's
        out["actor"]            = static_cast<unsigned int>(viewing_seat(m_world));
        out["nation"]           = static_cast<unsigned int>(viewing_nation(m_world));
        const float* purse      = purse_of(m_world, viewing_seat(m_world));
        out["treasury"]         = purse != nullptr ? static_cast<double>(*purse) : 0.0;
        m_ground.touch(); // ownership moved: the ground's owner washes re-bake
        return out;
    });

    // Open/close a ledger panel by name, so a script can put a surface on screen
    // without a click, or clear the column before a canvas capture. Unknown names
    // are ignored.
    // Re-enter (or leave) the main menu so a verify script can capture the launch
    // screen — the harness otherwise starts past it, in-game.
    v.set_function("show_menu", [this](bool on) {
        m_screen = on ? app_screen::menu : app_screen::in_game;
    });
    // Which screen the app is on: "menu", "generating" (the wizard),
    // "building" (the loading bar), "painting_ground" (the texture bake) or
    // "in_game" (BL-1901: the retired seat screen's "choosing_seat" is gone). Lets a script
    // that PRESSES a menu button (quick_start.lua) see where the press led.
    v.set_function("screen", [this]() -> std::string {
        switch (m_screen)
        {
        case app_screen::menu:          return "menu";
        case app_screen::generating:    return "generating";
        case app_screen::building:      return "building";
        case app_screen::painting_ground: return "painting_ground";
        case app_screen::in_game:       return "in_game";
        }
        return "unknown";
    });
    // Stand the harness where the interactive run stands before its menu: a
    // person is at the keyboard (a build draws its seat early, with a fresh
    // draw seed, and previews it -- BL-1901), and scripts/init.lua is loaded, as run()
    // loads it first -- the landing's presentation half reads `config` from it
    // (the autostart path makes the same load for the same reason).
    // quick_start.lua needs the person's path from a real menu press.
    v.set_function("as_interactive", [this]() {
        m_lua.load("scripts/init.lua");
        m_seat_draw_early = true; // BL-1901: the interactive path draws its seat early
    });

    // Enter (or leave) the BL-167 New World wizard so a script can capture it. It
    // opens on the LAST round, fully populated: the wizard is a walk, and a frame
    // taken part-way along it depends on which preferences a script happened to have
    // set. The final round is the only one that closes the whole chain, so it is the
    // one that diffs stably against a golden.
    // Rebuild the world on a specific seed.
    //
    // Some checks need a world with a particular PROPERTY, not just any world —
    // recipe_workforce.lua needs the player to own a processing facility, which
    // corporation generation only produces on some seeds. Pinning the seed makes
    // such a check deterministic and honest, rather than silently skipping when
    // the default world happens not to oblige.
    //
    // Use sparingly: a check that pins a seed is testing one world, so anything
    // that should hold for EVERY world belongs in a headless harness instead.
    // Optional @p epoch: the calendar year play opens on (world_params::epoch_year,
    // what --epoch sets for a new interactive world). It names the calendar only;
    // a scenario script that saves a world for live play (space_playtest.lua) is
    // the reader. A year outside --epoch's band, or 0, is ignored.
    v.set_function("new_world", [this](unsigned seed, sol::optional<long long> epoch) {
        world_params p = m_active_world_params;
        p.seed = static_cast<uint32_t>(seed);
        if (epoch && *epoch != 0 && *epoch >= -100000 && *epoch <= 100000)
            p.epoch_year = *epoch;
        // REBUILT, NOT REUSED (BL-1092's overrun capture found it): since
        // BL-1085 `setup_world` generates only when no world is held, so on a
        // verify run -- which always holds one -- this call silently kept the
        // reference world and re-seated its presentation (seat_pick.lua's two
        // "different seeds" were one world; state_hash read the same before
        // and after). The world is released here first, so the seed the
        // script named is the world it gets. THE WIZARD FOLLOWS IT: the
        // lapse rounds raster the report's regions over the wizard's own
        // packed surface, built from the PENDING params (`refresh_wizard_
        // preview`), so a round adopted after this call was drawing the new
        // world's peoples over the reference world's coastline -- measured
        // 2026-09-25 as ~80% of kin arrows "over water" on two library seeds
        // and 0% on seed 0. The pending descriptor is the new world's now,
        // and the next wizard frame rebuilds its surface and names from it.
        m_world = world{};
        setup_world(p);
        load_economy();
        verify_lay_roster(); // BL-1281: the roster run_verify lays, so the seat has majors
        m_pending_world_params = p;
        m_wiz_dirty            = true;
    });

    v.set_function("show_generation", [this](bool on) {
        m_screen    = on ? app_screen::generating : app_screen::in_game;
        m_wiz_round = wizard_round_count - 1;
        m_wiz_quick_start = false;
        m_wiz_dirty = true;
    });

    // --- BL-1901: the seat is drawn at random (STARTUP.md § The seat) -------
    //
    // The nation selection screen is retired (Ben, 2026-12-11: "Always random,
    // pick screen retired"), and with it every binding that drove it
    // (show_seat_screen, seat_hover, seat_brief, seat_back, seat_confirm,
    // seat_spectate, seat_state, seat_history_link, seat_history,
    // seat_revolutions). A script that still calls one fails loudly on the nil
    // call rather than testing a surface that no longer exists. What stays is
    // the seat as a game act (take_seat, with its candidate reads) and what the
    // drawn nation's preview shows.

    // Rank the majors over the current world (rank_spawn_candidates, nobody
    // seated): (major count, majors clearing the floor, player nation).
    v.set_function("seat_rank", [this]() {
        m_seat_result = rank_spawn_candidates(m_world, m_landscape_winner_score);
        const std::vector<seat_major> majors = seat_majors();
        int clear = 0;
        for (const seat_major& m : majors)
            if (m_seat_result.candidates[static_cast<std::size_t>(m.candidate)].shortlisted) ++clear;
        return std::make_tuple(static_cast<int>(majors.size()), clear,
                               static_cast<long long>(viewing_seat(m_world)));
    });
    // Major row @p row's NATION id (the ranking's order) and whether the floor
    // marked it. Ranks first when nothing is ranked yet.
    v.set_function("seat_candidate", [this](int row) {
        if (m_seat_result.candidates.empty())
            m_seat_result = rank_spawn_candidates(m_world, m_landscape_winner_score);
        const std::vector<seat_major> majors = seat_majors();
        if (row < 0 || row >= static_cast<int>(majors.size()))
            return std::make_tuple(-1LL, false);
        const seat_major& m = majors[static_cast<std::size_t>(row)];
        return std::make_tuple(static_cast<long long>(m.nation),
                               !m_seat_result.candidates[static_cast<std::size_t>(m.candidate)].shortlisted);
    });
    // Major row @p row's champion (BL-1407: the nation itself) -- or -1.
    v.set_function("seat_champion", [this](int row) -> long long {
        if (m_seat_result.candidates.empty())
            m_seat_result = rank_spawn_candidates(m_world, m_landscape_winner_score);
        const std::vector<seat_major> majors = seat_majors();
        if (row < 0 || row >= static_cast<int>(majors.size()))
            return -1;
        return static_cast<long long>(majors[static_cast<std::size_t>(row)].champion);
    });
    // The lowest-id background firm (a company), or 0 — the id a script offers
    // take_seat to prove a corporation id is never a seat.
    v.set_function("seat_background_firm", [this]() -> long long {
        // BL-1407: no firm exists; 0 (the script reads it as "none to offer").
        return 0LL;
    });
    // BL-1281: the lowest-id MINOR nation (no champion), or 0 — the id a script
    // offers take_seat to prove a minor cannot be played.
    v.set_function("seat_minor_nation", [this]() -> long long {
        if (m_seat_result.candidates.empty())
            m_seat_result = rank_spawn_candidates(m_world, m_landscape_winner_score);
        const std::vector<seat_major> majors = seat_majors();
        entity_id best = null_entity;
        for (const auto& [id, nat] : m_world.nations)
        {
            (void)nat;
            bool major = false;
            for (const seat_major& m : majors) if (m.nation == id) major = true;
            if (!major && (best == null_entity || id < best))
                best = id;
        }
        return static_cast<long long>(best);
    });
    // The pre-play seat as `--seat` takes it: rank, then take_seat_pick on a
    // MAJOR NATION id (BL-1281). Validated as untrusted (the id is range-checked
    // here, the major check is take_seat_pick's). Returns the result name.
    v.set_function("take_seat", [this](double id) -> std::string {
        if (!(id >= 1.0) || id > static_cast<double>(std::numeric_limits<entity_id>::max())
            || id != static_cast<double>(static_cast<long long>(id)))
            return "rejected_invalid";
        // Always re-ranked: a script may have rebuilt the world (new_world) since
        // any earlier ranking, and a stale list would offer another world's firms.
        m_seat_result = rank_spawn_candidates(m_world, m_landscape_winner_score);
        const corp_command_result r = take_seat_pick(static_cast<entity_id>(id));
        if (r == corp_command_result::applied)
        {
            m_seat_draw_kind = seat_draw_pinned;
            m_seat_draw_seed = 0;
        }
        return r == corp_command_result::applied          ? "applied"
             : r == corp_command_result::rejected_no_corp ? "rejected_no_corp"
                                                          : "rejected_invalid";
    });
    // How this campaign's seat was taken: (draw seed, kind name). The kind names
    // are save_game.hpp's seat_draw_* values.
    v.set_function("seat_draw", [this]() {
        const char* kind = "none";
        switch (m_seat_draw_kind)
        {
        case seat_draw_world_seed:   kind = "world_seed"; break;
        case seat_draw_session:      kind = "session"; break;
        case seat_draw_session_late: kind = "session_late"; break;
        case seat_draw_pinned:       kind = "pinned"; break;
        case seat_draw_spectated:    kind = "spectated"; break;
        default:                     break;
        }
        return std::make_tuple(static_cast<long long>(m_seat_draw_seed), std::string(kind));
    });
    // THE DRAW, re-run without seating anybody: over the published preview's own
    // ranking (the one the session's draw walked, before the settle) when there is
    // one, else over a fresh ranking of the current world -- the draw seeds 0..n-1.
    // Returns (distinct nations drawn, the nation draw seed 0 gives, whether drawing
    // draw seed 0 a second time gave the same nation, which ranking was read:
    // "preview" or "world").
    v.set_function("seat_draws", [this](int n) {
        const bool from_preview = m_seat_preview != nullptr && !m_seat_preview->ranking.candidates.empty();
        const spawn_seat_result ranked = from_preview
            ? m_seat_preview->ranking
            : rank_spawn_candidates(m_world, m_landscape_winner_score);
        std::vector<entity_id> seen;
        for (int s = 0; s < std::clamp(n, 0, 4096); ++s)
        {
            const entity_id e = draw_spawn_seat(ranked, static_cast<std::uint32_t>(s));
            if (std::find(seen.begin(), seen.end(), e) == seen.end())
                seen.push_back(e);
        }
        const entity_id first = draw_spawn_seat(ranked, 0u);
        const bool      again = draw_spawn_seat(ranked, 0u) == first;
        return std::make_tuple(static_cast<int>(seen.size()), static_cast<long long>(first), again,
                               std::string(from_preview ? "preview" : "world"));
    });
    // What the drawn nation's preview shows, or {ready = false}: the nation, its
    // name, the draw seed, whether the settle's figures are in, the tile count,
    // the neighbour count, the origin sentence, the map's drawn rect (x, y, w, h
    // of the last frame), and the treasury once settled. A read of what the panel
    // draws, nothing more.
    v.set_function("seat_preview", [this](sol::this_state ts) {
        sol::state_view lua(ts);
        sol::table t = lua.create_table();
        poll_seat_preview();
        const ui::seat_preview* p = m_seat_preview.get();
        t["ready"] = p != nullptr;
        if (p == nullptr)
            return t;
        t["nation"]     = static_cast<long long>(p->nation);
        t["name"]       = p->name;
        t["draw_seed"]  = static_cast<long long>(p->draw_seed);
        t["settled"]    = p->settled;
        t["tiles"]      = p->tiles;
        t["neighbours"] = static_cast<int>(p->neighbours.size());
        t["origin"]     = p->origin;
        t["majors"]     = p->ranking.major_count;
        t["treasury"]   = p->treasury;
        t["gdp_read"]   = p->gdp_read;
        t["map_x"]      = m_preview_map_rect[0];
        t["map_y"]      = m_preview_map_rect[1];
        t["map_w"]      = m_preview_map_rect[2];
        t["map_h"]      = m_preview_map_rect[3];
        return t;
    });
    // STAGING (verify-only): draw the seat over the CURRENT world with @p draw_seed
    // exactly as the worker's before-settle hook does (ui::build_seat_preview),
    // seat nobody, and stand the loading screen up with the preview on it --
    // settled (its treasury and GDP filled in) when @p settled. The verify world
    // is never searched, so its ranking reads an empty score and the draw lands
    // on the first-ranked major; the capture is of the panel, not of the draw's
    // spread (that is seat_draws over a searched world, quick_start.lua).
    v.set_function("stage_seat_preview", [this](double draw_seed, sol::optional<bool> settled) {
        const std::uint32_t ds = (draw_seed >= 0.0 && draw_seed <= 4294967295.0)
                                     ? static_cast<std::uint32_t>(draw_seed) : 0u;
        std::shared_ptr<const ui::seat_preview> p = ui::build_seat_preview(
            m_world, m_generation_report, m_landscape_winner_score, ds,
            static_cast<std::int32_t>(m_active_world_params.epoch_year));
        if (settled.value_or(false))
            p = ui::settle_seat_preview(*p, m_world, m_registry, m_last_econ_report);
        m_seat_preview = std::move(p);
        m_preview_slot.reset();
        m_screen = app_screen::building;
        return static_cast<long long>(m_seat_preview->nation);
    });

    // Park the wizard on a specific ROUND (0-6, BL-946 + BL-1279: System, Setup,
    // Life, Culture, Empires, Exploration, Industrialisation) so a visual check can capture each
    // one. Clamped by draw_generation_screen, so an out-of-range index is harmless —
    // the name is kept for the scripts that already call it. Every round is a stable
    // capture: the wizard is driven by the preferences and the seed, not by
    // wall-clock, so there is no animation to race.
    v.set_function("generation_stage", [this](int round) {
        m_screen    = app_screen::generating;
        m_wiz_quick_start = false;
        m_wiz_round = round;
        m_wiz_dirty = true;
    });

    // Which round the wizard is actually ON, 0-based, and how many there are.
    //
    // WHY A READBACK EXISTS AT ALL (BL-860). "Back from round 6 lands on round 5"
    // is a navigation claim, and until this binding the only way a script could
    // check it was to read a capture with human eyes — so a Back press that went
    // nowhere would have passed. Every other wizard hook SETS state; this is the
    // one that reads it, which is what turns a walk into an assertion.
    // BL-1279: the third value is whether the wizard is on Quick Start's
    // setup round alone (STARTUP.md § Rounds, Ben 2026-10-13).
    // THE WIZARD FOOTER'S PRESS POINTS (the footer is anchored at the window's
    // floor, Ben 2026-10-16, but content past the floor pushes it, so a script
    // still reads the press point rather than fixing a coordinate).
    // Returns rx, ry, bx, by, nx, ny -- Reroll's centre (-1, -1 where the
    // round has none), Back's, Next's (or Begin's) -- as last drawn.
    v.set_function("wizard_buttons", [this]() {
        const float* b = m_wiz_btn_xy;
        return std::make_tuple(b[0], b[1], b[2], b[3], b[4], b[5]);
    });
    v.set_function("wizard_round", [this]() {
        return std::make_tuple(m_wiz_round, wizard_round_count, m_wiz_quick_start);
    });
    // BL-1827 -- THE SETUP ROUND'S SYSTEM SIZE AND ITS PREVIEW, as drawn: the
    // selected preset (0 Compact, 1 Standard, 2 Expansive), each radio's press
    // point (x = -1 where not drawn this frame), and what the pane drew -- the
    // bodies painted (the star included), the belt's dots, and the names it
    // labelled. All of it is on screen; the seed is not, and is not reported.
    v.set_function("wizard_system", [this]() {
        sol::state& st = m_lua.state();
        sol::table out = st.create_table();
        out["size"]      = m_pending_world_params.system_size;
        out["bodies"]    = m_wiz_preview_bodies;
        out["belt_dots"] = m_wiz_preview_belt;
        out["labels"]    = m_wiz_preview_labels;
        sol::table presses = st.create_table();
        for (int s = 0; s < 3; ++s)
        {
            sol::table p = st.create_table();
            p["x"] = m_wiz_size_xy[s * 2];
            p["y"] = m_wiz_size_xy[s * 2 + 1];
            presses[s + 1] = p;
        }
        out["presses"] = presses;
        // BL-1834 (wizard preview spacing): every disc the pane painted (x, y, r) and
        // every label's box (x0, y0, x1, y1), screen px -- drawn geometry only.
        const ui::system_preview_drawn& last = ui::system_preview_last();
        sol::table discs = st.create_table();
        for (std::size_t i = 0; i < last.discs.size(); ++i)
        {
            sol::table d = st.create_table();
            d["x"] = last.discs[i].x;
            d["y"] = last.discs[i].y;
            d["r"] = last.discs[i].r;
            discs[i + 1] = d;
        }
        out["discs"] = discs;
        sol::table boxes = st.create_table();
        for (std::size_t i = 0; i < last.label_boxes.size(); ++i)
        {
            const auto& b = last.label_boxes[i];
            sol::table t = st.create_table();
            t["x0"] = b.x0; t["y0"] = b.y0; t["x1"] = b.x1; t["y1"] = b.y1;
            boxes[i + 1] = t;
        }
        out["label_boxes"] = boxes;
        return out;
    });

    // BL-1279 -- THE SETUP ROUND'S NATION TARGETS. `wizard_targets` reads the
    // pending pair the wizard will build with (0 = unset). `wizard_set_targets`
    // writes a pair as the setup round's sliders would, and REJECTS an illegal
    // one whole (nation_targets_valid; nothing mutates) -- the sliders cannot
    // reach an illegal pair, so neither can a script. A change takes the
    // setup round's own dirty path: every round from Life on is rebuilt.
    v.set_function("wizard_targets", [this]() {
        return std::make_tuple(m_pending_world_params.nation_total_target,
                               m_pending_world_params.major_target);
    });
    v.set_function("wizard_set_targets", [this](int total, int majors) -> bool {
        world_params probe = m_pending_world_params;
        probe.nation_total_target = total;
        probe.major_target        = majors;
        if (total < 1 || majors < 1 || !nation_targets_valid(probe))
            return false;
        m_pending_world_params.nation_total_target = total;
        m_pending_world_params.major_target        = majors;
        m_wiz_dirty = true;
        return true;
    });
    // BL-1279 -- WHAT THE BUILT WORLD HOLDS against what it was asked for:
    // (nations alive on the homeworld, major nations, the total target and the
    // major target the live world was built from). Counted as
    // nation_targets_harness counts them: a nation on the homeworld holds one
    // of its tiles; a major is home to a non-background corporation.
    v.set_function("nation_census", [this]() {
        entity_id home = null_entity;
        for (const generation_report::body_entry& b : m_generation_report.bodies)
            if (b.is_homeworld) { home = b.id; break; }
        int total = 0;
        for (const auto& kv : m_world.nations)
        {
            if (kv.second.tiles.empty()) continue;
            const auto t = m_world.tiles.find(kv.second.tiles.front());
            if (t != m_world.tiles.end() && t->second.body == home) ++total;
        }
        std::vector<entity_id> majors; // BL-1404 / BL-1407: the saved fact
        for (const auto& kv : m_world.nations)
            if (kv.second.is_major)
                majors.push_back(kv.first);
        return std::make_tuple(total, static_cast<int>(majors.size()),
                               m_active_world_params.nation_total_target,
                               m_active_world_params.major_target);
    });

    // THE SEED A LAPSE ROUND'S REROLL MOVES (BL-1083; NR-931). Reads the wizard's
    // pending `span_seed[k]` (0 the migration .. 3 Industrialisation) and nothing
    // else. Under --verify a rerun adopts the harness world's record, so a
    // record left on the round cannot tell a reroll from a no-op; the seed can.
    // It is how a script proves round N's Reroll moved slot N alone, and that
    // the Culture round, which carries no Reroll, moved nothing. -1 off range.
    v.set_function("wizard_span_seed", [this](int k) -> long long {
        if (k < 0 || k >= 4) return -1;
        return static_cast<long long>(m_pending_world_params.span_seed[k]);
    });

    // A LAPSE ROUND'S pass, run from the same call site arriving on the round
    // uses (BL-829, generalised to two lapse rounds by BL-860, to three by
    // BL-946). Under --verify the run is SYNCHRONOUS — it adopts the record
    // the harness's own world already carries, or resolves a deferred run in
    // place — so the call returns with the record in hand and a capture can
    // never race it.
    //
    // @param which  0 = round 3 (Culture, the migration), 1 = round 4
    //               (Empires, the history to 1200 CE), 2 = round 5
    //               (Exploration, the span to 1660 CE, BL-946), 3 = round 6
    //               (Industrialisation, the span to 1960 CE, BL-1068). Omitted means
    //               0, which is what every existing script asked for when
    //               there was only one lapse round.
    v.set_function("history_run", [this](sol::optional<int> which) {
        const int i = std::clamp(which.value_or(0), 0, wizard_lapse_round_count - 1);
        m_screen    = app_screen::generating;
        m_wiz_round = wizard_first_pass_round + i;
        // ORDER MATTERS. The preview is refreshed FIRST because the map's land
        // mask is the wizard's own packed surface, and because the wizard's draw
        // re-runs the chain whenever the preview is empty — which invalidates
        // every pass round below it, and would drop the record this call just
        // took. Refreshing here leaves nothing for the draw to redo.
        refresh_wizard_preview();
        m_wiz_dirty = false;
        launch_wizard_history_run(i);
    });

    // BL-1084 -- A ROUND'S WAIT, FOR REAL. `history_run` adopts the harness's
    // world at once, so no capture could ever show a wait. This parks on lapse
    // round @p which (0-3), builds the round before's closing world on this
    // thread and HOLDS it, then runs the round's own stage on a worker from a
    // copy of it -- exactly the wizard's launch -- and returns true once its
    // wait is on screen (its plan published): the next capture photographs the
    // wait and its caption. The bars and the year counter are wherever the
    // worker has got to (not a golden); the caption and the elapsed count
    // (frozen at 0 s under --verify) are fixed. `history_wait_land` then blocks
    // until the run lands and lands it, so the script ends on a quiet world.
    v.set_function("history_wait", [this](sol::optional<int> which) -> bool {
        const int i = std::clamp(which.value_or(2), 0, wizard_lapse_round_count - 1);
        m_screen    = app_screen::generating;
        m_wiz_round = wizard_first_pass_round + i;
        refresh_wizard_preview();
        m_wiz_dirty = false;
        return verify_stage_wait(i);
    });
    v.set_function("history_wait_land", [this]() -> bool {
        return verify_land_wait(wizard_lapse_index());
    });
    // BL-1084 (the cold review) -- the staged run, driven further. Each blocks
    // on the real worker while polling as the wizard's frame would (so a
    // superseded run's rerun starts as it would on screen), with a timeout.
    const auto wait_until = [this](const std::function<bool()>& done, int secs) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(secs);
        while (!done() && std::chrono::steady_clock::now() < deadline)
        {
            poll_wizard_history();
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }
        return done();
    };
    // Until the current round's RECORD has landed (round 6: at its span's close,
    // while its worker still builds the tail).
    v.set_function("history_wait_record", [this, wait_until]() -> bool {
        const int i = wizard_lapse_index();
        return wait_until([this, i] { return m_wiz_record_landed[i]; }, 900);
    });
    // Until the round's record has landed AND its worker, still building, has
    // published an inner bar of its own -- round 6's tail (the nations' rows,
    // the road walk, the search, the settle). Returns that inner bar's total,
    // or 0 when the build landed first.
    v.set_function("history_wait_tail_sub", [this, wait_until]() -> int {
        const int i = wizard_lapse_index();
        const auto sub = [this, i] {
            return m_wiz_history_progress[i].sub_total.load(std::memory_order_relaxed);
        };
        wait_until([this, i, sub] {
            return !m_wiz_history_future[i].valid() || (m_wiz_record_landed[i] && sub() > 0);
        }, 900);
        return m_wiz_history_future[i].valid() ? sub() : 0;
    });
    // The rate the wizard's playhead advances at on the current round, years per
    // wall-clock second, beside the record's own span and the pace setting --
    // what "one constant rate for the whole span" is checked against.
    v.set_function("history_rate", [this]() {
        const int i = wizard_lapse_index();
        const ui::history_lapse& h = m_wiz_history[i];
        const float secs = m_wiz_history_secs[i] > 0.0f ? m_wiz_history_secs[i]
                                                         : wizard_lapse_secs_default;
        return std::make_tuple(static_cast<double>(wizard_playback_rate(i)),
                               static_cast<double>(h.lapse.years), static_cast<double>(secs));
    });
    // A fingerprint of the current round's ownership record (FNV-1a over every
    // change), so a script can tell one run's record from another's.
    v.set_function("history_digest", [this]() -> double {
        const era_timelapse& t = m_wiz_history[wizard_lapse_index()].lapse;
        uint32_t h = 2166136261u;
        const auto fold = [&h](uint32_t x) { for (int b = 0; b < 4; ++b) { h ^= (x >> (8 * b)) & 0xFFu; h *= 16777619u; } };
        fold(static_cast<uint32_t>(t.changes.size()));
        for (const owner_change& c : t.changes)
        {
            fold(static_cast<uint32_t>(c.year));
            fold(c.region);
            fold(c.owner);
        }
        return static_cast<double>(h);
    });
    // The Reroll press on the round the wizard is on -- the button's own function.
    v.set_function("wizard_reroll", [this]() {
        const int p = m_wiz_round - wizard_first_pass_round;
        if (p >= 0 && p < wizard_pass_round_count) reroll_wizard_pass_round(p);
    });
    // End a staged run the script no longer needs: stopped at its next stage
    // boundary, landed (and dropped as stale), every held world released.
    v.set_function("history_wait_abandon", [this]() -> bool {
        const int i = wizard_lapse_index();
        m_wiz_live_verify = false;
        if (m_wiz_history_future[i].valid())
        {
            m_wiz_history_stale[i] = true;
            if (m_wiz_run_cancel[i]) m_wiz_run_cancel[i]->store(true, std::memory_order_relaxed);
            m_wiz_history_future[i].wait();
        }
        poll_wizard_history();
        drop_wizard_slots("verify: the staged run was abandoned");
        return !m_wiz_history_future[i].valid();
    });

    // The caption the round's wait shows right now: `generation_stage_labels`
    // at its sink's label. What a wait-capture script asserts on.
    v.set_function("history_wait_caption", [this]() -> std::string {
        const int li = m_wiz_history_progress[wizard_lapse_index()].label.load(std::memory_order_relaxed);
        return (li >= 0 && li < generation_stage_label_count) ? generation_stage_labels[li] : "";
    });

    // Park the CURRENT lapse round's playback at a calendar year, so a check can
    // capture three points across one span. Which round that is follows the
    // wizard rather than taking an argument: a script parks on a round and then
    // drives it, so a second way to name the round is a second way to get it
    // wrong. Playback does not advance under --verify (all animation is frozen
    // there), so this is the ONLY thing that moves it; the wizard clamps the year
    // to the record's own span.
    v.set_function("history_year", [this](int year) {
        const int i = wizard_lapse_index();
        m_wiz_history_year[i]    = year;
        m_wiz_history_playing[i] = false;
    });

    // How many polities hold ground on the CURRENT lapse round right now, and 0
    // when no record has been taken. It is what lets an ACCEPTANCE script assert
    // that a real press actually landed — without a readout the only provable
    // thing is that a Lua binding works, which is not the question BL-829's live
    // half asks. Ownership-only, and per-year: it says nothing a slice of the
    // record does not already say on screen.
    v.set_function("history_powers", [this]() -> int {
        const int i = wizard_lapse_index();
        if (m_wiz_history[i].empty()) return 0;
        const std::vector<uint16_t> slice =
            owner_slice_at(m_wiz_history[i].lapse, m_wiz_history_year[i]);
        std::vector<uint16_t> seen;
        for (uint16_t o : slice)
            if (o != owner_none
                && std::find(seen.begin(), seen.end(), o) == seen.end())
                seen.push_back(o);
        return static_cast<int>(seen.size());
    });

    // BL-1087/BL-1088 -- THE IDENTITY A REALM CARRIES, read off the CURRENT
    // lapse round at the parked year, so a script can assert that a realm
    // alive at 1200 has the same slot and the same name on round 4's board at
    // 1200 and on round 5's, and that after "X re-seats itself at Y" the seat
    // is Y and the name is unchanged. Reads of the record's own tables, the
    // same the map and the board draw from; nothing here is a second derivation.
    //   history_holders()          -> ascending list of polity ids holding ground now
    //   history_polity_slot(p)     -> the colour slot (-1 unassigned)
    //   history_polity_name(p)     -> the name the board prints
    //   history_polity_capital(p)  -> the seat region at the parked year (-1 none)
    //   history_polity_rung(p)     -> shade rungs at the parked year
    //   history_identity()         -> {clashes, reslotted, dead_slot, spills, families, pinned}
    v.set_function("history_holders", [this]() {
        sol::table out = m_lua.state().create_table();
        const int i = wizard_lapse_index();
        if (m_wiz_history[i].empty()) return out;
        const std::vector<uint16_t> slice =
            owner_slice_at(m_wiz_history[i].lapse, m_wiz_history_year[i]);
        std::vector<uint16_t> seen;
        for (uint16_t o : slice)
            if (o != owner_none && std::find(seen.begin(), seen.end(), o) == seen.end())
                seen.push_back(o);
        std::sort(seen.begin(), seen.end());
        int k = 1;
        for (uint16_t o : seen) out[k++] = static_cast<int>(o);
        return out;
    });
    v.set_function("history_polity_slot", [this](int polity) -> int {
        const int i = wizard_lapse_index();
        const ui::history_lapse& h = m_wiz_history[i];
        if (polity < 0 || static_cast<std::size_t>(polity) >= h.polity_slot.size()) return -1;
        return h.polity_slot[static_cast<std::size_t>(polity)];
    });
    v.set_function("history_polity_name", [this](int polity) -> std::string {
        const int i = wizard_lapse_index();
        if (polity < 0 || polity >= static_cast<int>(lapse_event_none)) return std::string{};
        return ui::lapse_polity_name(m_wiz_history[i], static_cast<uint16_t>(polity));
    });
    v.set_function("history_polity_capital", [this](int polity) -> int {
        const int i = wizard_lapse_index();
        if (polity < 0 || polity >= static_cast<int>(lapse_event_none)) return -1;
        return ui::lapse_polity_capital(m_wiz_history[i], static_cast<uint16_t>(polity),
                                        m_wiz_history_year[i]);
    });
    v.set_function("history_polity_rung", [this](int polity) -> int {
        const int i = wizard_lapse_index();
        if (polity < 0 || polity >= static_cast<int>(lapse_event_none)) return 0;
        return ui::lapse_polity_rung(m_wiz_history[i], static_cast<uint16_t>(polity),
                                     m_wiz_history_year[i]);
    });
    v.set_function("history_identity", [this]() {
        sol::table out = m_lua.state().create_table();
        const int i = wizard_lapse_index();
        const ui::history_lapse& h = m_wiz_history[i];
        out["clashes"]   = h.identity.pinned_clashes;
        out["reslotted"] = h.identity.reslotted;
        out["dead_slot"] = h.identity.inherited_dead_slot;
        out["spills"]    = h.identity.spills;
        out["families"]  = h.family_count;
        out["pinned"]    = h.has_pins;
        return out;
    });

    // BL-916: how many recorded events sit at or before the playhead on the
    // CURRENT lapse round, and how many of them are realms ending — the two
    // numbers the ticker and the arc readout draw from. What it lets a script
    // claim is that the ticker it captured had lines to show and that the
    // "destroyed" count came off the record rather than off an absence. Counts
    // only; the prose is the surface's and a capture is how it is judged.
    // BL-1088: how many events of one KIND sit at or before @p at_or_before on
    // the CURRENT lapse round (the whole record when omitted). What lets a
    // script assert that a resumed span's open carries `inherited` (20) and
    // no `founded` (0) — the ticker-silent kind against the re-emit it replaced.
    v.set_function("history_event_count", [this](int kind, sol::optional<int> at_or_before) -> int {
        const int i = wizard_lapse_index();
        int n = 0;
        for (const lapse_event& e : m_wiz_history[i].lapse.events)
        {
            if (at_or_before && e.year > *at_or_before) break; // ascending by year
            if (e.kind == static_cast<uint8_t>(kind)) ++n;
        }
        return n;
    });

    v.set_function("history_events", [this]() {
        const int i = wizard_lapse_index();
        int total = 0, ended = 0, broke = 0;
        if (!m_wiz_history[i].empty())
            for (const lapse_event& e : m_wiz_history[i].lapse.events)
            {
                if (e.year > m_wiz_history_year[i]) break;
                ++total;
                if (e.kind == static_cast<uint8_t>(lapse_event_kind::realm_ended)) ++ended;
                if (e.kind == static_cast<uint8_t>(lapse_event_kind::broke_away))  ++broke;
            }
        return std::make_tuple(total, ended, broke);
    });

    // BL-1080: THE INDUSTRY LAYER on the CURRENT lapse round, at the playhead:
    // (regions whose furnace crossing falls at or before it -- the map's ember
    // marks, inherited crossings included; industry points summed over every
    // living polity's sample at the step at or before it -- the board's column;
    // crossings the record carries in all). Counts only, like history_events:
    // it lets a script claim round 6 SHOWS industry rather than hoping a
    // capture does.
    v.set_function("history_industry", [this]() {
        const int i = wizard_lapse_index();
        int lit = 0, crossings = 0;
        long long points = 0;
        if (!m_wiz_history[i].empty())
        {
            const era_timelapse& t = m_wiz_history[i].lapse;
            const int year = m_wiz_history_year[i];
            std::vector<int32_t> first(static_cast<std::size_t>(std::max(0, t.region_stride)),
                                       INT32_MAX);
            for (const lapse_event& e : t.events)
            {
                // BL-1100: a realm's crossing marks its capital the same way
                // the map does (history_lapse.cpp's industry bake), so `lit`
                // is the count of ember marks drawn, region furnace or realm.
                if (e.kind != static_cast<uint8_t>(lapse_event_kind::furnace_lit)
                 && e.kind != static_cast<uint8_t>(lapse_event_kind::rung_crossed)) continue;
                ++crossings;
                if (e.region < first.size() && e.year < first[e.region]) first[e.region] = e.year;
            }
            for (const int32_t y : first)
                if (y <= year) ++lit;
            int step = -1;
            for (std::size_t s = 0; s < t.steps.size(); ++s)
                if (t.steps[s].year <= year) step = static_cast<int>(s);
            if (step >= 0)
            {
                const timelapse_step& st = t.steps[static_cast<std::size_t>(step)];
                for (int k = 0; k < st.sample_count; ++k)
                {
                    const std::size_t idx = static_cast<std::size_t>(st.first_sample + k);
                    if (idx < t.samples.size()) points += t.samples[idx].industry_points;
                }
            }
        }
        return std::make_tuple(lit, static_cast<double>(points), crossings);
    });

    // BL-1080 (map layer, Ben 2026-09-24): THE INDUSTRY HEAT on the current
    // lapse round at the playhead, read through the same `lapse_industry_heat`
    // the map draws: (held regions whose realm carries any heat; the mean heat
    // over held regions, 0..1; the hottest realm's heat). It lets a script
    // claim the map HEATS rather than hoping a capture shows sparks.
    v.set_function("history_industry_heat", [this]() {
        const int i = wizard_lapse_index();
        int heated = 0, held = 0;
        double sum = 0.0, peak = 0.0;
        if (!m_wiz_history[i].empty())
        {
            const ui::history_lapse& h = m_wiz_history[i];
            const int year = m_wiz_history_year[i];
            const std::vector<uint16_t> slice = owner_slice_at(h.lapse, year);
            for (uint16_t o : slice)
            {
                if (o == owner_none) continue;
                ++held;
                const double heat = ui::lapse_industry_heat(h, o, year);
                if (heat > 0.0) ++heated;
                sum += heat;
                peak = std::max(peak, heat);
            }
        }
        return std::make_tuple(heated, held > 0 ? sum / held : 0.0, peak);
    });

    // BL-916: the year of the LAST recorded event of one kind (the wire byte
    // of `lapse_event_kind`) on the current lapse round, or a year before the
    // span when there is none. It lets a script PARK on the moment a realm
    // broke away and capture the ticker line with its marker lit, rather than
    // hoping the closing year happens to sit inside that event's window.
    // BL-1094: two optional arguments. The second matches the event's `polity`
    // field too -- for `road_promoted` that field is the TIER
    // (era_timelapse.hpp), so a script can park on the last Post Road
    // promotion rather than the last promotion of any rung; pass -1 to match
    // any. The third bounds the year, so a script can pick the last event
    // with a whole marker window still inside the span (the wizard clamps the
    // playhead to the record, so an event at the close cannot be watched
    // fading). Omitted, the read is what it always was.
    v.set_function("history_event_year", [this](int kind, sol::optional<int> polity,
                                                sol::optional<int> at_or_before) -> int {
        const int i = wizard_lapse_index();
        int year = m_wiz_history[i].lapse.start_year - 1;
        if (!m_wiz_history[i].empty())
            for (const lapse_event& e : m_wiz_history[i].lapse.events)
            {
                if (at_or_before && e.year > *at_or_before) break; // ascending by year
                if (e.kind == static_cast<uint8_t>(kind)
                 && (!polity || *polity < 0 || e.polity == static_cast<uint16_t>(*polity)))
                    year = e.year;
            }
        return year;
    });

    // BL-1106: the ticker's lines at the playhead, oldest first -- the same
    // rows `draw_lapse_ticker` shows, as the prose it prints -- so a script can
    // assert what a moment is CALLED (a schism naming both parties and the
    // creed; a civilisation under its coined name) rather than only that a
    // frame rendered. Read-only, off the round's own record.
    v.set_function("history_ticker", [this]() {
        sol::state& s   = m_lua.state();
        sol::table  out = s.create_table();
        const int i = wizard_lapse_index();
        const ui::history_lapse& h = m_wiz_history[i];
        int idx = 0;
        if (!h.empty())
            for (const int row : ui::lapse_ticker_rows(h, m_wiz_history_year[i]))
                out[++idx] = ui::lapse_event_prose(h, h.lapse.events[static_cast<std::size_t>(row)]);
        return out;
    });

    // BL-1106: how many rows of the board carry the entry mark ('*') at the
    // playhead, against the lagged slice the app draws by (`lapse_lagged_year`).
    // 0 at a resumed span's first year, where every realm is inherited and none
    // is new; -1 when the record's derived fields are not built yet (a frame
    // must have drawn the round), so a vacuous zero cannot pass as a check.
    v.set_function("history_board_marks", [this]() -> int {
        const int i = wizard_lapse_index();
        const ui::history_lapse& h = m_wiz_history[i];
        if (h.empty() || h.tile_region.empty()) return -1;
        return ui::lapse_board_entered_count(h, m_wiz_history_year[i]);
    });

    // The current lapse round's own span, so a script walks the years the run
    // actually produced rather than the years a doc says it should have.
    // BL-1099: the works on the current lapse round -- (close marks filled for
    // the record's last frame, `works_chartered` notes on the record, and the
    // charter count of the dated report the marks were filled from) -- so a
    // script can assert the close flashes EXACTLY the charters the spend made
    // (marks == charters) rather than hoping a frame shows some: a mark the
    // home-body filter or the grid mapping dropped is a miss the third value
    // exposes and a bare `> 0` would not.
    v.set_function("history_works", [this]() {
        const int i = wizard_lapse_index();
        int notes = 0;
        if (!m_wiz_history[i].empty())
            for (const lapse_event& e : m_wiz_history[i].lapse.events)
                if (e.kind == static_cast<uint8_t>(lapse_event_kind::works_chartered)) ++notes;
        return std::make_tuple(static_cast<int>(m_wiz_history[i].works_close.size()), notes,
                               static_cast<int>(m_verify_charter.charters.size()));
    });

    v.set_function("history_span", [this]() {
        const int i = wizard_lapse_index();
        return std::make_tuple(m_wiz_history[i].lapse.start_year,
                               m_wiz_history[i].lapse.start_year
                                   + m_wiz_history[i].lapse.years);
    });

    // BL-1092: THE KIN ARROWS on the CURRENT lapse round -- (arrows drawn at
    // or before the parked year, of which over water, the year of the first
    // over-water arrow, the record's whole count). The same bake the map
    // draws (`history_lapse::kin_segs`), so a script can park on the first
    // hop's year and capture the dashed line rather than sweep for it. -1s
    // when the record's derived fields are not built yet (a frame must have
    // drawn the round), so a vacuous zero cannot pass as a check. The first
    // hop's year is meaningful only when the water count is above zero: a
    // year is signed (2374 BCE is -2374), so no year value can be a sentinel.
    // BL-1134 (roads carried across rounds): the road corridors the CURRENT
    // lapse round's map draws at its playhead -- `ui::lapse_roads_drawn_at`,
    // the road pass's own predicate -- as a table { count, carried, keys },
    // `keys` a set of "a-b" region-pair strings, and `carried` how many
    // corridors the round was handed by the round before. Region indices
    // only, as `history_polity_capital` returns: no tile is exposed. A script
    // compares a round's close against its successor's first frame.
    v.set_function("history_roads", [this]() {
        sol::table out = m_lua.state().create_table();
        sol::table keys = m_lua.state().create_table();
        const int i = wizard_lapse_index();
        const ui::history_lapse& h = m_wiz_history[i];
        const auto drawn = ui::lapse_roads_drawn_at(h, m_wiz_history_year[i]);
        for (const auto& p : drawn)
            keys[std::to_string(p.first) + "-" + std::to_string(p.second)] = true;
        out["count"]   = static_cast<int>(drawn.size());
        out["carried"] = static_cast<int>(h.road_carry.size());
        out["over_cap"] = h.road_segs_over_cap; // the bridge cap: corridors not drawn
        out["keys"]    = keys;
        return out;
    });
    // The sea lanes the CURRENT lapse round's map draws at its playhead --
    // `ui::lapse_lanes_drawn_at`, the lane pass's own predicate -- as
    // `history_roads` reads roads: { count, carried, keys }, `carried` how many
    // lanes the round before handed over (`lane_carry`). Region indices only.
    v.set_function("history_lanes", [this]() {
        sol::table out = m_lua.state().create_table();
        sol::table keys = m_lua.state().create_table();
        const int i = wizard_lapse_index();
        const ui::history_lapse& h = m_wiz_history[i];
        const auto drawn = ui::lapse_lanes_drawn_at(h, m_wiz_history_year[i]);
        for (const auto& p : drawn)
            keys[std::to_string(p.first) + "-" + std::to_string(p.second)] = true;
        out["count"]   = static_cast<int>(drawn.size());
        out["carried"] = static_cast<int>(h.lane_carry.size());
        out["keys"]    = keys;
        return out;
    });
    v.set_function("history_kin", [this]() {
        const int i = wizard_lapse_index();
        const ui::history_lapse& h = m_wiz_history[i];
        if (h.empty() || !h.derived()) return std::make_tuple(-1, -1, 0, -1);
        int water = 0, first_water = 0;
        bool first_set = false;
        for (const ui::lapse_kin_seg& s : h.kin_segs)
        {
            if (s.year > m_wiz_history_year[i]) break;
            if (!s.over_water) continue;
            ++water;
            if (!first_set) { first_water = s.year; first_set = true; }
        }
        return std::make_tuple(ui::lapse_kin_arrows_at(h, m_wiz_history_year[i]), water,
                               first_water, static_cast<int>(h.kin_segs.size()));
    });

    // BL-1092: THE SPLITS on the CURRENT lapse round, as rows {year, daughter,
    // parent, folded} in record order, so a script can assert that a daughter
    // holds no ground the year BEFORE its split line (the parent-then-daughter
    // fold) and that a folded daughter's split is off the ticker. Read off
    // the record's own events and the fold flag the ticker filters by.
    v.set_function("history_splits", [this]() {
        sol::state& s   = m_lua.state();
        sol::table  out = s.create_table();
        const int i = wizard_lapse_index();
        const ui::history_lapse& h = m_wiz_history[i];
        // `shown`: the split is one of the ticker's rows at the parked year,
        // by the same selection the draw makes -- so a folded daughter on the
        // ticker is a failure a script can name.
        const std::vector<int> ticker = h.empty() ? std::vector<int>{}
                                                  : ui::lapse_ticker_rows(h, m_wiz_history_year[i]);
        int k = 0;
        for (std::size_t idx = 0; idx < h.lapse.events.size(); ++idx)
        {
            const lapse_event& e = h.lapse.events[idx];
            if (e.kind != static_cast<uint8_t>(lapse_event_kind::culture_split)) continue;
            sol::table row = s.create_table();
            row["year"]     = e.year;
            row["daughter"] = static_cast<int>(e.polity);
            row["parent"]   = e.other == lapse_event_none ? -1 : static_cast<int>(e.other);
            row["folded"]   = static_cast<std::size_t>(e.polity) < h.culture_folded.size()
                              && h.culture_folded[e.polity] != 0;
            row["shown"]    = std::find(ticker.begin(), ticker.end(), static_cast<int>(idx))
                              != ticker.end();
            out[++k] = row;
        }
        return out;
    });

    // BL-1091 / BL-1092: THE PEOPLES CENSUS the Culture board prints --
    // (cradles, peoples coined on the march, of which folded, the years the
    // record runs past the Empires round's opening year: the overrun the
    // playhead clamp captions, 0 when none). Read off the record, as the
    // board reads it.
    v.set_function("history_census", [this]() {
        const int i = wizard_lapse_index();
        const ui::history_lapse& h = m_wiz_history[i];
        const int true_end = h.lapse.start_year + h.lapse.years;
        const int overrun  = (i == 0 && !h.empty())
            ? std::max(0, true_end - static_cast<int>(m_pending_world_params.empires_start_year))
            : 0;
        return std::make_tuple(h.peoples_cradles, h.peoples_coined, h.peoples_folded, overrun);
    });

    // --- BL-1095: THE FLEETS AND TIES on the CURRENT lapse round -------------
    //
    // What the map's own pass draws at the playhead, counted off the SAME
    // derivation it draws from (`ui::lapse_fleets_at`), so a script can claim
    // a tie or a sail IS on the frame rather than hoping a capture shows one:
    // ties (dashed, strength > 0), trade_lines (a freed subject's tie carried
    // on as trade), arcs, hulls, harbours, sails and landings in the window;
    // and the record's totals (ties_recorded, arcs_recorded, sails_recorded,
    // landings_recorded, navy_peak) so a script can say "none on this world"
    // honestly. -1 counts when the record's derived fields are not built yet
    // (a frame must have drawn the round).
    v.set_function("history_fleets", [this]() {
        sol::table out = m_lua.state().create_table();
        const int i = wizard_lapse_index();
        const ui::history_lapse& h = m_wiz_history[i];
        if (h.empty() || !h.derived())
        {
            out["ties"] = -1;
            return out;
        }
        const std::vector<uint16_t> slice = owner_slice_at(h.lapse, m_wiz_history_year[i]);
        const ui::lapse_fleet_frame f = ui::lapse_fleets_at(h, slice, m_wiz_history_year[i]);
        int ties = 0, trade = 0;
        for (const auto& t : f.ties)
        {
            if (t.tie_a > 0.0f)   ++ties;
            if (t.trade_a > 0.0f) ++trade;
        }
        out["ties"]              = ties;
        out["trade_lines"]       = trade;
        out["arcs"]              = static_cast<int>(f.arcs.size());
        out["hulls"]             = static_cast<int>(f.hulls.size());
        out["harbours"]          = static_cast<int>(f.harbours.size());
        out["sails"]             = static_cast<int>(f.sails.size());
        out["landings"]          = static_cast<int>(f.landings.size());
        out["ties_recorded"]     = static_cast<int>(h.tie_segs.size());
        out["arcs_recorded"]     = static_cast<int>(h.treaty_arcs.size());
        out["sails_recorded"]    = static_cast<int>(h.sails.size());
        out["landings_recorded"] = static_cast<int>(h.landings.size());
        out["navy_peak"]         = static_cast<double>(h.navy_peak);
        return out;
    });

    // BL-1095: the baked ties, one row each, in the order they were bound:
    // overlord, subject, bound (the year), freed (the year, or nil while it
    // stands to the record's end), trade / trade_end (the follow-on treaty's
    // years, or nil -- `trade` is the refusal year where a line was carried
    // across a re-binding), bought (true for a purchase). What lets a script pick
    // a tie whose freeing has a whole marker window inside the span and park
    // on its two years.
    v.set_function("history_ties", [this]() {
        sol::state& s   = m_lua.state();
        sol::table  out = s.create_table();
        const int i = wizard_lapse_index();
        const ui::history_lapse& h = m_wiz_history[i];
        constexpr int32_t never = 0x7FFFFFFF;
        int idx = 0;
        for (const ui::lapse_tie_seg& t : h.tie_segs)
        {
            sol::table row = s.create_table();
            row["overlord"] = static_cast<int>(t.overlord);
            row["subject"]  = static_cast<int>(t.subject);
            row["bound"]    = t.year_bound;
            if (t.year_freed != never)     row["freed"]     = t.year_freed;
            if (t.year_trade != never)     row["trade"]     = t.year_trade;
            if (t.year_trade_end != never) row["trade_end"] = t.year_trade_end;
            row["refused"]  = t.freed_by_refusal;
            row["bought"]   = t.bought;
            out[++idx] = row;
        }
        return out;
    });

    // BL-1095: one subject's tie as the frame draws it at the playhead --
    // "tie" (drawn at full strength), "fading" (inside the window after its
    // end), "trade" (carried on as a trade line, the tie itself gone) or
    // "none". Off the same derivation as history_fleets. THE STRONGEST STATE
    // ACROSS THE SUBJECT'S TIES: a pair the span binds and frees round after
    // round (the reference world's 19 -> 228 at 1200, 1204, 1208) has the
    // earlier binding mid-fade on the frame the later one is drawn at full,
    // and the question a script asks is whether a tie is drawn, not which.
    v.set_function("history_tie_state", [this](int subject) -> std::string {
        const int i = wizard_lapse_index();
        const ui::history_lapse& h = m_wiz_history[i];
        if (h.empty() || !h.derived()) return "none";
        const std::vector<uint16_t> slice = owner_slice_at(h.lapse, m_wiz_history_year[i]);
        const ui::lapse_fleet_frame f = ui::lapse_fleets_at(h, slice, m_wiz_history_year[i]);
        float tie_a = 0.0f, trade_a = 0.0f;
        for (const auto& t : f.ties)
        {
            if (t.subject != static_cast<uint16_t>(subject)) continue;
            tie_a   = std::max(tie_a, t.tie_a);
            trade_a = std::max(trade_a, t.trade_a);
        }
        if (tie_a >= 1.0f)   return "tie";
        if (tie_a > 0.0f)    return "fading";
        if (trade_a > 0.0f)  return "trade";
        return "none";
    });

    // BL-1095: the last over-water seat capture's year at or before
    // @p at_or_before (the record's end when omitted), or the year before the
    // record's start when none -- so a script can park on a landing with a
    // whole window still inside the span, as history_event_year lets it for
    // a kind.
    v.set_function("history_landing_year", [this](sol::optional<int> at_or_before) -> int {
        const int i = wizard_lapse_index();
        const ui::history_lapse& h = m_wiz_history[i];
        int year = h.lapse.start_year - 1;
        for (const ui::lapse_landing& l : h.landings)
        {
            if (at_or_before && l.year > *at_or_before) break; // ascending by year
            year = l.year;
        }
        return year;
    });

    // BL-1095 (fix round 2026-09-25): the year of the recorded step whose
    // largest sampled navy is the record's peak -- the step the hull's scale
    // is 1 at -- or the year before the record's start when no sample ever
    // held a navy. What lets a script assert the hull where a navy STANDS:
    // a check keyed on the close fails a correct build on any world whose
    // every navy has decayed to nothing by the span's end. One walk over the
    // steps' samples; the first step holding the peak wins a tie.
    v.set_function("history_navy_peak_year", [this]() -> int {
        const int i = wizard_lapse_index();
        const ui::history_lapse& h = m_wiz_history[i];
        int     year = h.lapse.start_year - 1;
        int64_t best = 0;
        for (const timelapse_step& st : h.lapse.steps)
            for (int k = 0; k < st.sample_count; ++k)
            {
                const std::size_t s = static_cast<std::size_t>(st.first_sample + k);
                if (s >= h.lapse.samples.size()) break;
                if (h.lapse.samples[s].navy_stock > best)
                {
                    best = h.lapse.samples[s].navy_stock;
                    year = st.year;
                }
            }
        return year;
    });

    // BL-1000: the arc readout's share figures on the CURRENT lapse round, in
    // per-mille — (peak share of PEOPLE, closing share of people, peak share of
    // regions). The first is the number the readout prints as "the largest
    // empire held N% of the world's people", computed by `summarise_lapse_arc`
    // exactly as history_sweep computes `peak_share_pop_q`; a script reads it
    // here so the panel and the sweep can be held to one figure for one seed
    // without a human reading a capture. Zeros with no record.
    v.set_function("history_arc", [this]() {
        const int i = wizard_lapse_index();
        if (m_wiz_history[i].empty()) return std::make_tuple(0, 0, 0);
        const ui::lapse_arc a = ui::summarise_lapse_arc(m_wiz_history[i]);
        return std::make_tuple(a.peak_share_pop_q, a.end_share_pop_q, a.peak_share_q);
    });

    v.set_function("show_panel", [this](const std::string& name, bool open) {
        if (name == "construction")      m_ui.show_construction_panel = open;
        else if (name == "tile")         m_ui.show_tile_ledger = open;
        else if (name == "market")       m_ui.show_market_ledger = open;
        // Convoys ledger (BL-689) — nav slot 6. Opening it through the rail arms
        // `trade_flow`; this hook deliberately does NOT, so a script can
        // capture the ledger against whatever lens it chose. A check that wants
        // the pairing asserts it through the rail press instead.
        else if (name == "convoys")      m_ui.show_convoys_ledger = open;
        else if (name == "military")     m_ui.show_military_ledger = open; // slot 7
        else if (name == "diplomacy")    m_ui.show_diplomacy_ledger = open; // slot 8
        else if (name == "space")        m_ui.show_space_ledger = open; // slot 9
        else if (name == "balance")      m_ui.show_balance_ledger = open;
        else if (name == "corporation")  m_ui.show_corporation_panel = open;
        // "build" is the tile-selection BUILD BAR, which is a section of the
        // Construction ledger's Construction view since 2026-08-29 rather than a
        // column tenant of its own. The name is kept because it is what a script
        // means, and it now opens the one surface that actually draws that bar.
        else if (name == "build")
        {
            m_ui.show_construction_panel = open;
            if (open)
                m_ui.construction.panel_view = 0; // Construction — the queue + the build bar
        }
        else if (name == "frame_hud")    m_ui.show_frame_hud = open;    // frame-budget HUD (BL-249)
        else if (name == "tech_tree")    m_ui.show_tech_tree = open;    // the research panel (BL-1276), F9 / slot 4
        else if (name == "decisions")    m_ui.show_decision_feed = open; // AI decision feed (BL-407)
        else if (name == "strategy")     m_ui.show_strategy_readout = open; // Strategy readout (BL-411)
        // The in-session system menu (the header-corner popup, time_panel.cpp).
        // `show_menu` sounds like this and is not: it re-enters the LAUNCH screen.
        // The popup that holds save/load/options/quit had no hook at all, so the
        // one surface a player must reach to leave a session was uncapturable.
        else if (name == "system_menu")         m_ui.show_system_menu = open;
        // BL-536: the Generation Ledger had no name here, so no script could open
        // it. That mattered the moment a save had to prove it restores the
        // generation_report — this ledger is one of the two surfaces that read it.
        else if (name == "generation_ledger") m_ui.show_generation_ledger = open;
    });

    // Spectator mode (BL-409). Set BEFORE econ_step: step_economy reads
    // m_ui.spectating on each call and forwards it to the strategic tier, so
    // flipping it after the ticks have run would capture a feed populated by an
    // ordinary played session while claiming to show a spectated one.
    // The screen centre of nav-rail slot `n` (1-based) as last drawn, so a script
    // can CLICK the rail rather than setting a flag. Returns nil for a slot that
    // was not drawn.
    //
    // This is the only form of check that can see a bad renumber (NR-716):
    // `show_panel` and `shell_pass` address surfaces by NAME, so a slot->surface
    // mapping that has silently shifted stays green through both. Pressing the
    // slot and asserting which surface opened exercises the mapping itself.
    v.set_function("nav_slot", [](int slot) -> sol::optional<std::tuple<float, float>> {
        float x = 0.0f, y = 0.0f;
        if (!ui::nav_slot_centre(slot, x, y))
            return sol::nullopt;
        return std::make_tuple(x, y);
    });

    // The Military ledger (slot 7) reporting what it drew: its tabs, the bases in
    // the picker, every roster row's Raise press (where it landed, whether it is
    // live, the price and the reason it is not), the muster rows drawn, and the
    // hire seam's last answer. Everything here is on screen already; a script
    // presses the REAL control at the published point.
    // The Diplomacy ledger (slot 8; ledgers/diplomacy.md) reporting what it drew:
    // its tabs, each nation row (its expander's point, the stance flags its chips
    // show and the three sentiment figures its bars show), every press drawn (its
    // kind, nation, point, whether it is live and the tooltip reason when not),
    // the declaration as drawn (goals chosen, provinces marked, the price's sums)
    // and the Wars tab's row counts. Everything here is on screen already; a
    // script presses the REAL control at the published point.
    v.set_function("diplomacy_ledger", [this]() {
        sol::state& st = m_lua.state();
        const auto& d = m_ui.diplomacy;
        sol::table out = st.create_table();
        out["open"]           = m_ui.show_diplomacy_ledger;
        out["view"]           = d.view;
        out["tab_nations_x"]  = d.tab_x[0];
        out["tab_nations_y"]  = d.tab_y[0];
        out["tab_wars_x"]     = d.tab_x[1];
        out["tab_wars_y"]     = d.tab_y[1];
        out["expanded"]       = static_cast<unsigned>(d.expanded);
        out["declaring"]      = static_cast<unsigned>(d.declare_target);
        out["answering"]      = d.declare_answer;
        out["attack_attached"] = !d.attack_units.empty();
        out["goals"]          = d.decl_goals;
        out["candidates"]     = d.decl_candidates;
        out["price_valid"]    = d.decl_valid;
        out["justified"]      = d.decl_justified;
        out["price_trust"]    = d.decl_trust;
        out["price_alarm"]    = d.decl_alarm;
        out["observers"]      = d.decl_observers;
        // BL-1705: the declaration's "whose opinion turns" rows and May join lists, as drawn.
        out["band_rows"]      = d.decl_band_rows;
        out["join_them"]      = d.decl_join_them;
        out["join_you"]       = d.decl_join_you;
        out["war_rows"]       = d.war_rows;
        out["goal_rows"]      = d.goal_rows; // BL-1709: goal rows drawn in the Wars tab
        out["truce_rows"]     = d.truce_rows;
        out["wars"]           = static_cast<int>(m_world.wars.size());
        out["message"]        = d.message;
        out["peace_with"]     = static_cast<unsigned>(d.peace_with);
        // BL-1706: which joined-war composer is open, by its war's declarer (0 = closed).
        out["joining"]        = static_cast<unsigned>(d.join_key.first);
        out["join_side"]      = d.join_side;
        out["capitulating"]   = static_cast<unsigned>(d.capitulate_key.first);
        out["separating"]     = static_cast<unsigned>(d.separate_key.first);
        // BL-1511: the selector as drawn, and its open list's items.
        out["combo_x"] = d.combo_x;
        out["combo_y"] = d.combo_y;
        {
            sol::table items = st.create_table();
            int ci = 0;
            for (const auto& it : d.combo_items)
            {
                sol::table e = st.create_table();
                e["nation"] = static_cast<unsigned>(it.nation);
                e["x"] = it.x; e["y"] = it.y;
                items[++ci] = e;
            }
            out["combo_items"] = items;
        }
        sol::table rows = st.create_table();
        int k = 0;
        for (const auto& r : d.rows)
        {
            sol::table e = st.create_table();
            e["nation"] = static_cast<unsigned>(r.nation);
            e["x"] = r.x; e["y"] = r.y; e["expanded"] = r.expanded;
            e["hostile_out"] = r.hostile_out; e["hostile_in"] = r.hostile_in;
            e["friends"] = r.friends; e["at_war"] = r.at_war; e["truce"] = r.truce;
            e["access"] = r.access; e["trust"] = r.trust; e["alarm"] = r.alarm;
            // BL-1470: where the Access bar is drawn and the cause line its hover shows.
            e["access_bar_x"] = r.access_bar_x; e["access_bar_y"] = r.access_bar_y;
            e["access_cause"] = r.access_cause;
            rows[++k] = e;
        }
        out["rows"] = rows;
        sol::table presses = st.create_table();
        k = 0;
        for (const auto& p : d.presses)
        {
            sol::table e = st.create_table();
            e["kind"] = p.kind; e["nation"] = static_cast<unsigned>(p.nation);
            e["x"] = p.x; e["y"] = p.y; e["enabled"] = p.enabled; e["reason"] = p.reason;
            presses[++k] = e;
        }
        out["presses"] = presses;
        return out;
    });

    // THE SPACE LEDGER (rail slot 9; docs/ui/ledgers/space.md): what it drew this
    // frame and nothing else — the open view, every tab's press, the launch class
    // and role presses, the destination rows (node, free slots, press), the Launch
    // press with its refusal and quote, the asset rows, the station rows, the
    // crew read. Then THE STATION ELEMENT as the
    // Selection band drew it (BL-1792; SELECTION.md § The station element): the
    // station or satellite it shows (`element`, 0 = not drawn), whether it is a
    // rival's incognito frame (BL-1793), each column's visible span, the grid (each
    // slot's module kind - -1 where unread - edge mark, held mark and state), the
    // module list's presses, the budgets as drawn, the template presses and
    // Upgrade. Verify-only, behind --verify.
    v.set_function("space_ledger", [this]() {
        sol::state& st = m_lua.state();
        const auto& m = m_ui.space;
        sol::table out = st.create_table();
        const auto press_t = [&st](const space_ledger_state::drawn_press& p) {
            sol::table e = st.create_table();
            e["x"] = p.x; e["y"] = p.y; e["enabled"] = p.enabled; e["reason"] = p.reason; e["id"] = p.id;
            return e;
        };
        const auto presses_t = [&](const std::vector<space_ledger_state::drawn_press>& v) {
            sol::table t = st.create_table();
            int k = 0;
            for (const auto& p : v)
                t[++k] = press_t(p);
            return t;
        };
        out["open"]    = m_ui.show_space_ledger;
        out["view"]    = m.view;
        out["message"] = m.message;
        out["view_top"]       = m.view_top;
        out["view_bottom"]    = m.view_bottom;
        sol::table tabs = st.create_table();
        for (int i = 0; i < space_ledger_state::k_tab_count; ++i) // by view index; BL-1798: tabs[5] is Prospecting
        {
            sol::table e = st.create_table();
            e["x"] = m.tab_x[i]; e["y"] = m.tab_y[i];
            tabs[i + 1] = e;
        }
        out["tabs"] = tabs;
        // BL-1798 (prospecting rework): the Prospecting view as drawn - one row per body
        // that can be prospected, mapped or not (provinces revealed / total, goods found,
        // candidate sites). Counts and names only: what the rows print.
        {
            sol::table rows = st.create_table();
            int r = 0;
            for (const auto& p : m.prospect_rows)
            {
                sol::table e = st.create_table();
                e["body"] = p.body_name; e["prospected"] = p.prospected; e["provinces"] = p.provinces;
                e["mapped"] = p.mapped; e["regions"] = p.regions; e["goods"] = p.goods; e["sites"] = p.sites;
                // BL-1815: the prospectors line, the action and the wait, as the row prints them.
                e["rovers"] = p.rovers; e["rate"] = p.rate;
                e["state_text"] = p.state_text; e["action_text"] = p.action_text; e["wait_text"] = p.wait_text;
                // BL-1836 (prospecting body map): whether this is the combo's chosen body,
                // and its combo item's press while the combo is open (-1 when shut).
                e["chosen"] = p.chosen;
                e["x"] = p.x; e["y"] = p.y;
                rows[++r] = e;
            }
            out["prospect_rows"] = rows;
            // BL-1836: the body combo's press, the bodies it offers, the chosen body,
            // and the map's drawn prospected / total province COUNTS - no position on
            // the map, no province or tile.
            out["prospect_combo_x"] = m.prospect_combo_x;
            out["prospect_combo_y"] = m.prospect_combo_y;
            out["prospect_body_count"] = static_cast<int>(m.prospect_rows.size());
            std::string chosen;
            for (const auto& p : m.prospect_rows)
                if (p.chosen)
                    chosen = p.body_name;
            out["prospect_chosen"] = chosen;
            out["prospect_map_drawn"] = m.prospect_map_drawn;
            out["prospect_map_prospected"] = m.prospect_map_prospected;
            out["prospect_map_provinces"] = m.prospect_map_provinces;
        }
        out["launch_class"]  = m.launch_class;
        out["launch_role"]   = m.launch_role;
        out["class_presses"] = presses_t(m.class_presses);
        out["role_presses"]  = presses_t(m.role_presses);
        sol::table nodes = st.create_table();
        int k = 0;
        for (const auto& n : m.node_rows)
        {
            sol::table e = st.create_table();
            e["body"] = static_cast<unsigned>(n.body); e["kind"] = n.kind;
            e["x"] = n.x; e["y"] = n.y; e["free"] = n.free; e["capacity"] = n.capacity; e["chosen"] = n.chosen;
            nodes[++k] = e;
        }
        out["node_rows"]   = nodes;
        // BL-1807 (pad selector): the selector's rows as drawn - each working pad's body
        // name and boost banked / cap, which is lit, and where - and the body the view
        // quotes from. What the rows print, nothing else.
        {
            sol::table pads = st.create_table();
            int r = 0;
            for (const auto& p : m.pad_rows)
            {
                sol::table e = st.create_table();
                e["body"] = static_cast<unsigned>(p.body); e["name"] = p.body_name;
                e["held"] = p.held; e["cap"] = p.cap; e["chosen"] = p.chosen; e["x"] = p.x; e["y"] = p.y;
                pads[++r] = e;
            }
            out["pad_rows"] = pads;
            out["pad_body"] = static_cast<unsigned>(m.pad_body);
        }
        out["launch"]      = press_t(m.launch_press);
        out["launch_cost"] = m.launch_cost;
        sol::table assets = st.create_table();
        k = 0;
        for (const auto& a : m.asset_rows)
        {
            sol::table e = st.create_table();
            e["id"] = static_cast<unsigned>(a.id); e["cls"] = a.cls; e["role"] = a.role; e["state"] = a.state;
            e["covered"] = a.covered; e["x"] = a.x; e["y"] = a.y;
            assets[++k] = e;
        }
        out["asset_rows"]     = assets;
        out["retask_presses"] = presses_t(m.retask_presses);
        out["station_rows"]   = presses_t(m.station_rows);
        out["station"]        = static_cast<unsigned>(m.station);
        out["element"]        = static_cast<unsigned>(m.element);
        out["incognito"]      = m.incognito;
        sol::table cols = st.create_table();
        for (int i = 0; i < 3; ++i)
        {
            sol::table e = st.create_table();
            e["top"] = m.col_top[i]; e["bottom"] = m.col_bottom[i];
            cols[i + 1] = e;
        }
        out["columns"]        = cols;
        out["slot"]           = m.slot;
        out["moving"]         = m.moving;
        out["grid_w"]         = m.grid_w;
        out["grid_h"]         = m.grid_h;
        sol::table slots = st.create_table();
        k = 0;
        for (const auto& s : m.slots)
        {
            sol::table e = st.create_table();
            e["idx"] = s.idx; e["kind"] = s.kind; e["core"] = s.core; e["edge"] = s.edge;
            e["held"] = s.held; e["state"] = s.state; e["x"] = s.x; e["y"] = s.y;
            slots[++k] = e;
        }
        out["slots"]            = slots;
        out["module_presses"]   = presses_t(m.module_presses);
        out["remove"]           = press_t(m.remove_press);
        out["move"]             = press_t(m.move_press);
        out["save"]             = press_t(m.save_press);
        out["upgrade"]          = press_t(m.upgrade_press);
        out["template_presses"] = presses_t(m.template_presses);
        sol::table b = st.create_table();
        b["drawn"] = m.budget.drawn;
        b["power_supply"] = m.budget.power_supply; b["power_draw"] = m.budget.power_draw;
        b["crew_room"] = m.budget.crew_room; b["life_support"] = m.budget.life_support;
        b["crew_aboard"] = m.budget.crew_aboard; b["crew_needed"] = m.budget.crew_needed;
        b["working"] = m.budget.working; b["stopped"] = m.budget.stopped; b["idle_edge"] = m.budget.idle_edge;
        out["budget"] = b;
        sol::table c = st.create_table();
        c["drawn"] = m.crew.drawn; c["pool"] = m.crew.pool; c["cap"] = m.crew.cap;
        c["centres"] = m.crew.centres; c["running"] = m.crew.running; c["rate"] = m.crew.rate;
        c["needed"] = m.crew.needed; c["aboard"] = m.crew.aboard;
        out["crew"] = c;
        return out;
    });

    // Type the Space ledger's template name (the InputText a player types into).
    // Verify-only: a script cannot type into an ImGui field. Clipped to 64 bytes.
    v.set_function("space_template_name", [this](const std::string& name) {
        std::snprintf(m_ui.space.template_name, sizeof(m_ui.space.template_name), "%s", name.c_str());
    });
    // BL-1819: type the space design canvas's name field for the hull it is open on
    // (the InputText a player types into). Verify-only, as space_template_name; it
    // writes the UI field, never the world. Clipped to 32 bytes. False when closed.
    v.set_function("space_design_name", [this](const std::string& name) -> bool {
        const int h = ui::space_designer_open_hull(m_ui);
        if (h < 0 || h >= static_cast<int>(m_ui.space_designer.name_buf.size()))
            return false;
        auto& buf = m_ui.space_designer.name_buf[static_cast<std::size_t>(h)];
        std::snprintf(buf.data(), buf.size(), "%s", name.c_str());
        m_ui.space_designer.name_drafted[static_cast<std::size_t>(h)] = true;
        return true;
    });

    // BL-1925 (rocket trade UI). READS of what the rocket surfaces drew this frame - the
    // words, and where each control landed, so a check presses the real one. No tile
    // position, no figure the screen does not show. Verify-only, behind --verify.
    const auto rocket_press = [](sol::state& st, const ui_state::rocket_press& p) {
        sol::table t = st.create_table();
        t["label"] = p.label; t["x"] = p.x; t["y"] = p.y;
        t["enabled"] = p.enabled; t["active"] = p.active; t["reason"] = p.reason;
        return t;
    };
    // The Launchpad's section of the building card.
    v.set_function("rocket_pad", [this, rocket_press]() {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        const auto& p   = m_ui.rocket.pad;
        out["drawn"]      = p.pad != null_entity;
        out["rockets"]    = p.rockets;
        out["boost"]      = p.boost;
        out["door"]       = rocket_press(st, p.door);
        out["round_trip"] = rocket_press(st, p.arrivals[0]);
        out["one_way"]    = rocket_press(st, p.arrivals[1]);
        out["method"]     = rocket_press(st, p.method);
        sol::table ms = st.create_table();
        int n = 0;
        for (const auto& m : p.methods)
            ms[++n] = rocket_press(st, m);
        out["methods"] = ms;
        return out;
    });
    // The Market ledger's Rockets tab.
    v.set_function("rocket_trade", [this, rocket_press]() {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        const auto& t   = m_ui.rocket.trade;
        out["drawn"]   = t.drawn;
        out["tab"]     = rocket_press(st, t.tab);
        out["empty"]   = t.empty;
        out["message"] = t.message;
        sol::table ps = st.create_table();
        int n = 0;
        for (const auto& p : t.pairs)
        {
            sol::table r = st.create_table();
            r["head"] = p.head; r["verdict"] = p.verdict; r["flies"] = p.flies; r["open"] = p.open;
            r["trip"] = p.trip; r["weight"] = p.weight; r["boost"] = p.boost;
            r["profit"] = p.profit; r["reason"] = p.reason;
            r["fold"] = rocket_press(st, p.fold); r["full"] = rocket_press(st, p.full);
            r["form_good"] = rocket_press(st, p.form_good); r["form_qty"] = rocket_press(st, p.form_qty);
            r["add"] = rocket_press(st, p.add);
            sol::table load = st.create_table();
            int k = 0;
            for (const std::string& g : p.load)
                load[++k] = g;
            r["load"] = load;
            sol::table os = st.create_table();
            k = 0;
            for (const auto& o : p.orders)
            {
                sol::table row = st.create_table();
                row["good"] = o.good; row["qty"] = o.qty;
                row["edit"] = rocket_press(st, o.edit); row["clear"] = rocket_press(st, o.clear);
                os[++k] = row;
            }
            r["orders"] = os;
            ps[++n] = r;
        }
        out["pairs"] = ps;
        return out;
    });
    // The rocket marks the Supply lens drew on the space rung, and the open card's text.
    v.set_function("rocket_marks", [this]() {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        out["hover"] = m_ui.rocket.hover;
        int n = 0;
        for (const ui::space_rocket_mark& m : ui::space_rocket_marks())
        {
            sol::table row = st.create_table();
            row["x"] = m.at.x; row["y"] = m.at.y;
            out[++n] = row;
        }
        return out;
    });
    // STAGING. Two of the player's Launchpads at work on two bodies: after
    // `space_ledger_fixture` (the home pad, the technology), a second pad and its body's
    // market on the nearest other body with ground, both pads with whole rockets and full
    // boost, the home shelf stocked with two goods and the far market short of them.
    // `far_staffed(false)` then stops the far pad. Returns whether it staged, nothing else.
    v.set_function("rocket_trade_fixture", [this]() {
        const entity_id nation = viewing_nation(m_world);
        const auto nit = m_world.nations.find(nation);
        if (nit == m_world.nations.end())
            return false;
        const entity_id home = space_home_body_of(m_world, nation);
        const std::vector<entity_id> before = rocket_trade_pads(m_world, nation);
        if (before.empty())
            return false;
        // The nearest body, by days, that holds ground.
        std::map<entity_id, entity_id> ground; // body -> its lowest tile
        for (const auto& [tid, tc] : m_world.tiles)
            if (tc.body != home)
            {
                auto [it, fresh] = ground.emplace(tc.body, tid);
                if (!fresh && tid < it->second)
                    it->second = tid;
            }
        entity_id tile = null_entity;
        int32_t   best = 0;
        for (const auto& [body, tid] : ground)
            if (const int32_t d = rocket_trip_days(m_world, home, body); d > 0 && (tile == null_entity || d < best))
            {
                tile = tid;
                best = d;
            }
        if (tile == null_entity)
            return false;
        building_component bc{};
        bc.tile = tile;
        bc.type = building_type::launchpad;
        bc.workforce_assigned = 1.0f;
        const entity_id id = m_world.create_entity();
        m_world.buildings[id]  = bc;
        m_world.stockpiles[id] = stockpile_component{};
        nit->second.state_assets.push_back(id);
        maybe_spawn_market(m_world, m_registry, m_world.tiles.at(tile).body, tile);
        for (const entity_id p : rocket_trade_pads(m_world, nation))
        {
            building_component& b = m_world.buildings.at(p);
            b.boost   = m_registry.space_assets().boost_cap;
            b.rockets = m_registry.rockets().pad_storage;
            const entity_id mid = space_market_on_body(m_world, b.tile, m_world.tiles.at(b.tile).body);
            const auto mit = m_world.markets.find(mid);
            if (mit == m_world.markets.end())
                return false;
            for (const resource_type r : {resource_type::steel, resource_type::food_rations})
            {
                const std::size_t i = static_cast<std::size_t>(r);
                const bool far_side = p == id;
                const float base = mit->second.base_price[i] > 0.0f ? mit->second.base_price[i] : 50.0f;
                mit->second.base_price[i] = base;
                mit->second.price[i]      = far_side ? base * 20.0f : base * 0.5f;
                mit->second.inventory[i]  = far_side ? 0.0f : 5000.0f;
                mit->second.demand[i]     = far_side ? 500.0f : 0.0f;
            }
        }
        return true;
    });
    // STAGING. Stop or staff every one of the player's pads off its home body, so a rocket
    // reaching one waits over it and the surfaces say why.
    v.set_function("rocket_far_staffed", [this](bool on) {
        const entity_id nation = viewing_nation(m_world);
        for (const entity_id p : rocket_trade_pads(m_world, nation))
            if (rocket_pad_body(m_world, nation, p) != space_home_body_of(m_world, nation))
                m_world.buildings.at(p).workforce_assigned = on ? 1.0f : 0.0f;
    });
    // STAGING. Destroy the player's first flight where it stands and hand its loss on by the
    // day report's own path. Returns whether there was one.
    v.set_function("stage_rocket_loss", [this]() {
        const entity_id nation = viewing_nation(m_world);
        for (auto it = m_world.rocket_flights.begin(); it != m_world.rocket_flights.end(); ++it)
        {
            const rocket_flight& f = it->second;
            if (f.nation != nation)
                continue;
            rocket_loss l{f.nation, f.kind, f.phase, f.from_body, f.to_body, f.node, 0.0f, f.colonists};
            for (const rocket_cargo& g : f.cargo)
                l.cargo += g.qty;
            m_world.rocket_flights.erase(it);
            ui::note_rocket_losses(m_world, {l}, m_ui);
            return true;
        }
        return false;
    });

    // THE SPACE LEDGER'S STAGING FIXTURE. Gives the player nation what a launch
    // needs, so the ledger's presses can be made through the real seam: every
    // Digitisation node held (less one side of each pick-one pair - the side that
    // carries no near-space key goes; far-space keys stay closed by construction),
    // a completed, staffed Launchpad and Astronaut Training Centre on its capital
    // tile, 40 astronauts, a treasury of at least 5M, and the home market's shelf
    // stocked with spacecraft components and propellant. Founds NO station: the
    // script launches the core through the ledger. Returns whether it staged and
    // counts only - no position, no tile. Verify-only, behind --verify.
    v.set_function("space_ledger_fixture", [this]() {
        sol::state& st = m_lua.state();
        sol::table out = st.create_table();
        out["ok"] = false;
        const entity_id nation = viewing_nation(m_world);
        const auto nit = m_world.nations.find(nation);
        if (nit == m_world.nations.end())
            return out;
        nation_component& nc = nit->second;
        // Every node, less the non-space side of each exclusive pair.
        const auto carries_space_key = [](int n) {
            for (const std::string_view key : space_keys::near_space)
                if (node_has_mechanic(n, key))
                    return true;
            return false;
        };
        auto& held = m_world.nation_tech[nation].held;
        held.set();
        for (int n = 0; n < io::dg::node_count; ++n)
        {
            const int ex = io::dg::nodes[static_cast<std::size_t>(n)].excludes;
            if (ex < 0 || !held.test(static_cast<std::size_t>(n)) || !held.test(static_cast<std::size_t>(ex)))
                continue;
            held.reset(static_cast<std::size_t>(carries_space_key(n) ? ex : n));
        }
        nc.astronauts = std::max(nc.astronauts, 40);
        nc.treasury   = std::max(nc.treasury, 5.0e6f);
        // The pad and the centre stand on the capital tile, when it is on the home body.
        const entity_id home = space_home_body_of(m_world, nation);
        entity_id tile = nc.capital_tile;
        if (const auto tit = m_world.tiles.find(tile); tit == m_world.tiles.end() || tit->second.body != home)
            tile = null_entity;
        int staged = 0;
        const auto stage = [&](building_type type) {
            building_component bc{};
            bc.tile = tile;
            bc.type = type;
            bc.workforce_assigned = 1.0f;
            bc.ticks_remaining = 0;
            const entity_id id = m_world.create_entity();
            m_world.buildings[id]  = bc;
            m_world.stockpiles[id] = stockpile_component{};
            nc.state_assets.push_back(id);
            ++staged;
        };
        if (tile != null_entity)
        {
            if (!space_has_staffed_pad(m_world, nation, home))
                stage(building_type::launchpad);
            stage(building_type::astronaut_training_centre);
        }
        out["staged"] = staged;
        // A pad banks boost day by day (SPACE_ASSETS.md § Boost); a staged one starts
        // empty, so every launch the ledger check presses was refused for boost.
        for (const entity_id b : nc.state_assets)
            if (auto bit = m_world.buildings.find(b);
                bit != m_world.buildings.end() && bit->second.type == building_type::launchpad)
            {
                bit->second.boost   = space_asset_params{}.boost_cap;
                bit->second.rockets = m_registry.rockets().pad_storage; // BL-1922: a launch uses one up
            }
        bool shelf = false;
        if (const auto mit = m_world.markets.find(space_home_market(m_world, nation)); mit != m_world.markets.end())
        {
            for (const resource_type r : {resource_type::spacecraft_components, resource_type::propellant})
            {
                const std::size_t i = static_cast<std::size_t>(r);
                mit->second.inventory[i] = std::max(mit->second.inventory[i], 100000.0f);
                if (!(mit->second.price[i] > 0.0f))
                    mit->second.price[i] = mit->second.base_price[i] > 0.0f ? mit->second.base_price[i] : 100.0f;
            }
            shelf = true;
        }
        out["shelf"]      = shelf;
        out["pad"]        = space_has_staffed_pad(m_world, nation, home);
        out["astronauts"] = nc.astronauts;
        out["home_body"]  = static_cast<unsigned>(home); // the body whose node rows the script presses
        out["ok"]         = shelf && space_has_staffed_pad(m_world, nation, home);
        return out;
    });

    v.set_function("military_ledger", [this]() {
        sol::state& st = m_lua.state();
        const auto& m = m_ui.military;
        sol::table out = st.create_table();
        out["open"]       = m_ui.show_military_ledger;
        out["view"]       = m.view;
        out["base"]       = static_cast<unsigned>(m.base);
        out["tab_recruit_x"] = m.tab_x[0];
        out["tab_recruit_y"] = m.tab_y[0];
        out["tab_design_x"]  = m.tab_x[1];
        out["tab_design_y"]  = m.tab_y[1];
        out["tab_goods_x"]   = m.tab_goods_x; // BL-1868: the Goods tab, the player's own SHQs only
        out["tab_goods_y"]   = m.tab_goods_y;
        out["shq_count"]     = m.shq_count;
        out["auto_x"] = m.auto_x; out["auto_y"] = m.auto_y; // the Goods tab's Auto press
        out["goods_rows"]    = m.goods_rows;
        out["no_base_x"]  = m.no_base_x;
        out["no_base_y"]  = m.no_base_y;
        out["queue_rows"] = m.queue_rows;
        out["message"]    = m.raise_pressed ? m_ui.construction.last_message : std::string();
        sol::table bases = st.create_table();
        int k = 0;
        for (const auto& b : m.bases)
        {
            sol::table e = st.create_table();
            e["id"] = static_cast<unsigned>(b.id);
            e["x"] = b.x; e["y"] = b.y; e["units"] = b.units;
            bases[++k] = e;
        }
        out["bases"] = bases;
        sol::table raises = st.create_table();
        k = 0;
        for (const auto& r : m.raises)
        {
            sol::table e = st.create_table();
            e["row"] = static_cast<int>(r.row);
            e["name"] = std::string(unit_roster_table()[r.row].name);
            e["x"] = r.x; e["y"] = r.y;
            e["fieldable"] = r.fieldable; e["enabled"] = r.enabled;
            e["price"] = r.price; e["reason"] = r.reason;
            e["name_x"] = r.name_x; e["name_y"] = r.name_y;
            // BL-1833: the recruits this row's hire spends (BL-1748: its class's
            // establishment), the figure the row's shortfall reason quotes as "Needs N".
            e["recruits"] = hire_unit_recruits(r.row);
            raises[++k] = e;
        }
        out["raises"] = raises;
        // The Design tab's class rows: each one's press opens the unit designer.
        sol::table classes = st.create_table();
        k = 0;
        for (const auto& c : m.class_rows)
        {
            sol::table e = st.create_table();
            e["cls"] = c.cls; e["x"] = c.x; e["y"] = c.y;
            classes[++k] = e;
        }
        out["classes"] = classes;
        // BL-1472 (theatre tabs): each theatre tab drawn under Recruit / Design (its
        // press, whether it is the active one, its count), and the theatre each tab
        // shows; then the Air picker's airbases, every air row's Raise press, the
        // player's wing rows, the Design tab's air class rows and the Sea stub's
        // ports. On screen already.
        static const char* const k_theatres[4] = {"land", "air", "sea", "space"}; // BL-1609: Design adds Space
        sol::table ttabs = st.create_table();
        k = 0;
        for (const auto& h : m.theatre_tabs)
        {
            sol::table e = st.create_table();
            e["tab"] = h.tab;
            e["theatre"] = std::string(k_theatres[std::clamp(h.theatre, 0, 3)]);
            e["x"] = h.x; e["y"] = h.y; e["active"] = h.active; e["count"] = h.count;
            ttabs[++k] = e;
        }
        out["theatre_tabs"]   = ttabs;
        out["recruit_theatre"] = std::string(k_theatres[std::clamp(m.theatre[0], 0, 3)]); // BL-1800: Recruit adds Space
        out["design_theatre"]  = std::string(k_theatres[std::clamp(m.theatre[1], 0, 3)]);
        sol::table ports = st.create_table();
        k = 0;
        for (const auto& b : m.ports)
        {
            sol::table e = st.create_table();
            e["id"] = static_cast<unsigned>(b.id); e["x"] = b.x; e["y"] = b.y;
            ports[++k] = e;
        }
        out["ports"]    = ports;
        out["sea_base"] = static_cast<unsigned>(m.sea_base);
        sol::table abases = st.create_table();
        k = 0;
        for (const auto& b : m.air_bases)
        {
            sol::table e = st.create_table();
            e["id"] = static_cast<unsigned>(b.id); e["x"] = b.x; e["y"] = b.y; e["wings"] = b.units;
            abases[++k] = e;
        }
        out["air_bases"]   = abases;
        out["air_base"]    = static_cast<unsigned>(m.air_base);
        out["air_message"] = m.raise_pressed ? m.air_message : std::string();
        sol::table araises = st.create_table();
        k = 0;
        for (const auto& r : m.air_raises)
        {
            sol::table e = st.create_table();
            e["row"] = static_cast<int>(r.row);
            e["name"] = std::string(air_roster_table()[r.row].name);
            e["x"] = r.x; e["y"] = r.y;
            e["fieldable"] = r.fieldable; e["enabled"] = r.enabled;
            e["price"] = r.price; e["reason"] = r.reason;
            e["name_x"] = r.name_x; e["name_y"] = r.name_y;
            araises[++k] = e;
        }
        out["air_raises"] = araises;
        sol::table wrows = st.create_table();
        k = 0;
        for (const auto& r : m.wing_rows)
        {
            sol::table e = st.create_table();
            e["id"] = static_cast<unsigned>(r.id); e["x"] = r.x; e["y"] = r.y;
            wrows[++k] = e;
        }
        out["wing_rows"] = wrows;
        sol::table aclasses = st.create_table();
        k = 0;
        for (const auto& c : m.air_class_rows)
        {
            sol::table e = st.create_table();
            e["cls"] = c.cls; e["x"] = c.x; e["y"] = c.y;
            aclasses[++k] = e;
        }
        out["air_classes"] = aclasses;
        // BL-1534: the Sea tab's rows, as the Air tab's.
        sol::table sraises = st.create_table();
        k = 0;
        for (const auto& r : m.sea_raises)
        {
            sol::table e = st.create_table();
            e["row"] = static_cast<int>(r.row); e["x"] = r.x; e["y"] = r.y;
            e["fieldable"] = r.fieldable; e["enabled"] = r.enabled; e["price"] = r.price; e["reason"] = r.reason;
            e["name_x"] = r.name_x; e["name_y"] = r.name_y;
            sraises[++k] = e;
        }
        out["sea_raises"] = sraises;
        // A row's card frozen now (hover_card.hpp freezable_tooltip): its cells take hover.
        out["card_frozen"] = ui::freezable_tooltip_frozen();
        out["sea_message"] = m.sea_message;
        sol::table srows = st.create_table();
        k = 0;
        for (const auto& r : m.ship_rows)
        {
            sol::table e = st.create_table();
            e["id"] = static_cast<unsigned>(r.id); e["x"] = r.x; e["y"] = r.y;
            srows[++k] = e;
        }
        out["ship_rows"] = srows;
        sol::table sclasses = st.create_table();
        k = 0;
        for (const auto& c : m.sea_class_rows)
        {
            sol::table e = st.create_table();
            e["cls"] = c.cls; e["x"] = c.x; e["y"] = c.y;
            sclasses[++k] = e;
        }
        out["sea_classes"] = sclasses;
        // BL-1800: the Recruit Space tab as drawn - each (site, hull) row's Raise press and
        // its door onto the space design canvas, whether Raise is live, the cost and boost
        // the row prints and why it is greyed. On screen already.
        sol::table sp = st.create_table();
        k = 0;
        for (const auto& r : m.space_raises)
        {
            sol::table e = st.create_table();
            e["site"] = static_cast<unsigned>(r.site); e["at_station"] = r.at_station; e["hull"] = r.hull;
            e["x"] = r.x; e["y"] = r.y; e["name_x"] = r.name_x; e["name_y"] = r.name_y;
            e["enabled"] = r.enabled; e["price"] = r.price; e["boost"] = r.boost; e["reason"] = r.reason;
            e["obsolete"] = r.obsolete; // BL-1819
            e["build_days"] = r.build_days; // BL-1828: the days the row prints
            sp[++k] = e;
        }
        out["space_raises"] = sp;
        // BL-1829: the raising-site picker as drawn - each row's press, and the chosen site.
        sol::table ss = st.create_table();
        k = 0;
        for (const auto& r : m.space_site_rows)
        {
            sol::table e = st.create_table();
            e["site"] = static_cast<unsigned>(r.id); e["at_station"] = r.at_station; e["x"] = r.x; e["y"] = r.y;
            ss[++k] = e;
        }
        out["space_site_rows"] = ss;
        out["space_site"] = static_cast<unsigned>(m.space_site);
        // BL-1828: the "Under construction" rows as drawn - each hull's days left of its total.
        sol::table sb = st.create_table();
        k = 0;
        for (const auto& r : m.space_building)
        {
            sol::table e = st.create_table();
            e["unit"] = static_cast<unsigned>(r.unit); e["hull"] = r.hull; e["site"] = static_cast<unsigned>(r.site);
            e["days_left"] = r.days_left; e["days_total"] = r.days_total; e["waiting"] = r.waiting;
            e["x"] = r.x; e["y"] = r.y;
            sb[++k] = e;
        }
        out["space_building"] = sb;
        // BL-1819: Recruit Space's "Show obsolete (n)" checkbox as drawn.
        out["space_show_obsolete"]   = m.show_obsolete_space;
        out["space_obsolete_hidden"] = m.space_obsolete_hidden;
        out["space_show_obsolete_x"] = m.space_show_obsolete_x;
        out["space_show_obsolete_y"] = m.space_show_obsolete_y;
        out["space_sites"]  = m.space_sites;
        out["space_message"] = m.space_raise_hull >= 0 ? m_ui.space.message : std::string();
        return out;
    });

    // BL-1472 (HEADER.md § Contents, Recruits): the header's three recruit readouts as
    // they drew - land, air, sea - each one's numbers (held, cap, the quarter's output),
    // its bar's fill, its centre (the hover), whether its tooltip shows; and the fit
    // ladder's step (0 "held / cap", 1 held alone, 2 glyph and bar). `drawn` is false
    // until the header has drawn. All of it is on screen.
    v.set_function("header_recruits", [this]() {
        sol::state& st = m_lua.state();
        const ui::header_recruits_record& r = ui::header_recruits_drawn();
        sol::table out = st.create_table();
        out["drawn"] = r.frame >= 0;
        out["fit"]   = r.fit;
        out["runway"] = r.runway; out["room"] = r.room; out["money_used"] = r.money_used;
        out["runway_full"] = r.runway_full; out["runway_value"] = r.runway_value;
        out["money_tip"] = r.money_tip_frame >= 0 && r.money_tip_frame == r.frame; // BL-1512
        static const char* const k_theatres[3] = {"land", "air", "sea"};
        for (int t = 0; t < 3; ++t)
        {
            const ui::header_recruit_drawn& d = r.theatre[t];
            sol::table e = st.create_table();
            e["held"] = d.held; e["cap"] = d.cap; e["output"] = d.output;
            e["bar"] = d.bar; e["x"] = d.x; e["y"] = d.y; e["hovered"] = d.hovered;
            out[k_theatres[t]] = e;
        }
        return out;
    });

    // BL-1463 (MILITARY.md § Recruits): the player nation's three recruit pools as the
    // WORLD holds them, for the header's readouts (BL-1472) to be checked against - the pool read off
    // the nation's own field, and the running bases counted here from its state assets
    // (complete, not decommissioned, not idled), with the authored rate. Nation-level
    // counts only: nothing the strip and its tooltip do not already show.
    v.set_function("recruit_pools", [this]() {
        sol::state& st = m_lua.state();
        sol::table out = st.create_table();
        const entity_id nation = viewing_seat(m_world);
        const auto nit = m_world.nations.find(nation);
        const recruit_params& rp = m_registry.military().recruits;
        for (int t = 0; t < 3; ++t)
        {
            const building_type want = t == 0 ? building_type::military_base
                                     : t == 1 ? building_type::airbase : building_type::port;
            int bases = 0;
            if (nit != m_world.nations.end())
            {
                std::vector<entity_id> seen(nit->second.state_assets.begin(), nit->second.state_assets.end());
                std::sort(seen.begin(), seen.end());
                seen.erase(std::unique(seen.begin(), seen.end()), seen.end());
                for (const entity_id bid : seen)
                {
                    const auto bit = m_world.buildings.find(bid);
                    if (bit != m_world.buildings.end() && bit->second.type == want
                        && bit->second.ticks_remaining <= 0 && !bit->second.decommissioned
                        && !bit->second.state_idle)
                        ++bases;
                }
            }
            sol::table e = st.create_table();
            e["held"]  = nit == m_world.nations.end() ? 0
                        : (t == 0 ? nit->second.land_recruits
                           : t == 1 ? nit->second.air_recruits : nit->second.sea_recruits);
            e["bases"] = bases;
            e["rate"]  = t == 0 ? rp.land_per_base : t == 1 ? rp.air_per_base : rp.sea_per_port;
            e["cap"]   = recruit_cap(m_world, m_registry, nation, static_cast<recruit_theatre>(t));
            out[t == 0 ? "land" : t == 1 ? "air" : "sea"] = e;
        }
        return out;
    });

    // BL-1463: a verify STAGING write - put @p n recruits into the player nation's pool
    // of @p theatre ("land" / "air"), so a Raise press can be made in a world whose bases
    // have not run a quarter yet (pools open at zero). Not held to the cap, as a refund
    // is not; clamped to the save's pool ceiling. Returns the pool after, -1 if refused.
    v.set_function("grant_recruits", [this](const std::string& theatre, int n) -> int {
        const auto nit = m_world.nations.find(viewing_seat(m_world));
        if (nit == m_world.nations.end() || n < 0 || (theatre != "land" && theatre != "air" && theatre != "sea"))
            return -1;
        int32_t& pool = theatre == "land" ? nit->second.land_recruits : theatre == "air" ? nit->second.air_recruits : nit->second.sea_recruits;
        pool = static_cast<int32_t>(std::min<int64_t>(static_cast<int64_t>(pool) + n, k_recruit_pool_max));
        return pool;
    });

    // THE WAR FIXTURE (Ben, 2026-11-27, the standing rules' twelfth grant): a verify
    // STAGING call for the saturated-front scenario. It picks the player nation's land
    // neighbour across the longest shared front, fills both nations' war chests
    // (treasury, land recruits, a deep shelf of every good at each home market), puts the
    // two at war, raises `per_class` units of each land class per front on each side
    // through the real hire verb at each side's nearest base (the musters completed at
    // once), assigns them to the fronts facing the enemy and sets every such front to
    // Push. Returns COUNTS ONLY - the neighbour's id, fronts and units raised per side,
    // the war's verb results - and no position. Verify-only, behind --verify.
    v.set_function("war_fixture", [this](sol::optional<int> per_class_opt) -> sol::table {
        sol::state& st = m_lua.state();
        sol::table out = st.create_table();
        out["ok"] = false;
        world& w = m_world;
        const int per_class = std::clamp(per_class_opt.value_or(2), 1, 8);
        const entity_id A = viewing_seat(w);
        if (w.nations.find(A) == w.nations.end())
        {
            out["why"] = "no player nation";
            return out;
        }
        // 1. The neighbour across the longest shared front (ascending nation id on a tie).
        std::map<entity_id, std::size_t> span_of;
        for (const front& f : derive_fronts(w, A))
            if (w.nations.find(f.neighbour) != w.nations.end())
                span_of[f.neighbour] += f.span.size();
        entity_id B = null_entity;
        std::size_t best = 0;
        for (const auto& [n, s] : span_of)
            if (s > best)
            {
                best = s;
                B = n;
            }
        if (B == null_entity)
        {
            out["why"] = "the player nation has no land neighbour";
            return out;
        }
        const int tick = static_cast<int>(m_sim_loop.day_tick());
        // 2. The war chests: money, men, and a deep shelf of every good at home.
        for (const entity_id n : {A, B})
        {
            if (float* purse = purse_of(w, n))
                *purse += 5.0e8f;
            w.nations.at(n).land_recruits = k_recruit_pool_max / 2;
            if (const entity_id mid = corp_home_market(w, n, w.home_body); mid != null_entity)
                for (std::size_t g = 0; g < resource_count; ++g)
                    w.markets.at(mid).inventory[g] += 2.0e5f;
        }
        // 3. The war: A declares on B over B's border provinces, B answers over A's.
        const auto border_provinces = [&](entity_id n, entity_id facing) {
            std::vector<uint32_t> g;
            for (const front& f : derive_fronts(w, n))
                if (f.neighbour == facing)
                    for (const entity_id tl : f.span)
                        if (const uint32_t pr = w.provinces.province_of(tl);
                            pr != 0 && g.size() < 3 && std::find(g.begin(), g.end(), pr) == g.end())
                            g.push_back(pr);
            return g;
        };
        const auto war_verb = [&](entity_id actor, entity_id other, corp_verb verb, const std::vector<uint32_t>& goals) {
            corp_command cmd;
            cmd.tick = tick;
            cmd.corp = actor;
            cmd.counterparty = other;
            cmd.verb = verb;
            for (auto& slot : cmd.air_provinces) slot = no_province;
            for (std::size_t i = 0; i < goals.size() && i < cmd.air_provinces.size(); ++i)
                cmd.air_provinces[i] = goals[i];
            return std::string(agent_protocol::result_name(apply_corp_command(w, m_registry, cmd)));
        };
        out["declare"] = war_verb(A, B, corp_verb::declare_war, border_provinces(B, A));
        out["answer"]  = war_verb(B, A, corp_verb::answer_war, border_provinces(A, B));
        out["b_hostile"] = war_verb(B, A, corp_verb::declare_hostile, {}); // applied, or already so
        // 4. Raise: per front facing the enemy, per land class, `per_class` units at the
        // side's base nearest the front's key, through the hire verb's own checks.
        const land_class classes[] = { land_class::infantry, land_class::motorised, land_class::mechanised,
                                       land_class::armour, land_class::light_armour, land_class::artillery };
        std::set<entity_id> before;
        for (const auto& [uid, u] : w.units) before.insert(uid);
        sol::table raised = st.create_table();
        std::map<entity_id, std::vector<front>> facing;
        for (const entity_id n : {A, B})
        {
            const entity_id enemy = n == A ? B : A;
            for (const front& f : derive_fronts(w, n))
                if (f.neighbour == enemy)
                    facing[n].push_back(f);
            std::vector<entity_id> bases; // completed military bases it holds, ascending id
            for (const auto& [bid, bc] : w.buildings)
                if (bc.type == building_type::military_base && bc.ticks_remaining <= 0 && !bc.decommissioned
                    && owner_holds(w, n, bid))
                    bases.push_back(bid);
            // A world opens with no military base (the AI builds them later): stage one,
            // complete, on the first free tile of each facing front's span where the
            // placement rules allow a base, so each front has a muster point behind it.
            if (bases.empty())
            {
                std::unordered_set<entity_id> occupied;
                for (const auto& [bid, bc] : w.buildings) occupied.insert(bc.tile);
                const placement_gate gate = m_registry.placement_gate_for(building_type::military_base, no_recipe);
                for (const front& f : facing[n])
                    for (const entity_id tl : f.span)
                    {
                        if (occupied.count(tl) != 0
                            || !placement_rules::can_place_in_world(w, tl, building_type::military_base,
                                                                    resource_type::iron_ore, -1.0f, n, gate))
                            continue;
                        const entity_id bid = w.create_entity();
                        building_component bc;
                        bc.tile = tl;
                        bc.type = building_type::military_base;
                        w.buildings[bid]  = bc;
                        w.stockpiles[bid] = stockpile_component{};
                        w.nations.at(n).state_assets.push_back(bid);
                        occupied.insert(tl);
                        bases.push_back(bid);
                        break;
                    }
                invalidate_logistics_caches(w);
            }
            std::sort(bases.begin(), bases.end());
            sol::table by_class = st.create_table();
            int hired = 0;
            std::string refusal; // the first hire check that refused, for the reader
            for (const front& f : facing[n])
            {
                entity_id base_tile = null_entity;
                int closest = std::numeric_limits<int>::max();
                for (const entity_id bid : bases)
                {
                    const entity_id bt = w.buildings.at(bid).tile;
                    if (const int d = tile_hex_steps(w, bt, f.key); d >= 0 && d < closest)
                    {
                        closest = d;
                        base_tile = bt;
                    }
                }
                if (base_tile == null_entity)
                    continue;
                for (const land_class lc : classes)
                {
                    int row = -1; // the newest row of the class the nation fields (last that passes)
                    const auto& table = unit_roster_table();
                    for (std::size_t r = 0; r < table.size(); ++r)
                        if (land_class_for(table[r]) == lc)
                        {
                            const corp_command_result chk =
                                hire_unit_check(w, m_registry, n, base_tile, static_cast<uint16_t>(r));
                            if (chk == corp_command_result::applied)
                                row = static_cast<int>(r);
                            else if (refusal.empty())
                                refusal = agent_protocol::result_name(chk);
                        }
                    if (row < 0)
                        continue;
                    for (int k = 0; k < per_class; ++k)
                    {
                        corp_command cmd;
                        cmd.tick = tick;
                        cmd.corp = n;
                        cmd.verb = corp_verb::hire_unit;
                        cmd.tile = base_tile;
                        cmd.unit_type = static_cast<uint16_t>(row);
                        if (apply_corp_command(w, m_registry, cmd) == corp_command_result::applied)
                        {
                            ++hired;
                            const std::string cname = std::to_string(static_cast<int>(lc));
                            by_class[cname] = by_class.get_or(cname, 0) + 1;
                        }
                    }
                }
            }
            raised[n == A ? "player" : "enemy"] = hired;
            raised[n == A ? "player_bases" : "enemy_bases"] = static_cast<int>(bases.size());
            raised[n == A ? "player_refusal" : "enemy_refusal"] = refusal;
            raised[n == A ? "player_by_class" : "enemy_by_class"] = by_class;
        }
        advance_musters_days(w, 400, tick); // every muster completes now
        // 5. Assign each new unit to its side's front nearest it, then Push every such front.
        int assigned_a = 0, assigned_b = 0, pushes = 0;
        for (const auto& [uid, u] : w.units)
        {
            if (before.count(uid) != 0 || (u.owner != A && u.owner != B) || u.position == null_entity)
                continue;
            const std::vector<front>& fs = facing[u.owner];
            const front* pick = nullptr;
            int closest = std::numeric_limits<int>::max();
            for (const front& f : fs)
                if (const int d = tile_hex_steps(w, u.position, f.key); d >= 0 && d < closest)
                {
                    closest = d;
                    pick = &f;
                }
            if (pick == nullptr)
                continue;
            corp_command cmd;
            cmd.tick = tick;
            cmd.corp = u.owner;
            cmd.verb = corp_verb::assign_front;
            cmd.subject = uid;
            cmd.tile = pick->key;
            if (apply_corp_command(w, m_registry, cmd) == corp_command_result::applied)
                ++(u.owner == A ? assigned_a : assigned_b);
        }
        for (const entity_id n : {A, B})
            for (const front& f : facing[n])
            {
                corp_command cmd;
                cmd.tick = tick;
                cmd.corp = n;
                cmd.verb = corp_verb::set_front_order;
                cmd.tile = f.key;
                cmd.order = 1;
                if (apply_corp_command(w, m_registry, cmd) == corp_command_result::applied)
                    ++pushes;
            }
        // 6. THE LINE AT DECLARATION (Ben, 2026-11-27): every unit assigned to a facing
        // front stands on its hold slot now - the line spread across the span as the
        // front's own hold step spaces it, batteries behind - so the war opens on a full,
        // even front rather than on columns still marching from their bases.
        int placed_a = 0, placed_b = 0;
        for (const entity_id n : {A, B})
            for (const front& f : facing[n])
            {
                std::vector<entity_id> members;
                for (const auto& [uid, u] : w.units)
                    if (u.owner == n && u.front == f.key && u.count > 0)
                        members.push_back(uid);
                std::sort(members.begin(), members.end());
                const std::vector<entity_id> slots = front_hold_slots(w, m_registry, f, members);
                for (std::size_t m = 0; m < members.size(); ++m)
                {
                    if (slots[m] == null_entity)
                        continue;
                    unit_component& u = w.units.at(members[m]);
                    u.position       = slots[m];
                    u.order          = movement_order{};
                    u.tile_since_day = tick;
                    ++(n == A ? placed_a : placed_b);
                }
            }
        invalidate_logistics_caches(w);
        out["placed"]       = placed_a;
        out["enemy_placed"] = placed_b;
        out["ok"]          = true;
        out["enemy"]       = static_cast<unsigned>(B);
        out["fronts"]      = static_cast<int>(facing[A].size());
        out["enemy_fronts"] = static_cast<int>(facing[B].size());
        out["raised"]      = raised;
        out["assigned"]    = assigned_a;
        out["enemy_assigned"] = assigned_b;
        out["pushes"]      = pushes;
        return out;
    });

    // BL-1450: the wing card and the canvas's right-click assignment — the wing the
    // card drew, its mission presses (enabled, lit, the seam's reason when not),
    // each assigned province's remove press, the wing markers the canvas drew (in
    // GROUND space, the press space), and what a right-click on the hovered
    // province would do with its hover line. All of it is on screen. UI state only.
    v.set_function("wing_card", [this]() {
        sol::state& st = m_lua.state();
        const auto& u = m_ui.wing;
        sol::table out = st.create_table();
        out["wing"]       = static_cast<unsigned>(u.drawn_wing);
        out["message"]    = u.last_message;
        out["hover_kind"] = std::string(u.hover_kind == 1 ? "assign" : u.hover_kind == 2 ? "refused" : "none");
        out["hover_text"] = u.hover_text;
        out["markers_drawn"] = u.markers_drawn;
        sol::table ms = st.create_table();
        int k = 0;
        for (const auto& mi : u.missions)
        {
            sol::table e = st.create_table();
            e["mission"] = mi.mission; e["x"] = mi.x; e["y"] = mi.y;
            e["enabled"] = mi.enabled; e["active"] = mi.active; e["reason"] = mi.reason;
            ms[++k] = e;
        }
        out["missions"] = ms;
        sol::table rs = st.create_table();
        k = 0;
        for (const auto& r : u.removes)
        {
            sol::table e = st.create_table();
            e["province"] = r.province; e["x"] = r.x; e["y"] = r.y;
            rs[++k] = e;
        }
        out["removes"] = rs;
        sol::table mk = st.create_table();
        k = 0;
        for (const auto& r : u.markers)
        {
            sol::table e = st.create_table();
            e["wing"] = static_cast<unsigned>(r.wing); e["x"] = r.x; e["y"] = r.y; e["count"] = r.count;
            mk[++k] = e;
        }
        out["markers"] = mk;
        return out;
    });

    // BL-1534: the ship card and the canvas's right-click order: all of it on screen, as
    // wing_card's. No tile data: a script finds a sea province or a coast by sweeping the
    // pointer and reading the hover line, as the player does.
    v.set_function("ship_card", [this]() {
        sol::state& st = m_lua.state();
        const auto& u = m_ui.ship;
        sol::table out = st.create_table();
        out["ship"]       = static_cast<unsigned>(m_ui.selected_entity == u.drawn_ship ? u.drawn_ship : null_entity);
        out["message"]    = u.last_message;
        out["hover_kind"] = std::string(u.hover_kind == 1 ? "order" : u.hover_kind == 2 ? "refused" : "none");
        out["hover_text"] = u.hover_text;
        out["aboard_rows"]  = u.aboard_rows;
        out["closed_marks"] = u.closed_marks;
        out["loss_marks"]   = u.loss_marks;
        out["loss_rows"]    = m_ui.convoy_loss_rows;
        out["refit_x"] = u.refit_x; out["refit_y"] = u.refit_y;
        out["refit_enabled"] = u.refit_enabled; out["refit_reason"] = u.refit_reason;
        out["recall_x"] = u.recall_x; out["recall_y"] = u.recall_y;
        // A rival's orders are private (BL-068): its card does not state them, nor does this.
        out["status"] = ui::ship_is_players(m_world, u.drawn_ship)
                            ? ui::ship_status_text(m_world, m_registry, u.drawn_ship) : std::string();
        sol::table ms = st.create_table();
        int k = 0;
        for (const auto& mi : u.missions)
        {
            sol::table e = st.create_table();
            e["mission"] = mi.mission; e["x"] = mi.x; e["y"] = mi.y;
            e["enabled"] = mi.enabled; e["active"] = mi.active; e["reason"] = mi.reason;
            ms[++k] = e;
        }
        out["missions"] = ms;
        sol::table rs = st.create_table();
        k = 0;
        for (const auto& r : u.removes)
        {
            sol::table e = st.create_table();
            e["province"] = r.province; e["x"] = r.x; e["y"] = r.y;
            rs[++k] = e;
        }
        out["removes"] = rs;
        sol::table bs = st.create_table();
        k = 0;
        for (const auto& b : u.boards)
        {
            sol::table e = st.create_table();
            e["unit"] = static_cast<unsigned>(b.unit); e["x"] = b.x; e["y"] = b.y;
            bs[++k] = e;
        }
        out["boards"] = bs;
        sol::table mk = st.create_table();
        k = 0;
        for (const auto& r : u.markers)
        {
            sol::table e = st.create_table();
            e["ship"] = static_cast<unsigned>(r.ship); e["x"] = r.x; e["y"] = r.y;
            e["count"] = r.count; e["mine"] = r.mine;
            mk[++k] = e;
        }
        out["markers"] = mk;
        return out;
    });

    // BL-1534: the PLAYER's ships: id, class, mission, zone size, muster days, who is aboard.
    // A rival's are not listed (BL-068). Counts and ids only; no tile data.
    v.set_function("ships", [this]() {
        sol::state& st = m_lua.state();
        sol::table out = st.create_table();
        int k = 0;
        for (const auto& [sid, sh] : m_world.ships)
        {
            if (sh.owner != viewing_seat(m_world))
                continue;
            sol::table e = st.create_table();
            e["id"] = static_cast<unsigned>(sid);
            e["cls"] = static_cast<int>(ship_class_of(sh));
            e["mission"] = static_cast<int>(sh.mission);
            e["provinces"] = static_cast<int>(sh.provinces.size());
            e["muster_days"] = sh.muster_days;
            e["refitting"] = sh.refitting;
            e["aboard"] = static_cast<int>(sh.aboard.size());
            e["landing"] = sh.landing_tile != null_entity;
            e["home_port"] = static_cast<unsigned>(sh.home_port);
            out[++k] = e;
        }
        return out;
    });

    // BL-1534 STAGING: a ship of sea roster row @p row at the player's port @p port (a building
    // id), raised and ready, bypassing the hire as stage_wing does. Returns the ship id, or 0.
    // A rival's ship is staged by naming a building of theirs. Verify-only, behind --verify.
    // BL-1534 STAGING: a built port of the player's on its own ground beside the sea, on the active
    // body, since a seat's opening port may stand on a lake and a lake has no mouth. Returns the
    // building's id, or 0; `verify.buildings()` is the existing read of where it stands. Verify-only.
    v.set_function("stage_sea_port", [this]() -> unsigned {
        const entity_id nation = viewing_nation(m_world);
        if (nation == null_entity)
            return 0u;
        std::vector<entity_id> ids;
        for (const auto& [tid, tc] : m_world.tiles)
            if (tc.body == m_ui.active_body && !placement_rules::is_water_tile(tc.substrate))
                ids.push_back(tid);
        std::sort(ids.begin(), ids.end());
        std::unordered_set<entity_id> occupied;
        for (const auto& [bid, b] : m_world.buildings)
            occupied.insert(b.tile);
        for (const entity_id tid : ids)
        {
            const auto hn = m_world.tile_to_nation.find(tid);
            if (hn == m_world.tile_to_nation.end() || hn->second != nation || occupied.count(tid) != 0)
                continue;
            const entity_id p = m_world.create_entity();
            building_component pc{};
            pc.tile = tid;
            pc.type = building_type::port; // built + active: ticks_remaining 0
            m_world.buildings[p] = pc;
            if (port_mouth_tile(m_world, p) != null_entity)
            {
                m_world.nations.at(nation).state_assets.push_back(p);
                invalidate_logistics_caches(m_world);
                return static_cast<unsigned>(p);
            }
            m_world.buildings.erase(p);
        }
        return 0u;
    });

    v.set_function("stage_ship", [this](unsigned port, int row, sol::optional<bool> rival) -> unsigned {
        const auto bit = m_world.buildings.find(static_cast<entity_id>(port));
        if (bit == m_world.buildings.end() || bit->second.type != building_type::port
            || row < 0 || row >= static_cast<int>(ship_roster_table().size()))
            return 0u;
        const entity_id mouth = port_mouth_tile(m_world, bit->first);
        if (mouth == null_entity)
            return 0u;
        sea_ship sh;
        sh.owner     = owner_nation_of(m_world, bit->first);
        if (rival.value_or(false)) // another nation's ship in this port's water, found or not
            for (const auto& [nid, n] : m_world.nations)
                if (nid != sh.owner)
                {
                    sh.owner = nid;
                    break;
                }
        sh.home_port = bit->first;
        sh.tile      = mouth;
        sh.type      = static_cast<std::uint16_t>(row);
        sh.kit       = ship_design_of(m_world, sh.owner, ship_roster_table()[static_cast<std::size_t>(row)].cls);
        const entity_id sid = m_world.create_entity();
        m_world.ships.emplace(sid, std::move(sh));
        return static_cast<unsigned>(sid);
    });

    // BL-1534 STAGING: stand one of the player's idle land units on the player's port @p port
    // (a building id), so a transport's card has a unit to board. Returns its id, or 0; nothing
    // of the tile. Verify-only, behind --verify.
    v.set_function("stage_unit_at_port", [this](unsigned port) -> unsigned {
        const auto bit = m_world.buildings.find(static_cast<entity_id>(port));
        if (bit == m_world.buildings.end() || bit->second.type != building_type::port
            || !owner_holds(m_world, viewing_seat(m_world), bit->first))
            return 0u;
        for (auto& [uid, u] : m_world.units)
            if (u.owner == viewing_seat(m_world) && u.count > 0 && !unit_in_battle(m_world, uid))
            {
                u.position = bit->second.tile;
                return static_cast<unsigned>(uid);
            }
        return 0u;
    });

    // BL-1534 STAGING: close port @p port (a building id), so the canvas's mark has something to
    // mark, whoever's it is; the next sea day recomputes the set. Verify-only, behind --verify.
    v.set_function("stage_closed_port", [this](unsigned port) -> bool {
        const auto bit = m_world.buildings.find(static_cast<entity_id>(port));
        if (bit == m_world.buildings.end() || bit->second.type != building_type::port)
            return false;
        m_world.closed_ports.insert(bit->second.tile);
        return true;
    });

    // BL-1534 STAGING: an interception of the player's cargo at building @p at's tile, through
    // the same note the economy report goes through. Verify-only, behind --verify.
    v.set_function("stage_interception", [this](unsigned at, bool unseen) -> bool {
        const auto bit = m_world.buildings.find(static_cast<entity_id>(at));
        if (bit == m_world.buildings.end())
            return false;
        economy_report rep;
        interception_record rec;
        rec.victim_corp = viewing_nation(m_world);
        rec.tile        = bit->second.tile;
        rec.cargo_qty   = 12.0f;
        rec.outcome     = interception_outcome::raid_sunk;
        rec.unseen      = unseen;
        rep.interceptions.push_back(rec);
        session_history::note_convoy_losses(m_world, rep, m_ui);
        return true;
    });

    // BL-1534 STAGING: the day's pass found ship @p id for the player, or did not, so a capture
    // can see the marker's two states. Returns whether the ship exists. Verify-only, behind --verify.
    v.set_function("stage_ship_found", [this](unsigned id, bool found) -> bool {
        const entity_id sid = static_cast<entity_id>(id);
        if (found) m_world.ships_found_by_player.insert(sid);
        else       m_world.ships_found_by_player.erase(sid);
        return m_world.ships.count(sid) != 0;
    });

    // Select a ship (its card on the Selection band), as select_wing does a wing.
    v.set_function("select_ship", [this](unsigned id) -> bool {
        const entity_id sid = static_cast<entity_id>(id);
        if (m_world.ships.find(sid) == m_world.ships.end())
            return false;
        m_ui.clear_battle_selection();
        m_ui.clear_front_selection();
        m_ui.selected_entity      = sid;
        m_ui.selection_unit_group = false;
        return true;
    });

    // BL-1534: the designer open on a SHIP class, as air_designer() reads an air class. Its
    // boxes and presses are unit_designer()'s, the one machine.
    v.set_function("ship_designer", [this]() {
        sol::state& st = m_lua.state();
        const auto& d = m_ui.designer;
        sol::table out = st.create_table();
        out["open"]          = d.drawn_cls >= 0 && d.drawn_sea;
        out["cls"]           = d.drawn_sea ? d.drawn_cls : -1;
        out["message"]       = d.last_message;
        out["boxes"]         = static_cast<int>(d.boxes.size());
        out["changed_slots"] = d.changed_slots;
        return out;
    });

    // BL-1450: the PLAYER's wings — id, roster row, class, mission, how many
    // provinces it flies, muster days left, and its airbase's building id. A
    // rival's wings are not listed: what they fly is private (BL-068), as their
    // card says. Counts and ids only; no tile data.
    v.set_function("wings", [this]() {
        sol::state& st = m_lua.state();
        sol::table out = st.create_table();
        int k = 0;
        for (const auto& [wid, wg] : m_world.wings)
        {
            if (wg.owner != viewing_seat(m_world))
                continue;
            sol::table e = st.create_table();
            e["id"] = static_cast<unsigned>(wid);
            e["player"] = (wg.owner == viewing_seat(m_world));
            e["row"] = static_cast<int>(wg.type);
            e["cls"] = static_cast<int>(wing_class(wg));
            e["mission"] = static_cast<int>(wg.mission);
            e["provinces"] = static_cast<int>(wg.provinces.size());
            e["muster_days"] = wg.muster_days;
            e["airbase"] = static_cast<unsigned>(wg.airbase);
            out[++k] = e;
        }
        return out;
    });

    // BL-1450 STAGING: a wing of air roster row @p row at the player's airbase
    // @p airbase (a building id), ready to fly — bypassing the hire's price and
    // shelf gate, as stage_building bypasses placement. Returns the wing id, or 0
    // when @p airbase is not an airbase the player owns. Verify-only, behind --verify.
    v.set_function("stage_wing", [this](unsigned airbase, int row) -> unsigned {
        const auto bit = m_world.buildings.find(static_cast<entity_id>(airbase));
        if (bit == m_world.buildings.end() || bit->second.type != building_type::airbase
            || !owner_holds(m_world, viewing_seat(m_world), bit->first) // the player's own airbase only
            || row < 0 || row >= static_cast<int>(air_roster_table().size()))
            return 0u;
        air_wing wg;
        wg.owner   = viewing_seat(m_world);
        wg.airbase = bit->first;
        wg.type    = static_cast<std::uint16_t>(row);
        wg.kit     = air_design_of(m_world, viewing_seat(m_world),
                                   air_roster_table()[static_cast<std::size_t>(row)].cls);
        const entity_id wid = m_world.create_entity();
        m_world.wings.emplace(wid, std::move(wg));
        return static_cast<unsigned>(wid);
    });

    // BL-1450: the air catalogue id fitted in @p slot of the player's live design for
    // air class @p cls — what the designer's box shows once a Save lands.
    v.set_function("air_design_fitted", [this](int cls, int slot) -> int {
        if (cls < 0 || cls >= air_class_count || slot < 0 || slot >= k_air_kit_slot_count)
            return -1;
        return static_cast<int>(air_design_fitted(m_world, viewing_seat(m_world), static_cast<air_class>(cls), slot));
    });

    // Select a wing (its card on the Selection band), as select_unit does a unit.
    v.set_function("select_wing", [this](unsigned id) -> bool {
        const entity_id wid = static_cast<entity_id>(id);
        if (m_world.wings.find(wid) == m_world.wings.end())
            return false;
        m_ui.clear_battle_selection();
        m_ui.clear_front_selection();
        m_ui.selected_entity      = wid;
        m_ui.selection_unit_group = false;
        m_ui.selected_province    = 0;
        m_ui.province_sync_entity = wid;
        return true;
    });

    // BL-1450: the designer open on an AIR class — the same machine and state as
    // unit_designer() (draft, Save, Revert, the close prompt), read when the class
    // drawn is an air class. `open` is false while the designer shows a land class.
    v.set_function("air_designer", [this]() {
        sol::state& st = m_lua.state();
        const auto& d = m_ui.designer;
        sol::table out = st.create_table();
        out["open"]          = d.drawn_cls >= 0 && d.drawn_air;
        out["cls"]           = d.drawn_air ? d.drawn_cls : -1;
        out["slot_open"]     = d.slot_open;
        out["back_x"]        = d.back_x;
        out["back_y"]        = d.back_y;
        out["message"]       = d.last_message;
        out["stale_wings"]   = d.drawn_air ? d.stale_units : 0;
        out["changed_slots"] = d.changed_slots;
        out["confirm_close"] = d.confirm_close;
        out["save_x"]           = d.save_x;           out["save_y"]           = d.save_y;
        out["revert_x"]         = d.revert_x;         out["revert_y"]         = d.revert_y;
        out["prompt_save_x"]    = d.prompt_save_x;    out["prompt_save_y"]    = d.prompt_save_y;
        out["prompt_discard_x"] = d.prompt_discard_x; out["prompt_discard_y"] = d.prompt_discard_y;
        out["prompt_keep_x"]    = d.prompt_keep_x;    out["prompt_keep_y"]    = d.prompt_keep_y;
        sol::table boxes = st.create_table();
        int k = 0;
        for (const auto& bx : d.boxes)
        {
            sol::table e = st.create_table();
            e["slot"] = bx.slot; e["name"] = bx.name; e["fitted"] = bx.fitted;
            e["live"] = bx.live; e["changed"] = bx.changed;
            e["x"] = bx.x; e["y"] = bx.y;
            boxes[++k] = e;
        }
        out["boxes"] = boxes;
        sol::table items = st.create_table();
        k = 0;
        for (const auto& i : d.items)
        {
            sol::table e = st.create_table();
            e["item"] = static_cast<int>(i.item); e["name"] = i.name;
            e["x"] = i.x; e["y"] = i.y;
            e["fitted"] = i.fitted; e["enabled"] = i.enabled; e["locked"] = i.locked;
            e["reason"] = i.reason;
            items[++k] = e;
        }
        out["items"] = items;
        return out;
    });

    // The unit designer (military.md § The designer): what it drew this frame — the
    // class open, each slot box (its press and its leader line's anchor), the open
    // slot's item list (each pick's press, whether it is live, and the seam's
    // reason when not), the return control, the stale-unit count and the seam's
    // last answer — plus the unit card's type-name press. All of it is on screen;
    // a script presses the REAL control at the published point. UI state only.
    v.set_function("unit_designer", [this]() {
        sol::state& st = m_lua.state();
        const auto& d = m_ui.designer;
        sol::table out = st.create_table();
        out["open"]        = d.drawn_cls >= 0;
        out["cls"]         = d.drawn_cls;
        out["slot_open"]   = d.slot_open;
        out["back_x"]      = d.back_x;
        out["back_y"]      = d.back_y;
        out["stale_units"] = d.stale_units;
        out["message"]     = d.last_message;
        // The draft (NR-1096): how many slots differ from the live design, the
        // Save / Revert presses, and the close prompt's presses (x < 0 = not up).
        out["changed_slots"]    = d.changed_slots;
        out["confirm_close"]    = d.confirm_close;
        out["save_x"]           = d.save_x;           out["save_y"]           = d.save_y;
        out["revert_x"]         = d.revert_x;         out["revert_y"]         = d.revert_y;
        out["prompt_save_x"]    = d.prompt_save_x;    out["prompt_save_y"]    = d.prompt_save_y;
        out["prompt_discard_x"] = d.prompt_discard_x; out["prompt_discard_y"] = d.prompt_discard_y;
        out["prompt_keep_x"]    = d.prompt_keep_x;    out["prompt_keep_y"]    = d.prompt_keep_y;
        out["card_type_x"] = d.card_type_x;
        out["card_type_y"] = d.card_type_y;
        sol::table boxes = st.create_table();
        int k = 0;
        for (const auto& b : d.boxes)
        {
            sol::table e = st.create_table();
            e["slot"] = b.slot; e["name"] = b.name; e["fitted"] = b.fitted;
            e["live"] = b.live; e["changed"] = b.changed;
            e["x"] = b.x; e["y"] = b.y; e["anchor_x"] = b.anchor_x; e["anchor_y"] = b.anchor_y;
            boxes[++k] = e;
        }
        out["boxes"] = boxes;
        sol::table items = st.create_table();
        k = 0;
        for (const auto& i : d.items)
        {
            sol::table e = st.create_table();
            e["item"] = static_cast<int>(i.item); e["name"] = i.name;
            e["x"] = i.x; e["y"] = i.y;
            e["fitted"] = i.fitted; e["enabled"] = i.enabled; e["locked"] = i.locked;
            e["reason"] = i.reason;
            items[++k] = e;
        }
        out["items"] = items;
        return out;
    });

    // BL-1454 (military.md § The stat grid): every stat grid drawn on the LAST frame -
    // the unit card's, the unit group's, the wing card's, the designers' - by id, each
    // cell's band, stat name, value as drawn, a group's range, a designer's delta,
    // whether it carries a bar, and its centre (a hover there shows its tooltip).
    // Only what the screen draws. UI state only.
    v.set_function("stat_grids", [this]() {
        sol::state& st = m_lua.state();
        sol::table out = st.create_table();
        const int frame = ImGui::GetFrameCount();
        for (const auto& grid : ui::stat_grids_drawn())
        {
            if (grid.frame != frame)
                continue;
            sol::table cells = st.create_table();
            int k = 0;
            for (const auto& c : grid.cells)
            {
                sol::table e = st.create_table();
                e["band"] = c.band; e["stat"] = c.stat; e["value"] = c.value;
                e["range"] = c.range; e["delta"] = c.delta; e["bar"] = c.bar;
                e["x"] = c.x; e["y"] = c.y;
                cells[++k] = e;
            }
            out[grid.id] = cells;
        }
        return out;
    });

    // STAGING: waive the kit research lock (unit_designs.hpp), so a check can draft
    // and save a non-base pick before the age tree holds any kit node (BL-1436).
    // Process-global, never saved; the script turns it back off. Verify-only.
    v.set_function("waive_kit_research", [](bool on) { set_kit_research_waived_for_harness(on); });

    // BL-1519: the escape menu as drawn. Each press's centre, for verify.click; the
    // clock's speed under it; whether the menu and its exit warning are up. x = -1 on
    // a press not drawn this frame. All of it is on screen.
    v.set_function("escape_menu", [this]() {
        sol::state& st = m_lua.state();
        sol::table out = st.create_table();
        out["open"]    = m_ui.show_system_menu;
        out["warning"] = m_ui.confirm_exit_pending;
        out["speed"]   = m_sim_loop.speed();
        out["options_open"] = m_show_options;
        static const char* const k_names[ui_state::esc_press_count] = {
            "save", "options", "exit_menu", "exit_game", "warn_confirm", "warn_cancel", "gear", "main_load",
            "main_quick_start"};
        for (int i = 0; i < ui_state::esc_press_count; ++i)
        {
            sol::table p = st.create_table();
            p["x"] = m_ui.escape_drawn[i].x;
            p["y"] = m_ui.escape_drawn[i].y;
            out[k_names[i]] = p;
        }
        return out;
    });
    // BL-1495: draw this run at an Options UI scale step (0..3 = 12/16/20/24 px). No
    // argument: the default step, so a check never restates the number. Verify runs at
    // the default otherwise, as the player first sees it. Each script starts there.
    v.set_function("ui_scale_step", [this](sol::optional<int> step) {
        static constexpr float k_step_px[] = {12.0f, 16.0f, 20.0f, 24.0f};
        m_ui_scale_override_px = k_step_px[std::clamp(step.value_or(0), 0, 3)];
        apply_ui_scale();
    });

    // BL-1780: draw the chrome frame specimens (two panels and a card, fixed positions)
    // over the shell on the following frames, so a capture can see the frame at a known size.
    v.set_function("chrome_frame_specimen", [this](sol::optional<bool> on) {
        m_chrome_specimen = on.value_or(true);
    });

    // BL-1515: the alert strip as drawn: each alert's words and press. All on screen.
    v.set_function("alerts", [this](sol::this_state ts) {
        sol::state_view lua(ts);
        sol::table out = lua.create_table();
        int i = 0;
        for (const ui::alert_drawn& a : ui::alerts_drawn())
        {
            sol::table row = lua.create_table();
            row["kind"] = static_cast<int>(a.kind);
            row["text"] = a.text;
            row["x"] = a.x;
            row["y"] = a.y;
            row["top"] = a.top;
            row["header"] = static_cast<float>(ui::header_panel_height); // scaled
            out[++i] = row;
        }
        return out;
    });
    // BL-1603 (LAYOUT.md § Pinned items): the pinned panel and the pin toggle as drawn
    // last frame - each card's kind (front or pin), what it names (a body for a front
    // pin, the enemy nation beside it) and its centre; the toggle's centre and state;
    // and the canvas framing a double-click moves (rung, active body, planetary pan,
    // and whether a centre-on-tile is queued). Everything on screen; no tile position.
    v.set_function("pinned_panel", [this](sol::this_state ts) {
        sol::state_view lua(ts);
        sol::table out = lua.create_table();
        const auto& d = m_ui.pinned.drawn;
        out["panel"] = d.panel;
        out["x"] = d.x; out["y"] = d.y; out["w"] = d.w; out["h"] = d.h;
        out["pins"] = static_cast<int>(m_ui.pinned.pins.size());
        int fronts = 0;
        sol::table cards = lua.create_table();
        int i = 0;
        for (const auto& c : d.cards)
        {
            sol::table row = lua.create_table();
            row["front"] = c.front;
            row["id"]    = static_cast<double>(c.id);
            row["enemy"] = static_cast<double>(c.enemy);
            row["x"] = c.x; row["y"] = c.y; row["w"] = c.w; row["h"] = c.h;
            cards[++i] = row;
            fronts += c.front ? 1 : 0;
        }
        out["cards"]  = cards;
        out["fronts"] = fronts;
        out["toggle_x"]  = d.toggle_x;
        out["toggle_y"]  = d.toggle_y;
        out["toggle_on"] = d.toggle_on;
        out["toggle_subject"] = static_cast<double>(d.toggle_subject);
        out["level"]       = static_cast<int>(m_ui.primary_level);
        out["active_body"] = static_cast<double>(m_ui.active_body);
        out["pan_x"]       = m_ui.planetary_pan_x;
        out["pan_y"]       = m_ui.planetary_pan_y;
        out["center_pending"] = m_ui.planetary_center_pending;
        out["selected"]    = static_cast<double>(m_ui.selected_entity);
        out["front_selected"] = m_ui.has_front_selection();
        return out;
    });
    // BL-1737 (army groups): the player's army groups (id, name, ordinal, member unit ids)
    // and what the army group card and the Groups tab drew last frame - the presses'
    // centres, the tick boxes, the Merge list's rows and the ledger rows with their pins.
    // Units and screen positions only, as the card and ledger show them; no tile data.
    v.set_function("army_groups", [this](sol::this_state ts) {
        sol::state_view lua(ts);
        sol::table out = lua.create_table();
        sol::table gs = lua.create_table();
        int i = 0;
        for (const entity_id g : army_groups_of(m_world, viewing_nation(m_world)))
        {
            sol::table row = lua.create_table();
            row["id"]      = static_cast<double>(g);
            row["name"]    = army_group_name(m_world, g);
            row["ordinal"] = static_cast<int>(m_world.army_groups.at(g).ordinal);
            sol::table mem = lua.create_table();
            int k = 0;
            for (const entity_id u : army_group_members(m_world, g))
                mem[++k] = static_cast<double>(u);
            row["members"] = mem;
            row["pinned"]  = ui::is_pinned(m_ui, g);
            gs[++i] = row;
        }
        out["groups"]   = gs;
        out["shown"]    = static_cast<double>(m_ui.selection_army_group);
        const auto& d   = m_ui.army_drawn;
        out["form_x"]   = d.form_x;  out["form_y"]  = d.form_y;
        out["merge_x"]  = d.merge_x; out["merge_y"] = d.merge_y;
        out["split_x"]  = d.split_x; out["split_y"] = d.split_y;
        out["split_enabled"] = d.split_enabled;
        out["tab_x"]    = d.groups_tab_x; out["tab_y"] = d.groups_tab_y;
        out["military_view"] = m_ui.military.view;
        sol::table ticks = lua.create_table();
        int t = 0;
        for (const auto& [u, xy] : d.ticks)
        {
            sol::table r = lua.create_table();
            r["unit"] = static_cast<double>(u);
            r["x"] = xy.first; r["y"] = xy.second;
            r["on"] = std::find(m_ui.army_ticks.begin(), m_ui.army_ticks.end(), u) != m_ui.army_ticks.end();
            ticks[++t] = r;
        }
        out["ticks"] = ticks;
        sol::table mr = lua.create_table();
        int m = 0;
        for (const auto& [g, xy] : d.merge_rows)
        {
            sol::table r = lua.create_table();
            r["group"] = static_cast<double>(g);
            r["x"] = xy.first; r["y"] = xy.second;
            mr[++m] = r;
        }
        out["merge_rows"] = mr;
        sol::table lr = lua.create_table();
        int l = 0;
        for (const auto& row : d.ledger_rows)
        {
            sol::table r = lua.create_table();
            r["group"] = static_cast<double>(row.group);
            r["x"] = row.x; r["y"] = row.y; r["pin_x"] = row.pin_x; r["pin_y"] = row.pin_y;
            r["pinned"] = row.pinned;
            lr[++l] = r;
        }
        out["ledger_rows"] = lr;
        out["message"] = m_ui.construction.last_message;
        return out;
    });
    // BL-1515: which ledger stands open, so a check can read where a click-through led.
    v.set_function("open_ledgers", [this](sol::this_state ts) {
        sol::state_view lua(ts);
        sol::table out = lua.create_table();
        out["research"]     = m_ui.show_tech_tree;
        out["construction"] = m_ui.show_construction_panel;
        out["view"]         = m_ui.construction.panel_view;
        out["diplomacy"]    = m_ui.show_diplomacy_ledger;
        out["budget"]       = m_ui.show_balance_ledger;
        out["market"]       = m_ui.show_market_ledger;
        out["military"]     = m_ui.show_military_ledger; // BL-1856
        return out;
    });

    // BL-1520: what the Esc queue has still to close.
    v.set_function("escape_queue", [this]() {
        sol::table out = m_lua.state().create_table();
        out["ledger"]    = ui::any_panel_open(m_ui);
        out["selection"] = ui::any_selection(m_ui);
        return out;
    });
    v.set_function("set_speed", [this](int speed) {
        m_prev_speed = speed > 0 ? speed : m_prev_speed;
        m_sim_loop.set_speed(speed);
    });

    // Press Escape through the app's own key handler (its precedence ladder: exit
    // warning, escape menu, roll-up drill, the takeover's fold, the menu), so a
    // check drives the real Escape rung rather than calling fold() itself.
    v.set_function("press_escape", [this]() {
        SDL_KeyboardEvent k{};
        k.scancode = SDL_SCANCODE_ESCAPE;
        handle_key_down(k);
    });

    // Retired with the unit card's pager (BL-1454: the card is one page, its stat
    // grid); kept a harmless no-op so older scripts still run. UI state only.
    v.set_function("unit_card_page", [this](int n) { m_ui.selection_unit_page = n; });

    v.set_function("spectate", [this](bool on) { m_ui.spectating = on; });

    // Spectator god view (BL-408). Pure ui_state, read at the draw call only —
    // it never feeds the sim, so unlike spectate() there is no before/after
    // ordering constraint against econ_step. Meaningful only when spectate(true)
    // is also set: every read-site gates on the PAIR, exactly as the live
    // system-menu toggle (time_panel.cpp) does.
    v.set_function("god_view", [this](bool on) { m_ui.god_view = on; });

    // Select a corporation entity, so a capture can show the Selection band's
    // corp card (BL-408's god-facts readout lives there). Ids come from
    // verify.buildings()' `corp` field; an unknown id is a no-op, matching
    // select_building's silent-miss behaviour.
    v.set_function("select_corp", [this](unsigned id) {
        if (m_world.nations.count(static_cast<entity_id>(id))) // BL-1407: an actor is a nation
            m_ui.selected_entity = static_cast<entity_id>(id);
    });

    // Every corporation in the world, with the two flags that decide whether the
    // Corporations ledger is allowed to list it. This is the population half of that
    // ledger's check: "no background firm appears in the list" is an assertion about
    // the SET the panel drew from, and a capture can only ever show what happened to
    // fit on screen.
    v.set_function("corps", [this]() {
        sol::table out = m_lua.state().create_table();
        // BL-1407: the actors are the nations (the corporation is deleted); the
        // row keeps its shape, `is_background` always false.
        std::vector<entity_id> ids;
        ids.reserve(m_world.nations.size());
        for (const auto& kv : m_world.nations)
            ids.push_back(kv.first);
        std::sort(ids.begin(), ids.end()); // never expose an unordered_map's walk order
        int i = 1;
        for (entity_id id : ids)
        {
            const nation_component& nc = m_world.nations.at(id);
            sol::table row = m_lua.state().create_table();
            row["id"]            = static_cast<unsigned int>(id);
            row["name"]          = nc.name;
            row["is_player"]     = id == viewing_seat(m_world);
            row["is_background"] = false;
            out[i++] = row;
        }
        return out;
    });

    // BL-1406: `corp_panel_rows` retired with the corporation stance table.

    // Park the AI decision feed's filters (BL-407 R2) so a capture can show a
    // FILTERED list — the resting state is "all", and a filter that only ever
    // appears under a live cursor is a filter no check can see.
    //
    // `reason` takes a corp_decision_reason value, or -1 for "every reason";
    // `corp` takes an entity id, or 0 for "every corporation". Both are passed
    // through unvalidated on purpose: the feed clamps its own filters, and a
    // script that parks an out-of-range value should see the feed's real
    // fallback rather than a silently corrected one.
    v.set_function("decision_filter", [this](int reason, sol::optional<int> corp) {
        m_ui.decision_feed_reason = reason;
        m_ui.decision_feed_corp   = static_cast<entity_id>(corp.value_or(0));
    });

    // Park the Strategy readout's corp selector (BL-411) so a capture can show
    // the single-corp profile view — the resting state is the all-corporations
    // comparison. `corp` takes an entity id, 0 for "all", or -1 for the player
    // corp: a script cannot know a generated corp's id, but the player entity
    // always exists and (under spectate) always has decisions to show.
    v.set_function("strategy_filter", [this](int corp) {
        m_ui.strategy_readout_corp =
            (corp == -1) ? viewing_seat(m_world) : static_cast<entity_id>(corp);
    });

    // Park a fold-out ledger on one of its button-strip views (BL-117 sweep), so a
    // capture can reach a sub-view a click would otherwise be needed for. Unknown
    // names are ignored; each panel clamps its own index.
    v.set_function("panel_view", [this](const std::string& name, int view) {
        if (name == "history")            m_ui.history_view = view;
        else if (name == "history_round") m_ui.history_round = view;
        // The Ages time-lapse is a scrubber, so its YEAR is the thing a capture
        // needs to park — parking only the view would pin every shot to year 0,
        // the one frame where no history has happened yet (BL-277).
        else if (name == "ages_year")     m_ui.ages_year = view;
        else if (name == "market")        m_ui.market_ledger_view = view;
        else if (name == "tech_tree")     m_ui.tech_tree_view = view;   // 0 = Inspect, 1 = Plan (BL-1276)
        else if (name == "military")      m_ui.military.view = view;    // 0 = Recruit, 1 = Design, 2 = Groups, 3 = Goods (BL-1868)
        else if (name == "diplomacy")     m_ui.diplomacy.view = view;   // 0 = Nations, 1 = Wars
    });

    // The Circumplanetary rung's orbital nodes (BL-1590): each node as the rung
    // LAST DREW it — name, screen centre, ring radius (0 for a diamond), slot
    // capacity and free slots — so a script aims verify.hover at "<moon> L4"
    // by name. Only what the screen draws; no tile data. Render a frame on the
    // rung before asking. `circum_node_hovered()` names the hovered node, or "".
    v.set_function("circum_nodes", [this](sol::this_state ts) -> sol::table {
        sol::state_view lua(ts);
        sol::table out = lua.create_table();
        int i = 1;
        for (const auto& n : m_ui.circum_nodes_drawn)
        {
            sol::table row = lua.create_table();
            row["name"]     = n.name;
            row["x"]        = n.x;
            row["y"]        = n.y;
            row["ring_r"]   = n.ring_r;
            row["capacity"] = n.capacity;
            row["free"]     = n.free;
            row["clamped"]  = n.clamped;
            row["foot_x"]   = n.foot_x; // BL-1809: a ring's drawn lowest point, through the camera
            row["foot_y"]   = n.foot_y;
            row["head_x"]   = n.head_x;
            row["head_y"]   = n.head_y;
            out[i++] = row;
        }
        return out;
    });
    // BL-1809 (space views depth): a space rung's camera and bodies as it LAST DREW
    // them, primary view only - `rung` "solar" or "circum": whether it drew, its zoom,
    // the camera's tilt (degrees from straight down), and each body's name, id, screen
    // centre, drawn radius, the player's prospected share of its provinces and the
    // brightness drawn from it. Only what the canvas draws (the space surfaces' grant).
    v.set_function("space_view", [this](const std::string& rung, sol::this_state ts) -> sol::table {
        sol::state_view lua(ts);
        const ui_state::space_view_drawn& d = rung == "solar" ? m_ui.solar_view_drawn : m_ui.circum_view_drawn;
        sol::table out = lua.create_table();
        out["drawn"]    = d.drawn;
        out["zoom"]     = d.zoom;
        out["tilt_deg"] = d.tilt_deg;
        out["zoom_max"]   = d.zoom_max;   // BL-1823: the wheel's ceiling on this rung
        out["close_zoom"] = d.close_zoom; // BL-1823: past it, ships draw as models
        out["home"]     = static_cast<unsigned>(m_world.home_body);
        sol::table bodies = lua.create_table();
        int i = 1;
        for (const auto& b : d.bodies)
        {
            sol::table row = lua.create_table();
            row["id"]         = static_cast<unsigned>(b.id);
            row["name"]       = b.name;
            row["x"]          = b.x;
            row["y"]          = b.y;
            row["r"]          = b.r;
            row["share"]      = b.share;
            row["brightness"] = b.brightness;
            bodies[i++] = row;
        }
        out["bodies"] = bodies;
        return out;
    });
    // BL-1809: a STAGING call - set a space rung's zoom ("solar" or "circum") as the
    // wheel would, so a check can read the camera at two zooms. The pan is left alone.
    v.set_function("set_space_zoom", [this](const std::string& rung, float z) {
        if (!std::isfinite(z) || z <= 0.0f)
            return;
        if (rung == "solar") m_ui.solar_zoom = z;
        else                 m_ui.circum_zoom = z;
    });
    // BL-1823 (space zoom closer): a STAGING call, set_space_zoom's sibling - pan a space
    // rung so the plane point drawn at screen (x, y) comes to the canvas centre, through
    // the camera the rung last drew with (the camera does not depend on the pan). For a
    // close capture aimed at a body or fleet the script read from space_view or the fleet
    // rows. With @p zoom, the rung then takes that zoom with the same point held at the
    // centre. Writes the pan and zoom and nothing else.
    v.set_function("centre_space", [this](const std::string& rung, float x, float y,
                                          sol::optional<float> zoom) -> bool {
        const bool solar = rung == "solar";
        const ui_state::space_view_drawn& d = solar ? m_ui.solar_view_drawn : m_ui.circum_view_drawn;
        if (!d.drawn || !std::isfinite(x) || !std::isfinite(y))
            return false;
        ui::space_camera cam;
        cam.pivot = { d.cx, d.cy };
        cam.dist  = d.cam_dist;
        cam.tilt  = d.tilt_deg * 3.14159265f / 180.0f;
        cam.cos_t = std::cos(cam.tilt);
        cam.sin_t = std::sin(cam.tilt);
        ImVec2 flat;
        if (!cam.unproject({ x, y }, flat))
            return false;
        float& px = solar ? m_ui.solar_pan_x : m_ui.circum_pan_x;
        float& py = solar ? m_ui.solar_pan_y : m_ui.circum_pan_y;
        float& pz = solar ? m_ui.solar_zoom : m_ui.circum_zoom;
        const float z_new = zoom && std::isfinite(*zoom) && *zoom > 0.0f ? *zoom : d.zoom;
        // The plane point's world offset from the view origin (canvas centre + pan),
        // held at the centre at the new zoom: pan = -offset x zoom.
        const float wx = (flat.x - (d.cx + px)) / d.zoom;
        const float wy = (flat.y - (d.cy + py)) / d.zoom;
        px = -wx * z_new;
        py = -wy * z_new;
        pz = z_new;
        return true;
    });
    // BL-1810 (station 3D render): the station model as the locator LAST DREW it - the
    // station, the blocks stood up, the faces painted and the model's turn (radians). Only
    // what the tile draws. `select_station` is a selection driver, as select_tile is.
    v.set_function("station_model", [this](sol::this_state ts) -> sol::table {
        sol::state_view lua(ts);
        const ui::station_model_drawn& d = ui::station_model_last();
        sol::table out = lua.create_table();
        out["station"] = static_cast<unsigned>(d.station);
        out["blocks"]  = d.blocks;
        out["faces"]   = d.faces;
        out["turn"]    = d.turn;
        out["kinds"]   = d.kinds; // BL-1826: distinct module kinds drawn as their own models
        return out;
    });
    // BL-1826 (station module models): each fittable module kind's model signature - a
    // number built from the faces of that kind's model drawn alone at a fixed view - so a
    // check can show every kind has a shape of its own. Presentation only: no world read.
    v.set_function("station_module_models", [](sol::this_state ts) -> sol::table {
        sol::state_view lua(ts);
        sol::table out = lua.create_table();
        for (int k = 0; k < static_cast<int>(station_fittable_kind_count); ++k)
        {
            sol::table row = lua.create_table();
            row["kind"]      = k;
            row["signature"] = ui::station_module_signature(k);
            out[k + 1] = row;
        }
        return out;
    });
    v.set_function("select_station", [this](unsigned id) -> bool {
        if (!m_world.stations.count(static_cast<entity_id>(id)))
            return false;
        m_ui.selected_entity = static_cast<entity_id>(id);
        return true;
    });
    v.set_function("circum_node_hovered", [this]() -> std::string {
        return m_ui.circum_node_hovered;
    });
    // BL-1590 part 2: each satellite and station as the rung LAST DREW it - its
    // id, owner, kind ("satellite" / "station"), whether it is in transit, its
    // screen centre and drawn radius, and the node it is drawn at. Only what
    // the screen draws. `circum_asset_hovered()` is the hovered one's id, or 0.
    v.set_function("circum_assets", [this](sol::this_state ts) -> sol::table {
        sol::state_view lua(ts);
        sol::table out = lua.create_table();
        int i = 1;
        for (const auto& a : m_ui.circum_assets_drawn)
        {
            sol::table row = lua.create_table();
            row["id"]         = static_cast<unsigned>(a.id);
            row["owner"]      = static_cast<unsigned>(a.owner);
            row["kind"]       = std::string(a.station ? "station" : "satellite");
            row["in_transit"] = a.in_transit;
            row["x"]          = a.x;
            row["y"]          = a.y;
            row["r"]          = a.r;
            row["node"]       = a.node;
            out[i++] = row;
        }
        return out;
    });
    v.set_function("circum_asset_hovered", [this]() -> unsigned {
        return static_cast<unsigned>(m_ui.circum_asset_hovered);
    });
    // BL-1614: each transit segment as the rung LAST DREW it - the asset's id,
    // the segment's two screen ends and the marker's share of the way. Only what
    // the screen draws.
    v.set_function("circum_transits", [this](sol::this_state ts) -> sol::table {
        sol::state_view lua(ts);
        sol::table out = lua.create_table();
        int i = 1;
        for (const auto& s : m_ui.circum_transits_drawn)
        {
            sol::table row = lua.create_table();
            row["id"]    = static_cast<unsigned>(s.id);
            row["x0"]    = s.x0;
            row["y0"]    = s.y0;
            row["x1"]    = s.x1;
            row["y1"]    = s.y1;
            row["share"] = s.share;
            out[i++] = row;
        }
        return out;
    });
    // BL-1825 (ship 3D models): the ship model as the locator LAST DREW it - the unit, the
    // lead model's hull, the models stood up, the faces painted and the turn. Only what the
    // tile draws. `ship_hull_models()`: each hull's model signature, as station_module_models.
    v.set_function("ship_model", [](sol::this_state ts) -> sol::table {
        sol::state_view lua(ts);
        const ui::ship_model_drawn& d = ui::ship_model_last();
        sol::table out = lua.create_table();
        out["unit"]  = static_cast<unsigned>(d.unit);
        out["hull"]  = d.hull >= 0 ? std::string(ui::space_hull_label(d.hull)) : std::string();
        out["ships"] = d.ships;
        out["faces"] = d.faces;
        out["turn"]  = d.turn;
        return out;
    });
    v.set_function("ship_hull_models", [](sol::this_state ts) -> sol::table {
        sol::state_view lua(ts);
        sol::table out = lua.create_table();
        for (int h = 0; h < static_cast<int>(space_hull_count); ++h)
        {
            sol::table row = lua.create_table();
            row["hull"]      = std::string(ui::space_hull_label(h));
            row["signature"] = ui::ship_hull_signature(h);
            out[h + 1] = row;
        }
        return out;
    });
    // BL-1609 (fleet UI): each fleet mark as the Circumplanetary rung LAST DREW it -
    // its lead unit, owner, hull, count, whether it travels, its screen centre and
    // radius, the node it sits at (or is bound for) and, travelling, its share of the
    // way. Only what the screen draws. `circum_fleet_hovered()` is the hovered lead.
    auto fleet_rows = [](sol::state_view lua, const std::vector<ui_state::fleet_drawn>& rows) {
        sol::table out = lua.create_table();
        int i = 1;
        for (const auto& f : rows)
        {
            sol::table row = lua.create_table();
            row["lead"]       = static_cast<unsigned>(f.lead);
            row["owner"]      = static_cast<unsigned>(f.owner);
            row["hull"]       = std::string(ui::space_hull_label(f.hull));
            row["count"]      = f.count;
            row["in_transit"] = f.in_transit;
            row["x"]          = f.x;
            row["y"]          = f.y;
            row["r"]          = f.r;
            row["node"]       = f.node;
            row["share"]      = f.share;
            row["models"]     = f.models; // BL-1825: ships drawn as models (0: the glyph)
            out[i++] = row;
        }
        return out;
    };
    v.set_function("circum_fleets", [this, fleet_rows](sol::this_state ts) -> sol::table {
        return fleet_rows(sol::state_view(ts), m_ui.circum_fleets_drawn);
    });
    v.set_function("solar_fleets", [this, fleet_rows](sol::this_state ts) -> sol::table {
        return fleet_rows(sol::state_view(ts), m_ui.solar_fleets_drawn);
    });
    v.set_function("circum_fleet_hovered", [this]() -> unsigned {
        return static_cast<unsigned>(m_ui.circum_fleet_hovered);
    });
    // BL-1609: each node's debris mark as drawn - the node's name, its level (the
    // node's hover card prints it) and the mark's centre.
    v.set_function("circum_debris", [this](sol::this_state ts) -> sol::table {
        sol::state_view lua(ts);
        sol::table out = lua.create_table();
        int i = 1;
        for (const auto& d : m_ui.circum_debris_drawn)
        {
            sol::table row = lua.create_table();
            row["node"]  = d.node;
            row["level"] = d.level;
            row["x"]     = d.x;
            row["y"]     = d.y;
            out[i++] = row;
        }
        return out;
    });
    // BL-1609: the space-unit card's presses as the Selection band LAST DREW them -
    // each press's name, centre, whether it is on and its refusal; the destination
    // rows of an armed Move (node, centre, the path's delta-v, the budget, whether it
    // fits, whether chosen); the preview; the target rows of an armed Bombard; and
    // the seam's last message. Only what the card draws.
    auto press_rows = [](sol::state_view lua, const std::vector<space_fleet_ui_state::press>& ps) {
        sol::table out = lua.create_table();
        int i = 1;
        for (const auto& p : ps)
        {
            sol::table row = lua.create_table();
            row["name"] = p.name; row["x"] = p.x; row["y"] = p.y;
            row["enabled"] = p.enabled; row["reason"] = p.reason;
            out[i++] = row;
        }
        return out;
    };
    v.set_function("fleet_card", [this, press_rows](sol::this_state ts) -> sol::table {
        sol::state_view lua(ts);
        const auto& f = m_ui.fleet;
        sol::table out = lua.create_table();
        out["unit"]           = static_cast<unsigned>(f.unit);
        out["move_armed"]     = f.move_armed;
        out["bombard_armed"]  = f.bombard_armed;
        out["preview_dv"]     = f.preview_dv;
        out["preview_budget"] = f.preview_budget;
        out["message"]        = m_ui.space.message;
        // BL-1813: a right-click on a space canvas - the refusal its tooltip draws
        // ("" none) and how many moves right-clicks have issued for this selection.
        out["right_click_refusal"] = f.rc_refusal;
        out["right_click_moves"]   = f.rc_moves;
        out["presses"]        = press_rows(lua, f.presses);
        out["targets"]        = press_rows(lua, f.target_rows);
        sol::table dests = lua.create_table();
        int i = 1;
        for (const auto& r : f.dest_rows)
        {
            sol::table row = lua.create_table();
            row["node"] = r.node; row["x"] = r.x; row["y"] = r.y;
            row["dv"] = r.dv; row["budget"] = r.budget;
            row["affordable"] = r.affordable; row["chosen"] = r.chosen;
            dests[i++] = row;
        }
        out["dest_rows"] = dests;
        // BL-1794 (SELECTION.md § The space-unit element): the fleet card - whether it
        // drew (not a ship's own card), how many ships the orders apply to, and one row
        // per ship: its unit, its name's centre (the door to its card), its tick box's
        // centre (-1 when the card draws none) and whether it is ticked.
        out["fleet_view"] = f.fleet_view;
        out["ship_card"]  = static_cast<unsigned>(f.ship_card);
        out["subjects"]   = f.subjects;
        sol::table ships = lua.create_table();
        int k = 1;
        for (const auto& r : f.ship_rows)
        {
            sol::table row = lua.create_table();
            row["unit"] = static_cast<unsigned>(r.unit);
            row["x"] = r.x; row["y"] = r.y;
            row["tick_x"] = r.tick_x; row["tick_y"] = r.tick_y;
            row["ticked"] = r.ticked;
            ships[k++] = row;
        }
        out["ships"] = ships;
        return out;
    });
    // BL-1610: the landing-site pick as LAST DRAWN - its site rows (label, centre, the
    // site tile's grid position, chosen, whether its deposits are read), whether it is
    // lit, and the candidate sites the canvas drew. Only what is drawn.
    v.set_function("base_card", [this](sol::this_state ts) -> sol::table {
        sol::state_view lua(ts);
        const auto& f = m_ui.fleet;
        sol::table out = lua.create_table();
        out["unit"]             = static_cast<unsigned>(f.unit);
        out["found_armed"]      = f.found_armed;
        sol::table sites = lua.create_table();
        int i = 1;
        for (const auto& r : f.site_rows)
        {
            sol::table row = lua.create_table();
            row["name"] = r.name; row["x"] = r.x; row["y"] = r.y;
            row["col"] = r.col; row["row"] = r.row;
            row["chosen"] = r.chosen; row["prospected"] = r.prospected;
            sites[i++] = row;
        }
        out["sites"] = sites;
        // BL-1797: the candidate sites the Planetary canvas drew for the armed site
        // pick - provinces (-1 where it drew none) and washed hexes. Counts only.
        out["canvas_candidates"] = f.candidate_provinces_drawn;
        out["canvas_candidate_tiles"] = f.candidate_tiles_drawn;
        return out;
    });
    // BL-1610: the two-step survey mask as the Planetary canvas LAST DREW it on the
    // active body - tiles under the mapped-not-prospected wash, goods the Resource
    // lens's key offered (-1 before it drew), the mapped / total REGION counts and
    // (BL-1798: prospecting's unit is the province) the prospected / total PROVINCE
    // counts its title reads for the player (all = true where no mask applies: the
    // home world, the star, a surveyed body). Only what is drawn.
    v.set_function("prospect_mask", [this](sol::this_state ts) -> sol::table {
        sol::state_view lua(ts);
        sol::table out = lua.create_table();
        out["washed"]   = m_ui.prospect_drawn.washed;
        out["key_rows"] = m_ui.prospect_drawn.key_rows;
        const ui::prospect_view pv = ui::prospect_view_of(m_world, m_ui.active_body);
        out["all"] = pv.all;
        int mapped = 0, total = 0;
        if (pv.k != nullptr)
        {
            mapped = pv.k->regions_mapped;
            total  = pv.k->regions_total;
        }
        const survey_province_tally pt = survey_province_counts(m_world, viewing_nation(m_world), m_ui.active_body);
        out["mapped"] = mapped; out["total"] = total;
        out["prospected"] = pv.k != nullptr ? pt.prospected : 0;
        out["provinces"]  = pt.total;
        return out;
    });
    // BL-1610: a verify-only STAGING fixture for the base and prospecting UI. It
    // writes straight into the stores (no launch, research or haul verb: those are
    // not what the card check is about), on the home body's first gridded moon:
    // grants the player nation the Off-World Bases key; clears the moon's mirror and
    // MAPS every region of it for the player (prospecting none); and stands two player
    // rovers ACTIVE on its surface. Returns the moon's name and how many rovers it
    // staged, nothing else.
    v.set_function("base_prospect_fixture", [this](sol::this_state ts) -> sol::table {
        sol::state_view lua(ts);
        sol::table out = lua.create_table();
        out["staged"] = false;
        const entity_id pn   = viewing_nation(m_world);
        const entity_id home = m_world.home_body;
        if (pn == null_entity || !m_world.bodies.count(home))
            return out;
        entity_id moon = null_entity;
        for (const auto& [bid, b] : m_world.bodies)
            if (b.parent == home && survey_knowledge_applies(m_world, bid)) { moon = bid; break; }
        if (moon == null_entity)
            return out;

        nation_tech_state& ts_ = m_world.nation_tech[pn];
        for (const io::es::effect& e : io::es::effects)
            if (e.kind == io::es::effect_kind::mechanic && e.node >= 0 && e.node < io::es::node_count
                && std::string_view(e.target) == space_keys::base_founding)
                ts_.es_held.set(static_cast<std::size_t>(e.node));

        m_world.bodies.at(moon).survey = {};
        m_world.survey_knowledge.erase({pn, moon});
        survey_map_regions(m_world, pn, moon, 1 << 20);

        constexpr int k_rovers = 2;
        for (int i = 0; i < k_rovers; ++i)
        {
            space_asset a;
            a.id           = m_world.create_entity();
            a.cls          = space_asset_class::rover;
            a.owner        = pn;
            a.dest         = {moon, space_slot::surface};
            a.node         = {moon, orbital_node_kind::surface};
            a.state        = space_asset_state::active;
            a.arrival_tick = m_world.current_econ_tick;
            m_world.space_assets.emplace(a.id, a);
        }

        out["staged"]    = true;
        out["body"]      = m_world.bodies.at(moon).name;
        out["rovers"]    = k_rovers;
        return out;
    });
    // A verify-only STAGING call for the space playtest save (space_playtest.lua):
    // the player nation holds every Early Space node of ring <= @p max_ring, the
    // first of each pick-one pair where both would be held, so the rest of the tree
    // is left to research live. Returns how many nodes it holds.
    v.set_function("hold_early_space", [this](int max_ring) -> int {
        const entity_id pn = viewing_nation(m_world);
        if (pn == null_entity)
            return 0;
        auto& es = m_world.nation_tech[pn].es_held;
        for (int n = 0; n < io::es::node_count; ++n)
            if (io::es::nodes[static_cast<std::size_t>(n)].ring <= max_ring)
                es.set(static_cast<std::size_t>(n));
        for (int n = 0; n < io::es::node_count; ++n)
        {
            const int ex = io::es::nodes[static_cast<std::size_t>(n)].excludes;
            if (ex > n && es.test(static_cast<std::size_t>(n)) && es.test(static_cast<std::size_t>(ex)))
                es.reset(static_cast<std::size_t>(ex));
        }
        return static_cast<int>(es.count());
    });
    // BL-1610: a verify-only STAGING call - prospect up to @p n PROVINCES (BL-1798) of
    // the active body for the player nation, by the prospecting rule itself (a seeded
    // draw, BL-1820, never ahead of mapping). Returns how many it prospected.
    v.set_function("stage_prospect", [this](int n) -> int {
        return survey_prospect_provinces(m_world, viewing_nation(m_world), m_ui.active_body, n);
    });
    // BL-1609: the Design tab's Space theatre as drawn - each hull row (name, centre,
    // whether a live design stands), the open hull (-1 none) and its Save press.
    v.set_function("space_designs", [this, press_rows](sol::this_state ts) -> sol::table {
        sol::state_view lua(ts);
        sol::table out = lua.create_table();
        out["hull_rows"]      = press_rows(lua, m_ui.fleet.hull_rows);
        out["design_presses"] = press_rows(lua, m_ui.fleet.design_presses);
        // BL-1819: the Obsolete designs checkboxes (name = hull, reason = the design's
        // title, enabled = obsolete) and the canvas's name field, as drawn.
        out["obsolete_rows"]  = press_rows(lua, m_ui.fleet.obsolete_rows);
        out["name_shown"]     = m_ui.space_designer.name_shown;
        out["name_saved"]     = m_ui.space_designer.name_saved;
        out["name_changed"]   = m_ui.space_designer.name_changed;
        out["name_x"]         = m_ui.space_designer.name_x;
        out["name_y"]         = m_ui.space_designer.name_y;
        // BL-1799: the space design canvas as drawn - the hull it is open on (-1 none),
        // its hull picker, the slot boxes on the hull, the open slot's module rows, the
        // return control and the stats strip's figures. On screen already.
        const space_designer_state& d = m_ui.space_designer;
        out["open_hull"]  = ui::space_designer_open_hull(m_ui);
        out["drawn_hull"] = d.drawn_hull;
        auto canvas_rows = [&lua](const std::vector<space_designer_state::press>& ps) {
            sol::table t = lua.create_table();
            int i = 1;
            for (const auto& p : ps)
            {
                sol::table row = lua.create_table();
                row["id"] = p.id; row["name"] = p.name; row["x"] = p.x; row["y"] = p.y;
                row["enabled"] = p.enabled; row["active"] = p.active; row["reason"] = p.reason;
                t[i++] = row;
            }
            return t;
        };
        out["hull_tabs"]   = canvas_rows(d.hull_tabs);
        out["slot_boxes"]  = canvas_rows(d.slot_boxes);
        out["module_rows"] = canvas_rows(d.module_rows);
        out["slot_open"]   = d.slot_open;
        out["back_x"]      = d.back_x;
        out["back_y"]      = d.back_y;
        out["valid"]       = d.valid;
        out["changed"]     = d.changed;
        out["dv_empty"]    = d.dv_empty;
        out["dv_laden"]    = d.dv_laden;
        out["dry_mass"]    = d.dry_mass;
        out["wet_mass"]    = d.wet_mass;
        out["upkeep"]      = d.upkeep;
        return out;
    });
    // BL-1609: a verify-only STAGING fixture for the fleet draw. It writes straight
    // into the stores (no raise verb: the pad, the shelf and the keys are not what
    // the canvas check is about): the player's Frigate design; two player Frigates
    // idle in the home low orbit, tanks full; a third in transit from the home low
    // orbit to the first moon's low orbit, a third of the way; a rival Frigate idle
    // in the home high orbit; and debris at the home high orbit. Returns the counts
    // it staged and the player nation's id, nothing else.
    v.set_function("space_fleet_fixture", [this](sol::this_state ts) -> sol::table {
        sol::state_view lua(ts);
        sol::table out = lua.create_table();
        out["units"] = 0;
        out["in_transit"] = 0;
        out["debris"] = false;
        const entity_id pn   = viewing_nation(m_world);
        const entity_id home = m_world.home_body;
        if (pn == null_entity || !m_world.bodies.count(home))
            return out;
        out["player"] = static_cast<unsigned>(pn);
        entity_id rival = null_entity;
        for (const auto& [nid, n] : m_world.nations)
            if (nid != pn) { rival = nid; break; }
        entity_id moon = null_entity;
        for (const auto& [bid, b] : m_world.bodies)
            if (b.parent == home) { moon = bid; break; }

        // The cheapest Frigate design the catalogue fits: the first item per slot.
        space_design d{};
        d.fill(k_no_space_item);
        const auto& cat = space_item_catalogue();
        for (std::size_t s = 0; s < space_unit_slot_count; ++s)
        {
            if (!space_hull_has_slot(space_hull::frigate, static_cast<space_unit_slot>(s)))
                continue;
            for (std::size_t i = 0; i < cat.size(); ++i)
                if (static_cast<std::size_t>(cat[i].slot) == s
                    && (cat[i].hull_mask & (1u << static_cast<unsigned>(space_hull::frigate))) != 0)
                {
                    d[s] = static_cast<uint8_t>(i);
                    break;
                }
        }
        const space_design_stats st = evaluate_space_design(space_hull::frigate, d);
        if (!st.valid)
            return out;
        m_world.space_unit_designs[pn][static_cast<uint8_t>(space_hull::frigate)] = d;

        int units = 0, moving = 0;
        auto stage = [&](entity_id owner, orbital_node at, bool transit, orbital_node to) {
            if (owner == null_entity || !m_world.bodies.count(at.body))
                return;
            space_unit u;
            u.id    = m_world.create_entity();
            u.owner = owner;
            u.hull  = space_hull::frigate;
            u.design = d;
            u.node  = at;
            u.dest  = transit ? to : at;
            u.state = transit ? space_unit_state::in_transit : space_unit_state::idle;
            if (transit)
            {
                const orbital_path_result p = orbital_path(m_world, orbital_graph_params{}, at, to);
                const int days = std::max(1, static_cast<int>(std::ceil(p.ok ? p.days : 3.0)));
                u.days_remaining = std::max(1, days - std::max(1, days / 3));
                ++moving;
            }
            u.propellant  = st.tank;
            u.hull_points = st.hull_points;
            u.crew        = st.crew;
            u.upkeep      = st.upkeep;
            m_world.space_units.emplace(u.id, u);
            ++units;
        };
        const orbital_node low  {home, orbital_node_kind::low_orbit};
        const orbital_node high {home, orbital_node_kind::high_orbit};
        stage(pn, low, false, low);
        stage(pn, low, false, low);
        if (moon != null_entity)
            stage(pn, low, true, {moon, orbital_node_kind::low_orbit});
        stage(rival, high, false, high);
        m_world.space_debris[high] = 25.0f;
        out["units"]      = units;
        out["in_transit"] = moving;
        out["debris"]     = true;
        return out;
    });
    // BL-1590 part 2: a verify-only STAGING fixture for the near-space draw. It
    // writes straight into the stores (no launch verb: the gate, the shelf and
    // the treasury are not what the canvas check is about) and puts, at the home
    // body's nodes where a slot is free: two player satellites in low orbit
    // (observation, comms), a player station core in high orbit with one
    // research module, a rival nation's navigation satellite in high orbit, and
    // a player survey satellite in transit to the first moon's L4 (BL-1614: left
    // the home low orbit a quarter ago, a quarter to go, its origin recorded).
    // BL-1793: with @p rival_station true it also stages, last, a rival nation's
    // station core with one module at the first home node with a slot free (high
    // orbit, then low), so a check can open the incognito frame on it.
    // Returns the counts it staged and nothing else.
    v.set_function("near_space_fixture", [this](sol::this_state ts, sol::optional<bool> rival_station) -> sol::table {
        sol::state_view lua(ts);
        sol::table out = lua.create_table();
        out["satellites"] = 0;
        out["stations"]   = 0;
        const entity_id pn   = viewing_nation(m_world);
        const entity_id home = m_world.home_body;
        if (pn == null_entity || !m_world.bodies.count(home))
            return out;
        entity_id rival = null_entity;
        for (const auto& [nid, n] : m_world.nations)
            if (nid != pn) { rival = nid; break; }
        entity_id moon = null_entity;
        for (const auto& [bid, b] : m_world.bodies)
            if (b.parent == home) { moon = bid; break; }

        int sats = 0, stations = 0;
        auto stage = [&](entity_id owner, space_asset_class cls, orbital_node node,
                         space_satellite_role role, bool transit) -> entity_id {
            if (owner == null_entity || !m_world.bodies.count(node.body))
                return null_entity;
            if (orbital_slots_held(m_world, node) >= orbital_slot_capacity(m_world, node))
                return null_entity;
            space_asset a;
            a.id    = m_world.create_entity();
            a.owner = owner;
            a.cls   = cls;
            a.node  = node;
            a.dest  = {node.body, space_slot_of(node.kind)};
            a.role  = role;
            a.state = transit ? space_asset_state::in_transit : space_asset_state::active;
            a.launch_tick  = m_world.current_econ_tick;
            a.arrival_tick = m_world.current_econ_tick + (transit ? 2 : 0);
            if (transit)
            {
                // BL-1614: a move out of the home low orbit, one quarter gone of
                // two, so the rung draws its segment with the marker half-way.
                a.launch_tick  = m_world.current_econ_tick - 1;
                a.depart_tick  = a.launch_tick;
                a.arrival_tick = m_world.current_econ_tick + 1;
                a.transit_from = {home, orbital_node_kind::low_orbit};
            }
            const entity_id id = a.id;
            m_world.space_assets.emplace(id, a);
            return id;
        };
        const orbital_node low  {home, orbital_node_kind::low_orbit};
        const orbital_node high {home, orbital_node_kind::high_orbit};
        if (stage(pn, space_asset_class::satellite, low, space_satellite_role::observation, false)) ++sats;
        if (stage(pn, space_asset_class::satellite, low, space_satellite_role::comms, false)) ++sats;
        // A station core with one research module in slot 0.
        auto stage_station = [&](entity_id owner, const orbital_node& node) -> bool {
            const entity_id core = stage(owner, space_asset_class::station_core, node,
                                         space_satellite_role::none, false);
            if (core == null_entity)
                return false;
            space_station st;
            st.id = core; st.owner = owner; st.core = core; st.node = node; st.level = 0;
            st.slots.assign(static_cast<std::size_t>(st.width() * st.height()), null_entity);
            st.slots[static_cast<std::size_t>(st.centre())] = core;
            space_asset& c = m_world.space_assets.at(core);
            c.station = core; c.station_slot = static_cast<int16_t>(st.centre()); c.crew = 2;
            space_asset mod;
            mod.id = m_world.create_entity(); mod.owner = owner;
            mod.cls = space_asset_class::station_module; mod.node = node;
            mod.dest = {node.body, space_slot::orbit}; mod.state = space_asset_state::active;
            mod.launch_tick = mod.arrival_tick = m_world.current_econ_tick;
            mod.station = core; mod.station_slot = 0;
            mod.module = static_cast<uint8_t>(station_module_kind::research); mod.crew = 1;
            st.slots[0] = mod.id;
            m_world.space_assets.emplace(mod.id, mod);
            m_world.stations.emplace(core, std::move(st));
            return true;
        };
        if (stage_station(pn, high))
            ++stations;
        if (stage(rival, space_asset_class::satellite, high, space_satellite_role::navigation, false)) ++sats;
        if (moon != null_entity
            && stage(pn, space_asset_class::satellite, {moon, orbital_node_kind::l4},
                     space_satellite_role::survey, true))
            ++sats;
        out["satellites"] = sats;
        out["stations"]   = stations;
        int rival_stations = 0;
        if (rival_station.value_or(false) && (stage_station(rival, high) || stage_station(rival, low)))
            ++rival_stations;
        out["rival_stations"] = rival_stations;
        return out;
    });
    // The selected entity's id (0 = none), so a check can prove a press on a
    // node leaves the selection as it was.
    v.set_function("circum_selected", [this]() -> unsigned {
        return static_cast<unsigned>(m_ui.selected_entity);
    });

    // The research panel (BL-1276). `tech_tree_node(id)` answers the screen
    // centre of a Digitisation node as the ring LAST DREW it (x, y), or
    // (-1, -1) for an unknown id or a ring not on screen — so a script aims
    // verify.hover / verify.click at a node by its store id rather than
    // re-deriving the ring's layout in Lua. Render a frame after opening the
    // panel before asking. `tech_tree_queue()` lists the seat's nation's queue
    // as store ids, head first; `research_message()` the panel's last press
    // outcome (a refusal's reason).
    v.set_function("tech_tree_node", [this](const std::string& id) -> std::tuple<float, float> {
        // BL-1613: an Early Space id ("ES-...") answers from the Early Space tree
        // as last drawn - (-1, -1) unless that tree is on screen.
        if (const int e = io::es::find_node(id); e >= 0)
        {
            const std::size_t need = static_cast<std::size_t>(io::es::node_count) * 2;
            if (m_ui.tech_tree_es_node_screen.size() < need)
                return {-1.0f, -1.0f};
            return {m_ui.tech_tree_es_node_screen[static_cast<std::size_t>(e) * 2],
                    m_ui.tech_tree_es_node_screen[static_cast<std::size_t>(e) * 2 + 1]};
        }
        const int i = io::dg::find_node(id);
        const std::size_t need = static_cast<std::size_t>(io::dg::node_count) * 2;
        if (i < 0 || m_ui.tech_tree_node_screen.size() < need)
            return {-1.0f, -1.0f};
        return {m_ui.tech_tree_node_screen[static_cast<std::size_t>(i) * 2],
                m_ui.tech_tree_node_screen[static_cast<std::size_t>(i) * 2 + 1]};
    });
    v.set_function("tech_tree_queue", [this](sol::this_state ts) -> sol::table {
        sol::state_view lua(ts);
        sol::table out = lua.create_table();
        const entity_id nation = ui::research_player_nation(m_world);
        const auto it = m_world.nation_tech.find(nation);
        if (it == m_world.nation_tech.end())
            return out;
        int k = 1;
        for (const std::uint16_t n : it->second.queue)
            if (n < io::dg::node_count)
                out[k++] = std::string(io::dg::nodes[n].id);
        // BL-1613: then the Early Space tail - one logical queue, as the column lists it.
        for (const std::uint16_t n : it->second.es_queue)
            if (n < io::es::node_count)
                out[k++] = std::string(io::es::nodes[n].id);
        return out;
    });

    // BL-1613: the research canvas's age switch. `tech_tree_age()` reads which
    // tree is shown (0 Digitisation, 1 Early Space), whether the Early Space tree
    // was drawn locked (the gate into space unmet) and the lock line it showed,
    // and each tab's centre as last drawn, so a script presses a tab through the
    // real hit-test. What the screen shows, nothing more. Verify-only.
    v.set_function("tech_tree_age", [this](sol::this_state ts) -> sol::table {
        sol::state_view lua(ts);
        sol::table out = lua.create_table();
        out["age"]         = m_ui.tech_tree_age;
        out["locked"]      = m_ui.tech_tree_es_locked;
        out["lock_reason"] = m_ui.tech_tree_es_lock_reason;
        const std::vector<float>& t = m_ui.tech_tree_age_tab_screen;
        out["drawn"] = t.size() >= 4;
        if (t.size() >= 4)
        {
            out["dg_x"] = t[0];
            out["dg_y"] = t[1];
            out["es_x"] = t[2];
            out["es_y"] = t[3];
        }
        return out;
    });
    v.set_function("research_message", [this]() -> std::string { return m_ui.research_message; });

    // `tech_tree_arrivals()`: the seat's nation's queue arrivals, one per entry
    // head first, in quarters from now (-1 = not within the horizon) — the same
    // project_queue_arrivals the column reads. Read-only, verify-only.
    v.set_function("tech_tree_arrivals", [this](sol::this_state ts) -> sol::table {
        sol::state_view lua(ts);
        sol::table out = lua.create_table();
        const entity_id nation = ui::research_player_nation(m_world);
        int k = 1;
        for (const int a : project_queue_arrivals(m_world, nation, m_registry.research()))
            out[k++] = a;
        return out;
    });

    // `shift_click(x, y)`: a left press with Shift held, through the real input
    // path (BL-1276: shift-click queues on the research ring). Shift goes down
    // on the settle frame before the press and comes up on the frame after the
    // release, so the whole gesture reads io.KeyShift.
    v.set_function("shift_click", [this](float x, float y) {
        m_inject_shift = 1;
        inject_pointer(x, y, mouse_button_from_name("left"), 1);
        m_inject_shift = 0;
        render();
    });

    // Park a COLLAPSING SECTION open or closed.
    //
    // Sections are `ui_state` bools rather than a view index, so `panel_view`
    // cannot reach them and a script had no way to open one. That is not a
    // theoretical gap: the Generation ledger's whole content sits behind six of
    // them, and before this every capture of it showed whatever the defaults were.
    //
    // AN UNKNOWN NAME IS AN ERROR HERE, not a silent no-op. `panel_view` above
    // ignores what it does not recognise, and that is how a script came to ask for
    // the Generation ledger's Tile view, get nothing, and still report success
    // (NR-714's shape). A check that cannot aim should say so.
    v.set_function("section", [this](const std::string& name, bool open) {
        if      (name == "gen_profile")        m_ui.gen_profile_open        = open;
        else if (name == "gen_thresholds")     m_ui.gen_thresholds_open     = open;
        else if (name == "gen_bands")          m_ui.gen_bands_open          = open;
        else if (name == "gen_substrate")      m_ui.gen_substrate_open      = open;
        else if (name == "gen_cover")          m_ui.gen_cover_open          = open;
        else if (name == "gen_landform")       m_ui.gen_landform_open       = open;
        else if (name == "construction_queue") m_ui.construction.queue_open = open;
        else
            std::printf("verify.section: unknown section '%s'. Known: gen_profile, "
                        "gen_thresholds, gen_bands, gen_substrate, gen_cover, "
                        "gen_landform, construction_queue.\n", name.c_str());
    });

    // Park a fold-out ledger's SCROLL at a fraction of its extent (0 = top,
    // 1 = foot), so a capture can reach content the column clips. Without this the
    // verify API could open a panel and pick its view but never see past the fold —
    // the Generation History biography was captured at its first ~8 lines, so a
    // rewrite of everything below it diffed at 0.0000% against the golden.
    //
    // Sticky, landing on the FOLLOWING frame and against the previous frame's
    // content height, so a script must render at least one more frame before
    // capturing — and another after resetting to 0, or the next capture inherits it:
    //   verify.scroll_panel("history", 1.0); verify.frames(2); verify.capture(...)
    //
    // NR-719 — BOTH HALVES OF THE FIX. This call had two independent silences and
    // together they meant no capture had ever seen past the fourth good of ~42 in
    // the Market ledger's price list, golden or human.
    //
    //  1. IT AIMED AT THE WRONG SCROLLER. The name resolved to a ledger WINDOW,
    //     but the price list lived in a nested `BeginChild`. A window whose
    //     content is one child has no scrollable extent of its own, so
    //     `SetScrollY` was a no-op and the "foot" capture came back
    //     byte-identical to the head. Names now resolve to the REAL scroller,
    //     which for such a ledger is the child's key (`ui::foldout_scroll_child`).
    //  2. AN UNKNOWN NAME CLEARED THE REQUEST AND SAID NOTHING. `window` stayed
    //     "" and the call became a silent no-op — `generation_ledger` had no case
    //     at all, so every script that scrolled it was parked at the top while
    //     believing otherwise. An unrecognised name is now a FAILURE, counted like
    //     a golden miss, because a check that cannot aim is not a check.
    v.set_function("scroll_panel", [this](const std::string& name, double fraction) {
        const char* target = nullptr;
        if (name == "tile" || name == "history") target = "Tile Ledger";
        else if (name == "balance")              target = "Balance Ledger";
        else if (name == "corporation")          target = "Nation overview"; // BL-1406: slot 1
        // "Building" until 2026-08-30, and no window has EVER had that name —
        // construction_panel.cpp calls `foldout_begin("Construction")`. A third
        // instance of the same silence, found only because half 2 of the fix
        // above made the names worth checking against the actual call sites.
        else if (name == "construction")         target = "Construction";
        else if (name == "military")             target = "Military"; // slot 7: foldout_begin("Military")
        else if (name == "space")                target = "Space";    // slot 9: foldout_begin("Space")
        else if (name == "diplomacy")            target = "##diplomacy_body"; // slot 8: its body scrolls in this child
        // The tile's building list scrolls in its own child (BL-1255: the rail
        // rows sit at the road ladder's foot and inside Infrastructure).
        else if (name == "build_list")           target = "##build_list";
        else if (name == "generation_ledger")    target = "Generation Ledger";
        else if (name == "decisions")            target = "AI decisions";
        else if (name == "strategy")             target = "Strategy readout";
        // The Market ledger's Goods table scrolls in its own child (BL-686), so
        // the request must name the CHILD, not the window.
        else if (name == "market")               target = "##goods_scroll";
        // The Trades tab has a scroller of its OWN (BL-687) — four headed
        // sections in one child. It needs its own name because a tab strip's two
        // views are two different scrollers and only one is on screen; aiming
        // "market" at the Goods child while Trades was up would have been NR-719
        // by a third route.
        else if (name == "market_trades")        target = "##trades_scroll";
        else if (name == "market_rockets")       target = "##rockets_scroll"; // BL-1925
        else if (name == "building_money")       target = "##building_money";  // BL-1925: a building card's money table
        else if (name == "convoys")              target = "Convoys";
        // BL-904: the pre-game wizard's left column has NO named ledger window
        // to aim at -- it is a plain `BeginChild("##wiz_left", ...)` -- so a
        // script had no way to test whether a human could reach a control the
        // column had scrolled below the fold. `foldout_scroll_child` matches on
        // the id string alone, so naming the child here is enough.
        else if (name == "wizard")               target = "##wiz_left";
        // BL-1000: the pass rounds' chart child inside that column — the lapse
        // board, ticker and arc readout scroll HERE, not in the outer column.
        else if (name == "wizard_charts")        target = "##wiz_charts";
        // The seat screen's card/briefing child: the briefing and its Confirm
        // sit below the full card (Ben, 2026-10-15).
        else if (name == "seat_card")            target = "##seat_card";
        else if (name.empty())                   target = ""; // the documented "clear" call

        if (target == nullptr)
        {
            ++m_verify_failures;
            SDL_Log("verify.scroll_panel FAIL: unknown panel '%s' - the request "
                    "reached no scroller. Known: tile, history, market, balance, "
                    "corporation, construction, "
                    "generation_ledger, convoys, wizard.", name.c_str());
            ui::foldout_request_scroll("", 0.0f);
            return;
        }
        ui::foldout_request_scroll(target, static_cast<float>(fraction));
    });

    // The companion assertion to scroll_panel's own aiming (NR-719). A name this
    // build knows can still reach no scroller — the panel was not open, the view
    // was not the one holding the list, or the child was renamed — and that is the
    // same invisible failure by a different route. A script parks its scroll,
    // renders, then calls this before capturing.
    v.set_function("expect_scrolled", [this](sol::optional<std::string> label) -> bool {
        const bool ok = ui::foldout_scroll_was_claimed();
        if (!ok) ++m_verify_failures;
        SDL_Log("verify.expect_scrolled %s: %s", ok ? "PASS" : "FAIL",
                label ? label->c_str() : "");
        return ok;
    });

    // Park a surface's drill-through disclosure state (BL-214) so a capture can show
    // the EXPANDED full-screen view, not just the folded verdict line. Without this
    // the fold idiom is unverifiable — every capture would show the resting state.
    // Names mirror the detail_surface enumerators; an unknown name folds everything,
    // which is also what fold() with no argument means.
    v.set_function("fold", [this](sol::optional<std::string> name, sol::optional<int> key) {
        if (!name)
        {
            ui::fold(m_ui);
            return;
        }
        const std::string& n = *name;
        detail_surface s = detail_surface::none;
        if      (n == "history_story")    s = detail_surface::history_story;
        else if (n == "history_chain")    s = detail_surface::history_chain;
        else if (n == "generation_stage") s = detail_surface::generation_stage;
        else if (n == "corp_rollup")      s = detail_surface::corp_rollup;
        else if (n == "unit_designer")    s = detail_surface::unit_designer; // key = land class
        else if (n == "air_designer")     s = detail_surface::air_designer;  // BL-1450: key = air class
        else if (n == "ship_designer")    s = detail_surface::ship_designer; // BL-1534: key = ship class
        else if (n == "space_designer")   s = detail_surface::space_designer; // BL-1799: key = space hull
        else if (n == "rocket_trip")      s = detail_surface::rocket_trip; // BL-1925: key = the pair
        if (s == detail_surface::none) ui::fold(m_ui);
        else                           ui::expand(m_ui, s, key.value_or(0));
    });


    // The rows the Goods table actually DREW last frame, in draw order (BL-686),
    // each carrying a FRESH read of the same figure from `market_component`.
    //
    // Drawn-vs-world, not world-vs-world. A check written against the market
    // alone would re-derive the numbers and compare them to themselves — it would
    // pass against a table that drew nothing, which is exactly the failure mode
    // here: `expect_no_clipping` records ZERO over visibly clipped frames on this
    // class of surface (NR-663), and nothing had ever seen past the fourth good
    // (NR-719). So the row reports what the surface computed AND what the world
    // says, and the script requires them to agree.
    v.set_function("goods_table", [this]() {
        sol::table out = m_lua.state().create_table();
        const entity_id mid = ui::goods_market();
        const auto      mit = m_world.markets.find(mid);
        int i = 1;
        for (const ui::goods_row_record& r : ui::goods_rows())
        {
            const std::size_t ri = static_cast<std::size_t>(r.resource);
            sol::table row = m_lua.state().create_table();
            row["name"]        = r.name;
            // As DRAWN by the surface.
            row["shelf"]       = r.shelf;
            row["change"]      = r.change;
            row["price"]       = r.price;
            row["base_price"]  = r.base_price;
            row["body_avg"]    = r.body_avg;
            row["vs_base"]     = r.vs_base;
            row["supply"]      = r.supply;  // BL-1860: last month's flow, as drawn
            row["demand"]      = r.demand;
            row["samples"]     = r.samples;
            // The name column's fit, measured at the live font — the figure the
            // "does body_average_price survive" call is decided on.
            row["name_avail"]  = r.name_avail;
            row["name_needed"] = r.name_needed;
            row["name_fits"]   = (r.name_needed <= r.name_avail);
            // As the WORLD holds it, read independently right now.
            if (mit != m_world.markets.end() && ri < resource_count)
            {
                row["world_shelf"] = mit->second.inventory[ri];
                row["world_price"] = mit->second.price[ri];
                row["world_base"]  = mit->second.base_price[ri];
                row["world_supply"] = mit->second.supply[ri];
                row["world_demand"] = mit->second.demand[ri];
            }
            out[i++] = row;
        }
        return out;
    });

    // Whether the Goods table draws the body-average-price column (BL-686). The
    // design named it the first column to drop IF the row will not fit, and asked
    // that it be MEASURED first; this is the dial that lets one script capture
    // both layouts and report the name column's fit under each.
    v.set_function("goods_body_column", [this](bool on) {
        m_ui.market_goods_show_body = on;
    });

    // The Goods table's headings (BL-1517), for real presses and the fit, and the
    // sort they have set.
    v.set_function("goods_headers", [this]() {
        sol::table out = m_lua.state().create_table();
        int i = 1;
        for (const ui::goods_header_record& h : ui::goods_headers())
        {
            sol::table row = m_lua.state().create_table();
            row["name"] = h.name;
            row["x"]    = h.x;
            row["y"]    = h.y;
            row["need"] = h.need;
            row["have"] = h.have;
            out[i++] = row;
        }
        return out;
    });
    v.set_function("goods_sort", [this]() {
        sol::table out = m_lua.state().create_table();
        out["col"]  = m_ui.market_goods_sort_col;
        out["desc"] = m_ui.market_goods_sort_desc;
        return out;
    });

    // The item-glyph contact sheet (BL-1518; ICONS.md § 2b): the capture Ben reads
    // the set from, and its census, one fingerprint per good of the shape alone.
    // Names and vertex counts, nothing of the world.
    v.set_function("item_glyph_sheet", [this](bool on) {
        m_ui.verify_item_glyph_sheet = on;
    });
    v.set_function("item_glyph_census", [this]() {
        sol::table out = m_lua.state().create_table();
        int i = 1;
        for (const ui::item_glyph_census_record& r : ui::item_glyph_census())
        {
            sol::table row = m_lua.state().create_table();
            row["name"]     = r.name;
            row["key"]      = resource_names::name_of(r.resource);
            row["vertices"] = r.vertices;
            row["shape"]    = std::to_string(r.shape); // a string: Lua numbers lose the low bits
            out[i++] = row;
        }
        return out;
    });

    // The market top section's nation list as drawn (BL-1317, superseding
    // BL-688's chips) — "no national presence" is a legitimate state that must be
    // distinguishable from "the list is broken", so each row carries the world's
    // own name for the nation beside the one drawn.
    v.set_function("nation_rows", [this]() {
        sol::table out = m_lua.state().create_table();
        int i = 1;
        for (const ui::nation_row_record& c : ui::nation_rows())
        {
            sol::table row = m_lua.state().create_table();
            row["nation"]     = c.nation;
            row["name"]       = c.name;
            row["name_avail"] = c.name_avail;
            row["elided"]     = c.elided;
            const auto nit = m_world.nations.find(c.nation);
            row["world_name"] = (nit != m_world.nations.end()) ? nit->second.name : std::string{};
            out[i++] = row;
        }
        return out;
    });

    // The market top section's metrics and layout as drawn (BL-1317), with an
    // independent read of Sold here off the exchange record, so a check compares
    // two reads rather than restating one.
    v.set_function("market_top", [this]() {
        const ui::market_top_record& t = ui::market_top();
        sol::table out = m_lua.state().create_table();
        out["drawn"]        = t.drawn;
        out["market"]       = t.market;
        out["sold_known"]   = t.sold_known;
        out["sold_here"]    = t.sold_here;
        out["quarter"]      = t.quarter;
        out["traded_known"] = t.traded_known;
        out["column_h"]     = t.column_h;
        out["top_h"]        = t.top_h;
        out["legacy_row_h"] = t.legacy_row_h;
        out["goods_row_h"]  = t.goods_row_h;
        out["frame_h"]      = ImGui::GetFrameHeight();
        double world_sold = 0.0;
        const std::size_t n = m_world.exchanges.size();
        for (std::size_t k = 0; k < n; ++k)
        {
            const exchange_record& e = m_world.exchanges.oldest_first(k);
            if (e.tick == t.quarter && e.market == t.market && e.side == 0)
                world_sold += static_cast<double>(e.quantity) * static_cast<double>(e.unit_price);
        }
        out["world_sold_here"] = world_sold;

        // BL-1320: Traded in / Traded out as drawn, the one-line layout's
        // baselines, and an INDEPENDENT walk of Traded out. The walk does not
        // read the trade value record: a convoy still at progress 0 left this
        // tick (advance_convoys moves it at the next tick's start), and a
        // trade's purchase is billed at the posted price, which the exchange
        // record's purchase row for (market, good, quarter) carries as its unit
        // price (every shelf draw of that good there that tick pays the same
        // posted price, so the volume-weighted row price is that price).
        out["traded_in"]  = t.traded_in;
        out["traded_out"] = t.traded_out;
        {
            sol::table ly = m_lua.state().create_table();
            sol::table fy = m_lua.state().create_table();
            sol::table fa = m_lua.state().create_table();
            sol::table fw = m_lua.state().create_table();
            for (int k = 0; k < 3; ++k)
            {
                ly[k + 1] = t.metric_label_y[k];
                fy[k + 1] = t.metric_figure_y[k];
                fa[k + 1] = t.metric_figure_avail[k];
                fw[k + 1] = t.metric_figure_w[k];
            }
            out["metric_label_y"]      = ly;
            out["metric_figure_y"]     = fy;
            out["metric_figure_avail"] = fa;
            out["metric_figure_w"]     = fw;
        }
        double world_out = 0.0;
        int    fresh     = 0;
        int    unpriced  = 0;
        for (const convoy_component& c : m_world.convoys)
        {
            if (c.source_market != t.market || c.corp == null_entity || c.progress != 0.0f)
                continue;
            ++fresh;
            bool found = false;
            for (std::size_t k = 0; k < n && !found; ++k)
            {
                const exchange_record& e = m_world.exchanges.oldest_first(n - 1 - k);
                if (e.tick != t.quarter)
                    break; // newest quarter only (chronological ring)
                if (e.market == t.market && e.side == 1 && e.resource == c.cargo_resource)
                {
                    world_out += static_cast<double>(c.cargo_qty) * static_cast<double>(e.unit_price);
                    found = true;
                }
            }
            if (!found)
                ++unpriced;
        }
        out["world_traded_out"]    = world_out;
        out["fresh_convoys"]       = fresh;
        out["fresh_unpriced"]      = unpriced;
        return out;
    });

    // --- The Trades tab (BL-687) ------------------------------------------
    // Four readers, one per section, and they are deliberately NOT one call
    // returning a tagged list: the whole design point is that the three reads
    // are not equally cheap and must not be presented as one table, so a check
    // that could not tell them apart could not assert the thing being built.
    //
    // Same drawn-vs-world discipline as `goods_table` above — these read what
    // the SURFACE computed, so an assertion crosses the surface against world
    // state rather than restating the world to itself. On this class of surface
    // `expect_no_clipping` records zero even over visibly clipped frames
    // (NR-663), so the assertions are the whole verdict.

    // One manual-trade row (BL-1269) as a Lua table — reads 1 and 2 share it.
    const auto trade_row = [this](const ui::trade_row_record& r) {
        sol::table row = m_lua.state().create_table();
        row["trade_id"]    = r.trade_id;
        row["good"]        = r.name;
        row["good_key"]    = resource_names::name_of(r.resource); // the id set_trade takes
        row["holder"]      = r.corp_name;
        row["holder_id"]   = r.corp;
        row["from_market"] = r.from_market;
        row["from"]        = r.from_name;
        row["to_market"]   = r.to_market;
        row["to"]          = r.to_name;
        row["points"]      = r.points;
        row["units"]       = r.units;
        row["mine"]        = r.mine;
        return row;
    };

    /// Read 1 — the player's own manual trades touching the market, as drawn.
    v.set_function("my_trades", [this, trade_row]() {
        sol::table out = m_lua.state().create_table();
        int i = 1;
        for (const ui::trade_row_record& r : ui::my_trades())
            out[i++] = trade_row(r);
        return out;
    });

    // The trade-points line AS DRAWN (BL-1269): made, reserve (as set and as
    // used), auto, and what the player's manual trades ask for. `drawn` is false
    // when the Trades tab was not on screen.
    v.set_function("trade_points_panel", [this]() {
        sol::table out = m_lua.state().create_table();
        const ui::trade_points_record& p = ui::trade_points_read();
        out["drawn"]        = p.drawn;
        out["made"]         = p.made;
        out["reserve"]      = p.reserve;
        out["reserve_used"] = p.reserve_used;
        out["auto"]         = p.auto_points;
        out["manual_asked"] = p.manual_asked;
        out["manual_count"] = p.manual_count;
        out["edit"]         = p.edit;        // the reserve field as drawn
        out["set_enabled"]  = p.set_enabled; // "Set reserve" pressable this frame
        out["plus_x"] = p.plus_x; out["plus_y"] = p.plus_y; // the field's "+" step
        out["set_x"]  = p.set_x;  out["set_y"]  = p.set_y;  // "Set reserve"
        return out;
    });

    // BL-1269: the player's manual trades in WORLD state, every one, in
    // placement order — independent of any surface, so a check can cross the
    // drawn rows against what the seam actually stored.
    v.set_function("world_player_trades", [this]() {
        sol::table out = m_lua.state().create_table();
        int i = 1;
        for (const standing_trade& t : m_world.trades)
        {
            if (t.owner != viewing_seat(m_world))
                continue;
            sol::table row = m_lua.state().create_table();
            row["trade_id"]    = t.id;
            row["good"]        = std::string(ui::resource_name(t.resource));
            row["good_key"]    = resource_names::name_of(t.resource);
            row["from_market"] = t.from_market;
            row["to_market"]   = t.to_market;
            row["points"]      = t.points;
            out[i++] = row;
        }
        return out;
    });

    // BL-1269: press the Trades tab's own presses without a mouse — they enqueue
    // exactly what the tab's buttons enqueue onto `pending_order_commands`, which
    // app::render drains through apply_corp_command next frame (and writes the
    // result to `trade_message`). `verify.set_trade` above goes straight to the
    // seam; these go through the surface's queue, so a check can prove the
    // queue path a click takes.
    v.set_function("trades_tab_add", [this](const std::string& res, unsigned from, unsigned to,
                                            double points) -> bool {
        bool ok = false;
        const resource_type r = resource_names::resource_from_name(res, ok);
        if (!ok || !std::isfinite(points))
            return false;
        corp_command cmd;
        cmd.corp         = viewing_seat(m_world);
        cmd.verb         = corp_verb::set_trade;
        cmd.target       = r;
        cmd.subject      = static_cast<entity_id>(from);
        cmd.counterparty = static_cast<entity_id>(to);
        cmd.quantity     = static_cast<float>(points);
        m_ui.pending_order_commands.push_back(cmd);
        return true;
    });
    v.set_function("trades_tab_remove", [this](unsigned trade_id) {
        corp_command cmd;
        cmd.corp  = viewing_seat(m_world);
        cmd.verb  = corp_verb::clear_trade;
        cmd.order = static_cast<std::uint32_t>(trade_id);
        m_ui.pending_order_commands.push_back(cmd);
    });
    v.set_function("trade_message", [this]() -> std::string { return m_ui.trade_message; });

    // BL-1269: the market ids on a body, ascending — so a trade script can name a
    // second market to trade to without guessing an id.
    v.set_function("markets_on_body", [this](entity_id body) {
        std::vector<entity_id> ids;
        for (const auto& [mid, mc] : m_world.markets)
            if (mc.body == body)
                ids.push_back(mid);
        std::sort(ids.begin(), ids.end());
        sol::table out = m_lua.state().create_table();
        int i = 1;
        for (const entity_id m : ids)
            out[i++] = m;
        return out;
    });

    // BL-1319: the market whose catchment holds grid tile (col, row) on the active
    // body, or 0 — so the UI fixture can stock the shelf its own muster base draws
    // (`stock_market`), not every shelf on the body. The catchment is what the
    // Market lens already paints; no tile data beyond it is returned.
    v.set_function("market_at", [this](int col, int row) -> unsigned {
        for (const auto& [tid, tc] : m_world.tiles)
            if (tc.body == m_ui.active_body && tc.grid_x == col && tc.grid_y == row)
                return static_cast<unsigned>(market_for_tile(m_world, tid));
        return 0u;
    });

    // BL-1315: a market's display name, as every surface shows it
    // (`ui::market_city_name`) — so a script can count distinct names per body.
    v.set_function("market_name", [this](entity_id mid) -> std::string {
        return ui::market_city_name(m_world, mid);
    });

    // Read 2 — every manual trade touching the selected market, whoever owns
    // it. `open` is the GATE (the player owns a building on that body), and it
    // is reported separately because a shut gate and an empty book are different
    // answers that the surface must not collapse — nor may a check.
    v.set_function("market_trades", [this, trade_row]() {
        sol::table out = m_lua.state().create_table();
        sol::table rows = m_lua.state().create_table();
        int i = 1;
        for (const ui::trade_row_record& r : ui::market_trades())
            rows[i++] = trade_row(r);
        out["open"] = ui::market_trades_open();
        out["rows"] = rows;
        return out;
    });

    // Read 3 — the potential-trade derivation, as drawn and IN DRAW ORDER, so a
    // script can assert the ranking is really descending by margin (ranking is
    // permitted on this surface and only on this one — CONCEPT.md § Player
    // identity, and Ben's 2026-08-29 qualification of it).
    v.set_function("potential_trades", [this]() {
        sol::table out = m_lua.state().create_table();
        int i = 1;
        for (const ui::potential_trade_record& r : ui::potential_trades())
        {
            sol::table row = m_lua.state().create_table();
            row["good"]         = r.name;
            row["good_key"]     = resource_names::name_of(r.resource); // the id set_trade takes
            row["to"]           = r.dest_name;
            row["to_market"]    = r.dest_market;
            row["dir"]          = r.import ? "in" : "out"; // the Dir column (Ben, 2026-11-19)
            row["from_market"]  = r.source_market;
            row["with"]         = r.other_name;
            row["buy_price"]    = r.buy_price;
            row["sell_price"]   = r.sell_price;
            row["haulage"]      = r.haulage;
            row["margin"]       = r.margin;
            row["margin_per_point"] = r.margin_per_point; // the ranking key
            out[i++] = row;
        }
        return out;
    });

    // The gate on read 3 (BL-1516): the points the surface gated on, beside an
    // independent read of the same question and of what the trade verb will accept
    // as a source. Figures the Trades tab already prints; no position.
    v.set_function("potential_gate", [this]() {
        sol::table out = m_lua.state().create_table();
        const entity_id actor = viewing_seat(m_world);
        const entity_id mid   = ui::trades_market();
        const std::map<entity_id, float> pts = market_trade_points(m_world, m_registry, nullptr, actor);
        const auto it = pts.find(mid);
        const std::vector<entity_id> src = corp_trade_markets(m_world, actor);
        out["market"]       = mid;
        out["points"]       = ui::potential_trade_points();
        out["world_points"] = (it != pts.end()) ? it->second : 0.0f;
        out["verb_source"]  = std::binary_search(src.begin(), src.end(), mid);
        return out;
    });

    // The history half, over `world::exchanges`. There is NO `profit` key here
    // and there must never be one: `stockpile_component` is `quantities[]` and
    // nothing else, so no cost basis exists anywhere in the model and a margin
    // is not derivable from a sale. `revenue` is `quantity * unit_price`, which
    // is what the clearing statement actually accrued.
    //
    // `seller_is_market` / `buyer_is_market` report the `null_entity` side, which
    // MEANS THE MARKET and not "unknown" — three of the four clearing paths trade
    // against the market and carry the volume, so a surface that blanked those
    // rows would show almost nothing.
    v.set_function("trade_history", [this]() {
        sol::table out = m_lua.state().create_table();
        int i = 1;
        for (const ui::exchange_row_record& r : ui::exchange_rows())
        {
            sol::table row = m_lua.state().create_table();
            row["tick"]             = r.tick;
            row["good"]             = r.name;
            row["quantity"]         = r.quantity;
            row["unit_price"]       = r.unit_price;
            row["revenue"]          = r.revenue;
            row["seller"]           = r.seller;
            row["buyer"]            = r.buyer;
            row["seller_is_market"] = r.seller_is_market;
            row["buyer_is_market"]  = r.buyer_is_market;
            out[i++] = row;
        }
        return out;
    });

    // The market the Trades tab last drew for, and the body it sits on — so a
    // check can name a second body, re-point the selector and assert the gate
    // actually moved rather than assuming it did.
    v.set_function("trades_market", [this]() {
        sol::table out = m_lua.state().create_table();
        const entity_id mid = ui::trades_market();
        out["market"] = mid;
        const auto mit = m_world.markets.find(mid);
        out["body"] = (mit != m_world.markets.end()) ? mit->second.body : null_entity;
        return out;
    });

    // BL-1266: the WORLD's own count of manual trades touching a body,
    // independent of any surface: `out` leave a market on the body, `in` land
    // on one, `mine` are the player's among either. (The order book this read
    // once counted retired with corporation pools — BL-1265.)
    v.set_function("world_orders_on_body", [this](entity_id body) {
        sol::table out = m_lua.state().create_table();
        int outs = 0, ins = 0, mine = 0;
        const auto on_body = [&](entity_id mid) {
            const auto it = m_world.markets.find(mid);
            return it != m_world.markets.end() && it->second.body == body;
        };
        for (const standing_trade& t : m_world.trades)
        {
            const bool o = on_body(t.from_market), i = on_body(t.to_market);
            if (o) ++outs;
            if (i) ++ins;
            if ((o || i) && t.owner == viewing_seat(m_world)) ++mine;
        }
        out["sells"] = outs;
        out["buys"]  = ins;
        out["mine"]  = mine;
        return out;
    });

    // BL-1266 (TRADE.md): set a MANUAL trade for the player through the real
    // `set_trade` verb — `res` from market `from` to market `to` with `points`
    // trade points a tick. Returns the corp_command_result name.
    v.set_function("set_trade", [this](const std::string& res, unsigned from, unsigned to,
                                       double points) -> std::string {
        bool ok = false;
        const resource_type r = resource_names::resource_from_name(res, ok);
        if (!ok || !std::isfinite(points))
            return std::string("rejected_invalid");
        corp_command cmd;
        cmd.tick         = static_cast<int>(m_sim_loop.day_tick());
        cmd.corp         = viewing_seat(m_world);
        cmd.verb         = corp_verb::set_trade;
        cmd.subject      = static_cast<entity_id>(from);
        cmd.counterparty = static_cast<entity_id>(to);
        cmd.target       = r;
        cmd.quantity     = static_cast<float>(points);
        const corp_command_result cr = apply_corp_command(m_world, m_registry, cmd);
        return std::string(cr == corp_command_result::applied ? "applied" : "rejected");
    });

    // BL-1266: the player's trade reserve := `points`, through `set_trade_reserve`.
    v.set_function("set_trade_reserve", [this](double points) -> bool {
        corp_command cmd;
        cmd.tick     = static_cast<int>(m_sim_loop.day_tick());
        cmd.corp     = viewing_seat(m_world);
        cmd.verb     = corp_verb::set_trade_reserve;
        cmd.quantity = static_cast<float>(points);
        return apply_corp_command(m_world, m_registry, cmd) == corp_command_result::applied;
    });

    // BL-1266: the trade points the player's trade buildings made on the last pass.
    v.set_function("player_trade_points", [this]() -> double {
        const auto it = m_world.nations.find(viewing_seat(m_world)); // BL-1407: the player IS its nation
        return it == m_world.nations.end() ? 0.0 : static_cast<double>(it->second.trade_points);
    });

    // Does the player own a building on this body — read from the world, not
    // from the surface. `market_trades().open` must equal this and nothing else.
    v.set_function("player_operates_on", [this](entity_id body) {
        const auto cit = m_world.nations.find(viewing_seat(m_world)); // BL-1407
        if (cit == m_world.nations.end())
            return false;
        for (const entity_id bid : cit->second.state_assets)
        {
            const auto bit = m_world.buildings.find(bid);
            if (bit == m_world.buildings.end())
                continue;
            const auto tit = m_world.tiles.find(bit->second.tile);
            if (tit != m_world.tiles.end() && tit->second.body == body)
                return true;
        }
        return false;
    });

    // Bodies that carry a market, with whether the player operates on each — so a
    // script can FIND a body where the gate must be shut rather than guessing an
    // id and asserting nothing when it guesses wrong.
    v.set_function("market_bodies", [this]() {
        sol::table out = m_lua.state().create_table();
        std::vector<entity_id> bodies;
        for (const auto& [mid, mc] : m_world.markets)
        {
            (void)mid;
            if (std::find(bodies.begin(), bodies.end(), mc.body) == bodies.end())
                bodies.push_back(mc.body);
        }
        std::sort(bodies.begin(), bodies.end());
        int i = 1;
        for (const entity_id b : bodies)
        {
            sol::table row = m_lua.state().create_table();
            row["body"] = b;
            const auto bit = m_world.bodies.find(b);
            row["name"] = (bit != m_world.bodies.end()) ? bit->second.name : std::string{};
            bool operates = false;
            const auto cit = m_world.nations.find(viewing_seat(m_world)); // BL-1407
            if (cit != m_world.nations.end())
                for (const entity_id bid : cit->second.state_assets)
                {
                    const auto bd = m_world.buildings.find(bid);
                    if (bd == m_world.buildings.end())
                        continue;
                    const auto tit = m_world.tiles.find(bd->second.tile);
                    if (tit != m_world.tiles.end() && tit->second.body == b) { operates = true; break; }
                }
            row["operates"] = operates;
            // The body's lowest-id market — what `select_market` is handed to
            // re-point the ledger at this body.
            entity_id first = null_entity;
            for (const auto& [mid, mc] : m_world.markets)
                if (mc.body == b && (first == null_entity || mid < first))
                    first = mid;
            row["market"] = first;
            out[i++] = row;
        }
        return out;
    });

    // Re-point the Market ledger's selectors at a market, THROUGH THE PATH A
    // CLICK TAKES: the ledger jumps its Body/Market combos when the player's
    // selection becomes a market entity (BL-159's focus routing), so this sets
    // the selection rather than reaching into the ledger's own statics. A check
    // that poked the statics would verify a route no press can take.
    v.set_function("select_market", [this](unsigned id) {
        if (m_world.markets.count(static_cast<entity_id>(id)))
            m_ui.selected_entity = static_cast<entity_id>(id);
    });

    // The exchange ring's own size, so a check can tell "the surface filtered
    // everything out" from "nothing has cleared anywhere yet".
    v.set_function("world_exchange_count", [this]() {
        return static_cast<int>(m_world.exchanges.size());
    });

    // BL-1269: the exchange ring's span — oldest and newest econ tick it still
    // holds, and how many of its rows name @p market — so a history read that
    // comes back empty can say whether the market traded nothing or the ring
    // rolled its rows out (the ring is bounded; rows per tick vary with the world).
    v.set_function("exchange_ring_span", [this](entity_id market) {
        sol::table out = m_lua.state().create_table();
        const std::size_t n = m_world.exchanges.size();
        int oldest = -1, newest = -1, here = 0;
        for (std::size_t k = 0; k < n; ++k)
        {
            const exchange_record& e = m_world.exchanges.oldest_first(k);
            if (oldest < 0 || e.tick < oldest) oldest = e.tick;
            if (e.tick > newest) newest = e.tick;
            if (e.market == market) ++here;
        }
        out["oldest_tick"] = oldest;
        out["newest_tick"] = newest;
        out["rows_here"]   = here;
        out["rows"]        = static_cast<int>(n);
        return out;
    });

    // Every good the selected market actually trades (`base_price > 0`), so a
    // script can assert the table listed ALL of them and not just the handful
    // above the fold.
    v.set_function("market_traded_goods", [this]() {
        sol::table out = m_lua.state().create_table();
        const auto mit = m_world.markets.find(ui::goods_market());
        int i = 1;
        if (mit != m_world.markets.end())
            for (std::size_t r = 0; r < resource_count; ++r)
                if (mit->second.base_price[r] > 0.0f)
                    out[i++] = std::string{ui::resource_name(static_cast<resource_type>(r))};
        return out;
    });

    // The current lens, by the name `set_overlay` accepts — so a script can
    // assert the Convoys ledger armed `trade_flow` when its rail slot was
    // pressed (convoys.md § 3).
    v.set_function("overlay_name", [this]() {
        return std::string{overlay_script_name(m_ui.overlay)};
    });
    // BL-1796 (space lenses rework): the armed lens and how many marks it drew on
    // the space rung's last primary frame (0 where it has no answer). Counts only.
    v.set_function("space_lens", [this](sol::this_state ts) -> sol::table {
        sol::state_view lua(ts);
        sol::table out = lua.create_table();
        out["lens"]  = std::string{overlay_script_name(m_ui.overlay)};
        out["marks"] = m_ui.space_lens_marks;
        // BL-1808: the caption the lens drew at the canvas's left edge ("title |
        // line"), what the screen already shows; empty off the space rungs.
        out["caption"] = m_ui.primary_level == canvas_level::planetary ? std::string{}
                                                                       : ui::space_lens_caption();
        return out;
    });

    // BL-1222: what the Trade-flow lens drew on the last Planetary frame — arrows,
    // refusal markers, and the held corporation's passes it read — so a script
    // can assert the lens shows nothing of a corporation the player left.
    v.set_function("trade_flow_counts", [this]() {
        return std::make_tuple(m_ui.trade_flow_arrows, m_ui.trade_flow_markers,
                               m_ui.trade_flow_passes);
    });

    // The Trade-flow lens's ROUTED paths (Ben, 2026-10-26): of the flows drawn last frame,
    // how many rode a network route and how many fell back to the straight arrow, and
    // how many routes the lens holds with their total tile count. Counts only.
    v.set_function("trade_flow_routes", [this]() {
        sol::table out = m_lua.state().create_table();
        out["routed"]   = m_ui.trade_flow_routed;
        out["unrouted"] = m_ui.trade_flow_unrouted;
        out["routes"]   = static_cast<int>(m_ui.tf_routes.size());
        long long tiles = 0;
        int over_water = 0, over_rail = 0;
        for (const auto& r : m_ui.tf_routes)
        {
            tiles += static_cast<long long>(r.tiles.size());
            bool wet = false, rail = false;
            for (const entity_id t : r.tiles)
            {
                const auto it = m_world.tiles.find(t);
                if (it != m_world.tiles.end() && is_water(it->second.substrate)) wet = true;
                if (m_world.rail_track.count(t) != 0) rail = true;
            }
            over_water += wet ? 1 : 0;
            over_rail  += rail ? 1 : 0;
        }
        out["tiles"]      = tiles;
        // The record under the lens, for a check that finds nothing drawn: how many
        // shipments the player's window holds, and the player's convoys in flight.
        int shipments = 0;
        for (const trade_flow_pass& tp : seat_trade_flow(m_world, viewing_seat(m_world))) // BL-1882
            shipments += static_cast<int>(tp.shipments.size());
        int convoys = 0;
        for (const auto& cv : m_world.convoys)
            if (cv.corp == viewing_seat(m_world) || cv.corp == viewing_seat(m_world))
                ++convoys;
        out["shipments"]  = shipments;
        out["convoys"]    = convoys;
        out["over_water"] = over_water; // routes with a sea or lake leg
        out["over_rail"]  = over_rail;  // routes riding a railway
        // Where the routed heads landed last frame (Ben, 2026-10-26): counts only.
        out["heads"]          = m_ui.tf_heads_drawn;
        out["heads_in_dest"]  = m_ui.tf_heads_in_dest_hex;   // tip and base inside the dest centre's hex
        out["ends_at_centre"] = m_ui.tf_routes_end_at_centre; // route's last tile is the dest centre
        out["head_worst_r"]   = m_ui.tf_head_worst_r;         // worst head point, in hex radii from the centre
        // Where the first route's source market centre is, so a capture can frame it:
        // a market centre is public (the Market lens draws it), a position only.
        out["has_first"] = false;
        if (!m_ui.tf_routes.empty())
        {
            const auto mit = m_world.markets.find(m_ui.tf_routes.front().src);
            if (mit != m_world.markets.end())
                if (const auto ct = m_world.tiles.find(mit->second.centre_tile); ct != m_world.tiles.end())
                {
                    out["has_first"] = true;
                    out["first_x"] = ct->second.grid_x;
                    out["first_y"] = ct->second.grid_y;
                    out["first_len"] = static_cast<int>(m_ui.tf_routes.front().tiles.size());
                }
        }
        return out;
    });

    // STAGE ONE TRADE-FLOW RECORD (Ben, 2026-10-26: the lens draws a flow over the network
    // it rides). Verify-only: the trade pass refuses the player's shipments on the verify
    // world (its nation's Logistic Point pool is empty, BL-1361), so the lens had nothing
    // to route. This prices the leg with the DISPATCHER'S OWN call (`price_trade_leg`) and
    // appends to the newest player pass exactly the shipment `run_trades` records - the
    // same waypoints - without moving a good, a credit or a point. The record is a
    // write-only view record the simulation never reads and never saves. Returns whether
    // the leg was viable and its shape (mode, ports, stations), nothing else.
    v.set_function("stage_trade_flow", [this](unsigned src, unsigned dst, const std::string& res,
                                              double units) {
        sol::table out = m_lua.state().create_table();
        out["ok"] = false;
        bool rok = false;
        const resource_type r = resource_names::resource_from_name(res, rok);
        if (!rok || !std::isfinite(units) || !(units > 0.0))
            return out;
        const entity_id a = static_cast<entity_id>(src), b = static_cast<entity_id>(dst);
        if (m_world.markets.find(a) == m_world.markets.end() || m_world.markets.find(b) == m_world.markets.end())
            return out;
        const logistics_nodes nodes = collect_logistics_nodes(m_world);
        const convoy_leg leg = price_trade_leg(m_world, m_registry, nodes, viewing_seat(m_world), a, b,
                                               static_cast<std::size_t>(r), static_cast<float>(units));
        if (!leg.viable)
            return out;
        if (m_world.player_trade_flow.empty() || m_world.player_trade_flow.back().corp != viewing_seat(m_world))
        {
            trade_flow_pass tp;
            tp.corp = viewing_seat(m_world);
            m_world.player_trade_flow.push_back(std::move(tp));
        }
        m_world.player_trade_flow.back().shipments.push_back(
            { a, b, static_cast<std::uint16_t>(r), static_cast<float>(units), 0.0f, leg.mode,
              leg.origin_tile, leg.port_a, leg.port_b, leg.station_a, leg.station_b });
        out["ok"]       = true;
        out["sea"]      = leg.mode == convoy_mode::sea;
        out["ports"]    = leg.port_a != null_entity && leg.port_b != null_entity;
        out["stations"] = leg.station_a != null_entity && leg.station_b != null_entity;
        return out;
    });

    // SEA LANES AND PORTS (Ben, 2026-10-26: "lanes that are not connected to ports"). A
    // census on the active body, COUNTS ONLY to Lua - never a tile's position or figure,
    // so the standing rule on tile data is untouched. The diagnosis's positions go to
    // the log (stdout) from C++, for the report, and never cross the seam.
    //   joins: lane-to-port joins the canvas draws (its own plan, ui_state).
    v.set_function("lane_port_census", [this]() {
        sol::table out = m_lua.state().create_table();
        out["joins"] = m_ui.lane_port_joins;
        const entity_id body = m_ui.active_body;
        const auto bit = m_world.bodies.find(body);
        if (bit == m_world.bodies.end())
            return out;
        const int gw = bit->second.grid_width, gh = bit->second.grid_height;
        const std::vector<entity_id>& grid = body_tile_grid(m_world, body);
        const auto at = [&](int x, int y) -> const tile_component* {
            if (y < 0 || y >= gh || gw <= 0) return nullptr;
            const std::size_t i = static_cast<std::size_t>(y) * gw + static_cast<std::size_t>(((x % gw) + gw) % gw);
            if (i >= grid.size()) return nullptr;
            const auto it = m_world.tiles.find(grid[i]);
            return it != m_world.tiles.end() ? &it->second : nullptr;
        };
        const auto laned = [&](int x, int y) { const tile_component* t = at(x, y); return t && t->lane_level > 0; };
        // Port tiles: standing, and any port building at all (building or decommissioned).
        std::map<std::pair<int, int>, int> port_state; // 2 standing, 1 not standing
        for (const auto& [bid, b] : m_world.buildings)
        {
            (void)bid;
            if (b.type != building_type::port) continue;
            const auto tit = m_world.tiles.find(b.tile);
            if (tit == m_world.tiles.end() || tit->second.body != body) continue;
            const int st = (b.ticks_remaining <= 0 && !b.decommissioned) ? 2 : 1;
            int& v2 = port_state[{tit->second.grid_x, tit->second.grid_y}];
            v2 = std::max(v2, st);
        }
        const auto port_beside = [&](int x, int y, int need) {
            for (int side = 0; side < 6; ++side)
            {
                const hex_neighbors::coord nb = hex_neighbors::neighbour(x, y, side);
                const auto f = port_state.find({((nb.gx % gw) + gw) % gw, nb.gy});
                if (f != port_state.end() && f->second >= need) return true;
            }
            return false;
        };
        const auto port_within = [&](int x, int y, int rad) {
            for (const auto& [pos, st] : port_state)
            {
                int dx = std::abs(pos.first - x); dx = std::min(dx, gw - dx);
                if (dx <= rad && std::abs(pos.second - y) <= rad) return true;
            }
            return false;
        };
        const auto coastal = [&](int x, int y) {
            for (int side = 0; side < 6; ++side)
            {
                const hex_neighbors::coord nb = hex_neighbors::neighbour(x, y, side);
                const tile_component* t = at(nb.gx, nb.gy);
                if (t && !is_water(t->substrate)) return true;
            }
            return false;
        };
        int ports = 0, ports_laned = 0, ports_unlaned_lane_near = 0, ports_dry = 0;
        for (const auto& [pos, st] : port_state)
        {
            if (st < 2) continue;
            ++ports;
            bool wet = false, ln = false;
            for (int side = 0; side < 6; ++side)
            {
                const hex_neighbors::coord nb = hex_neighbors::neighbour(pos.first, pos.second, side);
                const tile_component* t = at(nb.gx, nb.gy);
                if (t && is_water(t->substrate)) wet = true;
                if (t && t->lane_level > 0) ln = true;
            }
            if (!wet) ++ports_dry;
            if (ln) { ++ports_laned; continue; }
            bool lane_close = false;
            for (int dy = -3; dy <= 3 && !lane_close; ++dy)
                for (int dx = -3; dx <= 3 && !lane_close; ++dx)
                    lane_close = laned(pos.first + dx, pos.second + dy);
            if (lane_close)
            {
                ++ports_unlaned_lane_near;
                std::printf("[lane_port_census] port at %d,%d: no lane on its sides, a lane within 3\n",
                            pos.first, pos.second);
            }
        }
        int lane_tiles = 0, ends = 0, ends_at_port = 0, ends_at_unstanding = 0, orphan = 0;
        int orphan_coastal = 0, orphan_port_near = 0, printed = 0;
        for (int y = 0; y < gh; ++y)
            for (int x = 0; x < gw; ++x)
            {
                if (!laned(x, y)) continue;
                ++lane_tiles;
                const int deg = (laned(x + 1, y) ? 1 : 0) + (laned(x - 1, y) ? 1 : 0)
                              + (laned(x, y + 1) ? 1 : 0) + (laned(x, y - 1) ? 1 : 0);
                if (deg > 1) continue;
                ++ends;
                if (port_beside(x, y, 2)) { ++ends_at_port; continue; }
                if (port_beside(x, y, 1)) { ++ends_at_unstanding; continue; }
                ++orphan;
                const bool c = coastal(x, y);
                const bool pn = port_within(x, y, 3);
                orphan_coastal += c ? 1 : 0;
                orphan_port_near += pn ? 1 : 0;
                if (printed < 16)
                {
                    ++printed;
                    std::printf("[lane_port_census] lane end at %d,%d (deg %d): no port beside; %s; %s\n",
                                x, y, deg, c ? "on a coast" : "open water",
                                pn ? "a port within 3" : "no port within 3");
                }
            }
        std::fflush(stdout);
        out["ports"]        = ports;          // standing ports on the body
        out["ports_laned"]  = ports_laned;    // with a lane tile on one of its six sides
        out["ports_dry"]    = ports_dry;      // with no water on any side
        out["ports_unlaned_lane_near"] = ports_unlaned_lane_near; // no lane beside, one within 3
        out["lane_tiles"]   = lane_tiles;
        out["ends"]         = ends;           // lane tiles with at most one cardinal lane neighbour
        out["ends_at_port"] = ends_at_port;   // beside a standing port
        out["ends_at_unstanding"] = ends_at_unstanding; // beside a port still building / decommissioned
        out["orphan_ends"]  = orphan;         // beside no port at all
        out["orphan_coastal"]   = orphan_coastal;
        out["orphan_port_near"] = orphan_port_near;
        return out;
    });

    // Drill one row into the expanded Corporation-dashboard roll-up (BL-248), or
    // -1 to return to the roll-up itself.
    v.set_function("rollup_drill", [this](int row) { m_ui.corp_rollup_drill = row; });

    // `verify.why_note` lived here, arming BL-247's question-log sentinel. Removed
    // 2026-08-02 with the log's draw path (NEEDS_REVIEW NR-018) — the log is
    // development documentation now, not an in-game surface, so there is nothing on
    // screen for a script to open. Scripts calling it must drop the call.

    // Open the Layer 4 construction / building-management panel so a capture shows
    // the building surface. The scaffold panel takes no economy state to populate.
    v.set_function("show_construction", [this]() {
        m_ui.show_construction_panel = true;
    });

    // Arm placement mode for a building type (and optional extraction target) so a
    // capture shows the Planetary ghost marker. Names mirror the UI vocabulary;
    // unknown names leave the mode unchanged. Non-mutating — this is the v0.0.5
    // placement scaffold (no construction is committed).
    v.set_function("place_mode",
        [this](const std::string& type, sol::optional<std::string> target) {
            building_type bt = building_type::none;
            if (type == "extraction")      bt = building_type::extraction_site;
            else if (type == "processing") bt = building_type::processing_facility;
            else if (type == "port")       bt = building_type::port;
            else if (type == "launchpad")  bt = building_type::launchpad;
            else if (type == "logistics_hub") bt = building_type::inland_logistics_hub;
            else if (type == "military_base") bt = building_type::military_base; // BL-325 S1
            else if (type == "airbase")       bt = building_type::airbase;       // BL-1450
            else if (type == "missile_silo")  bt = building_type::missile_silo;  // BL-1643
            else if (type == "centre_works")  bt = building_type::centre_works;  // BL-1776
            else if (type == "marketplace") bt = building_type::planetary_marketplace; // BL-1269
            // "none" leaves placement mode, so a script that placed a building can
            // press the canvas as a player again (BL-1425's group press).
            if (type == "none")
                m_ui.construction.active = false;
            if (bt == building_type::none)
                return;
            m_ui.construction.active = true;
            m_ui.construction.type   = bt;
            if (target)
            {
                const std::string& t = *target;
                if (t == "iron_ore")             m_ui.construction.target = resource_type::iron_ore;
                else if (t == "petroleum")       m_ui.construction.target = resource_type::petroleum;
                else if (t == "water")           m_ui.construction.target = resource_type::water;
                else if (t == "agricultural_produce") m_ui.construction.target = resource_type::agricultural_produce;
            }
        });

    // Commit a real placement (verify harness): place the currently-armed building
    // type/target on the first valid, unoccupied tile of the active body via the
    // SAME construct_building path the interactive click uses — so a script can prove
    // a fresh player can actually BUILD, not merely arm placement. This is the
    // coverage the build flow lacked (build_walkthrough armed but never committed;
    // construction_harness uses a hand-built registry without the real material
    // costs), which let the BL-044 construction deadlock ship invisibly. Returns the
    // construction_result name ("placed" on success).
    v.set_function("build_first_valid", [this]() -> std::string {
        const building_type bt  = m_ui.construction.type;
        const resource_type tgt = m_ui.construction.target;
        std::unordered_set<entity_id> occupied;
        for (const auto& [bid, bc] : m_world.buildings)
            occupied.insert(bc.tile);
        for (const auto& [tid, tc] : m_world.tiles)
        {
            if (tc.body != m_ui.active_body || occupied.count(tid))
                continue;
            // BL-323 S2: filter on the SAME reach budget construct_building will
            // enforce. Without this the scan offers a tile the authoritative gate
            // then refuses, which reads as a broken build rather than a rule.
            body_reach_field(m_world, tc.body);
            // BL-1399: asked AS the player, so the own-ground gate (a nation builds
            // only on its own ground) filters the scan the build door will enforce.
            if (!placement_rules::can_place_in_world(m_world, tid, bt, tgt,
                                                     m_registry.construction().max_logistics_reach,
                                                     viewing_seat(m_world)))
                continue;
            entity_id built = null_entity;
            const construction_result r = construct_building(
                m_world, m_registry, viewing_seat(m_world), tid, bt, tgt, built);
            const char* name =
                r == construction_result::placed                 ? "placed" :
                r == construction_result::invalid_tile           ? "invalid_tile" :
                r == construction_result::insufficient_funds     ? "insufficient_funds" :
                r == construction_result::out_of_range           ? "out_of_range" :
                r == construction_result::no_corp                ? "no_corp" :
                r == construction_result::no_tile                ? "no_tile" :
                r == construction_result::slot_occupied          ? "slot_occupied" :
                r == construction_result::insufficient_materials ? "insufficient_materials" :
                r == construction_result::tech_locked            ? "tech_locked" :
                r == construction_result::era_locked             ? "era_locked" :
                r == construction_result::wrong_air              ? "wrong_air" :
                r == construction_result::needs_road             ? "needs_road" :
                r == construction_result::foreign_ground         ? "foreign_ground" :
                r == construction_result::site_busy              ? "site_busy" : "failed";
            if (r == construction_result::placed)
            {
                m_ui.selected_entity = built;
                m_ground.touch(); // as the live construction path does (BL-1246)
            }
            SDL_Log("verify.build_first_valid: %s at tile (%d,%d)", name, tc.grid_x, tc.grid_y);
            return std::string(name);
        }
        SDL_Log("verify.build_first_valid: no valid unoccupied tile on active body");
        return std::string("no_valid_tile");
    });

    // Build the armed type on a SPECIFIC tile (col, row) of the active body, through
    // the same construct_building path as build_first_valid, and select the result.
    //
    // build_first_valid takes the first valid tile anywhere on the body, which is
    // fine for proving placement works but not for staging a *running* building:
    // construction is material-gated, so a site on a tile whose local market is dry
    // stays paused forever however many ticks the script runs. Choosing the tile lets
    // a check build where the market can actually supply it.
    v.set_function("build_at", [this](int col, int row) -> std::string {
        for (const auto& [tid, tc] : m_world.tiles)
        {
            if (tc.body != m_ui.active_body || tc.grid_x != col || tc.grid_y != row)
                continue;
            entity_id built = null_entity;
            const construction_result r = construct_building(
                m_world, m_registry, viewing_seat(m_world), tid,
                m_ui.construction.type, m_ui.construction.target, built);
            const char* name =
                r == construction_result::placed                 ? "placed" :
                r == construction_result::invalid_tile           ? "invalid_tile" :
                r == construction_result::insufficient_funds     ? "insufficient_funds" :
                r == construction_result::out_of_range           ? "out_of_range" :
                r == construction_result::no_corp                ? "no_corp" :
                r == construction_result::no_tile                ? "no_tile" :
                r == construction_result::slot_occupied          ? "slot_occupied" :
                r == construction_result::insufficient_materials ? "insufficient_materials" :
                r == construction_result::tech_locked            ? "tech_locked" :
                r == construction_result::era_locked             ? "era_locked" :
                r == construction_result::wrong_air              ? "wrong_air" :
                r == construction_result::needs_road             ? "needs_road" :
                r == construction_result::foreign_ground         ? "foreign_ground" :
                r == construction_result::site_busy              ? "site_busy" : "failed";
            if (r == construction_result::placed)
            {
                m_ui.selected_entity = built;
                m_ground.touch(); // as the live construction path does (BL-1246)
            }
            SDL_Log("verify.build_at: %s at tile (%d,%d)", name, col, row);
            return std::string(name);
        }
        SDL_Log("verify.build_at: no tile (%d,%d) on the active body", col, row);
        return std::string("no_tile");
    });

    // Assertion primitive (verify harness): on a false condition, bump the failure
    // count (→ non-zero exit, like a golden miss) and log; so a logic check can
    // PASS/FAIL a script the way a golden diff does.
    v.set_function("expect", [this](bool ok, sol::optional<std::string> msg) {
        if (!ok) ++m_verify_failures;
        SDL_Log("verify.expect %s: %s", ok ? "PASS" : "FAIL",
                msg ? msg->c_str() : "");
    });

    // BL-215 text-overflow ledger. clipping() reads the running FAIL count
    // (clipped + unfittable); expect_no_clipping(label) logs every FAIL record,
    // adds them to m_verify_failures, and writes screenshots/text_overflow.txt.
    // Sanctioned elide-with-tooltip records stay WARN-only.
    v.set_function("clipping", [this]() -> int {
        return static_cast<int>(ui::overflow_failures());
    });
    v.set_function("expect_no_clipping", [this](sol::optional<std::string> label) -> int {
        const std::size_t fails = ui::overflow_failures();
        for (const ui::text_overflow& r : ui::overflows())
        {
            if (r.sev == ui::overflow_severity::elided)
                continue;
            SDL_Log("verify.expect_no_clipping FAIL [%s] %s: \"%s\" "
                    "(needed %.0fpx, available %.0fpx, frame %s)",
                    label ? label->c_str() : "", r.site, r.text.c_str(),
                    static_cast<double>(r.needed), static_cast<double>(r.available),
                    r.frame.empty() ? "-" : r.frame.c_str());
            ++m_verify_failures;
        }
        std::error_code ec;
        std::filesystem::create_directories("screenshots", ec);
        ui::write_overflow_report("screenshots/text_overflow.txt");

        // BL-714 — A CHECK MUST PROVE IT LOOKED.
        //
        // This reported "0 failure(s), 0 record(s)" across a whole 31-capture shell
        // pass while the Corporation dashboard visibly truncated a label mid-word
        // and a clipped button sat on screen (NR-614 / NR-663). Nothing was wrong
        // with the arithmetic: zero records is the correct output when nothing
        // routed through the text_fit helpers, and that label is drawn with plain
        // ImGui text this ledger's scope never reaches.
        //
        // So zero failures out of zero observations is not a pass, it is an
        // instrument reporting on a subject it never saw — and it is strictly worse
        // than a red row, because it is trusted. `overflow_observations()` counts the
        // looks rather than the findings, and a check with no looks is now FAIL.
        //
        // This does NOT fix the coverage gap; a surface drawn outside text_fit is
        // still invisible here. It makes the gap announce itself instead of reading
        // as a clean bill of health, which is what lets the coverage work be scoped.
        const std::size_t looks = ui::overflow_observations();
        if (looks == 0)
        {
            ++m_verify_failures;
            SDL_Log("verify.expect_no_clipping FAIL [%s]: VACUOUS — the overflow ledger "
                    "measured 0 text draws, so 0 failures means it never looked, not that "
                    "nothing clipped. Either the captured surface draws no text through "
                    "ui::fit_text/wrap_text/add_fit_text (a coverage gap, not a pass), or "
                    "recording was off. See BL-714.",
                    label ? label->c_str() : "");
            return -1;
        }

        SDL_Log("verify.expect_no_clipping %s: %zu failure(s), %zu record(s), "
                "%zu text draw(s) measured",
                fails == 0 ? "PASS" : "FAIL", fails, ui::overflows().size(), looks);
        return static_cast<int>(fails);
    });

    // BL-714 companion: the raw look count, so a script can assert its OWN floor
    // ("this ledger should see at least N draws on this surface") rather than only
    // the zero case expect_no_clipping now guards.
    v.set_function("observations", [this]() -> int {
        return static_cast<int>(ui::overflow_observations());
    });

    // === BL-113 interactive-flow acceptance primitives ======================
    // Three more real-commit-path mutators mirroring build_first_valid: each drives
    // the SAME state a UI control writes, so an acceptance script proves the player
    // action reaches the sim, then asserts the effect after ticking. See the
    // scripts/verify/{recipe_workforce,sell_order,survey_dispatch}.lua scripts.

    // --- US-007: recipe / workforce change ----------------------------------
    // Locate the player's first processing_facility (the only type with a recipe
    // choice) and report {found, recipes} so a script can decide what to set. Returns
    // recipes = the number of selectable recipes for that building's type.
    v.set_function("first_processing_building", [this]() {
        sol::state& s = m_lua.state();
        sol::table  out = s.create_table();
        const auto cit = m_world.nations.find(viewing_seat(m_world)); // BL-1407
        if (cit != m_world.nations.end())
        {
            for (const entity_id bld_id : cit->second.state_assets)
            {
                const auto bit = m_world.buildings.find(bld_id);
                if (bit == m_world.buildings.end()) continue;
                if (bit->second.type != building_type::processing_facility) continue;
                out["found"]   = true;
                out["tile"]    = static_cast<unsigned>(bit->second.tile);
                out["recipes"] = m_registry.play_recipe_count(building_type::processing_facility);
                out["index"]   = bit->second.active_recipe_index;
                out["workforce"] = bit->second.workforce_target;
                return out;
            }
        }
        out["found"] = false;
        return out;
    });

    // Set a building's active recipe by index via the SAME writes the construction
    // panel's recipe combo performs (b.active_recipe_index + b.recipe = registry id
    // of the chosen recipe). Keys on tile like the panel does (buildings key on their
    // own id; the panel scans for tile == selection). Returns the recipe name applied,
    // or "" if the tile has no building. Non-economic — the next econ_step honours it.
    // ONE BUILDING PER PRODUCT (BL-1641): only the building's own methods, and only a
    // legal step from the running one (`method_step_between`: a variant, or the
    // running method's upgrade) - another product, the way down an upgrade or an
    // unrelated method is REFUSED ("" back, nothing written) - and the step is written
    // to every building of the product stack on the tile, so a fixture can never
    // change what a building makes or leave a mixed stack. The same method is a no-op
    // that answers its name. Free and instant, unlike the seam (no cost, no cooldown).
    v.set_function("set_building_recipe", [this](unsigned tile_u, int index) -> std::string {
        const entity_id tile = static_cast<entity_id>(tile_u);
        for (auto& [bid, b] : m_world.buildings)
        {
            if (b.tile != tile) continue;
            const int n = m_registry.play_recipe_count(b.type);
            if (n <= 0) return std::string("");
            int i = std::clamp(index, 0, n - 1);
            // An index past the list means "the last one": the last one this nation may
            // run, so the clamp never lands on a recipe research has not opened. One it
            // asked for by position and may not run is refused below.
            const entity_id owner = building_owner_of(m_world, bid).id;
            const building_type type = b.type;
            const auto open_at = [&](int at) {
                return recipe_offered(m_world, m_registry, owner,
                                      m_registry.recipe_id(m_registry.play_recipe_at(type, at).name));
            };
            if (index >= n)
                while (i > 0 && !open_at(i))
                    --i;
            const recipe& r = m_registry.play_recipe_at(b.type, i);
            if (!open_at(i))
            {
                SDL_Log("verify.set_building_recipe: tile=%u index=%d recipe=%s REFUSED (tech_locked)",
                        tile_u, i, r.name.c_str());
                return std::string("");
            }
            // The body's air (Ben, 2026-10-09): a route the tile's body cannot run
            // is refused here as at every other door — nothing written, "" back.
            if (!recipe_runs_at_tile(m_world, r, tile))
            {
                SDL_Log("verify.set_building_recipe: tile=%u index=%d recipe=%s REFUSED (wrong_air)",
                        tile_u, i, r.name.c_str());
                return std::string("");
            }
            const std::uint16_t to = m_registry.recipe_id(r.name);
            if (b.type == building_type::processing_facility && to != b.recipe)
            {
                const recipe* cur = m_registry.get_recipe(b.recipe);
                if (cur != nullptr && m_registry.method_step_between(b.recipe, to) == method_step::none)
                {
                    SDL_Log("verify.set_building_recipe: tile=%u index=%d recipe=%s REFUSED (%s)",
                            tile_u, i, r.name.c_str(),
                            cur->group != r.group ? "another product" : "not a step from the running method");
                    return std::string("");
                }
                if (cur != nullptr)
                    for (const entity_id m : product_stack_members(m_world, m_registry, tile, cur->group, bid))
                    {
                        building_component& mb = m_world.buildings.at(m);
                        mb.recipe              = to;
                        mb.active_recipe_index = i;
                    }
            }
            b.active_recipe_index = i;
            b.recipe              = to;
            SDL_Log("verify.set_building_recipe: tile=%u index=%d recipe=%s",
                    tile_u, i, r.name.c_str());
            return r.name;
        }
        return std::string("");
    });

    // A FIXTURE: set a building's workforce target (0–200 internal; shown as target/2 %) directly. Since
    // BL-1322 no player control writes it (the game steps it each quarter), so
    // this is the only way a script can stage a starting target; the next
    // econ step moves a player building one 50-internal step (25 % shown) from here. Returns the
    // applied value.
    v.set_function("set_building_workforce", [this](unsigned tile_u, int pct) -> int {
        const entity_id tile = static_cast<entity_id>(tile_u);
        for (auto& [bid, b] : m_world.buildings)
        {
            if (b.tile != tile) continue;
            b.workforce_target = std::clamp(pct, 0, workforce_target_max);
            SDL_Log("verify.set_building_workforce: tile=%u target=%d",
                    tile_u, b.workforce_target);
            return b.workforce_target;
        }
        return -1;
    });

    // Read the last econ report's output for the building on `tile` — the units it
    // credited to the pool this tick. Lets a recipe/workforce script assert the
    // change took effect after econ_step. Returns -1 if no report row for that tile.
    v.set_function("building_output", [this](unsigned tile_u) -> double {
        const entity_id tile = static_cast<entity_id>(tile_u);
        for (const building_report& br : m_last_econ_report.buildings)
        {
            const auto bit = m_world.buildings.find(br.building);
            if (bit != m_world.buildings.end() && bit->second.tile == tile)
                return static_cast<double>(br.output_quantity);
        }
        return -1.0;
    });

    // --- US-008: standing sell-order placement ------------------------------
    // Place a standing sell order through the SAME path the Market Ledger's
    // "Add sell order" button uses — which since BL-293 is the corp-command seam,
    // not a push onto a vector. Applied immediately here rather than enqueued: a
    // verify script is a caller with a mutable world in hand, so it takes the same
    // route app::render takes when it drains m_ui.pending_order_commands. Body
    // resolves to the player's home body. Returns the resulting count of the
    // player's standing orders, so a script can assert the order registered — and
    // a REJECTED order now returns the unchanged count rather than silently
    // registering, which the old vector path could not express at all.
    // THE BINDING THAT MAKES A BATTLE REACHABLE AT ALL (BL-469's rider, NR-345).
    //
    // Before this, `verify_api` called `apply_corp_command` exactly once, hard-
    // wired to `place_sell_order`. There was NO path from a script to a fight:
    // battle discovery is gated on `corp_hostile_pairs`, which only
    // `declare_hostile` writes, which only the live corporation panel reaches —
    // and `corp_ai` never declares. So every visual requirement on the battle
    // card was green-but-blind by construction, which is precisely the failure
    // NR-345 records. One generic binding subsumes hostility, hiring, marching
    // and withdrawal rather than growing four narrow ones.
    //
    // IT IS AN AI-FACING-SEAM-SHAPED SURFACE, so it follows that standing rule
    // even though it is only reachable from a local script: every field is
    // validated as the value that LANDS in the destination, the whole command is
    // rejected on violation, and a rejection mutates nothing. The verb is range-
    // gated against `corp_verb_count` exactly as `run_serve` gates the wire.
    //
    // Returns the corp_command_result as a string, so a script asserts the
    // OUTCOME rather than inferring it from a side effect.
    v.set_function("corp_command", [this](sol::table t) -> std::string {
        const int verb_i = t.get_or("verb", -1);
        if (verb_i < 0 || verb_i >= static_cast<int>(corp_verb_count))
            return "rejected_invalid"; // out of range: never narrow-cast it into a real verb

        corp_command cmd;
        cmd.tick = static_cast<int>(m_sim_loop.day_tick());
        cmd.corp = static_cast<entity_id>(t.get_or("corp",
                       static_cast<unsigned int>(viewing_seat(m_world))));
        cmd.verb = static_cast<corp_verb>(verb_i);

        cmd.subject      = static_cast<entity_id>(t.get_or("subject", 0u));
        cmd.counterparty = static_cast<entity_id>(t.get_or("counterparty", 0u));
        cmd.tile         = static_cast<entity_id>(t.get_or("tile", 0u));
        // BL-1443 (every march goes to a tile): a script may name the tile by the
        // grid position it already reads off verify.units(), on the active body.
        // Resolved here and sent; nothing about the tile comes back to Lua.
        // March only (cold review): no other verb gains a position oracle.
        if (cmd.verb == corp_verb::march_unit && cmd.tile == null_entity
            && t["col"].valid() && t["row"].valid())
        {
            const int col = t.get_or("col", -1), row = t.get_or("row", -1);
            for (const auto& [tid, tc] : m_world.tiles)
                if (tc.body == m_ui.active_body && tc.grid_x == col && tc.grid_y == row)
                {
                    cmd.tile = tid;
                    break;
                }
        }
        cmd.province     = static_cast<uint32_t>(t.get_or("province",
                               static_cast<unsigned int>(no_province)));
        cmd.unit_type    = static_cast<uint16_t>(t.get_or("unit_type", 0));

        // `order` is a live field on other verbs (a standing order's id), so it
        // survives the mercenary tear-out that took accept_offer's `units` array.
        cmd.order = static_cast<uint32_t>(t.get_or("order", 0u));

        // Sprint 50 (air_gate.lua / sea_lane.lua): set_recipe's recipe and
        // dispatch_convoy's cargo + quantity. Named, not numbered, so a script
        // cannot hand a positional id across a recipe-table change; an unknown
        // name REJECTS rather than defaulting, and a quantity is range-checked
        // as the float it lands in before the narrowing cast.
        if (const sol::optional<std::string> rn = t["recipe_name"]; rn)
        {
            cmd.recipe = m_registry.recipe_id(*rn);
            if (cmd.recipe == no_recipe) return "rejected_invalid";
        }
        if (const sol::optional<std::string> tn = t["target_name"]; tn)
        {
            bool ok = false;
            cmd.target = resource_names::resource_from_name(*tn, ok);
            if (!ok) return "rejected_invalid";
        }
        if (const sol::optional<double> q = t["quantity"]; q)
        {
            if (!std::isfinite(*q) || std::fabs(*q) > static_cast<double>(FLT_MAX))
                return "rejected_invalid";
            cmd.quantity = static_cast<float>(*q);
        }

        // Range-check BEFORE the narrowing cast, not after — a value that fits a
        // Lua number can still be outside the destination's domain.
        const int wf = t.get_or("workforce", 100);
        if (wf < 0 || wf > workforce_target_max) return "rejected_invalid"; // 0-200 internal
        cmd.workforce = wf;
        // BL-1296: the state industry a command acts for (0 = the corp's own book).
        cmd.as_nation = static_cast<entity_id>(t.get_or("as_nation", 0u));
        // BL-1449: assign_air_mission's provinces, `provinces = { id, id, ... }` — at
        // most k_air_mission_provinces_max integers, each a uint32 other than
        // no_province, range-checked before the narrowing cast; anything else
        // rejects the whole command. Whether each names a province is the seam's.
        if (const sol::optional<sol::table> pt = t["provinces"]; pt)
        {
            const std::size_t n = pt->size();
            if (n > k_air_mission_provinces_max) return "rejected_invalid";
            for (std::size_t i = 1; i <= n; ++i)
            {
                const sol::optional<double> v = (*pt)[i];
                if (!v || !std::isfinite(*v) || *v < 0.0 || *v >= static_cast<double>(no_province)
                    || *v != std::floor(*v))
                    return "rejected_invalid";
                cmd.air_provinces[i - 1] = static_cast<uint32_t>(*v);
            }
        }
        if (const sol::optional<int> ty = t["type"]; ty)
        {
            if (*ty < 0 || *ty >= static_cast<int>(building_type_count)) return "rejected_invalid";
            cmd.type = static_cast<building_type>(*ty);
        }

        const auto r = apply_corp_command(m_world, m_registry, cmd);
        switch (r)
        {
            case corp_command_result::applied:              return "applied";
            case corp_command_result::rejected_no_corp:     return "rejected_no_corp";
            case corp_command_result::rejected_not_owner:   return "rejected_not_owner";
            case corp_command_result::rejected_invalid:     return "rejected_invalid";
            case corp_command_result::rejected_placement:   return "rejected_placement";
            case corp_command_result::rejected_funds:       return "rejected_funds";
            case corp_command_result::rejected_state:       return "rejected_state";
            case corp_command_result::rejected_tech_locked: return "rejected_tech_locked";
            case corp_command_result::rejected_era_locked:  return "rejected_era_locked";
            case corp_command_result::rejected_wrong_air:   return "rejected_wrong_air";
            case corp_command_result::rejected_terrain:     return "rejected_terrain"; // BL-1455
            case corp_command_result::rejected_no_recruits: return "rejected_no_recruits"; // BL-1463
            case corp_command_result::rejected_cooldown:    return "rejected_cooldown";
            case corp_command_result::rejected_embargo:     return "rejected_embargo";
            case corp_command_result::rejected_no_capacity: return "rejected_no_capacity";
            case corp_command_result::rejected_no_input_access: return "rejected_no_input_access";
            case corp_command_result::rejected_reputation:  return "rejected_reputation";
        }
        return "rejected_invalid";
    });

    // The Buildings view's ROSTER, exactly as the surface computes it: one row per
    // named building type the player owns at least one of, with its count, its summed
    // per-quarter net, whether it is the expanded group, and its members' entity ids.
    //
    // Read from `player_building_groups` — the same function the view draws from — so
    // a check compares the SURFACE's arithmetic against a sum it does itself from
    // `verify.buildings()` (which carries each building's own profit and group). The
    // aggregation is what is under test; asking the surface to confirm itself would
    // test nothing.
    v.set_function("building_groups", [this]() {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        sol::table  rows = st.create_table();
        int n = 0;
        for (const ui::building_group& g :
             ui::player_building_groups(m_world, m_registry, m_last_econ_report))
        {
            sol::table row = st.create_table();
            row["name"]     = g.name;
            row["count"]    = g.count;
            row["total"]    = g.total;
            row["expanded"] = (m_ui.construction.buildings_expanded == g.name);
            sol::table mem = st.create_table();
            int m = 0;
            for (const entity_id id : g.members)
                mem[++m] = static_cast<unsigned>(id);
            row["members"] = mem;
            rows[++n] = row;
        }
        out["rows"]     = rows;
        out["groups"]   = n;
        out["view"]     = m_ui.construction.panel_view;
        out["expanded"] = m_ui.construction.buildings_expanded;
        out["selected"] = static_cast<unsigned>(m_ui.selected_entity);
        return out;
    });

    // Where the Construction ledger's own controls landed this frame, so a check can
    // press the REAL control. Same reasoning as `tile_screen`; the fields
    // are documented on `ui_state::construction_controls`. `open_ledger_ok` being
    // FALSE on a rival building's card is an assertion in its own right — the
    // Buildings view is the player's estate, so the button must not be there.
    v.set_function("construction_controls", [this]() {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        const auto& c   = m_ui.construction_ui;
        out["tab_ok"]         = (c.tab_x[0] >= 0.0f && c.tab_x[1] >= 0.0f);
        out["construction_x"] = c.tab_x[0];
        out["construction_y"] = c.tab_y[0];
        out["buildings_x"]    = c.tab_x[1];
        out["buildings_y"]    = c.tab_y[1];
        out["group_ok"]       = (c.group_x >= 0.0f);
        out["group_x"]        = c.group_x;
        out["group_y"]        = c.group_y;
        out["member_ok"]      = (c.member_x >= 0.0f);
        out["member_x"]       = c.member_x;
        out["member_y"]       = c.member_y;
        out["member"]         = static_cast<unsigned>(c.member);
        out["construct_ok"]   = (c.construct_x >= 0.0f);
        out["construct_x"]    = c.construct_x;
        out["construct_y"]    = c.construct_y;
        out["open_ledger_ok"] = (c.open_ledger_x >= 0.0f);
        out["open_ledger_x"]  = c.open_ledger_x;
        out["open_ledger_y"]  = c.open_ledger_y;
        out["levers_ok"]      = (c.levers_for != null_entity);
        out["levers_for"]     = static_cast<unsigned>(c.levers_for);
        // The Buildings roster's drawn height against the tab it fills (Ben,
        // 2026-10-26: it takes the whole tab, less the levers below it).
        out["roster_h"]       = c.roster_h;
        out["roster_avail"]   = c.roster_avail;
        out["levers_h"]       = c.levers_h;
        // Idle on top, location below (Ben, 2026-11-19): what the roster drew -
        // counts and the words it printed, nothing the screen does not show.
        out["idle_rows"]        = c.idle_rows;
        out["first_idle_cause"] = c.first_idle_cause;
        out["provinces_spanned"] = c.location_headers;     // by the open type
        // Whether the canvas ringed a hovered roster row's tile (a yes, no position).
        out["row_hover_ringed"] = (c.row_hover_drawn != null_entity);
        out["building_ringed"]  = c.building_ring_drawn; // the selected building's tile took the outline
        // THE BUILD-PROGRESS CIRCLES the canvas drew this frame (Ben, 2026-10-26),
        // by screen position and the days they show - the surface reporting its
        // own marks, so a check hovers the real circle. No tile is named.
        sol::table marks = st.create_table();
        int mn = 0;
        for (const construction_controls::site_mark& m : c.site_marks)
        {
            sol::table e = st.create_table();
            e["building"]   = static_cast<unsigned>(m.building);
            e["days_done"]  = m.days_done;
            e["days_total"] = m.days_total;
            e["x"]          = m.x;
            e["y"]          = m.y;
            e["r"]          = m.r;
            marks[++mn] = e;
        }
        out["site_marks"]     = marks;
        out["n_site_marks"]   = mn;
        // The site card drawn this frame (the circle's hover or the queue row's).
        // Stale after a frame without one: the card is per frame, the field is not.
        const bool card_now = c.site_card_frame >= 0 && ImGui::GetFrameCount() - c.site_card_frame <= 1;
        out["site_card_for"]  = card_now ? static_cast<unsigned>(c.site_card_for) : 0u;
        out["site_card_text"] = card_now ? c.site_card_text : std::string();
        return out;
    });

    // === THE SITE FINDER (Ben, 2026-10-25): construction_sites.lua ===
    //
    // The building picker's options, by the names the combo shows.
    v.set_function("site_options", [this]() {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        int n = 0;
        for (const site_option& o : ui::site_options(m_world, m_registry))
        {
            sol::table e = st.create_table();
            e["name"]     = o.name;
            e["category"] = o.category;
            // The recipe's group: the name the door's row for it shows.
            const recipe* orc = (o.type == building_type::processing_facility)
                                    ? m_registry.get_recipe(o.recipe) : nullptr;
            e["group"]    = orc != nullptr ? orc->group : std::string();
            out[++n] = e;
        }
        return out;
    });
    // Choose a building exactly as picking it in the combo does (the same two fields
    // the Selectable writes). Returns false, changing nothing, for an unknown name.
    v.set_function("site_pick", [this](const std::string& name) -> bool {
        for (const site_option& o : ui::site_options(m_world, m_registry))
            if (o.name == name)
            {
                m_ui.site_finder.armed  = true;
                m_ui.site_finder.choice = o;
                return true;
            }
        SDL_Log("verify.site_pick: no option named '%s'", name.c_str());
        return false;
    });
    v.set_function("site_clear", [this]() { m_ui.site_finder.armed = false; });
    // THE SURFACE REPORTING WHAT IT DREW, the build_door idiom: the ledger's rows in
    // their drawn order with the figure each sorts on, the canvas's class counts and
    // marks, and where the picker and the visible rows landed so a check presses the
    // REAL control. Each row is a tile the ledger already shows on screen; nothing
    // here reads a tile the surface did not.
    v.set_function("site_finder", [this]() {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        const site_finder_state& sf = m_ui.site_finder;
        out["armed"]        = sf.armed;
        out["live"]         = sf.live;
        out["choice"]       = sf.armed ? sf.choice.name : std::string();
        out["sort_col"]     = sf.sort_col;
        out["sort_desc"]    = sf.sort_desc;
        out["own_tiles"]    = sf.own_tiles;
        out["unaffordable"] = sf.unaffordable;
        out["no_lp_rows"]   = sf.no_lp_rows;
        out["eval_ms"]      = sf.eval_ms;
        out["evaluations"]  = sf.evaluations;
        out["map_marks"]    = sf.map_marks;
        out["ties_full_cover"]  = sf.ties_full_cover;
        out["ties_profit"]      = sf.ties_profit;
        out["ties_profit_cost"] = sf.ties_profit_cost;
        out["covered_rows"]     = sf.covered_rows;
        out["ties_covered"]     = sf.ties_covered;
        out["picker_x"]     = sf.picker_x;
        out["picker_y"]     = sf.picker_y;
        // The tenth grant (Ben, 2026-11-09): the Site Finder tab's press point, and the
        // COUNT and TEXT of the Net labels the canvas drew over tiles - never a position.
        out["tab_x"]        = sf.tab_x;
        out["tab_y"]        = sf.tab_y;
        out["tab_ok"]       = sf.tab_x >= 0.0f;
        {
            sol::table nl = st.create_table();
            int nn = 0;
            for (const std::string& t : sf.net_labels)
                nl[++nn] = t;
            out["net_labels"]   = nl;
            out["n_net_labels"] = nn;
        }
        {
            sol::table pr = st.create_table();
            int pn = 0;
            for (const site_finder_state::picker_row& o : sf.picker_rows)
            {
                sol::table e = st.create_table();
                e["name"]     = o.name;
                e["category"] = o.category;
                e["glyph_r"]  = o.glyph_r;
                e["need"]     = o.need;
                e["have"]     = o.have;
                e["x"]        = o.x;
                e["y"]        = o.y;
                pr[++pn] = e;
            }
            out["picker_rows"]   = pr;
            out["n_picker_rows"] = pn;
        }
        int valid = 0, flagged = 0;
        for (const std::uint8_t c : sf.cls)
        {
            if (c == 1) ++valid;
            if (c == 2) ++flagged;
        }
        out["lens_valid"]   = valid;
        out["lens_flagged"] = flagged;
        sol::table rows = st.create_table();
        int rn = 0;
        for (const site_row& r : sf.rows)
        {
            sol::table row = st.create_table();
            row["x"]       = r.x;
            row["y"]       = r.y;
            row["tile"]    = static_cast<unsigned>(r.tile);
            row["priced"]  = r.priced;
            row["profit"]  = r.profit;
            row["earn3"]   = r.earn3; // the 3 yr column, the default sort (Ben, 2026-11-12)
            row["full"]    = r.profit_full_cover;
            row["capex"]   = r.capex;
            row["cover"]   = r.cover;
            row["no_lp"]   = r.no_logistics;
            row["market"]  = r.market_name;
            row["place"]   = r.place;
            row["near"]    = r.place_near;
            // What the row's Net hover says, in the same figures.
            row["starved"]         = r.starved;
            row["runway_warn"]     = r.runway_warn;
            row["runway_text"]     = r.runway_text;
            rows[++rn] = row;
        }
        out["rows"]   = rows;
        out["n_rows"] = rn;
        sol::table drawn = st.create_table();
        int dn = 0;
        for (const site_finder_state::drawn_row& d : sf.drawn)
        {
            sol::table row = st.create_table();
            row["tile"] = static_cast<unsigned>(d.tile);
            row["x"]    = d.x;
            row["y"]    = d.y;
            row["net_text"] = d.net_text;
            drawn[++dn] = row;
        }
        out["drawn"]   = drawn;
        out["n_drawn"] = dn;
        // The class the canvas washed the SELECTED tile with (-1: none), and each
        // header's fit - what it needed unelided against what the column gave it.
        out["selected_wash"] = sf.selected_wash;
        sol::table hdr = st.create_table();
        int hn = 0;
        for (const site_finder_state::header_fit& h : sf.headers)
        {
            sol::table e = st.create_table();
            e["label"] = h.label;
            e["need"]  = h.need;
            e["have"]  = h.have;
            hdr[++hn] = e;
        }
        out["headers"]   = hdr;
        out["n_headers"] = hn;
        return out;
    });

    // === BL-1370 (a road names which neighbour it crosses to): roads.lua ===
    //
    // The road ladder arms rather than builds, so the press has NO visible result
    // of its own - the result is a set of highlights on the canvas. Three things
    // therefore have to be readable: where the real press is, what the UI armed and
    // highlighted, and what the RULES admit. The script compares the last two
    // itself, so a bug in the highlight cannot agree with itself.
    //
    // `edges` is `count_road_edges` - every roaded crossing in the world, each one
    // once - which is how "the press laid exactly one crossing" is asserted without
    // reading a tile.
    v.set_function("road_state", [this]() {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        const auto& c   = m_ui.construction_ui;
        sol::table  rows = st.create_table();
        int         n    = 0;
        out["fold_x"] = c.road_fold_x;
        out["fold_y"] = c.road_fold_y;
        for (const construction_controls::road_row& r : c.road_rows)
        {
            sol::table row = st.create_table();
            row["tier"]      = static_cast<int>(r.tier);
            row["fold"]      = r.fold;
            row["h"]         = r.h;
            row["name"]      = r.name;
            row["x"]         = r.x;
            row["y"]         = r.y;
            row["cost"]      = r.cost;
            row["enabled"]   = r.enabled;
            row["targets"]   = r.targets;
            row["explainer"] = r.explainer;
            rows[++n]        = row;
        }
        out["rows"]   = rows;
        out["n_rows"] = n;
        out["armed"]    = (c.road_arm_tile != null_entity);
        out["arm_tier"] = static_cast<int>(c.road_arm_tier);
        {
            const auto tit = m_world.tiles.find(c.road_arm_tile);
            out["arm_x"] = tit != m_world.tiles.end() ? tit->second.grid_x : -1;
            out["arm_y"] = tit != m_world.tiles.end() ? tit->second.grid_y : -1;
        }
        sol::table hl = st.create_table();
        int         hn = 0;
        for (const construction_controls::road_highlight& h : c.road_highlights)
        {
            sol::table e = st.create_table();
            e["x"] = h.x; e["y"] = h.y; e["side"] = h.side;
            hl[++hn] = e;
        }
        out["highlights"]   = hl;
        out["n_highlights"] = hn;
        out["drawn"]        = c.road_drawn;
        out["edges"]        = count_road_edges(m_world);
        out["message"]      = m_ui.construction.last_message;
        return out;
    });

    // THE RULES' OWN ANSWER for one tile at one tier: every hex side
    // `placement_rules::can_place_road` admits, as { side, x, y } of the neighbour it
    // crosses to. This is the ORACLE the highlight is checked against, and the
    // scanner a check uses to find a tile with nowhere left to go.
    //
    // It is a second, independent call site of the same gate `place_road` runs - not
    // a copy of the canvas's loop - so "the highlight is exactly what the rules
    // admit" is an assertion rather than a tautology. It answers only WHERE a road
    // may be laid, which is what the highlight already shows on screen; no
    // substrate, deposit, owner or tier is exposed (the standing no-tile-data rule,
    // same shape as `find_deposit_tile`'s grant).
    v.set_function("road_admits", [this](int col, int row, int tier) {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        entity_id   tile = null_entity;
        for (const auto& [tid, tc] : m_world.tiles)
            if (tc.body == m_ui.active_body && tc.grid_x == col && tc.grid_y == row)
            {
                tile = tid;
                break;
            }
        sol::table sides = st.create_table();
        int        n     = 0;
        if (tile != null_entity)
        {
            for (int s = 0; s < 6; ++s)
            {
                // THE SAME ACTOR THE UI ASKS AS (BL-1357): the admitted set depends on
                // who holds the ground, so an oracle asking nation-blind would disagree
                // with the highlight at every border.
                if (!placement_rules::can_place_road(m_world, tile, s,
                                                     static_cast<std::uint8_t>(tier),
                                                     viewing_seat(m_world)))
                    continue;
                const entity_id other = road_edge_neighbour(m_world, tile, s);
                const auto      oit   = m_world.tiles.find(other);
                if (oit == m_world.tiles.end())
                    continue;
                sol::table e = st.create_table();
                e["side"] = s;
                e["x"]    = oit->second.grid_x;
                e["y"]    = oit->second.grid_y;
                sides[++n] = e;
            }
        }
        out["ok"]      = (tile != null_entity);
        out["sides"]   = sides;
        out["n_sides"] = n;
        return out;
    });

    // STAGE THE GROUND, NEVER THE GATE (BL-1380). No building may stand on a tile with no
    // roaded edge (PRODUCTION.md § A building needs a road), and the nine headless fixtures
    // that place one therefore write `road_edges_on_every_side(1)` on their hand-built tiles.
    // A Lua check had no way to do the same, so `construction_progress.lua` — whose fixture
    // places an extraction site on a deposit the generated lattice never reached — went red
    // on its FIRST assertion and cascaded. This is that idiom, reachable from a script: it
    // gives the fixture's ground a road so the gate PASSES on its own terms. It is not a way
    // round the gate; a tile this did not reach is still refused.
    //
    // ONE CROSSING, NOT SIX, and the restraint is the point: a roaded edge is counted by the
    // Logistic Point pool, billed by network upkeep and discounted by the reach field
    // (LOGISTICS.md § 4), so a six-sided stamp would move three economies to satisfy one
    // rule. The side is picked deterministically — the lowest crossable side with a LAND
    // neighbour, falling back to any crossable neighbour — so a run is reproducible, and
    // land is preferred because a single crossing onto water is a jetty, which generation is
    // forbidden to lay (LOGISTICS.md § 4, "a bridge is laid whole or not at all").
    //
    // Reports `laid` (crossings written: 0 when the ground was already roaded) and `roaded`
    // (does this tile now carry a road at all) — "this tile is on the network", the one road
    // question components.hpp keeps legitimate. No tier, substrate, owner or deposit.
    v.set_function("stage_road", [this](int col, int row, sol::optional<int> tier) {
        sol::table out = m_lua.state().create_table();
        out["ok"] = false; out["laid"] = 0; out["roaded"] = false;
        const int t = tier.value_or(1);
        if (t < 1 || t > 3)
            return out; // out of the domain: reject whole, write nothing
        entity_id tile = null_entity;
        for (const auto& [tid, tc] : m_world.tiles)
            if (tc.body == m_ui.active_body && tc.grid_x == col && tc.grid_y == row)
            {
                tile = tid;
                break;
            }
        const auto tit = m_world.tiles.find(tile);
        if (tile == null_entity || tit == m_world.tiles.end())
            return out;
        out["ok"] = true;
        const auto water = [](const tile_component& tc) {
            return tc.substrate == terrain_substrate::ocean
                || tc.substrate == terrain_substrate::coast
                || tc.substrate == terrain_substrate::lake;
        };
        int pick = -1, fallback = -1;
        for (int s = 0; s < 6 && pick < 0; ++s)
        {
            if (!road_side_is_crossable(s, tit->second.grid_y))
                continue;
            const auto oit = m_world.tiles.find(road_edge_neighbour(m_world, tile, s));
            if (oit == m_world.tiles.end())
                continue;
            if (water(oit->second))
            {
                if (fallback < 0)
                    fallback = s;
                continue;
            }
            pick = s;
        }
        if (pick < 0)
            pick = fallback;
        int laid = 0;
        if (pick >= 0 && lay_road_edge(m_world, tile, pick, static_cast<std::uint8_t>(t)))
        {
            ++laid;
            invalidate_logistics_caches(m_world); // the network changed; the caller is one call
            m_ground.touch();                     // ...and the ground draws it (BL-1246)
        }
        out["laid"]   = laid;
        out["roaded"] = tile_has_road(tit->second);
        SDL_Log("verify.stage_road: (%d,%d) tier %d - %d crossing(s) laid on side %d, roaded %d",
                col, row, t, laid, pick, tile_has_road(tit->second) ? 1 : 0);
        return out;
    });

    // === BL-1375 (a crossing with a water end draws): roads.lua ===
    //
    // THE BIT, NOT THE PIXELS. A road draws as a run across the edge it crosses
    // (ui/RENDERING.md § "Roads draw across the edge they cross"), and the bake expresses
    // that as a LINK BIT per tile per cardinal direction (bake_source::route_links): no
    // bit, no run, whatever the style. The defect Ben saw — "not every road is rendering"
    // — was the bake refusing road data to a WATER tile, which cost a bridge deck its own
    // run AND the land side of every shore crossing its link bit, because a link is only
    // set where the neighbour reads as on the network.
    //
    // So this is an AUDIT, not a tile read: it walks every road crossing on the active
    // body and returns COUNTS of how many publish their bit on each end. No substrate,
    // tier, owner or position leaves the sim — the standing no-tile-data rule holds, and
    // the numbers are what an assertion can be written against.
    //
    // The source is taken fresh and REVEALED, so the claim is structural ("every crossing
    // the world laid publishes a bit on both of its tiles") rather than a statement about
    // what the player has surveyed; a masked tile legitimately carries no route.
    //
    // The cardinal -> hex-side mapping below is a SECOND, independent call site of
    // hex_side_for_offset, as road_admits is of can_place_road: a bug in the bake's own
    // loop cannot agree with itself here.
    v.set_function("route_link_audit", [this]() {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        const ui::ground::bake_source src =
            ui::ground::prepare_source(m_world, m_ui.active_body, /*reveal_all=*/true, &m_registry);
        const std::size_t n = static_cast<std::size_t>(src.gw) * src.gh;
        const auto water_cls = static_cast<std::uint8_t>(ui::ground::bake_source::tile_class::water);
        int edges = 0, linked_both = 0, linked_one = 0, linked_none = 0;
        int shore = 0, shore_land = 0, shore_water = 0;
        int span = 0, span_both = 0;
        int deck_tiles = 0, deck_pieces = 0, deck_and_lane = 0, deck_dead_ends = 0;
        int uncrossable = 0;
        if (n > 0 && src.route_links.size() == n && src.route_count.size() == n
            && src.road.size() == n && src.lane.size() == n && src.cls.size() == n)
        {
            // The canvas's four cardinal directions, in its order: E, W, S, N — bits 0-3
            // of route_links' low nibble (ui/route_paint.cpp k_card).
            constexpr int card[4][2] = { { +1, 0 }, { -1, 0 }, { 0, +1 }, { 0, -1 } };
            // BL-1862: a road may cross all six sides. Directions 4-5 are the row's two
            // ROAD DIAGONALS (north, south), whose link bits sit at 8-9 of route_links.
            const auto dir_off = [&](int d, int row, int& dc, int& dr) {
                dc = d < 4 ? card[d][0] : road_diagonal_dc(row);
                dr = d < 4 ? card[d][1] : road_diagonal_dr(d - 4);
            };
            const auto dir_bit = [](int d) { return d < 4 ? d : 8 + (d - 4); };
            // The same edge seen from the far tile: E<->W, S<->N, north<->south diagonal.
            const auto back_bit = [](int d) { return d < 4 ? (d ^ 1) : 8 + (1 - (d - 4)); };
            const auto wrap = [&](int c) { return ((c % src.gw) + src.gw) % src.gw; };
            const auto at   = [&](int c, int r) {
                return static_cast<std::size_t>(r) * src.gw + wrap(c);
            };
            for (std::size_t i = 0; i < n; ++i)
            {
                if (src.cls[i] != water_cls || src.road[i] == 0)
                    continue;
                ++deck_tiles;
                deck_pieces += src.route_count[i];
                if (src.lane[i] != 0)
                    ++deck_and_lane;
                // A deck with ONE link is a crossing that ends in the water — a jetty, not
                // a bridge. The renderer draws what the world laid, so this counts how
                // often the world lays one (it is a world question, not a drawing one).
                int links = 0;
                for (int d = 0; d < 6; ++d)
                    links += (src.route_links[i] >> dir_bit(d)) & 1u;
                if (links == 1)
                    ++deck_dead_ends;
            }
            for (const auto& [tid, tc] : m_world.tiles)
            {
                (void)tid;
                if (tc.body != m_ui.active_body || tc.grid_x < 0 || tc.grid_y < 0
                    || tc.grid_x >= src.gw || tc.grid_y >= src.gh)
                    continue;
                // A road on a side the world's walks cannot cross would be drawn by nothing
                // and crossed by nothing (components.hpp road_side_is_crossable; since
                // BL-1862 every side is crossable, so this stays at zero by construction
                // and is kept as the guard on any future restriction).
                for (int side = 0; side < 6; ++side)
                    if (road_tier_on_side(tc, side) != 0 && !road_side_is_crossable(side, tc.grid_y))
                        ++uncrossable;
                for (int d = 0; d < 6; ++d)
                {
                    int ddc = 0, ddr = 0;
                    dir_off(d, tc.grid_y, ddc, ddr);
                    const int side = hex_side_for_offset(ddc, ddr, (tc.grid_y & 1) != 0);
                    if (side < 0 || road_tier_on_side(tc, side) == 0)
                        continue;
                    const int nr = tc.grid_y + ddr;
                    if (nr < 0 || nr >= src.gh)
                        continue; // off the top or bottom: not a crossing
                    const std::size_t i  = at(tc.grid_x, tc.grid_y);
                    const std::size_t ni = at(tc.grid_x + ddc, nr);
                    if (ni < i)
                        continue; // each edge counted once, from its lower raster index
                    ++edges;
                    const bool mine  = (src.route_links[i] & (1u << dir_bit(d))) != 0;
                    // The neighbour's own bit for the same edge (back_bit).
                    const bool their = (src.route_links[ni] & (1u << back_bit(d))) != 0;
                    if (mine && their) ++linked_both;
                    else if (mine || their) ++linked_one;
                    else ++linked_none;
                    const bool w0 = src.cls[i] == water_cls, w1 = src.cls[ni] == water_cls;
                    if (w0 && w1)
                    {
                        ++span;
                        if (mine && their) ++span_both;
                    }
                    else if (w0 || w1)
                    {
                        ++shore;
                        shore_land  += ((w0 ? their : mine) ? 1 : 0);
                        shore_water += ((w0 ? mine : their) ? 1 : 0);
                    }
                }
            }
        }
        // BL-1394 - A LINK DRAWN WHERE THE WORLD LAID NOTHING. Every count above walks
        // the WORLD's edges and asks whether the bake drew them, so it is blind in the
        // one direction Ben's report points: a run drawn ACROSS A BOUNDARY THAT CARRIES
        // NO ROAD ("I see it connect in all possible directions, not just the direction
        // it was built in"). This walks the BAKE's links instead and asks the world. It
        // is the same two quantities this call already holds, combined the other way
        // round - no new data reaches the script.
        int drawn_without_edge = 0, drawn_rail_join = 0;
        if (n > 0 && src.route_links.size() == n && src.road.size() == n
            && src.road_sides.size() == n)
        {
            constexpr int card2[4][2] = { { +1, 0 }, { -1, 0 }, { 0, +1 }, { 0, -1 } };
            const auto wrap2 = [&](int c) { return ((c % src.gw) + src.gw) % src.gw; };
            for (std::size_t i = 0; i < n; ++i)
            {
                if (src.road[i] == 0)
                    continue;
                const int r = static_cast<int>(i) / src.gw, c = static_cast<int>(i) % src.gw;
                for (int d = 0; d < 6; ++d) // BL-1862: 4-5 the road diagonals, bits 8-9
                {
                    const int bit = d < 4 ? d : 8 + (d - 4);
                    if (((src.route_links[i] >> bit) & 1u) == 0)
                        continue; // nothing drawn this way
                    const int ddc = d < 4 ? card2[d][0] : road_diagonal_dc(r);
                    const int ddr = d < 4 ? card2[d][1] : road_diagonal_dr(d - 4);
                    const int side = hex_side_for_offset(ddc, ddr, (r & 1) != 0);
                    const std::uint16_t mask = src.road_sides[i];
                    const int tier = (side >= 0)
                        ? static_cast<int>((mask >> (2 * side)) & 0x3u) : 0;
                    if (tier != 0)
                        continue; // drawn across an edge the world laid: correct
                    // The one legitimate exception: rail is a TILE field, so a link to
                    // or from a rail tile needs no edge. Counted apart rather than
                    // excused silently.
                    const int nr = r + ddr;
                    const std::size_t ni = (nr >= 0 && nr < src.gh)
                        ? static_cast<std::size_t>(nr) * src.gw + wrap2(c + ddc) : n;
                    const bool rail = src.road[i] == ui::ground::k_route_rail
                                   || (ni < n && src.road[ni] == ui::ground::k_route_rail);
                    if (rail) ++drawn_rail_join;
                    else      ++drawn_without_edge;
                }
            }
        }
        // BL-1390 - ONE WEIGHT FOR A TILE THAT CARRIES TWO TIERS. A road is an EDGE and
        // each edge has its own tier, but both renderers weight the whole TILE by
        // `max_road_tier`, so a tile with a Track one way and a Highway the other draws
        // both halves as Highway. This counts the tiles where that is visible: two or
        // more DIFFERENT non-zero tiers on the crossable sides of one tile.
        int mixed_tier_tiles = 0, mixed_tier_edges = 0;
        for (const auto& [tid2, tc2] : m_world.tiles)
        {
            (void)tid2;
            if (tc2.body != m_ui.active_body)
                continue;
            std::uint8_t lo = 4, hi = 0;
            int sides_with_road = 0;
            for (int side = 0; side < 6; ++side)
            {
                if (!road_side_is_crossable(side, tc2.grid_y))
                    continue;
                const std::uint8_t t = road_tier_on_side(tc2, side);
                if (t == 0)
                    continue;
                ++sides_with_road;
                lo = std::min(lo, t);
                hi = std::max(hi, t);
            }
            if (hi > 0 && lo < hi)
            {
                ++mixed_tier_tiles;
                mixed_tier_edges += sides_with_road;
                // ONE EXAMPLE, TO THE LOG, NEVER TO THE SCRIPT (BL-1390). A capture of the
                // taper has to be aimed at a tile that actually carries two tiers, and no
                // verify call answers "which tile is that" - nor should one, without a
                // grant. The LOG is the author's to read; the Lua table above still carries
                // counts alone, so no tile data reaches a script.
                if (mixed_tier_tiles == 1)
                    SDL_Log("verify.route_link_audit: a mixed-tier tile stands at (%d,%d), "
                            "tiers %d..%d across %d crossing(s)",
                            tc2.grid_x, tc2.grid_y, static_cast<int>(lo), static_cast<int>(hi),
                            sides_with_road);
            }
        }
        // BL-1390: and what the BAKE did about it - curve pieces actually carrying two
        // tiers, one a half. Before the fix this was 0 by construction, because a piece
        // took one tier for the whole tile.
        int two_tier_pieces = 0, road_pieces = 0;
        for (const ui::ground::route_piece& pc : src.route_pieces)
        {
            if ((pc.tier & 0x80u) != 0)
                continue; // a sea lane
            ++road_pieces;
            if (pc.tier_b != pc.tier)
                ++two_tier_pieces;
        }
        out["two_tier_pieces"] = two_tier_pieces; ///< BL-1390: baked runs that taper at the apex
        out["road_pieces"]     = road_pieces;
        out["mixed_tier_tiles"] = mixed_tier_tiles; ///< BL-1390: tiles carrying two different tiers
        out["mixed_tier_edges"] = mixed_tier_edges; ///< ...and the crossings on them
        out["drawn_without_edge"] = drawn_without_edge; ///< BL-1394: a run drawn across a roadless boundary
        out["drawn_rail_join"]    = drawn_rail_join;    ///< ...excused because one end is rail (a tile field)
        out["edges"]         = edges;        ///< every road crossing on the body, each once
        out["linked_both"]   = linked_both;  ///< ...publishing its bit on BOTH tiles
        out["linked_one"]    = linked_one;
        out["linked_none"]   = linked_none;
        out["shore"]         = shore;        ///< crossings with exactly one water end
        out["shore_land"]    = shore_land;   ///< ...whose LAND side publishes its bit
        out["shore_water"]   = shore_water;  ///< ...whose water side (the deck) does
        out["span"]          = span;         ///< crossings with water at both ends
        out["span_both"]     = span_both;
        out["deck_tiles"]    = deck_tiles;   ///< water tiles the bake gave road data
        out["deck_pieces"]   = deck_pieces;  ///< ...and the drawn geometry on them
        out["deck_and_lane"] = deck_and_lane;
        out["uncrossable"]  = uncrossable;   ///< road tiers written on an uncrossable side
        out["deck_dead_ends"] = deck_dead_ends; ///< decks with one link: a crossing into open water///< a deck over a sea lane: both marks
        return out;
    });

    // WHERE ONE SUCH CROSSING IS, so a capture can be AIMED at it. Same shape and same
    // reason as `find_deposit_tile`'s scoped grant (a check that cannot aim is not a
    // check): the road network's own geometry, which is drawn on the canvas and already
    // published per tile by `road_admits` and `road_state().highlights` — one crossing in
    // raster order, its two ends, and whether both ends are water. No substrate, tier,
    // deposit or owner, and nothing that can be walked into a map of the coast: it answers
    // only "here is a bridge", which is the thing the capture must photograph.
    v.set_function("find_water_crossing", [this]() {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        // Two aims, because the two halves of the defect look different on screen: a SPAN
        // (water at both ends — the middle of a strait, the deck proper) and a SHORE
        // crossing (one end on land — whose LAND side was the half nobody would have
        // guessed was missing). Each is the one nearest the equator, then raster order, so
        // the capture lands somewhere worth photographing rather than on the ice cap, and
        // the answer is stable for a seed.
        const tile_component* b_land[2]  = { nullptr, nullptr }; // [0] span, [1] shore
        const tile_component* b_water[2] = { nullptr, nullptr };
        int b_key[2] = { 0, 0 };
        int mid_row = 0;
        if (const auto bit = m_world.bodies.find(m_ui.active_body); bit != m_world.bodies.end())
            mid_row = bit->second.grid_height / 2;
        for (const auto& [tid, tc] : m_world.tiles)
        {
            if (tc.body != m_ui.active_body)
                continue;
            for (int side = 0; side < 6; ++side)
            {
                if (road_tier_on_side(tc, side) == 0)
                    continue;
                const entity_id other = road_edge_neighbour(m_world, tid, side);
                const auto oit = m_world.tiles.find(other);
                if (oit == m_world.tiles.end())
                    continue;
                const bool w0 = placement_rules::is_water_tile(tc.substrate);
                const bool w1 = placement_rules::is_water_tile(oit->second.substrate);
                if (!w0 && !w1)
                    continue;
                // The LAND end first when there is one: a capture centres on the shore and
                // looks across.
                const tile_component& land_end  = w0 ? oit->second : tc;
                const tile_component& water_end = w0 ? tc : oit->second;
                const int k = (w0 && w1) ? 0 : 1;
                const int key = std::abs(land_end.grid_y - mid_row) * 1000000
                              + land_end.grid_y * 1000 + land_end.grid_x;
                if (b_land[k] == nullptr || key < b_key[k])
                {
                    b_land[k]  = &land_end;
                    b_water[k] = &water_end;
                    b_key[k]   = key;
                }
            }
        }
        for (int k = 0; k < 2; ++k)
        {
            sol::table t = st.create_table();
            t["ok"] = (b_land[k] != nullptr);
            if (b_land[k] != nullptr)
            {
                t["x"]  = b_land[k]->grid_x;
                t["y"]  = b_land[k]->grid_y;
                t["wx"] = b_water[k]->grid_x;
                t["wy"] = b_water[k]->grid_y;
            }
            out[k == 0 ? "span" : "shore"] = t;
        }
        return out;
    });

    // === BL-1255 (rail construction UI): rail_construction.lua ===
    //
    // What the tile list's rail rows left in the world and on screen: the seat
    // nation's uncommitted treasury, its track tiles and stations, the last outcome
    // line, and where the Track / Railway Station Build presses landed this frame
    // (-1 when refused; so a check presses the REAL control).
    v.set_function("rail_state", [this]() {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        const entity_id nation = ui::rail_player_nation(m_world);
        int track = 0, stations = 0;
        for (const auto& [t, o] : m_world.rail_track)
            if (o == nation) { (void)t; ++track; }
        if (const auto nit = m_world.nations.find(nation); nit != m_world.nations.end())
            for (const entity_id b : nit->second.state_assets)
                if (const auto bit = m_world.buildings.find(b);
                    bit != m_world.buildings.end() && bit->second.type == building_type::railway_station)
                    ++stations;
        const auto& c = m_ui.construction_ui;
        out["nation"]    = static_cast<unsigned>(nation);
        out["treasury"]  = nation != null_entity ? state_uncommitted_treasury(m_world, nation) : 0.0f;
        out["track"]     = track;
        out["stations"]  = stations;
        out["message"]   = m_ui.construction.rail_message;
        out["track_x"]   = c.rail_track_x;   out["track_y"]   = c.rail_track_y;
        out["station_x"] = c.rail_station_x; out["station_y"] = c.rail_station_y;
        out["steel_per_tile"] = m_registry.rail().track_steel_per_tile;
        out["track_cost"]     = m_registry.rail().track_build_cost;
        return out;
    });

    // A FIXTURE: a city of the seat nation on the active body with no track yet,
    // and a two-tile path of the nation's untracked land leading off it — the
    // three grid positions only (the tile_screen idiom; nothing about the ground).
    // With @p stock, the city's market shelf is topped up to 50 steel so a short
    // run can be bought (track buys real steel, construction.cpp lay_track).
    // Returns the market's steel before/after so the check can assert the draw.
    v.set_function("rail_fixture", [this](bool stock) {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        out["ok"] = false;
        const entity_id nation = ui::rail_player_nation(m_world);
        if (nation == null_entity)
            return out;
        const auto own_free = [&](entity_id t) {
            const auto tit = m_world.tiles.find(t);
            const auto tn  = m_world.tile_to_nation.find(t);
            return tit != m_world.tiles.end() && !is_water(tit->second.substrate)
                && m_world.rail_track.count(t) == 0 && tn != m_world.tile_to_nation.end()
                && tn->second == nation;
        };
        const auto nbrs = [&](entity_id t) {
            std::vector<entity_id> r;
            const tile_component& tc = m_world.tiles.at(t);
            const body_component& b  = m_world.bodies.at(tc.body);
            const std::vector<entity_id>& grid = body_tile_grid(m_world, tc.body);
            const int x = tc.grid_x, y = tc.grid_y, gw = b.grid_width, gh = b.grid_height;
            const int c[4] = {y > 0 ? (y - 1) * gw + x : -1, y * gw + (x + 1) % gw,
                              y + 1 < gh ? (y + 1) * gw + x : -1, y * gw + (x + gw - 1) % gw};
            for (const int i : c)
                if (i >= 0 && static_cast<std::size_t>(i) < grid.size())
                    r.push_back(grid[static_cast<std::size_t>(i)]);
            return r;
        };
        for (const auto& [centre, ctile] : m_world.population_centre_tile)
        {
            (void)centre;
            const auto cit = m_world.tiles.find(ctile);
            if (cit == m_world.tiles.end() || cit->second.body != m_ui.active_body || !own_free(ctile))
                continue;
            for (const entity_id n1 : nbrs(ctile))
            {
                if (!own_free(n1))
                    continue;
                for (const entity_id n2 : nbrs(n1))
                {
                    if (n2 == ctile || !own_free(n2))
                        continue;
                    const tile_component& a = cit->second;
                    const tile_component& b = m_world.tiles.at(n1);
                    const tile_component& d = m_world.tiles.at(n2);
                    out["ok"] = true;
                    out["cx"] = a.grid_x; out["cy"] = a.grid_y;
                    out["x1"] = b.grid_x; out["y1"] = b.grid_y;
                    out["x2"] = d.grid_x; out["y2"] = d.grid_y;
                    const std::size_t si = static_cast<std::size_t>(resource_type::steel);
                    float before = 0.0f, after = 0.0f;
                    if (const auto mit = m_world.markets.find(market_for_tile(m_world, ctile));
                        mit != m_world.markets.end())
                    {
                        before = mit->second.inventory[si];
                        if (stock && before < 50.0f)
                            mit->second.inventory[si] = 50.0f;
                        after = mit->second.inventory[si];
                    }
                    out["steel_before"] = before;
                    out["steel"]        = after;
                    return out;
                }
            }
        }
        return out;
    });

    // The steel on the shelf of the market serving grid tile (@p x, @p y) on the
    // active body — read back after a run to assert the purchase drew it.
    v.set_function("rail_market_steel", [this](int x, int y) -> double {
        const auto bit = m_world.bodies.find(m_ui.active_body);
        if (bit == m_world.bodies.end()) return -1.0;
        const std::vector<entity_id>& grid = body_tile_grid(m_world, m_ui.active_body);
        const int i = y * bit->second.grid_width + x;
        if (x < 0 || y < 0 || static_cast<std::size_t>(i) >= grid.size()) return -1.0;
        const auto mit = m_world.markets.find(market_for_tile(m_world, grid[static_cast<std::size_t>(i)]));
        return mit == m_world.markets.end() ? -1.0
             : static_cast<double>(mit->second.inventory[static_cast<std::size_t>(resource_type::steel)]);
    });

    // === Sprint 50: the air gate and the sea-route lane (air_gate.lua, sea_lane.lua) ===
    //
    // Readers of what a SURFACE listed or drew, plus two fixtures. Verify-only: bound
    // behind --verify like everything here; nothing below runs in a played session.

    // The Build door's processing rows as the door LISTED them on its last drawn
    // frame (`construction_controls::door_recipes`, published by
    // draw_construction_ledger_body after its era / tech / air filters). The door
    // folds rows by building group, so a capture cannot show which recipe is behind
    // a folded row; the check asserts on the ids instead. `drawn` is false when the
    // door did not draw (no tile selection, ledger shut).
    v.set_function("build_door", [this]() {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        sol::table  names = st.create_table();
        const auto& c = m_ui.construction_ui;
        int n = 0;
        for (const std::uint16_t id : c.door_recipes)
        {
            const recipe* rc = m_registry.get_recipe(id);
            names[++n] = rc ? rc->name : std::string("?");
        }
        out["drawn"]   = (c.door_tile != null_entity);
        out["tile"]    = static_cast<unsigned>(c.door_tile);
        out["recipes"] = names;
        out["count"]   = n;
        // BL-1365: the one-line GRID row's own report. A row carries its figures
        // as glyphs and abbreviations and its sentences in the shared hover card,
        // so a capture cannot prove the words survived the move — the surface
        // publishes the row metric it drew at and each row's card text, and the
        // check hovers the REAL row at (x, y).
        out["row_h"]  = c.row_h;
        out["line_h"] = c.line_h;
        sol::table rows = st.create_table();
        int        rn   = 0;
        for (const construction_controls::grid_row& r : c.door_rows)
        {
            sol::table row = st.create_table();
            row["name"]  = r.name;
            row["hover"] = r.hover;
            row["x"]     = r.x;
            row["y"]     = r.y;
            row["h"]     = r.h;
            // BL-1371: how the NAME column resolved - two lines means it wrapped,
            // and `name_elided` is the failure the two-line row exists to remove.
            row["name_lines"]  = r.name_lines;
            row["name_elided"] = r.name_elided;
            row["fold"]        = r.fold;
            sol::table cols = st.create_table();
            int        cn   = 0;
            for (const ui_grid_col& gc : r.cols)
            {
                sol::table col = st.create_table();
                col["key"]  = gc.key;
                col["text"] = gc.text;
                col["x"]    = gc.x;
                col["y"]    = gc.y;
                cols[++cn]  = col;
            }
            row["cols"]   = cols;
            row["n_cols"] = cn;
            rows[++rn]   = row;
        }
        out["rows"]  = rows;
        out["n_rows"] = rn;
        // BL-1366: the two RAIL rows, in the SAME grid, at the same metric, with
        // the same per-column cards. Published separately only because
        // rail_tool.cpp draws them outside the candidate loop.
        sol::table rail = st.create_table();
        int        raln = 0;
        for (const construction_controls::grid_row& r : c.rail_rows)
        {
            sol::table row = st.create_table();
            row["name"]  = r.name;
            row["hover"] = r.hover;
            row["x"]     = r.x;
            row["y"]     = r.y;
            row["h"]     = r.h;
            // BL-1371: how the NAME column resolved - two lines means it wrapped,
            // and `name_elided` is the failure the two-line row exists to remove.
            row["name_lines"]  = r.name_lines;
            row["name_elided"] = r.name_elided;
            row["fold"]        = r.fold;
            sol::table cols = st.create_table();
            int        cn   = 0;
            for (const ui_grid_col& gc : r.cols)
            {
                sol::table col = st.create_table();
                col["key"]  = gc.key;
                col["text"] = gc.text;
                col["x"]    = gc.x;
                col["y"]    = gc.y;
                cols[++cn]  = col;
            }
            row["cols"]   = cols;
            row["n_cols"] = cn;
            rail[++raln] = row;
        }
        out["rail_rows"]   = rail;
        out["n_rail_rows"] = raln;
        return out;
    });

    // BL-1365: the Construction ledger's QUEUE as one-line grid rows — the name,
    // the hover card's words (which carry the stall's named good in the authored
    // sentence) and a point inside the row, so a check can hover it. Empty when
    // the queue's CollapsingHeader is shut, which is its default.
    v.set_function("construction_queue", [this]() {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        const auto& c   = m_ui.construction_ui;
        sol::table  rows = st.create_table();
        int         n    = 0;
        for (const construction_controls::grid_row& r : c.queue_rows)
        {
            sol::table row = st.create_table();
            row["name"]  = r.name;
            row["hover"] = r.hover;
            row["x"]     = r.x;
            row["y"]     = r.y;
            row["h"]     = r.h;
            // BL-1371: how the NAME column resolved - two lines means it wrapped,
            // and `name_elided` is the failure the two-line row exists to remove.
            row["name_lines"]  = r.name_lines;
            row["name_elided"] = r.name_elided;
            sol::table cols = st.create_table();
            int        cn   = 0;
            for (const ui_grid_col& gc : r.cols)
            {
                sol::table col = st.create_table();
                col["key"]  = gc.key;
                col["text"] = gc.text;
                col["x"]    = gc.x;
                col["y"]    = gc.y;
                cols[++cn]  = col;
            }
            row["cols"]   = cols;
            row["n_cols"] = cn;
            rows[++n]    = row;
        }
        out["rows"]   = rows;
        out["n_rows"] = n;
        out["row_h"]  = c.row_h;
        out["line_h"] = c.line_h;
        return out;
    });

    // The method grid's OFFER for building `id` — `ui::method_grid_candidates`, the
    // one list draw_production_method_section draws its rows from — plus the status
    // line the grid draws under them (`ui::method_grid_status`, "" for none) and the
    // building's active recipe. Read-only.
    v.set_function("method_grid", [this](unsigned id_u) {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        sol::table  names = st.create_table();
        const entity_id id = static_cast<entity_id>(id_u);
        const auto bit = m_world.buildings.find(id);
        out["found"] = (bit != m_world.buildings.end());
        int n = 0;
        if (bit != m_world.buildings.end())
        {
            for (const int i : ui::method_grid_candidates(m_world, m_registry, bit->second))
                names[++n] = m_registry.play_recipe_at(bit->second.type, i).name;
            const recipe* cur = m_registry.get_recipe(bit->second.recipe);
            out["active"] = cur ? cur->name : std::string();
        }
        out["recipes"] = names;
        out["count"]   = n;
        out["status"]  = std::string(ui::method_grid_status(id));
        // Whether the grid DREW that line on its last frame — a recorded refusal the
        // grid never shows is not a refusal the player can read.
        out["status_drawn"] = (id != null_entity && ui::method_grid_status_drawn_for() == id);
        return out;
    });

    // Press the method grid's Switch for building `id` onto recipe `name` — the
    // grid button's own body (`ui::method_grid_press`: try_switch_recipe for the
    // player, the refusal recorded for the status line). Aimed at any recipe,
    // including one the grid does not offer, so a check can prove the seam refuses
    // what the grid hides. Returns the recipe_switch_result as a string; an
    // unknown recipe name refuses as "invalid" without pressing.
    v.set_function("method_grid_press", [this](unsigned id_u, const std::string& name) -> std::string {
        const std::uint16_t rid = m_registry.recipe_id(name);
        if (rid == no_recipe)
            return "invalid";
        switch (ui::method_grid_press(m_world, m_registry, static_cast<entity_id>(id_u), rid))
        {
            case recipe_switch_result::applied:            return "applied";
            case recipe_switch_result::on_cooldown:        return "on_cooldown";
            case recipe_switch_result::insufficient_funds: return "insufficient_funds";
            case recipe_switch_result::invalid:            return "invalid";
            case recipe_switch_result::cross_group:        return "cross_group";
            case recipe_switch_result::tech_locked:        return "tech_locked";
            case recipe_switch_result::wrong_air:          return "wrong_air";
            case recipe_switch_result::one_way:            return "one_way";
        }
        return "invalid";
    });

    // Every body that has a tile grid, with its atmosphere class and whether it is
    // airless (`atmosphere_is_airless`, the codebase's one definition). Body-level
    // data only — no tile is read. Sorted by entity id.
    v.set_function("body_airs", [this]() {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        std::vector<entity_id> ids;
        for (const auto& [bid, bc] : m_world.bodies)
            if (bc.grid_width > 0 && bc.grid_height > 0)
                ids.push_back(bid);
        std::sort(ids.begin(), ids.end());
        int n = 0;
        for (const entity_id bid : ids)
        {
            const body_component& bc = m_world.bodies.at(bid);
            sol::table row = st.create_table();
            row["body"] = static_cast<unsigned>(bid);
            row["name"] = bc.name;
            row["atmosphere"] =
                bc.atmosphere == atmosphere_class::none     ? "none" :
                bc.atmosphere == atmosphere_class::thin     ? "thin" :
                bc.atmosphere == atmosphere_class::moderate ? "moderate" : "thick";
            row["airless"] = atmosphere_is_airless(bc.atmosphere);
            row["surveyed"] = (seat_survey_of(m_world, viewing_seat(m_world), bid).phase == survey_phase::surveyed); // BL-1882
            row["home"]     = (bid == m_world.home_body); // the player's home planet (generated name)
            out[++n] = row;
        }
        return out;
    });

    // FIXTURE: a FINISHED player-owned processing facility running recipe `name` on
    // the first tile of the active body that the real construct_building accepts —
    // so the air gate, placement rules and tech gate all apply at the seed exactly
    // as at the Build button; only the construction wait is skipped
    // (ticks_remaining := 0). Funds are topped up for the build and restored after,
    // so the fixture does not move the player's balance. Returns
    // {result, id, tile, x, y}; `result` is the construction_result name of the
    // last attempt ("placed" on success).
    //
    // `direct` (optional): where the build door refuses every tile on PLACEMENT
    // alone (invalid_tile / out_of_range — the player has no reach on the body),
    // insert the works on the first land tile instead, still refusing a recipe the
    // body's air cannot run. Result "inserted". For a check whose subject is the
    // air gate on a body the player has not reached; never used to dodge the gate.
    v.set_function("seed_processing", [this](const std::string& name,
                                             sol::optional<bool> direct) {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        out["result"] = std::string("no_tile");
        const std::uint16_t rid = m_registry.recipe_id(name);
        if (rid == no_recipe)
        {
            out["result"] = std::string("unknown_recipe");
            return out;
        }
        const auto cit = m_world.nations.find(viewing_seat(m_world)); // BL-1407
        if (cit == m_world.nations.end())
        {
            out["result"] = std::string("no_corp");
            return out;
        }
        std::unordered_set<entity_id> occupied;
        for (const auto& [bid, bc] : m_world.buildings)
            occupied.insert(bc.tile);
        std::vector<entity_id> tiles;
        for (const auto& [tid, tc] : m_world.tiles)
            if (tc.body == m_ui.active_body && !occupied.count(tid))
                tiles.push_back(tid);
        std::sort(tiles.begin(), tiles.end()); // deterministic scan order
        const float saved_balance = cit->second.treasury;
        std::string last = "no_tile";
        for (const entity_id tid : tiles)
        {
            cit->second.treasury = 1.0e9f;
            entity_id built = null_entity;
            const construction_result r =
                construct_building(m_world, m_registry, viewing_seat(m_world), tid,
                                   building_type::processing_facility,
                                   resource_type::iron_ore, built, rid);
            last = r == construction_result::placed                 ? "placed" :
                   r == construction_result::invalid_tile           ? "invalid_tile" :
                   r == construction_result::out_of_range           ? "out_of_range" :
                   r == construction_result::insufficient_funds     ? "insufficient_funds" :
                   r == construction_result::slot_occupied          ? "slot_occupied" :
                   r == construction_result::insufficient_materials ? "insufficient_materials" :
                   r == construction_result::tech_locked            ? "tech_locked" :
                   r == construction_result::era_locked             ? "era_locked" :
                   r == construction_result::wrong_air              ? "wrong_air" :
                   r == construction_result::needs_road             ? "needs_road" :
                   r == construction_result::foreign_ground         ? "foreign_ground" :
                r == construction_result::site_busy              ? "site_busy" : "failed";
            // A refusal that is not about THIS tile ends the scan: every tile would
            // refuse it the same way, and that refusal is the answer.
            if (r == construction_result::tech_locked || r == construction_result::era_locked
                || r == construction_result::wrong_air)
                break;
            if (r != construction_result::placed)
                continue;
            building_component& b = m_world.buildings.at(built);
            b.ticks_remaining = 0;
            const auto& tc = m_world.tiles.at(tid);
            out["id"]   = static_cast<unsigned>(built);
            out["tile"] = static_cast<unsigned>(tid);
            out["x"]    = tc.grid_x;
            out["y"]    = tc.grid_y;
            const recipe* rc = m_registry.get_recipe(b.recipe);
            out["recipe"] = rc ? rc->name : std::string();
            break;
        }
        cit->second.treasury = saved_balance;
        if (direct.value_or(false) && (last == "invalid_tile" || last == "out_of_range"))
        {
            const recipe* rc = m_registry.get_recipe(rid);
            for (const entity_id tid : tiles)
            {
                const tile_component& tc = m_world.tiles.at(tid);
                if (placement_rules::is_water_tile(tc.substrate))
                    continue;
                if (rc == nullptr || !recipe_runs_at_tile(m_world, *rc, tid))
                {
                    last = "wrong_air";
                    break;
                }
                // ONE METHOD PER STACK (BL-1641): never stage a mixed stack - a tile
                // standing this product on another method is passed over.
                if (const std::uint16_t sm = product_stack_method(m_world, m_registry, tid, rc->group);
                    sm != no_recipe && sm != rid)
                {
                    last = "mixed_stack";
                    continue;
                }
                const entity_id bid = m_world.create_entity();
                building_component b{};
                b.tile                = tid;
                b.type                = building_type::processing_facility;
                b.recipe              = rid;
                b.active_recipe_index = static_cast<int>(rid);
                b.ticks_remaining     = 0;
                m_world.buildings[bid] = b;
                cit->second.state_assets.push_back(bid);
                out["id"]     = static_cast<unsigned>(bid);
                out["tile"]   = static_cast<unsigned>(tid);
                out["x"]      = tc.grid_x;
                out["y"]      = tc.grid_y;
                out["recipe"] = rc->name;
                last = "inserted";
                break;
            }
        }
        out["result"] = last;
        SDL_Log("verify.seed_processing(%s): %s", name.c_str(), last.c_str());
        return out;
    });

    // FIXTURE: a pair of markets on the ACTIVE body whose cheapest haul for the
    // player runs land -> port -> sea -> port -> land (SUPPLY.md § Logistical
    // cost). Ordered market pairs are tried in id order; a pair is taken when
    // `price_market_leg` — every shipment's own pricing — answers a three-leg route.
    // Where the body's existing Ports give no such pair, a finished Port is laid on
    // the last land tile before, and the first after, the water the pair's direct
    // path crosses (the sea_port_gate.cpp idiom), and the pair is re-priced; Ports
    // that did not produce a sea route are removed again. Puts `qty` of `res` on
    // the source market's SHELF (BL-1265) so the script can ship it by the real
    // `set_trade` verb (BL-1266). Returns {ok, src, dst, port_a, port_b,
    // seeded_ports}; market ids and Port TILE ids, no tile data.
    v.set_function("sea_route_fixture", [this](const std::string& res, double qty_d,
                                               sol::optional<int> min_span_opt) {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        out["ok"] = false;
        bool res_ok = false;
        const resource_type r = resource_names::resource_from_name(res, res_ok);
        if (!res_ok || !std::isfinite(qty_d) || !(qty_d > 0.0) || qty_d > 1.0e6)
            return out;
        const float     qty  = static_cast<float>(qty_d);
        const std::size_t ri = static_cast<std::size_t>(r);
        // The shortest land leg (in tile hops) a route must carry on BOTH ends to be
        // taken, so the head can be seen on land as well as at sea. 0 = any.
        const int min_span = std::max(0, min_span_opt.value_or(0));
        const entity_id body = m_ui.active_body;
        const entity_id corp = viewing_seat(m_world);
        if (m_world.nations.find(corp) == m_world.nations.end()) // BL-1407
            return out;

        std::vector<entity_id> mkts;
        for (const auto& [mid, mc] : m_world.markets)
            if (mc.body == body && mc.centre_tile != null_entity)
                mkts.push_back(mid);
        std::sort(mkts.begin(), mkts.end());

        const auto price = [&](entity_id a, entity_id b) -> convoy_leg {
            const logistics_nodes nodes = collect_logistics_nodes(m_world);
            return price_market_leg(m_world, m_registry, nodes, a, b, qty);
        };
        const auto take = [&](entity_id a, entity_id b, const convoy_leg& leg, int seeded) {
            m_world.markets.at(a).inventory[ri] += qty;
            out["ok"]           = true;
            out["src"]          = static_cast<unsigned>(a);
            out["dst"]          = static_cast<unsigned>(b);
            out["port_a"]       = static_cast<unsigned>(leg.port_a);
            out["port_b"]       = static_cast<unsigned>(leg.port_b);
            out["seeded_ports"] = seeded;
            out["body"]         = static_cast<unsigned>(body); // BL-1269: the script stocks its markets
            // Grid positions of the two Ports, so the script can frame the sea leg.
            const auto& ta = m_world.tiles.at(leg.port_a);
            const auto& tb = m_world.tiles.at(leg.port_b);
            out["port_a_x"] = ta.grid_x;
            out["port_a_y"] = ta.grid_y;
            out["port_b_x"] = tb.grid_x;
            out["port_b_y"] = tb.grid_y;
            SDL_Log("verify.sea_route_fixture: markets %u -> %u by sea, ports %u / %u (%d seeded)",
                    static_cast<unsigned>(a), static_cast<unsigned>(b),
                    static_cast<unsigned>(leg.port_a), static_cast<unsigned>(leg.port_b), seeded);
        };

        // The lane a sea leg would be drawn on, and the shorter of its two land
        // legs in tiles: a pair whose land legs are a tile long cannot show the
        // head on land, so the fixture prefers the pair whose shorter land leg is
        // longest (ties to the lower ids).
        const auto land_span = [&](entity_id a, entity_id b, const convoy_leg& leg) -> int {
            convoy_component probe{};
            probe.source_market = a;
            probe.dest_market   = b;
            probe.origin_tile   = leg.origin_tile;
            probe.port_a        = leg.port_a;
            probe.port_b        = leg.port_b;
            probe.mode          = convoy_mode::sea;
            const convoy_route lane = convoy_route_tiles(m_world, probe);
            const int n = static_cast<int>(lane.tiles.size());
            int ia = -1, ib = -1;
            for (int i = 0; i < n; ++i)
            {
                if (ia < 0 && lane.tiles[static_cast<std::size_t>(i)] == leg.port_a) ia = i;
                if (lane.tiles[static_cast<std::size_t>(i)] == leg.port_b) ib = i;
            }
            if (ia < 0 || ib <= ia) return -1;
            return std::min(ia, n - 1 - ib);
        };

        // Pass 1: the body's Ports as they stand.
        {
            entity_id  best_a = null_entity, best_b = null_entity;
            convoy_leg best_leg;
            int        best_span = -1;
            for (const entity_id a : mkts)
                for (const entity_id b : mkts)
                {
                    if (a == b) continue;
                    const convoy_leg leg = price(a, b);
                    if (!(leg.viable && leg.port_a != null_entity && leg.port_b != null_entity))
                        continue;
                    const int span = land_span(a, b, leg);
                    if (span > best_span)
                    {
                        best_span = span;
                        best_a = a; best_b = b; best_leg = leg;
                    }
                }
            if (best_a != null_entity && best_span >= min_span)
            {
                SDL_Log("verify.sea_route_fixture: shorter land leg %d tiles", best_span);
                out["land_span"] = best_span;
                take(best_a, best_b, best_leg, 0);
                return out;
            }
        }

        // Pass 2: seed a Port at each shore of the water the direct path crosses,
        // on pairs whose path from the dispatch's own origin tile runs at least
        // `min_span` land hops before the first water and after the last.
        std::unordered_set<entity_id> occupied;
        for (const auto& [bid, bc] : m_world.buildings)
            occupied.insert(bc.tile);
        for (const entity_id a : mkts)
            for (const entity_id b : mkts)
            {
                if (a == b) continue;
                const entity_id ca = m_world.markets.at(a).centre_tile; // BL-1266: shipments leave the centre
                const entity_id cb = m_world.markets.at(b).centre_tile;
                if (ca == null_entity || ca == cb) continue;
                std::vector<entity_id> path;
                {
                    const logistics_path& lp = intra_body_path(m_world, body, ca, cb);
                    if (!lp.reachable || !lp.crosses_ocean || lp.tiles.size() < 3)
                        continue;
                    path = lp.tiles;
                }
                if (path.front() != ca)
                    std::reverse(path.begin(), path.end()); // cache order is lo -> hi
                std::size_t first = path.size(), last = 0;
                for (std::size_t i = 0; i < path.size(); ++i)
                    if (placement_rules::is_water_tile(m_world.tiles.at(path[i]).substrate))
                    {
                        first = std::min(first, i);
                        last  = i;
                    }
                if (first == path.size() || first == 0 || last + 1 >= path.size())
                    continue;
                if (static_cast<int>(first) - 1 < min_span
                    || static_cast<int>(path.size()) - 2 - static_cast<int>(last) < min_span)
                    continue;
                const entity_id pa = path[first - 1];
                const entity_id pb = path[last + 1];
                if (pa == pb || occupied.count(pa) || occupied.count(pb))
                    continue;
                std::vector<entity_id> placed;
                for (const entity_id pt : {pa, pb})
                {
                    const entity_id p = m_world.create_entity();
                    building_component pc{};
                    pc.tile = pt;
                    pc.type = building_type::port; // built + active: ticks_remaining 0
                    m_world.buildings[p] = pc;
                    m_world.nations.at(corp).state_assets.push_back(p);
                    placed.push_back(p);
                }
                invalidate_logistics_caches(m_world);
                const convoy_leg leg = price(a, b);
                if (leg.viable && leg.port_a != null_entity && leg.port_b != null_entity)
                {
                    const int span = land_span(a, b, leg);
                    if (span >= min_span)
                    {
                        SDL_Log("verify.sea_route_fixture: shorter land leg %d tiles", span);
                        out["land_span"] = span;
                        take(a, b, leg, 2);
                        return out;
                    }
                }
                auto& assets = m_world.nations.at(corp).state_assets;
                for (const entity_id p : placed)
                {
                    m_world.buildings.erase(p);
                    assets.erase(std::remove(assets.begin(), assets.end(), p), assets.end());
                }
                invalidate_logistics_caches(m_world);
            }
        SDL_Log("verify.sea_route_fixture: no market pair on the active body routes by sea");
        return out;
    });

    // The player's convoys, newest last, as {id, src, dst, progress, mode, port_a,
    // port_b, arrived}. Lets a script find the convoy it just dispatched.
    v.set_function("convoys", [this]() {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        int n = 0;
        for (const convoy_component& cv : m_world.convoys)
        {
            if (cv.corp != viewing_seat(m_world)) continue;
            sol::table row = st.create_table();
            row["id"]       = cv.id;
            row["src"]      = static_cast<unsigned>(cv.source_market);
            row["dst"]      = static_cast<unsigned>(cv.dest_market);
            row["progress"] = cv.progress;
            row["mode"]     = cv.mode == convoy_mode::sea   ? "sea"
                            : cv.mode == convoy_mode::space ? "space" : "land";
            row["port_a"]   = static_cast<unsigned>(cv.port_a);
            row["port_b"]   = static_cast<unsigned>(cv.port_b);
            row["arrived"]  = cv.arrived;
            out[++n] = row;
        }
        return out;
    });

    // BL-1830 (rover journey progress): the space journey rows the Convoys ledger
    // drew this frame, in its order, as {what, from, to, share, days_left, overlay}.
    // What the row draws and nothing else: no id, no position. Empty when the
    // ledger is closed. Verify-only, behind --verify.
    v.set_function("convoy_journeys", [this]() {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        int n = 0;
        for (const auto& d : m_ui.convoy_journeys)
        {
            sol::table row = st.create_table();
            row["what"]      = d.what;
            row["from"]      = d.from;
            row["to"]        = d.to;
            row["share"]     = d.share;
            row["days_left"] = d.days_left;
            row["overlay"]   = d.overlay;
            row["cargo"]     = d.cargo; // BL-1925: a rocket's, "" on a rover's row
            row["wait"]      = d.wait;
            row["lands"]     = d.lands;
            out[++n] = row;
        }
        return out;
    });

    // Convoy `id`'s lane AS THE CANVAS DREW IT: the convoy beam the Planetary
    // canvas's vision pass built this frame (`ui_state::convoy_beams`, from
    // convoy_route_tiles) whose path equals the convoy's route, and the head the
    // canvas draws on it (convoy_lane_index over the beam's clock at the beam's
    // progress — the draw's own rule, at a paused frame's zero step fraction).
    //
    // Returns positions and AGGREGATES only, never a tile's data: the lane's
    // length, where the two Ports sit on it, how many of its tiles are water in
    // each leg, the clock (`at`, fractions of journey time), the head index and
    // which leg it is on, and whether the lane differs from the direct
    // centre-to-centre path (`direct_same`).
    v.set_function("convoy_lane", [this](unsigned id_u) {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        out["found"] = false;
        const convoy_component* cv = nullptr;
        for (const convoy_component& c : m_world.convoys)
            if (c.id == static_cast<std::uint32_t>(id_u)) { cv = &c; break; }
        if (cv == nullptr)
            return out;
        out["found"] = true;
        const convoy_route route = convoy_route_tiles(m_world, *cv);
        out["route_n"] = static_cast<int>(route.tiles.size());

        // The beam the canvas drew for this convoy.
        const ui_state::convoy_beam* beam = nullptr;
        for (const auto& cb : m_ui.convoy_beams)
            if (cb.path == route.tiles) { beam = &cb; break; }
        out["drawn"] = (beam != nullptr);
        if (beam == nullptr || beam->path.empty())
            return out;

        const std::vector<entity_id>& path = beam->path;
        const int n = static_cast<int>(path.size());
        int ia = -1, ib = -1;
        for (int i = 0; i < n; ++i)
        {
            if (ia < 0 && path[static_cast<std::size_t>(i)] == cv->port_a) ia = i;
            if (path[static_cast<std::size_t>(i)] == cv->port_b) ib = i;
        }
        int water_land = 0, water_sea = 0;
        for (int i = 0; i < n; ++i)
        {
            const bool wet = placement_rules::is_water_tile(
                m_world.tiles.at(path[static_cast<std::size_t>(i)]).substrate);
            if (!wet) continue;
            if (ia >= 0 && ib > ia && i > ia && i < ib) ++water_sea;
            else ++water_land;
        }
        const int head = std::clamp(convoy_lane_index(beam->at, beam->progress), 0, n - 1);
        sol::table at = st.create_table();
        for (int i = 0; i < n; ++i)
            at[i + 1] = beam->at[static_cast<std::size_t>(i)];

        // The direct centre-to-centre path the lane must NOT be.
        bool direct_same = false;
        int  direct_n    = 0;
        const auto sm = m_world.markets.find(cv->source_market);
        const auto dm = m_world.markets.find(cv->dest_market);
        if (sm != m_world.markets.end() && dm != m_world.markets.end())
        {
            std::vector<entity_id> d =
                intra_body_path(m_world, route.body, sm->second.centre_tile, dm->second.centre_tile).tiles;
            if (!d.empty() && d.front() != sm->second.centre_tile)
                std::reverse(d.begin(), d.end());
            direct_n    = static_cast<int>(d.size());
            direct_same = (d == path);
        }

        out["n"]           = n;
        out["port_a_idx"]  = ia + 1; // 1-based for Lua; 0 = not on the lane
        out["port_b_idx"]  = ib + 1;
        out["water_sea"]   = water_sea;
        out["water_land"]  = water_land;
        out["head"]        = head + 1;
        {
            // Where the head stands, so a capture can be framed on it.
            const auto& th = m_world.tiles.at(path[static_cast<std::size_t>(head)]);
            out["head_x"] = th.grid_x;
            out["head_y"] = th.grid_y;
        }
        out["head_leg"]    = (ia < 0 || ib < 0) ? "land"
                           : head < ia           ? "land_out"
                           : head < ib           ? "sea"
                                                 : "land_in";
        out["progress"]    = beam->progress;
        out["at"]          = at;
        out["direct_n"]    = direct_n;
        out["direct_same"] = direct_same;
        return out;
    });

    // Park convoy `id` at `progress` (the fraction of its travel time elapsed) —
    // the one field `advance_convoys` moves — so the head can be framed on each leg
    // and sampled across the whole lane: the dispatch's own travel time can be two
    // econ ticks, too coarse to step through. Drops the derived logistics caches so
    // the canvas's vision pass rebuilds its beams on the next frame (its cache key
    // does not see a progress write); caches are derived, so no game outcome moves.
    // Returns false for an unknown convoy or a progress outside [0, 1).
    v.set_function("set_convoy_progress", [this](unsigned id_u, double p) -> bool {
        if (!std::isfinite(p) || p < 0.0 || p >= 1.0)
            return false;
        for (convoy_component& c : m_world.convoys)
            if (c.id == static_cast<std::uint32_t>(id_u))
            {
                c.progress = static_cast<float>(p);
                invalidate_logistics_caches(m_world);
                return true;
            }
        return false;
    });

    // BL-1312 (tile card split): the tile element AS DRAWN last frame — the
    // tile card's building buttons ({label, detail, good, open, count, first, x,
    // y}), the expanded building card (expanded, player, status, charts, the back
    // control's position), the province card (capacity standing / ceiling and the
    // bar's position, the resource table's row order) and the four column widths.
    // `drawn` is false when the tile element did not draw.
    //
    // It exists to make two properties assertable rather than eyeballed. First,
    // that a RIVAL button and card WITHHOLD (DISCOVERY.md § The operational fog):
    // no recipe group name, no good, profit "private", no running state and no
    // charts — absences a capture cannot prove. Second, that the button and back
    // presses are reachable: the positions are published by the draw itself, so
    // a script presses the real control rather than a coordinate guessed from a
    // capture.
    v.set_function("tile_card", [this]() {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();
        const ui_state::tile_card_readout& c = m_ui.tile_card;
        out["drawn"]             = c.drawn;
        out["tile"]              = static_cast<unsigned>(c.tile);
        out["expanded"]          = static_cast<unsigned>(c.expanded);
        out["is_expanded"]       = (c.expanded != null_entity);
        out["player"]            = c.expanded_player;
        out["charts"]            = c.charts;
        out["workforce"]         = c.workforce; // BL-1322: the read-only row ("75%"), "" when not drawn
        out["count"]             = c.count;
        out["title"]             = c.title;
        out["method"]            = c.method;
        out["row_h"]             = c.row_h;  // BL-1365: the stack list's grid metric
        out["line_h"]            = c.line_h;
        out["net"]               = c.net;
        out["topup"]             = c.topup; // BL-1925: a Rocket Works' top-up row, "" when none drew
        out["expenses"]          = c.expenses;
        out["population"]        = c.population;
        out["population_x"]      = c.population_x;
        out["population_y"]      = c.population_y;
        out["province_scroll_max"] = c.province_scroll_max;
        out["status"]            = c.status;
        out["recipe_drawn"]      = c.recipe_drawn;
        out["recipe_reported"]   = c.recipe_reported;
        out["recipe_heading"]    = c.recipe_heading;
        out["card_scroll_max"]   = c.card_scroll_max;
        {
            sol::table rr = st.create_table();
            int rrn = 0;
            for (const ui_state::tile_card_recipe_row& r : c.recipe_rows)
            {
                sol::table e = st.create_table();
                e["good"]   = r.good;
                e["id"]     = r.id;
                e["input"]  = r.input;
                e["figure"] = r.figure;
                e["shelf"]  = r.shelf;
                e["mark"]   = r.mark;
                sol::table cols = st.create_table();
                int cn = 0;
                for (const ui_grid_col& gc : r.cols)
                {
                    sol::table col = st.create_table();
                    col["key"]  = gc.key;
                    col["text"] = gc.text;
                    col["x"]    = gc.x;
                    col["y"]    = gc.y;
                    cols[++cn]  = col;
                }
                e["cols"] = cols;
                rr[++rrn] = e;
            }
            out["recipe_rows"]   = rr;
            out["recipe_hover_cards"] = c.recipe_hover_cards;
            out["recipe_hover_who"]   = c.recipe_hover_who;
            out["recipe_hover_text"]  = c.recipe_hover_text;
            out["n_recipe_rows"] = rrn;
        }
        out["back_x"]            = c.back_x;
        out["back_y"]            = c.back_y;
        out["province_standing"] = c.province_standing;
        out["province_ceiling"]  = c.province_ceiling;
        out["capacity_x"]        = c.capacity_x;
        out["capacity_y"]        = c.capacity_y;
        out["preview_w"]         = c.preview_w;
        out["province_w"]        = c.province_w;
        out["tile_w"]            = c.tile_w;
        out["actions_w"]         = c.actions_w;
        out["height"]            = c.height;
        // BL-1843: the figure row's two Logistics cells as drawn - the road's depot cut
        // (-1 off the road), the tile's haul bill and its idle counts, the route line.
        out["lp_drawn"]          = c.lp_drawn;
        out["lp_cut"]            = c.lp_cut;
        out["lp_bill"]           = c.lp_bill;
        out["lp_charged"]        = c.lp_charged;
        out["lp_billed"]         = c.lp_billed;
        out["lp_unpaid"]         = c.lp_unpaid;
        out["lp_no_route"]       = c.lp_no_route;
        out["lp_rivals_hidden"]  = c.lp_rivals_hidden;
        out["lp_route"]          = c.lp_route;
        out["haul"]              = c.haul;              // the expanded building card's haul lines
        // BL-1727 (labour pool legible): the province card's labour bars as drawn.
        {
            out["labour_drawn"]    = c.labour_drawn;
            out["labour_private"]  = c.labour_private;
            out["labour_headline"] = c.labour_headline;
            out["labour_short"]    = c.labour_short;
            out["labour_hover"]    = c.labour_hover;
            const auto segs = [&st](const std::vector<ui_state::tile_card_readout::labour_segment>& v) {
                sol::table t = st.create_table();
                int k = 0;
                for (const auto& s : v)
                {
                    sol::table e = st.create_table();
                    e["label"]  = s.label;
                    e["figure"] = s.figure;
                    e["x"]      = s.x;
                    e["y"]      = s.y;
                    t[++k] = e;
                }
                return t;
            };
            out["labour_supplied"]  = segs(c.labour_supplied);
            out["labour_allocated"] = segs(c.labour_allocated);
        }
        sol::table rows = st.create_table();
        int n = 0;
        for (const std::string& r : c.province_rows)
            rows[++n] = r;
        out["province_rows"] = rows;
        sol::table buttons = st.create_table();
        n = 0;
        for (const ui_state::tile_card_button& b : c.buttons)
        {
            sol::table row = st.create_table();
            row["label"]  = b.label;
            row["detail"] = b.detail;
            row["good"]   = b.good;
            row["open"]   = b.open;
            row["count"]  = b.count;
            row["first"]  = static_cast<unsigned>(b.first);
            row["x"]      = b.x;
            row["y"]      = b.y;
            row["name_lines"]  = b.name_lines;  // BL-1371
            row["name_elided"] = b.name_elided;
            // BL-1368: the stack row's per-column explainers.
            sol::table cols = st.create_table();
            int        cn   = 0;
            for (const ui_grid_col& gc : b.cols)
            {
                sol::table col = st.create_table();
                col["key"]  = gc.key;
                col["text"] = gc.text;
                col["x"]    = gc.x;
                col["y"]    = gc.y;
                cols[++cn]  = col;
            }
            row["cols"]   = cols;
            row["n_cols"] = cn;
            buttons[++n] = row;
        }
        out["buttons"] = buttons;
        // BL-1368: the EXPANDED site row's own columns (the under-construction row).
        sol::table scols = st.create_table();
        n = 0;
        for (const ui_grid_col& gc : c.site_cols)
        {
            sol::table col = st.create_table();
            col["key"]  = gc.key;
            col["text"] = gc.text;
            col["x"]    = gc.x;
            col["y"]    = gc.y;
            scols[++n]  = col;
        }
        out["site_cols"]   = scols;
        out["n_site_cols"] = n;
        return out;
    });

    // BL-1406: the Acquisitions ledger's readers (field, buy button, profitability
    // table and its filters) retired with the buyout.

    // Where every unit stands, as ids only — the read half NR-345 also names.
    // Without it a script can inject a click but cannot find a unit to click at,
    // so the battle card stays unreachable however good the injection is.
    v.set_function("units", [this]() {
        sol::state& st = m_lua.state();
        sol::table  out = st.create_table();
        int i = 1;
        std::vector<entity_id> ids;
        ids.reserve(m_world.units.size());
        for (const auto& kv : m_world.units) ids.push_back(kv.first);
        std::sort(ids.begin(), ids.end()); // ascending: w.units is unordered
        for (const entity_id uid : ids)
        {
            const unit_component& u = m_world.units.at(uid);
            sol::table row = st.create_table();
            row["id"]    = static_cast<unsigned int>(uid);
            row["owner"] = static_cast<unsigned int>(u.owner);
            row["count"] = u.count;
            row["type"]  = static_cast<int>(u.type);
            // BL-1425: whose unit — the counter draws its bars for the player's own.
            row["player"] = (u.owner == viewing_seat(m_world) || u.owner == viewing_seat(m_world));
            // BL-1443: whether the unit holds a movement order, and whether it is on a
            // front — the two facts a right-click order changes. Booleans only.
            row["marching"] = (u.order.dest != null_entity);
            row["on_front"] = (u.front != null_entity);
            if (const auto tit = m_world.tiles.find(u.position); tit != m_world.tiles.end())
            {
                row["col"] = tit->second.grid_x;
                row["row"] = tit->second.grid_y;
            }
            out[i++] = row;
        }
        return out;
    });

    // BL-1506: the convoy markers the canvas drew last frame (the convoy a press on each
    // would select, its screen point, whether it is the player's, how many share its
    // tile), and the Selection's convoy channel. Nothing the screen does not show.
    v.set_function("convoy_markers", [this]() {
        sol::state& st = m_lua.state();
        sol::table out = st.create_table();
        int i = 1;
        for (const ui_state::convoy_zone& z : m_ui.convoy_zones)
        {
            sol::table row = st.create_table();
            row["id"]    = z.id;
            row["x"]     = z.x;
            row["y"]     = z.y;
            row["mine"]  = z.mine;
            row["count"] = z.count;
            out[i++] = row;
        }
        return out;
    });
    v.set_function("selected_convoy", [this]() -> unsigned { return m_ui.selected_convoy; });

    // BL-1508: a left drag through the real input path, the press, the motion and the
    // release each their own frames, Shift held if asked; and the dragged group it left.
    v.set_function("drag", [this](float x0, float y0, float x1, float y1, sol::optional<bool> shift) {
        const bool sh = shift.value_or(false);
        inject_move(x0, y0, 1);
        if (sh)
        {
            m_inject_shift = 1;
            render();
        }
        m_inject_button = ImGuiMouseButton_Left;
        m_inject_down   = true;
        render();
        for (int s = 1; s <= 4; ++s)
        {
            m_inject_button = ImGuiMouseButton_Left;
            m_inject_down   = true;
            inject_move(x0 + (x1 - x0) * static_cast<float>(s) / 4.0f,
                        y0 + (y1 - y0) * static_cast<float>(s) / 4.0f, 1);
        }
        m_inject_button = ImGuiMouseButton_Left;
        m_inject_down   = false;
        render();
        if (sh)
        {
            m_inject_shift = 0;
            render();
        }
    });
    // Every unit counter the canvas drew last frame: its target unit, its screen point,
    // whether it is the player's. What the screen shows, for aiming a band across tiles
    // (verify.tile_screen centres the view on its tile, so it can aim at only one).
    v.set_function("unit_counters", [this]() {
        sol::state& st = m_lua.state();
        sol::table out = st.create_table();
        int i = 1;
        for (const marker_hit_zone& hz : m_ui.marker_hit_zones)
        {
            if (hz.kind != marker_hit_zone::kind::unit)
                continue;
            const auto uit = m_world.units.find(hz.id);
            if (uit == m_world.units.end())
                continue;
            sol::table e = st.create_table();
            e["id"]     = static_cast<unsigned int>(hz.id);
            // A standing counter is drawn at its anchor's projection: its flat point moved by
            // the zone's shift (BL-1671 (flat ground retired): no squash remains).
            e["x"]      = hz.centre.x + (hz.stands ? hz.shift.x : 0.0f);
            e["y"]      = hz.centre.y + (hz.stands ? hz.shift.y : 0.0f);
            e["player"] = uit->second.owner == viewing_seat(m_world) || uit->second.owner == viewing_seat(m_world);
            out[i++] = e;
        }
        return out;
    });
    v.set_function("selected_units", [this]() {
        sol::state& st = m_lua.state();
        sol::table out = st.create_table();
        int i = 1;
        for (const entity_id id : m_ui.selected_units)
            out[i++] = static_cast<unsigned int>(id);
        return out;
    });

    // BL-1509: the Nation overview's Standing rows as last drawn: the label, the player's
    // figure, the leader's, the rank. Public figures only, as the card shows them.
    v.set_function("nation_standing", [this]() {
        sol::state& st = m_lua.state();
        sol::table out = st.create_table();
        int i = 1;
        for (const auto& r : m_ui.diplomacy.standing)
        {
            sol::table e = st.create_table();
            e["label"]  = std::string(r.label);
            e["value"]  = r.value;
            e["leader"] = r.leader;
            e["rank"]   = r.rank;
            e["of"]     = r.of;
            out[i++] = e;
        }
        return out;
    });

    // BL-1507: the marching counters the canvas drew last frame: the units on each, the
    // hop fraction and the counter's screen point. Nothing the screen does not show.
    v.set_function("unit_glides", [this]() {
        sol::state& st = m_lua.state();
        sol::table out = st.create_table();
        int i = 1;
        for (const unit_glide& g : m_ui.unit_glides)
        {
            sol::table row = st.create_table();
            sol::table ids = st.create_table();
            int k = 1;
            for (const entity_id id : g.ids)
                ids[k++] = static_cast<unsigned int>(id);
            row["ids"] = ids;
            row["t"]   = g.t;
            row["x"]   = g.x;
            row["y"]   = g.y;
            out[i++] = row;
        }
        return out;
    });

    // BL-1265: `place_sell_order` retired with the order book (the verb is
    // rejected; there is no verify call for it).

    // Read the resolved market price of `res` on the player's home body.
    // Returns -1 if the home body has no market.
    v.set_function("econ_tick", [this]() -> int { return m_world.current_econ_tick; });

    v.set_function("home_market_price", [this](const std::string& res) -> double {
        const resource_type rt = resource_from_name(res);
        for (const auto& [mid, mc] : m_world.markets)
            if (mc.body == m_world.home_body)
                return static_cast<double>(mc.price[static_cast<std::size_t>(rt)]);
        return -1.0;
    });

    // BL-1265: the stock of `res` on the shelves of the markets the player's
    // corporation sits in (`corp_shelf_stock`) — corporations hold no pools.
    v.set_function("home_shelf", [this](const std::string& res) -> double {
        const resource_type rt = resource_from_name(res);
        return static_cast<double>(
            corp_shelf_stock(m_world, viewing_seat(m_world), static_cast<std::size_t>(rt)));
    });

    // Survey read accessor: the player balance; the regions revealed on a named body
    // are `survey_regions_done` below. (BL-1639 (retire survey probe): the dispatch,
    // its day clock and its cost preview retired with the probe.)
    v.set_function("player_balance", [this]() -> double {
        const auto it = m_world.nations.find(viewing_seat(m_world)); // BL-1407: the treasury
        return it == m_world.nations.end() ? 0.0
                                           : static_cast<double>(it->second.treasury);
    });
    // The Corporation ledger's Balance card, read as the MODEL THAT IS ACTUALLY
    // CHARTED (BL-691): `build_balance_columns` is the same call the drawer
    // makes, so a check asserting over this is asserting over the chart rather
    // than over a parallel sum that could agree with the budget while the
    // drawing disagreed with both. `cards` comes from the surface's own count,
    // so adding a card back fails the check instead of passing it silently.
    //
    // The expense array holds only the segments the stack DRAWS: interest is
    // absent while the corp is solvent and present once it is in debt, which is
    // the variable segment count this card exists to carry.
    v.set_function("corp_balance_card", [this]() {
        sol::state& st  = m_lua.state();
        sol::table  out = st.create_table();

        // BL-1406: the Nation overview's subject is the player's actor (its nation).
        const ui::corp_rollups r = ui::derive_corp_rollups(
            m_world, m_registry, m_last_econ_report, viewing_seat(m_world));

        out["cards"]    = static_cast<int>(ui::corp_card_count());
        out["measured"] = r.budget_measured;
        out["balance"]  = static_cast<double>(r.balance);
        out["net"]      = static_cast<double>(r.net());
        out["refunds"]  = static_cast<double>(r.refunds); // BL-1215
        out["nation"]   = r.nation;                       // BL-1406

        const ui::balance_columns c = ui::build_balance_columns(r.budget, r.refunds, r.tax_income, r.research,
                                                                r.space_booked()); // BL-1790: the Space segment
        const auto emit = [&st](const ui::charts::stack_segment* segs, std::size_t n) {
            sol::table t = st.create_table();
            for (std::size_t i = 0; i < n; ++i)
            {
                sol::table row = st.create_table();
                row["label"]   = std::string(segs[i].label);
                row["value"]   = static_cast<double>(segs[i].value);
                t[i + 1]       = row;
            }
            return t;
        };
        out["earnings"]      = emit(c.earnings, c.earning_count);
        out["expenses"]      = emit(c.expenses, c.expense_count);
        out["expense_total"] = static_cast<double>(c.expense_total());
        return out;
    });

    v.set_function("survey_regions_done", [this](const std::string& name) -> int {
        const entity_id body = find_body(m_world, name);
        if (body == null_entity) return -1;
        const auto bit = m_world.bodies.find(body);
        if (bit == m_world.bodies.end()) return -1;
        return seat_survey_of(m_world, viewing_seat(m_world), body).regions_done; // BL-1882: the viewer's
    });

    // Discrete navigation by the shared command vocabulary — the same dispatch the
    // keyboard uses (see canvas_command.hpp), so a script reads as a key sequence.
    // Unknown command names are ignored.
    //
    // ROUTED THROUGH dispatch_action SINCE BL-536, not apply_canvas_command. The
    // comment above always claimed parity with the keyboard and did not have it:
    // a key press goes through app::dispatch_action, which handles the commands
    // that need app members — the time controls, and now quick save/load — before
    // falling through to apply_canvas_command for everything else. Calling the
    // inner function directly meant `verify.command("pause_toggle")` silently did
    // nothing, and would have meant the same for the two save bindings.
    //
    // Behaviour-identical for every existing caller: the committed scripts drive
    // only ascend/descend/zoom_in, which dispatch_action forwards unchanged.
    v.set_function("command", [this](const std::string& name) {
        if (auto cmd = ui::canvas_command_from_name(name))
            dispatch_action(*cmd);
    });

    // Centre a Planetary tile without replicating the canvas transform in Lua:
    // record a pending centre request that body_surface_canvas consumes on its
    // next draw, where the exact grid metrics are known. An optional zoom sets the
    // framing first so the request is computed against the intended scale.
    v.set_function("center_tile",
        [this](int col, int row, sol::optional<float> zoom) {
            if (zoom)
                m_ui.planetary_zoom = *zoom;
            m_ui.planetary_center_col     = col;
            m_ui.planetary_center_row     = row;
            m_ui.planetary_center_pending = true;
        });

    // Selection drivers (verify harness): set ui.selected_entity so a capture shows
    // the Selection panel. select_tile picks the tile at (col,row) on the active
    // surface body; select_building picks a building occupying that tile. Both are
    // non-mutating — they only move the selection, exactly as a canvas click would.
    v.set_function("select_tile", [this](int col, int row) {
        for (const auto& [tid, tc] : m_world.tiles)
            if (tc.body == m_ui.active_body && tc.grid_x == col && tc.grid_y == row)
            {
                m_ui.selected_entity = tid;
                // BL-598: write the province MIRROR the gesture writes, so a
                // staged tile selection renders exactly as a clicked one does —
                // province outline included. The canvas re-derives it anyway on
                // its next frame, but a capture taken before that frame (or on a
                // rung with no Planetary canvas) would otherwise differ from the
                // gesture this shortcut stands in for.
                m_ui.selected_province    = m_world.provinces.province_of(tid);
                m_ui.province_sync_entity = tid;
                break;
            }
    });
    // BL-598: THE HOOK FOLLOWS THE GESTURE. This used to write the province-only
    // selection tuple — `selected_province` set, `selected_entity` null — which
    // was exactly what a click on bare ground produced. It no longer is: the
    // province folded into the tile Selection element, so a click selects the
    // TILE and carries its province as a mirror, and no gesture reaches the old
    // tuple at all. A hook that still wrote it would be staging a state a player
    // cannot get to, and every script asserting on it would be testing fiction.
    //
    // So this now does what `select_tile` does and RETURNS the province id, which
    // is what its callers outside this file actually want it for (staging a
    // battle, a contract, a march target). Kept rather than deleted for that
    // return value and for the name's readability at the call site: "select the
    // tile, and tell me the province it stands in".
    //
    // Still a SHORTCUT: since BL-521 verify.click_tile(col,row) performs the real
    // gesture, and click_injection.lua asserts the two agree. Prefer the click
    // where the check is about the gesture; this stays for staging a selection
    // cheaply, without the pan click_tile performs. Returns 0 when the tile is
    // ocean / unpartitioned / absent.
    v.set_function("select_province", [this](int col, int row) -> unsigned int {
        for (const auto& [tid, tc] : m_world.tiles)
        {
            if (tc.body != m_ui.active_body || tc.grid_x != col || tc.grid_y != row)
                continue;
            const uint32_t pid = m_world.provinces.province_of(tid);
            m_ui.selected_entity      = tid;
            m_ui.province_sync_entity = tid;
            m_ui.selected_province    = pid;
            return pid;
        }
        return 0u;
    });
    // BL-1750 (SELECTION.md § The battle viewer): WHAT THE VIEWER DRAWS, and nothing else -
    // whether it is open and whether its fight is the player's (as attacker or defender),
    // the day shown of the days recorded (always the latest: live only), whether
    // the fight has ended, and per side the count of sub-units in each state on the day
    // shown. No tile data. And the battle
    // marks this frame drew: their screen position and whether the fight is the player's,
    // so a check can press the mark it is testing. Verify-only, behind --verify.
    v.set_function("battle_viewer", [this]() {
        sol::state& st = m_lua.state();
        sol::table out = st.create_table();
        const battle_viewer_state& bv = m_ui.battle_viewer;
        out["open"]      = bv.open;
        out["concluded"] = bv.concluded;
        out["days"]      = static_cast<int>(bv.days.size());
        out["shown"]     = static_cast<int>(bv.days.size()); // 1-based: live only, the latest day
        out["following"] = true; // live only (Ben, 2026-11-27)
        // Whose fight it is, never where: the read names no tile.
        out["attacker_is_player"] = bv.open && ui::is_player_side(m_world, bv.attacker);
        out["defender_is_player"] = bv.open && ui::is_player_side(m_world, bv.defender);
        int counts[2][3] = {};
        if (!bv.days.empty())
        {
            const std::size_t k = bv.days.size() - 1;
            for (const battle_day_unit& du : bv.days[std::min(k, bv.days.size() - 1)].units)
                for (const sub_unit_state& s : du.subs)
                    ++counts[du.side & 1][static_cast<int>(sub_unit_status(s))];
        }
        for (int side = 0; side < 2; ++side)
        {
            sol::table t = st.create_table();
            t["in_line"]     = counts[side][0];
            t["fallen_back"] = counts[side][1];
            t["destroyed"]   = counts[side][2];
            out[side == 0 ? "attacker" : "defender"] = t;
        }
        sol::table marks = st.create_table();
        int i = 1;
        for (const battle_mark_drawn& m : m_ui.battle_marks)
        {
            sol::table r = st.create_table();
            r["x"]    = m.screen.x; // where it is drawn, as verify.click takes it
            r["y"]    = m.screen.y;
            r["mine"] = m.mine;
            marks[i++] = r;
        }
        out["marks"] = marks;
        return out;
    });
    v.set_function("select_battle", [this](int col, int row) -> bool {
        // BL-469's rider (NR-345). BL-521's click injection CAN reach a battle
        // now that rung 0 exists — a click on any envelope tile lands on it — so
        // this is a shortcut rather than the only road. It earns its place the
        // way select_province does: it writes the whole selection tuple itself,
        // including province_sync_entity, so the next planetary frame's
        // reconciliation does not immediately undo it.
        for (const auto& [tid, tc] : m_world.tiles)
        {
            if (tc.body != m_ui.active_body || tc.grid_x != col || tc.grid_y != row)
                continue;
            const uint32_t pid = m_world.provinces.province_of(tid);
            const active_battle* b = (pid != 0) ? first_battle_in(m_world, pid, viewing_seat(m_world)) : nullptr;
            if (b == nullptr)
                return false;
            m_ui.selected_entity      = null_entity;
            m_ui.selected_province    = 0;
            m_ui.province_sync_entity = null_entity;
            m_ui.selected_battle_province = b->province;
            m_ui.selected_battle_attacker = b->attacker;
            m_ui.selected_battle_defender = b->defender;
            return true;
        }
        return false;
    });
    v.set_function("clear_selection", [this]() {
        // Deselect (BL-266): the band never hides — with no selection it rests on
        // the player's own corporation. This is the empty-space-click equivalent,
        // without the pan a real click on empty ground would need staging for
        // (verify.click(x, y) is the gesture itself, since BL-521).
        //
        // BL-511: clears the PROVINCE too. An empty-space click on the real canvas
        // resolves no hovered tile, so it writes both fields null; leaving the
        // province set here would make this shortcut diverge from the gesture it
        // stands in for, and a capture after it would show a stale province card.
        m_ui.selected_entity      = null_entity;
        m_ui.selected_province    = 0;
        m_ui.province_sync_entity = null_entity;
        // BL-469, same reason BL-511 had to add the province: a shortcut that
        // leaves one of the three selection channels set diverges from the
        // gesture it stands in for, and a capture after it shows a stale card.
        m_ui.clear_battle_selection();
        m_ui.clear_front_selection(); // BL-1427: the fourth channel
    });
    v.set_function("select_building", [this](int col, int row) {
        for (const auto& [bid, bc] : m_world.buildings)
        {
            const auto tit = m_world.tiles.find(bc.tile);
            if (tit == m_world.tiles.end()) continue;
            if (tit->second.body == m_ui.active_body &&
                tit->second.grid_x == col && tit->second.grid_y == row)
            {
                m_ui.selected_entity = bid;
                // BL-598: a marker hit carries NO province mirror — a building
                // card has no province section for the outline to be about — so
                // this shortcut clears it, exactly as the click handler does.
                m_ui.selected_province    = 0;
                m_ui.province_sync_entity = bid;
                break;
            }
        }
    });
    // BL-1425: select the unit @p id, as a click on its counter does (a marker hit:
    // no province mirror). Non-mutating. Returns false and selects nothing for an
    // unknown id.
    // Ben, 2026-10-27: `as_group` true selects as a COUNTER press does — the
    // band then opens the unit's group when others of its owner share its tile.
    v.set_function("select_unit", [this](unsigned id, sol::optional<bool> as_group) -> bool {
        const entity_id uid = static_cast<entity_id>(id);
        if (m_world.units.find(uid) == m_world.units.end())
            return false;
        m_ui.selected_entity      = uid;
        m_ui.selection_unit_group = as_group.value_or(false);
        m_ui.selected_province    = 0;
        m_ui.province_sync_entity = uid;
        return true;
    });
    // Switch the construction panel's sub-view (0 = Construction/queue, 1 = Buildings/
    // management detail, 2 = Site Finder) so a script can capture the building-management screen, which
    // otherwise opens on the queue view. UI state only.
    v.set_function("construction_view", [this](int view) {
        m_ui.construction.panel_view = view;
    });

    // Press the construction ledger's Build button on the CURRENT tile selection
    // (verify harness). Writes exactly the fields draw_construction_ledger's button
    // writes — pending_tile / pending_type / pending_target / pending_recipe — and
    // nothing else, so the request drains through app::render's real construct_building
    // path on the next frame, including the BL-162 rule that the ledger survives the
    // build it initiated. build_first_valid / build_at deliberately BYPASS this seam
    // (they call construct_building directly and reselect the result), so neither can
    // exercise it.
    //
    // @param type   "extraction" / "processing" / "port" / "launchpad" / "hub" / "marketplace"
    //               / "schooling" / "university".
    // @param target Extraction target resource name (ignored for other types).
    // @param recipe Processing recipe name, or "" for construct_building's default.
    v.set_function("ledger_build", [this](const std::string& type, const std::string& target,
                                          const std::string& recipe) {
        if (m_ui.selected_entity == null_entity || m_world.tiles.count(m_ui.selected_entity) == 0)
        {
            SDL_Log("verify.ledger_build: selection is not a tile");
            return;
        }
        // Unrecognised input REFUSES rather than falling through to a default. A typo'd
        // type would otherwise silently build an extraction site, and a typo'd recipe
        // would resolve to no_recipe and be turned into steel by construct_building —
        // so the script would report a green pass while proving nothing about the very
        // seam this hook exists to exercise.
        building_type bt = building_type::extraction_site;
        if      (type == "extraction") bt = building_type::extraction_site;
        else if (type == "processing") bt = building_type::processing_facility;
        else if (type == "port")       bt = building_type::port;
        else if (type == "launchpad")  bt = building_type::launchpad;
        else if (type == "hub")        bt = building_type::inland_logistics_hub;
        else if (type == "marketplace") bt = building_type::planetary_marketplace; // BL-1269
        else if (type == "schooling")   bt = building_type::schooling;
        else if (type == "university")  bt = building_type::university;
        else
        {
            SDL_Log("verify.ledger_build: unrecognised type '%s' — refusing", type.c_str());
            return;
        }

        const resource_type tgt =
            target.empty() ? resource_type::iron_ore : resource_from_name(target);

        std::uint16_t rec = no_recipe;
        if (!recipe.empty())
        {
            rec = m_registry.recipe_id(recipe);
            if (rec == no_recipe)
            {
                SDL_Log("verify.ledger_build: unrecognised recipe '%s' — refusing "
                        "(it would have silently become the construct_building default)",
                        recipe.c_str());
                return;
            }
        }

        m_ui.construction.pending_tile   = m_ui.selected_entity;
        m_ui.construction.pending_type   = bt;
        m_ui.construction.pending_target = tgt;
        m_ui.construction.pending_recipe = rec;
        SDL_Log("verify.ledger_build: queued %s (recipe id %u) on the selected tile",
                type.c_str(), static_cast<unsigned>(m_ui.construction.pending_recipe));
    });

    // select_body picks a body by name, exactly as a single-click on the Solar /
    // Circumplanetary canvas would (sets selected_entity to the body). Lets a
    // script stage the selection-aware descend gesture (BL-165).
    v.set_function("select_body", [this](const std::string& name) {
        // Same resolver as goto_surface/go_to, so a script can name a body by
        // ROLE ("home", "inner", "moon") rather than by its generated display
        // name (BL-257).
        const entity_id b = find_body(m_world, name);
        if (b != null_entity)
            m_ui.selected_entity = b;
    });

    // Force the player corp balance to an exact value (verify harness): lets a
    // script stage a debt scenario so the BL-073 interest charge and the in-debt
    // affordances (header badge + breakdown interest line) render deterministically.
    // Non-economic — it only moves the number; the next econ tick charges interest.
    // TEST-ONLY FIXTURE HOOK, in the same family as set_balance / inject_offer /
    // seed_convoy: put `qty` of `res` into the player corp's pool on the home
    // body, creating the pool if it does not exist.
    //
    // WHY IT EXISTS (NR-696, 2026-08-28). stage_ui_fixture must raise a unit
    // through the real verbs, and hire_unit's second gate is not credits but
    // GOODS: debit_hire_cost requires hire_axis_cost (5.0) of a gated resource
    // per axis, held in the corp's own stockpile. An opening corp holds almost
    // nothing - the measured fixture corp had a total stockpile value of Cr 34 -
    // so every available roster row returned rejected_funds no matter how much
    // credit it was lent. Lending goods is the same idea as lending credits, and
    // the fixture returns them the same way.
    // BL-1269 (sea_lane.lua): put `qty` of `res` on market `market`'s SHELF — a
    // verify-only fixture, like `grant_stock` but aimed at a named market, so a
    // script can meet a trade building's upkeep (fuel and building materials,
    // bought off its own market's shelf) where the world's shelves are bare.
    // Refuses an unknown market, an unknown good, or a non-finite / non-positive
    // quantity, mutating nothing.
    // Sprint 63 (building_recipe_rows.lua): a STAGING fixture that WRITES one building's row of
    // the LAST economy report, a view record the card reads, nothing the sim reads back. The
    // verify world's staged buildings get no labour, so no check could otherwise read a report
    // that ran. Takes the output, the labour applied and the run, with an optional limiting
    // good; returns whether the building had a row. Verify-only, behind --verify.
    v.set_function("stage_building_report", [this](int col, int row, double output, double labour, double run,
                                                   sol::optional<std::string> limiting) -> bool {
        for (const auto& [bid, bc] : m_world.buildings)
        {
            const auto tit = m_world.tiles.find(bc.tile);
            if (tit == m_world.tiles.end() || tit->second.body != m_ui.active_body
                || tit->second.grid_x != col || tit->second.grid_y != row)
                continue;
            const auto rit = m_last_econ_report.building_row.find(bid);
            if (rit == m_last_econ_report.building_row.end() || rit->second >= m_last_econ_report.buildings.size())
                return false;
            building_report& rp = m_last_econ_report.buildings[rit->second];
            rp.output_quantity     = static_cast<float>(output);
            rp.effective_workforce = static_cast<float>(labour);
            rp.run                 = static_cast<float>(run);
            rp.active              = output > 0.0;
            rp.idle                = !(output > 0.0);
            rp.exhausted           = false;
            rp.has_limiting        = false;
            if (limiting)
            {
                bool ok = false;
                const resource_type r = resource_names::resource_from_name(*limiting, ok);
                if (!ok)
                    return false;
                rp.has_limiting   = true;
                rp.limiting_input = r;
            }
            // PRODUCTION.md § Power is an input: the staged run is the whole story, so the
            // grid filled it unless power is the input it names.
            rp.power_fill = (rp.has_limiting && rp.limiting_input == resource_type::power)
                          ? static_cast<float>(run) : 1.0f;
            return true;
        }
        return false;
    });
    v.set_function("stock_market", [this](unsigned market, const std::string& res, double qty) {
        bool ok = false;
        const resource_type r = resource_names::resource_from_name(res, ok);
        const auto mit = m_world.markets.find(static_cast<entity_id>(market));
        if (!ok || mit == m_world.markets.end() || !std::isfinite(qty) || !(qty > 0.0) || qty > 1.0e9)
            return false;
        mit->second.inventory[static_cast<std::size_t>(r)] += static_cast<float>(qty);
        return true;
    });

    // Sprint 63 (shelf_runway_warning.lua): a STAGING fixture that WRITES the shelf of every
    // recipe input of the site finder's option @p name on market @p market, power apart.
    // `stock_market` only adds, and the check needs a low shelf to aim at. Returns how many
    // goods it wrote and nothing else; refuses an unknown name, an unknown market or a
    // negative quantity, mutating nothing.
    v.set_function("set_input_shelf", [this](const std::string& name, unsigned market, double qty) -> int {
        const auto mit = m_world.markets.find(static_cast<entity_id>(market));
        if (mit == m_world.markets.end() || !std::isfinite(qty) || qty < 0.0 || qty > 1.0e9)
            return 0;
        for (const site_option& o : ui::site_options(m_world, m_registry))
        {
            const recipe* rc = (o.name == name && o.type == building_type::processing_facility)
                                   ? m_registry.get_recipe(o.recipe) : nullptr;
            if (rc == nullptr)
                continue;
            int wrote = 0;
            for (std::size_t r = 0; r < resource_count; ++r)
                if (rc->inputs[r] > 0.0f && !grid_good_crosses_markets(r))
                {
                    mit->second.inventory[r] = static_cast<float>(qty);
                    ++wrote;
                }
            ui::invalidate_site_evaluation();
            return wrote;
        }
        return 0;
    });

    // Verify-only: give the PLAYER a completed, staffed Planetary Marketplace in
    // market @p market's catchment, on the free tile nearest its centre that
    // placement allows — the history retrofit's own siting (TRADE.md § Trade in
    // generation), so a script can exercise a manual trade, which must leave a
    // market where its owner holds a trade building (Ben, 2026-10-10). Returns
    // the building id, or 0 when the market is unknown or no tile qualifies
    // (nothing mutated).
    v.set_function("grant_marketplace", [this](unsigned market) -> unsigned {
        const auto mit = m_world.markets.find(static_cast<entity_id>(market));
        const auto cit = m_world.nations.find(viewing_seat(m_world)); // BL-1407
        if (mit == m_world.markets.end() || cit == m_world.nations.end())
            return 0u;
        long long cx = 0, cy = 0;
        if (const auto ct = m_world.tiles.find(mit->second.centre_tile); ct != m_world.tiles.end())
        {
            cx = ct->second.grid_x;
            cy = ct->second.grid_y;
        }
        std::unordered_set<entity_id> occupied;
        for (const auto& [bid, bc] : m_world.buildings)
            occupied.insert(bc.tile);
        const placement_gate gate =
            m_registry.placement_gate_for(building_type::planetary_marketplace, no_recipe);
        entity_id best = null_entity;
        long long best_d2 = std::numeric_limits<long long>::max();
        for (const auto& [tid, tc] : m_world.tiles)
        {
            if (tc.body != mit->second.body || occupied.count(tid) != 0
                || market_for_tile(m_world, tid) != mit->first)
                continue;
            const long long dx = tc.grid_x - cx, dy = tc.grid_y - cy;
            const long long d2 = dx * dx + dy * dy;
            if (d2 > best_d2 || (d2 == best_d2 && tid > best))
                continue;
            if (!placement_rules::can_place_in_world(m_world, tid, building_type::planetary_marketplace,
                                                     resource_type::iron_ore, -1.0f,
                                                     viewing_seat(m_world), gate))
                continue;
            best_d2 = d2;
            best    = tid;
        }
        if (best == null_entity)
            return 0u;
        const entity_id bid = m_world.create_entity();
        building_component bc;
        bc.tile               = best;
        bc.type               = building_type::planetary_marketplace;
        bc.workforce_assigned = 0.5f; // the retrofit's staffing
        m_world.buildings[bid]  = bc;
        m_world.stockpiles[bid] = stockpile_component{};
        cit->second.state_assets.push_back(bid);
        invalidate_logistics_caches(m_world);
        return static_cast<unsigned>(bid);
    });

    v.set_function("grant_stock", [this](const std::string& res, double qty) {
        const auto it = m_world.nations.find(viewing_seat(m_world)); // BL-1407
        if (it == m_world.nations.end())
            return false;
        // BL-1265: onto the SHELF of the player's home market on the home body
        // (the HQ's market) — where a hire buys its kit. Corporations hold no
        // pools, so a lent good is stock the hire then BUYS at the posted price.
        const std::size_t r = static_cast<std::size_t>(resource_from_name(res));
        // BL-1868: a military good is drawn off the SHQs alone (MARKETS.md § The one held stock),
        // so a lent military good goes onto the player's capital SHQ, not a shelf no hire reads.
        if (shq_good(r))
        {
            (void)sync_shqs(m_world);
            const entity_id site = shq_capital_site(m_world, viewing_seat(m_world));
            const auto sit = m_world.shqs.find(site);
            if (sit == m_world.shqs.end())
                return false;
            sit->second.stock[r] += static_cast<float>(qty);
            return true;
        }
        const entity_id mid = corp_home_market(m_world, viewing_seat(m_world), m_world.home_body);
        if (mid == null_entity)
            return false;
        m_world.markets.at(mid).inventory[r] += static_cast<float>(qty);
        return true;
    });

    // recipe_workforce.lua (main session, 2026-09-25): stock EVERY input of a
    // building's ACTIVE recipe, `qty` each, in the pool THAT BUILDING draws from
    // (`pool_key_for_tile`, the tile's market -- not the home pool `grant_stock`
    // feeds). A processing facility's output is gated on its inputs by design
    // (PRODUCTION.md) and the player's corp procures nothing on its own, so a
    // script proving that the WORKFORCE lever reaches production must remove the
    // input confound itself: measured 2026-09-25, the reference world's facility
    // produced once off the settle's leftover stock and then starved for eleven
    // ticks, and seed 0x3C6EF362's never had any -- the old pass was that one
    // tick. Returns the number of inputs stocked; 0 for a type with no recipe;
    // -1 when the tile holds no building or the player has no corp.
    v.set_function("stock_building_inputs", [this](unsigned tile_u, double qty) -> int {
        const entity_id tile = static_cast<entity_id>(tile_u);
        if (m_world.nations.find(viewing_seat(m_world)) == m_world.nations.end()) // BL-1407
            return -1;
        for (const auto& [bid, b] : m_world.buildings)
        {
            if (b.tile != tile) continue;
            const int n = m_registry.play_recipe_count(b.type);
            if (n <= 0) return 0;
            const recipe& r = m_registry.play_recipe_at(b.type, std::clamp(b.active_recipe_index, 0, n - 1));
            // BL-1265: onto the SHELF the building buys from (its tile's market).
            const entity_id mid = market_for_tile(m_world, tile);
            if (mid == null_entity) return -1;
            auto& shelf = m_world.markets.at(mid).inventory;
            int stocked = 0;
            for (std::size_t i = 0; i < r.inputs.size(); ++i)
            {
                if (r.inputs[i] <= 0.0f) continue;
                shelf[i] += static_cast<float>(qty);
                ++stocked;
            }
            SDL_Log("verify.stock_building_inputs: tile=%u recipe=%s inputs=%d qty=%.1f",
                    tile_u, r.name.c_str(), stocked, qty);
            return stocked;
        }
        return -1;
    });

    v.set_function("set_balance", [this](float value) {
        const auto it = m_world.nations.find(viewing_seat(m_world)); // BL-1407: the treasury
        if (it != m_world.nations.end())
            it->second.treasury = value;
    });

    // Data accessor: return every corporation building as a Lua array of
    // {corp, player, body, x, y} records, so a script (or the lib's
    // tour_buildings helper) can centre/capture each one without hard-coding
    // coordinates. Mirrors log_buildings, but returns data instead of logging.
    v.set_function("buildings", [this]() {
        sol::state& s = m_lua.state();
        sol::table  out = s.create_table();
        int idx = 0;
        // Sorted corp order (review 2026-08-19 #11): corporations is an
        // unordered_map, and which rival a script's "first non-player row"
        // lands on must not vary by platform or stdlib.
        // BL-1407: every owner is a nation.
        std::vector<entity_id> sorted_corp_ids;
        // BL-1406: then every NATION's own buildings (`state_assets`), ascending
        // id - after the fold every building is a nation's, and `player` is the
        // player's nation. `corp` names the owner either way (one allocator).
        // Only once FOLDED, so an unfolded verify world lists exactly the rows it
        // always did and no existing script's "first rival row" moves.
        std::vector<entity_id> sorted_owner_ids = sorted_corp_ids;
        {
            std::vector<entity_id> nation_ids;
            for (const auto& [nid, n] : m_world.nations)
                if (!n.state_assets.empty())
                    nation_ids.push_back(nid);
            std::sort(nation_ids.begin(), nation_ids.end());
            sorted_owner_ids.insert(sorted_owner_ids.end(), nation_ids.begin(), nation_ids.end());
        }
        const entity_id player_owner = viewing_seat(m_world);
        for (entity_id corp_id : sorted_owner_ids)
        {
            const std::vector<entity_id>* owned = assets_of(m_world, corp_id);
            if (owned == nullptr)
                continue;
            const bool  player = (corp_id == viewing_seat(m_world) || corp_id == player_owner);
            // BL-365 `is_background`: a "company" rather than a "corporation"
            // since Ben's 2026-08-28 split. A nation is neither.
            const bool  background = false; // BL-1407: no firm exists
            for (entity_id bld_id : *owned)
            {
                const auto bld_it = m_world.buildings.find(bld_id);
                if (bld_it == m_world.buildings.end())
                    continue;
                const auto tile_it = m_world.tiles.find(bld_it->second.tile);
                if (tile_it == m_world.tiles.end())
                    continue;
                sol::table rec = s.create_table();
                // The BUILDING's own entity id. `tile` below is the ground it
                // stands on and is not interchangeable with it: `demolish`'s
                // subject is the building, so without this a script could read the
                // estate but not act on it — and the Trades tab's ownership gate
                // (BL-687) has no other way to reach its SHUT state, since the
                // generated campaign carries exactly one market-bearing body and
                // the player operates on it (measured: still one body after 400
                // econ ticks).
                rec["id"]     = static_cast<unsigned>(bld_id);
                rec["corp"]   = static_cast<unsigned>(corp_id);
                rec["player"] = player;
                rec["background"] = background;
                rec["body"]   = static_cast<unsigned>(tile_it->second.body);
                rec["x"]      = tile_it->second.grid_x;
                rec["y"]      = tile_it->second.grid_y;
                // Type name, so a script can pick the building it actually wants to
                // stage (an extraction site rather than whichever asset happens to
                // come first) instead of hard-coding grid coordinates that a
                // generation change silently invalidates.
                rec["type"]   = ui::building_type_name(bld_it->second.type);
                // The tile ENTITY ID, and whether the building is finished.
                //
                // Both exist for NR-696 option C: a fixture that raises its own
                // force the way a player does needs to name the tile its muster
                // base stands on (hire_unit's `tile` is an entity id, and x/y
                // above cannot be turned into one from Lua), and needs to know
                // when that base has actually completed — BL-325 S2 refuses a
                // muster onto a base still under construction, so a script must
                // be able to wait for it rather than guess a tick count.
                rec["tile"]   = static_cast<unsigned>(bld_it->second.tile);
                rec["complete"] = (bld_it->second.ticks_remaining == 0);
                // BL-1322: the workforce target, so a script can watch the game
                // step the player's (workforce_step.lua). Ownership is public; the
                // target is read by the script, never shown for a rival.
                rec["workforce"] = bld_it->second.workforce_target;
                // The building's own net per quarter, and the NAME the Buildings
                // roster files it under. Both exist so a script can rebuild the
                // roster's arithmetic FROM THE BUILDINGS and compare, rather than
                // asking the roster to confirm itself: `building_groups` below
                // reports what the surface computed, these report what it should
                // have. `profit_known` distinguishes a real zero from an estimate
                // the report cannot yet make (a site still under construction).
                {
                    const building_profit bp =
                        estimate_building_reading(m_world, m_registry, m_last_econ_report, bld_id);
                    rec["profit"]       = bp.has_data ? bp.net() : 0.0f;
                    rec["profit_known"] = bp.has_data;
                    rec["group"]        = ui::building_group_name(m_world, m_registry, bld_it->second);
                }
                out[++idx]    = rec;
            }
        }
        return out;
    });

    // Diagnostic: log the economy state the panel surfaces (balances, pools,
    // market supply/demand, building run states) to stderr, so a verify run gives
    // a textual confirmation of the same data the panel renders visually.
    v.set_function("dump_economy", [this]() {
        for (const auto& [cid, cc] : m_world.nations) // BL-1407: the treasuries
            SDL_Log("economy treasury: %-26s %.1f%s",
                    cc.name.c_str(), cc.treasury,
                    cc.treasury < 0.0f ? "  [NEGATIVE]" : "");
        for (const auto& [cid, cc] : m_world.nations) // BL-1266: trade, not pools
            if (cc.trade_points > 0.0f)
                SDL_Log("economy trade points: %-26s %.1f (reserve %.1f)",
                        cc.name.c_str(), cc.trade_points, cc.trade_reserve);
        for (const auto& [mid, mc] : m_world.markets)
            for (std::size_t r = 0; r < resource_count; ++r)
                if (mc.supply[r] > 0.0f || mc.demand[r] > 0.0f)
                    SDL_Log("economy market: %s supply=%.1f demand=%.1f price=%.2f",
                            ui::resource_name(static_cast<resource_type>(r)),
                            mc.supply[r], mc.demand[r], mc.price[r]);
        for (const building_report& br : m_last_econ_report.buildings)
            SDL_Log("economy building: corp=%u %s out=%.1f %s",
                    static_cast<unsigned>(br.corp),
                    ui::building_type_name(br.type), br.output_quantity,
                    br.active ? "active" : "idle");
    });

    // Data export (verify harness): write the live economy to a set of CSV files for
    // external analysis / ledger mock-ups (e.g. Power BI). Read-only — run after
    // econ_step(N) to snapshot the world. Writes corporations / stockpiles / markets /
    // cashflow / workforce / buildings plus the player balance-trend time series. Names
    // are quoted; the world is deterministic so the export is reproducible. See
    // scripts/verify/export_mockdata.lua.
    v.set_function("export_data", [this](const std::string& dir) {
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        const auto path = [&](const char* name) { return dir + "/" + name; };
        const auto corp_name = [this](entity_id id) -> std::string {
            const auto it = m_world.nations.find(id); // BL-1407: every actor is a nation
            return it != m_world.nations.end() ? it->second.name
                                               : "corp#" + std::to_string(id);
        };
        const auto body_name = [this](entity_id id) -> std::string {
            const auto it = m_world.bodies.find(id);
            return it != m_world.bodies.end() ? it->second.name
                                              : "body#" + std::to_string(id);
        };
        const auto focus_name = [](industrial_focus f) {
            return f == industrial_focus::extraction ? "Extraction"
                 : f == industrial_focus::processing ? "Processing" : "Trade";
        };

        // corporations.csv — one row per corp: identity + solvency.
        {
            std::ofstream f(path("corporations.csv"));
            // BL-1407: no corporation exists; the header stays so a reader parses.
            f << "corp_id,name,focus,home_nation,balance,starting_capital,since_start,buildings\n";
            (void)focus_name;
        }
        // stockpiles.csv RETIRED (BL-1265): corporations hold no pools; every
        // good is on a market's shelf, which the market rows below export.
        // Per-market display label = its generated city name (population centre anchoring
        // the market's centre tile), or the body name as a fallback. Shared with the
        // market ledger's city selector so the CSV and the game agree.
        const auto market_label = [this](entity_id mid) {
            return ui::market_city_name(m_world, mid);
        };

        // markets.csv — snapshot, one row per (market, tradeable resource). Split by
        // market_id/market_label so multiple markets on a body are distinguishable.
        {
            std::ofstream f(path("markets.csv"));
            f << "market_id,market_label,body_id,body_name,resource,supply,demand,price,base_price\n";
            for (const auto& [mid, mc] : m_world.markets)
                for (std::size_t r = 0; r < resource_count; ++r)
                    if (mc.base_price[r] > 0.0f)
                        f << mid << ",\"" << market_label(mid) << "\"," << mc.body << ",\""
                          << body_name(mc.body) << "\","
                          << ui::resource_name(static_cast<resource_type>(r)) << ","
                          << mc.supply[r] << "," << mc.demand[r] << "," << mc.price[r] << ","
                          << mc.base_price[r] << "\n";
        }
        // market_prices.csv — the price/supply/demand TIME SERIES per (market, resource,
        // tick) from m_market_history, so the "price over time" charts have real curves.
        // tick is the sample index (0 = oldest retained, capped at plot_history_cap).
        {
            std::ofstream f(path("market_prices.csv"));
            f << "market_id,market_label,body_name,resource,tick,price,supply,demand\n";
            for (const auto& [mid, series] : m_market_history)
            {
                const auto mit = m_world.markets.find(mid);
                const std::string bn = mit != m_world.markets.end() ? body_name(mit->second.body) : "-";
                const std::string lbl = market_label(mid);
                for (std::size_t r = 0; r < resource_count; ++r)
                {
                    const ui::resource_plot_series& s = series[r];
                    for (std::size_t t = 0; t < s.price.size(); ++t)
                        f << mid << ",\"" << lbl << "\",\"" << bn << "\","
                          << ui::resource_name(static_cast<resource_type>(r)) << ","
                          << t << "," << s.price[t] << ","
                          << (t < s.supply.size() ? s.supply[t] : 0.0f) << ","
                          << (t < s.demand.size() ? s.demand[t] : 0.0f) << "\n";
                }
            }
        }
        // cashflow.csv — last tick's itemised per-corp budget (the Balance Ledger data).
        {
            std::ofstream f(path("cashflow.csv"));
            f << "corp_id,corp_name,income,expenditure,maintenance,wages,interest,net\n";
            for (const auto& [cid, bud] : m_last_econ_report.budgets)
                f << cid << ",\"" << corp_name(cid) << "\"," << bud.income << ","
                  << bud.expenditure << "," << bud.maintenance << "," << bud.wages << ","
                  << bud.interest << "," << bud.net() << "\n";
        }
        // workforce.csv — per (corp, body) labour staffing this tick (100 = fully staffed).
        {
            std::ofstream f(path("workforce.csv"));
            f << "corp_id,corp_name,body_id,body_name,staffing_pct\n";
            for (const auto& [key, scalar] : m_last_econ_report.workforce_contention)
                f << key.first << ",\"" << corp_name(key.first) << "\"," << key.second
                  << ",\"" << body_name(key.second) << "\"," << (scalar * 100.0f) << "\n";
        }
        // buildings.csv — per-building output + run state this tick.
        {
            std::ofstream f(path("buildings.csv"));
            f << "building_id,corp_id,corp_name,body_name,type,output,active,exhausted\n";
            for (const building_report& br : m_last_econ_report.buildings)
                f << br.building << "," << br.corp << ",\"" << corp_name(br.corp) << "\",\""
                  << body_name(br.body) << "\"," << ui::building_type_name(br.type) << ","
                  << br.output_quantity << "," << (br.active ? 1 : 0) << ","
                  << (br.exhausted ? 1 : 0) << "\n";
        }
        // player_timeseries.csv — the player corp's balance / income / expenditure per
        // econ tick (the trend series the header + Budget ledger already accumulate).
        {
            std::ofstream f(path("player_timeseries.csv"));
            f << "tick,balance,income,expenditure\n";
            for (std::size_t i = 0; i < m_balance_history.size(); ++i)
                f << i << "," << m_balance_history[i] << ","
                  << (i < m_income_history.size() ? m_income_history[i] : 0.0f) << ","
                  << (i < m_expenditure_history.size() ? m_expenditure_history[i] : 0.0f) << "\n";
        }
        SDL_Log("export_data: wrote 8 CSVs to %s", dir.c_str());
    });

    // Diagnostic: log every corporation building's grid position and owner so a
    // script author (or Claude) can aim the pan/zoom at the corporate tiles.
    v.set_function("log_buildings", [this]() {
        for (const auto& [corp_id, corp] : m_world.nations) // BL-1407: every owner is a nation
        {
            const bool player = (corp_id == viewing_seat(m_world));
            for (entity_id bld_id : corp.state_assets)
            {
                const auto bld_it = m_world.buildings.find(bld_id);
                if (bld_it == m_world.buildings.end())
                    continue;
                const auto tile_it = m_world.tiles.find(bld_it->second.tile);
                if (tile_it == m_world.tiles.end())
                    continue;
                SDL_Log("verify building: corp=%u%s body=%u grid=(%d,%d)",
                        static_cast<unsigned>(corp_id), player ? " [player]" : "",
                        static_cast<unsigned>(tile_it->second.body),
                        tile_it->second.grid_x, tile_it->second.grid_y);
            }
        }
    });

    // Seed a test convoy in flight between two named bodies — lets visual-verify
    // scripts capture the Supply lens without depending on auto-dispatch (which
    // requires launchpads not present in the generated world). If the destination
    // body has no market a minimal one is created so the Solar route line renders.
    v.set_function("seed_convoy",
        [this](const std::string& src_name, const std::string& dst_name,
               const std::string& res_name, float qty, sol::optional<float> progress_opt,
               sol::optional<bool> as_rocket)
        {
            const entity_id src_body = find_body(m_world, src_name);
            const entity_id dst_body = find_body(m_world, dst_name);
            if (src_body == null_entity || dst_body == null_entity)
                return;
            // Return the first market on a body, creating a minimal stub if absent.
            auto ensure_market = [this](entity_id body) -> entity_id {
                for (const auto& [mid, mc] : m_world.markets)
                    if (mc.body == body) return mid;
                const entity_id mid = m_world.create_entity();
                market_component mc{};
                mc.body = body;
                m_world.markets[mid] = mc;
                return mid;
            };
            // BL-1923: trade between bodies flies by rocket. `as_rocket` stages one on the
            // hop `progress` of its path falls on, in place of the convoy.
            if (as_rocket.value_or(false))
            {
                const orbital_path_result path =
                    orbital_path(m_world, orbital_graph_params{}, {src_body, orbital_node_kind::surface},
                                 {dst_body, orbital_node_kind::surface});
                if (!path.ok || path.nodes.size() < 2)
                    return;
                const float t = std::clamp(progress_opt.value_or(0.5f), 0.0f, 0.999f);
                const std::size_t i = static_cast<std::size_t>(t * static_cast<float>(path.nodes.size() - 1));
                rocket_flight f;
                f.nation    = viewing_nation(m_world);
                f.from_body = src_body;
                f.to_body   = dst_body;
                f.node      = path.nodes[i];
                f.next      = path.nodes[i + 1];
                f.hop_days  = 1;
                f.cargo     = { rocket_cargo{ resource_from_name(res_name), qty, ensure_market(src_body), 0.0f } };
                m_world.rocket_flights.emplace(m_world.next_rocket_id++, std::move(f));
                return;
            }
            convoy_component cv{};
            cv.source_market  = ensure_market(src_body);
            cv.dest_market    = ensure_market(dst_body);
            cv.cargo_resource = resource_from_name(res_name);
            cv.cargo_qty      = qty;
            cv.mode           = convoy_mode::space;
            cv.progress       = progress_opt.value_or(0.5f);
            cv.arrived        = false;
            cv.corp           = viewing_seat(m_world);
            cv.speed          = 0.1f;
            m_world.convoys.push_back(cv);
        });

    // BL-1506: STAGE a land convoy with a real id on the player's own ground, between the
    // two market centres nearest the player's lowest-id unit on the active body, at
    // `progress`, for the player or (rival = true) the lowest-id other nation. Returns
    // its id, 0 when two anchored markets are not there; never a position.
    v.set_function("seed_lane_convoy",
        [this](const std::string& res_name, float qty, float progress, sol::optional<bool> rival) -> unsigned
        {
            const entity_id me = viewing_seat(m_world);
            // The anchor is the player's lowest-id unit here: a script frames it through
            // verify.units(), so the staging takes no position to hand back.
            const tile_component* anchor = nullptr;
            entity_id anchor_unit = null_entity;
            for (const auto& [uid, u] : m_world.units)
            {
                if (u.owner != me || u.count <= 0 || (anchor_unit != null_entity && uid > anchor_unit))
                    continue;
                const auto tit = m_world.tiles.find(u.position);
                if (tit != m_world.tiles.end() && tit->second.body == m_ui.active_body)
                {
                    anchor = &tit->second;
                    anchor_unit = uid;
                }
            }
            if (anchor == nullptr)
                return 0u;
            std::vector<std::pair<int, entity_id>> by_dist;
            for (const auto& [mid, mc] : m_world.markets)
            {
                if (mc.body != m_ui.active_body)
                    continue;
                const auto ct = m_world.tiles.find(mc.centre_tile);
                if (ct != m_world.tiles.end())
                    by_dist.emplace_back(std::abs(ct->second.grid_x - anchor->grid_x)
                                          + std::abs(ct->second.grid_y - anchor->grid_y), mid);
            }
            if (by_dist.size() < 2)
                return 0u;
            std::sort(by_dist.begin(), by_dist.end());
            convoy_component cv{};
            cv.source_market  = by_dist[0].second;
            cv.dest_market    = by_dist[1].second;
            cv.cargo_resource = resource_from_name(res_name);
            cv.cargo_qty      = qty;
            cv.mode           = convoy_mode::land;
            cv.progress       = progress;
            cv.speed          = 0.1f;
            cv.corp           = me;
            if (rival.value_or(false))
                for (const auto& [nid, nc] : m_world.nations)
                    if (nid != me && (cv.corp == me || nid < cv.corp))
                        cv.corp = nid;
            cv.id = m_world.allocate_convoy_id();
            m_world.convoys.push_back(cv);
            return cv.id;
        });

    // Set a body's survey state deterministically for capture (BL-067). regions_done
    // 0 → hidden; >= region total → surveyed; in between → scanning with that many
    // regions revealed. Lets a golden show the unsurveyed / partial / full states
    // and the Solar badge without ticking the (paused) verify clock.
    v.set_function("set_survey",
        [this](const std::string& name, int regions_done)
        {
            const entity_id b = find_body(m_world, name);
            const auto it = m_world.bodies.find(b);
            if (it == m_world.bodies.end())
                return;
            survey_state& s = *seat_survey_slot(m_world, viewing_seat(m_world), b); // BL-1882: the viewer's
            const int total = survey_region_count(it->second.grid_width, it->second.grid_height);
            s.regions_total = total;
            s.regions_done  = std::clamp(regions_done, 0, total);
            s.ticks_remaining = 0;
            s.phase = (s.regions_done <= 0)     ? survey_phase::hidden
                    : (s.regions_done >= total) ? survey_phase::surveyed
                                                : survey_phase::scanning;
        });

    // Data accessor: return every population centre as a Lua array of
    // {body, x, y, scale, population, habitability} records, so a BL-069 script can
    // centre/select a centre's tile without hard-coding coordinates.
    // BL-1241 (structures baked): STAGE installations for the ground-bake
    // captures, bypassing placement rules, funds and the build queue — the
    // capture judges what the bake DRAWS for each depicted subject, and a
    // seed's own placement rules would otherwise decide which forms a script
    // can ever see. Verify-only by construction; a staged building is an
    // ordinary building_component (owned, stockpiled, in its corp's assets).
    //
    //   kind    "extraction" (detail = target resource name), "processing"
    //           (detail = recipe GROUP - the product building, e.g. "Steel Mill"; the first recipe
    //           in that group), "port", "launchpad", "logistics_hub",
    //           "military_base", "research_institute", "schooling", "university".
    //   rival   owned by the lowest-id non-player corporation, else the player.
    //   site    staged under construction (the scaffolding stamp).
    const auto stage_one = [this](entity_id tile, const std::string& kind,
                                  const std::string& detail, bool rival, bool site) -> entity_id {
        building_component bc{};
        bc.tile = tile;
        bc.workforce_assigned = 0.5f;
        if      (kind == "extraction")         bc.type = building_type::extraction_site;
        else if (kind == "processing")         bc.type = building_type::processing_facility;
        else if (kind == "port")               bc.type = building_type::port;
        else if (kind == "launchpad")          bc.type = building_type::launchpad;
        else if (kind == "logistics_hub")      bc.type = building_type::inland_logistics_hub;
        else if (kind == "military_base")      bc.type = building_type::military_base;
        else if (kind == "airbase")            bc.type = building_type::airbase; // BL-1450
        else if (kind == "missile_silo")       bc.type = building_type::missile_silo; // BL-1643
        else if (kind == "centre_works")       bc.type = building_type::centre_works; // BL-1776
        else if (kind == "research_institute") bc.type = building_type::research_institute;
        else if (kind == "schooling")          bc.type = building_type::schooling;
        else if (kind == "university")         bc.type = building_type::university;
        else if (kind == "railway_station")    bc.type = building_type::railway_station;
        else
            return null_entity;
        if (bc.type == building_type::extraction_site)
            bc.target_resource = resource_from_name(detail.empty() ? std::string("iron_ore") : detail);
        if (bc.type == building_type::processing_facility)
        {
            bc.recipe = m_registry.default_recipe_id();
            for (std::size_t i = 0; i < m_registry.recipe_count(); ++i)
                if (const recipe* rc = m_registry.get_recipe(static_cast<uint16_t>(i));
                    rc && rc->group == detail)
                {
                    bc.recipe = static_cast<uint16_t>(i);
                    break;
                }
        }
        bc.ticks_remaining = site ? 60 : 0;
        entity_id owner = viewing_seat(m_world);
        if (rival)
        {
            entity_id best = null_entity;
            for (const auto& [cid, cc] : m_world.nations) // BL-1407: a rival nation
                if (cid != viewing_seat(m_world) && (best == null_entity || cid < best))
                    best = cid;
            if (best != null_entity)
                owner = best;
        }
        const entity_id id = m_world.create_entity();
        m_world.buildings[id]  = bc;
        m_world.stockpiles[id] = stockpile_component{};
        // place_building's post-insert consequences, in its order
        // (world/construction.cpp): the urban transform for a non-extraction
        // type, market emergence on an instant completion, and the logistics
        // cache clear for an instantly-complete port / hub. Without them a
        // staged stack never urbanises and a staged port extends no reach —
        // the capture would judge a world the game cannot produce.
        if (bc.type != building_type::extraction_site)
            placement_rules::maybe_transform_to_urban(m_world, tile);
        if (bc.ticks_remaining <= 0)
            if (const auto tit = m_world.tiles.find(tile); tit != m_world.tiles.end())
                maybe_spawn_market(m_world, m_registry, tit->second.body, tile);
        if (building_affects_logistics(bc.type) && bc.ticks_remaining <= 0)
            invalidate_logistics_caches(m_world);
        if (auto cit = m_world.nations.find(owner); cit != m_world.nations.end())
            cit->second.state_assets.push_back(id);
        return id;
    };

    // One installation on the active body's tile (col, row). Returns the new
    // building's id, or 0 when the tile or kind is unknown.
    v.set_function("stage_building",
        [this, stage_one](int col, int row, const std::string& kind, sol::optional<std::string> detail,
                          sol::optional<sol::table> opts) -> unsigned {
            entity_id tile = null_entity;
            for (const auto& [tid, tc] : m_world.tiles)
                if (tc.body == m_ui.active_body && tc.grid_x == col && tc.grid_y == row)
                {
                    tile = tid;
                    break;
                }
            if (tile == null_entity)
                return 0u;
            const bool rival = opts ? opts->get_or("rival", false) : false;
            const bool site  = opts ? opts->get_or("site", false) : false;
            return static_cast<unsigned>(stage_one(tile, kind, detail.value_or(""), rival, site));
        });

    // BL-1791 (space playtest economy): a verify-only STAGING fixture that turns the
    // space fixtures' staged programme into one a player can run. On the player
    // nation: every Launchpad's boost banked to the cap; astronauts at the cap; the
    // first station fitted, through fit_station_module, with a Dock (edge), a Fuel
    // depot, Power, Habitation and Life support; every hull's design re-fitted to its
    // best researched drive and tanks (payload slots keep their item), and every
    // standing unit refitted the same way - Frigates at half tank so Refuel has work;
    // the space industry stood on admitted ground nearest the capital (propellant,
    // spacecraft assembly, refining, alloys, computers, steel); the home shelf of
    // their inputs and outputs stocked deep; the treasury floored at 20M. Returns
    // counts only.
    v.set_function("space_economy_fixture", [this, stage_one](sol::this_state ts) -> sol::table {
        sol::state_view lua(ts);
        sol::table out = lua.create_table();
        out["ok"] = false;
        const entity_id pn  = viewing_nation(m_world);
        const auto      nit = m_world.nations.find(pn);
        if (nit == m_world.nations.end())
            return out;
        nation_component& nc = nit->second;
        const space_asset_params sp{};
        const station_params     stp{};
        nc.treasury = std::max(nc.treasury, 2.0e7f);

        const auto bank_pads = [&]() {
            int pads = 0;
            for (const entity_id b : nc.state_assets)
                if (auto bit = m_world.buildings.find(b);
                    bit != m_world.buildings.end() && bit->second.type == building_type::launchpad)
                {
                    bit->second.boost   = sp.boost_cap;
                    bit->second.rockets = m_registry.rockets().pad_storage; // BL-1922
                    ++pads;
                }
            return pads;
        };
        bank_pads();
        nc.astronauts = std::max(1, astronaut_cap(m_world, stp, pn));

        // The station: the modules a working programme docks, refuels and crews with.
        int fitted = 0;
        for (auto& [sid, st] : m_world.stations)
        {
            if (st.owner != pn)
                continue;
            const station_module_kind kinds[] = {station_module_kind::dock, station_module_kind::fuel_depot,
                                                 station_module_kind::power, station_module_kind::habitation,
                                                 station_module_kind::life_support};
            for (const station_module_kind k : kinds)
            {
                const bool edge = k == station_module_kind::dock;
                const int  n    = static_cast<int>(st.slots.size());
                for (int s = 0; s < n; ++s)
                {
                    if (s == st.centre() || st.slots[static_cast<std::size_t>(s)] != null_entity
                        || (edge && !station_slot_on_edge(st.level, s)))
                        continue;
                    bank_pads();
                    if (fit_station_module(m_world, sp, stp, pn, sid, s, k).result == station_result::ok)
                        ++fitted;
                    break;
                }
            }
            break; // the first station only
        }
        out["modules"] = fitted;

        // Best researched drive and tanks per hull; payload slots keep their item.
        const auto& cat = space_item_catalogue();
        const auto open = [&](std::string_view key) { return key.empty() || nation_has_mechanic(m_world, pn, key); };
        const auto best_in = [&](space_hull h, space_unit_slot s, auto score) -> int {
            int best = -1;
            for (std::size_t i = 0; i < cat.size(); ++i)
                if (cat[i].slot == s && (cat[i].hull_mask & (1u << static_cast<unsigned>(h))) != 0 && open(cat[i].key)
                    && (best < 0 || score(cat[i]) > score(cat[static_cast<std::size_t>(best)])))
                    best = static_cast<int>(i);
            return best;
        };
        const auto refit = [&](space_hull h, space_design d) {
            const int drv = best_in(h, space_unit_slot::drive, [](const space_item& it) { return it.exhaust; });
            const int tnk = best_in(h, space_unit_slot::tanks, [](const space_item& it) { return it.tank; });
            if (drv >= 0) d[static_cast<std::size_t>(space_unit_slot::drive)] = static_cast<uint8_t>(drv);
            if (tnk >= 0) d[static_cast<std::size_t>(space_unit_slot::tanks)] = static_cast<uint8_t>(tnk);
            return d;
        };
        int designs = 0;
        // Found, never created: an empty design list is one the save reader refuses.
        std::map<uint8_t, space_design> no_designs;
        const auto dit = m_world.space_unit_designs.find(pn);
        for (auto& [hull_u8, d] : dit != m_world.space_unit_designs.end() ? dit->second : no_designs)
        {
            const space_design nd = refit(static_cast<space_hull>(hull_u8), d);
            if (evaluate_space_design(static_cast<space_hull>(hull_u8), nd).valid)
            {
                d = nd;
                ++designs;
            }
        }
        int units = 0;
        for (auto& [uid, u] : m_world.space_units)
        {
            if (u.owner != pn)
                continue;
            const space_design nd = refit(u.hull, u.design);
            const space_design_stats st = evaluate_space_design(u.hull, nd);
            if (!st.valid)
                continue;
            u.design      = nd;
            u.hull_points = st.hull_points;
            u.upkeep      = st.upkeep;
            u.propellant  = u.hull == space_hull::frigate ? st.tank * 0.5f : st.tank;
            ++units;
        }
        out["designs"] = designs;
        out["units"]   = units;

        // The space industry, on admitted ground nearest the capital.
        int plants = 0;
        const auto cit = m_world.tiles.find(nc.capital_tile);
        if (cit != m_world.tiles.end())
        {
            const entity_id body = cit->second.body;
            const int gw = m_world.bodies.at(body).grid_width;
            const int cx = cit->second.grid_x, cy = cit->second.grid_y;
            body_reach_field(m_world, body);
            std::vector<std::pair<int, entity_id>> ground;
            for (const auto& [tid, tc] : m_world.tiles)
            {
                if (tc.body != body)
                    continue;
                const auto tn = m_world.tile_to_nation.find(tid);
                if (tn == m_world.tile_to_nation.end() || tn->second != pn)
                    continue;
                int dx = std::abs(tc.grid_x - cx);
                dx = std::min(dx, gw - dx);
                ground.emplace_back(dx + std::abs(tc.grid_y - cy), tid);
            }
            std::sort(ground.begin(), ground.end());
            const std::pair<const char*, int> works[] = {
                {"Propellant Plant", 3}, {"Spacecraft Assembly Plant", 2}, {"Fuel Refinery", 2},
                {"Alloy Works", 1}, {"Computer Works", 1}, {"Steel Mill", 1}};
            for (const auto& [group, count] : works)
            {
                uint16_t rid = no_recipe;
                for (std::size_t i = 0; i < m_registry.recipe_count(); ++i)
                    if (const recipe* rc = m_registry.get_recipe(static_cast<uint16_t>(i)); rc && rc->group == group)
                    {
                        rid = static_cast<uint16_t>(i);
                        break;
                    }
                if (rid == no_recipe)
                    continue;
                int placed = 0;
                for (const auto& [dist, tid] : ground)
                {
                    if (placed >= count)
                        break;
                    if (!placement_rules::can_place_in_world(m_world, tid, building_type::processing_facility,
                                                             resource_type::iron_ore,
                                                             m_registry.construction().max_logistics_reach, pn,
                                                             m_registry.placement_gate_for(building_type::processing_facility, rid)))
                        continue;
                    if (const entity_id b = stage_one(tid, "processing", group, false, false); b != null_entity)
                    {
                        m_world.buildings.at(b).workforce_assigned = 1.0f;
                        ++placed;
                        ++plants;
                    }
                }
            }
        }
        out["plants"] = plants;

        // The home shelf: the plants' inputs deep, the space goods thin - a deep shelf
        // of propellant or components priced the plants out and they idled (2026-12-02).
        if (const auto mit = m_world.markets.find(space_home_market(m_world, pn)); mit != m_world.markets.end())
        {
            const std::pair<resource_type, float> stock[] = {
                {resource_type::propellant, 3000.0f}, {resource_type::spacecraft_components, 2000.0f}, // thin: the plants make them
                {resource_type::refined_fuel, 60000.0f}, {resource_type::petroleum, 60000.0f},
                {resource_type::alloys, 40000.0f}, {resource_type::computers, 40000.0f},
                {resource_type::steel, 40000.0f}, {resource_type::ree_alloy, 20000.0f},
                {resource_type::silicon, 20000.0f}, {resource_type::refined_copper, 20000.0f},
                {resource_type::machinery, 20000.0f}, {resource_type::water, 40000.0f},
                // BL-1818 (FRIGATE_ORDNANCE): a warship's armament is raised with ordnance (6 a
                // Kinetic interceptor, 8 an Orbital missile); the land army draws on it too.
                {resource_type::ordnance, 5000.0f}};
            for (const auto& [r, q] : stock)
            {
                const std::size_t i = static_cast<std::size_t>(r);
                mit->second.inventory[i] = std::max(mit->second.inventory[i], q);
                if (!(mit->second.price[i] > 0.0f))
                    mit->second.price[i] = mit->second.base_price[i] > 0.0f ? mit->second.base_price[i] : 100.0f;
            }
        }
        out["pads"] = bank_pads();
        out["astronauts"] = nc.astronauts;
        out["ok"] = true;
        return out;
    });
    // The pad bank alone, for after a run forward (BL-1791).
    v.set_function("bank_pads", [this]() -> int {
        const entity_id pn = viewing_nation(m_world);
        const auto nit = m_world.nations.find(pn);
        if (nit == m_world.nations.end())
            return 0;
        int pads = 0;
        for (const entity_id b : nit->second.state_assets)
            if (auto bit = m_world.buildings.find(b);
                bit != m_world.buildings.end() && bit->second.type == building_type::launchpad)
            {
                bit->second.boost   = space_asset_params{}.boost_cap;
                bit->second.rockets = m_registry.rockets().pad_storage; // BL-1922
                ++pads;
            }
        return pads;
    });

    // THE LOGISTICS LENS'S CHAIN FIXTURE (Ben, 2026-10-25: "a lens that shows each chain
    // link"). Stages, on the player nation's own ground on the active body, a chain
    // with every kind of link the lens draws: a logistics hub ON the capital (the
    // root); a RAIL LEG - track laid tile to tile over the nation's land from the
    // centre nearest the capital to a second centre 6-18 steps on, a railway station
    // at each end, and a hub beside the first station so it is tied to the capital;
    // and a SEA LEG - a port on the nation's coast nearest the capital (tied to it by
    // a hub's road reach) and a second port on the nation's coast the first one's sea
    // field reaches, 8 or more water steps away. A processing works stands on the far
    // station's and the far port's tiles, so each leg carries a request. C++ picks the
    // ground (verify-only staging, bypassing placement and funds, as stage_gallery
    // does); the script gets back POSITIONS only - where each piece stood - and which
    // parts staged.
    v.set_function("logistics_chain_fixture", [this, stage_one]() {
        sol::state& s = m_lua.state();
        sol::table out = s.create_table();
        out["ok"] = false;
        const entity_id pn = viewing_nation(m_world);
        const auto nit = m_world.nations.find(pn);
        if (nit == m_world.nations.end())
            return out;
        const entity_id cap = nit->second.capital_tile;
        const auto cit = m_world.tiles.find(cap);
        if (cit == m_world.tiles.end() || cit->second.body != m_ui.active_body)
            return out;
        const entity_id body = cit->second.body;
        const body_component& bc = m_world.bodies.at(body);
        const int gw = bc.grid_width, gh = bc.grid_height;
        const std::vector<entity_id> grid = body_tile_grid(m_world, body);
        const auto at = [&](int x, int y) -> entity_id {
            if (y < 0 || y >= gh || gw <= 0) return null_entity;
            const std::size_t i = static_cast<std::size_t>(y) * gw + static_cast<std::size_t>(((x % gw) + gw) % gw);
            return i < grid.size() ? grid[i] : null_entity;
        };
        const auto own_land = [&](entity_id t) {
            const auto tit = m_world.tiles.find(t);
            const auto tn  = m_world.tile_to_nation.find(t);
            return tit != m_world.tiles.end() && !is_water(tit->second.substrate)
                && tn != m_world.tile_to_nation.end() && tn->second == pn;
        };
        const auto card4 = [&](entity_id t) {
            const tile_component& tc = m_world.tiles.at(t);
            return std::array<entity_id, 4>{ at(tc.grid_x, tc.grid_y - 1), at(tc.grid_x + 1, tc.grid_y),
                                             at(tc.grid_x, tc.grid_y + 1), at(tc.grid_x - 1, tc.grid_y) };
        };
        const auto coastal = [&](entity_id t) {
            const tile_component& tc = m_world.tiles.at(t);
            for (int side = 0; side < 6; ++side)
            {
                const hex_neighbors::coord nb = hex_neighbors::neighbour(tc.grid_x, tc.grid_y, side);
                const entity_id n = at(nb.gx, nb.gy);
                if (n != null_entity && is_water(m_world.tiles.at(n).substrate))
                    return true;
            }
            return false;
        };
        // Steps over the nation's land from the capital (4-neighbour, the rail walk's grid).
        std::map<entity_id, int> dist{{cap, 0}};
        std::map<entity_id, entity_id> parent;
        std::vector<entity_id> q{cap};
        for (std::size_t h = 0; h < q.size(); ++h)
            for (const entity_id n : card4(q[h]))
                if (n != null_entity && !dist.count(n) && own_land(n))
                {
                    dist[n] = dist[q[h]] + 1;
                    parent[n] = q[h];
                    q.push_back(n);
                }
        const auto pos = [&](const char* key, entity_id t) {
            const tile_component& tc = m_world.tiles.at(t);
            out[std::string(key) + "_x"] = tc.grid_x;
            out[std::string(key) + "_y"] = tc.grid_y;
        };
        stage_one(cap, "logistics_hub", "", false, false);
        pos("capital", cap);

        // A run of hubs from the capital out to @p t along the walk above, one every
        // four steps, so whatever stands at @p t is tied to the capital by road.
        const auto tie_by_road = [&](entity_id t) {
            int k = 0;
            for (entity_id u = t; u != cap; u = parent.at(u))
                if (++k % 4 == 0)
                    stage_one(u, "logistics_hub", "", false, false);
        };

        // THE RAIL LEG: a station ON the capital (an anchor of the chain itself) and
        // track over the nation's land to a centre 6-18 steps on, with its station.
        entity_id b = null_entity;
        {
            std::vector<std::pair<int, entity_id>> centres;
            for (const auto& [pc, pt] : m_world.population_centre_tile)
                if (const auto d = dist.find(pt); d != dist.end() && d->second >= 6 && d->second <= 18)
                    centres.push_back({d->second, pt});
            std::sort(centres.begin(), centres.end());
            if (!centres.empty())
                b = centres.front().second;
        }
        const bool rail = b != null_entity;
        if (rail)
        {
            for (entity_id t = b;; t = parent.at(t))
            {
                m_world.rail_track[t] = pn;
                if (t == cap)
                    break;
            }
            stage_one(cap, "railway_station", "", false, false);
            stage_one(b, "railway_station", "", false, false);
            stage_one(b, "processing", "", false, false);
            pos("station_a", cap);
            pos("station_b", b);
        }
        out["rail"] = rail;

        // THE SEA LEG: the nation's coast nearest the capital (tied by a run of hubs),
        // then a coast of the nation that port's sea field reaches, well out.
        entity_id p1 = null_entity;
        for (const entity_id t : q) // the walk's order: nearest the capital first
            if (coastal(t) && t != cap)
            {
                p1 = t;
                break;
            }
        bool sea = false;
        if (p1 != null_entity)
        {
            const auto field = lp_sea_walk(m_world, body, {p1});
            entity_id p2 = null_entity;
            float best = 0.0f;
            for (const auto& [t, d] : field)
                if (d >= 8.0f && d <= 45.0f && own_land(t) && coastal(t) && t != p1
                    && (p2 == null_entity || d > best || (d == best && t < p2)))
                {
                    p2 = t;
                    best = d;
                }
            tie_by_road(p1);
            stage_one(p1, "port", "", false, false);
            stage_one(p1, "logistics_hub", "", false, false);
            pos("port_a", p1);
            if (p2 != null_entity)
            {
                const entity_id port_b = stage_one(p2, "port", "", false, false);
                stage_one(p2, "processing", "", false, false);
                pos("port_b", p2);
                // A port's points ride the LANES (lp_lane_walk), and a standing port lays
                // lanes to every port within 50 when it is built (LOGISTICS.md § 4b) - a
                // step staging bypasses, so it is taken here, as construction takes it.
                const port_lane_stats ls = lay_port_lanes(m_world, port_b);
                out["lanes_laid"] = ls.laid;
                sea = ls.laid > 0;
            }
        }
        out["sea"] = sea;
        invalidate_logistics_caches(m_world);
        m_ground.touch();
        out["ok"] = true;
        return out;
    });

    // THE LOGISTICS LENS'S UNCOVERED-ROAD FIXTURE (BL-1843; LENSES.md § Logistics lens: a
    // road no depot covers reads distinctly - the weakest link where every haul through it
    // loses its cut). Stages ONE processing works on a road tile of the player nation that
    // NO truck depot covers (the lens's own uncovered state, `lp_bonus` 0 on a road - read
    // off the lens, so it must be armed and drawn first), so a capture can frame the pale
    // stretch and the tile card can show a bill on an uncut route. C++ picks the tile, the
    // lowest raster index; the script gets back its POSITION only, as the chain fixture
    // returns its pieces'. Verify-only staging, behind --verify.
    v.set_function("logistics_shortage_fixture", [this, stage_one]() {
        sol::table out = m_lua.state().create_table();
        out["ok"] = false;
        const int gw = m_ui.lp_reaching_gw;
        const std::size_t n = std::min(m_ui.lp_on_road.size(), m_ui.lp_bonus.size());
        if (gw <= 0 || m_ui.active_body == null_entity)
            return out;
        const std::vector<entity_id>& grid = body_tile_grid(m_world, m_ui.active_body);
        for (std::size_t i = 0; i < n && i < grid.size(); ++i)
        {
            if (m_ui.lp_on_road[i] != 1 || m_ui.lp_bonus[i] != 0.0f)
                continue;
            const auto tit = m_world.tiles.find(grid[i]);
            if (tit == m_world.tiles.end() || is_water(tit->second.substrate))
                continue;
            if (stage_one(grid[i], "processing", "", false, false) == null_entity)
                continue;
            invalidate_logistics_caches(m_world);
            m_ground.touch();
            out["ok"] = true;
            out["x"]  = tit->second.grid_x;
            out["y"]  = tit->second.grid_y;
            return out;
        }
        return out;
    });

    // BL-1456: THE OFF-ROAD FIXTURE (LENSES.md § Logistics lens, "A unit off the road is
    // joined to it by a dashed line"). Moves the player's lowest-id unit on the active body
    // to the first own land tile (raster order) off its nation's roads whose nearest road
    // of the nation is 3-6 steps away (`unit_supply_draw_tile` over the lens's own test -
    // BL-1843: the nation's roads, no pool reach), and the next unit, if there is one, to
    // the first own land tile PAST its `lp_offroad_draw_steps` that still has a road of its
    // nation within the lens's 32-step display search - a near dash and a red one. Each
    // loses its order. Returns WHICH UNITS moved and whether each part staged - unit ids,
    // no position and no tile data; the script aims through `verify.units()`, which
    // already lists every unit's position. Verify-only staging, behind --verify.
    v.set_function("offroad_unit_fixture", [this]() {
        sol::table out = m_lua.state().create_table();
        out["ok"] = false;
        out["near"] = false;
        out["far"]  = false;
        const entity_id pn   = viewing_nation(m_world);
        const entity_id body = m_ui.active_body;
        if (pn == null_entity || m_world.bodies.find(body) == m_world.bodies.end())
            return out;
        std::vector<entity_id> mine;
        std::set<entity_id> foreign;
        for (const auto& [uid, u] : m_world.units)
        {
            const auto ut = m_world.tiles.find(u.position);
            if (u.count <= 0 || ut == m_world.tiles.end())
                continue;
            if (u.owner != pn)
                foreign.insert(u.position);
            else if (ut->second.body == body)
                mine.push_back(uid);
        }
        std::sort(mine.begin(), mine.end());
        if (mine.empty())
            return out;
        const std::function<bool(entity_id)> on_road = [this, pn](entity_id t) {
            const auto nit = m_world.tile_to_nation.find(t);
            if (nit == m_world.tile_to_nation.end() || nit->second != pn)
                return false;
            const auto tc = m_world.tiles.find(t);
            return tc != m_world.tiles.end() && tile_has_road(tc->second);
        };
        entity_id near_tile = null_entity, far_tile = null_entity;
        const std::vector<entity_id> grid = body_tile_grid(m_world, body);
        for (const entity_id t : grid)
        {
            if (near_tile != null_entity && (far_tile != null_entity || mine.size() < 2))
                break;
            const auto tit = m_world.tiles.find(t);
            const auto tn  = m_world.tile_to_nation.find(t);
            if (tit == m_world.tiles.end() || is_water(tit->second.substrate) || foreign.count(t) != 0
                || tn == m_world.tile_to_nation.end() || tn->second != pn)
                continue;
            int steps = -1;
            const entity_id paid = unit_supply_draw_tile(m_world, on_road, t, lp_offroad_draw_steps, &steps);
            if (paid != null_entity)
            {
                if (near_tile == null_entity && steps >= 3 && steps <= 6)
                    near_tile = t;
                continue;
            }
            if (far_tile == null_entity && mine.size() >= 2
                && unit_supply_draw_tile(m_world, on_road, t, 32, &steps) != null_entity)
                far_tile = t;
        }
        const auto move = [&](entity_id uid, entity_id t) {
            unit_component& u = m_world.units.at(uid);
            u.position = t;
            u.order    = movement_order{};
        };
        if (near_tile != null_entity)
        {
            move(mine[0], near_tile);
            out["near"]      = true;
            out["near_unit"] = static_cast<unsigned>(mine[0]);
        }
        if (far_tile != null_entity)
        {
            move(mine[1], far_tile);
            out["far"]      = true;
            out["far_unit"] = static_cast<unsigned>(mine[1]);
        }
        out["ok"] = near_tile != null_entity;
        return out;
    });

    // The whole roster at once, around the player's HQ on the active body: one
    // installation per procedural form (every extraction family, every recipe
    // group, every other placeable type), a construction site, a rival plant, a
    // four-stack tile, and the six population centres nearest the HQ stepped to
    // a settlement ladder (scale 1-5) plus one razed. C++ picks the ground
    // (unoccupied, revealed land, two tiles apart; the port on a coast), so no
    // tile data reaches Lua — the script gets back only where it staged:
    // { col, row } = the HQ anchor, { stack_col, stack_row } = the stacked tile,
    // staged = installations placed, centres = centres restaged.
    v.set_function("stage_gallery", [this, stage_one]() {
        sol::state& s = m_lua.state();
        sol::table out = s.create_table();
        out["staged"] = 0;
        const entity_id body = m_ui.active_body;
        const auto bit = m_world.bodies.find(body);
        if (bit == m_world.bodies.end())
            return out;
        const int gw = bit->second.grid_width, gh = bit->second.grid_height;
        if (gw <= 0 || gh <= 0)
            return out;
        const std::vector<entity_id>& grid = body_tile_grid(m_world, body);
        std::unordered_set<entity_id> occupied;
        for (const auto& [bid, bc] : m_world.buildings)
            occupied.insert(bc.tile);
        for (const auto& [cid, tid] : m_world.population_centre_tile)
            occupied.insert(tid);
        const auto water = [](const tile_component& t) {
            return t.substrate == terrain_substrate::ocean || t.substrate == terrain_substrate::coast
                || t.substrate == terrain_substrate::lake;
        };
        const auto tile_at = [&](int c, int r) -> const tile_component* {
            if (r < 0 || r >= gh || grid.size() < static_cast<std::size_t>(gw) * gh)
                return nullptr;
            const int cw = ((c % gw) + gw) % gw;
            const entity_id id = grid[static_cast<std::size_t>(r) * gw + cw];
            const auto it = m_world.tiles.find(id);
            return it == m_world.tiles.end() ? nullptr : &it->second;
        };
        // Anchor: the most continental population centre on the body — the one
        // with the most land in a 17 x 13 window (lowest id on a tie) — so the
        // roster stands on one landmass rather than scattered over islands.
        int ax = gw / 2, ay = gh / 2;
        {
            std::vector<std::pair<entity_id, entity_id>> centres(m_world.population_centre_tile.begin(),
                                                                 m_world.population_centre_tile.end());
            std::sort(centres.begin(), centres.end());
            int best = -1;
            for (const auto& [cid, tid] : centres)
            {
                const auto t = m_world.tiles.find(tid);
                if (t == m_world.tiles.end() || t->second.body != body)
                    continue;
                int land = 0;
                for (int dr = -6; dr <= 6; ++dr)
                    for (int dc = -8; dc <= 8; ++dc)
                        if (const tile_component* n = tile_at(t->second.grid_x + dc, t->second.grid_y + dr);
                            n && !water(*n))
                            ++land;
                if (land > best)
                {
                    best = land;
                    ax = t->second.grid_x;
                    ay = t->second.grid_y;
                }
            }
        }
        out["col"] = ax;
        out["row"] = ay;

        // Candidate sites, nearest first (deterministic order).
        struct cand { int d2, r, c; entity_id id; bool coast; };
        std::vector<cand> cands;
        for (int r = std::max(0, ay - 14); r <= std::min(gh - 1, ay + 14); ++r)
            for (int c = ax - 16; c <= ax + 16; ++c)
            {
                if (((c - ax) & 1) || ((r - ay) & 1))
                    continue; // two tiles apart, so each form reads alone
                const tile_component* t = tile_at(c, r);
                if (!t || water(*t))
                    continue;
                const int cw = ((c % gw) + gw) % gw;
                const entity_id id = grid[static_cast<std::size_t>(r) * gw + cw];
                if (occupied.count(id)
                    || !survey_tile_visible(seat_survey_of(m_world, viewing_seat(m_world), bit->first), gw, gh, cw, r))
                    continue;
                bool coast = false;
                for (int dr = -1; dr <= 1 && !coast; ++dr)
                    for (int dc = -1; dc <= 1; ++dc)
                        if (const tile_component* n = tile_at(c + dc, r + dr); n && water(*n))
                            coast = true;
                cands.push_back({ (c - ax) * (c - ax) + (r - ay) * (r - ay), r, cw, id, coast });
            }
        std::sort(cands.begin(), cands.end(), [](const cand& a, const cand& b) {
            return std::tie(a.d2, a.r, a.c) < std::tie(b.d2, b.r, b.c);
        });
        std::vector<bool> used(cands.size(), false);
        const auto take = [&](bool want_coast) -> const cand* {
            for (std::size_t i = 0; i < cands.size(); ++i)
                if (!used[i] && (!want_coast || cands[i].coast))
                {
                    used[i] = true;
                    return &cands[i];
                }
            return nullptr;
        };
        struct item { const char* kind; const char* detail; bool rival; bool site; };
        const item roster[] = {
            { "extraction", "iron_ore", false, false },   { "extraction", "stone", false, false },
            { "extraction", "petroleum", false, false },  { "extraction", "water", false, false },
            { "extraction", "timber", false, false },     { "extraction", "agricultural_produce", false, false },
            { "extraction", "coffee", false, false },     { "extraction", "peat", false, false },
            { "extraction", "furs", false, false },
            { "processing", "Steel Mill", false, false },          { "processing", "Charcoal Works", false, false },
            { "processing", "Sawmill", false, false }, { "processing", "Construction", false, false },
            { "processing", "Trade Goods Workshop", false, false },          { "processing", "Food Processor", false, false },
            { "processing", "Propellant Plant", false, false },         { "processing", "Fuel Refinery", false, false },
            { "processing", "Power Plant", false, false },       { "processing", "Computer Works", false, false },
            { "processing", "Machine Works", false, false },   { "processing", "Water Treatment Plant", false, false },
            { "launchpad", "", false, false },          { "logistics_hub", "", false, false },
            { "military_base", "", false, false },      { "research_institute", "", false, false },
            { "schooling", "", false, false },          { "university", "", false, false },
            { "processing", "Steel Mill", false, true },   // a construction site
            { "processing", "Fuel Refinery", true, false },        // a rival plant
        };
        int staged = 0;
        if (const cand* c = take(true))
            staged += stage_one(c->id, "port", "", false, false) != null_entity;
        for (const item& it : roster)
            if (const cand* c = take(false))
            {
                if (staged == 0 || !out["single_col"].valid())
                {
                    out["single_col"] = c->c; // a single-building tile: the click lands on the building
                    out["single_row"] = c->r;
                }
                staged += stage_one(c->id, it.kind, it.detail, it.rival, it.site) != null_entity;
            }
        // The stacked tile: four stacks, so the fourth proves it adds nothing.
        if (const cand* c = take(false))
        {
            staged += stage_one(c->id, "extraction", "iron_ore", false, false) != null_entity;
            staged += stage_one(c->id, "extraction", "iron_ore", false, false) != null_entity;
            staged += stage_one(c->id, "processing", "Steel Mill", false, false) != null_entity;
            staged += stage_one(c->id, "logistics_hub", "", false, false) != null_entity;
            staged += stage_one(c->id, "extraction", "coal", true, false) != null_entity;
            out["stack_col"] = c->c;
            out["stack_row"] = c->r;
        }
        out["staged"] = staged;

        // The settlement ladder: the six centres nearest the anchor.
        struct pc_d { int d2; entity_id id; };
        std::vector<pc_d> pcs;
        for (const auto& [cid, tid] : m_world.population_centre_tile)
        {
            const auto t = m_world.tiles.find(tid);
            if (t == m_world.tiles.end() || t->second.body != body)
                continue;
            int dx = std::abs(t->second.grid_x - ax);
            dx = std::min(dx, gw - dx);
            const int dy = t->second.grid_y - ay;
            pcs.push_back({ dx * dx + dy * dy, cid });
        }
        std::sort(pcs.begin(), pcs.end(), [](const pc_d& a, const pc_d& b) {
            return std::tie(a.d2, a.id) < std::tie(b.d2, b.id);
        });
        int centres = 0;
        for (std::size_t i = 0; i < pcs.size() && i < 6; ++i)
        {
            auto pit = m_world.population_centres.find(pcs[i].id);
            if (pit == m_world.population_centres.end())
                continue;
            pit->second.scale = i < 5 ? static_cast<int>(i) + 1 : 1;
            pit->second.razed = i == 5;
            ++centres;
        }
        out["centres"] = centres;
        return out;
    });

    // BL-1241: step an EXISTING population centre on the active body to a
    // settlement-ladder rung (scale 1-5) or raze it. The centre keeps its
    // entity, name and tile; only scale / razed move. False when no centre
    // stands on (col, row).
    v.set_function("stage_centre", [this](int col, int row, int scale, sol::optional<bool> razed) -> bool {
        for (auto& [cid, pc] : m_world.population_centres)
        {
            const auto tit = m_world.population_centre_tile.find(cid);
            if (tit == m_world.population_centre_tile.end())
                continue;
            const auto til = m_world.tiles.find(tit->second);
            if (til == m_world.tiles.end() || til->second.body != m_ui.active_body
                || til->second.grid_x != col || til->second.grid_y != row)
                continue;
            pc.scale = std::clamp(scale, 1, 5);
            pc.razed = razed.value_or(false);
            return true;
        }
        return false;
    });

    // BL-1241: the ground cache's bake counters and the source's installation
    // digest — a script steps the sim and checks that chunks re-bake only on
    // the days the installations (or the terrain) actually moved.
    v.set_function("ground_bake_counters", [this]() { // BL-1241 (renamed at merge: ground_stats is BL-1244's)
        sol::state& s = m_lua.state();
        sol::table t = s.create_table();
        const ground_layer::bake_stats& st = m_ground.bake_counters();
        t["far_bakes"]      = static_cast<double>(st.far_bakes);
        t["chunk_bakes"]    = static_cast<double>(st.chunk_bakes);
        t["chunk_rebakes"]  = static_cast<double>(st.chunk_rebakes);
        t["neigh_bakes"]    = static_cast<double>(st.neigh_bakes);
        t["chunk_patches"]  = static_cast<double>(st.chunk_patches);
        // The re-bake's cost (the Logistics lens's unpainted ground, 2026-10-25, reads it):
        // worker ms of every re-bake, and the pixels the windowed and whole ones baked.
        t["rebake_ms"]      = st.rebake_ms;
        t["patch_windows"]  = static_cast<double>(st.patch_windows);
        t["patch_px"]       = static_cast<double>(st.patch_px);
        t["rebake_px"]      = static_cast<double>(st.rebake_px);
        // BL-1259, the disk cache: loads are not bakes (chunk_bakes excludes them).
        t["chunk_loads"]    = static_cast<double>(st.chunk_loads);
        t["load_failures"]  = static_cast<double>(st.load_failures);
        t["load_skipped"]   = static_cast<double>(st.load_skipped);
        t["chunk_writes"]   = static_cast<double>(st.chunk_writes);
        t["write_skipped"]  = static_cast<double>(st.write_skipped);
        t["write_failures"] = static_cast<double>(st.write_failures);
        t["spills"]         = static_cast<double>(st.spills);
        t["load_ms"]        = st.load_ms;
        t["load_read_ms"]   = st.load_read_ms;
        // A string: a 64-bit digest does not survive a Lua number.
        char buf[24];
        std::snprintf(buf, sizeof buf, "%016llx",
                      static_cast<unsigned long long>(m_ground.installation_digest()));
        t["installations"] = std::string(buf);
        t["buildings"]     = static_cast<double>(m_world.buildings.size());
        return t;
    });

    // BL-1241 / F34: the per-chunk view of the same question. One row per
    // READY chunk of the active tier, plus the far page (tier -1, key 0):
    //   { tier, key, bakes, installations, region }
    // `bakes` counts uploads into that chunk slot; `installations` and `region`
    // are the installation hash and the full content hash over the chunk's OWN
    // window, against the current source (hex strings: a 64-bit hash does not
    // survive a Lua number). A script diffs these day to day — a chunk whose
    // bake count moved must have had one of its own hashes move. Verify-only;
    // hashes, never tile data.
    v.set_function("ground_chunk_probe", [this]() {
        sol::state& s = m_lua.state();
        sol::table out = s.create_table();
        int i = 0;
        for (const ground_layer::chunk_probe& p : m_ground.probe_chunks())
        {
            sol::table r = s.create_table();
            char ib[24], rb[24];
            std::snprintf(ib, sizeof ib, "%016llx", static_cast<unsigned long long>(p.installation_hash));
            std::snprintf(rb, sizeof rb, "%016llx", static_cast<unsigned long long>(p.region_hash));
            r["tier"]          = p.tier;
            r["key"]           = static_cast<double>(p.key);
            r["bakes"]         = static_cast<double>(p.bakes);
            r["installations"] = std::string(ib);
            r["region"]        = std::string(rb);
            out[++i] = r;
        }
        return out;
    });

    v.set_function("population_centres", [this]() {
        sol::state& s = m_lua.state();
        sol::table  out = s.create_table();
        int idx = 0;
        for (const auto& [cid, pc] : m_world.population_centres)
        {
            const auto tit = m_world.population_centre_tile.find(cid);
            if (tit == m_world.population_centre_tile.end()) continue;
            const auto tile_it = m_world.tiles.find(tit->second);
            if (tile_it == m_world.tiles.end()) continue;
            sol::table rec = s.create_table();
            rec["body"]         = static_cast<unsigned>(tile_it->second.body);
            rec["x"]            = tile_it->second.grid_x;
            rec["y"]            = tile_it->second.grid_y;
            rec["scale"]        = pc.scale;
            rec["population"]   = pc.population;
            rec["habitability"] = pc.habitability;
            // The capital star (Ben, 2026-10-25): whether this centre stands on a
            // nation's capital tile, and whether that nation is the player's - public
            // facts about a city, so a capture can aim at the star.
            bool capital = false, player_capital = false;
            const entity_id pn = viewing_nation(m_world);
            for (const auto& [nid, nc] : m_world.nations)
                if (nc.capital_tile == tit->second)
                {
                    capital = true;
                    player_capital = player_capital || nid == pn;
                }
            rec["capital"]        = capital;
            rec["player_capital"] = player_capital;
            out[++idx]          = rec;
        }
        return out;
    });

    int script_errors = 0;
    for (const std::string& script_path : scripts)
    {
        SDL_PumpEvents(); // heartbeat between scripts (see the run header above)

        // Re-assert the fixed capture size: a menu/wizard script re-enters the
        // interactive sizing path (measured: one resize mid-batch left 69
        // goldens blessed at 1720x1080), and the batch must hand every script
        // the 1280x720 the goldens standardise on. Hidden stays hidden.
        SDL_SetWindowSize(m_window, verify_w, verify_h);
        SDL_SyncWindow(m_window);
        // Every script sees the state a solo run gives it: pristine world and
        // ui, the in-game screen (a menu script re-enters via verify.show_menu
        // and must not strand its successor there), and a clean overflow
        // ledger. What this deliberately does NOT reset is the shared Lua
        // state: a script's leaked GLOBAL survives into the next script.
        // Accepted — the committed scripts use locals — and lib.lua is
        // reloaded each iteration so the helper globals a script might clobber
        // come back.
        // A cold ImGui context per script. ImGui derives per-window layout
        // (scrollbar visibility, sizes) from the PREVIOUS frame, and solo runs
        // bless every golden on cold frame-1 windows — a warm window carries
        // the prior script's content shape into this script's first capture.
        // Measured: with everything else proven identical (per-tick state_hash,
        // the full comms message list), the retired comms child still rendered with the
        // previous script's scrollbar/wrap, diffing 1.2% against its solo
        // golden. Rebuilding the context reproduces frame-1 conditions exactly;
        // the font-atlas rebuild it costs is milliseconds against the ~38 s
        // generation this mode exists to amortise.
        ImGui_ImplSDLRenderer3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        ImGui::CreateContext(); // the chrome theme comes from apply_ui_scale below
        ImGui_ImplSDL3_InitForSDLRenderer(m_window, m_renderer);
        ImGui_ImplSDLRenderer3_Init(m_renderer);
        // BL-1495: every script starts at 12 px, the smallest fit, so a check holds
        // whatever the capture window's height; ui_scale_step(n) moves it.
        m_ui_scale_override_px = 12.0f;
        m_ui_font_px = 0.0f; // fresh context: rebuild the atlas
        apply_ui_scale();
        ui::set_overflow_recording(true);

        // Restore via copy-construct + move-assign, NOT plain copy-assign.
        // operator= into a container that a previous script's ticks have grown
        // keeps the grown bucket count, and unordered_map iteration order can
        // depend on bucket count — belt-and-braces beside the context reset
        // above; a fresh copy's storage derives from the pristine contents
        // alone, and the move replaces the old storage wholesale.
        {
            world fresh_world = pristine_world;
            m_world = std::move(fresh_world);
            ui_state fresh_ui = pristine_ui;
            m_ui = std::move(fresh_ui);
        }
        m_screen = app_screen::in_game;
        reset_verify_transients();
        ui::reset_site_finder(); // the last script's grid and caches name the old world's tiles
        set_kit_research_waived_for_harness(false); // a script's waive never outlives it
        ui::clear_overflows();

        // Goldens live in a "golden" directory beside each verify script, so
        // running against the source script path (the skill's iteration mode)
        // reads/writes the committed source tree, not a stale build copy.
        m_golden_dir = (std::filesystem::path{script_path}.parent_path() / "golden").string();

        const int failures_before = m_verify_failures;
        const int golden_before   = m_verify_golden_failures;

        // BL-714 / NR-695 — A STALL MUST BE ONE RED ROW, NOT A DEAD SUITE.
        //
        // `overflow_tile_v2` swept the History ledger's TILES view, which draws a
        // row per tile on the body. It burned CPU, collapsed memory, and STARVED
        // NINE SCRIPTS BEHIND IT — so a single runaway check cost the whole pass,
        // and the pass reported nothing about the nine it never reached. BL-423
        // already decided a batch does not abort on one broken script; a script
        // that never returns was simply outside that promise.
        //
        // A count hook fires between Lua instructions, so it interrupts a runaway
        // LOOP — which is the shape this defect took. It cannot interrupt a single
        // long C++ call (one enormous verify.capture()), and that limit is stated
        // rather than papered over: the watchdog shortens a stall from unbounded to
        // one capture, not to zero.
        //
        // WALL CLOCK IN A DETERMINISTIC HARNESS, deliberately. The budget is a
        // BACKSTOP, not a performance assertion: it sits far above any legitimate
        // script (the widest committed check, text_overflow_floor, runs ~60 captures
        // well inside it), so tripping it means a genuine runaway rather than a slow
        // machine. Nothing the scripts assert reads this clock, so a pass/fail
        // verdict stays reproducible.
        struct script_watchdog
        {
            std::chrono::steady_clock::time_point start;
            double budget_s;
        };
        static script_watchdog s_watchdog;
        s_watchdog.start    = std::chrono::steady_clock::now();
        s_watchdog.budget_s = m_verify_script_budget_s;

        lua_State* const LS = m_lua.state().lua_state();
        lua_sethook(LS, [](lua_State* ls, lua_Debug*) {
            const double elapsed = std::chrono::duration<double>(
                std::chrono::steady_clock::now() - s_watchdog.start).count();
            if (elapsed > s_watchdog.budget_s)
            {
                lua_sethook(ls, nullptr, 0, 0); // do not re-trip while unwinding
                // Pre-formatted, then passed as "%s": Lua's own lua_pushfstring
                // accepts only a small format set and rejects a precision like
                // "%.0f" outright — which turned the watchdog's first real trip into
                // "invalid option '%.' to 'lua_pushfstring'" instead of the reason.
                char msg[400];
                std::snprintf(msg, sizeof msg,
                              "verify watchdog: script exceeded its %.0f s wall-clock budget "
                              "(BL-714/NR-695). A check that never returns starves every script "
                              "behind it, so this is a red row rather than a hung suite. Narrow "
                              "the sweep, or raise the budget with --verify-budget <seconds>.",
                              s_watchdog.budget_s);
                luaL_error(ls, "%s", msg);
            }
        }, LUA_MASKCOUNT, 100000);
        struct hook_guard
        {
            lua_State* ls;
            ~hook_guard() { lua_sethook(ls, nullptr, 0, 0); }
        } guard{LS};

        try
        {
            // Auto-load the helper library (scripts/verify/lib.lua) from the
            // script's own directory before running it, so scripts get the
            // high-level helpers (sweep_overlays, tour_buildings, frame_tile)
            // without a `require` (the package lib is not opened).
            namespace fs = std::filesystem;
            const fs::path script{script_path};
            const fs::path lib = script.parent_path() / "lib.lua";
            if (fs::exists(lib) &&
                fs::weakly_canonical(lib) != fs::weakly_canonical(script))
                m_lua.load(lib.string());

            m_lua.load(script_path);
        }
        catch (const std::exception& e)
        {
            // A batch does not abort on one broken script (BL-423 R3): count
            // it, say so, and keep going — the remaining 78 checks are exactly
            // as informative as they were before this one broke.
            SDL_Log("verify script FAILED: %s: %s", script_path.c_str(), e.what());
            ++script_errors;
            continue;
        }
        // BL-1381 — NAME WHAT FAILED. This line and the summary below both read a
        // counter that totals golden diffs AND script assertions, and both called
        // every one of them a golden failure. Thirteen failed assertions printed as
        // thirteen golden diffs, and two readers in one day took that as a re-bless
        // question that did not exist. The counts are separated, so a red row says
        // whether to look at an image or at a check.
        SDL_Log("verify: %s — %d failure(s): %d golden diff(s), %d assertion(s)",
                script_path.c_str(), m_verify_failures - failures_before,
                m_verify_golden_failures - golden_before,
                (m_verify_failures - failures_before)
                    - (m_verify_golden_failures - golden_before));
    }

    // Non-zero exit if any capture failed its golden diff, any assertion failed, or
    // any script threw,
    // so the harness/skill reads an advisory PASS/FAIL off the process result
    // as well as the logs.
    if (m_verify_failures > 0 || script_errors > 0)
    {
        SDL_Log("verify: %d failure(s) — %d capture(s) failed golden diff, "
                "%d assertion(s) failed — and %d script error(s)",
                m_verify_failures, m_verify_golden_failures,
                m_verify_failures - m_verify_golden_failures, script_errors);
        return 1;
    }
    return 0;
}
