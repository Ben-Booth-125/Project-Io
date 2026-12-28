#include "construction_panel.hpp"
#include "core/viewer.hpp" // BL-1899: the viewing nation (app-side)
#include "ui_scale.hpp" // BL-1495: px

#include <algorithm>
#include <array>   // the per-tick need row the sim's mirror builds (BL-1342)
#include <cmath>   // std::ceil (construction ETA, BL-095)
#include <limits>  // an importing shelf never binds the rate (MARKETS.md § An empty shelf imports)
#include <string>  // status strings (BL-095)

#include "building_state.hpp"  // classify_building_running - the Idle section reads the one shared verdict
#include "charts.hpp"          // draw_value_bar - the queue row's progress column (BL-1365)
#include "construction_sites.hpp" // the site finder: the building-first lens and ledger (Ben, 2026-10-25)
#include "foldout_column.hpp"  // shell fold-out column host (BL-122) + nav_button (the tab strip)
#include "format.hpp"          // fmt::signed_delta / sign_of - the roster's profit column
#include "hover_card.hpp"      // draw_hover_card - the SHARED hover frame (BL-1365)
#include "icons.hpp"           // the glyph vocabulary the one-line rows read in (BL-1365)
#include "text_fit.hpp"        // fit_text - the name column's elision
#include "chrome_type.hpp"       // BL-1781: titles, table headers, figure cells (STYLE.md § 4)
#include "presentation.hpp"    // building_type_name / extraction_building_name — the shared roster vocabulary
#include "selection_panel.hpp" // the build bar and the two relocated levers
#include "ui_state.hpp"

#include "world/budget_system.hpp"     // building_opex / compute_building_opex, body_mean_habitability (BL-143)
#include "world/import_rule.hpp"      // import_makers_scope: what each body makes (BL-1921)
#include "world/building_profit.hpp"   // estimate_building_profit — the per-building figure the roster sums
#include "world/economy_system.hpp"    // economy_report (BL-143 status column)
#include "world/construction.hpp"      // construction_capex / construction_build_ticks (the progress denominator, BL-1343)
#include "world/market_clearing.hpp"   // market_for_tile (build-rate read, BL-095)
#include "world/placement_rules.hpp"   // is_well_site - the Well's roster name (BL-1198)
#include "world/province.hpp"          // province_of - a building is named by its province (Ben, 2026-11-19)
#include "world/recipe_registry.hpp"
#include "world/nation_tech.hpp"      // recipe_offered - which upgrades research has opened
#include "world/site_quote.hpp"       // quote_for_tile - what an upgrade would make

#include <cstdio>
#include <map>
#include <set>
#include <tuple>
#include <imgui.h>

namespace ui {

// --- THE construction mirror (BL-095 task E; corrected + unified by BL-1342) --
//
// `construction.md` § "Construction is durative and material-gated" is the
// contract: these "mirror run_construction's formula so the panel and the
// Selection front door show the same number". Read it against
// `run_construction` / `site_rate` in src/world/economy_system.cpp — the two
// formulas are meant to be read side by side, which is why this one is here
// ONCE and selection_panel.cpp now calls it rather than keeping its own copy.
//
// The four ways the old mirrors lied (Ben, playtest 2026-10-16: "ETA 2 qtr, but
// no progress for multiple quarters"):
//   1. they read `m->supply[r]`, the per-tick FLOW the clear resets, where the
//      sim draws `m->inventory[r]`, the persistent STOCK;
//   2. they left construction capacity out of the need row, so a
//      capacity-starved build read as on schedule (the capacity draw itself is
//      retired since — Ben, 2026-10-27, BL-1438);
//   3. they ignored the shelf's admission (then the fair-price ceiling; a site
//      buys over it since Ben, 2026-12-10, `construction_admits`) — so a good
//      priced over `reservation_mult x base` read as available when the sim
//      sees nothing there at all;
//   4. they knew nothing of `state_idle`, so an unfunded state site read as
//      building.
// What is still NOT mirrored: BL-1209's pro-rata rationing of a contended shelf
// (see the header's note).
construction_read read_construction(const world& w, const recipe_registry& reg,
                                    building_type type, resource_type target,
                                    std::uint16_t recipe, entity_id tile,
                                    bool state_idle, int days_left)
{
    construction_read out;
    // Ben, 2026-10-24: a site in its last quarter needs that share of a quarter's row.
    const float qf = construction_quarter_fraction(days_left);

    const building_economics& econ = reg.economics(type);
    const float duration = econ.build_duration_ticks;
    if (duration <= 0.0f)
        return out; // instant build — never material-gated (rate 1)

    if (state_idle) // BL-1296: it draws nothing and advances not at all this tick
    {
        out.rate   = 0.0f;
        out.paused = true;
        out.waiting_on_funding = true;
        return out;
    }

    // THE NEED ROW, exactly `row_for`: the material cost of THIS named
    // building (BL-590) spread over its duration. No construction capacity —
    // retired (Ben, 2026-10-27, BL-1438).
    const auto& material_cost_row = reg.resource_build_cost_for(type, target, recipe);
    std::array<float, resource_count> need{};
    for (std::size_t r = 0; r < resource_count; ++r)
        need[r] = material_cost_row[r] / duration * qf;

    const market_component* m = nullptr;
    const entity_id mid = market_for_tile(w, tile);
    if (mid != null_entity)
    {
        const auto mit = w.markets.find(mid);
        if (mit != w.markets.end())
            m = &mit->second;
    }
    out.no_market = (m == nullptr);

    // `admitted_at` / `imports_at` + the inventory read, exactly as the sim's own
    // lambdas. A site buys over the fair-price ceiling (Ben, 2026-12-10; MARKETS.md
    // § Settled), so a stocked good always counts at what the shelf holds; an
    // EMPTY shelf that imports (MARKETS.md § An empty shelf imports) never binds;
    // and a site with no market can draw nothing at all.
    const float res_mult = reg.price_band().reservation_mult;
    const auto admitted  = [&](std::size_t r) {
        return m != nullptr && construction_admits(*m, r, res_mult);
    };
    const auto avail_of = [&](std::size_t r) {
        if (m != nullptr && shelf_imports(w, reg, *m, r))
            return std::numeric_limits<float>::max();
        return admitted(r) ? std::max(0.0f, m->inventory[r]) : 0.0f;
    };

    const float max_stretch = reg.construction().max_stretch;
    const float pause_below = (max_stretch > 1.0f) ? (1.0f / max_stretch) : 0.0f;

    // `site_rate`: the scarcest MATERIAL sets the rate and can pause the build.
    float rate     = 1.0f;
    float worst    = 1.0f; // the lowest coverage seen, for the binding good
    bool  have_bad = false;
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        if (!(need[r] > 0.0f))
            continue;
        const float cov = avail_of(r) / need[r];
        out.short_of[r] = (cov < 1.0f); // the draw's own test, per good (Ben, 2026-10-26)
        rate = std::min(rate, cov);
        if (cov < worst || !have_bad)
        {
            if (cov < 1.0f)
            {
                worst                 = cov;
                have_bad              = true;
                out.has_binding       = true;
                out.binding           = static_cast<resource_type>(r);
            }
        }
    }
    rate = std::clamp(rate, 0.0f, 1.0f);
    if (rate < pause_below)
        rate = 0.0f; // paused: even the max-stretched rate can't be supplied

    out.rate   = rate;
    out.paused = (rate <= 0.0f);
    return out;
}

float construction_rate(const world& w, const recipe_registry& reg,
                        building_type type, resource_type target, std::uint16_t recipe,
                        entity_id tile)
{
    return read_construction(w, reg, type, target, recipe, tile).rate;
}

// Compact month-count label; a Tick is a month, so 12 make a year (BL-1642).
//
// The DISPLAY word is "mo" (BL-1642; was "qtr"), not "tick" (NR-002, Ben 2026-08-01): Tick is the internal
// term for the economy step and reads as engineering to a player. It is also the less
// accurate of the two here — the step is literally a calendar quarter, which is why this
// function could already gloss it in years.
std::string ticks_label(int ticks)
{
    // BL-1642 (Ben, 2026-11-11): the tick is a month, and the display word is "mo".
    std::string s = std::to_string(ticks) + " mo";
    if (ticks >= k_econ_ticks_per_year)
        s += " (~" + std::to_string(ticks / k_econ_ticks_per_year) + " yr)";
    return s;
}

// Construction is measured in DAYS (Ben, 2026-10-24; PRODUCTION.md § Construction is
// measured in days): a building finishes between quarters, so its readout counts days.
std::string days_label(int days)
{
    return std::to_string(days) + (days == 1 ? " day" : " days");
}

int construction_eta_days(const construction_read& rd, int days_left)
{
    if (rd.rate <= 0.0f)
        return -1; // a paused build has no honest ETA
    if (rd.rate >= 1.0f)
        return days_left;
    return static_cast<int>(std::ceil(static_cast<float>(days_left) / rd.rate));
}

std::string construction_blocker_phrase(const construction_read& rd)
{
    if (rd.waiting_on_funding)
        return "unfunded";
    if (!rd.has_binding)
        return rd.no_market ? "no market" : std::string();
    return "no " + std::string(resource_name(rd.binding));
}

// The stall's reason clause, authored ONCE (BL-1365). `construction_status`
// below says "Paused - <clause>" about a site; the build door's hover card says
// "Will stall - <clause>" about a candidate. Two tenses, one set of words.
std::string construction_stall_reason(const construction_read& rd)
{
    const std::string good = rd.has_binding ? resource_name(rd.binding) : std::string();
    if (rd.waiting_on_funding)
        return "its treasury could not fund it this month";
    // No ceiling clause: a site buys over the fair-price ceiling (Ben, 2026-12-10).
    if (rd.has_binding)
        return "no " + good + " at the market";
    if (rd.no_market)
        return "no market supplies this tile";
    return "market can't supply materials";
}

