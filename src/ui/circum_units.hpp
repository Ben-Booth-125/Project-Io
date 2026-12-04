#pragma once

#include "circum_assets.hpp"
#include "circum_nodes.hpp"
#include "ui_state.hpp"

#include "world/world.hpp"

#include <imgui.h>

#include <algorithm>
#include <map>
#include <string>
#include <utility>
#include <vector>

class recipe_registry;

// ---------------------------------------------------------------------------
// Space fleets, debris and storm marks on the near-space rungs (BL-1609) —
// docs/ui/CIRCUMPLANETARY.md § Orbital nodes and what sits at them,
// docs/military/SPACE_FLEETS.md, docs/ui/SELECTION.md § The space-unit element.
// ---------------------------------------------------------------------------
// FLEETS. A fleet is one nation's space units at one node (SPACE_FLEETS.md). The
// rung draws ONE mark per (node, owner) — the lead unit's hull mark (the lowest
// id), the count as a badge — on the ring's upper side (the low orbit's left,
// the high orbit's right; the assets walk down the other side) or above a
// diamond. A unit IN TRANSIT draws in the transit idiom (BL-1614,
// `draw_space_transit`): a dashed run from its origin node to its destination,
// with its own mark at its share of the way (days gone over the path's days).
// Units travelling together — one owner, one origin, one destination, one days
// remaining — are one mark. A landed Lander draws at its body's centre.
//
// DEBRIS. A node holding debris above the floor draws `icons::debris` beside it,
// sized by the level (log scale), its level on the node's hover card.
//
// SOLAR STORMS. A satellite the quarter's storm darkens, or a station whose
// modules it stops, carries `icons::storm_bolt` at its upper right — the asset
// layout marks it (circum_assets.cpp); this file holds the shared test.
//
// Immediate-mode: laid out from the live world each frame and never kept.
// ---------------------------------------------------------------------------

