#pragma once

#include "world/orbital_graph.hpp"
#include "world/world.hpp"

#include "space_camera.hpp"

#include <imgui.h>

#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// The Circumplanetary rung's orbital nodes (BL-1590) — docs/ui/CIRCUMPLANETARY.md
// § Orbital nodes and what sits at them.
// ---------------------------------------------------------------------------
// The anchor's part of the orbital graph drawn on the rung: a low and a high
// orbit ring around the anchor and around each of its moons, a diamond at each
// L1/L2/L4/L5 of every anchor–moon pair, and a row of slot pips beside every
// node. Immediate-mode: the marks are laid out from the live world each frame
// and never kept.
//
// THE FRAME. Moons on this rung sit on a visible-offset scale, not true scale
// (CIRCUMPLANETARY.md § Visual elements). An L-point's graph position is mapped
// into the same frame the moon is drawn in: (node_au − anchor_au) × scale, y
// negated. That mapping is linear, so an L-point lands exactly where the moon's
// own drawing implies (L4/L5 at ±60° on its drawn orbit, L1/L2 on the
// anchor–moon line), and moves with the moon.
//
// Rings are NOT positions in the graph — a low and a high orbit sit at the
// body's own position — so their radii are chosen to read, inside the spacing
// between moon orbits, not measured.
// ---------------------------------------------------------------------------

namespace ui {

/// The rung's view transform, as the canvas computes it.
struct circum_frame
{
    ImVec2 view_origin {0.0f, 0.0f}; ///< Screen position of the anchor.
    float  zoom  = 1.0f;             ///< The rung's live zoom.
    float  scale = 1.0f;             ///< Pixels per AU before zoom (the visible-offset scale).
    /// The lowest screen y a diamond may sit at: the top of the bottom strip,
    /// less a margin. A diamond whose place falls below it is held at it (and
    /// marked `clamped`), so an L-point never hides under the Selection band.
    float  safe_bottom = 1.0e9f;
    /// The sim date, in continuous days, the orbits are drawn at (BL-1795). Every
    /// asset on a node rides its orbit at a phase that is a pure function of this.
    double days = 0.0;
};

/// One orbital node as laid out this frame.
struct circum_node_mark
{
    orbital_node node;
    ImVec2       pos {0.0f, 0.0f}; ///< Diamond centre, or the ring's centre (its body).
    float        ring_r = 0.0f;    ///< Ring radius in px; 0 for a diamond.
    ImVec2       pip_start {0.0f, 0.0f}; ///< Centre of the first slot pip.
    float        pip_dir = 1.0f;   ///< +1 the row runs right, −1 left.
    int          capacity = 0;     ///< orbital_slot_capacity.
    int          held     = 0;     ///< orbital_slots_held.
    /// The owner nation of each held slot's holder, ascending asset id — the
    /// colour of each filled pip (CIRCUMPLANETARY.md § Slot occupancy).
    std::vector<entity_id> holders;
    bool         clamped  = false; ///< A diamond held up at `circum_frame::safe_bottom`.
    /// BL-1795 (space assets orbit): the radius, px, of the orbit what sits at the
    /// node rides - the ring's own radius, or a diamond's halo (k_circum_halo_r).
    float        orbit_r  = 0.0f;
    /// ...and how far round it has advanced at the frame's date, radians
    /// counter-clockwise on screen (`circum_orbit_phase`).
    float        phase    = 0.0f;
    /// BL-1809 (space views depth): where the mark lies on the FLAT plane, kept once
    /// `project_circum_nodes` has moved `pos`, `pip_start` and `ring_r` to the screen.
    ImVec2       flat_pos {0.0f, 0.0f};
    float        flat_ring_r = 0.0f;
    bool         projected   = false;
};

/// BL-1795: the radius, px, of the halo an L-point's assets and fleets ride
/// around its diamond. Constant at any zoom.
inline constexpr float k_circum_halo_r = 26.0f;

/// BL-1795 (space assets orbit; CIRCUMPLANETARY.md § Orbital nodes and what sits
/// at them): how far round its orbit a node's occupants have advanced on sim day
/// @p days, radians in [0, 2pi), counter-clockwise as the moons go. A pure
/// function of the node and the date: a low orbit turns once in
/// k_circum_low_period_days, a high orbit in k_circum_high_period_days, an
/// L-point's halo in k_circum_halo_period_days, each from a start angle fixed by
/// the node so neighbouring orbits do not turn in step. A surface reads 0.
float circum_orbit_phase(orbital_node n, double days);
inline constexpr double k_circum_low_period_days  = 8.0;
inline constexpr double k_circum_high_period_days = 20.0;
inline constexpr double k_circum_halo_period_days = 40.0;

/// The screen point on @p m's orbit at screen angle @p th (radians, y down, 0 to
/// the right), advanced by the node's phase.
ImVec2 circum_orbit_point(const circum_node_mark& m, float th);

// Slots of a node held by an asset: the world's `orbital_slots_held`
// (space_assets.hpp, BL-1581), which every pip and the hover card's free count
// read. (The UI stub of the same name is retired: ADL found both.)

/// The node's on-screen name: "Vother L4", "Rivekhaik high orbit".
std::string orbital_node_display_name(const world& w, orbital_node n);

/// Lay out every node of the anchor and its moons. @p body_radius_px gives
/// each body's drawn radius (anchor first, then @p moons in order), so the
/// rings clear the disc.
std::vector<circum_node_mark> layout_circum_nodes(const world& w, entity_id anchor,
                                                  const std::vector<entity_id>& moons,
                                                  const std::vector<float>& body_radius_px,
                                                  const circum_frame& f);

/// BL-1809: move every mark through the camera - its centre and a ring's pip row to their
/// projected points, a diamond's pips beside it at their own px, `ring_r` to the ring's
/// radius at its centre's perspective scale. Lay everything that rides a node out FIRST:
/// orbit points are flat-plane maths.
void project_circum_nodes(std::vector<circum_node_mark>& marks, const space_camera& cam);

/// The low and high orbit rings. Drawn under the bodies; through @p cam (its projected
/// outline) once the marks are projected.
void draw_circum_node_rings(ImDrawList* dl, const std::vector<circum_node_mark>& marks,
                            const space_camera* cam = nullptr);

/// The drawn ring's lowest screen point (a ring's "foot"); a diamond's centre.
ImVec2 circum_node_foot(const circum_node_mark& m, const space_camera* cam);

/// The L-point diamonds and every node's slot pips. Drawn over the rings and
/// the bodies, under the labels. Constant pixel size at any zoom.
void draw_circum_node_marks(ImDrawList* dl, const std::vector<circum_node_mark>& marks);

/// The node under @p mouse, or −1. A diamond or a pip row wins over a ring;
/// among equals the nearest wins, then the lower index.
int hit_circum_node(const std::vector<circum_node_mark>& marks, ImVec2 mouse,
                    const space_camera* cam = nullptr);

/// The shared hover card for a node: name, free slots, and the thrust cost and
/// days from the player's home surface by `orbital_path`.
void draw_circum_node_card(const world& w, const circum_node_mark& m, ImVec2 mouse);

} // namespace ui