// The status line — a stall NAMES the good holding it (BL-1342), because "Paused"
// alone tells a player nothing they can act on.
std::string construction_status(const construction_read& rd, int days_left)
{
    const std::string good = rd.has_binding ? resource_name(rd.binding) : std::string();
    if (rd.waiting_on_funding || rd.paused)
        return "Paused - " + construction_stall_reason(rd);
    const int eta = construction_eta_days(rd, days_left);
    if (rd.rate >= 1.0f)
        return "Building... ~" + days_label(eta);
    if (rd.has_binding)
        return "Building... ~" + days_label(eta) + " (short of " + good + ")";
    return "Building... ~" + days_label(eta) + " (materials scarce)";
}

// Colour for an analog build status: red paused, amber scarce, green on-schedule.
ImVec4 construction_rate_colour(float rate)
{
    return (rate <= 0.0f) ? ImVec4{0.90f, 0.55f, 0.55f, 1.0f}   // paused
         : (rate < 1.0f)  ? ImVec4{0.85f, 0.75f, 0.45f, 1.0f}   // materials scarce
                          : ImVec4{0.55f, 0.80f, 0.55f, 1.0f};  // on schedule
}

ImVec4 construction_status_colour(const construction_read& rd)
{
    return construction_rate_colour(rd.rate);
}

// --- The one-line GRID row and its hover card (BL-1365) ----------------------
// construction.md § "One line a row, and the words live in the hover" / § "The
// line is a grid, not a sentence". One metric and one card frame, shared by all
// four construction surfaces, so "the same treatment" is literally the same code
// rather than four surfaces that merely resemble each other.

float construction_row_height()
{
    // TWO lines, since BL-1371 (construction.md § "A row is two lines tall, and
    // text wraps rather than truncating"; Ben, 2026-10-17: *"we are going to have
    // to use two row spaces for each building, this is so that text can wrap to
    // the second row. Many rows truncate the text"*). The columns and their widths
    // are unchanged — what the second line buys is the stretch NAME column, which
    // resolves to ~70 px at the fold-out's narrowest and was eliding most names.
    //
    // A row that needs only one line still occupies two, so the grid stays a
    // grid: this is a BUDGET, not a measurement of the text in hand.
    return ImGui::GetTextLineHeight() * static_cast<float>(construction_grid::lines)
         + ImGui::GetStyle().CellPadding.y * 2.0f;
}

int construction_grid_text(const char* site, const char* text, float max_w, bool disabled,
                           bool* elided)
{
    return fit_wrapped_text(text_box::table_cell, site, text, max_w,
                            construction_grid::lines, disabled, elided);
}

void construction_grid_bar(ImDrawList* dl, ImVec2 mn, ImVec2 mx, float frac, ImU32 colour)
{
    dl->AddRectFilled(mn, mx, ui::style::rule, 2.0f); // track (BL-1781: chrome token)
    const float w    = mx.x - mn.x;
    const float fill = std::min(std::max(w * std::clamp(frac, 0.0f, 1.0f), 2.0f), std::max(w, 0.0f));
    if (w > 0.0f)
        dl->AddRectFilled(mn, {mn.x + fill, mx.y}, colour, 2.0f);
}

bool construction_row_hovered(ImVec2 mn, ImVec2 mx)
{
    return ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_NoPopupHierarchy) // not through an open list
        && ImGui::IsMouseHoveringRect(mn, mx, /*clip=*/false);
}

void construction_row_card(const char* title, const std::function<void()>& content,
                           const char* title_figure, ImU32 figure_ink)
{
    // The SHARED primitive (TOOLTIP.md § The frame), not a bespoke tooltip: one
    // frame, one max width, one position rule, so a ledger row's read looks like
    // every other read in the game. `NoInputs` keeps it out of the hit-test, so
    // the card cannot cover the Build press it is describing.
    draw_hover_card(ImGui::GetMousePos(), [&]() {
        if (title != nullptr && title[0] != '\0')
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s", title);
        if (title_figure != nullptr && title_figure[0] != '\0')
        {
            ImGui::SameLine();
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(figure_ink), "%s", title_figure);
        }
        content();
    });
}

// --- Per-column explainers (BL-1368) ----------------------------------------
// construction.md § "Each element explains itself, and only itself". One cell,
// one subject, one or two sentences. The hit-test is a rect per cell so the Build
// press keeps its click (the same reason the row hit-test was a rect).

grid_explainer construction_cell(const char* key, ImVec2 cursor, float w, std::string text,
                                 ImU32 ink)
{
    const float py = ImGui::GetStyle().CellPadding.y;
    grid_explainer e;
    e.key  = key;
    // The cell is the WHOLE row's height (BL-1371: two text lines), not one
    // line of it — a column's explainer answers for the column, so pointing at
    // the blank half of a one-line row must still reach it.
    e.mn   = {cursor.x - construction_grid::pad, cursor.y - py};
    e.mx   = {cursor.x + w + construction_grid::pad,
              cursor.y - py + construction_row_height()};
    e.text = std::move(text);
    e.ink  = ink;
    return e;
}

int construction_column_card(const char* title, const std::vector<grid_explainer>& cells)
{
    for (std::size_t i = 0; i < cells.size(); ++i)
    {
        const grid_explainer& c = cells[i];
        if (c.text.empty() || !construction_row_hovered(c.mn, c.mx))
            continue;
        construction_row_card(title, [&]() {
            ImGui::PushTextWrapPos(0.0f);
            if (c.ink != 0)
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(c.ink), "%s", c.text.c_str());
            else
                ImGui::TextDisabled("%s", c.text.c_str());
            ImGui::PopTextWrapPos();
            if (c.body)
                c.body();
        }, c.title_figure.c_str(), c.title_ink);
        return static_cast<int>(i);
    }
    return -1;
}

std::string construction_cells_text(const std::vector<grid_explainer>& cells)
{
    std::string out;
    for (const grid_explainer& c : cells)
    {
        if (c.text.empty())
            continue;
        if (!out.empty())
            out += '\n';
        out += c.text;
    }
    return out;
}

bool construction_begin_build_grid(const char* id)
{
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg
                                    | ImGuiTableFlags_NoPadInnerX
                                    | ImGuiTableFlags_SizingFixedFit;
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding,
                        {construction_grid::pad, ImGui::GetStyle().CellPadding.y});
    if (!ImGui::BeginTable(id, 8, flags))
    {
        ImGui::PopStyleVar();
        return false;
    }
    ImGui::TableSetupColumn("##glyph", ImGuiTableColumnFlags_WidthFixed, construction_grid::glyph);
    ImGui::TableSetupColumn("##name",  ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn("##cost",  ImGuiTableColumnFlags_WidthFixed, construction_grid::cost);
    ImGui::TableSetupColumn("##makes", ImGuiTableColumnFlags_WidthFixed, construction_grid::makes);
    ImGui::TableSetupColumn("##stack", ImGuiTableColumnFlags_WidthFixed, construction_grid::stack);
    ImGui::TableSetupColumn("##state", ImGuiTableColumnFlags_WidthFixed, construction_grid::state);
    ImGui::TableSetupColumn("##bar",   ImGuiTableColumnFlags_WidthFixed, construction_grid::bar);
    ImGui::TableSetupColumn("##act",   ImGuiTableColumnFlags_WidthFixed, construction_grid::act);
    return true;
}

void construction_end_grid()
{
    ImGui::EndTable();
    ImGui::PopStyleVar();
}

float construction_progress_fraction(const world& w, const recipe_registry& reg,
                                     const building_component& b)
{
    // DAYS DONE OVER DAYS TOTAL (Ben, 2026-10-26: the progress circle shows "days
    // done / total"). The bar used to be the CREDIT fraction, construction_paid over
    // the capex, which opened at the flat cost's share the day a site was placed and
    // wobbled with every price move; every progress reading - the queue's bar, the
    // site card's, the map's circle - is now the one days ratio
    // `read_construction_site` computes.
    const int left  = construction_days_left(b);
    const int total = std::max(left, construction_build_days(w, reg, b.tile, b.type, b.target_resource));
    if (total <= 0)
        return 0.0f;
    return std::clamp(static_cast<float>(total - left) / static_cast<float>(total), 0.0f, 1.0f);
}

