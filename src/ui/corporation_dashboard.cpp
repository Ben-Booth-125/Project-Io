#include "corporation_dashboard.hpp"
#include "core/viewer.hpp" // BL-1899: the viewing nation (app-side)
#include "hover_card.hpp" // glyph_tooltip / glyph_text (TOOLTIP.md § The symbols)
#include "ui_scale.hpp" // BL-1495: px

#include "charts.hpp"
#include "detail_level.hpp"   // the fold idiom (BL-214)
#include "foldout_column.hpp" // shell fold-out column host
#include "diplomacy_ledger.hpp" // refresh_nation_gdp: the one public GDP read
#include "format.hpp"
#include "player_side.hpp"
#include "presentation.hpp"
#include "chrome_type.hpp" // BL-1781: titles, section titles, labels (STYLE.md § 4)
#include "world/survey_system.hpp" // survey_tile_visible: a rival's force past the survey is unseen
#include "world/standing.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ui {

namespace {

/// The card's title. One card since BL-691 — see the header for why the other
/// three went, and where their questions are answered instead.
constexpr const char* k_balance_title = "Balance";

/// BL-1790 / BL-1802: the Space segment's hover lines — each class's monthly sum, every
/// one of them booked in the bar (corp_rollups).
void space_detail_lines(const corp_rollups& r, char* out, std::size_t n)
{
    std::snprintf(out, n,
                  "Satellites and rovers: %.1f a month\nStations: %.1f a month\n"
                  "Space units: %.1f a month\nRations and depot propellant: %.1f a month",
                  static_cast<double>(r.space_assets), static_cast<double>(r.space_stations),
                  static_cast<double>(r.space_units), static_cast<double>(r.space_supply));
}

/// The Haulage segment's hover lines: whose goods were moved.
void haul_detail_lines(const corp_rollups& r, char* out, std::size_t n)
{
    std::snprintf(out, n, "Your buildings' goods: %.1f a month\nYour army's supplies: %.1f a month",
                  static_cast<double>(r.haul_buildings), static_cast<double>(r.haul_units));
}

/// The Trade profit / Trade losses segment's hover lines: the four figures it nets.
void trade_detail_lines(const corp_rollups& r, char* out, std::size_t n)
{
    std::snprintf(out, n, "Sold where it landed: +%.1f\nBought to ship: -%.1f\nHaulage: -%.1f\nTariffs paid abroad: -%.1f\n"
                          "Goods still on the road count when they land.",
                  static_cast<double>(r.budget.trade_sales), static_cast<double>(r.budget.trade_purchases),
                  static_cast<double>(r.haul_trades), static_cast<double>(r.budget.tariffs_paid));
}

/// The Balance card's body: the two bars, the quarter's net, and the force line. ONE builder with TWO hosts — the resting ledger column and the
/// full-canvas takeover — which is the shared-body pattern BL-265 established
/// and the reason the two hosts cannot drift apart.
///
void balance_body(const corp_rollups& r)
{
    if (!r.budget_measured)
    {
        ImGui::TextWrapped("No budget breakdown has been recorded yet - "
                           "advance time by one economy month.");
        return;
    }

    // BL-1790: the Space segment's hover card, one line per class.
    char space_detail[256];
    space_detail_lines(r, space_detail, sizeof space_detail);
    char haul_detail[192];
    haul_detail_lines(r, haul_detail, sizeof haul_detail);
    char trade_detail[256];
    trade_detail_lines(r, trade_detail, sizeof trade_detail);
    const balance_columns c = build_balance_columns(r.budget, r.refunds, r.tax_income, r.research,
                                                    r.space_booked(), space_detail, r.military_goods, haul_detail,
                                                    r.launch_goods, r.haul_trades, trade_detail);

    const ImVec2 p  = ImGui::GetCursorScreenPos();
    const float  cw = ImGui::GetContentRegionAvail().x;
    // Two bars at text height and a half: Standing takes the column's room beneath.
    const float chart_h = ImGui::GetTextLineHeight() * 3.0f + ui::px(8.0f);
    charts::draw_stacked_bars(ImGui::GetWindowDrawList(), p, {p.x + cw, p.y + chart_h},
                              c.earnings, c.earning_count, c.expenses, c.expense_count,
                              "Earnings", "Expenses");
    // The drawer leaves the cursor wherever its last hover target sat, so the
    // row is reserved explicitly rather than inferred.
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy({cw, chart_h});

    ImGui::Text("Net this month: %+.1f", static_cast<double>(r.net()));

    // BL-1215: the refund is named on its own line rather than folded into the
    // net above. It is cash credited back (the seat's cancelled construction,
    // BL-1206), not earnings: corp_command and spawn_seat both subtract it from
    // trailing earnings, so the operating net stays the figure a player tunes.
    // Kept short so it fits the ledger column; the why is on hover.
    if (r.refunds > 0.0f)
    {
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::positive),
                           "Refunds: %+.1f (not earnings)", static_cast<double>(r.refunds));
        if (ImGui::IsItemHovered())
            glyph_tooltip("Building cancelled when this seat was taken.\n{cr} paid back; not earnings.");
    }

    // BL-454's force line. The UNMET part is called out explicitly: an army
    // quietly weakening because its goods never arrived is exactly the thing the
    // player must not have to infer from a falling strength number somewhere
    // else. Silent when the corp fields no units, which is the common case.
    if (r.budget.force_units > 0)
    {
        if (r.budget.force_unsupplied > 0)
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative),
                               "Force: %d units, %d UNSUPPLIED and weakening",
                               r.budget.force_units, r.budget.force_unsupplied);
        else
            ImGui::Text("Force: %d units, all supplied", r.budget.force_units);
    }
}

