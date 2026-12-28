#pragma once

#include "ui_state.hpp"
#include "world/recipe_registry.hpp"
#include "world/world.hpp"

#include <utility>
#include <vector>

namespace ui {

/// Draws the Space ledger — nav rail slot 9. Design: docs/ui/ledgers/space.md.
///
/// "What does my nation have in space, and what can it launch next?" Four views
/// behind a `nav_button` strip (re-clicking the active tab closes the ledger):
///
/// - **Launch** (default): the class picker (satellite with its role, station
///   core, rover), the destination picker — orbital nodes the
///   class may go to, with free slots and the path's thrust cost and days from
///   the home surface — and the quote: goods off the home shelf, credits, travel,
///   crew drawn. A refused launch says why, in the seam's own refusal.
/// - **Assets**: one row per satellite, station and mission — class, role, node,
///   state, upkeep, comms coverage; a satellite row expands in place to Retask it.
/// - **Stations**: the inventory — one row per station; a row SELECTS it, and the
///   Selection element manages it (draw_station_selection below).
/// - **Crew**: the astronaut pool, its cap, the training centres and their rate,
///   and crew needed against crew aboard.
///
/// NOT A SECOND WRITE PATH. Every press queues a `space_command` on
/// `s.space.pending`; `app::render` sends it through `apply_space_command`
/// (src/world/space_command.hpp) and writes the answer to `s.space.message`.
///
/// @param w    Read-only world.
/// @param reg  Registry: the space-asset and station dials, and the fair-price ceiling.
/// @param s    UI state — the ledger's view state and its queued presses.
/// @param open Open/closed flag; toggled by the nav rail.
void draw_space_ledger(const world& w, const recipe_registry& reg, ui_state& s, bool& open);

/// THE STATION ELEMENT (SELECTION.md § The station element): the Selection band's
/// card for a selected station, the band's height in three columns — the template
/// row over the grid drawn as it is (core at the centre, edge slots marked, each
/// slot sized to the column) / the budgets, node, upkeep and Upgrade / the module
/// list research has unlocked. A slot press picks it (a toggle); an empty slot
/// takes a module from the list, a filled one offers Remove or Move. Every press
/// queues a `space_command` on `ui.space.pending`, the ledger's own seam.
///
/// A RIVAL's station or satellite opens the same frame incognito (BL-1793): owner,
/// class, node and the module outlines only, no levers, no crew, stock or output.
/// The player's own satellite is not drawn here: returns false and the band falls
/// through to the shared space-asset summary. Returns false for any other kind.
bool draw_station_selection(const world& w, const recipe_registry& reg, ui_state& ui);

/// LAUNCH SATELLITE on the body element (Ben, 2026-12-28; SELECTION.md § The body element):
/// is it offered on @p body - any body but the star, with a nation seated?
bool satellite_offered(const world& w, entity_id body);

/// Its column: the press (a toggle), what the player has there, and unfolded the body's
/// nodes with their free slots. The Launch view's rules and quote, over one body.
void draw_satellite_orders(const world& w, const recipe_registry& reg, ui_state& ui, entity_id body);

/// The unfolded order's second column: Launch with its refusal, and what it spends.
void draw_satellite_price(const world& w, const recipe_registry& reg, ui_state& ui, entity_id body);

/// The seam's answer to a press, in the ledger's words (app writes it to `message`).
std::string space_outcome_text(const space_command& c, const space_command_outcome& o);

/// BL-1926: why a Lander mission is refused, one plain clause ending in a full stop
/// ("" when it is not). The ledger's message and the body element say the same words.
const char* lander_refusal_text(offworld_base_result r);

/// BL-1812 (refuel fleet message): ONE line for a Refuel press on several ships -
/// @p outcomes the seam's answers to its refuel_unit commands, @p full the ships the
/// press skipped for a tank already full. "Refuel: 2 ships filled; 1 tank already full."
std::string space_refuel_fleet_text(const std::vector<std::pair<space_command, space_command_outcome>>& outcomes,
                                    int full);

} // namespace ui
