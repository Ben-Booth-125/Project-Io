#include "app.hpp"
#include "core/viewer.hpp" // BL-1899: the viewing nation (app-side)
#include "audio/ui_cues.hpp" // SOUND.md: refused presses

#include "png_writer.hpp"
#include "gpu_effects.hpp" // BL-1655: the fragment-shader seam
#include <cstdlib> // std::_Exit: quitting mid-build
#include "save_game.hpp" // BL-536 quick save / quick load
#include "session_history.hpp" // step_economy's post-step presentation (BL-361)

#include <imgui.h>
#include <imgui_internal.h> // BL-1495: the queued pointer events the draw scale rewrites
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>
#include <SDL3/SDL.h>

#include "ui/army_group_ui.hpp"   // BL-1737: select_army_group after a reshaping press
#include "world/army_groups.hpp" // BL-1737: army_group_name
#include "ui/chrome_frame.hpp"     // BL-1780: verify-only frame specimens
#include "ui/hover_card.hpp"       // frame_imgui_tooltips: every tooltip in the card form
#include "ui/construction_sites.hpp"
#include "ui/body_surface_canvas.hpp"
#include "ui/rail_tool.hpp" // BL-1255: rail_player_nation for the Rail group presses
#include "ui/canvas_command.hpp"
#include "ui/charts.hpp"
#include "ui/circumplanetary_canvas.hpp"
#include "ui/construction_panel.hpp"
#include "ui/generation_wait.hpp" // BL-1072: the one wait surface
#include "ui/detail_level.hpp" // the drill-through fold idiom (BL-214)
#include "ui/balance_ledger.hpp"
#include "ui/corporation_dashboard.hpp" // nav slot 1, the four roll-ups (BL-248)
#include "ui/convoys_ledger.hpp"
#include "ui/military_ledger.hpp"
#include "ui/rocket_panel.hpp"  // BL-1925: note_rocket_losses
#include "ui/battle_viewer.hpp" // BL-1750: the battle viewer popup, and the dispatches it reads
#include "ui/diplomacy_ledger.hpp"
#include "ui/space_ledger.hpp"
#include "world/space_command.hpp" // apply_space_command — the Space ledger's presses
#include "ui/unit_art.hpp"        // the unit designer's class art, loaded once
#include "ui/space_globe.hpp"      // BL-1809: the space rungs' globes, released at teardown
#include "ui/unit_designer.hpp"   // the full-canvas unit designer
#include "ui/space_design_canvas.hpp" // BL-1799: the full-canvas space design canvas
#include "ui/wing_card.hpp"       // BL-1450: reset_wing_ui beside reset_unit_designer
#include "ui/ship_card.hpp"       // BL-1534: reset_ship_ui, ship_order_answer
#include "ui/missile_panel.hpp"   // BL-1431: missile_order_answer
#include "world/sea_combat.hpp"   // BL-1534: ship_crew, for the hire's refusal
#include "world/carried_supplies.hpp" // BL-1679: unit_out_of_fuel, a refused march's reason
#include "ui/market_ledger.hpp"
#include "ui/fonts.hpp"
#include "ui/style.hpp"          // BL-1781: the minimap chrome tokens
#include "ui/ui_scale.hpp"
#include "ui/generation_charts.hpp" // the shared chain-stage charts (BL-211)
#include "ui/decision_feed.hpp"     // the AI decision feed (BL-407)
#include "ui/generation_ledger.hpp" // the generation tuning ledger (BL-303)
#include "ui/generation_preview.hpp" // the wizard's painted right pane
#include "ui/format.hpp"
#include "ui/frame_stats.hpp" // frame-budget HUD (BL-249, v0.1.0 quality audit)
#include "ui/alerts.hpp"
#include "ui/pinned_panel.hpp" // the pinned-items watch list and front pins (BL-1603)
#include "ui/header_panel.hpp"
#include "ui/foldout_column.hpp" // shell_column_width — permanent left shell column (BL-122)
#include "ui/shell_metrics.hpp"  // the shell's rect algebra, one owner (BL-216)
#include "ui/nav_pane.hpp"
#include "ui/overlay.hpp"
#include "ui/presentation.hpp"
#include "ui/profile_panel.hpp"
#include "ui/selection.hpp"
#include "ui/selection_card.hpp"
#include "ui/selection_panel.hpp"
#include "ui/solar_system_canvas.hpp"
#include "ui/star_map_view.hpp"
#include "ui/tech_tree_panel.hpp"
#include "ui/time_panel.hpp" // time panel + system menu, extracted from render() (BL-361)
#include "ui/text_fit.hpp" // overflow ledger + verify.clipping bindings (BL-215)
#include "ui/tile_inspector.hpp"
#include "ui/view_nav.hpp"
#include "world/budget_system.hpp"
#include "world/nation_step.hpp"
#include "world/nation_tech.hpp" // goods_known_to (Ben, 2026-12-13)
#include "world/market_found.hpp" // unprice_retired_goods (Ben, 2026-12-24)
#include "world/construction.hpp"
#include "world/corp_ai.hpp"
#include "world/stance.hpp" // BL-1459: is_hostile, for the declare-and-attack
#include "world/war.hpp" // BL-1459: the declare-and-attack opens a war
#include "world/corporation_generation.hpp"
#include "world/history_log.hpp"
#include "world/placement_rules.hpp"
#include "world/survey_system.hpp"
#include "world/hard_coded_world.hpp"
#include "world/landscape_search.hpp"
#include "world/stockpile_budget.hpp" // BL-1042: the new-game charter budget

#include <chrono> // poll_wizard_surface's zero-wait future probe
#include <thread> // join_workers' wait (BL-1108)
#include "world/logistics.hpp"
#include "world/spawn_seat.hpp" // BL-1879: release_extra_seats
#include "world/market_clearing.hpp"
#include "world/orbital_system.hpp"
#include "world/resource_names.hpp" // BL-652: name the good in the unpriced-basket warning
#include "world/supply_system.hpp"
#include "world/trade.hpp"          // trade_crosses_bodies
#include "world/recruits.hpp" // BL-1463: a refused Raise names the recruit pool

#include <algorithm>
#include <future>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib> // std::getenv: IO_PLAY_LOG
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <unordered_map>
#include <vector>

static constexpr int window_w = 1720;
static constexpr int window_h = 1080;

// BL-1679 (MILITARY.md § Carried supplies): was a march refused (rejected_state) because the
// unit's tank is empty? `march_check` reads refitting, a retreat and the surf before the
// fuel, so this names the empty tank only when none of those refused it first.
static bool march_refused_for_fuel(const world& w, entity_id unit)
{
    const auto it = w.units.find(unit);
    if (it == w.units.end())
        return false;
    const unit_component& u = it->second;
    return unit_out_of_fuel(u) && !unit_refitting(u) && !u.order.retreat
        && u.landing_ship == null_entity;
}

// The play log's names for the two direct doors' results (core/play_log.hpp):
// the enumerator's own spelling, so a refusal reads the same in every log.
static const char* construction_result_name(construction_result r)
{
    switch (r)
    {
        case construction_result::placed:                 return "applied";
        case construction_result::invalid_tile:           return "invalid_tile";
        case construction_result::out_of_range:           return "out_of_range";
        case construction_result::insufficient_funds:     return "insufficient_funds";
        case construction_result::no_corp:                return "no_corp";
        case construction_result::no_tile:                return "no_tile";
        case construction_result::slot_occupied:          return "slot_occupied";
        case construction_result::insufficient_materials: return "insufficient_materials";
        case construction_result::tech_locked:            return "tech_locked";
        case construction_result::era_locked:             return "era_locked";
        case construction_result::wrong_air:              return "wrong_air";
        case construction_result::needs_road:             return "needs_road";
        case construction_result::foreign_ground:         return "foreign_ground";
        case construction_result::site_busy:              return "site_busy";
        case construction_result::queued:                 return "queued";
    }
    return "result?";
}

// ---------------------------------------------------------------------------
// Unified key-binding table (BL-062).
// Every keyboard shortcut is defined once here.  handle_key_down loops over
// this table and routes through dispatch_action, so the F1 help overlay is
// generated from the same table and can never drift.  F12 is excluded because
// it needs the renderer and is handled first in handle_key_down.
// ---------------------------------------------------------------------------
struct key_binding
{
    SDL_Scancode       scancode;
    bool               shift;    ///< true = requires Shift modifier
    ui::canvas_command cmd;
    const char*        label;    ///< Human-readable action name (F1 overlay)
    const char*        key_name; ///< Human-readable key string (F1 overlay)
};

static const std::array<key_binding, 24> s_bindings = {{
    // Canvas navigation
    {SDL_SCANCODE_RETURN,       false, ui::canvas_command::descend,      "Descend rung",      "Enter"},
    {SDL_SCANCODE_BACKSPACE,    false, ui::canvas_command::ascend,       "Ascend rung",       "Backspace"},
    {SDL_SCANCODE_RIGHTBRACKET, false, ui::canvas_command::body_next,    "Next body",         "]"},
    {SDL_SCANCODE_LEFTBRACKET,  false, ui::canvas_command::body_prev,    "Previous body",     "["},
    {SDL_SCANCODE_LEFT,         false, ui::canvas_command::pan_left,     "Pan left",          "←"},
    {SDL_SCANCODE_RIGHT,        false, ui::canvas_command::pan_right,    "Pan right",         "→"},
    {SDL_SCANCODE_UP,           false, ui::canvas_command::pan_up,       "Pan up",            "↑"},
    {SDL_SCANCODE_DOWN,         false, ui::canvas_command::pan_down,     "Pan down",          "↓"},
    {SDL_SCANCODE_EQUALS,       false, ui::canvas_command::zoom_in,      "Zoom in",           "="},
    {SDL_SCANCODE_MINUS,        false, ui::canvas_command::zoom_out,     "Zoom out",          "-"},
    // Lens
    {SDL_SCANCODE_L,            false, ui::canvas_command::lens_next,    "Next lens",         "L"},
    {SDL_SCANCODE_L,            true,  ui::canvas_command::lens_prev,    "Previous lens",     "Shift+L"},
    {SDL_SCANCODE_0,            false, ui::canvas_command::lens_clear,   "Clear lens",        "0"},
    // Time controls
    {SDL_SCANCODE_SPACE,        false, ui::canvas_command::pause_toggle, "Pause / Resume",    "Space"},
    {SDL_SCANCODE_1,            false, ui::canvas_command::speed_1,      "Speed I  (0.25×)",  "1"},
    {SDL_SCANCODE_2,            false, ui::canvas_command::speed_2,      "Speed II (1×)",     "2"},
    {SDL_SCANCODE_3,            false, ui::canvas_command::speed_3,      "Speed III (5×)",    "3"},
    {SDL_SCANCODE_4,            false, ui::canvas_command::speed_4,      "Speed IV (10×)",    "4"},
    {SDL_SCANCODE_5,            false, ui::canvas_command::speed_5,      "Speed V  (16×)",    "5"},
    // UI
    {SDL_SCANCODE_F5,           false, ui::canvas_command::quick_save,   "Quick save",        "F5"},
    {SDL_SCANCODE_F6,           false, ui::canvas_command::quick_load,   "Quick load",        "F6"},
    {SDL_SCANCODE_F1,           false, ui::canvas_command::help_toggle,  "Key bindings",      "F1"},
    {SDL_SCANCODE_F9,           false, ui::canvas_command::tech_tree_toggle, "Research",         "F9"},
    {SDL_SCANCODE_F10,          false, ui::canvas_command::options_toggle, "Options",         "F10"},
}};

// main.cpp declares `app a;` as a local, so the whole object lives on the main
// thread's 1 MB stack. BL-305's carve sink put ~92 KB of atomics inside it
// (312 x 145 int16 owners), which is fine but is the kind of growth that ends
// in a stack overflow at startup rather than a compile error. Half the stack is
// the bar; if this ever trips, heap-allocate the sink rather than raising it.
//
// THIS BAR IS LOOSER THAN THE REAL BUDGET, measured 2026-09-09 (BL-860). `main`
// declares `app a;` in SIX separate scopes, and MSVC in Debug does not overlap
// the frames of sibling scopes — so every byte here is charged to the 1 MB stack
// six times over. A second inline `generation_progress` (66,080 bytes) took
// `sizeof(app)` from 152,728 to 218,808 and the process died at startup with
// 0xC00000FD, having printed nothing, while this assert stayed green. The repair
// was the one the paragraph above prescribes — the wizard's progress blocks moved
// to the heap (app.hpp, m_wiz_history_progress) — but the assert is left as it
// stands rather than re-derived from a `main` this file cannot see. Read it as a
// smoke alarm, not a budget: the true ceiling is nearer 1 MB / 6.
static_assert(sizeof(app) < 512u * 1024u,
              "app is approaching the main thread's stack budget");

// BL-1642 (monthly tick): the app clock and the world-side calendar mirror must agree.
static_assert(sim_loop::econ_tick_days == k_econ_tick_days,
              "sim_loop::econ_tick_days and k_econ_tick_days (components.hpp) must match");

app::app()
{
    if (!SDL_Init(SDL_INIT_VIDEO))
        throw std::runtime_error(std::string("SDL_Init failed: ") + SDL_GetError());

    m_window   = SDL_CreateWindow("Project Io", window_w, window_h, SDL_WINDOW_RESIZABLE);

    // BL-215 display contract: the smallest supported display is 1280x720 at UI
    // scale 1.0x (DEVELOPMENT_PRACTICES.md § Display environment). Below it the
    // shell fails soft (zero-width Selection band, header early-out), so the OS
    // is told not to go there. The UI fits the window (apply_ui_scale), so the floor
    // is the layout at its smallest font: 960x540 at 12 px.
    SDL_SetWindowMinimumSize(m_window, 960, 540);

    // Dev-machine preference (2026-07-06): Ben runs a two-monitor setup and wants
    // the game on the secondary display, keeping the primary free. Pick the first
    // enumerated display that is NOT the primary (SDL_WINDOWPOS_CENTERED_DISPLAY
    // didn't reliably land on the physical second monitor - Windows' monitor
    // numbering doesn't necessarily match SDL's enumeration order) and place the
    // window at that display's bounds origin directly. No-op on one monitor.
    {
        int display_count = 0;
        SDL_DisplayID* displays = SDL_GetDisplays(&display_count);
        const SDL_DisplayID primary = SDL_GetPrimaryDisplay();
        if (displays)
        {
            for (int i = 0; i < display_count; ++i)
            {
                if (displays[i] == primary)
                    continue;
                SDL_Rect bounds{};
                if (SDL_GetDisplayBounds(displays[i], &bounds))
                    SDL_SetWindowPosition(m_window, bounds.x + 40, bounds.y + 40);
                break;
            }
        }
        SDL_free(displays);
    }

    // BL-1655 (shader seam): SDL's GPU renderer, which can run Io's fragment shaders
    // (gpu_effects) and the 3D ground. `--verify` runs it too (BL-1671 (flat ground
    // retired)): the planetary canvas draws only the 3D ground, so a capture on any other
    // renderer would hold no ground at all. IO_NO_GPU_RENDERER opts out. A GPU renderer
    // that cannot be made falls back to SDL's default choice, where the canvas says it
    // needs a GPU device and every other shader pass draws its no-shader path.
    {
        const char* no_gpu = SDL_getenv("IO_NO_GPU_RENDERER");
        if (!(no_gpu && *no_gpu && *no_gpu != '0'))
        {
            const SDL_PropertiesID props = SDL_CreateProperties();
            SDL_SetPointerProperty(props, SDL_PROP_RENDERER_CREATE_WINDOW_POINTER, m_window);
            SDL_SetStringProperty(props, SDL_PROP_RENDERER_CREATE_NAME_STRING, "gpu");
            SDL_SetBooleanProperty(props, SDL_PROP_RENDERER_CREATE_GPU_SHADERS_DXIL_BOOLEAN, true);
            m_renderer = SDL_CreateRendererWithProperties(props);
            SDL_DestroyProperties(props);
            if (!m_renderer)
                SDL_Log("GPU renderer unavailable (%s) - using SDL's default", SDL_GetError());
        }
        if (!m_renderer)
            m_renderer = SDL_CreateRenderer(m_window, nullptr);
        SDL_Log("Renderer: %s", SDL_GetRendererName(m_renderer));
    }
    SDL_SetRenderVSync(m_renderer, 1);
    gfx::init(m_renderer);
    // THE 3D GROUND (RENDERING.md § The 3D ground, Ben 2026-11-16): the canvas ground is
    // the lit heightmesh, so the bake is taken straight down, installations stand as
    // geometry, not paint, and the land lift is applied at draw by the 3D pass. Set here,
    // before either path forks, so --verify bakes exactly the ground the player sees.
    m_ground.params.flat_master = true;
    m_ground.params.standing    = false;
    m_ground.params.glint_strength = 0.0f;  // the 3D pass lights its water, and moves it ...
    m_ground.params.rapids_strength = 0.0f; // ... and breaks it white where it falls
    m_ground.set_lift_at_draw(true);

    // Record the display environment on startup so the runtime resolution is on the
    // log. Verify captures render at the fixed verify_w×verify_h (run_verify resizes
    // the window); the interactive window is resizable and the desktop may be far
    // larger, so UI chrome must stay
    // resolution-robust (BL-093 sized the Selection element to its content for this
    // reason). See docs/development/DEVELOPMENT_PRACTICES.md § Display environment.
    {
        int win_w = 0, win_h = 0;
        SDL_GetWindowSize(m_window, &win_w, &win_h);
        const SDL_DisplayMode* dm = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
        SDL_Log("Display: window %dx%d, desktop %dx%d @ %.0fHz, content-scale %.2f",
                win_w, win_h,
                dm ? dm->w : 0, dm ? dm->h : 0,
                dm ? static_cast<double>(dm->refresh_rate) : 0.0,
                static_cast<double>(SDL_GetWindowDisplayScale(m_window)));
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    // No StyleColorsDark here (BL-1779): apply_ui_scale() below builds the style from
    // the chrome tokens (ui::apply_chrome_theme).
    ImGui_ImplSDL3_InitForSDLRenderer(m_window, m_renderer);
    ImGui_ImplSDLRenderer3_Init(m_renderer);

    // Load the UI font with oversampling so on-canvas labels stay crisp at the
    // fractional positions moving bodies produce. The renderer backend uploads
    // the atlas on the first NewFrame.
    // BL-1495: the font, ImGui's style and ui::px at one factor, fitted to the window
    // height. run() re-applies it once options.cfg has sized the window.
    apply_ui_scale();

    // The unit designer's class art (assets/units/, military.md § The designer).
    ui::unit_art_load(m_renderer);

#ifndef NDEBUG
    // BL-215: the text-overflow ledger records in Debug builds (and always under
    // --verify, armed in run_verify); off in Release interactive.
    ui::set_overflow_recording(true);
#endif
}

namespace {

/// BL-1879: the most sim ticks a networked frame steps (a turn at speed V is ~2;
/// a late joiner catching up spreads its span over frames).
constexpr int k_net_max_steps_per_frame = 96;
/// BL-1495 (LAYOUT.md § UI scale; Ben, 2026-11-11): the UI fits the window. The font
/// is 16 px at 1080 lines and moves with the window height, held to 12..24 px;
/// chrome scales with it (ui::ui_scale() = px / 16). Whole px, so text stays crisp.
constexpr float k_ui_fit_px_at_1080 = 16.0f;
constexpr float k_ui_fit_min_px     = 12.0f;
constexpr float k_ui_fit_max_px     = 24.0f;

float ui_fit_px(int window_h)
{
    const float px = std::round(k_ui_fit_px_at_1080 * static_cast<float>(window_h) / 1080.0f);
    return std::clamp(px, k_ui_fit_min_px, k_ui_fit_max_px);
}
} // namespace

void app::draw_chrome_specimen()
{
    // Two panels drawn as real ImGui windows through frame_current_window (so the
    // frame-under-content path is what is checked), and one card. Fixed screen positions
    // in UI px, so a capture of the same scale is the same frame every run.
    constexpr ImGuiWindowFlags k_flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground
        | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing
        | ImGuiWindowFlags_NoNav;
    struct spec { const char* name; float x, y, w, h; ImGuiID id; };
    const spec panels[] = {
        {"##chrome_specimen_a", 380.0f, 120.0f, 320.0f, 220.0f, 0x1780A001u},
        {"##chrome_specimen_b", 380.0f, 370.0f, 700.0f, 160.0f, 0x1780B002u},
    };
    for (const spec& p : panels)
    {
        ImGui::SetNextWindowPos(ui::px(p.x, p.y));
        ImGui::SetNextWindowSize(ui::px(p.w, p.h));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        if (ImGui::Begin(p.name, nullptr, k_flags))
        {
            ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
            const ImRect well = ui::frame_current_window(p.id);
            ImGui::SetCursorScreenPos({well.Min.x + ui::px(8.0f), well.Min.y + ui::px(6.0f)});
            ImGui::BeginGroup(); // the group holds the indent the cursor was set to
            ImGui::TextUnformatted("FRAME SPECIMEN");
            ImGui::TextDisabled("content sits over the scanlines");
            ImGui::EndGroup();
        }
        ImGui::End();
        ImGui::PopStyleVar();
    }
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    const ImRect card = ui::draw_card_frame(fg, ImRect(ui::px(740.0f, 120.0f), ui::px(1020.0f, 300.0f)));
    fg->AddText(card.Min, IM_COL32(230, 226, 216, 255), "CARD SPECIMEN");
}

void app::apply_ui_scale()
{
    float font_px = m_ui_scale_override_px;
    if (font_px <= 0.0f)
    {
        int w = 0, h = 0;
        SDL_GetWindowSize(m_window, &w, &h);
        font_px = ui_fit_px(h);
        // The menu column and Selection band keep their 1080 share down to 720 lines
        // (Ben, 2026-11-11); every resize, whether or not the font px moves.
        ui::set_panel_scale(std::clamp(static_cast<float>(h) / 1080.0f, 2.0f / 3.0f, 1.5f));
    }
    else
        ui::set_panel_scale(font_px / ui::k_ui_base_font_px); // verify: panels follow the fixed px
    // A resize fires every few pixels; the atlas rebuilds only when the px moves.
    if (font_px == m_ui_font_px)
        return;
    m_ui_font_px = font_px;
    ui::apply_ui_scale(font_px); // font, style.ScaleAllSizes and ui::px, one factor
    ImGui_ImplSDLRenderer3_DestroyFontsTexture();
}

app::~app()
{
    // BL-1108: FIRST, before any member a worker reads is gone. Members destruct
    // in reverse declaration order, so `m_works` and the progress sinks died
    // BEFORE the futures blocked on the workers still reading them -- the
    // 0xC0000005 on closing the window mid-build (2026-09-24, twice). run()
    // joins with the window up; this covers every path that never ran it.
    join_workers(/*on_screen=*/false);

    m_audio.close_device(); // the sound stream dies before SDL_Quit frees it (crash on close)
    m_ground.shutdown(); // baked-ground textures die before their renderer
    ui::unit_art_release();
    ui::space_globe_release(); // BL-1809: the globes' textures die before their renderer
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    gfx::shutdown(); // render states die before their renderer
    SDL_DestroyRenderer(m_renderer);
    SDL_DestroyWindow(m_window);
    SDL_Quit();
}

void app::join_workers(bool on_screen)
{
    // Every future a worker may still be running behind: the cold build, the
    // four wizard rounds, the surface preview. `wait()` on a DEFERRED future
    // would run it here, so those (the --verify capture path's) are skipped:
    // a deferred future never runs on its own and its destructor never blocks.
    const auto pending = [](const auto& f) {
        return f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::timeout;
    };
    const auto any_pending = [&] {
        if (pending(m_worldgen_future) || pending(m_wiz_surface_future)) return true;
        for (int i = 0; i < wizard_lapse_round_count; ++i)
            if (pending(m_wiz_history_future[i])) return true;
        return false;
    };
    if (!any_pending())
        return;

    // Ben, 2026-10-16: the player may close the game mid-generation. A build
    // cannot be stopped mid-pass, and the members its worker reads must not be
    // destroyed under it (BL-1108's crash), so a quit from the window ends the
    // PROCESS here: no destructor runs, the OS reclaims the worker with
    // everything else, and nothing a build produces outlives the session
    // anyway (no save is written from a worker). The off-screen path (~app
    // after a run that never drew, the verify and autostart paths) still joins.
    if (on_screen)
    {
        std::printf("[exit] quitting mid-build: the unfinished world is discarded\n");
        std::fflush(stdout);
        std::fflush(stderr);
        std::_Exit(0);
    }

    std::printf("[exit] finishing the build before quitting (a worker is still running)\n");
    std::fflush(stdout);
    const auto t0 = std::chrono::steady_clock::now();
    while (any_pending())
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    std::printf("[exit] workers joined after %lld ms\n",
                static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                           std::chrono::steady_clock::now() - t0).count()));
    std::fflush(stdout);
}

