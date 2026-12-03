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

/// The camera for a canvas region at rung zoom @p zoom. @p flat (the minimap inset) looks
/// straight down whatever the zoom.
space_camera make_space_camera(ImVec2 origin, ImVec2 size, float zoom, bool flat);

/// A circle on the plane (centre and radius flat px) drawn through the camera as its
/// projected outline.
void draw_space_ring(ImDrawList* dl, const space_camera& cam, ImVec2 centre_flat, float r_flat, ImU32 colour,
                     float thickness, int segments = 0);

/// The screen point of a plane circle nearest a screen point: the circle's point toward the
/// flat point under @p screen, projected. A ring's hit test measures its distance from this.
ImVec2 space_ring_nearest(const space_camera& cam, ImVec2 centre_flat, float r_flat, ImVec2 screen);

} // namespace ui
