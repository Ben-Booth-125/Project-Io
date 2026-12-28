#pragma once
#include "components.hpp" // market_want (BL-1227)
#include "entity.hpp"
#include "nation_ai.hpp"

#include <vector>

struct world;
struct economy_report;
struct lp_tick; // logistic_points.hpp: the quarter's resolve (BL-1445 supply share)
class recipe_registry;

// ---------------------------------------------------------------------------
// The nation step (Sprint N3, 2026-08-23) — where a nation ACTS each tick
// ---------------------------------------------------------------------------
// Sprint N1 landed the national budget (BL-537) and Sprint N2 the nation scorer
// (BL-542), and nothing in the tick called either: a nation authored no weights
// and spent nothing, which is the `military_points` defect with a new name. This
// is the caller. It runs AFTER `apply_budget` — the treasury holds this tick's
// levy (BL-480) and tariff (D4) only then; running it inside `run_economy_step`
// would spend last quarter's revenue. (It used to run BEFORE `advance_tech_gates`, whose
// `surplus` gate read the corp balance the subsidy had just moved; those
// per-corp gates retired with BL-1273, and research now runs as this step's
// last move — see `advance_research`, nation_tech.hpp.)
//
// FOUR MOVES, IN ORDER, AND EACH IS SOMEBODY ELSE'S MACHINERY:
//
//  1. SCORE. `score_national_budgets` returns the weight vector for exactly the
//     nations DUE on `econ_tick` under the staggered cadence (index over the
//     SORTED nation set — a nation admitted with the highest id shifts nobody's
//     slot). Each returned slot OVERWRITES one entry of `w.nation_budgets`; the
//     rest keep last quarter's weights. The map's emptiness is the inertness
//     proof: no nation scored, nothing spent.
//  2. GATHER. This tick's claims come off `economy_report::budget_claims`,
//     emitted earlier in the same tick (corp_ai's cash-gated survey claim
//     retired with the survey probe, BL-1639 (retire survey probe)) — PLUS the
//     state's own purchase claims: `derive_space_programme_claims`
//     (BL-644, space_programme.hpp) appends one earmarked claim per launch
//     lot a nation's share can buy, payee = the supplier whose pool holds it.
//  3. SPEND. `run_national_budget` — the pure pass over (weights, claims). Every
//     credit out is a direct transfer to a named corporation; the treasury is
//     never overdrawn; an earmarked claim is paid whole or not at all.
//  4. DISPATCH THE EARMARK (Ben, 2026-08-23, NR-568). A paid `public_exploration`
//     transfer names a body. The probe that spent it is retired (BL-1639), so
//     every such earmark is now clawed back as below. Before: the corp was
//     credited exactly the survey's cost and the dispatch debited exactly that,
//     the same tick — so the credit
//     never sits on the balance for the corp's next evaluation to spend on a
//     build. Conservation holds by construction: credit in == cost out. The
//     dispatch is attempted in transfer order (sorted corp, nation, line), and a
//     dispatch that cannot proceed (the body was surveyed by someone else this
//     very tick, say) is RECORDED on the report as a failed earmark and its
//     credit CLAWED BACK to the treasury — a nation does not pay for a survey
//     that did not start. The space programme settles the same way one move
//     later (`settle_space_purchases`): each paid claim's lump leaves the
//     supplier's pool and ceases to exist, the credit STAYS (it is a sale,
//     folded onto `subsidies`), and a lump the pool cannot cover is clawed
//     back on the survey precedent.
//
// An UNEARMARKED transfer (none exists yet; BL-538's other lines will make
// them) is folded onto `report.budgets[corp].subsidies` so the corp's `net()`
// explains the credit. An earmark is NOT: it leaves the balance where it found
// it, so it lives on `report.earmarks` instead — the line BL-555 ("who is
// paying me, on what") renders.
//
// CADENCE KEY. `econ_tick` is `world::current_econ_tick` — the quarter counter,
// never the day tick (BL-568: the day tick is 90n in the app and only ever
// rotates half the slots).
//
// NO HUMAN SUBJECT. This pass runs regardless of `corp_ai_params::spectating`.
// A subsidy landing on the player's corp is a transfer TO the player, not an
// action ON the player's corp, so the standing prohibition has nothing to
// protect here (NR-569d). (The player corp is never a CLAIMANT this cut — corp_ai
// never scores it — so in a played session it is never funded either.)
//
// Deterministic: sorted walks throughout; the only floats that move are the
// treasury, the corp balance and the survey cost, each in fixed order.

