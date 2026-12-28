#pragma once

#include "charts.hpp" // stack_segment — the Balance card's two columns
#include "ui_state.hpp"
#include "world/economy_system.hpp"
#include "world/recipe_registry.hpp"
#include "world/standing.hpp"
#include "world/world.hpp"

#include <cstddef>
#include <vector>

// ---------------------------------------------------------------------------
// The Corporation ledger (BL-248, cut to one card by BL-691) — nav slot 1
//
// THE QUESTION IS "HOW WELL AM I DOING?", and that is why this surface holds
// one card rather than four. It shipped with four roll-ups — Production, Trade,
// Workforce, Finance — and three of them were answered better somewhere else:
// Production and Workforce by the Construction ledger's Buildings tab, which
// now holds the estate AND the per-building levers, and Trade by the Market and
// Convoys ledgers. What was left that only this surface can answer is how well
// the corporation is doing, and the honest answer to that today is money.
//
// So: ONE card, **Balance**, condensed to two horizontal bars — earnings over
// stacked expenses (BL-1509) — and under it the nation's **Standing** among nations. It is a sub-header inside the Corporation ledger, not a
// competing surface name (Ben, 2026-08-29). The overlap with the Budget ledger
// is explicitly accepted rather than tolerated, with Budget to be revisited.
//
// The chart itself is `ui::charts::draw_stacked_bars`, the horizontal drawing of the
// arithmetic `draw_stacked_columns` gives the building card's Revenue/Expenses graph. The corp's
// expense set is wider — inputs bought, maintenance, wages, interest, levies and
// force upkeep — and interest is charged only while the corp is in debt, so this
// stack has a VARIABLE segment count where the building's is fixed at three.
// That difference lives in the shared drawer, not in a fork of it.
//
// The card shows its chart AT REST: with one card there is nothing to accordion,
// so `disclosure_controls` is passed `in_place = false` and only the full-canvas
// `›` is drawn. The resting column used to be four verdict lines over ~700 px of
// empty column at 1920x1080; the chart is budgeted off the host's own remaining
// height, so that space is now the answer rather than the complaint.
//
// Every figure here is derived from the live world and the last economy report.
// ---------------------------------------------------------------------------

namespace ui {

/// What the Corporation ledger reports, derived once per frame.
///
/// Trimmed to the Balance card's own inputs: with Production, Trade and
/// Workforce gone, the per-building and per-lane walks that fed them went with
/// them rather than being left to run each frame for nothing.
struct corp_rollups
{
    float       balance = 0.0f;
    corp_budget budget{};   ///< Empty under the headless harnesses.

    /// BL-1215 (refunds flow shown): the `refunds` the corp's latest quarterly
    /// return booked (BL-1206 — the seat's cancelled construction, credited back).
    /// Not a `corp_budget` flow, so `budget.net()` excludes it; read from
    /// `corporation_component::returns.back()`, filed by the same tick.
    float refunds = 0.0f;

    /// True when the last economy report carried no budget breakdown — the card
    /// says so rather than charting zeroes as though they were measured.
    bool budget_measured = false;

    /// BL-1406: the subject is a NATION (the Nation overview): `balance` is its
    /// treasury and `budget` its state-ledger row. `tax_income` is the tax that
    /// returned to the treasury — an inflow for a nation, never a firm's outflow.
    bool  nation     = false;
    float tax_income = 0.0f;

    /// BL-1539 (Ben, 2026-11-05: research counts inside net): what the nation's research
    /// line spent this quarter. Paid in the nation step, so not a `state_ledger` flow;
    /// read off `nation_component::research_unbooked` between ticks.
    float research = 0.0f;

    /// BL-1790 / BL-1802 (FINANCE.md § The monthly return): the space part of
    /// `budget.upkeep` — `space_total`, read off `nation_component::space_unbooked`:
    /// every space charge since the last return, booked inside `upkeep`. It never
    /// exceeds `budget.upkeep`; the Balance card draws it as its own Space segment and
    /// the rest as Upkeep. The hover card splits it per class, derived at draw time:
    /// what each ACTIVE satellite or rover (`space_assets`), each active
    /// station part (`space_stations`) and each paid-up space unit (`space_units`) paid,
    /// and the rest (`space_supply`) the life-support rations and depot propellant.
    float space_total    = 0.0f;
    float space_assets   = 0.0f;
    float space_stations = 0.0f;
    float space_units    = 0.0f;
    float space_supply   = 0.0f;
    float space_booked() const { return space_total; }

    /// What the nation's SHQs bought this month (Ben, 2026-12-23): `economy_report::shq_spend`,
    /// billed inside `budget.expenditure` at the same posted prices. Never more than that; the
    /// Balance card draws it as Military goods and the rest as Inputs.
    float military_goods = 0.0f;
    /// What its Launchpads bought this month for boost and rockets (Ben, 2026-12-24):
    /// `economy_report::pad_spend`, inside `budget.expenditure` likewise.
    float launch_goods = 0.0f;

