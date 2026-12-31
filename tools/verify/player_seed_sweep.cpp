// player_seed_sweep — which seeds give the PLAYER a corp worth playing?
//
// Written 2026-08-16 after a live look at an autostarted campaign found the
// player corp holding no processing facility at all: the Method page (BL-430/431's
// whole surface) had nothing to show, because the seed had handed the player a
// pure-extraction corp. That is not a rendering bug and no existing harness would
// ever have caught it — `seed_sweep_probe` asks only whether generation THREW,
// and `pregame_balance_harness` asks a rich question of exactly one seed.
//
// WHAT "WORTH PLAYING" MEANS HERE, stated so the verdict is arguable rather than
// magic. Two conditions, both about the opening position the player is handed:
//
//   * PROCESSING — the corp owns at least one processing_facility. Without one
//     the chain-depth ladder (BL-428), alternate methods (BL-430) and the whole
//     Method page are unreachable from the start position; the player can build
//     one, but the opening reads as a strictly poorer game.
//   * SOLVENT — the corp's balance after the settle is positive AND it never
//     dipped below zero on the way. Ending up positive after a trip through
//     insolvency is a different (worse) opening than never dipping, so both are
//     reported separately rather than collapsed into one flag.
//
// This harness REPORTS. It deliberately does not filter, hard-code a whitelist,
// or reject seeds at generation — which of those to do is a design call
// (backlog: starting-corp selection), and a sweep that silently enforced one
// would be making that call by implication.
//
// Determinism: every seed is generated from world_params alone and the settle
// is the same fixed sequence pregame_balance_harness uses, so a rerun reproduces
// the table exactly.
//
// WHICH MODES ARE THE SHIPPED START (BL-1030, cold review 2026-09-17). --seat,
// --guard, --digest and --digest-check build and settle the world in app order
// (harness_params.hpp build_app_start_world / run_app_validation_settle). The
// DEFAULT table and --roster still build make_hard_coded_world(p) bare, with
// fallback prices, no works registry, no set_era and their own settle: a
// different world under the same seed. Both print that on their face.
//
// Run: .\build\player_seed_sweep.exe [seed_count] [settle_ticks]
//      .\build\player_seed_sweep.exe --seat  [seed_count] [--fast]
//      .\build\player_seed_sweep.exe --guard [seed_count] [--fast]
//      .\build\player_seed_sweep.exe --guard --seeds 46,17,11 [--reproduce N] [--fast]
//      .\build\player_seed_sweep.exe --digest       [--seeds 46,17,11]   (BL-1031)
//      .\build\player_seed_sweep.exe --digest-check [--seeds 46,17,11]   (BL-1031)
//      (the digest modes check the shipped arc only; `--arc legacy` and the
//       non-none `--charter-budget` instruments retired with the legacy arc, BL-1408)
//      .\build\player_seed_sweep.exe --charter-cost [--seeds 0,28,46] [--budget-scales 1,2,4]
//                                    [--resource-cap on|off|both|sqrt|<list>]
//                                    [--density-ceilings 120,160]           (BL-1039, sqrt only)
//                                    [--province-cap on|off|both]
//                                    [--specialist-prices 4,8] [--ladder-scales 2|all]
//                                    [--no-extra] [--no-forced] [--forced-only]
//                                    [--forced-radius 4] [--forced-pick sparse|richest]
//                                    [--live-ticks 8]
//                                    [--out file.json] [--note TEXT]        (BL-1033)
//      .\build\player_seed_sweep.exe --charter-cost --budget stockpile      (BL-1043)
//                                    [--seeds 28] [--price-divisors 450,650,900]  (BL-1064)
//                                    | [--price-pairs 325:2,1300:8]  (divisor:m, own m)
//                                    | [--firm-prices 5000,10000,20000]           (stage 1)
//                                    [--specialist-prices 2,4,8] [--no-span-control]
//                                    — the REAL budget: the Industrialisation span at epoch 0 and
//                                      the budget build_stockpile_budget makes from the
//                                      world's own stockpile. No budget scales apply. The
//                                      price is DERIVED from each world's stock by the
//                                      divisor (the shipped rule, NR-907) unless
//                                      --firm-prices fixes it; never both.
//
// BL-630 (2026-08-26) ADDED THE MODE THIS FILE NOW LEADS WITH. The two default
// conditions above ("worth playing" == a processor, and solvent) were written
// when the seed alone decided the player's corp. They no longer decide anything:
// the player is SEATED after the settle, on a corp drawn from a viability
// shortlist with a bias toward processing and population. `--seat` measures what
// that draw actually produces and `--guard` asserts the properties it must hold;
// the original sweep is kept below because it still answers the question it was
// written for - how good is the GENERATOR'S opening, before any seat logic.

#include "scripting/lua_state.hpp"
#include "world/budget_system.hpp"
#include "world/components.hpp"
#include "world/corporation_generation.hpp"
#include "world/economy_system.hpp"
#include "world/hard_coded_world.hpp"
#include "harness_params.hpp"
#include "world/market_clearing.hpp"
#include "world/recipe_registry.hpp"
#include "world/resource_names.hpp" // name_of — per-good tallies (BL-1039)
#include "world/settlement.hpp"   // nearest_region (the forced row's pick)
#include "world/nation_step.hpp"
#include "world/spawn_seat.hpp"
#include "world/supply_system.hpp"
#include "world/trade.hpp"
#include "world/world.hpp"
#include "world/world_save.hpp"
#include "world_digest.hpp"       // fnv1a64, hash_snapshot, world_state_digest (BL-1034)

#include <algorithm>
#include <array>
#include <cinttypes>
#include <cstdarg>   // the stockpile account is built as TEXT (BL-1043)
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <tuple>
#include <vector>