/// What the earmark dispatch did for one paid transfer — reported, not stored.
struct earmark_result
{
    entity_id corp    = null_entity;
    entity_id nation  = null_entity;
    entity_id subject = null_entity; ///< The body the survey was of.
    float     credits = 0.0f;        ///< The transfer that funded it.
    bool      dispatched = false;    ///< False: credit clawed back to the treasury.
};

/// Run the nation step for one economy tick. Mutates nation treasuries, corp
/// balances, supplier (corp, body)
/// pools (the space programme's consumption, BL-644), `w.nation_budgets` and
/// `w.nation_tech` (the research pass, BL-1273);
/// nothing else. Appends to `report.national_budget`, `report.nation_scores`,
/// `report.earmarks`, `report.space_purchases`, `report.budget_claims` (the
/// state's own space-programme claims) and `report.budgets[corp].subsidies`.
///
/// @p spectating (BL-1275): nobody is seated, so the research AI queues for
/// every nation; false in play, where the player's nation is never queued for.
void run_nation_step(world& w, const recipe_registry& reg, economy_report& report,
                     int econ_tick, bool spectating = false);

// ---------------------------------------------------------------------------
// BL-1335 — TAXES AND DISCONTENT (NATIONS.md § Taxes and Discontent)
// ---------------------------------------------------------------------------

/// Set @p nation's tax tier to @p tier. The one door both the player's verb
/// (`set_tax_tier`, corp_command.cpp) and the AI tier scorer (nation_ai.cpp)
/// write through. False — and nothing mutated — for an unknown nation or a
/// tier outside 1..5.
bool set_nation_tax_tier(world& w, entity_id nation, int tier);

/// The quarter's tax report and Discontent, the nation step's first move. The
/// tax itself is taken in apply_budget (`nation_tax_due`, economy_system.hpp)
/// before the returns are filed; this rolls `report.budgets[corp].taxes` up
/// into one `report.taxes` row per nation (ascending id) and moves every
/// nation's Discontent by its tier's pressure, clamped to [0, 1]. Does nothing
/// in the campaign settle (`research_age_open`).
void run_nation_taxes(world& w, const tax_params& p, economy_report& report);

/// The output multiplier Discontent puts on a building standing on @p tile:
/// `1 - discontent_penalty(D)` of the nation whose GROUND the tile is (any
/// owner), exactly 1.0f on ground no nation holds or below the bite threshold.
float discontent_output_scalar(const world& w, entity_id tile, const tax_params& p);

/// BL-1966 (NATIONS.md § Taxes and Discontent, "Technology calms the reading"): a stored
/// Discontent figure @p held as @p nation's people feel it - scaled by the nation's held nodes
/// (subject `discontent`), in [0, 1]. Every reader goes through this; nothing stores its answer.
/// It takes the figure, not the nation's field, so a province's own figure reads the same way.
float discontent_reading(const world& w, entity_id nation, float held);

/// @p nation's Discontent as felt: `discontent_reading` of its stored figure. 0 if unknown.
float nation_discontent(const world& w, entity_id nation);

/// BL-1966 (Opinion Polling): @p nation's felt Discontent @p months ahead if its tax tier stays.
float nation_discontent_forecast(const world& w, entity_id nation, const tax_params& p, int months);

/// BL-1227 (AI_OPPONENT.md § 2B, Ben 2026-10-08): record each off-book WANT the
/// state purchase derivations returned as an unposted bid
/// (`note_unposted_bid`) at its market, at `w.current_econ_tick`. A row with no
/// market — wanted, and held nowhere — is recorded at the nation's capital
/// market; a row whose market is a market-less pool key resolves the same way.
void record_market_wants(world& w, const std::vector<market_want>& wants);