/// The unit entities @p nation fields that the player can see. Its own, all of them; a
/// rival's, those on surveyed ground, which is exactly what the map's counters show of it
/// (DISCOVERY.md; a counter's count is public, a unit's internals are not, BL-068).
int visible_force(const world& w, const ui_state& s, entity_id nation, bool mine)
{
    int n = 0;
    for (const auto& [uid, u] : w.units)
    {
        if (u.owner != nation || u.count <= 0)
            continue;
        if (!mine && !(s.spectating && s.god_view))
        {
            const auto tit = w.tiles.find(u.position);
            if (tit == w.tiles.end())
                continue;
            const auto bit = w.bodies.find(tit->second.body);
            if (bit == w.bodies.end()
                || !survey_tile_visible(seat_survey_of(w, viewing_seat(w), bit->first), // BL-1882
                                        bit->second.grid_width, bit->second.grid_height,
                                        tit->second.grid_x, tit->second.grid_y))
                continue;
        }
        ++n;
    }
    return n;
}

/// STANDING (BL-1509; ledgers/corporation.md § Slot 1): the nation's rank among nations on
/// GDP, market share, reach and total force, each a bar against the leader's figure. All
/// four are public; a rival's treasury is not, and is not here (FINANCE.md § Disclosure).
void standing_body(const world& w, const recipe_registry& reg, const economy_report& report,
                   const std::vector<corp_standing>& standings, ui_state& s, entity_id me)
{
    refresh_nation_gdp(w, reg, report, s);
    auto& rows = s.diplomacy.standing;
    rows.clear();

    std::vector<entity_id> nations;
    for (const auto& [id, n] : w.nations)
        if (!n.ended) // BL-1562: an ended nation leaves every ledger
            nations.push_back(id);
    std::sort(nations.begin(), nations.end());

    const auto standing_of = [&](entity_id n) -> const corp_standing* {
        for (const corp_standing& c : standings)
            if (c.corp == n) return &c;
        return nullptr;
    };
    const auto gdp = [&](entity_id n) {
        const auto it = s.diplomacy.gdp_year.find(n);
        return it == s.diplomacy.gdp_year.end() ? 0.0 : it->second;
    };
    const auto share = [&](entity_id n) {
        const corp_standing* c = standing_of(n);
        return c != nullptr ? static_cast<double>(c->market_share) * 100.0 : 0.0;
    };
    const auto reach = [&](entity_id n) {
        const corp_standing* c = standing_of(n);
        return c != nullptr ? static_cast<double>(c->reach_bodies) : 0.0;
    };
    const auto force = [&](entity_id n) {
        return static_cast<double>(visible_force(w, s, n, n == me));
    };

    const auto row = [&](const char* label, const char* fmt_v, const char* tip, auto&& value_of) {
        double mine = 0.0, leader = 0.0;
        entity_id leader_id = null_entity;
        int rank = 1, of = 0;
        std::vector<double> vals;
        for (const entity_id n : nations)
        {
            const double v = value_of(n);
            ++of;
            if (n == me) mine = v;
            if (leader_id == null_entity || v > leader) { leader = v; leader_id = n; }
            vals.push_back(v);
        }
        for (const double v : vals)
            if (v > mine) ++rank;
        rows.push_back({label, mine, leader, rank, of});

        chrome::label(label); // BL-1781: a field label
        char pos[32];
        std::snprintf(pos, sizeof pos, "#%d of %d", rank, of);
        const float pw = ImGui::CalcTextSize(pos).x;
        ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetContentRegionMax().x - pw));
        ImGui::TextDisabled("%s", pos);

        const ImVec2 p  = ImGui::GetCursorScreenPos();
        const float  cw = ImGui::GetContentRegionAvail().x;
        const float  h  = ImGui::GetTextLineHeight();
        charts::draw_value_bar(ImGui::GetWindowDrawList(), p, {p.x + cw, p.y + h},
                               static_cast<float>(mine), static_cast<float>(leader > 0.0 ? leader : 1.0),
                               rank == 1 ? palette::positive : palette::selection, fmt_v);
        ImGui::Dummy({cw, h});
        if (ImGui::IsItemHovered())
        {
            const char* leader_name = owner_display_name(w, leader_id);
            ImGui::SetTooltip("%s\nYours against the leader, %s: %.1f.", tip,
                              leader_name != nullptr ? leader_name : "-", leader);
        }
    };

    ImGui::Spacing();
    ImGui::PushFont(font_section()); // BL-1781: a section title (STYLE.md § 4)
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "STANDING");
    ImGui::PopFont();
    ImGui::Separator();
    row("GDP", "%.0f", "What your buildings' goods sell for in a year.", gdp);
    row("Market share", "%.1f%%", "Your share of what the markets cleared last month.", share);
    row("Reach", "%.0f", "Bodies with at least one of the nation's buildings.", reach);
    row("Total force", "%.0f", "Units in the field. A rival's are the ones on ground you have surveyed.", force);

    // BL-1885 (qualification ladder; POPULATION.md § Qualification, "The ladder is
    // public"): the workers the qualification score employs at each tier, as heads
    // and as shares of the workforce, and the score left unoccupied. GDP says how
    // much the nation makes; this says how complex what it makes is.
    ImGui::Spacing();
    ImGui::PushFont(font_section());
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "QUALIFIED WORKFORCE");
    ImGui::PopFont();
    ImGui::Separator();
    const auto lit = s.diplomacy.ladder.find(me);
    if (lit == s.diplomacy.ladder.end() || !(lit->second.workforce > 0.0f))
    {
        ImGui::TextDisabled("No workforce yet.");
        return;
    }
    const diplomacy_ledger_state::ladder_read& lr = lit->second;
    const char* const names[3] = {"Technical", "Advanced", "Expert"};
    const char* const tips[3]  = {
        "Workers employed at the technical tier. Each occupies 1 of the qualification score.",
        "Workers employed at the advanced tier. Each occupies 2 of the qualification score.",
        "Workers employed at the expert tier. Each occupies 3 of the qualification score.",
    };
    for (int t = 0; t < 3; ++t)
    {
        chrome::label(names[t]);
        const std::string v = fmt::abbreviate(1000.0 * lr.heads[t]) + "  "
                            + fmt::percent(lr.heads[t] / lr.workforce, 1);
        const float vw = ImGui::CalcTextSize(v.c_str()).x;
        ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetContentRegionMax().x - vw));
        ImGui::TextUnformatted(v.c_str());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s\nShare of the nation's %s workers.", tips[t],
                              fmt::abbreviate(1000.0 * lr.workforce).c_str());
    }
    chrome::label("Spare score");
    const std::string sv = fmt::abbreviate(1000.0 * lr.spare);
    const float sw = ImGui::CalcTextSize(sv.c_str()).x;
    ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetContentRegionMax().x - sw));
    ImGui::TextUnformatted(sv.c_str());
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Qualification score no job occupies: room for that many more technical\n"
                          "workers. Qualifications last a working life; the people replace those\n"
                          "who retire, and schooling and universities raise the score.");
}

} // namespace

