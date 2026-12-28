#pragma once

#include "components.hpp"
#include "economy_system.hpp" // economy_report.workforce_contention
#include "market_clearing.hpp"
#include "recipe_registry.hpp"
#include "world.hpp"

#include <map>
#include <unordered_map>
#include <utility>
#include <vector>

/// Debt interest charged per economy tick on a negative balance (BL-073). An
/// economy tick is one month since BL-1642 (twelve a year); the per-quarter text below is the old rate
/// rate: 1.5 %/qtr ≈ 6.1 %/yr compounded. A negative balance compounds once per tick by this
/// factor; a non-negative balance is never charged. Single source of truth — both
/// the live budget loop and the econ_bankruptcy harness read this constant, so they
/// can never drift. Interest is a pure function of balance × rate (deterministic).
inline constexpr float k_debt_interest_per_quarter = 0.005f; // BL-1642: per month, 0.5 %/mo ~ 6.2 %/yr (was 1.5 %/qtr ~ 6.1 %/yr); name kept

/// Per-building operating cost for one tick (BL-074): the maintenance and wage
/// components apply_budget charges. Extracted as the single source of the formula so
/// the per-building profitability estimate (building_profit.hpp) computes the same
/// numbers the live budget loop does — no drift.
struct building_opex
{
    float maintenance = 0.0f;
    float wages       = 0.0f;
};

/// Compute a building's maintenance + wages for one tick. `contention_scalar` is the
/// building's labour throttle (1.0 uncontended — since BL-614 the per-building
/// allocation grant where the caller has one, the (corp, body) aggregate
/// otherwise); `mean_hab` is the body's mean population habitability (clamped to
/// [0.1, 2.0] internally, exactly as the budget loop does). Wages are paid AT THE
/// OFFERED RATE (BL-614): `base_wage × (1 + b.wage_bid)` — a building that outbid
/// its siblings for scarce labour pays the premium it offered, on the labour it
/// actually got. Decommissioned buildings pay only fixed material maintenance,
/// no wages � and so does a building under construction (`ticks_remaining > 0`;
/// BL-1183 C4, Ben 2026-10-05), until the tick it completes.
/// @p idle_floor is the BL-739 idle-maintenance floor — the fraction of
/// `e.maintenance` charged even at workforce 0 or decommissioned. Every caller
/// passes `reg.idle_maintenance_floor()`; the parameter is deliberately
/// UNDEFAULTED so a new call site cannot silently fall back to a stale copy
/// (the price-band lesson: one authored value, every site moves together).
building_opex compute_building_opex(const building_component& b,
                                    const building_economics& e,
                                    float contention_scalar,
                                    float mean_hab,
                                    float idle_floor);

/// The same for a building as the registry prices it: its type's constant plus its running cost
/// (`recipe_registry::building_maintenance`), at the registry's idle floor. What the tick, the
/// quotes and the scorers all call.
building_opex compute_building_opex(const building_component& b, const recipe_registry& reg,
                                    float contention_scalar, float mean_hab);

/// Mean population-centre habitability on a body (BL-074 helper): the average of every
/// population centre's habitability whose tile sits on `body`, or 1.0 when the body has
/// none. Unclamped — callers clamp as needed (compute_building_opex does).
float body_mean_habitability(const world& w, entity_id body);

/// BL-1407: THE MONEY LOOP IS EVERY NATION'S (FINANCE.md, The money loop). The
/// corporation balance this once moved is deleted with the type; the treasury
/// moves by income - expenditure - maintenance - wages + the wage tax, every
/// nation files a `quarterly_return` into `nation_component::returns`, and the
/// breakdown sink (when given) receives each nation's flows. Read every
/// "corporation" / "balance" below as "nation" / "treasury".
///
/// Apply one economy tick's money loop to every corporation balance:
///   balance += income − expenditure − maintenance − wages − upkeep
///
/// BL-454 added `upkeep` — the CREDIT half of standing-force upkeep — as its
/// own term rather than folding it into `wages`, because a hidden term is a
/// term nobody tunes. It is zero at the shipped rates. The GOODS half of unit
/// upkeep is not a money flow at all and is not here: it is a pool debit run by
/// `run_unit_upkeep` (economy_system.hpp).
/// where income/expenditure are the market cash flows (goods sold / inputs bought
/// at base_price), maintenance is each building's flat per-tick upkeep, and wages
/// are `effective_workforce × base_wage` per building, where effective workforce is
/// the requested target throttled by the (corp, body) labour-pool contention scalar
/// (a building pays for the labour it actually used, not its target). Balances may go
/// negative; a negative balance then accrues debt interest (BL-073).
///
/// @param w          World; corporation balances are mutated.
/// @param reg        Loaded registry (maintenance / wage constants per building type).
/// @param flows      Per-corporation market cash flow from clear_markets().
/// @param contention Per-(corp, body) workforce contention from run_economy_step
///                   (`economy_report.workforce_contention`); absent keys read as 1.0.
/// @param building_labour Optional (BL-614): the per-building allocation grants
///                   (`economy_report.building_labour`). When non-null, a
///                   building with an entry pays wages on ITS OWN grant — the
///                   wage-competition allocation, qualified constraint folded —
///                   rather than the pool aggregate; a building without one
///                   falls back to `contention`. Null (every harness that
///                   predates the map) reproduces the pool-scalar wages
///                   bit-identically.
/// @param breakdown  Optional sink (BL-072): when non-null, receives the per-corp
///                   four-flow split (income / expenditure / maintenance / wages,
///                   plus the BL-073 interest line) whose net() equals the delta
///                   applied to that corp's balance. Null for the headless harnesses,
///                   which only need the balance mutation.
/// BL-626: at the END of the pass, every corporation files a `quarterly_return`
/// (components.hpp) — the seven flows it just paid, the exact delta applied to
/// its balance, the closing balance, and the two stock figures (`assets.size()`
/// and the registry `build_cost` summed over the holdings). Filed in a sorted
/// `entity_id` walk, rolling retention of `k_quarterly_return_retention`
/// quarters. It is a RETAIN of what this function already computed and is NOT
/// gated on `breakdown` — a record that existed only when a UI asked for one
/// would be a second computation, which is precisely what it is not.
///
/// @param production Optional (BL-343): this tick's per-building reports, from
///                   `economy_report::buildings`. The LAW ENFORCEMENT SEAM — the
///                   extraction levy is a per-unit charge on raw output, so it is
///                   charged where the flow is ACCOUNTED (here) rather than where
///                   the price is RESOLVED (clear_markets): a law is a modifier
///                   over the market, never an override of it (law.hpp). Null
///                   means no levy is charged, which is exactly what the
///                   pre-BL-343 arithmetic did — so every existing caller that
///                   omits it keeps a bit-identical balance.
void apply_budget(world& w,
                  const recipe_registry& reg,
                  const std::unordered_map<entity_id, corp_cash_flow>& flows,
                  const std::map<std::pair<entity_id, entity_id>, float>& contention,
                  std::map<entity_id, corp_budget>* breakdown = nullptr,
                  const std::vector<building_report>* production = nullptr,
                  const std::map<entity_id, float>* building_labour = nullptr);
