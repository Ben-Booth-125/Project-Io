#include "balance_ledger.hpp"
#include "core/viewer.hpp" // BL-1899: the viewing nation (app-side)
#include "hover_card.hpp" // glyph_tooltip / glyph_text (TOOLTIP.md § The symbols)
#include "ui_scale.hpp" // BL-1495: px, px_const

#include "foldout_column.hpp" // shell fold-out column host (BL-122)
#include "header_panel.hpp"   // player_cargo_value — shared Cargo Value (BL-171)
#include "presentation.hpp"
#include "chrome_type.hpp"    // BL-1781: titles, section titles, table headers (STYLE.md § 4)

#include "world/import_rule.hpp"      // import_makers_scope: what each body makes (BL-1921)
#include "world/building_profit.hpp"  // estimate_building_profit (rank table, BL-171)
#include "world/corp_command.hpp"     // BL-1335: set_tax_tier (the Taxes control's press)
#include "world/nation_step.hpp"      // BL-1966: nation_discontent, its forecast
#include "world/nation_tax.hpp"       // BL-1335: discontent_penalty (the Discontent readout)
#include "world/nation_tech.hpp"      // BL-1966: tax yield, the forecast's mechanic
#include "world/recipe_registry.hpp"  // recipe_registry (profit estimate)

#include <imgui.h>

#include <algorithm>     // std::min/max/sort
#include <cmath>         // std::fabs, std::pow/log10/floor (nice axis ceiling)
#include <cstdio>        // std::snprintf (chart labels)
#include <string>        // header / label strings
#include <unordered_map> // prior-rank lookup (rank-change column)
#include <utility>       // std::pair (ranking)
#include <vector>

