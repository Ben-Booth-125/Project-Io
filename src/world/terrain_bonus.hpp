#pragma once

#include "components.hpp"

#include <string_view>
#include <vector>

// ---------------------------------------------------------------------------
// Terrain throughput bonus (TILES.md § Terrain as a throughput quantity).
//
// Ground that suits a works makes it run better. Pure functions of a tile's
// three axes and the building - no stored field, nothing on the serialisation
// seam, deterministic by construction - in the shape of terrain_combat.hpp and
// `landform_logistics_cost`.
//
// Ben's calls (2026-12-22): bonuses only (never below 1), the axes' shares add
// and the total stops at +15%, processing buildings read all three axes, and an
// extraction site reads only its landform, because substrate and cover already
// decide which deposits a tile holds and how rich they are.
// ---------------------------------------------------------------------------

namespace terrain_bonus
{

inline constexpr float k_cap = 0.15f; ///< The largest share one tile gives.

/// A bonus split by the axis that gives it, for a card that names its source.
/// `share` is the capped total; the three parts are each axis's own share, and
/// may sum past the cap.
struct reading
{
    float share     = 0.0f;
    float cover     = 0.0f;
    float substrate = 0.0f;
    float landform  = 0.0f;
};

/// processing_share, split by axis.
reading processing_reading(const tile_component& tc, std::string_view group, std::string_view recipe = {});

/// extraction_share, split by axis (landform only, by construction).
reading extraction_reading(const tile_component& tc, resource_type target, bool depositless);

/// The share (0 to k_cap) a processing building of product group @p group,
/// running recipe @p recipe (its `name`), earns on @p tc. Most rows key on the
/// group; a Power Plant's key on its plant type, the recipe (Ben, 2026-12-22).
/// Water and unknown groups earn 0.
float processing_share(const tile_component& tc, std::string_view group, std::string_view recipe = {});

/// The share (0 to k_cap) an extraction site of @p target earns on @p tc: its
/// landform only. A depositless site (a Well, a Fishing Wharf) earns 0.
float extraction_share(const tile_component& tc, resource_type target, bool depositless);

/// One line of what a tile suits: a building (or "Other works") and its share.
struct suit
{
    std::string_view who;
    float            share = 0.0f;
};

/// Everything @p tc gives a bonus to, largest first: each named processing
/// building whose share beats the tile's general one, then "Other works" at the
/// general share (plains), then a farm or quarry its landform suits - only when
/// @p deposits_known and the tile holds that deposit, so the list neither
/// promises a farm on ground with no produce nor reveals unprospected ground.
/// Empty on water and on ground that suits nothing. What the tile hover lists.
std::vector<suit> suits(const tile_component& tc, bool deposits_known);

/// 1 + processing_share: the output multiplier.
inline float processing_scalar(const tile_component& tc, std::string_view group, std::string_view recipe)
{
    return 1.0f + processing_share(tc, group, recipe);
}

/// 1 + extraction_share: the draw multiplier.
inline float extraction_scalar(const tile_component& tc, resource_type target, bool depositless)
{
    return 1.0f + extraction_share(tc, target, depositless);
}

} // namespace terrain_bonus
