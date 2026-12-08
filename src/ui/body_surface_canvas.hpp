#pragma once

#include "ui_state.hpp"
#include "world/economy_system.hpp" // economy_report (Production lens)
#include "world/hard_coded_world.hpp" // generation_report (Continent lens)
#include "world/recipe_registry.hpp" // recipe_registry (Production / Opportunity lenses)
#include "world/world.hpp"

#include <imgui.h>

namespace ui {

/// Draw the Body Surface Canvas into the given region using the ImGui
/// background draw list.
///
/// A pointy-top hex grid for state.active_body: each tile is a coloured
/// hexagon keyed to its terrain, buildings are marked with a small square,
/// and hovering a tile shows its full data. The player can pan (middle mouse)
/// and zoom (scroll wheel).
///
/// This is the bottom rung of the canvas ladder, so it is only ever drawn as
/// the primary viewport — never the minimap. All sizes are derived from @p size.
///
/// @param w             Read-only world state.
/// @param state         Shared UI state; mutated on tile click and pan/zoom.
/// @param reg           Recipe / economy registry — read where a lens or marker needs
///                      to value outputs and recipes.
/// @param report        Most recent economy-step report — the hover card and the
///                      Logistic Points reads take it.
/// @param gen           The world's generation report (app::m_generation_report) — the
///                      Continent lens reads the active body's retained plate field from
///                      it. Presentation data, matched by body name (BL-226); the same
///                      source the Tile Ledger's biography reads.
/// @param origin        Top-left of the region, in screen pixels.
/// @param size          Width and height of the region, in screen pixels.
/// @param input_enabled When true, hover and click are processed. The caller
///                      disables input for whichever canvas the mouse is not over.
///
/// The active lens's key takes NO position argument (BL-602). It goes in the one lens
/// chrome region — the minimap's header, top right — which `ui::lens_chrome_rect`
/// owns, so the canvas neither knows nor passes where its legend lands.
void draw_body_surface_canvas(const world& w, ui_state& state, const recipe_registry& reg,
                              const economy_report& report, const generation_report& gen,
                              ImVec2 origin, ImVec2 size, bool input_enabled);

/// The Planetary rung's STEPPED zoom (Ben, 2026-09-01): player zoom moves
/// through a fixed x2 ladder — kMinZoom * 2^k, k = 0..4, topping out at
/// kMaxZoom — rather than a continuous factor. Each rung doubles the drawn hex
/// radius, which is what lets the ground bake keep a texture tier per rung and
/// stay crisp at every step (docs/ui/RENDERING.md § Level of detail). Returns
/// the ladder zoom one step up (@p direction > 0) or down (< 0) from
/// @p current; verify's set_zoom stays free-form, so scripted framings are
/// unaffected.
float planetary_zoom_stepped(float current, int direction);

/// Refresh the intra-body vision model for state.active_body (BL-151/152/154). Rebuilds
/// state.permanent_vision (radius-2 pockets around the player's building tiles + 3-wide
/// corridors from the corp centre of operation to each market centre it operates in) and
/// state.convoy_beams (the tile path + progress/speed of each live player intra-body
/// convoy, for the render-time moving head/tail beam). Called every frame from the app
/// loop — it needs a non-const world for the (cached) pathfinder, so it cannot run in
/// the const-world draw; per-frame keeps it correct across a body switch, and the beam
/// paths are route-cache hits after the first build.
///
/// @param w        World (non-const: the intra-body pathfinder mutates its route cache).
/// @param state    Shared UI state; permanent_vision and convoy_beams are rebuilt.
/// @param now_days Current continuous sim time in elapsed days (stored as the beam clock).
void update_body_vision(world& w, ui_state& state, double now_days);

/// Refresh the Trade-flow lens's ROUTES for state.active_body (Ben, 2026-10-26; LENSES.md
/// § Trade-flow lens): per flow of the player's trailing window, the tiles its newest
/// shipment was priced on (`convoy_route_tiles` over the recorded waypoints), cached on
/// those waypoints and the logistics generation. A no-op (and cleared) off the lens.
/// Non-const for the reason update_body_vision is: the pathfinder fills its cache.
void update_trade_flow_routes(world& w, ui_state& state);

/// Refresh the Logistics lens (overlay_mode::throughput) for state.active_body
/// (LENSES.md § Logistics lens; LOGISTICS.md § Logistic Points). A no-op unless that
/// lens is active.
///
/// BL-1843 (LP cost model): Logistic Points are a credit BILL, not a pool, so the lens
/// reads the bill's own cover - each road tile of the player's nation with its summed
/// truck-depot bonus (`build_lp_cover`, through haul_bill_view.hpp) - rings the nation's
/// running depots, stations and ports with their levels, joins its off-road units to the
/// nearest road by a dash, and reads the nation's bill for the key off @p resolved's
/// building rows (the economy report's `logistic_points`: need = the planned bill in
/// credits, granted = what was charged). Before the first economy tick those rows are
/// empty and the key says so; nothing here resolves or bills on its own.
///
/// Non-const for exactly the reason update_body_vision is: the draw holds a
/// `const world&` and must not be the thing that populates a cache. What lands in
/// `ui_state` is derived VIEW state on the same footing as permanent_vision: rebuilt
/// on every call, never serialised, never in state_hash, never read back by the sim.
///
/// @param w      World (non-const: the cover and raster reads build derived caches).
/// @param state  Shared UI state; the lp_* lens fields are rebuilt.
/// @param reg    Recipe registry. Unused; kept so the call site is stable.
/// @param resolved The last economy tick's Logistic Point rows (the bill's reading).
void update_body_throughput(world& w, ui_state& state, const recipe_registry& reg,
                            const lp_tick& resolved);

} // namespace ui