namespace ui {

/// One fleet (or one travelling group) as laid out this frame.
struct circum_fleet_mark
{
    entity_id lead  = null_entity;   ///< The lowest unit id: what a press selects.
    entity_id owner = null_entity;
    int       hull  = 0;             ///< The lead's space_hull.
    int       count = 0;
    bool      in_transit = false;
    bool      landed     = false;
    std::string node;                ///< Where it sits; in transit, its destination.
    ImVec2    pos {0.0f, 0.0f};
    float     r = 0.0f;
    // In transit only: the segment.
    ImVec2    from {0.0f, 0.0f}, to {0.0f, 0.0f};
    float     share = 0.0f;
    // BL-1825 (ship 3D models): past the rung's close zoom the mark draws as its ships'
    // models - the first `hull_n` (at most three) of its group, ascending id - not the glyph.
    bool      model  = false;
    int       hulls[3] = { 0, 0, 0 };
    int       hull_n = 0;
};

/// One node's debris as laid out this frame.
struct circum_debris_mark
{
    orbital_node node;
    float        level = 0.0f;
    ImVec2       pos {0.0f, 0.0f};
    float        r = 0.0f;
};

/// The share of a space unit's transit travelled: 1 − days_remaining / the
/// path's days (`orbital_path` on the default graph, as the move counts them,
/// at least 1). Clamped to [0, 1]. Pure.
float space_unit_transit_share(const world& w, const space_unit& u);

/// Does the quarter's storm strike @p a — a dark satellite, or a station core
/// in place at a struck node? Pure (the derived storm reads, solar_storm.hpp).
bool space_asset_storm_struck(const world& w, const space_asset& a);

/// Lay out every fleet at, and every transit between, @p nodes. @p model_r > 0 (the rung is
/// close, BL-1825): each mark is its ships' models in a circle of that radius, px.
std::vector<circum_fleet_mark> layout_circum_fleets(const world& w, const std::vector<circum_node_mark>& nodes,
                                                    float model_r = 0.0f);

/// The Solar rung's fleets (SOLAR.md § Space fleets): one mark per nation per
/// body at the body's upper-left, and a segment for each move between two
/// bodies. @p bodies maps each drawn body to its screen centre and radius.
std::vector<circum_fleet_mark> layout_solar_fleets(const world& w,
                                                   const std::map<entity_id, std::pair<ImVec2, float>>& bodies,
                                                   float model_r = 0.0f);

/// Lay out the debris at @p nodes.
std::vector<circum_debris_mark> layout_circum_debris(const world& w, const std::vector<circum_node_mark>& nodes);

void draw_circum_debris(ImDrawList* dl, const std::vector<circum_debris_mark>& marks);
/// Segments first, then marks; @p hovered and @p selected (unit ids) ring theirs. A mark
/// laid out as models (BL-1825) draws its ships seen from @p elevation_rad, the rung
/// camera's eye above the plane (90 degrees less its tilt).
void draw_circum_fleets(ImDrawList* dl, const std::vector<circum_fleet_mark>& marks, entity_id hovered,
                        entity_id selected, float elevation_rad = 1.5707963f);
/// The Circumplanetary mark's radius, px, and the close-in model circle's.
inline constexpr float k_circum_fleet_mark_r  = 13.0f;
inline constexpr float k_circum_fleet_model_r = 26.0f;
/// The Solar mark's radius and its model circle's.
inline constexpr float k_solar_fleet_mark_r  = 6.5f;
inline constexpr float k_solar_fleet_model_r = 12.0f;
/// BL-1835 (ship model grows with zoom; Ben, 2026-12-04): the cap on a model circle's
/// radius, as a share of the canvas's short edge, so a formation stays well inside it.
inline constexpr float k_fleet_model_cap_share = 0.12f;

/// The model circle's radius, px, at rung zoom @p zoom (0 short of @p close_zoom, where
/// the fleet draws as its mark). From its hand-off size @p base_r at close it grows in
/// proportion to the zoom - as the distances around it do - up to the cap,
/// k_fleet_model_cap_share of @p short_edge (never below @p base_r). Continuous at close.
inline float fleet_model_radius(float base_r, float zoom, float close_zoom, float short_edge)
{
    if (zoom < close_zoom || close_zoom <= 0.0f)
        return 0.0f;
    const float cap = std::max(base_r, k_fleet_model_cap_share * short_edge);
    return std::min(base_r * (zoom / close_zoom), cap);
}

/// The fleet mark under @p mouse, or −1. Nearest centre wins.
int hit_circum_fleet(const std::vector<circum_fleet_mark>& marks, ImVec2 mouse);

/// "Frigate", "Hauler" … for a hull value.
const char* space_hull_label(int hull);

/// THE SHARED CONTENT BUILDER for a space unit (SELECTION.md § the shared
/// content builders): hull, owner, state, node, Δv budget, propellant, hull
/// points, cargo, its fleet. The hover card and the Selection band both draw it.
void draw_space_unit_summary(const world& w, entity_id unit);

/// The hover card: the summary through the shared hover-card primitive.
void draw_circum_fleet_card(const world& w, entity_id unit, ImVec2 mouse);

/// The Selection band's card for a selected space unit, with the player's
/// orders (move with its Δv preview, dock, undock, refuel, bombard, a Lander's
/// embark and found base) queued to `ui.space.pending`. A fleet of more than one
/// draws the FLEET CARD (BL-1794; SELECTION.md § The space-unit element): the army
/// group element's frame - header, the fleet mark large, the fleet's stat grid, a
/// row per ship with a tick box - and an orders column applied to the ticked ships
/// or the whole fleet. A row's name opens that ship's own card (`ui.fleet.ship_card`),
/// with '< Fleet' back. A ship's own card, or a fleet of one, takes the same frame
/// over its one ship (BL-1811): its mark, its stat grid ("space_ship"), its row, the
/// modules it is fitted with and their kit, and its orders. Returns false (and draws
/// nothing) when `ui.selected_entity` is not a space unit.
bool draw_space_unit_selection(const world& w, ui_state& ui);

/// Which ships the space-unit card's orders take for the selected unit @p id: a
/// ship's own card (or a fleet of one) its one ship; the fleet card the ticked ships,
/// else the whole fleet (`whole` true: one fleet move). The card and a right-click
/// on a space canvas (BL-1813) read the same answer.
struct space_order_subjects
{
    std::vector<entity_id> subjects;
    bool whole = false;
};
space_order_subjects space_order_subjects_of(const world& w, const ui_state& ui, entity_id id);

/// BL-1813 (SPACE_RIGHT_CLICK_MOVE; CIRCUMPLANETARY.md, SOLAR.md): a right-click on a
/// space canvas with the player's own ships selected sends them to @p target, the
/// node under the cursor - the same move the card's destination list confirms
/// (`space_order_subjects_of`; the same path, held to the weakest budget; one
/// move_fleet for a whole fleet, a move_unit per ticked ship), queued to
/// `ui.space.pending`. A refusal is kept on `ui.fleet` and shown as a tooltip at
/// @p mouse until the pointer leaves it (`draw_space_right_click_refusal`). Returns
/// false - and does nothing - when no own ship is selected: the click is no order.
/// Takes only "which node is under the cursor", so any canvas that can name one,
/// 2D or not, routes its right-click here.
bool space_right_click_move(const world& w, ui_state& ui, orbital_node target, ImVec2 mouse);

/// The node a right-click on a BODY (not a node mark) means for the selected ships:
/// its surface when every ship ordered is a Lander, else its low orbit.
orbital_node space_right_click_body_node(const world& w, const ui_state& ui, entity_id body);

/// Each frame, on a canvas that routes right-clicks to `space_right_click_move`: the
/// last refusal as a tooltip while the pointer stays near where it was pressed.
void draw_space_right_click_refusal(ui_state& ui, ImVec2 mouse);

/// The Military ledger's Design tab, Space theatre: one row per hull, each the
/// door onto the space design canvas (BL-1799, space_design_canvas.hpp), a toggle.
void draw_space_hull_designs(const world& w, ui_state& ui);

/// BL-1819 (space designer tidy): a design's title - "<hull>: <name>" when the
/// nation has named its design for @p hull, else the hull's name.
std::string space_design_title(const world& w, entity_id nation, int hull);

} // namespace ui
