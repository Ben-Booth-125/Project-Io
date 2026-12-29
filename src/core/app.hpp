#pragma once

#include <SDL3/SDL.h>
#include "save_names.hpp"    // the Load list's rows
#include "agent_seam.hpp"
#include "audio/cue_watch.hpp" // SOUND.md: the cue watcher
#include "audio/mixer.hpp"     // SOUND.md: the mixer
#include "ground_layer.hpp" // BL-732: baked-ground chunk cache
#include "play_log.hpp"     // the seated session's write-only play log
#include "net_play.hpp"     // BL-1879: a networked game inside the app
#include "sim_loop.hpp"
#include "scripting/lua_state.hpp"
#include "ui/ui_state.hpp"
#include "world/body_names.hpp"
#include "world/campaign_settle.hpp"        // BL-1085: k_campaign_settle_ticks, the one tick
#include "world/economy_system.hpp"
#include "world/finish_campaign_world.hpp"  // BL-1085: what round 6 / the cold worker leave for Begin
#include "world/hard_coded_world.hpp"
#include "world/recipe_registry.hpp"
#include "world/spawn_seat.hpp"      // BL-630: the spawn shortlist and the seat
#include "world/corp_command.hpp"    // BL-1076: the pick is corp_verb::take_seat
#include "world/works_roster.hpp"
#include "world/world.hpp"

#include "ui/canvas_command.hpp"
#include "ui/history_lapse.hpp"    // BL-829/BL-860: the lapse rounds' time-lapse record
#include "ui/plot_history.hpp"
#include "ui/seat_preview.hpp"     // BL-1901: the drawn nation's preview
#include "ui/strategy_readout.hpp"
#include "world/market_clearing.hpp"
#include "world/planetology.hpp"
#include "world/standing.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <utility>

/// BL-1084: one wizard round's closed world -- a `generation_cursor` stopped at
/// the round's stage, with the report it has written so far (STARTUP.md § The
/// world cache). Defined in ui/startup_screens.cpp, the one TU that builds and
/// copies them, so this header does not carry world/generation_cursor.hpp
/// (history_sim.hpp) to every includer; everywhere else holds it by pointer.
struct wizard_slot;

/// Top-level application object. Owns the SDL window and renderer, orchestrates
/// the simulation and economy loops, and holds the Lua state for the lifetime
/// of the process.
class app
{
public:
    app();
    ~app();

    /// Enter the main loop. Returns when the user closes the window.
    ///
    /// @return 0 on clean exit.
    /// @param windowed_autostart Press "Begin" programmatically on the first frame
    /// (--autostart-windowed): the real window, the real ImGui frame loop, the real
    /// loading-screen -> in_game transition, then exit after a few in-game frames.
    /// Exists to reproduce interactive-only startup crashes under a terminal where
    /// main()'s catch block can actually report them.
    /// How run()'s windowed path boots.
    ///
    /// `smoke` is the --autostart-windowed SMOKE TEST: it walks the wizard, renders
    /// a fixed 120 in-game frames and exits 0. It is not a way to open the game —
    /// pointing a human at it looks exactly like a crash a couple of seconds in,
    /// which is precisely what happened on 2026-08-16.
    /// `play` walks the same wizard and then just keeps running, for when someone
    /// needs to LOOK at the running game without clicking through the wizard first.
    /// `bench_ground` is BL-1247's ground benchmark (`--bench-ground`): the
    /// play walk with a reader's dwell on every round, then a scripted drive
    /// of the Planetary canvas that reports the five target-hardware budgets
    /// (TECH_FOUNDATIONS.md § Target hardware) and exits. See ground_bench.cpp.
    enum class autostart_mode : std::uint8_t { none = 0, smoke, play, bench_ground };

    int run(autostart_mode autostart = autostart_mode::none);

    /// BL-1247: `--bench-ground [--dwell <ms>] [--bench-background <s>]`.
    /// @p dwell_ms is how long the walk reads each lapse round and the close
    /// before Begin (0 = clicks straight through, the tracked-only case);
    /// @p background_s lets the background bodies bake that long after the
    /// measures, for the memory reading (0 = not at all). Call before run().
    /// @p seed is the world's (default 0, the reference world — a rolled seed
    /// would make two runs two different paints).
    void set_bench_ground(long long dwell_ms, double background_s, std::uint32_t seed = 0)
    {
        m_bench.on           = true;
        m_bench.dwell_ms     = dwell_ms;
        m_bench.background_s = background_s;
        m_bench.seed         = seed;
    }

    /// BL-412: ask run() to host the live agent control seam on
    /// 127.0.0.1:@p port (0 = don't host, the default). The listener opens
    /// once a campaign is actually running (in_game); the session actor is
    /// pinned to the player corp — the seat the agent occupies. Call before
    /// run().
    void host_agent(uint16_t port) { m_agent_port = port; }

    /// BL-1076: `--seat <nation-id>` — the seat, picked by whoever launched the
    /// process rather than on the selection canvas (an agent's route to the
    /// pre-play act; the in-play agent hosts refuse `take_seat`). Applies to
    /// every new-campaign path, autostart included. @p nation (BL-1281: a
    /// MAJOR nation, whose champion is seated) is range-checked
    /// by the caller; the tail validates it against the majors and a rejected
    /// pick seats nobody (headless paths fail, the interactive path falls back
    /// to the canvas). Call before run() / run_autostart*().
    void set_seat_pick(long long nation) { m_seat_pick_arg = nation; }

    /// BL-1901: `--draw-seed N` -- pin the seat draw's seed, so a launch reproduces
    /// the seat a session drew (STARTUP.md § The seat: the seat is reproducible from
    /// (world seed, draw seed)). Turns the early draw on for every path, autostart
    /// included. Call before run() / run_autostart*().
    void set_draw_seed(std::uint32_t seed) { m_draw_seed_pinned = true; m_draw_seed_arg = seed; }

    /// BL-705: override `world_params::epoch_year` for every world this process
    /// generates (`--epoch <year>`). Absent = the struct's own default.
    ///
    /// WHAT IT MOVES (BL-1047, the epoch flip; BL-1101, band from history): the
    /// calendar and nothing else. The default is 1960, and another year opens the
    /// SAME generated world on the SAME band, dated differently — the band is
    /// derived at the 1960 fold from the history's industry state, never from
    /// the year. Generation reads no epoch, so no history, span or settlement
    /// year moves with it. Epoch 0 is retired (Ben, 2026-09-25, NR-920; BL-1114):
    /// main.cpp refuses it, and there is no band override or ancient-roster
    /// sandbox (`docs/generation/INDUSTRIALISATION.md` § The epoch and the band).
    ///
    /// Applies to a NEW world only; a save carries its own epoch and the load
    /// path is not overridden. Call before run() / run_autostart().
    ///
    /// @param year Calendar year play opens on.
    void set_epoch_year(std::int64_t year)
    {
        m_epoch_year_override = year;
        m_epoch_year_set      = true;
        m_pending_world_params.epoch_year = year; // the plain interactive path never re-seeds
    }

    /// Open into this save on the next `run()` instead of the main menu.
    /// Set by `--load <path>`; consumed once. Empty = the normal menu entry.
    /// @param path Save file to open.
    void open_save(std::string path) { m_pending_load = std::move(path); }

    /// Enter the session in SPECTATOR MODE — no human seat
    /// (AI_OPPONENT.md § 10i). Set by `--spectate`; call before run().
    ///
    /// ENTRY AT START, and only at start. § 10i's model is that a spectated
    /// session has no human owner, so the standing prohibition's PRECONDITION
    /// is absent rather than waived — which is a property of the whole
    /// session, not a view a watcher steps into and out of. A mid-run flip
    /// would change halfway through which corps the scorer may legally act
    /// on, so no in-game control clears this and the only way in is at
    /// launch. Off by default, so an ordinary played session is untouched.
    ///
    /// The flag lands on `m_ui.spectating` immediately: `m_ui` is a plain
    /// member, live from construction, and nothing outside the verify API
    /// reassigns it — so setting it here carries through the menu, the
    /// wizard, the warm start and every campaign the session opens.
    void spectate_session() { m_ui.spectating = true; }

    /// Run a non-interactive visual-verification session: set up a deterministic
    /// world (seeded, sim paused), expose the `verify` Lua API (which drives view
    /// and overlay state directly and captures named PNG frames), execute the
    /// script, then exit. The driver of the project's `visual` requirement class.
    /// See docs/development/DEVELOPMENT_PRACTICES.md § Visual verification.
    ///
    /// @param script_path Path to the .lua verification script.
    /// @param bless       When true, each capture is written into the golden
    ///                    directory (regenerating references) instead of being
    ///                    compared against an existing golden.
    /// @return 0 on a clean run with no golden-diff failures; non-zero if the
    ///         script failed to load/execute or any capture failed its golden diff.
    int run_verify(const std::string& script_path, bool bless = false);

    /// Batch form of run_verify (BL-423): every *.lua under @p dir (sorted,
    /// lib.lua excluded), against ONE world generation — the ~38 s
    /// make_hard_coded_world cost is paid once, and a pristine world/ui_state
    /// snapshot is restored before each script so every script sees exactly the
    /// state a solo run gives it. A script that throws is counted as a failure
    /// and the batch continues. Same return contract as run_verify.
    int run_verify_all(const std::string& dir, bool bless = false);

    /// Headless: generate a world and run start_new_game's WHOLE tail, then
    /// exit. Covers what run_verify never reaches — it calls setup_world +
    /// load_economy and stops, so generate_background_firms and the pre-game
    /// warm start had no automated coverage at all. Returns 0 on success.
    int run_autostart();

    /// Headless (BL-1073, `--autostart-adopt`): walk the wizard's world forward
    /// round by round as a player would (BL-1084: the Life gate, then each
    /// round on a copy of the round before's closing world, each waiting for
    /// the last to land), check an invalidation drops the cached world, then
    /// press Begin on it and run the tail to play. Prints the opening state
    /// hash, which `tools/verify/begin_adopts_check.js` compares against a cold
    /// `--autostart` of the same params. Returns 0 on success.
    int run_autostart_adopt();

    /// BL-1073: every field of `world_params`, compared. The guard behind the
    /// wizard's world cache (Begin's adopt) and, since BL-1084, behind each
    /// held slot a round starts from. A new field on `world_params` must join
    /// this list, or a world built under a different value could be adopted.
    static bool same_world_params(const world_params& a, const world_params& b);

private:
    /// The shared core of run_verify / run_verify_all: one setup + API
    /// registration, then each script against a pristine-state restore.
    int run_verify_scripts(const std::vector<std::string>& scripts, bool bless);

    /// Reset every app-owned per-tick accumulator that lives OUTSIDE world and
    /// ui_state (balance/income/market/resource histories, the last econ
    /// report, orbit/survey clocks). The batch restore (BL-423) reassigns
    /// world + ui, and these are the third bucket it would otherwise miss —
    /// found the honest way: a header sparkline showed six points where a solo
    /// run shows four. Any new per-tick app member belongs in here.
    void reset_verify_transients();

    // --- Save / load (BL-536) -----------------------------------------------

    /// Path of the quick-save slot -- one fixed file beside the executable.
    /// Deliberately the simplest thing that works: named slots, an overwrite
    /// prompt and a load menu are a UI item, not this one.
    /// @return The quick-save file path.
    std::string quick_save_path() const;