namespace {

/// The same tick composition pregame_balance_harness runs, so a balance printed
/// here is directly comparable with the one printed there.
void tick(world& w, const recipe_registry& reg, int t)
{
    advance_convoys(w);
    credit_arrived_convoys(w, t); // app order: arrivals before the economy
    economy_report report = run_economy_step(w, reg);
    run_trades(w, reg, report); // BL-1266: the trade pass (was dispatch_convoys), before the clear
    const auto flows = clear_markets(w, reg, report);
    apply_budget(w, reg, flows, report.workforce_contention, nullptr);
}

void seed_default_recipes(world& w, const recipe_registry& reg)
{
    const entity_id default_recipe = reg.recipe_id("steel");
    for (auto& [id, b] : w.buildings)
        if (b.type == building_type::processing_facility && b.recipe == no_recipe)
            b.recipe = static_cast<uint16_t>(default_recipe);
}

struct seed_row
{
    uint32_t seed        = 0;
    int      processing  = 0;
    int      extraction  = 0;
    int      other       = 0;
    float    opening     = 0.0f;
    float    final_bal   = 0.0f;
    bool     went_negative = false;
    bool     threw       = false;
};

bool playable(const seed_row& r)
{
    return !r.threw && r.processing >= 1 && r.final_bal > 0.0f && !r.went_negative;
}

// --- BL-435: the roster mode ------------------------------------------------
//
// `player_seed_sweep --roster <seed>` prints EVERY corporation's opening for one
// seed, not just the one the generator handed the player. Two jobs, and it is one
// mode because they want exactly the same numbers:
//
//   * It is the measurement behind BL-435. The sweep's headline finding — 13/24
//     seeds give the player a pure-extraction corp — says nothing about whether
//     a BETTER corp existed in the same world to be chosen instead. This answers
//     that directly, and a selection screen is only worth building if it does.
//   * It is the data the selection screen renders. Name, focus, buildings by
//     type, balance, per corp. Producing it here first means the screen is built
//     against a shape already known to be reachable, rather than the other way
//     round.
//
// It deliberately does NOT run the settle: these are the GENERATED openings,
// which is what a player choosing before the first tick would be choosing between.
struct corp_row
{
    entity_id   id         = null_entity;
    std::string name;
    int         processing = 0;
    int         extraction = 0;
    int         other      = 0;
    float       balance    = 0.0f;
    bool        is_player  = false;
    bool        specialist = false;
};

int run_roster(uint32_t seed, const recipe_registry& reg)
{
    world_params p = no_prehistory();
    p.seed = seed;
    world w = make_hard_coded_world(p);
    seed_default_recipes(w, reg);

    // Snapshot the corp set BEFORE background firms are added. The distinction is
    // load-bearing for BL-435 and invisible afterwards: the generator's player
    // pick draws only from these SPECIALIST corps (corporation_generation.cpp's
    // uniform draw over corp_ids), while generate_background_firms (BL-365) adds
    // the mundane industry that saturates the market. "The world contains corps
    // with processors" is true of the background firms almost by construction, so
    // counting them together would answer a question nobody asked.
    // BL-1407: no corporation exists. The roster is the NATIONS' openings — the
    // seat picks among majors, so "specialist" now reads is_major.
    // The landscape-search WINNER, as the app applies it — not the seed candidate
    // (BL-979; apply_shipped_landscape in harness_params.hpp). This also runs the
    // app's second assign_default_recipes pass, which the bare call here skipped.
    apply_shipped_landscape(w, reg, seed);

    std::vector<corp_row> rows;
    for (const auto& [id, cc] : w.nations)
    {
        corp_row r;
        r.id        = id;
        r.name      = cc.name;
        r.balance   = cc.treasury;
        r.is_player = (id == w.player_entity);
        r.specialist = cc.is_major;
        for (const entity_id bid : cc.state_assets)
        {
            const auto bit = w.buildings.find(bid);
            if (bit == w.buildings.end())
                continue;
            switch (bit->second.type)
            {
                case building_type::processing_facility: ++r.processing; break;
                case building_type::extraction_site:     ++r.extraction; break;
                default:                                 ++r.other;      break;
            }
        }
        rows.push_back(std::move(r));
    }
    // Sort by entity id: w.corporations is an unordered map, and an unordered
    // walk would make this table differ run to run on the same seed (the BL-406
    // lesson). Ids are assigned in generation order, so this is also the order
    // a selection screen would list them in.
    std::sort(rows.begin(), rows.end(),
              [](const corp_row& a, const corp_row& b) { return a.id < b.id; });

    std::printf("player_seed_sweep --roster %u — every corporation's generated opening\n", seed);
    std::printf("NOT THE SHIPPED START: built bare (no world_gen.lua, works.lua or set_era, no landscape "
                "search); --seat/--guard/--digest build the app's world.\n\n");
    std::printf("  #  kind  proc  extr  other  player  name\n");
    std::printf("---  ----  ----  ----  -----  ------  ----\n");
    int spec_total = 0, spec_proc = 0, bg_total = 0, bg_proc = 0;
    int with_proc = 0, idx = 0;
    for (const corp_row& r : rows)
    {
        if (r.specialist) { ++spec_total; if (r.processing >= 1) ++spec_proc; }
        else              { ++bg_total;   if (r.processing >= 1) ++bg_proc;   }
        if (r.processing >= 1)
            ++with_proc;
        std::printf("%3d  %4s  %4d  %4d  %5d  %6s  %s\n",
                    idx++, r.specialist ? "SPEC" : "bg",
                    r.processing, r.extraction, r.other,
                    r.is_player ? "<<<" : "", r.name.c_str());
    }

    // Ben, 2026-08-16: "we shouldn't be seeding such corporations as the default
    // one, which has no way of making money at all." A port and a military_base
    // both carry base_rate 0 — they produce NOTHING — so a corp holding only
    // those has no income source whatsoever. That is a different and worse
    // failure than "no processor": not a poor opening, a dead one.
    int spec_dead = 0;
    for (const corp_row& r : rows)
        if (r.specialist && r.processing == 0 && r.extraction == 0)
            ++spec_dead;

    std::printf("\n=== seed %u ===\n", seed);
    std::printf("  CANNOT PRODUCE AT ALL (no extraction, no processing): %d of %d specialists%s\n",
                spec_dead, spec_total, spec_dead ? "   <-- DEAD START" : "");
    std::printf("  SPECIALIST corps (the pool the player pick draws from): %2d, %2d with a processor\n",
                spec_total, spec_proc);
    std::printf("  background firms (BL-365, not currently selectable):    %2d, %2d with a processor\n",
                bg_total, bg_proc);
    for (const corp_row& r : rows)
        if (r.is_player)
            std::printf("  generator handed the player: %s [%s] — %d proc, %d extr, %d other\n",
                        r.name.c_str(), r.specialist ? "specialist" : "background",
                        r.processing, r.extraction, r.other);
    std::printf("  BL-435's premise needs spec_proc >= 1 while the player's own proc == 0.\n");
    return 0;
}

// --- BL-630: the seat sweep --------------------------------------------------
//
// `player_seed_sweep --seat  [n] [--fast]`  REPORTS the seat distribution.
// `player_seed_sweep --guard [n] [--fast]`  asserts what the seat must hold.
//
// One implementation, two verdicts, and the split is the same one this file has
// always drawn: the distribution is a DESIGN reading whose answer is arguable,
// so it prints and exits 0; the guard's rows are properties that are not
// arguable, so they fail loudly.
//
// WHY THIS MODE HAD TO REPLACE THE OLD ONE. The retired `--guard` asserted the
// properties a SELECTION SCREEN depended on — "every seed offers a choice of at
// least two", "the specialist pool stays small enough to list". The screen is
// gone (BL-630), so those rows guarded nothing. What replaces them are the
// shortlist's own properties, and above all the one the design leans hardest on:
// THE WEIGHTING IS A BIAS AND NEVER A SECOND GATE. A shortlisted pure-extraction
// corp on thin ground must stay drawable, only less often — S3 below is what
// makes that checkable rather than merely asserted in a comment.
//
// R3 IS MEASURED, NOT ASSERTED (CORPORATION_GENERATION.md: "the weights are a
// first cut, and what matters more than their values is that the sweep REPORTS
// the resulting distribution rather than asserting it against a target"). There
// is deliberately NO row here of the form "a processor is seated at least X% of
// the time". A bias is not a guarantee, and a harness that pretended otherwise
// would turn the first cut into a contract nobody chose.
//
// THE REAL SPAWN BY DEFAULT, unlike this file's older modes. The population
// weight reads the settlement pass's output, so a world with its pre-epoch
// year-tick sim switched off is a different quantity wearing the same name —
// the scope declaration `no_prehistory()` makes elsewhere in this file does not
// hold for this question. `--fast` is for iteration only and says so in its
// header line, exactly as spawn_solvency's does.

/// THE SETTLE IS THE APP'S, through one shared helper (BL-1030, 2026-09-17).
/// `run_app_validation_settle` (harness_params.hpp) is app::poll_worldgen's
/// validation run tick for tick, spectating included (BL-630: nobody is seated
/// through the settle, so every corp is scorer-driven). The local tick this
/// file used to run had drifted from the app in four ways at once — ticks
/// numbered from 1 rather than 0, `world::current_day_tick` written as the tick
/// where the app leaves it untouched, the tick rather than day 0 passed to
/// credit_arrived_convoys (and through it intercept_convoys), and no
/// run_firm_exits — and the world it settled was itself built without the
/// world-gen config, the works registry or the era band. The helper's comment
/// carries the app.cpp line for each.
///
/// The settle: phase 6's single validation run, after which the app seats the
/// player (ERAS.md § The opening position; app::poll_worldgen calls seat_player
/// when it closes). `app::validation_ticks`, through the helper's restatement.
/// NOT a longer history by choice: the subject is the seat the game draws, and
/// the one trailing window the draw reads (k_spawn_trailing_quarters, 8) fits
/// inside the settle whole. Re-read under BL-1008, 2026-09-16 — see THE SETTLE
/// RE-READ (taken on the pre-BL-1030 settle).
constexpr int k_settle_ticks = k_app_validation_ticks;

// THE SETTLE RE-READ (BL-1008, 2026-09-16) — TAKEN BEFORE BL-1020 re-cut the floor
// onto phase 6's static landscape score (merged the same day). The "WHAT MOVED"
// reasoning below describes the trailing-net floor BL-1020 retired; the settle
// length it re-reads (80 -> 12) is unchanged by that re-cut.
//
// (original note) — `--guard 3`, the shipped spawn,
// settle 80 -> 12. A reading, not a re-pin: no row was touched.
//
//   seed  80 ticks: short / balance / trail8 / seat    12 ticks: same columns
//   0     0 UNMET /   37 /  -7 / Borex-JorarHexis      0 UNMET /  406 /  -7 / Orban-SolaxAthix
//   1     3       / 1490 / 350 / OrbanXeris-TeryxDelur 3       / 1576 /  18 / PaxenJorax-Genan
//   2     0 UNMET /   46 /  -7 / Huth Extraction       0 UNMET /  259 /  -7 / IntelNexan
//
// NO GUARD ROW MOVED ON SUBSTANCE. At 12, S1-S5 PASS. At 80, the 3-seed run
// threw std::bad_alloc on seed 0 (a machine under memory pressure, the same
// minute the compiler ran out of heap) and read S1 FAIL; seed 0 re-run alone
// seated a specialist, and S3 over seeds 0-2 carries seed 1's 5.00 weight.
// WHAT MOVED: the seated corp on all three seeds, because both mechanisms read
// the trailing returns the settle filed — the fallback takes the highest
// trailing net, and the floor filters on it — and 12 quarters rank the field
// differently from 80. The floor-unmet split (2 of 3) and the processor share
// (3 of 3) held. Seat balances on the unmet seeds are higher (406 / 259 against
// 37 / 46) because 12 quarters have not yet drained the starting capital.
/// How many seeds get the two-independently-built-worlds treatment (S4).
/// The default; `--reproduce N` overrides it, so a sweep split across processes
/// (BL-1020 ran the sixteen curated seeds as three) does not pay it three times.
constexpr int k_reproduce_seeds  = 4;

struct seat_row
{
    uint32_t  seed          = 0;
    bool      threw         = false;
    /// BL-1044: corporations carrying is_player after the seat (world.hpp's
    /// invariant: exactly one).
    int       players       = 0;
    entity_id seated        = null_entity;
    bool      seated_is_specialist = false;
    bool      floor_unmet   = false;
    int       specialists   = 0;
    int       shortlisted   = 0;
    /// The seated corp's own facts.
    bool      seat_processor = false;
    float     seat_pop_share = 0.0f;
    float     seat_weight    = 0.0f;
    float     seat_balance   = 0.0f;
    float     seat_trailing  = 0.0f;
    /// The seated corp's static landscape score — what the floor gated on.
    double    seat_landscape = 0.0;
    /// The SHORTLIST's composition, so the distribution can be read against what
    /// was actually on offer rather than against the whole specialist set.
    int       shortlisted_with_proc = 0;
    int       shortlisted_near_pop  = 0;   ///< population_share > 0.
    /// Shortlisted corps whose settle closed at a balance <= 0, or whose trailing
    /// net is negative — the two facts the RETIRED floor gated on, counted so the
    /// sweep shows what moving the gate onto the static score let through
    /// (BL-1020). Information, never a verdict.
    int       shortlisted_insolvent = 0;
    int       shortlisted_trail_neg = 0;
    /// Specialists the RETIRED floor would have passed — solvent AND trailing
    /// net >= 0, the exact test seat_player_corporation applied before BL-1020 —
    /// over the same settled world. The before-and-after of the gate in one
    /// run: the settle does not depend on the seat, so this IS the old shortlist.
    int       retired_floor_passed  = 0;
    /// The smallest weight any shortlisted corp carried, over this seed. S3's
    /// input: it must never reach zero, or the bias has become a gate.
    float     min_shortlist_weight  = 0.0f;
    /// A second, independently built world on the same seed seated the same corp.
    /// Only sampled over the first `k_reproduce_seeds`.
    bool      reproduced        = false;
    bool      reproduce_checked = false;
};

// --- BL-1031: the world-bytes pin --------------------------------------------
//
// `player_seed_sweep --digest       [--seeds a,b,c]`  PRINTS four digests per seed.
// `player_seed_sweep --digest-check [--seeds a,b,c]`  RECOMPUTES them and FAILS
//                                                     (exit 1) on any row that
//                                                     differs from the pin below.
//
// WHY (Sprint 44). The charter-budget seam must leave a world with an EMPTY
// budget byte for byte where it was, proven by a check rather than a re-bless.
// Nothing here could prove that: world_determinism and determinism_harness never
// call the landscape search; landscape_search_harness R2/R3 and S4 above are
// same-binary A/A (two builds in ONE process agree with each other, which a
// change to the code moves in lockstep); and `state_hash` cannot see a
// building's tile, type or assets. A pin taken on the tree BEFORE the seam and
// compared on the tree after it is the check that sees both sides OF world/*.
//
// WHAT IT DOES NOT SEE (cold review, 2026-09-17). Every digest is computed
// through harness_params.hpp's hand-kept copy of app.cpp's new-game path, not
// through app.cpp. A change to app.cpp that the copy does not mirror (or a copy
// edit that cancels a world change) passes this check. So a change that touches
// app::start_new_game_prelude or poll_worldgen's validation run is reviewed
// together with the copy, diff against diff; the pin covers world/* only.
//
// FOUR DIGESTS, one per app phase, so a failing row names WHERE the world moved:
//   D_search  the walk — the winner candidate and every term of its score, the
//             evaluation and acceptance counts, and every path step's round,
//             axis, proposal, full score and taken flag; plus the seed
//             candidate, its score and the per-axis acceptance counts. NOT
//             `round_ms`: that is wall time, and a digest over it would fail on
//             a busy machine.
//   D_land    write_world_snapshot's bytes the moment the landscape is applied —
//             build_app_start_world returns with the winner laid and the second
//             recipe pass run (app.cpp:1092), before any validation tick.
//   D_settle  the snapshot bytes after the validation run, then `state_hash`
//             (at `current_day_tick`, the tick the app's verify API hashes at).
//   D_seat    the seat — the seated corp, the floor flag, the specialist and
//             shortlist counts, and every ranked candidate's every field (corp,
//             static landscape score, trailing net, weight, the shortlist flag
//             and the rest) — then the snapshot bytes after the seat.
//
// FNV-1a 64 over RAW bytes, floats and doubles included, so a digest moves on a
// last-bit change a printed `%.4f` would hide. Records are hashed FIELD BY FIELD,
// never as a block, so struct padding cannot enter a digest (and `scalar`
// refuses anything that is not a number or an enum). The hasher and the
// snapshot/settle recipe live in world_digest.hpp (BL-1034), shared with
// world_copy_determinism so both instruments hash a world the same way.
//
// A PIN IS A CONTRACT (src/world/CLAUDE.md). A failing row is a finding to report
// with its cause; it is never re-pinned by the change that moved it.

void hash_candidate(fnv1a64& f, const landscape_candidate& c)
{
    f.scalar(c.corporation_count);
    f.scalar(c.placement_seed);
    f.scalar(c.road_tier);
}

/// Every term of a landscape score, per-market readings first.
void hash_score(fnv1a64& f, const landscape_score& s)
{
    f.count(s.markets.size());
    for (const market_score& m : s.markets)
    {
        f.scalar(m.market);
        f.scalar(m.body);
        f.scalar(m.completeness);
        f.scalar(m.actual);
        f.scalar(m.actual_closed);
        f.scalar(m.extractors);
        f.scalar(m.processors);
        f.scalar(m.balanced);
        f.scalar(m.glutted);
        f.scalar(m.starved);
        f.scalar(m.rated);
        f.scalar(m.balance);
        f.scalar(m.reach);
    }
    f.scalar(s.mean_completeness);
    f.scalar(s.mean_actual);
    f.scalar(s.mean_balance);
    f.scalar(s.mean_reach);
    f.scalar(s.realisation);
    f.scalar(s.completeness_spread);
    f.scalar(s.balance_spread);
    f.scalar(s.reach_spread);
    f.scalar(s.spread);
    f.scalar(s.composite);
    f.scalar(s.market_count);
}

struct world_digests
{
    std::uint64_t search = 0;
    std::uint64_t land   = 0;
    std::uint64_t settle = 0;
    std::uint64_t seat   = 0;
    std::size_t   land_bytes   = 0;
    std::size_t   settle_bytes = 0;
    std::size_t   seat_bytes   = 0;
};

std::uint64_t digest_search(const landscape_search_result& r)
{
    fnv1a64 f;
    hash_candidate(f, r.winner);
    hash_score(f, r.winner_score);
    f.scalar(r.evaluations);
    f.scalar(r.accepted);
    f.count(r.path.size());
    for (const landscape_search_step& s : r.path)
    {
        f.scalar(s.round);
        f.scalar(s.axis);
        hash_candidate(f, s.proposal);
        hash_score(f, s.score);
        f.flag(s.accepted);
    }
    hash_candidate(f, r.seed_candidate);
    hash_score(f, r.seed_score);
    for (const int n : r.accepted_by_axis)
        f.scalar(n);
    return f.h;
}

/// The four BL-1031 digest seams, one function each, so every mode that takes a
/// digest hashes the same fields in the same order (BL-1033's cost mode takes
/// them on its `none` row to prove the world it measures is the shipped start).
void digest_at_land(const app_start_world& out, world_digests& dig)
{
    dig.search = digest_search(out.land.search);
    fnv1a64 f;
    dig.land_bytes = hash_snapshot(f, out.w);
    dig.land = f.h;
}

void digest_at_settle(const app_start_world& out, world_digests& dig)
{
    dig.settle = world_state_digest(out.w, &dig.settle_bytes);
}

void digest_at_seat(const app_start_world& out, const spawn_seat_result& res, world_digests& dig)
{
    fnv1a64 f;
    f.scalar(res.seated);
    f.flag(res.floor_unmet);
    f.scalar(res.major_count);
    f.scalar(res.shortlist_size);
    f.count(res.candidates.size());
    for (const spawn_seat_candidate& c : res.candidates)
    {
        f.scalar(c.nation);
        f.scalar(c.landscape);
        f.scalar(c.holdings_scored);
        f.flag(c.shortlisted);
        f.scalar(c.balance);
        f.flag(c.solvent);
        f.scalar(c.trailing_net);
        f.scalar(c.quarters_read);
        f.flag(c.has_processor);
        f.scalar(c.holdings);
        f.scalar(c.holdings_near_pop);
        f.scalar(c.population_share);
        f.scalar(c.weight);
    }
    dig.seat_bytes = hash_snapshot(f, out.w);
    dig.seat = f.h;
}

/// Build one world, settle it, seat it — the app's campaign start end to end.
/// Returns the seat result; @p out holds the world (and the registry, config
/// and search it was built from), because the caller needs both to describe
/// what was seated. With @p dig, the four BL-1031 digests are taken at the
/// seams between the phases; without it the path is exactly the seat sweep's.
spawn_seat_result build_and_seat(lua_state& lua, uint32_t seed, bool fast,
                                 app_start_world& out, world_digests* dig = nullptr,
                                 const harness_charter_input& charter = {},
                                 world_arc arc = world_arc::shipped, bool force_span = false)
{
    // BL-1044: the ARC names the world (harness_params.hpp): the shipped one,
    // `world_params{}`'s own since the span and the tier run by default, or the
    // legacy one the BL-1031 pins were taken on (span off, tier off).
    world_params p = fast ? no_prehistory(arc_params(arc)) : arc_params(arc);
    p.seed = seed;
    // BL-1042: `--charter-budget stockpile` runs the Industrialisation span on
    // whatever arc, so the shipped path's own stockpile budget has points in it
    // (on the legacy arc: span on, tier off — the world BL-1042/BL-1064 measured).
    if (force_span)
        p.industrialisation_span_enabled = true;
    // app::begin_new_game + app::start_new_game_prelude: config and works, the
    // world, setup_world's writes, load_economy with its era band, the
    // landscape-search WINNER (not the seed candidate — BL-979) and the second
    // recipe pass (BL-1030; harness_params.hpp). `charter` is none unless a
    // digest run asked for a budget (BL-1032); none is the app's own call.
    build_app_start_world(lua, p, out, charter);
    if (dig != nullptr)
        digest_at_land(out, *dig);
    // app::poll_worldgen's validation run (BL-1030; harness_params.hpp).
    run_app_validation_settle(out.w, out.reg);
    if (dig != nullptr)
        digest_at_settle(out, *dig);
    // app::seat_player (app.cpp:933): the seat on the WINNER'S STATIC SCORE
    // (BL-1020) — the one the app keeps as `m_landscape_winner_score`.
    spawn_seat_result res = seat_player_corporation(out.w, p.seed, out.land.search.winner_score);
    if (dig != nullptr)
        digest_at_seat(out, res, *dig);
    return res;
}

/// One pinned row.
struct world_digest_pin
{
    std::uint32_t seed;
    std::uint64_t search, land, settle, seat;
};

// THE LEGACY ARC IS RETIRED (Ben, 2026-10-26, at sprint 57's re-bless, BL-1408).
// Its table pinned the pre-BL-1044 world (span off, tier off). Since BL-1404
// retired the legacy roster that world charters nothing and seats nobody, so
// every row failed the one-player invariant whatever its digests read. The
// table, its `--arc legacy` mode and the charter-budget instruments checked
// against it went together; the last legacy rows are in git history (they held
// 16/16 on 95796940). The digest modes check the shipped arc only.

// THE SHIPPED ARC'S PINS (BL-1044) — the same sixteen library worlds on the
// world the player is handed since BL-1044: the Industrialisation span and BL-1037's
// tier on, the charter web bought from the world's own stockpile at the ruled
// prices as they stood when the table was taken (divisor 650, two firm charters a
// specialist; NR-910, NR-914 — the charter pin is 44 since Ben's 2026-10-03 ruling,
// option a, and the price reads the centre's trade reach, BL-1168).
//
// PROVENANCE. Taken 2026-09-22 by `player_seed_sweep --digest` (shipped arc,
// the library seeds, 3383 s), re-bless authorised by Ben at BL-1044's Gate 2,
// on a build of 9810fc62 (src/ as of the 650 pin). Every row seated exactly one
// player and none fell back. TOOLCHAIN: MSVC cl
// 14.44.35207, Windows SDK 10.0.26100.0, Release /O2 /MD /DNDEBUG via
// `bash tools/verify/build_lua_harness.sh player_seed_sweep`.
//
// NEVER RE-PINNED by the change a pin exists to check.
//
// RE-PINNED 2026-09-25 (Ben, sprint 47's one re-bless, authorised in principle
// 2026-09-24): taken by player_seed_sweep --digest --seeds
// 46,28,11,31,40,12,37,13,41,43,32,10,25,38,9,0 on a build of the final
// sprint-47 tree (d6558647, the riders merged; exe built 10:22), same
// toolchain. Every row seated exactly one player and none fell back. THE
// MOVERS, attributed by row comparison on 2026-09-25 (the pins were stale
// since sprint 46, so a FAIL count attributed nothing): the tariff posture
// derived per nation at the Industrialisation fold (BL-1102) moves every seed
// from D_land on; the purchase verb (BL-1096) moves D_search on seeds 13, 25,
// 31, 32 and 46 (a province bought or a sea leg walked before the search); the
// realm-to-nation name inheritance (BL-1089) and the firms' dated origins
// (BL-1099) move the seat and settle digests; the riders then moved D_land and
// D_seat on fifteen seeds (all but 32) and D_settle on all sixteen, D_search
// on none -- BL-1082 folds the seat into the state hash and BL-1049 carries
// the civilisation and creed tables across the 1200 resume (a pre-rider
// reading of 894e736e is superseded). BL-1083's per-span seeds and BL-1085's
// settle promotion moved nothing (the G+C-only tree read row-identical to the
// pre-sprint tree). The 2026-09-22 values are one commit back in git history.
//
// RE-PINNED 2026-10-03 (sprint 48's one re-bless; PREPARED for Ben's
// authorisation, docs/development/drafts/sprint-48-rebless.md carries the
// shape, the old -> new rows and every named cause): taken by
// player_seed_sweep --digest-check --seeds 46,28,11,31,40,12,37,13 and
// 41,43,32,10,25,38,9,0 on a build of main a899bb2a, same toolchain. Every row
// seated exactly one player and none fell back. All sixteen rows moved from
// D_search on: sprint 48 rebuilt the settled world (one centre a region, a
// province its centre's ground, markets folded to ~30 a world, the works and
// the urbanisation stream, rivals armed, the sea chain and the fleet rule),
// so no row could hold. The 2026-09-25 values are one commit back in git
// history.
// RE-PINNED 2026-10-04 (sprint 48's second re-bless; PREPARED for Ben's
// authorisation, docs/development/drafts/sprint-48-rebless-2.md carries the
// shape, the old -> new rows and every named cause): taken by
// player_seed_sweep --digest-check over the sixteen library seeds on a build of
// main 9171c2ef, same toolchain. Every row seated exactly one player and none
// fell back. All sixteen rows moved. Attributed by the same check on a build of
// every intermediate main: the sea-lane trunks (314e972b) move twelve rows from
// D_search; the bridge cap (5c18bf8c), the charter priced by reach (BL-1168)
// and the crowding brake at K = 1000 (BL-1169) each move all sixteen from
// D_search; far trade (BL-1171) twelve from D_search; the fair-price army and
// working capital (BL-1172/1173) all sixteen from D_land, never D_search. The
// curved roads and BL-1169 merged off (K = 0) move nothing. The 2026-10-03
// values are one commit back in git history.
// RE-PINNED 2026-10-07 (sprint 49's one re-bless; PREPARED for Ben's
// authorisation, docs/development/drafts/sprint-49-rebless.md carries the
// shape, the old -> new rows and every named cause): taken by
// player_seed_sweep --digest-check over the sixteen library seeds on a build
// of main c77f2d5a, same toolchain. Every row seated exactly one player and
// none fell back. All sixteen rows moved from D_search on. D_search: the lake
// size cap (BL-1200) alone, by rebless_shape_probe on every intermediate main
// (no other merge moves a generation reading). D_land on: the landscape and
// settle movers named in the draft -- chain-feasible placement (BL-1185/1188),
// build only what runs (BL-1187), gap firms dig (BL-1197), the density ceiling
// per good served (BL-1204: 120 -> 172 firms a world), households consume
// (BL-1196/1163/1179), shelf k = 1 (BL-1209), the seat's clean slate
// (BL-1206), no unobtainable sites (BL-1183 C1). The 2026-10-04 values are one
// commit back in git history.
// RE-PINNED 2026-10-10 (sprint 50's one re-bless, with the shelf economy and
// trade; Ben's go 2026-10-10, PREPARED for his authorisation against the shape
// in docs/development/drafts/sprint-50-shelf-rebless.md, which carries the old ->
// new rows and every named cause): taken by player_seed_sweep --digest
// over the sixteen library seeds on a build of c8752b8a (claude/shelf-economy-
// trade-42f8f4), same toolchain. Every row seated exactly one player. All
// sixteen rows moved from D_search on. Generation through the spans is
// unchanged (rebless_shape_probe: every span counter, region, centre and market
// identical to sprint 49's tree); road length -3% from no parallel roads
// (BL-1252). D_search on carries the landscape search's economy, so every
// campaign-economy mover reaches it: sprint 50's supply-judged plants (BL-1217
// D5/D6, R1-R3; BL-1227, BL-1233, BL-1234, BL-1235), power per grid
// (BL-1230/1232), the lane follows its legs (BL-1195), and the shelf economy
// and trade (BL-1265..1270, the rulings of 2026-10-10, the rival Marketplace
// scored as any build). The 2026-10-07 values are one commit back in git
// history.
// RE-PINNED 2026-10-23 (the v0.2.0 re-bless, BL-1338 (digest pins stale); Ben
// authorised it in principle 2026-10-17 and gave the go 2026-10-23 against the
// shape in docs/development/drafts/v0.2.0-rebless.md, which with
// docs/development/drafts/sprint-56-digest-attribution.md names every mover since
// the 2026-10-10 pins): taken by player_seed_sweep --digest over the
// sixteen library seeds on a build of main bd33e496, same toolchain. Every row
// seated exactly one player. Every row moved from D_search on: sprints 53-56
// (sprint 56 attributed 24 movers to aa3c6304) and sprint 55's 13 - roads as
// edges and bridges (BL-1340, BL-1376, BL-1347/1348/1357), market attraction
// (BL-1346), the sprint 56 merge, and the logistics arc (BL-1360, BL-1356,
// BL-1395, BL-1396, BL-1397, BL-1361, BL-1398, BL-1367). None unexplained. The
// 2026-10-10 values are one commit back in git history.
// RE-PINNED 2026-10-26 (sprint 57's one re-bless, BL-1408; PREPARED for Ben's
// go against the shape in this commit's message, which names every mover):
// taken by player_seed_sweep --digest-check over the sixteen library seeds on a
// build of main 71e32545, same toolchain. Every row seated exactly one player.
// Every row moved all four digests from D_search on. The pins held 16/16 on
// 95796940 (v0.2.0). Movers, attributed by rebless_shape_probe on 23 cumulative
// first-parent checkpoints: corporations retired and the fold to ground
// (BL-1399..1407) with the opening stock and network upkeep fixes (c404a607,
// 6cd4e37e); roads-only network and site joins (69765e67, 37b22f26), bridges
// (2967c7cf, 483fc8ab), port links (3c402af2); construction in days and
// payment (b3409c31, c7e2b818, NR-1073); port lanes (bde425bc, 6d290d3c);
// islet cession and speck capitals (16e0863c, b413e666); infrastructure at
// full workforce, capitals on cities, stacked hubs (bdb1c851); industry
// placement (1fd96aff, 39e90e8a); one site per tile and the cost revert
// (ceda24be); the stack debuff retired (cb5ab843); colonial ports (1b069ee1,
// 2cd73bd8); the seat refund credits-only (910e6da3); rail fade 8 -> 20
// (NR-1056, no shape field moved). The span counters are identical on all 16
// seeds. The 2026-10-23 values are one commit back in git history.
// RE-PINNED 2026-10-27 (BL-1421, soft hard resolver; Ben's go the same day,
// after the shape probe): taken by player_seed_sweep --digest-check over the
// sixteen library seeds on a build of main 9f68dcff, same toolchain. Every row
// seated exactly one player. D_search is unmoved on all 16; D_land, D_settle and
// D_seat moved. The mover is the v58 snapshot stream (a version byte and the unit
// combat-state section after the construction days), plus unit morale drifting
// toward supply out of contact; rebless_shape_probe reads every ROW and MIX line
// identical on all 16 seeds between e205c8f0 and 9f68dcff, and market_viability
// FULL is unchanged (G1 93.4, G1t50 86.6, G1b 3.7, G2 144.4, G3 100.0). The
// 2026-10-26 values are one commit back in git history.
// RE-PINNED 2026-10-28 (sprint 58's one re-bless, Ben's go "take the re-bless and
// cut the version"): taken by player_seed_sweep --digest over the sixteen library
// seeds on a build of main b3ae7ac6, same toolchain. Every row seated exactly one
// player. ALL FOUR digests moved, D_search included: the wave changed what
// generation builds. rebless_shape_probe, ab667a83 (before) vs b3ae7ac6 (after),
// 16-seed means: military bases 3.9 -> 37.0 (BL-1439, capital military base);
// sites under construction 64.1 -> 22.9, processing 101.8 -> 96.4, extraction
// 276.4 -> 280.1 (BL-1438, retire construction capacity; BL-1442's own-market
// ceiling rule); track 800 -> 696 and highway 2280 -> 2468 tiles (roads to the
// bases and sites); nation treasuries 301k -> 283k and the player's balance
// 21.3k -> 17.6k (base upkeep, faster building); cities 273 -> 282 and villages
// 263 -> 256 (unattributed; centre population +0.2%). Unmoved: provinces,
// markets, population, unit counts, every era's battles, conquests and treaties.
// Fronts, tile contact and the snapshot stream (v59..v63) move D_land onward.
// market_viability FULL at close: G1 93.3, G1t50 79.8 (FAIL, carried as BL-1442),
// G1b 2.8, G2 191.0, G3 100.0. The 2026-10-27 values are one commit back in git
// history.
// RE-PINNED 2026-10-28 (sprint 59's one re-bless, at the v0.2.3 cut; Ben's go
// "close sprint 59 and cut a new version release"): taken by player_seed_sweep
// --digest over the sixteen library seeds on a build of main 50a55097, same
// toolchain. Every row seated exactly one player. D_search is unmoved on all 16;
// D_land, D_settle and D_seat moved. The only mover is the snapshot stream: v64's
// unit-designs section (BL-1434, unit designs), empty on a base-kit world, and its
// version byte. rebless_shape_probe reads every ROW and MIX line identical on all
// 16 seeds between 1f46bfce (v0.2.2) and 50a55097. The 2026-10-28 v0.2.2 values
// are one commit back in git history.
// RE-PINNED 2026-10-30 (sprint 60's one re-bless, at the v0.2.4 cut; Ben's go "Yes, if the
// probe explains it"): taken by player_seed_sweep --digest over the sixteen library seeds on
// a build of main 81daeec5, same toolchain. D_search is unmoved on all 16; D_land, D_settle and
// D_seat moved. rebless_shape_probe, v0.2.3 against main, names every mover: the opening state
// sized to the chest (extraction 280 -> 247, processing 96 -> 73 mean), bases cut like any
// building (37 -> 18.6), the settle building only from surplus (under construction 23 -> 9),
// treasuries up by the cut's refunds, the garrison repost (+18 player units) and the seeding
// laid toward garrison posts (track -4, lanes +5), and settle growth on the changed supply
// (villages, towns, cities shift; centres and population unchanged). Saves v65-v67 move the
// stream. The 2026-10-28 v0.2.3 values are one commit back in git history.
// RE-PINNED 2026-11-01 (sprint 61's one re-bless; Ben's go "Yes, re-pin"): taken by
// player_seed_sweep --digest over the sixteen library seeds on a build of main 8702d8d3,
// same toolchain. D_search is unmoved on all 16; D_land, D_settle and D_seat moved.
// rebless_shape_probe, b3fc19a6 against main: seven seeds (0, 9, 11, 25, 28, 31, 41) read
// every ROW identical; on the rest lanes 10964 -> 10688 tiles, ports 152 -> 146 and
// Logistic Point hubs 438 -> 444 (the port and lane fixes, BL-1420; the road steer that
// replaces bridging ports, ddf59e2a), treasuries -0.3%. Three named movers, bisected to
// ddf59e2a alone: seed 32 seats a different nation (one far hub trims the old seat's draw
// weight 5.000 -> 4.957 with the cursor 0.008 from a boundary; 800 -> 278 men); seed 13's
// 1250 -> 1200 men is the correct count (the old one leaked a raised opening unit, filed as
// BL-1471); seed 40's settle demotes one centre, not 29 (villages 233 -> 209, towns
// 273 -> 292, cities 185 -> 190). Wars, Alarm and embargo act in play, not before it;
// saves v68-v71 move the stream. The 2026-10-30 values are one commit back in git history.
// RE-PINNED 2026-11-02 (Ben, 2026-11-02: merge recruits and re-bless). player_seed_sweep
// --digest over the sixteen library seeds on main bc56c31e, same toolchain. D_search is
// unmoved on all 16; D_land, D_settle and D_seat moved on all 16. Mover: BL-1463 recruits.
// Save v72 adds the recruit section, so D_land moves with no behaviour change. In the settle
// a base carries no upkeep (the opening cut still prices it at its old upkeep, Ben,
// 2026-11-01), and the settle fills the pools from province centres. rebless_shape_probe,
// 2d6eba63 against bc56c31e: treasuries +2.1% (nation sum 291557 -> 297733, rival sum
// +2.2%, all 16 seeds), the saved base upkeep; buildings within 0.2 a seed (extraction
// 246.50 -> 246.31, processing 73.25 -> 73.44, bases 18.63 -> 18.56 on one seed), the path
// moving off the money; one seed's settle re-tiers centres (villages -3.1, cities +2.6 mean).
// The 2026-11-01 values are one commit back in git history.
// RE-PINNED 2026-11-02 (Ben, 2026-11-02: "Pass, re-pin", then "one re-pin" for both movers).
// player_seed_sweep --digest over the sixteen library seeds on main 9e11146f (the world of
// 61aaa8e7; the two later commits are docs and a new harness), same toolchain. D_search is
// unmoved on all 16; D_land, D_settle and D_seat moved on all 16. Two movers. BL-1472 (recruit
// header and tabs): ports make sea recruits from their province's people, save v73;
// rebless_shape_probe, 3fa6bf05 against 5af5af90: 12 seeds read every ROW identical, seeds 9,
// 25, 31 and 40 lose ~1k of centre population to the sea pools and three of them re-tier one
// centre, treasuries within 2 credits. BL-1422/BL-1423 (kit goods; refit and retreat): five
// recipes and save v74; the probe, 5af5af90 against 61aaa8e7, reads 15 seeds identical and
// seed 12 one credit lower. The snapshot stream (v73, v74) moves D_land onward on every seed.
// The first 2026-11-02 values are one commit back in git history.
// RE-PINNED 2026-11-03 (Ben, 2026-11-03: "Merge, Rich-core", the merge and its re-bless).
// player_seed_sweep --digest over the sixteen library seeds on main bbf6f80c (the world of
// 8dfe4985; the two later commits are docs), same toolchain. D_search is unmoved on all 16;
// D_land, D_settle and D_seat moved on all 16. Two movers. 8dfe4985 (grievance reachable:
// Trust weights doubled, half-life 18 ticks, NR-1129) acts in the settle's ticks: seed 0 at
// 3a241c53 reads the same D_land and a different D_settle and D_seat (0x60122CD685FFE2E0,
// 0x5E50E6CEECFDEB5A). BL-1473 (major opening kit) with Rich-core active - every major takes up its walk-placed
// plant, lays the fixed kit, caps its logistics and opens on 12,000 credits; the opening cut
// skips majors. rebless_shape_probe, 103efdb4 against 3a241c53 (sums over 16 seeds): extraction
// 3941 -> 4848, processing 1175 -> 1524, civic (bld_other) 0 -> 237, military 297 -> 343, ports
// 449 -> 365, logistics hubs 1505 -> 1483, decommissioned 34 -> 283 (the settle idles kit
// buildings); nation treasury sum +10.0%, p50 48063 -> 74196, player balance +41.5%; roads
// +0.7%; centres re-tier on most seeds (cities -163, towns +128). Every history count is
// unmoved. The probe is the kit alone; the Trust mover has no shape probe here (its own
// commit measured it on war_census). The 2026-11-02 values are one commit back in git history.
// RE-PINNED 2026-11-04 (Ben, 2026-11-04: "Re-pin both"). player_seed_sweep --digest over the
// sixteen library seeds on main eba4f3dc, same toolchain. D_search is unmoved on all 16; D_land,
// D_settle and D_seat moved on all 16. Two movers. 879ebbf7 (BL-1436, kit in the age tree:
// airframes resource 54, save v76) changes the snapshot stream, so D_land moves onward; the
// opening_parity census reads the same world at 879ebbf7 as before it (374 idled kit buildings,
// 511 of 578 kit processors running). eba4f3dc (BL-1473 R4, kit within reach: the logistics cap
// keeps kit-covering nodes first, then re-sites the kit buildings it strands). rebless_shape_probe,
// bbf6f80c against eba4f3dc (sums over 16 seeds): decommissioned 283 -> 126, extraction 4848 ->
// 4998, processing 1524 -> 1539, logistics hubs 1483 -> 1484; nation treasury sum +1.8%, player
// balance +2.3%; centres re-tier on a few seeds (cities -11), roads -1 tile. Every history count
// is unmoved. The 2026-11-03 values are one commit back in git history.
// RE-PINNED 2026-11-04 again (Ben, 2026-11-04: "Re-pin"). player_seed_sweep --digest over the
// sixteen library seeds on a clean tree at main 02e0ab9e (src as b2b2502b), same toolchain.
// D_search moved on 0, D_land on 0, D_settle on 16, D_seat on 16. One mover:
// b2b2502b (BL-1442, post-capacity starvation: the run reserve and the pending-supply forecast in
// the scorer). rebless_shape_probe, 56ecddde against b2b2502b: rows move on 6 of 16 seeds
// (0, 11, 13, 37, 40, 43), economy fields only - processing -0.4/seed mean (steel plants -0.5,
// the forecast vetoing glutting builds), extraction +0.3, nation treasury sum +26 (0.0%). Every
// geography, history, road, market and unit count is unmoved; on the other 10 seeds the change is
// below the probe's counts (placement and timing). The previous values are one commit back.
// RE-PINNED 2026-11-04 (Ben, 2026-11-04: "Re-pin and push"), the second that day. player_seed_sweep
// --digest over the sixteen library seeds on main 79c030ba, same toolchain. D_search is unmoved
// on all 16; D_land, D_settle and D_seat moved on all 16. One mover: 79c030ba - BL-1474 (major
// opening army: each major's units and military bases taken up, eight 50-man units posted as
// garrisons, the capital base laid fresh), BL-1487 (the kit shelves its processors' inputs for
// the idle reflex's window) and BL-1476 (the wizard default, no world effect). rebless_shape_probe,
// e733cde6 against 79c030ba (sums over 16 seeds): rival unit groups 1322 -> 1607, rival men
// -0.8%, player men 6837 -> 6400; decommissioned 126 -> 101, processing 1532 -> 1559; nation
// treasury sum +4.4%, player balance +9.3%; centres re-tier on a few seeds (villages -52, towns
// +29, cities +23), roads +30 tiles. Every history count is unmoved. The earlier 2026-11-04 values
// are one commit back in git history.
// RE-PINNED 2026-11-05 (Ben, 2026-11-05: "Re-pin"). player_seed_sweep --digest over the sixteen
// library seeds on a clean tree at main a6136a1a, same toolchain. D_search is unmoved on all 16;
// D_land, D_settle and D_seat moved on all 16. One mover: 286bd8b6 - BL-1470 (sentiment
// contributors: each sentiment row names its largest cause and a seeded row its war, world save
// v77) - seed 46 reads the old pins at 41ad4e7c and the new ones at 286bd8b6. BL-1486 (kit
// research worth), BL-1485 (power grid measure: generation reads every building nominally) and
// BL-1482 (earners keep running: campaign ticks only) move no digest. rebless_shape_probe,
// 40049237 against a6136a1a: every ROW and MIX line identical on all 16 seeds - the move is the
// snapshot's new field, not the world. The 2026-11-04 values are one commit back in git history.
// RE-PINNED 2026-11-05, the library re-curated (Ben, BL-1413: "Re-curate all 16"). The sixteen
// rows are docs/generation/seed_library.json's new seeds, minted by player_seed_sweep --digest on a
// clean tree at main f5cd40c9 with that library: no code moved, so seeds 0, 46, 31 and 13 read the
// values pinned above them at f5cd40c9 and the twelve others are new rows, not moved ones. The
// previous table (seeds 28, 11, 40, 12, 37, 41, 43, 32, 10, 25, 38, 9) is one commit back.
// RE-PINNED 2026-11-08 (sprint 63's one re-bless; Ben's go "Yes, re-pin"). player_seed_sweep
// --digest over the sixteen library seeds on main 6575f882, same toolchain. Every row seated
// exactly one player. D_search is unmoved on all 16; D_land, D_settle and D_seat moved on all 16.
// rebless_shape_probe, f5cd40c9 against 6575f882 (sums over 16 seeds; no row identical): player
// balance 399625 -> 72861 and nation treasury sum -31% (the flat 4,500 chest, BL-1497 opening
// cost curve); processing 1634 -> 1672 and under construction 135 -> 113 (the cost curve, build
// days scaled, the steel trade rulings BL-1545..1549 incl. LP by value); extraction 4792 ->
// 4777. Centres re-tier on 4 seeds (cities -187 net, seed 64 -154, seed 13 -34; centre total
// unchanged): the settle ladder on the changed household supply, bracketed by bisect to the
// money..rival lanes and the opening lane, none through the generation lane. Seed 7 one port
// and 16 lane tiles fewer, roads +1 tile on two seeds: the tile cap (BL-1500) and its capital
// slot fix, by inspection. Every history, firm, military-building and unit count is unmoved.
// The probe's default seed list was the pre-re-curation set and is the library's from here.
// The 2026-11-05 values are one commit back in git history.
// RE-PINNED 2026-11-13 (Ben, NR-1225, option C): the landscape search walks placement alone
// over THREE rounds (BL-1646, search placement only; finish_campaign_world.cpp). All 16 rows move
// on all four digests. Shape, summed over the 16 seeds, before -> now (rebless_shape_probe):
// road tracks 10841 -> 17966 and highways 34199 -> 29831, road total unchanged (the road-tier
// axis is gone, so no world takes the search's higher tier); processors 1989 -> 1964, firms
// 1738 -> 1725, logistics hubs 1529 -> 1558, decommissioned 255 -> 290, nation treasuries
// 3.96 M -> 3.92 M, cities 3198 -> 3165 and towns 4271 -> 4455 (settle re-tiers). The third
// round moves 6 of 16 worlds against two rounds. BL-1645's speedups were exact and move none.
// The 2026-11-12 values are one commit back in git history.
// RE-PINNED 2026-11-16 (Ben's go, BL-1651 majors hoard treasury, 7b3e2846): rival nations build
// uncapped, each pick re-asked against the same evaluation's earlier ones; a nation's new plant
// needs supply arriving at its own market; stacked processors eat a glut; nations trade.
// D_search and D_land unmoved on all 16; D_settle and D_seat moved; every row seats one player.
// Shape, 16-seed means, 224020d6 -> 7b3e2846 (rebless_shape_probe): extraction 304.6 -> 383.4,
// processing 122.8 -> 191.0, logistics hubs 97.4 -> 109.3, under construction 5.3 -> 34.6,
// decommissioned 18.1 -> 9.4 (the uncapped settle); cities 197.8 -> 215.2 and towns 278.4 ->
// 265.3 (settle re-tiers on the richer economy); player balance 4528 -> 4906, rival median
// 4031 -> 3842. Roads, markets, provinces, haulage and every history count move under 3%.
// market_viability quick: G1 87.6, G1t50 84.2, G1b 3.9, G2 143.4, G3 100.0.
// The 2026-11-13 values are one commit back in git history.
// RE-PINNED 2026-11-18 (Ben's go), two movers since the 2026-11-16 pin. (1) BL-1637 (launch
// boost, 763e603e): save format v95 -> v96 appends each pad's banked boost after a u32 count, so
// D_land, D_settle and D_seat move on all 16 with NO shape change (rebless_shape_probe output
// byte-identical, d88a223a vs 72fd519b). (2) NR-1238 (8a7bbd6a): BL-1551's arms exemption holds
// for arms slots only, so a kit slot its ground cannot hold stays unbuilt instead of standing as
// an idle Small Arms works; moves 12 of 16 (0, 13, 29, 46 had no leak). D_search unmoved.
// Shape, 16-seed sums, 72fd519b -> 8a7bbd6a: processing 3056 -> 2970 (small arms 166 -> 91,
// steel 665 -> 631, refined fuel 52 -> 32), under construction 553 -> 490, decommissioned
// 151 -> 132, nation treasury +0.9%, rival units +1.4%; everything else under 3%.
// market_viability full: G1 86.0 (passes), G1t50 81.1 (fails: arms works 6/282 running, other
// processors 88.9%), G1b 2.8, G2 132.3, G3 100.0. The 2026-11-16 values are one commit back.
// RE-PINNED 2026-11-19 (playtest lane D, war; re-pin authorised in the lane's brief): four
// movers since the 2026-11-18 pin, all on claude/playtest-lane-d-war-291d3d. BL-1713 (armies
// cost more: hire x2, upkeep x4 in both halves) is the shape mover; BL-1704 (raising ticks
// daily), BL-1707 (front push stays supplied) and BL-1706 (wars draw in allies, save v97) ride
// with it. D_search unmoved on all 16; D_land, D_settle and D_seat moved on all 16; every row
// seats one player. Shape, 16-seed sums, 231b180e -> d0100fe6 (rebless_shape_probe): rival
// units 102878 -> 81204 (-21%), unit groups 1348 -> 1256, nation treasuries 3.95 M -> 3.35 M
// (-15%), rival balance median 61652 -> 49039, rivals in the red 0 -> 5, player balance +6.7%;
// military buildings 300 -> 287, extraction -4.1%, logistics hubs -3.0%, cities +3.0%, towns
// -2.0%; roads, provinces and markets under 0.1%. The 2026-11-18 values are one commit back.
// RE-PINNED 2026-11-20 (the playtest merge; Ben's go "merge them onto main"): lanes A-F merged
// onto lane D's pin. Movers past that pin: BL-1710 (tile capacity doubled), BL-1708 (province
// names, save v98) and BL-1712 / BL-1720 (tech tree and Early Space trims, save v99); the UI
// lanes move none. All four digests moved on all 16 (D_search with the generation names); every
// row seats one player. Shape, 16-seed sums, af659223 -> the merge (rebless_shape_probe):
// extraction 5873 -> 6444 (+9.7%), under construction 504 -> 594, military buildings 287 -> 273,
// player balance -4.5%, rival units -1.8%, processing +1.7%; roads, markets, provinces,
// treasuries and every history count under 1.5%. The 2026-11-19 values are one commit back.
// RE-PINNED 2026-11-20, again (Ben: "Merge everything, renumber and apply BL-1678 work as
// complete"): BL-1678 (stocks are bought) merged on top, save v100. D_search unmoved;
// D_land, D_settle and D_seat moved on all 16; every row seats one player. Shape, 16-seed
// sums, before -> after BL-1678: rivals in the red 4 -> 148, rival balance median -22%,
// nation treasuries -15%, processing -13%, extraction -8.8%, under construction 594 -> 324,
// decommissioned 122 -> 174, rival units -6.5%, player balance -0.7% (NR-1261 asks Ben).
// RE-PINNED 2026-11-22 (playtest 2, lane I; BL-1731 (rail ends without station), Ben's
// option A "prune stubs"): finish_campaign_world now prunes rail no station serves, after the
// opening state cut (prune_rail_stubs, LOGISTICS.md § 4c "A line ends at a station"). It moves
// exactly the five seeds that carried such track - 0 (2 + 47 tiles), 46 (39), 31 (6 + 64),
// 2 (2 + 86), 54 (8 + 12) - on D_land, D_settle and D_seat; D_search unmoved, and the other
// eleven rows read unchanged (--digest-check). Every row seats one player.
// RE-PINNED 2026-11-22 (playtest 2 lane J, opening economy; Ben: "Re-pin on this shape").
// Four movers: BL-1733 (province ceiling tech raised: k cut by 30, research and ports, depots
// and stations raise it), BL-1734 (slower opening payback: maintenance x2, construction prices
// x2.65, a 2,000-credit opening), BL-1735 (opening kit follows profit) and BL-1736 (opening kit
// trimmed: four Rifle Infantry, one Arms Works). D_search unmoved on all 16; D_land, D_settle
// and D_seat moved on all 16; every row seats one player. Shape, 16-seed sums, 9cd5a699 -> the
// lane (rebless_shape_probe): rivals in the red 148 -> 173, nation treasuries -33%, processing
// -17%, decommissioned 174 -> 338 (doubled maintenance idles thin sites), rival units -33%,
// military buildings -19%, under construction -20%, player balance -53% (the 2,000 opening).
// market_viability quick: G1 93.6, G1t50 91.9, G1b 3.2, G2 160.1, G3 100.0 (all pass).
// The 2026-11-20 values are one commit back in git history.
// RE-PINNED 2026-11-22, the playtest-2 merge (Ben: "Merge and launch"): lanes G-K merged onto
// lane J's pin. Two movers past it: BL-1731 (rail ends without station) prunes stub track on
// J's re-kitted worlds - six seeds now (0, 46, 2, 54, 31, 63), lane I's five plus 63 - and BL-1737
// (army groups, save v101) adds its trailing section to every snapshot, so D_land, D_settle
// and D_seat move on all 16 by format alone. D_search unmoved; every row seats one player.
// The lane-J values are one commit back in git history.
// RE-PINNED 2026-11-25, the build queue (Ben, 2026-11-25; PRODUCTION.md § The build queue): save
// v102 appends the queue's section to every snapshot, so D_land, D_settle and D_seat move on all
// 16 by format alone. The same commit's urban cap (22 x2 = 44) moves no generated world: a run
// with the old cap gave these 16 rows digit for digit. D_search unmoved.
// The 2026-11-22 values are one commit back in git history.
// RE-PINNED 2026-11-25, centre promotion (Ben, 2026-11-25: "Yes, re-pin"; POPULATION.md § Promotion is
// a build): no centre promotes on its own, and rival nations promote and found Outposts by a Centre
// Works through the 36-tick settle, so D_settle and D_seat moved on all 16 by behaviour. D_search and
// D_land unmoved (generation untouched); every row seats one player.
// RE-PINNED 2026-11-25, labour in people (Ben, 2026-11-25: "Yes, re-pin"; POPULATION.md § The labour
// pool): a twentieth of a centre's people work, replacing the labour-by-scale table, so seeds 2, 17
// and 31 moved D_settle and D_seat by behaviour; the other 13 rows are unmoved.
// The build-queue values are one commit back in git history.
// RE-PINNED 2026-12-01 (Ben, 2026-12-01: "Re-pin now"), merged main 2213c262: three movers since
// the labour-in-people pin, attributed by rebless_shape_probe at four points. All four digests
// moved on all 16 (D_search at BL-1751); every row seats one player. Every history count,
// population, province, market and nation count is unmoved. (1) BL-1751 (building price rule):
// treasuries about -2/3, processing -19%, ports -19%, military buildings -12%. (2) 3969cdd5
// (imports at the ceiling, target-only mining, the repair line): treasuries a further -24% as
// import money leaves the world, rival units -27%, firms -11%, stone mines 32 -> 394 and timber
// camps 0 -> 382, rare-earth/spice/hide sites -> 0, cities -4.5% and villages +5.4% (inferred:
// farms -12% against ration plants +28% tighten the settle's food floor). (3) the combat and
// release merges: units exactly x20 with groups unchanged (BL-1748, 1000-man units), towns +3%
// and cities -2% (BL-1776 centre promotion, BL-1777 labour in people); the rest under 5%. Save
// v105 (the build queue after combat's v102..v104) moves every snapshot by format too.
// The labour-in-people values are one commit back in git history.
// RE-PINNED 2026-12-12 (Ben, 2026-12-12: "Yes, re-pin"), sprint 79 on
// claude/multiplayer-lobbies-nations-92c630 at 082d45d9b: player_seed_sweep --digest-check over the
// sixteen library seeds, same toolchain; every row seats one player. All four digests moved on all
// 16, D_search included - so the 2026-12-01 pins were stale before this branch (D_search does not
// read the snapshot stream). Movers are NOT attributed: no shape probe was run; the span covers
// every merge since main 2213c262 (the save bumps after v105, the sprint 74-78 work) plus this
// branch's v113 seat set, which by construction moves D_land, D_settle and D_seat by format only.
// The 2026-12-01 values are one commit back in git history.
// RE-PINNED 2026-12-14 (Ben, 2026-12-14: "Yes, re-pin"; NR-1411), sprint 80 on
// claude/multiplayer-lobbies-nations-92c630 at 0e7a244e2 plus NR-1412: player_seed_sweep --digest-check
// over the sixteen library seeds, same toolchain; every row seats one player. FORMAT ONLY: D_search
// matched its pin on all 16, and D_land, D_settle and D_seat moved on all 16 by the save bumps alone
// (v114 the seat views, v115 the rival-held seats, v116 the held seats' research queues, each an
// empty section outside a drop). Before NR-1412 the BL-1880 lane wrote the snapshot in the v113
// shape and got 16/16 PASS against the 2026-12-12 pins. The 2026-12-12 values are one commit back.
// RE-PINNED 2026-12-22 (Ben, 2026-12-22: "Re-bless the goldens"), main at 2a412b282:
// player_seed_sweep --digest-check over the sixteen library seeds, same toolchain; every row seats
// one player. The 2026-12-14 pins were stale before this re-pin: all 16 rows failed on every digest
// already at d9a7e0003. The shape probe over five trees names three movers:
//  1. Main since d9a7e0003 (the SHQ military stockpile, feed-before-hire, one SHQ per world, BL-1932
//     raw charters dig their raw): buildings about x2 (extraction +98%, processing +94%), rival units
//     x3, treasury p50 320 -> 1000, cities 124 -> 234, no rival ends negative.
//  2. Biome regions (3ad122e69, neighbours choose their biome together): the history reshapes -
//     empire conquests -39%, exploration conquests -63%, battles -30% to -45%, first contact by sea
//     x2.4, highways -24%, cities -30%, centre population -20%.
//  3. The terrain throughput bonus (BL-1958, TILES.md § Terrain as a throughput quantity): small -
//     player balance -3%, the building mix within a few percent; D_settle and D_seat move on all 16,
//     D_search on one.
// The 2026-12-14 values are one commit back.
// RE-PINNED 2026-12-31 (Ben, 2026-12-31: "Yes, re-bless"), main at 9f65d2563: player_seed_sweep
// --digest-check over the sixteen library seeds, same toolchain; every row seats one player. All
// four digests moved on all 16. The shape probe over three trees (dc9abd141, 0213b71fd, 9f65d2563),
// means per world, splits it:
//  1. The 2026-12-22 playtest work (d90b660da), nearly all of it: processing plants 216.5 -> 163.4
//     (steel 16.8 -> 4.7, silicon 12.3 -> 7.2, copper 40.9 -> 29.1, food 97.9 -> 72.3), mines and
//     farms 543 -> 493, sites building at the handoff 29.8 -> 7.8, oil-fired plants 12.9 -> 18.1,
//     the player's opening balance 1323 -> 1090. The likely causes, read from its diff and not
//     isolated: arms works run a quarter batch, so far less steel is wanted; every base price and
//     building margin is lower; sites build by the day. Cities, roads and people move under 3%.
//  2. The rival demand test, the pad saving and price ahead (BL-1979, BL-1980, BL-1981): processing
//     plants +3.4% (food +6%), nothing else over 1% bar small counts. Save v128 moves the snapshot.
// The 2026-12-22 values are one commit back.
const std::vector<world_digest_pin> k_shipped_digest_pins = {
    //  seed  D_search               D_land                 D_settle               D_seat
    {  0u, 0x9D8D23BE0A9781E1ull, 0xB8A2DD0B7004413Full, 0x4E817133C3B904B6ull, 0xEFF710C9134F8052ull },
    { 46u, 0x8CDD15B0BB78E38Dull, 0xC90EA4758FA34913ull, 0x61A94F44A90AEC38ull, 0x36BC791C8770F69Dull },
    {  7u, 0xF6620BC1A9817CDAull, 0xAF2F59F7095BB81Bull, 0x668BEB26FA65C2A6ull, 0x6EE8E5AE9436830Cull },
    {  3u, 0x427AEF3ABCCE856Aull, 0x4395B36EE3E2E2F0ull, 0xE6FC68A1ECA48410ull, 0x4B65BA2ED86CB15Aull },
    { 29u, 0xBEAC59C2579F1528ull, 0x05A2CFE917BBB9C2ull, 0x4C46E7D93F51DBE5ull, 0x7C8C9EC360EBFCECull },
    { 92u, 0xAD7B3570AA487989ull, 0x2DF49426FD14EF61ull, 0xE6D33A97342AC2D1ull, 0xE308756D543EF947ull },
    {  2u, 0x788888D58F98C0CFull, 0xFA29C5CC0E85BA7Aull, 0x463A7035E47EB9BFull, 0x5ECC541A89AA473Dull },
    { 54u, 0xF82F2FD0ACB596CFull, 0x0EE5CFDF1C5605ABull, 0x224E5E8FCC00E4F2ull, 0x7B38A08612CD327Aull },
    { 17u, 0xF7098C59D06A1B91ull, 0x6B49D663AB09D861ull, 0xA25195CCDE95AC31ull, 0xA496E87267AA924Full },
    { 27u, 0xDB987E199B168499ull, 0x65BEA37C0C99CE78ull, 0x4C08A599DDDA7C0Dull, 0x2C8F1C365BB9FE4Aull },
    { 31u, 0x37EDE8FCA9AE7EFDull, 0x729200095A10948Eull, 0xAF83424A73042505ull, 0x33604DA1D5742915ull },
    { 22u, 0x29B690B5A951A134ull, 0x7CB6C21CE2B87E1Bull, 0xB583C8F26951EB0Aull, 0x15B23455CACD1B67ull },
    { 13u, 0x87A3F5A5C9C2B30Eull, 0xC93132CE9CD681FEull, 0x1C37F3CC0C781502ull, 0x6975E56E9BDD31F0ull },
    { 64u, 0x9A2118291DAF546Eull, 0xC8BFFD2266CA0231ull, 0xA138B35B88F48117ull, 0x5693D12511313757ull },
    { 63u, 0x02E3FD2E97FA8647ull, 0xF316247669D47C83ull, 0x6EAAA765476FE3E8ull, 0xEAB80E076E2BB711ull },
    { 60u, 0x3DF68E98CF7D6860ull, 0xC62BA4115AAEE292ull, 0x0C438C418D115712ull, 0xC0AB8A29578AE31Dull },
};

const std::vector<world_digest_pin>& digest_pins()
{
    return k_shipped_digest_pins;
}

// --- BL-1032: the charter-budget seam, driven through the digest modes -------
//
// `--charter-budget none|empty|zero|synthetic` (default none) hands the search a
// budget; the digests are taken exactly as without one, so a row can be checked
// against the SAME pins:
//   none       no budget handed in — the shipped path (R1), which since BL-1042
//              builds the world's own stockpile budget; with the span off (every
//              pinned world) it is EMPTY, and a row whose stockpile holds a
//              point FAILS.
//   empty      an empty budget reaches the seam (R2).
//   zero       a budget of zero entries reaches the seam; the type drops them, so
//              it is the empty budget by construction (R2).
//   synthetic  SYNTHETIC TEST INPUT (harness_params.hpp): scale x the legacy
//              corporation count, measured on a legacy build of the same seed in
//              this process, over the non-razed centres by seeded weights (R4 —
//              the non-vacuity reading; its digests must NOT match the pins).
//   stockpile  BL-1042: the Industrialisation span ON, and NO budget handed in, so
//              the SHIPPED PATH's own stockpile budget (`build_stockpile_budget`
//              at `stockpile_charter_spend`, harness_params.hpp's mirror of
//              app.cpp) reaches the search and the apply. Its digests are
//              EXPECTED to differ from the pins (the span moves the world); a
//              row FAILS when the budget is empty (R7's non-vacuity) or when any
//              point is unaccounted for — the region stock must equal the spend
//              plus the charter reasons plus the stockpile's own reasons.
//   refused    the SAME synthetic budget — non-empty, and one that moves the
//              world when priced (see `synthetic`) — with the firm price ZEROED,
//              so `charter_spend_refusal` refuses it. A refusal mutates nothing
//              beyond today's world, so its digests MUST equal the pins, and the
//              search and the apply must both report the refusal.
// empty and zero pass the DEFAULT spend, whose prices are 0: a non-empty budget
// with those prices would be refused, so a PASS also shows the refusal never
// reads an empty budget.

enum class charter_mode { none, empty, zero, synthetic, refused, stockpile };

const char* charter_mode_name(charter_mode m)
{
    switch (m)
    {
    case charter_mode::none:      return "none";
    case charter_mode::empty:     return "empty";
    case charter_mode::zero:      return "zero";
    case charter_mode::synthetic: return "synthetic";
    case charter_mode::refused:   return "refused";
    case charter_mode::stockpile: return "stockpile";
    }
    return "?";
}

/// The ids the `zero` budget is built over. Every one carries 0 points, so the
/// budget drops them all; the range is wide enough to cover every centre id a
/// generated world hands out.
constexpr entity_id k_zero_budget_ids = 65536;

/// Squared, column-wrapped grid distance between two tiles, or -1 when either
/// cannot be resolved — the report's independent re-measure of "in the window".
long long charter_tile_d2(const world& w, entity_id a, entity_id b)
{
    const auto ta = w.tiles.find(a);
    const auto tb = w.tiles.find(b);
    if (ta == w.tiles.end() || tb == w.tiles.end() || ta->second.body != tb->second.body)
        return -1;
    const auto body = w.bodies.find(ta->second.body);
    const int gw = (body != w.bodies.end()) ? body->second.grid_width : 0;
    long long dx = std::abs(ta->second.grid_x - tb->second.grid_x);
    if (gw > 0 && dx > gw / 2)
        dx = gw - dx;
    const long long dy = ta->second.grid_y - tb->second.grid_y;
    return dx * dx + dy * dy;
}

/// Every charter's holdings re-measured to its centre — anchors and secondary
/// holdings, inside and outside @p radius — from the tiles the record kept.
struct charter_spill
{
    int anchor_in = 0, anchor_out = 0, second_in = 0, second_out = 0, unresolved = 0;
    long long far_d2 = 0;
};

void measure_charter_spill(const world& w, const charter_spend_report& rep, int radius,
                           charter_spill& spec_sp, charter_spill& firm_sp)
{
    const long long r2 = static_cast<long long>(radius) * radius;
    for (const charter_record& r : rep.charters)
    {
        charter_spill& s = r.specialist ? spec_sp : firm_sp;
        const auto ct = w.population_centre_tile.find(r.centre);
        for (std::size_t h = 0; h < r.holdings.size(); ++h)
        {
            const long long d2 = (ct != w.population_centre_tile.end())
                ? charter_tile_d2(w, r.holdings[h], ct->second) : -1;
            if (d2 < 0)
            {
                ++s.unresolved;
                continue;
            }
            s.far_d2 = std::max(s.far_d2, d2);
            const bool inside = d2 <= r2;
            if (h == 0)
                (inside ? s.anchor_in : s.anchor_out)++;
            else
                (inside ? s.second_in : s.second_out)++;
        }
    }
}

/// BL-1039 — "good:n" for every good with a firm, in resource order; "-" for none.
std::string firms_by_good_text(const std::vector<std::int32_t>& by_good)
{
    std::string out;
    for (std::size_t r = 0; r < by_good.size(); ++r)
        if (by_good[r] > 0)
        {
            if (!out.empty())
                out += ' ';
            out += resource_names::name_of(static_cast<resource_type>(r));
            out += ':';
            out += std::to_string(by_good[r]);
        }
    return out.empty() ? std::string("-") : out;
}

/// BL-1039 — the TURN'S READING for one body (square-root rule): how many goods
/// with demand hold no firm, and the spread (most - fewest) of firms over the
/// goods in the turn — G (construction capacity, once kept out of it, is
/// retired: BL-1438). The turn fills a firm
/// per good each pass, so where the ceiling binds the spread is small and every
/// good that stayed short holds firms. A reading, not a check: a good whose gap
/// closes early legitimately stops short of the others.
struct charter_turn_reading
{
    int goods_in_turn = 0, goods_without_firm = 0, fewest = 0, most = 0;
};

charter_turn_reading read_turn(const charter_body_record& b)
{
    charter_turn_reading t;
    bool first = true;
    for (const std::uint16_t g : b.goods)
    {
        const int n = g < b.firms_by_good.size() ? static_cast<int>(b.firms_by_good[g]) : 0;
        ++t.goods_in_turn;
        if (n == 0)
            ++t.goods_without_firm;
        t.fewest = first ? n : std::min(t.fewest, n);
        t.most   = first ? n : std::max(t.most, n);
        first = false;
    }
    return t;
}

/// BL-1039 — one line per body: the density rule the spend fixed before its walk
/// (B, G, B_ref, the per-good cap, the ceiling) and the firms it chartered, per good.
void print_charter_bodies(const charter_spend_report& rep, const char* indent)
{
    for (const charter_body_record& b : rep.bodies)
    {
        std::string goods;
        for (const std::uint16_t g : b.goods)
        {
            if (!goods.empty())
                goods += ',';
            goods += resource_names::name_of(static_cast<resource_type>(g));
        }
        std::printf("%sbody %u: B %lld pts on firms; G %d goods (demand, anchor-route inputs, producible) [%s]; B_ref %lld pts; per-good cap %d%s; "
                    "density ceiling %d%s; firms %d — by good: %s\n",
                    indent, b.body, static_cast<long long>(b.firm_points), b.goods_in_g,
                    goods.c_str(), static_cast<long long>(b.reference_points),
                    static_cast<int>(b.per_good_cap), b.per_good_cap < 0 ? " (none: lifted)" : "",
                    static_cast<int>(b.density_ceiling), b.density_ceiling == 0 ? " (none)" : "",
                    static_cast<int>(b.firms), firms_by_good_text(b.firms_by_good).c_str());
        if (rep.cap_rule == charter_cap_rule::sqrt_capital)
        {
            const charter_turn_reading t = read_turn(b);
            char share[128];
            if (b.even_share > 0)
                std::snprintf(share, sizeof share, "%d each, %d goods +1, reserved of the ceiling "
                              "(NR-905, NR-906)", static_cast<int>(b.even_share),
                              static_cast<int>(b.even_share_extra));
            else
                std::snprintf(share, sizeof share, "none (the ceiling does not bind)");
            std::printf("%s  the turn (G): %d goods, %d without a firm; "
                        "firms per good %d..%d; even share %s\n", indent, t.goods_in_turn,
                        t.goods_without_firm, t.fewest, t.most, share);
        }
    }
}

/// BL-1039 fix round — THE BALANCE, as a failing check on every budget row
/// (refused rows included). Empty when balanced; otherwise every clause that
/// broke. Re-derived from the INPUT and the records, not from the report's totals
/// alone:
///  * points budgeted = the budget's own total;
///  * points spent = the prices on the charter records;
///  * points unspent = the unspent rows summed BY REASON;
///  * budgeted = spent + unspent;
///  * PER CENTRE, the budget's points minus its charters' prices = its unspent rows.
std::string charter_balance_failure(const charter_budget& budget, const charter_spend_report& rep)
{
    std::string out;
    char buf[200];
    const auto add = [&](const char* s) { if (out.size() < 1200) { out += ' '; out += s; out += ';'; } };

    long long by_records = 0;
    std::map<entity_id, long long> left;
    for (const auto& [centre, pts] : budget.points())
        left[centre] = pts;
    // NR-913: a pooled remainder leaves its centre's books and enters the
    // receiving centre's; the pool moves points, it never makes or loses one.
    for (const charter_pool_transfer& t : rep.pool_transfers)
    {
        left[t.from] -= t.points;
        left[t.to]   += t.points;
        if (t.from == t.to || t.points <= 0 || budget.points().count(t.from) == 0
            || budget.points().count(t.to) == 0)
            add("a pool transfer is not between two budgeted centres, or moves nothing");
    }
    // BL-1283: a champion's fallback moves the champion centre's set-aside to
    // the centre that took the champion — points moved, never made or lost.
    for (const charter_pool_transfer& t : rep.champion_fallbacks)
    {
        left[t.from] -= t.points;
        left[t.to]   += t.points;
        if (t.from == t.to || t.points <= 0 || budget.points().count(t.from) == 0
            || budget.points().count(t.to) == 0)
            add("a champion fallback is not between two budgeted centres, or moves nothing");
    }
    for (const charter_record& r : rep.charters)
    {
        by_records += r.price;
        left[r.centre] -= r.price;
    }
    long long by_reason = 0;
    std::map<entity_id, long long> rows;
    for (const charter_unspent& u : rep.unspent)
    {
        by_reason += u.points;
        rows[u.centre] += u.points;
    }
    if (rep.points_budgeted != budget.total())
    {
        std::snprintf(buf, sizeof buf, "budgeted %lld, the budget totals %lld",
                      static_cast<long long>(rep.points_budgeted), static_cast<long long>(budget.total()));
        add(buf);
    }
    if (rep.points_spent != by_records)
    {
        std::snprintf(buf, sizeof buf, "spent %lld, the charters' prices sum to %lld",
                      static_cast<long long>(rep.points_spent), by_records);
        add(buf);
    }
    if (rep.points_unspent != by_reason)
    {
        std::snprintf(buf, sizeof buf, "unspent %lld, the reasons sum to %lld",
                      static_cast<long long>(rep.points_unspent), by_reason);
        add(buf);
    }
    if (budget.total() != by_records + by_reason)
    {
        std::snprintf(buf, sizeof buf, "the budget's %lld != %lld spent + %lld unspent by reason",
                      static_cast<long long>(budget.total()), by_records, by_reason);
        add(buf);
    }
    for (const auto& [centre, l] : left)
    {
        const long long r = rows.count(centre) ? rows[centre] : 0;
        if (l != r)
        {
            std::snprintf(buf, sizeof buf, "centre %u: budget minus its charters' prices %lld, its "
                          "unspent rows %lld", centre, l, r);
            add(buf);
        }
    }
    for (const auto& [centre, r] : rows)
        if (left.count(centre) == 0)
        {
            std::snprintf(buf, sizeof buf, "centre %u: %lld unspent points on a centre the budget "
                          "never named", centre, r);
            add(buf);
        }
    return out;
}

/// BL-1039 — the spend's rules, RE-DERIVED from the budget, the spend's prices,
/// the report's own records and the world, never read back from the numbers
/// under test alone:
///  * B per body: each nation-resolved centre's points net of the specialist
///    price where it affords one, in whole firm charters (Ben, 2026-09-18: B
///    and B_ref in the same units, points on FIRMS); B_ref = c x |G| x firm
///    price; the per-good cap by its DEFINITION as an integer inequality
///    (k^2 B_ref <= c^2 B < (k+1)^2 B_ref, or c when that k <= c), not by
///    calling the function that set it — and, on every square-root body with
///    demand, that the rule gives exactly c at B = B_ref (the ruling's anchor);
///  * firms per good re-tallied from the firm records (each record's good and
///    its anchor tile's body) against the body rows; no good past its cap, no
///    body past its ceiling or its guard.
/// The points balance is `charter_balance_failure`'s, a failing check on its own.
struct charter_rule_check
{
    bool        pass = true;
    std::string fail;
};

charter_rule_check check_charter_rules(const world& w, const charter_budget& budget,
                                       const charter_spend_report& rep,
                                       const charter_spend_params& spend)
{
    charter_rule_check out;
    const auto failed = [&](const std::string& why) {
        out.pass = false;
        if (out.fail.size() < 1200)
            out.fail += " " + why + ";";
    };
    char buf[256];

    // --- B, re-derived: points on FIRMS, net of the specialist price ---
    // BL-1168: every centre at its OWN reach price; B_ref at the world's.
    const long long fp = spend.firm_price_points;
    std::map<entity_id, long long> firm_points_by_body;
    std::map<entity_id, long long> firm_charters_by_body;
    // BL-1283 (one specialist per major), re-derived here rather than read from
    // the walk: only each nation's RICHEST AFFORDING centre (points descending,
    // ties to the lower centre id) sets the specialist price aside.
    std::set<entity_id> champion_centres;
    {
        std::vector<std::tuple<std::int32_t, entity_id, entity_id>> cands;   // (pts, centre, nation)
        for (const auto& [centre, pts] : budget.points())
        {
            const auto ct = w.population_centre_tile.find(centre);
            if (ct == w.population_centre_tile.end() || w.tiles.count(ct->second) == 0)
                continue;
            const auto own = w.tile_to_nation.find(ct->second);
            if (own == w.tile_to_nation.end() || w.nations.count(own->second) == 0)
                continue;
            cands.emplace_back(pts, centre, own->second);
        }
        std::sort(cands.begin(), cands.end(), [](const auto& a, const auto& b) {
            if (std::get<0>(a) != std::get<0>(b))
                return std::get<0>(a) > std::get<0>(b);
            return std::get<1>(a) < std::get<1>(b);
        });
        std::set<entity_id> nations_done;
        for (const auto& [pts, centre, nation] : cands)
            if (static_cast<long long>(pts) >= spend.specialist_price_of(centre)
                && nations_done.insert(nation).second)
                champion_centres.insert(centre);
    }
    for (const auto& [centre, pts] : budget.points())
    {
        const auto ct = w.population_centre_tile.find(centre);
        if (ct == w.population_centre_tile.end())
            continue;
        const auto t = w.tiles.find(ct->second);
        const auto own = w.tile_to_nation.find(ct->second);
        if (t == w.tiles.end() || own == w.tile_to_nation.end() || w.nations.count(own->second) == 0)
            continue;
        const long long cfp = spend.firm_price_of(centre);
        const long long csp = spend.specialist_price_of(centre);
        long long left = pts;
        if (left >= csp && champion_centres.count(centre) != 0)
            left -= csp;
        firm_points_by_body[t->second.body]   += cfp > 0 ? (left / cfp) * cfp : 0;
        firm_charters_by_body[t->second.body] += cfp > 0 ? left / cfp : 0;
    }
    if (firm_points_by_body.size() != rep.bodies.size())
    {
        std::snprintf(buf, sizeof buf, "%zu bodies hold nation-resolved budget, report has %zu",
                      firm_points_by_body.size(), rep.bodies.size());
        failed(buf);
    }

    // --- firms per good, re-tallied from the records ---
    std::map<entity_id, std::vector<std::int32_t>> tally;
    for (const charter_record& r : rep.charters)
    {
        if (r.specialist)
            continue;
        const auto t = w.tiles.find(r.anchor_tile);
        if (t == w.tiles.end() || r.good >= resource_count)
        {
            failed("a firm record with no anchor body or no good");
            continue;
        }
        auto& v = tally[t->second.body];
        v.resize(resource_count, 0);
        ++v[r.good];
    }

    const long long c = spend.per_resource_firm_cap;
    for (const charter_body_record& b : rep.bodies)
    {
        const auto cb = firm_points_by_body.find(b.body);
        if (cb == firm_points_by_body.end() || cb->second != b.firm_points)
        {
            std::snprintf(buf, sizeof buf, "body %u: B %lld, re-derived %lld", b.body,
                          static_cast<long long>(b.firm_points),
                          cb == firm_points_by_body.end() ? -1LL : cb->second);
            failed(buf);
        }
        const long long g = b.goods_in_g;
        if (g != static_cast<long long>(b.goods.size()))
            failed("goods_in_g disagrees with the goods list");
        const long long bref = g > 0 ? c * g * fp : 0;
        if (bref != b.reference_points)
        {
            std::snprintf(buf, sizeof buf, "body %u: B_ref %lld, c x |G| x fp = %lld", b.body,
                          static_cast<long long>(b.reference_points), bref);
            failed(buf);
        }
        // The per-good cap, by its definition.
        const long long k = b.per_good_cap;
        switch (spend.resource_cap_rule)
        {
        case charter_cap_rule::fixed:
            if (k != c) failed("fixed rule: per-good cap is not per_resource_firm_cap");
            break;
        case charter_cap_rule::lifted:
            if (k != -1) failed("lifted rule: a per-good cap is set");
            break;
        case charter_cap_rule::sqrt_capital:
        {
            // BL-1168: B in whole charters, each centre's at its own price —
            // c x charters / |G|, which is c B / (|G| fp) where one price holds.
            const long long B = firm_charters_by_body[b.body];
            if (B != b.firm_charters)
            {
                std::snprintf(buf, sizeof buf, "body %u: B %lld charters, re-derived %lld", b.body,
                              static_cast<long long>(b.firm_charters), B);
                failed(buf);
            }
            // k^2 B_ref <= c^2 B < (k+1)^2 B_ref, divided through by c |G| fp:
            // k^2 <= y < (k+1)^2 with y = floor(c B / (|G| fp)) — the same
            // inequality, exact for integers, but c^2 B itself can pass int64 on
            // a spend the refusal accepts (BL-1060). c x B cannot (the refusal
            // bounds it by the budget's total), nor can (k+1)^2 with k an int32.
            bool ok = true;
            if (g == 0 || B <= 0)
                ok = (k == c);
            else if (c > 0 && B > std::numeric_limits<long long>::max() / c)
                ok = false;   // c x B past int64: charter_spend_refusal should have refused it
            else
            {
                const long long y = (c * B) / g;
                if (k > c)
                    ok = k * k <= y && y < (k + 1) * (k + 1);
                else
                    ok = (k == c) && y < (c + 1) * (c + 1);
            }
            if (!ok)
            {
                std::snprintf(buf, sizeof buf, "body %u: per-good cap %lld is not max(c, floor(c "
                              "sqrt(B/B_ref))) for c %lld, B %lld, B_ref %lld", b.body, k, c, B, bref);
                failed(buf);
            }
            // THE ANCHOR (Ben, 2026-09-18): at the legacy firm spend the rule
            // gives the legacy cap, exactly, on this body's own G.
            if (g > 0 && charter_sqrt_per_good_cap(static_cast<std::int32_t>(c), bref,
                                                   static_cast<int>(g),
                                                   static_cast<std::int32_t>(fp)) != c)
            {
                std::snprintf(buf, sizeof buf, "body %u: cap(B_ref = %lld) is not c = %lld", b.body,
                              bref, c);
                failed(buf);
            }
            if (b.density_ceiling != charter_density_ceiling(spend, b.goods_in_g))
                failed("sqrt rule: the body's ceiling is not the spend's (fixed, or per good served)");
            break;
        }
        }
        if (spend.resource_cap_rule != charter_cap_rule::sqrt_capital && b.density_ceiling != 0)
            failed("a legacy rule carries a density ceiling");

        std::vector<std::int32_t> mine = tally.count(b.body) ? tally[b.body]
                                                             : std::vector<std::int32_t>(resource_count, 0);
        long long sum = 0;
        for (std::size_t r = 0; r < b.firms_by_good.size(); ++r)
        {
            sum += b.firms_by_good[r];
            if (r >= mine.size() || mine[r] != b.firms_by_good[r])
            {
                std::snprintf(buf, sizeof buf, "body %u: %s firms %d, records say %d", b.body,
                              resource_names::name_of(static_cast<resource_type>(r)).c_str(),
                              static_cast<int>(b.firms_by_good[r]),
                              r < mine.size() ? static_cast<int>(mine[r]) : -1);
                failed(buf);
            }
            if (k >= 0 && b.firms_by_good[r] > k)
            {
                std::snprintf(buf, sizeof buf, "body %u: %s holds %d firms, past its cap %lld", b.body,
                              resource_names::name_of(static_cast<resource_type>(r)).c_str(),
                              static_cast<int>(b.firms_by_good[r]), k);
                failed(buf);
            }
        }
        // THE EVEN SHARE (NR-905, NR-906), re-derived from the body's own row:
        // the ceiling binds when the body holds more firm charters than the
        // ceiling AND the turn's per-good caps sum past it; then ceiling / |turn|
        // each, the remainder one more to the first goods
        // of the turn. A share is a RESERVATION, not a cap, so a good may end
        // past it — only the per-good cap (above) bounds a good.
        if (spend.resource_cap_rule == charter_cap_rule::sqrt_capital)
        {
            const long long n_turn = static_cast<long long>(b.goods.size());
            const long long ceil_n = b.density_ceiling;
            const long long room   = ceil_n;
            // RE-POINTED for BL-1438 (construction capacity retired, Ben
            // 2026-10-27). BL-1060 round 4's check here was that the walk never
            // provisioned more construction yards than the places reserved for
            // them. Yards and their places are retired, so the reading that does
            // not come from the code under test is now: the walk charters NO firm
            // for construction capacity at all, and capacity is never in G.
            const std::size_t cap_good = static_cast<std::size_t>(resource_type::construction_capacity);
            const long long yards_built = cap_good < b.firms_by_good.size() ? b.firms_by_good[cap_good] : 0;
            const bool cap_in_g = std::find(b.goods.begin(), b.goods.end(),
                                            static_cast<std::uint16_t>(cap_good)) != b.goods.end();
            if (yards_built > 0 || cap_in_g)
            {
                std::snprintf(buf, sizeof buf,
                              "body %u: %lld construction-capacity firms chartered (in G: %d) — the "
                              "good is retired (BL-1438)", b.body, yards_built, cap_in_g ? 1 : 0);
                failed(buf);
            }
            // BL-1168: the body's charters, each centre's at its own price.
            const bool binds = n_turn > 0 && room >= n_turn && b.firm_charters > ceil_n
                            && n_turn * k > ceil_n;
            const long long want_share = binds ? room / n_turn : 0;
            const long long want_extra = binds ? room % n_turn : 0;
            if (b.even_share != want_share || b.even_share_extra != want_extra)
            {
                std::snprintf(buf, sizeof buf, "body %u: even share %d (+1 on %d), re-derived %lld "
                              "(+1 on %lld) from ceiling %lld", b.body,
                              static_cast<int>(b.even_share), static_cast<int>(b.even_share_extra),
                              want_share, want_extra, ceil_n);
                failed(buf);
            }
        }
        else if (b.even_share != 0 || b.even_share_extra != 0)
            failed("a legacy rule carries an even share");
        if (sum != b.firms)
            failed("firms by good do not sum to the body's firms");
        if (b.density_ceiling > 0 && b.firms > b.density_ceiling)
            failed("a body past its density ceiling");
        if (b.firms > spend.max_firms_per_body)
            failed("a body past its runaway guard");
    }
    return out;
}

void print_charter_report(const world& w, charter_mode mode, const charter_budget& budget,
                          const charter_spend_params& spend, const charter_spend_report& rep,
                          const landscape_search_result& search,
                          std::size_t legacy_specialists, std::size_t legacy_firms, double scale)
{
    if (budget.empty())
    {
        std::printf("      charter budget %s: EMPTY after construction (entries <= 0 dropped) -> "
                    "the legacy branch; prices unset (firm %d, specialist %d firm charters); "
                    "no report; search refused flag %s\n",
                    charter_mode_name(mode), spend.firm_price_points, spend.specialist_firm_charters,
                    search.charter_refused ? "SET (unexpected)" : "clear");
        return;
    }
    // `none` reaches here only on the shipped arc, where it IS the stockpile world.
    if (mode == charter_mode::stockpile || mode == charter_mode::none)
        std::printf("      charter budget stockpile — the Industrialisation stockpile (BL-1042): %lld "
                    "points over %zu carved centres; firm price %d, specialist %d firm charters "
                    "(= %lld points), window radius %d, province cap %s, cap rule %s (per-good cap "
                    "%d, density ceiling %d, guard %d) — the prices ruled (NR-910)\n",
                    static_cast<long long>(budget.total()), budget.points().size(),
                    spend.firm_price_points, spend.specialist_firm_charters,
                    static_cast<long long>(spend.specialist_price_points()), spend.window_radius,
                    spend.province_cap ? "on" : "off",
                    charter_cap_rule_name(spend.resource_cap_rule),
                    static_cast<int>(spend.per_resource_firm_cap),
                    static_cast<int>(spend.density_ceiling),
                    static_cast<int>(spend.max_firms_per_body));
    else  // the synthetic header, unchanged
    std::printf("      charter budget %s — SYNTHETIC TEST INPUT (seeded weights, never population): "
                "scale %.2f x 1x %zu legacy corporations (%zu specialists + %zu firms) = %lld points "
                "over %zu centres; firm price %d, specialist %d firm charters (= %lld points), "
                "window radius %d, province cap %s, resource cap %s (per-good cap %d, density "
                "ceiling %d, guard %d); specialist capital: today's draw\n",
                charter_mode_name(mode), scale, legacy_specialists + legacy_firms, legacy_specialists,
                legacy_firms, static_cast<long long>(budget.total()), budget.points().size(),
                spend.firm_price_points, spend.specialist_firm_charters,
                static_cast<long long>(spend.specialist_price_points()), spend.window_radius,
                spend.province_cap ? "on" : "off",
                spend.resource_cap_rule == charter_cap_rule::fixed    ? "on (fixed)"
                : spend.resource_cap_rule == charter_cap_rule::lifted ? "off (lifted)"
                                                                      : "sqrt_capital",
                static_cast<int>(spend.per_resource_firm_cap), static_cast<int>(spend.density_ceiling),
                static_cast<int>(spend.max_firms_per_body));
    {
        std::int32_t richest = 0;
        int affords = 0;
        const bool priced = charter_spend_refusal(budget, spend) == nullptr;
        for (const auto& kv : budget.points())
        {
            richest = std::max(richest, kv.second);
            if (priced && kv.second >= spend.specialist_price_of(kv.first))
                ++affords;
        }
        int non_razed = 0;
        for (const auto& kv : w.population_centres)
            if (!kv.second.razed)
                ++non_razed;
        if (priced)
            std::printf("      budget shape: %d non-razed centres in the world, %zu hold points; "
                        "richest centre %d points; %d centres afford a specialist\n",
                        non_razed, budget.points().size(), richest, affords);
        else
            std::printf("      budget shape: %d non-razed centres in the world, %zu hold points; "
                        "richest centre %d points; prices refused, so nothing is affordable\n",
                        non_razed, budget.points().size(), richest);
    }
    // BOTH halves of a refusal, read separately: the search's flag and the
    // apply's report. Either missing is a finding.
    std::printf("      search: %s%s%s (%d evaluations, %zu path steps)\n",
                search.charter_refused     ? "REFUSED — "
                : search.charter_fell_back ? "NO SPECIALIST affordable (NR-910)"
                                           : "budget world, placement walk",
                search.charter_refused ? search.charter_refusal.c_str() : "",
                (search.charter_refused || search.charter_fell_back) ? "; the no-budget search ran" : "",
                search.evaluations, search.path.size());
    if (rep.refused)
        std::printf("      apply: REFUSED — %s; the legacy calls ran, nothing chartered\n",
                    rep.refusal.c_str());
    else if (rep.fell_back)
        std::printf("      apply: FELL BACK — no centre a nation owns affords a specialist (NR-910); "
                    "the legacy calls ran, nothing chartered\n");
    else
        std::printf("      apply: spent (not refused)\n");

    const long long r2 = static_cast<long long>(spend.window_radius) * spend.window_radius;
    int spec_cw = 0, spec_rw = 0, spec_in = 0, firm_cw = 0, firm_rw = 0, firm_in = 0;
    std::vector<entity_id> centres_with_both;
    std::map<entity_id, std::pair<int, int>> in_window_by_centre;   // centre -> (specialists, firms)
    for (const charter_record& r : rep.charters)
    {
        const auto ct = w.population_centre_tile.find(r.centre);
        const long long d2 = (ct != w.population_centre_tile.end())
            ? charter_tile_d2(w, r.anchor_tile, ct->second) : -1;
        const bool inside = d2 >= 0 && d2 <= r2;
        if (r.specialist)
        {
            (r.rung == charter_rung::centre_window ? spec_cw : spec_rw)++;
            if (inside) { ++spec_in; ++in_window_by_centre[r.centre].first; }
        }
        else
        {
            (r.rung == charter_rung::centre_window ? firm_cw : firm_rw)++;
            if (inside) { ++firm_in; ++in_window_by_centre[r.centre].second; }
        }
    }
    int both = 0;
    for (const auto& [centre, n] : in_window_by_centre)
        if (n.first > 0 && n.second > 0)
            ++both;

    std::printf("      specialists %zu (rung centre_window %d, region_window %d; anchor re-measured "
                "inside radius %d of its centre: %d); player %u%s\n",
                rep.specialists.size(), spec_cw, spec_rw, spend.window_radius, spec_in,
                rep.player, rep.no_specialists ? " — no_specialists, nobody seated by the spend" : "");
    std::printf("      background firms %zu (rung centre_window %d, region_window %d; anchor "
                "re-measured inside radius: %d); centres holding a specialist AND a firm inside "
                "their window: %d\n",
                rep.firms.size(), firm_cw, firm_rw, firm_in, both);

    // HOLDING SPILL. The rungs bound the ANCHOR only; `place_starting_assets`
    // walks the secondary holdings outward from it across the whole nation. So
    // EVERY holding — anchor and secondary — is re-measured here to its centre on
    // the wrapped metric, from the tiles the record kept as placed (the world
    // printed here has settled, and a firm may since have exited).
    using spill = charter_spill;
    spill spec_sp, firm_sp;
    measure_charter_spill(w, rep, spend.window_radius, spec_sp, firm_sp);
    const auto print_spill = [&](const char* role, const spill& s) {
        std::printf("      %s holdings %d re-measured to their centre (radius %d): anchors %d inside / "
                    "%d outside; secondary %d inside / %d outside; unresolved %d; farthest %.2f tiles\n",
                    role, s.anchor_in + s.anchor_out + s.second_in + s.second_out + s.unresolved,
                    spend.window_radius, s.anchor_in, s.anchor_out, s.second_in, s.second_out,
                    s.unresolved, std::sqrt(static_cast<double>(s.far_d2)));
    };
    print_spill("specialist", spec_sp);
    print_spill("firm", firm_sp);
    std::printf("      ALL holdings: %d inside radius %d, %d outside (%d unresolved)\n",
                spec_sp.anchor_in + spec_sp.second_in + firm_sp.anchor_in + firm_sp.second_in,
                spend.window_radius,
                spec_sp.anchor_out + spec_sp.second_out + firm_sp.anchor_out + firm_sp.second_out,
                spec_sp.unresolved + firm_sp.unresolved);

    std::array<long long, charter_unspent_reason_count> pts{};
    std::array<int, charter_unspent_reason_count> ctr{};
    for (const charter_unspent& u : rep.unspent)
    {
        pts[static_cast<std::size_t>(u.reason)] += u.points;
        ++ctr[static_cast<std::size_t>(u.reason)];
    }
    const std::string unbalanced = charter_balance_failure(budget, rep);
    std::printf("      points: budgeted %lld = spent %lld + unspent %lld [%s%s]; unspent by reason:",
                static_cast<long long>(rep.points_budgeted), static_cast<long long>(rep.points_spent),
                static_cast<long long>(rep.points_unspent),
                unbalanced.empty() ? "balanced" : "UNBALANCED:", unbalanced.c_str());
    for (int r = 0; r < charter_unspent_reason_count; ++r)
        std::printf(" %s %lld (%d centres)%s",
                    charter_unspent_reason_name(static_cast<charter_unspent_reason>(r)),
                    pts[static_cast<std::size_t>(r)], ctr[static_cast<std::size_t>(r)],
                    r + 1 < charter_unspent_reason_count ? "," : "\n");
    if (!rep.refused)
        print_charter_bodies(rep, "      ");
}

/// BL-1042 — THE STOCKPILE'S ACCOUNT, as a failing check. Empty when every
/// point of the region stock is accounted for; otherwise each clause that broke.
/// Re-derived from the rows, never from the totals alone:
///  * the stockpile's own account closes (`stockpile_budget::balanced`);
///  * each region row closes (its points = its centres' shares + its reasons);
///  * the budget's points = what the charter report budgeted (when non-empty);
///  * the region stock = points spent + the charter's unspent reasons + the
///    stockpile's own reasons — "every point accounted for by spend or reason".
std::string stockpile_account_failure(const stockpile_budget& sb, const charter_spend_report& rep)
{
    std::string out;
    char buf[200];
    if (!sb.balanced())
    {
        std::snprintf(buf, sizeof buf, " stockpile %lld != %lld to centres + %lld unspent (budget %lld);",
                      static_cast<long long>(sb.points_total),
                      static_cast<long long>(sb.points_to_centres),
                      static_cast<long long>(sb.points_unspent()),
                      static_cast<long long>(sb.budget.total()));
        out += buf;
    }
    long long rows = 0;
    for (const stockpile_region_row& r : sb.regions)
    {
        long long u = 0;
        for (const std::int64_t v : r.unspent)
            u += v;
        rows += r.points;
        if (r.points != r.to_centres + u && out.size() < 1200)
        {
            std::snprintf(buf, sizeof buf, " region %d: %lld points, %lld to centres + %lld unspent;",
                          r.region, static_cast<long long>(r.points),
                          static_cast<long long>(r.to_centres), u);
            out += buf;
        }
    }
    if (!sb.rejected && rows != sb.points_total)
    {
        std::snprintf(buf, sizeof buf, " the region rows sum to %lld, the stockpile totals %lld;",
                      rows, static_cast<long long>(sb.points_total));
        out += buf;
    }
    if (!sb.budget.empty())
    {
        long long ch_unspent = 0;
        for (const charter_unspent& u : rep.unspent)
            ch_unspent += u.points;
        if (rep.points_budgeted != sb.budget.total())
        {
            std::snprintf(buf, sizeof buf, " the charter report budgeted %lld, the stockpile budget is %lld;",
                          static_cast<long long>(rep.points_budgeted),
                          static_cast<long long>(sb.budget.total()));
            out += buf;
        }
        if (sb.points_total != rep.points_spent + ch_unspent + sb.points_unspent())
        {
            std::snprintf(buf, sizeof buf, " stock %lld != spent %lld + charter unspent %lld + "
                          "stockpile unspent %lld;",
                          static_cast<long long>(sb.points_total),
                          static_cast<long long>(rep.points_spent), ch_unspent,
                          static_cast<long long>(sb.points_unspent()));
            out += buf;
        }
    }
    return out;
}

/// printf into a std::string — the account below is built as TEXT so a caller
/// that prints after its world is gone (the cost table's rows) can hold it.
void text_appendf(std::string& out, const char* fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    out += buf;
}

/// One block per row: the stock, where it went, and the whole account, as text.
/// @p indent leads every line (the nested region rows take two more spaces).
/// @p charged_firm_price is the price the spend actually CHARGED (BL-1064), and
/// @p derived says whether the row priced off the stock (a divisor row, or the
/// shipped path) or FIXED its own price — read from the row, never inferred by
/// comparing the two prices, which can coincide or (on a fault) differ.
std::string stockpile_account_text(const world& w, const stockpile_budget& sb,
                                   const charter_spend_report& rep, const char* indent,
                                   std::int32_t charged_firm_price, bool derived)
{
    std::string out;
    text_appendf(out, "%sstockpile (BL-1042): %lld points on %zu regions -> %lld to %zu centres",
                 indent, static_cast<long long>(sb.points_total), sb.regions.size(),
                 static_cast<long long>(sb.points_to_centres), sb.budget.points().size());
    for (int r = 0; r < stockpile_unspent_reason_count; ++r)
        text_appendf(out, ", %s %lld",
                     stockpile_unspent_reason_name(static_cast<stockpile_unspent_reason>(r)),
                     static_cast<long long>(sb.unspent[static_cast<std::size_t>(r)]));
    if (sb.rejected)
        text_appendf(out, "; REJECTED: %s", sb.rejection.c_str());
    else if (!sb.budget.empty())   // BL-1064: the price CHARGED, and where it came from
    {
        if (rep.fell_back)
            text_appendf(out, "; NO SPECIALIST affordable: the no-budget world (NR-910)");
        else if (rep.refused)
            text_appendf(out, "; spend REFUSED: %s", rep.refusal.c_str());
        if (derived)
            text_appendf(out, "; charged firm price %d, DERIVED (the stock / %lld = %d)",
                         static_cast<int>(charged_firm_price),
                         static_cast<long long>(sb.price_divisor),
                         static_cast<int>(sb.firm_price_points));
        else
            text_appendf(out, "; charged firm price %d, FIXED by the row (the stock / %lld "
                         "would derive %d)",
                         static_cast<int>(charged_firm_price),
                         static_cast<long long>(sb.price_divisor),
                         static_cast<int>(sb.firm_price_points));
    }
    out += "\n";
    if (sb.points_total == 0)
        return out;
    int founded = 0, dropped = 0;
    for (const stockpile_region_row& r : sb.regions)
    {
        founded += r.founded;
        dropped += r.dropped;
    }
    std::int32_t richest = 0;
    for (const auto& kv : sb.budget.points())
        richest = std::max(richest, kv.second);
    long long ch_unspent = 0;
    for (const charter_unspent& u : rep.unspent)
        ch_unspent += u.points;
    text_appendf(out, "%sstockpile slots: %d founded, %d dropped over the point-holding regions; "
                 "richest centre %d points\n", indent, founded, dropped, static_cast<int>(richest));
    // WHY a region holding points carved no centre (NR-901): per region, its
    // points, the part the treasury paid in (`industry_points_from_treasury`),
    // the towns history razed there (`centres_razed`) and what stands at the
    // epoch — so the cause is on the page, not inferred. `razed` rows lost
    // their towns to war; a `no_carved_centre` (residual) row is a finding.
    if (const settlement_state* ss = w.gen_settlement.get())
    {
        constexpr int k_max_rows = 40;
        int shown = 0, n = 0;
        for (const stockpile_region_row& r : sb.regions)
        {
            const std::int64_t razed =
                r.unspent[static_cast<std::size_t>(stockpile_unspent_reason::razed)];
            const std::int64_t resid =
                r.unspent[static_cast<std::size_t>(stockpile_unspent_reason::no_carved_centre)];
            if (razed == 0 && resid == 0)
                continue;
            ++n;
            if (shown >= k_max_rows)
                continue;
            ++shown;
            const region& rg = ss->regions[static_cast<std::size_t>(r.region)];
            text_appendf(out, "%s  region %5d %-16s points %10lld (from treasury %10lld) centres_razed %3d | "
                         "at the epoch: centres %d, urban %lld, population %lld\n",
                         indent, r.region, razed != 0 ? "razed" : "NO_CARVED_CENTRE",
                         static_cast<long long>(r.points),
                         static_cast<long long>(rg.industry_points_from_treasury),
                         rg.centres_razed, rg.centres, static_cast<long long>(rg.urban_population),
                         static_cast<long long>(rg.population));
        }
        if (n > shown)
            text_appendf(out, "%s  ... %d more such regions not printed\n", indent, n - shown);
    }
    text_appendf(out, "%sACCOUNT: stock %lld = spent %lld + charter unspent %lld + stockpile unspent %lld "
                 "(%s)\n",
                 indent, static_cast<long long>(sb.points_total),
                 static_cast<long long>(rep.points_spent),
                 ch_unspent, static_cast<long long>(sb.points_unspent()),
                 sb.points_total == rep.points_spent + ch_unspent + sb.points_unspent()
                     ? "closes" : "DOES NOT CLOSE");
    return out;
}

/// The digest modes' block, unchanged: the same text at its six-space indent.
void print_stockpile_account(const world& w, const stockpile_budget& sb,
                             const charter_spend_report& rep, std::int32_t charged_firm_price)
{
    // The digest modes run the shipped path, which always derives its price.
    std::fputs(stockpile_account_text(w, sb, rep, "      ", charged_firm_price, /*derived=*/true)
                   .c_str(), stdout);
}

int run_digest(const std::vector<uint32_t>& seeds, lua_state& lua, bool check,
               charter_mode mode = charter_mode::none, double charter_scale = 1.0,
               bool resource_cap = true)
{
    // The shipped arc only: the legacy arc retired (BL-1408, 2026-10-26).
    constexpr world_arc arc = world_arc::shipped;
    const std::vector<world_digest_pin>& pins = digest_pins();
    std::printf("player_seed_sweep %s — %zu seeds, the shipped spawn built, settled (%d ticks) "
                "and seated in app order (BL-1030)\n",
                check ? "--digest-check" : "--digest", seeds.size(), k_settle_ticks);
    std::printf("BL-1032. --charter-budget %s%s\n", charter_mode_name(mode),
                mode == charter_mode::none ? " (the shipped path: the world's own stockpile "
                                             "budget — empty only where the span is off)"
                : mode == charter_mode::synthetic
                    ? " — SYNTHETIC TEST INPUT; its digests are EXPECTED to differ from the pins"
                : mode == charter_mode::refused
                    ? " — the synthetic budget with a ZERO firm price: REFUSED, so the digests "
                      "must equal the pins"
                : mode == charter_mode::stockpile
                    ? " — the Industrialisation span ON and the shipped path's own stockpile budget "
                      "(BL-1042); its digests are EXPECTED to differ from the pins"
                    : " (an empty budget reaches the seam; the digests must equal the pins)");
    std::printf("BL-1044. The %s arc: the world the player is handed (the span and the tier on, "
                "the stockpile's charter web at the ruled prices)\n", world_arc_name(arc));
    std::printf("BL-1031. FNV-1a 64: D_search the walk; D_land the snapshot as the landscape "
                "lands; D_settle the snapshot + state_hash after the validation run; D_seat the "
                "seat + the snapshot after it. Every row also counts the corporations carrying "
                "is_player after the seat; other than exactly one FAILS the row (world.hpp).\n");
    if (check)
        std::printf("Checked against the %s arc's %zu pinned rows in this source. A differing row "
                    "FAILS and names its digest; it is never re-pinned by the change that moved it.\n",
                    world_arc_name(arc), pins.size());
    std::printf("\nseed  D_search          D_land            D_settle          D_seat            "
                "snapshot MB land/settle/seat  players%s\n", check ? "  verdict" : "");
    std::fflush(stdout);

    int failed = 0, threw = 0, passed = 0, unbalanced_rows = 0;
    std::vector<world_digests> got(seeds.size());
    std::vector<bool>          ok(seeds.size(), false);
    for (std::size_t i = 0; i < seeds.size(); ++i)
    {
        const uint32_t seed = seeds[i];
        // BL-1032's budget for this seed, and the report its winner leaves.
        charter_budget       budget;
        charter_spend_report report;
        harness_charter_input charter;
        std::size_t legacy_specialists = 0, legacy_firms = 0;
        std::unique_ptr<app_start_world> start;
        try
        {
            if (mode == charter_mode::zero)
            {
                std::map<entity_id, std::int32_t> zeros;
                for (entity_id id = 1; id <= k_zero_budget_ids; ++id)
                    zeros[id] = 0;
                budget = charter_budget(zeros);
            }
            else if (mode == charter_mode::synthetic || mode == charter_mode::refused)
            {
                // 1x, measured: the legacy landscape on this seed, built in this
                // process exactly as the none row is, and freed before the budget
                // world is built.
                const auto legacy = std::make_unique<app_start_world>();
                world_params lp = arc_params(arc);
                lp.seed = seed;
                build_app_start_world(lua, lp, *legacy);
                legacy_specialists = legacy->land.specialists.size();
                legacy_firms       = legacy->land.firms.size();
                budget = synthetic_charter_budget(
                    legacy->w, seed,
                    static_cast<std::int64_t>(legacy_specialists + legacy_firms), charter_scale);
                charter.spend = synthetic_charter_spend();
                // BL-1039: `--resource-cap on|off` selects the two LEGACY rules,
                // BL-1033's cap kept (fixed) and cap lifted, so their digests can
                // be recorded and re-checked across a change to the budget path.
                charter.spend.resource_cap_rule =
                    resource_cap ? charter_cap_rule::fixed : charter_cap_rule::lifted;
                // Lifted reads no per-good cap, so it carries none (a set one is
                // refused). Unread by the spend, so the digests do not move.
                if (!resource_cap)
                    charter.spend.per_resource_firm_cap = 0;
                // `refused`: the same budget, and a price with no default left
                // at its default — the refusal a caller that forgets a price gets.
                if (mode == charter_mode::refused)
                    charter.spend.firm_price_points = 0;
            }
            if (mode != charter_mode::none && mode != charter_mode::stockpile)
                charter.budget = &budget;
            // BL-1042: the shipped path (none, stockpile) hands in no budget, so
            // the mirror builds the stockpile's; every mode takes the report.
            charter.report = &report;
            start = std::make_unique<app_start_world>();
            build_and_seat(lua, seed, /*fast=*/false, *start, &got[i], charter, arc,
                           /*force_span=*/mode == charter_mode::stockpile);
            if (start->land.stockpile_path)
                budget = start->land.stockpile.budget;   // the budget the shipped path passed
            ok[i] = true;
        }
        catch (const std::exception& e)
        {
            ++threw;
            std::printf("%4u  THREW: %s\n", seed, e.what());
            std::fflush(stdout);
            continue;
        }
        catch (...)
        {
            ++threw;
            std::printf("%4u  THREW: unknown\n", seed);
            std::fflush(stdout);
            continue;
        }

        const world_digests& d = got[i];
        std::printf("%4u  %016" PRIX64 "  %016" PRIX64 "  %016" PRIX64 "  %016" PRIX64
                    "  %.2f/%.2f/%.2f",
                    seed, d.search, d.land, d.settle, d.seat,
                    d.land_bytes / 1048576.0, d.settle_bytes / 1048576.0,
                    d.seat_bytes / 1048576.0);
        // BL-1039 fix round: a budget row that does not balance FAILS, in both
        // modes — checked from the budget and the records, not the report's totals.
        std::string unbalanced = (!budget.empty())
            ? charter_balance_failure(budget, report) : std::string();
        // BL-1042: the stockpile's own account, and the two closed together.
        if (start->land.stockpile_path)
        {
            unbalanced += stockpile_account_failure(start->land.stockpile, report);
            if ((mode == charter_mode::stockpile || mode == charter_mode::none)
                && budget.empty())
                unbalanced += " the span is on but the stockpile budget is EMPTY (a span world "
                              "needs a non-empty budget);";
        }
        // BL-1044 — THE ONE-is_player INVARIANT (world.hpp), counted after the
        // seat. Other than exactly one fails the row in both modes.
        // BL-1407: the player IS its nation; exactly one seat means player_entity
        // names a nation.
        int players = start->w.nations.count(start->w.player_entity) != 0 ? 1 : 0;
        // BL-1185 review: the roster as the landscape landed (specialists, and
        // background firms per body) — the firm-count reading the chain rule's
        // Pass 6 masking is judged by. Report only; no digest reads it.
        {
            std::map<entity_id, int> per_body;
            for (const entity_id f : start->land.firms)
            {
                // BL-1407: a charter closes at the fold, so a closed one counts
                // under body 0 (it used to mean "exited during the settle").
                const auto cit = start->w.gen_charters.find(f);
                if (cit == start->w.gen_charters.end())
                {
                    ++per_body[null_entity];
                    continue;
                }
                entity_id b = null_entity;   // the body of the firm's first holding
                if (!cit->second.assets.empty())
                    if (const auto bit = start->w.buildings.find(cit->second.assets.front());
                        bit != start->w.buildings.end())
                        if (const auto tit = start->w.tiles.find(bit->second.tile);
                            tit != start->w.tiles.end())
                            b = tit->second.body;
                ++per_body[b];
            }
            std::printf("  land: specialists %zu firms %zu (by body:", start->land.specialists.size(),
                        start->land.firms.size());
            for (const auto& [b, n] : per_body)
                std::printf(" %u:%d", static_cast<unsigned>(b), n);
            std::printf(")");
        }
        std::printf("  players %d%s", players,
                    report.fell_back ? "  FELL BACK (no specialist affordable: the no-budget world, NR-910)"
                    : report.refused ? "  spend REFUSED" : "");
        if (players != 1)
        {
            char buf[96];
            std::snprintf(buf, sizeof buf, " ONE-is_player INVARIANT BROKEN (%d players);", players);
            unbalanced += buf;
        }
        if (!unbalanced.empty())
            ++unbalanced_rows;
        if (check)
        {
            const world_digest_pin* pin = nullptr;
            for (const world_digest_pin& p : pins)
                if (p.seed == seed)
                    pin = &p;
            if (pin == nullptr)
            {
                ++failed;
                std::printf("  FAIL no pinned row for this seed on the %s arc%s\n", world_arc_name(arc),
                            pins.empty() ? " (its pin table is empty: take it with --digest once the "
                                           "re-bless is authorised)" : "");
            }
            else
            {
                std::string diffs;
                auto cmp = [&](const char* name, std::uint64_t pinned, std::uint64_t now) {
                    if (pinned == now)
                        return;
                    char buf[96];
                    std::snprintf(buf, sizeof buf, " %s (pinned %016" PRIX64 ")", name, pinned);
                    diffs += buf;
                };
                cmp("D_search", pin->search, d.search);
                cmp("D_land",   pin->land,   d.land);
                cmp("D_settle", pin->settle, d.settle);
                cmp("D_seat",   pin->seat,   d.seat);
                // The refusal is part of the contract, not only the bytes (cold
                // re-review, 2026-09-17): a refused budget must RAISE both flags,
                // and an empty or all-zero one must raise neither and write no
                // report, or a digest-identical world hides a broken seam.
                const bool search_refused = start->land.search.charter_refused;
                const bool report_written = report.refused || report.points_budgeted != 0
                                         || !report.charters.empty();
                if (mode == charter_mode::refused && !(search_refused && report.refused))
                    diffs += " REFUSAL-FLAG (the search or the apply did not report the refusal)";
                // On the shipped arc `none` IS the stockpile world, and reports.
                if ((mode == charter_mode::empty || mode == charter_mode::zero)
                    && (search_refused || report_written))
                    diffs += " EMPTY-FLAG (an empty budget raised the refusal or wrote a report)";
                if (!unbalanced.empty())
                    diffs += " UNBALANCED:" + unbalanced;
                if (diffs.empty())
                {
                    ++passed;
                    std::printf("  PASS\n");
                }
                else
                {
                    ++failed;
                    std::printf("  FAIL%s\n", diffs.c_str());
                }
            }
        }
        else
        {
            std::printf("%s%s\n", unbalanced.empty() ? "" : "  UNBALANCED:", unbalanced.c_str());
        }
        if (start->land.stockpile_path)
            print_stockpile_account(start->w, start->land.stockpile, report,
                                    start->land.stockpile_spend.firm_price_points);
        print_charter_report(start->w, mode, budget,
                             start->land.stockpile_path ? start->land.stockpile_spend : charter.spend,
                             report, start->land.search,
                             legacy_specialists, legacy_firms, charter_scale);
        std::fflush(stdout);
    }

    if (!check)
    {
        // Paste-ready: exactly the row shape of k_shipped_digest_pins.
        std::printf("\n// pin rows\n");
        for (std::size_t i = 0; i < seeds.size(); ++i)
            if (ok[i])
                std::printf("    { %2uu, 0x%016" PRIX64 "ull, 0x%016" PRIX64 "ull, 0x%016" PRIX64
                            "ull, 0x%016" PRIX64 "ull },\n",
                            seeds[i], got[i].search, got[i].land, got[i].settle, got[i].seat);
        if (unbalanced_rows > 0)
            std::printf("\n%d budget row(s) UNBALANCED — a failing check (BL-1039 fix round)\n",
                        unbalanced_rows);
        return (threw || unbalanced_rows > 0) ? 1 : 0;
    }

    // Coverage (cold review, 2026-09-17): a run over a subset of the pinned seeds
    // is a quick check, not the proof. Only full coverage prints PASS and exits 0.
    std::size_t covered = 0;
    for (const world_digest_pin& p : pins)
        for (uint32_t s : seeds)
            if (s == p.seed) { ++covered; break; }
    const bool clean   = failed == 0 && threw == 0 && passed > 0;
    const bool full    = !pins.empty() && covered == pins.size();
    std::printf("\n%d/%zu rows PASS, %d FAIL, %d threw; %zu of %zu pinned seeds checked (%s arc)\n%s\n",
                passed, seeds.size(), failed, threw, covered, pins.size(), world_arc_name(arc),
                !clean ? "DIGEST CHECK FAILED"
                       : full ? "DIGEST CHECK PASS"
                              : "DIGEST CHECK PARTIAL - the rows checked pass, but pinned seeds were left out");
    return !clean ? 1 : full ? 0 : 3;
}

// --- BL-1033: what a denser corporate web costs --------------------------------
//
// `player_seed_sweep --charter-cost [--seeds a,b,c] [--budget-scales 1,2,4]
//       [--resource-cap on|off|both] [--province-cap on|off|both]
//       [--specialist-prices 4,8] [--ladder-scales 2|all] [--no-extra]
//       [--no-forced] [--forced-only] [--forced-radius N] [--forced-pick sparse|richest]
//       [--live-ticks N]
//       [--out file.json] [--note TEXT]`
//
// WHY (INDUSTRIALISATION.md hard part 7, § Open questions; Ben, NR-889). The charter
// prices are measured against live-play cost before either is fixed, and the
// per-resource firm cap is measured KEPT and LIFTED before the ruling on which
// gives way. This mode REPORTS; nothing in it is a verdict on a price or a cap.
//
// THE PRICE. A firm is 1 point (synthetic_charter_spend). A specialist costs a
// whole number of firm charters (INDUSTRIALISATION.md § 1), read from
// --specialist-prices (each > 0; default 4,8). The FIRST entry is the BASE price;
// every later entry is a LADDER rung. Every row carries its price in its label,
// and the table and the JSON write firm_price_points, specialist_firm_charters
// and the specialist's price in points on every row (the none row, which spends
// no budget, writes '-' and null).
//
// THE MATRIX, per seed. Every configuration is a full campaign start in app
// order — the landscape search and its winner, the validation run, the seat —
// and then a LIVE WINDOW after the seat:
//   none                         the legacy baseline, no budget (the shipped path)
//   synthetic Sx rcap R pcap P sp<base>
//                                for each --budget-scales S x --resource-cap R x
//                                --province-cap P, at the BASE price (defaults
//                                1,2,4 x on,off x on, at 4)
//   synthetic Lx rcap R pcap P sp<rung>
//                                for each LADDER rung x --ladder-scales L x R x P
//                                (defaults: rung 8 x 2 x on,off x on). `all` takes
//                                the --budget-scales list, widening to the full cross.
//   synthetic 4x rcap off pcap off sp<base>   the extra row (--no-extra drops it)
//   forced province cap          at the BASE price: the 1x total on ONE centre, window radius
//                                --forced-radius (default 4): BUILD ONLY (the
//                                reason is decided at the apply), and the one row
//                                with a verdict — province_cap > 0 and the points
//                                balanced (--no-forced drops it). --forced-only runs
//                                the none row build-only (it measures 1x) and this.
//                                The centre is `--forced-pick sparse` (default:
//                                pick_sparse_province_centre) or `richest`.
//
// WHY NOT THE RICHEST CENTRE AT RADIUS 1 (measured 2026-09-17, seed 28, both
// readings reproducible with --forced-pick richest --forced-radius 1|4). At radius
// 1 the window is 5 tiles and the specialist and three firms filled all five:
// window_exhausted 80, province_cap 0. At radius 4 the 49-tile window took 21
// firms and filled whole — the provinces around that centre are so small that the
// tiles ran out before any province held two firms: window_exhausted 62,
// province_cap 0. The cap binds only where a window is wider than the provinces
// it spans and no second rung absorbs the charters, so the default pick reads
// exactly that ground.
//
// BL-1039 — THE RULED RULES, as more matrix axes. `--resource-cap` also takes
// `sqrt` (the square-root per-good cap, INDUSTRIALISATION.md § 1), which runs once per
// `--density-ceilings` entry and has no default ceiling; `on` and `off` are the
// legacy fixed and lifted rules, unchanged (biggest gap first); `sqrt` fills the
// goods IN TURN (Ben, 2026-09-18). A specialist's capital is today's draw on
// every row. Every budget row prints its rule, one line per body (B on firms, G,
// B_ref, the per-good cap, firms PER GOOD, and under `sqrt` the turn's spread),
// and checks them at land (`check_charter_rules`: a FAIL fails the run); every
// full row prints the seated corporation's balance and solvent flag. The default
// matrix is BL-1033's, unchanged.
//
// THE DEFAULT MATRIX is eleven rows per seed — ten full rows and one build-only
// row, sized so three seeds stay affordable:
//   none; 1x, 2x, 4x x rcap on/off at sp4 (pcap on); 2x x rcap on/off at sp8
//   (pcap on); 4x rcap off pcap off at sp4; forced province cap at sp4.
// Flags widen it (--province-cap both, --ladder-scales all, more prices).
//
// THE BUDGET IS SYNTHETIC TEST INPUT (harness_params.hpp): seeded weights, never
// population, 1x = the none row's chartered count on the same seed. Every header
// says so, and no reading here is a density-follows-cities result. A scale whose
// synthetic total rounds to 0 on a seed (llround(scale x 1x) == 0) would be an
// EMPTY budget — today's world under a budget label — so the run REFUSES it with
// exit 2 as soon as that seed's 1x is measured, before any row settles.
//
// EVERY ROW BUILDS ITS OWN WORLD, generation included, and never copies one.
// MEASURED 2026-09-17 (seed 28): a pre-landscape world built once and COPIED per
// row matched the pins at D_search and D_land and DIFFERED at D_settle and D_seat
// — a copied world does not settle byte for byte as the one it was copied from
// (the `world` copy, not the registry's: harness_params.hpp build_app_base_world
// records the probe). So the row is `build_app_base_world` then `apply_app_start_landscape` on the
// same object (exactly `build_app_start_world`, split only so the landscape
// phase is timed on its own). The none row takes the four BL-1031 digests and,
// on a pinned seed, must match the pins — the proof this mode measures the
// shipped start. A mismatch fails the run.
//
// BL-1043 — `--budget stockpile`, THE REAL BUDGET. The synthetic matrix above is
// unchanged in every particular (its rows are checked in and must reproduce);
// `--budget stockpile` runs a DIFFERENT matrix on the shipped builder's own
// budget:
//   * The world runs the Industrialisation span at EPOCH 0
//     (`world_params::industrialisation_span_enabled`) — never epoch_year 1960, which
//     is the superseded arc with Exploration off.
//   * NO budget is handed to the seam, so `apply_shipped_landscape` builds the
//     world's own (`build_stockpile_budget`, BL-1042) and hands it to BOTH the
//     search and the winner's apply, exactly as app::start_new_game_prelude does.
//     The row names only the PRICES and the rules it is charged at
//     (`harness_charter_input::stockpile_spend`), never a second budget.
//   * BL-1064 — THE PRICE IS DERIVED BY DEFAULT: the budget prices a firm charter
//     at the world's whole stock over a DIVISOR (--price-divisors; the shipped
//     rule, NR-907), so each row's fP differs per seed and is read back from the
//     spend the shipped path actually charged (`shipped_landscape::
//     stockpile_spend`). --firm-prices keeps stage 1's FIXED-price rows; the two
//     axes are never mixed in one run. The run closes with the SEAT MENU per row:
//     the median and the min/max specialists across the seeds, against the
//     legacy anchor's.
//   * THE AXES are the item's: the firm price P_f in points (--firm-prices) and
//     the specialist's price m in firm charters (--specialist-prices), under the
//     RULED `sqrt` rule at the RULED ceiling 120 by default. BUDGET SCALES ARE
//     NOT AN AXIS — a world's own stockpile has no scale — so --budget-scales,
//     --ladder-scales, the extra 4x row and the forced row (a concentrated
//     SYNTHETIC budget) are refused or not run, and the header says so.
//   * TWO BASELINES per seed: the legacy none row (span OFF — the pinned shipped
//     world, and the roster the seat-menu anchor is read against) and the span
//     CONTROL (the same span world with an EMPTY budget, i.e. no budget at all),
//     so a seat count can be read against a no-budget world that is otherwise
//     the same world. --no-span-control drops the second.
//   * WHAT ONLY THIS MODE PRINTS, under each budget row: the stockpile's own
//     point account (the dropped-centre reason among its five), the seat menu
//     against both baselines, the specialists' opening capital at the 400 +/-40%
//     draw with any opening at zero, the chartered good against the EXTRACTED
//     one, the density-follows-cities rho, and the tick ratio with its phase
//     split.
//
// TIMINGS ARE WALL CLOCK and only as clean as the machine was quiet. `--note`
// records the run conditions into the JSON; the build type prints on every header.
//   search   at the campaign's own thread count (`shipped_search_params`, 2 since
//            BL-1136; the header prints it): round_ms[0] is the seed candidate's
//            evaluation; the rest of round_ms over the rest of the evaluations is
//            WALL time per evaluation (`wall/ev`) -- with a round's proposals
//            scored in parallel it is not one evaluation's cost.
//   val      ms per economy tick over the 12 validation ticks (run_app_validation_settle).
//   live     ms per economy tick over the live window after the seat
//            (run_app_live_window — app.cpp:380-423 into step_economy, not
//            spectating).
//   BOTH ARE A LOWER BOUND on the app's step_economy. They time laps 0-5 —
//   phase 5 is the app's "standings + convoy credit + exits" lap, with
//   compute_corp_standings mirrored — and NOT laps 6-8: the agency comms, battle
//   dispatches, persona counsel, the history recorders and the strategy readout
//   are neither run nor timed (src/core, src/ui). That gap widens with density.
//   evalsDue a COUNT, not a cost: corporations corp_strategic_eval_due names at the
//            live window's day tick. post_persona_counsel evaluates at most the
//            one open-channel corporation per tick (BL-398,
//            session_history.cpp:206-220), so its live cost does not scale with
//            corporation count; the column is printed away from the timings.

struct cost_config
{
    /// `stockpile` is BL-1043's row: the REAL budget the shipped builder makes
    /// from the world's own stockpile, charged at this row's prices.
    enum class kind { none, synthetic, forced, stockpile };
    kind   k             = kind::none;
    /// BL-1043: the Industrialisation span on at epoch 0 for this row's world (NEVER
    /// epoch_year 1960, the superseded arc). Always on for a `stockpile` row —
    /// the stockpile is empty without it — and on for the span CONTROL, a `none`
    /// row that hands the seam an empty budget so the span world is measured
    /// with no budget at all.
    bool   span          = false;
    /// BL-1043: the firm price this row's spend runs at (a --firm-prices entry;
    /// `stockpile` rows only). 0 elsewhere: the synthetic spend's own price, or
    /// a divisor row's, which is not known until its world's stock is.
    std::int32_t firm_price_points = 0;
    /// BL-1064: a --price-divisors entry — the row's firm price is DERIVED from
    /// its world's own stockpile at this divisor (the shipped rule). 0: not a
    /// divisor row. A `stockpile` row carries exactly one of the two.
    std::int64_t price_divisor = 0;
    double scale         = 1.0;
    /// The per-good cap rule (BL-1039): `fixed` is BL-1033's "rcap on", `lifted`
    /// its "rcap off", `sqrt_capital` the ruled square root under `density_ceiling`.
    charter_cap_rule resource_cap_rule = charter_cap_rule::fixed;
    std::int32_t     density_ceiling   = 0;   ///< sqrt_capital only
    bool   province_cap  = true;
    int    window_radius = 4;
    /// The specialist's price as a whole number of firm charters (a --specialist-prices
    /// entry). The firm's price is synthetic_charter_spend's. Unused on the none row.
    std::int32_t specialist_firm_charters = 4;
    /// Stop after the landscape lands (no settle, seat or live window). Always
    /// true for `forced`; true for `none` only under --forced-only.
    bool   build_only    = false;
    /// The 1x the budget was built from, for the forced row's charter report only.
    std::size_t legacy_specialists = 0, legacy_firms = 0;
    /// The forced row's pick (`--forced-pick`) and centre, recorded for the JSON.
    bool        forced_pick_sparse = true;
    entity_id   forced_centre      = null_entity;
};

/// "on" / "off" for the two legacy rules — BL-1033's labels, kept so its rows
/// read the same — and "sqrt cN" for the square root under ceiling N.
std::string cost_cap_label(const cost_config& c)
{
    switch (c.resource_cap_rule)
    {
    case charter_cap_rule::fixed:  return "on";
    case charter_cap_rule::lifted: return "off";
    case charter_cap_rule::sqrt_capital:
        // BL-1204: ceiling 0 on a stockpile row is the SHIPPED rate per good served.
        if (c.density_ceiling == 0)
            return "sqrt c" + std::to_string(k_stockpile_density_per_good_tenths / 10) + "."
                 + std::to_string(k_stockpile_density_per_good_tenths % 10) + "/g";
        return "sqrt c" + std::to_string(static_cast<int>(c.density_ceiling));
    }
    return "?";
}

std::string cost_config_label(const cost_config& c)
{
    char buf[160];
    switch (c.k)
    {
    case cost_config::kind::none:
        return c.span ? "none (span ON, NO budget)" : "none (legacy)";
    case cost_config::kind::stockpile:
        if (c.price_divisor != 0)   // BL-1064: the price is the stock's, over this
            std::snprintf(buf, sizeof buf, "stockpile /%lld sp%d rcap %s pcap %s",
                          static_cast<long long>(c.price_divisor),
                          static_cast<int>(c.specialist_firm_charters), cost_cap_label(c).c_str(),
                          c.province_cap ? "on" : "off");
        else
            std::snprintf(buf, sizeof buf, "stockpile Pf%d sp%d rcap %s pcap %s",
                          static_cast<int>(c.firm_price_points),
                          static_cast<int>(c.specialist_firm_charters), cost_cap_label(c).c_str(),
                          c.province_cap ? "on" : "off");
        return buf;
    case cost_config::kind::synthetic:
        std::snprintf(buf, sizeof buf, "synthetic %gx rcap %s pcap %s sp%d", c.scale,
                      cost_cap_label(c).c_str(), c.province_cap ? "on" : "off",
                      static_cast<int>(c.specialist_firm_charters));
        return buf;
    case cost_config::kind::forced:
        std::snprintf(buf, sizeof buf, "forced pcap (%gx on 1 centre, r%d, sp%d)", c.scale,
                      c.window_radius, static_cast<int>(c.specialist_firm_charters));
        return buf;
    }
    return "?";
}

struct tick_summary
{
    int    n = 0;
    double median = 0.0, mean = 0.0, min = 0.0, max = 0.0;
};

tick_summary summarise(const std::vector<double>& v)
{
    tick_summary s;
    s.n = static_cast<int>(v.size());
    if (v.empty())
        return s;
    std::vector<double> sorted = v;
    std::sort(sorted.begin(), sorted.end());
    const std::size_t n = sorted.size();
    s.median = (n % 2 == 1) ? sorted[n / 2] : 0.5 * (sorted[n / 2 - 1] + sorted[n / 2]);
    double sum = 0.0;
    for (const double x : sorted)
        sum += x;
    s.mean = sum / static_cast<double>(n);
    s.min  = sorted.front();
    s.max  = sorted.back();
    return s;
}

struct body_counts
{
    int corps = 0, background = 0;
    /// The body carrying the most corporations (ties to the lower id), and its counts.
    entity_id busiest = null_entity;
    int busiest_corps = 0, busiest_background = 0;
};

/// Corporations in the world and on its busiest body. A corporation's body is
/// the body of its first holding's tile; one with no resolvable holding counts
/// in the world total only.
/// BL-1407: no corporation exists; this counts the generation-transient
/// CHARTERS (world::gen_charters), which close at the fold — so a post-fold
/// world reads zero, the honest reading of "how many firms are there".
body_counts count_corporations(const world& w)
{
    body_counts out;
    std::map<entity_id, std::pair<int, int>> by_body;
    for (const auto& [cid, cc] : w.gen_charters)
    {
        ++out.corps;
        if (cc.is_background)
            ++out.background;
        if (cc.assets.empty())
            continue;
        const auto b = w.buildings.find(cc.assets.front());
        if (b == w.buildings.end())
            continue;
        const auto t = w.tiles.find(b->second.tile);
        if (t == w.tiles.end())
            continue;
        auto& n = by_body[t->second.body];
        ++n.first;
        if (cc.is_background)
            ++n.second;
    }
    for (const auto& [body, n] : by_body)   // ascending id: a tie keeps the lower
        if (n.first > out.busiest_corps)
        {
            out.busiest            = body;
            out.busiest_corps      = n.first;
            out.busiest_background = n.second;
        }
    return out;
}

struct cost_row
{
    cost_config cfg;
    std::string label;
    bool        threw = false;
    std::string error;
    double      wall_ms = 0.0;
    double      base_ms = 0.0;   ///< generation through load_economy (build_app_base_world)
    bool        build_only = false;

