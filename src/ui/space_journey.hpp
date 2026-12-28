#pragma once

#include "world/space_assets.hpp"
#include "world/world.hpp"

#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// The space journey row (BL-1830, rover journey progress; ledgers/convoys.md
// § Space journeys) — one thing travelling between bodies, read day by day.
// ---------------------------------------------------------------------------
// Ben, 2026-12-03: "show the progress of the journey for rovers day by day in
// the supply routes ledger, the same as cargo later on." A space transit is
// written in ECON TICKS (a month each). Between steps `world::current_econ_tick`
// holds the tick of the LAST step (run_settle_tick stamps it), so a launch records
// that tick as `depart_tick`; the month now running closes as the next tick, and
// the asset step lands the transit at the first step whose tick reaches
// `arrival_tick` (space_assets.cpp) — `arrival_tick - depart_tick` month-closes
// after it left. The world's one day cursor inside the running month is
// `construction_quarter_day` (world.hpp), so a journey reads to the day without
// any field of its own:
//
//   total days   = (arrival_tick - depart_tick) * k_econ_tick_days  (at least one month)
//   elapsed days = (econ_tick - depart_tick) * k_econ_tick_days + day_in_tick
//
// This is the circumplanetary canvas's transit share (`space_transit_share`), read
// in days. The day a launch left inside its month is not recorded, so the month
// counts from its first day: a row may open a few days along, never behind.
//
// THE FORM, NOT THE ROVER. The row is a journey: what travels, from which body
// to which, how far along and how many days remain, and what it cost. Rovers
// fill it from `world::space_assets`; rockets and Landers fill the same struct from
// `world::rocket_flights` and draw through the same `draw_space_journey_row`.
//
// Immediate-mode: built from the live world each frame and never kept.
// ---------------------------------------------------------------------------

namespace ui {

/// A journey's day-resolved clock.
struct space_journey_clock
{
    float share     = 0.0f; ///< Of the journey travelled, in [0, 1].
    int   days_left = 0;    ///< Whole days until it lands; 0 = lands at this tick's close.
};

/// The clock of a transit that left at @p depart_tick and lands at the step whose
/// tick reaches @p arrival_tick, read with @p econ_tick the last step's tick and
/// @p day_in_tick the days of the running month already passed. Pure.
space_journey_clock space_journey_progress(int depart_tick, int arrival_tick, int econ_tick, int day_in_tick);

/// One journey row as the ledger draws it.
struct space_journey_row
{
    entity_id   id = null_entity; ///< The traveller (a space asset's id; later a cargo's).
    std::string what;             ///< "Rover" — the traveller's name on the row's head.
    std::string from;             ///< The body it left.
    std::string to;               ///< The body it travels to.
    float       share     = 0.0f;
    int         days_left = 0;
    float       cost_paid = 0.0f; ///< What sending it cost, already paid; < 0 draws no cost line.
    // BL-1925 (rocket trade UI): a rocket's row, rocket_panel.hpp `rocket_journey`.
    std::vector<std::string> cargo; ///< A line per good aboard.
    std::string lands;              ///< "Lands Feb 3rd, 1961"; "" draws none.
    std::string wait;               ///< Why it stands where it is; "" while it flies.
};

/// The clock of space asset @p a, in transit.
space_journey_clock space_asset_clock(const world& w, const space_asset& a);

/// The bar's words for a clock: its share, and the days left or "lands today".
std::string space_journey_overlay(float share, int days_left);

/// Every in-transit space asset owned by @p owner, soonest landing first (then id):
/// satellites, rovers and station parts (Ben, 2026-12-28). Lost
/// assets and arrived ones are not journeys.
std::vector<space_journey_row> space_asset_journeys(const world& w, entity_id owner);

/// Draw one journey row at the cursor, @p avail wide: the head, the route line
/// (wrapping, as a convoy's route does), a progress bar carrying the share and
/// the days left, and the cost line. Writes the bar's overlay into
/// @p overlay_out when non-null, so a caller can publish what was drawn.
void draw_space_journey_row(const space_journey_row& r, float avail, std::string* overlay_out = nullptr);

} // namespace ui