int app::run(autostart_mode autostart)
{
    const bool windowed_autostart = (autostart != autostart_mode::none);
    // BL-1901 (STARTUP.md § The seat): the plain interactive path draws the
    // seat with a fresh draw seed, early, and previews it while the world
    // finishes; the windowed autostart walks the wizard for nobody and keeps
    // the world-seed draw after the settle (unless `--draw-seed` pins one).
    m_seat_draw_early = !windowed_autostart;
    // The play log (core/play_log.hpp): on for a seated session unless the
    // environment says IO_PLAY_LOG=0.
    {
        const char* env = std::getenv("IO_PLAY_LOG");
        m_play_log_allowed = !(env && std::string(env) == "0");
    }
    // BL-1246: the live frame loop pumps the ground pool every frame, so the
    // home master can pre-bake behind the seat canvas and play can wait on it.
    m_ground_prebake_on = true;
    // Apply the player's persisted display settings before anything renders, so
    // the window opens at their last size/mode. Interactive-only: run_verify()
    // never touches settings, keeping golden captures at the fixed default size.
    load_settings();
    apply_display_settings();
    m_ground.set_land_lift(m_settings.land_lift); // BL-1537: interactive only, like the rest
    apply_ui_scale();

    m_lua.load("scripts/init.lua");

    // SOUND.md § 9: audio opens here and nowhere else, so --verify and every headless
    // path stay silent. The smoke and bench autostarts open no device either.
    if (autostart == autostart_mode::none || autostart == autostart_mode::play)
    {
        std::string why;
        if (!m_audio.load("scripts/sounds.lua", why) || !m_audio.open_device(why))
            std::printf("[audio] silent: %s\n", why.c_str());
        push_audio_volumes();
    }

    // Open on the main menu — the deliberate entry point. "New Game" only opens the
    // New World wizard; the world, economy and sim clock are not built until the
    // player finishes it (start_new_game), so nothing simulates behind either screen
    // and the clock starts when play does.
    m_screen = app_screen::menu;

    // --load <path>: open straight into a saved campaign, skipping the menu, the
    // wizard and the ~25-38 s generation plus the landscape search and the
    // winner's validation run that follow it. THE
    // reason BL-536 was raised -- a capture run that iterates on one surface pays
    // that cold start on every launch, and this is what stops it. A failed load
    // falls through to the menu with the reason posted to the comms log, rather
    // than exiting: a missing file should not look like a crash.
    if (!m_pending_load.empty())
    {
        const std::string path = m_pending_load;
        m_pending_load.clear();
        if (load_game_from(path))
            std::printf("[load] opened %s\n", path.c_str());
        else
            std::printf("[load] FAILED to open %s - falling back to the menu\n", path.c_str());
        std::fflush(stdout);
    }

    // --autostart-windowed: press "Begin" as the wizard would — surface build left
    // in flight, generation on the worker — but with the REAL frame loop below
    // drawing the loading screen and making the mid-frame in_game transition. The
    // headless --autostart passes; this covers what it cannot: the ImGui frames.
    // --autostart-play goes through QUICK START, as the menu's New Game and Host
    // Game do (Ben, 2026-12-14: "Yes, switch it"): the round-by-round wizard was
    // withdrawn from the menu on 2026-11-18, so a live check that walked it was
    // slower than, and different from, what a player opens. The setup round's
    // seed roll is the same; begin_new_game takes its cold build.
    if (windowed_autostart && autostart == autostart_mode::play)
    {
        m_pending_world_params = fresh_world_params();
        open_quick_start();
        std::printf("[autostart-play] Quick Start, as New Game and Host Game\n");
        std::fflush(stdout);
        quick_start();
    }
    else if (windowed_autostart)
    {
        m_pending_world_params = fresh_world_params();
        open_new_world_wizard();
        m_autostart_wizard = 0; // the wizard's own draw advances rounds + presses Begin
        std::printf("[autostart-%s] walking the wizard, then Begin\n",
                    autostart == autostart_mode::play           ? "play"
                    : autostart == autostart_mode::bench_ground ? "bench-ground"
                                                                : "windowed");
        if (autostart == autostart_mode::bench_ground)
        {
            // BL-1247: the bench's reference window, windowed.
            SDL_SetWindowFullscreen(m_window, false);
            SDL_RestoreWindow(m_window); // a maximised window ignores a size
            SDL_SetWindowSize(m_window, 1720, 1080);
            m_bench.on = true;
        }
        std::fflush(stdout);
    }
    int autostart_ingame_frames = 0;

    bool running = true;
    while (running && !m_quit_requested)
    {
        process_events(running);
        net_frame(); // BL-1879: a networked game reads its session every frame, on every screen

        // Nothing simulates on the menu or the staged generation screen — just pump
        // events and draw. The sim clock is rebased when the generation screen hands
        // over, so time spent reading it never lands as elapsed in-game days.
        if (m_screen != app_screen::in_game)
        {
            render();
            m_audio.set_bed(false);
            m_audio.set_battle(0.f);
            m_audio_was_in_game = false;
            if (const char* down = audio::cue_watch::press_down_cue()) // SOUND.md: on mouse down
                m_audio.request(down, SDL_GetTicks());
            audio::ui_hints().clear();
            bench_ground_frame(); // BL-1247: no-op unless --bench-ground
            continue;
        }

        // BL-412: the live agent control seam. Opens once a campaign exists
        // (the session actor is the player corp — the seat the agent
        // occupies), then pumps the loopback socket once per frame. The
        // agent GATES THE CLOCK: attaching pauses the sim, and each TICK
        // request releases exactly one econ tick — so the schedule of
        // boundaries is agent-driven, not wall-clock-driven, and the command
        // transcript is a replay artifact. The human keeps override: the
        // speed keys still work, and with the clock running a TICK simply
        // waits for the next natural boundary. Commands never apply here —
        // only at the econ boundary drain below.
        if (m_agent_port != 0)
        {
            if (!m_agent_seam.listening())
            {
                std::string err;
                if (m_agent_seam.listen(m_agent_port, viewing_seat(m_world),
                                        /*as_any=*/false, &err))
                {
                    std::printf("[agent-seam] listening on 127.0.0.1:%u\n",
                                static_cast<unsigned>(m_agent_seam.port()));
                    std::fflush(stdout);
                }
                else
                {
                    std::fprintf(stderr, "[agent-seam] %s — not hosting\n", err.c_str());
                    m_agent_port = 0; // report once, then stay a normal session
                }
            }
            if (m_agent_seam.listening())
            {
                m_agent_seam.set_actor(viewing_seat(m_world));
                const agent_seam::pump_events ev =
                    m_agent_seam.pump(m_world, m_registry,
                                      static_cast<int>(m_last_econ_tick));
                if (ev.attached)
                {
                    // The agent takes the clock. Remember the speed so the
                    // pause keys behave as they always have.
                    if (m_sim_loop.speed() > 0)
                        m_prev_speed = m_sim_loop.speed();
                    m_sim_loop.set_speed(0);
                    m_menu_paused_it = false; // the clock is the agent's: an open menu's close leaves it stopped
                }
                if (ev.detached)
                {
                    // Stay paused — a world that starts moving the moment its
                    // player process dies is a surprise, not a convenience.
                    // Keep the replay artifact next to the exe.
                    m_agent_seam.write_transcript("agent_transcript.log");
                }
                if (ev.tick_requested && m_sim_loop.paused())
                    m_sim_loop.advance_days(sim_loop::econ_tick_days);
            }
        }

        // BL-1879: in a networked game the session paces the clock. Each turn's set
        // carries the tick every clock may run to; the clock steps straight there
        // and stands until the next turn (no-op in single player).
        if (m_net)
        {
            // A speed key pressed this frame is caught before a released step can
            // overwrite the local dial (the after-render catch is for panel presses).
            net_catch_speed_presses();
            net_boundary();
            m_sim_loop.step_to_limit(k_net_max_steps_per_frame);
        }
        else
            m_sim_loop.tick();

        // Advance orbital motion by the in-game days elapsed this frame. Freezes
        // automatically while paused, since elapsed_days() stops advancing.
        const double now_days = m_sim_loop.elapsed_days();
        if (m_net)
        {
            // BL-1879: a frame's elapsed days differ between machines, and the
            // frame-advanced angle is read by world code (body_pos, the orbital
            // graph). In a networked game every body stands at its tick-pure angle
            // for the integer day, the same on every instance.
            const int day = static_cast<int>(m_sim_loop.day_tick());
            for (auto& [id, body] : m_world.bodies)
                if (body.orbital_angular_velocity_rad_per_day != 0.0f)
                    body.orbital_angle_rad = orbital_angle_at_tick(body, day);
        }
        else
            advance_orbits(m_world, now_days - m_last_orbit_days);
        m_last_orbit_days = now_days;

        // Construction is measured in DAYS (Ben, 2026-10-24; PRODUCTION.md
        // § Construction is measured in days): sites advance by the day between
        // quarters and complete on a day. The world holds the one cursor (days of
        // this quarter already advanced), so this call only ever moves it forward
        // to today's day of the quarter not yet stepped — never past the quarter's
        // end, which the econ step's own catch-up closes. A path with no day loop
        // gets the same days from that catch-up, so the two agree tick for tick.
        //
        // THE MILITARY IS MEASURED IN DAYS TOO (Ben, 2026-10-28; MILITARY.md § Marching,
        // § Battles ruling 3; BL-1445 move by days): the same day loop walks the daily
        // military pass after construction's day - fronts, battles, marches - so a
        // marching unit moves tile by tile between quarters and a battle fights a round
        // a day. `advance_quarter_to` owns both halves and the one cursor; the economy
        // step's catch-up walks the same days on a path with no day loop. Day d of the
        // quarter is STAMPED `military_quarter_day_base(T) + d`, T the econ-tick counter
        // the step that closes this quarter will run under (`m_econ_steps`: the settle's
        // twelve, then one per live quarter) - the very base that step's own catch-up
        // stamps with, so a battle seeds alike on either path. How far into the quarter
        // today is stays a calendar question (`m_last_econ_tick`).
        const auto advance_construction_today = [&]() {
            const long long base = static_cast<long long>(m_last_econ_tick)
                                 * static_cast<long long>(sim_loop::econ_tick_days);
            const long long into = static_cast<long long>(m_sim_loop.day_tick()) - base;
            if (into > 0)
            {
                // BL-1750: the days' battle dispatches, so a battle the viewer is open on
                // hands it its whole record when it concludes (and is erased).
                std::vector<battle_dispatch> day_dispatches;
                std::vector<rocket_loss>     day_losses; // BL-1925
                advance_quarter_to(m_world, m_registry,
                                   static_cast<int>(std::min<long long>(into, sim_loop::econ_tick_days)),
                                   military_quarter_day_base(static_cast<int>(m_econ_steps)),
                                   &day_dispatches, &day_losses);
                ui::battle_viewer_note_dispatches(m_ui, day_dispatches);
                ui::note_rocket_losses(m_world, day_losses, m_ui); // BL-1925
            }
        };
        // Mirror the day tick onto the world BEFORE the day loop, so read-only UI
        // surfaces can age trade routes for the activity fog (BL-089) without threading
        // the tick everywhere, and anything the day's passes stamp off it reads today.
        m_world.current_day_tick = static_cast<int>(m_sim_loop.day_tick());
        advance_construction_today();
        // THE BUILD QUEUE (Ben, 2026-11-25): a site that completed today frees its tile,
        // and the tile's next order starts now - the press the player already gave, made
        // the day it can be. The economy step starts any order this frame did not.
        start_queue_now();

        // Continuous sim time for the intra-body vision beam (BL-152/154). The actual
        // vision refresh (update_body_vision) runs in render(), so both the live loop
        // and the --verify capture path (capture_frame -> render) get it.
        // The MOTION clock, not elapsed_days(): glides and convoy heads read a day's or a
        // quarter's fraction against progress the day ticks advance, so the fraction must
        // come from those ticks (sim_loop::motion_days; Ben, 2026-11-09, the jitter).
        m_ui.sim_now_days = m_sim_loop.motion_days();

        // Resolve the economy on each econ-tick (quarter) boundary the clock crosses.
        const uint64_t econ = m_sim_loop.econ_tick();
        while (m_last_econ_tick < econ)
        {
            // BL-412: agent commands land HERE and only here — at the econ
            // boundary, in arrival order, against the post-step world of the
            // tick just completed, each stamped with that tick and recorded.
            // Mid-interval application would tie the outcome to the wall-clock
            // day the bytes arrived, which is the property the transcript
            // exists to exclude.
            const std::size_t agent_seen = m_agent_seam.transcript().size();
            m_agent_seam.drain_boundary(m_world, m_registry,
                                        static_cast<int>(m_last_econ_tick));
            // An attached agent acts as the seat: its commands are play too.
            for (std::size_t i = agent_seen; i < m_agent_seam.transcript().size(); ++i)
            {
                const agent_transcript_entry& e = m_agent_seam.transcript()[i];
                m_play_log.command(m_world, e.cmd, e.result, m_sim_loop.day_tick(), "agent",
                                   e.parse_ok);
            }
            step_economy();
            ++m_last_econ_tick;
            advance_construction_today(); // the new quarter's days already elapsed this frame
            m_agent_seam.on_tick_stepped(static_cast<int>(m_last_econ_tick));
        }
        if (m_net)
            net_after_econ_step(); // BL-1879: a running step ends at its day boundary

        // Windowed autostart: the impatient-player click. During the seconds
        // start_new_game stalls the UI a real player clicks the frozen window;
        // those queued clicks are delivered onto the FIRST in-game frames, at
        // the screen centre where the loading bar was — i.e. onto the canvas.
        // Synthesise exactly that: motion + a click on each of the first five
        // in-game frames. SDL_PushEvent feeds the same queue real input uses.
        if (windowed_autostart && autostart != autostart_mode::bench_ground
            && autostart_ingame_frames < 5)
        {
            int ww = 0, wh = 0;
            SDL_GetWindowSize(m_window, &ww, &wh);
            const float cx = static_cast<float>(ww) * 0.5f;
            const float cy = static_cast<float>(wh) * 0.5f;
            SDL_Event ev{};
            ev.type = SDL_EVENT_MOUSE_MOTION;
            ev.motion.x = cx; ev.motion.y = cy;
            SDL_PushEvent(&ev);
            SDL_Event dn{};
            dn.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            dn.button.button = SDL_BUTTON_LEFT; dn.button.clicks = 1;
            dn.button.x = cx; dn.button.y = cy; dn.button.down = true;
            SDL_PushEvent(&dn);
            SDL_Event up = dn;
            up.type = SDL_EVENT_MOUSE_BUTTON_UP;
            up.button.down = false;
            SDL_PushEvent(&up);
        }

        render();
        bench_ground_frame(); // BL-1247: no-op unless --bench-ground
        if (m_net)
            net_catch_speed_presses(); // BL-1879: a speed press is a session command

        // SOUND.md: the cue watcher reads what this frame produced and writes nothing back.
        {
            if (!m_audio_was_in_game) { m_cue_watch.rearm(); m_audio_was_in_game = true; }
            m_audio.set_focus((SDL_GetWindowFlags(m_window) & SDL_WINDOW_INPUT_FOCUS) != 0);
            m_audio.set_bed(!m_ui.show_system_menu);
            audio::frame_view fv;
            fv.w = &m_world; fv.ui = &m_ui; fv.reg = &m_registry;
            fv.speed = m_sim_loop.speed();
            m_cue_watch.observe(fv, m_audio, SDL_GetTicks());
            (void)m_audio.take_fired();
        }

        // Windowed autostart: a handful of real in-game frames is the coverage —
        // the first frame builds the raster caches and every shell surface; if
        // those survive, exit clean rather than sitting on an open window.
        // The SMOKE mode's frame cap. `play` deliberately has none: it walked the
        // wizard purely so a human could look at the running game, and exiting
        // under them is indistinguishable from a crash.
        if (autostart == autostart_mode::smoke && ++autostart_ingame_frames >= 120)
        {
            std::printf("[autostart-windowed] OK  %d in-game frames rendered\n",
                        autostart_ingame_frames);
            std::fflush(stdout);
            break;
        }

        // NR-256: the third exit path, named like the other two. Checked here
        // rather than at the loop head so it prints before the loop drops out.
        if (m_quit_requested)
        {
            std::printf("[exit] m_quit_requested\n");
            std::fflush(stdout);
        }
    }

    // BL-1108: a build still running on a worker reads the progress sinks and
    // the works table, which die with this object; join it here, with the
    // window still up to say so, before anything it reads is destroyed.
    join_workers(/*on_screen=*/true);

    // Persist any free drag-resize captured this session (toggles/presets already
    // saved on change). Fullscreen: keep the last windowed size, don't overwrite it.
    save_settings();

    // BL-412: leave the replay artifact behind before the session ends (also
    // written on client detach; both writes carry the same full transcript).
    if (!m_agent_seam.transcript().empty())
        m_agent_seam.write_transcript("agent_transcript.log");
    m_agent_seam.shutdown();
    return 0;
}

// ---------------------------------------------------------------------------
// Async world generation (2026-08-12)
// ---------------------------------------------------------------------------
//
// Generation takes ~25 s on the 312x145 grid with the Era -1 sim wired in, and
// `start_new_game` was called from inside an ImGui frame. The UI therefore never
// pumped for the whole of it and Windows painted the spinner and reported "not
// responding" — which is exactly how it was first reported: as a crash.
//
// The split is at the Lua boundary. sol2 is not thread-safe, so the world-gen
// config is loaded HERE, on the render thread, and only make_hard_coded_world —
// which is pure C++ — goes to the worker.

/// BL-1073: every field of `world_params`, compared. The guard behind the
/// wizard's world cache: invalidation is what keeps the cache honest, and this
/// is the check that it did. A new field on `world_params` must join this list,
/// or a world built under a different value could be adopted.
bool app::same_world_params(const world_params& a, const world_params& b)
{
    const world_preferences& x = a.preferences;
    const world_preferences& y = b.preferences;
    return a.seed == b.seed && a.era_seed == b.era_seed && a.abundance == b.abundance
        // BL-1083: the four per-span reroll counters. A held world built under
        // a different one is a different history on one of its rounds.
        && a.span_seed[0] == b.span_seed[0] && a.span_seed[1] == b.span_seed[1]
        && a.span_seed[2] == b.span_seed[2] && a.span_seed[3] == b.span_seed[3]
        && a.epoch_year == b.epoch_year && a.prehistory_years == b.prehistory_years
        && a.empires_start_year == b.empires_start_year
        && a.empires_stop_year == b.empires_stop_year
        && a.exploration_sim_enabled == b.exploration_sim_enabled
        && a.exploration_stop_year == b.exploration_stop_year
        && a.industrialisation_span_enabled == b.industrialisation_span_enabled
        && a.industrialisation_stop_year == b.industrialisation_stop_year
        && a.resume_seeds_corridor_tier == b.resume_seeds_corridor_tier
        // BL-1298: the history's treasury knobs (shipped at their defaults;
        // a tuning world built off them is a different world).
        && a.treasury_levy_per_mille_q == b.treasury_levy_per_mille_q
        && a.treasury_endowment_income_q == b.treasury_endowment_income_q
        && a.standing_army_sized_to_earn == b.standing_army_sized_to_earn
        && a.standing_army_earn_share_q == b.standing_army_earn_share_q // BL-1386
        && a.treasury_endowment_floor_q == b.treasury_endowment_floor_q // BL-1386
        && a.tribute_on_earn == b.tribute_on_earn // BL-1386
        && a.industry_points_per_1000_treasury_units == b.industry_points_per_1000_treasury_units
        && a.system_size == b.system_size // BL-1822: another preset is another world
        // BL-1279: the setup round's nation targets steer the history's lean
        // and its reconciliation, so a world built under others is another world.
        && a.nation_total_target == b.nation_total_target
        && a.major_target == b.major_target
        && x.star == y.star && x.world_size == y.world_size && x.interior == y.interior
        && x.metal == y.metal && x.ocean == y.ocean && x.oxygen_story == y.oxygen_story
        && x.coal_basins == y.coal_basins && x.drawdown == y.drawdown
        && x.history_turbulence == y.history_turbulence
        && x.roll[0] == y.roll[0] && x.roll[1] == y.roll[1] && x.roll[2] == y.roll[2];
}

void app::begin_new_game()
{
    m_lua.load("scripts/world_gen.lua");
    m_worldgen_cfg = world_gen_config{};
    m_worldgen_cfg.load_from_lua(m_lua);

    m_worldgen_params = m_pending_world_params;
    m_generation_report = generation_report{};
    // BL-1084 (the cold review): BEGIN COMMITS, so the rounds' held worlds go
    // now -- whichever of the three paths below runs. Round 6's world (the one
    // Begin adopts or waits on) and every round's record stay; a still-running
    // round 6 holds its own copy of the slot it started from.
    release_wizard_slots("Begin commits the world");
    // BL-1089: the realms' colours from the wizard's last landed round, so
    // the loading carve colours each nation by its realm before the nation
    // entities exist (the polity per nation index comes off the carve tap).
    // Cleared here; SET only on the two paths that build the wizard's own
    // world (the wait on round 6 below, and the adopt) — a cold build after a
    // wizard run is another world, and its carve must not wear the wizard's
    // slots (the cold review's finding on BL-1089).
    ui::palette::clear_nation_colour_table();

    // --- BL-1085: BEGIN WAITS FOR ROUND 6, THEN ADOPTS ----------------------
    //
    // Round 6's worker runs the whole build -- generation, then
    // finish_campaign_world's search and settle (STARTUP.md § Handoff) -- so
    // Begin has three cases and none of them builds twice:
    //   1. the worker is STILL RUNNING: wait on it behind the wait surface
    //      (never a second concurrent build -- BL-1078's memory-pressure case);
    //   2. it LANDED and the cache is valid: adopt it;
    //   3. there is nothing to adopt (menu -> Begin, --autostart, a stale
    //      landing, params that moved): the cold worker makes the same calls.
    const int last = wizard_lapse_round_count - 1;
    if (m_wiz_history_future[last].valid())
    {
        m_begin_waits_round6 = true;
        std::printf("[begin] round 6 is still building: waiting on its worker "
                    "(no second build)\n");
        std::fflush(stdout);
        // The building screen draws round 6's bars from building_sink() while we
        // wait, but its budget panel reads m_worldgen_progress; a previous cold
        // build's figures would otherwise show under a different world's wait
        // (the review's fix round on BL-1085). Cleared here, never a stale split.
        m_worldgen_progress.budget_ready.store(false, std::memory_order_relaxed);
        // The world being built is the wizard's own (a stale run is dropped
        // at its landing, and the final pin re-checks against the report), so
        // the carve wears the wizard's realm colours: vouched, no report yet.
        pin_realm_colours_from_wizard(nullptr);
        m_screen = app_screen::building;
        return;
    }
    if (try_adopt_wizard_world())
        return;
    launch_cold_build();
}

bool app::try_adopt_wizard_world()
{
    // --- BL-1073: BEGIN ADOPTS THE WIZARD'S WORLD ----------------------------
    //
    // Round 6 already ran this exact build and finished it (STARTUP.md § The
    // world cache), so a valid cache is handed to poll_worldgen, which MOVES
    // it into play and runs the tail -- the presentation half, the seat --
    // instead of building the same world a second time. A cache whose params
    // differ from the pending ones is released and the build runs cold.
    if (m_wiz_world && m_wiz_world->ready
        && !same_world_params(m_wiz_world->params, m_pending_world_params))
        drop_wizard_world("its params no longer match the wizard's");
    if (!(m_wiz_world && m_wiz_world->ready))
        return false;

    // BL-1089: the realm colours for the carve, checked against the cached
    // world's own report — the record the wizard shows must be this report's.
    pin_realm_colours_from_wizard(&m_wiz_world->report);

    m_worldgen_slot = std::move(m_wiz_world);
    m_wiz_world.reset(); // one world at most: the cache is spent

    // The wait surface reads a finished build: the outer bar full, nothing
    // left to caption but the seat to come.
    m_worldgen_progress.begin_wait();
    m_worldgen_progress.stage_count.store(1, std::memory_order_relaxed);
    m_worldgen_progress.stage.store(1, std::memory_order_relaxed);
    m_worldgen_progress.label.store(12, std::memory_order_relaxed); // "Setting up markets, moons and garrisons"
    m_worldgen_progress.weight_total.store(1, std::memory_order_relaxed);
    m_worldgen_progress.weight_done.store(1, std::memory_order_relaxed);
    m_worldgen_progress.budget_ready.store(false, std::memory_order_relaxed);
    m_worldgen_progress.grid_w.store(0, std::memory_order_relaxed); // no carve to draw
    m_worldgen_progress.grid_h.store(0, std::memory_order_relaxed);
    m_carve_view.clear();

    std::printf("[begin] adopted the wizard's world (seed %u, era seed %u): "
                "make_hard_coded_world not called\n",
                m_pending_world_params.seed, m_pending_world_params.era_seed);
    std::fflush(stdout);

    m_worldgen_adopted = true;
    m_screen           = app_screen::building;
    return true;
}

generation_progress& app::building_sink()
{
    return m_begin_waits_round6 ? m_wiz_history_progress[wizard_lapse_round_count - 1]
                                : m_worldgen_progress;
}

void app::launch_cold_build()
{
    std::printf("[begin] no wizard world to adopt: building (make_hard_coded_world, "
                "then finish_campaign_world)\n");
    std::fflush(stdout);

    // BL-1072: every field the wait reads, and the elapsed clock's start.
    m_worldgen_progress.begin_wait();
    // BL-1053: the stages THIS run will report, never the label count --
    // generation publishes the same figure at its first line, and a total
    // taken from the label table left the bar short of its end.
    m_worldgen_progress.stage_count.store(generation_stage_count(m_worldgen_cfg),
                                          std::memory_order_relaxed);

    // BL-754: the budget is a member too, so a second campaign start would
    // otherwise show the previous world's numbers for the whole of its wait.
    // Clear `budget_ready` FIRST so no frame can read a stale pass split as a
    // fresh one.
    m_worldgen_progress.budget_ready.store(false, std::memory_order_relaxed);
    m_worldgen_progress.ms_world_total.store(0, std::memory_order_relaxed);
    m_worldgen_progress.ms_before_settlement.store(0, std::memory_order_relaxed);
    m_worldgen_progress.ms_settlement.store(0, std::memory_order_relaxed);
    m_worldgen_progress.ms_era.store(0, std::memory_order_relaxed);
    m_worldgen_progress.ms_after_era.store(0, std::memory_order_relaxed);

    // The carve sink is a member, so a SECOND campaign start would otherwise
    // open on the previous world's borders and charter marks. begin_carve
    // clears the map itself; these are the fields it does not own. The view is
    // dropped too — the epoch is monotonic across runs, so a stale copy would
    // survive until the worker's first publish.
    m_worldgen_progress.grid_w.store(0, std::memory_order_relaxed);
    m_worldgen_progress.grid_h.store(0, std::memory_order_relaxed);
    m_worldgen_progress.nation_count.store(0, std::memory_order_relaxed);
    m_worldgen_progress.nation_id_base.store(0, std::memory_order_relaxed);
    m_worldgen_progress.asset_mark_count.store(0, std::memory_order_relaxed);
    m_worldgen_progress.corp_row_count.store(0, std::memory_order_relaxed);
    m_worldgen_progress.player_slot.store(-1, std::memory_order_relaxed);
    m_carve_view.clear();
    m_carve_seen = m_worldgen_progress.carve_epoch.load(std::memory_order_relaxed);

    // The works table is an input to generation now (BL-321), so it must be
    // loaded on THIS thread before the worker starts reading it. So is the
    // recipe registry (BL-1085): the finish bands it and settles on it, and
    // sol2 is not thread-safe, so it is loaded here and a COPY goes over.
    ensure_works_loaded();
    load_recipe_registry();
    auto slot      = std::make_shared<wizard_world_cache>();
    slot->params   = m_worldgen_params;
    slot->registry = m_registry;
    // The finish's two steps are in the bar's plan before the build starts
    // (generation adds `weight_after` into its total; BL-1085).
    m_worldgen_progress.weight_after.store(finish_campaign_weight_ms(m_worldgen_params),
                                           std::memory_order_relaxed);

    // The worker writes only into its slot plus the atomics; the slot is
    // handed across by the future, so nothing is shared mutable state. The
    // one exception is the ground snapshot below, handed over under its
    // mutex (BL-1677); the main thread holds the slot only to take it.
    const bool want_ground_roads = m_ground_prebake_on && !m_ground_bake_all;
    m_ground_prebake_cold = false;
    m_cold_slot = want_ground_roads ? slot : nullptr;
    // BL-1901 (STARTUP.md § The seat): the seat draw, taken on the worker the
    // moment the majors are fixed (finish_campaign_world's before-settle hook),
    // so the loading screen previews the drawn nation while the settle runs.
    // Empty on the paths that keep the world-seed draw after the settle.
    m_seat_preview.reset();
    m_preview_slot = slot;
    finish_before_settle_hook seat_hook =
        seat_draw_hook(slot.get(), static_cast<std::int32_t>(m_worldgen_params.epoch_year));
    m_worldgen_future = std::async(std::launch::async, [this, slot, want_ground_roads,
                                                        seat_hook = std::move(seat_hook)] {
        // m_works is loaded once at startup and never mutated after, so handing
        // the worker a pointer to it shares nothing mutable (BL-321).
        slot->w = make_hard_coded_world(m_worldgen_params, &slot->report,
                                        m_worldgen_cfg, &m_worldgen_progress, &m_works);
        // BL-1677 (STARTUP.md § Handoff): THE COLD BUILD'S IN-ROUND SNAPSHOT,
        // the one round 6's worker takes (startup_screens.cpp, BL-1246). The
        // generation tail has laid the road network, so the home master can
        // bake while the search and the settle run; the landing's resnapshot
        // re-bakes only what they moved. A read of this worker's own world:
        // the build is unchanged by it.
        if (want_ground_roads)
        {
            const auto t0 = std::chrono::steady_clock::now();
            auto src = std::make_shared<const ui::ground::bake_source>(
                ui::ground::prepare_source(slot->w, slot->w.home_body, /*reveal_all=*/true,
                                           &slot->registry));
            {
                std::lock_guard lk(slot->ground_mx);
                slot->ground_roads      = std::move(src);
                slot->ground_roads_body = slot->w.home_body;
            }
            std::printf("[ground] cold worker: roads laid, ground source snapshot built "
                        "(%.0f ms on the worker)\n",
                        std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - t0).count());
            std::fflush(stdout);
        }
        // THE SAME CALL ROUND 6 MAKES, in the same order (STARTUP.md
        // § Handoff): an adopted world and a cold build open on one state hash.
        slot->finish = finish_campaign_world(slot->w, slot->report, slot->registry,
                                             m_worldgen_params, m_worldgen_cfg,
                                             &m_worldgen_progress, seat_hook);
        slot->ready  = true;
        return slot;
    });

    m_screen = app_screen::building;
}