    /// Set when the at-land hook refused the row (a zero synthetic total): the
    /// row stopped at the landscape and nothing after it was measured.
    bool        stopped_at_land = false;

    // --- the budget and its spend (budget rows only) ---
    bool        budget_row = false;
    /// The prices the row's spend ran on, read back from the spend params it
    /// handed the seam (budget rows only; the none row spends nothing). On a
    /// stockpile row, from the spend the shipped path CHARGED (BL-1064), so a
    /// divisor row reports its world's derived price.
    std::int32_t firm_price_points = 0, specialist_firm_charters = 0;
    long long    specialist_price_points = 0;
    /// BL-1064: the divisor the price was derived by (a divisor row); 0 otherwise.
    long long    price_divisor = 0;
    long long   points_budgeted = 0, points_spent = 0, points_unspent = 0;
    bool        balanced = true;
    std::string balance_fail;   ///< every broken clause (charter_balance_failure); empty = balanced
    bool        refused  = false;
    /// NR-910: the budget opened no specialist, so the no-budget world was laid
    /// (its specialists are the legacy roster, not seats the budget opened).
    bool        fell_back = false;
    std::array<long long, charter_unspent_reason_count> unspent_by_reason{};
    int         budget_centres = 0;
    int         richest_centre_points = 0;
    int         centres_affording_specialist = 0;
    charter_spill spec_spill, firm_spill;

