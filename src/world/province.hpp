#pragma once

#include "entity.hpp"
#include "faithful_unordered_map.hpp" // tile_province (BL-1034: a copied world ticks as its source)

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <map>
#include <unordered_map>
#include <vector>

// ---------------------------------------------------------------------------
// Province partition (BL-515) — provinces GROWN from settlement, stopped by
// terrain
// ---------------------------------------------------------------------------
// ALGORITHM RULING, 2026-08-21 (Ben, having seen the 3x3-block partition
// rendered): "packing each province perfectly looks nice, but it is scarcely
// how borders were defined in history." BL-515 replaces the block partition —
// the third and settled algorithm. What the province IS, and everything
// downstream of it (BL-511 rendering, BL-513's ceiling, march_unit's payload),
// is unchanged; only the shapes are drawn differently.
//
// A deterministic, seeded partition of every body's tiles into small,
// contiguous, purely spatial cells.
//
// BL-516 (Ben, 2026-08-21): "We can also draw provinces over the ocean, using
// 3-12 size coastal tile provinces. Ocean provinces should be much larger, but
// not larger than say 80 tiles." So the partition now covers WATER as well, in
// three DOMAINS that are partitioned separately and never mix:
//
//   * LAND          — passes 1-3 below, the 7-12 band, unchanged in every respect.
//   * COASTAL WATER — the shoreline ring and the lakes, on the SAME 3-12 band as
//                     land. No population centre seeds one; it is hinterland only.
//   * OPEN OCEAN    — the sea out of sight of land, on its own much larger band.
//
// A PROVINCE NEVER SPANS TWO DOMAINS. The land-only invariant is NARROWED, not
// deleted (NR-428): every LAND province is still hex-connected land, and no
// province anywhere mixes land with water or a lake with the sea. The domains
// are exclusive by construction — a tile's substrate names exactly one — so the
// claim is structural rather than checked.
//
// WHAT MAY BE IN A SEA PROVINCE IS A DOMAIN QUESTION (BL-778). This read
// "nothing can be in a sea province yet... units are land-bound (march_unit
// refuses a water destination outright)". march_unit now asks the unit TYPE
// which domains it may cross (docs/military/MILITARY.md § Domains and
// traversal): a land row may enter coastal water its own polity owns, a naval
// row may hold water outright, and open ocean is closed to everything else.
// Buildings still refuse water — the port is the named exception and is not
// built yet — so a sea province remains largely empty in the campaign, because
// the campaign raises no naval rows, not because water is a wall.
//
// The province is deliberately NOT the region: no name, no owner, no culture,
// no economy. It exists because BL-467 (battle state) needs an engagement
// envelope with a stable identity, and folds the province id into the battle's
// seed stream.
//
// THE FOUR RULINGS THE ALGORITHM IMPLEMENTS
//
//   1. Provinces GROW FROM POPULATION CENTRES, and seed strength scales with
//      the centre's scale (1-5): a metropolis draws a larger province than a
//      village does.
//   2. BOUNDARIES ARE RIVERS AND ELEVATION DIFFERENCE. Roads are NOT an input
//      (Ben, 2026-08-25; BL-623, provinces before roads — overturning the
//      2026-08-21 road-binds half of this ruling): the partition runs BEFORE
//      generate_roads, so every province's settlement exists when the lattice
//      is laid. Roads still never divide — they simply are not read.
//   3. Country no centre reaches becomes HINTERLAND provinces under the same
//      boundary rules, seeded from the LEAST-ACCESSIBLE tile so a hinterland is
//      shaped by its terrain rather than being whatever was left over.
//   4. Size is a growth BUDGET, not a clamp: 7-12 soft, 3-12 hard, and
//      BOUNDARIES WIN TIES. TINY PROVINCES ARE KEPT — "don't reject tiny
//      provinces" — so nothing is merged away to satisfy a floor. 12 is a
//      PREFERENCE (Ben, 2026-08-21, NR-438: "we prefer up to 12 tiles, but up
//      to 20 is permitted in rare cases"); the absolute bound is 20, and it is
//      the only size claim the harness asserts.
//
// A PROVINCE IS ITS CENTRE'S GROUND (Ben, 2026-09-26; BL-1133) — superseding
// rulings 3 and 4 ON THE LAND OF A BODY THAT HAS CENTRES ("covered land"): the
// centre fill runs until its nation's land is covered, across the settled line
// as well as within it (Ben, 2026-09-27, NR-954 B; BL-1150), so provinces =
// centres and none is left without one; the budget becomes a
// WEIGHT ON REACH (delegated reading NR-953: scale divides step cost), which
// is what keeps ruling 1 true; the 20-tile cap and the preferred 12 no longer
// bind there. Leftover ground exists only where no centre of the nation can
// reach at all — an uncentred island — and gets an anchor founding, counted.
// The size band below still binds the two water domains and the land of an
// UNSETTLED body (no centre anywhere), where rulings 3 and 4 still stand.
//
// THE ID ORDER IS STILL THE CONTRACT. Downstream code walks provinces in
// ascending `province::id` and gets an order that does not depend on container
// internals, tile-map iteration order, or the order bodies were created in.
//
// THE PARTITION IS PART OF WORLD GENERATION AND VERSIONS WITH IT. It is never
// patched in place: a change to the algorithm re-rolls every battle in every
// world. Authority: docs/generation/PROVINCES.md § The partition,
// docs/GLOSSARY.md (the spatial vocabulary) and BL-515.
// ---------------------------------------------------------------------------

struct world;
struct tile_component;

// ---------------------------------------------------------------------------
// The size band — a GROWTH BUDGET, not a clamp (Ben's ruling, 2026-08-21)
// ---------------------------------------------------------------------------
// RETIRED ON COVERED LAND (Ben, 2026-09-26; BL-1133, a province is its
// centre's ground; PROVINCES.md § The size band): nothing stops a body's centre
// fill before its land is covered, so none of the four numbers below binds a
// province there. They are KEPT because two things still read them — the
// coastal-water domain, which Ben gave land's band ("3-12 size coastal tile
// provinces"), hard cap included; and the spaced hinterland of an UNSETTLED
// body's land (no centre anywhere), which is still drawn by the band. Every
// size claim the harness makes is scoped to those two.

/// Soft floor of the target band, and the growth budget a hinterland seed is
/// given. SOFT: a region grows freely until it holds this many tiles, and past
/// it annexes only ground NO HARDER TO REACH than the ground it already holds
/// (the mean of its own step costs — see build_province_partition's pass 1).
/// That self-referential brake is what "boundaries win ties" means
/// mechanically, and it needs no threshold constant of its own. Nothing
/// enforces this floor downward: a province that ran out of land ships small.
inline constexpr std::size_t k_province_min_tiles = 7;

/// PREFERRED ceiling, and the clamp GROWTH obeys. Passes 1 and 2 stop here
/// outright, whatever the cost of the next edge. It is NOT the bound a shipped
/// province is guaranteed to satisfy — see `k_province_hard_cap_tiles`.
///
/// Ben, 2026-08-21, ruling on NR-438: "We prefer up to 12 tiles, but up to 20
/// is permitted in rare cases." So 12 stopped being the one absolute rule in
/// this file the moment singleton absorption (pass 3) could carry a full
/// region past it, and the ruling makes that deliberate rather than a slip.
inline constexpr std::size_t k_province_max_tiles = 12;

/// HARD CAP — the bound that really is absolute, and the only size assertion
/// the harness makes (Ben, 2026-08-21, NR-438). Nothing in the partition may
/// ship a province larger than this; `province_partition_harness` § P5a fails
/// if one does. SCOPED since BL-1133 (a province is its centre's ground) to
/// what the band still draws: coastal water and an unsettled body's
/// hinterland. Covered land has no cap.
///
/// It is not enforced by a clamp, and deliberately so. Absorption picks a
/// singleton's CHEAPEST neighbour, and choosing a costlier one to respect a
/// size bound would contradict the cheapest-edge rule the whole growth model is
/// expressed in. So the cap is ASSERTED rather than imposed: it is a claim about
/// what the cost model produces, and it breaks loudly if that stops being true.
///
/// Headroom, measured: the shipped partition tops out at 16 tiles across the
/// 6-seed sweep, so the cap holds today with four tiles to spare. The over-12
/// share (4.9% at the time of the ruling) is REPORTED by the harness, never
/// asserted — "rare" is Ben's judgement to make against a number, and no
/// threshold for it has been chosen.
inline constexpr std::size_t k_province_hard_cap_tiles = 20;