std::size_t corp_card_count()
{
    return 1;
}

balance_columns build_balance_columns(const corp_budget& b, float refunds, float tax_income, float research,
                                      float space, const char* space_detail, float military_goods,
                                      const char* haul_detail, float launch_goods, float trade_haul,
                                      const char* trade_detail)
{
    balance_columns c;

    // Earnings. Subsidies are the one inflow that is not market income
    // (BL-537), so they are their own segment when a nation paid any, and
    // absent otherwise — which leaves the ordinary case a plain single bar.
    // TRADE IS ONE FIGURE (Ben, 2026-12-28): its sales (inside `income`) less its purchases
    // (inside `expenditure`), its haul and the tariffs it paid - Trade profit on this bar when
    // that is money made, Trade losses on the other when it is money lost.
    const auto part_of = [](float v, float whole) {
        return std::clamp(std::isfinite(v) ? v : 0.0f, 0.0f, std::max(0.0f, whole));
    };
    const float sales_part = part_of(b.trade_sales, b.income);
    // The SHQs' purchases are billed inside `expenditure` (Ben, 2026-12-23), and drawn out of it likewise.
    const float mil_part  = part_of(military_goods, b.expenditure);
    const float buys_part = part_of(b.trade_purchases, b.expenditure - mil_part);
    const float haul_part = part_of(trade_haul, b.haulage);
    const float trade_net = sales_part - buys_part - haul_part - b.tariffs_paid;
    c.earnings[c.earning_count++] = {b.income - sales_part, palette::positive, "Income",
                                     "What your buildings sold this month"};
    if (trade_net > 0.0f)
        c.earnings[c.earning_count++] =
            {trade_net, IM_COL32(95, 190, 170, 255), "Trade profit",
             trade_detail != nullptr ? trade_detail : "What your trades made this month, after every cost"};
    if (b.tariffs_in > 0.0f)
        c.earnings[c.earning_count++] =
            {b.tariffs_in, IM_COL32(200, 185, 110, 255), "Tariffs",
             "Import tariffs other nations paid you this month"};
    if (b.subsidies > 0.0f)
        c.earnings[c.earning_count++] =
            {b.subsidies, IM_COL32(120, 190, 255, 255), "Subsidies", nullptr};
    // BL-1215: a refund the quarter's return booked (BL-1206) is cash in, so it
    // stacks on the earnings side — named, never merged into Income.
    if (refunds > 0.0f)
        c.earnings[c.earning_count++] =
            {refunds, IM_COL32(150, 215, 170, 255), "Refunds",
             "Cancelled construction credited back - not earnings"};
    // BL-1406: a NATION's tax is an inflow — the tier's share of its buildings'
    // wages, back to the treasury (NATIONS.md § 2; corporation.md § Slot 1).
    if (tax_income > 0.0f)
        c.earnings[c.earning_count++] =
            {tax_income, IM_COL32(185, 150, 120, 255), "Taxes",
             "Your tax tier's share of your buildings' wages, back to the treasury"};

    // Expenses — every outflow `corp_budget::net()` subtracts, each its OWN
    // segment. Levies and force upkeep are not folded into maintenance or wages
    // for the same reason they were given their own bars when they landed: the
    // point of the enforcement seam is that the player sees the tax as a number
    // rather than as an unexplained worse price (BL-343), and a force cost
    // buried inside Wages is a term nobody can tune against (BL-454).
    //
    // A zero flow is DROPPED here rather than charted flat, which is what makes
    // `expense_count` mean "segments drawn". Interest is the live case: charged
    // only while the balance is negative, so a solvent corp's stack is one
    // segment shorter than an indebted corp's.
    // BL-1790 / BL-1802: every space charge is booked inside `upkeep` with the garrison's pay; it is
    // drawn as its own segment and taken out of Upkeep, so the column still totals.
    const float space_part = std::clamp(std::isfinite(space) ? space : 0.0f, 0.0f, std::max(0.0f, b.upkeep));
    // The Launchpads' goods are drawn out of Inputs too (Ben, 2026-12-24).
    const float pad_part = part_of(launch_goods, b.expenditure - mil_part - buys_part);
    const charts::stack_segment all[13] = {
        {b.expenditure - mil_part - buys_part - pad_part, IM_COL32(205, 120, 95, 255), "Inputs", nullptr},
        {-trade_net,    IM_COL32(95, 165, 150, 255),  "Trade losses",
         trade_detail != nullptr ? trade_detail : "What your trades lost this month, after every cost"},
        {b.haulage - haul_part, IM_COL32(120, 140, 175, 255), "Haulage",
         haul_detail != nullptr ? haul_detail : "What moving your goods cost this month"},
        {mil_part,      IM_COL32(135, 155, 95, 255),  "Military goods",
         "What your Strategic Headquarters bought for your army this month"},
        {pad_part,      IM_COL32(125, 150, 200, 255), "Launch goods",
         "What your Launchpads bought for boost and rockets this month"},
        {b.maintenance, IM_COL32(200, 170, 95, 255),  "Maintenance", nullptr},
        {b.wages,       IM_COL32(160, 115, 200, 255), "Wages",       nullptr},
        {b.interest,    IM_COL32(200, 110, 160, 255), "Interest",    nullptr},
        {b.levies,      IM_COL32(210, 175, 90, 255),  "Levies",      nullptr},
        // The garrison's pay and every space charge, one booked figure (Ben, 2026-11-07; BL-1802).
        {b.upkeep - space_part, IM_COL32(200, 130, 110, 255), "Upkeep",
         "Your garrison's pay this month"},
        {space_part,    IM_COL32(150, 150, 215, 255), "Space",
         space_detail != nullptr ? space_detail : "Your space upkeep and supply this month"},
        // BL-1335: the home nation's tax on the quarter's operating profit.
        {b.taxes,       IM_COL32(185, 150, 120, 255), "Taxes",
         "Your home nation's tax tier: its share of this month's operating profit"},
        // BL-1539: the research line, inside the net (Ben, 2026-11-05).
        {research,      IM_COL32(110, 170, 205, 255), "Research",
         "What your research line spent this month"},
    };
    for (const charts::stack_segment& s : all)
        if (s.value > 0.0f)
            c.expenses[c.expense_count++] = s;

    return c;
}

