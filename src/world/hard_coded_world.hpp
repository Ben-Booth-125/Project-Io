#pragma once

#include "continents.hpp"
#include "era_timelapse.hpp" // the recorded Era -1 ownership replay (NR-733)
#include "planetology.hpp"
#include "road_generation.hpp" // BL-1138: market_road_stats / market_road_trace in the report
#include "settlement.hpp"
#include "world.hpp"
#include "world_gen_config.hpp"

#include <array>
#include <atomic>
#include <chrono> // generation_progress::wait_began (BL-1072) -- render-thread only

// Forward-declared rather than included (BL-321): this header is included very
// widely, and the works table is only ever passed through it by pointer.
class works_registry;

// Same reason, same shape (BL-462): the Era -1 capture is only ever passed
// through here by pointer, and its own header pulls in history_sim.hpp,
// creeds.hpp and the terrain arrays — none of which this header's several
// hundred includers should have to pay for. Include world/era_minus_one.hpp to
// use one.
struct era_minus_one_fixture;

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

/// Resource-abundance tier for a generated world. Earth-like is the ceiling: no
/// tier exceeds the baseline (GENERATION_STRATEGY.md § The resource ceiling), so
/// `standard` (1.0×) is the richest and the leaner tiers step *down* from it.
/// Maps to the `deposit_scalar` threaded into generate_body_tiles.
enum class abundance_level : uint8_t { sparse, lean, standard };

/// The reproducible world descriptor: a master seed plus the high-level generation
/// knobs. Same seed + same params → an identical world on a given binary. Threaded
/// through make_hard_coded_world and edited on the main-menu New World setup (BL-114);
/// it lives in the app, not the `world` struct, so it stays off the serialisation seam.
struct world_params
{
    uint32_t        seed       = 0;                         ///< Master seed, XOR-folded into each per-body seed. 0 reproduces the legacy world.

    /// THE LEGACY HISTORY SEED. A second seed for the three history spans
    /// together (Ben, 2026-09-09: "reroll should produce differences
    /// regardless"), folded additively into the Empires, Exploration and
    /// Industrialisation seeds alike and into nothing above them — folding a
    /// roll into `params.seed` would re-draw the star and the surface, which
    /// rounds-are-causal forbids in that direction.
    ///
    /// NO CONTROL MOVES IT ANY MORE. The wizard's reroll bumps the one
    /// `span_seed` its round owns (below); this stays as the term old saves,
    /// fixtures and harnesses carry, so a descriptor that set it rebuilds the
    /// same world it always did. Kept, not retired: retiring it would move
    /// every world that ever set it, for no gain.
    ///
    /// DEFAULT 0 CHANGES NO WORLD. The fold is an addition, so at 0 each span's
    /// derivation is its bare XOR of `params.seed` — exactly what it has always
    /// been. Every existing seed, golden and fixture is untouched.
    uint32_t        era_seed   = 0;

    /// ONE SEED PER SPAN (Ben, 2026-09-24; STARTUP.md § Each pass round is
    /// rerollable): [0] the migration, [1] Empires, [2] Exploration, [3]
    /// Industrialisation — the four lapse rounds, in the order the wizard
    /// visits them (`app::wizard_lapse_round_count`). A round-N reroll bumps
    /// `span_seed[N]` and nothing else, so it re-seeds span N alone: the
    /// rounds above keep the record they show, the rounds below are
    /// invalidated and rerun on the changed ground.
    ///
    /// THE FOLD RULE, the same at all four sites. Each span's seed is
    ///     (params.seed ^ <the span's own constant>)
    ///       + era_seed     * 0x9E3779B9u      (the legacy term, above)
    ///       + span_seed[k] * 0x85EBCA6Bu      (this span's counter, k fixed)
    /// — ADDED, never XORed, and scaled by an odd multiplier first, so a
    /// counter of 1, 2, 3... scatters across the whole word rather than
    /// flipping low bits, and so a value of 0 contributes nothing. A span
    /// reads ONLY its own slot: `span_seed[2]` cannot reach the Empires seed
    /// by any path, which is what makes "earlier rounds are never re-rolled
    /// under the record on screen" a property of the arithmetic rather than
    /// of the UI. Sites: `run_settlement`'s seed in hard_coded_world.cpp
    /// (slot 0), `era_minus_one_sim_seed` / `exploration_sim_seed` /
    /// `industrialisation_sim_seed` in era_minus_one.cpp (slots 1-3).
    ///
    /// ALL ZERO IS THE UNREROLLED WORLD, digit for digit: every seed-library
    /// world, golden and fixture built before the field existed is the world
    /// it builds at {0, 0, 0, 0}.
    uint32_t        span_seed[4] = {0u, 0u, 0u, 0u};
    abundance_level abundance  = abundance_level::standard; ///< Deposit-density tier (standard = earth-like ceiling).

    /// THE CAMPAIGN'S CALENDAR: the year play opens on (BL-1047, the epoch
    /// flip; INDUSTRIALISATION.md, "the flip changes the calendar alone").
    ///
    /// GENERATION DOES NOT READ IT. Every history span runs on its own fixed
    /// years (`empires_start_year`, `empires_stop_year`, `exploration_stop_year`,
    /// `industrialisation_stop_year`, and `settlement_stop_year` below), so the
    /// same params at any epoch build the same world, byte for byte. What the
    /// epoch decides is the tick calendar's day 0 (`ui::fmt::
    /// set_campaign_epoch_year`) and nothing else: the campaign's recipe band
    /// is the world's own (`world::campaign_band`, derived at the 1960 fold
    /// from the history's industry state — BL-1101, Ben 2026-09-24), not the
    /// year's.
    ///
    /// 1960 BY DEFAULT (Ben, 2026-09-08 and 2026-09-18): the year the
    /// Industrialisation span closes, so the calendar opens where the history
    /// stops. It used to be 0 CE (NR-177), and at 0 CE the settlement pass, the
    /// Empires start and the recipe band all derived from it; they no longer
    /// do, which is what lets the default move without moving a mechanism.
    ///
    /// EPOCH 0 IS STILL A SUPPORTED START (Ben, 2026-09-24): the same world,
    /// dated so play opens at 0 CE, on the band its history earned. Whether
    /// that start may also name the ancient roster is NR-920's open call.
    int64_t         epoch_year = 1960;

    /// The year the settlement pass generates the map AT: regions the
    /// colonisation walk dates after it are dropped, and demography is grown to
    /// it (`run_settlement`'s `stop_year`). A fixed year of generation's own,
    /// NOT the campaign epoch (BL-1047) -- it was the epoch while the epoch was
    /// 0 CE, and it keeps that value so the world is unmoved by the flip.
    static constexpr int64_t settlement_stop_year = 0;

    /// THE ERA'S SCOPE KNOB: any positive value runs the history sim, `0`
    /// skips it entirely. NOT a span length any more (BL-1047): the Empires
    /// round runs `empires_start_year` -> `empires_stop_year` whatever this
    /// holds. It used to set the start as `epoch_year - prehistory_years`,
    /// which tied the round's opening to the campaign calendar -- a 1960 epoch
    /// would have opened Empires in 1560 CE.
    ///
    /// It exists because wiring the sim into generation added ~23 s to EVERY
    /// world any caller builds, and the headless harnesses build several each.
    /// Most of them (tile generation, placement audits, economy arithmetic) do
    /// not test the era at all and were paying its whole cost, several past
    /// their ctest timeouts. A harness that does not test the era sets 0; one
    /// that does (era_world_harness, stepped_clock_harness) leaves it alone.
    /// Determinism is untouched — the value is part of the params, so the same
    /// params still give the same world.
    int             prehistory_years = 400;

    /// THE EMPIRES ROUND'S OWN START YEAR (BL-1047), mirroring
    /// `empires_stop_year` below: 400 BCE, where `CIVILISATION.md` § The span
    /// opens the round (Ben, 2026-09-09). A fixed calendar year, independent of
    /// `epoch_year`. A harness that wants a longer or shorter round moves this.
    int64_t         empires_start_year = -400;

    /// THE EMPIRES ROUND'S OWN STOP YEAR (BL-906) — independent of
    /// `epoch_year`.
    ///
    /// THE BUG THIS CLOSES. `era_minus_one_sim_params` used to set
    /// `hp.stop_year = params.epoch_year` unconditionally, so an ancient-epoch
    /// world (the campaign's `epoch_year == 0`) ran the Empires round 400 BCE
    /// -> 0 CE — 400 years — where `docs/generation/CIVILISATION.md` § "The
    /// closure of the Empire era" specifies 400 BCE -> 1200 CE, 1,600 years.
    /// The stop year was coupled to a field that means something else
    /// entirely: the CAMPAIGN's calendar start, not this round's own close.
    ///
    /// 1200 is Ben's ruling (2026-09-11) and the doc's own "1200 is unmoved" —
    /// it is a fixed year the Empires round closes ON, not a span length, so it
    /// does not move if `empires_start_year` (the START side of the span) is
    /// ever retuned.
    ///
    /// Default 1200 matches the doc — nothing opts in, the shipped world simply
    /// runs its documented span.
    int64_t         empires_stop_year = 1200;

