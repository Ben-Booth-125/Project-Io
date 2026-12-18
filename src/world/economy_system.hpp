#pragma once

#include "components.hpp"
#include "recipe_registry.hpp"
#include "battle_system.hpp" // battle_dispatch (BL-467/BL-468)
#include "air_combat.hpp"    // air_day_tick, wing_upkeep_tick (BL-1449)
#include "sea_combat.hpp"    // sea_day_tick, ship_upkeep_tick (BL-1430)
#include "artillery.hpp"     // artillery_day_tick (BL-1643)
#include "supply_system.hpp" // interception_record (BL-1529)
#include "carried_supplies.hpp" // BL-1452: carried_supplies_day, the daily stock step
#include "nation_ai.hpp"     // nation_scorer_report (BL-542; Sprint N3 T4)
#include "nation_budget.hpp" // budget_claim, national_budget_tick (BL-537; Sprint N3 T4)
#include "nation_step.hpp"   // earmark_result (Sprint N3 T6)
#include "space_programme.hpp" // space_purchase (BL-644)
#include "space_effects.hpp"   // space_effects_report (BL-1584 / BL-1586)
#include "solar_storm.hpp"     // solar_storm_report (BL-1605)
#include "network_upkeep.hpp"  // network_purchase (BL-643)
#include "corp_command.hpp"    // firm_exit_record (BL-743)
#include "rocket_trade.hpp"    // BL-1922: rocket_params, the pads' rocket store
#include "logistic_points.hpp" // BL-1309: lp_tick
#include "shq.hpp"             // BL-1868: shq_intake_tick, the SHQ stockpile
#include "logistics.hpp"     // the network: traversal cost, reach, the anchor set
#include "logistic_points.hpp" // BL-1352: lp_tick, lp_supply_claim — the one LP system
#include "recruits.hpp"        // BL-1463: recruitment_tick, recruit_refill
#include "world.hpp"

#include <algorithm>
#include <array>
#include <chrono> // economy_step_phase_clock (BL-1117)
#include <cmath>  // BL-1335: nation_tax_due
#include <map>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

/// Per-building observability record produced by one economy step. Read by the
/// economy panel (idle/active state, output rate, limiting input) — held by the
/// app between econ ticks and not otherwise persisted.
// Each deposit carries a finite reserve (tile_component.resource_remaining, seeded
// at generation to richness × a reserve factor). Extraction draws the reserve down;
// as it nears empty the output tapers, then the building reports "out of resources".
// Hard-coded sensible estimates, iterated by playtest — not derived.
//
// PUBLIC because the prospective-profit estimate behind the tile construction
// ledger (BL-162) has to apply the SAME taper. It previously ignored the reserve
// entirely and priced a spent tile as though it were untouched, which put the
// tallest bar on the one candidate guaranteed to earn nothing. Two copies of a
// depletion curve is exactly how that divergence happens, so there is one.
constexpr float deposit_taper_ticks = 24.0f; ///< Output tapers over the last ~24 ticks (two years) of nominal yield (was 8 quarters).
constexpr float deposit_min_taper   = 0.05f; ///< Below 5% of nominal the reserve reads as exhausted.

/// The idle-a-loser reflex's window: consecutive loss ticks before a building idles.
/// One constant, read by the reflex and by the opening kit's input stock (BL-1487),
/// which shelves each kit processor's draw for this many ticks.
/// LABOUR FOLLOWS THE PEOPLE (Ben, 2026-11-25: "Currently we have workforce units, they
/// should just be a flat number of people"; POPULATION.md § The labour pool). A centre's
/// labour is a fixed share of its people - a twentieth works in industry - and a labour
/// unit is a thousand workers, so a centre of P thousand people supplies P / 20 units.
/// The share keeps today's world-wide labour: the scale table it replaces (1 / 3 / 10 /
/// 30 / 100 units an Outpost to a Metropolis) gave 0.051 units per thousand people over
/// the opening's centres. A razed centre, or one drained to no one, supplies nothing.
inline constexpr float k_labour_share            = 0.05f;
inline constexpr int   k_workers_per_labour_unit = 1000;
inline float centre_labour_units(const population_centre_component& pcc)
{
    if (pcc.razed || pcc.population <= 0)
        return 0.0f;
    return static_cast<float>(pcc.population) * k_labour_share; // thousands of people -> thousands of workers
}

inline constexpr int k_loss_streak_to_idle = 24; ///< Two years of months (was 8 quarters, BL-1642).

struct building_report
{
    entity_id     building = null_entity;
    entity_id     corp     = null_entity;
    entity_id     body     = null_entity;
    building_type type     = building_type::none;

    resource_type target_resource = resource_type::iron_ore; ///< Extraction only.
    uint16_t      recipe          = no_recipe;                ///< Processing only.

    bool  active    = false; ///< Produced output this tick.
    bool  idle      = false; ///< Produced nothing (no workforce / no deposit / below t_idle / misconfigured).
    bool  exhausted = false; ///< Extraction only: the tile's deposit reserve is spent ("out of resources").
    float output_quantity = 0.0f; ///< Units credited to the pool this tick (sum of outputs for a processor).

    /// Labour actually applied: `workforce_assigned × contention scalar` for the
    /// building's (corp, body). Equals `workforce_assigned` when labour is uncontended.
    float effective_workforce = 0.0f;

    bool          has_limiting   = false;               ///< Processing: a binding input exists.
    resource_type limiting_input = resource_type::iron_ore; ///< Processing: the scarcest input (pool-relative).
    /// Processing: the run fraction drawn and produced this tick (0 idle, 1 full).
    /// BL-1209: the top-up raises it; report-only.
    float run = 0.0f;

    /// PRODUCTION.md § Power is an input (Ben, 2026-12-11): the power this building
    /// wanted over a full run this tick (0: it draws none), the share of it the grid
    /// could fill, and what it drew. Report-only, NOT saved with the last report: a
    /// loaded game reads the next tick's.
    float power_need  = 0.0f;
    float power_fill  = 1.0f;
    float power_drawn = 0.0f;

    /// PRODUCTION.md § Extraction methods (BL-1867): the share of its method's input need
    /// this site drew this tick, and the output over the hand rate that bought it (1 and 1
    /// for a hand-dug site). Report-only; saved with the app's last report,
    /// because the card's input rows read it.
    float method_fill   = 1.0f;
    float method_scalar = 1.0f;
    /// The units of output its drawn inputs were for: it drew `inputs[r] * method_units`.
    float method_units  = 0.0f;
    /// What those inputs cost at the prices the tick draws them at: the posted price off the
    /// shelf, the import's where the shelf opened empty. Kept because the draw itself empties
    /// a short shelf, so a later look at it reads an import nobody paid for. NOT saved: a
    /// loaded game's card prices off the shelf (`estimate_building_profit`) until the next tick.
    float method_bill   = 0.0f;

    /// Processing: what this draw filed with the market this tick, per good, split as
    /// `run_processing` split it: `wanted` bid on the price, `suppressed` was silenced
    /// by the fair-price ceiling. Report-only, read by `quote_site` alone; saved with the
    /// app's last report (save_game.hpp part 5), never in the world snapshot.
    std::array<float, resource_count> wanted{};
    std::array<float, resource_count> suppressed{};
};

/// Per-corporation budget breakdown retained from the budget step (BL-072): the
/// flows that net to the balance delta applied this tick. `income`/`expenditure`
/// are the market cash flows (corp_cash_flow); `maintenance`/`wages` are the
/// operating costs apply_budget computes per building; `interest` is the BL-073
/// debt charge (0 until a corp's balance is negative). `net()` is exactly the
/// delta added to the balance this tick. Populated only when apply_budget is given
/// a breakdown sink — the headless harnesses leave it empty.
struct corp_budget
{
    float income      = 0.0f;
    float expenditure = 0.0f;
    float maintenance = 0.0f;
    float wages       = 0.0f;
    float interest    = 0.0f; ///< BL-073: charged only while balance < 0.

    /// BL-343: levies charged by enacted laws this tick — today, the extraction
    /// levy (a per-unit charge on raw output). Since BL-480 the charge is a
    /// TRANSFER into the enacting nation's treasury, bounded by that nation's
    /// jurisdiction — zero for a corp whose extraction stands outside it. This
    /// is the line that makes a law OBSERVABLE: a law the player cannot see
    /// working is indistinguishable from an unimplemented one.
    float levies      = 0.0f;

    /// BL-454: standing-force upkeep — the CREDIT half of what it costs to keep
    /// the corp's units this tick. Its OWN term, deliberately not folded into
    /// `wages`: a hidden term is a term nobody tunes, and the budget ledger has
    /// to be able to show the player what the army costs as against what the
    /// factories cost. The GOODS half is not here at all — that is a pool debit
    /// (economy_system.hpp § run_unit_upkeep), not a money flow.
    float upkeep      = 0.0f;

    /// BL-454 observability, not money: how many units the corp fields, and how
    /// many of those are not fully supplied. The budget ledger's force line
    /// calls the unmet part out — an army quietly weakening because its goods
    /// never arrive is exactly the thing a player must not have to infer.
    int   force_units      = 0;
    int   force_unsupplied = 0;

    /// BL-537 (Sprint N3): credits received from a nation this tick — the
    /// national budget's direct transfers to this corp, summed from
    /// `economy_report::national_budget.transfers` — BEFORE the earmarked
    /// spend that leaves the same tick. A `public_exploration` credit is paid
    /// in full and then spent in full by the survey dispatch it was for (NR-568:
    /// earmarked, not a top-up), so on that line the inflow here and the
    /// outflow of the dispatch net to zero across the tick; the ledger shows
    /// both rather than neither. The one INFLOW that is not market income.
    /// A COMPLETED space-programme purchase (BL-644) folds here too: the state
    /// paid for goods it consumed, the credit stays on the balance, and this
    /// is the line that explains it.
    float subsidies   = 0.0f;

    /// BL-1335: the tax this firm paid its home nation this tick — the tier's
    /// rate of the money loop's operating profit (NATIONS.md § Taxes and
    /// Discontent). A TRANSFER: the same float landed in the treasury. Debited
    /// by the nation step after apply_budget, like `subsidies` is credited.
    float taxes       = 0.0f;

    /// BL-1922 (TRADE.md § The rocket is a good): what the nation paid its Rocket Works to
    /// bring them up to break even, the sum of its works' rows in
    /// `economy_report::rocket_topups`. An expense of the nation AND an income of its
    /// works, whose costs are already in the rows above and out of the same treasury: paid
    /// and received cancel, so `net()` does not take it a second time.
    float rocket_topup = 0.0f;

    /// The per-tick balance delta: income less every outflow.
    float net() const
    {
        return income + subsidies - expenditure - maintenance - wages - interest - levies - upkeep
               - taxes;
    }
};

/// BL-1403 (Ben, 2026-10-23; NATIONS.md § Taxes and Discontent): the tax a nation
/// takes back from the @p wages its own buildings paid this tick, at tier @p tier —
/// the tier's rate of the wages, 0 when nothing was paid. The one definition
/// apply_budget's state pass credits and a harness re-derives.
inline float nation_wage_tax(float wages, int tier, const tax_params& p)
{
    if (!std::isfinite(wages) || !(wages > 0.0f))
        return 0.0f;
    const float tax = wages * p.rate[tax_tier_index(tier)];
    return (std::isfinite(tax) && tax > 0.0f) ? tax : 0.0f;
}

