#include "selection_card.hpp"
#include "core/viewer.hpp" // BL-1899: the viewing nation (app-side)
#include "ui_scale.hpp" // BL-1495: px, px_const

#include "selection.hpp"        // selection_kind_of — the open/kind gate
#include "selection_panel.hpp"  // draw_selection_content — the card body
#include "chrome_frame.hpp"     // frame_current_window: the band takes the chrome frame (BL-1781)
#include "style.hpp"            // the chrome tokens (STYLE.md § 3)

#include <imgui_internal.h>     // ImHashStr: the frame's stable wear seed

namespace ui {

namespace {

constexpr px_const kPad      {10.0f};
// Square corners (Ben, 2026-11-22): the band meets the column, the minimap and the
// screen's foot, and a rounded corner let the map show through at all four.
constexpr px_const kRounding {0.0f};

} // namespace

void draw_selection_band(world& w, const recipe_registry& reg,
                         const economy_report& report,
                         ui_state& ui,
                         ImVec2 band_origin, ImVec2 band_size)
{
    // The band is ALWAYS open (BL-266) — there is no dismissal and no hide state.
    // It never renders selection_kind::none: with no (valid) selection it rests on
    // the player's own corporation instead. The enumerator stays (other callers
    // use it); ui.selected_entity itself is left null, so deselect — "stop looking
    // at that, back to looking at yourself" — remains representable.
    entity_id sel = ui.selected_entity;
    if (sel == null_entity || selection_kind_of(w, sel) == selection_kind::none)
    {
        // BL-1406 (SELECTION.md § Resting state): the band rests on the player's
        // NATION, through the same builder a nation selection uses; the seat
        // corporation only where no nation resolves (a bare fixture).
        const entity_id pn = viewing_nation(w);
        sel = (pn != null_entity) ? pn : viewing_seat(w);
    }

    // A DEPOSIT or PLATE selection reaches here with `selected_entity` null and is
    // substituted above like any other empty selection — harmlessly, because
    // draw_selection_content dispatches on the region fields BEFORE it looks at
    // the entity and returns without reading `sel` (BL-671). Worth stating: this
    // substitution is what made a plate press show the previous card, which is
    // what NR-697 was reporting.

    // ── Placement (BL-213) ──
    // Fixed: fills the exact rect the caller computed (bottom band, between the
    // shell column and the right chrome column). No click-anchoring, no
    // clamping — the band is always the same rect regardless of where the
    // selecting click landed.
    ImGui::SetNextWindowPos(band_origin, ImGuiCond_Always);
    ImGui::SetNextWindowSize(band_size, ImGuiCond_Always);

    // Inputs are ALLOWED (unlike the transient hover card): the band hosts action
    // buttons routed through the deferred pending_* seams. No title bar / move /
    // resize / scroll — the content owns its own inner scroll regions.
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar
                                 | ImGuiWindowFlags_NoResize
                                 | ImGuiWindowFlags_NoMove
                                 | ImGuiWindowFlags_NoCollapse
                                 | ImGuiWindowFlags_NoNav
                                 | ImGuiWindowFlags_NoScrollbar
                                 | ImGuiWindowFlags_NoScrollWithMouse
                                 | ImGuiWindowFlags_NoBringToFrontOnFocus
                                 | ImGuiWindowFlags_NoSavedSettings
                                 | ImGuiWindowFlags_NoBackground; // BL-1781: the frame draws it

    // BL-1781 (STYLE.md § 1): the band takes the chrome frame - no ImGui background or
    // border; the padding clears the 4 px bezel, so the content lays out in the well.
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, kRounding);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,  { kPad, kPad });
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    if (ImGui::Begin("##selection_band", nullptr, flags))
    {
        static const ImGuiID frame_id = ImHashStr("selection_band");
        frame_current_window(frame_id);
        // The card's column scrollers would paint over the well's scanlines.
        ImGui::PushStyleColor(ImGuiCol_ChildBg, style::alpha(style::well, 0.0f));
        // The content function draws ui.selected_entity, so the resting
        // substitution is applied for the draw and restored after — unless the
        // content itself re-pointed the selection (e.g. a tile card building button, BL-1312).
        const entity_id real_sel = ui.selected_entity;
        ui.selected_entity       = sel;
        draw_selection_content(w, reg, report, ui);
        if (ui.selected_entity == sel)
            ui.selected_entity = real_sel;
        ImGui::PopStyleColor();
    }
    ImGui::End();

    ImGui::PopStyleVar(3);

    // NB: Esc is handled by app.cpp (it must take precedence over the system-menu
    // toggle). The band does not
    // consume Esc itself — doing so would double-fire with the app's SDL handler.
}

} // namespace ui