// --- THE SITE CARD (Ben, 2026-10-26) -----------------------------------------
// "Over every building under construction's tile, draw a circle showing build
// progress (days done / total). Hovering that circle, or the site's row in the
// Construction queue, shows the materials needed to build: each material's amount
// still to draw, and an exclamation mark beside any good the market is running
// short of." The shortage test is the draw's own (`construction_read::short_of`);
// the amounts are `run_construction`'s `row_for` (economy_system.cpp) for the days
// left plus the days built and not yet drawn, each with the site market's posted
// price now - what the draw pays for it, in arrears at the tick (Ben, 2026-10-26:
// costs depend on market prices).
construction_site_reading read_construction_site(const world& w, const recipe_registry& reg,
                                                 const building_component& b)
{
    construction_site_reading out;
    out.days_left  = construction_days_left(b);
    out.days_total = std::max(out.days_left,
                              construction_build_days(w, reg, b.tile, b.type, b.target_resource));
    out.days_done  = std::max(0, out.days_total - out.days_left);
    out.frac       = out.days_total > 0
                         ? std::clamp(static_cast<float>(out.days_done) / static_cast<float>(out.days_total),
                                      0.0f, 1.0f)
                         : 0.0f;
    out.rd = read_construction(w, reg, b.type, b.target_resource, b.recipe, b.tile, b.state_idle,
                               out.days_left);

    const float duration = reg.economics(b.type).build_duration_ticks;
    if (duration <= 0.0f)
        return out;
    // The share of a quarter's row still to draw: the days of work left, and the
    // milli-days already built whose materials the shelf has not yet given.
    const float q     = static_cast<float>(k_construction_quarter_days);
    const float share = (static_cast<float>(std::max(0, out.days_left))
                         + static_cast<float>(std::max(0, b.build_arrears_milli)) / 1000.0f) / q;
    const auto  cost_row   = reg.site_build_cost(b); // at its trade-in's share
    const market_component* m = nullptr;
    if (const entity_id mid = market_for_tile(w, b.tile); mid != null_entity)
        if (const auto mit = w.markets.find(mid); mit != w.markets.end())
            m = &mit->second;
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        const float left = cost_row[r] / duration * share;
        if (!(left > 0.0f))
            continue;
        construction_material cm{static_cast<resource_type>(r), left, out.rd.short_of[r]};
        if (m != nullptr)
        {
            cm.price  = m->price[r] > 0.0f ? m->price[r] : m->base_price[r];
            cm.priced = cm.price > 0.0f;
        }
        out.materials.push_back(cm);
    }
    return out;
}

std::string draw_construction_site_card_body(const construction_site_reading& rd)
{
    // The shared card is 200 px wide (hover_card.cpp), so every line that can run
    // long WRAPS, and the "!" sits in a fixed slot at the START of a material's
    // line - beside the good, never pushed past the card's edge by a long name.
    std::string text;
    char line[160];
    ImGui::PushTextWrapPos(0.0f);
    std::snprintf(line, sizeof line, "Day %d of %d built (%.0f%%)", rd.days_done, rd.days_total,
                  static_cast<double>(rd.frac * 100.0f));
    ImGui::TextUnformatted(line);
    text += line;

    const std::string status = construction_status(rd.rd, rd.days_left);
    ImGui::PushStyleColor(ImGuiCol_Text, construction_status_colour(rd.rd));
    ImGui::TextUnformatted(status.c_str());
    ImGui::PopStyleColor();
    text += "\n" + status;

    if (rd.materials.empty())
    {
        ImGui::TextDisabled("Nothing left to draw.");
        ImGui::PopTextWrapPos();
        text += "\nNothing left to draw.";
        return text;
    }
    ImGui::TextDisabled("Still to draw:");
    text += "\nStill to draw:";
    ImDrawList* dl      = ImGui::GetWindowDrawList();
    const float  lh     = ImGui::GetTextLineHeight();
    const ImU32  warn   = palette::site_no_logistics;
    const float  bang_w = ImGui::CalcTextSize("!").x + ui::px(3.0f);
    bool any_short      = false;
    for (const construction_material& m : rd.materials)
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        if (m.short_now)
        {
            any_short = true;
            dl->AddText(p, warn, "!");
        }
        icons::resource(dl, {p.x + bang_w + lh * 0.5f, p.y + lh * 0.5f}, lh * 0.38f, m.good);
        ImGui::Dummy({bang_w + lh, lh});
        ImGui::SameLine();
        if (m.priced)
            std::snprintf(line, sizeof line, "%s %s @ %s cr",
                          fmt::abbreviate(static_cast<double>(m.left)).c_str(), resource_name(m.good),
                          fmt::abbreviate(static_cast<double>(m.price)).c_str());
        else
            std::snprintf(line, sizeof line, "%s %s (unpriced)",
                          fmt::abbreviate(static_cast<double>(m.left)).c_str(), resource_name(m.good));
        ImGui::TextUnformatted(line);
        text += "\n";
        if (m.short_now)
            text += "! ";
        text += line;
    }
    if (any_short)
    {
        const char* foot = "! the market holds less than this month's draw needs.";
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(warn));
        ImGui::TextUnformatted(foot);
        ImGui::PopStyleColor();
        text += "\n";
        text += foot;
    }
    ImGui::PopTextWrapPos();
    return text;
}

void construction_site_card(const world& w, const recipe_registry& reg, entity_id id, ui_state& ui)
{
    const auto bit = w.buildings.find(id);
    if (bit == w.buildings.end())
        return;
    const construction_site_reading rd = read_construction_site(w, reg, bit->second);
    const std::string title = building_group_name(w, reg, bit->second);
    std::string text;
    construction_row_card(title.c_str(), [&]() {
        text = draw_construction_site_card_body(rd);
        // THE QUEUE BEHIND THIS SITE (Ben, 2026-11-25: "when hovering a progress bar for
        // building a building, we should see the queue as well"): the tile's orders waiting
        // on it, in the order they will start (PRODUCTION.md § The build queue), each with
        // the credits it holds. The player's own sites only: a rival's orders are private.
        if (!is_viewer_owned(w, id))
            return;
        int n = 0;
        for (const world::queued_build& q : w.build_queue)
        {
            if (q.tile != bit->second.tile)
                continue;
            if (n++ == 0)
            {
                ImGui::Separator();
                ImGui::TextUnformatted("Queued on this tile");
                text += "\nQueued on this tile";
            }
            const recipe* r = q.recipe != no_recipe ? reg.get_recipe(q.recipe) : nullptr;
            const std::string name = r != nullptr ? r->display_name : std::string(building_type_name(q.type));
            char line[160];
            std::snprintf(line, sizeof line, "%d. %s  (%s held)", n, name.c_str(),
                          fmt::credits(q.escrow).c_str());
            ImGui::TextDisabled("%s", line);
            text += "\n";
            text += line;
        }
        if (n == 0)
        {
            ImGui::TextDisabled("Nothing queued on this tile.");
            text += "\nNothing queued on this tile.";
        }
    });
    ui.construction_ui.site_card_for  = id;
    ui.construction_ui.site_card_text = title + "\n" + text;
    ui.construction_ui.site_card_frame = ImGui::GetFrameCount();
}

namespace {

// --- Estimated quarterly cost of in-progress construction (BL-143) ----------
// Sums compute_building_opex's maintenance + wages (budget_system.hpp — the
// same formula the live budget loop and building_profit use, so no drift)
// over every player building still under construction. One economy tick is
// one month (k_econ_ticks_per_year = 12, BL-1642), so a single tick's opex *is* the
// per-month figure — no further scaling needed.
float estimated_quarterly_construction_cost(const world& w, const recipe_registry& reg)
{
    float total = 0.0f;
    for (const auto& [id, b] : w.buildings)
    {
        if (b.ticks_remaining <= 0)
            continue; // completed — not "in progress"
        if (!is_viewer_owned(w, id))
            continue;

        const entity_id body = (w.tiles.count(b.tile) != 0) ? w.tiles.at(b.tile).body : null_entity;
        const float mean_hab = (body != null_entity) ? body_mean_habitability(w, body) : 1.0f;
        const building_opex opex = compute_building_opex(b, reg, 1.0f, mean_hab);
        total += opex.maintenance + opex.wages;
    }
    return total;
}

// --- Queue overview table ----------------------------------------------------
// WHAT IS IN FLIGHT, read from the buildings themselves (BL-1343). Ben, playtest
// 2026-10-16: "the construction queue is showing 'No active construction', when
// there are multiple buildings being constructed". It did, because the table was
// dead behind a hard-coded `any_items = false` while it waited on a
// `w.construction_queue` that does not exist and is not needed: a building with
// `ticks_remaining > 0` IS the queue item, and `estimated_quarterly_construction_cost`
// above was already walking exactly that set to price the header.
//
// One row per player building under construction, NEAREST DONE FIRST (progress
// descending, entity id breaking ties so an unordered `world::buildings` cannot
// vary what a player or a check sees) — "what lands next" is what a player asks a
// queue. The Progress cell keeps the authored colour bands: dim (<25 %) /
// mid (25-75 %) / high (>75 %).
//
// FOUR columns, not the five the dead header declared: the fold-out column is
// ~380 px and Body never fitted beside the name, the progress, the ETA and the
// cost. The body and the tile ride the row's hover instead, with the stall reason.
// THE QUEUED ORDERS (Ben, 2026-11-25; PRODUCTION.md § The build queue): the player's
// orders waiting behind a tile's site, in the order they start, each with its held cost and
// a cancel. Shown here only (Ben: "Construction queue only"). Returns the rows drawn.
static int draw_queued_orders(const world& w, const recipe_registry& reg, ui_state& ui)
{
    const entity_id actor = viewing_seat(w);
    int drawn = 0;
    for (std::size_t i = 0; i < w.build_queue.size(); ++i)
    {
        const world::queued_build& q = w.build_queue[i];
        if (q.nation != actor)
            continue;
        if (drawn == 0)
            ImGui::TextDisabled("Waiting for a site to finish:");
        ++drawn;
        building_component probe;
        probe.tile            = q.tile;
        probe.type            = q.type;
        probe.target_resource = q.target;
        probe.recipe          = q.recipe;
        std::string where;
        if (const auto tit = w.tiles.find(q.tile); tit != w.tiles.end())
            where = province_display_name(w, w.provinces.province_of(q.tile));
        ImGui::PushID(static_cast<int>(i));
        const float x_w = ImGui::GetFrameHeight();
        if (ImGui::Button("x##cancel_queued", {x_w, x_w}))
        {
            ui.construction.pending_cancel_queued = static_cast<int>(i);
            ui.construction.last_message.clear();
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Cancel this order. Its held cost, %s, returns to the treasury.",
                              fmt::credits(static_cast<double>(q.escrow)).c_str());
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s",
                           building_group_name(w, reg, probe).c_str());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Queued%s%s. It starts when the site building there completes;\n"
                              "%s of its cost is held, the rest is paid as it builds.",
                              where.empty() ? "" : " at ", where.c_str(),
                              fmt::credits(static_cast<double>(q.escrow)).c_str());
        ImGui::PopID();
    }
    return drawn;
}