void app::poll_worldgen()
{
    // --- BL-1085: Begin pressed while round 6 was still building ------------
    //
    // Keep polling the wizard's futures (the wizard's own draw is not running
    // on this screen) until round 6 lands; then adopt what it cached, or --
    // if the landing was stale and dropped its world -- build cold. Either
    // way the second build only ever starts after the first has finished.
    if (m_begin_waits_round6)
    {
        poll_wizard_history();
        if (m_wiz_history_future[wizard_lapse_round_count - 1].valid())
            return; // still running
        m_begin_waits_round6 = false;
        std::printf("[begin] round 6 landed\n");
        std::fflush(stdout);
        if (!try_adopt_wizard_world())
        {
            launch_cold_build();
            return; // the cold worker's future is polled from the next call
        }
        // adopted: fall through and take the slot now
    }

    // --- The finished world: adopted from the wizard, or the cold worker's ---
    std::shared_ptr<wizard_world_cache> built;
    const bool adopted = m_worldgen_adopted;
    if (m_worldgen_adopted)
    {
        m_worldgen_adopted = false;
        built = std::move(m_worldgen_slot);
    }
    else
    {
        if (!m_worldgen_future.valid())
            return;
        if (m_worldgen_future.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        {
            ground_take_cold_snapshot(); // BL-1677: bake behind the search and settle
            return;
        }
        built = m_worldgen_future.get();
        m_cold_slot.reset(); // a snapshot still untaken is moot: the world is here
    }
    if (!built || !built->ready)
    {
        // Cannot happen by construction (`ready` is the worker's last write and
        // the future is the synchronisation); said out loud rather than played.
        std::printf("[begin] FAILED: the build landed no world\n");
        std::fflush(stdout);
        m_screen = app_screen::menu;
        return;
    }

    // BL-754: the generation budget, on the app's own console alongside the
    // `[start_new_game]` phase lines it already prints. Deliberately the same
    // words and the same order as the `[gen budget]` line the harness tier
    // emits, so an app run and a `world_determinism` run can be read against
    // each other digit for digit. The on-screen half is in
    // draw_building_screen; this is the half that survives into a log. The
    // COLD build's sink only: an adopted world was built on round 6's sink,
    // and its absence here is begin_adopts_check.js's proof that Begin never
    // built.
    if (m_worldgen_progress.budget_ready.load(std::memory_order_acquire))
    {
        std::printf("[gen budget] total %lld ms  (pre-settlement %lld, settlement %lld, "
                    "era-1 %lld, post-era %lld)\n",
                    static_cast<long long>(m_worldgen_progress.ms_world_total.load(
                        std::memory_order_relaxed)),
                    static_cast<long long>(m_worldgen_progress.ms_before_settlement.load(
                        std::memory_order_relaxed)),
                    static_cast<long long>(m_worldgen_progress.ms_settlement.load(
                        std::memory_order_relaxed)),
                    static_cast<long long>(m_worldgen_progress.ms_era.load(
                        std::memory_order_relaxed)),
                    static_cast<long long>(m_worldgen_progress.ms_after_era.load(
                        std::memory_order_relaxed)));
        // BL-1072: the per-step split the loading bar's weights are read from
        // (`generation_step_cost_ms`), label index : milliseconds -- the same
        // line the harness tier prints, so a Release app run can re-weigh them.
        std::printf("[gen steps]");
        for (int l = 0; l < generation_stage_label_count; ++l)
            if (const int32_t ms = m_worldgen_progress.ms_step[static_cast<std::size_t>(l)].load(
                    std::memory_order_relaxed); ms > 0)
                std::printf(" %d:%d", l, static_cast<int>(ms));
        std::printf("\n");
        std::fflush(stdout);
    }

    // --- INTO PLAY: the world, its report, the registry the settle ran on, the
    // winner's score (the seat's floor and rank, BL-1020) -- MOVED, never
    // copied (a copied world does not iterate as its original; the slot is
    // spent). Then the presentation half of Begin (STARTUP.md § Handoff, item
    // 2) and the seat (item 3).
    m_world                  = std::move(built->w);
    ui::reset_site_finder(); // the last world's grid and quotes name its tiles, not these
    m_generation_report      = std::move(built->report);
    m_registry               = std::move(built->registry);
    m_landscape_winner_score = built->finish.search.winner_score;
    // BL-1321: the settle's readings, taken before the slot is spent.
    settle_readings settle_reads = std::move(built->finish.readings);
    // BL-1246 (STARTUP.md § Handoff): the world is finished. On the wizard's
    // path the home master has been baking since the Life round, re-taking
    // its source at every round boundary; adoption is the last boundary (the
    // world is the main thread's now, survey state and all), so only what the
    // tail and the settle changed re-bakes. On the cold path the master has
    // been baking since the roads were laid (BL-1677), and the same landing
    // re-bakes only what the search and the settle moved; if no snapshot was
    // taken it starts now. Either way the rest bakes behind the seat canvas.
    // BL-1901: the drawn nation the worker published before the settle, if any.
    std::shared_ptr<const ui::seat_preview> drawn;
    {
        std::lock_guard lk(built->preview_mx);
        drawn = built->preview;
    }
    if (drawn) m_seat_preview = drawn;
    built.reset();
    const bool prebaked = ((adopted && m_ground_prebake_wizard) || (!adopted && m_ground_prebake_cold))
                       && m_ground.resnapshot(m_world, /*assume_surveyed=*/false);
    m_ground_prebake_wizard = false;
    m_ground_prebake_cold   = false;
    if (!prebaked)
        start_ground_prebake(m_world, /*wizard=*/false);
    m_ground_world_live = true;
    pin_nation_colours_from_report(); // BL-1089: the realms' colours, before the first frame
    start_new_game_prelude();
    adopt_settle_readings(std::move(settle_reads));
    // BL-568: the cadence key continues from the settle's twelve steps, which
    // the worker stamped 0..11 (`run_settle`); the first live quarter is 12.
    m_econ_steps = static_cast<uint64_t>(k_campaign_settle_ticks);

    // BL-1901 (STARTUP.md § The seat): THE SEAT IS DRAWN AT RANDOM. The settle
    // is over, so the seat can be taken (BEFORE finish_new_game, which is what
    // flips to `in_game` — the first drawn frame must already have a player).
    // Routes, in precedence order:
    //   1. `--seat <id>` — a seat named at launch (an agent's route);
    //   2. `--spectate` on the interactive path — nobody is seated;
    //   3. the early draw (the interactive path, or `--draw-seed`): the nation
    //      the worker drew before the settle and previewed, taken through
    //      take_seat; if no preview was published (or it no longer names a
    //      major) the same draw seed draws again here, said out loud;
    //   4. the autostart paths: the world-seed draw after the settle, exactly
    //      as it always was (seat_player), so no pinned seat moves.
    // The retired nation selection screen opens on no path.
    if (m_seat_pick_arg >= 0)
    {
        m_seat_result = rank_spawn_candidates(m_world, m_landscape_winner_score);
        const corp_command_result r =
            take_seat_pick(static_cast<entity_id>(m_seat_pick_arg));
        if (r == corp_command_result::applied)
        {
            m_seat_draw_kind = seat_draw_pinned;
            m_seat_draw_seed = 0;
            finish_new_game();
            return;
        }
        std::printf("[seat] --seat %lld REJECTED (%s): nothing seated\n",
                    m_seat_pick_arg,
                    r == corp_command_result::rejected_no_corp
                        ? "rejected_no_corp: the major's champion is gone"
                        : "rejected_invalid: not a major nation of this world");
        std::fflush(stdout);
        if (!m_seat_draw_early)
        {
            // Headless: a pick that was refused is a failed run, never
            // a silent fall-back to the draw (the AI-facing-seam rule).
            m_seat_pick_failed = true;
            return;
        }
        // A person is here and no screen to send them to: the draw seats them,
        // and the refusal above is the log's record of why.
        std::printf("[seat] the interactive path falls back to the draw\n");
        std::fflush(stdout);
    }
    if (m_seat_draw_early && m_ui.spectating)
    {
        // --spectate on the interactive path: the session opens with nobody
        // seated (AI_OPPONENT.md § 10i), a --draw-seed notwithstanding (review,
        // 2026-12-11: spectating wins); no take_seat is issued, and
        // world::player_entity is a viewpoint anchor only.
        m_seat_draw_kind = seat_draw_spectated;
        m_seat_draw_seed = 0;
        std::printf("[seat] spectating: the world opens with nobody seated (player_entity %lld "
                    "kept as the viewpoint anchor only)\n",
                    static_cast<long long>(viewing_seat(m_world)));
        std::fflush(stdout);
        frame_launch_view();
        finish_new_game();
        return;
    }
    if (m_seat_draw_early || m_draw_seed_pinned)
    {
        m_seat_result = rank_spawn_candidates(m_world, m_landscape_winner_score);
        const std::uint32_t ds = drawn ? drawn->draw_seed : session_draw_seed();
        entity_id nation       = drawn ? drawn->nation : null_entity;
        m_seat_draw_seed       = ds;
        m_seat_draw_kind       = seat_draw_session;
        corp_command_result r  = corp_command_result::rejected_invalid;
        if (nation != null_entity)
        {
            m_seat_drawn_because = "the session's draw seed, before the settle (previewed)";
            r = take_seat_pick(nation);
        }
        if (r != corp_command_result::applied)
        {
            // No preview landed (no hook ran), or the nation it drew is no
            // longer a major after the settle: the same draw seed draws again
            // over the settled ranking. Said out loud, never patched.
            const entity_id late = draw_spawn_seat(m_seat_result, ds);
            std::printf("[seat] %s: drawing again after the settle with draw seed %u -> %u\n",
                        nation == null_entity ? "no preview was drawn"
                                              : "the previewed nation is not a major now",
                        ds, static_cast<unsigned>(late));
            std::fflush(stdout);
            m_seat_draw_kind     = seat_draw_session_late;
            m_seat_drawn_because = "the session's draw seed, after the settle";
            r = take_seat_pick(late);
        }
        m_seat_drawn_because = nullptr;
        if (m_seat_preview && m_seat_preview->nation == viewing_seat(m_world))
            m_seat_preview = ui::settle_seat_preview(*m_seat_preview, m_world, m_registry,
                                                     m_last_econ_report);
        else
            m_seat_preview.reset(); // the preview named a nation that was not seated
        // Nothing could be seated at all (a world with no major): play opens on
        // whatever the generator flagged, said out loud by finish_seat's lines.
        if (r != corp_command_result::applied)
            finish_seat(/*picked=*/false);
        finish_new_game();
        return;
    }
    m_seat_drawn_because = "no player to ask (autostart)";
    seat_player();
    finish_new_game();
}

void app::draw_building_screen()
{
    poll_worldgen();
    if (m_screen != app_screen::building)
        return; // the landing took the seat and moved on this frame
    poll_seat_preview(); // BL-1901: the drawn nation, once the worker has drawn it
    float preview_top = 0.0f;

    // THE TOP BAND (STARTUP.md § Main menu; Ben, 2026-10-08): the window hangs
    // from the top edge, horizontally centred, and its title is padded down so
    // the bar lands on ui::loading_bar_y() -- never the window's vertical centre.
    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({disp.x * 0.5f, 0.0f}, ImGuiCond_Always, {0.5f, 0.0f});
    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoBackground;

    if (ImGui::Begin("##building", nullptr, flags))
    {
        // The lead above the bar: the title line, this screen's 10 px gap and
        // the wait surface's own 10 px gap, each with its item spacing.
        const float sp = ImGui::GetStyle().ItemSpacing.y;
        ui::pad_to_loading_band(ImGui::GetTextLineHeightWithSpacing() + 2.0f * (ui::px(10.0f) + sp));
        const char* title = "BUILDING THE WORLD";
        const float tw = ImGui::CalcTextSize(title).x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (ui::px(420.0f) - tw) * 0.5f);
        ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(225, 230, 240, 255));
        ImGui::TextUnformatted(title);
        ImGui::PopStyleColor();
        ImGui::Dummy(ui::px(420.0f, 10.0f));

        // THE ONE WAIT SURFACE (BL-1072): the same bars, caption and elapsed
        // count every wizard loading round draws -- the outer bar weighted by
        // measured step cost, the inner bar inside every long step. The
        // search and the settle are steps of the same run now (BL-1085), so
        // the caption names them from the label table like every other step;
        // while Begin waits on round 6 the sink drawn is that round's.
        generation_progress& sink = building_sink();
        ui::draw_generation_wait(sink, ui::px(420.0f), nullptr, m_golden_dir.empty());
        // No flavour line under the caption (Ben, 2026-11-18): the caption
        // names the step, and that is all the wait says.

        // --- The generation budget, on the screen that spends it (BL-754) ---
        //
        // Work item (1) of BL-754 named the loading screen's progress sink as
        // the place to instrument, and until now the only reader was a
        // harness: the `[gen budget]` line lives behind `if (fixture)` and the
        // app passes none, so the game never reported its own budget and the
        // screen said nothing about where its wait went.
        //
        // It appears the moment generation finishes and stays for the rest of
        // the screen — which is the honest placement, because the world build
        // is over and its split is final, while the pass still running below
        // it is not this measurement's subject. Seconds to two places: this is
        // read by a human deciding whether a pass is affordable, and a
        // millisecond of a six-second build is noise dressed as precision.
        if (m_worldgen_progress.budget_ready.load(std::memory_order_acquire))
        {
            const auto secs = [](const std::atomic<int64_t>& ms) {
                return static_cast<double>(ms.load(std::memory_order_relaxed)) / 1000.0;
            };
            ImGui::Dummy(ui::px(420.0f, 6.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(104, 112, 126, 255));
            ImGui::Text("world built in %.2f s", secs(m_worldgen_progress.ms_world_total));
            // Same four passes, same order and same names as the harness line,
            // so a screen and a `world_determinism` run can be read together.
            ImGui::Text("pre-settlement %.2f  settlement %.2f  era-1 %.2f  post-era %.2f",
                        secs(m_worldgen_progress.ms_before_settlement),
                        secs(m_worldgen_progress.ms_settlement),
                        secs(m_worldgen_progress.ms_era),
                        secs(m_worldgen_progress.ms_after_era));
            ImGui::PopStyleColor();
        }

        // BL-1901 (STARTUP.md § The seat): once the seat is drawn, the drawn
        // nation's preview takes the carve's place below the bars -- its map is
        // the same home body, with its own territory lit.
        if (!m_seat_preview)
            draw_building_carve();
        preview_top = ImGui::GetWindowPos().y + ImGui::GetWindowSize().y;
    }
    ImGui::End();
    if (m_seat_preview)
        draw_seat_preview_window(preview_top + ui::px(8.0f));
}

/// BL-1246 (STARTUP.md § Handoff): start the home body's ground master on the
/// pool, from @p w — the wizard's Life-round gate world the moment it is held
/// (@p wizard: every later round boundary re-snapshots it, and Begin's
/// adoption keeps it), or the cold path's built world. The live app only.
///
/// THE RACE AUDIT (the pre-bake runs for minutes beside the round workers):
///  - A source snapshot (`prepare_source`) is taken ONLY on the main thread,
///    and only from a world no worker writes: a round's landed slot
///    (m_wiz_slot[k], which every later worker COPIES from and never writes),
///    round 6's landed cache (its future consumed), or m_world after adoption.
///  - The cadence snapshot cannot fire before play: m_ground_world_live is
///    false from here until adoption, so pump() is handed no world.
///  - The bake workers read only the immutable, shared-const snapshot; they
///    never see a world.
void app::start_ground_prebake(const world& w, bool wizard)
{
    if (!m_ground_prebake_on || m_ground_bake_all)
        return;
    m_ground.forget_world();
    m_ground.registry = &m_registry;
    // The wizard's worlds carry no survey state until the finish runs
    // init_survey_states; the home body is always surveyed in play, so its
    // master is baked unmasked -- what play will show, hash for hash.
    m_ground.prebake(w, w.home_body, /*assume_surveyed=*/wizard);
    m_ground_prebake_wizard = wizard;
    if (wizard)
        m_ground_world_live = false; // the app's m_world is not this world yet
    std::printf("[ground] pre-bake of the home master started (%s)\n",
                wizard ? "the Life round's gate world" : "the built world");
    std::fflush(stdout);
}

void app::ground_round_boundary(const world& w, const char* what)
{
    if (!m_ground_prebake_on || m_ground_bake_all)
        return;
    if (!m_ground_prebake_wizard)
    {
        start_ground_prebake(w, /*wizard=*/true);
        return;
    }
    std::printf("[ground] round boundary: %s\n", what);
    std::fflush(stdout);
    if (!m_ground.resnapshot(w, /*assume_surveyed=*/true))
    {
        std::printf("[ground] the homeworld changed identity: the master starts again\n");
        std::fflush(stdout);
        start_ground_prebake(w, /*wizard=*/true);
    }
}

void app::ground_take_roads_snapshot(wizard_world_cache& c)
{
    std::shared_ptr<const ui::ground::bake_source> src;
    entity_id body = null_entity;
    {
        std::lock_guard lk(c.ground_mx);
        if (!c.ground_roads)
            return;
        src  = std::move(c.ground_roads);
        body = c.ground_roads_body;
    }
    if (!m_ground_prebake_on || m_ground_bake_all || !m_ground_prebake_wizard)
        return; // no wizard pre-bake to move: round 6's landing starts one
    std::printf("[ground] in-round boundary: round 6's roads are laid (the search and settle run on)\n");
    std::fflush(stdout);
    if (!m_ground.resnapshot(body, std::move(src), /*assume_surveyed=*/true))
    {
        // Not the pre-bake's homeworld: round 6's landing boundary decides
        // (it restarts the master if the identity really moved).
        std::printf("[ground] the in-round snapshot is not the pre-bake's homeworld: skipped\n");
        std::fflush(stdout);
    }
}

void app::ground_take_cold_snapshot()
{
    if (!m_cold_slot)
        return;
    std::shared_ptr<const ui::ground::bake_source> src;
    entity_id body = null_entity;
    {
        std::lock_guard lk(m_cold_slot->ground_mx);
        if (!m_cold_slot->ground_roads)
            return; // not laid yet
        src  = std::move(m_cold_slot->ground_roads);
        body = m_cold_slot->ground_roads_body;
    }
    m_cold_slot.reset(); // taken: the main thread holds nothing of the worker's now
    if (!m_ground_prebake_on || m_ground_bake_all)
        return;
    // THE RACE AUDIT (start_ground_prebake's, unchanged): the bake workers
    // read only this immutable snapshot, and pump() is handed no world until
    // the landing adopts the built one, so nothing reads the world the cold
    // worker is still writing.
    m_ground.forget_world();
    m_ground.registry = &m_registry;
    m_ground.prebake(body, std::move(src), /*assume_surveyed=*/true);
    m_ground_prebake_cold   = true;
    m_ground_prebake_wizard = false;
    m_ground_world_live     = false; // m_world is not this world yet
    std::printf("[ground] pre-bake of the home master started (the cold build's roads, "
                "before the search and the settle)\n");
    std::fflush(stdout);
}

void app::drop_wizard_ground(const char* why)
{
    if (!m_ground_prebake_wizard)
        return;
    m_ground.forget_world();
    m_ground_prebake_wizard = false;
    std::printf("[ground] the wizard's pre-bake is dropped: %s\n", why);
    std::fflush(stdout);
}

/// BL-1246 (STARTUP.md § Handoff): the last loading step — the home body's
/// ground master finishing on the pool after the seat is taken. The same one
/// wait surface as every other step, captioned "Loading textures", its bar
/// the master's chunks landed over its total. When the master is whole, play
/// opens through finish_new_game exactly as it would have without the wait.
void app::draw_painting_screen()
{
    int ready = 0, total = 0;
    m_ground.master_progress(m_world.home_body, ready, total);
    m_paint_wait.weight_total.store(std::max(total, 1), std::memory_order_relaxed);
    m_paint_wait.weight_done.store(ready, std::memory_order_relaxed);
    float paint_top = 0.0f;

    // THE TOP BAND (STARTUP.md § Main menu), as the building screen hangs its bar.
    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({disp.x * 0.5f, 0.0f}, ImGuiCond_Always, {0.5f, 0.0f});
    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoBackground;
    if (ImGui::Begin("##painting", nullptr, flags))
    {
        const float sp = ImGui::GetStyle().ItemSpacing.y;
        ui::pad_to_loading_band(ImGui::GetTextLineHeightWithSpacing() + 2.0f * (ui::px(10.0f) + sp));
        const char* title = m_loading_save ? "LOADING THE SAVE" : "BUILDING THE WORLD";
        const float tw = ImGui::CalcTextSize(title).x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (ui::px(420.0f) - tw) * 0.5f);
        ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(225, 230, 240, 255));
        ImGui::TextUnformatted(title);
        ImGui::PopStyleColor();
        ImGui::Dummy(ui::px(420.0f, 10.0f));
        ui::draw_generation_wait(m_paint_wait, ui::px(420.0f), "Loading textures",
                                 m_golden_dir.empty());
        paint_top = ImGui::GetWindowPos().y + ImGui::GetWindowSize().y;
    }
    ImGui::End();
    // BL-1901: the drawn nation stays shown through the texture bake, its settle
    // figures filled in (a loaded save has no preview: nothing was drawn).
    if (m_seat_preview && !m_loading_save)
        draw_seat_preview_window(paint_top + ui::px(8.0f));

    if (total == 0 || m_ground.master_current(m_world.home_body))
    {
        std::printf("[begin] the ground is painted (%d chunks) after a %.1f s wait: play opens\n",
                    total,
                    std::chrono::duration<double>(std::chrono::steady_clock::now()
                                                  - m_paint_wait.wait_began).count());
        std::fflush(stdout);
        if (m_loading_save)
        {
            // A load already holds its clock and its series; a new game's opening
            // would clear them. The wait must not land as game days, and sim_loop
            // measures from its own last tick, so only that is re-seeded.
            m_loading_save = false;
            sim_loop resumed;
            resumed.restore(m_sim_loop.sim_tick(), m_sim_loop.day_tick(), m_sim_loop.econ_tick(),
                            m_sim_loop.elapsed_days(), m_sim_loop.speed());
            if (m_net)
                resumed.set_step_limit(m_sim_loop.step_limit()); // BL-1879: the session's hold survives the wait
            m_sim_loop = resumed;
            m_screen   = app_screen::in_game;
            if (m_net_abandon_load)
            {
                // BL-1879: the host was lost while the joined world painted.
                m_net_abandon_load = false;
                exit_to_menu();
            }
        }
        else
        {
            finish_new_game(); // passes the gate now, rebases the clock, opens play
        }
    }
}

/// The live carve (BL-305): the world's politics being DECIDED rather than
/// handed over. It appears when generate_nations opens the carve and stays for
/// the rest of the screen, so the borders grow, settle, and are then staked by
/// the charters — in the order the passes actually do it. WHICH charters
/// depends on the world (BL-1086): with no charter budget they are the roster
/// generation lays at "Placing companies"; on a budget world generation lays no
/// roster, and the rows and markers are the landscape search WINNER's
/// specialists, published once its web is applied (`publish_charter_web`, in
/// finish_campaign_world) — after "Placing buildings", while the field
/// is being proven. No row is marked as the player's there: the seat is drawn
/// at Begin.
///
/// Reads `m_worldgen_progress` and NOTHING else. The world belongs to the
/// worker thread until poll_worldgen adopts it, so every read here is an atomic
/// load; there is no lock, no callback into the generation pass, and no
/// re-entrancy. See generation_progress in world/hard_coded_world.hpp for the
/// publish side and the encoding.
void app::draw_building_carve()
{
    const float map_w = ui::px(420.0f); // BL-1495: chrome scales

    const int gw = m_worldgen_progress.grid_w.load(std::memory_order_relaxed);
    const int gh = m_worldgen_progress.grid_h.load(std::memory_order_relaxed);
    if (gw <= 0 || gh <= 0)
        return; // planetology and deep time are not maps; nothing to show yet

    // Adopt a moved carve at most once a frame. The epoch is the whole point of
    // the copy: a still frame costs zero atomic loads rather than 45,000.
    const uint32_t epoch = m_worldgen_progress.carve_epoch.load(std::memory_order_acquire);
    if (epoch != m_carve_seen)
    {
        m_carve_seen = epoch;
        m_carve_view.resize(static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh));
        for (std::size_t i = 0; i < m_carve_view.size(); ++i)
            m_carve_view[i] = m_worldgen_progress.owner[i].load(std::memory_order_relaxed);
    }
    if (m_carve_view.size() != static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh))
        return;

    // Index -> entity id once the nations exist (see nation_id_base); until then
    // the index IS the key, which is the same palette in a different order.
    const uint32_t id_base = m_worldgen_progress.nation_id_base.load(std::memory_order_relaxed);

    const float cell = map_w / static_cast<float>(gw);
    const float map_h = cell * static_cast<float>(gh);

    ImGui::Dummy({map_w, ui::px(8.0f)});
    ImDrawList*  dl = ImGui::GetWindowDrawList();
    const ImVec2 tl = ImGui::GetCursorScreenPos();
    ImGui::Dummy({map_w, map_h});

    // Unclaimed reads as sea: it is ocean, or land no seed has reached yet.
    dl->AddRectFilled(tl, {tl.x + map_w, tl.y + map_h}, IM_COL32(22, 30, 44, 255));

    // Run-length merged per row. The carve produces large contiguous
    // territories, so one quad per tile would be 45,000 quads a frame to draw a
    // few hundred distinct spans.
    for (int row = 0; row < gh; ++row)
    {
        const std::size_t base = static_cast<std::size_t>(row) * static_cast<std::size_t>(gw);
        int     run_start = 0;
        int16_t run_val   = m_carve_view[base];
        for (int col = 1; col <= gw; ++col)
        {
            // col == gw is a sentinel that always closes the last run.
            const int16_t v = (col < gw)
                ? m_carve_view[base + static_cast<std::size_t>(col)]
                : static_cast<int16_t>(-1);
            if (v == run_val)
                continue;

            if (run_val > 0) // 0 == unclaimed; the sink stores index + 1
            {
                // THE REALM'S OWN COLOUR (BL-1089): once the floor has settled
                // the survivors the tap says which realm each nation index
                // is, and the realm table (pinned from the wizard's last round
                // before the build started) gives its colour — the same slot
                // the player watched it in. Before that publish, or for
                // ownerless ground, the same palette the border band falls
                // back to, keyed by the id the nation will get
                // (ui/presentation.hpp), so the carve never lies about a
                // colour it does not yet know.
                const int  nidx     = run_val - 1;
                const int  npol_n   = m_worldgen_progress.nation_polity_count.load(std::memory_order_acquire);
                bool       by_realm = false;
                ImU32      colour   = 0;
                if (nidx < npol_n)
                {
                    const int32_t pol = m_worldgen_progress.nation_polity[static_cast<std::size_t>(nidx)]
                                            .load(std::memory_order_relaxed);
                    if (pol >= 0) colour = ui::palette::realm_colour(pol, &by_realm);
                }
                if (!by_realm)
                    colour = ui::palette::nation_colour(
                        static_cast<entity_id>(id_base + static_cast<uint32_t>(nidx)));
                dl->AddRectFilled(
                    {tl.x + static_cast<float>(run_start) * cell,
                     tl.y + static_cast<float>(row) * cell},
                    {tl.x + static_cast<float>(col) * cell,
                     tl.y + static_cast<float>(row + 1) * cell},
                    colour);
            }
            run_start = col;
            run_val   = v;
        }
    }

    // The charters' holdings, as they are staked — over the finished carve, in
    // the corporation palette, so a marker reads as a different KIND of claim
    // from the territory under it.
    const int marks = m_worldgen_progress.asset_mark_count.load(std::memory_order_acquire);
    for (int i = 0; i < marks && i < generation_progress::max_asset_marks; ++i)
    {
        const uint32_t m =
            m_worldgen_progress.asset_mark[static_cast<std::size_t>(i)].load(std::memory_order_relaxed);
        const int mc   = static_cast<int>( m        & 0x1FFu);
        const int mr   = static_cast<int>((m >>  9) & 0x1FFu);
        const int slot = static_cast<int>((m >> 18) & 0x3Fu);
        if (mc >= gw || mr >= gh) continue;

        const ImVec2 ctr{tl.x + (static_cast<float>(mc) + 0.5f) * cell,
                         tl.y + (static_cast<float>(mr) + 0.5f) * cell};
        dl->AddCircleFilled(ctr, 3.5f, IM_COL32(10, 12, 18, 220), 8);
        dl->AddCircleFilled(ctr, 2.5f, ui::palette::corp_colour(slot), 8);
    }

    dl->AddRect(tl, {tl.x + map_w, tl.y + map_h}, IM_COL32(52, 60, 76, 255));

    // The carve's own count, stated only once it is true: before Pass 2c there
    // is no final nation count, and the pre-merge seed count is a different
    // (and misleading) number. It moves once, when the borders settle.
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(120, 128, 142, 255));
    ImGui::Text("%d nations", m_worldgen_progress.nation_count.load(std::memory_order_relaxed));
    ImGui::PopStyleColor();

    // The charter ledger — the NON-POSITIONAL half of the corporate pass. A
    // capital figure has nowhere on a map to be, so it goes in a column rather
    // than as an overlay, swatch-matched to its markers above. No name column:
    // the generated name is a std::string decided in Pass 5 and does not cross
    // the atomics-only seam; the names arrive with the finished world.
    const int rows = m_worldgen_progress.corp_row_count.load(std::memory_order_acquire);
    if (rows <= 0)
        return;

    static const char* const focus_name[3] = { "Extraction", "Processing", "Trade" };
    const int player = m_worldgen_progress.player_slot.load(std::memory_order_relaxed);

    ImGui::Dummy({map_w, ui::px(4.0f)});
    for (int c = 0; c < rows && c < generation_progress::max_corp_slots; ++c)
    {
        const int   f   = m_worldgen_progress.corp_focus  [static_cast<std::size_t>(c)].load(std::memory_order_relaxed);
        const int   n   = m_worldgen_progress.corp_assets [static_cast<std::size_t>(c)].load(std::memory_order_relaxed);
        const float cap = m_worldgen_progress.corp_capital[static_cast<std::size_t>(c)].load(std::memory_order_relaxed);

        const ImVec2 sp = ImGui::GetCursorScreenPos();
        dl->AddRectFilled({sp.x, sp.y + ui::px(4.0f)}, {sp.x + ui::px(8.0f), sp.y + ui::px(12.0f)},
                          ui::palette::corp_colour(c));
        ImGui::Dummy({ui::px(14.0f), ImGui::GetTextLineHeightWithSpacing()});
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, c == player ? IM_COL32(225, 230, 240, 255)
                                                         : IM_COL32(120, 128, 142, 255));
        ImGui::Text("%-11s %2d holdings  %8.0f cr%s",
                    (f >= 0 && f < 3) ? focus_name[f] : "?",
                    n, static_cast<double>(cap), c == player ? "   (you)" : "");
        ImGui::PopStyleColor();
    }
}

// ---------------------------------------------------------------------------
// The seat (BL-630, 2026-08-26)
// ---------------------------------------------------------------------------
//
// Which corporation the player runs is DRAWN from a viability shortlist, not
// picked from a screen. The mechanism lives in world/spawn_seat.cpp so the
// headless sweep and the app read one implementation; this function is the
// app-side half — call it, log it, and repair the player-scoped UI caches the
// validation run filled against the provisional pick.
//
// Authority: CORPORATION_GENERATION.md § The spawn shortlist, and the seat.

/// The launch view (see setup_world): the opening frame and the first selection,
/// both read off the PLAYER'S corporation. Called by setup_world, and again once
/// the player is final — after the seat (seat_player) and after the search-less
/// verify path's spend — because the landscape search and the charter budget
/// REPLACE world-gen's roster (BL-977, BL-1042): framed only at setup, the view
/// opened on ground a removed corporation had held (BL-1044 cold review, finding 5).
void app::frame_launch_view()
{
    // START FROM THE PLAIN SURFACE VIEW, every call (cold review round 2): a
    // re-frame must not leave an earlier call's frame and selection standing
    // when the player it now reads holds nothing here — the no-player residual
    // (NR-911), or a player with no building on the launch body — or the game
    // would open framed on a removed corporation's ground. focus_on_surface is
    // what setup_world opens with, so the first call changes nothing.
    if (m_launch_body != null_entity)
        ui::focus_on_surface(m_world, m_ui, m_launch_body);
    m_ui.planetary_center_pending = false;
    m_ui.selected_entity          = null_entity;

    // Frame the opening view on the player's holdings so "where am I" is answered
    // the moment the surface appears, rather than dropping the player onto the whole
    // surface with their few tiles lost in it. Centre on the centroid of the player
    // corp's buildings that sit on the start body and zoom in to a regional framing;
    // if the player has no building there, keep the default whole-surface view.
    // Consumed by body_surface_canvas on its next draw; a later focus_on_surface
    // (deliberate navigation) cancels it via planetary_center_pending.
    {
        // BL-1407: the player IS its nation; its holdings are the nation's own.
        const auto pit = m_world.nations.find(viewing_nation(m_world));
        if (pit != m_world.nations.end())
        {
            long long sum_col = 0, sum_row = 0;
            int n = 0;
            for (entity_id bld_id : pit->second.state_assets)
            {
                const auto bit = m_world.buildings.find(bld_id);
                if (bit == m_world.buildings.end())
                    continue;
                const auto tit = m_world.tiles.find(bit->second.tile);
                if (tit == m_world.tiles.end() || tit->second.body != m_launch_body)
                    continue;
                sum_col += tit->second.grid_x;
                sum_row += tit->second.grid_y;
                ++n;
            }
            if (n > 0)
            {
                m_ui.planetary_center_col     = static_cast<int>(sum_col / n);
                m_ui.planetary_center_row     = static_cast<int>(sum_row / n);
                m_ui.planetary_center_pending = true;
                m_ui.planetary_zoom           = 11.0f;
            }
        }
    }

    // BL-174 strand 2 — a legible first move. The launch view framed who and where
    // but suggested nothing to DO, and the Selection band is not drawn at all with
    // nothing selected, so there was no surface on which to suggest anything.
    // Seeding the selection to the HQ's tile gives the band something to show at
    // launch: the player's own ground, with Construct primed on it (see
    // draw_tile_selection). Derived entirely from world state — no tutorial flag,
    // no timer, nothing persisted, and nothing that can go stale or lie.
    {
        // BL-1407: the seat is a nation, so its capital tile stands where the
        // retired HQ did.
        if (const auto pit = m_world.nations.find(viewing_nation(m_world)); pit != m_world.nations.end())
        {
            const auto tit = m_world.tiles.find(pit->second.capital_tile);
            if (tit != m_world.tiles.end() && tit->second.body == m_launch_body)
                m_ui.selected_entity = pit->second.capital_tile;
        }
    }

}

void app::seat_player()
{
    // BL-1020: the floor and the rank read phase 6's static score of the winner,
    // kept from start_new_game_prelude's search. BL-1901: the autostart paths'
    // draw, unchanged -- its draw seed IS the world seed, after the settle.
    m_seat_result = seat_player_corporation(m_world, m_active_world_params.seed,
                                            m_landscape_winner_score);
    m_seat_draw_seed = m_active_world_params.seed;
    m_seat_draw_kind = seat_draw_world_seed;
    finish_seat(/*picked=*/false);
}

std::uint32_t app::session_draw_seed()
{
    // BL-1901 (STARTUP.md § The seat): "The draw is seeded by a draw seed the
    // session rolls at Begin and records, so it is reproducible and the world
    // seed alone does not reveal the seat." Rolled HERE, in src/core: the one
    // non-deterministic read in the seat, and it is an input (recorded in the
    // save), never a value src/world computes. `--draw-seed` pins it.
    if (m_draw_seed_pinned)
        return m_draw_seed_arg;
    if (!m_session_draw_seed_rolled)
    {
        std::random_device rd;
        m_session_draw_seed        = static_cast<std::uint32_t>(rd());
        m_session_draw_seed_rolled = true;
        std::printf("[seat] the session's draw seed is rolled: %u (pin it with --draw-seed %u)\n",
                    m_session_draw_seed, m_session_draw_seed);
        std::fflush(stdout);
    }
    return m_session_draw_seed;
}

void app::reset_session_draw_seed()
{
    m_session_draw_seed_rolled = false;
    m_session_draw_seed        = 0;
}