/// BL-1335: the tax a firm owes its home nation on this quarter's money loop at
/// tier @p tier — the tier's rate of the operating profit (income less
/// expenditure, maintenance, wages, interest, levies and upkeep; subsidies and
/// taxes excluded), 0 when that profit is not positive. The one definition
/// apply_budget charges and a harness re-derives.
inline float nation_tax_due(const corp_budget& b, int tier, const tax_params& p)
{
    const float profit =
        b.income - b.expenditure - b.maintenance - b.wages - b.interest - b.levies - b.upkeep;
    if (!std::isfinite(profit) || !(profit > 0.0f))
        return 0.0f;
    const float tax = profit * p.rate[tax_tier_index(tier)];
    return (std::isfinite(tax) && tax > 0.0f) ? tax : 0.0f;
}

/// One background-corp agency action taken this tick (the BL-079 reflexes). Pure
/// derived data recorded alongside the action — recording changes nothing about
/// the action itself, so determinism is untouched. Consumed by the chat feed
/// (BL-205) and, later, the BL-202 decision log.
struct agency_event
{
    enum class kind : uint8_t
    {
        recipe_switch,     ///< A floored processor switched to a healthier recipe.
        idled,             ///< A sustained loss-maker was decommissioned.
        // --- BL-202 strategic-command kinds (the scored-utility layer) ---
        built,             ///< A new building was placed (`tile` set; `building` is the new id).
        demolished,        ///< An owned building was removed.
        workforce_set,     ///< The workforce dial moved (`value` = new target, 0–200).
        resumed,           ///< An idled building was brought back online.
        road_placed,       ///< A road was laid (`tile` set; `value` = tier 1–3).
        survey_dispatched, ///< A survey was dispatched (`building` unused; `tile` = body id).
        hired,             ///< A unit was raised (BL-324; `tile` = muster tile, `value` = roster index).
        // --- BL-293: the order book (`building` unused; `tile` = body id) ---
        order_placed,      ///< A standing sell order was placed (`value` = resource id).
        order_removed,     ///< A standing sell order was withdrawn (`value` = resource id).
    };

    entity_id corp;
    entity_id building;
    kind      what;
    uint16_t  new_recipe = 0;           ///< recipe_switch only: the recipe switched to.
    entity_id tile       = null_entity; ///< built / road_placed: target tile; survey_dispatched / order_*: body.
    int       value      = 0;           ///< workforce_set: new target; road_placed: tier; order_*: resource id.
};

/// BL-1209 (MARKETS.md § Price resolution, "A short shelf is shared pro-rata",
/// Ben 2026-10-07) — ONE DRAW ADMITTED AGAINST A SHELF, as a phase's pre-pass
/// sees it before anything is drawn. A phase (the construction pass, the
/// processor pass) lists every draw it is about to make, in its own visit
/// order, and `ration_short_shelves` says how much of each SHORT shelf each draw
/// may take: the same share of its want, not first-come by id.
struct shelf_claimant
{
    entity_id building  = null_entity; ///< the drawing building (report attribution)
    entity_id market    = null_entity; ///< the shelf drawn
    /// The draw runs only at coverage >= threshold (a processor's t_idle, a
    /// site's pause_below); coverage 0 never runs.
    float     threshold = 0.0f;
    std::array<float, resource_count> need{};  ///< full-run need per good
    std::array<float, resource_count> own{};   ///< met without the shelf (the pool's take)
    std::array<float, resource_count> claim{}; ///< the want ADMITTED against the shelf (under the ceiling)
    std::array<bool,  resource_count> gates{}; ///< goods whose coverage decides whether it runs
};

/// BL-1209 — ONE PHASE'S SHARE OF ITS SHORT SHELVES: a FLOOR reserved for each
/// draw, then the remainder in visit order (MARKETS.md § Price resolution, "A
/// short shelf is shared pro-rata"). Rows parallel the claimant list.
///
///   * A shelf is CONTENDED when the admitted want against it (every claimant)
///     exceeds what it holds as the phase opens. An uncontended shelf is drawn
///     exactly as before BL-1209 (reserved 0 — so an uncontended world is
///     byte-identical).
///   * A claimant is HOPELESS when it cannot run even at its best case — every
///     good's claim met as far as the shelf holds it — so an empty co-input
///     shelf (share 0) marks it up front. A hopeless claimant reserves nothing,
///     but may still draw what nobody reserved.
///   * Every other claimant on a contended shelf gets the same share of its
///     want reserved: `floor = claim x min(1, shelf / total)`, the total over
///     the claimants that are not hopeless.
///   * Each draw, in visit order, may take its full need from what the shelf
///     holds BEYOND the floors still reserved for the draws not yet visited
///     (`reserved_after`, a suffix sum in visit order). A draw that takes less
///     than its floor — short on another good, covered by its own pool, a
///     partial run — releases the rest to the draws after it; an equal share too
///     small to run anybody accumulates down the order until it runs someone.
///   * The phase then TOPS UP: a draw left short gets a second turn, in visit
///     order, at whatever the shelves still hold (see run_economy_step / the
///     construction pass). So no shelf ends a phase holding stock that an
///     admitted draw left short could have used.
/// Pure, deterministic: visit order only; nothing iterates a hash map.
struct shelf_ration_plan
{
    std::vector<char> contends; ///< claims against a shelf contended as the phase opens
    std::vector<char> hopeless; ///< cannot run even at its best case
    std::vector<std::array<float, resource_count>> floor;          ///< reserved share (0 off contended goods)
    std::vector<std::array<float, resource_count>> reserved_after; ///< floors of LATER claimants, same shelf
    std::vector<std::array<bool, resource_count>>  on_contended;   ///< claims good r on a contended shelf
    bool any = false; ///< some shelf is contended (else every row is zero: the old draw)
};
/// @p held_back (Ben, 2026-10-25), when given, is stock per market already
/// CLAIMED and not yet drawn — construction's materials owed in arrears — and is
/// read as off the shelf. nullptr (every caller but construction's forward claims)
/// reads the shelf as it stands.
shelf_ration_plan plan_short_shelves(const world& w, const std::vector<shelf_claimant>& claimants,
                                     const std::map<entity_id, std::array<float, resource_count>>* held_back = nullptr);

/// BL-1209 — one draw off a CONTENDED shelf, for the verify surface (report
/// only; nothing in the sim reads it). `phase` 'c' construction, 'p'
/// processing. `drawn` is the whole phase's take, top-up included; `access`
/// what the shelf offered the draw on its first turn (shelf less the later
/// floors); `run` the draw's final run fraction (a site's rate).
struct shelf_ration_row
{
    entity_id     market   = null_entity;
    entity_id     building = null_entity;
    std::uint16_t r        = 0;
    char          phase    = 'p';
    bool          hopeless = false;
    float         claim    = 0.0f;
    float         floor    = 0.0f;
    float         access   = 0.0f;
    float         drawn    = 0.0f;
    float         run      = 0.0f;
};

/// BL-1745: one province's ordinary labour pool for one owner nation, one tick.
struct province_labour_row
{
    entity_id body    = null_entity;
    float     supply  = 0.0f; ///< Labour units the owner's centres in the province give.
    float     demand  = 0.0f; ///< Labour units the owner's producing buildings there want.
    float     granted = 0.0f; ///< min(supply, demand).
};

/// BL-1209 — the phase's own check of the invariant, report-only: after the
/// top-up, how many admitted draws on a contended shelf could STILL run more off
/// what the shelves hold (must be 0), and how many top-ups the phase took.
struct shelf_phase_audit
{
    int   claimants      = 0;    ///< draws on a contended shelf
    int   topups         = 0;    ///< second turns that drew more
    /// Draws that could still have run more off a shelf holding stock after the
    /// phase. Processing: audited INDEPENDENTLY of the top-up over every
    /// processor (audit_processing_shelves); `stranded` on a contended shelf
    /// (the invariant: must be 0), `stranded_open` on an uncontended one (first-
    /// come; reported, not bound). Construction: re-read on the real shelves.
    int   stranded       = 0;
    int   stranded_open  = 0;
    float stranded_units = 0.0f; ///< processing: shelf stock those draws could have used
};
/// Result of one economy step: the per-building reports plus the auto-bought
/// input shortfalls per (corp, body), which become market demand and corporate
/// expenditure downstream (market_clearing.hpp / budget_system.hpp).
/// BL-1885 (qualification ladder; POPULATION.md § Qualification): what one
/// completed schooling building adds to its nation's score each month, in labour
/// units (1 = a thousand technical workers). A tuning dial; the score persists, so
/// one school's share settles at 480 × this over a working life.
inline constexpr float k_score_per_school_month = 0.25f;
/// BL-1885: the same for a university (City+ only; it also makes research points).
inline constexpr float k_score_per_university_month = 0.5f;
/// BL-1885 (Ben, 2026-12-13): a qualification lasts a 40-year working life; each
/// month 1/480 of the score expires and the people replace 1/480 of the opening score.
inline constexpr float k_qualification_life_months = 480.0f;
/// BL-1885 (Ben, 2026-12-13, "start relatively high, scaled by history"; floor lowered 2026-12-14): the opening
/// score is (floor + history × fraction) × the 3 × workforce ceiling. Tuning dials.
inline constexpr float k_qualification_open_floor   = 0.05f;
inline constexpr float k_qualification_open_history = 0.6f;

/// BL-1885 (qualification ladder): one nation's month of the qualification
/// score (economy_report::qualification_ladder). Labour units throughout.
struct qualification_ladder_row
{
    float workforce = 0.0f; ///< the nation's centres' labour, every body
    float expired   = 0.0f; ///< the score that expired this month (1/480 of the stock)
    float produced  = 0.0f; ///< what the people's replacement, schooling and universities added
    float available = 0.0f; ///< the score this month: stock - expired + produced, capped at 3 x workforce
    float claimed   = 0.0f; ///< tier-weighted claims its buildings made
    float occupied  = 0.0f; ///< what the granted claims occupy (<= available; not spent)
    float spare     = 0.0f; ///< available - occupied: the unoccupied score
    float heads[k_qualification_tier_count] = {}; ///< heads employed per tier (technical, advanced, expert)
};

struct economy_report
{
    std::vector<building_report> buildings;

    /// BL-1309: this tick's Logistic Points — every nation's pool, every
    /// producing building's need, coverage and grant (logistic_points.hpp).
    lp_tick logistic_points;

    /// BL-1843 fix round: THE BILL'S COMMITMENT LEDGER for this tick, a reading (derived,
    /// never saved): what the funding gate (and a funded raise) reserved for Logistic Point
    /// bills, and every nation's summed `state_ledger` commitment just before the bill pass
    /// and just after the charge. Each reservation is charged or released in the pass, so
    /// `after = before - reserved` (a nation's commitment never reads below 0).
    float lp_bill_reserved      = 0.0f;
    float lp_bill_commit_before = 0.0f;
    float lp_bill_commit_after  = 0.0f;

