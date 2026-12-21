#pragma once
// ---------------------------------------------------------------------------
// finish_campaign_world -- everything that mutates a generated world before
// play, in one call (BL-1085, Begin retired into round six; Ben, 2026-09-24:
// "we basically want the Industrialisation round to do all of the work in
// Begin; we should completely obsolete that block of code").
// ---------------------------------------------------------------------------
//
// STARTUP.md § Handoff. Round 6's worker calls this after its own
// `make_hard_coded_world`, and Begin's cold worker (menu -> Begin with no wizard
// behind it, `--autostart`) calls it after ITS own -- the same call in the same
// order, so an adopted world and a cold build open the campaign on one state
// hash. `--serve` makes the same call. `--verify` does NOT: a golden reads
// generation alone, so it is pinned to the unsearched seed-candidate world.
//
// THE ORDER, and it is the order app::start_new_game_prelude ran on the main
// thread until this existed (the harness mirror in tools/verify/
// harness_params.hpp cites the same sequence):
//
//   1. the world-only halves of setup: the genesis history bridged from the
//      report (once, not idempotent), the survey states;
//   2. the recipe band, from `campaign_band_from_world` (below);
//   3. `assign_default_recipes` -- the first pass, before the search reads
//      recipe outputs;
//   4. the stockpile budget, then THE LANDSCAPE SEARCH (phase 6, GENERATION_
//      STRATEGY.md § The eight phases) and the winner's apply, ONE budget and
//      ONE spend reaching both;
//   5. `assign_default_recipes` again -- not belt-and-braces: every processor
//      the winner's background firms authored keeps `no_recipe` without it;
//   6. THE SETTLE: twelve quarterly ticks in spectate (world/campaign_settle).
//
// What it does NOT do is presentation: the epoch formatter, the chat line, the
// camera, the tech tree, the persona bench, the balance series and the seat
// all stay at Begin (STARTUP.md § Handoff, items 2-4).
//
// PROGRESS. Steps 4 and 6 are captioned on the caller's sink as "Placing
// buildings" and "Settling industry" at their measured weights
// (`generation_step_cost_ms` 16 and 17). The caller publishes those two
// weights into `generation_progress::weight_after` BEFORE its
// make_hard_coded_world, so generation's plan already holds them and the bar
// never reaches its end early; this function then enters the steps as
// generation enters its own.

#include "world/campaign_settle.hpp"   // settle_readings (BL-1321)
#include "world/charter_budget.hpp"    // charter_spend_report, charter_spend_params
#include "world/era_band.hpp"
#include "world/landscape_search.hpp"  // landscape_search_result, landscape_search_params
#include "world/stockpile_budget.hpp"  // stockpile_budget
#include "world/corporation_generation.hpp" // marketplace_retrofit_report (BL-1268)
#include "world/state_industry.hpp"         // state_handover_report (BL-1296)
#include "world/logistic_points.hpp"        // lp_seed_report (BL-1309)
#include "world/road_generation.hpp"        // site_road_stats (BL-1347)
#include "world/opening_kit.hpp"            // opening_kit_report (BL-1473)
#include "world/market_found.hpp"           // major_capital_markets_report (BL-1841)

#include <cstdint>
#include <functional>
#include <vector>

struct generation_progress;
struct generation_report;
class  recipe_registry;
struct world;
struct world_gen_config;
struct world_params;

/// THE CAMPAIGN'S RECIPE BAND for a built world: `industrial`, always (BL-1273;
/// ERAS.md § Where the ladder starts, RESEARCH.md § Who holds technology, Ben
/// 2026-10-10 — every nation opens at the same tech level, on the industrial
/// band). It used to be the world's own band (`world::campaign_band`, BL-1101),
/// derived from the history's industry state, which could open a seed on the
/// ancient roster; the field is still written and saved, and no longer read here.
///
/// ONE FUNCTION, ON PURPOSE: the round-6 worker bands its registry copy here,
/// the app's `load_economy` and `load_game_from` band here, and the harness
/// mirror bands its registry here -- so a save, a new game and a harness can
/// never band differently.
era_band campaign_band_from_world(const world& w);

/// BL-1136 (Ben, 2026-09-26), BL-1676: the workers the search scores on. Eight
/// lets the walk score three rounds ahead -- the seed and the seven proposals
/// its three rounds could make -- in one wave (landscape_search.cpp § the walk,
/// scored ahead). The result does not depend on it (landscape_search.hpp § what
/// keeps it deterministic); only the wall time and the peak memory do -- one
/// world copy per worker is held at once.
inline constexpr int k_campaign_search_threads = 8;

/// The search params the campaign passes, keyed from the world seed exactly
/// as Begin always keyed them: `regenerate_specialists` (every candidate
/// replaces the world-gen roster, BL-977), placement seed `world_seed ^
/// 0x8A21F00D`, the parsed config's starting roster count, and
/// `k_campaign_search_threads`. The budget and spend are set by the caller
/// from the stockpile.
landscape_search_params campaign_search_params(std::uint32_t world_seed,
                                               int corporation_count);