finish_before_settle_hook app::seat_draw_hook(wizard_world_cache* slot, std::int32_t epoch_year)
{
    // Only the paths that draw early; a `--seat` names the seat instead, and an
    // interactive `--spectate` seats nobody, a --draw-seed notwithstanding.
    const bool early = (m_seat_draw_early || m_draw_seed_pinned)
                    && !(m_seat_draw_early && m_ui.spectating);
    if (!early || m_seat_pick_arg >= 0 || slot == nullptr)
        return {};
    const std::uint32_t ds = session_draw_seed();
    // THE WORKER HALF (seat_preview.hpp § The thread boundary): called on the
    // worker that owns the world, synchronously inside the finish, so the read
    // races nothing. It copies plain data out and publishes it under the slot's
    // mutex; the main thread never reads the world through it.
    return [slot, ds, epoch_year](const world& w, const generation_report& rep,
                                  const finish_campaign_result& fin) {
        std::shared_ptr<const ui::seat_preview> p =
            ui::build_seat_preview(w, rep, fin.search.winner_score, ds, epoch_year);
        std::printf("[seat] drawn %u (%s) by draw seed %u before the settle: %d majors ranked, "
                    "%d above the floor; the preview is published\n",
                    static_cast<unsigned>(p->nation), p->name.c_str(), ds,
                    p->ranking.major_count, p->ranking.shortlist_size);
        std::fflush(stdout);
        std::lock_guard lk(slot->preview_mx);
        slot->preview = std::move(p);
    };
}

void app::poll_seat_preview()
{
    const std::shared_ptr<wizard_world_cache> slot = m_preview_slot.lock();
    if (!slot)
        return;
    std::lock_guard lk(slot->preview_mx);
    if (slot->preview && slot->preview != m_seat_preview
        && !(m_seat_preview && m_seat_preview->settled && m_seat_preview->nation == slot->preview->nation))
        m_seat_preview = slot->preview;
}

std::vector<app::seat_major> app::seat_majors() const
{
    // BL-1281 (STARTUP.md § The seat; GLOSSARY.md § Major nation): a MAJOR is a
    // nation home to a specialist, and its champion is that specialist. The
    // ranking already lists every specialist in static-score order, so a walk
    // of it in order meets each major at its champion -- the rows come out in
    // the champions' rank order, and a nation met twice keeps its first.
    // BL-1407: the ranking IS over the majors (the seat is a nation), so each
    // candidate is one row, in rank order; the seat a pick takes is the nation.
    std::vector<seat_major> out;
    for (std::size_t i = 0; i < m_seat_result.candidates.size(); ++i)
    {
        const entity_id nation = m_seat_result.candidates[i].nation;
        if (nation == null_entity || m_world.nations.find(nation) == m_world.nations.end())
            continue;
        out.push_back({nation, nation, static_cast<int>(i)});
    }
    return out;
}

void app::start_queue_now()
{
    if (m_world.build_queue.empty())
        return;
    if (const queued_start_report qr = start_queued_builds(m_world, m_registry);
        qr.started > 0 || qr.dropped > 0)
    {
        m_ground.touch();
        if (qr.dropped > 0)
            m_ui.construction.last_message =
                "A queued building could no longer be built there; its cost was returned.";
    }
}

corp_command_result app::player_command(const corp_command& in, entity_id* out_building)
{
    // BL-1407 (Ben, 2026-10-23: the player IS its nation): every press the UI
    // files as the seat acts AS THE NATION — `corp == as_nation ==
    // player_entity`, the actor the seam pays from the treasury and holds every
    // building, unit, convoy and trade under (disband, withdraw and hold-convoy
    // included). A command that already names the nation is left as it was.
    corp_command cmd = in;
    if (cmd.corp == viewing_seat(m_world) && viewing_nation(m_world) != null_entity)
        cmd.as_nation = cmd.corp;
    // BL-1879: in a networked game a press is a session command. It lands on every
    // instance at a step boundary, through the same seam; here it is only queued.
    if (m_net)
    {
        if (out_building != nullptr)
            *out_building = null_entity;
        m_net->submit(cmd);
        return corp_command_result::applied;
    }
    const corp_command_result r = apply_corp_command(m_world, m_registry, cmd, out_building);
    m_play_log.command(m_world, cmd, r, m_sim_loop.day_tick(), "player");
    if (r != corp_command_result::applied) audio::note_ui("ui_refused"); // SOUND.md § 3
    return r;
}

void app::open_play_log(const std::string& loaded_from)
{
    if (m_net)
        return; // BL-1879: a networked game's presses are the session's record, not this log's
    // A seated session only: --verify never allows it, and a spectated session
    // has nobody whose play there is to compare (AI_OPPONENT.md § 10i).
    if (!m_play_log_allowed || m_ui.spectating || viewing_nation(m_world) == null_entity)
        return;
    m_play_log.open(m_world, m_last_econ_report, m_active_world_params.seed,
                    static_cast<int>(m_active_world_params.epoch_year), m_sim_loop.day_tick(),
                    // "picked" means named (`--seat`, verify.take_seat), not
                    // drawn: every seat now lands through take_seat_pick.
                    loaded_from.empty() && m_seat_picked_nation != null_entity
                        && m_seat_draw_kind == seat_draw_pinned,
                    loaded_from);
}

corp_command_result app::take_seat_pick(entity_id nation)
{
    // THE PICK IS A GAME ACT (Ben, 2026-09-24): it goes through the command
    // seam as `corp_verb::take_seat`, the same record an agent issues. BL-1281
    // (Ben, 2026-10-10): the pick NAMES A MAJOR NATION; BL-1407: and that nation
    // IS the seat (the player is its nation). This is the PRE-PLAY host, so it
    // owns the phase half of the validation and the one the seam cannot do --
    // the nation must be one the screen OFFERS, a major of this world. AN
    // UNTRUSTED INPUT (io-standing-rules.md, AI-facing seam): a minor, a
    // non-nation id, or an id naming nothing is rejected whole, and everything
    // is checked before anything moves.
    if (nation == null_entity || m_world.nations.find(nation) == m_world.nations.end())
        return corp_command_result::rejected_invalid;
    bool offered = false;
    for (const seat_major& m : seat_majors())
        if (m.nation == nation)
            offered = true;
    if (!offered) // a minor nation cannot be played
        return corp_command_result::rejected_invalid;

    corp_command cmd;
    cmd.tick      = static_cast<int>(m_world.current_econ_tick);
    cmd.corp      = nation;
    cmd.as_nation = nation;
    cmd.verb      = corp_verb::take_seat;
    const corp_command_result r = apply_corp_command(m_world, m_registry, cmd);
    if (r != corp_command_result::applied)
        return r;
    m_seat_result.seated = nation;
    m_seat_picked_nation = nation;
    finish_seat(/*picked=*/true);
    return r;
}

void app::finish_seat(bool picked)
{
    // The player-scoped history caches were filled through the validation run
    // against whichever nation the GENERATOR provisionally named, so at this
    // instant they belong to somebody else. BL-1407: the player's money is its
    // nation's treasury; the series opens at today's treasury.
    m_balance_history.clear();
    m_income_history.clear();
    m_net_history.clear();
    m_expenditure_history.clear();
    if (const float* p = purse_of(m_world, viewing_seat(m_world)); p != nullptr)
        ui::push_capped(m_balance_history, *p);

    // Printed alongside the other start_new_game phase lines. AN UNMET FLOOR IS
    // SAID OUT LOUD (CORPORATION_GENERATION.md: "a viability signal to be read,
    // not a failure to be hidden") — nothing here patches a seat to make the
    // shortlist non-empty. The static score is what gated; the treasury is
    // printed beside it as the information it is.
    const char* name = "(none)";
    if (const auto nit = m_world.nations.find(m_seat_result.seated); nit != m_world.nations.end())
        name = nit->second.name.c_str();
    // BL-1407: THE SEAT IS ONE MAJOR NATION, stated where it binds: counted, not
    // assumed. A world whose charter walk chartered no champion has no major to
    // seat, and that is said out loud here and never patched.
    const bool seated_major = is_major_nation(m_world, viewing_seat(m_world));
    // BL-1076: say HOW the seat was taken. A pick names its nation id so a log
    // reader can re-issue it (`--seat <id>`); a draw names why nobody was asked.
    // The ranking the draw walks, in its order, so a log reader (and
    // tools/verify/seat_pick_check.js) can name another nation to pick.
    for (const spawn_seat_candidate& c : m_seat_result.candidates)
        std::printf("[seat] ranked %u landscape %.4f%s\n", static_cast<unsigned>(c.nation),
                    c.landscape, c.shortlisted ? "" : "  (below the floor)");
    // BL-1281: the MAJORS a seat may take -- the ids `--seat
    // <nation-id>` takes. BL-1407: the "champion" a pick seats is the nation.
    for (const seat_major& m : seat_majors())
        std::printf("[seat] major %u champion %u\n", static_cast<unsigned>(m.nation),
                    static_cast<unsigned>(m.champion));
    if (picked && m_seat_drawn_because != nullptr)
        std::printf("[seat] drawn %u by draw seed %u (take_seat, nation %u) — %s\n",
                    static_cast<unsigned>(m_seat_result.seated), m_seat_draw_seed,
                    static_cast<unsigned>(m_seat_picked_nation), m_seat_drawn_because);
    else if (picked)
        std::printf("[seat] picked %u (take_seat, nation %u)\n",
                    static_cast<unsigned>(m_seat_result.seated),
                    static_cast<unsigned>(m_seat_picked_nation));
    else
        std::printf("[seat] drawn %u — %s\n", static_cast<unsigned>(m_seat_result.seated),
                    m_seat_drawn_because ? m_seat_drawn_because : "no player to ask");
    std::printf("[start_new_game] seat: %s — shortlist %d of %d majors%s%s\n",
                name, m_seat_result.shortlist_size, m_seat_result.major_count,
                m_seat_result.floor_unmet
                    ? (picked ? "   <-- VIABILITY FLOOR UNMET (every major marked; the pick stands)"
                              : "   <-- VIABILITY FLOOR UNMET (no seat on scored ground; lowest id seated)")
                    : "",
                seated_major ? "" : "   <-- NO MAJOR SEATED (world.hpp, player_entity)");
    for (const spawn_seat_candidate& c : m_seat_result.candidates)
        if (c.nation == m_seat_result.seated)
            std::printf("[start_new_game] seat card: landscape %.4f (%d of %d holdings on "
                        "scored ground)  treasury %.0f cr  trailing net %.0f cr over %d "
                        "month(s)  [information, not the gate]\n",
                        c.landscape, c.holdings_scored, c.holdings,
                        static_cast<double>(c.balance), static_cast<double>(c.trailing_net),
                        c.quarters_read);
    std::fflush(stdout);

    // The player is final now: frame the launch view on THEIR holdings.
    frame_launch_view();
}

void app::start_new_game_prelude()
{
    // Cold review (sprint 79): a new world starts from the single-player
    // viewpoint; a multiplayer session sets its seat after the world is built.
    set_viewing_nation(null_entity);
    // Phase timing, printed once per campaign start. Added while diagnosing the
    // AppHangB1 kills (NR-209/NR-210): this whole function runs on the main
    // thread with the UI frozen, so its wall clock IS the unresponsive window
    // Windows judges the app by. Keep it — the cost moves as the world grows.
    const auto t0 = std::chrono::steady_clock::now();
    auto mark = [last = t0](const char* phase) mutable {
        const auto now = std::chrono::steady_clock::now();
        std::printf("[start_new_game] %-24s %6lld ms\n", phase,
                    static_cast<long long>(
                        std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count()));
        std::fflush(stdout);
        last = now;
    };

    // Reset the sim clock so the campaign starts now, not at app construction —
    // constructing a fresh sim_loop rebases its internal timer to the current wall
    // clock. Speed comes from the Lua config loaded by init.lua in run().
    {
        // A user-edited init.lua that omits or renames `config` must fail with a
        // clean message (BL-110 / BL-363), not an unchecked nil->table conversion.
        sol::object cfg_obj = m_lua.state()["config"];
        if (cfg_obj.get_type() != sol::type::table)
            throw std::runtime_error(
                "scripts/init.lua: expected a global table named 'config' "
                "(e.g. config = { default_speed = 2 }); found "
                + std::string(cfg_obj.get_type() == sol::type::lua_nil
                              ? "nothing" : "a non-table value"));
        sol::table cfg = cfg_obj;
        m_sim_loop = sim_loop();
        // A new game opens PAUSED (Ben, 2026-11-19; TIME_CONTROLS.md § Opening state):
        // `default_speed` is the tier the first press of play starts, not a
        // running clock the player lands into.
        const int resume = std::clamp(cfg.get_or("default_speed", 2), 1, sim_loop::max_speed);
        m_sim_loop.set_speed(0);
        m_prev_speed = resume;
    }

    // --- BL-1085: THE PRESENTATION HALF, AND NOTHING THAT MOVES THE WORLD ----
    //
    // The world in m_world is FINISHED: the worker that built it (round 6's,
    // or the cold one) ran `finish_campaign_world` -- the genesis history, the
    // survey states, the band, the recipe passes, the landscape search and the
    // winner's apply, the twelve-tick settle -- so the search block that sat
    // here until 2026-09-24 (~20 s on the UI thread, BL-1078's freeze) and the
    // batched validation run poll_worldgen ran after it are gone, obsoleted
    // (Ben, 2026-09-24). What remains is what STARTUP.md § Handoff item 2
    // names: the epoch formatter, zoom/focus/frame, the registry's
    // presentation half (reach budget, works, tech tree, the
    // unpriced-basket report). The balance series from the
    // filed returns is seeded in finish_new_game, once the seat is known.
    setup_presentation(m_pending_world_params);
    mark("setup_presentation");
    finish_economy_presentation();
    mark("economy_presentation");
}

void app::adopt_settle_readings(settle_readings&& r)
{
    // BL-1321 (STARTUP.md § Handoff, "Their READINGS do have a reader", Ben
    // 2026-10-13): every per-quarter figure a surface shows opens on the last
    // settle tick's value, never on a "no data yet" dash. The report feeds the
    // building card's profit row, the header's net and every ledger that reads
    // m_last_econ_report; the standings feed the Corporations panel; each settle
    // tick's market sample is one point of the price series, sampled exactly as
    // record_histories samples a live tick. PRESENTATION ONLY: these are copies
    // the settle took off its own results, and nothing in the world reads them,
    // so no simulated value moves. Calendar-dated records (comms, the deposit
    // series' sample days, the rank history) still take nothing from the settle.
    m_last_econ_report    = std::move(r.last.report);
    m_last_corp_standings = std::move(r.last.standings);
    stamp_standings_for_viewer(m_last_corp_standings, viewing_seat(m_world)); // BL-1882: this client's books
    m_market_history.clear();
    for (const std::vector<settle_market_sample>& row : r.market_ticks)
        for (const settle_market_sample& ms : row)
        {
            const auto mit = m_world.markets.find(ms.market);
            if (mit == m_world.markets.end())
                continue;
            auto& mh = m_market_history[ms.market];
            for (std::size_t res = 0; res < resource_count; ++res)
            {
                if (mit->second.base_price[res] <= 0.0f)
                    continue; // resource not traded here (record_histories' rule)
                ui::push_capped(mh[res].price,  ms.price[res]);
                ui::push_capped(mh[res].supply, ms.supply[res]);
                ui::push_capped(mh[res].demand, ms.demand[res]);
            }
        }
    std::printf("[begin] settle readings handed to play: %s; %zu building rows, %zu corp budgets, "
                "%zu standings, %zu month(s) of price series on %zu markets\n",
                r.filled ? "filled" : "EMPTY (no settle ran)",
                m_last_econ_report.buildings.size(), m_last_econ_report.budgets.size(),
                m_last_corp_standings.size(), r.market_ticks.size(), m_market_history.size());
    std::fflush(stdout);
}

void app::finish_new_game()
{
    // BL-1246 (STARTUP.md § Handoff — the ground pre-bakes behind the
    // handoff): play does not open on a half-painted ground. If the home
    // body's master is still baking, wait for it on the loading screen
    // ("Loading textures"); that screen calls back here when it lands.
    // Before the clock rebase below, so the wait never lands as game days.
    int paint_ready = 0, paint_total = 0;
    m_ground.master_progress(m_world.home_body, paint_ready, paint_total);
    // Current, not merely complete: the adoption's snapshot may still be
    // sweeping, and a chunk it moves is not painted until it re-bakes.
    if (m_ground_prebake_on && !m_ground_bake_all && paint_total > 0
        && !m_ground.master_current(m_world.home_body))
    {
        if (m_screen != app_screen::painting_ground)
        {
            m_paint_wait.begin_wait();
            m_paint_wait.stage_count.store(1, std::memory_order_relaxed);
            m_paint_t0 = std::chrono::steady_clock::now();
            m_screen = app_screen::painting_ground;
            std::printf("[begin] painting the ground: waiting on the home master (%d of %d chunks landed)\n",
                        paint_ready, paint_total);
            std::fflush(stdout);
        }
        return;
    }
    if (m_ground_prebake_on && !m_ground_bake_all && paint_total > 0)
    {
        // The pre-bake's whole cost, said once as play opens: master chunk
        // bakes, and how many of them were re-bakes a round boundary forced.
        const ground_layer::bake_stats& bs = m_ground.bake_counters();
        char waited[64] = "no wait at the seat";
        if (m_screen == app_screen::painting_ground)
            std::snprintf(waited, sizeof waited, "after a %.1f s wait",
                          std::chrono::duration<double>(std::chrono::steady_clock::now()
                                                        - m_paint_t0).count());
        std::printf("[begin] the ground is painted: %s; %llu master chunk bakes for %d chunks "
                    "(%llu re-bakes, %llu of them as %llu windows: %.1f Mpx re-baked whole + "
                    "%.1f Mpx in windows)\n",
                    waited,
                    static_cast<unsigned long long>(bs.chunk_bakes), paint_total,
                    static_cast<unsigned long long>(bs.chunk_rebakes),
                    static_cast<unsigned long long>(bs.chunk_patches),
                    static_cast<unsigned long long>(bs.patch_windows), bs.rebake_px / 1e6,
                    bs.patch_px / 1e6);
        std::fflush(stdout);
    }
    // THE BALANCE SERIES FROM THE RETURNS THE SETTLE FILED (STARTUP.md
    // § Handoff, item 2; BL-1085). The twelve pre-game ticks ran inside the
    // worker with no presentation half of their own -- no agency comms, no
    // calendar-dated history samples (the ticks have no calendar). Their
    // READINGS are handed across at adoption (adopt_settle_readings, BL-1321:
    // the last report, the standings, the price series) -- so the header sparkline and the Budget ledger's profit
    // chart are seeded HERE, from the seated corp's own filed returns: the
    // opening capital, then each settle quarter's closing balance, income and
    // expenditure, oldest first, exactly the samples the old validation run
    // recorded live. Seeded after the seat because the series is the player's.
    {
        m_balance_history.clear();
        m_income_history.clear();
        m_net_history.clear();
        m_expenditure_history.clear();
        // BL-1407: the player's money is its nation's treasury.
        if (const float* p = purse_of(m_world, viewing_seat(m_world)); p != nullptr)
            ui::push_capped(m_balance_history, *p);
    }

    // Rebase the clock one last time. sim_loop measures from construction, so without
    // this the wall-clock cost of building the world and running the settle
    // would land as elapsed in-game days on the first frame of play.
    {
        const int speed = m_sim_loop.speed();
        m_sim_loop = sim_loop();
        m_sim_loop.set_speed(speed);
        m_last_orbit_days = 0.0;
    }

    open_play_log(std::string());
    ui::reset_unit_designer(m_ui); // a draft belongs to the world it was drafted in
    ui::reset_ship_ui(m_ui); ui::reset_wing_ui(m_ui);       // BL-1450: so do a wing card's held missions and queued order
    ui::reset_diplomacy_ui(m_ui);  // BL-1462: and the Diplomacy ledger's declaration, history and caches
    m_screen = app_screen::in_game;
}

void app::ensure_works_loaded()
{
    if (m_works.size() > 0) return;
    // A malformed works.lua fails HERE, alongside the other data-layer errors,
    // rather than midway through world generation. load_from_lua validates the
    // table and throws; works_registry.cpp says what it enforces.
    m_lua.load("scripts/works.lua");
    m_works.load_from_lua(m_lua);
}

void app::load_recipe_registry()
{
    // Load the Lua data layer, then build the registry from it (protected calls).
    m_lua.load("scripts/recipes.lua");
    m_lua.load("scripts/economy.lua");
    m_registry.load_from_lua(m_lua);
}

void app::load_economy()
{
    // THE VERIFY PATH (run_verify, its `new_world`): a world built inline by
    // setup_world, unsearched and unsettled, given its economy here. Begin no
    // longer comes this way (BL-1085): its world arrives finished from the
    // worker, registry included, and runs only `finish_economy_presentation`.
    load_recipe_registry();

    // BL-433: gate the roster on the campaign's era band. Must happen HERE, after
    // the load (which resets the band to `any`) and before anything browses
    // recipes — the default-recipe authoring below is the first such reader.
    //
    // THE BAND IS THE WORLD'S OWN (BL-1101, Ben 2026-09-24): derived at the
    // Industrialisation fold from the history's industry state and carried on
    // `world::campaign_band`, never from the epoch. A world whose history
    // never reached the Industrial rung opens on the ancient roster — no
    // Launchpad, no petroleum, propellant or spacecraft chains — and one whose
    // history did sees everything. Ids are untouched either way: the filter
    // masks, it does not remove. ONE function names it
    // (`campaign_band_from_world`, world/finish_campaign_world): the round-6
    // worker, this path, `load_game_from` and the harness mirror band through
    // the same body, so a save opens on the band its world earned and a
    // harness never bands differently from the app.
    m_registry.set_era(campaign_band_from_world(m_world));

    // Author processing recipes onto generated assets. The recipe id is a registry
    // index, unknown at generation time, so it is assigned here once the registry
    // exists.
    //
    // The loop that used to sit here now lives in world/ as assign_default_recipes
    // (2026-08-17). It was a world-generation invariant enforced by the UI's
    // startup sequence, so every path that builds a world WITHOUT app — the
    // headless harnesses, --serve, --verify — ran generated processors that could
    // never produce, reported as ordinary idleness. 20.3% of processing
    // building-ticks in tier_margin, silently dragging the BL-436 calibration.
    // BL-1217 D6: an unwanted default unplaces its processor (world build only;
    // a loaded or settled world has no recipe-less processor to remove).
    assign_default_recipes(m_world, m_registry, "load_economy");

    finish_economy_presentation();
}

void app::finish_economy_presentation()
{
    // BL-323 S2b: mirror the reach budget onto ui_state so every placement surface
    // filters on the same number the authoritative gate uses. Done here, once, right
    // after the registry is in hand — a surface that filtered on a different budget
    // would offer tiles construct_building then refuses.
    m_ui.max_logistics_reach = m_registry.construction().max_logistics_reach;

    // BL-321 Era -1 works table. Usually already loaded by now — world
    // generation needs it and runs first — but kept here so the ordering is
    // stated in both places and neither can quietly stop loading it.
    ensure_works_loaded();

    // BL-652 — AN INJECTOR THAT CANNOT PRICE A BASKET ENTRY SAYS SO.
    //
    // Both demand-basket injectors skip a resource whose market base_price is 0,
    // and that skip is silent: an authored-but-unpriced basket entry is
    // indistinguishable, from every total downstream, from a channel nobody ever
    // wrote. Two separate bugs hid behind that silence on one day in August 2026,
    // and NEITHER FAILED — each quietly answered a question about a different
    // world. It is always a missing script or an authoring error, never intent.
    //
    // Reported HERE because this is the first moment both halves exist together:
    // the era-resolved baskets (set_era, above) and the generated markets that
    // carry base_price. Once per campaign start, one line per (channel,
    // resource), never per market or per tick. The headless counterpart is
    // demand_census's R5 row, which FAILS rather than warns.
    {
        const std::vector<unpriced_basket_entry> unpriced =
            unpriced_basket_entries(m_world, m_registry);
        for (const unpriced_basket_entry& e : unpriced)
            std::fprintf(stderr,
                         "ProjectIo: [demand-basket] the %s basket wants '%s', which NO market "
                         "prices (base_price 0) - the injector will discard it in silence. "
                         "Either scripts/world_gen.lua omits it from kepler_market.base_price, "
                         "or the basket names a good it should not.\n",
                         e.channel, resource_names::name_of(e.resource).c_str());
        if (!unpriced.empty())
            std::fflush(stderr);

        // BL-1179 (shelf spoilage): the same once-per-start report for a good
        // some market prices whose shelf never spoils — every good spoils, by
        // the ruling (MARKETS.md § The shelf spoils), so a missing rate is an
        // authoring gap in scripts/economy.lua's shelf_spoilage table.
        const std::vector<resource_type> unspoiled = unspoiled_priced_goods(m_world, m_registry);
        for (const resource_type r : unspoiled)
            std::fprintf(stderr,
                         "ProjectIo: [shelf-spoilage] '%s' is priced but carries no shelf spoilage "
                         "rate - its shelf stock never drains. Add it to economy.shelf_spoilage "
                         "in scripts/economy.lua.\n",
                         resource_names::name_of(r).c_str());
        if (!unspoiled.empty())
            std::fflush(stderr);
    }

}

void app::step_economy()
{
    // Per-phase accumulators over the process lifetime, dumped by the
    // validation-run timing in finish_new_game. File-local plumbing for the 2026-08-12 stall
    // hunt; costs two clock reads per phase when nothing reads the totals.
    using clk = std::chrono::steady_clock;
    auto& acc = step_economy_phase_ms();
    auto t = clk::now();
    auto lap = [&](int i) {
        const auto now = clk::now();
        acc[static_cast<std::size_t>(i)] +=
            std::chrono::duration_cast<std::chrono::microseconds>(now - t).count() / 1000.0;
        t = now;
    };

    // THE WORLD HALF IS ONE FUNCTION (BL-1085): `run_settle_tick`, the tick the
    // worker's settle ran twelve times and every harness runs -- convoys,
    // the economy step and dispatch, the clear, the budget and nation step,
    // the tech gates, the standings and the exits, in that order and for the
    // reasons its own header gives. The cadence key (BL-568): this counter
    // advances by exactly one per step across the settle, live play and
    // --verify, which is the schedule every harness certifies. BL-409: under
    // spectate the session has no human seat, so the strategic tier evaluates
    // every corp -- the player's included; default false, so an ordinary
    // played session runs exactly as before.
    std::array<clk::time_point, k_campaign_settle_lap_count + 1> lap_clock{};
    settle_tick_hooks hooks;
    hooks.lap_clock = &lap_clock;
    settle_tick_result tick = run_settle_tick(m_world, m_registry,
                                              static_cast<int>(m_econ_steps++),
                                              static_cast<int>(m_sim_loop.day_tick()),
                                              m_ui.spectating, &hooks);
    for (int i = 0; i < k_campaign_settle_lap_count; ++i)
        acc[static_cast<std::size_t>(i)] +=
            std::chrono::duration_cast<std::chrono::microseconds>(
                lap_clock[static_cast<std::size_t>(i + 1)] - lap_clock[static_cast<std::size_t>(i)])
                .count() / 1000.0;
    t = lap_clock[k_campaign_settle_lap_count];
    // BL-262: this tick's standing profile for the Corporations panel; the
    // report for the ledgers (their read slice is saved: save_game.hpp part 5).
    m_last_econ_report    = std::move(tick.report);
    m_last_corp_standings = std::move(tick.standings);
    stamp_standings_for_viewer(m_last_corp_standings, viewing_seat(m_world)); // BL-1882: this client's books
    ui::battle_viewer_note_dispatches(m_ui, m_last_econ_report.battle_dispatches); // BL-1750: the step's catch-up days
    ui::note_rocket_losses(m_world, m_last_econ_report.rocket_losses, m_ui);       // BL-1925: and its rockets lost
    const auto& flows     = tick.flows;

    // Post-step presentation (BL-361: extracted to core/session_history.cpp): the
    // convoy-loss notes and the per-tick history recorders behind the header
    // sparkline, ledger graphs and resource drill-downs. Nothing here feeds back
    // into the simulation. The comms feeds that sat here retired with the dock
    // (Ben, 2026-11-19; LAYOUT.md), so phases [6] and [7] now read ~0.
    {
        lap(6);
        session_history::note_convoy_losses(m_world, m_last_econ_report, m_ui);       // BL-1534
        lap(7);
        session_history::history_stores h{
            m_balance_history, m_income_history, m_expenditure_history,
            m_market_history, m_building_rank_hist };
        session_history::record_histories(m_world, m_registry, m_last_econ_report,
                                          flows, m_ui, h);
        if (float net = 0.0f; ui::nation_operating_net(m_world, viewing_seat(m_world), net))
            ui::push_capped(m_net_history, net);
        // Strategy readout (BL-411): consume this tick's new decision-ring
        // entries and advance the rolling window one quarter. Same recorder
        // pattern as record_histories — once per econ tick, never per frame —
        // so the ledger's draw path only ever reads prebuilt aggregates.
        ui::record_strategy_readout(m_world, m_strategy_readout);
        // The play log's quarter line (core/play_log.hpp): an observation of
        // the world just stepped, read through `const world&` only.
        m_play_log.quarter(m_world, m_last_econ_report, m_sim_loop.day_tick());
    }
    lap(8); // history recorders
}

world_params app::fresh_world_params() const
{
    world_params p{};
    if (m_epoch_year_set) p.epoch_year = m_epoch_year_override;
    return p;
}

void app::setup_world(world_params params)
{
    // THE VERIFY PATH (run_verify, its `new_world`; BL-1085). Begin no longer
    // comes through here: its world arrives from the worker with the genesis
    // history and survey states already in it (`finish_campaign_world`), and
    // Begin runs `setup_presentation` alone. A world is absent here only when
    // the caller did not go through a worker, so it is generated inline.
    // World-gen balance values (BL-236): loaded here, ahead of load_economy's
    // recipes/economy pass, since make_hard_coded_world runs before it. A missing
    // or malformed world_gen.lua throws (BL-110's protected-call-throws-on-error
    // rule), so a broken mod script fails loudly rather than silently reverting.
    if (m_world.bodies.empty())
    {
        world_gen_config gen_cfg;
        m_lua.load("scripts/world_gen.lua");
        gen_cfg.load_from_lua(m_lua);
        m_generation_report = generation_report{};
        ensure_works_loaded(); // BL-321: an input to generation, not to the economy.
        m_world = make_hard_coded_world(params, &m_generation_report, gen_cfg,
                                        nullptr, &m_works);
        ui::reset_site_finder(); // the last world's grid and quotes name its tiles, not these
    }

    // Bridge PLANETOLOGY's per-body dated history + checkpoints into the world
    // history log's genesis + checkpoint chapters (BL-208). generation_report is
    // presentation-only and never otherwise reaches `world` — this is that bridge,
    // and it must run exactly once per generation (not idempotent).
    seed_genesis_history(m_world, m_generation_report);
    pin_nation_colours_from_report(); // BL-1089: a cold build derives the realms' colours from the report

    setup_presentation(params);

    // Seed survey states (BL-067): home (and the star) open surveyed; every other
    // body opens hidden until the player's nation maps it.
    init_survey_states(m_world);

    // BL-1452: THE VERIFY WORLD IS A LIVE WORLD. It runs no settle, so its first step
    // is a live one, as a loaded save resumes (`m_econ_steps = settle + env.econ_tick`)
    // and as Begin hands over: stamped from k_campaign_settle_ticks, so the settle's
    // surplus cap, its garrison repost and its held stocks never apply to a script.
    m_econ_steps = static_cast<uint64_t>(k_campaign_settle_ticks);
}