    // --- BL-1039: the rules the spend ran on, and what they did ---
    std::int32_t per_resource_firm_cap = 0, max_firms_per_body = 0, density_ceiling = 0;
    std::vector<charter_body_record> bodies;
    charter_rule_check rule_check;              ///< taken AS THE LANDSCAPE LANDS
    /// Every budget specialist as chartered, ascending corp id (for the seat's
    /// solvency count).
    std::vector<entity_id> budget_specialists;

    // --- the landscape as it landed ---
    std::size_t specialists = 0, firms = 0;
    bool        any_specialist = false;
    double      largest_nation_share = 0.0;   ///< of specialists, by home nation
    entity_id   largest_nation = null_entity;
    int         specialist_nations = 0;
    body_counts at_land, at_seat;

    // --- the search ---
    int    evaluations = 0;
    int    accepted = 0;
    /// `proposal_wall_ms_per_eval` is WALL time per evaluation: the rounds' wall
    /// clock over their evaluations. Since BL-1136 a round's proposals are scored
    /// in parallel (`k_campaign_search_threads`), so this is NOT one evaluation's
    /// cost -- it roughly halves with two threads while each evaluation costs
    /// what it did. It was `proposal_mean_ms` when the search was serial.
    double seed_eval_ms = 0.0, proposal_wall_ms_per_eval = 0.0, search_ms = 0.0, landscape_ms = 0.0;
    std::vector<double> round_ms;

    // --- ticks ---
    app_tick_timing val, live;
    tick_summary    val_sum, live_sum;
    /// Mean of live.strategic_evals_due — a COUNT, not a cost (see the section note).
    double          strategic_evals_due_mean = 0.0;

    // --- the seat ---
    entity_id seated = null_entity;
    bool      floor_unmet = false;
    int       seat_specialists = 0, shortlist = 0;
    int       trail_n = 0;
    double    trail_min = 0.0, trail_median = 0.0, trail_max = 0.0, trail_neg_share = 0.0;
    /// BL-1039: the SEATED corporation's balance at the seat and its solvent flag
    /// (spawn_seat_candidate's: balance > 0), and how many of the spend's
    /// specialists stand solvent at the seat (budget rows).
    float     seat_balance = 0.0f;
    bool      seat_solvent = false, seat_found = false;
    int       specialists_at_seat = 0, specialists_solvent_at_seat = 0;

    // --- BL-1043: the REAL stockpile budget. Every field here is filled on a
    // `stockpile` row ONLY, so the synthetic rows print and write exactly what
    // they did before this item.
    bool        stockpile_row = false;
    std::string stockpile_text;   ///< the point account, built while the world lived
    std::string stockpile_fail;   ///< broken clauses of the stockpile account (empty = closes)
    long long   stock_points_total = 0, stock_to_centres = 0;
    int         stock_regions = 0, stock_centres = 0;
    bool        stock_rejected = false;
    std::array<long long, stockpile_unspent_reason_count> stock_unspent{};
    /// The specialists' opening capital AT LAND — the 400 +/-40% draw (NR-895).
    int    spec_cap_n = 0, spec_cap_zero = 0;
    double spec_cap_min = 0.0, spec_cap_median = 0.0, spec_cap_max = 0.0, spec_cap_mean = 0.0;
    /// The chartered good against the EXTRACTED one (BL-1039 round 2's caveat:
    /// place_starting_assets anchors extraction on the tile's richest deposit).
    int         extraction_buildings = 0, extraction_match = 0, extraction_differ = 0;
    std::string extraction_mismatches;
    /// Density follows cities: Spearman rho between a centre's chartered firms
    /// and its population, over the non-razed centres and over the budgeted ones.
    int    rho_all_n = 0, rho_budget_n = 0, centres_with_firms = 0;
    double rho_all = 0.0, rho_budget = 0.0;
    /// The upstream half: does the CAPITAL follow cities, before any spend does.
    /// A weak firm rho under a strong points rho is the spend's doing, not the
    /// budget's — so the two are read together.
    double rho_points = 0.0;

    // --- the none row's fidelity check ---
    bool          digested = false, pinned = false, digest_match = false;
    world_digests dig;
    std::string   digest_diff;

