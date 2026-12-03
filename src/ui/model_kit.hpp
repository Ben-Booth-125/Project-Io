#pragma once
// model_kit - THE SMALL 3D MODELS' ONE RENDERER (BL-1810 (station 3D render), BL-1825 (ship 3D
// models), BL-1826 (station module models); docs/ui/RENDERING.md § The space rungs in 3D).
//
// A model is a handful of solids - boxes and n-sided frustums (a cylinder, a cone, a dome's
// steps) along a principal axis - built in model units, seen from above at an angle through a
// little perspective view, turned about its upright axis. Faces are flat-shaded from one fixed
// light, back faces dropped, and the rest painted far to near on an ImGui draw list, so a model
// draws on every renderer, --verify's included. Pure arithmetic on the CPU; nothing kept.
//
// Presentation only: nothing in world/* reads it.

#include <imgui.h>

#include <vector>

namespace ui::model3d {

struct v3 { float x, y, z; };

/// The view: a turn about the upright (y) axis, an elevation of the eye above the model's
/// plane, a scale (screen px per model unit), a perspective eye distance and a screen centre.
struct view
{
    float  cos_y = 1, sin_y = 0, cos_e = 1, sin_e = 0;
    float  px    = 1;      ///< Screen px per model unit.
    float  persp = 12.0f;  ///< Eye distance, model units.
    ImVec2 c {0, 0};

    void   set(float turn, float elevation);
    v3     turned(v3 a) const;
    float  depth(v3 a) const;  ///< Larger is nearer the eye.
    ImVec2 screen(v3 a) const;
};

struct face
{
    ImVec2 p[10];
    int    n = 0;
    float  depth = 0.0f;
    ImU32  colour = 0;
    bool   outline = false;
};

/// @p c scaled by @p k (alpha kept), clamped.
ImU32 shade(ImU32 c, float k);

/// A model under construction: its faces, painted together so the parts sort among each other.
struct mesh
{
    const view&       v;
    std::vector<face> faces;
    bool              outline = false; ///< Every face added while set takes an edge line.

    explicit mesh(const view& vv) : v(vv) {}

    /// One planar convex face (@p n <= 10 points), its normal turned away from @p inside
    /// (a point inside the solid), back-face culled and lit.
    void poly(const v3* pts, int n, v3 inside, ImU32 colour);
    /// An axis-aligned box; @p top colours its upper face, @p side the rest.
    void box(v3 lo, v3 hi, ImU32 top, ImU32 side);
    /// A frustum along principal @p axis (0 x, 1 y, 2 z) from centre @p a to centre @p b:
    /// @p sides-gon cross sections of radius @p ra and @p rb (0: a point - a cone),
    /// @p cap colours the two ends, @p side the wall. @p phase turns the cross section.
    void frustum(int axis, v3 a, v3 b, float ra, float rb, int sides, ImU32 side, ImU32 cap, float phase = 0.0f);
    /// A thin rod from @p a to @p b along a principal axis (a strut, a leg, a mast).
    void rod(int axis, v3 a, v3 b, float r, ImU32 colour);

    /// Paint far to near; returns the faces painted.
    int paint(ImDrawList* dl, ImU32 edge) ;
};

} // namespace ui::model3d