/// Hard-target floor (Ben: "3-12 hard target"). A region takes its first three
/// tiles WHATEVER THEY COST — the growth rule refusing to stop early, which is
/// not the same thing as a repair pass, and nothing is ever merged. It can
/// still be missed: an island of two tiles ships at two tiles, because the land
/// genuinely ran out. That is the case "don't reject tiny provinces" protects,
/// and the harness reports how often it happens rather than asserting it away.
inline constexpr std::size_t k_province_hard_min_tiles = 3;

/// Minimum hex spacing between HINTERLAND seeds (and between a hinterland seed
/// and a population centre): a chosen seed blocks every land tile within
/// `this - 1` steps of it, measured geodesically over land so a strait counts
/// as the distance it really is.
///
/// THIS, NOT THE BUDGET, IS WHAT SETS HINTERLAND PROVINCE SIZE. Seeds are all
/// chosen before any of them grows and then grow simultaneously, so a province
/// is as big as the terrain lets it reach before meeting its neighbours.
///
/// PINNED STRUCTURALLY, and confirmed by measurement. Seeds at minimum
/// separation d tile a plane in cells of area (sqrt(3)/2) * d^2 tiles:
/// d = 3 gives 7.79, the only integer spacing whose ideal cell lands inside the
/// 7-12 band at all (d = 2 gives 3.46, d = 4 gives 13.86). Measured mean over
/// the 6-seed sweep in `province_partition_harness` section D: 7.87 tiles
/// against the ideal 7.79 — near enough that the lattice argument is the real
/// explanation of the size, which is the point of pinning it structurally.
inline constexpr int k_province_seed_spacing = 3;

// ---------------------------------------------------------------------------
// The SEA size band (BL-516) — the same shape of rule, at the sea's scale
// ---------------------------------------------------------------------------
// Ben gave ONE number: "not larger than say 80 tiles". Everything else here is
// derived from it by the same lattice argument that pins the land spacing, so
// no second threshold is invented and none is chosen for feel.
//
// COASTAL WATER TAKES THE LAND BAND EXACTLY — 7-12 soft, 12 preferred, 20 hard
// cap — because Ben named that band for it ("3-12 size coastal tile
// provinces"). It therefore has no constants of its own; it reuses the ones
// above, hard cap included.

/// PREFERRED ceiling on an OPEN-OCEAN province, and the clamp GROWTH obeys —
/// the exact counterpart of `k_province_max_tiles` on land, and the number Ben
/// chose. Growth stops here outright.
///
/// THERE IS DELIBERATELY NO SEPARATE SEA HARD CAP. Land needed one because Ben
/// ruled a preference (12) and a bound (20) as two different numbers; for the
/// sea he named one number, and inventing a second would be exactly the
/// threshold-nobody-chose this file keeps refusing to invent. What the harness
/// asserts instead is the EXACT IDENTITY — every tile above 80 arrived by
/// singleton absorption, never by growth — which needs no second constant and
/// is a stronger claim than a headroom bound. Section W reports the spread.
inline constexpr std::size_t k_sea_province_max_tiles = 80;

/// Minimum hex spacing between OPEN-OCEAN seeds, over open ocean. THIS, not the
/// budget, is what sets open-ocean province size — the same relation the land
/// spacing has to the land band.
///
/// PINNED BY MEASUREMENT, 2026-08-21, against the cap above.
///
/// THE PIN RULE: the LARGEST spacing at which the cap is still a GUARD rather
/// than a CLAMP. "Guard, not clamp" is not a matter of taste here — it has an
/// instrument. Seeds at minimum separation d tile a plane in cells of area
/// (sqrt(3)/2) * d^2, so the lattice PREDICTS a mean size; where growth is
/// running into the ceiling instead of meeting its neighbours, the measured mean
/// falls away from that prediction and provinces pile up on the cap exactly.
/// The sweep (6 seeds, `province_partition_harness` section W) is in
/// docs/generation/PROVINCES.md § Three domains, never mixed; at d = 8 one
/// province in nine sits exactly on 80 and the mean has already broken from its
/// prediction, while at d = 7 the measured mean still MATCHES the lattice —
/// which is the evidence that terrain and spacing set the size, not the cap.
inline constexpr int k_sea_province_seed_spacing = 7;

/// Soft growth budget for an open-ocean province: the ideal lattice cell of the
/// spacing above ((sqrt(3)/2) * 49 = 42.4), rounded. STRUCTURAL, and the exact
/// analogue of the land band's `k_province_min_tiles` (7) sitting at its own
/// ideal cell (7.79) — past this, a region annexes only water no harder to reach
/// than the water it already holds, exactly as on land.
inline constexpr std::size_t k_sea_province_soft_target = 42;

// ---------------------------------------------------------------------------
// The off-world band (BL-1821; PROVINCES.md § Off-world provinces)
// ---------------------------------------------------------------------------
// Every body but the homeworld draws its land and coastal-water provinces at
// about the homeworld's mean province size (~27 tiles), not on the 7-12 band an
// unsettled body used to share with the homeworld's water. Ben, 2026-12-03:
// "we need to make provinces bigger on other bodies to match the large
// provinces we have on the starting planet."
//
// Derived by the sea band's lattice argument, from the one target: seeds at
// spacing d tile cells of (sqrt(3)/2) d^2; the soft budget is that cell and
// the growth cap twice it (the sea's ratio, so the cap guards rather than
// clamps). Off the homeworld the fill runs PAST its ideal cell -- the soft
// brake lets a region on even ground keep spreading, and absorption adds the
// singletons -- so the spacing is pinned by measurement against the target,
// as the sea's is: at seed 0, d = 6 (cell 31.2) measured a 34.3-tile mean
// against the homeworld's 27.9; d = 5 (cell 21.7) is the spacing below
// (tools/verify/system_size_harness.cpp, row Z8, reads it). The open ocean
// keeps its own band (already ~41 tiles).
inline constexpr int         k_offworld_province_seed_spacing = 5;
inline constexpr std::size_t k_offworld_province_soft_target  = 22;
inline constexpr std::size_t k_offworld_province_max_tiles    = 44;

// ---------------------------------------------------------------------------
// The cost model — what makes an edge a border (BL-515)
// ---------------------------------------------------------------------------
// Growth is a cost-weighted flood fill. The cost of stepping from one tile to
// its hex neighbour is what draws the border: an expensive edge is one a
// province stops at. Costs are INTEGERS so a tie is exact and breaks on a
// stable key, never on float noise or container order.
//
//   cost(a, b) = base + river + elevation + jitter
//
// Roads are deliberately ABSENT from the model (BL-623, provinces before
// roads): the partition runs before generate_roads, so there is no road field
// worth reading when the borders are drawn. The road-bind divisor that used to
// close this formula retired with that reorder.
//
// Every coefficient below is either STRUCTURAL (read off a domain the codebase
// already defines) or PINNED BY MEASUREMENT (BL-463's discipline), and says
// which it is. None is picked for feel.
// ---------------------------------------------------------------------------

/// Plain ground: flat, riverless, unroaded. The unit every other term is quoted
/// against — the river cost is four of these, the jitter is half of one — so
/// changing it rescales the whole model rather than shifting one term.
inline constexpr int k_province_edge_base_cost = 10;

/// Crossing a river: charged on a step ONTO or OFF a LAND course tile
/// (`tile_component::river_edges != 0`; a river's water mouth charges nothing,
/// so the water domains are unaffected) that is not a step the river flows
/// through (Ben, 2026-10-01, NR-962 B; BL-1156, a river divides its banks), so
/// bank to bank pays it twice and travel along a course pays nothing extra.
/// Four times plain ground: a river is
/// the strongest single boundary signal the terrain offers, and this is the
/// anchor the elevation coefficient is then pinned AGAINST rather than a
/// number chosen on its own.
inline constexpr int k_province_river_edge_cost = 40;