    /// Write the live world plus its app-layer envelope to @p path.
    ///
    /// Gathers the four envelope parts off `app` (clock, params, generation
    /// report, histories + the ui_state slice) and hands them to
    /// `write_save_game`. Posts the outcome to the comms log either way -- a
    /// save that silently does nothing is worse than one that says it failed.
    ///
    /// @param path Destination file.
    /// @return     True on success.
    bool save_game_to(const std::string& path);

    /// Replace the live campaign with the save at @p path.
    ///
    /// Leaves the running campaign untouched if the read fails -- `read_save_game`
    /// builds into scratch, so a corrupt file costs the player nothing. On
    /// success it also drops the app-side transients that belong to the world
    /// being replaced (the econ report, the standings, the BL-198 deposit
    /// series), which would otherwise describe a campaign that is no longer
    /// loaded.
    ///
    /// @param path Source file.
    /// @param why  Optional: on a refusal with a reason a player can act on (today, a
    ///             save from before one building per product - `save_game_refusal_reason`),
    ///             that reason in words; left empty for any other failure.
    /// @return     True on success.
    bool load_game_from(const std::string& path, std::string* why = nullptr);

    void process_events(bool& running);

    /// Map a key-down event onto the unified action table and dispatch it, or
    /// trigger a capture (F12). Navigation keys are ignored while ImGui owns the
    /// keyboard. The binding table lives in app.cpp alongside the F1 help overlay
    /// that is generated from it (so table and overlay are always in sync).
    ///
    /// @param key The SDL key-down event.
    void handle_key_down(const SDL_KeyboardEvent& key);

    /// Central dispatch for every app action — canvas navigation, time controls,
    /// and UI toggles. Canvas-only commands route to apply_canvas_command; the
    /// time-control and help-toggle commands are handled here (they need sim_loop /
    /// app members that apply_canvas_command does not see).
    ///
    /// @param cmd Action to dispatch.
    void dispatch_action(ui::canvas_command cmd);

    void render();

    // --- Synthetic pointer input (BL-521) -----------------------------------
    // The verify harness drove UI state DIRECTLY and could not press anything, so
    // every interactive surface arrived with its live half owed by construction.
    // These three drive the REAL input path instead: ImGui's own event queue, the
    // real hit-tests, the real click handlers. Deterministic by construction — the
    // sequence is measured in FRAMES, never in wall-clock time (see
    // inject_pointer's note on MouseDoubleClickTime).

    /// Feed the pending synthetic pointer state into ImGui's event queue for the
    /// frame about to be built. Called from render() between the backend's
    /// NewFrame and ImGui::NewFrame, so the injected events are the LAST in the
    /// queue and therefore win over anything the SDL backend fed from the OS
    /// cursor. A no-op until a script injects (so interactive play, and every
    /// pre-BL-521 verify script, is byte-identical).
    void pump_injected_input();

    /// Move the synthetic cursor to a screen position and render `frames` frames
    /// there. Writes BOTH pointer sources — ui_state.mouse (what the canvases
    /// hit-test with, BL-061) and ImGui's MousePos (what the shell routes input
    /// with) — because a disagreement between them hit-tests one place and routes
    /// to another.
    ///
    /// @param x,y    Screen position in pixels.
    /// @param frames Frames to render at that position (>= 1); dwell-gated UI is
    ///               reached by frame count, the harness's fixed clock.
    void inject_move(float x, float y, int frames);

    /// Press and release a mouse button at a screen position, `clicks` times.
    /// Renders its own frames and returns once the gesture is complete, so a
    /// following capture() shows the result.
    ///
    /// @param x,y    Screen position in pixels.
    /// @param button ImGuiMouseButton_Left / _Right / _Middle.
    /// @param clicks 1 = single click, 2 = double click.
    void inject_pointer(float x, float y, int button, int clicks);

    /// Resolve the screen point that IS Planetary tile (col, row), by asking the
    /// canvas: it centres the tile on the next draw and publishes where that put
    /// it. Renders one frame, and therefore PANS the view — the canvas transform
    /// lives in exactly one place and the harness does not get a second copy.
    ///
    /// @return The tile's screen centre, or {-1,-1} when the Planetary canvas is
    ///         not the primary rung / the request did not resolve.
    ImVec2 resolve_tile_screen(int col, int row);

    /// Draw the main menu — the deliberate entry point shown at launch (no world
    /// loaded yet). Wires the "New Game" button to open_new_world_wizard() and "Quit"
    /// to m_quit_requested. Carries no world input: the seed and the abundance
    /// moved to the wizard's setup round (BL-1279), the Planetology knobs to
    /// the wizard's planetology rounds, where each is decided against a chart.
    /// Called from render() when m_screen == menu; folded into render()'s single
    /// capture path so the menu is golden-verifiable.
    void draw_main_menu();

    /// Discard every PASS round strictly after @p round, because something at or
    /// above it moved. ROUNDS ARE CAUSAL (STARTUP.md § Rounds 4, 5 and 6):
    /// rerolling round 4 invalidates rounds 5 and 6, exactly as rerolling a
    /// planetology round re-draws the ones below it. Called from the wizard's
    /// reroll and from every planetology recompute — a planetology change moves the
    /// ground both lapse passes run on, so all three pass rounds go with it.
    ///
    /// BL-1084: A ROUND'S WORLD GOES WITH ITS RECORD. Each dropped round's
    /// closing slot (the cursor the round after it would start from) is
    /// released with the record, and round 6's cached world as before. The
    /// Life gate's slot is not a pass round's: it goes with the planetology
    /// (`refresh_wizard_preview`), which calls this for everything below it.
    void invalidate_wizard_rounds_below(int round)
    {
        for (int i = 0; i < wizard_pass_round_count; ++i)
            if (wizard_first_pass_round + i > round)
                m_wiz_pass_current[i] = false;

        // A LAPSE ROUND'S RECORD GOES WITH ITS FLAG (BL-829, generalised to both
        // lapse rounds by BL-860). A history is a history OF a world, so a
        // planetology move makes the one on screen a plausible account of ground
        // that no longer exists — the silent failure this function was wired ahead
        // of the passes to prevent. A run already in flight cannot be recalled, so
        // it is marked instead and discarded when it lands; the round is then empty
        // and the player's next arrival on it starts a fresh one, because starting
        // the project's most expensive pass unbidden is not a repair.
        for (int i = 0; i < wizard_lapse_round_count; ++i)
        {
            if (wizard_first_pass_round + i <= round) continue;
            if (m_wiz_history_future[i].valid())
            {
                m_wiz_history_stale[i] = true;
                // BL-1084: and it stops at its next stage boundary -- a
                // superseded round 6 skips its tail and finish.
                if (m_wiz_run_cancel[i]) m_wiz_run_cancel[i]->store(true, std::memory_order_relaxed);
                // BL-914: a live round already has a partial record drawn from
                // its tap — that ground is gone the instant the planetology
                // moved, exactly as much as a landed one would be, so it stops
                // being SHOWN here even though the worker cannot be recalled
                // and keeps publishing into a tap nothing reads any more.
                m_wiz_history[i] = ui::history_lapse{};
            }
            else m_wiz_history[i] = ui::history_lapse{};
            m_wiz_record_landed[i]   = false;
            m_wiz_history_playing[i] = false;
            m_wiz_history_paused[i]  = false;
            // BL-1084: this round's closing world, which the round after it
            // starts from, is a world of the ground that just moved.
            if (i + 1 < wizard_lapse_round_count)
                m_wiz_slot[i + 1].reset();
            // BL-1073: the last round's record is a world, and it goes with
            // the record -- a held world that no longer matches the controls
            // is worse than a slow one (STARTUP.md § The seat).
            if (i == wizard_lapse_round_count - 1)
                drop_wizard_world("a round above the world moved");
        }
    }

    /// BL-1084: whether any pass round's worker is in flight, stale ones
    /// included. NO TWO PASS ROUNDS BUILD AT ONCE (STARTUP.md § The wait, then
    /// the lapse): a launch while this is true is deferred, and
    /// `poll_wizard_history` starts the round on screen once it is false.
    bool wizard_any_round_running() const
    {
        for (int i = 0; i < wizard_lapse_round_count; ++i)
            if (m_wiz_history_future[i].valid()) return true;
        return false;
    }

    /// BL-1084: NEXT WAITS FOR THE ROUND ON SCREEN (Ben, 2026-09-25; STARTUP.md
    /// § The wait, then the lapse). Why Next is disabled on wizard round
    /// @p round -- the hover it shows -- or null when it is enabled. The Life
    /// round waits on its gate world, a pass round on its own run; the System
    /// round and round 6 (whose press is Begin) never wait. Under `--verify`
    /// nothing waits: every round adopts the harness's world synchronously.
    const char* wizard_next_wait_reason(int round) const;

    /// BL-1084: release every held slot (the gate and each round's closing
    /// world) and round 6's world, logging @p why when any was held. Leaving
    /// the wizard for the menu: re-entering re-runs the chain and everything
    /// below it, so nothing held could be used.
    void drop_wizard_slots(const char* why);
    /// The slots alone (not round 6's world, not the records): Begin commits,
    /// so the pre-tail worlds the rounds were held for are released there --
    /// round 6's worker, if still running, holds its own copy (the cold
    /// review's finding: four worlds and their reports outlived Begin).
    void release_wizard_slots(const char* why);

    /// Which lapse record the wizard's CURRENT round owns, clamped into range.
    /// A round that is not a lapse round answers 0 rather than a sentinel: every
    /// caller is a verify hook parking or reading a record, and the wizard's own
    /// draw gates on `lapse_round` before it asks.
    int wizard_lapse_index() const
    {
        const int i = m_wiz_round - wizard_first_pass_round;
        if (i < 0)                            return 0;
        if (i >= wizard_lapse_round_count)    return wizard_lapse_round_count - 1;
        return i;
    }

    /// Draw the New World wizard (BL-167) — the surface between "New Game" and the
    /// first frame of play. The player walks SIX rounds: the three PLANETOLOGY rounds,
    /// each stacking the charts and explanations of its chain stages and then taking
    /// that round's preferences, then the two PASS rounds (the history, then the
    /// economic substrate). The charts come from a live resolve_preferences + preview_system
    /// run, so they show the world the roll actually produced.
    ///
    /// NOTHING is generated here. Every frame runs the chain over the prototype body
    /// set as a pure, throwaway preview; the world itself is built once, from the
    /// finished preferences, when the player presses "Begin" (start_new_game). Called
    /// from render() when m_screen == generating.
    void draw_generation_screen();

    /// Open the wizard at its first round. The menu's "New Game" button — it commits
    /// nothing and builds nothing, it just hands the player the first decision.
    void open_new_world_wizard();
    /// The menu's "Quick Start" press (BL-1279; STARTUP.md § Rounds, Ben
    /// 2026-10-13): opens the wizard on its SETUP round alone, so the one
    /// place the world-wide inputs are set stays the only place.
    void open_quick_start();
    /// The setup round's commit under Quick Start (STARTUP.md § Main menu, Ben
    /// 2026-10-08): Begin with no other wizard round behind it -- the cold
    /// build on the setup round's seed, resources and nation targets, the
    /// loading bar, then the seat canvas. No second build path.
    void quick_start();
    /// BL-1279: what every entry into the wizard does first -- roll the seed
    /// once (BL-890, never under --verify) and write the nation targets'
    /// defaults when they are unset (the wizard always sets both).
    void prime_wizard_setup();
    /// BL-1279: draw the setup round's controls (nation targets, seed,
    /// abundance). Returns true when any of them moved.
    bool draw_wizard_setup_controls();