void draw_queue_section(const world& w, const recipe_registry& reg, ui_state& ui)
{
    // COLLAPSIBLE, and collapsed by default: the queue is empty most of the time,
    // and an empty queue that owns the surface is the empty room BL-176 diagnosed.
    // Closed it costs one line, and the build bar below it is what the player meets.
    // A CollapsingHeader is a toggle by construction, so the standing Toggle rule is
    // satisfied without a second control. Its open state is held in ui_state rather
    // than ImGui's own storage so it is stable and drivable by a check; the label
    // carries a `###` id so the live cost figure cannot churn the widget's identity.
    ImGui::SetNextItemOpen(ui.construction.queue_open, ImGuiCond_Always);

    const float est_cost = estimated_quarterly_construction_cost(w, reg);
    char hdr[96];
    std::snprintf(hdr, sizeof hdr, "Queue - %.0f cr / mo###queue_section",
                  static_cast<double>(est_cost));
    const bool open = ImGui::CollapsingHeader(hdr);
    if (open != ui.construction.queue_open)
        ui.construction.queue_open = open;
    ui.construction_ui.queue_rows.clear(); // published per frame; a shut queue has none
    ui.construction_ui.row_h  = construction_row_height();
    ui.construction_ui.line_h = ImGui::GetTextLineHeight();
    if (!open)
        return;

    struct queue_row
    {
        entity_id         id = null_entity;
        std::string       name;
        std::string       where;           ///< "Province, Body" — the hover.
        float             progress  = 0.0f; ///< construction_paid / capex.
        float             cost_left = 0.0f;
        construction_read rd;
        int               days_left = 0; ///< Days of work left (Ben, 2026-10-24).
        // BL-1365: the row reads in glyphs, so it needs what the glyph and the
        // pip key on as well as the words.
        building_type type  = building_type::none;
        resource_type ident = resource_type::iron_ore; ///< The glyph's identity (§ 1c).
        bool          makes = false;                   ///< Does it make a good at all?
        resource_type good  = resource_type::iron_ore; ///< That good — the pip.
    };
    std::vector<queue_row> rows;
    for (const auto& [id, b] : w.buildings)
    {
        if (b.ticks_remaining <= 0 || !is_viewer_owned(w, id))
            continue;
        queue_row row;
        row.id         = id;
        // The row names the kind only (Ben, 2026-11-20: no place in the queue); the
        // province stays in the hover.
        row.name       = building_group_name(w, reg, b);
        row.progress   = construction_progress_fraction(w, reg, b);
        row.days_left  = construction_days_left(b);
        row.rd         = read_construction(w, reg, b.type, b.target_resource, b.recipe, b.tile,
                                           b.state_idle, row.days_left);
        const float capex = site_capex(w, reg, b); // its own price, its trade-in's share
        row.cost_left     = std::max(0.0f, capex - b.construction_paid);
        row.type          = b.type;
        if (b.type == building_type::extraction_site)
        {
            row.makes = true;
            row.good  = b.target_resource;
        }
        else if (b.type == building_type::processing_facility)
            if (const recipe* rc = reg.get_recipe(b.recipe); rc != nullptr)
            {
                row.makes = true;
                row.good  = primary_output_resource(*rc);
            }
        // ICONS.md § 1c: the named-building shape keys on what the site works or
        // makes, so the glyph matches the name the row carries.
        row.ident = row.makes ? row.good : b.target_resource;
        if (const auto tit = w.tiles.find(b.tile); tit != w.tiles.end())
        {
            // BL-1708: the place is the province's name, never a grid position.
            const auto bod = w.bodies.find(tit->second.body);
            row.where = province_display_name(w, w.provinces.province_of(b.tile))
                      + ", " + (bod != w.bodies.end() ? bod->second.name : std::string("off map"));
        }
        rows.push_back(std::move(row));
    }
    std::sort(rows.begin(), rows.end(), [](const queue_row& a, const queue_row& b) {
        if (a.progress != b.progress)
            return a.progress > b.progress; // nearest done first
        return a.id < b.id;                 // total order, so the walk is reproducible
    });

    if (rows.empty())
    {
        if (draw_queued_orders(w, reg, ui) == 0)
            ImGui::TextDisabled("No active construction.");
        return;
    }

    // SIX FIXED COLUMNS (BL-1365), one line a row. The widths are
    // `construction_grid`'s, shared with the build list below, so the glyph, the
    // bar, the quarters, the cost and the state mark land in the same place on
    // both surfaces — the alignment IS the compaction (construction.md § The line
    // is a grid, not a sentence). `BordersInnerV` is gone: at these widths the
    // rules cost ~7 px of name column and the alignment already separates the
    // columns.
    constexpr ImGuiTableFlags table_flags =
        ImGuiTableFlags_BordersOuter |
        ImGuiTableFlags_RowBg |
        ImGuiTableFlags_NoPadInnerX |
        ImGuiTableFlags_SizingFixedFit;

    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding,
                        {construction_grid::pad, ImGui::GetStyle().CellPadding.y});
    if (!ImGui::BeginTable("##construction_queue", 6, table_flags))
    {
        ImGui::PopStyleVar();
        return;
    }

    ImGui::TableSetupColumn("##glyph", ImGuiTableColumnFlags_WidthFixed, construction_grid::glyph);
    ImGui::TableSetupColumn("Building", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    // "Done", not "Progress": measured at 1720x1080 the column is ~46 px and
    // elided the longer header to "Progre...", which is a header that has stopped
    // naming its column. The cell is now a BAR carrying its own percentage, the
    // authored 25/75 % colour bands moving from the cell background onto the fill.
    ImGui::TableSetupColumn("Done",  ImGuiTableColumnFlags_WidthFixed, construction_grid::bar);
    // Days is MEASURED (Ben, 2026-10-26: no header elides): a stalled build counts
    // four-digit days, and at the grid's 32 px "1750" ran into the Cost column and
    // the header read "Da...". The column is the wider of the grid's budget, its
    // header and a four-digit count.
    const float days_w = std::ceil(std::max({float(construction_grid::eta),
                                             ImGui::CalcTextSize("Days").x,
                                             ImGui::CalcTextSize("8888").x})) + ui::px(2.0f);
    ImGui::TableSetupColumn("Days",  ImGuiTableColumnFlags_WidthFixed, days_w);
    ImGui::TableSetupColumn("Cost",  ImGuiTableColumnFlags_WidthFixed, construction_grid::cost);
    ImGui::TableSetupColumn("##state", ImGuiTableColumnFlags_WidthFixed, construction_grid::state);
    chrome::headers_row();

    const float row_h = construction_row_height();
    ImDrawList* dl    = ImGui::GetWindowDrawList();
    for (const queue_row& row : rows)
    {
        ImGui::TableNextRow(ImGuiTableRowFlags_None, row_h);
        ImGui::TableSetColumnIndex(0);
        const float  line_h = ImGui::GetTextLineHeight();
        const ImVec2 gp     = ImGui::GetCursorScreenPos();
        icons::building(dl, {gp.x + construction_grid::glyph * 0.5f, gp.y + line_h * 0.5f},
                        construction_grid::glyph * 0.5f, row.type, row.ident,
                        IM_COL32(150, 235, 160, 255));
        ImGui::Dummy({construction_grid::glyph, line_h});

        // BL-1368: one explainer per COLUMN, collected as the row draws and
        // hit-tested after it — the row-wide card said all six at once.
        std::vector<grid_explainer> cells;

        ImGui::TableSetColumnIndex(1);
        const float name_w = std::max(ui::px(16.0f), ImGui::GetContentRegionAvail().x);
        ImGui::PushID(static_cast<int>(row.id));
        // Pressing a row SELECTS the building — the same navigation the group
        // member rows below offer, and it decides nothing for the player.
        if (ImGui::Selectable("##qrow", ui.selected_entity == row.id,
                              ImGuiSelectableFlags_SpanAllColumns))
            ui.selected_entity = row.id;
        const bool hovered = ImGui::IsItemHovered();
        // Drawn over the Selectable rather than as its label, so the name can be
        // ELIDED to its column instead of pushing the columns right.
        ImGui::SameLine(0.0f, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, palette::selection);
        // BL-1371: the name WRAPS into the row's second line rather than eliding.
        bool      name_elided = false;
        const int name_lines  = construction_grid_text("construction.queue.name",
                                                       row.name.c_str(), name_w,
                                                       /*disabled=*/false, &name_elided);
        ImGui::PopStyleColor();
        ImGui::PopID();
        // The glyph and the name are one subject: WHICH site this is, where it
        // stands, and that the row is a press. The glyph's identity keys on what
        // the site will make (ICONS.md § 1c), so that belongs here too.
        cells.push_back(construction_cell(
            "name", gp, construction_grid::glyph + construction_grid::pad * 2.0f + name_w,
            (row.where.empty() ? std::string("Off the map") : "Stands at " + row.where) + ". "
                + (row.makes ? std::string("Will make ") + resource_name(row.good) + ". "
                             : std::string())
                + "Press the row to select it; point at it for what it still has to draw."));

        ImGui::TableSetColumnIndex(2);
        // The authored bands, now the bar's FILL colour: dim (<25 %) / mid
        // (25-75 %) / high (>75 %).
        const ImU32 band = (row.progress < 0.25f) ? IM_COL32(120, 120, 120, 255)
                         : (row.progress < 0.75f) ? IM_COL32(200, 180, 0, 255)
                                                  : IM_COL32(0, 180, 95, 255);
        {
            const ImVec2 bp = ImGui::GetCursorScreenPos();
            construction_grid_bar(dl, {bp.x, bp.y + ui::px(3.0f)},
                                  {bp.x + construction_grid::bar, bp.y + line_h - ui::px(3.0f)},
                                  row.progress, band);
            ImGui::Dummy({construction_grid::bar, line_h});
            char buf[200];
            std::snprintf(buf, sizeof buf,
                          "%.0f%% built - the days of work done against the days the whole "
                          "build takes.", static_cast<double>(row.progress * 100.0f));
            cells.push_back(construction_cell("bar", bp, construction_grid::bar, buf, band));
        }

        ImGui::TableSetColumnIndex(3);
        // The ETA the status line gives, not the raw tick count: a stretched build
        // takes longer than its ticks say, and a paused one has no honest ETA — so
        // a paused row prints an em dash and leaves the saying-why to the card.
        const ImVec2 ep  = ImGui::GetCursorScreenPos();
        const int    eta = construction_eta_days(row.rd, row.days_left);
        {
            const chrome::figure_font fig; // BL-1781: a numeric column
            if (eta < 0)
                ImGui::TextColored(construction_status_colour(row.rd), "\xe2\x80\x94");
            else
                ImGui::TextColored(construction_status_colour(row.rd), "%d", eta);
        }
        {
            // The days column explains the COUNT, and an em dash is a reading
            // too: a paused build has no honest ETA, which is why the cell is blank
            // rather than optimistic. WHY it is paused is the state mark's.
            char buf[220];
            if (eta < 0)
                std::snprintf(buf, sizeof buf,
                              "No honest estimate while it is paused, so the column shows a dash.");
            else
                std::snprintf(buf, sizeof buf,
                              "About %s left at the rate it is building now.",
                              days_label(eta).c_str());
            cells.push_back(construction_cell("eta", ep, days_w, buf,
                                              ImGui::ColorConvertFloat4ToU32(
                                                  construction_status_colour(row.rd))));
        }

        ImGui::TableSetColumnIndex(4);
        const ImVec2 cp = ImGui::GetCursorScreenPos();
        {
            const chrome::figure_font fig; // BL-1781: a numeric column
            ImGui::TextDisabled("%s", fmt::abbreviate(static_cast<double>(row.cost_left)).c_str());
        }
        {
            char buf[200];
            std::snprintf(buf, sizeof buf,
                          "%.0f cr still to pay: the materials it has left to buy, at the "
                          "market's posted prices. Its build cost was paid when it was placed.",
                          static_cast<double>(row.cost_left));
            cells.push_back(construction_cell("cost", cp, construction_grid::cost, buf));
        }

        ImGui::TableSetColumnIndex(5);
        // THE STATE MARK — `icons::value_mark`, the vocabulary's single filled dot
        // (ICONS.md § 1): quiet grey while the build is on schedule, amber while it
        // is stretching, red while it is stalled. Colour is the ordered channel
        // here, which is what the catalogue asks of an ordered axis.
        {
            const ImVec2 sp = ImGui::GetCursorScreenPos();
            const ImU32  c  = (row.rd.rate >= 1.0f)
                                 ? IM_COL32(110, 116, 128, 255)
                                 : ImGui::ColorConvertFloat4ToU32(construction_status_colour(row.rd));
            icons::value_mark(dl, {sp.x + construction_grid::state * 0.5f, sp.y + line_h * 0.5f},
                              3.0f, c);
            ImGui::Dummy({construction_grid::state, line_h});
            // THE MARK NAMES THE GOOD. `construction_status` is the single author
            // of that clause (through `construction_stall_reason`), so this
            // explainer and the status line on the site card cannot drift.
            cells.push_back(construction_cell(
                "state", sp, construction_grid::state, construction_status(row.rd, row.days_left),
                ImGui::ColorConvertFloat4ToU32(construction_status_colour(row.rd))));
        }

        // ONE CARD, FOR THE COLUMN UNDER THE POINTER (BL-1368). The six cells say
        // between them what the row-wide card said at once — where it stands, what
        // it makes, the figures the columns abbreviate, and the stall's named good
        // in the authored sentence — but one column at a time.
        (void)hovered; // the press is the Selectable's; the cards hit-test their cells
        // THE SITE CARD (Ben, 2026-10-26): pointing at the row itself - its name or
        // its progress bar - opens the same card the map's progress circle opens,
        // the days built and every material still to draw, a short good marked "!".
        // The figures to the right keep their own one-fact explainers.
        if (construction_row_hovered(cells[0].mn, cells[0].mx)
            || construction_row_hovered(cells[1].mn, cells[1].mx))
            construction_site_card(w, reg, row.id, ui);
        else
            construction_column_card(row.name.c_str(), cells);

        // The surface reporting its own rows: a check hovers each CELL's centre and
        // asserts that column's own explainer, and `hover` stays the union of them.
        construction_controls::grid_row pub;
        pub.name  = row.name;
        pub.hover = construction_cells_text(cells);
        pub.x     = gp.x + ui::px(24.0f);
        pub.y     = gp.y + line_h * 0.5f;
        pub.h           = row_h;
        pub.name_lines  = name_lines;
        pub.name_elided = name_elided;
        for (const grid_explainer& e : cells)
            pub.cols.push_back({e.key, e.text, (e.mn.x + e.mx.x) * 0.5f, (e.mn.y + e.mx.y) * 0.5f});
        ui.construction_ui.queue_rows.push_back(std::move(pub));
    }

    ImGui::EndTable();
    ImGui::PopStyleVar();
    draw_queued_orders(w, reg, ui);
}