namespace ui {

namespace {

// Round v up to a 'nice' axis bound (1/2/5 x a power of ten): 450->500, 1800->2000.
float nice_ceil(float v)
{
    if (v <= 0.0f)
        return 0.0f;
    const float mag  = std::pow(10.0f, std::floor(std::log10(v)));
    const float n    = v / mag; // 1..10
    const float step = (n <= 1.0f) ? 1.0f : (n <= 2.0f) ? 2.0f : (n <= 5.0f) ? 5.0f : 10.0f;
    return step * mag;
}

// Short faint dashes across a chart gridline (ImDrawList has no dashed line).
void dotted_hline(ImDrawList* dl, float x0, float x1, float y, ImU32 col)
{
    for (float x = x0; x < x1; x += ui::px(6.0f))
        dl->AddLine({x, y}, {std::min(x + ui::px(3.0f), x1), y}, col, 1.0f);
}

// Profit line chart (BL-171): profit per econ tick over the recent series, in the
// rect [mn, mx]. A left gutter of value ticks (top / zero / bottom, K-formatted once
// the scale reaches thousands), a zero baseline, a gold polyline over evenly-spaced
// points, and 1..N tick labels along the bottom. Handles a negative early-game series
// (BL-112) by keeping zero in range so the climb to profit reads.
void draw_profit_chart(ImDrawList* dl, ImVec2 mn, ImVec2 mx, const std::vector<float>& profit)
{
    const ImU32 grid_col  = ui::style::rule; // BL-1781: chrome tokens (STYLE.md § 3)
    const ImU32 label_col = ui::style::mute;
    const ImU32 line_col  = IM_COL32(212, 175, 55, 255); // gold

    const float gutter = ui::px(44.0f);
    const float plot_x0 = mn.x + gutter;
    const float plot_x1 = mx.x - ui::px(6.0f);
    const float y_top   = mn.y + ui::px(14.0f); // room for the "Profit" caption
    const float y_bot   = mx.y - ui::px(14.0f); // room for the X labels

    // "Profit" caption, top-left (the mockup's vertical axis title, kept horizontal).
    dl->AddText({mn.x, mn.y}, label_col, "Profit"); // fit-exempt: axis/tick labels inside a gutter measured by the host

    if (profit.size() < 2)
    {
        dl->AddText({plot_x0, (y_top + y_bot) * 0.5f}, label_col, // fit-exempt: axis/tick labels inside a gutter measured by the host
                    "Run economy months to chart profit.");
        return;
    }

    // Value range with zero always in view.
    float vmin = 0.0f, vmax = 0.0f;
    for (const float p : profit) { vmin = std::min(vmin, p); vmax = std::max(vmax, p); }
    const float top = nice_ceil(vmax);
    const float bot = -nice_ceil(-vmin);
    const float span = (top - bot > 0.0f) ? (top - bot) : 1.0f;
    const bool  useK = (std::fabs(top) >= 1000.0f || std::fabs(bot) >= 1000.0f);

    const auto y_of = [&](float v) { return y_bot - (v - bot) / span * (y_bot - y_top); };
    const auto vlabel = [&](float v, char* buf, std::size_t n) {
        if (useK) std::snprintf(buf, n, "%gK", static_cast<double>(v / 1000.0f));
        else      std::snprintf(buf, n, "%g",  static_cast<double>(v));
    };

    // Value gridlines + labels: top, zero, and bottom (when negative).
    auto tick = [&](float v) {
        const float ty = y_of(v);
        dotted_hline(dl, plot_x0, plot_x1, ty, grid_col);
        char buf[24]; vlabel(v, buf, sizeof buf);
        const ImVec2 ts = ImGui::CalcTextSize(buf);
        dl->AddText({plot_x0 - ui::px(6.0f) - ts.x, ty - ts.y * 0.5f}, label_col, buf); // fit-exempt: axis/tick labels inside a gutter measured by the host
    };
    tick(top);
    tick(0.0f);
    if (bot < 0.0f)
        tick(bot);

    // Gold polyline over evenly-spaced points, with a small node at each vertex.
    const int   n  = static_cast<int>(profit.size());
    const float dx = (n > 1) ? (plot_x1 - plot_x0) / static_cast<float>(n - 1) : 0.0f;
    const auto  px = [&](int i) { return plot_x0 + dx * static_cast<float>(i); };
    for (int i = 0; i + 1 < n; ++i)
        dl->AddLine({px(i), y_of(profit[i])}, {px(i + 1), y_of(profit[i + 1])}, line_col, 2.0f);
    for (int i = 0; i < n; ++i)
        dl->AddCircleFilled({px(i), y_of(profit[i])}, 2.5f, line_col);

    // X labels: 1..N under the axis (sparse when the series is long).
    const int stride = (n <= 8) ? 1 : (n + 5) / 6;
    for (int i = 0; i < n; i += stride)
    {
        char buf[8]; std::snprintf(buf, sizeof buf, "%d", i + 1);
        const ImVec2 ts = ImGui::CalcTextSize(buf);
        dl->AddText({px(i) - ts.x * 0.5f, y_bot + ui::px(2.0f)}, label_col, buf); // fit-exempt: axis/tick labels inside a gutter measured by the host
    }
}

// A policy-tier selector (BL-171 UI): a centred label over a `– I II III IV V +`
// row. The active tier is highlighted green; the arrows step it, the numerals select
// it. Returns the tier the press asked for (@p tier when nothing was pressed) — the
// caller decides what a press does (Taxes, BL-1335: a set_tax_tier command; the Wages
// lever retired, Ben 2026-11-20). @p enabled false draws the row disabled (the tier
// shown, no press).
int draw_tier_control(const char* label, int tier, const char* what_it_does, bool enabled = true)
{
    // Scope the button IDs to this control — both tiers draw the same labels
    // ("-"/"I".."V"/"+"), so without a per-control ID they collide (ImGui warns).
    ImGui::PushID(label);
    const float avail = ImGui::GetContentRegionAvail().x;

    // Centred label.
    // BL-1781: a field label - the label face, capitals, mute (STYLE.md § 4).
    ImGui::PushFont(ui::font_label());
    const ImVec2 lts = ImGui::CalcTextSize(ui::chrome::caps(label).c_str());
    ImGui::PopFont();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - lts.x) * 0.5f);
    ui::chrome::label(label);