    /// Resolve the pending preferences against the seed, then re-run the Planetology
    /// chain over the prototype body set into m_wiz_preview (and m_wiz_undrawn, the
    /// same world with the drawdown dial at zero — the Spend chart's "before"
    /// reference). Called by the wizard whenever a preference or a reroll moves;
    /// pure, and cheap enough to call freely.
    void refresh_wizard_preview();

    /// Actually start the campaign, from the params the wizard settled. The
    /// wizard's "Begin" button -- and, since BL-1085, ONLY the presentation
    /// half of it (STARTUP.md § Handoff): the world is built, searched and
    /// settled inside round 6's worker (or the cold worker), and Begin adopts
    /// it. `start_new_game_prelude` rebases the sim clock and sets up the
    /// presentation on the adopted world; poll_worldgen then seats the player
    /// and `finish_new_game` rebases the clock again and enters play.
    void start_new_game_prelude();
    /// BL-1321: hand the settle's per-quarter readings (its last report and
    /// standings, the price series) to the presentation state at Begin.
    void adopt_settle_readings(settle_readings&& r);
    void finish_new_game();
    /// The Begin press: wait on round 6's worker if it is still running, adopt
    /// its world if it landed, or build cold. Loads the Lua world-gen config
    /// first, on this thread — sol2 is not thread-safe.
    void begin_new_game();
    /// Poll the wait; once a finished world is in hand, run the tail and enter
    /// the campaign.
    void poll_worldgen();
    /// The loading screen: a progress bar over generation_progress.
    void draw_building_screen();
    void draw_painting_screen(); ///< BL-1246: "Loading textures", after the seat.
    /// The live nation carve + charter marks drawn inside it (BL-305).
    void draw_building_carve();

    /// Build the prototype world and frame the opening view. Shared by run() and
    /// run_verify() so both start from the same deterministic state. @p params is the
    /// world descriptor (seed + knobs); defaulted so run_verify() stays deterministic-cold.
    void setup_world(world_params params = {});

    /// A default-constructed `world_params` with the `--epoch` override applied
    /// (BL-705). Every "start from scratch" site goes through this rather than
    /// `world_params{}`, so the flag reaches the interactive wizard, both
    /// autostart paths and run_verify alike.
    world_params fresh_world_params() const;

    /// Load the economy Lua data layer (scripts/recipes.lua + scripts/economy.lua)
    /// into m_registry, then author processing recipes onto the generated assets
    /// (the recipe id is a registry index, so it is assigned here, not at
    /// generation). Shared by run() and run_verify().
    void load_economy();

    /// Load scripts/works.lua into `m_works` if it is not loaded already
    /// (BL-321). IDEMPOTENT AND CALLED EARLY, because the works table is now an
    /// INPUT TO WORLD GENERATION — the Era -1 sim builds from it — while
    /// `load_economy` deliberately runs AFTER `setup_world` (the recipe
    /// registry is not needed to generate a world, and the corp pass needs a
    /// generated world to read). Left inside load_economy, the table would have
    /// been empty for the run that needed it and full for nothing, and the only
    /// symptom would have been a pre-history with no works in it.
    void ensure_works_loaded();

    /// Run one economy tick: production → market clearing → budget, storing the
    /// per-building report the ledgers read. Driven by the econ-tick boundary
    /// in run() and by the verify API.
    void step_economy();

    /// Render exactly one frame and write it to screenshots/<name>.png. Used by
    /// the verify Lua API's capture() to grab a deterministic frame on demand.
    ///
    /// @param name Base file name (no extension) for the capture.
    void capture_frame(const std::string& name);

    /// Read the current backbuffer and write it to screenshots/ as a PNG.
    /// Triggered by F12 (timestamped name) or by capture_frame (named); called at
    /// the end of render(), after the frame is composited but before present.
    void save_screenshot();
    /// Read the canvas just drawn into the newest canvas pin's picture (LAYOUT.md § Canvas pins).
    /// Called by the draw list between the canvas and the chrome.
    void read_canvas_pin_picture();

    /// Compare a just-captured frame against its golden reference (or, in bless
    /// mode, overwrite the golden). Called from save_screenshot during a verify
    /// run; a no-op for interactive captures (m_golden_dir empty). Emits an
    /// advisory PASS/FAIL log + a diff image, and bumps both m_verify_failures and
    /// m_verify_golden_failures on fail (BL-1381 — the summary names which kind).
    ///
    /// @param name The capture's base name (matches the golden file stem).
    /// @param rgba The captured RGBA surface (read, not retained).
    void compare_to_golden(const std::string& name, SDL_Surface* rgba);

    /// Persisted display/options settings (options.cfg, key=value). Loaded at
    /// construction so the window opens at the player's last size/mode; re-written
    /// whenever a setting changes in the F10 Options window.
    struct display_settings
    {
        int  window_w   = 1720;
        int  window_h   = 1080;
        bool fullscreen = false;  ///< Borderless-desktop fullscreen.
        bool vsync      = true;
        int  land_lift = ui::ground::k_land_lift_default; ///< BL-1537 the Brightness setting (the land lift): 0 = off, 1-3.
        // SOUND.md § 8: the player's sound controls, 0..1.
        float vol_master = 0.8f;
        float vol_ui     = 0.8f;
        float vol_event  = 0.8f;
        float vol_bed    = 0.6f;
        bool  mute       = false;
    };

    /// Read options.cfg into m_settings; a missing/partial file leaves defaults.
    void load_settings();
    /// Write m_settings to options.cfg.
    void save_settings() const;
    /// Apply m_settings to the live SDL window + renderer (size, fullscreen, vsync).
    void apply_display_settings();
    /// Fit the UI to the window height (BL-1495; LAYOUT.md § UI scale): the font px, ImGui's
    /// style.ScaleAllSizes and ui::px at one factor. Never inside a frame (the atlas is
    /// locked there); a no-op when the px is unchanged.
    void apply_ui_scale();
    /// BL-1780: the verify-only chrome frame specimens - two framed windows and a card.
    void draw_chrome_specimen();
    float m_ui_font_px = 0.0f;           ///< BL-1495: the px last applied; 0 = none yet.
    float m_ui_scale_override_px = 0.0f; ///< BL-1495: verify-only fixed px; 0 = fit the window.
    bool  m_chrome_specimen = false;     ///< BL-1780: verify-only; draw the chrome frame specimens.

    /// How many rounds the New World wizard walks (BL-167, extended to five by
    /// BL-816 and to SIX by BL-860). Declared here rather than beside the wizard
    /// code because the verify API — registered long before it — clamps against the
    /// same count.
    ///
    /// The first `wizard_planetology_round_count` are the PLANETOLOGY rounds, which
    /// are the chart chain's own rounds (ui::chain_round_count) and take
    /// `world_preferences`. The remainder are the PASS rounds — round 3 the
    /// migration (Culture), round 4 the history to 1200 CE (Empires), round 5 the
    /// Exploration span to 1660 CE (BL-946), and round 6 the Industrialisation
    /// span to 1960 CE (BL-1068) — which run an expensive pass inside the round rather than
    /// previewing it per keystroke (STARTUP.md § Rounds 4, 5 and 6). The two counts
    /// are deliberately separate: the wizard grew, the chart chain did not.
    ///
    /// WHY MIGRATION AND HISTORY ARE TWO ROUNDS (Ben, 2026-09-09: *our rounds are
    /// not continuous*). One round covering both the peopling of the world and the
    /// empires that followed showed conquest with the migration already finished
    /// off-screen, and then — once the migration was moved inside it — migration
    /// with no conquest at all. Different subjects, different rules, different
    /// terminating conditions; see STARTUP.md § Rounds 4, 5 and 6.
    // SIX ROUNDS, TWO OF THEM PLANETOLOGY (BL-946, revising BL-863's five;
    // Ben, 2026-09-13). System, Life, Culture, Empires, Exploration,
    // Industrialisation. The third planetology round -- 'Inheritance', which
    // carried the drawdown lean -- retires into Industrialisation, which is what
    // draws a world down in the first place. It plays the 1660 -> 1960 span
    // (BL-1068).
    //
    // SEVEN ROUNDS SINCE BL-1279 (setup round; STARTUP.md § Rounds, Ben
    // 2026-10-10/11): the SETUP round sits between System and Life and holds
    // the world-wide inputs -- the two nation targets, the seed, the
    // abundance. It is neither a planetology round (no chart chain, no
    // `roll` counter) nor a pass round (no record), so the planetology
    // rounds are no longer a contiguous prefix: System is wizard round 0,
    // setup 1, Life 2, and the pass rounds start at 3. Every "is this a
    // planetology round" test goes through `wizard_is_planetology`, every
    // wizard-round -> chain-round mapping through `wizard_chain_round`, and
    // every pass-round offset through `wizard_first_pass_round`.
    static constexpr int wizard_planetology_round_count = 2;
    static constexpr int wizard_round_count            = 7;
    static constexpr int wizard_system_round           = 0;
    static constexpr int wizard_setup_round            = 1; ///< BL-1279
    static constexpr int wizard_life_round             = 2;
    /// The wizard round the first pass round (Culture) sits on.
    static constexpr int wizard_first_pass_round       = 3;
    /// The pass rounds, which own a reroll counter each rather than a preference block.
    static constexpr int wizard_pass_round_count =
        wizard_round_count - wizard_first_pass_round;
    /// Whether wizard round @p r is a PLANETOLOGY round (System or Life).
    static constexpr bool wizard_is_planetology(int r)
    {
        return r == wizard_system_round || r == wizard_life_round;
    }
    /// The chart-chain round (and `world_preferences::roll` slot) a planetology
    /// wizard round owns: System 0, Life 1 -- unchanged by the setup round, so
    /// a roll counter means what it meant before it.
    static constexpr int wizard_chain_round(int r) { return r == wizard_life_round ? 1 : 0; }
    /// BL-1279: the nation targets the wizard writes when the player has not
    /// set them (STARTUP.md § Rounds: "the wizard always sets both targets").
    static constexpr int wizard_default_nation_total = 30; // Ben, 2026-11-02 (NATION_GENERATION.md)
    static constexpr int wizard_default_major_target = 4;
    /// The pass rounds that play a TIME-LAPSE, and so own a record of their own:
    /// round 3 (Culture, the migration), round 4 (Empires, the history), round 5
    /// (Exploration, BL-946) and round 6 (Industrialisation, BL-1068). Every
    /// pass round is a lapse round now; the count stays its own constant
    /// because the two say different things.
    ///
    /// THE FOUR LAPSE ROUNDS RUN FOUR DIFFERENT SPANS on the one shared
    /// engine (EXPLORATION.md sec The engine is shared): the migration's own
    /// walk, the Empires history to 1200 CE, the Exploration span to 1660 CE
    /// and the Industrialisation span to 1960 CE. The first three are stopped
    /// at their own close by `world_gen_config::stop_after_migration` /
    /// `stop_after_ancient_era` / `stop_after_exploration`; round 6 runs the
    /// FULL build with no stop, the world "Begin" would build.
    static constexpr int wizard_lapse_round_count = 4;

    /// BL-948 — the three autoplay durations offered on every lapse round, in
    /// seconds for the whole span, and the one selected by default.
    static constexpr float wizard_lapse_secs[3]      = {30.0f, 60.0f, 90.0f};
    static constexpr float wizard_lapse_secs_default = 60.0f;