// --- The Buildings view: the player's estate, grouped by type -----------------

// One line per building inside an expanded group: its name (BL-1708) and its own net, with a
// press that SELECTS it. Returns true when pressed.
//
// Selecting from a row is the existing idiom, not a new one — the corporations table
// sets `selected_entity` from a row press in exactly this way. It is also the reason
// this view's empty state can be better than the Construction view's: listing the
// buildings behind a count the header has already asserted is NAVIGATION, and decides
// nothing. Ranking tiles the player could build on would have been the other thing.
//
bool draw_group_member_row(const world& w, const recipe_registry& reg, entity_id id, float net, bool known,
                           bool selected, float name_w)
{
    const auto bit = w.buildings.find(id);
    if (bit == w.buildings.end())
        return false;

    // BL-1708 (Ben, 2026-11-19): a building is named by its province, not its grid
    // position - "Velka Copper Mine II".
    const std::string name  = building_place_name(w, reg, id);
    const float       gap   = ImGui::GetStyle().ItemSpacing.x;
    const float       own_w = name_w;
    const float       x0    = ImGui::GetCursorPosX();
    const std::string label = fitted(name.c_str(), own_w) + "###m" + std::to_string(static_cast<unsigned>(id));

    const bool pressed = ImGui::Selectable(label.c_str(), selected, 0, {own_w, 0.0f});
    if (ImGui::CalcTextSize(name.c_str()).x > own_w && ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", name.c_str()); // the row cut it

    // The member's own net, right-aligned against the group total above it: the
    // column exists so the header's total is VISIBLY the sum of these, not a figure
    // the player has to take on trust.
    ImGui::SameLine(x0 + name_w + gap);
    if (known)
    {
        const auto sg = fmt::sign_of(static_cast<double>(net));
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(value_colour(sg)),
                           "%s", fmt::signed_delta(static_cast<double>(net)).c_str());
    }
    else if (bit->second.ticks_remaining > 0)
        ImGui::TextDisabled("building");
    else
        ImGui::TextDisabled("-");

    return pressed;
}

// The levers, drawn for whichever building is selected. THE SAME FUNCTION BODIES the
// Selection card's centre used to host (declared in selection_panel.hpp) — relocated,
// never reimplemented, because two sets of controls writing `workforce_target` and
// `try_switch_recipe` is how two surfaces come to disagree.
//
// The two selectors COMPOSE: this reads `ui.selected_entity`, so a building selected
// from a row here and a building selected on the map both land on the same levers.
void draw_building_levers(world& w, const recipe_registry& reg, const economy_report& report, ui_state& ui)
{
    const entity_id sel = ui.selected_entity;
    const auto bit = w.buildings.find(sel);
    if (bit == w.buildings.end() || !is_viewer_owned(w, sel))
        return;

    ui.construction_ui.levers_for = sel; // what was actually drawn for, not what was asked

    ImGui::Separator();
    ImGui::PushFont(font_section()); // BL-1781: a section title, capitals (STYLE.md § 4)
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s",
                       chrome::caps(building_group_name(w, reg, bit->second).c_str()).c_str());
    ImGui::PopFont();
    if (const auto tit = w.tiles.find(bit->second.tile); tit != w.tiles.end())
    {
        ImGui::SameLine();
        ImGui::TextDisabled("[%d, %d]", tit->second.grid_x, tit->second.grid_y);
    }

    if (bit->second.ticks_remaining > 0)
    {
        // Under construction: there is no method to switch and no workforce to set
        // yet. Saying so beats drawing dials that do nothing.
        ImGui::TextDisabled("Under construction.");
        return;
    }

    draw_production_method_section(w, reg, report, sel); // draws nothing for a non-processing type
    ImGui::Spacing();
    chrome::label("Workforce"); // BL-1781: a field label (STYLE.md § 4)
    // BL-1322: read-only — the game sets it (the slider retired).
    (void)draw_workforce_bar(bit->second, &report, sel);
}

