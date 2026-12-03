#pragma once
// space_globe - a body DRAWN RENDERED on the space rungs (BL-1809 (space views depth);
// docs/ui/RENDERING.md § The space rungs in 3D).
//
// Each body is a lit sphere carrying its own surface, turning once a game day about an axis
// upright on screen: a gridded body's surface is its tiles' terrain colours (mapped ground only;
// unmapped ground and an unsurveyed body read the body type's own seeded ground), a giant's is
// seeded latitude bands, the star is emissive. The light comes from the star. The sphere is
// shaded on the CPU into a small texture per body, re-shaded only when what it shows changes,
// so it draws on every renderer (--verify's included); with no renderer at all it falls back
// to a flat disc at the same brightness.
//
// BRIGHTNESS (Ben, 2026-12-03): a body's brightness follows the player's PROSPECTED share of its
// provinces - 0.25 + 0.75 x share, from a 25% floor at none to full at all. The home world, the
// star and the giants (no ground to prospect) are full.
//
// Presentation only: nothing in world/* reads any of it.

#include "world/world.hpp"

#include <imgui.h>

namespace ui {

/// The player's prospected share of @p body's provinces, in [0, 1]. The home world, the star
/// and a body with no grid (a giant): 1. A gridded body not yet partitioned: 0.
float body_prospected_share(const world& w, entity_id body);

/// The drawn brightness: 0.25 + 0.75 x body_prospected_share.
float body_prospect_brightness(const world& w, entity_id body);
inline constexpr float k_globe_brightness_floor = 0.25f;

struct globe_look
{
    float  brightness = 1.0f;
    double days       = 0.0;     ///< The sim date, continuous days: one turn a day.
    float  light_x    = -1.0f;   ///< The star's direction on the plane (flat px axes; x east,
    float  light_y    = 0.0f;    ///< y south). Zero length: lit from the viewer.
    float  tilt       = 0.0f;    ///< The camera's tilt, radians (space_camera::tilt).
};

/// Draw @p body as a rendered globe of radius @p r px at @p centre.
void draw_space_globe(ImDrawList* dl, const world& w, entity_id body, ImVec2 centre, float r, const globe_look& look);

/// The colour a flat fallback disc of @p body takes (its surface's mean), before brightness.
ImU32 space_globe_mean_colour(const world& w, entity_id body);

/// Release every globe texture (before the renderer goes).
void space_globe_release();

/// How many globes were shaded as textures since the last call (the rest drew the fallback).
int space_globe_take_shaded();

} // namespace ui