    // Centred button row: [–] I II III IV V [+].
    const char* nums[] = {"I", "II", "III", "IV", "V"};
    const float bw      = ImGui::GetFrameHeight();
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const int   count   = 7; // '-' + 5 tiers + '+'
    const float total   = count * bw + (count - 1) * spacing;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (avail - total) * 0.5f));

    // BL-177 secondary: the levers were present but their effect unexplained —
    // the tooltip said only "not yet wired", which names the state without ever
    // saying what the lever is FOR. Now it leads with the effect and keeps the
    // honest caveat second.
    const auto note = [what_it_does] {
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            glyph_tooltip("%s", what_it_does);
    };

    int want = tier;
    if (!enabled)
        ImGui::BeginDisabled();
    if (ImGui::Button("-", {bw, bw})) want = std::max(1, tier - 1);
    note();
    for (int t = 1; t <= 5; ++t)
    {
        ImGui::SameLine();
        const bool active = (tier == t);
        if (active)
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(palette::positive));
        if (ImGui::Button(nums[t - 1], {bw, bw})) want = t;
        if (active)
            ImGui::PopStyleColor();
        note();
    }
    ImGui::SameLine();
    if (ImGui::Button("+", {bw, bw})) want = std::min(5, tier + 1);
    note();
    if (!enabled)
        ImGui::EndDisabled();
    ImGui::PopID();
    return want;
}

} // namespace

// Player buildings ranked by estimated net profit per tick, descending. Shared by the
// Budget ledger (current ranking) and app (per-econ-tick snapshots for the rank-change
// column). Buildings the report hasn't yet touched (has_data == false) are skipped.
std::vector<std::pair<entity_id, float>>
rank_player_buildings_by_profit(const world& w, const recipe_registry& reg,
                                const economy_report& report)
{
    std::vector<std::pair<entity_id, float>> out;
    const import_makers_scope import_scope(w, reg); // one walk for every reading below
    for (const auto& [id, b] : w.buildings)
    {
        if (!is_viewer_owned(w, id))
            continue;
        const building_profit p = estimate_building_profit(w, reg, report, id);
        if (!p.has_data)
            continue;
        out.emplace_back(id, p.net());
    }
    std::sort(out.begin(), out.end(),
              [](const auto& a, const auto& b) { return a.second > b.second; });
    return out;
}

