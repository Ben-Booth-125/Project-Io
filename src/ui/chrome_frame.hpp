#pragma once

#include <imgui.h>
#include <imgui_internal.h> // ImRect

/// **The chrome frame (BL-1780; docs/ui/STYLE.md § 2).**
///
/// One procedural frame for every framed shell surface: a chamfered octagon, a bezel ring
/// with three flat hairlines, recessed edge notches, seeded wear on the ring and scanlines
/// over the well - and the lighter card form (§ 2.6) for hover and floating cards. No
/// texture atlas; every length goes through the style tokens and so scales with the UI.
///
/// Deterministic: a panel's wear comes from a generator seeded by its stable id and is
/// cached per (id, size, scale), so the same id at the same size draws the same pixels
/// every frame and every run.
namespace ui {

/// Draws the panel frame into @p dl over @p r; returns the WELL rect content lays out in.
ImRect draw_panel_frame(ImDrawList* dl, const ImRect& r, ImGuiID stable_id);

/// Draws the card form over @p r; returns the inner content rect (inset by a small padding).
ImRect draw_card_frame(ImDrawList* dl, const ImRect& r);

/// Frames the current ImGui window. Call right after Begin() of a window created with
/// ImGuiWindowFlags_NoBackground and WindowBorderSize 0, before any widget. Returns the well.
ImRect frame_current_window(ImGuiID stable_id);

} // namespace ui