    /// Which top-level screen is active. run() opens on the menu; "New Game" enters
    /// `generating` (the New World wizard, where the player takes the three rounds of
    /// Planetology preferences and then the three pass rounds) and the wizard's "Begin" hands over to play; run_verify() jumps
    /// straight to in_game (the harness renders the live world, not the menu, unless
    /// a script asks for it via verify.show_menu / verify.show_generation). Only
    /// `in_game` simulates.
    /// `building` (2026-08-12) is the async world-generation screen: generation
    /// moved onto a worker thread because it takes ~25 s on the 312x145 grid and
    /// was called from inside an ImGui frame, so the UI never pumped and Windows
    /// reported the process as "not responding" — indistinguishable from a crash.
    // BL-630 retired the `choosing_corp` stage that used to sit between
    // `building` and play: the player is no longer asked which corporation to
    // be, they are SEATED on one drawn from the spawn shortlist after the
    // winner's validation run (STARTUP.md § The seat). `building` hosts the
    // carve and the validation run, and hands straight to `in_game`.
    //
    // BL-1076 (Ben, 2026-09-09: "it's time to reverse that ruling"; designed
    // 2026-09-24) brings a selection stage BACK, after the settle rather than
    // before it: `choosing_seat` is the corporation selection canvas, drawn
    // over the settled world once the validation run is over, and only on the
    // interactive path — a path with no player to ask still draws the seat and
    // goes straight to `in_game`. Like every pre-play screen it does not tick.
    // BL-1901 (Ben, 2026-12-11) retired that screen: every seat is drawn at
    // random, previewed while the world loads (STARTUP.md § The seat), and
    // `choosing_seat` is opened by no path.
    /// painting_ground (BL-1246): after the seat, while the home body's ground
    /// master finishes baking (STARTUP.md § Handoff).
    ///
    /// BL-1901 (Ben, 2026-12-11: "Always random, pick screen retired"): `choosing_seat`
    /// is RETIRED with the nation selection screen. The seat is drawn and taken at
    /// the landing; `building` and `painting_ground` show the drawn nation's preview.
    enum class app_screen { menu, generating, building, painting_ground, in_game };
    app_screen m_screen = app_screen::menu;
    /// Pending `--load` target, consumed by run() before the frame loop.
    std::string m_pending_load;
    bool       m_quit_requested = false;  ///< Set by the menu's Quit button; breaks the run() loop.
    // --- The escape menu (BL-1519; MENU.md § Application / system menu) ---
    bool       m_exit_to_menu_requested = false; ///< Pressed inside a frame; acted on at the next frame's head.
    bool       m_ui_scale_apply_pending = false; ///< BL-1495: a resize; the UI refits at the next frame's head.
    /// The Load list on the main menu (Ben, 2026-11-09; STARTUP.md § Main menu).
    bool                      m_load_list_open  = false;
    std::vector<save_listing> m_save_list;      ///< Newest first; re-read while the menu stands.
    int                       m_save_list_frame = -1000; ///< The ImGui frame m_save_list was read on.
    bool       m_loading_save    = false; ///< The paint wait is a load's: it opens play without a new game's start.
    bool       m_menu_was_open   = false; ///< The escape menu's open state last seen, for its open and close edges.
    bool       m_menu_paused_it  = false; ///< The menu's open edge is what stopped the clock, so its close restarts it.
    long long  m_last_save_day   = -1;    ///< day_tick of this session's last save or load; -1 before either.
    std::string m_menu_message;           ///< The main menu's Load refusal, said where the press was.

    /// Leave the campaign for the main menu: the teardown behind Exit to Menu. Joins
    /// the workers, closes the play log and the agent seam, drops the world and every
    /// presentation record of it, so a new game or a load starts clean.
    void exit_to_menu();
    /// Pause on the escape menu's open edge, restore on its close edge. Taken on the
    /// edge so every route that opens or closes it behaves alike (gear, Esc, a check).
    void sync_escape_menu_pause();

    SDL_Window*   m_window   = nullptr;
    SDL_Renderer* m_renderer = nullptr;

    sim_loop        m_sim_loop;
    lua_state       m_lua;
    world           m_world;
    /// One-shot latch for BL-890's rolled seed. `prime_wizard_setup` rolls
    /// `m_pending_world_params.seed` the FIRST time the wizard opens and never
    /// again, so the setup round's field is already a fresh world and anything
    /// the player then types, pastes or Rolls into it survives a trip back to
    /// the menu. (BL-1279 moved the seed from the menu to the setup round; the
    /// menu's first draw used to roll it.)
    bool            m_seed_rolled = false;
    // THE WIZARD FITS WITHOUT A SCROLL BAR (Ben, 2026-10-15). The lapse
    // board's and ticker's row counts, cut to the column's height from the
    // last frame's overflow, and the charts block's measured content height.
    int             m_wiz_fit_board_rows  = 16;
    int             m_wiz_fit_ticker_rows = 6;
    float           m_wiz_charts_content_h = 0.0f;
    float           m_wiz_btn_xy[6] = {-1, -1, -1, -1, -1, -1}; ///< Reroll, Back, Next centres (verify)
    world_params    m_pending_world_params; ///< Edited by the New World menu and then by the wizard; consumed by start_new_game (BL-114/167).
    /// BL-1827: the System size row lives on the setup round New Game opens
    /// (STARTUP.md § Rounds), editing `m_pending_world_params.system_size`
    /// directly. The first entry selects Standard; a choice survives a trip
    /// back to the menu. The programmatic default (`world_params::system_size`)
    /// stays Compact.
    bool            m_system_size_primed = false;
    /// The setup round's System size radios, (x, y) per preset as last drawn;
    /// -1 where not drawn this frame. For verify.wizard_system.
    float           m_wiz_size_xy[6] = {-1, -1, -1, -1, -1, -1};
    /// What the System / setup round's preview last drew (BL-1827): bodies
    /// painted, the star included; belt dots; the body names it labelled.
    int             m_wiz_preview_bodies = 0;
    int             m_wiz_preview_belt   = 0;
    std::string     m_wiz_preview_labels;
    world_params    m_active_world_params;  ///< The descriptor the live world was built from; shown as the "seed used".

    /// BL-705: the `--epoch <year>` override, and whether one was given.
    /// A separate presence flag rather than a sentinel value, because a
    /// negative epoch year is legitimate (BCE, astronomical numbering) and 0 is
    /// the real default — so no in-band value can mean "absent".
    bool            m_epoch_year_set = false;
    std::int64_t    m_epoch_year_override = 0;

    // Generation (BL-167). The report is a PRESENTATION artefact filled by
    // setup_world; it never enters `world`, so it stays off the serialisation seam.
    // It records the world ACTUALLY BUILT — the wizard decides against its own live
    // preview, not against this, so nothing reads it yet; it is the planet report's input.
    generation_report m_generation_report;   ///< Per-body Planetology results + per-stage summaries for the world that was built.

    // --- New World wizard state (BL-167) ---
    // The wizard walks SIX rounds. The first three (the planetology rounds, each
    // covering several chain stages) recompute a THROWAWAY preview of the whole system whenever a preference or a reroll
    // changes. None of this touches m_world: the world is built once, on "Begin",
    // from m_pending_world_params.
    int  m_wiz_round = 0;    ///< Round the player is on, 0 .. wizard_round_count-1.
    /// BL-1279: QUICK START OPENS THE SETUP ROUND ALONE (STARTUP.md § Rounds,
    /// Ben 2026-10-13). While set, the wizard draws only the setup round: no
    /// round counter or pips, Back returns to the menu, and the commit press
    /// builds cold straight through (`quick_start`).
    bool m_wiz_quick_start = false;
    /// Reroll counter for each PASS round (round 4 the migration, round 5 the
    /// history, round 6 the substrate), indexed by `m_wiz_round -
    /// wizard_planetology_round_count`. The planetology rounds keep theirs in
    /// world_preferences::roll; these cannot, because they are not planetology
    /// inputs and never reach resolve_preferences.
    ///
    /// ROUNDS STAY CAUSAL (STARTUP.md § Rounds 4, 5 and 6): rerolling round 4
    /// discards rounds 5 and 6, exactly as rerolling a planetology round re-draws
    /// the ones below it.
    std::uint32_t m_wiz_pass_roll[wizard_pass_round_count] = {};
    /// Whether each pass round's output is current. A pass round is invalidated by
    /// any reroll at or above it. The lapse rounds (all four pass rounds) carry
    /// the record itself in `m_wiz_history`.
    bool          m_wiz_pass_current[wizard_pass_round_count] = {};
    /// --autostart-windowed wizard driver: frames spent in the wizard so far, or
    /// -1 when inactive (every interactive run). While >= 0 the wizard advances a
    /// round every ~20 frames and presses Begin from inside its own draw — the
    /// same mid-frame call site the real button uses.
    int  m_autostart_wizard = -1;
    /// The planetology round the walk last rerolled (BL-1084: once per round,
    /// or the Life round's gate world never lands and Next never enables).
    int  m_autostart_rerolled_round = -1;
    /// When the walk arrived on the round it is on (IO_AUTOSTART_DWELL_MS, a
    /// measurement switch: the walk dwells at least that long on each round,
    /// as a player watching it would; unset = Next the moment it enables).
    std::chrono::steady_clock::time_point m_autostart_round_t0{};
    /// When the walk first saw round 6's world landed (IO_AUTOSTART_BEGIN_DWELL_MS).
    std::chrono::steady_clock::time_point m_autostart_landed_t0{};
    bool m_wiz_dirty = true; ///< A control moved (or the wizard just opened) — recompute the preview next frame.
    resolved_world m_wiz_resolved{};              ///< The pending preferences resolved against the seed — the params every preview chart is drawn from, plus the reroll cost (attempts / gave_up).
    body_naming m_wiz_names{};                    ///< The coined body catalogue for the pending seed (BL-257) — what the wizard's charts and orrery label bodies with.
    std::vector<planetology_state> m_wiz_preview; ///< Live chain result per prototype body at the resolved params.
    std::vector<planetology_state> m_wiz_undrawn; ///< The same run with drawdown forced to 0 — the Spend chart's "before" reference.

    // The REAL homeworld surface the wizard's maps draw: raster PACKED terrain
    // axes (substrate << 4 | cover — ui::preview_pack, BL-519)
    // from generate_home_surface_preview (same pipeline, same gate, same
    // seed as "Begin" — bench + parity: tools/verify/home_surface_bench.cpp).
    // Built ASYNC (~0.5-0.9s: the BL-276 gate probes up to 6 scratch surfaces),
    // so a control click never blocks; the pane shows the previous surface until
    // the new one lands. Under --verify it is built synchronously instead, so a
    // golden capture never races the worker. The future is never destroyed while
    // pending (std::async's dtor would block); a params move mid-build sets the
    // stale flag and the poll relaunches on arrival.
    //
    // Since BL-915 the build returns TWO rasters: the packed axes (the maps'
    // land mask), and the packed landform + river edges the maps draw their
    // terrain base from (ui::wizard_surface).
    //
    // BL-1084: THE LIFE ROUND BUILDS THE REAL GATE WORLD. The worker is no
    // longer a scratch preview: it is generation's own Life-gate stage
    // (`begin_generation` + `run_generation_to(life_gate)`: the star, the
    // system, the homeworld's tiles with their deposits, its rivers), the
    // rasters are packed off that world, and the world itself is kept as
    // slot 0 -- what the Culture round starts from. `--verify` keeps the
    // synchronous preview (the rounds there adopt the harness's world).
    struct wizard_gate_build
    {
        ui::wizard_surface           surface;
        std::shared_ptr<wizard_slot> slot; ///< The gate world, stopped at life_gate.
    };
    std::future<wizard_gate_build> m_wiz_surface_future;