void draw_balance_ledger(const world& w, const recipe_registry& reg,
                         const economy_report& report, const player_plot_history& history,
                         const std::unordered_map<entity_id, int>& prior_rank,
                         ui_state& ui, bool& open)
{
    if (!open)
        return;

    // Re-hosted into the shell fold-out column (BL-122); closed via the nav rail.
    if (!ui::foldout_begin("Balance Ledger"))
    {
        ui::foldout_end();
        return;
    }

    // Player-only budget (BL-142): pinned to the player's own books. Rival treasuries
    // stay private per the competitor-visibility rule (BL-068). BL-1406: the books
    // are the player's NATION's once folded (`player_actor`): its name, its buildings.
    const entity_id actor = viewing_seat(w);
    const std::vector<entity_id>* owned = assets_of(w, actor);
    std::string actor_name;
    if (const auto nit = w.nations.find(actor); nit != w.nations.end())
        actor_name = nit->second.name;
    if (owned == nullptr)
    {
        ImGui::TextDisabled("No nation data.");
        ui::foldout_end();
        return;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float content_w = ImGui::GetContentRegionAvail().x;

    // --- Corp name header (centred). ---
    {
        // BL-1781: the title face, capitals (STYLE.md § 4); measured in that face.
        ImGui::PushFont(font_title());
        const ImVec2 ts = ImGui::CalcTextSize(chrome::caps(actor_name.c_str()).c_str());
        ImGui::PopFont();
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (content_w - ts.x) * 0.5f));
        chrome::title(actor_name.c_str(), palette::selection);
    }
    ImGui::Spacing();

    // --- Profit chart: profit per econ tick = income − expenditure, most recent
    // window. Replaces the former itemised cashflow table (Ben's call — too much
    // detail here; it returns in a dedicated breakdown menu later). ---
    std::vector<float> profit;
    {
        const std::size_t n = std::min(history.income.size(), history.expenditure.size());
        const std::size_t window = 12;
        const std::size_t start  = (n > window) ? (n - window) : 0;
        for (std::size_t i = start; i < n; ++i)
            profit.push_back(history.income[i] - history.expenditure[i]);
    }
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float  h = 130.0f;
        ImGui::Dummy({content_w, h});
        draw_profit_chart(dl, p, {p.x + content_w, p.y + h}, profit);
    }
    ImGui::Spacing();

    // --- Policy levers. ---
    // BL-1335 (NATIONS.md § Taxes and Discontent): Taxes is the player's NATION's
    // tax tier — the share of its home firms' income it takes each quarter. The
    // control shows the nation's real tier and a press issues a set_tax_tier
    // command (applied by app::render through apply_corp_command; this ledger
    // holds a const world). Under spectate the seat's nation is scored like any
    // nation, so the row is shown but not pressable. Discontent sits beside it.
    // There is no Wages lever: it retired with BL-155 (Ben, 2026-11-20).
    {
        const entity_id pn  = viewing_nation(w);
        const auto      pit = w.nations.find(pn);
        if (pit != w.nations.end())
        {
            const nation_component& nc = pit->second;
            // TOOLTIP.md § The budget, read off the live dials (economy.lua `tax`), so a
            // retuned rate or pressure cannot leave the words behind. A per-tier row
            // runs one value per tier (Ben, 2026-11-20).
            const tax_params& tp = reg.tax();
            const char* const k_roman[] = {"I", "II", "III", "IV", "V"};
            const float yield = nation_scalar(w, pn, modifier_subject::tax_yield, effect_target{}, 1.0f);
            const float calm  = nation_scalar(w, pn, modifier_subject::discontent, effect_target{}, 1.0f);
            std::string tax_tip = "Takes back a share of the wages you pay:\n";
            std::string mood_tip = "{t} 3 mo:";
            for (int t = 0; t < static_cast<int>(tp.rate.size()) && t < 5; ++t)
            {
                char cell[48];
                std::snprintf(cell, sizeof cell, "%s%s %.0f%%", t ? "  " : "", k_roman[t],
                              static_cast<double>(tp.rate[t] * yield) * 100.0);
                tax_tip += cell;
                const double q = static_cast<double>(tp.pressure[t] * calm) * 3.0 * 100.0; // per 3 months
                if (q > 0.005)       std::snprintf(cell, sizeof cell, "  %s \xe2\x96\xb2%.4g%%", k_roman[t], q);
                else if (q < -0.005) std::snprintf(cell, sizeof cell, "  %s \xe2\x96\xbc%.4g%%", k_roman[t], -q);
                else                 std::snprintf(cell, sizeof cell, "  %s holds", k_roman[t]);
                mood_tip += cell;
            }
            char tail[96];
            std::snprintf(tail, sizeof tail, "\nOver %.0f%%: all output \xe2\x96\xbc, up to %.0f%%.",
                          static_cast<double>(tp.bite_threshold) * 100.0,
                          static_cast<double>(tp.max_penalty) * 100.0);
            mood_tip += tail;
            const int want = draw_tier_control("Taxes", nc.tax_tier, tax_tip.c_str(),
                                               /*enabled=*/!ui.spectating);
            if (want != nc.tax_tier && !ui.spectating)
            {
                corp_command cmd;
                cmd.corp      = viewing_seat(w);
                cmd.as_nation = pn;
                cmd.verb      = corp_verb::set_tax_tier;
                cmd.order     = static_cast<uint32_t>(want);
                ui.pending_order_commands.push_back(cmd);
            }
            // Discontent beside it: the reading, and the cut it is making now.
            const float felt = nation_discontent(w, pn);
            const float pen  = discontent_penalty(felt, reg.tax());
            const ImVec4 col = ImGui::ColorConvertU32ToFloat4(pen > 0.0f ? palette::negative
                                                                          : palette::neutral);
            char dbuf[96];
            if (pen > 0.0f)
                std::snprintf(dbuf, sizeof dbuf, "Discontent %.0f%%  -  output -%.1f%%",
                              static_cast<double>(felt) * 100.0,
                              static_cast<double>(pen) * 100.0);
            else
                std::snprintf(dbuf, sizeof dbuf, "Discontent %.0f%%",
                              static_cast<double>(felt) * 100.0);
            const auto centred = [&](const char* s) {
                const ImVec2 dts = ImGui::CalcTextSize(s);
                ImGui::SetCursorPosX(ImGui::GetCursorPosX()
                                     + std::max(0.0f, (ImGui::GetContentRegionAvail().x - dts.x) * 0.5f));
            };
            centred(dbuf);
            ImGui::TextColored(col, "%s", dbuf);
            if (ImGui::IsItemHovered())
                glyph_tooltip("%s", mood_tip.c_str());
            // BL-1966 (Opinion Polling): where it stands six months on at this tier.
            if (nation_has_mechanic(w, pn, "discontent_forecast"))
            {
                std::snprintf(dbuf, sizeof dbuf, "In 6 months %.0f%%",
                              static_cast<double>(nation_discontent_forecast(w, pn, reg.tax(), 6)) * 100.0);
                centred(dbuf);
                ImGui::TextDisabled("%s", dbuf);
            }
        }
    }
    ImGui::Spacing();

    // --- Laws in force (BL-343; read-only since BL-480). ---
    // A law has an author: enactment is the author nation's act, so the enact
    // checkbox is gone — a corporation does not flip world law from its balance
    // sheet. This listing answers the player's three questions (which laws bind
    // me, whose are they, what do they cost me); the richer browse surface is
    // BL-186's laws ledger, the politics BL-345's relationship axis.
    chrome::section("Laws");
    if (w.laws.empty())
    {
        ImGui::TextDisabled("No laws on the books.");
    }
    else
    {
        for (std::size_t i = 0; i < w.laws.size(); ++i)
        {
            const law& l = w.laws[i];
            ImGui::PushID(static_cast<int>(i));

            const char* author = "Unknown authority";
            if (const auto nit = w.nations.find(l.enacting_nation); nit != w.nations.end())
                author = nit->second.name.c_str();

            ImGui::Text("%s", l.name.c_str());
            ImGui::SameLine();
            if (l.enacted)
                ImGui::TextDisabled("%s law - Cr %.2f / unit",
                                    author, static_cast<double>(l.rate));
            else
                ImGui::TextDisabled("%s law - repealed", author);
            if (ImGui::IsItemHovered())
            {
                ImGui::BeginTooltip();
                ImGui::Text("Cr %.2f per unit of raw output extracted in %s's "
                            "territory, charged on the Levies line of the Finance "
                            "card and paid into that nation's treasury.",
                            static_cast<double>(l.rate), author);
                ImGui::TextDisabled("A law is a modifier over the market, never an "
                                    "override of it - the price you sell at does not move.");
                ImGui::TextDisabled("Enacted by its author nation; only its author "
                                    "can flip it.");
                if (l.conditions.always())
                    ImGui::TextDisabled("Unconditional once enacted.");
                else
                    for (const condition& c : l.conditions.all)
                        ImGui::TextDisabled("Requires: %s",
                                            condition_text(c, resource_name,
                                                           building_type_name).c_str());
                ImGui::EndTooltip();
            }
            ImGui::PopID();
        }
    }
    ImGui::Spacing();

    // --- Assets. ---
    chrome::section("Assets");
    ImGui::Text("Buildings Owned : %d", static_cast<int>(owned->size()));

    // BL-1406: a nation's income is its own state-ledger row (sales onto the shelf).
    float income    = 0.0f;
    if (const auto lit = w.state_ledger.find(actor); lit != w.state_ledger.end())
        income = lit->second.income;
    else if (const auto bit = report.budgets.find(actor); bit != report.budgets.end())
    {
        income    = bit->second.income;
    }
    ImGui::Text("Income: Cr %.0f", static_cast<double>(income));
    ImGui::Text("Cargo Value: Cr %.0f", static_cast<double>(player_cargo_value(w)));
    ImGui::Spacing();

    // --- Top-8 buildings by profit, with rank change vs a year ago (BL-171). Profit
    // is the per-building estimated net (BL-074); the rank-change column compares the
    // current rank to `prior_rank` (the ranking a year - 12 monthly econ ticks - ago, kept by app). ---
    chrome::section("Top buildings by profit");
    const std::vector<std::pair<entity_id, float>> ranking =
        rank_player_buildings_by_profit(w, reg, report);
    if (ranking.empty())
    {
        ImGui::TextDisabled("No buildings reporting yet - run an economy month.");
    }
    else if (ImGui::BeginTable("##bldg_rank", 3,
                 ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp))
    {
        ImGui::TableSetupColumn("Building",   ImGuiTableColumnFlags_WidthStretch, 3.0f);
        ImGui::TableSetupColumn("Profit/mo", ImGuiTableColumnFlags_WidthStretch, 2.0f);
        ImGui::TableSetupColumn("vs yr",       ImGuiTableColumnFlags_WidthStretch, 1.4f);
        chrome::headers_row();

        const int shown = std::min<int>(8, static_cast<int>(ranking.size()));
        for (int i = 0; i < shown; ++i)
        {
            const entity_id id  = ranking[i].first;
            const float     net = ranking[i].second;
            ImGui::TableNextRow();

            // Building label: type + tile coordinate (one building per tile).
            ImGui::TableSetColumnIndex(0);
            const auto bit = w.buildings.find(id);
            if (bit != w.buildings.end())
            {
                const building_component& b = bit->second;
                const auto tit = w.tiles.find(b.tile);
                if (tit != w.tiles.end())
                    ImGui::Text("%s [%d,%d]", building_type_name(b.type),
                                tit->second.grid_x, tit->second.grid_y);
                else
                    ImGui::TextUnformatted(building_type_name(b.type));
            }
            else
            {
                ImGui::TextDisabled("(building)");
            }

            // Profit/tick, coloured by sign.
            ImGui::TableSetColumnIndex(1);
            const ImU32 pc = (net < 0.0f) ? palette::negative
                           : (net > 0.0f) ? palette::positive : palette::neutral;
            {
                const chrome::figure_font fig;
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(pc), "%+.0f", static_cast<double>(net));
            }

            // Rank change vs a year (12 monthly econ ticks) ago: ▲/▼ places moved, "new" if unranked then.
            ImGui::TableSetColumnIndex(2);
            const auto pit = prior_rank.find(id);
            if (pit == prior_rank.end())
            {
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::pinned), "new");
            }
            else
            {
                // ASCII only — the default ImGui font lacks ▲/▼/– glyphs (they render
                // as "?"). "+N" = climbed N places, "-N" = fell N, "=" = unchanged.
                const int delta = pit->second - i; // + = climbed the table
                if (delta > 0)
                    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::positive),
                                       "+%d", delta);
                else if (delta < 0)
                    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative),
                                       "-%d", -delta);
                else
                    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::neutral), "=");
            }
        }
        ImGui::EndTable();
    }

    ui::foldout_end();
}

} // namespace ui
