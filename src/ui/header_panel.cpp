#include "header_panel.hpp"
#include "core/viewer.hpp" // BL-1899: the viewing nation (app-side)
#include "ui_scale.hpp" // BL-1495: px, px_const

#include "corporation_dashboard.hpp" // BL-1415: nation_operating_net
#include "format.hpp"
#include "presentation.hpp"
#include "text_fit.hpp"

#include "icons.hpp"                 // BL-1472: the theatre glyphs
#include "chrome_frame.hpp"          // BL-1781: the strip takes the chrome frame
#include "fonts.hpp"                 // BL-1781: label and figure faces
#include "style.hpp"

#include "world/economy_system.hpp" // BL-577: economy_report, for budgets[player].subsidies
#include "world/recipe_registry.hpp"
#include "world/recruit_params.hpp"
#include "world/recruits.hpp"       // BL-1472: recruit_pool / recruit_cap / recruit_quarter_output

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <unordered_map>

namespace ui {

namespace {

/// Width of @p s set in @p f (BL-1781: labels and figures are measured in their own face).
float face_w(ImFont* f, const char* s)
{
    return f->CalcTextSizeA(f->FontSize, FLT_MAX, 0.0f, s).x;
}

/// Moves the cursor so a line in @p f sits on the row's shared baseline: the
/// baseline of a body line centred on @p cy (window-local). Faces of different
/// sizes then read as one line, after a SameLine or at the row's start.
void centre_line(ImFont* f, float cy)
{
    ImFont* const body = font_body();
    const float baseline = cy - body->FontSize * 0.5f + body->Ascent;
    ImGui::SetCursorPosY(baseline - f->Ascent);
}

/// A field name in the label step (STYLE.md § 4): Chakra Petch caps, mute.
void field_label(const char* s, float cy)
{
    centre_line(font_label(), cy);
    ImGui::PushFont(font_label());
    ImGui::PushStyleColor(ImGuiCol_Text, style::mute);
    ImGui::TextUnformatted(s);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

header_recruits_record& recruits_record()
{
    static header_recruits_record r;
    return r;
}

/// One theatre's pool as the header reads it (MILITARY.md § Recruits).
struct recruit_readout
{
    int held   = 0; ///< recruits in the nation's pool
    int cap    = 0; ///< the most it takes in: its share of the people less the men serving
    int output = 0; ///< recruits its running sources make a quarter
    int rate   = 0; ///< the authored rate per source (bases = output / rate)
};

recruit_readout read_recruit_pool(const world& w, const recipe_registry& reg, entity_id nation,
                                  recruit_theatre t, int rate)
{
    return {recruit_pool(w, nation, t), recruit_cap(w, reg, nation, t),
            recruit_quarter_output(w, reg, nation, t), std::max(0, rate)};
}

/// The SEA pool (MILITARY.md § Recruits, "Ports make sea recruits"): the nation's
/// running ports x the authored rate. A nation with no port reads 0 / 0.
recruit_readout sea_recruit_readout(const world& w, const recipe_registry& reg, entity_id nation)
{
    return read_recruit_pool(w, reg, nation, recruit_theatre::sea, reg.military().recruits.sea_per_port);
}

/// BL-1406 (HEADER.md § Contents): the player's money is its NATION's treasury
/// once the world is folded — `purse_of(player_actor)` answers either owner, so
/// an unfolded world (a fixture) still reads the seat corporation's balance.
float player_treasury(const world& w)
{
    const float* p = purse_of(w, viewing_seat(w));
    return p != nullptr ? *p : 0.0f;
}

/// The last economy tick's OPERATING net for the player nation — BL-1415 (Ben,
/// 2026-10-26, NR-1002 B): the Balance card's own "Net this quarter", read
/// through `nation_operating_net`, so the strip and the card agree. Refunds (the
/// seat's cancelled construction credited back) and flat construction are not
/// operating flows; the treasury's close-less-open would fold both in. False
/// when the nation holds no state-ledger row this tick — no state industry ran —
/// so the caller falls back to the treasury series.
bool ledger_net(const world& w, float& net)
{
    const entity_id nation = viewing_nation(w);
    if (nation == null_entity) // BL-1407: every world is the nations'
        return false;
    return nation_operating_net(w, nation, net);
}

/// The last economy tick's actual TREASURY MOVEMENT for the player nation — its
/// state-ledger row's close less open, construction and refunds included. The
/// RUNWAY reads this, not the operating NET: "how long the treasury lasts at the
/// current burn" is about cash, and a nation building at +10 operating while
/// construction takes 200 a quarter is burning (BL-1415 review). False with no row.
bool ledger_burn(const world& w, float& movement)
{
    const entity_id nation = viewing_nation(w);
    if (nation == null_entity)
        return false;
    const auto it = w.state_ledger.find(nation);
    if (it == w.state_ledger.end())
        return false;
    movement = it->second.treasury_close - it->second.treasury_open;
    return true;
}

// ---- BL-1472: the recruit readouts (HEADER.md § Contents, Recruits) ----------------
// Land, air, sea at the top right: each the theatre's glyph, held / cap, a thin bar of
// held over cap beneath in the stat grid's idiom (stat_grid.cpp: a dark track, the
// unit_hp fill). What a pool is, its quarter's output and that a full pool takes none
// is the readout's tooltip.

// Squeezed (Ben, 2026-11-02) to a 52 px floor, so the runway's value keeps its place
// at the 1280 floor: there the strip is 521 px and the money run 388 of it.
constexpr px_const k_recruit_glyph_r  {6.0f}; ///< glyph half-extent
constexpr px_const k_recruit_text_gap {3.0f}; ///< glyph to its numbers
constexpr px_const k_recruit_gap      {6.0f}; ///< between two readouts
constexpr px_const k_recruit_lead     {4.0f}; ///< the least room left of the three
constexpr px_const k_recruit_bar_h    {3.0f};

const char* const k_recruit_theatre_names[3] = {"Land", "Air", "Sea"};

/// The readout's numbers at fit step @p fit: "120 / 750", "120", or nothing.
std::string recruit_numbers(const recruit_readout& r, int fit)
{
    char buf[48];
    // Compact (Ben, 2026-12-21): a cap is a share of the people, so it runs to six figures.
    if (fit == 0)      std::snprintf(buf, sizeof buf, "%s / %s", fmt::abbreviate(r.held).c_str(), fmt::abbreviate(r.cap).c_str());
    else if (fit == 1) std::snprintf(buf, sizeof buf, "%s", fmt::abbreviate(r.held).c_str());
    else               buf[0] = '\0';
    return buf;
}

float recruit_block_width(const recruit_readout& r, int fit)
{
    const float glyph = 2.0f * k_recruit_glyph_r;
    if (fit >= 2)
        return glyph;
    return glyph + k_recruit_text_gap + ImGui::CalcTextSize(recruit_numbers(r, fit).c_str()).x;
}

float recruit_strip_width(const recruit_readout (&r)[3], int fit)
{
    return recruit_block_width(r[0], fit) + recruit_block_width(r[1], fit) +
           recruit_block_width(r[2], fit) + 2.0f * k_recruit_gap;
}

void recruit_glyph(ImDrawList* dl, int theatre, ImVec2 c, ImU32 col)
{
    switch (theatre)
    {
    case 0: icons::helmet(dl, c, k_recruit_glyph_r, col); break;
    case 1: icons::aircraft(dl, c, k_recruit_glyph_r, col); break;
    default: icons::anchor(dl, c, k_recruit_glyph_r, col); break;
    }
}

void recruit_tooltip(int theatre, const recruit_readout& r, float share_pct, int64_t serving)
{
    static const char* const k_what[3] = {
        "The men every land unit is raised with and refills from. Each running military base "
        "takes them from every town you hold, by its size, every month.",
        "The crews every wing is raised with and refills from. Each running airbase takes them "
        "from every town you hold, by its size, every month.",
        "The crews ships will be raised with. Each port takes them from every town you "
        "hold, by its size, every month.",
    };
    static const char* const k_source[3][2] = {
        {"running military base", "running military bases"},
        {"running airbase", "running airbases"},
        {"port", "ports"},
    };
    ImGui::BeginTooltip();
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s recruits: %d / %d",
                       k_recruit_theatre_names[theatre], r.held, r.cap);
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
    ImGui::TextUnformatted(k_what[theatre]);
    const int sources = r.rate > 0 ? r.output / r.rate : 0;
    if (r.rate > 0)
        ImGui::TextDisabled("%d %s x %d = %d every 3 months.",
                            sources, k_source[theatre][sources == 1 ? 0 : 1], r.rate, r.output);
    else
        ImGui::TextDisabled("%d every 3 months.", r.output);
    ImGui::TextDisabled("%g%% of your people can serve here: %lld do now, and the pool can hold %d.",
                        static_cast<double>(share_pct), static_cast<long long>(serving), r.cap);
    if (r.held >= r.cap && r.output > 0)
        ImGui::TextDisabled("Full now: none are made until your people grow or men are lost.");
    else if (r.output == 0)
        ImGui::TextDisabled("No %s: nothing fills it.", theatre == 0 ? "running military base"
                                                        : theatre == 1 ? "running airbase" : "port");
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

/// Draw the three readouts right-aligned to @p right, the row centred on @p cy.
void draw_recruit_readouts(const world& w, const recipe_registry& reg, entity_id nation,
                           const recruit_readout (&r)[3], int fit, float right, float cy)
{
    header_recruits_record& rec = recruits_record();
    rec.frame = ImGui::GetFrameCount();
    rec.fit   = fit;

    ImDrawList* dl   = ImGui::GetWindowDrawList();
    const float line = ImGui::GetTextLineHeight();
    const float gy   = cy - ui::px(2.0f);                                   // glyph and numbers
    const float by   = gy + k_recruit_glyph_r + ui::px(2.0f);               // the bar beneath
    const float top  = gy - k_recruit_glyph_r - 1.0f;
    const float h    = by + k_recruit_bar_h + 1.0f - top;
    float x = right - recruit_strip_width(r, fit);
    for (int t = 0; t < 3; ++t)
    {
        const float bw = recruit_block_width(r[t], fit);
        const float share = r[t].cap > 0
                                ? std::clamp(static_cast<float>(r[t].held) / static_cast<float>(r[t].cap), 0.0f, 1.0f)
                                : (r[t].held > 0 ? 1.0f : 0.0f);

        ImGui::SetCursorScreenPos({x, top});
        ImGui::PushID(t + 0x1472);
        ImGui::InvisibleButton("##recruits", {bw, h});
        const bool hot = ImGui::IsItemHovered();
        ImGui::PopID();

        const ImU32 ink = hot ? palette::selection : palette::text_secondary;
        recruit_glyph(dl, t, {x + k_recruit_glyph_r, gy}, ink);
        if (fit < 2)
        {
            const std::string nums = recruit_numbers(r[t], fit);
            dl->AddText({x + 2.0f * k_recruit_glyph_r + k_recruit_text_gap, gy - line * 0.5f},
                        r[t].held > 0 ? ImGui::GetColorU32(ImGuiCol_Text) : palette::neutral, nums.c_str());
        }
        dl->AddRectFilled({x, by}, {x + bw, by + k_recruit_bar_h}, IM_COL32(60, 64, 74, 255), 1.0f);
        if (share > 0.0f)
            dl->AddRectFilled({x, by}, {x + bw * share, by + k_recruit_bar_h}, palette::unit_hp, 1.0f);
        if (hot)
        {
            const recruit_params& rp = reg.military().recruits;
            const int permille = t == 0 ? rp.land_share_permille : t == 1 ? rp.air_share_permille : rp.sea_share_permille;
            recruit_tooltip(t, r[t], static_cast<float>(permille) * 0.1f,
                            recruits_serving(w, reg, nation, static_cast<recruit_theatre>(t)));
        }

        rec.theatre[t] = {r[t].held, r[t].cap, r[t].output, x + bw * 0.5f, top + h * 0.5f, share, hot};
        x += bw + k_recruit_gap;
    }
}

} // namespace

const header_recruits_record& header_recruits_drawn() { return recruits_record(); }

int player_runway_quarters(const world& w, const std::vector<float>& balance_history)
{
    float burn = 0.0f;
    if (!ledger_burn(w, burn))
        burn = balance_history.size() >= 2
                   ? balance_history.back() - balance_history[balance_history.size() - 2]
                   : 0.0f;
    if (burn >= 0.0f)
        return -1;
    return static_cast<int>(std::max(0.0f, player_treasury(w)) / -burn);
}

// Declared in header_panel.hpp; shared with the Budget ledger (BL-171) so both the
// header strip's CARGO figure and the ledger's Cargo Value use one valuation.
float player_cargo_value(const world& w)
{
    // BL-1265/BL-1269: no owner holds a stockpile any more — what it makes lands
    // on a market's shelf and is sold there (MARKETS.md § The shelf economy). The
    // goods the player still OWNS are its trades' cargo in transit, bought at the
    // source and sold on landing (TRADE.md § A trade), so that is what this
    // values: each in-flight convoy's cargo at its destination market's current
    // price — the price it will land into. BL-1406: the convoy's owner is the
    // player's ACTOR (its nation once folded); the seat corporation's id is kept
    // for a convoy dispatched before the fold.
    const entity_id actor = viewing_seat(w);
    float value = 0.0f;
    for (const convoy_component& c : w.convoys)
    {
        if ((c.corp != actor && c.corp != viewing_seat(w)) || c.cargo_qty <= 0.0f)
            continue;
        const auto mit = w.markets.find(c.dest_market);
        if (mit == w.markets.end())
            continue;
        value += c.cargo_qty * mit->second.price[static_cast<std::size_t>(c.cargo_resource)];
    }
    return value;
}

void draw_header_panel(const world& w,
                       const recipe_registry& reg,
                       const std::vector<float>& balance_history,
                       const std::vector<float>& net_history,
                       const economy_report& report,
                       float left,
                       float right)
{
    const float width = right - left;
    if (width <= 0.0f)
        return; // window too narrow to show the strip

    // Top-align with the identity card (y = 0) so the two read as one level band.
    ImGui::SetNextWindowPos({left, 0.0f});
    ImGui::SetNextWindowSize({width, header_panel_height});

    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar          |
        ImGuiWindowFlags_NoResize            |
        ImGuiWindowFlags_NoMove              |
        ImGuiWindowFlags_NoCollapse          |
        ImGuiWindowFlags_NoScrollbar         |
        ImGuiWindowFlags_NoNav               |
        ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoSavedSettings;

    // BL-1781 (STYLE.md § 1): the strip takes the chrome frame; the frame is its
    // background and border, so the window draws neither.
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin("##header_panel", nullptr, flags | ImGuiWindowFlags_NoBackground);
    ImGui::PopStyleVar();
    frame_current_window(ImGui::GetID("header_panel"));

    // Vertically centre the single content row within the tall strip: every piece
    // on the row is set on the strip's centre line in its own face (BL-1781).
    const float row_cy = header_panel_height * 0.5f;
    ImFont* const f_body = font_body();
    ImFont* const f_fig  = font_figure();
    ImFont* const f_lab  = font_label();

    // BL-1406: the TREASURY of the player's nation (HEADER.md § Contents). A
    // nation never runs into debt, so the figure has no negative state and the
    // old `[in debt]` flag retires with the corporation balance it flagged.
    const float treasury  = player_treasury(w);
    const float valuation = player_cargo_value(w);

    // Last-tick operating net: the Balance card's net (BL-1415, refunds excluded);
    // with no row this tick, the most recent step of the treasury series.
    const float series_step = balance_history.size() >= 2
                                  ? balance_history.back() - balance_history[balance_history.size() - 2]
                                  : 0.0f;
    float net = 0.0f;
    if (!ledger_net(w, net))
        net = series_step;
    // The runway's burn: the treasury's own movement (close less open), never the
    // operating NET — construction spends cash the operating figure leaves out.
    float burn = 0.0f;
    if (!ledger_burn(w, burn))
        burn = series_step;

    // Guaranteed-fit strip (LAYOUT.md container vocabulary): the strip never wraps
    // to a second line. The three treasury/net/cargo figures are bounded-length
    // (fmt::credits/rate abbreviate to a handful of characters) and always drawn in
    // full, so a load-bearing number is never silently clipped. The strip carries no
    // decorative element: the graph is the money figures' tooltip (BL-1512).
    const ImVec2 item_spacing = ImGui::GetStyle().ItemSpacing;

    // BL-177 — the runway read: how long the treasury lasts at the current burn.
    // Shown only while it MEANS something — burning cash. A growing treasury shows
    // nothing rather than a lying "infinite quarters" figure. When the treasury
    // runs out a losing building idles (NATIONS.md § What a nation owns); the
    // nation does not borrow, so there is no "already underwater" state.
    // BL-577: this tick's contract income, named in the tooltip because a one-off
    // payment breaks the "assumes the burn holds steady" premise.
    float subsidies = 0.0f;
    if (const auto bit = report.budgets.find(viewing_seat(w)); bit != report.budgets.end())
        subsidies = bit->second.subsidies;

    std::string runway_text;
    std::string runway_tip;
    bool        runway_urgent = false;
    const bool  runway_meaningful = burn < 0.0f;
    if (runway_meaningful)
    {
        const int quarters = static_cast<int>(std::max(0.0f, treasury) / -burn);
        char      buf[32];
        std::snprintf(buf, sizeof(buf), "%dmo", quarters); // BL-1642: months
        runway_text = buf;
        // Under two years of cushion is the point it needs acting on.
        runway_urgent = quarters < 24; // two years of months (BL-1642)
        char tip[320];
        if (subsidies > 0.0f)
            std::snprintf(tip, sizeof(tip),
                          "About %d months of cushion: treasury divided by how far it fell\n"
                          "last month, construction included. Assumes the burn holds steady - it moves as\n"
                          "prices, wages and upkeep change. Includes Cr %.0f of contract\n"
                          "income this month - a one-off payment, not a steady rate.\n"
                          "When the treasury runs out, a losing building idles.",
                          quarters, static_cast<double>(subsidies));
        else
            std::snprintf(tip, sizeof(tip),
                          "About %d months of cushion: treasury divided by how far it fell\n"
                          "last month, construction included. Assumes the burn holds steady - it moves as\n"
                          "prices, wages and upkeep change.\n"
                          "When the treasury runs out, a losing building idles.", quarters);
        runway_tip = tip;
    }

    // HEADER.md § Contents: TREASURY 1.2M (+34/mo)   |   CARGO 40K
    float used_width = face_w(f_lab, "TREASURY") + item_spacing.x +
                       face_w(f_fig, fmt::credits(treasury).c_str()) + item_spacing.x +
                       face_w(f_body, "(") +
                       face_w(f_fig, fmt::rate(net, "mo").c_str()) +
                       face_w(f_body, ")") +
                       face_w(f_body, "   |   ") + face_w(f_lab, "CARGO") + item_spacing.x +
                       face_w(f_fig, fmt::credits(valuation).c_str());

    const float available  = ImGui::GetContentRegionAvail().x;

    // BL-1472 — the recruit pools (HEADER.md § Contents, Recruits), read first: their
    // glyph-and-bar floor is RESERVED before the runway is fitted, because the bars
    // never drop (HEADER.md § Fit and degradation). The runway degrades into what is
    // left; it never draws under the readouts.
    const entity_id         nation = viewing_nation(w);
    const recruit_params&   rp     = reg.military().recruits;
    const recruit_readout   pools[3] = {
        read_recruit_pool(w, reg, nation, recruit_theatre::land, rp.land_per_base),
        read_recruit_pool(w, reg, nation, recruit_theatre::air, rp.air_per_base),
        sea_recruit_readout(w, reg, nation),
    };
    const float recruit_floor = k_recruit_lead + recruit_strip_width(pools, 2);
    const float money_room    = available - recruit_floor; // what the left run may take

    // BL-177 runway fit. Container 4 (LAYOUT.md) forbids silently truncating a header
    // figure, so this degrades in three honest steps:
    //   full   "   |   RUNWAY  12q"   - label and value
    //   value  "   |   12q"           - label dropped, value kept (tooltip explains)
    //   none                          - folded into the treasury's tooltip instead
    const float runway_sep_w   = face_w(f_body, "   |   ");
    const float runway_label_w = face_w(f_lab, "RUNWAY") + item_spacing.x;
    const float runway_val_w   = face_w(f_fig, runway_meaningful ? runway_text.c_str() : "36mo");
    {
        header_recruits_record& rec = recruits_record();
        rec.room        = money_room;
        rec.money_used  = used_width;
        rec.runway_full  = runway_sep_w + runway_label_w + runway_val_w;
        rec.runway_value = runway_sep_w + runway_val_w;
    }
    bool show_runway       = runway_meaningful;
    bool show_runway_label = false;
    if (show_runway)
    {
        if (used_width + runway_sep_w + runway_label_w + runway_val_w <= money_room)
        {
            show_runway_label = true;
            used_width += runway_sep_w + runway_label_w + runway_val_w;
        }
        else if (used_width + runway_sep_w + runway_val_w <= money_room)
        {
            used_width += runway_sep_w + runway_val_w;
        }
        else
        {
            show_runway = false; // no room at all — the treasury's tooltip carries it
        }
    }
    recruits_record().runway = !runway_meaningful ? -1 : !show_runway ? 0 : show_runway_label ? 2 : 1;

    // BL-1472 — the recruit readouts, step 2 of the ladder (HEADER.md § Fit and
    // degradation): resolved after the runway. "held / cap",
    // then the held figure alone, then glyph and bar only (the numbers move into each
    // readout's tooltip). The last step is the floor reserved above.
    int recruit_fit = 2;
    for (int f = 0; f < 2; ++f)
        if (used_width + k_recruit_lead + recruit_strip_width(pools, f) <= available)
        {
            recruit_fit = f;
            break;
        }
    used_width += k_recruit_lead + recruit_strip_width(pools, recruit_fit);

    // The one shared tooltip (HEADER.md § Contents, Ben, 2026-11-05): hovering the
    // treasury, its net or the cargo figure shows what that figure is and the graph
    // of recent treasuries. Where the strip could not draw the runway it says it here,
    // so the fact is never simply lost.
    const bool  runway_folded = runway_meaningful && !show_runway;
    // Each figure's hover graphs that figure's own trend (Ben, 2026-12-22): the net's is the
    // monthly net, not the treasury.
    const auto money_tooltip = [&](const char* what, bool carries_runway, bool of_net = false) {
        const std::vector<float>& series = of_net ? net_history : balance_history;
        if (!ImGui::IsItemHovered())
            return;
        ImGui::BeginTooltip();
        ImGui::TextUnformatted(what);
        if (series.size() >= 2)
            ImGui::PlotLines("##balance_spark", series.data(),
                             static_cast<int>(series.size()), 0, nullptr,
                             FLT_MAX, FLT_MAX, {ImGui::GetFontSize() * 16.0f, ImGui::GetFontSize() * 3.0f});
        if (carries_runway)
            ImGui::TextUnformatted(runway_tip.c_str());
        ImGui::EndTooltip();
        recruits_record().money_tip_frame = ImGui::GetFrameCount();
    };
    constexpr const char* k_treasury_tip = "Your nation's treasury. A nation never runs into debt.";
    constexpr const char* k_net_tip =
        "Last month's operating net: income, less expenditure, maintenance, wages,\n"
        "haulage, tariffs and research, plus tax income. Construction and refunds are\n"
        "not operating flows.";
    constexpr const char* k_cargo_tip = "Your trades' goods in transit, at the price where they land.";

    // --- Treasury ---
    field_label("TREASURY", row_cy);
    money_tooltip(k_treasury_tip, runway_folded);
    ImGui::SameLine();
    centre_line(f_fig, row_cy);
    ImGui::PushFont(f_fig);
    {
        // The figures draw through fit_text (BL-215): the drop ladder above runs
        // first, so elision is the genuine last resort container 4 permits.
        // A nation's treasury is never negative; an unfolded fixture's seat
        // corporation balance can be, and is not shown in the positive colour.
        ImGui::PushStyleColor(ImGuiCol_Text, treasury < 0.0f ? palette::negative : palette::positive);
        fit_text(text_box::header_strip, "header.treasury", fmt::credits(treasury).c_str(),
                 ImGui::GetContentRegionAvail().x);
        ImGui::PopStyleColor();
    }
    ImGui::PopFont();
    money_tooltip(k_treasury_tip, runway_folded);

    // --- Last-tick net, in brackets beside the treasury ---
    ImGui::SameLine();
    centre_line(f_body, row_cy);
    ImGui::TextDisabled("(");
    ImGui::SameLine(0.0f, 0.0f);
    centre_line(f_fig, row_cy);
    ImGui::PushFont(f_fig);
    {
        const ImU32 col = value_colour(fmt::sign_of(net));
        ImGui::PushStyleColor(ImGuiCol_Text, col);
        fit_text(text_box::header_strip, "header.net", fmt::rate(net, "mo").c_str(),
                 ImGui::GetContentRegionAvail().x);
        ImGui::PopStyleColor();
    }
    ImGui::PopFont();
    money_tooltip(k_net_tip, runway_folded, /*of_net=*/true);
    ImGui::SameLine(0.0f, 0.0f);
    centre_line(f_body, row_cy);
    ImGui::TextDisabled(")");

    // --- Cargo in transit, valued where it lands ---
    ImGui::SameLine(0.0f, 0.0f);
    centre_line(f_body, row_cy);
    ImGui::TextDisabled("   |   ");
    ImGui::SameLine(0.0f, 0.0f);
    field_label("CARGO", row_cy);
    money_tooltip(k_cargo_tip, false);
    ImGui::SameLine();
    centre_line(f_fig, row_cy);
    ImGui::PushFont(f_fig);
    fit_text(text_box::header_strip, "header.cargo", fmt::credits(valuation).c_str(),
             ImGui::GetContentRegionAvail().x);
    ImGui::PopFont();
    money_tooltip(k_cargo_tip, false);

    // --- BL-177: runway — how long the treasury lasts at the current burn ---
    if (show_runway)
    {
        ImGui::SameLine();
        centre_line(f_body, row_cy);
        ImGui::TextDisabled(show_runway_label ? "   |   " : "   |  ");
        if (show_runway_label)
        {
            ImGui::SameLine(0.0f, 0.0f);
            field_label("RUNWAY", row_cy);
        }
        ImGui::SameLine();
        const ImU32 col = runway_urgent ? palette::negative
                                        : ImGui::GetColorU32(ImGuiCol_Text);
        centre_line(f_fig, row_cy);
        ImGui::PushFont(f_fig);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(col), "%s", runway_text.c_str());
        ImGui::PopFont();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", runway_tip.c_str());
    }

    // --- BL-1472: the recruit readouts, flush to the strip's right edge ---
    {
        const ImVec2 wp    = ImGui::GetWindowPos();
        const float  right = wp.x + ImGui::GetWindowContentRegionMax().x;
        const float  cy    = wp.y + header_panel_height * 0.5f;
        draw_recruit_readouts(w, reg, nation, pools, recruit_fit, right, cy);
    }

    ImGui::End();
}

} // namespace ui