// --- Idle on top, location below (Ben, 2026-11-19; ledgers/construction.md) ------

/// The Idle section's cause, in one short word (construction.md § Idle on top). The
/// classification is `classify_building_running`'s — the one the hover card, the tile
/// element and the building card read — so no surface disagrees about why.
const char* idle_cause_word(const building_component& b, const building_running_state& s)
{
    if (b.state_idle)
        return "unfunded";
    if (s.kind == building_run_kind::mothballed)
        return "off";
    switch (s.reason)
    {
        case building_run_reason::labour_short:  return "no labour";
        case building_run_reason::input_short:
            return s.input == resource_type::power ? "no power" : "no input";
        case building_run_reason::deposit_spent: return "spent";
        case building_run_reason::no_deposit:    return "no deposit";
        case building_run_reason::no_method:     return "no method";
        case building_run_reason::haul_unpaid:   return "haul unpaid";
        case building_run_reason::no_haul_route: return "no route";
        default:                                 return "idle";
    }
}

struct idle_row
{
    entity_id   id = null_entity;
    std::string type;
    const char* cause = "idle";
    std::string why;  ///< The full running-state line, for the hover.
};

/// Every idle building the player owns, in roster order (type, then net): finished,
/// and either idled by the tick (`classify_building_running` says idle) or switched
/// off. Under construction is not idle; it is in the queue.
std::vector<idle_row> player_idle_rows(const world& w, const recipe_registry& reg,
                                       const economy_report& report,
                                       const std::vector<building_group>& groups)
{
    std::vector<idle_row> out;
    for (const building_group& g : groups)
        for (const entity_id id : g.members)
        {
            const auto bit = w.buildings.find(id);
            if (bit == w.buildings.end() || bit->second.ticks_remaining > 0)
                continue;
            const building_running_state s = classify_building_running(w, &reg, &report, id, bit->second);
            if (s.kind != building_run_kind::idle && s.kind != building_run_kind::mothballed
                && !bit->second.state_idle)
                continue;
            idle_row r;
            r.id    = id;
            r.type  = g.name;
            r.cause = idle_cause_word(bit->second, s);
            r.why   = bit->second.state_idle
                      ? std::string("Idle - the treasury could not pay its costs this month.")
                      : running_state_text(s);
            out.push_back(std::move(r));
        }
    return out;
}

/// One upgrade the player could order today, and its buildings that would trade in for it.
struct upgrade_kind
{
    std::uint16_t          recipe = no_recipe;
    std::string            name;    ///< The better building's name.
    std::vector<entity_id> members; ///< Ascending id, the order trade-ins are taken in.
};

/// The player's finished buildings an upgrade is open for (construction.md § Upgradeable):
/// the method is researched, the tile's own placement rules take it, and neither a site nor a
/// queued order already claims the building. @p total counts each building once.
std::vector<upgrade_kind> player_upgrades(const world& w, const recipe_registry& reg, const ui_state& ui,
                                          const std::vector<building_group>& groups, int& total)
{
    total = 0;
    const entity_id actor = viewing_seat(w);
    std::vector<std::uint16_t> methods;
    const auto offer = [&](building_type type, std::uint16_t m) {
        if (reg.is_upgrade_method(type, m) && recipe_offered(w, reg, actor, m))
            methods.push_back(m);
    };
    for (const std::uint16_t m : reg.extraction_methods())
        offer(building_type::extraction_site, m);
    for (int i = 0; i < reg.play_recipe_count(building_type::processing_facility); ++i)
        offer(building_type::processing_facility,
              reg.recipe_id(reg.play_recipe_at(building_type::processing_facility, i).name));
    if (methods.empty())
        return {};

    std::set<entity_id> claimed;
    for (const auto& [bid, b] : w.buildings) // order-free: a set
        if (b.replaces != null_entity)
            claimed.insert(b.replaces);
    std::vector<entity_id> mine;
    for (const building_group& g : groups)
        for (const entity_id id : g.members)
            if (const auto bit = w.buildings.find(id);
                bit != w.buildings.end() && bit->second.ticks_remaining <= 0 && claimed.count(id) == 0
                && (bit->second.type == building_type::extraction_site
                    || bit->second.type == building_type::processing_facility))
                mine.push_back(id);
    std::sort(mine.begin(), mine.end());
    // A queued upgrade takes the oldest building it can: that one is spoken for.
    for (const world::queued_build& q : w.build_queue)
        if (reg.is_upgrade_method(q.type, q.recipe))
            for (auto it = mine.begin(); it != mine.end(); ++it)
            {
                const building_component& b = w.buildings.at(*it);
                if (b.tile == q.tile && b.type == q.type
                    && (q.type != building_type::extraction_site || b.target_resource == q.target)
                    && reg.is_upgrade_of(q.recipe, b.recipe))
                {
                    mine.erase(it);
                    break;
                }
            }

    std::map<std::string, upgrade_kind> kinds; // by name, so the list holds still
    std::map<std::tuple<entity_id, int, std::uint16_t>, bool> placed; // one gate read a tile, good and method
    for (const entity_id id : mine)
    {
        const building_component& b = w.buildings.at(id);
        bool any = false;
        for (const std::uint16_t m : methods)
        {
            if (!reg.is_upgrade_method(b.type, m) || !reg.is_upgrade_of(m, b.recipe))
                continue;
            const auto [pit, fresh] = placed.try_emplace({b.tile, static_cast<int>(b.target_resource), m}, false);
            if (fresh)
            {
                const recipe* rc = reg.get_recipe(m);
                pit->second = rc != nullptr
                    && (b.type != building_type::processing_facility || recipe_runs_at_tile(w, *rc, b.tile))
                    && placement_rules::can_place_in_world(w, b.tile, b.type, b.target_resource,
                                                           ui.max_logistics_reach, actor,
                                                           reg.placement_gate_for(b.type, m),
                                                           site_queues_here(w, b.tile), /*assume_road=*/false,
                                                           /*trading_in=*/true).ok();
            }
            if (!pit->second)
                continue;
            building_component better = b;
            better.recipe = m;
            const std::string name = building_group_name(w, reg, better);
            upgrade_kind& k = kinds[name];
            k.recipe = m;
            k.name   = name;
            k.members.push_back(id);
            any = true;
        }
        total += any ? 1 : 0;
    }
    std::vector<upgrade_kind> out;
    for (auto& [name, k] : kinds)
        out.push_back(std::move(k));
    return out;
}

/// The Upgradeable section, under Idle: one fold per better building, its candidates inside.
void draw_upgradeable(world& w, const recipe_registry& reg, const economy_report& report, ui_state& ui,
                      const std::vector<building_group>& groups, float avail)
{
    int total = 0;
    const std::vector<upgrade_kind> kinds = player_upgrades(w, reg, ui, groups, total);
    ui.construction_ui.upgrade_rows = total;
    if (kinds.empty())
        return;
    char hdr[64];
    std::snprintf(hdr, sizeof hdr, "Upgradeable  (%d)###upgradeable", total);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(palette::positive));
    const bool aimed = ui.construction_ui.aim_upgrades; // the alert's press: open it, at the top
    if (aimed)
        ImGui::SetNextItemOpen(true);
    const bool open = ImGui::CollapsingHeader(hdr, ImGuiTreeNodeFlags_DefaultOpen);
    ImGui::PopStyleColor();
    if (aimed)
        ImGui::SetScrollHereY(0.0f);
    ui.construction_ui.aim_upgrades = false;
    if (!open)
        return;
    ImGui::Indent();
    // A short list stands open; a long one opens as its kinds, so the types below stay in reach.
    const ImGuiTreeNodeFlags fold = total <= 8 ? ImGuiTreeNodeFlags_DefaultOpen : ImGuiTreeNodeFlags_None;
    const float cost_w = ImGui::CalcTextSize("Cr 0000").x + ImGui::GetStyle().ItemSpacing.x;
    for (const upgrade_kind& k : kinds)
    {
        const std::string label = "To " + k.name + "  (" + std::to_string(k.members.size()) + ")###up" + k.name;
        if (!ImGui::TreeNodeEx(label.c_str(), fold | ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAvailWidth))
            continue;
        const float row_w = std::max(ui::px(40.0f), avail - ImGui::GetStyle().IndentSpacing - cost_w);
        for (const entity_id id : k.members)
        {
            const building_component& b = w.buildings.at(id);
            const std::string row = building_place_name(w, reg, id) + "###up" + std::to_string(k.recipe) + "_"
                                  + std::to_string(static_cast<unsigned>(id));
            if (ImGui::Selectable(row.c_str(), ui.selected_entity == id, 0, {row_w, 0.0f}))
                ui.selected_entity = id;
            const float cost = construction_capex(w, reg, b.tile, b.type, b.target_resource, k.recipe);
            if (ImGui::IsItemHovered())
            {
                ui.construction_ui.row_hover_tile = b.tile;
                const building_profit now = estimate_building_reading(w, reg, report, id);
                const site_quote then = quote_for_tile(w, reg, b.tile, b.type, b.target_resource, k.recipe,
                                                       site_lp_cover(w, b.tile));
                ImGui::BeginTooltip();
                ImGui::Text("Upgrade to a %s for %s", k.name.c_str(), fmt::credits(cost).c_str());
                if (now.has_data)
                    ImGui::Text("Makes %+.1f a month now", static_cast<double>(now.net()));
                if (then.profit.has_data)
                    ImGui::Text("Would make about %+.1f a month", static_cast<double>(then.profit.net()));
                ImGui::TextDisabled("Press to select it, then build the %s on its tile.", k.name.c_str());
                ImGui::EndTooltip();
            }
            ImGui::SameLine();
            ImGui::TextDisabled("%s", fmt::credits(cost).c_str());
        }
    }
    ImGui::Unindent();
}