    /// BL-931 — RUN THE EXPLORATION SPAN, 1200 -> `exploration_stop_year`,
    /// on the SAME `history_sim` engine, immediately after the Empires round
    /// closes (EXPLORATION.md sec The engine is shared).
    ///
    /// OFF BY DEFAULT, deliberately, unlike the Empires round itself. Wiring
    /// this on unconditionally would move `region::nation` (read by
    /// `derive_national_character` right after the era block) from the 1200
    /// CE political map to whatever the exploration span leaves at
    /// `exploration_stop_year` — every generation golden and every harness
    /// that checks post-generation political state would move with it. That
    /// is real work this item does not do (verifying the downstream
    /// consequences and re-baselining what moves), so the capability lands
    /// real and tested but does not yet change what a caller who asks for
    /// nothing new gets. A caller that wants the span opts in here.
    ///
    /// DEFAULT FLIPPED TO TRUE (Ben, 2026-09-13, BL-946, resolving NR-847):
    /// the wizard now shows an Exploration round and it must have something
    /// real to run. This re-baselines `region::nation` to the 1660 CE map for
    /// every generated world -- authorised, not a silent re-bless; see
    /// world_determinism's re-recorded digest in the DEVLOG.
    bool exploration_sim_enabled = true;

    /// The calendar year the Exploration span closes. Default 1660 is
    /// EXPLORATION.md's own span end; exposed as a field on the same footing
    /// as `empires_stop_year` rather than a compile-time constant, for a
    /// harness that wants to bind a shorter span.
    int64_t         exploration_stop_year = 1660;

    /// BL-1040 — RUN THE INDUSTRIALISATION SPAN, `exploration_stop_year` ->
    /// `industrialisation_stop_year`, as its OWN call to the same engine, resumed
    /// from the Exploration span's `exploration_output` (INDUSTRIALISATION.md, the
    /// span paragraphs).
    ///
    /// THE RUN PREDICATE IS "EXPLORATION RAN", NEVER THE EPOCH (Ben,
    /// 2026-09-18): the span runs wherever Exploration runs, whatever
    /// `epoch_year` says, and nowhere else. The call site nests it
    /// inside the block that ran Exploration, so the predicate is structural
    /// rather than a second reading of the same conditions.
    ///
    /// ON BY DEFAULT (Ben, 2026-09-18, sprint 45 elicitation: "the span runs
    /// on by default at epoch 0"; turned on by BL-1044's re-bless). The span
    /// rewrites `region::nation`, population and treasury to the 1960 map
    /// before population centres are placed, and its industry stockpile is
    /// the charter budget the new-game path spends (`build_stockpile_budget`).
    /// Off, a world is byte-identical to one built before this field existed:
    /// the pre-BL-1044 world, which instruments still build as the LEGACY arc
    /// (with `resume_seeds_corridor_tier` below off too) to keep the BL-1031
    /// pins a live check.
    ///
    /// ON THE SAVE SEAM since envelope version 20 (BL-1047), with every other
    /// span switch and span year: the envelope's `world_params` is the
    /// descriptor a world is rebuilt from, and one missing the switches that
    /// decide which history ran would rebuild a different world. A loaded
    /// campaign does not re-generate from it; the fields are carried so the
    /// descriptor is whole.
    bool industrialisation_span_enabled = true;

    /// The calendar year the Industrialisation span closes: the year the span
    /// grows the world to (INDUSTRIALISATION.md: "1660 -> 1960 CE, 300 years"),
    /// and the default campaign epoch, but NOT read from `epoch_year` — the
    /// history's close and the calendar's opening are two fields that agree by
    /// default (BL-1047). A field on the same footing as
    /// `exploration_stop_year`, for a harness that wants to bind a shorter span.
    int64_t         industrialisation_stop_year = 1960;

    /// BL-1037 — a resumed span's corridors reopen at the RUNG they were
    /// bought to, not the rung their walks earn (`history_sim_params::
    /// resume_seeds_corridor_tier` says why). ON BY DEFAULT with BL-1044's
    /// re-bless. Copied into BOTH resumed spans' params — Exploration's
    /// (`exploration_sim_params`) and so the Industrialisation span's, which is
    /// built on it; the Empires round resumes no corridors. A field here, not
    /// only the struct default, so an instrument can build the LEGACY arc
    /// (span off, this off): the world the BL-1031 pins were taken on.
    /// On the save seam with `industrialisation_span_enabled` (envelope 20).
    bool resume_seeds_corridor_tier = true;

    /// BL-1107 — the ground profile's two magnitudes
    /// (`history_sim_params::culture_profile_lack_max_q` / `_amenity_div`),
    /// copied into BOTH resumed spans' params by `exploration_sim_params`
    /// (Industrialisation's are built on Exploration's). Defaults are the
    /// history_sim_params defaults. FIELDS HERE so an instrument can read
    /// them on a ladder over the shipped worlds (Ben, 2026-10-03).
    ///
    /// NOT ON THE SAVE SEAM, deliberately for now, and flagged: the envelope's
    /// descriptor would need a version bump shared with the sprint's other
    /// lanes. At the defaults a saved descriptor rebuilds the identical
    /// world; a world built with a non-default value is a tuning world and
    /// does NOT round-trip through a save until the two join the envelope.
    int culture_profile_lack_max_q  = 250;
    int culture_profile_amenity_div = 4;

    /// BL-1298 -- THE HISTORY BANKS MORE (NATION_GENERATION.md sec Pass 7,
    /// Ben 2026-10-11/12): the standing levy's per-mille share of the seats'
    /// stores swept every round, the endowment income rate (a year's income
    /// for a realm holding its world's AVERAGE share of the held endowment --
    /// `history_sim_params::treasury_endowment_world_share`, which
    /// `exploration_sim_params` turns on), the army sized to the earn, and the
    /// treasury's exchange rate into industry points. Copied into the resumed
    /// spans by `exploration_sim_params` / `industrialisation_sim_params`.
    /// Fields here so `treasury_census` can calibrate them on the shipped
    /// worlds.
    ///
    /// THE SAVE: not written by the envelope (`w_world_params`), exactly as
    /// the BL-1107 pair above. That is sound because these DEFAULTS ARE THE
    /// SHIPPED VALUES: nothing in the app sets them, the envelope's
    /// `world_params` is default-constructed before it is read, so a loaded
    /// descriptor carries these values and rebuilds the world it was saved
    /// from. Only a tuning world built off a non-default value fails to
    /// round-trip. `app::same_world_params` compares all four, so the
    /// wizard's world cache can never adopt a world built under another value.
    ///
    /// MEASURED (treasury_census, 16 library seeds, build-only; median nation
    /// opening in credits; in-world ORDER = per-seed median Spearman of each
    /// polity's 1200 fold against its close chest / top-3 folds among the
    /// top-3 chests; main read 0.02 credits and 0.271 / 17 of 48).
    ///   MEAN endowment (2026-10-11, levy 100): 700k -> pooled 1,560,
    ///     13 of 16 seeds in band, order 0.218 / 14 -- the order lost.
    ///   SUMMED endowment (2026-10-12): 80k -> pooled 1,469, order
    ///     0.555 / 25, but 8 of 16 seeds in band (a small world's realms poor).
    ///   WORLD-SHARE endowment (2026-10-12, levy 100, rate 30): quick tier
    ///     (seeds 0/28/46/12) 150k -> 1,026/264/1,685/442; 250k ->
    ///     1,001/550/2,539/1,278; 400k -> 2,126/1,340/3,274/2,357. Full tier:
    ///     300k -> median of seed medians 1,613, 11 of 16 in band, order
    ///     0.557 / 28; 350k -> 1,935, 8 of 16, order 0.601 / 26.
    ///   The levy SATURATES (levy 25 / 100 at summed 75k: 1,332 / 1,315): the
    ///   seats' production, not the share, bounds what it sweeps.
    /// 100 (a tenth of the stores a round) and 300,000 put the most seeds in
    /// the band with the order better than main's.
    int treasury_levy_per_mille_q   = 100;
    int treasury_endowment_income_q = 300000;
    /// ...and the standing army sized to the realm's earn (EXPLORATION.md sec
    /// Force persists now, Ben 2026-10-11). On in every shipped world; a field
    /// only so the census can read the pre-ruling arm.
    bool standing_army_sized_to_earn = true;
    /// BL-1386 -- NO REALM CLOSES THE HISTORY EMPTY (NATION_GENERATION.md sec
    /// Pass 7; EXPLORATION.md sec Force persists now; Ben 2026-10-19). The
    /// army carries at most this per mille of the round's earn, and a small
    /// realm's world-share endowment is floored at this per mille of the
    /// average realm's. Calibrated TOGETHER by sweep (treasury_census, 16
    /// library seeds, natural and 20:4) against two targets: no major opens
    /// short of a year of its state bill, and every seed's median nation opens
    /// inside 1,000-2,000 credits. Not written by the envelope, on the same
    /// footing as the BL-1298 fields above (these defaults ARE the shipped values).
    ///
    /// MEASURED (treasury_census, 16 library seeds, 2026-10-19; majors short
    /// of a year / seeds whose Pass 7 median is outside 1,000-2,000, natural
    /// then 20:4): army share x floor in {500,600,750,850} x {100,250,500},
    /// against tribute on the earn alone (1000/0: 16/80, 9/16; 2/64, 12/16).
    /// No cell met both targets; the floor carries most of the lift. Ben chose
    /// 600/500 (7/79, 3/16; 1/64, 13/16): 20:4 stays above the band (accepted),
    /// and the 7 short majors are traced as a follow-up.
    int standing_army_earn_share_q = 600; // Ben, 2026-10-19: the 600/500 cell
    int treasury_endowment_floor_q = 500; // Ben, 2026-10-19: the 600/500 cell
    /// ...and tribute is a share of the subject's earn (before the floor's
    /// lift), not of its chest (EXPLORATION.md, Ben 2026-10-19). On in every
    /// shipped world; a field so the census can measure the chest arm.
    bool tribute_on_earn = true;
    /// ...and the treasury's exchange rate into industry points in the
    /// Industrialisation span, points per THOUSAND treasury units
    /// (`history_sim_params::industry_points_per_1000_treasury_units`).
    /// RULED (Ben, 2026-10-12): THE LOWEST RATE THAT KEEPS market_viability's
    /// G1 AT TICK 50 AT OR ABOVE ITS 85% TARGET. The same-order rate (30,
    /// treasury share ~0.73 like main's) cost G1 t50 its margin. LADDER (full
    /// tier, par_seeds; endowment 300k world-share, levy 100) -- rate: G1 t50,
    /// mean per-seed treasury share of all industry points:
    ///   30: 83.8, 0.726 | 60: 86.2, 0.824 | 100: 85.1, 0.874 |
    ///   200: 83.9, 0.919 | 400: 81.5, 0.948   (main: 87.7, ~0.73)
    /// G1 t50 is NOT monotone in the rate (about +-1.5 between rungs), so the
    /// line is a reading on this ladder, not a smooth threshold. 60 -- 0.06
    /// points per unit -- was the lowest rung that held the target.
    /// RE-LADDERED (sprint 53 economy pass, after BL-1301 and the state
    /// founding's nearest-feed order; full tier, --ticks 50) -- rate: G1 t50,
    /// G1b: 30: 83.8, 6.6 | 40: 84.4, 6.7 | 50: 85.1, 7.2 | 60: 85.1, 6.6.
    /// 50 -- 0.05 points per unit -- was the lowest rung that held the target.
    /// RE-LADDERED AGAIN (2026-10-15) on main with railways, state ports, the
    /// food-placement rule and BL-1309's one-pool logistics (full tier,
    /// --ticks 50) -- rate: G1 t50, G1b:
    ///   1: 86.2, 3.5 | 10: 85.8, 4.4 | 30: 82.1, 6.0 | 50: 84.2, 5.2 |
    ///   80: 80.1, 5.7.
    /// Lower is better on this world; 1 -- the floor history_sim accepts -- is
    /// the lowest rung and holds both targets.
    int64_t industry_points_per_1000_treasury_units = 1;

