#pragma once

#include "ui_state.hpp"

#include "world/recipe_registry.hpp"
#include "world/world.hpp"

#include <cstdint>
#include <string>
#include <string_view>

// ---------------------------------------------------------------------------
// The space design canvas (BL-1799) — docs/ui/ledgers/military.md § The space
// design canvas; docs/military/SPACE_FLEETS.md § A space unit is raised to a
// design; docs/ui/DRILL_THROUGH.md § Full canvas.
// ---------------------------------------------------------------------------
// "What is this hull carrying, how far will it go, and what can it carry instead?"
//
// A full-canvas takeover (`detail_surface::space_designer`, key = space_hull), the
// same rung the land, air and ship designer takes. The hull picked draws across
// the canvas with its slots ON it — drive at the stern, tanks behind the middle,
// the payload slots towards the bow — each a box naming the module fitted. A box
// press opens that slot's module list at the right (a toggle: the lit box folds
// it); a module row fits that module into the draft, and a module research has not
// opened is greyed with the node that opens it. The strip under the hull is the
// drafted design's stats, live: Δv empty and laden, dry and wet mass, upkeep,
// then cargo, berths, crew, firepower, armour, hull points and the kit goods. A
// hovered module row previews its stats there.
//
// A PICK DRAFTS; SAVE COMMITS. One draft per hull, kept while the session lasts,
// so leaving the canvas loses nothing. Save queues `set_unit_design` on
// `space.pending` (app::render applies it through the space seam); Revert drops
// the hull's draft. The hull picker is a SELECTOR (it switches the canvas's
// target): re-pressing the shown hull does nothing.
//
// Immediate-mode: laid out from the live world each frame and never kept.
// ---------------------------------------------------------------------------

namespace ui {

/// Draws nothing unless the canvas is the open takeover. Call every frame.
void draw_space_design_canvas(const world& w, const recipe_registry& reg, ui_state& s);

/// Open the canvas on hull @p hull (a space_hull value), or close it if it is open
/// there (the toggle rule: the press that opened it closes it).
void toggle_space_designer(ui_state& s, int hull);

/// Whether the canvas is open on @p hull.
bool space_designer_open_on(const ui_state& s, int hull);

/// The hull the canvas is open on, or -1.
int space_designer_open_hull(const ui_state& s);

/// BL-1805 (space design doors): the door onto the canvas from a site where a unit is
/// raised (military.md § The space design canvas) - a Launchpad's card (@p at_pad) or a
/// station with a Shipyard. A toggle: open, it closes the canvas; shut, it opens it on
/// the first hull the site can raise (a pad: the first surface-launch hull; a Shipyard:
/// the first hull). The hull is switched from the Design Space rows.
void draw_space_design_door(ui_state& s, bool at_pad);

/// The far-space research node whose advantage carries mechanic @p key ("" when
/// none does): what a greyed module or hull names as its gate.
std::string space_research_node_for(std::string_view key);

/// A space-unit verb's refusal in words (a `space_unit_result` value).
std::string space_unit_refusal_text(std::uint8_t result);

} // namespace ui
