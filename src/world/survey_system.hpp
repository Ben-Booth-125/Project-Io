#pragma once

#include "entity.hpp"
#include "world.hpp"

/// Survey system (BL-067) - bodies start unsurveyed off the home world, and a
/// nation reveals one by MAPPING it from orbit and then PROSPECTING it on the
/// ground (DISCOVERY.md § The geographic fog; below). The dispatched survey probe
/// - a paid dispatch, a transit, a scan - is retired (Ben, 2026-11-10, NR-1179;
/// BL-1639 (retire survey probe)): mapping then prospecting is the one route to a
/// body's ground. Pure and deterministic: the region partition and reveal order
/// are functions of grid dimensions and a fixed super-cell size, with no RNG, no
/// Lua, and no per-tile data exposed to Lua (standing-rules compliant).

// ---------------------------------------------------------------------------
// Region partition (deterministic, RNG-free)
// ---------------------------------------------------------------------------

/// Super-cell edge length, in tiles. The grid is partitioned into square regions
/// of this size; the last row/column of regions may be smaller. Region count
/// therefore scales with body size.
inline constexpr int survey_super_cell = 8;

/// Number of region columns / rows for a grid of the given dimensions.
inline int survey_region_cols(int grid_width)  { return (grid_width  + survey_super_cell - 1) / survey_super_cell; }
inline int survey_region_rows(int grid_height) { return (grid_height + survey_super_cell - 1) / survey_super_cell; }

/// Total survey regions for a grid — a pure function of its dimensions.
inline int survey_region_count(int grid_width, int grid_height)
{
    return survey_region_cols(grid_width) * survey_region_rows(grid_height);
}

/// Raster (row-major) region index of tile (col, row). This *is* the reveal index:
/// regions reveal in ascending index order, so region `k` is the `k`-th revealed.
inline int survey_region_of(int grid_width, int /*grid_height*/, int col, int row)
{
    const int rc = survey_region_cols(grid_width);
    return (row / survey_super_cell) * rc + (col / survey_super_cell);
}

/// Whether tile (col, row) is currently revealed under the given survey state.
/// A fully surveyed body shows every tile; otherwise a tile shows iff its region's
/// reveal-index is below `regions_done`.
inline bool survey_tile_visible(const survey_state& s, int grid_width, int grid_height, int col, int row)
{
    if (s.phase == survey_phase::surveyed) return true;
    if (s.phase == survey_phase::hidden) return false;
    return survey_region_of(grid_width, grid_height, col, row) < s.regions_done;
}

// ---------------------------------------------------------------------------
// Campaign start
// ---------------------------------------------------------------------------

/// Seed survey states at campaign start: `home_body` (and the star, which is never
/// surveyed by the player) open `surveyed`; every other body keeps the default
/// `hidden`. Idempotent — safe to call once after world construction.
void init_survey_states(world& w);

// ---------------------------------------------------------------------------
// Mapping, then prospecting (BL-1600) — DISCOVERY.md § Mapping, then prospecting
// ---------------------------------------------------------------------------
// Off the home world a survey reveals in two steps, PER NATION: ground is first
// MAPPED (its tiles and terrain readable to that nation) from orbit — by a Survey
// satellite at one of the body's nodes or a working station Observatory with the
// body in its owner's comms coverage (space_effects.hpp) — and only then
// PROSPECTED (its deposit bands readable to that nation) on the ground, by an
// ACTIVE rover or a LANDED Lander at the body's surface.
//
// THE UNITS. Mapping runs REGION by region (the survey partition above).
// Prospecting runs PROVINCE by province (Ben, 2026-12-02; BL-1798 (prospecting
// rework)): a province is revealed whole, with its deposits, and only once every
// tile of it is mapped. A body with no provinces is partitioned by the generation
// rule when it is first prospected (`partition_body_if_unpartitioned`); a
// generated world partitioned every gridded body already.
//
// THE STORE is `world::survey_knowledge`, keyed (nation, body): the mapped
// regions are the raster prefix [0, regions_mapped), the prospected provinces a
// set of province ids. The home world and the star are never recorded: the home
// world is surveyed for every nation, the star has no ground.
//
// PROSPECTING ORDER (BL-1820 (prospecting pace); Ben, 2026-12-03). One province at
// a time, a SEEDED UNIFORM DRAW among the nation's unprospected, wholly mapped
// provinces of the body, listed in the partition's order (ascending id). The draw
// is seeded from the world seed (`province_store::seed`), the nation, the body, the
// draw's month and the count the nation has prospected there, so two draws in one
// month differ and a replay is byte-identical. No landing site orders it.
//
// THE SEAT'S MIRROR. The canvases draw a seat's geographic fog from its fog store:
// the first seat's is the per-body `body_component::survey`, a seat past the
// first's its `world::seat_views` entry (BL-1882; `seat_survey_of`, world.hpp). So
// mapping or prospecting for a SEATED nation also writes THAT SEAT'S store, unless
// it is already `surveyed` (the body is `hidden`, or already being mapped from
// orbit): `scanning` with `regions_done` = the mapped count and
// `ticks_remaining` = `k_survey_ticks_orbit_mapped`, and `surveyed` once every
// region is mapped and every province prospected.
// An unseated nation's mapping writes no mirror, and one seat's never writes another's.
// ---------------------------------------------------------------------------

