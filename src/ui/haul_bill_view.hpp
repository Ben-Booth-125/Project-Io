#pragma once
// ---------------------------------------------------------------------------
// BL-1843 (LP cost model) - THE BILL, READ FOR THE SCREEN
// ---------------------------------------------------------------------------
// LOGISTICS.md § Rules a cut keeps, 6: "Surfaced. A bill nobody can see is a silent tax:
// the Logistics lens and the building's cards show it." This is the one UI-side reader of
// the bill's arithmetic (world/lp_bill.hpp), shared by the Logistics lens, its ground card
// and the tile and building cards, so the three cannot disagree:
//
//   * THE COVER - `build_lp_cover`, the bill's own depot and station cover, held until the
//     day tick, the building count, the ground, the track or the logistics generation move.
//   * A TILE'S ROUTE - `lp_quote_tile` for a tile and an owner, held on the same stamp, so
//     a card that asks every frame routes once.
//
// Nothing here writes the world or is saved; the non-const world is only for the derived
// caches the routing reads through (the raster index, the rail network, the sea legs).

#include "world/world.hpp"

#include <string>

class recipe_registry;
struct lp_cover_map;
struct lp_building_row;
struct lp_tick;

namespace ui
{

/// The bill's depot and station cover for the whole world, cached on the stamp above.
const lp_cover_map& haul_cover(world& w);

/// The summed truck-depot bonus on @p tile (0.5 a covering depot level; 0 uncovered).
float haul_road_bonus(world& w, entity_id tile);

/// Running railway-station levels standing on @p tile.
int haul_station_levels(world& w, entity_id tile);

/// How a tile's haul reaches its market centre, as the bill prices it.
struct haul_route_view
{
    bool      reachable = false;
    bool      no_port   = false;  ///< an offshore rig with no own port within reach
    bool      at_centre = false;  ///< the tile IS its market's centre: loading alone
    int       mode      = 0;      ///< 0 road, 1 rail, 2 port (sea)
    float     distance  = 0.0f;   ///< effective distance, uncut
    float     weakest   = 1.0f;   ///< the weakest road link's transport factor (1 uncovered)
    float     per_weight = 0.0f;  ///< credits per unit of haul weight
    entity_id market    = null_entity;
};

/// @p tile's haul for @p owner, a rig through its own port when @p rig - the economy's
/// own quote (`lp_quote_tile` with the registry's hub pricing). Cached on the stamp.
haul_route_view haul_route_for(world& w, const recipe_registry* reg, entity_id owner, entity_id tile,
                               bool rig);

/// One short line for a card: "By road, distance 23; weakest link leaves 67%".
std::string haul_route_text(const haul_route_view& r);

/// The mode's word: "road", "rail", "port".
const char* haul_mode_word(int mode);

} // namespace ui
