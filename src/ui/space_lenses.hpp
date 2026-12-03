#pragma once

#include "circum_nodes.hpp"
#include "circum_units.hpp"
#include "ui_state.hpp"

#include "world/world.hpp"

#include <imgui.h>

#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// The space rungs' lens answers (BL-1796, space lenses rework) -
// docs/ui/LENSES.md § The space rungs' answers.
// ---------------------------------------------------------------------------
// Each lens on the Circumplanetary and Solar strips draws something that changes
// the canvas at a glance, and names what it shows in a caption at the canvas's
// left edge. The roster (Ben, 2026-12-03; BL-1808, space lens roster) is two:
//
//   Supply routes the player's space convoys (Haulers carrying a trade): the lane
//                 each flies, ringed hull, cargo tag. On Solar the land and sea
//                 convoys between bodies too, each with its progress dot, and the
//                 player's standing lanes weighted by traffic. Convoys and lanes
//                 draw on the space rungs under this lens only.
//   Survey        every body with ground washed by the player's mapped and
//                 prospected shares, tagged with them; the home world known whole.
//
// Immediate-mode: read from the live world each frame, never kept. Reads only;
// draws only what the player's own view already holds (their convoys, their
// lanes, their nation's survey knowledge).
// ---------------------------------------------------------------------------

namespace ui {

/// One body as the rung drew it this frame: its screen centre and radius.
struct space_lens_body
{
    entity_id id  = null_entity;
    ImVec2    pos {0.0f, 0.0f};
    float     r   = 0.0f;
};

/// Does lens @p m draw an answer on space rung @p rung? The strip's rows for the
/// Circumplanetary and Solar rungs are exactly the lenses this answers true for.
bool space_lens_on_rung(overlay_mode m, canvas_level rung);

/// Draw the active lens's answer on a space rung (primary view only). @p nodes is
/// the Circumplanetary rung's node marks (empty on Solar). @p fleets the rung's
/// fleet marks. Returns how many lens marks it drew (the caption not counted).
int draw_space_lens(ImDrawList* dl, const world& w, const ui_state& state, canvas_level rung,
                    const std::vector<space_lens_body>& bodies,
                    const std::vector<circum_node_mark>& nodes,
                    const std::vector<circum_fleet_mark>& fleets,
                    ImVec2 origin, ImVec2 size);

/// The caption the last draw_space_lens drew, "title | line"; empty when the
/// active lens drew none (the verify read, `verify.space_lens`).
const std::string& space_lens_caption();

} // namespace ui
