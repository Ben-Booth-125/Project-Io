#pragma once

// ---------------------------------------------------------------------------
// The battle viewer (BL-1750; docs/ui/SELECTION.md § The battle viewer).
//
// What it answers: how is this fight going, sub-unit by sub-unit, and how did it
// get here? A popup over the canvas, opened by a press on the battle mark on the
// contact edge, closed by a second press on it or by its close box. It REPLAYS the
// battle's own day record (`active_battle::days`, and a concluded battle's
// `battle_dispatch::days`); it never simulates, so it cannot disagree with the fight.
// ---------------------------------------------------------------------------

#include "world/entity.hpp"

#include <imgui.h> // ImVec2

#include <vector>

struct world;
class recipe_registry;
struct battle_dispatch;
struct ui_state;

namespace ui {

/// Open the viewer on the battle (tile, attacker, defender), or close it if it is already
/// open on that battle (the toggle rule). Resets the scrubber to follow the live end. The
/// window opens beside `anchor` (the pressed mark's screen position), never over it.
void toggle_battle_viewer(ui_state& ui, entity_id tile, entity_id attacker, entity_id defender,
                          ImVec2 anchor);

/// The day loop's and the economy step's battle dispatches: a CONCLUDED one naming the
/// battle the viewer is open on hands it the battle's whole record and who held the field,
/// so the viewer stays open on the fight's last day after the battle is erased.
void battle_viewer_note_dispatches(ui_state& ui, const std::vector<battle_dispatch>& dispatches);

/// Draw the viewer when it is open. Refreshes its copy of the record from the live battle
/// each frame; once the battle is gone it shows the copy it holds, on its last day.
void draw_battle_viewer(const world& w, const recipe_registry& reg, ui_state& ui);

} // namespace ui
