#pragma once

/// @file lander_panel.hpp
/// Launch Lander on a body's Selection element (BL-1926; SELECTION.md § The body element;
/// docs/politics/NATIONS.md § Off-world bases). Offered beside the survey section for any
/// body but the home one. Every figure is `quote_lander`'s and every site
/// `offworld_base_candidates`'s: this surface decides nothing. The Launch press queues
/// `space_verb::launch_lander` on `ui.space.pending`, the one near-space seam.

#include "world/entity.hpp"
#include "world/offworld_base.hpp"

#include <string>
#include <vector>

struct world;
struct ui_state;
class recipe_registry;

namespace ui {

/// Is Launch Lander offered on @p body at all: a body that is neither the star nor the
/// viewing nation's home (nor the home world), with a nation seated?
bool lander_offered(const world& w, entity_id body);

/// Drop the landing-site pick when the selection has left the body it is for. Run once a
/// frame before the element draws: the pick owns the map's presses while it is lit.
void sync_lander_pick(ui_state& ui);

/// `offworld_base_candidates`, walked once a frame however many surfaces ask.
const std::vector<offworld_base_site>& lander_sites(const world& w, entity_id nation, entity_id body);

/// Clear the presses and site rows this element publishes (`ui.fleet`).
void clear_lander_rows(ui_state& ui);

/// The order's own pickers: the Launchpad dropdown and the landing-site list, which takes
/// @p sites_h px (0 = the room left). Shared by the body element and the Space ledger.
void draw_lander_pick(const world& w, const recipe_registry& reg, ui_state& ui, entity_id body, float sites_h = 0.0f);

/// What stands between the player and a Lander to @p body, one plain line; "" for nothing.
std::string lander_blocked(const world& w, const ui_state& ui, entity_id body);

/// The Launch Lander column: the press (a toggle); while it cannot be used, the one line
/// saying what is missing; unfolded, the Launchpad dropdown and the landing-site list;
/// folded, the player's Landers on their way to @p body.
void draw_lander_orders(const world& w, const recipe_registry& reg, ui_state& ui, entity_id body);

/// The unfolded order's second column: Launch with its refusal, what the base arrives
/// with, and the price, each cost against what is held.
void draw_lander_price(const world& w, const recipe_registry& reg, ui_state& ui, entity_id body);

} // namespace ui