    /// BL-1463 (MILITARY.md § Recruits): what the bases made this quarter, and the
    /// recruits the refills delivered at their granted share.
    recruitment_tick recruitment;
    int              recruits_refilled = 0;
    /// BL-1423 (MILITARY.md § Land — equipment, refit and manpower): the men the land
    /// refills regained and the equipment goods they drew off the shelves.
    refit_tally      refit;
    int              air_recruits_refilled = 0; ///< Ben, 2026-10-31: wings refill too

    /// BL-1266 (TRADE.md § The Planetary Marketplace): every building whose goods
    /// UPKEEP went unmet this tick (`run_building_upkeep`). A trade building in
    /// it makes no trade points this tick (`building_trade_points`).
    std::set<entity_id> upkeep_unmet;

    /// Building id → index into `buildings`, filled once by run_economy_step after
    /// the production pass (BL-360). estimate_building_profit resolves its row here
    /// rather than scanning `buildings` — that scan was O(B²) per tick under the
    /// BL-079 reflex loop and the BL-202 strategic step. Empty on a hand-built
    /// report; readers then fall back to the scan.
    std::unordered_map<entity_id, std::size_t> building_row;

    /// Background-corp agency actions taken this tick (BL-079), in the
    /// deterministic order they were applied. See agency_event.
    std::vector<agency_event> agency_events;

    /// The corps the strategic tier EVALUATED this tick, in sorted-id order —
    /// whether or not they then acted. Recorded so a driver's cadence can be
    /// proven through the real tick rather than inferred (BL-568: the live app
    /// ran half the roster for weeks and nothing could see it). Includes the
    /// player corp only under `corp_ai_params::spectating`.
    std::vector<entity_id> corps_evaluated;

    /// Battles that did something this tick (BL-467/BL-468), in the same sorted
    /// (province, attacker, defender) order the battle record is walked in.
    ///
    /// THE WORLD REPORTS; THE PRESENTATION LAYER VOICES. This is the same seam
    /// `agency_events` established and the one NR-407 said BL-458's silent
    /// interdiction was waiting for: a world event needs somewhere to be recorded
    /// that is not `src/ui`, because the world layer must not depend on the UI.
    /// `session_history` turns these into comms lines; the battle card reads the
    /// live record instead, since it wants the trace rather than a summary.
    ///
    /// It includes battles that CONCLUDED this tick, which `world::battles` no
    /// longer holds — the aftermath is the line a player most needs and it
    /// describes something already erased.
    std::vector<battle_dispatch> battle_dispatches;

    /// BL-1925: rockets destroyed on the days this step walked, every nation's, for the
    /// presentation layer. A report row: not saved, and no simulation step reads it.
    std::vector<rocket_loss> rocket_losses;

    /// BL-1529: convoys cut, raided or lost this tick, on land and sea, for the
    /// presentation layer to voice (LOGISTICS.md § 7: an interception is announced).
    std::vector<interception_record> interceptions;

    /// BL-1449 (air combat): what this tick's air days and the wing upkeep did.
    air_day_tick     air;
    wing_upkeep_tick wing_upkeep;

    /// BL-1430 (MILITARY.md § Sea): what this tick's ship upkeep did.
    ship_upkeep_tick ship_upkeep;

    /// Per (corporation, pool key) — BL-1003: the MARKET the draw happened in
    /// (the consumer's tile market), or the body id on a market-less body. The
    /// input quantities a consumer could not cover
    /// from its own pool and auto-bought from the market this tick — the FILL.
    /// Resource-indexed. This is goods actually RECEIVED, and it is what the
    /// money follows: auto_buys, the VWAP accumulator, and corporate expenditure
    /// all read this and must keep reading it (market_clearing.cpp).
    std::map<std::pair<entity_id, entity_id>, std::array<float, resource_count>> purchases;

    /// Per (owner, market) — the units an empty shelf IMPORTED this tick
    /// (`shelf_imports`, MARKETS.md § An empty shelf imports): already the
    /// 1.5x quantity. Billed by clear_markets at `import_price` to the owner's
    /// expenditure; no exchange row, no seller — the money leaves the world.
    std::map<std::pair<entity_id, entity_id>, std::array<float, resource_count>> imports;

    /// BL-441. Per (corporation, pool key), keyed exactly as `purchases`
    /// (BL-1003): the input quantities a consumer WANTED
    /// from the market this tick — the WANT, whether or not the draw succeeded.
    /// Resource-indexed, and the ONLY thing `mc.demand` is allowed to read.
    ///
    /// The distinction is the one BL-422 landed on the sell side, applied to the
    /// buy side: SUPPLY is an offer and INVENTORY is a delivery; likewise a WANT
    /// is a bid and a FILL is a receipt. The register used to record fills, so a
    /// processor that needed 16 units of an input and could draw only 2 told the
    /// market it wanted 2 — the resource then read to resolve_price as one almost
    /// nobody wants, its price never rose, and scarcity was invisible. Never pay
    /// against this map: doing so would credit deliveries nobody made.
    ///
    /// Same key type and same std::map as `purchases`, deliberately: this seam is
    /// where BL-422 found a latent unordered_map float-accumulation
    /// nondeterminism, so the accumulation order must stay SORTED.
    std::map<std::pair<entity_id, entity_id>, std::array<float, resource_count>> wants;

    /// BL-654 ATTRIBUTION MIRROR: the subset of `wants` contributed by the two
    /// upkeep passes (`run_unit_upkeep`, `run_building_upkeep`). Every figure
    /// here is ALSO in `wants`, which stays the one register clearing reads —
    /// this map is never summed into `mc.demand` and is never paid against.
    ///
    /// It exists because `wants` deliberately merges its consumers (the market
    /// does not care who bid), and demand_census recovers the construction half
    /// from world state and calls the remainder "processing". Before BL-654 that
    /// remainder was exactly processing; now the upkeep bid is in there too, and
    /// with no tag the census would report the Industry channel as processing
    /// demand — a report about a different world, which is the failure that
    /// census exists to prevent.
    ///
    /// Same key type and same std::map as `wants`, for the same
    /// sorted-accumulation reason.
    std::map<std::pair<entity_id, entity_id>, std::array<float, resource_count>> upkeep_wants;

    /// BL-1217 G1b R3: PROCESSORS' want only (run_processing) — what each
    /// wanted from the market for a full run, less its own pool: the part the
    /// fair-price ceiling admitted (ALSO in `wants`) PLUS the part it silenced
    /// (ALSO in `hauler_wants`; Ben 2026-10-09). Construction and upkeep never
    /// write here. Never summed into `mc.demand` and never paid against: the
    /// ceiling still keeps the silenced part out of the price. clear_markets copies it to
    /// `market_component::processor_want`, the shelf the background pull
    /// leaves (MARKETS.md step 3). Same key, same sorted std::map as `wants`.
    std::map<std::pair<entity_id, entity_id>, std::array<float, resource_count>> processor_wants;

    /// BL-1203 (water reaches dry markets; SUPPLY.md § A shipment, "What a
    /// hauler sees as unmet demand", Ben 2026-10-05): the HAULER-ONLY want — a
    /// processor's input and a construction site's material that went unbid
    /// because the posted price stood over the fair-price ceiling (BL-1172: a
    /// draw over the ceiling does not bid). Keyed (corp, market) like `wants`.
    /// NEVER summed into `mc.demand` and never paid against: clearing copies it
    /// to `market_component::hauler_want`, which only the dispatcher's room
    /// (`dispatch_absorbable`) reads. Same std::map, same sorted accumulation.
    std::map<std::pair<entity_id, entity_id>, std::array<float, resource_count>> hauler_wants;


    /// BL-1209: every draw off a CONTENDED shelf this tick, rationed pro-rata
    /// (`plan_short_shelves`), and each phase's own invariant audit
    /// ([0] construction, [1] processing). Report-only — the verify surface.
    std::vector<shelf_ration_row> shelf_rations;
    std::array<shelf_phase_audit, 2> shelf_audit{};


    /// Per (corporation, body): the pool-level workforce scarcity figure this
    /// tick — `min(1, supply/demand)`, rescaled by habitability efficiency after
    /// production. Since BL-614 (wage competition) this is a REPORTING aggregate
    /// (the economy panel's number, and the wage fallback for a building
    /// `building_labour` below never saw); the scalar actually applied to each
    /// building is per-building, in `building_labour`. Below 1.0 means the pool
    /// is contended and allocation ran by offered wage
    /// (docs/economy/POPULATION.md § Contention).
    std::map<std::pair<entity_id, entity_id>, float> workforce_contention;

    /// BL-1745 (labour per province; POPULATION.md § The labour pool): per (owner
    /// nation, province) - province 0 for ground in no province, and for a body no
    /// centre reaches - the ordinary pool this tick: its supply (the labour of the
    /// owner's centres standing in the province), its demand and what was granted, in
    /// labour units. The pool `workforce_contention` aggregates per body. Derived each
    /// tick, never saved.
    std::map<std::pair<entity_id, uint32_t>, province_labour_row> province_labour;

    /// BL-614 (wage competition): per BUILDING, the labour-allocation factor
    /// applied this tick — the fraction of `workforce_assigned` the pool
    /// granted, ordinary and qualified (BL-613) constraints folded together,
    /// rescaled by habitability efficiency after production (the same rescale
    /// `workforce_contention` gets). One entry per completed producing building
    /// (extraction / processing); 1.0 when its pools are uncontended. When a
    /// pool is contended, scarce labour goes to the buildings offering the
    /// higher wage — offered wage = base_wage × (1 + wage_bid), descending,
    /// then building id ascending — so entries differ ACROSS one (corp, body)
    /// pool, which is what the uniform proportional scalar could never do. Read
    /// by the budget step (wages at the offered rate on this allocation) and by
    /// estimate_building_profit; absent keys read as the (corp, body) aggregate.
    std::map<entity_id, float> building_labour;

    /// BL-613 / BL-1885 (qualification ladder): per NATION, the qualified grant
    /// applied this tick — `min(1, score available / tier-weighted claims)`. A
    /// building running a qualified method is throttled by its own grant BESIDE
    /// the ordinary pool's (docs/economy/POPULATION.md § Qualification). Present
    /// only for a nation with at least one qualified claim this tick.
    std::map<entity_id, float> qualified_contention;

    /// BL-1885 (qualification ladder; POPULATION.md § Qualification): per NATION,
    /// the month's score ledger and the heads it employed per tier — the public
    /// complexity reading (§ "The ladder is public"). Every figure in labour
    /// units (a thousand workers, or a thousand technical worker-months of
    /// score). One row for every live nation, each tick. Derived, never saved.
    std::map<entity_id, qualification_ladder_row> qualification_ladder;

    /// Per-body mean habitability aggregate (BL-048): weighted average of all
    /// population-centre tiles on the body. 0.0 = uninhabitable, 1.0 = full.
    std::map<entity_id, float> body_habitability;

    /// Per-corporation budget breakdown for this tick (BL-072): the four+1 flows
    /// netting to the balance delta. Populated by apply_budget when given a
    /// breakdown sink (app's live loop); empty under the headless harnesses, which
    /// do not request it. Read by the Balance Ledger / Economy panel.
    std::map<entity_id, corp_budget> budgets;

    // ---- The nation spines (BL-537 / BL-542; Sprint N3 slice 1) -----------
    // Three records the national pass leaves on the tick's report, so a surface
    // can see a nation act the way it already sees a corp act. Produced in tick
    // order: the strategic tier emits `budget_claims` while it scores; the
    // nation step (`run_nation_step`, after `apply_budget`) scores the nations
    // into `nation_scores`, runs the budget over the claims, and leaves the
    // pass's own report in `national_budget`. Each is empty on a tick that
    // produced nothing; none is persisted.

