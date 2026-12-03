#pragma once
// ship_model - a space unit drawn as a small 3D model (BL-1825 (ship 3D models); Ben,
// 2026-12-03; docs/ui/RENDERING.md § The space rungs in 3D, SELECTION.md § The space-unit
// element, LAYOUT.md § The locator).
//
// Each hull has its own low-poly model, built and painted by the shared renderer
// (model_kit.hpp) in the station model's idiom: a Hauler a spine of containers, a Lander a
// squat legged body, a Tug an engine with a claw, a Frigate a slim armed dart, a Cruiser a
// broad hull with a superstructure and two turrets. Its owner's colour marks it (containers,
// fins, a top deck), a drive glows at its stern.
//
// Two places draw it:
//   * THE SPACE CANVASES, CLOSE IN: past a rung's close zoom (space_camera.hpp) a fleet mark
//     gives way to its ships' models - up to three in a small formation, the count as a
//     badge - heading along its move, seen from the rung camera's elevation. The mark's hit
//     circle is unchanged in kind: what the models fill is what a press takes.
//   * THE LOCATOR: a selected ship or fleet stands in the bottom-left tile as its models,
//     turning slowly, as a selected station does.
//
// Presentation only: nothing in world/* reads it.

#include "world/world.hpp"

#include <imgui.h>

#include <vector>

namespace ui {

/// Draw up to three hulls @p hulls (space_hull values) in formation inside the circle
/// (@p c, @p r) px: the first at the head, the rest behind it. @p turn is the heading about
/// the upright axis (0: nose to screen right), @p elevation_rad the eye above the ships'
/// plane. @p nation colours the owner's marks. Returns the faces painted.
int draw_ship_formation(ImDrawList* dl, const int* hulls, int n, ImVec2 c, float r, float turn,
                        float elevation_rad, ImU32 nation);

/// The heading (draw_ship_formation's @p turn) for a screen direction @p dx, @p dy seen at
/// @p elevation_rad: undoes the plane's foreshortening so the nose points along the run.
float ship_heading_for(float dx, float dy, float elevation_rad);

/// The hulls of @p unit's group as the canvases mark it - its owner's units at its node not
/// in transit, or, travelling, those with its origin, destination and days remaining -
/// ascending id, the unit itself first; at most @p cap. Empty when @p unit is not a space unit.
std::vector<int> space_unit_group_hulls(const world& w, entity_id unit, int cap = 3);

struct ship_model_drawn
{
    entity_id unit  = null_entity;
    int       hull  = -1;   ///< The lead model's hull.
    int       ships = 0;    ///< Models stood up.
    int       faces = 0;
    float     turn  = 0.0f;
};

/// The locator's model: @p unit's group (its fleet; @p group false: the one ship) in the
/// rect [@p p, @p p + @p size), turned by @p turn radians.
ship_model_drawn draw_ship_locator_model(ImDrawList* dl, const world& w, entity_id unit, ImVec2 p, ImVec2 size,
                                         float turn, bool group = true);

/// What the locator last drew (`verify.ship_model()`).
ship_model_drawn& ship_model_last();

/// A number that differs between the hulls' models (`verify.ship_hull_models()`).
float ship_hull_signature(int hull);

} // namespace ui