    /// THE SYSTEM'S SIZE (BL-1822; PLANETOLOGY.md § The system's size): the
    /// preset, as `system_size` (system_composition.hpp) — 0 Compact, 1 Standard,
    /// 2 Expansive. The preset fixes the count of each body class and the seed
    /// rolls the composition. 0 is the programmatic default, so every harness,
    /// golden and save written before the knob (when this slot was a reserved
    /// zero named `body_count`) builds the reference world; only the New Game
    /// menu defaults to Standard. Saved in the params record (the same slot).
    int             system_size = 0;

    /// THE NATION COUNT IS A TARGET (BL-1278; NATION_GENERATION.md § The
    /// nation count is a target, Ben 2026-10-10 -- overturning the 2026-07-30
    /// "count is an outcome, no nations slider" ruling). Two numbers the
    /// wizard's setup round sets before the Life round builds the world:
    ///
    ///   nation_total_target -- nations alive on the homeworld when generation
    ///                          ends; when set, in [max(1, major_target), 40].
    ///   major_target        -- nations holding a champion when generation
    ///                          ends; when set, in [1, 6].
    ///
    /// 0 = UNSET, per field: the natural count, uncapped, and no reconciliation
    /// -- every world built at {0, 0} is the world it was before the fields
    /// existed, byte for byte. Out-of-range values are REJECTED by the caller
    /// through `nation_targets_valid` below, never clamped silently.
    ///
    /// On the save seam since envelope version 23, written at the envelope's
    /// TAIL rather than inside `w_world_params`, so the v22 layout is a strict
    /// prefix and a v22 save reads both as unset (save_game.cpp).
    int             nation_total_target = 0;
    int             major_target        = 0;

    /// What the player expressed on the New World wizard (BL-167). Preferences,
    /// not parameters: make_hard_coded_world resolves these against the seed —
    /// rejecting and rerolling until the homeworld clears the strict Earth-like
    /// floor — and the resolved values land in the generation_report.
    world_preferences preferences{};
};

/// The upper bounds of the two nation targets (NATION_GENERATION.md § The
/// nation count is a target).
inline constexpr int nation_total_target_max = 40;
inline constexpr int major_target_max        = 6;

/// True when the descriptor's nation targets are legal: each is 0 (unset) or
/// in range -- total in [1, 40], majors in [1, 6] -- and, when both are set,
/// total >= majors. Pure; a caller rejects a descriptor that fails it rather
/// than clamping (an untrusted-input boundary must mutate nothing).
constexpr bool nation_targets_valid(const world_params& p)
{
    const int t = p.nation_total_target;
    const int m = p.major_target;
    if (t < 0 || t > nation_total_target_max)
        return false;
    if (m < 0 || m > major_target_max)
        return false;
    if (t > 0 && m > 0 && t < m)
        return false;
    return true;
}

/// Coarse progress sink for a caller drawing a loading screen (Ben, 2026-08-12).
///
/// WHY THIS EXISTS. Generation takes ~25 s on the 312x145 grid with the
/// year-tick sim wired in, and `start_new_game` is called from inside an ImGui
/// frame — so the UI never pumps and Windows marks the process "not responding".
/// It looks exactly like a crash, and that is how it was first reported.
///
/// Deliberately atomic and deliberately dumb: the caller runs generation on a
/// worker thread and reads these from the render thread every frame. No mutex,
/// no callback, no re-entrant rendering. `stage` is monotonic and never exceeds
/// `stage_count`, so a reader can always form a fraction.
///
/// One `ms_step` slot per captioned step label -- generation's sixteen plus
/// the two `finish_campaign_world` adds after it (BL-1085): the search and
/// the settle. `generation_stage_labels` below is held to this by static_assert.
inline constexpr int generation_step_slot_count = 18;

struct generation_progress
{
    std::atomic<int> stage{0};       ///< Passes completed so far.
    std::atomic<int> stage_count{1}; ///< Total passes this run will report.
    /// Index into `generation_stage_labels`, for the line under the bar.
    std::atomic<int> label{0};

    /// Progress WITHIN the current pass, for the loading screen's second bar.
    /// The passes are wildly uneven — the ancient era is ~23 s of a ~25 s
    /// generation — so the outer bar alone freezes on it for the whole wait.
    /// A pass that can report honestly (the year loop) sets `sub_total` to its
    /// span before starting and back to 0 when done; the renderer draws the
    /// inner bar only while `sub_total > 0`. Same contract as above: worker
    /// writes, renderer reads, relaxed atomics, no mutex.
    std::atomic<int> sub_progress{0};
    std::atomic<int> sub_total{0};

    // --- The weighted outer bar (BL-1072) -----------------------------------
    //
    // A WAIT NEVER LOOKS STOPPED (STARTUP.md, Ben 2026-09-24). Counting the
    // passes as equals left the bar sitting on one step for as long as that
    // step took, so generation publishes what each step COSTS, measured, and
    // the reader draws `(weight_done + weight_now * sub fraction) /
    // weight_total`. The worker knows the plan (which spans run, whether the
    // setup passes run); the reader stays generic. Units are the measured
    // Release milliseconds of `generation_step_cost_ms`, never a clock read,
    // so a publish here is a constant and nothing below can vary the world.
    // `weight_total == 0` means "unweighted": fall back to stage/stage_count.
    // Same contract as above: worker writes, renderer reads, relaxed atomics.
    std::atomic<int64_t> weight_total{0};
    std::atomic<int64_t> weight_done{0}; ///< Steps finished, summed.
    std::atomic<int64_t> weight_now{0};  ///< The step under way.
    /// THE CALLER'S OWN STEPS AFTER GENERATION (BL-1085): the weight of what
    /// the caller will run on this sink once `make_hard_coded_world` returns
    /// -- `finish_campaign_world`'s search and settle, on round 6 and the cold
    /// build; zero on a round that stops early. Set by the caller after
    /// `begin_wait` and before the worker starts; generation adds it into
    /// `weight_total` when it publishes its plan and leaves it UNDONE at its
    /// end, so the bar never reaches its end early and never steps back.
    std::atomic<int64_t> weight_after{0};