    /// Claims on a nation's budget raised THIS tick, in emission order. Two
    /// producers: `run_corp_strategic_step`'s cash gate — a rival whose
    /// top-scoring survey it could not afford asks its home nation to fund that
    /// survey in full (`public_exploration`, subject = the body), at most one
    /// per corp per evaluation — and `derive_space_programme_claims` (BL-644,
    /// inside `run_nation_step`), the state's own purchase claims. Emission
    /// order is each producer's sorted walk, and the budget pass re-sorts into
    /// its own order anyway.
    std::vector<budget_claim> budget_claims;

    /// BL-1227 (the chain start; AI_OPPONENT.md § 11, Ben 2026-10-07/08): every
    /// mine candidate whose zero-bid veto was lifted this tick because the SAME
    /// corporation, in the same evaluation, refused one of its own processor
    /// candidates only for want of that input in that market. Reported only —
    /// the lifted candidate then competes on its ordinary, unboosted score, so a
    /// row here is not a build. Transient: a report is never saved.
    struct chain_start_lift
    {
        entity_id     corp   = null_entity;
        entity_id     tile   = null_entity;
        resource_type target = resource_type::iron_ore;
    };
    std::vector<chain_start_lift> chain_start_lifts;

    /// What the national budget pass did this tick: per-nation / per-line
    /// detail, the total moved, and every transfer (who paid whom, for what).
    /// "Who is paying me" (BL-555) reads `transfers`; the earmarked dispatch
    /// walks the `public_exploration` entries.
    national_budget_tick national_budget;

    /// What the nation scorer did this tick: the term breakdown for every
    /// nation DUE on the cadence, plus the coverage counts that keep a sweep
    /// from passing vacuously. BL-558 renders it.
    nation_scorer_report nation_scores;

    /// What each paid EARMARK did this tick (Sprint N3 T6): the survey a nation
    /// bought for a corp, dispatched or clawed back. An earmark is not a subsidy
    /// — it leaves the corp's balance where it found it — so it is reported here
    /// rather than folded into `budgets[corp].subsidies`. BL-555's line.
    std::vector<earmark_result> earmarks;

    /// What the space programme did this tick (BL-644): every state purchase
    /// intent, from "the share could buy a lump" through funded (the budget
    /// paid it) to completed (the goods left the supplier's pool and ceased to
    /// exist — the satellite launched). The State demand channel's census
    /// surface: a completed row is realised state demand for its `resource`
    /// and `quantity`; an unfunded row is demand the treasury could not yet
    /// cover. In emission order (ascending nation, then the fixed good order).
    std::vector<space_purchase> space_purchases;

    /// What network upkeep did this tick (BL-643): every Infrastructure-channel
    /// purchase intent — the material bill each nation's road/hub network asked
    /// for, what the `logistics_maintenance` share actually funded (pro rata,
    /// unlike the space programme's lumps), and what left the supplier's pool
    /// and ceased to exist. The census surface: `quantity` is the bill,
    /// `drawn` the realised consumption, and the gap is demand the budget
    /// could not pay. In emission order (ascending nation, stone then timber).
    std::vector<network_purchase> network_purchases;

    /// What the research pass did this tick (BL-1273): one row per nation,
    /// ascending — the academic-research line's share, what it actually spent
    /// out of the treasury (min(share, what the queue owes); a direct
    /// expenditure credited to nobody), the RP that reached the pool and the
    /// nodes completed. The treasury ledger's explanation of the research debit.
    std::vector<research_accrual> research;

    /// BL-1275: what the nation research AI weighed this tick — one row per
    /// nation whose queue was idle and that it may act for, ascending.
    std::vector<research_ai_pick> research_picks;
    /// BL-1589: the quarter's space picks, one per non-player nation, ascending id.
    std::vector<space_ai_pick> space_picks;
    /// BL-1608: the quarter's far-space picks, one per non-player nation, ascending id.
    std::vector<far_space_pick> far_space_picks;
    /// BL-1927: the pad settings rival nations changed this month, ascending nation then pad.
    std::vector<pad_setting_pick> pad_setting_picks;
    /// BL-1929: the food and water orders rivals set or cleared for their bases this month.
    std::vector<base_supply_pick> base_supply_picks;

    /// What the space-asset step did this quarter (BL-1327; space_assets.hpp):
    /// launches and their cost (the launch debit), arrivals, and the upkeep
    /// paid or unpaid. Both debits are direct treasury expenditures, credited
    /// to nobody; this is the treasury ledger's line for them.
    space_asset_step_report space_assets;

    /// What the station step did this quarter (BL-1583 / BL-1585; stations.hpp):
    /// astronauts trained, stations and modules lost with their crew, refits
    /// completed, and the modules working or stopped by a budget shortfall.
    station_step_report stations;

    /// What the space-effects step did this quarter (BL-1584 / BL-1586;
    /// space_effects.hpp): rations bought or a station starved, RP earned in
    /// coverage, factory lots, regions mapped from orbit.
    space_effects_report space_effects;

    /// BL-1605 (solar_storm.hpp; EVENTS.md § Solar storms): whether this quarter
    /// carries a solar storm, whom it struck (satellites dark, station modules
    /// stopped), and which nations a working Observatory warned of next
    /// quarter's. Report-only: the storm is derived from seed and tick.
    solar_storm_report solar_storms;

    /// BL-1335 (NATIONS.md § Taxes and Discontent): each nation's tax quarter —
    /// tier, credits taken, Discontent before and after. Ascending nation id.
    std::vector<nation_tax_row> taxes;

    /// BL-1335: what the tax scorer weighed for each nation DUE this quarter
    /// (the seat's nation never, in play). Ascending nation id.
    std::vector<tax_ai_pick> tax_picks;

    /// Which firms the insolvency wind-up erased this tick (BL-743), with the
    /// written-off balance and what was liquidated. Report-only — the lapse
    /// and census read it; nothing feeds it back into the sim.
    std::vector<firm_exit_record> firm_exits;

    /// BL-1922 (TRADE.md § The rocket is a good): what each nation paid each Rocket Works
    /// this month to bring it up to break even, by building; the same amounts are its
    /// `budgets[nation].rocket_topup`. Written once, by `book_rocket_topups` at the head
    /// of the nation step, after the prices cleared. `rocket_topups_booked` says it was:
    /// until then a reading of a works asks the top-up live, after it reads this.
    std::map<entity_id, float> rocket_topups;
    /// What `run_pad_intake` drew for each nation's pads this tick, at posted prices: money the
    /// rockets' purse counts as spent (rocket_flights.cpp). Same tick only: neither saved nor read later.
    std::map<entity_id, float> pad_spend;
    bool                       rocket_topups_booked = false;
    /// BL-1868 (MARKETS.md § The one held stock): what each nation's SHQ intake drew this
    /// tick, at posted prices - its `strategic_reserve` spend (`run_shq_intake`). Same tick only.
    std::map<entity_id, float> shq_spend;
    /// BL-1868: the intake pass's account (a reading).
    shq_intake_tick            shq_intake;
};

/// Run one economy step over every corporation's buildings: extraction credits
/// the (corp, body) pool with its target resource and draws the same amount from
/// the tile's finite `resource_remaining` reserve (tapering as it nears empty,
/// then reporting the building exhausted); processing runs its recipe pool-first
/// under the two-threshold partial-run model (registry t_full/t_idle), accruing
/// outputs and recording the auto-bought shortfall. Deterministic: corporations
/// are visited in ascending id order, assets in their stored order.
///
/// @param w   World; the (corp, body) pools are mutated in place.
/// @param reg Loaded recipe/economy registry.
/// @param spectating BL-409: when true the session has no human seat, so the
///        strategic tier evaluates EVERY corp including `w.player_entity`.
///        Defaulted so no existing caller (harnesses included) changes.
/// @return    The step report (building states + auto-bought shortfalls).
///
/// BL-1352: the step resolves this tick's Logistic Points itself — the marching
/// claims first, then production's grants on what is left — so no caller hands it a
/// pool any more. The legacy per-anchor pool (`lp_pool_map`) is gone with it.
/// BL-1435 (muster queue): advance every muster @p days and raise the ones that complete
/// as units at their base, stamped as standing from the close of @p raised_day_stamp.
/// BL-1704 (raising ticks daily, Ben 2026-11-19): the day walk (`advance_quarter_to`)
/// calls it at the close of every day, so a muster completes on its own day.
void advance_musters_days(world& w, int days, int raised_day_stamp);

/// A whole month of `advance_musters_days`, stamped at the month's close. For a harness
/// that steps the queue alone; the economy step walks musters by days.
void advance_musters(world& w);

/// Refit to a newer type (Ben, 2026-10-27; MILITARY.md § The muster interface): take
/// @p days off every refitting unit; one that reaches zero takes its new type, keeping
/// its men, establishment, readiness and morale. Daily beside advance_musters_days
/// (BL-1704).
void advance_refits_days(world& w, int days);

/// A whole month of `advance_refits_days`, for a harness that steps it alone.
void advance_refits(world& w);

/// BL-1637 (SPACE_ASSETS.md § Boost): THE PAD'S INTAKE. Every staffed Launchpad of a
/// nation holding Rocketry draws its boost method's daily rate x the tick's days of
/// launch goods (no more than the room under `boost_cap`) off its own market's shelf in
/// the method's ratio (BL-1922, `boost_method_at`) and banks them as boost: the full intake is posted as a want
/// (`report.wants`, or `report.hauler_wants` for a good over the fair-price ceiling,
/// @p reservation_mult, which is not drawn), the draw is booked in
/// `report.purchases` for the clear to bill, and no nation's draws exceed what its
/// treasury can pay. Ascending nation id, pads ascending; inert before the research
/// age opens. Called by run_economy_step after building upkeep; exposed so a
/// harness can run it alone.
/// BL-1922 (TRADE.md § The rocket is a good): and the same pads bid for rockets up to
/// `rocket_params::pad_storage`, posted and billed the same way, the want itself no more
/// than the treasury can pay for.
void run_pad_intake(world& w, const space_asset_params& sp, float reservation_mult,
                    economy_report& report, const rocket_params& rp = {});

/// BL-1637: the goods one unit of boost is made of by boost method @p method — the
/// basket run_pad_intake draws, exported so a registry (chain_depth's launch_draw
/// injector) reads the draw itself rather than a second copy of it.
std::array<float, resource_count> pad_intake_basket(const space_asset_params& sp, uint8_t method = 0);

economy_report run_economy_step(world& w, const recipe_registry& reg,
                                bool spectating = false);

/// Construction is measured in DAYS (Ben, 2026-10-24; PRODUCTION.md § Construction
/// is measured in days). Advance every site under construction from the world's
/// cursor (`world::construction_quarter_day`) to day @p day_in_quarter (clamped to
/// [0, 90]) of the current quarter, one day at a time, each day visiting sites in
/// ascending id: a site makes its quarter's rate of progress (rate x days, capped at
/// the days its clearing paid for) and COMPLETES ON THE DAY its days run out — it
/// becomes operational then, a port or hub joins logistics then
/// (invalidate_logistics_caches), and a market may emerge then (maybe_spawn_market).
/// Never moves the cursor back. Returns the days advanced. The app calls this from
/// its day loop; `run_economy_step` catches the rest of the quarter up itself, so a
/// world stepped by quarters completes every site on the same day.
int advance_construction_to(world& w, const recipe_registry& reg, int day_in_quarter);