void draw_buildings_view(world& w, const recipe_registry& reg,
                         const economy_report& report, ui_state& ui)
{
    const std::vector<building_group> groups = player_building_groups(w, reg, report);
    ui.construction_ui.idle_rows        = 0;
    ui.construction_ui.upgrade_rows     = 0;
    ui.construction_ui.location_headers = 0;
    ui.construction_ui.first_idle_cause.clear();
    if (groups.empty())
    {
        ImGui::TextDisabled("You own no buildings.");
        return;
    }

    // THE ROSTER TAKES THE WHOLE TAB (Ben, 2026-10-26: "the buildings list shows
    // only about a third of the height, with a scroll bar. Let it take the full
    // height of the tab"). It used to stop at ~nine rows or 60 % of the tab, so a
    // tall column left two thirds of itself empty under a scrolling list.
    //
    // The levers still sit BELOW it, and the press that selects a building must not
    // move the thing the player was reaching for: so the roster gives up exactly the
    // levers' height, measured last frame (one frame late on the first selection,
    // which is the cost of an immediate-mode measurement), and nothing else.
    const bool  levered  = w.buildings.count(ui.selected_entity) != 0
                           && is_viewer_owned(w, ui.selected_entity);
    const float avail_y  = ImGui::GetContentRegionAvail().y;
    const float row_h    = ImGui::GetFrameHeightWithSpacing();
    const float reserve  = levered ? ui.construction_ui.levers_h : 0.0f;
    const float roster_h = std::max(row_h * 3.0f, avail_y - reserve);
    ui.construction_ui.roster_h     = roster_h;
    ui.construction_ui.roster_avail = avail_y;

    ImGui::BeginChild("##buildings_roster", {0.0f, roster_h}, false,
                      ImGuiWindowFlags_NoSavedSettings);

    // Width budget, measured off the host column rather than assumed (NR-709): the
    // net figure takes what it needs and the NAME takes the rest, so the name can
    // never be squeezed out by a fixed sibling.
    const float avail  = ImGui::GetContentRegionAvail().x;
    const float net_w  = ImGui::CalcTextSize("-000.0k").x + ImGui::GetStyle().ItemSpacing.x;
    const float name_w = std::max(ui::px(40.0f), avail - net_w);

    // IDLE ON TOP (Ben, 2026-11-19: "reserve space at the top for idle buildings,
    // since it's currently hard to find them"). Drawn only when something is idle;
    // open by default, and a header, so it toggles. Each idle building ALSO stays in
    // its type group below, so every group total is still the sum of its rows.
    const std::vector<idle_row> idle = player_idle_rows(w, reg, report, groups);
    ui.construction_ui.idle_rows = static_cast<int>(idle.size());
    if (!idle.empty())
    {
        ui.construction_ui.first_idle_cause = idle.front().cause;
        char ihdr[64];
        std::snprintf(ihdr, sizeof ihdr, "Idle  (%d)###idle", static_cast<int>(idle.size()));
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(running_state_colour(building_run_kind::idle)));
        const bool idle_open = ImGui::CollapsingHeader(ihdr, ImGuiTreeNodeFlags_DefaultOpen);
        ImGui::PopStyleColor();
        if (idle_open)
        {
            ImGui::Indent();
            const float cause_w = ImGui::CalcTextSize("no deposit").x + ImGui::GetStyle().ItemSpacing.x;
            const float row_w   = std::max(ui::px(40.0f), avail - ImGui::GetStyle().IndentSpacing - cause_w);
            for (const idle_row& r : idle)
            {
                const auto bit = w.buildings.find(r.id);
                // BL-1708 (Ben, 2026-11-19): named by its province, as every buildings row.
                const std::string label = building_place_name(w, reg, r.id) + "###idle" + std::to_string(static_cast<unsigned>(r.id));
                if (ImGui::Selectable(label.c_str(), ui.selected_entity == r.id, 0, {row_w, 0.0f}))
                    ui.selected_entity = r.id;
                if (ImGui::IsItemHovered())
                {
                    ui.construction_ui.row_hover_tile = bit->second.tile;
                    ImGui::SetTooltip("%s", r.why.c_str());
                }
                ImGui::SameLine();
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(running_state_colour(building_run_kind::idle)),
                                   "%s", r.cause);
            }
            ImGui::Unindent();
        }
    }

    draw_upgradeable(w, reg, report, ui, groups, avail); // Ben, 2026-12-28: under Idle

    bool published_group = false;
    for (const building_group& g : groups)
    {
        ImGui::PushID(g.name.c_str());

        const bool want_open = (ui.construction.buildings_expanded == g.name);
        ImGui::SetNextItemOpen(want_open, ImGuiCond_Always);

        // The count lives in the label; the TOTAL is drawn beside it so it can carry
        // its own sign colour. `###` keeps the widget id stable while the count moves.
        char hdr[128];
        std::snprintf(hdr, sizeof hdr, "%s  (%d)###grp", g.name.c_str(), g.count);

        const ImVec2 hp = ImGui::GetCursorScreenPos();
        const bool open = ImGui::CollapsingHeader(hdr);
        if (!published_group)
        {
            // First header's press point, published for a check to click the REAL
            // control (ui_state.hpp § construction_controls).
            ui.construction_ui.group_x = hp.x + ImGui::GetFrameHeight() * 0.5f;
            ui.construction_ui.group_y = hp.y + ImGui::GetFrameHeight() * 0.5f;
            published_group = true;
        }

        // One group open at a time — an accordion. Re-pressing the open header
        // closes it, which is the Toggle rule a header obeys by construction.
        if (open != want_open)
            ui.construction.buildings_expanded = open ? g.name : std::string{};

        ImGui::SameLine(name_w);
        {
            const auto sg = fmt::sign_of(static_cast<double>(g.total));
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(value_colour(sg)),
                               "%s", fmt::signed_delta(static_cast<double>(g.total)).c_str());
        }

        if (open)
        {
            ImGui::Indent();
            // LOCATION BELOW TYPE (Ben, 2026-11-19: "group buildings ... by their
            // type, with subgroups for location"). The location is the PROVINCE: a
            // type's buildings stand together by province (ascending id, a stable
            // order), each province's keeping the group's own net order. No
            // sub-headers - each row's NAME says where (BL-1708, Ben 2026-11-19).
            std::map<uint32_t, std::vector<entity_id>> by_pid;
            for (const entity_id id : g.members)
            {
                const auto bit = w.buildings.find(id);
                by_pid[(bit != w.buildings.end()) ? w.provinces.province_of(bit->second.tile) : 0u].push_back(id);
            }
            ui.construction_ui.location_headers = static_cast<int>(by_pid.size()); // provinces the type spans
            const float member_w = std::max(ui::px(40.0f), name_w - ImGui::GetStyle().IndentSpacing);

            bool published_member = false;
            for (const auto& [pid, ids] : by_pid)
                for (const entity_id id : ids)
                {
                    const building_profit p = estimate_building_reading(w, reg, report, id);
                    const ImVec2 mp = ImGui::GetCursorScreenPos();
                    const bool pressed = draw_group_member_row(
                        w, reg, id, p.has_data ? p.net() : 0.0f, p.has_data,
                        ui.selected_entity == id, member_w);
                    // A hovered row rings its tile on the map (Ben, 2026-11-19); the
                    // canvas reads and clears this. Tested on the row's own rect.
                    if (construction_row_hovered(mp, {mp.x + member_w, mp.y + ImGui::GetTextLineHeight()}))
                        if (const auto bit = w.buildings.find(id); bit != w.buildings.end())
                            ui.construction_ui.row_hover_tile = bit->second.tile;
                    if (!published_member)
                    {
                        ui.construction_ui.member_x = mp.x + ui::px(20.0f);
                        ui.construction_ui.member_y = mp.y + ImGui::GetTextLineHeight() * 0.5f;
                        ui.construction_ui.member   = id;
                        published_member = true;
                    }
                    if (pressed)
                        ui.selected_entity = id;
                }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }
    ImGui::EndChild();

    const float levers_y0 = ImGui::GetCursorPosY();
    draw_building_levers(w, reg, report, ui);
    ui.construction_ui.levers_h = (ui.construction_ui.levers_for != null_entity)
                                      ? ImGui::GetCursorPosY() - levers_y0
                                      : 0.0f;
}

} // namespace

std::string extraction_method_building_name(const recipe_registry& reg, std::uint16_t method,
                                            const std::string& base)
{
    const recipe* m = reg.extraction_method(method);
    if (m == nullptr || method == reg.extraction_root_id() || m->display_name.empty())
        return base;
    return m->display_name + " " + base;
}