    /// Measured wall clock per step label, for the log (BL-1072). Write-only
    /// from the worker, filled as each step ends; NEVER read by generation.
    std::array<std::atomic<int32_t>, generation_step_slot_count> ms_step{};

    // --- Render-thread only (BL-1072) ---------------------------------------
    //
    // Neither is ever touched by the worker: `wait_began` is set by
    // `begin_wait` on the render thread BEFORE the worker starts (the
    // `std::async` launch orders it), and `wait_shown` is the renderer's own
    // high-water mark so the bar never steps back across a relaxed-order read.
    std::chrono::steady_clock::time_point wait_began{};
    float wait_shown = 0.0f;

    /// Reset every field a wait reads, on the render thread, before a worker
    /// is launched against this sink. `stage_count` is the caller's to set.
    void begin_wait()
    {
        stage.store(0, std::memory_order_relaxed);
        label.store(0, std::memory_order_relaxed);
        sub_progress.store(0, std::memory_order_relaxed);
        sub_total.store(0, std::memory_order_relaxed);
        weight_total.store(0, std::memory_order_relaxed);
        weight_done.store(0, std::memory_order_relaxed);
        weight_now.store(0, std::memory_order_relaxed);
        weight_after.store(0, std::memory_order_relaxed);
        for (auto& m : ms_step) m.store(0, std::memory_order_relaxed);
        nation_polity_count.store(0, std::memory_order_relaxed); // BL-1089
        wait_began = std::chrono::steady_clock::now();
        wait_shown = 0.0f;
    }

    /// Worker side: progress WITHIN the step under way, for a pass whose loop
    /// counts naturally (per tile row, per village, per corridor). Write-only;
    /// the caller's loop never reads it back, so reporting cannot move a world.
    void report_sub(int done, int total)
    {
        sub_progress.store(done, std::memory_order_relaxed);
        sub_total.store(total, std::memory_order_relaxed);
    }

    /// The outer bar's fraction: weighted when generation published a plan,
    /// by stage count otherwise. Pure read; the caller applies `wait_shown`.
    float fraction() const
    {
        const int64_t total = weight_total.load(std::memory_order_relaxed);
        const int     st    = sub_total.load(std::memory_order_relaxed);
        const float   sub   = st > 0
            ? static_cast<float>(sub_progress.load(std::memory_order_relaxed))
                  / static_cast<float>(st)
            : 0.0f;
        const float subc = sub < 0.0f ? 0.0f : (sub > 1.0f ? 1.0f : sub);
        float f;
        if (total > 0)
            f = (static_cast<float>(weight_done.load(std::memory_order_relaxed))
                 + static_cast<float>(weight_now.load(std::memory_order_relaxed)) * subc)
                / static_cast<float>(total);
        else
        {
            const int n = stage_count.load(std::memory_order_relaxed);
            f = static_cast<float>(stage.load(std::memory_order_relaxed))
                / static_cast<float>(n > 0 ? n : 1);
        }
        return f < 0.0f ? 0.0f : (f > 1.0f ? 1.0f : f);
    }

    // --- The live lapse tap (BL-914) ----------------------------------------
    //
    // A pass round's own record, published while it computes rather than
    // handed over whole once the future lands. The pointer is set by the
    // caller BEFORE `std::async` starts the worker and never reassigned while
    // the worker runs, so no lock is needed on the pointer itself; the object
    // it points at (`era_lapse_tap`) carries its own mutex around the growing
    // vectors, for the reason its own header argues. Null for every generation
    // call that has no wizard watching — `start_new_game`, every harness — so
    // the sim pays nothing beyond one pointer compare when nobody is drawing.
    era_lapse_tap* lapse_tap = nullptr;

    // --- The generation budget, published to the loading screen (BL-754) ----
    //
    // WHY HERE AND NOWHERE ELSE. The same numbers already reach a harness on
    // `era_minus_one_fixture` (see that type for why they may not live on
    // `generation_report` — the report is serialised, and a wall clock is the
    // worst possible thing to put through a save). But the fixture is a heavy
    // capture the app never asks for, and BL-754's remaining half is the APP
    // printing its own budget on its own generating screen. This sink is
    // already the app-to-generation seam, already atomic, already a pure tap
    // with no save presence — so it is the one place the measurement can sit
    // without becoming world state or costing a capture.
    //
    // NOTHING BELOW MAY EVER ENTER A DIGEST, A HASH, OR A BRANCH. These are
    // milliseconds of wall clock: reading one back into generation would make
    // the world non-deterministic by construction. They are WRITE-ONLY from
    // the worker and READ-ONLY from the renderer, exactly like every other
    // field in this struct, and they are reported to a human, never asserted.
    //
    // `budget_ready` is release-stored AFTER the five values, so an
    // acquire-load of it is the renderer's guarantee that all five are filled.
    // Zero until generation finishes; zero for any pass that did not run.
    std::atomic<int64_t> ms_world_total{0};
    std::atomic<int64_t> ms_before_settlement{0};
    std::atomic<int64_t> ms_settlement{0};
    std::atomic<int64_t> ms_era{0};
    std::atomic<int64_t> ms_after_era{0};
    std::atomic<bool>    budget_ready{false};

    // --- The territory carve, live (BL-305) ---------------------------------
    //
    // The two passes that decide the world's POLITICS — the nation carve and
    // corporate asset placement — are the most interesting thing generation
    // does, and until now they happened behind a progress bar. These fields let
    // the loading screen show them: the map fills in the order the BFS actually
    // claims ground, then charter marks land on the finished borders.
    //
    // Same contract as everything above it. A pure TAP: every publish below is
    // write-only, is never read back, consumes no randomness and changes no
    // branch, so a world built with the screen watching is byte-identical to
    // one built headlessly. Every producer takes `generation_progress*`
    // defaulted to null and treats null as "publish nothing".
    //
    // WHY PER-CELL ATOMICS AND NOT A DOUBLE BUFFER. The obvious shape for
    // publishing a growing map is a back buffer plus a flip counter, so the
    // reader always sees one internally-consistent frame. The carve does not
    // need that and would pay ~90 KB of copy per publish for it: each tile is
    // claimed exactly once and never re-claimed, so a cell only ever goes from
    // unclaimed to claimed. A renderer that observes half of one publish sees a
    // map with slightly fewer tiles filled — a valid EARLIER FRAME of the very
    // animation being shown, not a torn read. The one place indices genuinely
    // change under the reader (the merge + compaction in Pass 2c) is restated
    // as a single whole-map pass, so the recolour reads as "the borders
    // settled". The counter-guarded array below (asset marks) DOES need
    // ordering, and uses the release/acquire pair on its count.

    /// The homeworld grid the carve is published over. static_assert'd against
    /// home_grid_width/height below — begin_carve publishes a zero grid rather
    /// than truncating if a bigger body ever arrives.
    static constexpr int carve_capacity = 261 * 121;

    /// Asset markers plotted on the carve. Each corp stakes a small cluster, so
    /// this bounds the ~8 generated charters at a comfortable ceiling. Overflow
    /// is DROPPED, not wrapped: a missing marker is a cosmetic loss, a wrapped
    /// one would make the map lie.
    static constexpr int max_asset_marks = 512;

    /// Corporation ledger rows. On a world with no charter budget,
    /// `generate_corporations` publishes its roster (`corporation_count` is 8);
    /// background firms (BL-365) generate outside make_hard_coded_world and are
    /// not published. On a budget world generation lays no roster (BL-1086), and
    /// `finish_campaign_world` publishes the search winner's SPECIALISTS once
    /// its web is applied (`publish_charter_web`) — 22-88 of them on the curated
    /// seeds, so a world past 64 shows its first 64 (charter order, richest first).
    static constexpr int max_corp_slots = 64;

    std::atomic<int> grid_w{0}; ///< 0 until begin_carve; 0 also means "no carve to draw".
    std::atomic<int> grid_h{0};
    std::atomic<int> nation_count{0}; ///< Seeds placed (pre-merge), then survivors after Pass 2c.

    /// Entity id of nation index 0, published once the nations are actually
    /// created — which is AFTER the carve is drawn, because the carve works in
    /// indices and the entities do not exist until the borders settle. It is
    /// what lets the screen key `nation_colour` off the real id, so the map the
    /// player watches being carved is coloured the same as the map they meet
    /// again under the in-game Country lens. Ids are allocated in one tight
    /// `create_entity` loop, so index i is `nation_id_base + i`. 0 = not yet
    /// known; the screen falls back to the index, which is the same palette in
    /// a different order rather than a wrong-looking map.
    std::atomic<uint32_t> nation_id_base{0};