/// CREDITS UP FRONT, MATERIALS IN ARREARS (Ben, 2026-10-25, ruling NR-1073;
/// PRODUCTION.md § Construction is measured in days). A freshly placed site @p b
/// (its days set, not yet in the world) PAYS ITS WHOLE FLAT BUILD COST now, from
/// @p payer's treasury (`construction_credit_cost`; a @p founding site is priced by
/// its generation caller and pays nothing here), and builds from the day after the
/// world's cursor — the placement day — for the days left in this quarter, at the
/// rate the shelf allows LESS every claim already on it (`construction_claims_on`).
/// Nothing is drawn: each day built is owed its materials, drawn at the next tick.
/// The build door (construction.cpp) calls this, after its affordability gate.
void begin_construction_on_placement(world& w, const recipe_registry& reg, entity_id payer,
                                     building_component& b, bool founding);

/// The flat credits a site pays at placement: `build_cost` x its days over the
/// authored quarters x 90 — the flat part of `construction_capex`.
float construction_credit_cost(const recipe_registry& reg, const building_component& b);

/// What construction has CLAIMED on @p market's shelf and not yet drawn (Ben,
/// 2026-10-25): every site's materials owed in arrears, and the materials and
/// capacity for the days it will still build this quarter at its set rate. Derived
/// from saved state (ascending id), never stored; zero for an unpriced good
/// (nothing would be drawn of it). A site buys over the fair-price ceiling (Ben,
/// 2026-12-10), so a dear good is claimed like any other.
std::array<float, resource_count> construction_claims_on(const world& w, const recipe_registry& reg,
                                                         entity_id market);

/// THE ECONOMY STEP'S PHASE CLOCK (BL-1117, settle tick one) -- REPORTED ONLY.
/// One settle tick of the twelve cost 30-40x the others, and the lap clock
/// (campaign_settle.hpp) put all of it inside lap 1. These stamps split
/// `run_economy_step` by its own phases, in call order, so the settle's
/// `[finish_campaign_world]` lines name the phase and the milliseconds.
///
/// DETERMINISM. The sink is the calling thread's (`thread_local`), null except
/// while `finish_campaign_world` runs its settle; `run_economy_step` WRITES
/// steady-clock stamps into it and nothing in `world/*` reads one back, on the
/// BL-754 footing the lap clock already stands on. Unarmed, a phase costs one
/// null check.
inline constexpr int k_economy_step_phase_count = 13;
inline constexpr const char* k_economy_step_phase_names[k_economy_step_phase_count] = {
    "construction", "credits+contracts", "labour", "stacks+solve", "production",
    "growth", "migration", "reflex_agency", "corp_strategic", "battles", "march",
    "unit_upkeep", "building_upkeep" };

struct economy_step_phase_clock
{
    /// stamps[0] at entry, stamps[i+1] after phase i: phase i is
    /// stamps[i+1] - stamps[i].
    std::array<std::chrono::steady_clock::time_point, k_economy_step_phase_count + 1> stamps{};
};

/// The calling thread's sink (defined beside its writer in economy_system.cpp).
/// Armed and disarmed by `finish_campaign_world` around its settle only.
economy_step_phase_clock*& economy_step_phase_clock_sink();

// ---------------------------------------------------------------------------
// BL-617 — the population migration pass
// ---------------------------------------------------------------------------

/// What one run of the migration pass did. Pure observability, the
/// unit_upkeep_tick shape — nothing reads it to make a decision.
struct migration_tick
{
    int   moved           = 0;    ///< Heads (thousands) that changed centre this tick.
    int   flows           = 0;    ///< Donor→receiver pair flows that moved at least one head.
    int   gated_closed    = 0;    ///< Always 0 since BL-1840: no flow crosses a border to gate.
    float qualified_moved = 0.0f; ///< Always 0 since BL-1840: qualification never moves.
};

/// BL-617's migration resolution, run every month (BL-1840; docs/economy/POPULATION.md
/// § Migration). Runs inside run_economy_step after the growth/decline pass;
/// exported so a harness can drive it directly with a hand-built wage map.
///
/// PER (BODY, NATION): migration stays inside the nation (Ben, 2026-12-06). A
/// nation's centres on one body are snapshotted in ascending id, each with an
/// attractiveness `habitability + wage_weight x clearing_wage(nation, province)` (the
/// wage term is the allocation-weighted mean OFFERED wage the BL-614 wage pass
/// granted labour at; 0 where no labour cleared). Every centre below the group's
/// mean attractiveness adds `pop x rate_permille / 1000` heads to its emigrant pool,
/// plus the share of a head it carried from last month (`migration_carry_ppb`);
/// the whole heads leave (capped at pop - 1, so a centre never empties) and the
/// fraction is carried. The heads split across the above-mean centres in proportion
/// to their excess attractiveness by largest remainder, so every head that leaves
/// arrives.
///
/// No flow crosses a nation border, so there is no stance gate and no
/// qualification moves (the qualified pool stays national). A stateless centre (no
/// owner) neither sends nor receives; a razed one is ignored. `gated_closed` and
/// `qualified_moved` therefore stay 0.
///
/// Deterministic: sorted groups, sorted centres, integer head arithmetic, all
/// float accumulation in fixed order, no RNG anywhere.
///
/// @param clearing_wage Per (nation, province) since BL-1745 (labour per province):
///        the allocation-weighted mean paid wage from this tick's wage pass; a
///        centre reads its own province's. run_economy_step computes and
///        passes its own; a harness may hand-build one.
migration_tick run_population_migration(world& w, const recipe_registry& reg,
    const std::map<std::pair<entity_id, entity_id>, float>& clearing_wage);

// ---------------------------------------------------------------------------
// BL-454 — the unit pass
// ---------------------------------------------------------------------------

/// What one run of the unit pass did. Pure observability; nothing reads it to
/// make a decision, so recording it cannot perturb determinism.
struct unit_upkeep_tick
{
    int units        = 0; ///< Units alive after the pass.
    int disbanded    = 0; ///< Orphaned units erased this tick (see run_unit_upkeep).
    int unmet        = 0; ///< Units whose goods draw could not be met from the pool.
    int out_of_reach = 0; ///< Units beyond the reach field (trigger (a)).
    int stock_draws  = 0; ///< BL-1678: units that bid for their carried stocks this tick.
};

/// BL-454's unit pass — the GOODS half of standing-force upkeep, plus the one
/// decay rule, plus orphan cleanup. Runs inside run_economy_step; exported so a
/// harness can drive it directly.
///
/// Per unit, in ASCENDING UNIT ID (the map is unordered, so the id list is
/// sorted first — the pass writes a shared pool and its order is therefore
/// load-bearing):
///
///  1. ORPHAN CLEANUP. `demolish_building` erases the building, the corp asset
///     and the building stockpile but never touches `w.units`, so demolishing a
///     muster base left every unit raised there orphaned — a real defect, and
///     this pass is the only place that can see it. A unit is disbanded when its
///     owning corp is gone, when its tile is gone, or when its recorded
///     `muster_base` is no longer in `w.buildings`. A unit with no recorded
///     muster base (the hard-coded world's stub) is never disbanded.
///
///  2. THE GOODS DRAW. `resolve_unit_upkeep` resolves the cost vector from the
///     roster; each good is drawn from the unit owner's pool ON THE UNIT'S OWN
///     BODY. A pool can be empty, so the draw takes what is there and NEVER goes
///     negative. **BL-654: what the pool cannot cover is then BID onto the
///     unit's local market and paid for** — the same single path
///     `run_building_upkeep` takes, never a second mechanism — unless the good
///     prices above the buyer's reservation ceiling
///     (`price_band_params::reservation_mult`), in which case the unit declines
///     to buy. Only what is short after BOTH marks the unit unmet.
///
///  3. THE DECAY RULE — ONE rule, TWO triggers. (a) the unit is beyond the reach
///     field (BL-325 S3's out-of-supply decay), or (b) the draw in step 2 went
///     unmet. Either fires the SAME subtraction on `supply_factor_permille`;
///     neither firing lets it recover. BL-1172: the subtraction stops at the
///     unit's SUPPLY SHARE — 0 out of reach, the met share of a short draw
///     (mean per-good met per-mille) otherwise — and a unit below its share
///     recovers toward it, so a half-fed army settles at half strength.
///     Deterministic integer arithmetic, no RNG.
///
/// The CREDIT half is deliberately not here — it is a budget flow and lands as
/// its own term in apply_budget's decomposition (budget_system.hpp).
///
/// Inert at the shipped rates: every `unit_upkeep_params` rate defaults to zero,
/// which means no pool is touched (not even created), no draw can go unmet, and
/// the reach field is never built from here.
///
/// @param report BL-654: the shortfall bid lands in `wants` (the price signal),
///               the fill in `purchases` (what the corp is billed for) and a
///               copy of the bid in `upkeep_wants` (attribution only). With
///               `reservation_mult` at its 0 default nothing is ever written.
unit_upkeep_tick run_unit_upkeep(world& w, const recipe_registry& reg, economy_report& report);

/// BL-1449: THE ONE SHELF DRAW (`draw_goods_or_bid`, the path run_unit_upkeep and
/// run_building_upkeep take), for a caller outside this file — a wing's upkeep at its
/// airbase, a bombed building's repair. Draws @p need at @p tile for @p owner, bidding
/// the shortfall onto the tile's market. Returns the share met, per-mille (1000 when
/// nothing was needed or all of it was met).
int draw_goods_at_tile(world& w, const recipe_registry& reg, economy_report& report,
                       entity_id owner, entity_id tile,
                       const std::array<float, resource_count>& need);

/// BL-1868 (MARKETS.md § The one held stock): the same draw for a MILITARY need - a wing's
/// upkeep at its airbase, a ship's at its port and its refit - each military good off the
/// owner's SHQs nearest the tile (same body), every other good off the shelf as above.
int draw_military_at_tile(world& w, const recipe_registry& reg, economy_report& report,
                          entity_id owner, entity_id tile,
                          const std::array<float, resource_count>& need);

/// BL-1449: a unit's supply step toward its target (run_unit_upkeep's own rule),
/// exported so a wing's supply moves by the very same step.
int step_unit_supply_toward(int factor, int target_permille, const unit_upkeep_params& up);

/// THE ONE DISBAND PATH (BL-467's aftermath ruling; MILITARY.md § Upkeep, "Orphan
/// cleanup"): erase every unit ground to zero men, or whose owning nation, tile or
/// recorded muster base is gone, in ascending unit id, and strip their ids from every
/// live battle's unit lists. Returns how many were erased. `run_unit_upkeep` runs it
/// at the quarter, and the daily military pass after each day's battles (BL-1445), so
/// a unit a battle kills is removed that same day. There is no second disband site.
int disband_orphaned_units(world& w);

// ---------------------------------------------------------------------------
// BL-641 — the building pass
// ---------------------------------------------------------------------------