    /// BL-1084 -- THE WORLD CACHE'S SLOTS (STARTUP.md § The world cache).
    /// [0] is the Life gate; [k] is lapse round k-1's closing world (Culture,
    /// Empires, Exploration). Round 6's world is `m_wiz_world` below, the shape
    /// Begin adopts. A slot is FILLED when its round lands and HELD after it:
    /// the round after it starts from a faithful copy (BL-1034), so Back keeps
    /// every world and a reroll re-copies (K3's measured choice: a copy costs
    /// ~30-40 ms, a replay up to ~9 s). Released with its round's record.
    std::shared_ptr<wizard_slot> m_wiz_slot[wizard_lapse_round_count];
    /// What a pass round's worker hands back when it lands: the record, and
    /// (rounds 3-5) the closing slot the next round starts from. Round 6's
    /// world travels through `m_wiz_world_pending`, and its record through
    /// `m_wiz_round6_record`, ahead of the world.
    struct wizard_landing
    {
        ui::history_lapse            record;
        std::shared_ptr<wizard_slot> slot;
    };

    // --- Async world generation (2026-08-12) --------------------------------
    struct wizard_world_cache; // declared with the wizard's cache below
    /// The COLD worker (menu -> Begin with no wizard behind it, `--autostart`):
    /// make_hard_coded_world, then `finish_campaign_world` -- the same call in
    /// the same order round 6's worker makes (BL-1085) -- into a slot of the
    /// same shape Begin adopts from the wizard. Valid only while `building`.
    std::future<std::shared_ptr<wizard_world_cache>> m_worldgen_future;
    /// BL-1677: the cold worker's slot, held by the main thread ONLY to take
    /// its in-round ground snapshot (`ground_roads`, under `ground_mx`); the
    /// main thread reads nothing else in it until the future lands. Released
    /// once the snapshot is taken or the build lands.
    std::shared_ptr<wizard_world_cache> m_cold_slot;
    /// Read every frame by the loading screen; written by the worker.
    generation_progress m_worldgen_progress;
    /// The config the worker was launched with — Lua is loaded on the MAIN
    /// thread before launch, because sol2 is not thread-safe.
    world_gen_config    m_worldgen_cfg;
    world_params        m_worldgen_params;

    /// The loading screen's own copy of the live carve (BL-305), pulled from
    /// `m_worldgen_progress.owner` only when `m_carve_seen` falls behind the
    /// sink's epoch. Holding a copy is what makes a still frame free: without
    /// it the screen would issue 45,000 atomic loads a frame to redraw a map
    /// that has not moved. Values are nation index + 1; 0 is unclaimed.
    std::vector<int16_t> m_carve_view;
    uint32_t             m_carve_seen = 0;
    std::vector<uint8_t> m_wiz_surface;       ///< Raster compositions; empty = not yet built.
    std::vector<uint16_t> m_wiz_terrain;      ///< Packed landform + river edges per tile (ui::pack_lapse_terrain, BL-915); same length as m_wiz_surface.
    /// BL-1280 -- THE LIFE MAP's ground, baked off m_wiz_surface/m_wiz_terrain
    /// (ui::bake_lapse_ground) the first frame it is drawn after they change;
    /// reset wherever they are reassigned. The Life round draws it and the
    /// Culture round holds it through its wait (STARTUP.md § The Life map).
    ui::lapse_ground m_wiz_life_ground;
    bool m_wiz_surface_stale = false;         ///< Params moved while a build was in flight.
    void launch_wizard_surface_build();       ///< Start the worker for the CURRENT pending params.
    void poll_wizard_surface();               ///< Per-frame: adopt a finished build, relaunch if stale.

    // --- Rounds 3-6: the four time-lapse rounds (BL-829 / BL-860 / BL-946 / BL-1068) --
    //
    // THESE ROUNDS INVERT THE WIZARD'S MODEL and STARTUP.md § The wait is the
    // round says why: rounds 0-2 re-run a cheap chain preview on every control
    // move, and the history sim cannot be previewed per keystroke at any budget.
    // So arriving on the round runs the pass, it runs inside the round, and the
    // wait IS the content (Ben, 2026-09-08: *a watched wait needs no budget*).
    //
    // ONE RECORD PER LAPSE ROUND, indexed by `m_wiz_round -
    // wizard_planetology_round_count`; see `wizard_lapse_index`.
    //
    // WHAT THE WORKER ACTUALLY RUNS (BL-1084) is ONE OF GENERATION'S OWN STAGES
    // -- the stage the single `make_hard_coded_world` call is composed of --
    // on a faithful copy of the round before's closing world (`m_wiz_slot`),
    // and it KEEPS the world: that is the slot the round after it starts from.
    // Nothing is built twice and nothing is built to be discarded (STARTUP.md
    // § The world cache). The record is read off the report the stage already
    // fills (`stopped_report`: the report the stop flags always produced), so
    // no second construction of the Era -1 invocation exists up here -- the
    // drift `world/era_minus_one.hpp` stops (BL-462, NR-733).
    ui::history_lapse              m_wiz_history[wizard_lapse_round_count];        ///< Each lapse round's record; empty until its run finishes.
    std::future<wizard_landing>    m_wiz_history_future[wizard_lapse_round_count]; ///< The run in flight on that round, if any.
    /// BL-1084: the round's record is whole and on screen. Set when it lands --
    /// for rounds 3-5 with the run, for round 6 at the span's close, ahead of
    /// its tail -- and cleared with the record. The wait is "a run in flight
    /// whose record has not landed"; after this, the live tap is never read
    /// again (the landed record owns the round's record wholesale).
    bool m_wiz_record_landed[wizard_lapse_round_count] = {};
    /// BL-1084: ROUND 6 PLAYS AT ITS SPAN'S CLOSE (STARTUP.md § Round 6). The
    /// worker sets this as soon as the Industrialisation span has run -- the
    /// record is whole there -- then builds the tail behind the playing map;
    /// the world lands later on `m_wiz_history_future[3]` and only swaps the
    /// world slot.
    std::future<ui::history_lapse> m_wiz_round6_record;
    /// BL-1084 (the cold review): each run's STOP flag, shared with its worker.
    /// Set wherever the run is marked stale (an invalidation, a reroll mid-run):
    /// the worker stops at its next stage boundary -- a superseded round 6
    /// skips its tail and finish -- so the rerun a player asked for starts
    /// seconds, not minutes, later. Read only between stages; it never changes
    /// what a run that is not stopped builds.
    std::shared_ptr<std::atomic<bool>> m_wiz_run_cancel[wizard_lapse_round_count];
    /// Verify only: a staged real run is in flight (`verify_stage_wait`), so
    /// the poll may start a deferred rerun for real, as the wizard would.
    bool m_wiz_live_verify = false;
    /// BL-1084: the lapse's years per wall-clock second on lapse round @p i --
    /// the record's own span over the pace setting, one constant rate (the
    /// sink's span counter only while the run is still live). The draw and
    /// the verify API read this one function.
    float wizard_playback_rate(int lapse_index) const;
    /// The record just landed on round @p i: park and play it, carry the
    /// predecessor's close under it and re-pin its successor. One landing for
    /// every round, whichever channel the record came by.
    void land_wizard_record(int i, ui::history_lapse record);
    /// The wait's own content per lapse round: which pass, which year.
    ///
    /// ON THE HEAP, AND THAT IS LOAD-BEARING (measured 2026-09-09). A
    /// `generation_progress` is 66,080 bytes — nearly all of it the carve sink's
    /// per-cell atomics — and `main` declares `app a;` in SIX separate scopes.
    /// MSVC in Debug does not overlap the frames of sibling scopes, so every byte
    /// added to `app` is charged to the main thread's 1 MB stack SIX times: a
    /// second inline progress block took `sizeof(app)` from 152,728 to 218,808 and
    /// the process died at startup with 0xC00000FD before printing a line.
    /// `app.cpp`'s own note says the repair is to heap-allocate the sink rather
    /// than raise the bar, so that is what this does — and it leaves `app`
    /// SMALLER than it was before the second lapse round existed.
    ///
    /// NOTE THE STATIC_ASSERT DID NOT CATCH IT: `sizeof(app) < 512 KB` is the
    /// wrong bar when the true budget is 1 MB / (number of `app a;` scopes).
    std::unique_ptr<generation_progress[]> m_wiz_history_progress =
        std::make_unique<generation_progress[]>(wizard_lapse_round_count);

    /// BL-914: the live tap each lapse round's worker publishes into while it
    /// runs. Heap-allocated for the exact reason `m_wiz_history_progress` is
    /// (see its own comment) — one more array member here is one more array
    /// member charged six times to the main thread's stack in Debug. Reset by
    /// `launch_wizard_history_run` before the pointer is handed to a fresh
    /// worker; `m_wiz_history_progress[i].lapse_tap` is pointed at
    /// `&m_wiz_history_tap[i]` at the same site.
    std::unique_ptr<era_lapse_tap[]> m_wiz_history_tap =
        std::make_unique<era_lapse_tap[]>(wizard_lapse_round_count);
    /// The tap epoch this round's live poll last copied out. Compared against
    /// `era_lapse_tap::epoch_now()` so a still frame (nothing published since
    /// the last poll) costs one relaxed load and no copy.
    uint32_t m_wiz_history_tap_seen[wizard_lapse_round_count] = {};
    /// Wall time (`ImGui::GetTime()`) of the last live re-derive
    /// (`finish_history_lapse` re-run). Throttled independently of the tap's
    /// own publish rate — see `poll_wizard_history_tap` — because a BFS over
    /// the whole homeworld raster on every one of a few thousand publishes
    /// would cost far more than the animation it draws.
    double m_wiz_history_tap_redraw_at[wizard_lapse_round_count] = {};

    int   m_wiz_history_year[wizard_lapse_round_count]    = {}; ///< Where playback stands, in calendar years.
    bool  m_wiz_history_playing[wizard_lapse_round_count] = {}; ///< Advancing on wall time.
    /// Set once a landed record has been manually paused (the transport BL-914
    /// adds once the future lands). Never true while a round is still live —
    /// there is nothing to pause yet, only a frontier to wait at.
    bool  m_wiz_history_paused[wizard_lapse_round_count]  = {};
    /// The planetology moved while a run was in flight, so what it returns is a
    /// history of a world that is gone. Discarded on arrival rather than shown.
    bool  m_wiz_history_stale[wizard_lapse_round_count]   = {};