namespace {

/// The nation branch of `derive_corp_rollups`, shared with
/// `nation_operating_net` so the header's NET and the card's net are one formula.
bool fill_nation_rollups(const world& w, entity_id nation, corp_rollups& r)
{
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end())
        return false;
    r.nation  = true;
    r.balance = nit->second.treasury;
    if (const auto lit = w.state_ledger.find(nation); lit != w.state_ledger.end())
    {
        const world::state_tick_ledger& led = lit->second;
        r.budget.income      = led.income;
        r.budget.expenditure = led.expenditure;
        r.budget.maintenance = led.maintenance;
        r.budget.wages       = led.wages;
        r.tax_income         = led.taxes;
        r.budget.trade_sales     = led.trade_sales;
        r.budget.trade_purchases = led.trade_purchases;
        r.haul_buildings         = led.haul_buildings;
        r.haul_trades            = led.haul_trades;
        r.haul_units             = led.haul_units;
        r.budget.haulage         = led.haul_buildings + led.haul_trades + led.haul_units;
        r.budget.tariffs_paid    = led.tariffs_paid;
        r.budget.tariffs_in      = led.tariffs_in;
        // BL-1539: the nation-step debits, so the net is the money left. Between ticks
        // these are this quarter's; the next return books them.
        r.budget.upkeep      = static_cast<float>(nit->second.upkeep_unbooked);
        r.research           = static_cast<float>(nit->second.research_unbooked);
        r.budget_measured    = true;
    }
    // BL-1802: the Space segment is the booked space part of the upkeep -
    // `space_unbooked`, the exact sum of every space charge since the last return (asset
    // and unit upkeep, life-support rations, depot fills), capped by `upkeep` as a part.
    if (r.budget_measured)
    {
        const double sp = nit->second.space_unbooked;
        r.space_total   = std::clamp(std::isfinite(sp) ? static_cast<float>(sp) : 0.0f, 0.0f,
                                     std::max(0.0f, r.budget.upkeep));
    }
    // The hover card's split, derived per class: an ACTIVE asset paid its upkeep this
    // month (a decaying one did not; one in transit owes none); a unit owing nothing is
    // paid up. Whatever of the booked total these do not name is the running supply -
    // rations and depot propellant, bought at the posted price.
    for (const auto& [aid, a] : w.space_assets) // std::map: ascending
    {
        if (a.owner != nation || a.state != space_asset_state::active || !std::isfinite(a.upkeep) || !(a.upkeep > 0.0f))
            continue;
        const bool station = a.cls == space_asset_class::station_core || a.cls == space_asset_class::station_module;
        (station ? r.space_stations : r.space_assets) += a.upkeep;
    }
    for (const auto& [uid, u] : w.space_units)
        if (u.owner == nation && u.unpaid_quarters == 0 && std::isfinite(u.upkeep) && u.upkeep > 0.0f)
            r.space_units += u.upkeep;
    const float named = r.space_assets + r.space_stations + r.space_units;
    if (named > r.space_total && named > 0.0f)
    {
        const float k = r.space_total / named;
        r.space_assets   *= k;
        r.space_stations *= k;
        r.space_units    *= k;
    }
    r.space_supply = std::max(0.0f, r.space_total - (r.space_assets + r.space_stations + r.space_units));
    // The force line (BL-1509): the units themselves, since the nation's row holds no
    // force flow of its own. A unit below full supply is the "weakening" the line names.
    for (const auto& [uid, u] : w.units)
        if (u.owner == nation && u.count > 0)
        {
            ++r.budget.force_units;
            if (u.supply_factor_permille < 1000)
                ++r.budget.force_unsupplied;
        }
    return true;
}

} // namespace