/// Elevation cost per unit of normalised height difference (BL-517's retained
/// `tile_component::height`, [0, 1]). The term is `round(|dh| * this)`, so it
/// scales with the gradient exactly as ruled.
///
/// PINNED BY MEASUREMENT, 2026-08-21, against the river anchor above: a
/// gradient at the 90th percentile of adjacent-land steepness should cost the
/// same to cross as a river. `province_partition_harness` section C measures
/// the adjacent-land |dh| distribution over a seed sweep and prints the implied
/// coefficient on every run for exactly this purpose. The measurement, 653,910
/// adjacent land edges pooled over 6 seeds plus the default world:
///
///   mean |dh| 0.0270   p50 0.0186   p90 0.0586   p99 0.1406
///   implied k = k_province_river_edge_cost / p90 = 40 / 0.0586 = 682.7
///
/// The value below is that implied coefficient, rounded. What it makes true, in
/// the terms the ruling is written in: PER STEP, a p90 gradient costs what one
/// step onto or off a river course costs (40). Since BL-1156 (a river divides
/// its banks) a crossing from bank to bank is TWO such steps, so crossing a
/// river costs twice a p90 slope; the pin is per step and was not re-tuned.
/// The median edge (0.0186 -> 13) costs a shade over plain
/// ground, and a cliff (p99, 0.1406 -> 96) is nearly impassable to growth.
///
/// It is measured on TERRAIN ALONE, so re-pinning it does not chase its own
/// tail: the |dh| distribution does not depend on the partition it feeds.
inline constexpr int k_province_height_cost = 683;

/// Seeded jitter added to every edge cost, as `fold(seed, lo, hi) % this` — so
/// 0..4 on a base of 10.
///
/// STRUCTURAL: half the base cost. Enough to break a tie between two equally
/// plausible borders, so borders are irregular rather than perfectly
/// cost-optimal (organic is the point of the item); never enough to outweigh a
/// river or a real slope. It is also what keeps the partition SEED load-bearing
/// now that the fill is otherwise a pure function of terrain.
///
/// No RNG stream is consumed: the draw is a stateless fold, symmetric in the
/// two tile ids, so the cost of an edge does not depend on which side it is
/// read from.
inline constexpr int k_province_edge_jitter = 5;

// ---------------------------------------------------------------------------
// THE NORMALISING PASS (Ben, 2026-10-18; PROVINCES.md § The normalising pass)
// ---------------------------------------------------------------------------
//
// The band a SETTLED land province (covered land, not an uncentred island) is
// evened into once, scaled by its anchor centre's scale s (1-5): too small
// below 24·f(s) tiles, too large above 100·f(s), f(s) = 1 + (s - 1)/2 — so
// 24-100 for a village and 72-300 for a scale-5 city. The base band is Ben's;
// the scaling is the calibration NR-1052 recorded. Integer by construction:
// 24·f(s) = 24 + 12(s - 1) and 100·f(s) = 100 + 50(s - 1).

/// The base floor, f(1) = 1: a village's province is too small below 24 tiles.
inline constexpr std::size_t k_province_norm_floor_base = 24;
/// The base ceiling, f(1) = 1: a village's province is too large above 100.
inline constexpr std::size_t k_province_norm_ceiling_base = 100;

/// 24·f(s), the floor for an anchor of scale @p scale (clamped to 1-5).
inline constexpr std::size_t province_norm_floor(int scale)
{
    const int s = scale < 1 ? 1 : (scale > 5 ? 5 : scale);
    return k_province_norm_floor_base + (k_province_norm_floor_base / 2) * static_cast<std::size_t>(s - 1);
}

/// 100·f(s), the ceiling for an anchor of scale @p scale (clamped to 1-5).
inline constexpr std::size_t province_norm_ceiling(int scale)
{
    const int s = scale < 1 ? 1 : (scale > 5 ? 5 : scale);
    return k_province_norm_ceiling_base + (k_province_norm_ceiling_base / 2) * static_cast<std::size_t>(s - 1);
}

static_assert(province_norm_floor(1) == 24 && province_norm_floor(5) == 72, "24·f(s)");
static_assert(province_norm_ceiling(1) == 100 && province_norm_ceiling(5) == 300, "100·f(s)");

/// The ground score an anchor founding picks its site by — habitability times
/// (1 + summed extractable deposit) — with @p gated set when the tile passes
/// the population-centre placement gate. ONE DEFINITION, shared by the
/// uncentred-island founding (`ensure_province_anchor_centres`) and the
/// normalising pass's choice of where a split piece grows from, so the piece
/// grows from the tile its village is founded on (unless a later cut hands the
/// piece better ground, which the founding then takes). The pick both
/// make: gated before ungated, higher score, then the lower tile id.
double province_anchor_site_score(const tile_component& tc, bool& gated);

/// What pass 3 (singleton absorption) did, so the pass is measurable rather
/// than merely asserted. Filled on request by `build_province_partition`;
/// gathering it changes nothing about the partition that is built.
struct province_absorption_stats
{
    /// Size-1 regions present when pass 3 started — the population of the
    /// problem Ben's ruling names.
    int singletons_before = 0;

    /// How many of those were absorbed into a neighbour.
    int absorbed = 0;

    /// How many remain because they have NO LAND NEIGHBOUR: true islands, kept
    /// by ruling. `singletons_before == absorbed + true_islands` always.
    int true_islands = 0;

    /// Fixpoint iterations run (>= 1 whenever any singleton existed).
    int passes = 0;

    /// Absorptions that pushed a survivor PAST the PREFERRED ceiling
    /// `k_province_max_tiles` (or `k_sea_province_max_tiles` on the open ocean).
    /// Reported, never prevented — permitted by ruling (Ben, 2026-08-21) up to
    /// `k_province_hard_cap_tiles`, which IS asserted.
    /// See the pass-3 note on build_province_partition.
    int over_ceiling_created = 0;

    /// The same count SPLIT BY DOMAIN, indexed by `province_kind` (BL-516).
    /// Sums to `over_ceiling_created`.
    ///
    /// It exists so each domain's ceiling can be asserted as the exact identity
    /// "every tile over the ceiling arrived by absorption" rather than as a
    /// weaker inequality that a breach in one domain could hide behind another's
    /// headroom. Ben's 80-tile sea ceiling is the one number he chose for the
    /// water, and it carries no separate hard cap, so it needs a check that
    /// cannot be satisfied by accident.
    ///
    /// COVERED LAND COUNTS NOTHING HERE (BL-1133): a body whose centres seed
    /// its land grows with no ceiling, so it has no breach to count, and the
    /// land identity is asserted over an UNSETTLED body's hinterland only.
    int over_ceiling_by_domain[3] = { 0, 0, 0 };

    // --- Covered land (BL-1133, a province is its centre's ground) ----------

    /// Bodies whose land the centres seeded, so the fill ran unbounded.
    int covered_bodies = 0;

    /// Leftover provinces on covered land: each an UNCENTRED ISLAND — ground
    /// of a nation that no centre of it can reach at all under the nation lock
    /// (the settled line is not a lock, BL-1150) — grown whole, and the ones
    /// `ensure_province_anchor_centres` founds a village in.
    int uncentred_regions = 0;

    /// Centre singletons absorbed on covered land: a centre whose province
    /// was only its own tile (hemmed in by larger reach) joins its cheapest
    /// neighbour under pass 3, so its province holds two centres. The one way
    /// covered land ends with fewer provinces than seeded centre tiles.
    int covered_centre_singletons_absorbed = 0;

    // --- The normalising pass (Ben, 2026-10-18) -----------------------------
    // Counted over SETTLED land only: covered land's centre-seeded provinces,
    // never an uncentred island, water, or an unsettled body's hinterland.

    /// Settled land provinces as the fill left them, and after the pass.
    int norm_settled_before = 0;
    int norm_settled_after  = 0;

    /// Provinces over their ceiling that were split, and the pieces added
    /// (a province split in three adds two).
    int norm_split        = 0;
    int norm_pieces_added = 0;