/// `survey_state::ticks_remaining` of a body being mapped from orbit for the
/// player: the one value the field holds below `surveyed` (no schedule runs).
inline constexpr int k_survey_ticks_orbit_mapped = -1;

/// BL-1882: seed seat @p seat's fog mirror from what its nation already knows
/// (`world::survey_knowledge`), as each mapping or prospecting step would have.
/// For a seat PAST THE FIRST only (`add_seat` calls it when a human takes a nation
/// mid-campaign); a no-op for the first seat, whose mirror is the old store.
void seed_seat_survey_view(world& w, entity_id seat);

/// Is @p body one survey knowledge may be recorded for? A non-star body with a
/// grid, other than the home world.
bool survey_knowledge_applies(const world& w, entity_id body);

/// @p nation's record for @p body, or null (nothing mapped yet, or the home world).
const body_survey_knowledge* survey_knowledge_of(const world& w, entity_id nation, entity_id body);

/// Has @p nation mapped region @p region of @p body? The home world: always.
bool survey_region_mapped(const world& w, entity_id nation, entity_id body, int region);

/// Is region @p region of @p body wholly prospected for @p nation — mapped, and
/// every tile of it in a prospected province? The home world: always. DERIVED
/// (the save's region bytes read it); a walk of the tiles, not a per-frame read.
bool survey_region_prospected(const world& w, entity_id nation, entity_id body, int region);

/// Is tile (col, row) of @p body mapped for @p nation — its terrain readable?
bool survey_tile_mapped(const world& w, entity_id nation, entity_id body, int col, int row);

/// Is tile (col, row) of @p body prospected for @p nation — its province
/// prospected, so its deposit band readable? Only ever true on mapped ground.
bool survey_tile_prospected(const world& w, entity_id nation, entity_id body, int col, int row);

/// The same answer for a tile held by id (the cheap form for a per-tile loop).
bool survey_tile_id_prospected(const world& w, entity_id nation, entity_id tile);

/// Has @p nation mapped every tile of @p pr? The home world: always.
bool survey_province_mapped(const world& w, entity_id nation, const province& pr);

/// Has @p nation prospected province @p pid of @p body? The home world: always.
bool survey_province_prospected(const world& w, entity_id nation, entity_id body, uint32_t pid);

/// @p nation's provinces of @p body: how many there are, how many it has mapped
/// whole and how many it has prospected. The home world: all of each.
struct survey_province_tally
{
    int total      = 0;
    int mapped     = 0;
    int prospected = 0;
};
survey_province_tally survey_province_counts(const world& w, entity_id nation, entity_id body);

/// Is @p body surveyed for @p nation — every region mapped, every province prospected?
bool survey_body_surveyed_for(const world& w, entity_id nation, entity_id body);

/// Map up to @p k more regions of @p body for @p nation, in raster order. Returns
/// the regions mapped (0 on the home world, the star, a body with no grid, or one
/// already fully mapped by @p nation).
int survey_map_regions(world& w, entity_id nation, entity_id body, int k);

/// Why a prospecting step did or did not prospect.
enum class survey_prospect_result
{
    prospected,     ///< One province prospected.
    not_mapped,     ///< Refused: no wholly mapped province left unprospected (nothing mapped, or all done).
    complete,       ///< Every region mapped and every province prospected.
    invalid         ///< The home world, the star, a body with no grid, or no such nation.
};

/// `draw_tick` meaning "the world's current econ tick".
inline constexpr int k_prospect_draw_world_tick = -2147483647 - 1;

/// Prospect ONE province of @p body for @p nation: a seeded uniform draw among the
/// unprospected, wholly mapped provinces (see above), seeded with @p draw_tick
/// (default: `w.current_econ_tick`). Refused (`not_mapped`) when none is
/// left — prospecting never runs ahead of mapping. Partitions a body with no
/// provinces first. @p province_out names the province prospected (0 none).
survey_prospect_result survey_prospect_province(world& w, entity_id nation, entity_id body,
                                                uint32_t* province_out = nullptr,
                                                int draw_tick = k_prospect_draw_world_tick);

/// Prospect up to @p k provinces of @p body for @p nation, one at a time by the
/// rule above; stops at the first refusal. Returns how many it prospected.
int survey_prospect_provinces(world& w, entity_id nation, entity_id body, int k);
