#include "nav_pane.hpp"
#include "ui_scale.hpp" // BL-1495: px

#include "chrome_frame.hpp" // BL-1781: the rail takes the chrome frame
#include "icons.hpp"
#include "presentation.hpp"
#include "style.hpp"
#include "audio/ui_cues.hpp" // SOUND.md: the press sounds on mouse down

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <vector>

namespace ui {

namespace {

/// SOUND.md: a rail slot's press sounds on mouse down - closing its ledger if it is open,
/// opening it otherwise (close_all_panels leaves nothing else standing).
void hint_slot(const char* id, bool open)
{
    audio::hint_ui(ImGui::GetID(id), open ? "ui_ledger_close" : "ui_ledger_open");
}

/// A rail slot's hover text: the slot's name, then one line saying what the
/// system is FOR (BL-174). The rail is icon-only per LAYOUT.md container 8 — at
/// 56 px there is no room for a label without silently truncating it — so the
/// tooltip is where a slot explains itself, and it is the only place it can.
///
/// Drawn through BeginItemTooltip + PushTextWrapPos rather than SetItemTooltip:
/// container 8 declares "tooltips wrap", but SetItemTooltip sizes the box to the
/// text and never wraps, so the rail did not implement its own stated policy.
void slot_tooltip(const char* title, const char* blurb, bool reserved)
{
    if (!ImGui::BeginItemTooltip())
        return;
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 16.0f);
    ImGui::TextUnformatted(title);
    ImGui::Separator();
    ImGui::TextWrapped("%s", blurb);
    if (reserved)
        ImGui::TextDisabled("Not yet built.");
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

/// Whether rail slot @p slot (1-based) has its ledger open.
bool slot_open(const ui_state& s, int slot)
{
    switch (slot)
    {
    case 1:  return s.show_corporation_panel;
    case 2:  return s.show_balance_ledger;
    case 3:  return s.show_construction_panel;
    case 4:  return s.show_tech_tree;
    case 5:  return s.show_market_ledger;
    case 6:  return s.show_convoys_ledger;
    case 7:  return s.show_military_ledger;
    case 8:  return s.show_diplomacy_ledger;
    case 9:  return s.show_space_ledger;
    case 10: return s.show_tile_ledger;
    case 11: return s.show_generation_ledger;
    case 12: return s.show_decision_feed;
    case 13: return s.show_strategy_readout;
    default: return false;
    }
}

/// A control plate (STYLE.md § 5): top-left and bottom-right corners cut, 1 px border.
void slot_plate(ImDrawList* dl, ImVec2 a, ImVec2 z, ImU32 fill, ImU32 edge)
{
    const float c = std::min(static_cast<float>(style::button_cut), 0.5f * (z.x - a.x));
    const ImVec2 pts[6] = {{a.x + c, a.y}, {z.x, a.y}, {z.x, z.y - c},
                           {z.x - c, z.y}, {a.x, z.y}, {a.x, a.y + c}};
    dl->AddConvexPolyFilled(pts, 6, fill);
    // The border sits half a pixel inside so it lands on whole pixels.
    const ImVec2 e[6] = {{a.x + c, a.y + 0.5f}, {z.x - 0.5f, a.y + 0.5f}, {z.x - 0.5f, z.y - c},
                         {z.x - c, z.y - 0.5f}, {a.x + 0.5f, z.y - 0.5f}, {a.x + 0.5f, a.y + c}};
    dl->AddPolyline(e, 6, edge, ImDrawFlags_Closed, 1.0f);
}

/// Where each rail slot was drawn on the last frame, in slot order (index 0 =
/// slot 1). File-static rather than ui_state: it is a harness affordance owned by
/// the rail, and no game code reads it.
std::vector<ImVec2> g_slot_centres;

} // namespace

bool nav_slot_centre(int slot, float& out_x, float& out_y)
{
    if (slot < 1 || static_cast<std::size_t>(slot) > g_slot_centres.size())
        return false;
    const ImVec2 c = g_slot_centres[static_cast<std::size_t>(slot - 1)];
    out_x = c.x;
    out_y = c.y;
    return true;
}

/// Close every nav-pane panel so at most one is open at a time. Call before
/// toggling a slot ON; skip when toggling OFF (the toggle handles that itself).
void close_all_panels(ui_state& state)
{
    state.show_corporation_panel = false;
    state.show_balance_ledger    = false;
    state.show_market_ledger     = false;
    state.show_convoys_ledger    = false; // Convoys ledger (BL-689), slot 6
    state.show_military_ledger   = false; // Military ledger, slot 7 (Ben, 2026-10-27)
    state.show_diplomacy_ledger  = false; // Diplomacy ledger, slot 8 (Ben, 2026-10-30)
    state.show_space_ledger      = false; // Space ledger, slot 9 (ledgers/space.md)
    state.show_construction_panel = false;
    state.show_tile_ledger       = false;
    state.show_generation_ledger = false;
    // BL-1406: the Company ledger, the corporations table and the Acquisitions
    // ledger retired with the firms; their flags and subjects went with them.
    state.show_decision_feed     = false; // AI decision feed (BL-407)
    state.show_strategy_readout  = false; // Strategy readout (BL-411)
    // BL-310 round 4: the tech-tree era-selector menu is now a real shell-
    // column occupant (draw_tech_tree_menu), so it must yield to every other
    // ledger the same way they yield to it — its canvas takeover closes with it.
    state.show_tech_tree         = false;
}

bool any_selection(const ui_state& state)
{
    return state.selected_entity != null_entity || state.selected_province != 0u
        || state.has_battle_selection() || state.has_front_selection()
        || state.has_deposit_selection() || state.has_plate_selection()
        || state.selection_unit_group || state.selected_convoy != 0;
}

void clear_selection_to_resting(ui_state& state)
{
    state.selected_entity      = null_entity;
    state.selected_province    = 0u;
    state.province_sync_entity = null_entity;
    state.selection_cycle_tile = null_entity;
    state.selection_unit_group = false;
    state.selected_units.clear();
    state.selection_army_group = null_entity; // BL-1737
    state.clear_battle_selection();
    state.clear_front_selection();
    state.clear_lens_region_selection();
}

bool any_panel_open(const ui_state& state)
{
    return state.show_corporation_panel ||
           state.show_balance_ledger    ||
           state.show_market_ledger     || state.show_convoys_ledger ||
           state.show_military_ledger   || state.show_diplomacy_ledger ||
           state.show_space_ledger      ||
           state.show_construction_panel ||
           state.show_tile_ledger       ||
           state.show_generation_ledger || state.show_tech_tree ||
           state.show_decision_feed     || state.show_strategy_readout;
}

void draw_nav_pane(ui_state& state, float top_offset)
{
    // A PAIRED LEDGER DISARMS ITS LENS ON CLOSE (Ben, 2026-10-13: "when the market
    // ledger closes, this should also deactivate the lens", then "they should match
    // the market" for Convoys and History). Taken on the edge, so every route that
    // closes the ledger is covered, and only while the lens is still the one the
    // ledger arms — a lens the player picked meanwhile, or the one a newly opened
    // ledger just armed, is left alone. LENSES.md § The other direction.
    const auto disarm_on_close = [&state](bool& was_open, bool open, overlay_mode lens) {
        if (was_open && !open && state.overlay == lens)
            state.overlay = overlay_mode::none;
        was_open = open;
    };
    disarm_on_close(state.market_ledger_was_open,  state.show_market_ledger,  overlay_mode::market);
    disarm_on_close(state.convoys_ledger_was_open, state.show_convoys_ledger, overlay_mode::trade_flow); // BL-1729
    disarm_on_close(state.tile_ledger_was_open,    state.show_tile_ledger,    overlay_mode::continent);

    // A LENS REGION DOES NOT OUTLIVE ITS LENS (BL-1864). A deposit is something
    // only the Resource lens draws, a plate only the Continent lens; once that
    // lens is off - by any route: the lens bar, a ledger disarming it, a key, a
    // script - the band must not keep drawing a region the map no longer shows,
    // and the next ground press must reach the tile card. Checked every frame
    // here because the shell is always drawn, where the lens can close from a
    // dozen places.
    if (state.has_deposit_selection() && state.overlay != overlay_mode::resource)
        state.selected_deposit_resource = -1;
    if (state.has_plate_selection() && state.overlay != overlay_mode::continent)
        state.selected_plate = -1;

    const ImVec2 disp = ImGui::GetIO().DisplaySize;

    ImGui::SetNextWindowPos({0.0f, top_offset});
    ImGui::SetNextWindowSize({nav_pane_width, disp.y - top_offset});

    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar          |
        ImGuiWindowFlags_NoResize            |
        ImGuiWindowFlags_NoMove              |
        ImGuiWindowFlags_NoCollapse          |
        ImGuiWindowFlags_NoScrollbar         |
        ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoSavedSettings;

    // Tight padding so square icon slots fill the narrow rail.
    // Both clear the 4 px bezel. BL-1781 (STYLE.md § 1): the rail takes the chrome
    // frame, which is its background and border.
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ui::px(6.0f, 8.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin("##nav_pane", nullptr, flags | ImGuiWindowFlags_NoBackground);
    ImGui::PopStyleVar();
    frame_current_window(ImGui::GetID("nav_pane"));

    // The slots draw their own plates (STYLE.md § 5), so the Selectable's own
    // header fills stand down.
    ImGui::PushStyleColor(ImGuiCol_Header,        IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_HeaderActive,  IM_COL32(0, 0, 0, 0));

    // NINE curated slots from MENU.md § Menu set and ordering, then a
    // three-slot developer/observability tail (10-12). The tail is the foot of
    // the rail; nothing is appended below it.
    // Live slots toggle their panel, and every slot carries its OWN glyph so the
    // rail teaches the shape of the game rather than showing a row of identical
    // blanks (BL-174). Research provisionally hosts a homeless surface — the
    // tech-tree mock (BL-310) — keeping its real subject's name and glyph.
    //
    // BL-174 dropped a disabled placeholder that had no glyph and no tooltip, so
    // it was pure noise a new player could not interpret.
    //
    // Slot 10 is the opposite of what BL-174 removed: a LIVE slot with its own
    // glyph and tooltip, hosting the Generation Ledger (BL-303). It heads the
    // tail deliberately — it is a developer tuning surface rather than a player
    // system, so it sits after MENU.md's curated player slots rather than
    // displacing any of them.
    //
    // Slot 11 (BL-407, the AI decision feed) follows the same precedent: an
    // observability surface, not a player system, so it takes the tail rather
    // than displacing any of the curated player slots. The tail is where the
    // developer/observability surfaces live, which is a legible rule — keep new
    // ones going there rather than interleaving them.
    //
    // Slot 12 (BL-411, the Strategy readout) is the third tail occupant under
    // that rule: the feed's aggregate companion — verb mix, spend buckets and
    // reason tally per corp, the SHAPE of a run where the feed lists the moves.
    // It is the LAST slot; see MENU.md's slot table.
    //
    // ── ACQUISITIONS IN, ECONOMY OUT (Ben, 2026-08-29) ────────────────────
    // Acquisitions is INSERTED at slot 5, above Market. That is an insertion
    // rather than another append, and Ben's call, because the ledger is a
    // *curated player system* and appending it would have put it after the
    // developer/observability tail — teaching the rail that a player system sits
    // below the tuning surfaces. Above Market is where it belongs on its own
    // terms too: buying a firm is the largest single thing a player's money
    // does, and it reads before the market it is priced from.
    //
    // The Economy panel is GONE, not relocated: each of its three views turned
    // out to be answered better elsewhere, and two of them disclosed rival
    // figures the competitor-visibility rule forbids. It had provisionally
    // occupied slot 3 under the name of its unbuilt subject, Workforce; with
    // the panel deleted that subject has no occupant and no reason to hold a
    // slot, so Construction takes 3 and everything below shifts up one.
    //
    // ── CONVOYS IN AT SLOT 7 (Ben, 2026-08-29: "give convoys a slot, put it
    // after market") ──────────────────────────────────────────────────────────
    // A second INSERTION rather than an append, for the same reason Acquisitions
    // was one: Convoys is a curated player system, and appending it would have
    // put it below the developer/observability tail. Directly after Market keeps
    // the commercial run of the rail together — Acquisitions, Market, Convoys —
    // while giving the logistics read its own door and its own lens.
    //
    // It was the Market ledger's third tab and had to leave: the Goods
    // flattening (BL-686) deletes that tab strip, so without a slot Convoys is a
    // regression. Everything from Corp. Strategy down shifts one — Corp.
    // Strategy 8, Diplomacy 9, History 10, the developer tail 11-13. See
    // MENU.md's slot table, which already describes this.
    //
    // ── CONTRACTS OUT (BL-693) ────────────────────────────────────────────────
    // The mercenary contract — the SELL side of CONTRACTS.md — is retired, so
    // its ledger and its slot go with it. It had been APPENDED after the
    // developer tail at 14 rather than inserted, which is why its removal is the
    // one rail change of this sprint that renumbers nothing: every slot below it
    // keeps the number it had. Procurement, the BUY side, is untouched — it has
    // never had a rail slot and CONCEPT.md's player identity rests on it.
    //
    // ── SLOT 5 RETIRED, EVERYTHING MOVES UP (Ben, 2026-10-24: "we can retire
    // rail slot 5, and move everything up") ─────────────────────────────────
    // Slot 5 had held the Acquisitions ledger, which retired with the buyout
    // (BL-1406), and was left inert so nothing below would renumber. It is gone
    // now: Market 5, Convoys 6, Corp. Strategy 7, Diplomacy 8, History 9, the
    // developer tail 10-12. Nothing persists a slot index (saves carry no UI
    // state; verify presses by `nav_slot`), so no old index needs mapping.
    // Diplomacy (now 8) stays as the dim reserved slot it was. Corp. Strategy
    // retired with the corporations; Military took slot 7 (Ben, 2026-10-27).
    //
    //
    // ── SPACE IN AT SLOT 9 (docs/ui/ledgers/space.md) ─────────────────────────
    // An INSERTION, by MENU.md's rule: near space is a curated player system, so
    // it sits among the curated slots rather than below the developer tail. It
    // follows Diplomacy because it is the last system the campaign reaches.
    // History moves to 10 and the developer tail to 11-13.
    //
    // The rail is thirteen slots: ten curated, plus the 11-13 developer tail.
    constexpr int tab_count = 13;

    // Square slots; Selectable treats a nonzero size as literal, so derive the
    // rail width explicitly rather than passing -1.
    // THE RAIL MUST FIT ITS SLOT COUNT AT THE 1280x720 FLOOR, and at fourteen
    // slots it no longer did by default. Measured 2026-08-30, before this clamp:
    // the pitch was a fixed 48 px (a 44 px square plus 4 px spacing), slot 1's
    // centre sat at y=122, and the fourteenth landed at y=746 against a 720 px
    // screen — 26 px past the bottom edge. That slot was DRAWN and unreachable;
    // ImGui's hit-test rejects a press outside the window, so it did nothing at
    // all. At 1920x1080 the identical layout was fine, which is why a capture at
    // one resolution could never have shown it.
    //
    // The count has since come back down, so the clamp does not currently bind
    // at 720p. It stays because the failure it prevents is a property of the
    // FIXED pitch, not of any particular count — `nav_rail_fit.lua` is the check.
    //
    // So the square is derived from the height the rail actually has, CAPPED at
    // the width (its natural size). Nothing changes where there is room — at
    // 1080p the cap binds and the rail is pixel-identical — and where there is
    // not, the slots compress instead of the last one falling off the screen.
    // That also makes the next insertion safe by construction rather than by
    // someone remembering to re-measure.
    const float avail_x   = ImGui::GetContentRegionAvail().x;
    const float avail_y   = ImGui::GetContentRegionAvail().y;
    const float spacing_y = ImGui::GetStyle().ItemSpacing.y;
    const float fit_size  = avail_y / static_cast<float>(tab_count) - spacing_y;
    const float slot_size = std::max(ui::px(16.0f), std::min(avail_x, fit_size));
    ImDrawList* dl        = ImGui::GetWindowDrawList();

    g_slot_centres.clear();
    g_slot_centres.reserve(static_cast<std::size_t>(tab_count));

    for (int slot = 1; slot <= tab_count; ++slot)
    {
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        // Recorded for `nav_slot_centre` — the drawn position, so a verify press
        // exercises the real slot->surface mapping rather than a recomputation of
        // it (NR-716).
        g_slot_centres.push_back({p0.x + slot_size * 0.5f, p0.y + slot_size * 0.5f});

        char id[16];
        std::snprintf(id, sizeof(id), "##nav%d", slot);

        switch (slot)
        {
        case 1: // Corporation overview (BL-022)
            hint_slot(id, state.show_corporation_panel);
            if (ImGui::Selectable(id, state.show_corporation_panel, 0, {slot_size, slot_size})) {
                const bool was_open = state.show_corporation_panel;
                close_all_panels(state);
                state.show_corporation_panel = !was_open;
            }
            slot_tooltip("Nation overview", "How well your nation is doing - its treasury, what it earns and what it spends.", false);
            break;
        case 2: // Budget (BL-028)
            hint_slot(id, state.show_balance_ledger);
            if (ImGui::Selectable(id, state.show_balance_ledger, 0, {slot_size, slot_size})) {
                const bool was_open = state.show_balance_ledger;
                close_all_panels(state);
                state.show_balance_ledger = !was_open;
            }
            slot_tooltip("Budget", "Income, costs, and where the money went.", false);
            break;
        // Construction moves UP to slot 3 (Ben, 2026-08-29). It sits third
        // because it is what the player does with the money slots 1 and 2 have
        // just accounted for — own, budget, build — and because the slot's
        // former occupant was a provisional host for a panel that no longer
        // exists.
        case 3: // Construction (BL-029, renamed BL-143)
            hint_slot(id, state.show_construction_panel);
            if (ImGui::Selectable(id, state.show_construction_panel, 0, {slot_size, slot_size})) {
                const bool was_open = state.show_construction_panel;
                close_all_panels(state);
                state.show_construction_panel = !was_open;
            }
            slot_tooltip("Construction", "What you are building now, and the buildings you own.", false);
            break;
        case 4: // Research (BL-1276): the research panel — the Digitisation
                // tree's ring on the canvas, the mode strip and the seat's
                // nation's queue in the column. Same flag F9 drives.
            hint_slot(id, state.show_tech_tree);
            if (ImGui::Selectable(id, state.show_tech_tree, 0, {slot_size, slot_size})) {
                const bool was_open = state.show_tech_tree;
                close_all_panels(state);
                state.show_tech_tree = !was_open;
            }
            slot_tooltip("Research",
                         "Which technologies your nation can reach, and when your plan arrives.",
                         false);
            break;
        case 5: // Market Ledger (BL-027)
            hint_slot(id, state.show_market_ledger);
            if (ImGui::Selectable(id, state.show_market_ledger, 0, {slot_size, slot_size})) {
                const bool was_open = state.show_market_ledger;
                close_all_panels(state);
                state.show_market_ledger = !was_open;
                // ARM THE PRICE WASH ON OPEN (market.md § 3; Ben, 2026-08-30:
                // "when we open the market ledger, we should also activate the
                // market lens"). The catchment tint is the map twin of this list
                // — LENSES.md's routing table already sends a click on it BACK
                // here, so this closes a loop that was only ever built one way.
                //
                // Fixed across both views, not sub-view-following: Goods and
                // Trades are both single-market reads the wash reinforces. Armed
                // on OPEN here; disarmed on CLOSE at the top of draw_nav_pane.
                if (state.show_market_ledger)
                    state.overlay = overlay_mode::market;
            }
            slot_tooltip("Market Ledger", "Prices, supply and demand on the bodies you trade on.", false);
            break;
        case 6: // Convoys ledger (BL-689) — directly after Market
            hint_slot(id, state.show_convoys_ledger);
            if (ImGui::Selectable(id, state.show_convoys_ledger, 0, {slot_size, slot_size})) {
                const bool was_open = state.show_convoys_ledger;
                close_all_panels(state);
                state.show_convoys_ledger = !was_open;
                // ARM THE TRADE FLOW LENS ON OPEN (BL-1729, Ben 2026-11-22: "wire the
                // convoys tab to the trade flow lens"; it armed Supply-routes before).
                // The list and the lens answer the same question in two registers,
                // and the lens is where convoys draw (LENSES.md § The other
                // direction). Armed on OPEN here; disarmed on CLOSE at the top of
                // draw_nav_pane.
                if (state.show_convoys_ledger)
                    state.overlay = overlay_mode::trade_flow;
            }
            slot_tooltip("Convoys",
                         "What is on its way, and what it is costing you.", false);
            break;
        // Military (Ben, 2026-10-27) — where the reserved Corp. Strategy stood;
        // that subject retired with the corporations. Recruit and Design tabs
        // (docs/ui/ledgers/military.md). No lens on open (§ 3).
        case 7:
            hint_slot(id, state.show_military_ledger);
            if (ImGui::Selectable(id, state.show_military_ledger, 0, {slot_size, slot_size})) {
                const bool was_open = state.show_military_ledger;
                close_all_panels(state);
                state.show_military_ledger = !was_open;
            }
            slot_tooltip("Military", "What force you can raise, where, and at what cost - and what it is raised with.", false);
            break;
        // The Diplomacy slot (8 since slot 5 retired, 2026-10-24) STOPPED BEING
        // PROVISIONAL on 2026-08-29. It used to host the
        // all-corporations balance table as a stand-in, and the note here said the
        // slot kept its real subject's name so the rail would not start teaching
        // "Diplomacy = a balance table". BL-674 (diplomacy by stance) made the
        // surface match the label instead: the list is filtered to corporations,
        // grouped Friends / Hostile / Neutral, and each row carries the stance
        // verbs. The financial half it used to carry moved to the Acquisitions
        // ledger's profitability fold-out, which is why this could stop being a
        // balance table at all.
        // BL-1406: the corporation stance table retired with the corporation
        // (ledgers/corporation.md § Slot 8, retired). The slot is live again under
        // the nation-grain Diplomacy ledger (Ben, 2026-10-30; ledgers/diplomacy.md):
        // Nations and Wars. The Nations view arms the Nations lens (§ 3), on the edge the
        // ledger's own draw watches (BL-1511).
        case 8:
            hint_slot(id, state.show_diplomacy_ledger);
            if (ImGui::Selectable(id, state.show_diplomacy_ledger, 0, {slot_size, slot_size})) {
                const bool was_open = state.show_diplomacy_ledger;
                close_all_panels(state);
                state.show_diplomacy_ledger = !was_open;
            }
            slot_tooltip("Diplomacy", "Who you could fight, who might fight you, and what it would cost.", false);
            break;
        case 9: // Space ledger (ledgers/space.md): Launch / Assets / Stations / Crew. No lens on open.
            hint_slot(id, state.show_space_ledger);
            if (ImGui::Selectable(id, state.show_space_ledger, 0, {slot_size, slot_size})) {
                const bool was_open = state.show_space_ledger;
                close_all_panels(state);
                state.show_space_ledger = !was_open;
            }
            slot_tooltip("Space", "What your nation has in space, and what it can launch next.", false);
            break;
        case 10: // History (Tile Ledger lives here per MENU.md renaming)
            hint_slot(id, state.show_tile_ledger);
            if (ImGui::Selectable(id, state.show_tile_ledger, 0, {slot_size, slot_size})) {
                const bool was_open = state.show_tile_ledger;
                close_all_panels(state);
                state.show_tile_ledger = !was_open;
            }
            slot_tooltip("History", "How this world was generated - its biography and its numbers.", false);
            break;
        case 11: // Generation Ledger (BL-303) — the developer tuning surface
            hint_slot(id, state.show_generation_ledger);
            if (ImGui::Selectable(id, state.show_generation_ledger, 0, {slot_size, slot_size})) {
                const bool was_open = state.show_generation_ledger;
                close_all_panels(state);
                state.show_generation_ledger = !was_open;
            }
            slot_tooltip("Generation Ledger", "Why a tile generated as it did - the per-pass derivation and the body's histograms.", false);
            break;
        case 12: // AI decisions (BL-407) — the scorer's rationale, finally readable
            hint_slot(id, state.show_decision_feed);
            if (ImGui::Selectable(id, state.show_decision_feed, 0, {slot_size, slot_size})) {
                const bool was_open = state.show_decision_feed;
                close_all_panels(state);
                state.show_decision_feed = !was_open;
            }
            slot_tooltip("AI decisions", "What the rival nations decided, and how close the call was.", false);
            break;
        case 13: // Strategy readout (BL-411) — the shape of each corp's run
            hint_slot(id, state.show_strategy_readout);
            if (ImGui::Selectable(id, state.show_strategy_readout, 0, {slot_size, slot_size})) {
                const bool was_open = state.show_strategy_readout;
                close_all_panels(state);
                state.show_strategy_readout = !was_open;
            }
            slot_tooltip("Strategy readout", "What strategy is emerging - each corporation's decision mix, spend priorities and reasons over the recent run.", false);
            break;
        default: // Unreachable — tab_count is 13 and every slot is handled above.
            break;
        }

        // Glyph centred on the slot. Every slot draws its OWN glyph (BL-174):
        // live slots in the bright stroke, reserved slots in the dim one so
        // "not yet available" is carried by colour while the shape still says
        // WHICH system the slot is for. The tooltips ("Research (coming)", …)
        // already named them; the glyphs now agree.
        // BL-1781 (STYLE.md § 5): the slot's plate. The OPEN slot is the one filled
        // control - solid amber, its glyph knocked out dark; an idle slot is a
        // well_alt plate with a rule border, lit to bezel_hi on hover and stepped
        // down to bezel_lo while pressed.
        const bool open_now = slot_open(state, slot);
        const bool hot      = ImGui::IsItemHovered();
        const bool pressed  = ImGui::IsItemActive();
        {
            const ImVec2 a = p0, z = {p0.x + slot_size, p0.y + slot_size};
            ImU32 fill = style::well_alt, edge = style::rule;
            if (open_now)     { fill = style::amber; edge = style::amber; }
            else if (pressed) { fill = style::bezel_lo; edge = style::bezel_lo; }
            else if (hot)     { fill = style::mix(style::well_alt, style::ink, style::hover_lift); edge = style::bezel_hi; }
            slot_plate(dl, a, z, fill, edge);
        }

        const float  sink   = pressed && !open_now ? ui::px(1.0f) : 0.0f; // pressed: content 1 px down
        const ImVec2 centre = {p0.x + slot_size * 0.5f, p0.y + slot_size * 0.5f + sink};
        const float  r      = slot_size * 0.30f;
        const ImU32  dim    = style::faint;
        const ImU32  closed = style::ink;
        const ImU32  open   = style::bezel_lo;

        // Which system am I in? The OPEN slot's plate is filled amber and its glyph
        // knocked out dark (BL-174's question, STYLE.md § 5's answer).
        const auto lit = [&](bool is_open) { return is_open ? open : closed; };

        switch (slot)
        {
        case 1: icons::corporation(dl, centre, r, lit(state.show_corporation_panel));  break;
        case 2: icons::ledger(dl, centre, r, lit(state.show_balance_ledger));          break;
        // Slot 3 draws the factory, NOT building(processing_facility): that glyph
        // is a plain filled square, and slot 1's corporation seal is the same
        // square with a ~4.6 px dot — at the rail's radius the two were one
        // silhouette, which is exactly the collision BL-174 exists to fix.
        case 3: icons::industry(dl, centre, r, lit(state.show_construction_panel));    break;
        case 4: icons::research(dl, centre, r, lit(state.show_tech_tree)); break;  // Research (BL-310)
        case 5: icons::market(dl, centre, r, lit(state.show_market_ledger));           break;
        // Slot 6 draws `icons::convoy` — the same rightward chevron the canvases
        // already use to mark cargo in transit, so the rail slot and the thing it
        // lists share a silhouette (convoys.md § 5). No new glyph: BL-174 asks
        // each slot for its own shape, and this one already exists and already
        // means exactly this. It cannot collide with slot 5's market bars or
        // slot 7's shield at rail radius.
        case 6: icons::convoy(dl, centre, r, lit(state.show_convoys_ledger));          break;
        // Slot 7 draws the military base's own filled shield, so the ledger and
        // the building it raises force at share a silhouette (MENU.md § The tail).
        case 7: icons::building(dl, centre, r, building_type::military_base, resource_type::iron_ore,
                                lit(state.show_military_ledger));                break;  // Military
        case 8: icons::diplomacy(dl, centre, r, lit(state.show_diplomacy_ledger)); break;  // Diplomacy
        // Slot 9 draws a satellite (body, boom, two panel wings, tilted): the
        // thing the ledger launches, and no other slot's silhouette.
        case 9: icons::satellite(dl, centre, r, lit(state.show_space_ledger));          break;  // Space
        case 10: icons::history(dl, centre, r, lit(state.show_tile_ledger));            break;
        // The plate glyph: this ledger's subject is the generated ground itself,
        // and the Continent lens already teaches that shape as "how the surface
        // came to be" rather than as a live economic read.
        case 11: icons::continent(dl, centre, r, lit(state.show_generation_ledger));   break;
        // Slot 11 draws the pennant the retired Corp. Strategy slot drew dim: its
        // subject is the strategic decision that slot was reserved for, read
        // rather than set. Slot 7 is Military now, with the shield.
        case 12: icons::strategy(dl, centre, r, lit(state.show_decision_feed));        break;
        // The readout gets its OWN glyph (the axis-and-tally-bars readout mark)
        // rather than a third borrow of `strategy` — slot 11 already lights that
        // pennant, and two lit slots sharing a silhouette is exactly the
        // collision BL-174 exists to prevent.
        case 13: icons::readout(dl, centre, r, lit(state.show_strategy_readout));      break;
        default: icons::placeholder(dl, centre, r, dim); break;
        }
    }

    ImGui::PopStyleColor(3);
    ImGui::End();
    ImGui::PopStyleVar();
}

} // namespace ui