    /// Settled provinces holding no seed centre once the pass is done — only a
    /// split piece can be one, and each is a province
    /// `ensure_province_anchor_centres` founds a scale-1 village in.
    int norm_unseeded_pieces = 0;

    /// Merges made: a province under its floor joined a neighbour.
    int norm_merged = 0;

    /// The counted exceptions, read off the finished pass (provinces, not
    /// parents). INDIVISIBLE: above its ceiling, because no further cut kept
    /// every piece at or above its own floor (a merge never makes one).
    /// NO TARGET: still below its floor, with no same-nation settled
    /// neighbour the merge would not push over that neighbour's ceiling.
    int norm_indivisible = 0;
    int norm_no_merge_target = 0;

    /// Provinces holding a seed centre after the pass, minus before it — the
    /// term the fill's ledger (seeded provinces = seed tiles - hemmed
    /// singletons absorbed) gains once merges join two seeded provinces and a
    /// split separates a hemmed centre into its own piece.
    int norm_seeded_delta = 0;
};

/// One province — a contiguous run of land tiles on a single body.
/// Which DOMAIN a province was drawn over (BL-516). Exclusive: a province holds
/// tiles of exactly one domain, because the three substrate predicates are
/// exclusive and each domain is partitioned on its own.
///
/// NOT SERIALISED, and deliberately not a field on `province`: it is DERIVED
/// from the substrate of any member tile, so it cannot desynchronise from the
/// tiles it describes, and the flat-binary province section keeps its v1 layout
/// (no version bump, so every stream written before this item still loads).
enum class province_kind : uint8_t
{
    land          = 0, ///< Dry ground. The only domain anything can currently stand in.
    coastal_water = 1, ///< The shoreline ring and the lakes. Land's band, hard cap included.
    open_ocean    = 2, ///< Open sea. `k_sea_province_*` band, growth capped at 80 tiles.
};

struct province
{
    /// Stable identity. DERIVED WHILE GENERATION DRAWS THE PARTITION, RECORDED
    /// FOR THE PROVINCE'S LIFE ONCE GENERATION ENDS (Ben, 2026-09-27, NR-952;
    /// PROVINCES.md § Two contracts; BL-1139, centres abandoned in play).
    ///
    /// AT BUILD: THE LOWEST ENTITY ID AMONG `tiles` — derived, never allocated
    /// (Ben, 2026-08-21, revising the allocated-id answer), so an id that is not
    /// handed out cannot be handed out in the wrong order, and it is unique by
    /// construction because every tile belongs to exactly one province. While
    /// generation redraws borders (the Era -1 sim, BL-518) a rebuilt partition
    /// re-derives every id, and that is safe because nothing outside generation
    /// holds one yet.
    ///
    /// IN PLAY: RECORDED, NOT DERIVED. A battle record, a march order,
    /// `world::province_holder`'s positional alignment and a save all hold
    /// this number, and in play a province can change shape — an abandoned
    /// centre's province merges into a neighbour (POPULATION.md § Growth,
    /// decline and razing; `abandon_population_centre`). The merge KEEPS the
    /// survivor's id and removes the absorbed province from the run, so nothing
    /// is renumbered and ascending order survives (a merge only removes). After
    /// a merge the survivor's id is still ONE OF ITS TILES (its own lowest tile
    /// at build, which a merge never removes), but no longer necessarily the
    /// lowest: `tiles.front()` IS NOT THE ID once a merge has happened, and no
    /// reader may treat it as one. `read_province_section` enforces exactly the
    /// recorded contract: ids strictly ascending, each id a member of its own
    /// tiles, tiles strictly ascending, no tile in two provinces.
    ///
    /// IT IS NEVER 0 in a built partition, because `null_entity` is 0 and no
    /// tile carries that id — so `province_of`'s 0-for-absent return is
    /// structurally safe.
    ///
    /// Ascending id order is a stable spatial walk, but it is NOT guaranteed
    /// body-major: that was a property of the old body-rank bit field, and
    /// nothing depends on it (`province::body` names the body explicitly).
    uint32_t id = 0;

    /// The body every tile in this province sits on. A LAND province never
    /// spans bodies, and never spans water. (BL-516 landed the sea provinces
    /// that claim anticipated: it is now NARROWED to land provinces rather than
    /// gone — NR-428 — and the matching claim for a sea province is that it
    /// never spans bodies and never touches land.)
    entity_id body = null_entity;

    /// Member tiles, ASCENDING entity id. Non-empty for every province in a
    /// built partition. At build `tiles.front()` equals `id`; after an in-play
    /// merge it need not (see `id`), so read the id from `id`, never from here.
    std::vector<entity_id> tiles;
};

/// The whole world's partition — every body's provinces in one ascending-id run.
struct province_partition
{
    /// The seed `build_province_partition` was called with. Stored so the
    /// partition can be recomputed and checked against itself (the replay
    /// guard) without the caller having to remember the world descriptor.
    uint32_t seed = 0;

    /// Every province, ASCENDING `province::id`. This is the iteration contract.
    std::vector<province> provinces;

    /// Land tile -> owning province id. Derived from `provinces` (rebuilt on
    /// read, never serialised separately) — every land tile appears exactly once.
    faithful_unordered_map<entity_id, uint32_t> tile_province;

    /// Owning province id for @p tile, or 0 when the tile is off-body or
    /// otherwise unpartitioned. WATER IS NO LONGER ONE OF THOSE CASES (BL-516):
    /// a sea tile has a province like any other, and a caller that wants land
    /// must ask `province_kind_of`, not this function's 0.
    /// Since BL-515 derived ids from the lowest member
    /// tile, 0 is STRUCTURALLY unreachable as a real id (no tile carries
    /// `null_entity`), so this accessor's 0 is an unambiguous "no province".
    uint32_t province_of(entity_id tile) const
    {
        const auto it = tile_province.find(tile);
        return (it != tile_province.end()) ? it->second : 0u;
    }

    /// The province with id @p id, or nullptr. Binary search over the ascending
    /// `provinces` vector.
    const province* find(uint32_t id) const;
};

/// The domain @p pr was drawn over, read off the substrate of its first tile
/// (BL-516). O(1), and exact: a province holds one domain by construction.
///
/// A province with no tiles, or whose first tile is missing from @p w, reads as
/// `land` — the conservative answer, since land is the domain every pre-BL-516
/// caller assumed and the one that gates nothing away.
province_kind province_kind_of(const world& w, const province& pr);

/// The domain of the province with id @p id, or `land` when there is no such
/// province (the same conservative default as above).
province_kind province_kind_of(const world& w, uint32_t id);

