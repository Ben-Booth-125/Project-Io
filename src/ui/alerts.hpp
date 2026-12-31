#pragma once

/// @file alerts.hpp
/// The alert strip (BL-1515; LAYOUT.md § Alert strip): what wants the player's
/// attention, at the top centre of the canvas area, each alert a click through to the
/// surface that answers it. It informs and never acts.

#include "world/components.hpp" // entity_id

#include <string>
#include <vector>

struct economy_report;
class recipe_registry;
struct ui_state;
struct world;

namespace ui {

enum class alert_kind
{
    research_not_set,
    idle_buildings,
    wars,
    low_runway,
    construction_stalled,
    deposit_exhausted,
    trades_exceed_points,
    /// The player's standing units whose food, or fuel where they carry it, is under the
    /// break-even cover (667 per mille): their stocks are draining (Ben, 2026-12-10).
    units_low_supply,
    /// BL-1925: rockets or Landers of the player's destroyed on their way, until the
    /// Convoys ledger has shown them.
    rocket_lost,
    /// Goods the player's army draws that its Strategic Headquarters is not set to buy (Ben,
    /// 2026-12-19); cleared once every one has a setting.
    supplies_not_set,
    /// Buildings of the player's with a next tier open, while the treasury can pay for one
    /// (Ben, 2026-12-28).
    upgradeable_buildings,
    /// Conscript units the player's nation, at war, could still call up (Ben, 2026-12-29).
    conscripts_not_raised,
    /// The player's nation is at peace with conscript units still standing (Ben, 2026-12-31).
    conscripts_still_raised,
    /// A nation offers the player's peace, a separate peace included, and waits for an answer
    /// (Ben, 2026-12-31). `nation` is who offers.
    peace_offered,
};

/// One alert as drawn this frame, so a check presses the real control.
struct alert_drawn
{
    alert_kind  kind = alert_kind::research_not_set;
    std::string text;
    entity_id   nation = null_entity; ///< `peace_offered` only: who offers.
    float       x = -1.0f, y = -1.0f; ///< The press's centre, screen px.
    float       top = -1.0f;            ///< The press's top edge, screen px.
};

/// The strip's rows, recomputed from the live world and the last economy report. Empty
/// with nobody seated. @p rockets_lost / @p landers_lost: the unread loss notes
/// (`ui_state::rocket`); @p upgradeable: `affordable_upgrades`. Pure: a read of what the screen already says elsewhere.
std::vector<alert_drawn> read_alerts(const world& w, const recipe_registry& reg,
                                     const std::vector<float>& balance_history,
                                     const economy_report& report,
                                     int rockets_lost = 0, int landers_lost = 0, int upgradeable = 0);

/// Draw the strip, centred between @p left and @p right, just below the header. Draws
/// nothing with nothing to say, so it never takes canvas input for no reason.
void draw_alert_strip(const world& w, const recipe_registry& reg,
                      const std::vector<float>& balance_history, const economy_report& report,
                      ui_state& ui, float left, float right);

/// The rows the strip drew on its last frame.
const std::vector<alert_drawn>& alerts_drawn();

/// The war notice (Ben, 2026-11-09; LAYOUT.md § War notice): when a war the player's nation
/// is party to opens, by either side's declaration, a dismissible notice on the canvas
/// names both parties. A read of `w.wars` only: it pauses nothing and changes nothing.
void draw_war_notices(const world& w, ui_state& ui, float left, float right);

} // namespace ui
