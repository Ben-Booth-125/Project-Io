#pragma once

#include "world/components.hpp"
#include "world/entity.hpp"

#include <vector>

struct world; // forward declaration for can_place_in_world / is_coastal

/// Reusable, screen-independent building-placement validity rules.
///
/// The terrain/deposit checks that decide whether a building may sit on a tile
/// were originally inlined in `corporation_generation.cpp` Pass 3. Layer 4 player
/// construction needs the *exact same* check, so the logic lives here as a single
/// source of truth shared by generation (authored starting assets) and the future
/// player-construction flow. See docs/economy/PRODUCTION.md § Extraction
/// (placement rules).
namespace placement_rules {

/// Why a placement is (in)valid. `ok` is the sole success value; every other
/// value names a *specific* reason the tile was rejected, so the UI can teach the
/// player *why* rather than greying the tile silently (BL-071). This is the single
/// shared placement vocabulary — `construction_result` (construction.hpp) covers the
/// player-flow reasons placement never sees (funds, materials, missing entities) and
/// maps its `invalid_tile` onto these codes.
///
/// Not every value is emitted by `can_place` / `can_place_in_world` today: the
/// terrain seam produces `ocean`, `no_deposit`, `not_coastal`, `launchpad_exists`.
/// The remaining codes (`occupied`, `outside_territory`, `unsurveyed`, `slot_full`)
/// are part of the vocabulary for callers that check those gates and for future
/// placement rules; they are defined here so there is one enum, not two.
enum class placement_reason : uint8_t
{
    ok = 0,            ///< Placement is valid.
    ocean,             ///< Tile is water — no building sits on water.
    no_deposit,        ///< Extraction site with no extractable deposit of the target.
    not_coastal,       ///< Port (or a coastal-only extraction target) must sit next to open water.
    launchpad_exists,  ///< The builder's nation already has a launchpad on this body (one per nation per body).
    occupied,          ///< Tile already carries a building (reserved vocabulary).
    outside_territory, ///< Tile is outside the player's territory (reserved).
    unsurveyed,        ///< Body not yet surveyed (reserved).
    slot_full,         ///< A per-type build cap is reached (reserved, generic).
    no_tile,           ///< Tile entity does not exist (defensive; mirrors construction_result::no_tile).
    already_road,      ///< Road placement onto a tile that already carries a road (BL-147).
    deposit_present,   ///< Hydroponics Bay (BL-166): tile already carries the terrain deposit a Farm would use.
    out_of_logistics_range, ///< BL-323 S2: too far from any city / port / logistics hub to be supplied.
    tech_locked,       ///< BL-344: the corporation has not earned the tech that unlocks this type.
    province_full,     ///< BL-513: the province is at the total-buildings ceiling its land sustains.
    needs_centre,      ///< BL-615: this building must stand ON a population-centre tile.
    centre_too_small,  ///< BL-615: the hosting centre is below the building's required stratum.
    far_from_centre,   ///< BL-615: no population centre within the building's proximity radius.
    not_fresh_water,   ///< BL-1198: a Well (water, no deposit) must stand on a river or beside a lake.
    needs_road,        ///< BL-1347: no building stands on a tile no road reaches (PRODUCTION.md § A building needs a road).
    no_road_to_extend, ///< BL-1348: a road is laid FROM a road -- the named tile carries none.
    foreign_ground,    ///< BL-1357: a road may cross a border and no further -- the named tile is another nation's.
    not_own_ground,    ///< BL-1399: a nation builds only on its own ground -- the tile is another nation's, or no nation's.
    site_under_construction, ///< One site per tile (Ben, 2026-10-26): a building is already under construction here.
    centre_at_top,     ///< BL-1776: the tile's centre is a megacity - no tier above it.
    centre_short_of_heads, ///< BL-1776: the tile's centre has not reached the next tier's headcount.
    province_centre_short, ///< BL-1776: no centre here, and the province's centre has no heads to spare for a village.
    promotion_under_way, ///< BL-1776: this tile's promotion is already building or queued.
    centre_tier_held,  ///< BL-1776 (a ledger row): the settlement has reached this tier already.
    centre_tier_ahead, ///< BL-1776 (a ledger row): a rung ahead of the next - one tier at a time.
};

/// Human-readable one-line explanation for a placement reason, for surfacing on
/// the hover card and the Selection panel's build front door.
const char* placement_reason_text(placement_reason r);

/// CENTRE PROMOTION (Ben, 2026-11-25; POPULATION.md § Promotion is a build). The tier
/// a Centre Works on @p tile would raise its centre TO: 1 founds a village (no centre
/// stands here), 2..5 promotes the centre one rung. 0 where nothing can be raised: the
/// tile's centre is a megacity, or razed (a ruin re-settles of its own accord). Pure.
int promotion_tier_at(const world& w, entity_id tile);

/// The heads a centre needs to promote to @p tier (2..5): the tier's own rung,
/// `k_population_for_scale[tier - 1]`, in thousands. For tier 1, the heads the
/// province's centre must hold to seed a village: its own rung plus the village's.
int promotion_threshold(const world& w, entity_id tile, int tier);

/// The heads a province centre of scale @p seed_scale must hold to seed a village:
/// its own rung plus a village's (promotion_threshold's tier 1).
int village_seed_threshold(int seed_scale);

/// The centre standing on @p tile that is not razed (the lowest id where two share
/// it), or null_entity.
entity_id live_centre_on_tile(const world& w, entity_id tile);

/// The centre a village founded on @p tile would draw its heads from: the anchor
/// centre of the tile's province (`province_anchors`' pick), or null_entity.
entity_id province_seed_centre(const world& w, entity_id tile);

/// The outcome of a placement check: a reason code plus its human string. Converts
/// implicitly to `bool` (true iff `ok`) so every existing `if (can_place(...))` /
/// `!can_place(...)` / `bool x = can_place(...)` call site compiles unchanged; the
/// reason is read only where the UI wants to explain a rejection.
struct placement_result
{
    placement_reason reason = placement_reason::ok;

