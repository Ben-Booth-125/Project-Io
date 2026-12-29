#pragma once
// space_camera - THE SPACE RUNGS' ONE CAMERA (BL-1809 (space views depth); docs/ui/RENDERING.md
// § The space rungs in 3D, CIRCUMPLANETARY.md, SOLAR.md).
//
// The Circumplanetary and Solar canvases lay their bodies, rings and marks out on a FLAT plane -
// the orbital plane, in the px the canvas computed before this camera existed (pan and zoom
// included). The camera looks at the canvas centre down onto that plane through a perspective
// lens, north up, never turning; its TILT FOLLOWS ZOOM as the Planetary camera's does
// (RENDERING.md § The camera): straight down when zoomed far out, rising to 50 degrees from
// straight down at the closest zooms. Its distance makes one flat px one screen px at the plane's
// centre when it looks straight down, so a zoom means what it meant before.
//
// ONE CAMERA, as on the ground (ground_slice_3d.hpp): the canvas sets it at the top of each frame
// from its zoom, then projects every position through it - rings as projected outlines, marks and
// bodies upright at their projected centres - and picks through it, so what is drawn and what is
// pressed agree. Pure maths on the CPU: it runs on every renderer, --verify's included.

#include <imgui.h>

namespace ui {

struct space_camera
{
    ImVec2 pivot {0.0f, 0.0f}; ///< The screen point the camera looks at: the canvas centre.
    float  dist  = 1000.0f;    ///< Eye distance from the plane's centre, px (the focal length).
    float  tilt  = 0.0f;       ///< From straight down, radians.
    float  cos_t = 1.0f, sin_t = 0.0f;

    /// A flat plane point to the screen. False behind (or grazing) the eye. @p scale, when
    /// given, receives the perspective scale there (1 at the plane's centre).
    bool project(ImVec2 flat, ImVec2& out, float* scale = nullptr) const;
    /// The flat plane point under a screen point: the view ray met with the plane. False
    /// above the horizon.
    bool unproject(ImVec2 screen, ImVec2& flat) const;
    /// The projected point, or the flat point itself when it falls behind the eye.
    ImVec2 to_screen(ImVec2 flat) const;
    /// The perspective scale at a flat point (1 at the plane's centre; clamped).
    float scale_at(ImVec2 flat) const;
    float tilt_deg() const;
};

/// The tilt the camera takes at a rung zoom, degrees from straight down: 0 at zoom 0.35 and
/// wider, rising on a log scale (smoothstep) to 50 at zoom 2.8 and closer - the Planetary
/// camera's eightfold span from straight down to its steepest.
float space_tilt_deg_for_zoom(float zoom);
inline constexpr float k_space_tilt_max_deg = 50.0f;
inline constexpr float k_space_tilt_zoom_lo = 0.35f;
inline constexpr float k_space_tilt_zoom_hi = 2.8f;
inline constexpr float k_space_fov_deg      = 35.0f;

/// BL-1823 (space zoom closer; Ben, 2026-12-03): how close each rung lets the view come,
/// and the zoom past which it is CLOSE - where a fleet mark gives way to its ships' models
/// (BL-1825), bodies keep growing and the engine bed is heard (BL-1824).
///
/// Circumplanetary: the ceiling is zoom 16 (or the old 0.3 AU framing, max_moon_au / 0.15,
/// where that is deeper); close is zoom 4. A body grows with the square root of the zoom up
/// to 4x - reached at the ceiling.
inline constexpr float k_circum_zoom_ceiling = 16.0f;
inline constexpr float k_circum_close_zoom   = 4.0f;
inline constexpr float k_circum_grow_max     = 4.0f;
float circum_zoom_max(float max_moon_au);
/// Solar: the ceiling frames 0.1 AU across the canvas's short edge (at least the old 20x),
/// close frames 1 AU. Zoom 1 fits the outermost orbit at 0.45 of the short edge, so a short
/// edge spans max_radius_au / (0.45 x zoom) AU. Past close a body grows with the square root
/// of the zoom over close, up to 3x - reached near the ceiling.
inline constexpr float k_solar_ceiling_span_au = 0.1f;
inline constexpr float k_solar_close_span_au   = 1.0f;
inline constexpr float k_solar_grow_max        = 3.0f;
float solar_zoom_max(float max_radius_au);
float solar_close_zoom(float max_radius_au);

/// The camera for a canvas region at rung zoom @p zoom. @p flat (the minimap inset) looks
/// straight down whatever the zoom.
space_camera make_space_camera(ImVec2 origin, ImVec2 size, float zoom, bool flat);

/// A circle on the plane (centre and radius flat px) drawn through the camera as its
/// projected outline.
void draw_space_ring(ImDrawList* dl, const space_camera& cam, ImVec2 centre_flat, float r_flat, ImU32 colour,
                     float thickness, int segments = 0);

/// The band between two circles on the plane, filled through the camera.
void fill_space_band(ImDrawList* dl, const space_camera& cam, ImVec2 centre_flat, float r0_flat, float r1_flat,
                     ImU32 colour);

/// The screen point of a plane circle nearest a screen point: the circle's point toward the
/// flat point under @p screen, projected. A ring's hit test measures its distance from this.
ImVec2 space_ring_nearest(const space_camera& cam, ImVec2 centre_flat, float r_flat, ImVec2 screen);

} // namespace ui
