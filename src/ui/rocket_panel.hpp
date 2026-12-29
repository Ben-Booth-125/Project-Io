#pragma once

#include "space_journey.hpp"
#include "ui_state.hpp"
#include "world/recipe_registry.hpp"
#include "world/rocket_flights.hpp"
#include "world/world.hpp"

#include <imgui.h>

#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// Rockets on screen (BL-1925, rocket trade UI) - docs/economy/TRADE.md § Trade
// between bodies: rockets; docs/ui/ledgers/market.md § Rockets; docs/ui/SELECTION.md
// § The Launchpad's card; docs/ui/ledgers/convoys.md § Space journeys.
// ---------------------------------------------------------------------------
// A DRAWER, NOT A MODEL. What a trip loads, needs and earns is `quote_rocket_trip`;
// what a flight waits for is `rocket_flight_waiting`; what a method costs is
// `rocket_boost_method_price`. Nothing here works out a figure of its own.
//
// EVERY PRESS is a `space_command` queued on `ui.space.pending`: app::render sends it
// through `apply_space_command`, or to the host in a multiplayer game.
//
// What was drawn is published on `ui.rocket`, so a check presses the real control.
// ---------------------------------------------------------------------------

namespace ui {

/// The Launchpad's section of the building card: rockets held, boost held, what arriving
/// rockets do, the boost method, and the door to rocket trade. The player's own pad only.
void draw_pad_card_section(const world& w, const recipe_registry& reg, const economy_report& report,
                           ui_state& ui, entity_id pad);

/// The Market ledger's Rockets tab: one row per trip a pad of the player's may
/// launch, to another body's pad or to a station.
void draw_rocket_trade_tab(const world& w, const recipe_registry& reg, ui_state& ui);

/// Open the Market ledger on its Rockets tab. A toggle: a ledger standing there closes.
void open_rocket_trade(ui_state& ui);

/// The player's rockets and Landers on their way, soonest landing first.
std::vector<space_journey_row> rocket_journeys(const world& w, entity_id nation);

/// One flight's row (an empty `what` when @p id is gone).
space_journey_row rocket_journey(const world& w, uint32_t id);

/// The card a flight's mark opens on the space canvases; @p others more marks lie under it.
/// Returns the card's text, for the published hover.
std::string draw_rocket_flight_card(const world& w, uint32_t id, int others, ImVec2 mouse);

/// Keep the player's rows of @p losses as the notes the Convoys ledger and the alert strip
/// read, and drop the old ones. Called as each day's and each month's report comes in.
void note_rocket_losses(const world& w, const std::vector<rocket_loss>& losses, ui_state& ui);

/// The technology that opens boost method @p m, by name; "" when it needs none.
std::string boost_method_technology(const boost_method& m);

} // namespace ui