    constexpr placement_result() = default;
    constexpr placement_result(placement_reason r) : reason(r) {}

    /// True iff the placement is valid. Non-explicit by design (BL-071): the whole
    /// point is that the bool call sites are untouched by the refactor.
    constexpr operator bool() const { return reason == placement_reason::ok; }
    constexpr bool ok() const { return reason == placement_reason::ok; }

    /// The human string for this result's reason.
    const char* message() const { return placement_reason_text(reason); }
};

/// The raw resources the Layer 3 extraction buildings can actually target
/// (Mine → iron ore, Oil Platform → petroleum, Ice Extractor → water,
/// Farm → agricultural produce). An extraction site is only productive on a tile
/// carrying one of these. See docs/economy/PRODUCTION.md § Layer 3 prototype scope.
///
/// BL-323 S1 (2026-08-08): widened from the original four to every resource
/// tile_generation.cpp already deposits but no target reached — the Mine's full
/// mineral spread (coal, silica, copper ore, rare earth ore), the Quarry/Lumber
/// Camp ambient goods (stone, sand, clay, timber), and the Era 1 off-world pair
/// (Ice Extractor's water is already covered; Surface Extractor's iron-nickel
/// ore, platinum group metals, regolith). No placement_rules.cpp change needed —
/// `can_place`, the build-mode target picker, and the resource presentation
/// table are all already generic over this list.
inline constexpr resource_type k_extractable[] = {
    resource_type::iron_ore,
    resource_type::petroleum,
    resource_type::water,
    resource_type::agricultural_produce,
    resource_type::coal,
    resource_type::silica,
    resource_type::copper_ore,
    resource_type::rare_earth_ore,
    resource_type::stone,
    resource_type::sand,
    resource_type::clay,
    resource_type::timber,
    resource_type::iron_nickel_ore,
    resource_type::platinum_group_metals,
    resource_type::regolith,
    // BL-429 slice 2: peat's deposits were authored in tile_generation.cpp
    // (wetland tiles) but never added here, so no extraction_site could ever
    // target it — a real, pre-existing gap, not new scope. Peat Cutting is now
    // placeable, and the Peat Kiln recipe (recipes.lua) gives it a consumer.
    resource_type::peat,
    // BL-586 slice 2 (2026-08-24): `hides` (endemic, tile_generation.cpp's
    // C -> D pass off planetology::endemics) and `fibre` (ambient, the same
    // cover-based mechanic as agricultural_produce) both get real recipe
    // consumers this change (Tannery, Weaver) — registered here so an
    // extraction_site can actually target them, following BL-429 slice 2's
    // own peat precedent rather than repeating its gap.
    resource_type::hides,
    resource_type::fibre,
    // BL-647 (endemic luxury demand): the four PRE-EXISTING endemic goods,
    // deposited by the same C -> D pass since BL-191 but never added here —
    // the gap BL-586 slice 2 recorded and left. They join in the same change
    // that gives them a buyer (inject_endemic_demand, market_clearing.cpp):
    // a luxury basket naming four goods nothing can mine is a channel that
    // cannot clear. No placement_rules.cpp change needed — can_place, the
    // build-mode target picker and the presentation table are generic over
    // this list (BL-323 S1's own observation).
    resource_type::tobacco,
    resource_type::spices,
    resource_type::coffee,
    resource_type::furs,
};

/// True if the given substrate is WATER OF ANY KIND — ocean, coast or lake.
/// Buildings are never placed on water, whichever kind it is.
///
/// A one-line SUBSTRATE test since BL-519: water is a property of the ground.
/// BL-516 split it into the three kinds on that same axis, and renamed this
/// from `is_ocean_tile` in the same change — the question every caller was
/// asking is "is this water", and the old name stopped being true of the
/// answer. It delegates to `is_water` (components.hpp), the single definition;
/// this spelling exists because most callers are already in placement.
bool is_water_tile(terrain_substrate sub);

/// True if `r` is one of the prototype-extractable resources.
bool is_extractable(resource_type r);

/// Summed deposit of the prototype-extractable resources on a tile.
float extractable_deposit(const tile_component& tc);

/// The richest prototype-extractable resource on a tile. `any` is set false when
/// the tile carries none (callers fall back to a default target).
resource_type richest_extractable(const tile_component& tc, bool& any);

/// May the player place a road across hex side @p side of @p tile (BL-147, BL-1340)? A
/// road is an EDGE between two tiles (LOGISTICS.md § 4), not a building and not a tile
/// property: valid only where both ends are non-ocean land, the side HAS a neighbour, and
/// @p tier strictly upgrades that crossing.
///
/// @param w     World (read-only) — the neighbour across @p side.
/// @param tile  One end of the crossing.
/// @param side  Hex side 0-5 (0=E, 1=NE, 2=NW, 3=W, 4=SW, 5=SE). Every side may carry a
///              road (Ben, 2026-12-10, BL-1862); a crossing with WATER AT BOTH ENDS is refused — a crossing the player lays must touch
///              land at one end (Ben, 2026-10-17; LOGISTICS.md § 4). Generation is not
///              gated by this: `lay_road_edge` stays permissive and its routes already
///              refuse open sea, so the two differ only in mid-strait.
/// @param tier  The road tier to place (BL-172): 1=Track, 2=Road, 3=Highway. Upgrade-in-place —
///              valid only if strictly higher than the tier the crossing already holds.
/// @param actor The CORPORATION laying it, or `null_entity` where no actor is named (a
///              generation stamp, a bare affordance). Only BL-1357's half reads it: the
///              nation that holds @p tile is compared with the actor's home nation.
/// @return    `ok`, or `ocean` (no neighbour that way, a side no walk can cross, or water
///            at BOTH ends) / `already_road` (already at or above @p tier) /
///            `no_road_to_extend` (BL-1348: @p tile carries no crossing to build from) /
///            `foreign_ground` (BL-1357: @p tile is another nation's, so the road that
///            landed there goes no further).
///
/// A ROAD IS LAID FROM A ROAD (Ben, 2026-10-16; LOGISTICS.md § 4). @p tile must already
/// carry a roaded edge: a road cannot be dropped in open country, and a frontier is
/// reached one crossing at a time. Generation's own rule (every centre's tile gets a
/// Track) is what makes this bootstrappable, so no world begins with nowhere to build
/// from.
///
/// A ROAD MAY ALWAYS CROSS A NATIONAL BORDER, AND NEVER GO FURTHER (Ben, 2026-10-16;
/// LOGISTICS.md § 4). The crossing INTO a neighbour's tile is always permitted -- it is
/// what stops a foreign-held market centre being unconnectable -- but that foreign tile is
/// not then a tile the actor may build FROM, so the road stops where it lands. A
/// connection, never a corridor.
placement_result can_place_road(const world& w, entity_id tile, int side, std::uint8_t tier = 1,
                                entity_id actor = null_entity);

/// The WEAK form, for a surface that has a tile but no direction yet — the affordance
/// behind `k_road_side_auto`. UPGRADE BEFORE EXTEND: `no_road_to_extend` when the tile
/// carries no crossing at all (BL-1348: a road is laid FROM a road, so there is nothing
/// here to build out of); `ok` when some crossable side carries a LOWER tier; `already_road` when
/// every crossing it has already stands at or above @p tier. It cannot see neighbours, so
/// it is an affordance only — `can_place_road(w, tile, side, tier)` is the real gate and
/// `place_road` runs it on the side `auto_road_side` resolves.
placement_result can_place_road(const tile_component& tc, std::uint8_t tier = 1);

/// The side `place_road` lays when the caller named none (`k_road_side_auto`, BL-1340).
/// UPGRADE BEFORE EXTEND: the crossing the tile already has that @p tier would raise (the
/// highest such, ties to the lower side index), else — only if the tile carries none at
/// all — the cheapest crossable neighbour by `tile_traversal_cost`, ties to the lower
/// side index. -1 where no side qualifies, which includes a tile whose every crossing
/// already stands at or above @p tier. It runs `can_place_road` on every candidate, so it
/// never offers a side no cost walk can cross, nor a water-to-water crossing (Ben,
/// 2026-10-17). Deterministic and world-order independent.
int auto_road_side(const world& w, entity_id tile, std::uint8_t tier,
                   entity_id actor = null_entity);

/// Returns true if a population centre may be placed on this tile.
///
/// A population centre requires a non-ocean, non-deep-ocean land tile with
/// positive habitability. Ocean tiles (substrate == ocean) and tiles whose
/// habitability is zero (harsh, uninhabitable terrain) are rejected.
///
/// @param tc  The candidate tile.
/// @return    True if a population centre may be placed here.
bool can_place_population_centre(const tile_component& tc);

/// The load-bearing validity check: may a building of `type` targeting
/// `target` be placed on tile `tc`?
///
/// - Never on water (any building type), an Oil Platform included. BL-1522's rig is
///   admitted ONLY by `can_place_site` (the build door's tile check, through
///   `can_place_in_world` and `construct_building`): generation's placers ask this
///   bare check, and generation never places a building on water.
/// - extraction_site: only on a non-zero deposit of `target`, and `target` must
///   be a prototype-extractable resource. **Exception (Fishing Wharf, BL-168):**
///   an `agricultural_produce` target with no deposit still passes this tile-only
///   check — its coastal requirement needs world access, so it is enforced by
///   `can_place_in_world` instead of rejected here. **Exception (Well, BL-1198):**
///   a `water` target with no deposit passes for the same reason; its
///   fresh-water gate (`is_fresh_water_adjacent`) is enforced by `can_place_in_world`.
/// - processing_facility targeting `agricultural_produce` (Hydroponics Bay,
///   BL-166): only where the terrestrial Farm deposit was NOT seeded
///   (`resource_deposit[agricultural_produce] == 0`) — the mirror image of the
///   extraction deposit check. Every other processing target/recipe is
///   unaffected (any non-ocean land tile).
/// - port / inland_logistics_hub / none: any non-ocean land tile (`target` ignored).
///
/// @param tc      The candidate tile.
/// @param type    The building to place.
/// @param target  The extraction target resource (ignored for most non-extraction types).
/// @return        A placement_result: `ok`, `ocean`, `no_deposit`, or `deposit_present`.
///                Converts to bool (true iff ok) for the existing boolean call sites.
placement_result can_place(const tile_component& tc, building_type type, resource_type target);

/// The BUILD DOOR's tile check (BL-1522): `can_place`, save that an Oil Platform on
/// SHELF sea (`is_offshore_rig`) is valid where the shelf tile carries petroleum
/// (`no_deposit` otherwise). Asked by `can_place_in_world` and `construct_building`
/// only - never by a generation placer, which keeps the bare check's "nothing on water".
placement_result can_place_site(const tile_component& tc, building_type type, resource_type target);

/// True if the tile at `tile_id` is coastal — has at least one SEA neighbour in
/// the hex grid. Used to enforce Port placement rules (BL-043).
///
/// BL-516 NARROWED this from "any water neighbour" to "any sea neighbour"
/// (`coast` or `ocean`, never `lake`). A port, a Fishing Wharf and a
/// coastal-only extraction target all mean the sea; before water had kinds the
/// code could not tell a lakeshore from a shoreline and counted both. This is
/// the only water test in the file whose ANSWER changes.
///
/// @param w       The world (reads tile components).
/// @param tile_id The tile to test.
/// @return        True if any of the 6 hex neighbours is sea (coast or ocean).
bool is_coastal(const world& w, entity_id tile_id);

/// BL-1198 (water where people live, NR-971): true if the tile at `tile_id` is
/// LAND that fresh water touches — a river runs along one of its six sides
/// (`tile_component::river_edges`, written by generate_rivers) or at least one
/// hex neighbour is a lake (`is_lake`, never the sea). The Well's placement
/// gate, the fresh-water mirror of `is_coastal`. A water tile is never
/// fresh-water adjacent (nothing is built on water).
bool is_fresh_water_adjacent(const world& w, entity_id tile_id);

/// BL-1198: is an extraction site targeting `target` on `tile_id` a **Well** —
/// a `water` site on a tile with no water deposit, standing on fresh water?
/// The deposit-agnostic route to water (PRODUCTION.md § Extraction buildings).
/// A Well's rate scalar is `k_well_rate_scalar` in place of the deposit's
/// richness, and it draws no finite reserve (the river keeps running). Derived
/// from tile state alone, so no persistent field carries it.
bool is_well_site(const world& w, entity_id tile_id, resource_type target);

/// BL-1198: the Well's richness->rate scalar — that of a TYPICAL deposit (1.0
/// is what `richness_rate_scalar` hands the median deposit, the BL-436
/// calibration's promise). A river or lake is neither rich nor poor ground.
inline constexpr float k_well_rate_scalar = 1.0f;

/// BL-1199 (fishing wharf yields): is an extraction site targeting `target` on
/// `tile_id` a **Fishing Wharf** — an `agricultural_produce` site on a LAND tile
/// with no produce deposit, standing on the coast (`is_coastal`)? Water ground is
/// never a Wharf site (BL-1218). The same predicate
/// `can_place_in_world` gates the Wharf by, so whatever it lets stand, yields. A
/// tile carrying ANY produce deposit is a Farm — even once that reserve is
/// spent (`resource_deposit` is never drawn; `resource_remaining` is) — the
/// Well/Ice Extractor rule. Derived from tile state alone: no persistent field.
bool is_wharf_site(const world& w, entity_id tile_id, resource_type target);

/// BL-1199: the Wharf's richness->rate scalar. The Well's 1.0 and for the
/// Well's reason: the sea is neither rich nor poor ground, so it fishes at the
/// rate `richness_rate_scalar` hands a TYPICAL (median) deposit — the BL-436
/// calibration's promise. A separate constant so the two can part later.
inline constexpr float k_wharf_rate_scalar = 1.0f;

/// BL-1199: a deposit-agnostic extraction site — a Well or a Fishing Wharf. It
/// draws no finite reserve (no taper, never exhausts), yields its target as every
/// site does, and runs at `depositless_rate_scalar` in
/// place of the deposit's richness. Every yield reader (run_extraction, the
/// workforce solver, building_profit, input_reach, the AI scorer) asks THIS, so
/// the one formula cannot drift between them.
bool is_depositless_site(const world& w, entity_id tile_id, resource_type target);

/// BL-1199: the richness->rate scalar for a deposit-agnostic site of `target`:
/// `k_wharf_rate_scalar` for produce, `k_well_rate_scalar` otherwise (water).
/// Only meaningful where `is_depositless_site` holds.
inline constexpr float depositless_rate_scalar(resource_type target)
{
    return target == resource_type::agricultural_produce ? k_wharf_rate_scalar
                                                         : k_well_rate_scalar;
}

/// BL-1522 (offshore drilling; TILES.md § Water kinds, PRODUCTION.md § Extraction
/// buildings, Ben 2026-11-10): an **Oil Platform on shelf sea** — an extraction site
/// targeting petroleum on a `coast` substrate tile (the shoreline ring of the sea,
/// `is_coastal_water`). The ONE building that stands on water; open ocean and lakes
/// take nothing. Pure in its arguments; no persistent field carries it.
constexpr bool is_offshore_rig(terrain_substrate sub, building_type type, resource_type target)
{
    return type == building_type::extraction_site && target == resource_type::petroleum
        && is_coastal_water(sub);
}

/// The research mechanic that permits a rig (DG-PR-EX-A, Offshore Drilling):
/// `nation_mechanic(w, nation, k_offshore_mechanic)`.
inline constexpr const char* k_offshore_mechanic = "offshore_drilling";

/// Full placement check including world-level constraints (BL-043):
///  1. Tile-level can_place (ocean / deposit / terrain).
///  1b. Offshore rig (BL-1522): the builder's nation must hold Offshore Drilling
///     (`tech_locked`); the road, reach-field and province-ceiling rules are land's
///     and are not asked of it - its supply is its port (logistic_points.hpp,
///     `rig_supply_port_tile`), and its bound is its deposit's stack.
///  2. Port: tile must be coastal (is_coastal).
///  3. Fishing Wharf (BL-168): an extraction_site targeting agricultural_produce
///     with no deposit on the tile must also be coastal (is_coastal).
///  3b. Well (BL-1198): an extraction_site targeting water with no deposit on
///     the tile must be fresh-water adjacent (is_fresh_water_adjacent).
///  4. Launchpad: at most 1 per body; returns false when one already exists.
///
/// Use this at player construction time; generation uses can_place directly
/// (world state is incomplete during generation passes).
///
/// @param w       The world (reads tiles, buildings for count checks).
/// @param tile_id The candidate tile entity.
/// @param type    Building type to place.
/// @param target  Extraction target (ignored for non-extraction types).
/// @return        A placement_result: `ok`, the tile-level reason from can_place, or
///                `not_coastal` / `launchpad_exists`. Converts to bool for existing
///                boolean call sites.
/// @param max_reach  BL-323 S2 logistics-reach budget, in the same weighted units
///                   `logistics.hpp`'s cost function uses. **Negative disables the
///                   rule** — the default, so every pre-existing call site keeps its
///                   old meaning and only callers that opt in enforce reach. Requires
///                   `body_reach_field()` to have been built for the tile's body; when
///                   it has not, the rule is skipped rather than guessed at (see
///                   `tile_reach_cost`'s -1 contract).
/// @param corp       BL-344 tech gate: the corporation asking. `null_entity`
///                   (the default) disables the check, so every pre-existing
///                   call site keeps its old meaning — a check that only
///                   describes a TILE has no corp to ask about, while a check
///                   that gates an ACTION does. When set, a type gated behind an
///                   unearned tech is refused with `tech_locked`.
/// @param gate       BL-615 stratum placement gate (POPULATION.md § Strata gate
///                   buildings) for the SPECIFIC named building being placed —
///                   resolve it with `recipe_registry::placement_gate_for`. The
///                   default gates nothing, so every pre-existing call site
///                   keeps its old meaning; only callers with registry access
///                   (construct_building, the authoritative seam) enforce it.
///                   Refusals: `needs_centre` (no population centre on the
///                   tile), `centre_too_small` (a centre, but below
///                   `min_centre_scale`), `far_from_centre` (no centre within
///                   `centre_proximity_radius` grid steps on this body).
/// @param queueing   THE BUILD QUEUE (Ben, 2026-11-25; PRODUCTION.md § The build
///                   queue): asks whether the building may be QUEUED here rather than
///                   placed now. The one-site rule is passed (the order waits for the
///                   site), and the tile's stack and the province's ceiling count every
///                   order already queued, so "up to the tile's room" holds the orders
///                   too. False (the default) is the placement check unchanged.
/// @param trading_in   Ben, 2026-12-17 (PRODUCTION.md § Upgrades are buildings): the build
///                   replaces a building on this tile, so it needs no room of its own.
/// @param assume_road  BL-1837 (rival roads to unroaded deposits): asks the check AS IF
///                   the tile carried a road - the needs_road rule is passed and every
///                   other rule asked as usual - so a caller weighing whether ONE road
///                   crossing into the tile would open it can tell "only the road is
///                   missing" from every other refusal. False (the default) is the
///                   placement check unchanged.
placement_result can_place_in_world(const world& w, entity_id tile_id,
                                    building_type type, resource_type target,
                                    float max_reach = -1.0f,
                                    entity_id corp = null_entity,
                                    placement_gate gate = {},
                                    bool queueing = false,
                                    bool assume_road = false,
                                    bool trading_in = false);

// ---------------------------------------------------------------------------
// Building stacks (Ben's 2026-07-22 call: "buildings can be stacked, so you can
// build up to a max defined by resource richness"; rule settled 2026-07-26, BL-193)
// ---------------------------------------------------------------------------
// A tile is not a single build slot. Several extraction sites may work the same
// deposit, up to a ceiling the deposit itself sets — a rich seam supports a
// bigger operation than a thin one.
//
// One rule governs the stack's output, and depletion is the whole brake
// (docs/economy/PRODUCTION.md § Building stacks):
//
//   * **Every site yields in full.** The k-th site of a stack yields exactly what
//     it would alone, so a stack of k makes k x a lone site. The per-site decay
//     curve (0.8^(k-1)) is RETIRED (Ben, 2026-10-26: "There's already depletion").
//   * **Depletion is honest and shared.** Every site draws REAL reserve for what
//     it extracts, so a k-site stack drains the deposit k times as fast, and the
//     whole stack tapers and exhausts together (the stack pre-pass in
//     economy_system.cpp § run_extraction).
//
// So stacking buys throughput now at the cost of the tile's life; spreading buys
// life at the cost of transport and land. There are no clamps under this.

/// Deposit richness that buys one additional extraction site. Deposits generate in
/// the 0-250 band (tile_generation.cpp § generate_deposits), so this puts a thin
/// seam at 1 site and the richest tiles at 5 - before `k_tile_capacity_multiplier`
/// doubles both (2 and 10).
///
/// SETTLED (BL-193, 2026-07-26). Kept at 50 deliberately: with shared depletion
/// carrying the economics, the ceiling is a **legibility** bound — how many
/// markers a tile can host and a player can reason about — not the balance lever.
inline constexpr float k_richness_per_site = 50.0f;

/// EVERY TILE HOLDS TWICE THE BUILDINGS (Ben, 2026-11-19, BL-1710 tile capacity doubled:
/// "We should raise the tile capacity for buildings to 2x"). One multiplier over BOTH tile
/// caps - the extraction stack (`k_richness_per_site`) and the non-extraction cap
/// (`non_extraction_stack_cap`) - so the two keep their ratio and the ruling lives in one
/// place. Generation obeys it like play (PRODUCTION.md § Building stacks, "no exemptions").
/// The province ceiling's `k` did NOT move with it (Ben, same day): the land, not the tile,
/// is now the tighter regime in aggregate (PRODUCTION.md § The province building ceiling).
inline constexpr int k_tile_capacity_multiplier = 2;

/// Output multiplier for the @p rank-th site of a stack. RETIRED to the identity
/// (Ben, 2026-10-26: "There's already depletion"): every site yields in full, so
/// a stack of k makes k x a lone site, and only the shared depletion taper brakes
/// it. Kept as a seam so every reader keeps one named place a stack's per-site
/// share is read from; it returns 1 for every rank.
///
/// @param rank 1-based position in the tile's stack (ignored).
/// @return     1.0f.
float stack_output_scalar(int rank);

/// Sites of @p type (and @p target, for extraction) that @p tc can carry at once.
///
/// Extraction scales with the target resource's deposit richness — one site per
/// `k_richness_per_site` of deposit, at least one wherever a deposit exists at
/// all. Every other building type is bounded by `non_extraction_stack_cap` — the
/// question BL-193 deferred, answered by BL-366.
///
/// @param tc     The candidate tile.
/// @param type   Building type.
/// @param target Extraction target (ignored for non-extraction types).
/// @return       Maximum simultaneous buildings of that kind on the tile (>= 1).
int stack_capacity(const tile_component& tc, building_type type, resource_type target);

/// BL-366: ceiling on **total** non-extraction buildings (processors, ports, hubs,
/// admin, amenity, military base, research institute — combined, not per type) a
/// tile of the given starting substrate and cover can carry before it transforms to
/// `urban`. Extraction stacking is a separate, richness-bound axis untouched by
/// this cap. `urban` itself returns a high ceiling, soft-bounded in practice by
/// workforce contention rather than this number; `ocean` returns 0 (no buildings
/// there at all — `can_place` already refuses it).
///
/// SPLIT BY MEANING (BL-519): the substrate sets the base — how much weight the
/// ground itself will take — and the cover modifies it, because a forest is
/// harder to build on than the rock beneath it and a paved tile is easier than
/// either. The pre-split per-composition numbers are reproduced exactly; see the
/// calibration table in the .cpp.
///
/// EVERY WATER KIND returns 0 (BL-516) — no buildings there at all, and
/// `can_place` already refuses them.
///
/// @param sub     The tile's terrain_substrate.
/// @param cov     The tile's terrain_cover.
/// @return        Non-extraction building ceiling for that pair.
int non_extraction_stack_cap(terrain_substrate sub, terrain_cover cov);

/// BL-1500 (PRODUCTION.md, Ben 2026-11-05): THE CAPITAL'S SOURCE HOLDS ITS SLOT. 1 while
/// @p tile_id is the capital of the nation holding it and no inland logistics hub stands
/// there yet, else 0. The source counts toward the cap and may stand nowhere else, so what
/// generation lays before the seeding (a kit, a station, a harbour) leaves it this much room.
int capital_source_slot_held(const world& w, entity_id tile_id);

/// Total non-extraction buildings (every type except extraction_site) standing on
/// @p tile_id — the aggregate `non_extraction_stack_cap` is the ceiling for.
///
/// @param w       Read-only world state.
/// @param tile_id Tile to count on.
/// @return        Count of non-extraction buildings on the tile.
int non_extraction_buildings_on_tile(const world& w, entity_id tile_id);

/// A building the tile's cap and the province's ceiling do not count: a Centre Works
/// (BL-1776), and an upgrade's site while the building it replaces still stands.
bool takes_no_room(const world& w, const building_component& b);

/// ONE SITE PER TILE (Ben, 2026-10-26; PRODUCTION.md § One site under construction
/// per tile): true iff some building on @p tile_id is under construction
/// (`ticks_remaining > 0`). `can_place_in_world` refuses any building on such a tile
/// (`site_under_construction`), whatever its type. A completed building still
/// drawing materials it owes is standing, not a site.
bool tile_has_site_under_construction(const world& w, entity_id tile_id);

/// BL-366: if @p tile_id's non-extraction building count has reached its
/// cap, flips `terrain_cover` to `urban` and LEAVES THE SUBSTRATE ALONE. One-way — a no-op
/// if the tile is already `urban` or `ocean`. Pure function of tile state (no
/// RNG); call after a non-extraction building is placed.
///
/// @param w       Mutable world state.
/// @param tile_id Tile to check.
/// @return        true if the tile transformed this call.
bool maybe_transform_to_urban(world& w, entity_id tile_id);

/// The tile's stack of @p type / @p target buildings in **stored order, oldest
/// first** — ascending entity id, which is creation order because ids are handed
/// out monotonically (`world::create_entity`).
///
/// The order is load-bearing, not cosmetic: it fixes which site is rank 1 and so
/// which site takes the undiminished yield. It must therefore never be read off
/// `world::buildings`' own (unordered) iteration order.
///
/// Counts every standing site, including decommissioned and still-building ones —
/// the same population `buildings_on_tile` counts against `stack_capacity`, so a
/// site's rank is simply its place in the tile's build order.
///
/// @param w       Read-only world state.
/// @param tile_id Tile to walk.
/// @param type    Building type to match.
/// @param target  Extraction target to match (ignored for non-extraction types).
/// @return        Matching building ids, ascending.
std::vector<entity_id> stack_members(const world& w, entity_id tile_id,
                                     building_type type, resource_type target);

/// 1-based rank of @p building_id within its own tile's stack (see stack_members).
///
/// @param w           Read-only world state.
/// @param building_id The building to locate.
/// @return            Its rank, or 0 if the building no longer exists.
int stack_rank(const world& w, entity_id building_id);

/// The rank a NEW site of @p type (and @p target) on @p tile_id would take — the
/// sites already in its stack plus one, since a new building's id sorts last.
/// This is the rank model `estimate_prospective_profit` prices a hypothetical at
/// (BL-162 / BL-346); the corp scorer's extraction candidate reads it too, so a
/// candidate on a stacked tile is priced at `stack_output_scalar` of its own
/// rank, never the first site's output (BL-1227, AI_OPPONENT.md).
///
/// @param w       Read-only world state.
/// @param tile_id Tile the candidate would stand on.
/// @param type    Building type to match.
/// @param target  Extraction target to match (ignored for non-extraction types).
/// @return        `stack_members(...).size() + 1` (>= 1).
int prospective_stack_rank(const world& w, entity_id tile_id,
                           building_type type, resource_type target);

/// Count buildings of @p type (and @p target, for extraction) already standing on
/// @p tile_id. The current occupancy that `stack_capacity` is the ceiling for.
///
/// @param w       Read-only world state.
/// @param tile_id Tile to count on.
/// @param type    Building type to match.
/// @param target  Extraction target to match (ignored for non-extraction types).
/// @return        Number of matching buildings on the tile.
int buildings_on_tile(const world& w, entity_id tile_id,
                      building_type type, resource_type target);

} // namespace placement_rules