    // --- the forced row's verdict ---
    bool forced_pass = false;
};

// --- BL-1043: what only a REAL budget can be asked -----------------------------

/// Spearman rank correlation, ties taking the average rank. DETERMINISTIC: the
/// caller fixes the order (ascending centre id), the sort is stable, and equal
/// values take the same rank whichever order they arrived in. 0 for fewer than
/// three points or a constant series — not a correlation, and said so by n.
double spearman_rho(const std::vector<double>& x, const std::vector<double>& y)
{
    const std::size_t n = x.size();
    if (n != y.size() || n < 3)
        return 0.0;
    const auto ranks = [n](const std::vector<double>& v) {
        std::vector<std::size_t> idx(n);
        for (std::size_t i = 0; i < n; ++i)
            idx[i] = i;
        std::stable_sort(idx.begin(), idx.end(),
                         [&v](std::size_t a, std::size_t b) { return v[a] < v[b]; });
        std::vector<double> r(n, 0.0);
        std::size_t i = 0;
        while (i < n)
        {
            std::size_t j = i;
            while (j + 1 < n && v[idx[j + 1]] == v[idx[i]])
                ++j;
            const double avg = 0.5 * (static_cast<double>(i) + static_cast<double>(j)) + 1.0;
            for (std::size_t k = i; k <= j; ++k)
                r[idx[k]] = avg;
            i = j + 1;
        }
        return r;
    };
    const std::vector<double> rx = ranks(x), ry = ranks(y);
    double mx = 0.0, my = 0.0;
    for (std::size_t i = 0; i < n; ++i) { mx += rx[i]; my += ry[i]; }
    mx /= static_cast<double>(n);
    my /= static_cast<double>(n);
    double sxy = 0.0, sxx = 0.0, syy = 0.0;
    for (std::size_t i = 0; i < n; ++i)
    {
        const double dx = rx[i] - mx, dy = ry[i] - my;
        sxy += dx * dy;
        sxx += dx * dx;
        syy += dy * dy;
    }
    if (sxx <= 0.0 || syy <= 0.0)
        return 0.0;   // one series is constant: no rank correlation exists
    return sxy / std::sqrt(sxx * syy);
}

/// BL-1064 — the row charged what it says. A divisor row: the budget was priced
/// by the row's divisor at the whole stock over it (floored, at least 1) —
/// RECOMPUTED here, not trusted — and the shipped path charged that price. A
/// fixed-price row: it charged its own price. Empty when all hold.
std::string stockpile_price_failure(const world& w, const stockpile_budget& sb,
                                    const charter_spend_params& charged, const cost_config& cfg)
{
    char buf[240];
    if (cfg.price_divisor != 0)
    {
        const long long want = cfg.price_divisor > 0
            ? std::max<long long>(1, static_cast<long long>(sb.points_total) / cfg.price_divisor)
            : 0;
        if (sb.price_divisor != cfg.price_divisor || sb.firm_price_points != want
            || charged.firm_price_points != sb.firm_price_points)
        {
            std::snprintf(buf, sizeof buf, " price: divisor %lld (the budget's %lld), derived %d, "
                          "stock %lld / divisor = %lld, charged %d;",
                          static_cast<long long>(cfg.price_divisor),
                          static_cast<long long>(sb.price_divisor),
                          static_cast<int>(sb.firm_price_points),
                          static_cast<long long>(sb.points_total), want,
                          static_cast<int>(charged.firm_price_points));
            return buf;
        }
        if (charged.centre_firm_price != sb.centre_firm_price)   // BL-1168: the reach prices too
            return " price: the spend's reach prices are not the budget's;";
        // BL-1168 — THE REACH PRICES, RECOMPUTED rather than trusted: each
        // reach's stock summed here from the settlement record (every region's
        // points on its reach key, the razed and dropped included), and every
        // budgeted centre's price its region's reach stock over the divisor,
        // floored, at least 1, at most the world's; a centre whose region has
        // no reach pays the world's. The reach KEYS are the shipped labeller's
        // (`stockpile_region_reach`), so this checks the arithmetic, not the
        // labelling (industry_concentration checks the labels against the sim's).
        if (cfg.price_divisor > 0 && sb.reach != charter_price_reach::world && w.gen_settlement)
        {
            const std::vector<region>& regs = w.gen_settlement->regions;
            const std::vector<std::int64_t> key = stockpile_region_reach(w, sb.reach);
            if (key.size() != regs.size())
                return " price: the reach keys do not cover the settlement record;";
            std::map<std::int64_t, long long> stock;
            for (std::size_t i = 0; i < regs.size(); ++i)
                if (key[i] >= 0) stock[key[i]] += regs[i].industry_points;
            int wrong = 0, unreached = 0;
            for (const auto& [centre, pts] : sb.budget.points())
            {
                (void)pts;
                const auto slot = w.gen_carve_centres.find(centre);
                const std::int64_t k = (slot != w.gen_carve_centres.end() && slot->second.region >= 0
                                        && static_cast<std::size_t>(slot->second.region) < key.size())
                    ? key[static_cast<std::size_t>(slot->second.region)] : -1;
                long long want_c = want;
                if (k >= 0)
                    want_c = std::min<long long>(want, std::max<long long>(1, stock[k] / cfg.price_divisor));
                else
                    ++unreached;
                if (charged.firm_price_of(centre) != want_c) ++wrong;
            }
            if (wrong != 0 || unreached != sb.centres_unreached
                || sb.centre_firm_price.size() != sb.budget.points().size())
            {
                std::snprintf(buf, sizeof buf, " price: %d of %zu centres charged other than their "
                              "reach's stock / %lld (recomputed); %d unreached, the budget says %d;",
                              wrong, sb.budget.points().size(), static_cast<long long>(cfg.price_divisor),
                              unreached, sb.centres_unreached);
                return buf;
            }
        }
        return {};
    }
    if (charged.firm_price_points != cfg.firm_price_points)
    {
        std::snprintf(buf, sizeof buf, " price: the row's fixed price %d, charged %d;",
                      static_cast<int>(cfg.firm_price_points),
                      static_cast<int>(charged.firm_price_points));
        return buf;
    }
    return {};
}

/// Everything the cost table can ask of a row ONLY because its budget is the
/// world's own stockpile: the point account, the specialists' opening capital,
/// the chartered good against the extracted one, and the density reading.
/// Taken AT LAND, while the row's world is still alive.
void measure_stockpile_row(const world& w, const stockpile_budget& sb,
                           const charter_spend_report& rep, cost_row& row)
{
    row.stockpile_row      = true;
    row.stock_points_total = sb.points_total;
    row.stock_to_centres   = sb.points_to_centres;
    row.stock_regions      = static_cast<int>(sb.regions.size());
    row.stock_centres      = static_cast<int>(sb.budget.points().size());
    row.stock_rejected     = sb.rejected;
    for (int i = 0; i < stockpile_unspent_reason_count; ++i)
        row.stock_unspent[static_cast<std::size_t>(i)] = sb.unspent[static_cast<std::size_t>(i)];
    char indent[80];
    std::snprintf(indent, sizeof indent, "  %-52s   ", "");
    row.stockpile_text = stockpile_account_text(w, sb, rep, indent, row.firm_price_points,
                                                /*derived=*/row.price_divisor != 0);
    row.stockpile_fail = stockpile_account_failure(sb, rep);

    // THE OPENING CAPITAL (NR-895): the 400 +/-40% draw with the focus premium,
    // read off the specialists AS CHARTERED — before the validation run moves it.
    {
        std::vector<double> cap;
        cap.reserve(rep.specialists.size());
        for (const entity_id sid : rep.specialists)   // ascending id
        {
            const auto it = w.gen_charters.find(sid);   // BL-1407: the charter record
            if (it == w.gen_charters.end())
                continue;
            cap.push_back(static_cast<double>(it->second.balance));
            if (!(it->second.balance > 0.0f))
                ++row.spec_cap_zero;
        }
        const tick_summary s = summarise(cap);
        row.spec_cap_n      = s.n;
        row.spec_cap_min    = s.min;
        row.spec_cap_median = s.median;
        row.spec_cap_max    = s.max;
        row.spec_cap_mean   = s.mean;
    }

    // THE CHARTERED GOOD AGAINST THE EXTRACTED ONE (BL-1039 round 2): the spend
    // tallies a firm to the good it CHARTERED; a raw-gap firm digs that good alone
    // (NR-1451), and a works' own feed site digs its tile's richest. Read
    // before any breadth claim is taken off firms_by_good.
    {
        std::map<std::pair<std::uint16_t, std::uint16_t>, int> pairs;
        for (const charter_record& c : rep.charters)   // ascending corp id
        {
            if (c.specialist || c.good == 0xFFFF)
                continue;
            const auto corp = w.gen_charters.find(c.corp);   // BL-1407: the charter record
            if (corp == w.gen_charters.end())
                continue;
            for (const entity_id bid : corp->second.assets)
            {
                const auto b = w.buildings.find(bid);
                if (b == w.buildings.end() || b->second.type != building_type::extraction_site)
                    continue;
                ++row.extraction_buildings;
                const auto got = static_cast<std::uint16_t>(b->second.target_resource);
                if (got == c.good)
                    ++row.extraction_match;
                else
                {
                    ++row.extraction_differ;
                    ++pairs[{ c.good, got }];
                }
            }
        }
        std::vector<std::pair<std::pair<std::uint16_t, std::uint16_t>, int>> top(pairs.begin(),
                                                                                pairs.end());
        std::stable_sort(top.begin(), top.end(), [](const auto& a, const auto& b) {
            return a.second > b.second;   // stable: equal counts keep (chartered, extracted) order
        });
        for (std::size_t i = 0; i < top.size() && i < 5; ++i)
            text_appendf(row.extraction_mismatches, "%s%s->%s %d", i ? ", " : "",
                         resource_names::name_of(static_cast<resource_type>(top[i].first.first)).c_str(),
                         resource_names::name_of(static_cast<resource_type>(top[i].first.second)).c_str(),
                         top[i].second);
    }

    // DENSITY FOLLOWS CITIES. Meaningful ONLY because the budget is the world's
    // own stockpile: a budget made of headcount would pass this by construction
    // (INDUSTRIALISATION.md § 1). Firms chartered TO a centre against that centre's
    // population, over every non-razed centre (a centre with no firm is a zero,
    // not a missing row) and over the budgeted centres alone.
    {
        std::map<entity_id, int> firms_by_centre;
        for (const charter_record& c : rep.charters)
            if (!c.specialist)
                ++firms_by_centre[c.centre];
        row.centres_with_firms = static_cast<int>(firms_by_centre.size());
        std::vector<entity_id> ids;
        ids.reserve(w.population_centres.size());
        for (const auto& kv : w.population_centres)
            ids.push_back(kv.first);
        std::sort(ids.begin(), ids.end());   // never the map's own order
        std::vector<double> fa, pa, fb, pb, points_b;
        for (const entity_id id : ids)
        {
            const population_centre_component& pc = w.population_centres.at(id);
            if (pc.razed || pc.population <= 0)
                continue;
            const auto f = firms_by_centre.find(id);
            const double firms = f == firms_by_centre.end() ? 0.0 : static_cast<double>(f->second);
            fa.push_back(firms);
            pa.push_back(static_cast<double>(pc.population));
            const auto b = sb.budget.points().find(id);
            if (b != sb.budget.points().end())
            {
                fb.push_back(firms);
                pb.push_back(static_cast<double>(pc.population));
                points_b.push_back(static_cast<double>(b->second));
            }
        }
        row.rho_all_n    = static_cast<int>(fa.size());
        row.rho_all      = spearman_rho(fa, pa);
        row.rho_budget_n = static_cast<int>(fb.size());
        row.rho_budget   = spearman_rho(fb, pb);
        row.rho_points   = spearman_rho(points_b, pb);
    }
}

/// Run one configuration: its own world built in app order, then measured.
/// @p at_land runs as the landscape lands; returning false stops the row there
/// (`stopped_at_land`), before any settle, seat or live window.
void run_cost_config(lua_state& lua, uint32_t seed, const cost_config& cfg,
                     const charter_budget* budget, int live_ticks, cost_row& row,
                     const std::function<bool(const app_start_world&)>& at_land = {})
{
    using clk = std::chrono::steady_clock;
    const auto wall0 = clk::now();
    row.cfg        = cfg;
    row.label      = cost_config_label(cfg);
    row.build_only = cfg.build_only || cfg.k == cost_config::kind::forced;
    row.budget_row = cfg.k != cost_config::kind::none;

    // The spend this row hands the seam, and the prices it records — set first,
    // so even a row that throws below carries the price it was run at.
    charter_spend_report  report;
    harness_charter_input charter;
    /// BL-1043: a stockpile row's spend, which `charter` points at — it must
    /// outlive the landscape call below.
    charter_spend_params  stock_spend{};
    if (cfg.k == cost_config::kind::stockpile)
    {
        // BL-1043 — THE REAL BUDGET. NO budget is handed in, so the shipped path
        // builds the world's own (`build_stockpile_budget`) and hands it to BOTH
        // the search and the winner's apply, exactly as app.cpp does. This row
        // names only the PRICES and the rules it is charged at. BL-1064: a
        // divisor row names no firm price at all — the shipped path derives it
        // from this world's stock and charges that, which the row reads back
        // from `shipped_landscape::stockpile_spend` once the world has landed.
        stock_spend = stockpile_charter_spend(stockpile_budget{});   // the rules; the price is set below
        stock_spend.firm_price_points        = cfg.firm_price_points;   // 0 on a divisor row
        charter.stockpile_price_divisor      = cfg.price_divisor;
        stock_spend.specialist_firm_charters = cfg.specialist_firm_charters;
        stock_spend.resource_cap_rule        = cfg.resource_cap_rule;
        if (cfg.resource_cap_rule == charter_cap_rule::lifted)
            stock_spend.per_resource_firm_cap = 0;   // unread there, and refused if set
        // BL-1204: a fixed ceiling replaces the shipped rate per good served; a
        // ceiling of 0 keeps the shipped rate. A legacy rule carries neither.
        stock_spend.density_ceiling =
            cfg.resource_cap_rule == charter_cap_rule::sqrt_capital ? cfg.density_ceiling : 0;
        if (cfg.resource_cap_rule != charter_cap_rule::sqrt_capital || cfg.density_ceiling > 0)
            stock_spend.density_per_good_tenths = 0;
        stock_spend.province_cap  = cfg.province_cap;
        stock_spend.window_radius = cfg.window_radius;
        charter.stockpile_spend      = &stock_spend;
        charter.report               = &report;
        row.firm_price_points        = stock_spend.firm_price_points;
        row.specialist_firm_charters = stock_spend.specialist_firm_charters;
        row.specialist_price_points  = static_cast<long long>(stock_spend.specialist_price_points());
        row.per_resource_firm_cap    = stock_spend.per_resource_firm_cap;
        row.max_firms_per_body       = stock_spend.max_firms_per_body;
        row.density_ceiling          = stock_spend.density_ceiling;
        row.price_divisor            = static_cast<long long>(cfg.price_divisor);
    }
    else if (cfg.k == cost_config::kind::none && cfg.span)
    {
        // THE SPAN CONTROL (BL-1043): the span world with NO budget. An EMPTY
        // budget is handed in so the shipped path does not build the stockpile's
        // — an empty budget takes the legacy branch, which IS "no budget"
        // (INDUSTRIALISATION.md § 1: "no budget and an empty budget are the same
        // world as today's"). This row is the seat-menu anchor: as many seats as
        // a world with no budget, on the same world the budget rows are measured on.
        static const charter_budget k_no_budget{};
        charter.budget = &k_no_budget;
    }
    else if (row.budget_row)
    {
        charter.budget              = budget;
        charter.spend               = synthetic_charter_spend();
        charter.spend.resource_cap_rule = cfg.resource_cap_rule;
        // Lifted reads no per-good cap, so it carries none (a set one is refused)
        // and reports no B_ref; unread by the spend, so the world does not move.
        if (cfg.resource_cap_rule == charter_cap_rule::lifted)
            charter.spend.per_resource_firm_cap = 0;
        charter.spend.density_ceiling   =
            cfg.resource_cap_rule == charter_cap_rule::sqrt_capital ? cfg.density_ceiling : 0;
        // BL-1204: ceiling 0 under sqrt is the shipped rate per good served.
        charter.spend.density_per_good_tenths =
            (cfg.resource_cap_rule == charter_cap_rule::sqrt_capital && cfg.density_ceiling == 0)
                ? k_stockpile_density_per_good_tenths : 0;
        charter.spend.province_cap  = cfg.province_cap;
        charter.spend.window_radius = cfg.window_radius;
        charter.spend.specialist_firm_charters = cfg.specialist_firm_charters;
        charter.report              = &report;
        row.firm_price_points        = charter.spend.firm_price_points;
        row.specialist_firm_charters = charter.spend.specialist_firm_charters;
        row.specialist_price_points  = static_cast<long long>(charter.spend.specialist_price_points());
        row.per_resource_firm_cap    = charter.spend.per_resource_firm_cap;
        row.max_firms_per_body       = charter.spend.max_firms_per_body;
        row.density_ceiling          = charter.spend.density_ceiling;
    }

    // A budget row with no points would take the legacy branch and measure
    // TODAY'S world under a budget label. run_charter_cost refuses such a scale
    // (exit 2) before any budget row runs; this is the backstop. A stockpile row
    // has no budget yet — the world builds its own below, and an empty one there
    // is the same failure, thrown as soon as it is known.
    if (row.budget_row && cfg.k != cost_config::kind::stockpile
        && (budget == nullptr || budget->empty()))
        throw std::runtime_error("budget row '" + row.label + "' has an empty budget: it would "
                                 "measure today's world under a budget label");

    // The row's own world, from generation — never a copy (see the section note).
    auto run = std::make_unique<app_start_world>();
    {
        // BL-1044: a span row is the SHIPPED arc (the span and the tier on, as
        // the player's world); every other row the LEGACY arc (span off, tier
        // off), so the none row stays the world the pins name. BL-1043's
        // recorded stage 1 and 2 rows ran the span with the tier OFF; a span
        // row run after BL-1044 runs it on.
        world_params p = arc_params(cfg.span ? world_arc::shipped : world_arc::legacy);
        p.seed = seed;
        // BL-1043: the Industrialisation span at EPOCH 0 — never epoch_year 1960, the
        // superseded arc with Exploration off.
        const auto g0 = clk::now();
        build_app_base_world(lua, p, *run);
        row.base_ms = std::chrono::duration<double, std::milli>(clk::now() - g0).count();
    }

    const auto land0 = clk::now();
    apply_app_start_landscape(*run, charter);
    row.landscape_ms = std::chrono::duration<double, std::milli>(clk::now() - land0).count();
    if (at_land && !at_land(*run))
    {
        row.stopped_at_land = true;
        row.wall_ms = std::chrono::duration<double, std::milli>(clk::now() - wall0).count();
        return;
    }

    const landscape_search_result& sr = run->land.search;
    row.evaluations  = sr.evaluations;
    row.accepted     = sr.accepted;
    row.round_ms     = sr.round_ms;
    row.seed_eval_ms = sr.round_ms.empty() ? 0.0 : sr.round_ms.front();
    for (const double ms : sr.round_ms)
        row.search_ms += ms;
    row.proposal_wall_ms_per_eval = (sr.evaluations > 1)
        ? (row.search_ms - row.seed_eval_ms) / static_cast<double>(sr.evaluations - 1) : 0.0;

    const world& w = run->w;
    row.specialists    = run->land.specialists.size();
    row.firms          = run->land.firms.size();
    row.any_specialist = row.specialists > 0;
    {
        std::map<entity_id, int> by_nation;
        for (const entity_id sid : run->land.specialists)   // BL-1407: the charter record
            if (const auto cit = w.gen_charters.find(sid); cit != w.gen_charters.end())
                ++by_nation[cit->second.home_nation];
            else
                ++by_nation[null_entity];   // closed at the fold
        row.specialist_nations = static_cast<int>(by_nation.size());
        int most = 0;
        for (const auto& [nation, n] : by_nation)   // ascending id: a tie keeps the lower
            if (n > most)
            {
                most               = n;
                row.largest_nation = nation;
            }
        row.largest_nation_share = row.specialists > 0
            ? static_cast<double>(most) / static_cast<double>(row.specialists) : 0.0;
    }
    row.at_land = count_corporations(w);

    if (row.budget_row)
    {
        // BL-1043: a stockpile row's budget is the one the SHIPPED BUILDER made
        // from this world's own stockpile, and its spend is the one the mirror
        // charged it at; every other row's is the instrument's.
        const bool stock_row = cfg.k == cost_config::kind::stockpile;
        if (stock_row && !run->land.stockpile_path)
            throw std::runtime_error("stockpile row '" + row.label + "' did not take the shipped "
                                     "path: no stockpile budget was built");
        const charter_budget&      bud   = stock_row ? run->land.stockpile.budget : *budget;
        // BL-1064: a stockpile row's spend is the one the shipped path CHARGED,
        // read back — a divisor row's price exists only once its stock does.
        const charter_spend_params spend = stock_row ? run->land.stockpile_spend : charter.spend;
        if (stock_row && bud.empty())
            throw std::runtime_error("stockpile row '" + row.label + "': the Industrialisation span is "
                                     "on but the stockpile budget is EMPTY — the row would measure "
                                     "today's world under a budget label");
        if (stock_row)
        {
            row.firm_price_points       = spend.firm_price_points;
            row.specialist_price_points = static_cast<long long>(spend.specialist_price_points());
        }
        row.refused         = report.refused;
        row.fell_back       = report.fell_back;
        row.points_budgeted = report.points_budgeted;
        row.points_spent    = report.points_spent;
        row.points_unspent  = report.points_unspent;
        // BL-1039 fix round: re-derived from the budget and the records, and a
        // FAILING check on every budget row (run_charter_cost), not the forced
        // row's alone.
        row.balance_fail    = charter_balance_failure(bud, report);
        row.balanced        = row.balance_fail.empty();
        for (const charter_unspent& u : report.unspent)
            row.unspent_by_reason[static_cast<std::size_t>(u.reason)] += u.points;
        row.budget_centres = static_cast<int>(bud.points().size());
        for (const auto& kv : bud.points())
        {
            row.richest_centre_points = std::max(row.richest_centre_points, kv.second);
            if (kv.second >= spend.specialist_price_of(kv.first))
                ++row.centres_affording_specialist;
        }
        measure_charter_spill(w, report, spend.window_radius, row.spec_spill, row.firm_spill);

        // BL-1039: the rules, checked NOW — as the landscape lands (a refused
        // row has no records, and nor has a row that FELL BACK: NR-910 laid the
        // no-budget world there, so there are no budget bodies to check — cold
        // review of BL-1044, finding 1).
        row.bodies             = report.bodies;
        row.budget_specialists = report.specialists;
        if (!report.refused && !report.fell_back)
            row.rule_check = check_charter_rules(w, bud, report, spend);
        // BL-1043's own readings, taken while this world is alive: the point
        // account, the opening capital, the extracted good, the density reading.
        if (stock_row)
        {
            measure_stockpile_row(w, run->land.stockpile, report, row);
            row.stockpile_fail += stockpile_price_failure(w, run->land.stockpile, spend, cfg);
            if (!row.stockpile_fail.empty())
            {
                row.balanced = false;
                row.balance_fail += row.stockpile_fail;
            }
        }
    }

    // The pins are the SPAN-OFF shipped world's, so only the legacy none row is
    // digested; the span control is a different world by construction (BL-1043).
    if (cfg.k == cost_config::kind::none && !cfg.span)
    {
        row.digested = true;
        digest_at_land(*run, row.dig);
    }

    if (row.build_only && !row.budget_row)
    {
        row.wall_ms = std::chrono::duration<double, std::milli>(clk::now() - wall0).count();
        return;
    }
    if (row.build_only)
    {
        const long long pcap =
            row.unspent_by_reason[static_cast<std::size_t>(charter_unspent_reason::province_cap)];
        row.forced_pass = row.budget_row && !row.refused && row.balanced && pcap > 0;
        std::printf("      FORCED PROVINCE CAP — SYNTHETIC TEST INPUT, build only:\n");
        print_charter_report(w, charter_mode::synthetic, *budget, charter.spend, report, sr,
                             cfg.legacy_specialists, cfg.legacy_firms, cfg.scale);
        std::printf("      %s  province_cap unspent %lld points (must be > 0); points %s; %s\n",
                    row.forced_pass ? "PASS" : "FAIL", pcap,
                    row.balanced ? "balanced" : "UNBALANCED",
                    row.refused ? "REFUSED (unexpected)" : "not refused");
        row.wall_ms = std::chrono::duration<double, std::milli>(clk::now() - wall0).count();
        return;
    }

    run_app_validation_settle(run->w, run->reg, k_settle_ticks, &row.val);
    if (row.digested)
        digest_at_settle(*run, row.dig);

    // app::seat_player (app.cpp:933), as build_and_seat does.
    const spawn_seat_result res =
        seat_player_corporation(run->w, run->params.seed, run->land.search.winner_score);
    if (row.digested)
        digest_at_seat(*run, res, row.dig);
    row.seated           = res.seated;
    row.floor_unmet      = res.floor_unmet;
    row.seat_specialists = res.major_count;
    row.shortlist        = res.shortlist_size;
    for (const spawn_seat_candidate& c : res.candidates)
        if (c.nation == res.seated)
        {
            row.seat_found   = true;
            row.seat_balance = c.balance;
            row.seat_solvent = c.solvent;
        }
    for (const entity_id sid : row.budget_specialists)
    {
        const auto it = run->w.gen_charters.find(sid);   // BL-1407: closed at the fold
        if (it == run->w.gen_charters.end())
            continue;
        ++row.specialists_at_seat;
        if (it->second.balance > 0.0f)   // spawn_seat_candidate's `solvent`
            ++row.specialists_solvent_at_seat;
    }
    {
        std::vector<double> trail;
        for (const spawn_seat_candidate& c : res.candidates)
            if (c.shortlisted)
                trail.push_back(static_cast<double>(c.trailing_net));
        row.trail_n = static_cast<int>(trail.size());
        if (!trail.empty())
        {
            const tick_summary t = summarise(trail);
            row.trail_min    = t.min;
            row.trail_median = t.median;
            row.trail_max    = t.max;
            int neg = 0;
            for (const double x : trail)
                if (x < 0.0)
                    ++neg;
            row.trail_neg_share = static_cast<double>(neg) / static_cast<double>(trail.size());
        }
    }
    row.at_seat = count_corporations(run->w);

    // The live window, after the seat: econ ticks continue from the validation run.
    run_app_live_window(run->w, run->reg, /*first_econ_step=*/k_settle_ticks, live_ticks, &row.live);

    row.val_sum  = summarise(row.val.tick_ms);
    row.live_sum = summarise(row.live.tick_ms);
    if (!row.live.strategic_evals_due.empty())
    {
        double due = 0.0;
        for (const int n : row.live.strategic_evals_due)
            due += n;
        row.strategic_evals_due_mean = due / static_cast<double>(row.live.strategic_evals_due.size());
    }
    row.wall_ms = std::chrono::duration<double, std::milli>(clk::now() - wall0).count();
}

std::string json_escape(const std::string& in)
{
    std::string out;
    out.reserve(in.size() + 8);
    for (const char ch : in)
    {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c == '"' || c == '\\') { out += '\\'; out += ch; }
        else if (c == '\n')        out += "\\n";
        else if (c < 0x20)
        {
            char buf[8];
            std::snprintf(buf, sizeof buf, "\\u%04x", c);
            out += buf;
        }
        else
            out += ch;
    }
    return out;
}

struct cost_options
{
    std::vector<double> scales = { 1.0, 2.0, 4.0 };
    /// --resource-cap on|off|both|sqrt, or a comma list of on/off/sqrt (BL-1039).
    /// `sqrt` runs once per --density-ceilings entry; the ceiling has no default.
    std::vector<charter_cap_rule> resource_caps = { charter_cap_rule::fixed, charter_cap_rule::lifted };
    std::vector<std::int32_t>     density_ceilings;
    std::vector<bool>   province_caps = { true };
    /// --specialist-prices: firm charters per specialist. [0] is the BASE price
    /// (the full scale cross, the extra row, the forced row); the rest are LADDER
    /// rungs, each run at `ladder_scales`.
    std::vector<std::int32_t> specialist_prices = { 4, 8 };
    /// --ladder-scales: the scales a ladder rung runs at (default 2x).
    std::vector<double> ladder_scales = { 2.0 };
    /// --ladder-scales all: a ladder rung runs at every --budget-scales entry.
    bool        ladder_all = false;
    bool        extra   = true;
    bool        forced  = true;
    bool        forced_only = false;
    int         forced_radius = 4;
    bool        forced_sparse = true;   ///< --forced-pick sparse (default) | richest
    int         live_ticks = 8;
    std::string out_path;
    std::string note;
    std::vector<std::string> argv;

    // --- BL-1043: `--budget stockpile`, the REAL budget ---
    /// The row's budget is the world's own stockpile, built by the shipped
    /// builder on a Industrialisation-span world. Off is BL-1033's synthetic mode,
    /// unchanged in every particular.
    bool stockpile = false;
    /// --firm-prices: POINTS per firm charter, a FIXED P_f axis (BL-1043 stage 1).
    /// Stockpile mode only (the synthetic spend's firm price is 1 point by
    /// construction). No default: the shipped rule derives the price instead.
    std::vector<std::int32_t> firm_prices;
    /// --price-divisors: BL-1064's axis — each row prices a firm charter at its
    /// world's whole stock over the divisor, the shipped rule. Stockpile mode
    /// only; never with --firm-prices. Default (neither given): the provisional
    /// shipped divisor halved, itself and doubled.
    std::vector<std::int64_t> price_divisors;
    /// --price-pairs D:M,...: BL-1064's PAIRED axis — each entry a divisor AND
    /// its own specialist price m, so a matrix can hold the seat ratio D/M while
    /// the divisor moves (Ben, 2026-09-21: the divisor answers live-play cost, m
    /// the seat menu). Never with --firm-prices, --price-divisors or
    /// --specialist-prices.
    std::vector<std::pair<std::int64_t, std::int32_t>> price_pairs;
    /// The span CONTROL row: the span world with no budget, the seat-menu
    /// anchor. --no-span-control drops it (one full row per seed).
    bool span_control = true;
    /// Which axes the command line set, so stockpile mode can refuse the ones
    /// that have no meaning on a real budget and default the ones that do.
    bool scales_set = false, ladder_set = false, caps_set = false, ceilings_set = false,
         prices_set = false, forced_flags_set = false;
};

/// BL-1064 — one entry on the stockpile mode's price axis: a FIXED firm price
/// (stage 1's rows) or a DIVISOR the world's stock is priced by, and the
/// specialist prices it runs at — the --specialist-prices list, or a pair's own
/// single m.
struct stockpile_price_entry
{
    std::int32_t              firm_price_points = 0;
    std::int64_t              price_divisor     = 0;
    std::vector<std::int32_t> specialist_prices;
};

/// The axis the options name: exactly one of --firm-prices, --price-divisors
/// (each crossed with --specialist-prices) or --price-pairs (each its own m).
std::vector<stockpile_price_entry> stockpile_price_axis(const cost_options& opt)
{
    std::vector<stockpile_price_entry> axis;
    for (const std::int32_t pf : opt.firm_prices)
        axis.push_back({ pf, 0, opt.specialist_prices });
    for (const std::int64_t d : opt.price_divisors)
        axis.push_back({ 0, d, opt.specialist_prices });
    for (const auto& [d, m] : opt.price_pairs)
        axis.push_back({ 0, d, { m } });
    return axis;
}

/// Budget rows per seed on the axis above, before the cap-rule, ceiling and
/// province-cap axes multiply them.
std::size_t stockpile_price_rows(const cost_options& opt)
{
    std::size_t n = 0;
    for (const stockpile_price_entry& pe : stockpile_price_axis(opt))
        n += pe.specialist_prices.size();
    return n;
}

struct cost_seed
{
    uint32_t    seed = 0;
    long long   legacy_1x = 0;
    std::size_t legacy_specialists = 0, legacy_firms = 0;
    bool        threw = false;
    std::string error;
    std::vector<cost_row> rows;
};

const char* build_type_label()
{
#ifdef NDEBUG
    return "Release (NDEBUG)";
#else
    return "DEBUG (NDEBUG unset) - these timings are NOT Release timings";
#endif
}