/// Build @p w's province partition from its tiles, REPLACING `w.provinces`.
///
/// Pure in everything but its inputs: the result is a function of (@p seed, each
/// body's grid dimensions, its land mask, its tiles' height / river edges, its
/// nation assignment, and its non-anchor population centres) alone — the PRE-ROAD world (BL-623, provinces before roads: road_level is
/// deliberately not an input, so a recompute on a world whose roads have since
/// been stamped reproduces the partition exactly). NO RNG STREAM IS CONSUMED —
/// every draw is a stateless fold from @p seed, the campaign_battle identity
/// idiom, so the partition can never perturb another generation pass's draws no
/// matter where it is called.
///
/// THE SETTLED CELLS SEED THE PARTITION; THEY DO NOT BOUND IT (Ben, 2026-09-27,
/// NR-954 B; BL-1150; docs/generation/PROVINCES.md § The settled cells are a
/// binding input). Colonisation's settled cells are where the centres stand, so
/// they seed the fill through the centre set; but a centre's region grows from
/// settled ground into the never-settled ground of its own nation, so
/// never-settled country joins the province of the centre that reaches it.
/// BL-849's settlement lock — a region held to its seed tile's colonisation
/// verdict the way it is held to its nation — retired; the nation lock is the
/// one lock left, and `w.tile_settled` is not read here.
///
/// The passes (BL-515's settled algorithm, as BL-1133 re-ruled pass 1):
///
///   1. SETTLEMENT GROWTH — A PROVINCE IS ITS CENTRE'S GROUND (Ben,
///      2026-09-26; BL-1133). Every population centre on the body is a seed, in
///      ascending tile id, and all seeds grow SIMULTANEOUSLY as one
///      cost-weighted multi-source fill, so neighbouring centres meet on the
///      terrain between them rather than in the order they were listed. NOTHING
///      STOPS IT but the nation lock: it runs until its nation's land is
///      covered, across the settled line (BL-1150) — no budget, no brake, no 12,
///      no 20. The budget
///      that used to scale with the centre (1 -> 7 tiles .. 5 -> 12) becomes a
///      WEIGHT ON REACH (delegated reading NR-953): a region's path cost is its
///      step costs times 60 / scale, so a metropolis reaches five times as far
///      as a village over the same ground and still draws the larger province.
///      A body with centres is COVERED LAND; its leftovers (below) are only the
///      uncentred islands, each grown whole.
///
///   2. HINTERLAND. Land no centre reached is partitioned under the SAME cost
///      rules. Seeds are chosen from the LEAST-ACCESSIBLE unclaimed tile
///      onward — the tile whose six sides are the most expensive to cross,
///      coast counted as a border at least as strong as a river — each one
///      blocking `k_province_seed_spacing` around itself, and then they ALL
///      grow simultaneously. Choosing the whole seed set before any of it grows
///      is what makes a hinterland a shape the terrain chose; growing them one
///      at a time was measured to produce a spike at exactly the budget and a
///      flood of one-tile slivers wedged between finished regions.
///
///      Land the spaced fill still could not reach — pockets enclosed by
///      regions that hit the ceiling — is seeded in the same fixed order
///      afterwards. That is where a genuinely tiny province comes from, and it
///      is KEPT.
///
///      ON COVERED LAND the spaced pass never runs, and the leftover pass meets
///      only UNCENTRED ISLANDS — a nation's ground that no centre of it can
///      reach under the nation lock — and grows each one unbounded,
///      so it becomes one province, counted (`uncentred_regions`), and the
///      province `ensure_province_anchor_centres` founds its village in.
///
///   3. SINGLETON ABSORPTION (Ben, 2026-08-21, a NARROW retraction of "don't
///      reject tiny provinces", made on seeing the organic borders rendered:
///      "We can add a pass to capture all the 1 tile provinces. I suppose I was
///      wrong when I said 'don't reject'."). A province of EXACTLY ONE tile is
///      absorbed into the neighbour reached by the CHEAPEST edge under the same
///      cost model, so absorption follows the same terrain logic as growth.
///
///      THE SCOPE IS ONE TILE, NOT THE FLOOR. This is not the merge-to-floor
///      pass BL-515 deliberately removed — that pass produced a de-facto clamp
///      and is the thing the organic redesign exists to escape. A two-tile
///      province is still kept; only the hex-with-a-border-round-it is not.
///
///      Ties break on the candidate's province id (its lowest member tile),
///      never on container order. It runs to a FIXPOINT in ascending
///      singleton-tile order, because absorbing one can expose another.
///
///      A size-1 province with NO LAND NEIGHBOUR is a TRUE ISLAND and cannot be
///      absorbed. It is KEPT, and `province_absorption_stats` reports how many
///      remain — nothing reaches across water to place them.
///
///      IT CAN EXCEED THE PREFERRED CEILING, BY RULING. A survivor already
///      holding `k_province_max_tiles` that absorbs a singleton ships at 13.
///      That is reported (`over_ceiling_created`), never silently clamped:
///      clamping would mean choosing a costlier neighbour, which is exactly the
///      "boundaries win" logic the cheapest-edge rule exists to express.
///
///      Ben ruled on this directly (2026-08-21, NR-438): "We prefer up to 12
///      tiles, but up to 20 is permitted in rare cases." So 12 is the PREFERENCE
///      and `k_province_hard_cap_tiles` (20) is the bound — and the cheapest-edge
///      rule survives intact, which is what the ruling was chosen to protect. The
///      counterfactual that was costed at the time (prefer a neighbour WITH ROOM,
///      falling back to a full one) was measured, reported and then DELETED under
///      this ruling: it bought a tighter distribution by deliberately choosing a
///      costlier neighbour, and the ceiling breach was its only justification.
///
///      ON COVERED LAND there is no ceiling to exceed, and the only singleton
///      with a neighbour it may join is a CENTRE hemmed to its own tile by a
///      larger centre's reach; it joins its cheapest neighbour like any other
///      (`covered_centre_singletons_absorbed`), and its province then holds two
///      centres, the larger its anchor. It is the one way covered land ends
///      with fewer provinces than seeded centre tiles.
///
///   4. THE NORMALISING PASS (Ben, 2026-10-18; PROVINCES.md § The normalising
///      pass). SETTLED LAND ONLY — covered land's centre-seeded provinces;
///      never water, an uncentred island or an unsettled body's hinterland,
///      whose band stays 7-12. The band scales with the anchor's scale
///      (`province_norm_floor` / `province_norm_ceiling`). Splits first, in
///      ascending province id: a province over its ceiling is cut into the
///      fewest pieces the greedy search finds that bring each under ITS
///      ceiling — the anchor keeps its piece, each new piece grows from the
///      best ground (`province_anchor_site_score`) in the far half of the
///      piece most over its ceiling, all pieces regrown by the same weighted
///      fill inside the old province — and a cut that would leave any piece
///      under its own floor is not taken (fewer pieces instead; still over is
///      counted INDIVISIBLE). Then merges, to a fixpoint in ascending id: a
///      province under its floor joins the same-nation settled neighbour
///      sharing the most border, ties to the smaller then the lower id,
///      skipping one the merge would push over its ceiling; none is counted
///      (NO TARGET). The pieces' villages are founded AFTER the partition
///      ships, by `ensure_province_anchor_centres`, on the piece's best ground
///      — normally the tile it grew from — and are seed-skipped on a rebuild, so
///      the pass, like the fill, is a pure function of the pre-anchor centre
///      set, the tiles and the seed.
///
/// The 2026-08 "no merge-to-floor repair pass" ruling is superseded on settled
/// land by pass 4 (ruling 4, Ben 2026-10-18). Elsewhere it stands: a
/// hinterland or water province that ran out of land at two or three tiles
/// ships at two or three tiles.
///
/// Columns wrap east-west (the cylinder every other body-grid consumer uses);
/// rows do not.
///
/// DETERMINISM. `world::bodies` and `world::population_centre_tile` are both
/// UNORDERED maps whose iteration order is a container-layout accident. Both
/// walks are sorted explicitly here; the fill's priority queue breaks every tie
/// on (cost, seed tile, tile), a total order over unique keys. No container
/// order reaches any decision.
///
/// @param w     World whose tiles are read and whose `provinces` is replaced.
/// @param seed  Partition seed. Callers derive this from the world seed with
///              their own XOR offset so the stream stays uncorrelated.
/// @param stats Optional: filled with the singleton-absorption tally. Purely an
///              instrument — it does not change what is built, so passing it or
///              not passing it produces byte-identical partitions.
/// @param normalise Run pass 4, the normalising pass (default). False is an
///              INSTRUMENT only — the harness reads the fill's own sizes
///              through it, the "before" of the pass. Generation never passes it.
void build_province_partition(world& w, uint32_t seed, province_absorption_stats* stats = nullptr,
                              bool normalise = true);

/// BL-1601 (NATIONS.md § Off-world bases: "a body with no provinces is partitioned
/// when the first base lands on it, by the same rules the home world's provinces
/// were"). When no province of @p w names @p body, partition that body ALONE by
/// `build_province_partition` — run over a scratch world holding only the body,
/// its tiles and their owners, with the stored partition seed — and splice its
/// provinces into `w.provinces` in ascending id, re-aligning `province_holder`
/// (every existing province keeps its holder; the new ones are held by nobody).
/// No centre is a seed: the body is partitioned as generation partitions a body
/// no centre stands on (its hinterland band), so the result is exactly the one
/// the whole-world call would draw for it. Every other body is untouched.
/// Returns true when it partitioned. A body with provinces, the star, no grid or
/// no tiles: false, nothing written.
bool partition_body_if_unpartitioned(world& w, entity_id body);