std::string building_group_name(const world& w, const recipe_registry& reg, const building_component& b)
{
    if (b.type == building_type::extraction_site && b.recipe != no_recipe)
    {
        building_component hand = b;
        hand.recipe = no_recipe;
        return extraction_method_building_name(reg, b.recipe, building_group_name(w, reg, hand));
    }
    if (b.type == building_type::extraction_site)
    {
        // The Build door names this candidate "Farm" rather than by its resource, so
        // the roster does too — one vocabulary (presentation.hpp).
        // BL-1199: a coastal no-deposit produce site is a Fishing Wharf, by
        // the name the Build door offers it under.
        if (placement_rules::is_wharf_site(w, b.tile, b.target_resource))
            return "Fishing Wharf";
        if (b.target_resource == resource_type::agricultural_produce)
            return "Farm";
        // BL-1198: the Build door offers a Well by that name; the roster agrees.
        if (placement_rules::is_well_site(w, b.tile, b.target_resource))
            return "Well";
        return extraction_building_name(b.target_resource);
    }
    if (b.type == building_type::processing_facility)
    {
        // A METHOD IS A BUILDING (Ben, 2026-12-17): the Bessemer Converter by its own name,
        // as the Build door lists it.
        if (const std::string& n = reg.building_name(b.recipe); !n.empty())
            return n;
        return building_type_name(b.type);
    }
    return building_type_name(b.type);
}

namespace {
/// II, III ... X, then the arabic numeral: a disambiguator, not a count.
std::string build_order_numeral(int n)
{
    static const char* const k_roman[] = { "", "I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX", "X" };
    if (n >= 1 && n <= 10)
        return k_roman[n];
    return std::to_string(n);
}
} // namespace

std::string building_place_name(const world& w, const recipe_registry& reg, entity_id id)
{
    const auto bit = w.buildings.find(id);
    if (bit == w.buildings.end())
        return "a building since removed";
    const building_component& b = bit->second;
    const std::string what = building_group_name(w, reg, b);
    const std::uint32_t pid = w.provinces.province_of(b.tile);
    if (pid == 0)
        return what; // a building on no province's ground (off map): its kind alone

    // Build order among the namesakes in this province: only buildings standing in
    // the same province are asked their group name, so the walk stays cheap.
    int rank = 1;
    for (const auto& [oid, ob] : w.buildings) // order-free: a count
        if (oid < id && w.provinces.province_of(ob.tile) == pid && building_group_name(w, reg, ob) == what)
            ++rank;
    std::string name = province_display_name(w, pid) + " " + what;
    if (rank > 1)
        name += " " + build_order_numeral(rank);
    return name;
}

std::vector<building_group> player_building_groups(const world& w,
                                                   const recipe_registry& reg,
                                                   const economy_report& report)
{
    // std::map, walked in name order — the source container (`world::buildings`) is
    // unordered, so an ordered accumulator is what makes the roster the same roster
    // on every platform and every run.
    std::map<std::string, building_group> by_name;
    const import_makers_scope import_scope(w, reg); // one walk for every reading below
    for (const auto& [id, b] : w.buildings)
    {
        if (!is_viewer_owned(w, id))
            continue;
        const std::string name = building_group_name(w, reg, b);
        building_group& g = by_name[name];
        g.name = name;
        ++g.count;
        g.members.push_back(id);
        // A building the report has not priced contributes ZERO, never a guess: the
        // total must be the visible sum of the rows behind it.
        const building_profit p = estimate_building_reading(w, reg, report, id);
        if (p.has_data)
            g.total += p.net();
    }

    std::vector<building_group> out;
    out.reserve(by_name.size());
    for (auto& [key, g] : by_name)
    {
        std::sort(g.members.begin(), g.members.end(),
                  [&](entity_id a, entity_id b)
                  {
                      const building_profit pa = estimate_building_reading(w, reg, report, a);
                      const building_profit pb = estimate_building_reading(w, reg, report, b);
                      const float na = pa.has_data ? pa.net() : 0.0f;
                      const float nb = pb.has_data ? pb.net() : 0.0f;
                      if (na != nb)
                          return na > nb;
                      return a < b; // total order, so the walk is reproducible
                  });
        out.push_back(std::move(g));
    }
    return out;
}

// Two views, one construction element (Ben, 2026-08-29). Buildings is the default —
// the queue is empty most of the time and the player always owns buildings, so
// opening on the queue makes this ledger's front door an empty room (the fix BL-176
// made and the 2026-08-15 rework deleted along with the tab it lived on).
//
// Three views (Ben, 2026-11-09: the site finder took its own tab). The Construction
// view draws the collapsible queue and then the SAME build bar the
// tile Selection element's Construct button opens — that button opens this view
// rather than a second surface, so there is one build bar with two doors.
void draw_construction_panel(world& w,
                             const recipe_registry& reg,
                             const economy_report& report,
                             ui_state& ui,
                             bool* p_open)
{
    // Probe fields describe THIS frame; a frame that draws nothing publishes nothing,
    // so a stale position cannot be clicked after the surface is gone.
    ui.construction_ui.tab_x[0] = ui.construction_ui.tab_x[1] = -1.0f;
    ui.construction_ui.tab_y[0] = ui.construction_ui.tab_y[1] = -1.0f;
    ui.construction_ui.group_x  = ui.construction_ui.group_y  = -1.0f;
    ui.construction_ui.member_x = ui.construction_ui.member_y = -1.0f;
    ui.construction_ui.member   = null_entity;
    ui.construction_ui.levers_for = null_entity;
    ui.construction_ui.door_tile  = null_entity;
    ui.construction_ui.door_recipes.clear();
    ui.construction_ui.rail_track_x = ui.construction_ui.rail_track_y = -1.0f;   // BL-1255
    ui.construction_ui.rail_station_x = ui.construction_ui.rail_station_y = -1.0f;

    // The site finder's lens describes THIS frame: it is live only while the
    // Site Finder view draws it below, so a closed ledger or the other tab leaves
    // the map plain the same frame.
    ui.site_finder.live = false;
    ui.site_finder.drawn.clear();
    ui.site_finder.picker_x = ui.site_finder.picker_y = -1.0f;
    ui.site_finder.tab_x    = ui.site_finder.tab_y    = -1.0f;

    if (p_open && !*p_open)
    {
        // DISARM ON CLOSE (LENSES.md § The other direction: a ledger's lens disarms
        // on its close edge, whatever closed it). The chosen building goes with it,
        // so reopening the ledger does not re-skin the map unasked.
        ui.site_finder.armed = false;
        return;
    }

    // Re-hosted into the shell fold-out column (BL-122): pinned + borderless, no floating
    // spawn. The BL-082 height-cap that kept the old floating window clear of the
    // bottom-left Selection element is gone — the column sits entirely left of Selection.
    ui::foldout_begin("Construction");

    // The tab strip. `nav_button` carries the standing Toggle rule for us: re-clicking
    // the ACTIVE tab closes the whole ledger (it does not collapse to an overview),
    // and switching to the other tab is an ordinary view change.
    int& view = ui.construction.panel_view;
    {
        const float  h  = ImGui::GetFrameHeight();
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        ui::nav_button("Buildings", 1, view, p_open);
        ui.construction_ui.tab_x[1] = p0.x + ImGui::GetItemRectSize().x * 0.5f;
        ui.construction_ui.tab_y[1] = p0.y + h * 0.5f;
        ImGui::SameLine();
        const ImVec2 p1 = ImGui::GetCursorScreenPos();
        ui::nav_button("Construction", 0, view, p_open);
        ui.construction_ui.tab_x[0] = p1.x + ImGui::GetItemRectSize().x * 0.5f;
        ui.construction_ui.tab_y[0] = p1.y + h * 0.5f;
        // THE FINDER'S OWN TAB (Ben, 2026-11-09): "they're hiding manual construction."
        ImGui::SameLine();
        const ImVec2 p2 = ImGui::GetCursorScreenPos();
        ui::nav_button("Site Finder", 2, view, p_open);
        ui.site_finder.tab_x = p2.x + ImGui::GetItemRectSize().x * 0.5f;
        ui.site_finder.tab_y = p2.y + h * 0.5f;
    }
    ImGui::Separator();

    // nav_button may have closed the ledger under us (the active-tab re-click). Draw
    // no body in that case — the column releases this frame, not the next.
    if (p_open == nullptr || *p_open)
    {
        if (view == 2)
        {
            // BUILDING FIRST (Ben, 2026-10-25; its own tab 2026-11-09): pick a building,
            // see every tile that takes it on the map and in a ledger sorted by profit,
            // and a press on a marked tile places it.
            draw_site_finder(w, reg, ui);
        }
        else if (view == 0)
        {
            draw_queue_section(w, reg, ui);
            ImGui::Spacing();
            ImGui::Separator();
            // The door prices the selected tile at its own Logistic Point cover, the
            // figure the site ledger used, so a row and the door agree.
            const float door_cover = w.tiles.count(ui.selected_entity) != 0
                                         ? site_lp_cover(w, ui.selected_entity)
                                         : 1.0f;
            draw_construction_ledger_body(w, reg, ui, door_cover);
        }
        else
            draw_buildings_view(w, reg, report, ui);
    }

    ui::foldout_end();
}

int affordable_upgrades(const world& w, const recipe_registry& reg, const economy_report& report, const ui_state& ui)
{
    int total = 0;
    const std::vector<upgrade_kind> kinds = player_upgrades(w, reg, ui, player_building_groups(w, reg, report), total);
    const float held = purse_room_of(w, viewing_seat(w));
    for (const upgrade_kind& k : kinds)
        for (const entity_id id : k.members)
        {
            const building_component& b = w.buildings.at(id);
            if (construction_capex(w, reg, b.tile, b.type, b.target_resource, k.recipe) <= held)
                return total;
        }
    return 0;
}

} // namespace ui