void write_cost_json(const std::string& path, const cost_options& opt,
                     const std::vector<cost_seed>& seeds,
                     // BL-1033 cold re-review: a refused scale used to exit before the
                     // JSON was written, leaving an --out file that read like a complete
                     // shorter run. An aborted run now says so on its face.
                     const char* aborted_reason = nullptr, uint32_t aborted_seed = 0)
{
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (f == nullptr)
    {
        std::printf("--out: cannot open '%s' for writing\n", path.c_str());
        return;
    }
    const auto b = [](bool v) { return v ? "true" : "false"; };
    // The `tool` string is what charter_cost_merge.js keys a run off: it stays
    // exactly this in BOTH budget modes, and `budget_mode` says which was run.
    std::fprintf(f, "{\n  \"tool\": \"player_seed_sweep --charter-cost\",\n");
    std::fprintf(f, "  \"item\": \"%s\",\n", opt.stockpile ? "BL-1043" : "BL-1033, BL-1039");
    std::fprintf(f, "  \"budget_mode\": \"%s\",\n", opt.stockpile ? "stockpile" : "synthetic");
    if (aborted_reason != nullptr)
        std::fprintf(f, "  \"aborted\": {\"reason\": \"%s\", \"seed\": %u, \"complete\": false},\n",
                     json_escape(aborted_reason).c_str(), aborted_seed);
    else
        std::fprintf(f, "  \"aborted\": null,\n");
    std::fprintf(f, "  \"synthetic_test_input\": %s,\n", b(!opt.stockpile));
    std::fprintf(f, "  \"synthetic_note\": \"%s\",\n",
                 json_escape(opt.stockpile
                     ? "BL-1043: NOT synthetic. Every budget row runs the Industrialisation span at epoch "
                       "0 (never epoch_year 1960) and spends the budget build_stockpile_budget makes "
                       "from the world's own stockpile, handed to the search and the winner's apply "
                       "as app::start_new_game_prelude hands it. Budget scales are not an axis. The "
                       "density_follows_cities reading is therefore meaningful."
                     : "SYNTHETIC TEST INPUT: seeded weights, never population; 1x = the none "
                       "row's chartered count on the same seed. Never a density-follows-cities "
                       "reading.").c_str());
    std::fprintf(f, "  \"build\": \"%s\",\n", build_type_label());
#ifdef _MSC_FULL_VER
    std::fprintf(f, "  \"msc_full_ver\": %lld,\n", static_cast<long long>(_MSC_FULL_VER));
#endif
    std::fprintf(f, "  \"note\": \"%s\",\n", json_escape(opt.note).c_str());
    std::fprintf(f, "  \"argv\": [");
    for (std::size_t i = 0; i < opt.argv.size(); ++i)
        std::fprintf(f, "%s\"%s\"", i ? ", " : "", json_escape(opt.argv[i]).c_str());
    std::fprintf(f, "],\n");
    std::fprintf(f, "  \"validation_ticks\": %d,\n  \"live_ticks\": %d,\n  \"search_thread_count\": %d,\n",
                 k_settle_ticks, opt.live_ticks,
                 shipped_search_params(0u).thread_count); // the campaign's own (BL-1136)
    if (opt.stockpile)
    {
        // BL-1043's P_f axis: points per firm charter, one row set per entry —
        // or BL-1064's divisor axis, which prices each world off its own stock.
        // A run carries one of the two; the other is an empty list.
        std::fprintf(f, "  \"firm_price_points\": null,\n  \"firm_prices_points\": [");
        for (std::size_t i = 0; i < opt.firm_prices.size(); ++i)
            std::fprintf(f, "%s%d", i ? ", " : "", static_cast<int>(opt.firm_prices[i]));
        std::fprintf(f, "],\n  \"price_divisors\": [");
        for (std::size_t i = 0; i < opt.price_divisors.size(); ++i)
            std::fprintf(f, "%s%lld", i ? ", " : "", static_cast<long long>(opt.price_divisors[i]));
        std::fprintf(f, "],\n  \"price_pairs_divisor_m\": [");
        for (std::size_t i = 0; i < opt.price_pairs.size(); ++i)
            std::fprintf(f, "%s[%lld, %d]", i ? ", " : "",
                         static_cast<long long>(opt.price_pairs[i].first),
                         static_cast<int>(opt.price_pairs[i].second));
        std::fprintf(f, "],\n  \"span_control_row\": %s,\n", b(opt.span_control));
        std::fprintf(f, "  \"specialist_prices_firm_charters\": ");
    }
    else
    std::fprintf(f, "  \"firm_price_points\": %d,\n  \"specialist_prices_firm_charters\": ",
                 static_cast<int>(synthetic_charter_spend().firm_price_points));
    // BL-1064: a pairs run reads no specialist list — each pair carries its own m
    // (price_pairs_divisor_m) — so the header says so rather than name the default.
    if (opt.stockpile && !opt.price_pairs.empty())
        std::fprintf(f, "null");
    else
    {
        std::fprintf(f, "[");
        for (std::size_t i = 0; i < opt.specialist_prices.size(); ++i)
            std::fprintf(f, "%s%d", i ? ", " : "", static_cast<int>(opt.specialist_prices[i]));
        std::fprintf(f, "]");
    }
    std::fprintf(f, ",\n  \"ladder_scales\": ");
    if (opt.ladder_all)
        std::fprintf(f, "\"all\"");
    else
    {
        std::fprintf(f, "[");
        for (std::size_t i = 0; i < opt.ladder_scales.size(); ++i)
            std::fprintf(f, "%s%g", i ? ", " : "", opt.ladder_scales[i]);
        std::fprintf(f, "]");
    }
    std::fprintf(f, ",\n  \"price_note\": \"%s\",\n",
                 json_escape("Every row carries firm_price_points, specialist_firm_charters and "
                             "specialist_price_points (= firm x charters); null on the none row, "
                             "which spends no budget. In a SYNTHETIC run specialist_prices_firm_charters[0] "
                             "is the base price and later entries are ladder rungs run at ladder_scales; "
                             "in a STOCKPILE run it is the m axis crossed with the price axis, and null "
                             "in a --price-pairs run, where each pair in price_pairs_divisor_m carries "
                             "its own m. BL-1064: a row with a price_divisor was priced off its own "
                             "world's stockpile (stockpile.points_total / price_divisor, floored, at "
                             "least 1), so its firm_price_points is the price it CHARGED and differs "
                             "per seed.").c_str());
    std::fprintf(f, "  \"timing_note\": \"%s\",\n",
                 json_escape("tick_ms times app::step_economy laps 0-5 only (phase 5 = standings + "
                             "convoy credit + firm exits, compute_corp_standings mirrored). Laps 6-8 "
                             "- agency comms, battle dispatches, persona counsel, the history "
                             "recorders, the strategy readout - are NOT run and NOT timed, so val and "
                             "live ms per tick are a LOWER BOUND on the app's step_economy that "
                             "widens with density. Wall clock: only as clean as the machine was quiet.").c_str());
    std::fprintf(f, "  \"strategic_evals_due_note\": \"%s\",\n",
                 json_escape("A COUNT, not a cost driver: corporations corp_strategic_eval_due names "
                             "at each live tick's day tick. post_persona_counsel evaluates at most the "
                             "one open-channel corporation per tick (BL-398, "
                             "session_history.cpp:206-220), so its live cost does not scale with "
                             "corporation count.").c_str());
    std::fprintf(f, "  \"rules_note\": \"%s\",\n",
                 json_escape("BL-1039 (Ben's rulings 2026-09-18). resource_cap_rule: fixed = BL-1033's "
                             "rcap on (per_resource_firm_cap per good per body), lifted = rcap off (no "
                             "per-good cap); both fill biggest gap first. sqrt_capital = max(c, floor(c "
                             "sqrt(B / B_ref))) under density_ceiling, goods filled IN TURN (a firm per "
                             "good each pass, ascending resource index, up to its cap; construction "
                             "capacity provisioned first, outside the turn), with c = "
                             "per_resource_firm_cap, B = the body's points on FIRMS (each "
                             "nation-resolved centre's points net of the specialist price it affords, in "
                             "whole firm charters), G = goods whose consumer + upkeep + construction "
                             "demand is > 0 on the body BEFORE the walk, B_ref = c x |G| x firm price, so "
                             "cap(B_ref) == c exactly. A specialist's capital is today's draw (400 +/- "
                             "40%). bodies[].firms_by_good: firms per good as the selection chartered "
                             "them; bodies[].turn: the turn's spread (sqrt only). checks: taken as the "
                             "landscape lands. seat: the seated corporation's balance after the "
                             "validation run and solvent = balance > 0.").c_str());
    std::fprintf(f, "  \"tick_phases\": [");
    for (int i = 0; i < k_app_tick_phase_count; ++i)
        std::fprintf(f, "%s\"%s\"", i ? ", " : "", k_app_tick_phase_names[i]);
    std::fprintf(f, "],\n  \"unspent_reasons\": [");
    for (int i = 0; i < charter_unspent_reason_count; ++i)
        std::fprintf(f, "%s\"%s\"", i ? ", " : "",
                     charter_unspent_reason_name(static_cast<charter_unspent_reason>(i)));
    std::fprintf(f, "],\n  \"seeds\": [\n");
    for (std::size_t si = 0; si < seeds.size(); ++si)
    {
        const cost_seed& s = seeds[si];
        std::fprintf(f, "    {\n      \"seed\": %u,\n      \"threw\": %s,\n      \"error\": \"%s\",\n",
                     s.seed, b(s.threw), json_escape(s.error).c_str());
        std::fprintf(f, "      \"legacy_1x\": %lld,\n"
                        "      \"legacy_specialists\": %zu,\n      \"legacy_firms\": %zu,\n"
                        "      \"configs\": [\n",
                     s.legacy_1x, s.legacy_specialists, s.legacy_firms);
        for (std::size_t ri = 0; ri < s.rows.size(); ++ri)
        {
            const cost_row& r = s.rows[ri];
            const char* kind = r.cfg.k == cost_config::kind::none ? "none"
                             : r.cfg.k == cost_config::kind::synthetic ? "synthetic"
                             : r.cfg.k == cost_config::kind::stockpile ? "stockpile" : "forced";
            const char* sep  = ri + 1 < s.rows.size() ? "," : "";
            std::fprintf(f, "        {\n");
            // `resource_cap` keeps BL-1033's boolean for the two legacy rules and
            // is null under sqrt_capital, which is neither.
            const char* rcap = r.cfg.resource_cap_rule == charter_cap_rule::fixed    ? "true"
                             : r.cfg.resource_cap_rule == charter_cap_rule::lifted   ? "false"
                                                                                     : "null";
            // BL-1043: `span` is the Industrialisation span at epoch 0 for this row's
            // world; a `none` row with span true is the no-budget control.
            std::fprintf(f, "          \"span\": %s,\n", b(r.cfg.span));
            std::fprintf(f, "          \"label\": \"%s\", \"kind\": \"%s\", \"scale\": %g, "
                            "\"resource_cap\": %s, \"resource_cap_rule\": \"%s\", "
                            "\"density_ceiling\": %d, "
                            "\"province_cap\": %s, \"window_radius\": %d,\n",
                         json_escape(r.label).c_str(), kind, r.cfg.scale, rcap,
                         charter_cap_rule_name(r.cfg.resource_cap_rule),
                         static_cast<int>(r.cfg.resource_cap_rule == charter_cap_rule::sqrt_capital
                                              ? r.cfg.density_ceiling : 0),
                         b(r.cfg.province_cap), r.cfg.window_radius);
            if (r.budget_row)
            {
                std::fprintf(f, "          \"firm_price_points\": %d, \"specialist_firm_charters\": %d, "
                                "\"specialist_price_points\": %lld,",
                             static_cast<int>(r.firm_price_points),
                             static_cast<int>(r.specialist_firm_charters), r.specialist_price_points);
                // BL-1064: a divisor row's price is its world's stock over this.
                if (r.price_divisor != 0)
                    std::fprintf(f, " \"price_divisor\": %lld,\n", r.price_divisor);
                else
                    std::fprintf(f, " \"price_divisor\": null,\n");
            }
            else
                std::fprintf(f, "          \"firm_price_points\": null, \"specialist_firm_charters\": null, "
                                "\"specialist_price_points\": null, \"price_divisor\": null,\n");
            std::fprintf(f, "          \"threw\": %s, \"error\": \"%s\", \"wall_ms\": %.1f, "
                            "\"generation_ms\": %.1f, \"build_only\": %s, \"stopped_at_land\": %s",
                         b(r.threw), json_escape(r.error).c_str(), r.wall_ms, r.base_ms,
                         b(r.build_only), b(r.stopped_at_land));
            if (r.threw || r.stopped_at_land)
            {
                std::fprintf(f, "\n        }%s\n", sep);
                continue;
            }
            if (r.budget_row)
            {
                std::fprintf(f, ",\n          \"budget\": { \"points_budgeted\": %lld, \"points_spent\": %lld, "
                                "\"points_unspent\": %lld, \"balanced\": %s, \"balance_fail\": \"%s\", "
                                "\"refused\": %s, \"fell_back\": %s, "
                                "\"centres\": %d, \"richest_centre_points\": %d, "
                                "\"centres_affording_specialist\": %d, \"unspent_by_reason\": {",
                             r.points_budgeted, r.points_spent, r.points_unspent, b(r.balanced),
                             json_escape(r.balance_fail).c_str(),
                             b(r.refused), b(r.fell_back), r.budget_centres, r.richest_centre_points,
                             r.centres_affording_specialist);
                for (int i = 0; i < charter_unspent_reason_count; ++i)
                    std::fprintf(f, "%s\"%s\": %lld", i ? ", " : " ",
                                 charter_unspent_reason_name(static_cast<charter_unspent_reason>(i)),
                                 r.unspent_by_reason[static_cast<std::size_t>(i)]);
                const auto spill = [&](const charter_spill& sp) {
                    std::fprintf(f, "{ \"anchor_in\": %d, \"anchor_out\": %d, \"secondary_in\": %d, "
                                    "\"secondary_out\": %d, \"unresolved\": %d, \"farthest_tiles\": %.2f }",
                                 sp.anchor_in, sp.anchor_out, sp.second_in, sp.second_out,
                                 sp.unresolved, std::sqrt(static_cast<double>(sp.far_d2)));
                };
                std::fprintf(f, " },\n            \"holdings_specialist\": ");
                spill(r.spec_spill);
                std::fprintf(f, ", \"holdings_firm\": ");
                spill(r.firm_spill);
                std::fprintf(f, ",\n            \"holdings_inside_window\": %d, \"holdings_outside_window\": %d }",
                             r.spec_spill.anchor_in + r.spec_spill.second_in
                                 + r.firm_spill.anchor_in + r.firm_spill.second_in,
                             r.spec_spill.anchor_out + r.spec_spill.second_out
                                 + r.firm_spill.anchor_out + r.firm_spill.second_out);
                // BL-1039: the rules, per body, and the at-land checks.
                std::fprintf(f, ",\n          \"rules\": { \"per_resource_firm_cap\": %d, "
                                "\"max_firms_per_body\": %d, \"density_ceiling\": %d, "
                                "\"fill\": \"%s\" }",
                             static_cast<int>(r.per_resource_firm_cap),
                             static_cast<int>(r.max_firms_per_body), static_cast<int>(r.density_ceiling),
                             r.cfg.resource_cap_rule == charter_cap_rule::sqrt_capital
                                 ? "in_turn" : "biggest_gap_first");
                std::fprintf(f, ",\n          \"bodies\": [");
                for (std::size_t bi = 0; bi < r.bodies.size(); ++bi)
                {
                    const charter_body_record& br = r.bodies[bi];
                    std::fprintf(f, "%s\n            { \"body\": %u, \"firm_points\": %lld, "
                                    "\"goods_in_g\": %d, \"goods\": [",
                                 bi ? "," : "", br.body, static_cast<long long>(br.firm_points),
                                 br.goods_in_g);
                    for (std::size_t gi = 0; gi < br.goods.size(); ++gi)
                        std::fprintf(f, "%s\"%s\"", gi ? ", " : "",
                                     resource_names::name_of(static_cast<resource_type>(br.goods[gi])).c_str());
                    std::fprintf(f, "], \"reference_points\": %lld, \"per_good_cap\": %d, "
                                    "\"density_ceiling\": %d, \"even_share\": %d, "
                                    "\"even_share_extra\": %d, \"firms\": %d, \"firms_by_good\": {",
                                 static_cast<long long>(br.reference_points),
                                 static_cast<int>(br.per_good_cap), static_cast<int>(br.density_ceiling),
                                 static_cast<int>(br.even_share), static_cast<int>(br.even_share_extra),
                                 static_cast<int>(br.firms));
                    bool first_good = true;
                    for (std::size_t g = 0; g < br.firms_by_good.size(); ++g)
                        if (br.firms_by_good[g] > 0)
                        {
                            std::fprintf(f, "%s\"%s\": %d", first_good ? " " : ", ",
                                         resource_names::name_of(static_cast<resource_type>(g)).c_str(),
                                         static_cast<int>(br.firms_by_good[g]));
                            first_good = false;
                        }
                    std::fprintf(f, " }");
                    if (r.cfg.resource_cap_rule == charter_cap_rule::sqrt_capital)
                    {
                        const charter_turn_reading t = read_turn(br);
                        std::fprintf(f, ", \"turn\": { \"goods\": %d, \"goods_without_firm\": %d, "
                                        "\"fewest\": %d, \"most\": %d }",
                                     t.goods_in_turn, t.goods_without_firm, t.fewest, t.most);
                    }
                    std::fprintf(f, " }");
                }
                std::fprintf(f, "%s]", r.bodies.empty() ? "" : "\n          ");
                std::fprintf(f, ",\n          \"checks_at_land\": { \"pass\": %s, \"fail\": \"%s\" }",
                             b(r.rule_check.pass), json_escape(r.rule_check.fail).c_str());
                // BL-1043 — the REAL budget's own readings.
                if (r.stockpile_row)
                {
                    std::fprintf(f, ",\n          \"stockpile\": { \"points_total\": %lld, "
                                    "\"points_to_centres\": %lld, \"regions\": %d, \"centres\": %d, "
                                    "\"rejected\": %s, \"account_closes\": %s, \"account_fail\": \"%s\", "
                                    "\"unspent_by_reason\": {",
                                 r.stock_points_total, r.stock_to_centres, r.stock_regions,
                                 r.stock_centres, b(r.stock_rejected), b(r.stockpile_fail.empty()),
                                 json_escape(r.stockpile_fail).c_str());
                    for (int i = 0; i < stockpile_unspent_reason_count; ++i)
                        std::fprintf(f, "%s\"%s\": %lld", i ? ", " : " ",
                                     stockpile_unspent_reason_name(
                                         static_cast<stockpile_unspent_reason>(i)),
                                     r.stock_unspent[static_cast<std::size_t>(i)]);
                    std::fprintf(f, " } }");
                    std::fprintf(f, ",\n          \"specialist_capital_at_land\": { \"n\": %d, "
                                    "\"min\": %.1f, \"median\": %.1f, \"max\": %.1f, \"mean\": %.1f, "
                                    "\"opening_at_zero_or_less\": %d, \"draw\": \"400 +/-40%% with the "
                                    "focus premium (NR-895)\" }",
                                 r.spec_cap_n, r.spec_cap_min, r.spec_cap_median, r.spec_cap_max,
                                 r.spec_cap_mean, r.spec_cap_zero);
                    std::fprintf(f, ",\n          \"chartered_vs_extracted\": { "
                                    "\"extraction_buildings\": %d, \"as_chartered\": %d, "
                                    "\"differ\": %d, \"top_mismatches\": \"%s\" }",
                                 r.extraction_buildings, r.extraction_match, r.extraction_differ,
                                 json_escape(r.extraction_mismatches).c_str());
                    std::fprintf(f, ",\n          \"density_follows_cities\": { \"rho_all_centres\": "
                                    "%.4f, \"n_all_centres\": %d, \"rho_budgeted_centres\": %.4f, "
                                    "\"n_budgeted_centres\": %d, \"centres_holding_a_firm\": %d, "
                                    "\"rho_budget_points_vs_population\": %.4f, "
                                    "\"measure\": \"Spearman rank correlation, firms chartered to a "
                                    "centre against its population; ties take the average rank. "
                                    "rho_budget_points_vs_population is the upstream half: the "
                                    "centre's stockpile points against its population.\" }",
                                 r.rho_all, r.rho_all_n, r.rho_budget, r.rho_budget_n,
                                 r.centres_with_firms, r.rho_points);
                }
                if (r.cfg.k == cost_config::kind::forced)
                    std::fprintf(f, ",\n          \"forced_province_cap_pass\": %s, \"forced_pick\": \"%s\", "
                                    "\"forced_centre\": %u",
                                 b(r.forced_pass), r.cfg.forced_pick_sparse ? "sparse" : "richest",
                                 r.cfg.forced_centre);
            }
            std::fprintf(f, ",\n          \"landscape\": { \"specialists\": %zu, \"firms\": %zu, "
                            "\"any_specialist\": %s, \"specialist_nations\": %d, "
                            "\"largest_nation_share\": %.4f, \"largest_nation\": %u,\n"
                            "            \"corporations_at_land\": %d, \"background_at_land\": %d, "
                            "\"busiest_body_at_land\": %u, \"busiest_body_corporations_at_land\": %d, "
                            "\"busiest_body_background_at_land\": %d }",
                         r.specialists, r.firms, b(r.any_specialist), r.specialist_nations,
                         r.largest_nation_share, r.largest_nation, r.at_land.corps,
                         r.at_land.background, r.at_land.busiest, r.at_land.busiest_corps,
                         r.at_land.busiest_background);
            std::fprintf(f, ",\n          \"search\": { \"evaluations\": %d, \"accepted\": %d, "
                            "\"seed_eval_ms\": %.1f, \"proposal_wall_ms_per_eval\": %.1f, \"search_ms\": %.1f, "
                            "\"landscape_phase_ms\": %.1f, \"round_ms\": [",
                         r.evaluations, r.accepted, r.seed_eval_ms, r.proposal_wall_ms_per_eval, r.search_ms,
                         r.landscape_ms);
            for (std::size_t i = 0; i < r.round_ms.size(); ++i)
                std::fprintf(f, "%s%.1f", i ? ", " : "", r.round_ms[i]);
            std::fprintf(f, "] }");
            if (r.build_only)
            {
                if (r.digested)
                    std::fprintf(f, ",\n          \"digests\": { \"search\": \"%016" PRIX64 "\", \"land\": \"%016"
                                    PRIX64 "\", \"pinned\": %s, \"match_search_and_land\": %s }",
                                 r.dig.search, r.dig.land, b(r.pinned), b(r.digest_match));
                std::fprintf(f, "\n        }%s\n", sep);
                continue;
            }
            const auto ticks = [&](const char* name, const app_tick_timing& t, const tick_summary& ts,
                                   bool live) {
                std::fprintf(f, ",\n          \"%s\": { \"n\": %d, \"median_ms\": %.2f, \"mean_ms\": %.2f, "
                                "\"min_ms\": %.2f, \"max_ms\": %.2f, \"tick_ms\": [",
                             name, ts.n, ts.median, ts.mean, ts.min, ts.max);
                for (std::size_t i = 0; i < t.tick_ms.size(); ++i)
                    std::fprintf(f, "%s%.2f", i ? ", " : "", t.tick_ms[i]);
                std::fprintf(f, "], \"phase_ms_sum\": {");
                for (int i = 0; i < k_app_tick_phase_count; ++i)
                    std::fprintf(f, "%s\"%s\": %.2f", i ? ", " : " ", k_app_tick_phase_names[i],
                                 t.phase_ms[i]);
                std::fprintf(f, " }");
                if (live)
                    std::fprintf(f, ", \"between_ticks_ms_sum\": %.2f", t.between_ms);
                std::fprintf(f, ", \"lower_bound\": true }");
            };
            ticks("validation_ticks", r.val, r.val_sum, false);
            ticks("live_ticks", r.live, r.live_sum, true);
            char seat_bal[48] = "null";
            if (r.seat_found && std::isfinite(r.seat_balance))
                std::snprintf(seat_bal, sizeof seat_bal, "%.4f", static_cast<double>(r.seat_balance));
            std::fprintf(f, ",\n          \"seat\": { \"seated\": %u, \"floor_unmet\": %s, "
                            "\"specialists\": %d, \"shortlist\": %d, \"trailing_net_n\": %d, "
                            "\"trailing_net_min\": %.1f, \"trailing_net_median\": %.1f, "
                            "\"trailing_net_max\": %.1f, \"trailing_net_negative_share\": %.4f, "
                            "\"corporations_at_seat\": %d, \"background_at_seat\": %d,\n"
                            "            \"busiest_body_at_seat\": %u, "
                            "\"busiest_body_corporations_at_seat\": %d, "
                            "\"busiest_body_background_at_seat\": %d,\n"
                            "            \"seat_balance\": %s, \"seat_solvent\": %s, "
                            "\"budget_specialists_standing\": %d, \"budget_specialists_solvent\": %d }",
                         r.seated, b(r.floor_unmet), r.seat_specialists, r.shortlist, r.trail_n,
                         r.trail_min, r.trail_median, r.trail_max, r.trail_neg_share,
                         r.at_seat.corps, r.at_seat.background, r.at_seat.busiest,
                         r.at_seat.busiest_corps, r.at_seat.busiest_background, seat_bal,
                         r.seat_found ? b(r.seat_solvent) : "null",
                         r.specialists_at_seat, r.specialists_solvent_at_seat);
            // A COUNT, kept apart from the timings (strategic_evals_due_note).
            std::fprintf(f, ",\n          \"strategic_evals_due\": { \"count_not_cost\": true, "
                            "\"mean\": %.2f, \"per_live_tick\": [", r.strategic_evals_due_mean);
            for (std::size_t i = 0; i < r.live.strategic_evals_due.size(); ++i)
                std::fprintf(f, "%s%d", i ? ", " : "", r.live.strategic_evals_due[i]);
            std::fprintf(f, "] }");
            if (r.digested)
                std::fprintf(f, ",\n          \"digests\": { \"search\": \"%016" PRIX64 "\", \"land\": \"%016"
                                PRIX64 "\", \"settle\": \"%016" PRIX64 "\", \"seat\": \"%016" PRIX64
                                "\", \"pinned\": %s, \"match\": %s, \"diff\": \"%s\" }",
                             r.dig.search, r.dig.land, r.dig.settle, r.dig.seat, b(r.pinned),
                             b(r.digest_match), json_escape(r.digest_diff).c_str());
            std::fprintf(f, "\n        }%s\n", sep);
        }
        std::fprintf(f, "      ]\n    }%s\n", si + 1 < seeds.size() ? "," : "");
    }
    std::fprintf(f, "  ]\n}\n");
    std::fclose(f);
}

/// The table's legend and column heads. Every price in it is read from the spend
/// params the rows run on (synthetic_charter_spend's firm price, the
/// --specialist-prices ladder), never restated as a literal.
void print_cost_table_header(const cost_options& opt)
{
    const charter_spend_params spend = synthetic_charter_spend();
    if (opt.stockpile)
    {
        // BL-1043: the same columns, a different budget. Only the first sentence
        // and the price legend change — everything below is BL-1033's legend.
        std::string prices;
        if (!opt.price_pairs.empty())   // BL-1064: (divisor, m) pairs, m their own
        {
            prices = "DERIVED per world as the whole stock over a divisor, in (divisor, m) PAIRS {";
            for (std::size_t i = 0; i < opt.price_pairs.size(); ++i)
                text_appendf(prices, "%s(%lld, m%d)", i ? ", " : "",
                             static_cast<long long>(opt.price_pairs[i].first),
                             static_cast<int>(opt.price_pairs[i].second));
            prices += "} — each pair runs at its OWN m, not the specialist list below (the "
                      "shipped rule, NR-907; fP is what the row CHARGED)";
        }
        else if (!opt.price_divisors.empty())   // BL-1064: the stock over each divisor
        {
            prices = "DERIVED per world as the whole stock over a divisor in {";
            for (std::size_t i = 0; i < opt.price_divisors.size(); ++i)
                text_appendf(prices, "%s%lld", i ? ", " : "",
                             static_cast<long long>(opt.price_divisors[i]));
            prices += "} (the shipped rule, NR-907; fP is what the row CHARGED)";
        }
        else
        {
            prices = "FIXED in points {";
            for (std::size_t i = 0; i < opt.firm_prices.size(); ++i)
                text_appendf(prices, "%s%d", i ? ", " : "", static_cast<int>(opt.firm_prices[i]));
            prices += "}";
        }
        std::string ms;
        if (!opt.price_pairs.empty())
            ms = "each pair's own";
        else
            for (std::size_t i = 0; i < opt.specialist_prices.size(); ++i)
                text_appendf(ms, "%s%d", i ? ", " : "", static_cast<int>(opt.specialist_prices[i]));
        std::printf("  THE REAL BUDGET on every stockpile row: the world's own industry-point "
                    "stockpile (build_stockpile_budget, BL-1042) on a Industrialisation-span world at "
                    "EPOCH 0 — never epoch_year 1960. Budget SCALES are not an axis here and are "
                    "refused: there is no scale to apply to a world's own stockpile. MATRIX: firm "
                    "price P_f %s x specialist price m in firm charters {%s}. fP firm "
                    "price in points, sFC specialist price in firm charters, sPts specialist price "
                    "in points ('-' on a none row: it spends no budget) | unspent points by reason "
                    "| anyS a specialist exists, natSh largest one-nation share of specialists | "
                    "holdings inside/outside the window | corps/bg at land | search evaluations, "
                    "seed-candidate ms, per-proposal mean ms | val and live ms per economy tick "
                    "over step_economy laps 0-5 ONLY — a LOWER BOUND on the app's tick that widens "
                    "with density | shortlist, trailing net over it, negative share | evalsDue = "
                    "strategic evals due per live tick (count), NOT a cost. ceil = unspent as "
                    "density_ceiling; late = late_shortfall, refsd = refused, share = "
                    "share_unplaced, nospec = no_specialist (NR-910), chain = chain_infeasible (BL-1185), unpr = unproducible (BL-1197), grid = no_short_grid_ground (BL-1232) — the fourteen reason columns sum "
                    "to the row's unspent total. Under "
                    "each stockpile row: the rule line, one line per body (B on firms, G, B_ref, "
                    "per-good cap, firms PER GOOD, the turn's spread), the at-land checks, the "
                    "seat, then the stockpile's OWN point account (carve_dropped is the "
                    "dropped-centre reason), the seat menu against both baselines, the specialists' "
                    "opening capital, the chartered good against the extracted one, the "
                    "density-follows-cities reading and the tick ratio with its phase split.\n",
                    prices.c_str(), ms.c_str());
        std::printf("  %-52s %7s %3s %8s | %4s %5s | %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s | %4s %5s | "
                    "%11s | %9s | %5s %7s %7s | %15s | %15s | %5s %26s %5s | %8s\n",
                    "config", "fP", "sFC", "sPts", "spec", "firms", "no_gap", "prov", "window",
                    "body", "ceil", "remain", "nonat", "late", "refsd", "share", "nospec", "chain", "unpr", "grid", "anyS", "natSh",
                    "hold in/out", "corps/bg", "evals", "seed_ms", "wall/ev", "val med/mean",
                    "live med/mean", "short", "trail8 min/med/max", "neg%", "evalsDue");
        return;
    }
    std::string ladder;
    for (std::size_t i = 0; i < opt.specialist_prices.size(); ++i)
    {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%s%d firm charters = %lld points%s", i ? ", " : "",
                      static_cast<int>(opt.specialist_prices[i]),
                      static_cast<long long>(spend.firm_price_points)
                          * static_cast<long long>(opt.specialist_prices[i]),
                      i == 0 ? " (base)" : "");
        ladder += buf;
    }
    std::printf("  SYNTHETIC TEST INPUT on every budget row (seeded weights, never population). "
                "PRICES per row: firm = %d point(s); specialist ladder %s. fP firm price in points, "
                "sFC specialist price in firm charters, sPts specialist price in points ('-' on the "
                "none row: it spends no budget) | unspent points by reason | anyS a specialist exists, "
                "natSh largest one-nation share of specialists | holdings inside/outside the window | "
                "corps/bg at land | search evaluations, seed-candidate ms, per-proposal mean ms | val "
                "and live ms per economy tick over step_economy laps 0-5 ONLY — a LOWER BOUND on the "
                "app's tick that widens with density: agency comms, battle dispatches, persona "
                "counsel, the history recorders and the strategy readout are NOT timed | shortlist, "
                "trailing net over it, negative share | evalsDue = strategic evals due per live tick "
                "(count) — NOT a cost: BL-398 bounds counsel's export and evaluation to the one "
                "open-channel corporation per tick, so only its sort and channel walk follow density. "
                "BL-1039: ceil = unspent as density_ceiling; BL-1060: late = late_shortfall, refsd = "
                "refused, share = share_unplaced (NR-905), nospec = no_specialist (NR-910) — the "
                "fourteen reason columns (chain = chain_infeasible, BL-1185; unpr = unproducible, BL-1197; grid = no_short_grid_ground, BL-1232) sum to the row's unspent total; under each budget row, the "
                "rule line "
                "(per-good cap rule and fill order, ceiling, guard), one line per body (B on firms, "
                "G, B_ref, per-good cap, firms per good, and under sqrt the turn's spread) and the "
                "at-land checks, and on every full row the seated corporation's balance and solvent "
                "flag\n",
                static_cast<int>(spend.firm_price_points), ladder.c_str());
    std::printf("  %-52s %3s %3s %4s | %4s %5s | %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s | %4s %5s | "
                "%11s | %9s | %5s %7s %7s | %15s | %15s | %5s %26s %5s | %8s\n",
                "config", "fP", "sFC", "sPts", "spec", "firms", "no_gap", "prov", "window", "body",
                "ceil", "remain", "nonat", "late", "refsd", "share", "nospec", "chain", "unpr", "grid", "anyS", "natSh", "hold in/out",
                "corps/bg", "evals",
                "seed_ms", "wall/ev", "val med/mean", "live med/mean", "short", "trail8 min/med/max",
                "neg%", "evalsDue");
}

/// BL-1039 — the rows' rule, body and check lines (budget rows only).
void print_cost_row_rules(const cost_row& r)
{
    if (!r.budget_row || r.refused)
        return;
    std::printf("  %-52s   rule: per-good cap %s (c %d), %s, density ceiling %d, guard %d; "
                "specialist capital: today's draw\n", "",
                charter_cap_rule_name(r.cfg.resource_cap_rule), static_cast<int>(r.per_resource_firm_cap),
                r.cfg.resource_cap_rule == charter_cap_rule::sqrt_capital ? "goods IN TURN"
                                                                          : "biggest gap first",
                static_cast<int>(r.density_ceiling), static_cast<int>(r.max_firms_per_body));
    char indent[80];
    std::snprintf(indent, sizeof indent, "  %-52s   ", "");
    charter_spend_report bodies_only;
    bodies_only.cap_rule = r.cfg.resource_cap_rule;
    bodies_only.bodies   = r.bodies;
    print_charter_bodies(bodies_only, indent);
    std::printf("  %-52s   checks at land (B, B_ref, the cap by definition, firms per good re-tallied, "
                "ceiling, guard, cap(B_ref) == c): %s%s\n", "",
                r.rule_check.pass ? "PASS" : "FAIL:", r.rule_check.pass ? "" : r.rule_check.fail.c_str());
}

/// @p wide widens the three price columns for BL-1043's stockpile prices (a firm
/// costs thousands of points there, not one); the table is otherwise identical.
void print_cost_row(const cost_row& r, bool wide = false)
{
    if (r.threw)
    {
        std::printf("  %-52s THREW: %s\n", r.label.c_str(), r.error.c_str());
        return;
    }
    char fp[16] = "-", sfc[16] = "-", spts[24] = "-";
    if (r.budget_row)
    {
        std::snprintf(fp, sizeof fp, "%d", static_cast<int>(r.firm_price_points));
        std::snprintf(sfc, sizeof sfc, "%d", static_cast<int>(r.specialist_firm_charters));
        std::snprintf(spts, sizeof spts, "%lld", r.specialist_price_points);
    }
    const char* price_fmt = wide ? "  %-52s %7s %3s %8s |" : "  %-52s %3s %3s %4s |";
    if (r.stopped_at_land)
    {
        std::printf(price_fmt, r.label.c_str(), fp, sfc, spts);
        std::printf(" stopped as the landscape landed: nothing measured\n");
        return;
    }
    const auto u = [&](charter_unspent_reason why) {
        return r.unspent_by_reason[static_cast<std::size_t>(why)];
    };
    char hold[32] = "-";
    if (r.budget_row)
        std::snprintf(hold, sizeof hold, "%d/%d",
                      r.spec_spill.anchor_in + r.spec_spill.second_in + r.firm_spill.anchor_in
                          + r.firm_spill.second_in,
                      r.spec_spill.anchor_out + r.spec_spill.second_out + r.firm_spill.anchor_out
                          + r.firm_spill.second_out);
    char corps[32];
    std::snprintf(corps, sizeof corps, "%d/%d", r.at_land.corps, r.at_land.background);
    // EVERY reason has a column, so the row sums to its unspent total; a reason
    // appended to the enum must add its column here.
    static_assert(charter_unspent_reason_count == 14, "a charter_unspent_reason has no cost-table column");
    std::printf(price_fmt, r.label.c_str(), fp, sfc, spts);
    std::printf(" %4zu %5zu | %6lld %6lld %6lld %6lld %6lld %6lld %6lld %6lld %6lld "
                "%6lld %6lld %6lld %6lld %6lld | %4s %5.2f | %11s | %9s | %5d %7.0f %7.0f",
                r.specialists, r.firms,
                u(charter_unspent_reason::no_gap), u(charter_unspent_reason::province_cap),
                u(charter_unspent_reason::window_exhausted), u(charter_unspent_reason::body_cap),
                u(charter_unspent_reason::density_ceiling),
                u(charter_unspent_reason::remainder), u(charter_unspent_reason::no_nation),
                u(charter_unspent_reason::late_shortfall), u(charter_unspent_reason::refused),
                u(charter_unspent_reason::share_unplaced), u(charter_unspent_reason::no_specialist),
                u(charter_unspent_reason::chain_infeasible),
                u(charter_unspent_reason::unproducible),
                u(charter_unspent_reason::no_short_grid_ground),
                r.any_specialist ? "yes" : "NO", r.largest_nation_share, hold, corps,
                r.evaluations, r.seed_eval_ms, r.proposal_wall_ms_per_eval);
    if (r.build_only)
    {
        std::printf(" | %15s | %15s | build only%s\n", "-", "-",
                    !r.budget_row ? "" : r.forced_pass ? ": PASS" : ": FAIL");
        std::printf("  %-52s   busiest body AT LAND %u: %d corps, %d bg; AT SEAT: not reached (build only)\n",
                    "", r.at_land.busiest, r.at_land.busiest_corps, r.at_land.busiest_background);
        print_cost_row_rules(r);
        if (r.digested)
            std::printf("  %-52s   digests D_search %016" PRIX64 " D_land %016" PRIX64 " — %s\n", "",
                        r.dig.search, r.dig.land,
                        !r.pinned ? "no pinned row for this seed"
                        : r.digest_match ? "MATCH the BL-1031 pins (search and land only: build-only row)"
                                         : "DIFFER from the pins");
        return;
    }
    // The timings, then the seat, then the due COUNT last — apart from the timings.
    std::printf(" | %7.1f/%-7.1f | %7.1f/%-7.1f | %5d %8.0f/%8.0f/%8.0f %5.1f | %8.1f\n",
                r.val_sum.median, r.val_sum.mean, r.live_sum.median, r.live_sum.mean,
                r.shortlist, r.trail_min, r.trail_median, r.trail_max, 100.0 * r.trail_neg_share,
                r.strategic_evals_due_mean);
    std::printf("  %-52s   points %lld = %lld + %lld [%s%s]; generation %.0f ms; landscape phase %.0f ms "
                "(search %.0f ms); row wall %.0f ms; seated %u%s\n",
                "", r.points_budgeted, r.points_spent, r.points_unspent,
                r.budget_row ? (r.balanced ? "balanced" : "UNBALANCED — FAILS the run:") : "no budget",
                r.budget_row ? r.balance_fail.c_str() : "",
                r.base_ms, r.landscape_ms, r.search_ms, r.wall_ms,
                r.seated, r.floor_unmet ? " (floor UNMET)" : "");
    std::printf("  %-52s   corps/bg AT LAND %d/%d, AT SEAT %d/%d; busiest body AT LAND %u: %d corps, "
                "%d bg; busiest body AT SEAT %u: %d corps, %d bg\n",
                "", r.at_land.corps, r.at_land.background, r.at_seat.corps, r.at_seat.background,
                r.at_land.busiest, r.at_land.busiest_corps, r.at_land.busiest_background,
                r.at_seat.busiest, r.at_seat.busiest_corps, r.at_seat.busiest_background);
    // BL-1039: the seat's balance and solvent flag, on every full row.
    if (r.seat_found)
        std::printf("  %-52s   seat: corp %u balance %.1f, solvent %s", "", r.seated,
                    static_cast<double>(r.seat_balance), r.seat_solvent ? "yes" : "NO");
    else
        std::printf("  %-52s   seat: corp %u not among the ranked candidates", "", r.seated);
    if (r.budget_row)
        std::printf("; budget specialists solvent at the seat: %d of %d standing\n",
                    r.specialists_solvent_at_seat, r.specialists_at_seat);
    else
        std::printf("\n");
    print_cost_row_rules(r);
    const auto phases = [&](const char* name, const app_tick_timing& t) {
        std::printf("  %-52s   %s phase ms sums (lower bound):", "", name);
        for (int i = 0; i < k_app_tick_phase_count; ++i)
            std::printf(" %s %.0f", k_app_tick_phase_names[i], t.phase_ms[i]);
        std::printf("\n");
    };
    phases("val ", r.val);
    phases("live", r.live);
    if (r.digested)
    {
        const std::string verdict = !r.pinned ? "no pinned row for this seed (copy fidelity unchecked)"
            : r.digest_match ? "MATCH the BL-1031 pins: this row is the shipped start"
                             : "DIFFER from the pins:" + r.digest_diff;
        std::printf("  %-52s   digests %016" PRIX64 " %016" PRIX64 " %016" PRIX64 " %016" PRIX64
                    " — %s\n", "", r.dig.search, r.dig.land, r.dig.settle, r.dig.seat,
                    verdict.c_str());
    }
}

// --- BL-1043: what a stockpile row is read against, and the lines only it prints -

/// The two baselines a stockpile row is compared with: the LEGACY none row (span
/// off — the pinned shipped world, and the roster the seat-menu anchor names) and
/// the SPAN CONTROL (the same span world with no budget at all).
struct cost_baseline
{
    bool         set = false;
    std::size_t  specialists = 0, firms = 0;
    int          shortlist = 0;
    tick_summary val, live;
    std::array<double, k_app_tick_phase_count> live_phase{};
};

cost_baseline baseline_of(const cost_row& r)
{
    cost_baseline b;
    b.set         = !r.threw && !r.stopped_at_land && !r.build_only;
    b.specialists = r.specialists;
    b.firms       = r.firms;
    b.shortlist   = r.shortlist;
    b.val         = r.val_sum;
    b.live        = r.live_sum;
    for (int i = 0; i < k_app_tick_phase_count; ++i)
        b.live_phase[static_cast<std::size_t>(i)] = r.live.phase_ms[i];
    return b;
}

/// The lines a REAL budget earns: the point account (the stockpile's own
/// reasons, the dropped-centre one among them), the seat menu against both
/// baselines, the opening capital at the 400 +/-40% draw, the chartered good
/// against the extracted one, the density-follows-cities reading, and the tick
/// ratio with its phase split.
void print_stockpile_row_extras(const cost_row& r, const cost_baseline& legacy,
                                const cost_baseline& control)
{
    if (!r.stockpile_row || r.threw || r.stopped_at_land)
        return;
    const char* pad = "  %-52s   ";
    std::printf(pad, "");
    std::printf("REAL BUDGET: the world's own stockpile (build_stockpile_budget), Industrialisation "
                "span ON at epoch 0; only the prices and the rules are this row's\n");
    std::fputs(r.stockpile_text.c_str(), stdout);

    std::string control_seats = "not run";
    if (control.set)
        control_seats = std::to_string(control.specialists) + " / shortlist "
                      + std::to_string(control.shortlist);
    std::printf(pad, "");
    std::printf("seats: %zu specialist(s)%s, shortlist %d | legacy none %zu / shortlist %d | span "
                "control %s\n",
                r.specialists, r.specialists == 0 ? " — NO SPECIALIST ON THIS WORLD" : "",
                r.shortlist,
                legacy.set ? legacy.specialists : std::size_t{ 0 },
                legacy.set ? legacy.shortlist : 0, control_seats.c_str());
    std::printf(pad, "");
    std::printf("specialist capital AT LAND (the 400 +/-40%% draw, NR-895): n %d, min %.0f, median "
                "%.0f, max %.0f, mean %.0f; opening at ZERO or less: %d\n",
                r.spec_cap_n, r.spec_cap_min, r.spec_cap_median, r.spec_cap_max, r.spec_cap_mean,
                r.spec_cap_zero);
    std::printf(pad, "");
    std::printf("chartered good vs EXTRACTED good (BL-1039 r2: a works' feed site digs its "
                "tile's richest): %d extraction buildings, %d as chartered, %d differ%s%s\n",
                r.extraction_buildings, r.extraction_match, r.extraction_differ,
                r.extraction_mismatches.empty() ? "" : " — ",
                r.extraction_mismatches.c_str());
    std::printf(pad, "");
    std::printf("density follows cities (Spearman rho, firms chartered to a centre vs its "
                "population — MEANINGFUL because the budget is the stockpile, not headcount): "
                "rho %+.3f over %d non-razed centres; rho %+.3f over the %d budgeted centres; "
                "%d centres hold a firm. Upstream: rho(budget points, population) %+.3f — does "
                "the CAPITAL follow cities before any spend does\n",
                r.rho_all, r.rho_all_n, r.rho_budget, r.rho_budget_n, r.centres_with_firms,
                r.rho_points);

    const auto ratio = [](double a, double b) { return b > 0.0 ? a / b : 0.0; };
    std::printf(pad, "");
    std::printf("tick ratio vs legacy none: val x%.2f, live x%.2f",
                legacy.set ? ratio(r.val_sum.median, legacy.val.median) : 0.0,
                legacy.set ? ratio(r.live_sum.median, legacy.live.median) : 0.0);
    if (control.set)
        std::printf("; vs span control: val x%.2f, live x%.2f",
                    ratio(r.val_sum.median, control.val.median),
                    ratio(r.live_sum.median, control.live.median));
    std::printf(" (medians)\n");
    std::printf(pad, "");
    std::printf("live phase ratio vs legacy none:");
    for (int i = 0; i < k_app_tick_phase_count; ++i)
        std::printf(" %s x%.2f", k_app_tick_phase_names[i],
                    legacy.set ? ratio(r.live.phase_ms[i], legacy.live_phase[static_cast<std::size_t>(i)])
                               : 0.0);
    std::printf("\n");
}

/// The forced row's centre, and why it was picked.
struct forced_pick
{
    entity_id centre = null_entity;
    bool      sparse = true;          ///< false: the synthetic budget's richest centre
    int       window_tiles = 0;       ///< the centre nation's tiles inside the window
    int       window_provinces = 0;   ///< distinct provinces among them
    bool      rung2_empty = false;    ///< nearest region is not the centre nation's own
};

/// SYNTHETIC TEST INPUT — where the forced row puts its points under
/// `--forced-pick sparse` (the default). The province cap stops a spend only where
/// a centre's window is WIDER than the provinces it spans and nothing wider can
/// absorb the charters, so the pick reads exactly that geometry and nothing else:
/// among non-razed centres on nation-owned tiles, prefer one whose rung 2 is EMPTY
/// (its nearest region is not its nation's own, so charter_place has only the
/// centre window), then the most nation tiles per distinct province inside the
/// window (radius @p radius, column-wrapped), then more tiles, then the lower id.
/// It never reads population and it is not a density reading — a fixture that
/// makes the `province_cap` branch reachable, chosen for its ground.
forced_pick pick_sparse_province_centre(const world& w, int radius)
{
    forced_pick best;
    std::unordered_map<std::uint64_t, entity_id> at;   // lookups only, never iterated
    at.reserve(w.tiles.size());
    const auto key = [](entity_id body, int x, int y) {
        return (static_cast<std::uint64_t>(body) << 32)
             ^ (static_cast<std::uint64_t>(static_cast<std::uint32_t>(y)) << 16)
             ^ static_cast<std::uint64_t>(static_cast<std::uint32_t>(x));
    };
    for (const auto& [tid, t] : w.tiles)
        at[key(t.body, t.grid_x, t.grid_y)] = tid;

    std::vector<entity_id> nation_ids;
    for (const auto& kv : w.nations)
        nation_ids.push_back(kv.first);
    std::sort(nation_ids.begin(), nation_ids.end());
    const settlement_state* ss = w.gen_settlement.get();

    std::vector<entity_id> centres;
    for (const auto& [cid, pc] : w.population_centres)
        if (!pc.razed)
            centres.push_back(cid);
    std::sort(centres.begin(), centres.end());

    const long long r2 = static_cast<long long>(radius) * radius;
    for (const entity_id cid : centres)
    {
        const auto ct = w.population_centre_tile.find(cid);
        if (ct == w.population_centre_tile.end())
            continue;
        const auto t = w.tiles.find(ct->second);
        if (t == w.tiles.end())
            continue;
        const auto own = w.tile_to_nation.find(ct->second);
        if (own == w.tile_to_nation.end() || w.nations.count(own->second) == 0)
            continue;
        const entity_id nation = own->second;
        const auto body = w.bodies.find(t->second.body);
        const int gw = (body != w.bodies.end()) ? body->second.grid_width : 0;
        if (gw <= 0)
            continue;

        bool rung2_empty = true;
        if (ss != nullptr && !ss->regions.empty())
        {
            const int pi = nearest_region(*ss, t->second.grid_x, t->second.grid_y, gw);
            if (pi >= 0)
            {
                const int ni = ss->regions[static_cast<std::size_t>(pi)].nation;
                rung2_empty = !(ni >= 0 && ni < static_cast<int>(nation_ids.size())
                                && nation_ids[static_cast<std::size_t>(ni)] == nation);
            }
        }

        int tiles = 0;
        std::vector<std::uint32_t> provs;
        for (int dy = -radius; dy <= radius; ++dy)
            for (int dx = -radius; dx <= radius; ++dx)
            {
                if (static_cast<long long>(dx) * dx + static_cast<long long>(dy) * dy > r2)
                    continue;
                const int x = ((t->second.grid_x + dx) % gw + gw) % gw;
                const auto hit = at.find(key(t->second.body, x, t->second.grid_y + dy));
                if (hit == at.end())
                    continue;
                const auto tn = w.tile_to_nation.find(hit->second);
                if (tn == w.tile_to_nation.end() || tn->second != nation)
                    continue;
                ++tiles;
                const std::uint32_t prov = w.provinces.province_of(hit->second);
                if (prov != 0 && std::find(provs.begin(), provs.end(), prov) == provs.end())
                    provs.push_back(prov);
            }
        const int n_provs = static_cast<int>(provs.size());
        if (n_provs == 0)
            continue;

        bool better = best.centre == null_entity;
        if (!better && rung2_empty != best.rung2_empty)
            better = rung2_empty;
        else if (!better)
        {
            const long long lhs = static_cast<long long>(tiles) * best.window_provinces;
            const long long rhs = static_cast<long long>(best.window_tiles) * n_provs;
            better = lhs > rhs || (lhs == rhs && tiles > best.window_tiles);
        }
        if (better)   // ascending id: a full tie keeps the lower
        {
            best.centre           = cid;
            best.window_tiles     = tiles;
            best.window_provinces = n_provs;
            best.rung2_empty      = rung2_empty;
        }
    }
    return best;
}