    /// BL-1089 — WHICH REALM EACH CARVED NATION IS, by nation index: the
    /// polity id its fold representative carried, or -1 for ownerless ground,
    /// published once the size floor has settled the survivors (the same
    /// moment `nation_count` becomes the final one). It is what lets the
    /// loading screen colour the carve in the realm's own colour — the slot
    /// the wizard's rounds pinned — rather than by a hash of an id that does
    /// not exist yet. Slots past `max_carve_nations` are DROPPED, not wrapped,
    /// and read as -1 (the hash fallback): a wrong colour on the carve would
    /// be a map lying, a plain one is a map not yet told. `nation_polity_count`
    /// is release-stored AFTER the entries, the reader's guarantee that
    /// `[0, count)` are filled.
    static constexpr int max_carve_nations = 2048;
    std::array<std::atomic<int32_t>, max_carve_nations> nation_polity{};
    std::atomic<int> nation_polity_count{0};

    /// Bumped on every publish. The renderer keeps its own copy of the map and
    /// re-reads only when this moves, so a still frame costs nothing.
    std::atomic<uint32_t> carve_epoch{0};

    /// Per-tile owner in raster order (`row * grid_w + col`), stored as
    /// **nation index + 1** so the zero-initialised state already means
    /// "unclaimed" and no init loop is needed at construction.
    std::array<std::atomic<int16_t>, carve_capacity> owner{};

    /// Release-stored AFTER the marker it counts, so an acquire-load here is
    /// the reader's guarantee that slots [0, count) are filled.
    std::atomic<int> asset_mark_count{0};

    /// Packed marker: bits 0-8 col, bits 9-17 row, bits 18-23 corp slot. Nine
    /// bits per axis covers any grid this sink can hold (312 x 145 < 512).
    std::array<std::atomic<uint32_t>, max_asset_marks> asset_mark{};

    // Numbers, not prose. A corp's generated NAME is a std::string decided in
    // Pass 5, and pushing a string across an atomics-only seam would need a
    // lock for no gain — the moment the worker returns, the app owns the whole
    // world and can print real names. So the screen shows the derivation live
    // and the names arrive with the finished world.
    std::atomic<int> corp_row_count{0};                            ///< Release-stored, as above.
    std::array<std::atomic<int32_t>, max_corp_slots> corp_focus{};   ///< industrial_focus as int.
    std::array<std::atomic<int32_t>, max_corp_slots> corp_assets{};  ///< Holdings placed in Pass 3.
    std::array<std::atomic<float>,   max_corp_slots> corp_capital{}; ///< Pass 4 capital.
    std::atomic<int32_t> player_slot{-1};                          ///< Which row is the player's; -1 until known.

    // --- Publishing (worker side; every one of these is write-only) ---------

    /// Open the carve for a body of @p gw x @p gh, clearing the map. A grid this
    /// sink cannot hold publishes nothing rather than a truncated lie.
    void begin_carve(int gw, int gh, int seeds)
    {
        if (gw <= 0 || gh <= 0 || gw > 511 || gh > 511 || gw * gh > carve_capacity)
        {
            grid_w.store(0, std::memory_order_relaxed);
            grid_h.store(0, std::memory_order_relaxed);
            return;
        }
        for (int i = 0; i < gw * gh; ++i)
            owner[static_cast<std::size_t>(i)].store(0, std::memory_order_relaxed);
        nation_count.store(seeds, std::memory_order_relaxed);
        grid_w.store(gw, std::memory_order_relaxed);
        grid_h.store(gh, std::memory_order_relaxed);
        carve_epoch.fetch_add(1, std::memory_order_release);
    }

    /// One tile settled. Called from the BFS's settle point, so the map fills in
    /// exactly the order the pass claims ground.
    void claim_tile(int raster_index, int nation_idx)
    {
        if (raster_index < 0 || raster_index >= carve_capacity) return;
        owner[static_cast<std::size_t>(raster_index)]
            .store(static_cast<int16_t>(nation_idx + 1), std::memory_order_relaxed);
    }

    /// Tell the renderer the map moved. Called every N claims, not every claim:
    /// the renderer redraws at most once a frame anyway, and an epoch bump per
    /// tile would be 45,000 needless release fences.
    void publish_carve() { carve_epoch.fetch_add(1, std::memory_order_release); }

    /// BL-1089: the carved nations' realms, once the floor has settled them.
    /// Entries first, then the count with release, then the epoch.
    void publish_nation_polities(const std::vector<int32_t>& polity_by_nation)
    {
        const int n = static_cast<int>(std::min<std::size_t>(polity_by_nation.size(),
                                                              static_cast<std::size_t>(max_carve_nations)));
        for (int i = 0; i < n; ++i)
            nation_polity[static_cast<std::size_t>(i)].store(polity_by_nation[static_cast<std::size_t>(i)],
                                                             std::memory_order_relaxed);
        nation_polity_count.store(n, std::memory_order_release);
        carve_epoch.fetch_add(1, std::memory_order_release);
    }

    void mark_asset(int col, int row, int corp_slot)
    {
        const int n = asset_mark_count.load(std::memory_order_relaxed);
        if (n >= max_asset_marks) return;
        if (col < 0 || row < 0 || col > 511 || row > 511 || corp_slot < 0 || corp_slot > 63) return;
        asset_mark[static_cast<std::size_t>(n)].store(
            static_cast<uint32_t>(col)
                | (static_cast<uint32_t>(row) << 9)
                | (static_cast<uint32_t>(corp_slot) << 18),
            std::memory_order_relaxed);
        asset_mark_count.store(n + 1, std::memory_order_release); // publishes the store above
    }

    void add_corp_row(int slot, int focus, int assets, float capital)
    {
        if (slot < 0 || slot >= max_corp_slots) return;
        corp_focus  [static_cast<std::size_t>(slot)].store(focus,   std::memory_order_relaxed);
        corp_assets [static_cast<std::size_t>(slot)].store(assets,  std::memory_order_relaxed);
        corp_capital[static_cast<std::size_t>(slot)].store(capital, std::memory_order_relaxed);
        if (slot + 1 > corp_row_count.load(std::memory_order_relaxed))
            corp_row_count.store(slot + 1, std::memory_order_release); // publishes the stores above
    }
};

/// How many tiles the carve settles between epoch bumps. One publish per frame
/// is all a 60 Hz screen can show, so this is tuned to give the eye roughly a
/// hundred frames of growth rather than to keep up with the pass.
inline constexpr int gen_carve_publish_interval = 384;

/// Human labels for `generation_progress::label`, in pass order.
inline const char* const generation_stage_labels[] = {
    "Preparing",            // 0
    "Forming the system",   // 1
    "Settling chemistry",   // 2
    "Drifting continents",  // 3
    "Raising terrain",      // 4
    "Carving rivers",       // 5
    "Seeding peoples",      // 6
    "Founding regions",   // 7
    "Running the ancient era", // 8 — the long one
    "Drawing borders",      // 9
    "Laying roads",         // 10
    "Placing companies",    // 11
    "Setting up markets, moons and garrisons", // 12
    "Running the exploration age", // 13 — 1200 -> 1660, after the ancient era
    "Running the Industrialisation span", // 14 — 1660 -> 1960, after the exploration age (BL-1040)
    "Tracing the old roads", // 15 — re-captions stage 10: the history's corridors stamped (BL-1072)
    // The two steps `finish_campaign_world` runs AFTER generation on the same
    // sink (BL-1085): never entered by make_hard_coded_world, never counted by
    // generation_stage_count; weighted like every other step.
    "Placing buildings",       // 16 — phase 6's search and the winner's apply
    "Settling industry",       // 17 — the twelve-tick settle
};
inline constexpr int generation_stage_label_count =
    static_cast<int>(sizeof(generation_stage_labels) / sizeof(generation_stage_labels[0]));
static_assert(generation_stage_label_count <= generation_step_slot_count,
              "generation_progress::ms_step holds one slot per stage label");

/// BL-1053: how many stages a `make_hard_coded_world` call on @p cfg will
/// REPORT -- the number of times it advances `generation_progress::stage`,
/// which is what `stage_count` must hold for the bar to reach its end. Never
/// the label count above: some labels caption a stage rather than being one
/// (the exploration age and the Industrialisation span re-caption the history's
/// single stage), and one is never published. Set by generation itself at its
/// first line; a caller that publishes `stage_count` before the worker starts
/// uses this so the two agree.
int generation_stage_count(const world_gen_config& cfg);

/// BL-1072: what step @p label_index (an index into `generation_stage_labels`)
/// costs, in MEASURED Release milliseconds on the shipped arc -- the weight the
/// loading bar gives it. A constant table, never a clock read: it is published
/// to the progress sink and nothing in generation reads it back.
int64_t generation_step_cost_ms(int label_index, const world_params& params);