/// What the finish leaves for Begin and for the log.
struct finish_campaign_result
{
    /// The walk. `search.winner_score` is phase 6's static score of the
    /// winner, which the seat's shortlist gates and ranks on (BL-1020).
    landscape_search_result search;
    /// The world's own charter budget, as built, and the spend it was charged
    /// at (BL-1042 / BL-1064).
    stockpile_budget        stockpile;
    charter_spend_params    spend{};
    /// The winner's spend report (untouched when the budget was empty).
    charter_spend_report    charter;
    /// BL-1278 lane C: what the majors' reconciliation did (`reconcile_majors`);
    /// `target` 0 and no records when `world_params::major_target` is unset.
    major_reconciliation_report majors;
    /// BL-1841: the markets opened on majors' capital tiles, once the majors are final.
    major_capital_markets_report capital_markets;
    /// BL-1268: what the retrofit placed from the history's trade record.
    marketplace_retrofit_report retrofit;
    /// BL-1296: what the state-industry handover passed to the majors.
    state_handover_report   state;
    /// BL-1382 economy follow-up: what the foundings left short to keep each
    /// major's reserve, counted from the opening: the settle plus a year
    /// (`k_state_founding_reserve_ticks` = 36 + 12 = 48 monthly ticks) of the state bill
    /// (`reserve_state_first_tick`).
    state_reserve_report    reserve;
    rail_handover_report    rail;  ///< BL-1255: the rail handover at the fold
    colonial_port_report    colonial_ports; ///< ports in history (Ben, 2026-10-26)
    /// BL-1473: what the major opening kit took up and laid (empty: no kit configured).
    opening_kit_report      kit;
    opening_kit_report      minor_kit; ///< the minors' kit, when one is active
    lp_seed_report          lp;    ///< BL-1309: the Logistic Point sources seeded at the fold
    capital_base_report     capital_bases; ///< BL-1439: every capital's military base
    /// BL-1347: the crossings laid to the sites the WINNER's charters, the state handover
    /// and the hub/station seeding stamped -- summed over every body that holds a
    /// building. Generation ran its own pass at its tail; this is the second, for what
    /// was stamped after it (`lay_site_roads` is idempotent).
    site_road_stats         site_roads{};
    /// Wall clock of the search and of the settle, milliseconds -- REPORTED
    /// ONLY, on the BL-754 footing; the loading bar's weights are re-measured
    /// from these, never read from them at run time.
    std::int64_t            ms_search = 0;
    std::int64_t            ms_settle = 0;
    /// Each settle tick's wall clock, milliseconds, in order -- REPORTED ONLY.
    /// Measured 2026-09-24 (Release, seeds 0 and 28): one tick of the twelve
    /// runs 50-90 s and the others ~1.5 s, so the slowest is named on the
    /// `[finish_campaign_world]` line for whoever takes the tick tail up.
    std::vector<std::int64_t> settle_tick_ms;
    /// BL-1321 (STARTUP.md § Handoff, "Their READINGS do have a reader"): the
    /// settle's per-quarter readings -- its last report and standings, each
    /// tick's market price series -- for Begin to hand to the presentation.
    /// Copies only; the world does not read them.
    settle_readings         readings;
};

/// The measured weight of the two steps this function adds to a wait, for the
/// caller to publish into `generation_progress::weight_after` before its
/// build: `generation_step_cost_ms(16) + generation_step_cost_ms(17)`.
std::int64_t finish_campaign_weight_ms(const world_params& params);

/// Finish @p w for play (the order above). @p reg is the recipe registry the
/// settle runs on: loaded from Lua by the caller on the main thread, BANDED
/// HERE, and what Begin then moves into play -- so play runs on the registry
/// the settle ran on. @p report is the build's own (the genesis history reads
/// it). @p progress may be null (a harness, `--serve`).
///
/// @p report is WRITTEN once (BL-1278 lane C): with `params.major_target` set,
/// each correction the majors' reconciliation makes is appended to the
/// homeworld's Industrialisation record as a history event dated in its
/// closing round (`champion_chartered`, `state_charter`, `champion_bought_out`).
/// Unset, the report is untouched.
///
/// Prints the `[stockpile_budget]` and `[landscape_search]` lines Begin always
/// printed, and one `[finish_campaign_world]` line at the end -- the log proof
/// tools/verify/begin_adopts_check.js reads.
/// BL-1551 (Ben, 2026-11-08; MILITARY.md § What a force costs): every nation opens with a
/// reserve of arms, so it can raise a first force before its works or its imports arrive.
/// BL-1868 (NR-1440): it opens on the capital's SHQ stockpile, beside months of
/// consumables and every nation's default SHQ intake (`seed_shq_opening`, shq.hpp).
void seed_arms_reserve(world& w, const recipe_registry& reg);

/// BL-1901 (STARTUP.md § The seat, "The drawn nation is previewed while generation's final
/// steps load"): a READ of the finished-but-unsettled world, called once on the calling
/// thread right before the settle starts. The majors are final by then (the search, the
/// winner, the reconciliation and every opening step have run) and the settle is the long
/// step still to come, so the app takes its seat draw here and shows the drawn nation while
/// the settle and the texture bake run. It is handed a CONST world, report and result so
/// far: it can move nothing, so a finish with a hook and one without leave byte-identical
/// worlds. Empty (the default): nothing is called.
using finish_before_settle_hook =
    std::function<void(const world&, const generation_report&, const finish_campaign_result&)>;

finish_campaign_result finish_campaign_world(world& w, generation_report& report,
                                             recipe_registry& reg,
                                             const world_params& params,
                                             const world_gen_config& cfg,
                                             generation_progress* progress,
                                             const finish_before_settle_hook& before_settle = {});