/// The none row against the BL-1031 pins. Those pins were the LEGACY arc's, and
/// that arc retired (BL-1408, 2026-10-26): no row is pinned, so the row reports
/// "no pinned row" and never fails the run on its digests.
bool check_none_row_pins(cost_row& none, uint32_t /*seed*/)
{
    none.pinned = false;
    return false;
}

/// What a whole run has to answer for, across its seeds.
struct cost_run_flags
{
    bool any_threw = false, digest_failed = false, rules_failed = false, balance_failed = false;
    int  stockpile_rows = 0, rows_without_specialist = 0;
    std::vector<uint32_t> seeds_without_specialist;   ///< a seed appears once
};

/// BL-1043 — ONE SEED of the REAL-budget matrix: the legacy none row (span off,
/// checked against the pins), the span control (the span world with no budget),
/// then a stockpile row per (firm price P_f x specialist price m x cap rule x
/// ceiling x province cap). Every row builds its own world from generation.
void run_stockpile_seed(lua_state& lua, uint32_t seed, const cost_options& opt, cost_seed& cs,
                        cost_run_flags& f)
{
    // 1. THE LEGACY NONE ROW: span off, the shipped world every pin was taken
    // on, and the roster the seat-menu anchor is read against (the legacy 6, 6
    // and 8 specialists on seeds 0, 28 and 46).
    cost_row none;
    cost_config none_cfg;
    run_cost_config(lua, seed, none_cfg, nullptr, opt.live_ticks, none,
                    [&](const app_start_world& landed) {
                        cs.legacy_specialists = landed.land.specialists.size();
                        cs.legacy_firms       = landed.land.firms.size();
                        cs.legacy_1x = static_cast<long long>(cs.legacy_specialists
                                                              + cs.legacy_firms);
                        return true;
                    });
    if (check_none_row_pins(none, seed))
        f.digest_failed = true;
    std::printf("  legacy roster on seed %u: %zu specialists + %zu firms (the no-budget world the "
                "seat menu is anchored against)\n", seed, cs.legacy_specialists, cs.legacy_firms);
    print_cost_table_header(opt);
    print_cost_row(none, /*wide=*/true);
    std::fflush(stdout);
    const cost_baseline legacy = baseline_of(none);
    cs.rows.push_back(std::move(none));

    // 2. THE SPAN CONTROL: the same span world, with no budget at all.
    cost_baseline control;
    if (opt.span_control)
    {
        cost_row row;
        cost_config c;
        c.k    = cost_config::kind::none;
        c.span = true;
        try
        {
            run_cost_config(lua, seed, c, nullptr, opt.live_ticks, row);
        }
        catch (const std::exception& e)
        {
            row.cfg = c; row.label = cost_config_label(c); row.threw = true; row.error = e.what();
            f.any_threw = true;
        }
        print_cost_row(row, /*wide=*/true);
        std::fflush(stdout);
        control = baseline_of(row);
        cs.rows.push_back(std::move(row));
    }

    // 3. THE MATRIX: price x m x cap rule x ceiling x province cap. BL-1064: the
    // price axis is fixed prices, divisors, or (divisor, m) PAIRS — a pair
    // carries its own m and is not crossed with --specialist-prices.
    bool printed_budget_line = false;
    for (const stockpile_price_entry& pe : stockpile_price_axis(opt))
        for (const std::int32_t m : pe.specialist_prices)
            for (const charter_cap_rule rc : opt.resource_caps)
            {
                const std::vector<std::int32_t> ceilings =
                    rc == charter_cap_rule::sqrt_capital ? opt.density_ceilings
                                                         : std::vector<std::int32_t>{ 0 };
                for (const std::int32_t ceiling : ceilings)
                    for (const bool pc : opt.province_caps)
                    {
                        cost_config c;
                        c.k                        = cost_config::kind::stockpile;
                        c.span                     = true;
                        c.firm_price_points        = pe.firm_price_points;
                        c.price_divisor            = pe.price_divisor;
                        c.specialist_firm_charters = m;
                        c.resource_cap_rule        = rc;
                        c.density_ceiling          = ceiling;
                        c.province_cap             = pc;
                        cost_row row;
                        try
                        {
                            run_cost_config(lua, seed, c, nullptr, opt.live_ticks, row);
                            if (!row.rule_check.pass)
                                f.rules_failed = true;
                            if (!row.stopped_at_land && !row.balanced)
                                f.balance_failed = true;
                        }
                        catch (const std::exception& e)
                        {
                            row.cfg = c; row.label = cost_config_label(c);
                            row.threw = true; row.error = e.what();
                            f.any_threw = true;
                        }
                        if (!printed_budget_line && row.stockpile_row)
                        {
                            printed_budget_line = true;
                            // The first row's CHARGED price (BL-1064: on a divisor
                            // row, the one this world's stock derived).
                            const long long pf = row.firm_price_points;
                            std::printf("  stockpile budget on seed %u: %lld points over %d regions "
                                        "-> %lld points to %d centres (richest %d); at the first "
                                        "row's P_f %lld that is %lld firm charters on the world\n",
                                        seed, row.stock_points_total, row.stock_regions,
                                        row.stock_to_centres, row.stock_centres,
                                        row.richest_centre_points, pf,
                                        pf > 0 ? row.stock_to_centres / pf : 0LL);
                        }
                        ++f.stockpile_rows;
                        if (!row.threw && (!row.any_specialist || row.fell_back))
                        {
                            ++f.rows_without_specialist;
                            if (std::find(f.seeds_without_specialist.begin(),
                                          f.seeds_without_specialist.end(), seed)
                                == f.seeds_without_specialist.end())
                                f.seeds_without_specialist.push_back(seed);
                        }
                        print_cost_row(row, /*wide=*/true);
                        print_stockpile_row_extras(row, legacy, control);
                        std::fflush(stdout);
                        cs.rows.push_back(std::move(row));
                    }
            }
}

int run_charter_cost(const std::vector<uint32_t>& seeds, lua_state& lua, const cost_options& opt)
{
    using clk = std::chrono::steady_clock;
    const auto run0 = clk::now();

    if (opt.stockpile)
    {
        std::printf("player_seed_sweep --charter-cost --budget stockpile — BL-1043: the charter "
                    "prices and the no-specialist world, measured on REAL stockpiles\n");
        std::printf("THE REAL BUDGET: every budget row runs the Industrialisation span at EPOCH 0 "
                    "(world_params::industrialisation_span_enabled — NEVER epoch_year 1960, the "
                    "superseded arc with Exploration off) and spends the budget the SHIPPED BUILDER "
                    "makes from the world's own stockpile (build_stockpile_budget, BL-1042), handed "
                    "to the search and the winner's apply exactly as app::start_new_game_prelude "
                    "does. Nothing here is seeded weights, so the density reading MEANS something.\n");
    }
    else
    {
    std::printf("player_seed_sweep --charter-cost — BL-1033: what a denser corporate web costs\n");
    std::printf("SYNTHETIC TEST INPUT: every budget is seeded weights over non-razed centres, never "
                "population; 1x = the none row's chartered count. NOT a density-follows-cities reading.\n");
    }
    std::printf("build: %s", build_type_label());
#ifdef _MSC_FULL_VER
    std::printf(", _MSC_FULL_VER %lld", static_cast<long long>(_MSC_FULL_VER));
#endif
    std::printf("; search thread_count %d (the app's); %d validation ticks; %d live ticks after the "
                "seat, not spectating\n", shipped_search_params(0u).thread_count, k_settle_ticks,
                opt.live_ticks);
    std::printf("TIMINGS ARE WALL CLOCK — only as clean as the machine was quiet.%s%s\n",
                opt.note.empty() ? "" : " note: ", opt.note.c_str());
    std::printf("TIMINGS ARE A LOWER BOUND on the app's step_economy: laps 0-5 only (phase 5 = "
                "standings + convoy credit + firm exits); agency comms, battle dispatches, persona "
                "counsel, the history recorders and the strategy readout are NOT timed, and that gap "
                "widens with density.\n");

    // The matrix line, built from the options and the spend params, never a literal.
    const charter_spend_params base_spend = synthetic_charter_spend();
    const std::int32_t base_price = opt.specialist_prices.front();
    const auto caps_text = [&]() {
        std::string t = " x resource cap";
        for (const charter_cap_rule v : opt.resource_caps)
        {
            if (v != charter_cap_rule::sqrt_capital)
            {
                t += v == charter_cap_rule::fixed ? " on" : " off";
                continue;
            }
            t += " sqrt(c=" + std::to_string(static_cast<int>(base_spend.per_resource_firm_cap))
               + ", ceilings";
            for (const std::int32_t c : opt.density_ceilings)
                t += " " + std::to_string(static_cast<int>(c));
            t += ", guard " + std::to_string(static_cast<int>(base_spend.max_firms_per_body)) + ")";
        }
        t += " x province cap";
        for (const bool v : opt.province_caps)
            t += v ? " on" : " off";
        return t;
    };
    const std::vector<double>& ladder_scales = opt.ladder_all ? opt.scales : opt.ladder_scales;
    if (opt.stockpile)
    {
        // THE MATRIX AND ITS TRIM, on the face of the table (BL-1043 R1).
        std::printf("matrix per seed: none (legacy, span OFF — the pinned shipped world and the "
                    "legacy roster)%s; then ",
                    opt.span_control ? "; none (span ON, an EMPTY budget: the span world with no "
                                       "budget, the seat-menu anchor)" : "");
        // BL-1064: the price axis says which of its three forms it is.
        if (!opt.price_pairs.empty())
        {
            std::printf("(price divisor, specialist price m) pairs");
            for (const auto& [d, m] : opt.price_pairs)
                std::printf(" (%lld, %d)", static_cast<long long>(d), static_cast<int>(m));
            std::printf(" — the firm price DERIVED per world as its whole stock over the divisor");
        }
        else
        {
            if (!opt.price_divisors.empty())
            {
                std::printf("price divisor");
                for (const std::int64_t d : opt.price_divisors)
                    std::printf(" %lld", static_cast<long long>(d));
                std::printf(" (the firm price DERIVED per world as its whole stock over it)");
            }
            else
            {
                std::printf("FIXED firm price P_f");
                for (const std::int32_t pf : opt.firm_prices)
                    std::printf(" %d", static_cast<int>(pf));
                std::printf(" points");
            }
            std::printf(" x specialist price m");
            for (const std::int32_t m : opt.specialist_prices)
                std::printf(" %d", static_cast<int>(m));
            std::printf(" firm charters");
        }
        const std::size_t budget_rows =
            stockpile_price_rows(opt)
            * std::max<std::size_t>(1, opt.resource_caps.size()
                  * std::max<std::size_t>(1, opt.density_ceilings.size()))
            * opt.province_caps.size();
        std::printf("%s = %zu budget row(s), %zu row(s) per seed in all.\n",
                    caps_text().c_str(), budget_rows,
                    1 + (opt.span_control ? 1u : 0u) + budget_rows);
        std::printf("TRIM, with the reason: BUDGET SCALES are not an axis — a world's own stockpile "
                    "has no scale to apply, so --budget-scales, --ladder-scales and BL-1033's extra "
                    "4x row are REFUSED here rather than silently dropped. The FORCED province-cap "
                    "row is not run: it concentrates a SYNTHETIC budget onto one centre, which is "
                    "not a real stockpile%s.\n",
                    opt.span_control ? "" : ". The SPAN CONTROL row is dropped (--no-span-control): "
                                            "the seat menu is then read against the legacy row alone");
        std::fflush(stdout);
    }
    else
    {
    std::printf("prices: firm %d point(s); specialist base %d firm charters (%lld points)",
                static_cast<int>(base_spend.firm_price_points), static_cast<int>(base_price),
                static_cast<long long>(base_spend.firm_price_points) * base_price);
    for (std::size_t i = 1; i < opt.specialist_prices.size(); ++i)
        std::printf("; ladder rung %d firm charters (%lld points)",
                    static_cast<int>(opt.specialist_prices[i]),
                    static_cast<long long>(base_spend.firm_price_points) * opt.specialist_prices[i]);
    std::printf("\nmatrix: none");
    if (!opt.forced_only)
    {
        std::printf("; scales");
        for (const double s : opt.scales)
            std::printf(" %gx", s);
        std::printf("%s at sp%d", caps_text().c_str(), static_cast<int>(base_price));
        for (std::size_t i = 1; i < opt.specialist_prices.size(); ++i)
        {
            std::printf("; scales");
            for (const double s : ladder_scales)
                std::printf(" %gx", s);
            std::printf("%s at sp%d", caps_text().c_str(), static_cast<int>(opt.specialist_prices[i]));
        }
        if (opt.extra)
            std::printf("; + 4x rcap off pcap off at sp%d", static_cast<int>(base_price));
    }
    if (opt.forced)
        std::printf("; + forced province cap (1x on one %s centre, radius %d, sp%d, build only)",
                    opt.forced_sparse ? "SPARSE-province" : "richest", opt.forced_radius,
                    static_cast<int>(base_price));
    std::printf("%s\n", opt.forced_only
                    ? " — FORCED ONLY: the none row is build-only and the matrix is skipped" : "");
    std::fflush(stdout);
    }

    std::vector<cost_seed> results;
    cost_run_flags flags;
    bool any_threw = false, forced_failed = false, digest_failed = false, rules_failed = false,
         balance_failed = false;

    for (const uint32_t seed : seeds)
    {
        cost_seed cs;
        cs.seed = seed;
        if (opt.stockpile)
            std::printf("\n=== seed %u — the REAL stockpile budget on every budget row (%s) ===\n",
                        seed, build_type_label());
        else
            std::printf("\n=== seed %u — SYNTHETIC TEST INPUT on every budget row (%s) ===\n", seed,
                        build_type_label());
        std::fflush(stdout);
        try
        {
            if (opt.stockpile)
            {
                run_stockpile_seed(lua, seed, opt, cs, flags);
                any_threw      = any_threw      || flags.any_threw;
                digest_failed  = digest_failed  || flags.digest_failed;
                rules_failed   = rules_failed   || flags.rules_failed;
                balance_failed = balance_failed || flags.balance_failed;
                results.push_back(std::move(cs));
                if (!opt.out_path.empty())
                    write_cost_json(opt.out_path, opt, results);
                std::fflush(stdout);
                continue;
            }

            // THE NONE ROW FIRST: it is the baseline and it measures 1x. The
            // synthetic budgets are built from its world as the landscape lands —
            // the same world the digest mode's `synthetic` builds them from.
            std::vector<double> needed = opt.forced_only ? std::vector<double>{} : opt.scales;
            if (!opt.forced_only && opt.specialist_prices.size() > 1)
                needed.insert(needed.end(), ladder_scales.begin(), ladder_scales.end());
            if (opt.extra && !opt.forced_only) needed.push_back(4.0);
            if (opt.forced) needed.push_back(1.0);
            std::sort(needed.begin(), needed.end());
            needed.erase(std::unique(needed.begin(), needed.end()), needed.end());
            std::map<double, charter_budget> budgets;
            forced_pick pick;
            // A scale whose synthetic total rounds to 0 on THIS seed's 1x: its
            // budget would be empty, i.e. today's world under a budget label.
            std::vector<double> zero_scales;

            cost_row none;
            cost_config none_cfg;
            none_cfg.build_only = opt.forced_only;
            run_cost_config(lua, seed, none_cfg, nullptr, opt.live_ticks, none,
                            [&](const app_start_world& landed) {
                                cs.legacy_specialists = landed.land.specialists.size();
                                cs.legacy_firms       = landed.land.firms.size();
                                cs.legacy_1x = static_cast<long long>(cs.legacy_specialists
                                                                      + cs.legacy_firms);
                                for (const double s : needed)
                                    if (std::llround(static_cast<double>(cs.legacy_1x) * s) <= 0)
                                        zero_scales.push_back(s);
                                if (!zero_scales.empty())
                                    return false;   // refused below, before any row settles
                                for (const double s : needed)
                                    budgets[s] = synthetic_charter_budget(landed.w, seed,
                                                                          cs.legacy_1x, s);
                                if (opt.forced && opt.forced_sparse)
                                    pick = pick_sparse_province_centre(landed.w, opt.forced_radius);
                                return true;
                            });
            if (none.stopped_at_land)
            {
                for (const double s : zero_scales)
                    std::printf("--budget-scales/--ladder-scales: scale %g on seed %u gives a synthetic total of "
                                "llround(%g x 1x %lld) = 0 points — an EMPTY budget, which would "
                                "measure today's world under a budget label. Refused; nothing "
                                "measured on this seed.\n",
                                s, seed, s, cs.legacy_1x);
                std::fflush(stdout);
                if (!opt.out_path.empty())
                {
                    results.push_back(cs);
                    write_cost_json(opt.out_path, opt, results,
                                    "a --budget-scales/--ladder-scales value rounded to an empty "
                                    "budget on this seed; nothing was measured under a budget label",
                                    seed);
                }
                return 2;
            }
            // A build-only none row (--forced-only) stops at the landscape, so it
            // is compared on D_search and D_land alone (check_none_row_pins).
            if (check_none_row_pins(none, seed))
                digest_failed = true;

            std::printf("  1x = %lld legacy corporations (%zu specialists + %zu firms). SYNTHETIC budgets "
                        "(firm %d point(s); specialist ladder",
                        cs.legacy_1x, cs.legacy_specialists, cs.legacy_firms,
                        static_cast<int>(base_spend.firm_price_points));
            for (const std::int32_t sp : opt.specialist_prices)
                std::printf(" %d", static_cast<int>(sp));
            std::printf(" firm charters):");
            for (const auto& [s, bud] : budgets)
            {
                std::int32_t richest = 0;
                for (const auto& kv : bud.points())
                    richest = std::max(richest, kv.second);
                std::printf(" %gx %lld pts over %zu centres (richest %d; afford a specialist:",
                            s, static_cast<long long>(bud.total()), bud.points().size(), richest);
                for (const std::int32_t sp : opt.specialist_prices)
                {
                    const long long price = static_cast<long long>(base_spend.firm_price_points) * sp;
                    int affords = 0;
                    for (const auto& kv : bud.points())
                        if (kv.second >= price)
                            ++affords;
                    std::printf(" sp%d %d", static_cast<int>(sp), affords);
                }
                std::printf(");");
            }
            std::printf("\n");
            print_cost_table_header(opt);
            print_cost_row(none);
            std::fflush(stdout);
            cs.rows.push_back(std::move(none));

            // The matrix, in the order the section note gives: the base-price
            // cross, each ladder rung at its scales, the extra row, then forced.
            std::vector<cost_config> matrix;
            const auto add_cross = [&](const std::vector<double>& scales, std::int32_t price) {
                for (const double s : scales)
                    for (const charter_cap_rule rc : opt.resource_caps)
                    {
                        // `sqrt` runs once per ceiling; a legacy rule carries none.
                        const std::vector<std::int32_t> ceilings =
                            rc == charter_cap_rule::sqrt_capital ? opt.density_ceilings
                                                                 : std::vector<std::int32_t>{ 0 };
                        for (const std::int32_t ceiling : ceilings)
                            for (const bool pc : opt.province_caps)
                            {
                                cost_config c;
                                c.k                 = cost_config::kind::synthetic;
                                c.scale             = s;
                                c.resource_cap_rule = rc;
                                c.density_ceiling   = ceiling;
                                c.province_cap      = pc;
                                c.specialist_firm_charters = price;
                                matrix.push_back(c);
                            }
                    }
            };
            if (!opt.forced_only)
            {
                add_cross(opt.scales, base_price);
                for (std::size_t i = 1; i < opt.specialist_prices.size(); ++i)
                    add_cross(ladder_scales, opt.specialist_prices[i]);
            }
            if (opt.extra && !opt.forced_only)
            {
                const bool present = std::any_of(matrix.begin(), matrix.end(), [&](const cost_config& c) {
                    return c.scale == 4.0 && c.resource_cap_rule == charter_cap_rule::lifted
                        && !c.province_cap && c.specialist_firm_charters == base_price;
                });
                if (!present)
                {
                    cost_config c;
                    c.k                 = cost_config::kind::synthetic;
                    c.scale             = 4.0;
                    c.resource_cap_rule = charter_cap_rule::lifted;
                    c.province_cap      = false;
                    c.specialist_firm_charters = base_price;
                    matrix.push_back(c);
                }
            }
            for (const cost_config& c : matrix)
            {
                cost_row row;
                try
                {
                    run_cost_config(lua, seed, c, &budgets.at(c.scale), opt.live_ticks, row);
                    if (!row.rule_check.pass)
                        rules_failed = true;
                    if (row.budget_row && !row.stopped_at_land && !row.balanced)
                        balance_failed = true;
                }
                catch (const std::exception& e)
                {
                    row.cfg   = c;
                    row.label = cost_config_label(c);
                    row.threw = true;
                    row.error = e.what();
                    any_threw = true;
                }
                print_cost_row(row);
                std::fflush(stdout);
                cs.rows.push_back(std::move(row));
            }

            if (opt.forced)
            {
                cost_config c;
                c.k             = cost_config::kind::forced;
                c.scale         = 1.0;
                c.window_radius = opt.forced_radius;
                c.resource_cap_rule = charter_cap_rule::fixed;
                c.province_cap  = true;
                c.specialist_firm_charters = base_price;
                c.legacy_specialists = cs.legacy_specialists;
                c.legacy_firms       = cs.legacy_firms;
                charter_budget concentrated = concentrated_charter_budget(budgets.at(1.0));
                if (opt.forced_sparse)
                {
                    std::map<entity_id, std::int32_t> one;
                    if (pick.centre != null_entity)
                        one[pick.centre] = static_cast<std::int32_t>(budgets.at(1.0).total());
                    concentrated = charter_budget(one);
                    std::printf("      forced pick SPARSE (SYNTHETIC TEST INPUT): centre %u — rung 2 %s; "
                                "%d nation tiles over %d provinces inside radius %d\n",
                                pick.centre, pick.rung2_empty ? "EMPTY" : "not empty",
                                pick.window_tiles, pick.window_provinces, opt.forced_radius);
                }
                else
                {
                    pick.sparse = false;
                    pick.centre = concentrated.points().empty() ? null_entity
                                                                : concentrated.points().begin()->first;
                    std::printf("      forced pick RICHEST (SYNTHETIC TEST INPUT): centre %u, the 1x "
                                "synthetic budget's richest\n", pick.centre);
                }
                c.forced_pick_sparse = pick.sparse;
                c.forced_centre      = pick.centre;
                cost_row row;
                try
                {
                    run_cost_config(lua, seed, c, &concentrated, opt.live_ticks, row);
                    if (!row.forced_pass)
                        forced_failed = true;
                    if (!row.rule_check.pass)
                        rules_failed = true;
                    if (row.budget_row && !row.stopped_at_land && !row.balanced)
                        balance_failed = true;
                }
                catch (const std::exception& e)
                {
                    row.cfg   = c;
                    row.label = cost_config_label(c);
                    row.threw = true;
                    row.error = e.what();
                    any_threw = true;
                    forced_failed = true;
                }
                print_cost_row(row);
                std::fflush(stdout);
                cs.rows.push_back(std::move(row));
            }
        }
        catch (const std::exception& e)
        {
            cs.threw  = true;
            cs.error  = e.what();
            any_threw = true;
            std::printf("  seed %u THREW: %s\n", seed, e.what());
        }
        catch (...)
        {
            cs.threw  = true;
            cs.error  = "unknown";
            any_threw = true;
            std::printf("  seed %u THREW: unknown\n", seed);
        }
        results.push_back(std::move(cs));
        if (!opt.out_path.empty())
            write_cost_json(opt.out_path, opt, results);   // after every seed: a crash keeps the rest
        std::fflush(stdout);
    }

    const double total_s = std::chrono::duration<double>(clk::now() - run0).count();
    const std::string written = opt.out_path.empty() ? std::string("No --out: nothing written.")
                                                     : "JSON: " + opt.out_path;
    std::printf("\n%zu seeds in %.0f s (%.0f s per seed). %s\n", seeds.size(), total_s,
                seeds.empty() ? 0.0 : total_s / static_cast<double>(seeds.size()), written.c_str());
    if (opt.stockpile)
    {
        std::printf("REAL BUDGET run: %d stockpile rows. Rows with NO SPECIALIST: %d%s",
                    flags.stockpile_rows, flags.rows_without_specialist,
                    flags.seeds_without_specialist.empty() ? "" : " (seeds");
        for (const uint32_t s : flags.seeds_without_specialist)
            std::printf(" %u", s);
        std::printf("%s. The no-specialist world is decided on this reading, never forced.\n",
                    flags.seeds_without_specialist.empty() ? "" : ")");

        // BL-1064 — THE SEAT MENU per row, across the seeds: the median and the
        // spread of specialists each price opened, against the legacy roster's
        // (the anchor, Ben 2026-09-18: about as many seats as a world with no
        // budget). A derived price exists to narrow the spread a fixed one left
        // (stage 1: 1 to 91 at 40000 a firm). Rows in the order they ran.
        const auto med = [](std::vector<double> v) {
            std::sort(v.begin(), v.end());
            const std::size_t n = v.size();
            return n == 0 ? 0.0 : (n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2.0);
        };
        std::vector<double> legacy;
        for (const cost_seed& cs : results)
            if (!cs.threw)
                legacy.push_back(static_cast<double>(cs.legacy_specialists));
        std::vector<std::string> order;
        std::map<std::string, std::vector<double>> seats, price;
        std::map<std::string, int> refused, fell_back;
        for (const cost_seed& cs : results)
            for (const cost_row& r : cs.rows)
            {
                if (!r.stockpile_row || r.threw || r.stopped_at_land)
                    continue;
                // A REFUSED spend laid the legacy web, so its specialists are the
                // legacy roster, not seats this price opened: counted, never read.
                if (r.refused)
                {
                    if (seats.find(r.label) == seats.end() && refused.find(r.label) == refused.end())
                        order.push_back(r.label);
                    ++refused[r.label];
                    continue;
                }
                if (seats.find(r.label) == seats.end() && refused.find(r.label) == refused.end())
                    order.push_back(r.label);
                // NR-910: a row that FELL BACK laid the legacy web too, but its
                // budget opened no seat — so it reads as 0 seats, and is counted.
                if (r.fell_back)
                    ++fell_back[r.label];
                seats[r.label].push_back(r.fell_back ? 0.0 : static_cast<double>(r.specialists));
                price[r.label].push_back(static_cast<double>(r.firm_price_points));
            }
        if (!legacy.empty())
            std::printf("SEAT MENU across %zu seed(s) — legacy anchor (span OFF, no budget): median "
                        "%.1f, min %.0f, max %.0f\n", legacy.size(), med(legacy),
                        *std::min_element(legacy.begin(), legacy.end()),
                        *std::max_element(legacy.begin(), legacy.end()));
        for (const std::string& label : order)
        {
            const int n_refused = refused.count(label) ? refused[label] : 0;
            const int n_fell    = fell_back.count(label) ? fell_back[label] : 0;
            std::string tail_s;
            if (n_refused > 0)
                tail_s += "; " + std::to_string(n_refused) + " REFUSED row(s) excluded (legacy web laid)";
            if (n_fell > 0)
                tail_s += "; " + std::to_string(n_fell) + " row(s) FELL BACK, read as 0 seats (NR-910)";
            const char* tail = tail_s.c_str();
            if (seats.find(label) == seats.end())
            {
                std::printf("  %-52s no seat reading%s\n", label.c_str(), tail);
                continue;
            }
            const std::vector<double>& s = seats[label];
            const std::vector<double>& p = price[label];
            std::printf("  %-52s seats median %.1f, min %.0f, max %.0f over %zu seed(s); charged "
                        "fP %.0f to %.0f%s\n", label.c_str(), med(s),
                        *std::min_element(s.begin(), s.end()), *std::max_element(s.begin(), s.end()),
                        s.size(), *std::min_element(p.begin(), p.end()),
                        *std::max_element(p.begin(), p.end()), tail);
        }
    }
    std::printf("none-row digests: %s. forced province cap: %s. spend rules (BL-1039, checked at "
                "land on every budget row): %s. points balance on every budget row: %s. %s\n",
                digest_failed ? "DIFFER from the pins on some seed (this mode is NOT measuring the shipped start)"
                              : "match wherever a pin exists",
                !opt.forced ? "not run" : forced_failed ? "FAIL on some seed" : "PASS on every seed",
                rules_failed ? "FAIL on some row" : "PASS on every row",
                balance_failed ? "FAIL — UNBALANCED on some row" : "PASS",
                any_threw ? "SOMETHING THREW." : "nothing threw.");
    return (any_threw || forced_failed || digest_failed || rules_failed || balance_failed) ? 1 : 0;
}