/// What one run of the building-upkeep pass did. Pure observability, the
/// `unit_upkeep_tick` shape — nothing reads it to make a decision, so recording
/// it cannot perturb determinism.
struct building_upkeep_tick
{
    int buildings = 0; ///< Completed, non-decommissioned buildings the pass drew for.
    int drawing   = 0; ///< Of those, the ones whose type/band authored a non-zero basket.
    int unmet     = 0; ///< Buildings whose goods draw could not be met from the pool.
    int weakened  = 0; ///< Buildings whose supply factor fell this tick.
    int recovered = 0; ///< Buildings whose supply factor rose this tick.
};

/// BL-641's building pass — the GOODS half of a building's upkeep, and the same
/// decay rule the unit pass applies to the other kind of asset. Runs inside
/// run_economy_step beside `run_unit_upkeep`; exported so a harness can drive it
/// directly. Design: FINANCE.md § Upkeep is credits AND goods — for buildings
/// too; the demand channel it fills is MARKETS.md § Demand channels (Industry).
///
/// A unit pays credits AND a goods vector; a building paid credits only. That
/// asymmetry was an omission, and it is the largest single reason the goods
/// roster has more producers than consumers — nothing consumed on a scale that
/// GROWS with the world. This makes every firm a consumer, so the sink scales
/// with how much industry exists rather than with an authored weight.
///
/// Per building, in ASCENDING BUILDING ID:
///
///  1. WHO DRAWS. A building draws only once it is COMPLETE
///     (`ticks_remaining == 0`) and not decommissioned. Under construction it is
///     already drawing materials through the construction channel, and charging
///     it operating goods too would double-count the same building; torn down it
///     is not operating at all. Its owner is the corp whose `assets` name it.
///
///  2. THE GOODS DRAW. `building_upkeep_goods` resolves the per-type basket for
///     the registry's CAMPAIGN BAND — an ancient workshop runs on tools and
///     planks, an industrial one on machinery and computers — and each good is
///     drawn from the owner's pool ON THE BUILDING'S OWN BODY. The pool can be
///     empty, so the draw takes what is there and NEVER goes negative; a short
///     draw marks the building unmet.
///
///     THE ORDER IS LOAD-BEARING, exactly as it is for units: two buildings of
///     one corp on one body draw the same stock, so the visit order decides
///     which one goes short. `w.buildings` is unordered, so ids are sorted.
///
///  3. THE SHORTFALL RULE IS THE SAME RULE. An unmet draw subtracts
///     `supply_decay_permille` from the building's `supply_factor_permille`; a
///     met draw adds `supply_recovery_permille` back, ceilinged at 1000. It
///     NEVER destroys, idles or decommissions the building — a factory short of
///     its tools runs badly, it does not vanish. What "runs badly" means is
///     `building_supply_scalar` folded into nominal output (components.hpp).
///     Deterministic scalar arithmetic, no RNG.
///
/// The CREDIT half is deliberately not here — it stays in `maintenance` and
/// `wages`, which is where the money loop already carries it (budget_system).
///
/// Inert at the shipped-zero rates: every `building_upkeep_params` rate defaults
/// to zero, which means no basket resolves non-zero, no pool is touched (not
/// even created), no draw can go unmet, and no supply factor ever moves.
///
/// BL-654: what the pool cannot cover is BID onto the building's local market
/// and paid for — the same single path `run_unit_upkeep` takes — unless the good
/// prices above the buyer's reservation ceiling, in which case the building goes
/// without and step 3's shortfall rule applies unchanged. This is what makes the
/// Industry channel a PRICE SIGNAL rather than a silent sink: the draw's want
/// reaches `market_component::demand`, so a rival scoring the building that
/// supplies it finally has a reason to (MARKETS.md § Demand channels).
///
/// @param report Same three registers `run_unit_upkeep` writes.
building_upkeep_tick run_building_upkeep(world& w, const recipe_registry& reg,
                                         economy_report& report);

// ---------------------------------------------------------------------------
// BL-470 — the unit march pass
// ---------------------------------------------------------------------------

/// What one run of the march pass did. Pure observability, same shape/intent
/// as unit_upkeep_tick — nothing reads it to make a decision.
struct unit_march_tick
{
    int marching  = 0; ///< Units that held a live order when the pass started.
    int arrived   = 0; ///< Orders that reached their destination this tick.
    int recomputed = 0; ///< Paths recomputed after a blocked step this tick.

    /// One nation per tile (Ben, 2026-10-27; MILITARY.md § Marching): steps
    /// refused because another nation's units held the next tile.
    int attacks        = 0; ///< ...toward a nation the marcher is hostile to: the march stopped and attacked.
    int blocked        = 0; ///< ...toward any other nation: the march re-pathed or cleared.
    int battles_opened = 0; ///< Battles the registered attacks opened (open_tile_battles).
};

/// NR-344's mobilisation test — see run_unit_march's doc comment. Exposed
/// for the harness (tools/verify/unit_march_harness.cpp).
bool corp_is_mobilised(const world& w, entity_id corp);

/// BL-1445 (move by days; MILITARY.md § Marching): the DAYS a unit of roster row
/// @p type takes to cross one plains tile (traversal cost 1.0). A row that declares a
/// land class (every modern row) reads `march_days_per_land_class` by it; a pre-modern
/// row reads `march_days_per_cls` by its `cls`. An unknown row reads as Era -1
/// infantry (the "an unknown index is a data problem" tolerance resolve_unit_upkeep
/// applies). <= 0 means the row cannot march on this land table.
float march_days_per_tile(const military_capability_params& mil, uint16_t type);

/// THE ONE PRICE of a march hop from @p from onto @p to (ids and components of adjacent
/// tiles), for a unit of @p u's class and owner, in units of traversal cost: the network's
/// hop price (`edge_traversal_cost`), the class's MOVE row on the destination, and the air
/// superiority slow. `run_unit_march` spends it and the canvas's glide reads it, so what is
/// drawn cannot drift from what the march banks. Pure read.
float march_hop_cost(const world& w, const recipe_registry& reg, const unit_component& u,
                     const tile_component& to, entity_id to_id, const tile_component& from);
/// The same price from the military parameters, for a unit of roster row @p type owned by
/// @p owner stepping @p from_id -> @p to_id. The march's ROUTE is solved with it (Ben,
/// 2026-11-10), so the path a march takes is the one its own days make fastest.
float march_hop_cost(const world& w, const military_capability_params& mil, uint16_t type,
                     entity_id owner, entity_id from_id, const tile_component& from,
                     entity_id to_id, const tile_component& to);

/// How far along its next hop @p u's march stands, in [0, 1]: the bank, plus @p day_fraction
/// of today's movement, over the hop's price (MILITARY.md § Land — on the canvas: drawn at
/// the pace the march is actually banking). -1 when it has no next hop on known ground, or
/// its class cannot march. Presentation only: it reads and writes nothing else.
float march_hop_fraction(const world& w, const recipe_registry& reg, const unit_component& u,
                         float day_fraction);

/// Where along its PATH @p u's march stands, for the canvas's glide: the bank plus
/// @p day_fraction of today's movement, walked hop by hop at each hop's own price, so a
/// unit that covers several tiles in a day is drawn travelling them rather than jumping
/// them at the tick (Ben, 2026-11-10). Writes the hop it is on (@p from -> @p to) and the
/// fraction @p t of it. False when it has no next hop on known ground, or its class cannot
/// march. Presentation only: it reads and writes nothing else.
bool march_glide_point(const world& w, const recipe_registry& reg, const unit_component& u,
                       float day_fraction, entity_id& from, entity_id& to, float& t);

/// ONE DAY of movement (BL-1445, move by days; MILITARY.md § Marching, "Units march by
/// the day, at their class's speed"). Each marching unit gains 1 / its class's days per
/// plains tile (`march_days_per_tile`) of movement, banked in `order.progress` in units
/// of traversal cost, and steps whenever the bank covers the next hop's cost - the one
/// hop price `edge_traversal_cost`, so terrain multiplies the days and a road divides
/// them by the road ladder's own discount. Never a second cost model.
///
/// VISIT ORDER (NR-344, "war flips the queue"): a nation party to ANY declared
/// hostility (either direction) has its units visited FIRST; every other nation's
/// follow, ascending unit id within each group (`march_visit_order`).
///
/// MOVEMENT TAKES NO LOGISTIC POINTS (Ben, 2026-10-28; MILITARY.md § Marching): a march
/// is paid in days, never in points or a per-hop price, so an order given mid-quarter
/// moves at once. What a unit costs the network is its supply, drawn once a quarter at
/// the nearest road of its network within 6 tiles (`bill_unit_supplies`; LOGISTICS.md § A unit pays its haul
/// off the road).
///
/// A march that reaches a tile a hostile nation's units hold registers an ATTACK on
/// the day it gets there, and the battles open over the defenders' tiles once every
/// unit has moved (`open_tile_battles`), stamped @p day_tick.
///
/// @param day_tick the day the battles this pass opens are stamped with (their stream
///        seed folds it); < 0 reads `w.current_day_tick`.
unit_march_tick run_unit_march(world& w, const recipe_registry& reg, int day_tick = -1,
                               const std::vector<entity_id>* hold_today = nullptr);

/// BL-1445 (Ben, 2026-10-28; MILITARY.md § Upkeep, "Supply is drawn where the unit
/// stands"): the QUANTITY of a unit's supplies this quarter - its upkeep goods draw
/// (food rations + ordnance per head, `resolve_unit_upkeep`) plus the equipment and
/// manpower its HP refill draws while wounded - the refill's recruits are added by
/// `collect_supply_claims` from the quarter's plan (BL-1463, recruits.hpp), not here.
/// 0 for a unit with no men. What its Logistic Point request asks.
float unit_supply_need(const unit_component& u, const unit_upkeep_params& up);

/// BL-1843: the HAUL WEIGHT of a unit's supplies - `unit_supply_need`'s goods, each at
/// its `lp_haul_weight` (lp_bill.hpp). The bill's base, recruits aside.
float unit_supply_weight(const unit_component& u, const unit_upkeep_params& up);

/// BL-1868 (MARKETS.md § The one held stock; LOGISTICS.md § A unit pays its haul from the
/// nearest road): THE HAUL BILL of a unit's supplies @p goods to @p tile. Each good's quantity
/// x its haul weight x the haul from where it comes: a military good from the nearest of
/// @p nation's SHQs holding it (`shq_sources` on @p routes; none holding it and reaching the
/// unit: nothing comes, nothing is billed), any other good at @p base_per_weight (the unit
/// quote's own market). Resource order: a fixed sum.
float unit_supplies_haul_bill(world& w, lp_route_cache& routes, entity_id nation, entity_id tile,
                              const std::array<float, resource_count>& goods, float base_per_weight);

/// BL-1868: a unit's supply goods (`unit_supply_need`'s, per good); all zero with no men.
std::array<float, resource_count> unit_supply_goods(const unit_component& u, const unit_upkeep_params& up);