bool nation_operating_net(const world& w, entity_id nation, float& net)
{
    corp_rollups r;
    if (!fill_nation_rollups(w, nation, r) || !r.budget_measured)
        return false;
    net = r.net();
    return true;
}

corp_rollups derive_corp_rollups(const world& w, const recipe_registry& reg,
                                 const economy_report& report, entity_id corp)
{
    (void)reg; // the per-building walks left with the Production card

    corp_rollups r;

    // BL-1406 (corporation.md § Slot 1): the NATION's overview, once the world is
    // folded. Its money is the treasury, and its quarter is its own row of the
    // state ledger (`world::state_ledger`): sales, the inputs and upkeep goods it
    // bought, maintenance, wages, and the tax that returns to the treasury.
    if (fill_nation_rollups(w, corp, r))
    {
        if (const auto it = report.shq_spend.find(corp); it != report.shq_spend.end())
            r.military_goods = it->second;
        if (const auto it = report.pad_spend.find(corp); it != report.pad_spend.end())
            r.launch_goods = it->second;
        return r;
    }

    // BL-1407: no corporation exists; an actor that is not a nation has no books.
    return r;
}

void draw_corporation_dashboard(const world& w, const recipe_registry& reg,
                                const economy_report& report,
                                const std::vector<corp_standing>& standings,
                                ui_state& s, bool& open)
{
    if (!open)
        return;

    // BL-1406: the player's NATION (its actor once folded) — the Nation overview.
    const entity_id corp = viewing_seat(w);
    const char*     name = "Nation";
    if (const auto nit = w.nations.find(corp); nit != w.nations.end())
        name = nit->second.name.c_str();

    const corp_rollups r = derive_corp_rollups(w, reg, report, corp);

    // The card's verdict: the quarter's net and the treasury it moved.
    const char* purse = r.nation ? "treasury" : "balance";
    char verdict[128];
    if (r.budget_measured)
        std::snprintf(verdict, sizeof verdict, "%+.1f/mo, %s %.0f",
                      static_cast<double>(r.net()), purse, static_cast<double>(r.balance));
    else
        std::snprintf(verdict, sizeof verdict, "%s %.0f (no month measured yet)",
                      purse, static_cast<double>(r.balance));
    const ImU32 verdict_col =
        (r.budget_measured && r.net() < 0.0f) ? palette::negative : palette::positive;

    // ── The resting column: the card, and its chart under it ──
    if (ui::foldout_begin("Nation overview"))
    {
        chrome::title(name, palette::selection); // BL-1781: the ledger title (STYLE.md § 4)
        ImGui::Separator();

        ImGui::PushID(0);
        ImGui::PushFont(font_section()); // BL-1781: a section title (STYLE.md § 4)
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s",
                           chrome::caps(k_balance_title).c_str());
        ImGui::PopFont();
        ImGui::SameLine();
        gutter_text(verdict_col, verdict);
        // in_place = false: the card already shows its content at rest, so `⌄`
        // has nothing to disclose and only `›` is drawn — in the same rightmost
        // column as every other row in the app.
        disclosure_controls(s, detail_surface::corp_rollup, 0, /*in_place=*/false);
        balance_body(r);
        standing_body(w, reg, report, standings, s, corp);
        ImGui::PopID();
    }
    ui::foldout_end();

    // ── The full-canvas takeover: the same card, given the canvas ──
    // `expanded.key` no longer chooses WHICH card — there is one — so any key
    // opens it. That keeps every existing press and script working across the
    // cut rather than making three of four of them a dead no-op.
    if (s.expanded.surface != detail_surface::corp_rollup)
        return;

    if (fold_overlay_begin(s, detail_surface::corp_rollup, s.expanded.key, name))
    {
        // No verdict line here: the takeover coexists with the ledger column by
        // design (the row that opened it stays visible), so repeating the
        // verdict would print the same figure twice on one screen — and the net
        // line under the chart is already the third.
        chrome::section(k_balance_title);
        balance_body(r);
        standing_body(w, reg, report, standings, s, corp);
        fold_overlay_end(s);
    }
}

} // namespace ui