int run_seat(const std::vector<uint32_t>& seeds, lua_state& lua, bool fast,
             bool assert_mode, int reproduce_seeds)
{
    const int n_seeds = static_cast<int>(seeds.size());
    std::printf("player_seed_sweep %s — %d seeds, %d settle ticks (app::validation_ticks) in spectate, %s spawn\n",
                assert_mode ? "--guard" : "--seat", n_seeds, k_settle_ticks,
                fast ? "FAST (prehistory OFF — iteration only, NOT the shipped spawn)"
                     : "the shipped");
    std::printf("BL-630. The floor filters; the draw over the shortlist is BIASED, never gated.\n");
    std::printf("BL-1020. The floor reads phase 6's STATIC landscape score; balance and trail8 "
                "are information.\n");
    std::printf("BL-1030. Built and settled in app order: world_gen.lua config, works.lua, "
                "set_era, the config's roster count, the validation run's own tick state.\n\n");

    std::printf("seed  spec  short  old  land    proc  pop%%  weight   balance   trail8  unmet  seated\n");
    std::printf("----  ----  -----  ---  ------  ----  ----  ------  --------  -------  -----  ------\n");

    std::vector<seat_row> rows;
    rows.reserve(static_cast<std::size_t>(n_seeds));

    for (int i = 0; i < n_seeds; ++i)
    {
        seat_row r;
        r.seed = seeds[static_cast<std::size_t>(i)];
        std::string seat_name = "-";
        try
        {
            // Heap-held: a start carries a world, a registry, a config and a
            // generation report, and two of them live at once under S4.
            const auto start = std::make_unique<app_start_world>();
            const spawn_seat_result res = build_and_seat(lua, r.seed, fast, *start);
            const world& w = start->w;
            // BL-1407: the player IS its nation — one seat means player_entity names one.
            if (w.nations.count(w.player_entity) != 0)
                ++r.players;

            r.seated      = res.seated;
            r.floor_unmet = res.floor_unmet;
            r.specialists = res.major_count;
            r.shortlisted = res.shortlist_size;

            if (const auto cit = w.nations.find(res.seated); cit != w.nations.end())
            {
                seat_name = cit->second.name;
                r.seated_is_specialist = cit->second.is_major;   // a seat is a major
                r.seat_balance         = cit->second.treasury;
            }

            bool first = true;
            for (const spawn_seat_candidate& c : res.candidates)
            {
                if (c.nation == res.seated)
                {
                    r.seat_processor = c.has_processor;
                    r.seat_pop_share = c.population_share;
                    r.seat_weight    = c.weight;
                    r.seat_trailing  = c.trailing_net;
                    r.seat_landscape = c.landscape;
                }
                if (c.solvent && c.trailing_net >= 0.0f)
                    ++r.retired_floor_passed;
                if (!c.shortlisted)
                    continue;
                if (c.has_processor)          ++r.shortlisted_with_proc;
                if (c.population_share > 0.0f) ++r.shortlisted_near_pop;
                if (!c.solvent)               ++r.shortlisted_insolvent;
                if (c.trailing_net < 0.0f)    ++r.shortlisted_trail_neg;
                if (first || c.weight < r.min_shortlist_weight)
                    r.min_shortlist_weight = c.weight;
                first = false;
            }

            // S4's input: the SAME seed, a SECOND INDEPENDENTLY BUILT WORLD.
            // Re-seating the same world in place would prove only that the
            // function is a function; the spectator_determinism convention,
            // applied to a draw.
            //
            // SAMPLED, not exhaustive: a second world doubles the sweep's cost
            // (generation, the landscape search and the settle each), and the property is
            // structural — an unordered walk or an unseeded stream would break
            // on the first seed, not the twentieth. The sample size is stated in
            // S4's own row so nobody reads it as a full sweep.
            if (i < reproduce_seeds)
            {
                const auto start2 = std::make_unique<app_start_world>();
                const spawn_seat_result res2 = build_and_seat(lua, r.seed, fast, *start2);
                // The ranked candidate list too, score for score: the static
                // score is the gate and the order now (BL-1020), so a score that
                // drifted between two builds would move the shortlist silently.
                bool same_rank = res2.candidates.size() == res.candidates.size();
                for (std::size_t k = 0; same_rank && k < res.candidates.size(); ++k)
                    same_rank = res2.candidates[k].nation == res.candidates[k].nation
                             && res2.candidates[k].landscape == res.candidates[k].landscape;
                r.reproduced = (res2.seated == res.seated)
                            && (res2.shortlist_size == res.shortlist_size)
                            && (res2.floor_unmet == res.floor_unmet)
                            && same_rank;
                r.reproduce_checked = true;
            }

            // The whole ranking, so the gate's discrimination is readable per
            // seed: `*` the seat, `x` below the floor. Printed before the row.
            std::printf("      rank:");
            for (const spawn_seat_candidate& c : res.candidates)
                std::printf(" %.4f%s", c.landscape,
                            c.nation == res.seated ? "*" : (c.shortlisted ? "" : "x"));
            std::printf("\n");
        }
        catch (const std::exception& e)
        {
            r.threw = true;
            std::printf("%4u  THREW: %s\n", r.seed, e.what());
        }
        catch (...)
        {
            r.threw = true;
            std::printf("%4u  THREW: unknown\n", r.seed);
        }

        if (!r.threw)
            std::printf("%4u  %4d  %5d  %3d  %6.4f  %4s  %4.0f  %6.2f  %8.0f  %7.0f  %5s  %s%s\n",
                        r.seed, r.specialists, r.shortlisted, r.retired_floor_passed,
                        r.seat_landscape,
                        r.seat_processor ? "YES" : "no",
                        static_cast<double>(r.seat_pop_share * 100.0f),
                        static_cast<double>(r.seat_weight),
                        static_cast<double>(r.seat_balance),
                        static_cast<double>(r.seat_trailing),
                        r.floor_unmet ? "UNMET" : "-",
                        seat_name.c_str(),
                        (r.reproduce_checked && !r.reproduced) ? "   <-- NOT REPRODUCED" : "");
        if (!r.threw && r.players != 1)
            std::printf("      <-- ONE-is_player INVARIANT BROKEN: %d corporations carry is_player "
                        "(world.hpp)\n", r.players);
        std::fflush(stdout);
        rows.push_back(r);
    }

    // --- R3: the distribution, reported ------------------------------------
    int done = 0, with_proc = 0, near_pop = 0, both = 0, neither = 0;
    int drawn = 0, drawn_proc = 0, drawn_pop = 0;
    int unmet = 0, non_specialist = 0, unseated = 0, threw = 0;
    int not_reproduced = 0, reproduce_checked = 0, invariant_broken = 0;
    int total_short = 0, total_short_proc = 0, total_short_pop = 0, total_spec = 0;
    int total_short_insolvent = 0, total_short_trail_neg = 0, empty_shortlist = 0;
    int total_retired = 0, empty_retired = 0;
    float min_weight = 0.0f;
    bool  have_weight = false;
    for (const seat_row& r : rows)
    {
        if (r.threw) { ++threw; continue; }
        ++done;
        if (r.players != 1) ++invariant_broken;
        total_spec  += r.specialists;
        total_short += r.shortlisted;
        total_short_proc += r.shortlisted_with_proc;
        total_short_pop  += r.shortlisted_near_pop;
        total_short_insolvent += r.shortlisted_insolvent;
        total_short_trail_neg += r.shortlisted_trail_neg;
        if (r.shortlisted == 0)
            ++empty_shortlist;
        total_retired += r.retired_floor_passed;
        if (r.retired_floor_passed == 0)
            ++empty_retired;
        if (!r.floor_unmet)
        {
            ++drawn;
            if (r.seat_processor)        ++drawn_proc;
            if (r.seat_pop_share > 0.0f) ++drawn_pop;
        }
        if (r.seat_processor)                       ++with_proc;
        if (r.seat_pop_share > 0.0f)                ++near_pop;
        if (r.seat_processor && r.seat_pop_share > 0.0f) ++both;
        if (!r.seat_processor && r.seat_pop_share <= 0.0f) ++neither;
        if (r.floor_unmet)                          ++unmet;
        if (r.seated == null_entity)                ++unseated;
        else if (!r.seated_is_specialist)           ++non_specialist;
        if (r.reproduce_checked) { ++reproduce_checked; if (!r.reproduced) ++not_reproduced; }
        if (r.shortlisted > 0 && (!have_weight || r.min_shortlist_weight < min_weight))
        {
            min_weight  = r.min_shortlist_weight;
            have_weight = true;
        }
    }

    auto pct = [](int a, int b) { return b > 0 ? 100.0 * a / b : 0.0; };

    // WHICH MECHANISM ACTUALLY DECIDED THE SEAT. Printed FIRST and unconditionally,
    // because every percentage below is meaningless without it: when the shortlist
    // is empty the WEIGHTED DRAW NEVER RUNS and the seat is the floor-unmet
    // fallback (first in rank order), which reads no weight at all. A sweep that
    // reported a "seat distribution" over seeds the draw never touched would be
    // attributing the fallback's behaviour to the bias.
    std::printf("\n=== which mechanism decided the seat ===\n");
    std::printf("  the WEIGHTED DRAW ran on ......... %3d/%-3d seeds  (%.1f%%)\n",
                done - unmet, done, pct(done - unmet, done));
    std::printf("  the FLOOR-UNMET FALLBACK ran on .. %3d/%-3d seeds  (%.1f%%)\n",
                unmet, done, pct(unmet, done));
    std::printf("  Only the first group measures the weights. Read the R3 rows below\n"
                "  against this split, never on their own.\n");

    std::printf("\n=== R3 — the seat distribution over %d seeds (REPORTED, not asserted) ===\n", done);
    std::printf("  seated corp HAS A PROCESSOR ............ %3d/%-3d  (%.1f%%)\n",
                with_proc, done, pct(with_proc, done));
    std::printf("  seated corp NEAR POPULATED GROUND ...... %3d/%-3d  (%.1f%%)\n",
                near_pop, done, pct(near_pop, done));
    std::printf("  seated corp BOTH ...................... %3d/%-3d  (%.1f%%)\n",
                both, done, pct(both, done));
    std::printf("  seated corp NEITHER ................... %3d/%-3d  (%.1f%%)\n",
                neither, done, pct(neither, done));
    std::printf("\n  what was ON OFFER, for the comparison the percentages above need:\n");
    std::printf("    shortlisted / specialists ........... %d/%d  (%.1f%%)\n",
                total_short, total_spec, pct(total_short, total_spec));
    std::printf("    of the shortlisted, with a processor . %d/%d  (%.1f%%)\n",
                total_short_proc, total_short, pct(total_short_proc, total_short));
    std::printf("    of the shortlisted, near population .. %d/%d  (%.1f%%)\n",
                total_short_pop, total_short, pct(total_short_pop, total_short));
    std::printf("    the RETIRED floor (solvent, trail8 >= 0) would pass %d/%d, and be EMPTY on "
                "%d/%d seeds\n",
                total_retired, total_spec, empty_retired, done);
    std::printf("    of the shortlisted, balance <= 0 ..... %d/%d  (%.1f%%)   [information — the\n"
                "    of the shortlisted, trail8 < 0 ....... %d/%d  (%.1f%%)    retired floor's inputs]\n",
                total_short_insolvent, total_short, pct(total_short_insolvent, total_short),
                total_short_trail_neg, total_short, pct(total_short_trail_neg, total_short));
    std::printf("\n  The bias is legible as the GAP between each seated row and its\n"
                "  on-offer row. Equal shares would mean the weights did nothing;\n"
                "  100%% would mean they had become a gate, which they must not be.\n");
    std::printf("\n  viability floor UNMET on %d/%d seeds%s\n", unmet, done,
                unmet ? "   (first-ranked specialist seated; the fact stands, nothing was patched)"
                      : "");
    std::printf("  OF THE SEEDS THE DRAW ACTUALLY RAN ON (%d): processor %d (%.1f%%), "
                "near population %d (%.1f%%)\n",
                drawn, drawn_proc, pct(drawn_proc, drawn), drawn_pop, pct(drawn_pop, drawn));
    std::printf("  historical comparison: the retired selection screen was built because a\n"
                "  UNIFORM draw handed the player a pure-extraction corp on 13 of 24 seeds\n"
                "  (54.2%%) — i.e. a processor %.1f%% of the time, against %.1f%% here.\n",
                100.0 - 54.2, pct(with_proc, done));

    std::printf("  the ONE-is_player invariant broken on %d/%d seeds%s\n", invariant_broken, done,
                invariant_broken ? "   (world.hpp: the charter walk's residual; reported, never patched)"
                                 : "");

    if (!assert_mode)
        return (threw || invariant_broken) ? 1 : 0;

    // --- the guard ----------------------------------------------------------
    auto row = [](const char* id, bool ok, const char* what) {
        std::printf("%s  %-3s  %s\n", ok ? "PASS" : "FAIL", id, what);
        return ok;
    };

    std::printf("\n=== guard — the properties the seat must hold ===\n");
    bool all = true;
    char buf[320];

    std::snprintf(buf, sizeof buf, "every seed seats somebody (%d unseated, %d threw)",
                  unseated, threw);
    all &= row("S1", threw == 0 && unseated == 0 && done == n_seeds, buf);

    std::snprintf(buf, sizeof buf,
                  "the seat is always a SPECIALIST, never a background firm (%d violations)",
                  non_specialist);
    all &= row("S2", non_specialist == 0, buf);

    std::snprintf(buf, sizeof buf,
                  "the weighting is a BIAS, never a gate: the smallest weight any "
                  "shortlisted corp carried is %.2f, and must be > 0 (a shortlisted "
                  "pure-extraction corp on thin ground scores exactly 1.00)",
                  static_cast<double>(min_weight));
    all &= row("S3", have_weight && min_weight > 0.0f, buf);

    std::snprintf(buf, sizeof buf,
                  "the draw is REPRODUCIBLE — same seed, two independently built worlds, "
                  "same seat (%d of the first %d seeds checked, %d disagreed)",
                  reproduce_checked, reproduce_seeds, not_reproduced);
    all &= row("S4", reproduce_checked > 0 && not_reproduced == 0, buf);

    std::snprintf(buf, sizeof buf,
                  "an unmet floor is RECORDED rather than hidden: %d/%d seeds unmet, and "
                  "every one of them still seated a specialist (this row REPORTS the "
                  "count — an unmet floor is a viability signal, not a failure)",
                  unmet, done);
    all &= row("S5", unmet == 0 || non_specialist == 0, buf);

    // S6 — BL-1020. The player picks a seat FROM this shortlist, so an empty one
    // is a broken opening rather than a tuning nit (Ben, 2026-09-16, NR-881). The
    // mechanism still patches nothing to make it non-empty; this row is what
    // notices when the ground stops carrying one.
    std::snprintf(buf, sizeof buf,
                  "the shortlist is NON-EMPTY on every seed — the floor reads phase 6's "
                  "static landscape score, not a trading record the settle cannot file "
                  "(%d/%d seeds empty; %d shortlisted of %d specialists)",
                  empty_shortlist, done, total_short, total_spec);
    all &= row("S6", done > 0 && empty_shortlist == 0, buf);

    // S7 — BL-1044. The one-is_player invariant (world.hpp), stated where it
    // binds: a charter walk whose affording centres all found no ground leaves
    // a world with no player, and nothing patches it — this row notices.
    std::snprintf(buf, sizeof buf,
                  "exactly ONE corporation carries is_player after the seat, on every seed "
                  "(%d/%d seeds break it)", invariant_broken, done);
    all &= row("S7", done > 0 && invariant_broken == 0, buf);

    std::printf("\n%s\n", all ? "ALL PASS" : "FAILURES ABOVE");
    return all ? 0 : 1;
}

} // namespace

int main(int argc, char** argv)
{
    const bool roster_mode = (argc > 1 && std::string(argv[1]) == "--roster");
    const bool guard_mode  = (argc > 1 && std::string(argv[1]) == "--guard");
    const bool seat_mode   = (argc > 1 && std::string(argv[1]) == "--seat");
    const bool digest_mode = (argc > 1 && std::string(argv[1]) == "--digest");
    const bool check_mode  = (argc > 1 && std::string(argv[1]) == "--digest-check");
    const bool cost_mode   = (argc > 1 && std::string(argv[1]) == "--charter-cost");
    const bool mode_arg = roster_mode || guard_mode || seat_mode || digest_mode || check_mode
                       || cost_mode;
    bool fast = false;
    for (int a = 1; a < argc; ++a)
        if (std::string(argv[a]) == "--fast")
            fast = true;
    const int n_seeds   = (!mode_arg && argc > 1) ? std::atoi(argv[1]) : 24;
    const int settle_ticks = (!mode_arg && argc > 2) ? std::atoi(argv[2]) : k_settle_ticks;
    if (!mode_arg && (n_seeds <= 0 || settle_ticks <= 0))
    {
        std::printf("usage: %s [seed_count] [settle_ticks] (both positive)\n"
                    "       %s --roster <seed>              (every corp's opening, one seed)\n"
                    "       %s --seat  [seed_count] [--fast] (REPORT the seat distribution)\n"
                    "       %s --guard [seed_count] [--fast] (assert what the seat holds)\n"
                    "       %s --digest       [--seeds a,b,c]  (print the BL-1031 world digests)\n"
                    "       %s --digest-check [--seeds a,b,c]  (fail on any row differing from the pin)\n"
                    "           both digest modes check the shipped arc only (the legacy arc retired, BL-1408)\n"
                    "       %s --charter-cost [--seeds a,b,c] [--budget-scales 1,2,4] [--resource-cap on|off|both]\n"
                    "                         [--province-cap on|off|both] [--specialist-prices 4,8]\n"
                    "                         [--ladder-scales 2|all] [--no-extra] [--no-forced]\n"
                    "                         [--forced-only] [--forced-radius N] [--forced-pick sparse|richest]\n"
                    "                         [--live-ticks N] [--out file.json] [--note TEXT]   (BL-1033)\n"
                    "       %s --charter-cost --budget stockpile [--price-divisors 325,650,1300\n"
                    "                         | --price-pairs 650:4,1300:8 | --firm-prices 5000,10000,20000]\n"
                    "                         [--specialist-prices 2,4,8] [--no-span-control]      (BL-1043:\n"
                    "                         the REAL budget — the Industrialisation span at epoch 0 and the world's\n"
                    "                         own stockpile; budget scales do not apply and are refused.\n"
                    "                         BL-1064: the firm price is the stock over a divisor unless\n"
                    "                         --firm-prices fixes it; a pair D:M carries its own m)\n",
                    argv[0], argv[0], argv[0], argv[0], argv[0], argv[0], argv[0], argv[0]);
        return 2;
    }

    // `--seeds a,b,c`, shared by the seat and digest modes.
    const auto seeds_arg = [argc, argv]() {
        std::vector<uint32_t> seeds;
        for (int a = 2; a + 1 < argc; ++a)
            if (std::string(argv[a]) == "--seeds")
            {
                const std::string csv = argv[a + 1];
                std::size_t at = 0;
                while (at <= csv.size())
                {
                    std::size_t comma = csv.find(',', at);
                    if (comma == std::string::npos)
                        comma = csv.size();
                    if (comma > at)
                    {
                        // A token must be a whole number: strtoul would turn "4l"
                        // into 4 and "x" into seed 0, a pinned row (cold review).
                        const std::string tok = csv.substr(at, comma - at);
                        if (tok.find_first_not_of("0123456789") != std::string::npos)
                        {
                            std::printf("--seeds: '%s' is not a seed number\n", tok.c_str());
                            std::exit(2);
                        }
                        seeds.push_back(static_cast<uint32_t>(std::strtoul(tok.c_str(), nullptr, 10)));
                    }
                    at = comma + 1;
                }
            }
        return seeds;
    };

    lua_state lua;
    lua.load("scripts/recipes.lua");
    lua.load("scripts/economy.lua");
    recipe_registry reg;
    reg.load_from_lua(lua);
    // Vacuity guard (the standing lesson of BL-404): a registry
    // that loaded nothing would make every seed look identically poor.
    if (reg.recipe_count(building_type::processing_facility) == 0)
    {
        std::printf("FATAL: no recipes loaded — run from the repo root.\n");
        return 2;
    }

    // BL-435 roster mode. Placed after the vacuity guard on purpose: a roster
    // printed from an empty registry would show every corp as equally poor.
    if (roster_mode)
        return run_roster(static_cast<uint32_t>(argc > 2 ? std::atoi(argv[2]) : 0), reg);

    // BL-1031 digest modes. The pins name the SHIPPED start only, so `--fast`
    // is refused rather than silently compared against a different world. With
    // no `--seeds`, both modes walk the pinned seeds in table order.
    if (digest_mode || check_mode)
    {
        if (fast)
        {
            std::printf("--fast is refused in the digest modes: the pins are the shipped spawn's\n");
            return 2;
        }
        std::vector<uint32_t> seeds = seeds_arg();
        if (seeds.empty())
            for (const world_digest_pin& p : k_shipped_digest_pins)
                seeds.push_back(p.seed);
        if (seeds.empty())
        {
            std::printf("no seeds: pass --seeds a,b,c (the pin table is empty)\n");
            return 2;
        }
        // BL-1032: `--charter-budget none|empty|zero|synthetic|refused|stockpile`, `--charter-scale X`.
        charter_mode mode  = charter_mode::none;
        double       scale = 1.0;
        bool         rcap  = true;
        for (int a = 2; a < argc; ++a)
        {
            const std::string arg = argv[a];
            if (arg == "--arc")
            {
                std::printf("--arc is retired: the digest modes check the shipped arc only "
                            "(the legacy arc retired with its roster, BL-1408)\n");
                return 2;
            }
            if (arg == "--resource-cap")
            {
                if (a + 1 >= argc || (std::string(argv[a + 1]) != "on"
                                      && std::string(argv[a + 1]) != "off"))
                {
                    std::printf("--resource-cap: needs on|off in the digest modes\n");
                    return 2;
                }
                rcap = std::string(argv[++a]) == "on";
                continue;
            }
            if (arg == "--charter-budget" || arg == "--charter-scale")
            {
                if (a + 1 >= argc)
                {
                    std::printf("%s needs a value\n", arg.c_str());
                    return 2;
                }
                const std::string val = argv[++a];
                if (arg == "--charter-budget")
                {
                    if      (val == "none")      mode = charter_mode::none;
                    else if (val == "empty")     mode = charter_mode::empty;
                    else if (val == "zero")      mode = charter_mode::zero;
                    else if (val == "synthetic") mode = charter_mode::synthetic;
                    else if (val == "refused")   mode = charter_mode::refused;
                    else if (val == "stockpile") mode = charter_mode::stockpile;
                    else
                    {
                        std::printf("--charter-budget: '%s' is not none|empty|zero|synthetic|refused|stockpile\n",
                                    val.c_str());
                        return 2;
                    }
                }
                else
                {
                    char* end = nullptr;
                    scale = std::strtod(val.c_str(), &end);
                    if (end == val.c_str() || *end != '\0' || !(scale > 0.0) || scale > 1000.0)
                    {
                        std::printf("--charter-scale: '%s' is not a number in (0, 1000]\n", val.c_str());
                        return 2;
                    }
                }
            }
        }
        // Every mode but `none` handed the seam a budget of its own and was
        // checked against the LEGACY pins, on the legacy arc. That arc retired
        // (BL-1408, 2026-10-26), and on the shipped arc an instrument budget
        // would replace the stockpile and build a world nobody pins.
        if (mode != charter_mode::none)
        {
            std::printf("--charter-budget %s is retired in the digest modes: it was checked against "
                        "the legacy arc's pins, which retired with the legacy roster (BL-1408)\n",
                        charter_mode_name(mode));
            return 2;
        }
        return run_digest(seeds, lua, check_mode, mode, scale, rcap);
    }

    // BL-1033 cost mode. The shipped spawn only, like the digest modes, and for
    // the same reason: its none row is checked against the pins.
    if (cost_mode)
    {
        if (fast)
        {
            std::printf("--fast is refused in --charter-cost: its none row is checked against the "
                        "shipped spawn's pins\n");
            return 2;
        }
        cost_options opt;
        for (int a = 0; a < argc; ++a)
            opt.argv.emplace_back(argv[a]);
        std::vector<uint32_t> seeds = seeds_arg();
        if (seeds.empty())
            seeds = { 0u, 28u, 46u };
        const auto on_off = [](const std::string& v, std::vector<bool>& out) {
            if (v == "on")        out = { true };
            else if (v == "off")  out = { false };
            else if (v == "both") out = { true, false };
            else                  return false;
            return true;
        };
        for (int a = 2; a < argc; ++a)
        {
            const std::string arg = argv[a];
            if (arg == "--no-extra")  { opt.extra = false; opt.forced_flags_set = true; continue; }
            if (arg == "--no-forced") { opt.forced = false; continue; }
            if (arg == "--forced-only") { opt.forced_only = true; opt.forced = true;
                                          opt.forced_flags_set = true; continue; }
            // BL-1043: drop the span control (one fewer full row per seed).
            if (arg == "--no-span-control") { opt.span_control = false; continue; }
            if (arg == "--seeds")     { ++a; continue; }   // read by seeds_arg
            if (arg != "--budget-scales" && arg != "--resource-cap" && arg != "--province-cap"
                && arg != "--live-ticks" && arg != "--out" && arg != "--note"
                && arg != "--forced-radius" && arg != "--forced-pick"
                && arg != "--specialist-prices" && arg != "--ladder-scales"
                && arg != "--density-ceilings" && arg != "--budget" && arg != "--firm-prices"
                && arg != "--price-divisors" && arg != "--price-pairs")
            {
                std::printf("--charter-cost: unknown argument '%s'\n", arg.c_str());
                return 2;
            }
            if (a + 1 >= argc)
            {
                std::printf("%s needs a value\n", arg.c_str());
                return 2;
            }
            const std::string val = argv[++a];
            // A comma list of scales in (0, 1000]. A scale whose synthetic total
            // rounds to 0 on a seed is refused once that seed's 1x is measured.
            const auto parse_scales = [&](std::vector<double>& out) {
                out.clear();
                std::size_t at = 0;
                while (at <= val.size())
                {
                    std::size_t comma = val.find(',', at);
                    if (comma == std::string::npos)
                        comma = val.size();
                    const std::string tok = val.substr(at, comma - at);
                    char* end = nullptr;
                    const double x = std::strtod(tok.c_str(), &end);
                    if (tok.empty() || end == tok.c_str() || *end != '\0' || !(x > 0.0) || x > 1000.0)
                    {
                        std::printf("%s: '%s' is not a number in (0, 1000]\n", arg.c_str(), tok.c_str());
                        return false;
                    }
                    out.push_back(x);
                    at = comma + 1;
                }
                return true;
            };
            if (arg == "--budget")
            {
                // BL-1043: which budget the rows spend. `synthetic` is BL-1033's,
                // unchanged; `stockpile` is the world's own, built by the shipped
                // builder on a Industrialisation-span world.
                if (val == "stockpile")      opt.stockpile = true;
                else if (val == "synthetic") opt.stockpile = false;
                else
                {
                    std::printf("--budget: '%s' is not synthetic|stockpile\n", val.c_str());
                    return 2;
                }
            }
            else if (arg == "--firm-prices")
            {
                // BL-1043's P_f axis: POINTS per firm charter, each > 0. Read
                // only in stockpile mode (the synthetic firm price is 1 point).
                opt.firm_prices.clear();
                std::size_t at = 0;
                while (at <= val.size())
                {
                    std::size_t comma = val.find(',', at);
                    if (comma == std::string::npos)
                        comma = val.size();
                    const std::string tok = val.substr(at, comma - at);
                    if (tok.empty() || tok.size() > 9
                        || tok.find_first_not_of("0123456789") != std::string::npos
                        || std::atol(tok.c_str()) <= 0)
                    {
                        std::printf("--firm-prices: '%s' is not a whole number of points > 0\n",
                                    tok.c_str());
                        return 2;
                    }
                    const std::int32_t p = static_cast<std::int32_t>(std::atol(tok.c_str()));
                    if (std::find(opt.firm_prices.begin(), opt.firm_prices.end(), p)
                        != opt.firm_prices.end())
                    {
                        std::printf("--firm-prices: %d is listed twice\n", static_cast<int>(p));
                        return 2;
                    }
                    opt.firm_prices.push_back(p);
                    at = comma + 1;
                }
            }
            else if (arg == "--price-divisors" || arg == "--price-pairs")
            {
                // BL-1064's axes. A DIVISOR is a whole number > 0 (at most 9
                // digits: the stock over it must still be a price); a PAIR is
                // D:M, M a whole number of firm charters > 0. Stockpile mode only.
                const bool pairs = arg == "--price-pairs";
                if (pairs) opt.price_pairs.clear(); else opt.price_divisors.clear();
                const auto whole = [](const std::string& t, std::size_t max_digits) -> long {
                    if (t.empty() || t.size() > max_digits
                        || t.find_first_not_of("0123456789") != std::string::npos)
                        return 0;
                    return std::atol(t.c_str());
                };
                std::size_t at = 0;
                while (at <= val.size())
                {
                    std::size_t comma = val.find(',', at);
                    if (comma == std::string::npos)
                        comma = val.size();
                    const std::string tok = val.substr(at, comma - at);
                    const std::size_t colon = tok.find(':');
                    if (pairs != (colon != std::string::npos))
                    {
                        std::printf("%s: '%s' is not %s\n", arg.c_str(), tok.c_str(),
                                    pairs ? "a D:M pair" : "a divisor (pairs go in --price-pairs)");
                        return 2;
                    }
                    const long d = whole(pairs ? tok.substr(0, colon) : tok, 9);
                    const long m = pairs ? whole(tok.substr(colon + 1), 4) : 1;
                    if (d <= 0 || m <= 0)
                    {
                        std::printf("%s: '%s' is not %s\n", arg.c_str(), tok.c_str(),
                                    pairs ? "a whole divisor > 0 and a whole m > 0 (D:M)"
                                          : "a whole divisor > 0");
                        return 2;
                    }
                    const std::pair<std::int64_t, std::int32_t> e{ d, static_cast<std::int32_t>(m) };
                    const bool twice = pairs
                        ? std::find(opt.price_pairs.begin(), opt.price_pairs.end(), e)
                              != opt.price_pairs.end()
                        : std::find(opt.price_divisors.begin(), opt.price_divisors.end(), e.first)
                              != opt.price_divisors.end();
                    if (twice)
                    {
                        std::printf("%s: '%s' is listed twice\n", arg.c_str(), tok.c_str());
                        return 2;
                    }
                    if (pairs) opt.price_pairs.push_back(e); else opt.price_divisors.push_back(e.first);
                    at = comma + 1;
                }
            }
            else if (arg == "--budget-scales")
            {
                opt.scales_set = true;
                if (!parse_scales(opt.scales))
                    return 2;
            }
            else if (arg == "--ladder-scales")
            {
                opt.ladder_set = true;
                if (val == "all")
                    opt.ladder_all = true;
                else
                {
                    opt.ladder_all = false;
                    if (!parse_scales(opt.ladder_scales))
                        return 2;
                }
            }
            else if (arg == "--specialist-prices")
            {
                opt.prices_set = true;
                // Firm charters per specialist, each a whole number > 0; the first
                // is the base price, the rest ladder rungs. No duplicates.
                opt.specialist_prices.clear();
                std::size_t at = 0;
                while (at <= val.size())
                {
                    std::size_t comma = val.find(',', at);
                    if (comma == std::string::npos)
                        comma = val.size();
                    const std::string tok = val.substr(at, comma - at);
                    if (tok.empty() || tok.size() > 4
                        || tok.find_first_not_of("0123456789") != std::string::npos
                        || std::atoi(tok.c_str()) <= 0)
                    {
                        std::printf("--specialist-prices: '%s' is not a whole number of firm charters "
                                    "in [1, 9999] (each price must be > 0)\n", tok.c_str());
                        return 2;
                    }
                    const std::int32_t p = static_cast<std::int32_t>(std::atoi(tok.c_str()));
                    if (std::find(opt.specialist_prices.begin(), opt.specialist_prices.end(), p)
                        != opt.specialist_prices.end())
                    {
                        std::printf("--specialist-prices: %d is listed twice\n", static_cast<int>(p));
                        return 2;
                    }
                    opt.specialist_prices.push_back(p);
                    at = comma + 1;
                }
            }
            else if (arg == "--province-cap")
            {
                if (!on_off(val, opt.province_caps))
                {
                    std::printf("%s: '%s' is not on|off|both\n", arg.c_str(), val.c_str());
                    return 2;
                }
            }
            else if (arg == "--resource-cap")
            {
                // BL-1039: on (fixed) | off (lifted) | both | sqrt, or a comma list
                // of on/off/sqrt. `sqrt` needs --density-ceilings (no default).
                opt.caps_set = true;
                opt.resource_caps.clear();
                std::size_t at = 0;
                while (at <= val.size())
                {
                    std::size_t comma = val.find(',', at);
                    if (comma == std::string::npos)
                        comma = val.size();
                    const std::string tok = val.substr(at, comma - at);
                    std::vector<charter_cap_rule> add;
                    if (tok == "on")        add = { charter_cap_rule::fixed };
                    else if (tok == "off")  add = { charter_cap_rule::lifted };
                    else if (tok == "both") add = { charter_cap_rule::fixed, charter_cap_rule::lifted };
                    else if (tok == "sqrt") add = { charter_cap_rule::sqrt_capital };
                    else
                    {
                        std::printf("--resource-cap: '%s' is not on|off|both|sqrt\n", tok.c_str());
                        return 2;
                    }
                    for (const charter_cap_rule r : add)
                    {
                        if (std::find(opt.resource_caps.begin(), opt.resource_caps.end(), r)
                            != opt.resource_caps.end())
                        {
                            std::printf("--resource-cap: '%s' is listed twice\n",
                                        charter_cap_rule_name(r));
                            return 2;
                        }
                        opt.resource_caps.push_back(r);
                    }
                    at = comma + 1;
                }
            }
            else if (arg == "--density-ceilings")
            {
                // BL-1039: firms per body under the square root, each a whole
                // number in [1, guard - 1] — the ceiling sits below the guard.
                const int guard = static_cast<int>(synthetic_charter_spend().max_firms_per_body);
                opt.ceilings_set = true;
                opt.density_ceilings.clear();
                std::size_t at = 0;
                while (at <= val.size())
                {
                    std::size_t comma = val.find(',', at);
                    if (comma == std::string::npos)
                        comma = val.size();
                    const std::string tok = val.substr(at, comma - at);
                    const int n = std::atoi(tok.c_str());
                    if (tok.empty() || tok.size() > 6
                        || tok.find_first_not_of("0123456789") != std::string::npos
                        || n <= 0 || n >= guard)
                    {
                        std::printf("--density-ceilings: '%s' is not a whole number in [1, %d] (below "
                                    "the %d-per-body guard)\n", tok.c_str(), guard - 1, guard);
                        return 2;
                    }
                    if (std::find(opt.density_ceilings.begin(), opt.density_ceilings.end(), n)
                        != opt.density_ceilings.end())
                    {
                        std::printf("--density-ceilings: %d is listed twice\n", n);
                        return 2;
                    }
                    opt.density_ceilings.push_back(static_cast<std::int32_t>(n));
                    at = comma + 1;
                }
            }
            else if (arg == "--live-ticks")
            {
                if (val.empty() || val.find_first_not_of("0123456789") != std::string::npos
                    || std::atoi(val.c_str()) <= 0 || std::atoi(val.c_str()) > 400)
                {
                    std::printf("--live-ticks: '%s' is not a whole number in [1, 400]\n", val.c_str());
                    return 2;
                }
                opt.live_ticks = std::atoi(val.c_str());
            }
            else if (arg == "--forced-pick")
            {
                if (val == "sparse")       opt.forced_sparse = true;
                else if (val == "richest") opt.forced_sparse = false;
                else
                {
                    std::printf("--forced-pick: '%s' is not sparse|richest\n", val.c_str());
                    return 2;
                }
            }
            else if (arg == "--forced-radius")
            {
                if (val.empty() || val.find_first_not_of("0123456789") != std::string::npos
                    || std::atoi(val.c_str()) > 64)
                {
                    std::printf("--forced-radius: '%s' is not a whole number in [0, 64]\n", val.c_str());
                    return 2;
                }
                opt.forced_radius = std::atoi(val.c_str());
            }
            else if (arg == "--out")
                opt.out_path = val;
            else
                opt.note = val;
        }
        // BL-1043 — `--budget stockpile`: the axes that have no meaning on a real
        // stockpile are REFUSED (never silently dropped), and the ruled rule is
        // the default because that is what the item measures under.
        if (opt.stockpile)
        {
            if (opt.scales_set || opt.ladder_set)
            {
                std::printf("--budget-scales/--ladder-scales are refused with --budget stockpile: "
                            "the budget is the world's OWN stockpile (build_stockpile_budget) and "
                            "there is no scale to apply to it. Drop the flag; the matrix axes here "
                            "are the price (--price-divisors, --price-pairs or --firm-prices) and "
                            "--specialist-prices.\n");
                return 2;
            }
            // BL-1064: ONE price axis per run, so every row of a table is priced
            // the same way; and a pair carries its own m.
            const int price_axes = (opt.firm_prices.empty() ? 0 : 1)
                                 + (opt.price_divisors.empty() ? 0 : 1)
                                 + (opt.price_pairs.empty() ? 0 : 1);
            if (price_axes > 1)
            {
                std::printf("--firm-prices, --price-divisors and --price-pairs are one axis each; "
                            "name one per run (a fixed price and a derived one are different "
                            "tables).\n");
                return 2;
            }
            if (!opt.price_pairs.empty() && opt.prices_set)
            {
                std::printf("--specialist-prices is refused with --price-pairs: each pair D:M "
                            "carries its own m.\n");
                return 2;
            }
            if (opt.forced_flags_set)
            {
                std::printf("--no-extra/--forced-only are refused with --budget stockpile: the "
                            "extra 4x row is a SCALE row and the forced row concentrates a "
                            "SYNTHETIC budget onto one centre; neither is a real stockpile.\n");
                return 2;
            }
            opt.extra  = false;   // a 4x scale row: no scale axis here
            opt.forced = false;   // a concentrated synthetic budget: not a real stockpile
            if (!opt.prices_set)
                opt.specialist_prices = { 2, 4, 8 };   // the item's m axis (unread by pairs)
            if (price_axes == 0)   // BL-1064: the shipped rule, around its divisor
                opt.price_divisors = { k_stockpile_price_divisor / 2, k_stockpile_price_divisor,
                                       k_stockpile_price_divisor * 2 };
            if (!opt.caps_set)
                opt.resource_caps = { charter_cap_rule::sqrt_capital };   // the RULED rule
            if (!opt.ceilings_set
                && std::find(opt.resource_caps.begin(), opt.resource_caps.end(),
                             charter_cap_rule::sqrt_capital) != opt.resource_caps.end())
                opt.density_ceilings = { 0 };   // RULED: 0 = the shipped rate per good (BL-1204)
        }
        else if (!opt.firm_prices.empty() || !opt.price_divisors.empty() || !opt.price_pairs.empty())
        {
            std::printf("--firm-prices, --price-divisors and --price-pairs are read only with "
                        "--budget stockpile: the synthetic budget's firm price is 1 point by "
                        "construction (synthetic_charter_spend)\n");
            return 2;
        }
        else if (!opt.span_control)
        {
            std::printf("--no-span-control is read only with --budget stockpile\n");
            return 2;
        }
        // BL-1039: the ceiling has no default, and a ceiling nothing reads is refused.
        const bool has_sqrt = std::find(opt.resource_caps.begin(), opt.resource_caps.end(),
                                        charter_cap_rule::sqrt_capital) != opt.resource_caps.end();
        if (has_sqrt && opt.density_ceilings.empty())
        {
            std::printf("--resource-cap sqrt needs --density-ceilings N[,M...]: the density ceiling "
                        "has no default\n");
            return 2;
        }
        if (!has_sqrt && !opt.density_ceilings.empty())
        {
            std::printf("--density-ceilings is read only by --resource-cap sqrt\n");
            return 2;
        }
        return run_charter_cost(seeds, lua, opt);
    }

    // Same placement, same reason: a seat sweep against an empty registry would
    // measure a world where nothing can be processed, and every corp would fail
    // the viability floor for a reason that is not the world's.
    if (seat_mode || guard_mode)
    {
        // `--seeds a,b,c` names the worlds outright — the curated library
        // (`node tools/session/seed_library.js`) is sixteen chosen seeds, not
        // 0..15. Otherwise the positional count sweeps 0..n-1 as it always has.
        std::vector<uint32_t> seeds = seeds_arg();
        int reproduce = k_reproduce_seeds;
        for (int a = 2; a + 1 < argc; ++a)
            if (std::string(argv[a]) == "--reproduce")
                reproduce = std::max(1, std::atoi(argv[a + 1]));
        if (seeds.empty())
        {
            int g_seeds = 24;
            if (argc > 2 && std::string(argv[2]).rfind("--", 0) != 0)
                g_seeds = std::atoi(argv[2]);
            if (g_seeds <= 0)
                g_seeds = 24;
            for (int i = 0; i < g_seeds; ++i)
                seeds.push_back(static_cast<uint32_t>(i));
        }
        // The same Lua state, as the app keeps one m_lua: build_app_start_world
        // reloads world_gen.lua, works.lua, recipes.lua and economy.lua into it
        // per start, in app order, and builds each start's own registry.
        return run_seat(seeds, lua, fast, guard_mode, reproduce);
    }

    std::printf("player_seed_sweep — %d seeds, %d settle ticks (%.2f in-game years)\n",
                n_seeds, settle_ticks, settle_ticks / 4.0);
    std::printf("NOT THE SHIPPED START: built bare (no world_gen.lua, works.lua or set_era, no landscape "
                "search, its own settle); --seat/--guard/--digest build the app's world.\n\n");
    std::printf("seed  proc  extr  other   opening      final  dipped  verdict\n");
    std::printf("----  ----  ----  -----  --------  ---------  ------  -------\n");

    std::vector<seed_row> rows;
    rows.reserve(static_cast<std::size_t>(n_seeds));

    for (int i = 0; i < n_seeds; ++i)
    {
        seed_row r;
        r.seed = static_cast<uint32_t>(i);
        try
        {
            world_params p = no_prehistory();
            p.seed = r.seed;
            world w = make_hard_coded_world(p);
            seed_default_recipes(w, reg);
            // The landscape-search WINNER, not the seed candidate (BL-979).
            apply_shipped_landscape(w, reg, r.seed);

            const entity_id corp = w.player_entity;
            const auto      cit  = w.nations.find(corp);   // BL-1407: the seat is a nation
            if (cit == w.nations.end())
            {
                r.threw = true;
            }
            else
            {
                for (const entity_id bid : cit->second.state_assets)
                {
                    const auto bit = w.buildings.find(bid);
                    if (bit == w.buildings.end())
                        continue;
                    switch (bit->second.type)
                    {
                        case building_type::processing_facility: ++r.processing; break;
                        case building_type::extraction_site:     ++r.extraction; break;
                        default:                                 ++r.other;      break;
                    }
                }
                r.opening = cit->second.treasury;
                for (int t = 1; t <= settle_ticks; ++t)
                {
                    tick(w, reg, t);
                    if (w.nations[corp].treasury < 0.0f)
                        r.went_negative = true;
                }
                r.final_bal = w.nations[corp].treasury;
            }
        }
        catch (const std::exception& e)
        {
            r.threw = true;
            std::printf("%4u  THREW: %s\n", r.seed, e.what());
        }
        catch (...)
        {
            r.threw = true;
            std::printf("%4u  THREW: unknown\n", r.seed);
        }

        if (!r.threw)
            std::printf("%4u  %4d  %4d  %5d  %8.1f  %9.1f  %6s  %s\n",
                        r.seed, r.processing, r.extraction, r.other,
                        static_cast<double>(r.opening), static_cast<double>(r.final_bal),
                        r.went_negative ? "YES" : "no",
                        playable(r) ? "PLAYABLE" : "-");
        std::fflush(stdout);
        rows.push_back(r);
    }

    // --- Summary: why each rejected seed was rejected ------------------------
    int ok = 0, no_proc = 0, insolvent = 0, dipped = 0, threw = 0;
    std::vector<uint32_t> playable_seeds;
    for (const seed_row& r : rows)
    {
        if (r.threw)                { ++threw;      continue; }
        if (playable(r))            { ++ok; playable_seeds.push_back(r.seed); continue; }
        if (r.processing < 1)         ++no_proc;
        if (r.final_bal <= 0.0f)      ++insolvent;
        if (r.went_negative)          ++dipped;
    }

    std::printf("\n=== %d/%d playable ===\n", ok, n_seeds);
    std::printf("  rejected: %d no processing facility, %d ended insolvent, "
                "%d dipped negative, %d threw\n", no_proc, insolvent, dipped, threw);
    std::printf("  (a seed can be rejected for more than one reason, so these overlap)\n");

    std::printf("\nplayable seeds: ");
    if (playable_seeds.empty())
        std::printf("(none)\n");
    else
    {
        for (std::size_t i = 0; i < playable_seeds.size(); ++i)
            std::printf("%s%u", i ? ", " : "", playable_seeds[i]);
        std::printf("\n");
    }

    // Reports rather than gates: exit 0 unless generation actually threw, which is
    // seed_sweep_probe's failure condition and a real defect either way.
    return threw ? 1 : 0;
}