/// What the generation pass recorded about each body, for the staged generation
/// screen and the planet report.
///
/// This is a PRESENTATION artefact, not simulation state: it is filled during
/// make_hard_coded_world and handed to the app, which reveals it stage by stage.
/// It never enters the `world` struct — the same reasoning that keeps world_params
/// in the app (BL-114). It is NOT off the serialisation seam, though:
/// `core/save_game.cpp` writes the report whole (`w_report`), because a loaded
/// campaign has no generation to consult and the Continent lens, the History
/// ledger and the Generation Ledger's tile replay all read it. Two seams — a
/// field added anywhere in this struct is a `save_game_version` bump.
struct generation_report
{
    struct body_entry
    {
        std::string       name;

        /// The world entity this entry describes — the IDENTITY key (BL-257).
        /// Every consumer that used to match a report entry to a world body by
        /// comparing `name` matches on this instead: names are generated and
        /// display-only, so a name test is a display string standing in for an
        /// identity. `null_entity` only on a report built without a world
        /// (none today; the wizard's preview uses `generate_body_previews`).
        entity_id         id = null_entity;

        /// True for the homeworld — the same flag `body_inputs::is_homeworld`
        /// carries, copied through so a consumer holding only a report (a
        /// harness comparing two generations, with no `world` in hand) can ask
        /// "which entry is the home body" without a name test.
        bool              is_homeworld = false;

        planetology_state state;

        /// The same body with the industrial drawdown dialled to zero — what the
        /// chain FORMED, before a prior era took the accessible half of it. Kept
        /// alongside the real state so the History ledger can redraw the wizard's
        /// formed-against-left chart, which otherwise has no "before" to point at
        /// (the wizard computes it from a live second preview; a loaded campaign
        /// has no preview to consult). Drawdown consumes no randomness, so this is
        /// the same world minus its industrial history — not a second roll.
        planetology_state undrawn;

        /// What the Continents/Drift pass computed for this body (BL-226). Its
        /// `history` is empty here — those lines were moved into `state.history`
        /// at generation, where the biography reads them; what is kept is the
        /// plate set and the per-tile `plate_id`, which nothing else records.
        /// The Continent lens is the consumer.
        ///
        /// IT IS NOT OFF THE SERIALISATION SEAM (corrected 2026-09-03, BL-763).
        /// This comment used to say "it never enters `world`, so it stays off
        /// the serialisation seam". The first clause is true and the second does
        /// not follow: `continent_state` is written and read by
        /// `src/core/save_game.cpp` as part of the SAVE ENVELOPE, so a field
        /// added here is a `save_game_version` bump exactly like a field on
        /// `world_params`. Two seams, and this struct is on the second one.
        continent_state continents;

        /// What the settlement/industrialisation pass computed for this body
        /// (BL-218/BL-219). Its `history` is empty here for the same reason
        /// `continents.history` is — those lines were merged into
        /// `state.history` at generation. What is kept is the region set (who
        /// settled where, whose gods they keep, which ancient deposits they sit
        /// on, when their furnaces lit). Nothing else records any of it. Presentation data, like the rest of this
        /// struct: it never enters `world`, but it reaches the save with the
        /// rest of the report (`w_settlement`, `core/save_game.cpp`).
        settlement_state settlement;

        /// THE RECORDED ERA -1 TIME-LAPSE (NR-733, Ben's ruling 2026-08-30) — the
        /// ownership history the History ledger's Ages view replays, beside the
        /// settlement it is the history OF.
        ///
        /// RECORDED RATHER THAN RE-SIMULATED, and that is the whole point. The
        /// view used to re-run the era itself, which made it a seventh caller of
        /// an invocation `era_minus_one.hpp` exists to keep singular. It diverged
        /// from generation on all six of BL-462's axes, and three could not be
        /// closed at the call site because `settlement` above is the state AFTER
        /// the sim mutated it — a re-run started the era from its own ending, so
        /// it reported 0 battles and 0 conquests however carefully it was
        /// parameterised. Replaying what generation produced closes all six by
        /// deleting the second caller, and costs a fold over a change list rather
        /// than minutes on the drawing thread.
        ///
        /// EMPTY ON EVERY BODY BUT THE CRADLE, and on all of them in a 1960-era
        /// world — generation runs the era once, gated on `era_minus_one_enabled`.
        /// The view reads an empty record as "never settled", which is what it is.
        ///
        /// UNLIKE the rest of this struct this one DOES reach the save: the
        /// report is serialised whole by `core/save_game.cpp`, which is why it
        /// moved `save_game_version` to 3.
        era_timelapse prehistory_timelapse;

        /// THE EXPLORATION SPAN'S OWN RECORD (BL-946), same shape and same
        /// discipline as `prehistory_timelapse` above -- recorded, never
        /// re-simulated. Empty wherever `exploration_sim_enabled(params)` did
        /// not run (an opted-out world, or any body but the cradle). This is
        /// what the wizard's new Exploration round replays.
        era_timelapse exploration_timelapse;

        /// THE INDUSTRIALISATION SPAN'S OWN RECORD (BL-1068), 1660 -> 1960,
        /// same shape and discipline as the two above -- recorded at the one
        /// call site that ran the span, never re-simulated. Empty wherever the
        /// span did not run (`industrialisation_span_enabled` off, Exploration
        /// did not run, a `stop_after_exploration` run, or any body but the
        /// cradle). This is what the wizard's Industrialisation round replays.
        /// A RECORD ONLY: nothing at world setup reads it, so it cannot steer
        /// the world it describes (a watched and an unwatched build are the
        /// same build).
        era_timelapse industrialisation_timelapse;

        /// THE CULTURE ROUND'S OWN RECORD (BL-1104; Ben, 2026-09-24, R21;
        /// STARTUP.md § Round 3) -- the migration's replay, folded by
        /// `build_migration_timelapse` from the settled map BEFORE the Empires
        /// sim runs, on EVERY run of the cradle: the wizard's stop-after-
        /// migration build (where it is also what `prehistory_timelapse`
        /// carries, since no Empires record exists to overwrite it) and the
        /// full build alike, so the adopted world and its save keep the
        /// migration past that `prehistory_timelapse` loses to the Empires
        /// record. Same shape and discipline as the three above: recorded at
        /// the one site that ran the fold, never re-simulated, read by nothing
        /// at world setup (a watched and an unwatched build are the same
        /// build). Empty on any body but the cradle. Serialised straight after
        /// `industrialisation_timelapse`, before the polity fold's arrays
        /// below (save_game_version 22).
        era_timelapse migration_timelapse;

        /// BL-1089 — WHAT THE POLITY FOLD DID (NATION_GENERATION.md § Pass 2d),
        /// per nation, parallel to `nation_ids`: the polity id of the realm
        /// each nation IS (its fold representative's, -1 for ownerless
        /// ground) and the realms the size floor folded into it (merge rule
        /// A: the absorber kept its name; these are listed on its seat card),
        /// flattened as `[absorbed_first[n], absorbed_first[n] +
        /// absorbed_count[n])` into `nation_absorbed`. A RECORD of the passes,
        /// read by the seat card and by the per-world nation -> colour table
        /// at Begin and on load (`ui::palette::nation_colour`), never by the
        /// world. Empty on every body but the cradle, and on a body with no
        /// settlement pass (every seed its own nation, no realm to name).
        /// save_game_version 22.
        std::vector<entity_id> nation_ids;
        std::vector<int32_t>   nation_polity;
        std::vector<int32_t>   nation_absorbed_first;
        std::vector<int32_t>   nation_absorbed_count;
        std::vector<int32_t>   nation_absorbed;

        /// BL-1286 (history pattern detectors; GENERATION_STRATEGY.md sec History
        /// patterns) — per nation, parallel to `nation_ids`: the PATTERN TAGS its
        /// realm and the realms folded into it carried, a mask of
        /// `history_pattern_bit` (history_pattern_detectors.hpp). Read by the nation card
        /// (STARTUP.md sec The seat), never by the world. DERIVED, NOT
        /// SERIALISED: it is a pure function of the records above (the four
        /// time-lapses, the settlement and the fold's arrays), all of which the
        /// save carries, so `fill_history_pattern_tags` fills it at generation
        /// and `r_body_entry` re-derives it on load — no stream byte moves and
        /// `save_game_version` does not. Empty wherever the fold arrays are.
        std::vector<uint8_t>   nation_pattern_tags;

        /// Exactly what `generate_body_tiles` was called with for this body — the
        /// arguments that are NOT recoverable from anything else the report or the
        /// world holds (the seed above all: Kepler's is chosen by the BL-276
        /// reject-and-reroll gate, so it cannot be re-derived from world_params).
        ///
        /// The Generation Ledger (BL-303) regenerates a body's `generation_record`
        /// on demand from these rather than the world storing one per tile — the
        /// derivation is deterministic and cheap, so keeping it is bloat
        /// (GENERATION_LEDGER.md § Data lifetime). What DOES reach the save is
        /// this struct: the six inputs are written with the rest of the report
        /// (`w_body_entry`, `core/save_game.cpp`) precisely so a loaded campaign
        /// can replay the same tiles the ledger explains. The intermediates it
        /// regenerates never do.
        struct tile_inputs
        {
            bool     valid           = false; ///< False on a report built without a tile pass.
            uint32_t seed            = 0;     ///< The per-body tile seed actually used.
            float    deposit_scalar  = 1.0f;  ///< The abundance multiplier the deposits were scaled by.
            int      gw              = 0;     ///< Grid width the pass ran at.
            int      gh              = 0;     ///< Grid height the pass ran at.
            /// Whether the Continents convergent mask was passed in. `continents`
            /// above holds the mask for every body, but only the homeworld's Pass 5
            /// was given it — regenerating with it where generation did not would
            /// silently produce a DIFFERENT surface from the one on screen.
            bool     used_convergent = false;
        } tiles;
    };