void app::setup_presentation(const world_params& params)
{
    m_active_world_params = params;          // remember the descriptor the live world was built from

    // BL-705: the tick calendar counts from the year the world was GENERATED at,
    // not from a constant. This and the load path below are the only two places
    // m_active_world_params is assigned, so they are the two places that publish
    // it. Display only — nothing simulated reads it back.
    ui::fmt::set_campaign_epoch_year(static_cast<int>(params.epoch_year));

    m_ui.war_notices = war_notice_state{}; // no notice for what came before
    m_ui.pinned = pinned_items_state{};    // a new world's ids name nothing of the old one's

    // Set the initial solar zoom so the default view covers roughly 5 AU.
    // The auto-fit scale at zoom 1 shows max_radius_au; dividing it by 5 zooms
    // in so that 5 AU fills the same screen extent.
    {
        float max_radius_au = 0.0f;
        for (const auto& [id, body] : m_world.bodies)
            max_radius_au = std::max(max_radius_au, body.orbital_radius_au);
        if (max_radius_au > 0.0f)
            m_ui.solar_zoom = max_radius_au / 5.0f;
    }

    // Open on the corporation's home planet (its surface). Fall back to the
    // lowest-id tiled body, then any body, if no home is set.
    entity_id start_body = m_world.home_body;
    if (start_body == null_entity && !m_world.bodies.empty())
    {
        entity_id fallback = m_world.bodies.begin()->first;
        entity_id tiled    = null_entity;
        for (const auto& [id, _] : m_world.bodies)
        {
            fallback = std::min(fallback, id);

            const bool has_tiles = std::any_of(
                m_world.tiles.begin(), m_world.tiles.end(),
                [id](const auto& kv) { return kv.second.body == id; });
            if (has_tiles && (tiled == null_entity || id < tiled))
                tiled = id;
        }
        start_body = (tiled != null_entity) ? tiled : fallback;
    }

    // The game opens looking at the home planet's surface — the bottom rung.
    // Routed through the shared focus helper rather than poking ui_state.
    ui::focus_on_surface(m_world, m_ui, start_body);

    // The launch view: framed on the player's holdings, the HQ's tile selected.
    m_launch_body = start_body;
    frame_launch_view();

    // Open on plain terrain — no lens imposed at campaign start. A click only ever
    // updates the Selection element; it never re-skins the canvas, so the canvas
    // should likewise start unskinned and let the player pick a lens deliberately
    // from the strip. (Reverses BL-013's Corporation-default.) Single-select with a
    // null state — re-clicking the active lens clears back here. See LENSES.md.
    m_ui.overlay = overlay_mode::none;

}

/// Frame-budget instrument (BL-249), shared by render()'s phase marks and the
/// verify API's frame_csv tap (verify_api.cpp — declared in app.hpp now that the
/// two live in different translation units). A process-wide static rather than an
/// app member for the same reason it was a function-local one: the instrument
/// stays one include plus a handful of calls, liftable after the v0.1.0 audit
/// without touching app's declared state.
ui::frame_stats& frame_stats_instance()
{
    static ui::frame_stats s;
    return s;
}

std::array<double, 11>& step_economy_phase_ms()
{
    static std::array<double, 11> acc{};
    return acc;
}

void app::process_events(bool& running)
{
    SDL_Event event;
    while (SDL_PollEvent(&event))
    {
        ImGui_ImplSDL3_ProcessEvent(&event);
        // Quit on the app-level quit OR the window's close (X) button. SDL3 delivers
        // the title-bar close as SDL_EVENT_WINDOW_CLOSE_REQUESTED, distinct from
        // SDL_EVENT_QUIT; without handling it, clicking X leaves the process running
        // with no visible window. Treat either as "shut the app down".
        if (event.type == SDL_EVENT_QUIT ||
            event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
        {
            // NR-256 diagnostic: name which exit fired, so an unattended
            // termination separates "stray close event" from "shell reaped us".
            std::printf("[exit] %s\n", event.type == SDL_EVENT_QUIT
                                           ? "SDL_EVENT_QUIT"
                                           : "SDL_EVENT_WINDOW_CLOSE_REQUESTED");
            std::fflush(stdout);
            running = false;
        }
        else if (event.type == SDL_EVENT_KEY_DOWN)
            handle_key_down(event.key);
        else if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED)
            m_ui_scale_apply_pending = true; // BL-1495: the UI fits the new height
        else if (event.type == SDL_EVENT_WINDOW_RESIZED && !m_settings.fullscreen)
        {
            // Remember a free drag-resize so it persists across launches. Only
            // in-memory here; save_settings() runs once on clean exit (run()).
            m_settings.window_w = event.window.data1;
            m_settings.window_h = event.window.data2;
        }
    }
}

void app::handle_key_down(const SDL_KeyboardEvent& key)
{
    // F12 captures regardless of focus — needs the renderer, so it stays outside
    // the binding table.
    if (key.scancode == SDL_SCANCODE_F12)
    {
        m_capture_requested = true;
        return;
    }

    // F11 toggles the frame-budget HUD (BL-249). Outside the binding table for the
    // same reason F12 is: the table routes through ui::canvas_command, and this is a
    // dev instrument, not part of the shared canvas vocabulary the verify scripts
    // drive. Toggle rule — pressing F11 while the HUD is up puts it away, exactly as
    // its own close button does. Handled before the screen guard so the frame budget
    // can be watched on the menu and the generation screen too.
    if (key.scancode == SDL_SCANCODE_F11)
    {
        m_ui.show_frame_hud = !m_ui.show_frame_hud;
        return;
    }

    // No game bindings on the menu or the generation screen — there is nothing to
    // navigate yet (the generation screen carries its own two buttons).
    if (m_screen != app_screen::in_game)
        return;

    // Esc closes what is open in a queue, Menu then Ledger then Selection, and with
    // nothing open reaches the escape menu (BL-1520; SELECTION.md § Layout & chrome).
    // Handled before the ImGui keyboard guard so it works even while a panel holds
    // focus. One press, one rung: exit warning; escape menu; declaration; drill; fold
    // overlay (BL-214); an armed tool; the ledger; the selection, back to the resting
    // nation; then the menu. The band itself never hides (BL-266).
    //
    // The fold rung is a deliberate departure from BL-214's Decision 10, which kept
    // depth off this ladder. That decision reasoned about an in-place stepper, where
    // a level is not a dismissal. The binary model made expanded a full-screen MODE,
    // and a mode with no keyboard exit is a defect rather than a principle.
    if (key.scancode == SDL_SCANCODE_ESCAPE)
    {
        // The band is always open (BL-266) and has no hide rung.
        if (m_ui.save_overwrite_pending)
            m_ui.save_overwrite_pending = false;              // back to the name
        else if (m_ui.save_form_open)
            m_ui.save_form_open = false;                      // back to the menu's presses
        else if (m_ui.confirm_exit_pending)
            m_ui.confirm_exit_pending = false;
        else if (m_ui.show_system_menu)
            m_ui.show_system_menu = false;
        else if (m_ui.diplomacy.declare_target != null_entity)
            ui::close_declaration(m_ui);                      // ledgers/diplomacy.md § 5: Escape cancels the declaration
        else if (m_ui.corp_rollup_drill >= 0)
            m_ui.corp_rollup_drill = -1;                      // back to the roll-up (BL-248)
        else if (ui::any_expanded(m_ui))
            ui::fold(m_ui);                                   // fold the full-screen overlay
        else if (m_ui.construction.road_arm_tile != null_entity)
            m_ui.construction.road_arm_tile = null_entity;    // an armed tool disarms before its ledger goes
        else if (m_ui.pending_march_unit != null_entity)
            m_ui.pending_march_unit = null_entity;
        else if (m_ui.fleet.found_armed)
            m_ui.fleet.found_armed = false;                   // the Lander's landing-site pick (BL-1926)
        else if (m_ui.site_finder.armed && m_ui.site_finder.live)
            m_ui.site_finder.armed = false;                   // the finder's chosen building, while it owns the map press
        else if (ui::any_panel_open(m_ui))
            ui::close_all_panels(m_ui);                       // the Ledger rung
        else if (ui::any_selection(m_ui))
            ui::clear_selection_to_resting(m_ui);             // the Selection rung: the band rests on the nation
        else
            m_ui.show_system_menu = true;                     // terminal rung (BL-266): the band never hides
        sync_escape_menu_pause();
        return;
    }

    // All other bindings are suppressed while ImGui owns the keyboard.
    if (ImGui::GetIO().WantCaptureKeyboard)
        return;

    const bool shift = (key.mod & SDL_KMOD_SHIFT) != 0;
    for (const auto& b : s_bindings)
    {
        if (key.scancode == b.scancode && shift == b.shift)
        {
            // The escape menu is the pause screen: under it the map does not pan and
            // the clock does not start. Saving and the two windows still answer.
            if (m_ui.show_system_menu && b.cmd != ui::canvas_command::quick_save
                && b.cmd != ui::canvas_command::help_toggle
                && b.cmd != ui::canvas_command::options_toggle)
                return;
            dispatch_action(b.cmd);
            return;
        }
    }
}

void app::dispatch_action(ui::canvas_command cmd)
{
    switch (cmd)
    {
        // Time controls — need sim_loop, handled here rather than in apply_canvas_command.
        case ui::canvas_command::pause_toggle:
            if (m_sim_loop.paused())
                m_sim_loop.set_speed(m_prev_speed);
            else
            {
                m_prev_speed = m_sim_loop.speed();
                m_sim_loop.set_speed(0);
            }
            return;
        case ui::canvas_command::speed_1: m_prev_speed = 1; m_sim_loop.set_speed(1); return;
        case ui::canvas_command::speed_2: m_prev_speed = 2; m_sim_loop.set_speed(2); return;
        case ui::canvas_command::speed_3: m_prev_speed = 3; m_sim_loop.set_speed(3); return;
        case ui::canvas_command::speed_4: m_prev_speed = 4; m_sim_loop.set_speed(4); return;
        case ui::canvas_command::speed_5: m_prev_speed = 5; m_sim_loop.set_speed(5); return;

        // Save / load (BL-536). Here rather than in apply_canvas_command for
        // the same reason the time controls are: they touch app members that
        // function never sees. The quick-slot path is deliberately the SIMPLEST
        // thing that works -- one fixed file beside the executable. Slots, named
        // saves and an overwrite prompt are a UI item, not this one.
        case ui::canvas_command::quick_save:
            save_game_to(quick_save_path());
            return;
        case ui::canvas_command::quick_load:
            if (m_net)
                return; // BL-1879: a networked game's world is the session's, not a file's
            load_game_from(quick_save_path());
            return;

        // UI toggles.
        case ui::canvas_command::help_toggle:
            m_show_help = !m_show_help;
            return;
        case ui::canvas_command::options_toggle:
            m_show_options = !m_show_options;
            return;
        case ui::canvas_command::tech_tree_toggle:
        {
            // The same press as the rail's Research slot (BL-1276): it yields
            // the column like every other ledger, and closes what it opened.
            const bool was_open = m_ui.show_tech_tree;
            ui::close_all_panels(m_ui);
            m_ui.show_tech_tree = !was_open;
            return;
        }

        // Everything else is a canvas navigation command.
        default:
            ui::apply_canvas_command(m_world, m_ui, cmd);
    }
}

// ---------------------------------------------------------------------------
// Save / load (BL-536)
// ---------------------------------------------------------------------------

std::string app::quick_save_path() const
{
    return std::string("quicksave") + save_game_extension;
}

bool app::save_game_to(const std::string& path)
{
    save_envelope env;

    env.sim_tick     = m_sim_loop.sim_tick();
    env.day_tick     = m_sim_loop.day_tick();
    env.econ_tick    = m_sim_loop.econ_tick();
    env.elapsed_days = m_sim_loop.elapsed_days();
    env.speed        = m_sim_loop.speed();

    env.params = m_active_world_params;
    env.report = m_generation_report;

    env.balance_history     = m_balance_history;
    env.income_history      = m_income_history;
    env.expenditure_history = m_expenditure_history;
    env.market_history      = m_market_history;
    // deque -> vector on the seam; the container choice is an app detail.
    env.building_rank_hist.assign(m_building_rank_hist.begin(), m_building_rank_hist.end());

    env.primary_level     = m_ui.primary_level;
    env.overlay           = m_ui.overlay;
    env.active_body       = m_ui.active_body;
    env.selected_entity   = m_ui.selected_entity;
    env.selected_province = m_ui.selected_province;
    env.pins              = m_ui.pinned.pins; // save_game_version 28 (BL-1603)
    env.canvas_pins       = m_ui.pinned.canvas; // save_game_version 38
    env.seat_draw_seed    = m_seat_draw_seed; // save_game_version 31 (BL-1901)
    env.seat_draw_kind    = m_seat_draw_kind;
    env.solar_zoom        = m_ui.solar_zoom;
    env.solar_pan_x       = m_ui.solar_pan_x;
    env.solar_pan_y       = m_ui.solar_pan_y;
    env.circum_zoom       = m_ui.circum_zoom;
    env.circum_pan_x      = m_ui.circum_pan_x;
    env.circum_pan_y      = m_ui.circum_pan_y;
    env.planetary_zoom    = m_ui.planetary_zoom;
    env.planetary_pan_x   = m_ui.planetary_pan_x;
    env.planetary_pan_y   = m_ui.planetary_pan_y;

    // Part 5 (save_game_version 27): the report's read slice -- the writer takes
    // only the fields save_game.hpp names, so the copy is of those alone.
    env.last_econ_report.buildings            = m_last_econ_report.buildings;
    env.last_econ_report.budgets              = m_last_econ_report.budgets;
    env.last_econ_report.workforce_contention = m_last_econ_report.workforce_contention;
    env.last_econ_report.building_labour      = m_last_econ_report.building_labour;
    env.last_econ_report.upkeep_unmet         = m_last_econ_report.upkeep_unmet;
    env.last_econ_report.logistic_points      = m_last_econ_report.logistic_points;
    env.last_corp_standings                   = m_last_corp_standings;

    // Make the destination directory before writing. `write_save_game` opens an
    // ofstream, which does NOT create intervening directories, so a save aimed at
    // a path like "build_gen/verify/<name>.iosave" returned false for a reason
    // that reads as "the save is broken" rather than "the folder is missing" —
    // which is exactly how save_load.lua's own fixture path behaved on a tree
    // where nothing had created build_gen/verify yet.
    if (const auto parent = std::filesystem::path{path}.parent_path(); !parent.empty())
    {
        std::error_code ec;
        std::filesystem::create_directories(parent, ec);
    }

    const bool ok = write_save_game(path, m_world, env);
    if (ok)
        m_last_save_day = static_cast<long long>(m_sim_loop.day_tick());

    if (!ok)
        std::fprintf(stderr, "ProjectIo: SAVE FAILED: could not write %s\n", path.c_str());
    return ok;
}

bool app::load_game_from(const std::string& path, std::string* why_out)
{
    set_viewing_nation(null_entity); // cold review (sprint 79): a load never keeps an old seat's view
    if (why_out != nullptr)
        why_out->clear();
    world         w;
    save_envelope env;

    // Reads into scratch, so a rejected file leaves the running campaign whole.
    // BL-1422: the authored base prices, so a pre-v73 world's markets price the kit
    // goods. Loaded from world_gen.lua here when no new game has loaded them this run.
    if (m_worldgen_cfg.is_fallback)
    {
        m_lua.load("scripts/world_gen.lua");
        m_worldgen_cfg.load_from_lua(m_lua);
    }
    // THE RECIPE REGISTRY, the same way (2026-11-09 stall). Only a new game loaded it
    // (start_new_game / load_economy), so a save opened from the main menu of a fresh
    // process -- or by --load -- stepped on an EMPTY registry: every recipe lookup
    // missed, every site completed at once on zero build days, and every nation's
    // income fell to nothing within six quarters. Loaded BEFORE the read, which
    // takes the registry's military walls (BL-1455).
    if (m_registry.recipe_count() == 0)
        load_recipe_registry();
    // ONE BUILDING PER PRODUCT (Ben, 2026-11-11; world_save.hpp v94): a save whose
    // world predates the split is refused whole, not migrated, and says why.
    if (const std::string why = save_game_refusal_reason(path); !why.empty())
    {
        std::fprintf(stderr, "ProjectIo: LOAD FAILED: %s: %s\n", path.c_str(), why.c_str());
        if (why_out != nullptr)
            *why_out = why; // the main menu shows it (startup_screens.cpp)
        return false;
    }
    if (!read_save_game(path, w, env, &m_registry.military(), // BL-1455: legacy step-offs read the walls
                        &m_worldgen_cfg.kepler_base_price))
    {
        std::fprintf(stderr, "ProjectIo: LOAD FAILED: %s is missing, corrupt, or from another version\n",
                     path.c_str());
        return false;
    }

    m_ground.forget_world(); // BL-1246: another world's masters are not this one's
    m_ground_prebake_wizard = false;
    m_ground_world_live    = true;
    m_world               = std::move(w);
    if (!m_net)
        release_extra_seats(m_world); // BL-1879: a save opened alone is a single-player game
    ui::reset_site_finder(); // the last world's grid and quotes name its tiles, not these
    m_generation_report   = std::move(env.report);
    m_active_world_params = env.params;
    pin_nation_colours_from_report(); // BL-1089: a load colours every nation as the wizard did
    // BL-705: a save carries the epoch its world was generated at, so the
    // calendar follows the loaded world rather than the process's --epoch flag.
    ui::fmt::set_campaign_epoch_year(static_cast<int>(env.params.epoch_year));
    // BL-1101: and it carries the band its history earned (`world::campaign_band`,
    // world_save v26), applied here exactly as load_economy applies it on a new
    // game. Before this line a loaded save never set its band at all: the
    // registry kept whatever the previous campaign — or the load-time default,
    // `any` — had left in it, and a save could open on a roster its world did
    // not earn.
    m_registry.set_era(campaign_band_from_world(m_world)); // BL-1101: the one band body, on load as on a new game
    unprice_retired_goods(m_world); // Ben, 2026-12-24: a save from before the ruling still prices them
    if (const int n = convert_retired_converters(m_world, m_registry); n > 0)
        std::printf("[load] %d Bessemer Converter(s) became Steel Mills\n", n);
    reprice_old_rockets(m_world);   // and one from before rockets were made cheaper
    adopt_authored_prices(m_world, m_worldgen_cfg.kepler_base_price); // and any price authored since
    retire_crewed_missions(m_world); // Ben, 2026-12-28: their crews come home
    cut_old_space_upkeep(m_world, m_registry.space_assets()); // or before space upkeep was cut
    cap_old_pad_boost(m_world, m_registry.space_assets());    // or before boost was cut to a tenth
    // And the registry's presentation half, as load_economy runs it after its band:
    // the reach mirror the placement surfaces filter on, the works table. A
    // fresh-process load had none of them.
    finish_economy_presentation();

    // A load opens PAUSED too (Ben, 2026-11-19): every arrival in the game is
    // stopped. The save's own speed is what the first press of play resumes.
    m_sim_loop.restore(env.sim_tick, env.day_tick, env.econ_tick, env.elapsed_days, 0);
    m_prev_speed     = (env.speed > 0) ? env.speed : 2;
    m_last_econ_tick = env.econ_tick;
    // `world::current_day_tick` is the mirror app refreshes each frame; seeding
    // it here means the activity fog reads the right age on the FIRST frame
    // after a load rather than on the second.
    m_world.current_day_tick = static_cast<int>(env.day_tick);
    // The cadence counter resumes where an unsaved campaign would be: the
    // settle's steps plus every live quarter since (BL-568).
    m_econ_steps = static_cast<uint64_t>(k_campaign_settle_ticks) + env.econ_tick;
    // BL-1324 review: between passes the counter holds the step the LAST pass
    // ran at (m_econ_steps - 1), exactly as an unsaved campaign does — the
    // next pass is the one at m_econ_steps. It used to read one ahead here.
    m_world.current_econ_tick = econ_tick_after_live_steps(static_cast<long long>(env.econ_tick));

    m_balance_history     = std::move(env.balance_history);
    m_income_history      = std::move(env.income_history);
    m_net_history.clear();
    m_expenditure_history = std::move(env.expenditure_history);
    m_market_history      = std::move(env.market_history);
    m_building_rank_hist.assign(env.building_rank_hist.begin(), env.building_rank_hist.end());

    m_ui.primary_level     = env.primary_level;
    // BL-1406: a save holding a retired lens (Corporation, Company) opens plain.
    m_ui.overlay           = overlay_is_retired(env.overlay) ? overlay_mode::none : env.overlay;
    m_ui.active_body       = env.active_body;
    m_ui.selected_entity   = env.selected_entity;
    m_ui.selected_province = env.selected_province;
    m_ui.pinned            = pinned_items_state{};
    m_ui.pinned.pins       = env.pins; // save_game_version 28 (BL-1603); stale ids drop at draw
    m_ui.pinned.canvas     = std::move(env.canvas_pins); // save_game_version 38; none before
    m_seat_draw_seed       = env.seat_draw_seed; // save_game_version 31 (BL-1901); 0 / none before
    m_seat_draw_kind       = env.seat_draw_kind;
    m_seat_preview.reset(); // a loaded campaign draws nothing
    m_ui.solar_zoom        = env.solar_zoom;
    m_ui.solar_pan_x       = env.solar_pan_x;
    m_ui.solar_pan_y       = env.solar_pan_y;
    m_ui.circum_zoom       = env.circum_zoom;
    m_ui.circum_pan_x      = env.circum_pan_x;
    m_ui.circum_pan_y      = env.circum_pan_y;
    m_ui.planetary_zoom    = env.planetary_zoom;
    m_ui.planetary_pan_x   = env.planetary_pan_x;
    m_ui.planetary_pan_y   = env.planetary_pan_y;

    // The last report and standings come from the SAVE (save_game_version 27):
    // the profit figures, site finder and ledgers read on the first frame rather
    // than after the first econ tick. A v25-or-older save carries none, and opens
    // empty, as before -- never the PREVIOUS campaign's numbers (a stale panel is
    // worse than an empty one). `building_row` was rebuilt by the reader.
    m_last_econ_report    = std::move(env.last_econ_report);
    m_last_corp_standings = std::move(env.last_corp_standings);

    // Selection state that indexes into the replaced world.
    m_ui.clear_convoy_selection();
    m_ui.clear_front_selection();
    ui::reset_unit_designer(m_ui); // a draft belongs to the world it was drafted in
    ui::reset_ship_ui(m_ui); ui::reset_wing_ui(m_ui);       // BL-1450: so do a wing card's held missions and queued order
    ui::reset_diplomacy_ui(m_ui);  // BL-1462: and the Diplomacy ledger's declaration, history and caches

    // Remember the save's own name, so the Save form offers it next.
    if (const std::string stem = std::filesystem::path(path).stem().string(); save_name_error(stem) == nullptr)
        std::snprintf(m_ui.save_name, sizeof m_ui.save_name, "%s", stem.c_str());

    // A loaded save opens through the loading screen while the ground bakes (Ben,
    // 2026-11-09; STARTUP.md § Main menu). The frame loop's --verify path has no pump,
    // so m_ground_prebake_on is off there and a load goes straight to play.
    m_loading_save = false;
    m_screen = app_screen::in_game;
    if (m_ground_prebake_on && !m_ground_bake_all)
    {
        start_ground_prebake(m_world, /*wizard=*/false);
        int paint_ready = 0, paint_total = 0;
        m_ground.master_progress(m_world.home_body, paint_ready, paint_total);
        if (paint_total > 0 && !m_ground.master_current(m_world.home_body))
        {
            m_paint_wait.begin_wait();
            m_paint_wait.stage_count.store(1, std::memory_order_relaxed);
            m_paint_t0     = std::chrono::steady_clock::now();
            m_loading_save = true;
            m_screen       = app_screen::painting_ground;
        }
    }
    open_play_log(path);

    m_ui.war_notices = war_notice_state{}; // a loaded world's wars are not news
    m_last_save_day  = static_cast<long long>(env.day_tick);
    m_menu_message.clear();

    return true;
}

void app::sync_escape_menu_pause()
{
    const bool open = m_ui.show_system_menu;
    if (open == m_menu_was_open)
        return;
    m_menu_was_open = open;
    if (open)
    {
        // The Options window is a press on this menu now; left open it would stand
        // behind the menu with no way to reach it.
        m_show_options = false;
        // Already paused (by Space, or by an attached agent's clock gate): nothing
        // to restore, so a close leaves it paused.
        // BL-1879: a networked game's clock is everyone's: the menu does not stop it.
        m_menu_paused_it = !m_sim_loop.paused() && !m_net;
        if (m_menu_paused_it)
            dispatch_action(ui::canvas_command::pause_toggle);
    }
    else
    {
        m_ui.confirm_exit_pending   = false;
        m_ui.save_form_open         = false;
        m_ui.save_overwrite_pending = false;
        if (m_menu_paused_it && m_sim_loop.paused())
            dispatch_action(ui::canvas_command::pause_toggle);
        m_menu_paused_it = false;
    }
}

void app::exit_to_menu()
{
    if (m_net)
        net_end(std::string()); // BL-1879: leaving the game leaves its session
    m_exit_to_menu_requested = false; // net_end may ask for the exit this call already is
    // Off-screen join: on_screen ends the process, and this session goes on.
    join_workers(/*on_screen=*/false);

    // The agent seam and the play log belong to the campaign being left. Both open
    // again with the next one (run()'s seam block, open_play_log).
    if (!m_agent_seam.transcript().empty())
        m_agent_seam.write_transcript("agent_transcript.log");
    m_agent_seam.shutdown();
    m_play_log.close();

    m_ground.forget_world();
    m_ground_prebake_wizard = false;
    m_ground_world_live     = false;
    m_world                 = world{};
    ui::reset_site_finder(); // the last world's grid and quotes name its tiles, not these
    m_generation_report     = {};

    // The load path's reset list, and the series a load would have replaced.
    m_last_econ_report = economy_report{};
    m_last_corp_standings.clear();
    m_balance_history.clear();
    m_income_history.clear();
    m_net_history.clear();
    m_expenditure_history.clear();
    m_market_history.clear();
    m_building_rank_hist.clear();

    // Every ledger, selection and takeover: a fresh session opens with ledgers closed
    // (MENU.md § Policy). What the launch set and the player's F11 stay.
    const bool spectating = m_ui.spectating;
    const bool frame_hud  = m_ui.show_frame_hud;
    m_ui = ui_state{};
    m_ui.spectating     = spectating;
    m_ui.show_frame_hud = frame_hud;
    ui::reset_unit_designer(m_ui);
    ui::reset_ship_ui(m_ui); ui::reset_wing_ui(m_ui);
    ui::reset_diplomacy_ui(m_ui);

    m_sim_loop        = sim_loop();
    m_prev_speed      = 1;
    m_last_econ_tick  = 0;
    m_econ_steps      = 0;
    m_last_orbit_days = 0.0;
    m_show_options    = false;
    m_show_help       = false;
    m_menu_was_open   = false;
    m_menu_paused_it  = false;
    m_last_save_day   = -1;
    m_menu_message.clear();
    m_load_list_open  = false;
    m_save_list_frame = -1000; // the save this session wrote lists on the menu's first frame

    m_screen = app_screen::menu;
}

