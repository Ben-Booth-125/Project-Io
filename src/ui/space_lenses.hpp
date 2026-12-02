#pragma once

#include "circum_nodes.hpp"
#include "circum_units.hpp"
#include "ui_state.hpp"

#include "world/world.hpp"

#include <imgui.h>

#include <vector>

// ---------------------------------------------------------------------------
// The space rungs' lens answers (BL-1796, space lenses rework) -
// docs/ui/LENSES.md § The space rungs' answers.
// ---------------------------------------------------------------------------
// Each lens on the Circumplanetary and Solar strips draws something that changes
// the canvas at a glance, and names what it shows in a caption at the canvas's
// left edge:
//
//   Market        a price tag beside every body with a market, for the selected
//                 good, its ring coloured cheap / dear against the base price.
//   Scarcity      a hot halo round every body whose markets fell short of the
//                 selected good, sized by the shortfall; a calm ring where met.
//   Supply        the player's space convoys (Haulers carrying a trade): the lane
//                 each flies, ringed hull, cargo tag. On Solar the land and sea
//                 convoys between bodies too, each with its progress dot.
//   Reach         the player's comms coverage: every covered node's ring (or
//                 diamond) lit, every uncovered one muted; on Solar, every body
//                 the coverage touches, with its count of covered nodes.
//   Supply routes Solar only: the player's standing lanes, weighted by traffic.
//
// Immediate-mode: read from the live world each frame, never kept. Reads only;
// draws only what the player's own view already holds (their convoys, their
// coverage, every market's public price).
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

} // namespace ui