    // --- The wizard's world, kept for Begin (BL-1073, BL-1085) ---------------
    //
    // STARTUP.md § The world cache. The last lapse round (Industrialisation)
    // runs the Industrialisation span and the tail on a copy of round 5's
    // closing world (BL-1084) -- the same stages the single
    // `make_hard_coded_world` call Begin would make runs, on the same params,
    // config and works -- AND FINISHES IT (`finish_campaign_world`: the
    // search, the winner, the settle; BL-1085), so its world is kept here and
    // Begin adopts it instead of building a second.
    //
    // OWNER: the app. `m_wiz_world_pending` is the slot the round-6 worker is
    // filling (created at launch, filled on the worker, read only after its
    // future lands -- the future is the synchronisation), and `m_wiz_world` is
    // the landed, valid cache. On landing the slot moves into the cache; a
    // stale landing drops it. The finished world is MOVED in and moved out,
    // never copied; the rounds' held slots (`m_wiz_slot`) are the copies, and
    // BL-1034 is what makes a copy tick as its original.
    // The REGISTRY is the one copy: loaded from Lua on the main thread before
    // the launch (sol2 is not thread-safe), copied into the slot, banded by the
    // worker from the world it built, and moved into `m_registry` at Begin --
    // so play runs on the registry the settle ran on.
    //
    // INVALIDATION: every path that clears round 6's record drops the cache in
    // the same breath (`invalidate_wizard_rounds_below`, a relaunch of round
    // 6, a stale landing, leaving the wizard for the menu), and Begin checks
    // the cached params against the pending ones field by field before it
    // adopts (`drop_wizard_world` names why in the log).
    struct wizard_world_cache
    {
        world                  w;
        generation_report      report;
        world_params           params{};
        recipe_registry        registry; ///< The worker's banded copy; play's registry after Begin.
        finish_campaign_result finish;   ///< The search's winner score (the seat reads it), the charter report.
        bool                   ready = false; ///< Set by the worker as its last write.
        /// BL-1246 (STARTUP.md § Handoff, Ben 2026-10-10): the ground master's
        /// IN-ROUND snapshot -- the home body's bake source, built by round 6's
        /// worker from its OWN world right after the campaign road network is
        /// laid (the generation tail; before the search and the settle), and
        /// handed to the main thread here. Guarded by ground_mx; the main
        /// thread takes it (moves it out) the frame it sees it.
        std::mutex                                       ground_mx;
        std::shared_ptr<const ui::ground::bake_source>   ground_roads;
        entity_id                                        ground_roads_body = null_entity;
        /// BL-1901 (STARTUP.md § The seat): the drawn nation's preview, published by
        /// the worker from finish_campaign_world's before-settle hook (the draw is
        /// taken there) and read by the main thread under preview_mx. Plain data:
        /// the main thread never reads the world through it.
        std::mutex                                       preview_mx;
        std::shared_ptr<const ui::seat_preview>          preview;
    };
    std::shared_ptr<wizard_world_cache> m_wiz_world_pending;
    std::shared_ptr<wizard_world_cache> m_wiz_world;
    /// BL-1099, VERIFY ONLY: the charter report of the search-less `--verify`
    /// spend (run_verify's seed-candidate spend), dated against the record
    /// exactly as `finish_campaign_world` dates the worker's, so the adopted
    /// round-6 record can flash the same close marks a wizard run would
    /// (`fill_works_close`) and the seat briefing's origin sentence has a year
    /// to read. Empty on every interactive path.
    charter_spend_report m_verify_charter;
    /// The verified world's roster (verify_api.cpp): run_verify and verify.new_world.
    void verify_lay_roster();
    /// The slot Begin adopted from the wizard, consumed by poll_worldgen on
    /// its next call: the world, report, registry and finish move into play
    /// and the tail (the presentation half, the seat) runs.
    std::shared_ptr<wizard_world_cache> m_worldgen_slot;
    /// Set by an adopt: poll_worldgen takes `m_worldgen_slot` rather than
    /// waiting on the cold worker's future.
    bool m_worldgen_adopted = false;
    /// BEGIN PRESSED WHILE ROUND 6'S WORKER RUNS (STARTUP.md § Handoff, item
    /// 1): the press waits on that future behind the wait surface -- it never
    /// starts a second build (BL-1078's memory-pressure case). poll_worldgen
    /// keeps polling the wizard's futures until the round lands, then adopts
    /// (or, if the landing was stale, builds cold).
    bool m_begin_waits_round6 = false;
    /// Release the cached world (and any pending slot's claim on it), logging
    /// @p why when there was one to release.
    void drop_wizard_world(const char* why);
    /// Begin, once no round-6 worker is running: adopt a valid cache into
    /// `m_worldgen_slot` (true), or report why not (false).
    bool try_adopt_wizard_world();
    /// Begin with nothing to adopt: the cold worker (build + finish).
    void launch_cold_build();
    /// The sink the building screen draws: round 6's while Begin waits on it,
    /// the cold build's otherwise.
    generation_progress& building_sink();
    /// scripts/recipes.lua + scripts/economy.lua into `m_registry`, on this
    /// thread. The load resets the band to `any`; the caller bands.
    void load_recipe_registry();
    /// The presentation half of the economy load (the reach budget mirrored
    /// onto ui_state, the works and tech tables, the unpriced-basket report)
    /// -- everything in `load_economy` that is not the
    /// registry, its band or the recipe pass. Begin runs it on the registry
    /// the worker handed over; `load_economy` (the verify path) after its own.
    void finish_economy_presentation();
    /// The presentation half of `setup_world`: the epoch formatter, the chat
    /// line, the solar zoom, the launch view and lens. World-free.
    void setup_presentation(const world_params& params);
    /// BL-1108: join every in-flight worker -- the cold build, the four
    /// wizard rounds, the surface build -- before anything they read (the
    /// progress sinks, the works table) is destroyed. Called at the end of
    /// run() with the window still up (@p on_screen: a quit mid-build ends the
    /// process at once rather than waiting) and again at the top of ~app for the
    /// paths that never ran the frame loop.
    void join_workers(bool on_screen);
    float m_wiz_history_carry[wizard_lapse_round_count]   = {}; ///< Sub-year accumulator for the advance.

    /// BL-948 — THE AUTOPLAY DURATION, per round, in seconds of wall clock for
    /// the WHOLE span. Ben, 2026-09-13: the lapses run too fast to watch;
    /// 2026-09-16: the rungs are 30 s, a minute and a minute and a half, after 90 /
    /// 180 / 270 read as far slower than he had in mind. The rate the transport
    /// advances at is (span in years) / this, so a longer span at the same
    /// setting moves faster per second rather than taking longer to watch —
    /// the setting is the wall clock, which is the thing a viewer budgets.
    /// Per session and per round, deliberately: a viewer who slows the Empires
    /// round down has said nothing about the migration.
    float m_wiz_history_secs[wizard_lapse_round_count]{
        wizard_lapse_secs_default, wizard_lapse_secs_default, wizard_lapse_secs_default,
        wizard_lapse_secs_default};
    /// Start lapse round @p lapse_index's pass for the CURRENT pending params.
    /// Synchronous under `--verify` (a capture must never race a worker), exactly
    /// as the wizard's surface build already is.
    /// BL-1084: the round runs ONLY its own stage, on a faithful copy of the
    /// round before's closing world (slot @p lapse_index), else a replay; a
    /// launch while another round's run is in flight is deferred (the poll
    /// starts the round on screen once nothing runs). @p live_under_verify
    /// runs it for real on a worker even under `--verify` (verify_stage_wait).
    void launch_wizard_history_run(int lapse_index, bool live_under_verify = false);
    /// The Reroll press on pass round @p pass_index (0 = Culture): a fresh
    /// span seed for that round alone, the rounds below it invalidated, and
    /// the round re-run from a fresh copy of the round before's held world.
    /// One function for the button and the `--autostart-adopt` walk.
    void reroll_wizard_pass_round(int pass_index);
    /// BL-1084, verify only: stage a REAL run of lapse round @p lapse_index
    /// from a held predecessor built on this thread, and return once its wait
    /// is on screen (its plan published) -- so a script can photograph a wait,
    /// which the adopt path never shows. `verify_land_wait` blocks until the
    /// run lands and lands it.
    bool verify_stage_wait(int lapse_index);
    bool verify_land_wait(int lapse_index);
    /// Per-frame: adopt any finished run and park its playback at its first year.
    void poll_wizard_history();
    /// Per-frame, BL-914: while a lapse round's run is still in flight, pull
    /// whatever its tap has published so far into `m_wiz_history[lapse_index]`
    /// and re-derive the drawable map from it, throttled — see the .cpp.
    void poll_wizard_history_tap(int lapse_index);
    /// BL-1089: set `ui::palette`'s per-world nation -> colour table (and the
    /// realm table by polity id) from `m_generation_report` — at Begin and on
    /// load — so the border band, the seat map, the carve and the Ages view
    /// share the wizard's colours. Defined in startup_screens.cpp.
    void pin_nation_colours_from_report();
    /// BL-1089: the realm table alone, from the last landed polity round, so
    /// the loading carve can colour by realm before the nation entities exist.
    /// True when a round's table was set; false when the wizard has none to
    /// give, and the caller derives from the report instead.
    /// @param rep The report the table must belong to: the round's record has
    ///            to be that report's own time-lapse (start year, span, region
    ///            count, the change / event / sample / step counts and the realm
    ///            name table all equal), else nothing is set and false comes
    ///            back — a load must never wear a realm table the wizard left
    ///            behind from a different world (the cold review's finding).
    ///            nullptr means the caller vouches for the world: Begin waiting
    ///            on round 6's own build, whose report does not exist yet.
    bool pin_realm_colours_from_wizard(const generation_report* rep);

    // --- The seat (BL-630, 2026-08-26) --------------------------------------
    //
    // The starting-corp SELECTION stage is retired. The warm start now runs with
    // NOBODY SEATED, under `corp_ai_params::spectating`, and the player is
    // seated afterwards on a corporation drawn from the viability shortlist.
    // Owned by CORPORATION_GENERATION.md § The spawn shortlist, and the seat.
    //
    // WHY THE REORDER IS THE WHOLE ITEM. The old stage was pinned before the
    // warm start because corp_ai excluded the flagged corp, so whichever corp
    // was the player's sat strategically frozen through all 80 pre-game ticks —
    // which is exactly why no balance could be shown to choose on. Running the
    // warm start under spectate removes the exclusion's SUBJECT (BL-409), so
    // every corp is scorer-driven, every corp files real returns, and a
    // profitability read becomes possible for the first time.

    /// What `seat_player_corporation` decided at this campaign's start, kept for
    /// the log line and for anything that later wants to say the floor went
    /// unmet. Presentation state: never serialised, rebuilt on a new campaign,
    /// empty after a `--load` (a saved campaign carries its seat in `world`).
    spawn_seat_result m_seat_result;
    void seat_player();                ///< Draw the seat and re-point the player-scoped caches.

    // --- The seat is DRAWN AT RANDOM (BL-1901, STARTUP.md § The seat) -------
    //
    // "Always random, pick screen retired" (Ben, 2026-12-11). The nation
    // selection screen (BL-1076 / BL-1281) is gone: no path opens it. The seat
    // is drawn with the weighted, floor-shortlisted draw the seat has always
    // used (rank_spawn_candidates + draw_spawn_seat), keyed by a DRAW SEED the
    // session rolls at Begin (or `--draw-seed` names), and taken through
    // `corp_verb::take_seat` (take_seat_pick) so it is a recorded game act.
    //
    // WHERE THE DRAW IS TAKEN. On the interactive path (and any run given
    // `--draw-seed`) it is taken on the worker as soon as the majors are fixed
    // -- finish_campaign_world's before-settle hook -- and the drawn nation is
    // previewed while the settle and the texture bake run (ui::seat_preview).
    // The seat itself is still taken after the settle, so the settle keeps
    // running with nobody seated. The autostart / headless paths with no
    // `--draw-seed` keep the draw they always took -- after the settle, keyed by
    // the world seed (seat_player) -- so no digest, golden or harness moves.