void app::render()
{
    // Frame-budget instrument (BL-249) — the file-local instance above run_verify,
    // shared with the verify frame_csv tap. begin_frame() closes out the PREVIOUS
    // frame, so the period it stamps covers the event pump and the sim step as
    // well as this function; see ui/frame_stats.hpp § Sampling model.
    ui::frame_stats& s_frame_stats = frame_stats_instance();
    s_frame_stats.begin_frame();

    // BL-1519: the press came from inside last frame's menu; the teardown runs here,
    // between frames, where nothing on the stack holds the world.
    if (m_exit_to_menu_requested)
    {
        m_exit_to_menu_requested = false;
        exit_to_menu();
    }
    sync_escape_menu_pause();
    if (m_ui_scale_apply_pending)
    {
        m_ui_scale_apply_pending = false;
        apply_ui_scale(); // BL-1495: never inside a frame - the atlas is locked there
    }

    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    // BL-521: synthetic pointer input, queued LAST so it outranks whatever the SDL
    // backend fed from the OS cursor above (ImGui applies queued events in order,
    // last write wins). A no-op outside the verify harness — see app.hpp
    // § Synthetic pointer input.
    pump_injected_input();
    ImGui::NewFrame();

    // BL-1246: the ground pool's per-frame pump, on EVERY screen — the home
    // body's master pre-bakes behind the seat canvas (STARTUP.md § Handoff).
    m_ground.registry = &m_registry;
    m_ground.pump(m_ground_world_live || m_screen == app_screen::in_game ? &m_world : nullptr,
                  m_ground_bake_all);

    // Main menu and the staged generation screen — drawn instead of the canvases
    // when play has not started. Both share the Render/clear/capture tail below, so
    // either is capturable like any frame.
    if (m_screen != app_screen::in_game)
    {
        if (m_screen == app_screen::building)
            draw_building_screen();
        else if (m_screen == app_screen::painting_ground)
            draw_painting_screen(); // BL-1246: entering play waits for the home master
        else if (m_screen == app_screen::generating)
            draw_generation_screen();
        else
        {
            draw_main_menu();
            draw_options_window(ImGui::GetIO().DisplaySize); // the main menu's Options press
            draw_lobby(); // BL-1879: a joining client waits for the host's world here
        }

        // The pre-play screens are frames like any other, so the instrument follows
        // them too — the generation screen's chain preview is exactly the kind of
        // per-frame work worth watching. Nothing here reserves a shell column, so the
        // HUD's first-use anchor is a plain top-left inset.
        const float hud_inset = ui::px(16.0f);
        ui::draw_frame_budget_hud(s_frame_stats, {hud_inset, hud_inset}, m_ui.show_frame_hud);

        s_frame_stats.mark_build_end();
        ImGui::Render();
        ui::frame_imgui_tooltips(); // STYLE.md § 2.6: every tooltip in the card form
        SDL_SetRenderDrawColor(m_renderer, 15, 15, 20, 255);
        SDL_RenderClear(m_renderer);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), m_renderer);
        s_frame_stats.mark_submit_end(*ImGui::GetDrawData());
        if (m_capture_requested)
        {
            save_screenshot();
            m_capture_requested = false;
        }
        s_frame_stats.mark_present_begin();
        SDL_RenderPresent(m_renderer);
        s_frame_stats.mark_present_end();
        return;
    }

    // BL-268 (planetary canvas cull + cache): make sure logistics' per-body raster
    // cache covers the active body before the canvas draws. The canvas holds
    // const world& and reads world.body_tile_index directly, so the one mutable
    // ensure lives here — after the first build this is a single hash lookup.
    if (m_ui.active_body != null_entity)
        body_tile_grid(m_world, m_ui.active_body);

    // Live-mode mouse feed: copy the real OS cursor into ui_state so canvases read
    // a single app-owned source (BL-061). Skipped in --verify (m_golden_dir set) so
    // hover is suppressed by default; a script opts in with verify.mouse(x,y).
    if (m_golden_dir.empty())
    {
        const ImVec2 mp = ImGui::GetIO().MousePos;
        m_ui.mouse = {mp.x, mp.y, true};
    }

    // Shared window geometry. The minimap and the top-right time panels are all
    // sized off the minimap width so the right-hand column stays aligned.
    ImGuiIO&     io     = ImGui::GetIO();
    const ImVec2 disp   = io.DisplaySize;
    const float margin = ui::shell_margin;
    // Single owner for the shell's rect algebra (BL-216, ui/shell_metrics.hpp).
    // This block used to hand-roll `disp.x - margin - mm_w`, and so did four other
    // places -- the time panel, the system gear, the header's right bound and the
    // Selection band each re-derived the same right-chrome edge independently.
    // That is how BL-312's flush-right minimap came to disagree with the four that
    // did not follow it. Every site below now asks shell_metrics for a rect.
    const ui::shell_rect mm        = ui::minimap_rect(disp);
    const float          mm_w      = mm.w;
    const float          mm_h      = mm.h;
    const ImVec2         mm_origin = {mm.x, mm.y};

    // --- Primary canvases (Layer 2) — the zoom ladder ---
    // The primary rung fills the window; the rung one step *out* renders in the
    // minimap inset (bottom-right), framed by chrome (title bar + mode bar).
    // Both draw to the ImGui background draw list, so the panels below render on
    // top. See CANVASES.md / MINIMAP.md.
    {
        // Minimap chrome reserves a title bar above the inset; the neighbouring
        // canvas occupies the rest. The overlay-lens controls used to sit in a
        // mode bar below the inset — they now live in a bottom-left strip
        // (ui::draw_overlay_controls), so the inset takes the full height here.
        // BL-1781: the title is set in the panel-title face (STYLE.md § 4), so the
        // bar is measured in it.
        const float  title_h      = ui::font_title()->FontSize + ui::px(6.0f);
        // BL-093: a lens mode bar occupies the bottom row of the minimap box; the
        // inset canvas is carved down to leave room for it.
        const float  lens_bar_h   = ImGui::GetFrameHeight() + ui::px(6.0f);

        // Route input: the whole minimap box blocks the primary behind it; only
        // the inset canvas receives minimap input. An ImGui panel under the
        // cursor (WantCaptureMouse) takes precedence over both.
        const ImVec2 mp = io.MousePos;
        const bool mouse_in_mm =
            mp.x >= mm_origin.x && mp.x <= mm_origin.x + mm_w &&
            mp.y >= mm_origin.y && mp.y <= mm_origin.y + mm_h;
        const bool panel_blocking = io.WantCaptureMouse;
        const bool primary_input  = !mouse_in_mm && !panel_blocking;

        // Draw the primary rung full-window first; then the minimap's chrome frame
        // over it (BL-1781, STYLE.md § 1), and the zoom-out neighbour into the
        // frame's well. The box keeps its rect; the title bar, the inset and the
        // lens bar lay out inside the well, so nothing draws on the bezel.
        switch (m_ui.primary_level)
        {
            case canvas_level::solar:
                ui::draw_solar_system_canvas(m_world, m_ui, {0.0f, 0.0f}, disp, primary_input, false);
                break;

            case canvas_level::circumplanetary:
                ui::draw_circumplanetary_canvas(m_world, m_ui, {0.0f, 0.0f}, disp, primary_input, false);
                break;

            case canvas_level::planetary:
                // Refresh the intra-body vision model (BL-151/152/154) for the active
                // body just before drawing it: permanent building pockets + corp-centre→
                // market corridors, and the live convoy paths the beam head glides along.
                // Here (not the run loop) so the --verify capture path gets it too. Needs
                // a non-const world for the route-cached pathfinder, so it cannot live in
                // the const-world draw. Derived VIEW state — no feedback into the sim.
                ui::update_body_vision(m_world, m_ui, m_ui.sim_now_days);
                // BL-323 S2b: build the logistics reach field for the body about to be
                // drawn, for the same reason and in the same place as the vision update
                // above — the Dijkstra needs a mutable world, the draw is const. Cached,
                // so this is a map lookup on every frame but the first after an
                // invalidation (a road laid, a building placed or demolished).
                body_reach_field(m_world, m_ui.active_body);
                // BL-606 / BL-1352: the Throughput lens's Logistic Point sources,
                // in the same place and for the same reason — the enumeration wants
                // a mutable world, the draw is const. A no-op unless that lens is
                // active, and never cached: points are a per-tick rate, so what
                // ui_state holds is rebuilt every frame from THE TICK'S OWN RESOLVE
                // (`m_last_econ_report.logistic_points`) rather than banked — and
                // rather than resolved a second time, which a frame cannot afford.
                // Ordered AFTER body_reach_field because the lens draws the reach
                // envelope under the sources and both must describe one frame.
                ui::update_body_throughput(m_world, m_ui, m_registry,
                                           m_last_econ_report.logistic_points);
                // The Trade-flow lens's routes (Ben, 2026-10-26): each flow drawn over
                // the network it rides, for the same reason - the path cache wants a
                // mutable world. Cached on the waypoints; a no-op off the lens.
                ui::update_trade_flow_routes(m_world, m_ui);
                // BL-732: the baked-ground cache. Bakes the far page on a body
                // switch and a budgeted few full-res chunks against last frame's
                // ground_request, then publishes ui_state::ground for the canvas
                // draw below. Texture work on the render thread, before the
                // draw data is submitted.
                m_ground.registry = &m_registry; // BL-1241: processing stamps key on the recipe family
                m_ground_req_ticked = m_ui.ground_req;
                m_ground.tick(m_renderer, m_world, m_ui, m_ground_bake_all);
                // No lens-key anchor argument (Sprint 17b, one chrome home):
                // every legend now asks ui::lens_chrome_rect for the one region —
                // the minimap's header, top right — rather than being handed a
                // point derived here. That derivation was the last hand-rolled
                // shell rect in this block.
                ui::draw_body_surface_canvas(m_world, m_ui, m_registry, m_last_econ_report,
                                             m_generation_report, {0.0f, 0.0f}, disp,
                                             primary_input);
                break;
        }

        // Overlay pass — drawn over the primary canvas (full window), below the
        // minimap chrome. A no-op unless an overlay lens is active.
        ui::draw_canvas_overlay(m_world, m_ui, m_ui.primary_level,
                                {0.0f, 0.0f}, disp, ImGui::GetBackgroundDrawList());

        ImDrawList* bdl = ImGui::GetBackgroundDrawList();
        // A canvas pin's picture is read here, once the canvas is on the frame and before any
        // chrome or panel is (LAYOUT.md § Canvas pins).
        if (m_ui.pinned.capture_canvas)
        {
            m_ui.pinned.capture_canvas = false;
            if (m_ui.pinned.canvas.size() < k_canvas_pin_max && ui::canvas_pin_here(m_ui, disp) < 0)
            {
                m_ui.pinned.canvas.push_back(ui::current_canvas_view(m_ui, disp));
                bdl->AddCallback([](const ImDrawList*, const ImDrawCmd* cmd) {
                    static_cast<app*>(cmd->UserCallbackData)->read_canvas_pin_picture();
                }, this);
                bdl->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
            }
        }

        // --- Minimap chrome: the frame, then the inset in its well ---
        const ImRect mm_well = ui::draw_panel_frame(
            bdl, ImRect{mm_origin, {mm_origin.x + mm_w, mm_origin.y + mm_h}}, ImGui::GetID("minimap"));
        const float  well_w       = mm_well.GetWidth();
        const ImVec2 inset_origin = { mm_well.Min.x, mm_well.Min.y + title_h };
        const ImVec2 inset_size   = { well_w, std::max(0.0f, mm_well.GetHeight() - title_h - lens_bar_h) };
        const bool mouse_in_inset =
            mp.x >= inset_origin.x && mp.x <= inset_origin.x + inset_size.x &&
            mp.y >= inset_origin.y && mp.y <= inset_origin.y + inset_size.y;
        const bool minimap_input  = mouse_in_inset && !panel_blocking;

        // The zoom-out neighbour into the inset. The minimap title names what the
        // inset shows. The top rung used to fill the inset with a flat dark
        // placeholder so the full-window solar canvas did not show through;
        // draw_star_map now owns that rectangle and paints its own opaque sky.
        const char* mm_title = "Project Io";
        switch (m_ui.primary_level)
        {
            case canvas_level::solar:
                // No CANVAS rung above solar, but there is a rung: the galaxy the
                // system sits in. Replaces the flat branding fill MINIMAP.md
                // § The top rung recorded as a placeholder. Fixed and authored —
                // every campaign is a different world under the same sky.
                ui::draw_star_map(inset_origin, inset_size, static_cast<float>(m_ui.sim_now_days));
                mm_title = "Galaxy";
                break;

            case canvas_level::circumplanetary:
                ui::draw_solar_system_canvas(m_world, m_ui, inset_origin, inset_size, minimap_input, true);
                if (m_world.star_body != null_entity && m_world.bodies.count(m_world.star_body))
                    mm_title = m_world.bodies.at(m_world.star_body).name.c_str();
                break;

            case canvas_level::planetary:
                ui::draw_circumplanetary_canvas(m_world, m_ui, inset_origin, inset_size, minimap_input, true);
                {
                    const entity_id anchor = ui::circumplanetary_anchor(m_world, m_ui.active_body);
                    if (anchor != null_entity && m_world.bodies.count(anchor))
                        mm_title = m_world.bodies.at(anchor).name.c_str();
                }
                break;
        }

        // Title bar: the well is its ground; the title in the panel-title face, in
        // capitals (STYLE.md § 4), over a rule.
        {
            std::string title = mm_title;
            for (char& ch : title)
                if (ch >= 'a' && ch <= 'z')
                    ch = static_cast<char>(ch - 'a' + 'A');
            ImFont* const tf = ui::font_title();
            bdl->AddText(tf, tf->FontSize,
                         {mm_well.Min.x + ui::px(5.0f), mm_well.Min.y + ui::px(3.0f)},
                         ui::style::ink, title.c_str()); // fit-exempt: chrome strip authored to fit at the 1280x720 floor
            bdl->AddLine({mm_well.Min.x, inset_origin.y - 0.5f}, {mm_well.Max.x, inset_origin.y - 0.5f},
                         ui::style::rule);
        }

        ui::draw_canvas_pin_button(m_ui, {mm_well.Max.x - ui::px(2.0f), mm_well.Min.y + ui::px(1.0f)},
                                   title_h - ui::px(3.0f), disp);

        // Lens mode bar along the bottom of the well (BL-093): a rule above it; the
        // interactive glyph row is an ImGui window positioned over it. Relocated
        // from the former bottom-left strip so the selection element can own the
        // whole bottom-left corner.
        const float lens_bar_y = mm_well.Max.y - lens_bar_h;
        bdl->AddLine({mm_well.Min.x, lens_bar_y}, {mm_well.Max.x, lens_bar_y}, ui::style::rule);

        ui::draw_overlay_controls(m_ui, mm_well.Min.x, lens_bar_y, well_w);
    }

    // Time panel — top-right (BL-138/BL-313), extracted to ui::draw_time_panel
    // (BL-361). Shares m_prev_speed with the keyboard speed bindings so pause
    // restores whichever tier was last active, wherever it was set.
    ui::draw_time_panel(m_ui, m_sim_loop, m_prev_speed, disp);

    // Pinned items (LAYOUT.md § Pinned items — right column, middle; BL-1603): the
    // residual middle of the right chrome column, under the time panel just drawn
    // (whose height it reads) and above the minimap. Front pins first, then the
    // player's own. A read of the world: it writes only its own ui_state.
    ui::draw_pinned_panel(m_world, m_ui, disp);

    // Corporation profile — top-left corner, above the navigation pane.
    ui::draw_profile_panel(m_world);

    // Budget + resource header — spans the top between the identity tile and the
    // time column, clear of both. Starts at the shell column's right edge (x = W):
    // the identity tile / balance bar / Selection all clear the same permanent W (BL-122).
    {
        const float header_left  = ui::shell_column_width(disp.x);
        // Flush to the right chrome column, no gutter (Ben, 2026-08-24: widen the
        // time controls "to the same x/y as the corner of our main balance bar").
        // The `- margin` that used to stand here was the top band's only internal
        // gap, and the BOTTOM band has never had one — selection_band_rect is
        // deliberately flush against both its neighbours on the argument that
        // "introducing the shell's only gap here would read as a mistake". It was
        // the top band that carried the mistake.
        const float header_right = ui::right_chrome_left(disp);
        ui::draw_header_panel(m_world, m_registry, m_balance_history, m_net_history, m_last_econ_report, header_left, header_right);
        // The alert strip (BL-1515; LAYOUT.md § Alert strip): centred under the header.
        ui::draw_alert_strip(m_world, m_registry, m_balance_history, m_last_econ_report, m_ui,
                             header_left, header_right);
        ui::draw_war_notices(m_world, m_ui, header_left, header_right); // LAYOUT.md § War notice
        // BL-1562: the campaign-lost notice's "Return to menu", by the escape menu's path.
        if (m_ui.war_notices.request_menu)
        {
            m_ui.war_notices.request_menu = false;
            m_exit_to_menu_requested      = true;
        }
    }


    // Left navigation pane and the menus it opens. Starts below the profile.
    ui::draw_nav_pane(m_ui, ui::profile_panel_height);

    ui::draw_tile_inspector(m_world, m_ui, m_generation_report, m_active_world_params,
                            &m_ui.show_tile_ledger);
    // Generation Ledger (BL-303) — regenerates the per-pass record on demand from
    // the report's tile-pass inputs; nothing it reads is held on the world.
    ui::draw_generation_ledger(m_world, m_ui, m_generation_report, &m_ui.show_generation_ledger);
    // AI decision feed (BL-407) — a reader over world::ai_decisions and the
    // history log's `decision` topic. NOT `agency`: the strategic agency entries
    // are a second narration of the same decisions (pushed one-for-one in the
    // same block in corp_ai.cpp), so merging them would double every row, and
    // the BL-079 reflex-tier entries are not scorer decisions at all — they
    // carry neither reason nor score. See NR-227.
    // Read-only: const world in, and it writes nothing but its own ui_state filters.
    ui::draw_decision_feed(m_world, m_ui, &m_ui.show_decision_feed);
    // Strategy readout (BL-411) — the feed's aggregate companion: verb mix,
    // spend buckets and reason tally per corp over the rolling window kept by
    // record_strategy_readout (step_economy). Read-only over world and state;
    // score/margin fields are deliberately absent from it (NR-226 fence).
    ui::draw_strategy_readout(m_world, m_strategy_readout, m_ui,
                              &m_ui.show_strategy_readout);
    // Construction panel — an ordinary fold-out tab in the shell column (BL-122),
    // one of the mutually-exclusive column occupants (ledgers + Selection).
    ui::set_quote_report(&m_last_econ_report);
    ui::set_quote_history(&m_market_history);
    ui::set_selection_market_history(&m_market_history); // BL-1694: the market card's trend mark
    // Ben, 2026-12-13: goods lists name only the goods the seated player knows (nation_tech's
    // goods_known_to); a spectator's god view knows every live good.
    m_ui.goods_known = goods_known_to(m_world, m_registry,
                                      (m_ui.spectating && m_ui.god_view) ? null_entity : player_actor(m_world));
    ui::draw_construction_panel(m_world, m_registry, m_last_econ_report, m_ui, &m_ui.show_construction_panel);
    // Market ledger — Goods and Trades. It takes a NON-CONST world and the recipe
    // registry because the Trades tab's potential-trade read prices real trade
    // routes through `rank_trade_routes`, the trade pass's own ranking (which warms the A* cache and mutates no
    // game state), rather than inventing a second haulage model that could
    // disagree with the one that actually bills the player.
    ui::draw_market_ledger(m_world, m_registry, m_ui, m_market_history, m_ui.show_market_ledger);
    // Convoys ledger (BL-689) — nav slot 6, directly after Market. Was the Market
    // ledger's third tab until the Goods flattening deleted that strip; it left
    // rather than being re-homed because a convoy is cargo in transit and belongs
    // to SUPPLY.md, not to the doc that owns clearing and the order book.
    ui::draw_convoys_ledger(m_world, m_ui, m_ui.show_convoys_ledger);
    // Military ledger — nav slot 7 (Ben, 2026-10-27). Recruit and Design; its
    // Raise press queues the same pending hire the tile card's Hire does, which
    // the hire block below executes through `hire_unit`.
    ui::draw_military_ledger(m_world, m_registry, m_ui, m_ui.show_military_ledger);
    // Diplomacy ledger — nav slot 8 (Ben, 2026-10-30; ledgers/diplomacy.md). Its
    // presses queue on m_ui.diplomacy.pending (sent below through player_command);
    // a declare-and-attack fills the unit-order request instead. Called every
    // frame: it samples its UI-side history (trend arrows, trade exposure) even
    // while closed.
    ui::draw_diplomacy_ledger(m_world, m_registry, m_last_econ_report, m_last_corp_standings, m_ui,
                              m_ui.show_diplomacy_ledger);
    // Space ledger — nav slot 9 (ledgers/space.md). Its presses queue on
    // m_ui.space.pending, sent below through apply_space_command.
    ui::draw_space_ledger(m_world, m_registry, m_ui, m_ui.show_space_ledger);
    // The battle viewer (BL-1750; SELECTION.md § The battle viewer): a popup over the
    // canvas, opened and closed by a press on the battle mark on the contact edge.
    ui::draw_battle_viewer(m_world, m_registry, m_ui);
    // The unit designer (military.md § The designer): a full-canvas takeover the
    // Design tab's class rows and the unit card's type name open. Its picks draft;
    // Save queues `designer.pending`, sent below as `set_unit_design` — or, for an
    // air class (BL-1450: the same designer on airframe / armament / avionics), as
    // `set_air_design`.
    ui::draw_unit_designer(m_world, m_registry, m_ui);
    // The space design canvas (BL-1799; military.md § The space design canvas): the
    // same full-canvas rung, opened by the Space rows of Recruit and Design. Its Save
    // queues `set_unit_design` on m_ui.space.pending, sent below with the space presses.
    ui::draw_space_design_canvas(m_world, m_registry, m_ui);
    {
        // Budget ledger (BL-171): profit chart reads the income/expenditure series;
        // the rank table's change column reads the ranking from a year (12 monthly ticks) back.
        const ui::player_plot_history bhist{m_balance_history, m_income_history, m_expenditure_history};
        static const std::unordered_map<entity_id, int> k_no_prior;
        const auto& prior_rank = (m_building_rank_hist.size()
                                  >= static_cast<std::size_t>(k_econ_ticks_per_year + 1))
                                     ? m_building_rank_hist.front() : k_no_prior;
        ui::draw_balance_ledger(m_world, m_registry, m_last_econ_report, bhist,
                                prior_rank, m_ui, m_ui.show_balance_ledger);
    }
    // BL-1406: the Acquisitions ledger (old slot 5, retired 2026-10-24), the Company ledger
    // and the corporation stance table (Diplomacy, now slot 8) retired with the firms (Ben, 2026-10-23).
    // NO CONTRACTS LEDGER, AND NO MERCENARY CONTRACT AT ALL (BL-693, then
    // NR-731 on 2026-08-30). The SELL side of CONTRACTS.md is gone to the
    // world layer: records, passes, serialisation and comms traffic. What is
    // left of the word "contract" here is PROCUREMENT, the BUY side, which is
    // live and untouched.
    // The Nation overview (BL-248; re-subjected to the nation by BL-1406) — nav
    // slot 1: how well the player's nation is doing, read off its treasury.
    ui::draw_corporation_dashboard(m_world, m_registry, m_last_econ_report, m_last_corp_standings, m_ui,
                                   m_ui.show_corporation_panel);


    // Research ledger (BL-1276) — nav slot 4 / F9: the mode strip, the seat's
    // nation and its queue with each entry's arrival. draw_tech_tree_panel
    // (below, F11 HUD's neighbour) is the ring itself, a canvas takeover.
    ui::draw_tech_tree_menu(m_world, m_registry.research(), m_ui);

    // Selection band (BL-213 — supersedes the BL-194/195 Selection band) — a FIXED
    // rect at the bottom of the screen, sandwiched between the shell column and
    // the right chrome column, which both run the full screen height either
    // side of it (Ben, 2026-07-28). It no longer follows the click position and
    // no longer competes with the fold-out ledgers for the column. Drawn after
    // the other chrome so it z-orders on top of it.
    {
        // The band starts at the COMMS DOCK's right edge, not the shell column
        // edge: the dock narrowed to 3/4 of the column (2026-07-30) and the band
        // takes the quarter it gave back, so the bottom strip stays solid rather
        // than showing a canvas sliver between the two. The whole rect -- both
        // flush edges and the shared strip height -- comes from shell_metrics
        // (BL-216), so the band and the dock cannot disagree about where the
        // seam between them falls.
        const ui::shell_rect band = ui::selection_band_rect(disp);
        const ImVec2 band_origin = { band.x, band.y };
        const ImVec2 band_size   = { band.w, band.h };
        m_ui.designer.card_type_x = m_ui.designer.card_type_y = -1.0f; // the unit card republishes it
        ui::draw_selection_band(m_world, m_registry, m_last_econ_report,
                                m_ui, band_origin, band_size);
        // The pin toggle (LAYOUT.md § Pinned items): on the band's header row, at its
        // top-right corner; its own window so it sits over whichever layout drew.
        ui::draw_pin_toggle(m_world, m_ui, band_origin, band_size);
        // The locator: the bottom-left tile, the width of a ledger, under the column.
        // An open ledger runs over it (Ben, 2026-11-20; LAYOUT.md § Bottom strip).
        if (!ui::any_panel_open(m_ui))
        {
            const float col_l = ui::nav_pane_width;
            const float col_r = ui::shell_column_width(disp.x);
            ui::draw_selection_locator(m_world, m_ui, {col_l, band.y}, {col_r - col_l, band.h});
        }
    }

    // The shell fold-out column is ledgers-only (BL-195), and it now really is: the
    // tile-contextual build bar used to be a second, non-ledger tenant drawn here, and
    // is a SECTION of the Construction ledger's Construction view since 2026-08-29.
    // The card's Construct button opens that ledger on that view; nothing is drawn
    // beside the ledgers any more.

    // Execute any construction request queued this frame by the build front door
    // (tile Selection element) or a placement-mode canvas click. Centralised here
    // so the const-world UI surfaces only enqueue; the world mutation happens once,
    // against app's mutable world. See construction.hpp / SELECTION.md.
    // BL-1879: in a networked game each of these presses is a session press (net_press),
    // applied on every instance by the same function, as this seat's nation. It lands a
    // turn or two later; the line says it was ordered, and the map shows the rest.
    if (m_net && m_ui.construction.pending_tile != null_entity)
    {
        net::net_press p;
        p.what   = net::net_press::op::build;
        p.tile   = m_ui.construction.pending_tile;
        p.type   = static_cast<std::uint8_t>(m_ui.construction.pending_type);
        p.target = static_cast<std::uint8_t>(m_ui.construction.pending_target);
        p.recipe = m_ui.construction.pending_recipe;
        m_net->submit_press(p);
        m_ui.construction.last_message       = "Building ordered.";
        m_ui.construction.pending_tile       = null_entity;
        m_ui.construction.pending_keeps_tile = false;
        m_ui.construction.pending_recipe     = no_recipe;
    }
    if (m_ui.construction.pending_tile != null_entity)
    {
        entity_id built = null_entity;
        // BL-1402: once the world is folded the player builds AS ITS NATION
        // (construct_nation, paid from the treasury); before, as the seat corp.
        // BL-1407: the player IS its nation, so every build is the nation's own.
        // THE BUILD QUEUE (Ben, 2026-11-25): a press on a tile whose site is still building
        // QUEUES the order rather than refusing it (construct_or_queue_nation).
        const construction_result r =
            construct_or_queue_nation(m_world, m_registry, viewing_seat(m_world), m_ui.construction.pending_tile,
                                      m_ui.construction.pending_type, m_ui.construction.pending_target,
                                      m_ui.construction.pending_recipe, built);
        if (r != construction_result::placed && r != construction_result::queued)
            audio::note_ui("ui_refused"); // SOUND.md § 3
        m_play_log.direct(m_world, "build", construction_result_name(r), m_sim_loop.day_tick(),
                          m_ui.construction.pending_tile, built,
                          static_cast<int>(m_ui.construction.pending_type),
                          static_cast<int>(m_ui.construction.pending_target), 0);
        switch (r)
        {
            case construction_result::placed:
                // BL-1246: the ground under it re-bakes now, not at the
                // source cadence (TECH_FOUNDATIONS.md § Target hardware: a
                // building placed is re-baked within 1 s).
                m_ground.touch();
                // BL-095: placement now only *starts* a durative, material-gated build
                // (ticks_remaining > 0), so the toast reflects that rather than claiming
                // it is done — the Selection card carries the live rate / ETA / paused
                // status from here on.
                m_ui.construction.last_message    = "Construction started.";
                // BL-162: the build bar must SURVIVE the build it initiated. It reads
                // `selected_entity` as its target tile, so reselecting the new BUILDING
                // makes the selection non-tile and the bar falls back to "Select a tile" —
                // the player would have to reselect the tile to place a second building
                // on it (a rich tile stacks up to 4 extraction sites), and would lose
                // "Construction started.", which is drawn inside the bar. So reselect
                // only when some OTHER surface (a placement-mode canvas click) initiated
                // the build, i.e. when the build bar is not the surface on screen. The
                // Site Finder keeps the selection too: it scopes the finder's province.
                {
                    const bool bar_showing = m_ui.show_construction_panel &&
                                             (m_ui.construction.panel_view == 0
                                              || m_ui.construction.panel_view == 2);
                    // The Build here "+" keeps its tile too (Ben, 2026-11-25): the
                    // list it was pressed on is the tile's, and stays up.
                    if (!bar_showing && !m_ui.construction.pending_keeps_tile)
                        m_ui.selected_entity = built;         // inspect the new building
                }
                break;
            case construction_result::invalid_tile:
                m_ui.construction.last_message = "Can't build there."; break;
            case construction_result::insufficient_funds:
                m_ui.construction.last_message = "Can't afford it."; break;
            case construction_result::slot_occupied:
                m_ui.construction.last_message = "Your nation already has a launchpad on this body."; break;
            case construction_result::insufficient_materials:
                m_ui.construction.last_message = "Not enough materials."; break;
            case construction_result::tech_locked:
                // BL-1273: no Digitisation node locks a type yet; the effect
                // pass (BL-1274) names the missing node here when one does.
                m_ui.construction.last_message = "Not researched yet."; break;
            case construction_result::era_locked:
                // BL-433: distinct from tech_locked on purpose — no amount of
                // research reaches this one, so saying "not researched yet" would
                // send the player looking for a tech that does not exist.
                m_ui.construction.last_message = "Not in this era."; break;
            case construction_result::wrong_air:
                // Propellant routes follow the body's air (Ben, 2026-10-09).
                m_ui.construction.last_message =
                    "This method cannot run on this body's air."; break;
            case construction_result::needs_road:
                // BL-1347 (PRODUCTION.md § A building needs a road): the one refusal
                // here the player can act on directly, so it NAMES the road rather
                // than arriving as "can't build there".
                m_ui.construction.last_message =
                    "No road reaches this tile - lay one to it first."; break;
            case construction_result::foreign_ground:
                // BL-1357: reachable only by the road door below, never by a build.
                m_ui.construction.last_message =
                    "That ground is another nation's."; break;
            case construction_result::site_busy:
                // One site per tile (Ben, 2026-10-26; PRODUCTION.md).
                m_ui.construction.last_message =
                    "A building is already under construction on this tile."; break;
            case construction_result::queued:
                // The build queue (Ben, 2026-11-25): its flat cost is held until it starts.
                m_ui.construction.last_message =
                    "Queued - it starts when this tile's site completes."; break;
            default:
                m_ui.construction.last_message = "Construction failed."; break;
        }
        m_ui.construction.pending_tile   = null_entity; // consume the request
        m_ui.construction.pending_keeps_tile = false;
        m_ui.construction.pending_recipe = no_recipe;   // and the recipe it carried
    }

    // Execute any road-placement request queued this frame by the build front door's Track/Road/
    // Highway affordances (BL-147 core, BL-172 tier). A road is an EDGE between two tiles
    // (BL-1340), not a building, so it routes through place_road — and the request NAMES THE
    // SIDE since BL-1370: the row arms, the canvas highlights every crossing the rules admit,
    // and the second press resolves which neighbour. No player surface passes
    // `k_road_side_auto` any more; the guess it stood for is what made a tile the player was
    // building OUT of answer "this tile already has an equal or better road".
    if (m_net && m_ui.construction.pending_road_tile != null_entity)
    {
        corp_command cmd; // BL-1879: the verb runs the same place_road, as the nation
        cmd.tick      = static_cast<int>(m_sim_loop.day_tick());
        cmd.corp      = viewing_seat(m_world);
        cmd.verb      = corp_verb::place_road;
        cmd.tile      = m_ui.construction.pending_road_tile;
        cmd.road_tier = m_ui.construction.pending_road_tier;
        cmd.road_side = m_ui.construction.pending_road_side;
        (void)player_command(cmd);
        m_ui.construction.last_message      = "Road ordered.";
        m_ui.construction.pending_road_tile = null_entity;
    }
    if (m_ui.construction.pending_road_tile != null_entity)
    {
        const construction_result r = place_road(
            m_world, m_registry, viewing_seat(m_world), m_ui.construction.pending_road_tile, // BL-1402
            m_ui.construction.pending_road_tier, m_ui.construction.pending_road_side);
        if (r != construction_result::placed) audio::note_ui("ui_refused"); // SOUND.md § 3
        m_play_log.direct(m_world, "place_road", construction_result_name(r), m_sim_loop.day_tick(),
                          m_ui.construction.pending_road_tile, null_entity, -1, -1,
                          static_cast<int>(m_ui.construction.pending_road_tier));
        switch (r)
        {
            case construction_result::placed:
            {
                static const char* const kName[3] = { "Track", "Road", "Highway" };
                const std::uint8_t t = m_ui.construction.pending_road_tier;
                const std::size_t  i = (t < 1u ? 1u : (t > 3u ? 3u : t)) - 1u;
                m_ui.construction.last_message = std::string(kName[i]) + " built.";
                break;
            }
            case construction_result::invalid_tile:
                m_ui.construction.last_message = "Can't build a road there."; break;
            case construction_result::needs_road:
                // BL-1348: a road is laid FROM a road, so the refusal names the thing
                // that is missing rather than the tile.
                m_ui.construction.last_message =
                    "A road is laid from a road - this tile carries none."; break;
            case construction_result::foreign_ground:
                // BL-1357: one crossing over a border, and no further.
                m_ui.construction.last_message =
                    "A road crosses a border but runs no further - that ground is another nation's."; break;
            case construction_result::insufficient_funds:
                m_ui.construction.last_message = "Can't afford the road."; break;
            default:
                m_ui.construction.last_message = "Road placement failed."; break;
        }
        m_ui.construction.pending_road_tile = null_entity; // consume the request
    }

    // BL-1255 (rail construction UI): a Track row's Build press - ONE lay_track
    // for the seat nation through the same apply_corp_command seam the wire
    // validates; the player takes no shortcut. A refusal is worded.
    if (m_ui.construction.pending_track_tile != null_entity)
    {
        const entity_id t = m_ui.construction.pending_track_tile;
        m_ui.construction.pending_track_tile = null_entity;
        // Name the steel shortfall before the seam folds it into rejected_funds.
        const float steel = m_registry.rail().track_steel_per_tile;
        const auto mit = m_world.markets.find(market_for_tile(m_world, t));
        const bool shelf_short = steel > 0.0f
            && (mit == m_world.markets.end()
                || !(mit->second.inventory[static_cast<std::size_t>(resource_type::steel)] >= steel));
        corp_command cmd;
        cmd.tick      = static_cast<int>(m_sim_loop.day_tick());
        cmd.corp      = viewing_seat(m_world);
        cmd.verb      = corp_verb::lay_track;
        cmd.tile      = t;
        cmd.as_nation = ui::rail_player_nation(m_world);
        const corp_command_result r = player_command(cmd);
        m_ui.construction.rail_message =
            r == corp_command_result::applied             ? "Track laid."
          : r == corp_command_result::rejected_funds
                ? (shelf_short ? "No steel on the shelf." : "The treasury cannot cover the track.")
          : r == corp_command_result::rejected_era_locked ? "No railway in this era."
          : r == corp_command_result::rejected_placement  ? "Track cannot go there."
                                                          : "Track refused.";
        if (r == corp_command_result::applied)
            m_ground.touch(); // the rail surface re-bakes now
    }
    if (m_ui.construction.pending_station_tile != null_entity)
    {
        corp_command cmd;
        cmd.tick      = static_cast<int>(m_sim_loop.day_tick());
        cmd.corp      = viewing_seat(m_world);
        cmd.verb      = corp_verb::build;
        cmd.type      = building_type::railway_station;
        cmd.tile      = m_ui.construction.pending_station_tile;
        cmd.as_nation = ui::rail_player_nation(m_world);
        const corp_command_result r = player_command(cmd);
        m_ui.construction.rail_message =
            r == corp_command_result::applied             ? "Railway station started."
          : r == corp_command_result::rejected_funds      ? "The treasury cannot cover the station."
          : r == corp_command_result::rejected_placement  ? "A station cannot stand there."
          : r == corp_command_result::rejected_era_locked ? "No railway in this era."
                                                          : "Station refused.";
        if (r == corp_command_result::applied)
            m_ground.touch();
        m_ui.construction.pending_station_tile = null_entity;
    }

    // BL-1437: execute an obsolete-type toggle queued by the Military ledger's Design
    // tab, through the same seam any caller uses (`set_unit_obsolete`).
    if (m_ui.military.pending_obsolete_row >= 0)
    {
        corp_command cmd;
        cmd.corp      = viewing_seat(m_world);
        cmd.verb      = corp_verb::set_unit_obsolete;
        cmd.unit_type = static_cast<std::uint16_t>(m_ui.military.pending_obsolete_row);
        cmd.order     = m_ui.military.pending_obsolete_value ? 1u : 0u;
        player_command(cmd, nullptr);
        m_ui.military.pending_obsolete_row = -1; // consume the request
    }

    // Execute any hire-unit request queued this frame by the build front door's
    // Hire affordance (BL-324). Routes through the same corp_verb seam corp_ai
    // scores for rival corps — the player takes no shortcut around it.
    if (m_ui.construction.pending_hire_tile != null_entity)
    {
        corp_command cmd;
        cmd.corp      = viewing_seat(m_world);
        cmd.verb      = corp_verb::hire_unit;
        cmd.tile      = m_ui.construction.pending_hire_tile;
        cmd.unit_type = m_ui.construction.pending_hire_unit_type;
        entity_id hired = null_entity;
        const corp_command_result r = player_command(cmd, &hired);
        switch (r)
        {
            case corp_command_result::applied:
                // BL-1435: the hire is queued at the base, not raised yet — the
                // Military ledger's Recruit tab shows it mustering.
                m_ui.construction.last_message = "Unit mustering.";
                m_ui.military.raise_refused = false;
                (void)hired;
                break;
            case corp_command_result::rejected_funds:
                // Either leg: the BL-394 credit cost or the gated-axis
                // resource draw — the seam refuses both through one result.
                m_ui.construction.last_message = "Can't afford or supply it.";
                m_ui.military.raise_refused = true; break;
            case corp_command_result::rejected_no_recruits:
                // BL-1463 (MILITARY.md § Recruits): the land pool cannot fill its men.
                m_ui.construction.last_message =
                    recruit_shortfall_text(hire_unit_recruits(cmd.unit_type),
                                           recruit_pool(m_world, viewing_seat(m_world), recruit_theatre::land)) + ".";
                m_ui.military.raise_refused = true; break;
            default:
                m_ui.construction.last_message = "Hiring failed.";
                m_ui.military.raise_refused = true; break;
        }
        m_ui.construction.pending_hire_tile = null_entity; // consume the request
    }

    // Execute a demolition queued this frame by the building Selection element. The
    // selection is cleared on success: the entity it pointed at no longer exists, and
    // leaving it dangling would leave the panel resolving a dead id.
    if (m_net && m_ui.construction.pending_demolish != null_entity)
    {
        net::net_press p; // BL-1879
        p.what    = net::net_press::op::demolish;
        p.subject = m_ui.construction.pending_demolish;
        m_net->submit_press(p);
        m_ui.construction.last_message     = "Demolition ordered.";
        m_ui.construction.pending_demolish = null_entity;
    }
    if (m_ui.construction.pending_demolish != null_entity)
    {
        const entity_id doomed = m_ui.construction.pending_demolish;
        const bool      razed  = demolish_building(m_world, viewing_seat(m_world), doomed); // BL-1402
        if (!razed) audio::note_ui("ui_refused"); // SOUND.md § 3
        m_play_log.direct(m_world, "demolish", razed ? "applied" : "refused", m_sim_loop.day_tick(),
                          null_entity, doomed, -1, -1, 0);
        if (razed)
        {
            m_ui.construction.last_message = "Demolished.";
            if (m_ui.selected_entity == doomed)
                m_ui.selected_entity = null_entity;
        }
        else
        {
            m_ui.construction.last_message = "Couldn't demolish that.";
        }
        m_ui.construction.pending_demolish = null_entity; // consume the request
    }

    // THE BUILD HERE "-" (Ben, 2026-11-25): one fewer of a kind on a tile - an order
    // cancelled before a site, a site before a standing building.
    if (m_net && m_ui.construction.pending_reduce_tile != null_entity)
    {
        net::net_press p; // BL-1879
        p.what   = net::net_press::op::reduce;
        p.tile   = m_ui.construction.pending_reduce_tile;
        p.type   = static_cast<std::uint8_t>(m_ui.construction.pending_reduce_type);
        p.target = static_cast<std::uint8_t>(m_ui.construction.pending_reduce_target);
        p.recipe = m_ui.construction.pending_reduce_recipe;
        m_net->submit_press(p);
        m_ui.construction.last_message        = "Removal ordered.";
        m_ui.construction.pending_reduce_tile = null_entity;
    }
    if (m_ui.construction.pending_reduce_tile != null_entity)
    {
        const tile_reduce_result rr =
            reduce_on_tile(m_world, m_registry, viewing_seat(m_world), m_ui.construction.pending_reduce_tile,
                           m_ui.construction.pending_reduce_type, m_ui.construction.pending_reduce_target,
                           m_ui.construction.pending_reduce_recipe);
        if (rr == tile_reduce_result::none) audio::note_ui("ui_refused"); // SOUND.md § 3
        m_play_log.direct(m_world, "reduce",
                          rr == tile_reduce_result::order_cancelled ? "order_cancelled"
                          : rr == tile_reduce_result::site_cancelled ? "site_cancelled"
                          : rr == tile_reduce_result::demolished     ? "demolished" : "refused",
                          m_sim_loop.day_tick(), m_ui.construction.pending_reduce_tile, null_entity,
                          static_cast<int>(m_ui.construction.pending_reduce_type),
                          static_cast<int>(m_ui.construction.pending_reduce_target), 0);
        switch (rr)
        {
            case tile_reduce_result::order_cancelled:
                m_ui.construction.last_message = "Queued order cancelled; its cost returned."; break;
            case tile_reduce_result::site_cancelled:
                m_ui.construction.last_message = "Construction cancelled."; break;
            case tile_reduce_result::demolished:
                m_ui.construction.last_message = "Demolished."; break;
            default:
                m_ui.construction.last_message = "Nothing of that kind here to remove."; break;
        }
        if (rr == tile_reduce_result::site_cancelled || rr == tile_reduce_result::demolished)
            m_ground.touch();
        m_ui.construction.pending_reduce_tile = null_entity; // consume the request
    }

    // The building card's Mothball / Reopen (BL-1879: deferred from the draw).
    if (m_ui.construction.pending_mothball != null_entity)
    {
        const entity_id b = m_ui.construction.pending_mothball;
        m_ui.construction.pending_mothball = null_entity;
        if (m_net)
        {
            net::net_press p;
            p.what    = net::net_press::op::mothball;
            p.subject = b;
            m_net->submit_press(p);
        }
        else if (const auto it = m_world.buildings.find(b); it != m_world.buildings.end())
        {
            it->second.decommissioned = !it->second.decommissioned;
            invalidate_logistics_caches(m_world); // a (un)decommissioned port/hub (un)anchors supply
        }
    }

    // A Construction ledger queue row's cancel (Ben, 2026-11-25).
    if (m_net && m_ui.construction.pending_cancel_queued >= 0)
    {
        const auto i = static_cast<std::size_t>(m_ui.construction.pending_cancel_queued);
        if (i < m_world.build_queue.size())
        {
            const world::queued_build& q = m_world.build_queue[i];
            net::net_press p; // BL-1879: the order as the presser saw it
            p.what   = net::net_press::op::cancel_queued;
            p.index  = static_cast<std::uint32_t>(i);
            p.tile   = q.tile;
            p.type   = static_cast<std::uint8_t>(q.type);
            p.target = static_cast<std::uint8_t>(q.target);
            p.recipe = q.recipe;
            m_net->submit_press(p);
            m_ui.construction.last_message = "Cancel ordered.";
        }
        m_ui.construction.pending_cancel_queued = -1;
    }
    if (m_ui.construction.pending_cancel_queued >= 0)
    {
        const bool ok = cancel_queued_build(m_world, static_cast<std::size_t>(m_ui.construction.pending_cancel_queued));
        if (!ok) audio::note_ui("ui_refused");
        m_play_log.direct(m_world, "cancel_queued", ok ? "applied" : "refused", m_sim_loop.day_tick(),
                          null_entity, null_entity, m_ui.construction.pending_cancel_queued, -1, 0);
        m_ui.construction.last_message = ok ? "Queued order cancelled; its cost returned." : "";
        m_ui.construction.pending_cancel_queued = -1;
    }

    // (BL-343's law enact/repeal executor lived here until BL-480: a law has an
    // author, and enactment is the author nation's act — no player surface
    // enqueues a law flip any more.)

    // March / Halt / Disband (BL-575) — the unit card's three presses, all
    // routed through the SAME corp_verb seam corp_ai scores for rival units
    // (MILITARY.md § Marching); the player takes no shortcut around it. March
    // is two-step: the card press only ARMS `pending_march_unit`, and the
    // Planetary canvas fills `pending_march_dest_tile` on the qualifying tile
    // click (body_surface_canvas.cpp), so this only fires once both halves are in.
    if (m_ui.pending_march_unit != null_entity && m_ui.pending_march_dest_tile != null_entity)
    {
        corp_command cmd;
        cmd.tick     = static_cast<int>(m_sim_loop.day_tick());
        cmd.corp     = viewing_seat(m_world);
        cmd.verb     = corp_verb::march_unit;
        cmd.subject  = m_ui.pending_march_unit;
        cmd.tile     = m_ui.pending_march_dest_tile; // BL-1443: every march goes to a tile
        const auto r = player_command(cmd);
        // Parity with the right-click (Ben, 2026-10-27: a front unit is unassigned and
        // obeys): once the march is accepted, a unit on a front leaves it, so the next
        // tick's front step cannot re-order it. A refused march leaves it on its front.
        if (r == corp_command_result::applied)
        {
            const auto uit = m_world.units.find(cmd.subject);
            if (uit != m_world.units.end() && uit->second.front != null_entity)
            {
                corp_command un;
                un.tick    = cmd.tick;
                un.corp    = viewing_seat(m_world);
                un.verb    = corp_verb::assign_front;
                un.subject = cmd.subject;
                un.tile    = null_entity; // unassign: the hand order wins
                (void)player_command(un);
            }
        }
        switch (r)
        {
            case corp_command_result::applied:
                m_ui.construction.last_message = "Marching."; break;
            case corp_command_result::rejected_state:
                // Already there, in a battle, refitting, or spent and aimed at an
                // enemy — MILITARY.md § Marching's "walking away from contact is a
                // priced withdrawal, never a march" (withdraw_from_battle is the
                // card's separate press); a spent unit starts no fight.
                // BL-1679: an empty tank says so (MILITARY.md § Carried supplies).
                m_ui.construction.last_message = march_refused_for_fuel(m_world, cmd.subject)
                    ? "Can't march — out of fuel. It moves again once fuel arrives."
                    : "Can't march — already there, in a fight, refitting, or too spent to attack.";
                break;
            case corp_command_result::rejected_terrain:
                // BL-1455 (MILITARY.md § Terrain and the classes): the class's wall.
                m_ui.construction.last_message = "Can't march there — its class can't cross that ground without a road.";
                break;
            case corp_command_result::rejected_border:
                m_ui.construction.last_message = "Can't march there — the only way crosses another nation's land.";
                break;
            default:
                m_ui.construction.last_message = "Can't march there."; break;
        }
        m_ui.pending_march_unit          = null_entity; // consume the request
        m_ui.pending_march_dest_tile     = null_entity;
    }

    // Right-click orders (BL-1443; SELECTION.md § Right-click orders): the canvas
    // queued a march to one tile for every unit of the player's selection. In this
    // order, through the one seam: when the confirm asked for a declare, every unit's
    // march is CHECKED first (`march_check`, read-only, reading the declare's target
    // as hostile already) and the declare is filed only if at least one would be
    // accepted — a declare-and-attack whose every march is refused declares nothing.
    // Then `declare_hostile`, then per unit (ascending id) `march_unit`, and, once a
    // march is accepted, `assign_front` with a null tile when the unit is on a front
    // (a hand order overrides the front). The declare goes BEFORE the marches, not
    // after the first accepted one, because the verb's spent-attacker refusal reads
    // hostility: a march filed before the declare would be judged as a march onto a
    // neutral stack. An attack is only a march onto the enemy stack's tile; the
    // world opens the battle. One status line reports the whole stack.
    if (!m_ui.pending_unit_order_units.empty() && m_ui.pending_unit_order_tile != null_entity)
    {
        const int tick = static_cast<int>(m_sim_loop.day_tick());
        bool go = true;
        // A declare-and-attack is filed by the Diplomacy ledger's declaration: its
        // outcome, a refusal above all, is also the ledger's result line, since the
        // declaration has closed and the player is looking at the ledger.
        const bool        from_declaration = m_ui.pending_unit_order_declare != null_entity;
        std::string       declared_line;
        if (m_ui.pending_unit_order_declare != null_entity)
        {
            bool any = false, walled = false, dry = false;
            for (const entity_id unit : m_ui.pending_unit_order_units)
            {
                const corp_command_result cr =
                    march_check(m_world, viewing_seat(m_world), unit, m_ui.pending_unit_order_tile,
                                m_ui.pending_unit_order_declare, nullptr, &m_registry.military());
                any    = any || cr == corp_command_result::applied;
                walled = walled || cr == corp_command_result::rejected_terrain;
                dry    = dry || (cr == corp_command_result::rejected_state
                                 && march_refused_for_fuel(m_world, unit)); // BL-1679
            }
            if (!any)
            {
                go = false;
                m_ui.construction.last_message = walled
                    ? "Can't attack there — their class can't cross that ground without a road."
                    : dry ? "Can't attack there — out of fuel."
                    : "Can't attack there.";
            }
        }
        if (go && m_ui.pending_unit_order_declare != null_entity)
        {
            // BL-1459 (RELATIONS.md § 7): the declare-and-attack opens a WAR, with the
            // attacked tile's province as its first goal (`attack_goal_province`; the
            // defender's capital province when the stack stands off its own ground).
            // A player already declared on, and not yet answering, answers instead.
            const entity_id target = m_ui.pending_unit_order_declare;
            // BL-1706: the war in which the two stand on OPPOSITE SIDES, leaders or
            // joiners (`war_of_member`). Only the leaders' own unanswered war is answered;
            // any other war already across makes them enemies, so the attack needs no
            // declaration and none is sent (a second one would be refused).
            const war_record* existing = war_of_member(m_world, viewing_seat(m_world), target);
            const bool answering = existing != nullptr && existing->defender == viewing_seat(m_world)
                                && existing->declarer == target && !existing->answered;
            const bool already_across = existing != nullptr && !answering;
            corp_command cmd;
            cmd.tick         = tick;
            cmd.corp         = viewing_seat(m_world);
            cmd.verb         = answering ? corp_verb::answer_war : corp_verb::declare_war;
            cmd.counterparty = target;
            cmd.air_provinces = no_air_provinces();
            // The declaration's goals (diplomacy.md § The declaration: the right-click
            // opens it with the attacked province chosen, and the player may change
            // them); none named = the attacked tile's province alone.
            if (m_ui.pending_unit_order_goals.empty())
                cmd.air_provinces[0] = attack_goal_province(m_world, target, m_ui.pending_unit_order_tile);
            else
                for (std::size_t g = 0; g < m_ui.pending_unit_order_goals.size() && g < cmd.air_provinces.size(); ++g)
                    cmd.air_provinces[g] = m_ui.pending_unit_order_goals[g];
            const corp_command_result r = already_across ? corp_command_result::rejected_state
                : cmd.air_provinces[0] == 0
                ? corp_command_result::rejected_invalid
                : player_command(cmd);
            // Already hostile (the declare raced another): the attack still stands.
            go = r == corp_command_result::applied || already_across
              || is_hostile(m_world, viewing_seat(m_world), target);
            if (r == corp_command_result::applied)
            {
                const char* nm = actor_name(m_world, target);
                const std::string them = (nm != nullptr && nm[0] != '\0') ? nm : "them";
                declared_line = answering ? "You answered " + them + ". " : "War declared on " + them + ". ";
            }
            if (!go)
                m_ui.construction.last_message = r == corp_command_result::rejected_state
                    ? "Couldn't declare war — a truce stands, or a war is already open."
                    : "Couldn't declare war.";
        }
        if (go)
        {
            int marching = 0, refused = 0, walled = 0, dry = 0, shut = 0;
            for (const entity_id unit : m_ui.pending_unit_order_units)
            {
                corp_command cmd;
                cmd.tick     = tick;
                cmd.corp     = viewing_seat(m_world);
                cmd.verb     = corp_verb::march_unit;
                cmd.subject  = unit;
                cmd.tile     = m_ui.pending_unit_order_tile;
                const corp_command_result mr = player_command(cmd);
                const bool applied = mr == corp_command_result::applied;
                (applied ? marching : refused) += 1;
                walled += mr == corp_command_result::rejected_terrain ? 1 : 0; // BL-1455
                shut   += mr == corp_command_result::rejected_border ? 1 : 0;
                dry    += mr == corp_command_result::rejected_state && march_refused_for_fuel(m_world, unit)
                        ? 1 : 0; // BL-1679
                // Unassign only once the march is accepted: a refused order leaves
                // the unit on its front. Both land in this frame, before the next
                // tick's front step could re-order it.
                const auto uit = m_world.units.find(unit);
                if (applied && uit != m_world.units.end() && uit->second.front != null_entity)
                {
                    corp_command un;
                    un.tick    = tick;
                    un.corp    = viewing_seat(m_world);
                    un.verb    = corp_verb::assign_front;
                    un.subject = unit;
                    un.tile    = null_entity; // unassign: the hand order wins
                    (void)player_command(un);
                }
            }
            const char* verb = m_ui.pending_unit_order_attack ? " attacking" : " marching";
            // BL-1455: a refusal for the class's wall says so, in the same line.
            const std::string wall_note = walled > 0
                ? std::string(" — ") + (walled == refused && marching == 0 ? "" : std::to_string(walled) + " ")
                      + "can't cross that ground without a road"
                : std::string();
            // BL-1679: so does a refusal for an empty tank (MILITARY.md § Carried supplies).
            const std::string fuel_note = dry > 0
                ? std::string(walled > 0 ? "; " : " — ") + (dry == refused && marching == 0 ? "" : std::to_string(dry) + " ")
                      + "out of fuel"
                : std::string();
            const std::string border_note = shut > 0
                ? std::string(walled + dry > 0 ? "; " : " — ") + (shut == refused && marching == 0 ? "" : std::to_string(shut) + " ")
                      + "no way round another nation's land"
                : std::string();
            const std::string notes = wall_note + fuel_note + border_note;
            if (marching == 0)
                m_ui.construction.last_message = std::string(m_ui.pending_unit_order_attack
                    ? "Can't attack there" : "Can't march there") + (notes.empty() ? "." : notes);
            else if (refused == 0)
                m_ui.construction.last_message = std::to_string(marching) + verb;
            else
                m_ui.construction.last_message = std::to_string(marching) + verb + ", "
                                               + std::to_string(refused) + " refused" + notes;
        }
        m_ui.pending_unit_order_units.clear(); // consume the request
        m_ui.pending_unit_order_tile     = null_entity;
        if (from_declaration)
            m_ui.diplomacy.message = declared_line + m_ui.construction.last_message;
        m_ui.pending_unit_order_declare  = null_entity;
        m_ui.pending_unit_order_attack   = false;
        m_ui.pending_unit_order_goals.clear();
    }

    if (m_ui.pending_halt_unit != null_entity)
    {
        corp_command cmd;
        cmd.tick    = static_cast<int>(m_sim_loop.day_tick());
        cmd.corp    = viewing_seat(m_world);
        cmd.verb    = corp_verb::halt_unit;
        cmd.subject = m_ui.pending_halt_unit;
        const auto r = player_command(cmd);
        m_ui.construction.last_message =
            (r == corp_command_result::applied) ? "Halted." : "Already halted.";
        m_ui.pending_halt_unit = null_entity; // consume the request
    }

    if (m_ui.pending_disband_unit != null_entity)
    {
        const entity_id doomed = m_ui.pending_disband_unit;
        corp_command    cmd;
        cmd.tick    = static_cast<int>(m_sim_loop.day_tick());
        cmd.corp    = viewing_seat(m_world);
        cmd.verb    = corp_verb::disband_unit;
        cmd.subject = doomed;
        const auto r = player_command(cmd);
        if (r == corp_command_result::applied)
        {
            m_ui.construction.last_message = "Disbanded.";
            // Same dangling-selection guard as the demolish path just above:
            // the entity no longer exists, and manpower gets no refund
            // (MILITARY.md § Marching), so there is nothing left to inspect.
            if (m_ui.selected_entity == doomed)
                m_ui.selected_entity = null_entity;
        }
        else
        {
            m_ui.construction.last_message = "Couldn't disband that.";
        }
        m_ui.pending_disband_unit = null_entity; // consume the request
    }

    // The unit designer's Save (military.md § The designer, "A pick drafts; Save
    // commits"; NR-1096): one `set_unit_design` per changed slot, through the same
    // seam any caller uses. The saved draft is at once the class's live design. A
    // refusal mutates nothing; the message names how much landed.
    if (!m_ui.designer.pending.empty())
    {
        int         applied = 0, sent = 0;
        std::string why;
        for (const auto& p : m_ui.designer.pending)
        {
            corp_command cmd;
            cmd.tick      = static_cast<int>(m_sim_loop.day_tick());
            cmd.corp      = viewing_seat(m_world);
            cmd.verb      = p.air ? corp_verb::set_air_design // BL-1450
                          : p.sea ? corp_verb::set_ship_design // BL-1534
                                  : corp_verb::set_unit_design;
            cmd.order     = static_cast<uint32_t>(p.cls);
            cmd.recipe    = static_cast<uint16_t>(p.slot);
            cmd.unit_type = p.item;
            ++sent;
            const corp_command_result r = player_command(cmd);
            if (r != corp_command_result::applied)
                m_ui.designer.refused.push_back(p); // back into the draft next draw
            switch (r)
            {
                case corp_command_result::applied:              ++applied; break;
                case corp_command_result::rejected_tech_locked: if (why.empty()) why = "not researched yet"; break;
                case corp_command_result::rejected_state:       if (why.empty()) why = "already fitted"; break;
                default:                                        if (why.empty()) why = "that kit does not fit its slot"; break;
            }
        }
        const bool air_save = m_ui.designer.pending.front().air;
        const bool sea_save = m_ui.designer.pending.front().sea;
        if (applied == sent)
            m_ui.designer.last_message = air_save ? "Saved: new wings are raised with this design."
                                       : sea_save ? "Saved: new ships are raised with this design."
                                                  : "Saved: new units are raised with this design.";
        else
            m_ui.designer.last_message = "Saved " + std::to_string(applied) + " of " + std::to_string(sent)
                                       + " changes; the rest were refused: " + why + ".";
        m_ui.designer.pending.clear(); // consume the request
        m_ui.designer.save_answered = true;
    }

    // BL-1450 (air UI): the three air presses, each through the same seam any caller
    // uses. A refusal mutates nothing and is worded where the press was made.

    // BL-1534: the Military ledger's sea Raise: `hire_ship` at the chosen port's tile.
    if (m_ui.military.pending_ship_tile != null_entity)
    {
        corp_command cmd;
        cmd.tick      = static_cast<int>(m_sim_loop.day_tick());
        cmd.corp      = viewing_seat(m_world);
        cmd.verb      = corp_verb::hire_ship;
        cmd.tile      = m_ui.military.pending_ship_tile;
        cmd.unit_type = m_ui.military.pending_ship_row;
        const corp_command_result sr = player_command(cmd);
        m_ui.military.sea_raise_refused = sr != corp_command_result::applied;
        switch (sr)
        {
            case corp_command_result::applied:
                m_ui.military.sea_message = "Ship mustering."; break;
            case corp_command_result::rejected_funds:
                m_ui.military.sea_message = "Can't afford or supply it."; break;
            case corp_command_result::rejected_placement:
                m_ui.military.sea_message = "No port of yours there."; break;
            case corp_command_result::rejected_no_recruits:
                m_ui.military.sea_message =
                    recruit_shortfall_text(ship_crew(m_registry, cmd.unit_type),
                                           recruit_pool(m_world, viewing_seat(m_world), recruit_theatre::sea)) + ".";
                break;
            default:
                m_ui.military.sea_message = "Raising the ship failed."; break;
        }
        m_ui.military.pending_ship_tile = null_entity; // consume the request
    }
    // BL-1534: the ship card's presses and the canvas right-click, in the order pressed.
    if (!m_ui.ship.pending.empty())
    {
        for (corp_command cmd : m_ui.ship.pending)
        {
            cmd.tick = static_cast<int>(m_sim_loop.day_tick());
            const uint32_t said = cmd.order;
            if (cmd.verb == corp_verb::land_units)
                cmd.order = 0; // the card's mark for its own wording; the seam reads the tile
            m_ui.ship.last_message = ui::ship_order_answer(cmd.verb, said, player_command(cmd));
        }
        m_ui.ship.pending.clear();
    }
    // BL-1431: the missile section's presses (stock, intercept, fire), in the order pressed.
    if (!m_ui.missile.pending.empty())
    {
        for (corp_command cmd : m_ui.missile.pending)
        {
            cmd.tick = static_cast<int>(m_sim_loop.day_tick());
            m_ui.missile.last_message = ui::missile_order_answer(cmd.verb, player_command(cmd));
        }
        m_ui.missile.pending.clear();
        m_ui.missile.targets.clear(); // the strike moved the world: re-read the targets
    }

    // The Military ledger's air Raise: `hire_wing` at the chosen airbase's tile.
    if (m_ui.military.pending_wing_tile != null_entity)
    {
        corp_command cmd;
        cmd.tick      = static_cast<int>(m_sim_loop.day_tick());
        cmd.corp      = viewing_seat(m_world);
        cmd.verb      = corp_verb::hire_wing;
        cmd.tile      = m_ui.military.pending_wing_tile;
        cmd.unit_type = m_ui.military.pending_wing_row;
        entity_id wing = null_entity;
        const corp_command_result wr = player_command(cmd, &wing);
        m_ui.military.air_raise_refused = wr != corp_command_result::applied;
        switch (wr)
        {
            case corp_command_result::applied:
                m_ui.military.air_message = "Wing mustering."; break;
            case corp_command_result::rejected_funds:
                m_ui.military.air_message = "Can't afford or supply it."; break;
            case corp_command_result::rejected_placement:
                m_ui.military.air_message = "No airbase of yours there."; break;
            case corp_command_result::rejected_no_recruits:
                // BL-1463 (MILITARY.md § Recruits): the air pool cannot fill its crew.
                m_ui.military.air_message =
                    recruit_shortfall_text(wing_crew(m_registry, cmd.unit_type),
                                           recruit_pool(m_world, viewing_seat(m_world), recruit_theatre::air)) + ".";
                break;
            default:
                m_ui.military.air_message = "Raising the wing failed."; break;
        }
        m_ui.military.pending_wing_tile = null_entity; // consume the request
    }
    // The wing card's mission and remove presses, and the canvas right-click:
    // `assign_air_mission` with the whole province list.
    if (m_ui.wing.pending_wing != null_entity)
    {
        corp_command cmd;
        cmd.tick    = static_cast<int>(m_sim_loop.day_tick());
        cmd.corp    = viewing_seat(m_world);
        cmd.verb    = corp_verb::assign_air_mission;
        cmd.subject = m_ui.wing.pending_wing;
        cmd.order   = m_ui.wing.pending_mission;
        cmd.air_provinces = no_air_provinces();
        for (std::size_t i = 0; i < m_ui.wing.pending_provinces.size() && i < cmd.air_provinces.size(); ++i)
            cmd.air_provinces[i] = m_ui.wing.pending_provinces[i];
        switch (player_command(cmd))
        {
            case corp_command_result::applied:
                m_ui.wing.last_message = m_ui.wing.pending_mission == 0 ? "Wing stood down." : "Mission assigned."; break;
            case corp_command_result::rejected_placement:
                m_ui.wing.last_message = "Out of range."; break;
            case corp_command_result::rejected_state:
                // Two causes share the code: strategic bombing over a province not
                // held by a nation you are hostile to, and an assignment that
                // changes nothing. Name the one this press meant.
                m_ui.wing.last_message = m_ui.wing.pending_mission == static_cast<std::uint8_t>(air_mission::strategic)
                    ? "Strategic bombing only over a nation you are hostile to."
                    : "Nothing to change.";
                break;
            default:
                m_ui.wing.last_message = "The wing can't fly that."; break;
        }
        m_ui.wing.pending_wing = null_entity; // consume the request
        m_ui.wing.pending_provinces.clear();
    }

    // Refit to a newer type (Ben, 2026-10-27): the unit card's Refit menu, through the
    // same seam any caller uses (`refit_unit`). A refusal mutates nothing.
    if (m_ui.pending_refit_unit != null_entity)
    {
        corp_command cmd;
        cmd.tick      = static_cast<int>(m_sim_loop.day_tick());
        cmd.corp      = viewing_seat(m_world);
        cmd.verb      = corp_verb::refit_unit;
        cmd.subject   = m_ui.pending_refit_unit;
        cmd.unit_type = m_ui.pending_refit_type;
        switch (player_command(cmd))
        {
            case corp_command_result::applied:
                m_ui.construction.last_message = "Refit begun."; break;
            case corp_command_result::rejected_funds:
                m_ui.construction.last_message = "Can't afford that refit."; break;
            case corp_command_result::rejected_placement:
                m_ui.construction.last_message = "Refit only on your own ground."; break;
            case corp_command_result::rejected_state:
                m_ui.construction.last_message = "Can't refit — in a fight, or already refitting."; break;
            default:
                m_ui.construction.last_message = "Can't refit to that type."; break;
        }
        m_ui.pending_refit_unit = null_entity; // consume the request
    }

    // Fronts (BL-1427; MILITARY.md § Fronts): the front card's Hold / Push, through
    // the same seam any caller uses (`set_front_order`). A refusal mutates nothing.
    if (m_ui.pending_front_order_tile != null_entity)
    {
        corp_command cmd;
        cmd.tick  = static_cast<int>(m_sim_loop.day_tick());
        cmd.corp  = viewing_seat(m_world);
        cmd.verb  = corp_verb::set_front_order;
        cmd.tile  = m_ui.pending_front_order_tile;
        cmd.order = m_ui.pending_front_order_value;
        switch (player_command(cmd))
        {
            case corp_command_result::applied:
                m_ui.construction.last_message =
                    m_ui.pending_front_order_value == 1 ? "Front ordered to push." : "Front ordered to hold.";
                break;
            case corp_command_result::rejected_state:
                // rejected_state is also "no change" (a second press in one frame).
                m_ui.construction.last_message = m_ui.pending_front_order_value == 1
                    ? "Can't push there: not hostile, or already pushing."
                    : "That front already holds.";
                break;
            default:
                m_ui.construction.last_message = "No such front."; break;
        }
        m_ui.pending_front_order_tile = null_entity; // consume the request
    }

    // Defend this province (BL-1504): the same menu's entry. One `defend_province` per
    // unit, in the group's ascending id.
    if (!m_ui.pending_defend_province.empty())
    {
        int applied = 0, refused = 0;
        for (const auto& [unit, province] : m_ui.pending_defend_province)
        {
            corp_command cmd;
            cmd.tick     = static_cast<int>(m_sim_loop.day_tick());
            cmd.corp     = viewing_seat(m_world);
            cmd.verb     = corp_verb::defend_province;
            cmd.subject  = unit;
            cmd.province = province;
            const corp_command_result r = player_command(cmd);
            (r == corp_command_result::applied || r == corp_command_result::rejected_state
                 ? applied : refused) += 1;
        }
        const bool clearing = m_ui.pending_defend_province.front().second == no_province;
        if (refused == 0)
            m_ui.construction.last_message = clearing ? "No longer defending." : "Defending this province.";
        else if (applied == 0)
            m_ui.construction.last_message = "Can't defend this province: it holds no ground of yours.";
        else
            m_ui.construction.last_message = std::to_string(applied) + " defending, "
                                           + std::to_string(refused) + " refused.";
        m_ui.pending_defend_province.clear(); // consume the request
    }

    // BL-1737 (MILITARY.md § Army groups): Form group, Merge and Split off — one
    // `set_army_group` per unit, ascending id. Form and Split put the first unit into a
    // new group and the rest into it; Merge puts each unit into the shown group. The band
    // then shows the group the units went to.
    if (m_ui.pending_army_group.kind != 0)
    {
        const ui_state::army_group_op op = m_ui.pending_army_group;
        m_ui.pending_army_group = {};
        std::vector<entity_id> units = op.units;
        std::sort(units.begin(), units.end());
        units.erase(std::unique(units.begin(), units.end()), units.end());
        if (m_net && !units.empty())
        {
            // BL-1879: the whole loop is one press, so the group the first unit makes
            // is the one the rest join on every instance.
            const std::size_t asked = units.size();
            if (units.size() > net::k_max_press_units)
                units.resize(net::k_max_press_units);
            net::net_press p;
            p.what       = net::net_press::op::army_group;
            p.group_kind = static_cast<std::uint8_t>(op.kind);
            p.subject    = op.kind == 2 ? op.target : null_entity;
            p.units      = units;
            m_net->submit_press(p);
            m_ui.construction.last_message = op.kind == 2 ? "Merge ordered." : "Army group ordered.";
            if (asked > units.size()) // review 2: say so, never drop them silently
                m_ui.construction.last_message += " Only the first " + std::to_string(units.size()) + " of "
                                                + std::to_string(asked) + " units: select the rest again.";
        }
        else
        {
            entity_id into = op.kind == 2 ? op.target : null_entity;
            int applied = 0, refused = 0;
            for (const entity_id unit : units)
            {
                corp_command cmd;
                cmd.tick         = static_cast<int>(m_sim_loop.day_tick());
                cmd.corp         = viewing_seat(m_world);
                cmd.verb         = corp_verb::set_army_group;
                cmd.subject      = unit;
                cmd.counterparty = into;
                cmd.order        = into == null_entity ? 1u : 0u;
                entity_id made = null_entity;
                const corp_command_result r = player_command(cmd, &made);
                if (r == corp_command_result::applied)
                {
                    ++applied;
                    if (into == null_entity)
                        into = made;
                }
                else
                    ++refused;
            }
            const std::string name = army_group_name(m_world, into);
            if (applied == 0)
                m_ui.construction.last_message = op.kind == 2 ? "Couldn't merge those groups."
                                                              : "Couldn't form an army group.";
            else if (op.kind == 1)
                m_ui.construction.last_message = name + " formed.";
            else if (op.kind == 2)
                m_ui.construction.last_message = "Merged into the " + name + ".";
            else
                m_ui.construction.last_message = "Split off as the " + name + ".";
            if (refused > 0 && applied > 0)
                m_ui.construction.last_message += " " + std::to_string(refused) + " refused.";
            if (into != null_entity)
                ui::select_army_group(m_world, m_ui, into);
        }
    }

    // Assign to front (BL-1427): the unit card's and the unit group's menu — one
    // `assign_front` per unit, the group's units in ascending id.
    if (!m_ui.pending_front_assign.empty())
    {
        int applied = 0, refused = 0;
        for (const auto& [unit, tile] : m_ui.pending_front_assign)
        {
            corp_command cmd;
            cmd.tick    = static_cast<int>(m_sim_loop.day_tick());
            cmd.corp    = viewing_seat(m_world);
            cmd.verb    = corp_verb::assign_front;
            cmd.subject = unit;
            cmd.tile    = tile;
            const corp_command_result r = player_command(cmd);
            // A unit already where it was sent (rejected_state: no change) is not a refusal.
            (r == corp_command_result::applied || r == corp_command_result::rejected_state
                 ? applied : refused) += 1;
        }
        const bool unassign = m_ui.pending_front_assign.front().second == null_entity;
        if (refused == 0)
            m_ui.construction.last_message = unassign ? "Unassigned." : "Assigned to the front.";
        else if (applied == 0)
            m_ui.construction.last_message = unassign ? "Couldn't unassign." : "Couldn't assign to that front.";
        else
            m_ui.construction.last_message = std::to_string(applied) + " assigned, "
                                           + std::to_string(refused) + " refused.";
        m_ui.pending_front_assign.clear(); // consume the request
    }

    // Ledger presses (BL-293; the trade presses since BL-1269) — same
    // seam-consuming shape as the survey dispatch above, applied through
    // apply_corp_command so the player's press and a rival corp's command share
    // one implementation. A TRADE press's result is surfaced on the Trades tab
    // (`ui_state::trade_message`), and a refusal mutates nothing, so the player
    // is told why. What `set_trade` refuses is exactly `trade_is_valid` plus two
    // bounds (corp_command.cpp): rejected_invalid for a source market where the
    // corporation holds no trade building (Ben, 2026-10-10), points that are not
    // finite, not > 0 or above max_trade_points, the same market at both ends, a
    // market that no longer exists, a good trade does not carry (capacity 0, or
    // a grid good), or no acting corporation; rejected_placement when no leg
    // reaches the destination from the source market's centre, or the two markets are
    // on different bodies (BL-1923: rockets carry that); rejected_state when the
    // corporation already holds max_trades_per_corp trades. The form pre-checks
    // most of these, so a refusal here is mostly a race or an edge the form let
    // through; the message names the whole set rather than guessing one. Other presses' rejections mean a race (the target
    // already gone) and the correct response is to do nothing.
    for (corp_command& cmd : m_ui.pending_order_commands)
    {
        cmd.tick = static_cast<int>(m_sim_loop.day_tick());
        const corp_command_result r = player_command(cmd);
        const bool applied = (r == corp_command_result::applied);
        switch (cmd.verb)
        {
            case corp_verb::set_trade:
                m_ui.trade_message = applied ? "Trade set."
                    : (r == corp_command_result::rejected_state)
                        ? "You hold as many trades as a corporation may."
                    : (r == corp_command_result::rejected_placement)
                        ? (trade_crosses_bodies(m_world, cmd.subject, cmd.counterparty)
                               ? "Refused: goods cross between bodies by rocket, from a Launchpad."
                               : "Refused: no route reaches that market from here, or a warring front closes it.")
                        : "Refused: it must leave a market where you hold a Marketplace or Port, "
                          "go to a different market, carry a good trade carries, and have points above 0.";
                break;
            case corp_verb::clear_trade:
                m_ui.trade_message = applied ? "Trade removed." : "That trade is already gone.";
                break;
            case corp_verb::set_trade_reserve:
                m_ui.trade_message = applied ? "Reserve set." : "That reserve is out of range.";
                break;
            default:
                break;
        }
    }
    m_ui.pending_order_commands.clear(); // consume the requests

    // Research-queue presses (BL-1276) — the research panel queues them; they
    // apply through the same seam an agent's queue_research takes. The panel
    // already previewed the press and wrote its reason; a rejection HERE is a
    // race (the world moved between the draw and the apply), so say so.
    for (corp_command& cmd : m_ui.pending_research_commands)
    {
        cmd.tick = static_cast<int>(m_sim_loop.day_tick());
        if (player_command(cmd) != corp_command_result::applied)
            m_ui.research_message = "The research queue refused that press.";
    }
    m_ui.pending_research_commands.clear(); // consume the requests

    // Space presses (ledgers/space.md): every launch, station, template and
    // satellite order through the near-space seam an agent's command takes —
    // validated whole and applied at once (signal delay is retired, NR-1284). A
    // spectator issues nothing. The answer is the ledger's message line.
    // BL-1812 (refuel fleet message): a Refuel press on several ships, or one that
    // skipped full tanks, answers with ONE line for the fleet, not the last ship's.
    std::vector<std::pair<space_command, space_command_outcome>> refuels;
    for (const space_command& cmd : m_ui.space.pending)
    {
        if (m_ui.spectating || cmd.nation == null_entity)
            break;
        if (m_net)
        {
            net::net_press p; // BL-1879: applied as this seat's nation on every instance
            p.what  = net::net_press::op::space;
            p.space = cmd;
            m_net->submit_press(p);
            m_ui.space.message = "Ordered.";
            continue;
        }
        const space_command_outcome o = apply_space_command(m_world, m_registry, cmd);
        m_ui.space.message = ui::space_outcome_text(cmd, o);
        if (static_cast<space_verb>(cmd.verb) == space_verb::refuel_unit)
            refuels.emplace_back(cmd, o);
    }
    if (refuels.size() > 1 || m_ui.space.refuel_full > 0)
        m_ui.space.message = ui::space_refuel_fleet_text(refuels, m_ui.space.refuel_full);
    m_ui.space.pending.clear(); // consume the requests
    m_ui.space.refuel_full = 0;

    // Diplomacy presses (ledgers/diplomacy.md) — declare_war, answer_war, the peace
    // verbs, offer/accept friendship and return_to_neutral, each through the same
    // seam an agent's command takes. The ledger pre-checks what it can (goals, the
    // price's validity, a truce, the last province); a refusal here is a race or a
    // state the ledger could not see, and the line says which verb it was.
    for (corp_command& cmd : m_ui.diplomacy.pending)
    {
        cmd.tick = static_cast<int>(m_sim_loop.day_tick());
        const corp_command_result r = player_command(cmd);
        const bool ok = r == corp_command_result::applied;
        const char* who = actor_name(m_world, cmd.counterparty);
        const std::string them = (who != nullptr && who[0] != '\0') ? who : "them";
        switch (cmd.verb)
        {
            case corp_verb::declare_war:
                m_ui.diplomacy.message = ok ? "War declared on " + them + "."
                    : r == corp_command_result::rejected_state ? "Couldn't declare war: a truce stands, or a war is already open."
                                                               : "Couldn't declare war.";
                break;
            case corp_verb::answer_war:
                m_ui.diplomacy.message = ok ? "You answered " + them + "." : "Couldn't answer that war.";
                break;
            case corp_verb::offer_peace:
                m_ui.diplomacy.message = ok ? "Peace offered to " + them + "." : "Those peace terms were refused.";
                break;
            case corp_verb::impose_peace:
                m_ui.diplomacy.message = ok ? "Peace imposed on " + them + "." : "Couldn't impose peace.";
                break;
            case corp_verb::accept_peace:
                m_ui.diplomacy.message = ok ? "Peace with " + them + "." : "That offer no longer holds.";
                break;
            case corp_verb::refuse_peace:
                m_ui.diplomacy.message = ok ? "You refused " + them + "'s offer." : "That offer is already gone.";
                break;
            // BL-1706 (RELATIONS.md § Joining a war): asking, answering a request, capitulating.
            case corp_verb::request_join_war:
                m_ui.diplomacy.message = ok ? "You asked " + them + " to take you into the war."
                                            : "Couldn't ask to join that war.";
                break;
            case corp_verb::accept_join:
                m_ui.diplomacy.message = ok ? them + " joined your side." : "That request no longer holds.";
                break;
            case corp_verb::refuse_join:
                m_ui.diplomacy.message = ok ? "You turned " + them + " away." : "That request is already gone.";
                break;
            case corp_verb::capitulate:
                m_ui.diplomacy.message = ok ? "You capitulated." : "Couldn't capitulate.";
                break;
            case corp_verb::offer_friendship:
                m_ui.diplomacy.message = ok ? "Friendship offered to " + them + "." : "Couldn't offer friendship.";
                break;
            case corp_verb::accept_friendship:
                m_ui.diplomacy.message = ok ? "Friends with " + them + "." : "That offer is already gone.";
                break;
            case corp_verb::return_to_neutral:
                m_ui.diplomacy.message = ok ? "Withdrawn." : "Nothing to withdraw.";
                break;
            case corp_verb::set_embargo: // order 1 enacts, 0 repeals (embargo.hpp)
                m_ui.diplomacy.message = ok
                    ? (cmd.order == 1 ? "Embargo on " + them + " in force." : "Embargo on " + them + " lifted.")
                    : r == corp_command_result::rejected_state
                        ? (cmd.order == 1 ? "Refused: an embargo on " + them + " already stands."
                                          : "Refused: no embargo on " + them + " stands.")
                        : "Refused: " + them + " is not a nation you can embargo.";
                break;
            default:
                break;
        }
    }
    m_ui.diplomacy.pending.clear(); // consume the requests

    // F1 key-binding cheat-sheet — generated from s_bindings so it never drifts.
    if (m_show_help)
    {
        ImGui::SetNextWindowPos(
            ImVec2{disp.x * 0.5f, disp.y * 0.5f}, ImGuiCond_Appearing, ImVec2{0.5f, 0.5f});
        ImGui::SetNextWindowSize(ui::px(340.0f, 0.0f), ImGuiCond_Appearing);
        if (ImGui::Begin("Key Bindings", &m_show_help,
                         ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse))
        {
            if (ImGui::BeginTable("##keys", 2,
                    ImGuiTableFlags_Borders | ImGuiTableFlags_SizingStretchProp))
            {
                ImGui::TableSetupColumn("Action");
                ImGui::TableSetupColumn("Key");
                ImGui::TableHeadersRow();
                for (const auto& b : s_bindings)
                {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextUnformatted(b.label);
                    ImGui::TableSetColumnIndex(1);
                    ImGui::TextDisabled("%s", b.key_name);
                }
                // F11/F12 stay outside the table (F12 needs the renderer; F11 is a
                // dev instrument, not part of the shared canvas command vocabulary),
                // so they are listed by hand to keep the cheat-sheet complete.
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0); ImGui::TextUnformatted("Frame budget HUD");
                ImGui::TableSetColumnIndex(1); ImGui::TextDisabled("F11");
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0); ImGui::TextUnformatted("Screenshot");
                ImGui::TableSetColumnIndex(1); ImGui::TextDisabled("F12");
                ImGui::EndTable();
            }
        }
        ImGui::End();
    }

    // The escape menu (BL-1519): over everything the canvas region holds, and under
    // the Options window it opens.
    {
        std::string last_saved = "Not saved this session";
        if (m_last_save_day >= 0)
        {
            const ui::fmt::calendar_date d =
                ui::fmt::date_from_day(static_cast<uint64_t>(m_last_save_day));
            last_saved = "Last saved " + std::to_string(d.year) + " " + ui::fmt::month_abbrev(d.month)
                       + " " + ui::fmt::ordinal_day(d.day);
        }
        const ui::escape_menu_press press =
            ui::draw_escape_menu(m_ui, m_show_options, last_saved.c_str());
        if (!press.save_name.empty())
        {
            // The form closes on a write that landed; one that failed stays up and says so.
            const bool wrote = save_game_to(save_name_path(press.save_name));
            m_ui.save_failed = !wrote;
            if (wrote)
                m_ui.save_form_open = false;
        }
        if (press.options)
            m_show_options = !m_show_options;
        if (press.exit_to_menu)
            m_exit_to_menu_requested = true;
        if (press.exit_game)
            m_quit_requested = true;
    }

    // F10 / Esc menu / main menu Options window (BL-076; SOUND.md § 8).
    draw_options_window(disp);

    // F9 research canvas, also reachable from nav rail slot 4: the Digitisation
    // tree's ring (BL-1276) — inspect, and plan the seat's nation's queue.
    ui::draw_tech_tree_panel(m_world, m_registry, m_last_econ_report, m_ui);

    // F11 frame-budget HUD (BL-249) — the v0.1.0 audit instrument. Drawn last so it
    // measures a full frame's worth of panels, and anchored (first use only; it is
    // movable after) into the canvas area's top-left corner, clear of the shell
    // column and the header strip rather than at a fixed pixel offset.
    ui::draw_frame_budget_hud(
        s_frame_stats,
        {ui::shell_column_width(disp.x) + margin, ui::header_panel_height + margin},
        m_ui.show_frame_hud);

    // BL-1780: the chrome frame specimens, verify-only (verify.chrome_frame_specimen).
    if (m_chrome_specimen)
        draw_chrome_specimen();

    draw_lobby(); // BL-1879: the lobby stands over the paused game until Start

    s_frame_stats.mark_build_end();
    ImGui::Render();
    ui::frame_imgui_tooltips(); // STYLE.md § 2.6: every tooltip in the card form
    SDL_SetRenderDrawColor(m_renderer, 15, 15, 20, 255);
    SDL_RenderClear(m_renderer);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), m_renderer);
    s_frame_stats.mark_submit_end(*ImGui::GetDrawData());

    // Capture before present so the screenshot is the exact composited frame.
    if (m_capture_requested)
    {
        save_screenshot();
        m_capture_requested = false;
    }

    s_frame_stats.mark_present_begin();
    SDL_RenderPresent(m_renderer);
    s_frame_stats.mark_present_end();
}