    world_preferences       preferences{}; ///< What the player asked for.
    planetology_params      params{};      ///< What the seed actually rolled within it.
    float                   home_orbit_au = 1.0f; ///< Derived from the star, not authored.
    uint32_t                attempts      = 1;    ///< Viability draws consumed (reroll cost).
    std::vector<body_entry> bodies;

    /// Per-stage one-line summary of what the chain did across the whole system,
    /// indexed by chain_stage. This is what the staged generation screen reveals.
    std::vector<std::string> stage_lines;

    // --- The pre-epoch era (BL-271 wired into generation, 2026-08-12) --------
    //
    // What the year-tick sim actually produced in the run-up to the campaign.
    // Reported rather than merely run, because the acceptance test for that pass
    // is behavioural — Ben asked for "turmoil at the beginning of the campaign
    // ... some losing / winning bodies" — and a pass that silently generated a
    // PEACEFUL world would look identical to one that never ran at all. Which is
    // exactly how this sim sat unwired: it existed, it was tested, and nothing
    // in the campaign path called it.
    //
    // Zero on a 1960-era world, where the antiquity branch does not run.
    int64_t prehistory_years     = 0; ///< Years simulated before the epoch.
    int64_t prehistory_battles   = 0; ///< Battles fought in that span.
    int64_t prehistory_conquests = 0; ///< Regions that changed hands.
    int64_t prehistory_foundings = 0; ///< Regions founded by the sim.

    // --- The Exploration span's own counters (BL-946), same discipline as
    // the four above -- zero wherever `exploration_sim_enabled(params)` did
    // not run (an opted-out world, or a report stopped before it, e.g. the
    // wizard's Empires round).
    int64_t exploration_years     = 0; ///< Years simulated in the Exploration span.
    int64_t exploration_battles   = 0; ///< Battles fought in that span.
    int64_t exploration_conquests = 0; ///< Regions that changed hands.
    int64_t exploration_foundings = 0; ///< Regions founded (trade provinces) in that span.

    // --- The Industrialisation span's own counters (BL-1068), same
    // discipline again -- zero wherever that span did not run (see
    // `body_entry::industrialisation_timelapse`).
    int64_t industrialisation_years     = 0; ///< Years simulated in the Industrialisation span.
    int64_t industrialisation_battles   = 0; ///< Battles fought in that span.
    int64_t industrialisation_conquests = 0; ///< Regions that changed hands.
    int64_t industrialisation_foundings = 0; ///< Regions founded in that span.
    /// BL-1149 (the review fix) — the span's INDUSTRY and MIGRATION, read off the
    /// same run: points credited by scale, heads the urbanisation stream moved,
    /// and the decision rounds the scale accrual ran with NO works table (with
    /// none, no work stands, no region earns scale credit and the stream moves
    /// no one — inert, and said so here and on stderr). NOT SAVED, on the
    /// footing `grudge_sentiment_rows` is: a generation-time reading for the
    /// build that made it; a loaded game's report carries them zero.
    int64_t industrialisation_points_from_scale = 0;
    int64_t industrialisation_stream_moved      = 0;
    int64_t industrialisation_stream_within     = 0; ///< ...of which filled from a centre's own countryside
    int64_t industrialisation_scale_inert_rounds = 0;

    // --- What the grudge record seeded (BL-898) -----------------------------
    //
    // Reported for exactly the reason the four counters above are, and this
    // item is the reason that reason is worth restating: the grudge table was
    // CARRIED across the pass 1 -> pass 2 handoff for a whole sprint with no
    // consumer at all, and a carried-but-unread field is indistinguishable from
    // one that was never carried — except that it looks finished. These two
    // make the seeding countable, so a generation that seeded nothing cannot
    // pass for one that was never wired.
    int32_t grudge_sentiment_rows    = 0; ///< Grudges that became a sentiment row.
    int32_t grudge_sentiment_dropped = 0; ///< Grudges refused: below floor, no successor, self pair.

    // --- The ancient road record and what it carved (BL-768) ----------------
    //
    // Reported for the reason the four counters above are: the acceptance test
    // is behavioural — roads whose shape follows the history's trunk routes, and
    // markets where trade concentrated — and a pass that recorded nothing looks
    // exactly like one that was never wired. These three make the difference
    // countable rather than eyeballed.
    //
    // Zero when the era did not run, which is every `no_prehistory()` harness.
    int64_t prehistory_corridors = 0; ///< Distinct region-to-region corridors recorded.
    int64_t prehistory_junctions = 0; ///< Regions where three or more of them met.
    /// Markets that qualified ONLY because their centre stands at a trade
    /// junction — the ones that would not exist on the nation gate alone. THE
    /// EXACT COUNT, taken at the carve by evaluating both gates, rather than a
    /// difference between two worlds: an era-ON and an era-OFF world do not
    /// share a settlement pattern, so subtracting their market counts would
    /// measure the whole era rather than this term.
    int64_t markets_from_trade   = 0;

    // --- Markets that died at the carve (BL-1125, markets can die) ----------
    //
    // MARKETS.md § Market centres and seeding: twins fold, then the gravity
    // fold, both on the whole home-body set after the junction rule. Write-only
    // like every report field. The conservation pair is what the census checks:
    // every unit of inventory and pooled goods a folded market held arrives in
    // its absorber, so the body-wide totals agree before and after.
    int64_t markets_folded_twins    = 0; ///< Twins folded into the lowest-id market on their tile.
    int64_t markets_folded_gravity  = 0; ///< Folded into a larger market within reach.
    int64_t shells_folded           = 0; ///< Of both, how many were capital shells.
    double  market_fold_goods_before = 0.0; ///< Inventory + pools on the body before the folds.
    double  market_fold_goods_after  = 0.0; ///< ...and after them.
    /// The catchment half: tiles whose market folded, and of every tile on the
    /// body, those NOT routed to their market's absorber after the folds (must
    /// be 0 -- a folded market's catchment passes whole).
    int64_t market_fold_tiles_moved  = 0;
    int64_t market_fold_misrouted    = 0;
    /// Gravity folds whose reach crossed water (both markets ported).
    int64_t markets_folded_across_water = 0;
    /// The centre tiles of the home markets the port gate counted as ported
    /// (their seeding population tile's region holds a port), ascending.
    std::vector<entity_id> ported_market_centres;
    /// Every capital shell spawned (BL-910), in spawn order, with its REGION ANCHOR
    /// tile (BL-1138 review: a shell on a water anchor stands on land, so its centre
    /// is no longer its anchor; the anchor is what binds it to its region).
    std::vector<std::pair<entity_id, entity_id>> capital_shell_anchors;
    /// Of them, shells whose region and whole polity held no land, stood on the
    /// nearest land of anyone's (BL-1138 review): a polity seated wholly at sea.
    int64_t capital_shells_off_realm = 0;

    // --- Roads pull toward markets (BL-1138; LOGISTICS.md § 4) --------------
    // What `lay_market_roads` did on the home body, after the folds. Write-only.
    market_road_stats market_roads;
    market_road_trace market_road_links;
    // BL-1347: what `lay_site_roads` did on the home body at the tail -- a crossing to
    // every site the generation stampers left unroaded. Write-only.
    site_road_stats   site_roads;
    // What `stamp_history_roads` did on the home body (the bridge cap's row reads
    // every corridor laid, whole). Write-only.
    history_road_stats history_roads;
    history_road_trace history_road_links;
    /// Markets destroyed by conquest in the history (BL-1125 cause 3), per
    /// span -- [0] Empires (to 1200), [1] Exploration (to 1660), [2]
    /// Industrialisation (to 1960): a capital market whose region a rival took.
    /// [0] is STRUCTURALLY 0: no market is marked before the 1200 close, so
    /// the Empires span has none to destroy.
    int64_t markets_destroyed_by_conquest[3] = {0, 0, 0};
    /// The regions those markets stood on, per span, in the order destroyed.
    std::vector<int32_t> markets_destroyed_regions[3];