/// The cost of stepping between two hex-adjacent LAND tiles, exposed so the
/// harness can measure the cost model rather than re-implement it (a border
/// check that re-derives its own costs proves nothing about the partition).
///
/// Symmetric in @p a and @p b: `edge = edge` however it is read.
///
/// @param w    World the tiles belong to.
/// @param seed The partition seed, for the jitter term.
/// @param a    One tile.
/// @param b    Its hex neighbour.
/// @param side The side index (0-5, odd-r) leading from @p a to @p b.
/// @return     The integer edge cost, always >= 1.
int province_edge_cost(const world& w, uint32_t seed, entity_id a, entity_id b, int side);


// ---------------------------------------------------------------------------
// Province building ceiling (BL-513) — "how much can this land sustain?"
// ---------------------------------------------------------------------------
// TWO LIMITS COEXIST, and they answer different questions. The per-tile stack
// cap (placement_rules::stack_capacity) asks "may this DEPOSIT support another
// site?" and answers from richness. This one asks "how much can this LAND
// sustain?" and answers from Ben's four inputs (2026-08-21):
//
//     area + infrastructure + habitability + population
//
// It is TYPE-AGNOSTIC by ruling — it bounds the TOTAL number of buildings
// standing in the province, and the mix inside it is the player's business:
// "it does not matter if you can build 60 buildings, whether they are 5 of one
// type and 5 of another, or 10 of one type."
//
// THE SHAPE, and where each of the four inputs enters:
//
//   sustain_units(province) = pop_factor * SUM over land tiles of
//                                 habitability_t * (1 + road_level_t / 3)
//
//   ceiling(province)       = max(1, round(k_province_buildings_per_sustain_unit
//                                          * sustain_units))
//
//   * AREA is the number of terms in the sum — a bigger province sustains more
//     simply by being bigger.
//   * HABITABILITY is each tile's weight. Land nobody can live on sustains
//     nothing, which is the honest reading of the input.
//   * INFRASTRUCTURE is the per-tile road multiplier, spanning exactly [1, 2]
//     across the road ladder's OWN defined domain (BL-172: 0 = none .. 3 =
//     Highway). The span is structural, not tuned: an unroaded tile gets its
//     bare habitability, a Highway tile gets twice it.
//   * POPULATION is the province-level multiplier, 1 + SUM(centre scale) / 5,
//     again over the scale's own defined domain (1 = village .. 5 = metropolis,
//     population_centre_component). A province with ONE metropolis sustains
//     twice what the same empty land would; the sum is over every centre in
//     the province and is not capped, so since provinces became a centre's
//     whole ground (BL-1133, BL-1150) a province holding several centres can
//     pass 2 — the domain bounds each centre's scale, not the sum.
//
// Every band above is read off a domain the codebase already defines. That
// leaves exactly ONE free scalar — `k_province_buildings_per_sustain_unit` —
// and it is PINNED BY MEASUREMENT, never picked; see its own comment.
//
// COMPUTED ON DEMAND, NEVER CACHED. Roads are built during play, so this
// ceiling MOVES during play — the first placement bound in the game that is not
// fixed at generation. Whether that is intended is flagged to Ben (NR-406) and
// not yet answered; computing on demand keeps either answer cheap and adds NO
// persistent field, so the flat-binary save/load path is untouched by this item.
// ---------------------------------------------------------------------------

/// Top of the road ladder (BL-172: 1 = Track, 2 = Road, 3 = Highway). Structural:
/// it is the ladder's own maximum, so the infrastructure multiplier below spans
/// exactly [1, 2] over the domain road_level is defined on.
inline constexpr float k_road_ladder_max = 3.0f;

/// Top of the population scale (population_centre_component: 1 = village ..
/// 5 = metropolis). Structural for the same reason as k_road_ladder_max.
inline constexpr float k_population_scale_max = 5.0f;

/// Buildings per sustain unit — the heuristic's ONLY free coefficient.
///
/// PINNED BY MEASUREMENT, 2026-08-21, following BL-463's discipline on the
/// settlement divisor.
///
/// THE ANCHOR. It is set so the new ceiling's WORLD TOTAL matches the capacity
/// the world already grants under the existing pooled per-tile cap. That makes
/// the province ceiling a REDISTRIBUTION of capacity the world already has onto
/// the four sustaining inputs — not a new tighter or looser regime laid over the
/// top. The pooled per-tile cap is the only measured statement of "how much this
/// world already permits" that exists, so it is the only honest anchor available;
/// anything else would be a number chosen for feel.
///
/// THE MEASUREMENT. `province_capacity_probe`, 8 seeds, post-background-firms.
/// SUM(pooled per-tile cap) / SUM(sustain units), per seed:
///
///   seed 0  12.4733     seed 4  12.7495
///   seed 1  11.4694     seed 5  11.5268
///   seed 2  13.4241     seed 6  12.2953
///   seed 3  15.2588     seed 7  13.1463
///
///   aggregate 12.6468, spread 11.4694 .. 15.2588 (28.36% of the mean)
///
/// The value below is that aggregate. THE SPREAD IS WIDE AND IS REPORTED RATHER
/// THAN HIDDEN: seeds differ in how much of their land is habitable and how the
/// composition cap table falls across it, so the ratio genuinely moves by seed.
/// Pinning on the aggregate means a seed at the low end (1, 5) gets a ceiling
/// slightly above the capacity it already has and a seed at the high end (3)
/// slightly below — neither by enough to bind, at 0.65% utilisation.
///
/// Re-pin by running `province_capacity_probe`, which prints the ratio and its
/// spread on every run for exactly this purpose.
///
/// RE-READ 2026-10-02 (BL-1145) — THE ANCHOR HAS MOVED; NOT RE-PINNED, Ben's
/// call. The world total it was pinned to moved with the partition: provinces
/// are now a centre's whole ground (BL-1133, BL-1150), so far fewer of them each
/// carry a larger population factor. `province_capacity_probe 8`, same seeds
/// 0-7, same instrument:
///
///   seed 0  7.7076      seed 4  8.6828
///   seed 1  6.5421      seed 5  7.0146
///   seed 2  9.3589      seed 6  7.4423
///   seed 3 10.5468      seed 7  9.0301
///
///   aggregate 8.0256, spread 6.5421 .. 10.5468 (46.87% of the mean)
///
/// So at 12.6468 the ceilings total 157.58% of the pooled per-tile capacity —
/// no longer a redistribution of it. Still binding on nothing: 5,631 buildings
/// against 1,433,325 ceiling slots (0.393%).
///
/// BL-1710 (Ben, 2026-11-19): the tile caps DOUBLED (`k_tile_capacity_multiplier`)
/// and k was deliberately left where it is, so the pooled per-tile capacity doubled
/// under an unchanged ceiling. `province_capacity_probe 8` (seeds 0-7): aggregate
/// 2.9499 -> 5.9004, so the ceilings went from 428.71% to 214.34% of the pooled
/// per-tile capacity (the 157.58% above predates the partition's later moves).
/// Still binding on nothing: 4,803 buildings against 3,899,146 ceiling slots.
///
/// BL-1733 (Ben, 2026-11-22): CUT BY 30, research and infrastructure raise it. Ben: "29000
/// seems an unreachable ceiling so it's useless." The measured pin above stays the
/// anchor and the cut is his ruling, offered at /100 and /30 and taken at /30.
/// `province_capacity_probe`, seeds 0/28/46/12, at the handoff: land provinces p10 11-13,
/// median 21-25, p90 33-37, max 14,640-39,225, major capitals 1,151-33,498. At /30 the
/// capitals read 38-1,100, and 0-3 occupied provinces per seed stood over the cut
/// (at /100 it was 2-7, up to 58 buildings past it).
inline constexpr float k_province_sustain_pin = 12.6468f;
inline constexpr float k_province_ceiling_cut = 30.0f;
inline constexpr float k_province_buildings_per_sustain_unit = k_province_sustain_pin / k_province_ceiling_cut;