namespace {
constexpr const char* k_settings_path = "options.cfg";
} // namespace

void app::load_settings()
{
    std::ifstream in(k_settings_path);
    if (!in)
        return; // no file yet — keep defaults

    // BL-1495: the UI scale is not a setting - it fits the window - so an older
    // file's ui_scale_px / ui_scale_step keys are read past and dropped on save.
    std::string line;
    while (std::getline(in, line))
    {
        const auto eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        const std::string key = line.substr(0, eq);
        const std::string val = line.substr(eq + 1);
        try
        {
            if      (key == "window_w")   m_settings.window_w   = std::stoi(val);
            else if (key == "window_h")   m_settings.window_h   = std::stoi(val);
            else if (key == "fullscreen") m_settings.fullscreen = (std::stoi(val) != 0);
            else if (key == "vsync")      m_settings.vsync      = (std::stoi(val) != 0);
            else if (key == "land_lift")  m_settings.land_lift  = std::stoi(val);
            else if (key == "vol_master") m_settings.vol_master = std::stof(val);
            else if (key == "vol_ui")     m_settings.vol_ui     = std::stof(val);
            else if (key == "vol_event")  m_settings.vol_event  = std::stof(val);
            else if (key == "vol_bed")    m_settings.vol_bed    = std::stof(val);
            else if (key == "mute")       m_settings.mute       = (std::stoi(val) != 0);
        }
        catch (const std::exception&) { /* skip malformed value */ }
    }

    // Clamp to the supported display floor (BL-215: the layout at its smallest font,
    // 960x540 at 12 px) so a corrupt or stale file can't open the shell below the
    // size it is authored against.
    m_settings.window_w = std::max(960, m_settings.window_w);
    m_settings.window_h = std::max(540, m_settings.window_h);
    m_settings.land_lift = std::clamp(m_settings.land_lift, 0, ui::ground::k_land_lift_levels - 1);
    for (float* v : {&m_settings.vol_master, &m_settings.vol_ui, &m_settings.vol_event, &m_settings.vol_bed})
        *v = std::isfinite(*v) ? std::clamp(*v, 0.0f, 1.0f) : 0.8f;
}