    /// True on the paths that draw early (the interactive run(), or any run given
    /// `--draw-seed`), false on the autostart paths' legacy world-seed draw.
    bool m_seat_draw_early = false;
    /// `--draw-seed N`: the draw seed pinned at launch (reproduces a seat).
    bool          m_draw_seed_pinned = false;
    std::uint32_t m_draw_seed_arg    = 0;
    /// The session's draw seed: rolled once per new game (std::random_device,
    /// app-side only -- never in src/world), or the pinned one. Reset when a new
    /// game opens the wizard, so each campaign draws afresh.
    bool          m_session_draw_seed_rolled = false;
    std::uint32_t m_session_draw_seed        = 0;
    std::uint32_t session_draw_seed();
    void          reset_session_draw_seed();

    /// HOW THIS CAMPAIGN'S SEAT WAS TAKEN, and its draw seed -- written into the
    /// save envelope (save_game_version 31) and restored on load. The values are
    /// save_game.hpp's `seat_draw_*` constants.
    std::uint32_t m_seat_draw_seed = 0;
    std::uint8_t  m_seat_draw_kind = 0;

    /// The finish's before-settle hook that draws the seat (with session_draw_seed())
    /// over @p slot's world and publishes its preview into @p slot (under preview_mx). Empty when this
    /// session does not draw early. Runs on the worker; reads only that world.
    finish_before_settle_hook seat_draw_hook(wizard_world_cache* slot, std::int32_t epoch_year);
    /// The slot whose worker will publish the drawn nation's preview (the cold
    /// build's, or round 6's). Weak: holding it must not keep a dropped world alive.
    std::weak_ptr<wizard_world_cache> m_preview_slot;
    /// The drawn nation's preview, once published; refreshed with the settle's
    /// figures when the world lands. Presentation only, never saved.
    std::shared_ptr<const ui::seat_preview> m_seat_preview;
    /// Adopt a preview the worker has published (main thread, once a frame).
    void poll_seat_preview();
    /// The framed preview panel, centred with its top at @p top_y, or in the screen's
    /// lower-right corner when @p corner (round 6's tail) (seat_preview.cpp).
    void draw_seat_preview_window(float top_y, bool corner = false);
    /// The panel's baked map runs, rebuilt when the shown preview changes.
    struct preview_bake
    {
        struct run { int row, c0, c1; uint32_t colour; };
        const ui::seat_preview* of = nullptr;
        std::vector<run>        base;
        std::vector<run>        territory;
    };
    preview_bake m_preview_bake;
    /// The map's last drawn rect (x, y, w, h), for the verify read.
    float m_preview_map_rect[4] = {0.0f, 0.0f, 0.0f, 0.0f};

    /// `--seat <nation-id>` (BL-1281: names a MAJOR): a pick made before the tail runs, by whoever
    /// launched the process (an agent's route to the pre-play act). -1 = none.
    /// Parsed in main.cpp as an untrusted input; validated here, against the
    /// majors, by take_seat_pick.
    long long m_seat_pick_arg = -1;
    /// BL-1281: the major the last take_seat named.
    entity_id m_seat_picked_nation = null_entity;
    /// Set by the tail when it drew, naming why — printed.
    const char* m_seat_drawn_because = nullptr;
    /// A headless `--seat` pick was refused: the autostart loops stop and fail.
    bool m_seat_pick_failed = false;

    /// BL-1281 (STARTUP.md § The seat): one MAJOR nation the seat may take, in
    /// the ranking's order. Derived from `m_seat_result` (the ranking) and the
    /// world; never stored, so it cannot drift from the ranking it reads.
    struct seat_major
    {
        entity_id nation    = null_entity;
        entity_id champion  = null_entity; ///< BL-1407: the nation itself
        int       candidate = -1;          ///< its index in m_seat_result.candidates
    };
    std::vector<seat_major> seat_majors() const;
    /// The seat, as a game act: @p nation must be a MAJOR of this world (a row of
    /// `seat_majors`); it is seated by `corp_verb::take_seat`. An untrusted input:
    /// anything else (a minor, an id naming nothing) is rejected whole and mutates
    /// nothing. On success re-points the player-scoped caches and frames the
    /// launch view. The drawn seat, `--seat` and the verify API all come here.
    corp_command_result take_seat_pick(entity_id nation);
    /// The shared tail of every seat: rebuild the player-scoped caches, print the
    /// seat lines, frame the launch view.
    void finish_seat(bool picked);
    void frame_launch_view();          ///< Frame the opening view and selection on the player's holdings.
    entity_id m_launch_body = null_entity; ///< The body the launch view opens on (setup_world).

    /// Phase 6's static score of the WINNING landscape, kept from the search to
    /// the seat (BL-1020, the seat floor reads the static score): the shortlist
    /// gates and ranks on it rather than on a trailing net the twelve-tick
    /// settle cannot produce. Presentation state, like `m_seat_result` — never
    /// serialised, overwritten by the next search.
    landscape_score m_landscape_winner_score;

    /// THE SETTLE (BL-978, warm start retired; BL-1085, Begin retired into
    /// round six): the one short tick-simulation phase 6 runs on the searched
    /// landscape to confirm the static proxy held -- GENERATION_STRATEGY.md
    /// § Three passes, ERAS.md § The opening position. It runs INSIDE THE
    /// WORKER that built the world (`finish_campaign_world`: round 6's, or the
    /// cold build's), never on this thread and never batched across frames;
    /// its length is `k_campaign_settle_ticks` (world/campaign_settle.hpp,
    /// where the measurement behind twelve is recorded). The seat is NOT read
    /// off its returns: its floor is the static landscape score (BL-1020),
    /// because twelve ticks over a ramping field file no trading record a
    /// viability verdict could stand on; the trailing figures reach the seat
    /// card as information only. There is no other pre-game tick loop.

    ui_state        m_ui;
    ground_layer    m_ground;            ///< BL-732: baked painterly ground for the Planetary canvas.
    /// True while a --verify script drives frames: the ground cache bakes every
    /// chunk synchronously so a capture never races the per-frame bake budget.
    bool            m_ground_bake_all = false;
    /// The ground request the last tick baked against. The canvas publishes its request
    /// for the NEXT frame, so a --verify capture renders settle frames until the canvas
    /// asks for nothing the tick has not baked (BL-1671 (flat ground retired)).
    ground_request  m_ground_req_ticked{};
    /// BL-1246: set by run() (the live frame loop) — the home master pre-bakes
    /// when the world is finished, and entering play waits for it. Off on the
    /// headless paths, which pump no frames.
    bool            m_ground_prebake_on = false;
    /// BL-1246: false while the ground pre-bakes from a world the app does not
    /// hold yet (the wizard's rounds, from the Life round on) — the pump then
    /// reads no world at all, so no cadence snapshot can race a round worker;
    /// true once a world is adopted or loaded into m_world.
    bool            m_ground_world_live = true;
    /// BL-1246: the running pre-bake is the wizard's homeworld, started from
    /// the Life round's gate world and re-snapshotted at every round boundary
    /// (STARTUP.md § Handoff). Begin's adoption keeps it; a cold build, a new
    /// gate world, or leaving the wizard drops it.
    bool            m_ground_prebake_wizard = false;
    /// Start the home master from @p w (forgets any other): @p wizard = the
    /// wizard's Life-round gate world, else the cold path's built world.
    void start_ground_prebake(const world& w, bool wizard);
    /// A round boundary (main thread, @p w owned by no worker): re-take the
    /// wizard pre-bake's source from @p w, or start it if none runs. @p what
    /// names the boundary in the log.
    void ground_round_boundary(const world& w, const char* what);
    /// Round 6's in-round snapshot (the roads laid): when its worker has
    /// handed one over in @p c, re-take the wizard pre-bake's source from it.
    /// Main thread; once per run.
    void ground_take_roads_snapshot(wizard_world_cache& c);
    /// BL-1677: the running pre-bake was started from the COLD build's
    /// in-round snapshot (the roads laid, before the search and the settle);
    /// the landing re-takes its source from the built world, so only what the
    /// search and the settle moved re-bakes.
    bool            m_ground_prebake_cold = false;
    /// BL-1677: when the cold worker has handed its snapshot over, start the
    /// home master from it. Main thread; once per build.
    void ground_take_cold_snapshot();
    /// Leaving the wizard's homeworld (a new gate world is coming, or the
    /// menu): stop the wizard pre-bake. No-op when none runs.
    void drop_wizard_ground(const char* why);
    /// BL-1246: the "Loading textures" wait's sink (its bar is the master's
    /// chunks landed over its total).
    generation_progress m_paint_wait;
    /// When the "Loading textures" wait began (its length is said as play opens).
    std::chrono::steady_clock::time_point m_paint_t0{};

    /// BL-1247 — the ground benchmark's state (`--bench-ground`; the driver is
    /// bench_ground_frame in ground_bench.cpp, called once per frame-loop pass).
    struct bench_state
    {
        using tp = std::chrono::steady_clock::time_point;
        bool        on = false;
        long long   dwell_ms = 10000;
        double      background_s = 0.0;
        std::uint32_t seed = 0;            ///< The world seed (the wizard's roll is pinned).
        // Before play.
        tp          prebake_t0{};          ///< The latest pre-bake start.
        int         prebake_starts = 0;
        bool        was_current = false;
        tp          current_since{};       ///< When the home master last became current.
        tp          paint_wait_t0{};       ///< The "Loading textures" screen first shown.
        double      seat_wait_s = 0.0;     ///< The pre-bake's cost added to generation.
        double      paint_total_s = -1.0;  ///< Pre-bake start -> home master current.
        // In play.
        bool        in_play = false;
        int         phase = 0;
        int         step = 0;              ///< Rung index / sub-step inside a phase.
        int         frames = 0;            ///< Frames inside the current step.
        tp          t0{};
        entity_id   home = null_entity;
        entity_id   other = null_entity;
        float       zoom0 = 1.0f;          ///< kMinZoom, read off the ladder.
        // Stand-ins.
        int         standin_frames = 0, standin_zoom = 0, standin_pan = 0, watched_frames = 0;
        int         standin_run = 0, standin_worst_run = 0;
        // Frame work per rung (ms), and the level each drew.
        std::vector<float> rung_ms[5];
        double      rung_level_ppr[5] = {};
        // The re-bake.
        std::uint64_t rebakes0 = 0;
        double      rebake_s = -1.0;
        std::string rebake_note;
        // The first visit.
        double      visit_s = -1.0;
        double      visit_master_s = -1.0;
        std::string other_name;
        // Memory readings: { label, working set, peak WS, private, peak private, ground RAM }.
        struct mem_row { std::string label; double ws, peak_ws, priv, peak_priv, ground; };
        std::vector<mem_row> mem;
        bool        done = false;
    };
    bench_state m_bench;
    /// BL-1247: one pass of the bench driver (no-op unless m_bench.on).
    void bench_ground_frame();
    void bench_mem(const char* label);
    void bench_report();
    recipe_registry m_registry;          ///< Recipes + economy constants, loaded from Lua at startup.
    works_registry  m_works;             ///< BL-321 Era -1 works table, loaded from scripts/works.lua at startup.
    economy_report  m_last_econ_report;  ///< Most recent economy-step report; read by the ledgers. Its read slice is saved (save_game.hpp part 5).
    std::vector<corp_standing> m_last_corp_standings; ///< Per-corp standing profile (BL-262 first slice), recomputed each econ tick from m_last_econ_report's cash flow; read by the Corporations panel. Saved in the envelope with m_last_econ_report's read slice (save_game.hpp part 5, v27).
    uint64_t        m_last_econ_tick = 0; ///< econ_tick() at the previous step; drives the boundary detection in run().
    /// Count of economy ticks this campaign -- the settle's twelve (run inside
    /// the worker, so Begin sets this to `k_campaign_settle_ticks`) plus every
    /// step_economy() since -- and the value mirrored onto
    /// world::current_econ_tick before each step. The cadence key (BL-568). On
    /// load it resumes at k_campaign_settle_ticks + envelope econ_tick, so a
    /// loaded campaign rotates exactly as an unsaved one.
    uint64_t        m_econ_steps = 0;
    std::vector<float> m_balance_history;      ///< Recent player balances (one per econ tick, capped); feeds the header net + sparkline.
    std::vector<float> m_net_history;         ///< The header's operating net, one per econ tick, capped; its hover graph. Session only, never saved.
    std::vector<float> m_income_history;      ///< Recent player income per econ tick (market sales); feeds the Budget ledger's profit chart.
    std::vector<float> m_expenditure_history; ///< Recent player expenditure per econ tick (auto-buys + wages + maintenance); feeds the Budget ledger's profit chart.
    ui::market_plot_history m_market_history; ///< Price / supply / demand history per market, per resource; feeds market ledger graphs.
    std::deque<std::unordered_map<entity_id, int>> m_building_rank_hist; ///< Player-building profit rankings (entity→rank), one snapshot per econ tick, last k_econ_ticks_per_year + 1 (13) kept; the oldest is a year (12 monthly ticks) back, feeding the Budget ledger's rank-change column (BL-171).