    // --- The carve ledger: what the carve counted as competitors (BL-1086) --
    //
    // The nation gate's competitor term (BL-132 change 3) reads, per nation, how
    // many corporations compete in its territory. On a world whose firms come
    // from the charter budget that is the budget's PLANNED charters — the
    // specialists and firms each nation's centres will charter, richest first
    // under each body's density ceiling (`plan_charters_by_nation`), before any
    // placement — because such a world lays no roster before the carve (Ben,
    // 2026-09-26, option A); on any
    // other world it is the laid roster's distinct corporations. Recorded here
    // because the roster the carve read is otherwise unrecoverable once the
    // search has chartered its own (tools/verify/market_census.cpp said so).
    //
    // NOT SAVED, on the footing `grudge_sentiment_rows` is: a generation-time
    // reading for the build that made it; a loaded game's report carries it
    // empty. Nothing in generation or play reads it back.
    struct carve_competitor_row
    {
        entity_id nation              = null_entity;
        int64_t   competitors         = 0; ///< what the gate counted
        int64_t   planned_specialists = 0; ///< budget worlds: centres affording a specialist
        int64_t   planned_firms       = 0; ///< budget worlds: firms under each body's ceiling
    };
    /// True: the carve counted the budget's planned charters; false: the laid roster.
    bool                              carve_competitors_from_budget = false;
    /// Ascending nation id; a nation with no competitor is absent.
    std::vector<carve_competitor_row> carve_competitors;

    // --- The handoff validators' verdict (BL-969) ---------------------------
    //
    // `pass_one_output_valid` and `exploration_output_valid` run on the
    // SHIPPED path, right after each fold, against the live `creed_state`
    // the fold read from. A violation is recorded here rather than swallowed:
    // the flag so a harness can assert it never trips, the message so a
    // human can read which clause of GENERATION_STRATEGY.md § What crosses
    // each handoff the world just broke. Debug builds also assert; every
    // build prints one line to stderr. Both handoffs share the pair -- the
    // message names which validator spoke, and a second failure appends.
    bool        handoff_invalid = false;
    std::string handoff_violation;
};

/// BL-1286: run the history-pattern detectors over @p be's own records and fold
/// their tags onto its nations (`body_entry::nation_pattern_tags`). Pure in
/// everything but @p be's tag vector; a body with no fold record gets none. The
/// ONE derivation both generation and a save load call.
void fill_history_pattern_tags(generation_report::body_entry& be);

/// Construct and return a world populated with the prototype's authored bodies.
///
/// Bodies (all orbiting the star Helios):
///   Cinder — hot inner planet, 180×84 procedural tile grid.
///   Kepler — temperate rocky planet, 180×84 procedural tile grid; the
///            corporation's home body, with two surface installations and a
///            market.
///   Selene — Kepler's moon, 90×42 procedural tile grid.
///
/// Grids follow a ~9:5 width:height ratio (see PLANETARY.md). All values are
/// hand-authored for prototype testing. Replace this function with a
/// data-driven loader when scripted body definitions are added.
///
/// @param params The world descriptor — seed + generation knobs. Defaulted so the
///               legacy call `make_hard_coded_world()` reproduces the original world.
/// @param report Optional out-param; when non-null, receives the per-body Planetology
///               results and the per-stage summaries the generation screen reveals.
///               The common path passes nullptr and pays nothing.
/// @param gen_cfg Balance values authored in scripts/world_gen.lua (BL-236). Defaulted
///               so a headless caller that never touches Lua reproduces the same world.
/// @return A fully populated world ready to drive the simulation.
/// @param progress Optional coarse progress sink for a caller drawing a loading
///               screen from another thread. Null for every headless caller.
/// @param works  The Era -1 works table (BL-321), forwarded to the history sim.
///               Null — the default, and every headless caller that does not
///               care — runs the pre-history with works disabled. Defaulted for
///               the same reason `gen_cfg` is: a caller that never touches Lua
///               still builds a world, it just builds one without works.
/// @param fixture Optional out-param (BL-462): when non-null, receives EXACTLY
///               what the Era -1 year-tick sim was invoked with, plus the three
///               counts it produced. It exists so a harness can re-run the era
///               generation actually ships instead of `history_sim_params`'s
///               struct default — see world/era_minus_one.hpp for the six
///               divergences that made every Era -1 check measure a different
///               sim. Costs one copy of the settlement, creeds and terrain, and
///               only when asked for; nullptr pays nothing.
world make_hard_coded_world(world_params params = {}, generation_report* report = nullptr,
                            const world_gen_config& gen_cfg = {},
                            generation_progress* progress = nullptr,
                            const works_registry* works = nullptr,
                            era_minus_one_fixture* fixture = nullptr);

/// BL-1084 — THE STAGES `make_hard_coded_world` IS COMPOSED OF, one per wizard
/// round boundary, in order. The call above is `begin_generation` then
/// `run_generation_to(tail)` over one `generation_cursor`; a caller that wants
/// to stop, hold and resume a build uses those directly. The cursor, the stage
/// functions and what each stage holds are in world/generation_cursor.hpp,
/// which this header does not include (it carries history_sim.hpp, and this
/// header's includers should not pay for it).
enum class generation_stage : uint8_t
{
    none = 0,          ///< Nothing has run.
    life_gate,         ///< The star, the system, the homeworld's tiles and deposits, its rivers.
    culture,           ///< The ladder, the creeds, the migration.
    empires,           ///< The Empires span, 400 BCE -> 1200.
    exploration,       ///< The exploration age, 1200 -> 1660.
    industrialisation, ///< The Industrialisation span, 1660 -> 1960.
    tail,              ///< The history's close, borders, roads, companies, finishing.
};

/// The stage a `make_hard_coded_world` call on @p cfg runs up to: the earliest
/// `stop_after_*` flag set (the earlier stop wins, as it always did), or
/// `tail` when none is.
generation_stage generation_stop_stage(const world_gen_config& cfg);

/// The homeworld's tile grid dimensions — one authority the build and the
/// wizard preview both read.
///
/// **261×121 = 31,581 tiles since 2026-08-14 (Ben): 70% of the 2026-08-12
/// 312×145 = 45,240 area, which was itself three times the original
/// 180×84 = 15,120.** The 3× map priced Debug-build world generation at ~38 s
/// and the lazy Era −1 ages run past ten minutes; 70% area claws back cost
/// while keeping roughly double the original playfield. The aspect ratio is
/// held at ~2.15:1 so the cylinder still maps a plausible globe: columns wrap
/// as the equator, rows do not.
///
/// The scale-up is only half a change on its own. Travel time used to be
/// `1 / distance_in_AU`, which is zero for two markets on the same body — so
/// every intra-body convoy arrived in exactly one econ tick regardless of
/// distance, and tripling the map would have made trade RELATIVELY faster
/// rather than slower. The distance→time model in logistics.hpp
/// (`body_km_per_tile`, `convoy_travel_ticks`) landed with this constant for
/// that reason; changing one without the other is a regression.
inline constexpr int home_grid_width  = 261;
inline constexpr int home_grid_height = 121;

// The carve sink is sized for exactly this grid. Declared up beside the struct
// (which precedes these constants) and tied back here, so a future map resize
// fails to compile rather than silently publishing a blank map — begin_carve's
// capacity guard would otherwise turn the regression into a missing screen.
static_assert(generation_progress::carve_capacity == home_grid_width * home_grid_height,
              "generation_progress::carve_capacity must match the homeworld grid");

/// Generate ONLY the homeworld tile surface into @p w (a scratch world), exactly
/// as make_hard_coded_world builds Kepler's: same resolved preferences, same
/// planetology chain, same Continents pass, same BL-276 acceptance gate, same
/// seed formulas — the gate is literally the same function. The New World
/// wizard's preview pane calls this so the map a player rerolls IS the map
/// "Begin" hands them. The river pass runs too, under the same seed formula, so
/// the wizard's lapse maps draw the campaign's rivers (BL-915); the political
/// layer (a sibling pass the preview does not show) is skipped. Returns
/// raster-order tile ids.
std::vector<entity_id> generate_home_surface_preview(world& w, entity_id body,
                                                     const world_params& params,
                                                     const world_gen_config& gen_cfg = {});

/// Fold a settlement into the MIGRATION's ownership record: one change per
/// region at its `founded_year`, owned by the CULTURE that founded it (not a
/// polity), then one per reculture at its split step (BL-1092, off
/// `culture_recultured` through the anchor), ascending by year; a `cradle`
/// moment per cradle people at the start (BL-1091) and a `culture_split` per
/// daughter. Pure and read-only. This is the record the wizard's
/// Culture round replays; `make_hard_coded_world` calls it at the migration's
/// end, and the wizard calls it under `--verify` to lift the same record off
/// a finished report rather than run the pass a second time (BL-919).
era_timelapse build_migration_timelapse(const settlement_state& ss, const creed_state& cs,
                                        int64_t start_year, int64_t end_year);

/// The same fold without a creeds roster: the culture tree is REBUILT from the
/// settlement's own record (`cradle_coined_year` first, then `spawned_cultures`
/// in allocation order -- the exact numbering the roster carries, per
/// settlement.hpp), so the `culture_split` events are the same ones. This is the
/// `--verify` adoption path (BL-919), where the report holds a settlement and
/// no `creed_state`.
era_timelapse build_migration_timelapse(const settlement_state& ss, int64_t start_year,
                                        int64_t end_year);