/// BL-1445 / BL-1843: every unit's supplies this tick, in ASCENDING UNIT ID - the quantity
/// (`unit_supply_need`) and its haul weight (`unit_supply_weight`), from the tile it stands
/// on, for its own nation's treasury to pay (`bill_unit_supplies`).
///
/// BL-1463 (MILITARY.md § Recruits): a unit refilling this tick adds its planned recruits,
/// each with his kit, to the quantity and the weight - billed on the same haul, at the same
/// share. The form without @p plan computes the plan itself (`plan_recruit_refills`), so
/// every caller sees the claims the step makes.
std::vector<lp_supply_claim> collect_supply_claims(world& w, const recipe_registry& reg); // plans on a route cache
std::vector<lp_supply_claim> collect_supply_claims(const world& w, const recipe_registry& reg,
                                                   const std::vector<recruit_refill>& plan,
                                                   const std::vector<wing_refill>& wing_plan = {});

struct lp_route_cache;

/// BL-1843 (LP cost model; LOGISTICS.md § A unit pays its haul from the nearest road, Ben
/// 2026-12-06): THE SUPPLY BILL, replacing the pool's supply share (`resolve_logistic_points`'
/// step 1b and `charge_supply_draws`, both retired). Each claim, ascending, is quoted by
/// `lp_quote_unit` (lp_bill.hpp: its market centre by road to the nearest road of its
/// nation's network within 6 tiles, then off-road to the unit) and billed weight x
/// per_weight credits, paid by its nation's purse up to its uncommitted room. Fills
/// @p out's `supplies` (need = the bill, granted = paid, cover 1 with a route, the road
/// tile and its steps), `supply_share` (paid / billed per-mille: an unpaid bill is a
/// shortage; 0 past its roads) and each nation row's `supply_claim` / `supply_granted`
/// (credits). @p charge false reads the purse without moving it (a preview). Deterministic.
void bill_unit_supplies(world& w, const recipe_registry& reg, const std::vector<lp_supply_claim>& claims,
                        lp_route_cache& routes, lp_tick& out, bool charge);

/// The one-call form for a reader with no tick in hand (the handoff, a harness):
/// `resolve_logistic_points` then `bill_unit_supplies` on a fresh cache.
lp_tick preview_supply_bills(world& w, const recipe_registry& reg, const std::vector<lp_supply_claim>& claims,
                             bool charge = false);

/// What one day of the military pass did.
struct military_day_result
{
    battle_tick     battles;       ///< The battle step (rounds, losses, dispatches).
    carried_supplies_day supplies; ///< BL-1452: the day's drain, resupply and starvation.
    int             disbanded = 0; ///< Units removed after the battles and starvation (`disband_orphaned_units`).
    unit_march_tick march;         ///< The march, including the attacks it opened.
    sea_day_tick    sea;           ///< BL-1430: the ships' day.
    artillery_day_tick artillery;  ///< BL-1643: the day's bombardment.
};

/// THE DAILY MILITARY PASS (BL-1445, move by days; MILITARY.md § Marching and
/// § Battles ruling 3). One day, in this order: the FRONTS issue their orders
/// (`advance_fronts` - a daily call, 0.01 ms on a generated world, so a front can send
/// a unit on the day its last march completes); the live BATTLES fight `rounds_per_day`
/// rounds, retreats and advances included (`run_battles`), so a unit in contact fights
/// before it can march out; a unit a battle killed is REMOVED (`disband_orphaned_units`,
/// the one disband path); then the MARCH (`run_unit_march`), whose contacts open
/// today's battles; then OUT-OF-CONTACT RECOVERY (`recover_out_of_contact`). Ben,
/// 2026-10-28. Deterministic: every stage walks a sorted set.
///
/// What stays QUARTERLY in `run_economy_step`, because it is economic: upkeep (and
/// the same orphan cleanup), musters, refits, the units' supply requests on the
/// Logistic Point resolve, and the end-of-tick front re-anchor.
military_day_result run_military_day(world& w, const recipe_registry& reg, int day_tick);

/// THE ONE DAY-STAMP BASE (BL-1445). The days of a quarter are stamped (and a battle
/// opened on day d seeds its stream off) `military_quarter_day_base(T) + d`, where T is
/// the econ-tick counter of the economy step that CLOSES that quarter - the
/// `w.current_econ_tick` that step runs under (the settle's 0..11, then 12, 13, ... in
/// live play; `econ_tick_after_live_steps`). Both paths read it: the economy step's
/// catch-up (`close_construction_quarter`, with `w.current_econ_tick`) and the app's day
/// loop (with the counter its next step will run under), so the same contact on the
/// same day seeds the same battle whichever path walked the day, and live stamps never
/// reuse the settle's range.
inline int military_quarter_day_base(int closing_econ_tick)
{
    return closing_econ_tick * k_construction_quarter_days;
}

/// THE QUARTER'S DAYS (BL-1445; PRODUCTION.md § Construction is measured in days):
/// advance the world from its one day cursor (`world::construction_quarter_day`) to
/// day @p day_in_quarter (clamped to [0, 90]), ONE DAY AT A TIME, each day running
/// construction's day (`advance_construction_to`) and then the military's
/// (`run_military_day`), the battles of day d stamped @p quarter_first_day_tick
/// + d. The app calls this from its day loop; `run_economy_step` catches the rest of
/// the quarter up through it, so a world stepped by quarters walks the identical day
/// sequence. A world with no order, front, battle, dead unit or recovering unit skips
/// the military half, which is then a no-op. Battle dispatches the days produce are appended to @p dispatches when
/// given. Returns the days advanced.
int advance_quarter_to(world& w, const recipe_registry& reg, int day_in_quarter,
                       int quarter_first_day_tick,
                       std::vector<battle_dispatch>* dispatches = nullptr,
                       std::vector<rocket_loss>* rocket_losses = nullptr); ///< BL-1925: appended to, as dispatches are.

/// BL-1352: the march's visit order — ascending unit id, then NR-344's mobilised-first
/// partition. Exposed for the harnesses that assert the order.
std::vector<entity_id> march_visit_order(const world& w);

/// BL-430: outcome of a PLAYER-grade recipe-switch attempt (try_switch_recipe).
enum class recipe_switch_result : uint8_t
{
    applied,              ///< b.recipe changed; cost debited, cooldown started.
    invalid,              ///< Unknown recipe id, or already the active recipe.
    on_cooldown,          ///< b.recipe_switch_cooldown has not reached 0 yet.
    insufficient_funds,   ///< The owner cannot cover the step's price and the rise in its month's bill.
    cross_group,          ///< BL-434 retraction: new recipe is a DIFFERENT `group` — refused
                          ///< outright, not priced. See try_switch_recipe's comment.
    // BL-692 removed `depth_locked` (BL-428): chain depth no longer gates a
    // retool, so the value became unreachable.
    tech_locked,          ///< BL-588: the corp has not earned the tech that unlocks the new recipe.
                          ///< The only method lock left at this door — see try_switch_recipe.
    wrong_air,            ///< The new recipe cannot run on this building's body's air
                          ///< (`recipe_runs_at_tile`; propellant routes, Ben 2026-10-09).
    one_way,              ///< Same building, but not a legal step: the way back down from
                          ///< an upgrade, or an upgrade of some other method (Ben, 2026-11-11).
};

/// Attempt a PLAYER-grade recipe switch on `b`, gated by `economy.recipe_switch`
/// (recipe_registry::recipe_switch()) — a one-off credit cost debited from `corp`
/// and a cooldown before the SAME building may switch again through this seam.
/// The single implementation shared by corp_command's set_recipe verb (which the
/// AI's dial_recipe margin-chase also goes through — same seam, same cost) and the
/// construction_panel management UI's method dropdown.
///
/// Deliberately NOT called by the BL-079 reflex switch (economy_system.cpp's
/// floored-recipe auto-agency): that is sanctioned auto-agency reacting to a
/// sustained loss, not a commitment, and stays free/instant. See
/// recipe_switch_params for the full reasoning.
///
/// A rejection mutates nothing.
///
/// ONE BUILDING PER PRODUCT (Ben, 2026-11-11; PRODUCTION.md § One building per
/// product): the switch applies to the WHOLE product stack on `b`'s tile, priced per
/// building — `switch_cost` for a variant, `upgrade_cost` for the upgrade of the
/// running method — and refused as `one_way` for the step back down an upgrade.
///
/// AN EXTRACTION SITE'S METHOD IS FREE AND GOES BOTH WAYS (Ben, 2026-12-16; PRODUCTION.md
/// § Extraction methods): no cost and no cooldown, the technology still asked. A step back to
/// the hand method stores `no_recipe`, as a site that never left it does.
///
/// BL-434 retraction (2026-08-16, same session BL-434 landed): a switch to a
/// recipe in a DIFFERENT `group` than `b`'s current recipe is REFUSED outright
/// (recipe_switch_result::cross_group), never priced. Ben's call: switching
/// methods can mean changing to a different building type in effect, and the
/// only sanctioned way to change building type is dismantle + rebuild via the
/// tile selector. The cross-group cost tier this superseded (a steep
/// switch_cost multiplier) lived here for a matter of minutes in the same
/// session — see the removed `cross_group_multiplier` field's former doc
/// comment in recipe_registry.hpp if the history matters.
///
/// @param w             World; `corp`'s balance is debited on success.
/// @param reg           Loaded recipe/economy registry (recipe_switch() reads the gate).
/// @param corp          The owning corporation, debited on success.
/// @param b             The building whose recipe changes.
/// @param new_recipe_id The candidate recipe's absolute id (recipe_registry storage id).
recipe_switch_result try_switch_recipe(world& w, const recipe_registry& reg,
                                       entity_id corp, building_component& b,
                                       uint16_t new_recipe_id);

/// The rate one extraction site would yield at full reserve, BEFORE its stack
/// decay: base_rate × richness × effective workforce × workforce target ×
/// (1 − hazard). The single definition of "one site's nominal draw" — the stack
/// pre-pass sizes the shared taper against a sum of these, `run_extraction` draws
/// one of them, and `estimate_prospective_profit` prices one of them (BL-346), so
/// the figure the taper is sized against is always the figure actually drawn.
///
/// Exported for the estimator; the taper and the stack share are NOT in it.
///
/// BL-479: the owning corp's earned `extraction_rate` modifiers are folded in
/// HERE (`nation_scalar` on the corp's home nation's held nodes, BL-1273 and
/// BL-1274), inside the single definition, so the taper sizing and the draw
/// cannot disagree about a modified corp's rate. `corp` is defaulted to
/// `null_entity` = "apply no corp's modifiers" — the unmodified figure, byte
/// for byte — which is what the estimator call sites (the Build door's
/// stack-member pricing, generation's body-production census) still pass:
/// pricing a PROSPECT under another owner's buff would be wrong. The two live tick sites
/// (run_extraction, the stack taper pre-pass) pass the real owner.
///
/// @param w          Read-only world state.
/// @param reg        Loaded recipe/economy registry.
/// @param b          The extraction site (its tile supplies richness and hazard).
/// @param contention The (corp, body) labour-contention scalar to apply.
/// @param corp       Owning corp, for its earned extraction_rate modifiers;
///                   `null_entity` applies none (every estimator's default).
/// @return           Units per tick, before the stack share and before depletion taper.
float extraction_nominal(const world& w, const recipe_registry& reg,
                         const building_component& b, float contention,
                         entity_id corp = null_entity);