    /// The month's haulage split three ways, for the Haulage segment's hover
    /// (`world::state_tick_ledger`); `budget.haulage` is their sum.
    float haul_buildings = 0.0f;
    float haul_trades    = 0.0f;
    float haul_units     = 0.0f;

    /// The quarter's net: the budget's, plus a nation's tax income, less its research.
    float net() const { return budget.net() + tax_income - research; }
};

/// The Balance card's two columns: what came in, and what went out.
///
/// Built once from the quarter's `corp_budget` and shared by the drawer and the
/// verify seam, so a check asserts the numbers that are actually charted rather
/// than a parallel sum of its own.
///
/// A ZERO FLOW IS ABSENT from the stack, which is what makes `expense_count`
/// meaningful: a solvent corp's stack is one segment shorter than an indebted
/// one's, because interest is charged only below zero
/// (`docs/ui/ledgers/balance.md` § Data sources records that the row count
/// changes across the solvency boundary).
struct balance_columns
{
    /// Income, plus national subsidies when a nation paid any this quarter, plus
    /// refunds when the quarter's return booked any (BL-1215).
    charts::stack_segment earnings[6]{}; // BL-1406: + a nation's Taxes; + Trade profit, Tariffs
    std::size_t           earning_count = 0;

    /// Every outflow `corp_budget::net()` subtracts, each its own segment.
    charts::stack_segment expenses[13]{}; // + Launch goods; + Trade losses, Haulage; BL-1335: + Taxes; BL-1539: + Research; BL-1790: + Space; + Military goods
    std::size_t           expense_count = 0;

    /// Sum of the drawn expense segments — the quarter's real expenditure.
    float expense_total() const
    {
        float t = 0.0f;
        for (std::size_t i = 0; i < expense_count; ++i)
            t += expenses[i].value;
        return t;
    }
};

/// Build the Balance card's columns from a measured quarter. Pure. @p refunds is
/// the quarter's return's `refunds` (BL-1215), drawn as its own earnings segment
/// when positive and absent otherwise. @p research (BL-1539) likewise, on the expense side.
/// @p space (BL-1790) is the space part of `b.upkeep`: drawn as its own Space segment, with
/// @p space_detail as its hover lines, and taken out of Upkeep so the column still totals.
/// @p military_goods is drawn as Military goods and taken out of Inputs, likewise.
/// TRADE IS ONE SEGMENT (Ben, 2026-12-28): the budget's trade sales less its trade purchases,
/// @p trade_haul (a part of `b.haulage`) and the tariffs it paid, drawn as Trade profit on the
/// earnings bar or Trade losses on the expenses bar, and taken out of Income, Inputs and Haulage.
/// @p trade_detail is its hover lines.
/// @p haul_detail is the Haulage segment's hover lines. @p launch_goods is drawn as Launch goods
/// and taken out of Inputs, as Military goods is.
balance_columns build_balance_columns(const corp_budget& b, float refunds = 0.0f,
                                      float tax_income = 0.0f, float research = 0.0f,
                                      float space = 0.0f, const char* space_detail = nullptr,
                                      float military_goods = 0.0f,
                                      const char* haul_detail = nullptr,
                                      float launch_goods = 0.0f, float trade_haul = 0.0f,
                                      const char* trade_detail = nullptr);

/// How many cards the ledger draws. One; exposed so a check can assert that
/// rather than trusting a comment.
std::size_t corp_card_count();

/// Derive the ledger's figures for @p corp. Pure: reads, allocates, returns;
/// touches neither the world nor the UI state. Exposed so a headless harness can
/// check the arithmetic without an ImGui context.
corp_rollups derive_corp_rollups(const world& w, const recipe_registry& reg,
                                 const economy_report& report, entity_id corp);

/// BL-1415 (HEADER.md § Contents; Ben, 2026-10-26, NR-1002 B): the OPERATING net
/// of @p nation's last economy tick — exactly the Balance card's "Net this
/// quarter" (`derive_corp_rollups(...).net()`), so the header strip and the card
/// cannot disagree. Refunds and flat construction are not operating flows and are
/// excluded — the nation's card carries neither (its refunds line is a firm's, and
/// no firm exists). False when the nation holds no state-ledger row this tick.
bool nation_operating_net(const world& w, entity_id nation, float& net);

/// Draw the Corporation ledger into the shell fold-out column, plus the
/// full-canvas takeover when one is open. The card draws its chart in both
/// hosts, from one builder, so the two cannot show different things.
///
/// @param w      World (read-only — the ledger reports, it does not operate).
/// @param reg    Loaded registry.
/// @param report Last economy step; supplies the budget flows.
/// @param s      UI state — the fold target.
/// @param open   The nav slot's flag; the ledger draws nothing while false.
void draw_corporation_dashboard(const world& w, const recipe_registry& reg,
                                const economy_report& report,
                                const std::vector<corp_standing>& standings,
                                ui_state& s, bool& open);

} // namespace ui