/// BL-1733 (Ben, 2026-11-22: "can be raised by infrastructure buildings too, their effect
/// increased by later techs"): buildings each standing INFRASTRUCTURE building adds to its
/// province's ceiling - a port, a Truck Depot (`inland_logistics_hub`) or a railway station,
/// complete. Scaled by the owner's `province_ceiling_infrastructure` research. In-band
/// calibration (Ben delegated, 2026-11-22): ten, so one depot lets a one-building rural
/// province hold a small field of mines.
inline constexpr int k_province_infrastructure_grant = 10;

/// BL-1871 (Ben, 2026-12-10): buildings of room each POPULATION CENTRE grants its province
/// per point of its scale - a village (scale 1) adds 2, a scale-5 centre 10 - flat, on top
/// of the land room and outside the cut of 30. A razed centre adds nothing.
/// 5 since Ben, 2026-12-22 ("increase the amount gained from settlements"): a village 5, a
/// scale-5 centre 25.
inline constexpr int k_province_centre_grant_per_scale = 5;

/// The least land room a land province has (Ben, 2026-12-22: "increase the building cap to
/// 20"); it was one building. Research, infrastructure and centres add on top.
inline constexpr int k_province_land_room_floor = 20;

/// Whether @p t is an infrastructure building that grants its province ceiling room.
enum class building_type : uint8_t; // components.hpp
bool raises_province_ceiling(building_type t);

/// The heuristic's working, kept whole so the probe can report each term rather
/// than only the answer. A ceiling nobody can decompose is a picked number with
/// extra steps.
struct province_sustain
{
    int   land_tiles          = 0;    ///< AREA — land tiles in the province.
    float habitability_area   = 0.0f; ///< SUM of habitability over those tiles.
    float infrastructure_gain = 0.0f; ///< SUM of habitability * road_level / 3.
    float population_factor   = 1.0f; ///< 1 + SUM(centre scale) / 5.
    float units               = 0.0f; ///< (habitability_area + infrastructure_gain) * population_factor.
    float research_multiplier = 1.0f; ///< BL-1733: the owner's held `province_ceiling` nodes.
    int   infrastructure_buildings = 0; ///< BL-1733: complete ports, depots and stations here.
    int   infrastructure_grant = 0;   ///< BL-1733: the room they add, after research.
    int   centre_scale        = 0;    ///< BL-1871: SUM of scale over the province's unrazed centres.
    int   centre_grant        = 0;    ///< BL-1871: k_province_centre_grant_per_scale * centre_scale.
    int   land_ceiling        = 0;    ///< max(k_province_land_room_floor, round(k * units * research_multiplier)).
    int   ceiling             = 0;    ///< land_ceiling + infrastructure_grant + centre_grant on land; 0 at sea.
};

/// Measure @p pr's sustain terms and ceiling against @p w.
///
/// Deterministic: the tile sum walks `province::tiles`, which is ascending
/// entity id by contract, and the population term is gathered through an ordered
/// index so no unordered_map iteration order can reach the arithmetic.
///
/// BL-516: a province of WATER measures as ALL ZEROES, ceiling included. It does
/// not fall through the one-building floor — nothing stands on water, and the
/// floor is a claim about habitable land that a sea province does not make.
///
/// @param w  Read-only world state (tiles, population centres).
/// @param pr The province to measure.
/// @return   Every term plus the resulting ceiling.
province_sustain measure_province_sustain(const world& w, const province& pr);

/// The total-buildings ceiling for the province with id @p province_id, or -1
/// when there is no such province (id 0, an unpartitioned tile, a world whose
/// partition has not been built). **-1 means UNKNOWN, never "no room"** — the
/// same contract `tile_reach_cost` uses, so a rule is skipped rather than
/// guessed at.
int province_building_ceiling(const world& w, uint32_t province_id);

/// Buildings of EVERY type standing in the province with id @p province_id —
/// the total the ceiling bounds. Type-agnostic by ruling; extraction sites are
/// counted here too, and are bounded independently by their deposit's richness.
int province_buildings_standing(const world& w, uint32_t province_id);

/// BL-1079 (live tick speedups) — a SCOPED memo over the three province-ceiling
/// reads above, for a caller that asks them hundreds to thousands of times while
/// the world holds still: the corp AI's muster-base scan walks every tile of a
/// home nation through `can_place_in_world`, and each tile that reaches the
/// province rule used to rebuild a map over every population centre in the world
/// (`measure_province_sustain`) and walk every building (`..._standing`).
///
/// WHILE ONE IS ALIVE ON THIS THREAD, for the world it was opened on:
///   * the population-by-tile map is built ONCE, on first need;
///   * `province_building_ceiling` answers each province id once;
///   * `province_buildings_standing` counts every province in one building walk;
///   * the TILE OCCUPANCY counts the placement stack ceiling reads
///     (`placement_rules::buildings_on_tile`, `non_extraction_buildings_on_tile`)
///     come from that same kind of one walk, not one walk per question (BL-1205,
///     scorer cost at density: the corp scorer asks them per site per corp).
/// Every answer is the SAME value the unscoped call returns (same arithmetic, same
/// summation order) — the memo moves time, never a result.
///
/// WHY A SCOPE AND NOT A PER-TICK CACHE WITH INVALIDATION. What these read —
/// centre scale and tile (growth, decline, razing, the urban transform, BL-1050's
/// settlement writers), tile habitability and road level (road builds, climate),
/// and the building set (construction, decommission, capture) — is written from a
/// dozen places across the tick, and a cache that misses one writer returns a
/// stale ceiling SILENTLY. A scope has no writers to find: the caller promises the
/// world is not mutated in those fields while it is open, and the memo dies with
/// it. Open one only around a read-only stretch. The main user is each corp's
/// candidate stretch in corp_ai.cpp (BL-1205: extraction build through dispatch
/// candidates, closed before the greedy loop that writes the world; a debug
/// assert checks the building count is unchanged at close); rank_extraction_sites'
/// Well loop opens one too. Their only writes are logistics caches.
///
/// Nests (the inner scope shadows the outer, then restores it). Thread-local, so
/// a UI-thread read never sees a sim-thread scope. Queries against any OTHER
/// world than the one the scope was opened on bypass it.
enum class building_type : uint8_t; // components.hpp
enum class resource_type : uint8_t; // components.hpp

/// BL-1205 (scorer cost at density): the occupancy counts a live
/// `province_ceiling_scope` on @p w holds — the number of buildings of @p type on
/// @p tile (extraction sites per @p target, as `buildings_on_tile` counts them),
/// and the non-extraction buildings on @p tile. -1 when no scope is open on @p w
/// (the caller walks the building set itself). Same counts either way.
int scoped_buildings_on_tile(const world& w, entity_id tile, building_type type,
                             resource_type target);
int scoped_non_extraction_buildings_on_tile(const world& w, entity_id tile);
/// One site per tile (Ben, 2026-10-26): the buildings under construction
/// (`ticks_remaining > 0`) on @p tile, from the same scope walk; -1 when no scope.
int scoped_sites_on_tile(const world& w, entity_id tile);

class province_ceiling_scope
{
public:
    explicit province_ceiling_scope(const world& w);
    ~province_ceiling_scope();
    province_ceiling_scope(const province_ceiling_scope&)            = delete;
    province_ceiling_scope& operator=(const province_ceiling_scope&) = delete;

private:
    void* m_prev; ///< The enclosing scope's state, restored on exit.
    void* m_self; ///< This scope's state (province.cpp owns the type).
};

// ---------------------------------------------------------------------------
// The province holder (BL-569, province holder) — a military fact, not a
// political one
// ---------------------------------------------------------------------------
// `world::province_holder` tracks who currently holds a province ACROSS
// battles, which `battle_dispatch::field_held_by` (erased with the battle it
// concluded) cannot: seeded at generation from the province's ANCHOR centre's
// nation (BL-611, province centre anchor — `tile_to_nation`'s plurality is
// the fallback for ground no centre stands on), moved by a decisive battle's
// `field_held_by` (`run_battles`, battle_system.cpp), left untouched by a
// stalemate. `no_entity` means "no recorded holder" — a sea province, or a
// land province with neither an anchor nor a plurality.
//
// Deliberately NARROW: `tile_to_nation` (the territorial map) does NOT follow
// the holder here — only a ceding peace moves the ground (`cede_provinces`,
// war.hpp; RELATIONS.md § 7). A held
// province is a fact `condition_subject::province_held` (BL-570) reads.
//
// TIES BREAK ON ASCENDING NATION ENTITY ID, the codebase's standing
// convention (province.hpp's own id derivation, the terrain argmax in
// MILITARY.md, etc.) — never on container order.
// ---------------------------------------------------------------------------

