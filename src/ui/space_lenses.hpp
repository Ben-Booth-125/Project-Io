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
// left edge. The roster (Ben, 2026-12-03; BL-1808, space lens roster; 2026-12-29) is three:
//
//   Supply routes the player's rockets in flight: the lane each flies, a mark on its
//                 hop, a cargo tag. On Solar the player's standing lanes too,
//                 weighted by traffic. Both draw on the space rungs under this
//                 lens only.
//   Survey        every body with ground washed by the player's mapped and
//                 prospected shares, tagged with them; the home world known whole.
//   Market        every body with an orbital market: the band between its low and high
//                 orbits shaded green (Ben, 2026-12-29). Drawn under the bodies.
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

/// The Market lens's shading, drawn UNDER the bodies, so a canvas calls it before them. On
/// Circumplanetary the band lies between the rings @p nodes laid out; Solar draws no rings, so
/// @p flat_bodies (flat-plane centres, screen radii) each wear a band just clear of the disc.
void draw_market_bands(ImDrawList* dl, const world& w, const ui_state& state, canvas_level rung,
                       const space_camera& cam, const std::vector<circum_node_mark>& nodes,
                       const std::vector<space_lens_body>& flat_bodies);

/// The body whose orbital-market band lies under @p mouse, as last drawn; null_entity = none.
/// The canvas asks once nothing else on it answers the pointer. On Solar the gap between the
/// disc and its band answers too.
entity_id hit_market_band(const space_camera& cam, ImVec2 mouse);

/// The pointer is on @p body's band: name it, light the band, and on a left click open the Market
/// ledger at the body's orbital market, the body selected. False when it is on none.
bool market_band_input(const world& w, ui_state& state, entity_id body);

/// The caption the last draw_space_lens drew, "title | line"; empty when the
/// active lens drew none (the verify read, `verify.space_lens`).
const std::string& space_lens_caption();

/// BL-1925: the player's rockets and Landers as the Supply lens last drew them.
struct space_rocket_mark
{
    uint32_t id = 0; ///< A `world::rocket_flights` key.
    ImVec2   at {0.0f, 0.0f};
};
const std::vector<space_rocket_mark>& space_rocket_marks();

/// The flight whose mark lies under @p mouse, the nearest first; 0 = none. @p others takes
/// how many more marks lie there.
uint32_t hit_space_rocket(ImVec2 mouse, int* others = nullptr);

} // namespace ui