// ---------------------------------------------------------------------------
// BL-571 — garrison upkeep, the `military_research` line's first consumer
// ---------------------------------------------------------------------------
// "Upkeep is a budget claim, not the corp vector" (MILITARY.md § Nation
// garrisons) — but a `budget_claim` (nation_budget.hpp) is structurally a
// request that a NAMED CORPORATION be paid; a garrison has no corp on the
// other end, so it cannot be one. This pass instead RECOMPUTES the same
// share formula `run_national_budget` uses (spendable = treasury x
// (1 - reserve); share(L) = spendable x weight(L) / sum(weights)) for the
// `military_research` line alone, and spends it as a direct expenditure —
// debited from the treasury, credited to nobody, exactly the credit-wage
// precedent `budget_system.cpp`'s corp `upkeep` term already sets (soldiers'
// wages leave the modelled economy; they are not a transfer between two
// entities the world tracks).
//
// The BILL reuses the SAME authored table a corp unit's credit wage does
// (`recipe_registry::military().upkeep`, unit_roster.hpp's
// `resolve_unit_upkeep(u, p).credits`) — "there is no second mechanism"
// (MILITARY.md): one upkeep table, two payers. Every rate defaults to zero,
// so this pass is INERT at the shipped rates, matching the corp path.
//
// SHORTFALL reads exactly like `run_unit_upkeep`'s own decay rule: unmet
// (paid < bill) decays every one of that nation's garrison units'
// `supply_factor_permille` by `supply_decay_permille`; met (bill fully paid,
// or no bill at all) recovers by `supply_recovery_permille`. One bill per
// nation, not one draw per unit — a garrison's upkeep is a single credit
// figure, not a per-unit goods draw, so there is nothing to distribute
// per-unit the way `distribute_losses` has to.
//
// THE LOGISTIC POINT SHARE IS A THIRD TRIGGER OF THE SAME RULE (Ben, 2026-10-28;
// MILITARY.md § Upkeep, "Supply is drawn where the unit stands"). Every unit is a
// nation's (BL-1407), so this is where the one decay rule lands on a unit's supply
// factor; @p lp, the quarter's resolve, carries each unit's granted share of its
// supply request at its tile (`lp_tick::supply_share`). The rule's TARGET is the
// minimum of the bill's (0 unmet, 1000 met) and the unit's Logistic Point share, and
// the factor steps toward it - down by `supply_decay_permille`, up by
// `supply_recovery_permille` - exactly the BL-1172 step `run_unit_upkeep` takes. At a
// full share (or a resolve that is absent or names no row for the unit) the target
// is the bill's alone, which is this pass exactly as it was.
//
// Runs from `run_nation_step`, after `run_national_budget` (step 3) — the
// SAME treasury and the SAME `w.nation_budgets` weights a claim on any other
// line would read this tick, just without going through the claim/transfer
// machinery a corp-payee line needs.
//
// DETERMINISTIC: nations walked in ascending id (`std::map`, built from the
// unordered `w.units`/`w.nations` and sorted first); each nation's garrison
// unit ids ascending.
void run_nation_garrison_upkeep(world& w, const recipe_registry& reg,
                                const lp_tick* lp = nullptr);

/// BL-1550 (MILITARY.md § What a force costs): the wages of @p nation's standing wings and
/// ships, at the one wage per head.
float nation_crew_wage_bill(const world& w, const recipe_registry& reg, entity_id nation);
/// Its whole wage bill: land units (aboard ship too), wings and ships.
float nation_wage_bill(const world& w, const recipe_registry& reg, entity_id nation);
/// True when its treasury cannot pay that bill: the trigger of the one decay rule, read
/// by the wing and ship passes as the land pass reads its own short payment.
bool nation_wages_short(const world& w, const recipe_registry& reg, entity_id nation);