/// Seed `w.province_holder` for each land province, called from
/// `build_province_partition`'s CALLER once the partition, every tile's
/// nation assignment, and the anchor centres all exist (after
/// `ensure_province_anchor_centres` — an anchor founded later than this pass
/// would fall to the plurality fallback and desynchronise the two).
///
/// BL-611 (province centre anchor): the holder is the ANCHOR centre's nation
/// — the anchor being the highest summed centre scale standing in the
/// province, ties to the lowest tile id, derived on the spot and never
/// stored. A province with no centre at all (an unsettled body's land) falls
/// back to `tile_to_nation`'s plurality over its tiles. At generation the
/// two agree by construction: the land fill is nation-locked (ruling 5), so
/// every tile of an anchored province shares the anchor's nation —
/// `province_partition_harness` A2 asserts exactly that.
///
/// One entity_id per province, POSITIONALLY ALIGNED with
/// `w.provinces.provinces` (ascending `province::id` order) — NOT indexed by
/// the raw id, which is a derived tile id and not compact. `no_entity` for a
/// non-land province (coastal water, open ocean) and for a land province with
/// neither an anchor nor any `tile_to_nation` entry.
///
/// DETERMINISTIC: `province::tiles` is already ascending entity id (the
/// partition's own contract); the anchor scan and the fallback tally both
/// walk it in that order through ordered `std::map`s, so no unordered
/// container's layout reaches either pick.
///
/// @param w World whose `provinces` partition is already built and whose
///          `tile_to_nation` is already populated; `province_holder` is
///          replaced.
void seed_province_holders(world& w);

/// BL-1708 (PROVINCES.md § A province's name): the name of province @p pid -
/// `world::province_name`'s entry; else (a world saved before v98, or a fixture that
/// never ran `name_provinces`) the name of the lowest-id population centre standing in
/// it, which is what generation would have written; else "Province N". Empty never.
std::string province_display_name(const world& w, std::uint32_t pid);

/// THE PROVINCE ANCHOR, ONE DERIVATION (BL-611; shared since the BL-1146 review,
/// 2026-09-27). A province's anchor is the tile carrying the highest SUMMED
/// centre scale standing in it — the scales of every `population_centres` entry
/// whose `population_centre_tile` is that tile, added — ties to the LOWEST tile
/// id; a province with no centre (no tile with a positive sum) has none. Derived
/// on the spot, never stored.
///
/// THE ONE PLACE IT IS COMPUTED: `seed_province_holders` (the holder is the
/// anchor's nation), the charter budget's per-province firm cap (the cap is 2 x
/// the anchor's scale rung, BL-1146 — `province_centre_rungs`,
/// corporation_generation.hpp) and the instruments that report it read this, so
/// the three cannot drift apart.
///
/// Every province in `w.provinces.provinces`, land or not, walked in its own
/// ascending `province::tiles` order (the partition's contract) with a
/// strictly-greater scan over an ordered per-tile sum, so no unordered
/// container's layout reaches the pick. Keyed by province id.
struct province_anchor
{
    entity_id tile  = null_entity;   ///< the anchor tile
    int       scale = 0;             ///< the summed centre scale standing on it (> 0)
};
std::map<uint32_t, province_anchor> province_anchors(const world& w);

/// THE TILE THAT STANDS FOR A PROVINCE (BL-1145, a province's readers take its
/// anchor). Where a reader needs ONE tile for a whole province — a marker on the
/// map, a garrison's post, a card's frame — it takes the province's ANCHOR
/// (`province_anchors`' pick, the same derivation), never `tiles.front()`: the
/// lowest-id tile is the province's id, not its place, and in a province of a
/// thousand tiles it can sit at the far edge in never-settled country.
///
/// A province can outlive its centre in play (PROVINCES.md ruling 3, NR-952), and
/// a water province never holds one, so the fallback is stated rather than
/// hidden: with no centre standing in it, the LOWEST-ID member tile
/// (`tiles.front()` — the id at build, though not necessarily after an in-play
/// merge, `province::id`) — deterministic, and a tile every province carries. Returns `null_entity` only for an empty
/// province (never built by the partition).
///
/// The single-province form scans every centre once (O(centres)), cheap enough
/// for a card drawn every frame; the map form reads a `province_anchors` result a
/// caller already holds, for a pass over many provinces. The two agree by
/// construction: same sum per tile, same strictly-greater scan in ascending tile
/// order.
entity_id province_anchor_tile(const world& w, const province& pr);
entity_id province_anchor_tile(const std::map<uint32_t, province_anchor>& anchors,
                               const province& pr);

/// The current holder of the province with id @p province_id, or `null_entity`
/// if there is no such province or no holder is recorded. O(log n): binary
/// search for the province (mirroring `province_partition::find`), then a
/// positional lookup into `w.province_holder`.
entity_id province_holder_for(const world& w, uint32_t province_id);

// ---------------------------------------------------------------------------
// Serialisation — the trailing section of the world's flat-binary stream
// ---------------------------------------------------------------------------
// The history log (history_log.{hpp,cpp}) is the project's flat-binary seam.
// The province section is APPENDED AFTER its last record and nowhere else:
// no existing record moves, so a stream written before BL-466 is a byte-exact
// PREFIX of one written after it, and reads back cleanly (the reader treats a
// clean end-of-stream as "no province section" rather than as corruption).
// tools/verify/province_partition_harness.cpp asserts all three properties.
// ---------------------------------------------------------------------------

/// Leading magic identifying a province section: the bytes 'I','O','P','V'.
inline constexpr uint32_t province_section_magic =
    (uint32_t('I')) | (uint32_t('O') << 8) | (uint32_t('P') << 16) | (uint32_t('V') << 24);

/// Format version. Bump on any layout change to the section; the reader rejects
/// a mismatch rather than reinterpreting differently-shaped records.
inline constexpr uint32_t province_section_version = 1;

/// Sanity ceiling on the declared province count — guards an eager reserve
/// against a corrupt or malicious length prefix.
inline constexpr uint32_t province_section_max_provinces = 1u << 24;

/// Sanity ceiling on one province's declared tile count. RE-READ 2026-10-02
/// (BL-1145): `k_province_max_tiles` (12) and `k_province_hard_cap_tiles` (20)
/// bound only the water domains and an unsettled body's hinterland now; on
/// settled land the fill is unclamped (PROVINCES.md ruling 4) and a centre's
/// province reaches 2,541 tiles on the shipped worlds (centre_census C7, the 16
/// curated seeds: seed 28; every other seed's largest is under 1,000). 65,536 is
/// still ~25x clear of that.
/// It stays generous rather than tight so a future algorithm change is a
/// format-compatible one.
inline constexpr uint32_t province_section_max_tiles = 1u << 16;

/// Append @p p to @p out as: magic, version, seed, province count, then per
/// province (id, body, tile count, tiles). Binary, native byte order — the
/// project's settled flat-binary convention. `tile_province` is NOT written;
/// it is derived, and the reader rebuilds it.
///
/// @param p   Partition to write.
/// @param out Binary output stream, positioned at the append point.
void write_province_section(const province_partition& p, std::ostream& out);

/// Read a section written by write_province_section into @p out.
///
/// A CLEAN END OF STREAM IS SUCCESS: a stream written before this item simply
/// ends after its last history record, and must still load. In that case @p out
/// is left empty and the function returns true. Anything else that is not a
/// well-formed section — a wrong magic, a mismatched version, a truncated
/// record, a count past the ceilings above, ids out of ascending order — is a
/// rejection (returns false), leaving @p out unspecified for the caller to
/// discard.
///
/// @param out Partition filled on success (`tile_province` rebuilt from the
///            written provinces).
/// @param in  Binary input stream, positioned at the section start.
/// @return    True on a well-formed section OR a clean absent one; false on a
///            malformed section.
bool read_province_section(province_partition& out, std::istream& in);
