#pragma once

// ---------------------------------------------------------------------------
// The viewing nation (BL-1899, MP_N_SEATS) - which nation THIS CLIENT looks from
// ---------------------------------------------------------------------------
// MULTIPLAYER_PRINCIPLES.md § Seats, § Preserve now 5 and 6: under lockstep
// every client holds the whole world and only whose view is drawn differs. So
// the nation a screen reads as "mine" - the camera's, the ledgers', the cards',
// the nation a press on the screen commands as - is APP-SIDE, not world state:
// never on `world`, never saved, never folded into `world::state_hash`. Two
// clients viewing different seats hold byte-identical worlds.
//
// The SIMULATION never reads this. A world/* reader that changes what the sim
// does on "is this a human's nation" asks `is_seated` (world.hpp), the seat
// set, which every client holds alike. src/world does not include this header.
//
// Single player sets nothing here, and the viewing nation falls back to the
// first seat (`world::player_entity`) - which under --spectate is the viewpoint
// anchor with nobody seated, exactly as before the seat set. A multiplayer
// session sets the client's own seat once it is taken (`set_viewing_nation`).
//
// Header-only and process-wide: one client is one process. A harness that
// plays two clients in one process sets it around each one's reads.

#include "world/world.hpp"

namespace io_viewer_detail {
/// The client's override; null = "the first seat" (single player).
inline entity_id& viewing_override()
{
    static entity_id v = null_entity;
    return v;
}
} // namespace io_viewer_detail

/// BL-1899: set the nation this client looks from and commands as (null: fall
/// back to the first seat, the single-player default).
inline void set_viewing_nation(entity_id nation) { io_viewer_detail::viewing_override() = nation; }

/// BL-1899: the raw id this client looks from - the override when set, else
/// `world::player_entity` (the first seat; the viewpoint anchor under
/// --spectate). The twin of the old `w.player_entity` read.
inline entity_id viewing_seat(const world& w)
{
    const entity_id v = io_viewer_detail::viewing_override();
    return v != null_entity ? v : w.player_entity;
}

/// BL-1899: the viewing seat as a NATION, or null when it names none - the
/// twin of the old `player_nation(w)` read.
inline entity_id viewing_nation(const world& w)
{
    const entity_id v = viewing_seat(w);
    return w.nations.find(v) != w.nations.end() ? v : null_entity;
}

/// BL-1899: true iff @p building is owned by the viewing nation - the twin of
/// the old `is_player_owned(w, building)` read.
inline bool is_viewer_owned(const world& w, entity_id building)
{
    const entity_id n = viewing_nation(w);
    return n != null_entity && owner_nation_of(w, building) == n;
}