    // Resource-deposit time series (BL-198) — app-owned, capped, UNSERIALISED (like
    // the balance history: outside the save seam, so no format change and no
    // determinism risk; survives the session only). Feeds the Selection band's
    // resource drill-down chart (BL-196/197). The body aggregate is recorded every
    // econ tick; a tile's own series only from the first drill-down into it (lazy).
    ui::strategy_readout_state    m_strategy_readout;    ///< Rolling per-corp decision aggregation (BL-411) — verb mix / spend buckets / reason tally over the last 192 months (16 years; strategy_window_samples). Same lifetime rules as the histories above: presentation-only, unserialised, advanced once per econ tick.

    bool        m_show_help        = false;   ///< Toggle for the F1 key-binding cheat-sheet overlay.
    bool        m_show_options     = false;   ///< Toggle for the F10 display/options window.
    display_settings m_settings;              ///< Persisted display settings (options.cfg).
    // SOUND.md: audio is a view. Only run() opens it; every headless path stays silent.
    audio::mixer      m_audio;
    audio::cue_watch  m_cue_watch;
    bool              m_audio_was_in_game = false;
    void push_audio_volumes();
    void draw_options_window(const ImVec2& disp); ///< Display and Audio tabs (MENU.md)
    // --- Synthetic pointer input (BL-521), drained by pump_injected_input() ---
    bool  m_pointer_injected = false; ///< Sticky once a script injects: the harness owns the cursor from then on, and re-posts it every frame so settle frames and captures see the same position the click did.
    float m_pointer_x = 0.0f;         ///< Held synthetic cursor position (px), valid while m_pointer_injected.
    float m_pointer_y = 0.0f;
    int   m_inject_button = -1;       ///< Button whose state change is pending for the next frame; -1 = none. Consumed (reset) by pump_injected_input.
    bool  m_inject_down = false;      ///< Down/up for the pending m_inject_button.
    int   m_inject_shift = -1;        ///< BL-1276: a pending Shift key state (1 down, 0 up) for the next frame; -1 = none.

    bool        m_capture_requested = false;  ///< Set by F12 / capture_frame, consumed in render().
    std::string m_capture_name;              ///< Base name for the next capture; empty = timestamped (F12).

    // Golden-image diffing (run_verify only; empty m_golden_dir = interactive F12,
    // no compare). See DEVELOPMENT_PRACTICES.md § Visual verification and the verifier-visual skill.
    std::string m_golden_dir;            ///< Directory holding golden reference PNGs (script dir / "golden").
    bool        m_verify_bless = false;  ///< When true, captures overwrite the golden instead of comparing.
    int         m_verify_failures = 0;   ///< Every verify failure - golden diffs AND script assertions; sets the exit code.
    // BL-1381: the summary used to call every one of these a golden diff, and twice
    // in one day that sent a reader to a re-bless question that did not exist. The
    // image diffs are counted separately so the summary can name what actually failed.
    int         m_verify_golden_failures = 0; ///< Of the above, the captures that failed their golden diff.

public:
    /// Per-script wall-clock budget for a verify run, in seconds (BL-714 / NR-695).
    ///
    /// A BACKSTOP AGAINST A RUNAWAY, not a performance assertion. `overflow_tile_v2`
    /// swept a row-per-tile ledger view and starved the nine scripts queued behind
    /// it, so a stall cost a whole pass and reported nothing about what it never
    /// reached. Exceeding this raises a Lua error, which BL-423's existing
    /// keep-going path already turns into one red row.
    ///
    /// Set far above any legitimate script so tripping it means a real defect rather
    /// than a slow machine. MEASURED, not guessed: `text_overflow_floor` — the widest
    /// committed check, ~60 captures over every ledger, lens and wizard round — runs
    /// in 174 s on the Debug build here, so this default is a 3.4x margin.
    /// Override with `--verify-budget <seconds>`; 0 disables the watchdog.
    double      m_verify_script_budget_s = 600.0;

private:
    int  m_prev_speed = 1; ///< Speed remembered across a pause, so unpausing restores it.

    double m_last_orbit_days = 0.0; ///< elapsed_days at the previous orbit advance; gives the per-frame delta.

    // --- Live agent control seam (BL-412) -----------------------------------
    /// 0 = not hosting (the default — an interactive session grows a network
    /// listener only when --host-agent asks for one). Set via host_agent().
    uint16_t   m_agent_port = 0;
    agent_seam m_agent_seam; ///< The loopback listener + tick-boundary drain.

    // --- The play log (core/play_log.hpp) -----------------------------------
    /// A seated session's write-only record of the human's commands and every
    /// nation's quarter, for tools/session/play_vs_ai.js. Never read by the sim.
    play_log m_play_log;
    /// Whether this run may open one: app::run (unless IO_PLAY_LOG=0) and the
    /// headless --autostart (only when IO_PLAY_LOG=1). --verify never sets it.
    bool     m_play_log_allowed = false;
    /// Open the play log as play opens, when allowed and somebody is seated.
    void open_play_log(const std::string& loaded_from);
    /// apply_corp_command for a HUMAN press, recorded in the play log. Every
    /// player press in app.cpp goes through here, so the log sees every control.
    corp_command_result player_command(const corp_command& cmd, entity_id* out_building = nullptr);

    // --- A networked game (BL-1879, MP_PRIVATE_LOBBY; app_net.cpp) -----------------
    // MULTIPLAYER_PRINCIPLES.md § Host-ordered lockstep, § Lobbies. Null in single
    // player, and then nothing below runs. In a networked game the clock is the
    // SESSION's: it stands at each month boundary until that step's set is applied,
    // presses go to the session rather than the world, and a speed press becomes a
    // time command every instance applies on the same step.
public:
    /// Host Game (the menu): host once play opens, on @p port.
    void request_host(std::uint16_t port) { m_net_host_pending = true; m_net_port = port; }
    /// A New Game or a load that is not Host Game: an earlier Host press is withdrawn.
    void cancel_host_request() { m_net_host_pending = false; }
    bool m_net_abandon_load = false; ///< BL-1879: a client lost its host while the joined world painted
    /// Join Game: @p target is a join code or "host[:port]". False with a reason
    /// in m_net_message when it cannot connect.
    bool join_session(const std::string& target);
    bool networked() const { return m_net != nullptr; }
    /// --play-join: join @p target from the menu, retrying every two seconds.
    void set_pending_join(const std::string& target) { m_pending_join = target; }
private:
    std::unique_ptr<net::net_play> m_net;
    net::session_time m_net_time;             ///< the session's clock, changed only by applied sets
    bool          m_net_between     = true;   ///< the clock stands at a step boundary
    int           m_net_speed_shown = 0;      ///< the speed the session put on m_sim_loop
    bool          m_net_host_pending = false; ///< Host Game pressed: host as play opens
    std::uint16_t m_net_port        = net::k_default_port;
    bool          m_net_joining     = false;  ///< a client waiting for the host's world
    bool          m_lobby_open      = false;  ///< the lobby panel stands over the paused game
    bool          m_join_open       = false;  ///< the menu's Join box
    char          m_join_text[64]   = {};
    std::string   m_net_message;              ///< the last net line for the player
    std::string   m_join_code;                ///< the host's code, for the lobby
    std::vector<std::string> m_lobby_log;
    std::string   m_pending_join;             ///< --play-join's target, until it connects
    std::chrono::steady_clock::time_point m_pending_join_tried{};
    /// Every frame, before the in-game branch: read the session; a client opens
    /// the host's world when it arrives.
    void net_frame();
    /// In game, before the clock ticks: apply each set the session releases while
    /// the clock stands at a boundary.
    void net_boundary();
    /// The build queue's starts (Ben, 2026-11-25), run each frame after the day
    /// passes and, in a networked game, inside every step that moves no time
    /// (BL-1879 review 2), so a step's hash never depends on frame timing.
    void start_queue_now();
    /// After the frame's day passes and economy step: a running step ends at its day boundary.
    void net_after_econ_step();
    /// After the frame's UI: a speed press becomes a time command.
    void net_catch_speed_presses();
    void net_start_host();
    void net_end(const std::string& why);
    /// Write the boundary's save and return its bytes (host).
    net::bytes net_save_bytes();
    /// Open @p snap as this client's world (join or resync).
    bool net_open_snapshot(const net::snapshot_header& h, const net::bytes& snap);
    void draw_lobby();
    void draw_join_box();
};

namespace ui { class frame_stats; }

/// Frame-budget instrument (BL-249), shared by render()'s phase marks (app.cpp)
/// and the verify API's frame_reset/frame_csv tap (verify_api.cpp). Defined in
/// app.cpp; declared here so both translation units reach the same instance.
ui::frame_stats& frame_stats_instance();

/// Process-lifetime per-phase accumulators for app::step_economy (ms):
/// [0] convoys, [1] run_economy_step, [2] clear_markets, [3] apply_budget,
/// [4] tech gates, [5] standings+credit, [6] and [7] retired with the comms feeds (read ~0),
/// [8] history recorders. Dumped by finish_new_game's validation-run timing
/// (the 2026-08-12 stall hunt).
///
/// [9] and [10] SPLIT [7] into its two candidate halves (BL-398): the C++
/// blackboard export and the sol2 pack evaluation. [7] stays the total, so
/// [9] + [10] ~= [7] and the residue is the counsel loop's own bookkeeping.
/// The split exists because "counsel is slow" names a phase, not a cause —
/// bounding the wrong half is the failure this project has already paid for.
std::array<double, 11>& step_economy_phase_ms();
