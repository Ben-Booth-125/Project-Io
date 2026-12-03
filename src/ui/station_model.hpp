#pragma once
// station_model - the selected station drawn as a small 3D model in the locator tile
// (BL-1810 (station 3D render); docs/ui/SELECTION.md § The station element, LAYOUT.md § The
// locator).
//
// The station's grid stands as low-poly blocks on its slots: the core a tall block in the
// centre slot, its top in the owner's colour, each fitted module a lower block, an empty slot a
// faint plate, struts joining neighbouring blocks, and a pair of solar wings off the core's row.
// It turns slowly about its upright axis and is seen from above at an angle, through a camera of
// its own fitted to the tile. Faces are flat-shaded and painted far to near on the draw list, so
// it draws on every renderer, --verify's included. A rival's station draws the same frame with
// its modules as plain outlines of one kind - what the incognito element shows - and nothing
// else.
//
// Presentation only: nothing in world/* reads it.

#include "world/world.hpp"

#include <imgui.h>

namespace ui {

struct station_model_drawn
{
    entity_id station = null_entity;
    int       blocks  = 0; ///< Core and modules stood up.
    int       faces   = 0; ///< Faces painted (after back faces are dropped).
    float     turn    = 0.0f; ///< The model's turn, radians.
};

/// Draw station @p station into the rect [@p p, @p p + @p size), turned by @p turn radians.
/// @p own: the player's station (module kinds read); else the incognito model.
station_model_drawn draw_station_model(ImDrawList* dl, const world& w, entity_id station, ImVec2 p, ImVec2 size,
                                       float turn, bool own);

/// The model's turn at @p seconds of app time: one slow turn a minute.
float station_model_turn(double seconds);

/// What the locator last drew (`verify.station_model()`); reset to empty by nothing - read it
/// on a frame that drew a station.
station_model_drawn& station_model_last();

} // namespace ui