// The Options window (MENU.md § Application / system menu): a Display tab and an Audio tab.
// Self-contained; every change applies live and persists to options.cfg. Drawn by the in-game
// shell and by the main menu, so the volume can be set before a game exists.
void app::draw_options_window(const ImVec2& disp)
{
    if (!m_show_options)
        return;
    // Opened from a menu it stands beside the menu's presses rather than on them, so the
    // press that opened it can close it (the toggle rule).
    if (m_ui.show_system_menu || m_screen == app_screen::menu)
    {
        // The main menu's presses are a fixed 280 px (draw_main_menu); the escape menu's scale.
        const float beside = m_screen == app_screen::menu
                                 ? 140.0f + ImGui::GetStyle().WindowPadding.x + 12.0f
                                 : ui::px(156.0f);
        ImGui::SetNextWindowPos(ImVec2{disp.x * 0.5f - beside, disp.y * 0.5f},
                                ImGuiCond_Appearing, ImVec2{1.0f, 0.5f});
        // No size set: the right-edge pivot reads the window's real width. A set
        // width would seat it from that width on every reopening, over the presses.
    }
    else
    {
        ImGui::SetNextWindowPos(
            ImVec2{disp.x * 0.5f, disp.y * 0.5f}, ImGuiCond_Appearing, ImVec2{0.5f, 0.5f});
        ImGui::SetNextWindowSize(ui::px(320.0f, 0.0f), ImGuiCond_Appearing);
    }
    if (ImGui::Begin("Options", &m_show_options,
                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse))
    {
        if (ImGui::BeginTabBar("##options_tabs"))
        {
            if (ImGui::BeginTabItem("Display"))
            {
                ImGui::SeparatorText("Display");

                struct preset { int w, h; const char* label; };
                static const preset presets[] = {
                    {1280, 720,  "1280 x 720"},
                    {1600, 900,  "1600 x 900"},
                    {1720, 1080, "1720 x 1080"},
                    {1920, 1080, "1920 x 1080"},
                    {2560, 1440, "2560 x 1440"},
                };
                // Selection = the matching preset, or "Custom" for a free-dragged size.
                int cur = -1;
                for (int i = 0; i < IM_ARRAYSIZE(presets); ++i)
                    if (presets[i].w == m_settings.window_w && presets[i].h == m_settings.window_h)
                        cur = i;
                const char* preview = (cur >= 0) ? presets[cur].label : "Custom";

                ImGui::BeginDisabled(m_settings.fullscreen);
                if (ImGui::BeginCombo("Resolution", preview))
                {
                    for (int i = 0; i < IM_ARRAYSIZE(presets); ++i)
                    {
                        if (ImGui::Selectable(presets[i].label, i == cur))
                        {
                            m_settings.window_w = presets[i].w;
                            m_settings.window_h = presets[i].h;
                            // SDL refuses a size on a maximised window (Ben, 2026-11-09:
                            // the pick changed nothing on screen), so the pick restores it
                            // first. Here and not in apply_display_settings: VSync and
                            // Fullscreen must not un-maximise.
                            if (SDL_GetWindowFlags(m_window) & SDL_WINDOW_MAXIMIZED)
                                SDL_RestoreWindow(m_window);
                            apply_display_settings();
                            SDL_SyncWindow(m_window);
                            save_settings();
                        }
                    }
                    ImGui::EndCombo();
                }
                ImGui::EndDisabled();

                if (ImGui::Checkbox("Fullscreen", &m_settings.fullscreen))
                {
                    apply_display_settings();
                    save_settings();
                }
                if (ImGui::Checkbox("VSync", &m_settings.vsync))
                {
                    apply_display_settings();
                    save_settings();
                }

                // BL-1537 (RENDERING.md § Art direction and palette): the land lift's
                // trial levels. A change re-bakes the land; the sea keeps its colour.
                ImGui::SeparatorText("Map");
                static const char* land_lift_labels[] = {"Off", "+15%", "+30%", "+45%"};
                static_assert(IM_ARRAYSIZE(land_lift_labels) == ui::ground::k_land_lift_levels);
                if (ImGui::BeginCombo("Brightness", land_lift_labels[m_settings.land_lift]))
                {
                    for (int i = 0; i < IM_ARRAYSIZE(land_lift_labels); ++i)
                    {
                        if (ImGui::Selectable(land_lift_labels[i], i == m_settings.land_lift))
                        {
                            m_settings.land_lift = i;
                            m_ground.set_land_lift(i);
                            save_settings();
                        }
                    }
                    ImGui::EndCombo();
                }

                // Live window size (also reflects a free drag-resize of the frame).
                int win_w = 0, win_h = 0;
                SDL_GetWindowSize(m_window, &win_w, &win_h);
                ImGui::TextDisabled("Window: %d x %d", win_w, win_h);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Audio"))
            {
                // SOUND.md § 8: a volume per group and a mute. A slider saves on release,
                // not on every drag step; the level applies live while dragging.
                bool changed = ImGui::Checkbox("Mute", &m_settings.mute);
                bool done    = changed;
                const auto vol = [&](const char* label, float& v) {
                    float pct = v * 100.0f;
                    if (ImGui::SliderFloat(label, &pct, 0.0f, 100.0f, "%.0f%%"))
                    {
                        v = pct / 100.0f;
                        changed = true;
                    }
                    done |= ImGui::IsItemDeactivatedAfterEdit();
                };
                ImGui::BeginDisabled(m_settings.mute);
                vol("Master", m_settings.vol_master);
                ImGui::SeparatorText("Groups");
                vol("Interface", m_settings.vol_ui);
                vol("Events", m_settings.vol_event);
                vol("Background", m_settings.vol_bed);
                ImGui::EndDisabled();
                if (changed) push_audio_volumes();
                if (done) save_settings();
                if (!m_audio.has_device())
                    ImGui::TextDisabled("No audio device: the game is silent.");
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        ImGui::Separator();
        if (ImGui::Button("Close"))
            m_show_options = false;
    }
    ImGui::End();
}

void app::push_audio_volumes()
{
    m_audio.set_volumes({m_settings.vol_master, m_settings.vol_ui, m_settings.vol_event,
                         m_settings.vol_bed, m_settings.mute});
}

void app::save_settings() const
{
    std::ofstream out(k_settings_path, std::ios::trunc);
    if (!out)
    {
        SDL_Log("Options save failed: could not open %s", k_settings_path);
        return;
    }
    out << "window_w="   << m_settings.window_w        << '\n'
        << "window_h="   << m_settings.window_h        << '\n'
        << "fullscreen=" << (m_settings.fullscreen ? 1 : 0) << '\n'
        << "vsync="      << (m_settings.vsync ? 1 : 0)      << '\n'
        << "land_lift="  << m_settings.land_lift           << '\n'
        << "vol_master=" << m_settings.vol_master          << '\n'
        << "vol_ui="     << m_settings.vol_ui              << '\n'
        << "vol_event="  << m_settings.vol_event           << '\n'
        << "vol_bed="    << m_settings.vol_bed             << '\n'
        << "mute="       << (m_settings.mute ? 1 : 0)      << '\n';
}

void app::apply_display_settings()
{
    if (!m_window)
        return;

    // Windowed size only applies out of fullscreen; set it first so leaving
    // fullscreen later restores the intended dimensions.
    SDL_SetWindowSize(m_window, m_settings.window_w, m_settings.window_h);
    SDL_SetWindowFullscreen(m_window, m_settings.fullscreen);
    if (m_renderer)
        SDL_SetRenderVSync(m_renderer, m_settings.vsync ? 1 : 0);
}