/// PRODUCTION.md § Extraction methods (BL-1867; Ben, 2026-12-11): what a site's method
/// wants of good @p r to run in full, for a site whose HAND rate this tick is
/// @p root_units (`extraction_nominal` x stack share x taper x power run). The inputs are
/// per unit of OUTPUT, so the method's own yield multiplies them.
inline float extraction_method_need(const recipe& m, std::size_t r, float root_units)
{
    return m.inputs[r] > 0.0f ? m.inputs[r] * m.output_multiplier * root_units : 0.0f;
}

/// The share of @p m's inputs a site on market @p mkt would draw this month off the shelf as
/// it stands, for a hand rate of @p root_units: the scarcest input, each counted only where
/// the fair-price ceiling admits it, and in full where an empty shelf imports it (MARKETS.md
/// § An empty shelf imports). The forecasts' reading; the tick shares a short shelf (Pass 4d).
float extraction_method_shelf_fill(const world& w, const recipe_registry& reg, const market_component& mkt,
                                   const recipe& m, float root_units);

/// The method the stack working @p target on @p tile digs by, which a site joining it takes;
/// `no_recipe` for a hand-dug stack or bare ground.
std::uint16_t extraction_stack_method(const world& w, const recipe_registry& reg, entity_id tile,
                                      resource_type target);
/// The same over @p members the caller already holds: finding them scans every building.
std::uint16_t extraction_stack_method(const world& w, const recipe_registry& reg,
                                      const std::vector<entity_id>& members);

/// The hand rate of that stack's working sites at full labour, @p except left out: what else
/// draws the method's inputs beside it. A forecast sizes the shelf against the whole stack.
float extraction_stack_root(const world& w, const recipe_registry& reg, entity_id tile,
                            resource_type target, const building_component* except = nullptr);

/// What site @p b makes a month with its method fully supplied, for a hand rate of
/// @p root_units: the hand rate itself on a site with no method.
float extraction_full_units(const recipe_registry& reg, const building_component& b, float root_units);

/// What a unit of input good @p r costs on @p mkt as the tick bills it: the posted price, or
/// an import's where the shelf holds none (its price times the 1.5x an import draws).
float method_input_unit_cost(const world& w, const recipe_registry& reg, const market_component& mkt, std::size_t r);

/// What a fill of @p fill costs on @p mkt, each input at `method_input_unit_cost`.
float extraction_method_input_cost(const world& w, const recipe_registry& reg, const market_component& mkt,
                                   const recipe& m, float root_units, float fill);

/// PRODUCTION.md § Power is an input (Ben, 2026-12-11): the power building @p b
/// wants over a full run this tick. Its type's authored monthly power (the band's
/// `building_upkeep.goods` row) is the draw at the default staffing (0.5); it
/// scales with staffing x @p contention x workforce target and the share of the
/// month built. Zero for a type that draws none, outside a band that has power,
/// for a processor whose recipe makes power, and where power is not a grid good.
float building_power_need(const recipe_registry& reg, const building_component& b,
                          float contention);

/// BL-1322 (PRODUCTION.md § Workforce target and the auto-solver, Ben 2026-10-13,
/// revised the same day: 100 % is the LABEL for full employment, not a cap):
/// internally every workforce target is 0–200 and is SHOWN as target/2 %. The
/// player's target moves one 50-internal step (25 % shown) a quarter toward the
/// solver's best on the grid 0/50/100/150/200. The rival dial keeps its own
/// 0..200 step-10 grid (`workforce_dial_grid`), so rivals are unmoved.
inline constexpr int workforce_target_max = 200;
inline constexpr int workforce_step       = 50;
inline constexpr int workforce_dial_grid  = 10;

/// The player's target one quarter on: ONE `workforce_step` from @p current
/// toward @p best, never past it; unchanged when they are equal. @p current is
/// clamped into 0–200 first — the range is a ceiling, not a step — so an
/// out-of-range value from an older save lands in range on its next quarter.
inline int step_workforce_target(int current, int best)
{
    const int cur = current < 0 ? 0 : (current > workforce_target_max ? workforce_target_max : current);
    if (best > cur) return (best - cur > workforce_step) ? cur + workforce_step : best;
    if (best < cur) return (cur - best > workforce_step) ? cur - workforce_step : best;
    return cur;
}

/// Land one processing run's outputs (`batches` x each output) on @p market
/// for @p corp (BL-1265: `world::land_goods`) under the BL-708 store ceiling,
/// each output scaled by @p corp's home nation's held processing_yield
/// modifiers (BL-1274). Returns the units landed. The one place a processor's
/// output accrues; exported so a harness can measure a yield node there.
/// @p ground_tile (BL-1335): the building's tile — its nation's Discontent cuts
/// every output (`discontent_output_scalar`); `null_entity` applies none.
float credit_processing_outputs(world& w, const recipe_registry& reg, entity_id corp,
                                entity_id market, const recipe& rcp, float batches,
                                entity_id ground_tile = null_entity);

/// What @p outq units of good @p r, as recipe @p rcp states them, come to for owner @p corp on
/// @p tile: its nation's processing_yield modifiers and the ground's Discontent, the scaling
/// `credit_processing_outputs` lands. A pure read, for a surface that says what a works makes.
float processing_output_at(const world& w, const recipe_registry& reg, entity_id corp,
                           const recipe& rcp, std::size_t r, float outq, entity_id tile);

/// The BL-181 per-building workforce-dial solver: the workforce target (0–200,
/// step 25) that maximises this building's estimated net this tick against the
/// local market's price response. Exported (BL-202) so the strategic scorer can
/// reuse it as the AI's `set_workforce` estimator — one solver, no drift.
/// Deterministic; reads last tick's market state only.
///
/// @param stack_rank This site's 1-based rank in its tile's stack (BL-193). The
///                   solver's revenue model scales by `stack_output_scalar(rank)`
///                   exactly as `run_extraction` does (BL-346) — 1 at every rank
///                   since the per-site decay was retired (Ben, 2026-10-26).
/// @param out_gain Optional. Receives the solver's OWN modelled net at the
///                 returned target minus its modelled net at `b.workforce_target`
///                 — i.e. what moving the dial is actually worth, in the same
///                 units and from the same model that chose the target.
///
///                 Reported as >= 0, but NOT >= 0 by construction: the search
///                 walks a step-25 grid while `b.workforce_target` may sit off
///                 it (a rival's `set_workforce` accepts any 0–200), so
///                 an off-grid incumbent can genuinely out-score every grid
///                 point. That case is a real "the solver's own answer is worse
///                 than where you already are", and it is floored at 0 rather
///                 than reported, because the caller's only use is a gain to
///                 compare against a hysteresis margin and a negative one means
///                 the same thing as zero there: do not move.
///
///                 It exists because the caller cannot reconstruct this. BL-202's
///                 scorer approximated it as `variable * (proposed − target)/target`
///                 with `variable = revenue − inputs − wages`, which takes its SIGN
///                 from `variable` rather than from the model: a profitable building
///                 could then only ever be scored for raising its target and a
///                 loss-maker only for cutting, so every dial the solver found in
///                 the other direction — the interior optimum it exists to find —
///                 scored negative and was silently discarded.
/// @param bid_hold_ticks BL-1217 (AI_OPPONENT.md § 11, "the dial reads
///                 stock-fed consumers", Ben 2026-10-09). -1 (the default; the
///                 player's auto-solver) reads the plant's market's posted
///                 demand alone. >= 0 (the background scorer passes its
///                 cadence) reads posted demand plus the running processors'
///                 not-posted pool draws held for that many ticks (`dial_bid`)
///                 — never the build veto's composite bid — and forecasts an
///                 output at its base price only on a market that lists none,
///                 bids none and has never cleared ("The dial forecasts at base
///                 where no fact exists yet"; `dial_forecasts_at_base`).
int solve_workforce_target(world& w, const recipe_registry& reg,
                           const building_component& b, float contention,
                           int stack_rank = 1, float* out_gain = nullptr,
                           int bid_hold_ticks = -1, int grid_step = workforce_dial_grid);

/// BL-1235 (dial hold outlasts reflex; AI_OPPONENT.md, "A plant the dial idled
/// is not losing"): a background plant the workforce dial has set to zero. The
/// dial is the only writer of a non-player building's `workforce_target`
/// (set_workforce clears `workforce_auto`; the auto-solver runs on the player's
/// corp only), so the stored pair is the whole record: no saved flag is needed.
/// Its idle maintenance is the cost the dial chose to carry, so the loss reflex
/// counts no streak against it; and the scorer's hold on it ends the moment its
/// own forecast (`solve_workforce_target`) picks a target above zero again.
inline bool dial_idled(const building_component& b)
{
    return !b.workforce_auto && b.workforce_target == 0 && !b.decommissioned
        && b.ticks_remaining == 0
        && (b.type == building_type::extraction_site
            || b.type == building_type::processing_facility);
}

/// POPULATION_GROWTH_RATE (Ben, 2026-11-10; POPULATION.md § Growth, decline and
/// razing, "Growth is a rate, anchored on Earth's history"). One centre's growth
/// reading: the two floors, the two parts of the rate and the signed annual
/// rate the growth pass applies a quarter of. The growth pass and the centre's
/// card read the SAME function, so what the card shows is what the pass does.
struct centre_growth_reading
{
    bool  recorded      = true;  ///< false: the market has not cleared since it was made; the pass carries the streak.
    bool  staples_ok    = true;  ///< staples fill >= the floor (growth_met_threshold).
    bool  hab_ok        = true;  ///< body habitability >= 0.5.
    float staples_fill  = 1.0f;
    float upper_fill    = 0.0f;
    float habitability  = 1.0f;
    float qualification = 0.0f;  ///< the owning nation's; 0 for a stateless centre.
    float base_rate     = 0.0f;  ///< annual, from qualification.
    float bonus_rate    = 0.0f;  ///< annual, base x consumer_bonus x upper fill.
    float annual_rate   = 0.0f;  ///< signed: base + bonus when both floors hold, -decline_rate otherwise.
    bool  grows() const { return staples_ok && hab_ok; }
};

/// One market's household fill split for growth (`population_basket_fill`,
/// market_clearing.hpp, documents each field).
struct population_fill
{
    float staples  = 1.0f;
    float upper    = 0.0f;
    bool  recorded = true;
};

/// The pure rule over its inputs (no world read).
centre_growth_reading centre_growth_from(float staples_fill, float upper_fill, bool recorded,
                                         float habitability, float qualification,
                                         const growth_params& gp);

/// The body habitability the growth pass gates a centre on: @p report's
/// `body_habitability` for @p body when it holds one, otherwise the same
/// figure computed the same way (the scale-weighted mean over the body's
/// non-razed centres, ascending id, 1.0 for a body with none) — so a card
/// read before any report exists shows what the next pass will use.
float growth_body_habitability(const world& w, const economy_report* report, entity_id body);

/// THE one input gatherer for centre @p cid, read by the growth pass and the
/// centre's card alike: its catchment market's household fill
/// (`population_basket_fill`), its owning nation's qualification, and its
/// body's habitability (`growth_body_habitability`). A centre whose body has no
/// market reads its staples met and no bonus. @p fill_memo (optional) caches
/// each market's fill for a caller reading many centres in one pass.
centre_growth_reading read_centre_growth(const world& w, const recipe_registry& reg, entity_id cid,
                                         const economy_report* report,
                                         std::map<entity_id, population_fill>* fill_memo = nullptr);
