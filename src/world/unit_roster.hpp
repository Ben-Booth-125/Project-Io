#pragma once

// ---------------------------------------------------------------------------
// Era-keyed unit rosters (BL-274) — an authored TABLE, not a tree.
// Authority: docs/research/ANCIENT_TECH_LADDER.md § Shape (the roster grouping).
// ---------------------------------------------------------------------------
//
// A polity's available unit types are a pure function of its ground and its
// era band. No research, no player choice, no unlock events: availability is
// DERIVED, so a roster is explainable from the map exactly the way ideology is
// (BL-274's own framing).
//
// FILE PLACEMENT DEVIATES FROM THE ITEM. BL-274 names combat.{hpp,cpp} as its
// home, but combat.hpp states the opposite boundary in its own words — an
// army_stack_entry is "deliberately NOT a lookup key into a roster table". The
// engine scores whatever stack it is handed and knows nothing about where the
// units came from, which is the property that lets the 1960 era share it. So
// the roster lives here and RESOLVES INTO combat's types, rather than combat
// growing a table it was designed not to have.
//
// THE FOUR BANDS are the roster grouping settled 2026-08-04 (and the answer to
// this item's open question 1, which leaned four): classical = ladder T1,
// medieval = T2-T3, gunpowder = T4, industrial = T5-T6. Keyed off the ladder's
// Military column, because that is the column whose rows must turn over exactly
// at a roster boundary.
//
// NAMED SUBSTITUTIONS (BL-221's convention: name the stand-in, never fake the
// input). Two material signals do not exist yet and are read through proxies:
//   - HORSES have no pasture or domesticable-clade axis at all. Proxy: the
//     region's grassland-ish farm endowment. Named in the row itself.
//   - GUNPOWDER has no saltpetre/sulphur signal. Proxy: the energy endowment.
// Both are recorded on the row so a reader can see what is standing in for what.

#include "combat.hpp"
#include "components.hpp" // resource_count, unit_component (the upkeep vector)
#include "entity.hpp"
#include "land_combat_stats.hpp" // BL-1421

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

struct region;
struct world;

// Forward-declared rather than #including recipe_registry.hpp, which itself
// includes THIS header (for unit_upkeep_params) — a real include cycle.
// Must match recipe_registry.hpp's definition exactly.
enum class era_band : uint8_t;

/// The four roster bands. Values are the ladder's own grouping, so a band index
/// converts to ladder bands via ANCIENT_TECH_LADDER.md's roster_bands table.
enum class roster_band : uint8_t
{
    classical  = 0, ///< Ladder T1. Massed iron infantry, siegecraft.
    medieval   = 1, ///< Ladder T2-T3. Stirrup heavy cavalry, fortress, crossbow/plate.
    gunpowder  = 2, ///< Ladder T4. Flintlock line, artillery fortress, broadside fleet.
    industrial = 3, ///< Ladder T5-T6. Rifle, ironclad -> armour, airpower.

    /// CAMPAIGN ONLY (BL-1422). The modern rows, one per land class
    /// (MILITARY.md § The roster). No ladder capacity maps here —
    /// `roster_band_for_capacity` tops out at `industrial` — so the Era -1 sim,
    /// which reaches the roster only through that function and the
    /// region-gated `available_rows`, can never field a modern row. Only
    /// `campaign_roster_band_for` returns it.
    modern     = 4,
};

/// The ERA -1 band count: the four ladder bands the history sim's per-band
/// counters (`units_by_band`, `works_by_band`) are sized by. Deliberately NOT
/// widened for `modern`, which the sim never reaches; a band index at or above
/// this is out of the sim's range by construction (its own bounds checks drop it).
inline constexpr int roster_band_count = 4;

/// Every band the campaign can see, `modern` included.
inline constexpr int campaign_roster_band_count = 5;

/// BL-461: the campaign roster band, DERIVED from the registry's era band
/// rather than fixed. BL-324 (2026-08-08) hard-coded this to `industrial`
/// when the campaign only ever ran at 1960; the 0 CE refocus (NR-177,
/// 2026-08-12) moved the default epoch to 0 without moving this constant,
/// which let an ancient company field industrial-era units.
///
/// `era_band` is a coarse two-way split (ancient / industrial —
/// recipe_registry.hpp), so this maps onto the roster's finer four-band grain
/// at its two ends: ancient opens at the roster's lowest band (`classical`),
/// industrial at its highest — which, since BL-1422, is the campaign-only
/// `modern` band. Bands are cumulative (available_rows), so an ancient
/// campaign still sees classical rows and nothing above. An industrial one sees
/// the modern rows alone (`campaign_unit_type`, Ben 2026-12-19).
/// Defined in unit_roster.cpp, not inline here — the body needs era_band's
/// full definition (recipe_registry.hpp), which cannot be #included from
/// this header without the cycle noted above.
roster_band campaign_roster_band_for(era_band band);

// ---------------------------------------------------------------------------
// Traversal domains (BL-778) — which ground a unit type may cross
// ---------------------------------------------------------------------------
//
// Authority: docs/military/MILITARY.md § Domains and traversal. The domain set
// is a property of the AUTHORED ROW, not of the engine: adding an amphibious
// type is a data change here, never a branch in the mover.
//
// THE MIDDLE CASE IS THE WHOLE POINT. A land row carries `coastal_water` in its
// mask, but only crosses it where its OWN polity owns the water — a shore you
// hold is shallow, bridged, causewayed. Ownership rather than distance is what
// gives the crossing a cause a player can read. `row_can_traverse` is the one
// place that asymmetry is expressed, so no caller re-derives it. The campaign
// does not grant it: a land unit there marches on land (Ben, 2026-11-09;
// `tile_domain_blocks` asks with no ownership), bridges excepted.

enum class traversal_domain : uint8_t
{
    land          = 0,
    coastal_water = 1, ///< The shoreline ring and the lakes. Ownable (PROVINCES.md § Who owns water).
    open_ocean    = 2, ///< The deep sea. Structurally unowned.
};

inline constexpr int traversal_domain_count = 3;

/// A set of `traversal_domain`s. A plain bitmask rather than a container so the
/// row stays trivially copyable and the test is a single AND.
using traversal_mask = uint8_t;

constexpr traversal_mask domain_bit(traversal_domain d)
{
    return static_cast<traversal_mask>(1u << static_cast<uint8_t>(d));
}

/// Land classes: their own ground, plus coastal water THEY OWN (row_can_traverse).
inline constexpr traversal_mask k_domains_land =
    domain_bit(traversal_domain::land) | domain_bit(traversal_domain::coastal_water);

/// Naval classes: water only, and the only rows that may hold open ocean.
inline constexpr traversal_mask k_domains_naval =
    domain_bit(traversal_domain::coastal_water) | domain_bit(traversal_domain::open_ocean);

// ---------------------------------------------------------------------------
// Land classes (BL-1421; MILITARY.md § Land — the classes)
// ---------------------------------------------------------------------------
//
// The campaign's land fight scores soft and hard attack against hardness, and
// absorbs with defence (defending) or breakthrough (attacking). The stats belong
// to a LAND CLASS, not to a roster row: a row maps to one class
// (`land_class_for`), and its quality scales the class's numbers, which is how an
// equipment generation shows in the next fight. The Era -1 sim never reads this.

enum class land_class : uint8_t
{
    infantry     = 0, ///< Holds ground; cheapest.
    motorised    = 1, ///< Infantry in trucks.
    mechanised   = 2, ///< Infantry in fighting vehicles.
    armour       = 3, ///< The main battle tank line.
    light_armour = 4, ///< Fast reconnaissance.
    artillery    = 5, ///< Fights from the second line.
    air_defence  = 6, ///< Shoots aircraft; next to nothing in a ground fight.
    none         = 7, ///< Not a land fighter (a ship ashore): no attack, token defence.
};

inline constexpr int land_class_count = 8;

/// A row's `land` when it declares none: `land_class_for` derives the class from
/// the row's `unit_class` and band (every Era -1 row). Not a class — never an
/// index into the stat table.
inline constexpr land_class k_land_class_from_cls = static_cast<land_class>(0xFF);

/// What a row needs from the ground before a polity can field it. Each is a
/// threshold on a region endowment window (0-1000); zero means "no gate".
struct roster_gate
{
    int ore_q   = 0; ///< Metallurgy: iron, then steel.
    int farm_q  = 0; ///< PROXY FOR PASTURE — horses have no signal of their own.
    int port_q  = 0; ///< Coastal: marines and fleets.
    int energy_q = 0; ///< PROXY FOR SALTPETRE, then genuinely fuel from T5.
};

/// One fieldable unit type.
struct roster_row
{
    const char* name;      ///< Generic mechanism name. Never an Earth proper noun.
    roster_band band;
    unit_class  cls;
    roster_gate gate;

    /// Per-mille modifier this type carries into `army_stack_entry::type_power_mod`,
    /// layered on its class's base power (combat.hpp's stated extension point).
    int power_mod;

    /// Relative weight when composing a stack from the available rows. Not a
    /// count — the share each available row takes of the raised manpower.
    int weight;

    /// BL-778. Which domains this type may cross. Authored per row; see
    /// `row_can_traverse` for the owned-coastal-water asymmetry.
    traversal_mask domains = k_domains_land;

    /// BL-1422. The land class this row fights as, declared explicitly — every
    /// `modern` row carries one. Left at `k_land_class_from_cls`, the class is
    /// derived from `cls` and `band` (`land_class_for`), which is every Era -1 row.
    land_class land = k_land_class_from_cls;
};

/// May @p r cross @p d? @p owned_by_mover says whether the water in question
/// belongs to the moving unit's own polity; it is read ONLY for coastal water
/// crossed by a row that also holds land, which is the one case ownership
/// decides. Open ocean is never owned, so no caller passes anything for it.
///
/// Keyed on the MASK, not on the class: a row that carries both `land` and
/// `coastal_water` is amphibious-by-ownership, whatever class it belongs to.
bool row_can_traverse(const roster_row& r, traversal_domain d, bool owned_by_mover);

/// The whole table, in band order. Exposed so a harness can assert over it
/// rather than re-deriving what it thinks the table says.
const std::vector<roster_row>& unit_roster_table();

/// The rows @p p's ground and @p band make available. ASYMMETRY IS THE POINT
/// (BL-274): two polities at the same date field different rosters because
/// their ground differs, so this is the function that makes belief-and-
/// environment-onto-war visible.
///
/// Bands are cumulative: a gunpowder-band polity still fields infantry. A row
/// from an EARLIER band stays available, because nothing un-invents a spear.
std::vector<const roster_row*> available_rows(const region& p, roster_band band);

/// The campaign-side stand-in for a region's authored ground endowment
/// (BL-324, 2026-08-08 — the 1960 campaign has no regions to gate on). Read
/// from the corp's OWN stockpile and market access. Presence is binary by
/// design (1000, the table's own max threshold, or 0) — "you may field
/// rifles because you can buy steel" is a yes/no supply-chain question here,
/// not a graduated tuning knob; quantity-scaled readiness is a follow-on.
struct campaign_roster_gate_input
{
    int ore_q = 0, farm_q = 0, port_q = 0, energy_q = 0;
};

// ---------------------------------------------------------------------------
// The shared hire-axis resource table (BL-498)
// ---------------------------------------------------------------------------
//
// ONE definition of "which resources satisfy which gated axis", consumed by
// BOTH sides of a hire: the availability gate (`campaign_gate_input`, below)
// and the cost debit (`debit_hire_cost`, corp_command.cpp). Until 2026-08-21
// these were two hand-written lists guarded only by a comment saying they must
// match — the BL-394 free-hire bug class, waiting to recur the day one side
// gained a resource and the other did not.
//
// Order is LOAD-BEARING for the debit (it spends the first candidate it holds
// enough of) and irrelevant to the gate (which asks only "any of these"), so
// it is defined here once rather than at either call site.
//
// `port_q` is deliberately absent: it is a building check (`corp_owns_port`),
// not a resource, so it gates a hire but never costs one.
/// What one gated axis costs a hire, flat, in units of whichever candidate
/// resource the corp actually spends. Lives here beside the table rather than
/// in corp_command.cpp so the cost and the resources it is paid in are one
/// contract, readable by the harness that checks them together (BL-498).
inline constexpr float hire_axis_cost = 5.0f;

enum class hire_axis : std::uint8_t
{
    ore    = 0, ///< Metallurgy access: refined steel, then either raw ore.
    farm   = 1, ///< PROXY FOR PASTURE — food access stands in.
    energy = 2, ///< Refined fuel, held at an SHQ (PROXY FOR SALTPETRE below the modern band).
};
inline constexpr std::size_t hire_axis_count = 3;

/// One axis's candidate resources, in preference order. Fixed-capacity and
/// constexpr — no allocation, no iteration order that depends on layout.
struct hire_axis_entry
{
    std::array<resource_type, 3> candidates{};
    std::size_t                  count = 0;

    constexpr const resource_type* begin() const { return candidates.data(); }
    constexpr const resource_type* end()   const { return candidates.data() + count; }
};

inline constexpr std::array<hire_axis_entry, hire_axis_count> hire_axis_table = {{
    {{resource_type::steel, resource_type::iron_ore, resource_type::iron_nickel_ore}, 3},
    {{resource_type::food_rations, resource_type::agricultural_produce}, 2},
    {{resource_type::refined_fuel}, 1}, // a vehicle runs on fuel, never coal or crude (Ben, 2026-12-28)
}};

/// @return @p axis's candidate resources in preference order.
constexpr const hire_axis_entry& hire_axis_resources(hire_axis axis)
{
    return hire_axis_table[static_cast<std::size_t>(axis)];
}

/// @return the quantity @p g demands on @p axis. Lets both sides walk the
/// axes in one loop instead of naming ore/farm/energy three times each.
constexpr int gate_axis_q(const roster_gate& g, hire_axis axis)
{
    switch (axis)
    {
    case hire_axis::ore:    return g.ore_q;
    case hire_axis::farm:   return g.farm_q;
    case hire_axis::energy: return g.energy_q;
    }
    return 0;
}

/// The mutable sibling of `gate_axis_q`, for filling a gate input axis-wise.
constexpr int& gate_axis_q(campaign_roster_gate_input& g, hire_axis axis)
{
    switch (axis)
    {
    case hire_axis::farm:   return g.farm_q;
    case hire_axis::energy: return g.energy_q;
    case hire_axis::ore:    break;
    }
    return g.ore_q;
}

/// Sum @p corp's holding of @p res across its (corp, market) pools — the live
/// L3 store (world.hpp § corp_market_pools). Exported so both the gate above and
/// the hire verb's cost debit (corp_command.cpp) share one aggregation.
float corp_stockpile_total(const world& w, entity_id corp, resource_type res);

/// Derive @p corp's campaign gate input: pools summed across its bodies,
/// plus whether it holds a port anywhere.
campaign_roster_gate_input campaign_gate_input(const world& w, entity_id corp);

/// BL-1941 (Ben, 2026-12-19): is @p r a unit type of a campaign opening at @p band
/// (`campaign_roster_band_for`)? At the modern band only the modern rows are: a pre-modern
/// type belongs to the generated history, and no campaign surface lists, raises or refits to
/// one. Below it the bands stay cumulative. A standing unit of an older type (an old save)
/// keeps its row and may refit to a modern one.
bool campaign_unit_type(const roster_row& r, roster_band band);

/// available_rows' campaign-side sibling — gates on @p corp's stockpile/market
/// access (via campaign_gate_input) instead of a region endowment. The
/// Era -1 sim is untouched: it keeps calling the region-gated overload above.
std::vector<const roster_row*> available_rows(const world& w, entity_id corp, roster_band band);

/// Compose an army stack from @p manpower over the rows @p p and @p band make
/// available, scaled by @p readiness_q (1000 = full). Returns an empty stack
/// for non-positive manpower.
///
/// @p allow_naval decides whether naval rows may be composed into this stack at
/// all (NR-794, Ben 2026-09-07). A campaign whose objective is INLAND fields no
/// ships: they are dropped before the weighting, so the land rows divide the
/// whole manpower rather than sharing it with a fleet that cannot be there.
///
/// WHY IT IS A PARAMETER AND NOT A RULE INSIDE THIS FUNCTION: whether the
/// objective is reachable only over water is a fact about the CAMPAIGN, and
/// this function is handed a region and a band, never a route. The caller knows;
/// this function must be told.
///
/// REQUIRED RATHER THAN DEFAULTED, for the reason the sim's band ceiling is:
/// a new caller that omitted it would silently re-admit fleets to land battles,
/// with no diagnostic and nothing able to see it.
std::vector<army_stack_entry> roster_stack(int64_t     manpower,
                                           const region& p,
                                           roster_band     band,
                                           int             readiness_q,
                                           bool            allow_naval);

/// Map a polity's military capacity band (1-6, the ladder's own numbering) onto
/// its roster band. This is the ONE place the two numberings meet.
roster_band roster_band_for_capacity(int military_capacity);

/// The lower of two bands. Bands are an ordered ladder, so a ceiling is a
/// min — never a separate branch at each roster site.
inline roster_band min_band(roster_band a, roster_band b)
{ return static_cast<uint8_t>(a) < static_cast<uint8_t>(b) ? a : b; }

// ===========================================================================
// BL-454 / BL-459 — standing-force upkeep and derived strength
// ===========================================================================
//
// Until BL-454, `w.units` appeared in economy_system.cpp, budget_system.cpp and
// construction.cpp exactly ZERO times: hire_unit debited once and the regiment
// was then free forever, while every building beside it paid maintenance and
// wages every tick. Upkeep is credits AND military goods (Ben, 2026-08-17), so
// the cost is a VECTOR from the start — a float with goods bolted on later is a
// rewrite, not an extension.
//
// The per-type data belongs to the ROSTER, so it lives here rather than being
// invented in the economy step. What the economy step owns is the PASS (drawing
// the pool, applying the decay); what the budget owns is the CREDIT term.

/// Per-tick standing-force upkeep rates, authored in scripts/economy.lua under
/// `economy.military.unit_upkeep`. Reached through
/// `recipe_registry::military().upkeep`.
///
/// EVERY RATE DEFAULTS TO ZERO. The item lands INERT: with the rates at zero no
/// credit is charged, no pool is drawn, no draw can go unmet, and (with
/// `out_of_supply_reach` at zero, which disables the reach trigger entirely)
/// no unit's supply factor ever moves. That is what lets the shipped economy
/// goldens be re-blessed honestly — the only thing that moves at zero rates is
/// the world state hash, because `unit_component` gained two fields.
struct unit_upkeep_params
{
    /// Credits per head per tick, flat. The wage half of the vector.
    float credits_per_head = 0.0f;

    /// Credits per head per tick, scaled by the roster row's `power_mod`
    /// (per-mille, 0..500 across the shipped table) — the same "floor plus a
    /// power-scaled component" shape BL-394 gave the hire cost, so a heavy row
    /// costs more to keep as well as more to raise.
    float credits_per_head_per_power = 0.0f;

    /// Goods drawn per head per tick, resource-indexed — the goods half of the
    /// vector, authored as an ordinary `{resource_name = qty}` table.
    ///
    /// ORDNANCE IS THE GOOD (Ben, 2026-08-17) — BL-457 added `resource_type::
    /// ordnance` as the roster's first terminal MILITARY good for exactly this
    /// consumer, and chain_depth.cpp's actor-consumed exemption names this pass
    /// by name. It is authored as DATA rather than hard-coded here so that
    /// naming a good is a one-line economy.lua change and never a code change;
    /// `food_rations` is the sanctioned second line. Both are authored at ZERO
    /// on landing — see the struct comment.
    std::array<float, resource_count> goods_per_head = {};

    /// The ONE decay rule's subtraction, per-mille of supply factor per tick.
    /// Applied when EITHER trigger fires: the unit is out of reach, or its goods
    /// draw went unmet. Same subtraction, same reason — not two rules.
    int supply_decay_permille = 0;

    /// Recovery per tick, per-mille, while neither trigger fires. Ceilinged at
    /// 1000 (fully supplied).
    int supply_recovery_permille = 0;

    /// Trigger (a) — BL-325 S3's out-of-supply decay. A unit whose tile's
    /// logistics reach cost exceeds this (or which is unreachable outright) is
    /// out of supply. ZERO OR BELOW DISABLES THE TRIGGER ENTIRELY, which also
    /// means the reach field is never built from the upkeep pass at the default
    /// rates — the Dijkstra cost is opt-in.
    float out_of_supply_reach = 0.0f;
};

/// One unit's resolved upkeep for one tick — the cost VECTOR, not a float.
struct unit_upkeep_draw
{
    float credits = 0.0f;                              ///< Charged by apply_budget (its own term).
    std::array<float, resource_count> goods = {};      ///< Drawn from the (owner, body) pool.
    bool  any_goods = false;                           ///< True iff some entry of `goods` is > 0.
};

/// Resolve @p u's upkeep for one tick against @p p and the roster row @p u.type
/// names. A `type` outside the table resolves against a zero-power row rather
/// than failing — an unknown roster index is a data problem, not a reason to
/// make a unit free.
unit_upkeep_draw resolve_unit_upkeep(const unit_component& u, const unit_upkeep_params& p);

/// The per-type quality scalar of BL-459's formula, per-mille (1000 = neutral).
/// DERIVED from the row's `power_mod` rather than authored as a second number,
/// so there is exactly one per-type quality figure and it cannot drift from the
/// one combat already reads. Levy Spear (power_mod 0) is 1000; Rifle Regiment
/// (power_mod 380) is 1380.
int roster_type_quality_permille(uint16_t roster_type);

/// BL-459. A unit's combat strength, DERIVED — there is no stored field:
///
///     strength = count x roster_type_quality x supply_factor   (x100 fixed point)
///
/// Integral throughout (the x100 fixed point makes that natural), so a caller
/// may accumulate strengths over an unordered container without the float
/// non-associativity that would make the sum order-dependent — which
/// condition_set.cpp's `military_strength` subject relies on.
///
/// SCALE ANCHOR: at quality 1.0 and full supply, `strength == count * 100`
/// exactly.
///
/// @param w Reserved. The roster is one global table today, so nothing here
///          reads the world; the parameter is the seam for the per-era /
///          per-polity roster BL-274 already anticipates, and it keeps every
///          call site from having to change when that lands.
int64_t unit_strength(const world& w, const unit_component& u);

/// BL-459's ADAPTER — the only place the roster meets combat. Both resolvers
/// (`resolve_battle`, `resolve_campaign_battle`) take fully-resolved
/// `army_stack_entry` values and deliberately never look a roster up
/// (combat.hpp's own stated boundary), and until now NOTHING converted a live
/// `unit_component` into one, so no unit in `w.units` could reach a battle at
/// all.
///
/// Supply is carried in the entry's `count` (the headcount that can actually be
/// put in the field) and quality in `type_power_mod` (the row's own modifier,
/// which is what the resolver's matchup expects). Deliberately NOT both in one
/// place: doubling quality into count as well would square it against
/// `unit_strength`.
army_stack_entry unit_to_stack_entry(const world& w, const unit_component& u);

// Land-class lookups (BL-1421). The enum is declared above roster_row.

/// The authored stats of @p c (land_combat_stats.hpp).
const land_combat_stats& land_class_stats(land_class c);

/// The land class a roster row fights as. A row that declares one (`land`, every
/// `modern` row) fights as that. Otherwise it is derived: an industrial cavalry
/// row is mechanised; an earlier one light armour (fast, soft-hitting); siege is
/// artillery; ranged fights as infantry; naval is `none`.
land_class land_class_for(const roster_row& r);

/// BL-1422. The roster index of the first `modern` row that fights as @p c, or
/// -1 if none does. The seeded forces (nation garrisons, a nation's opening
/// unit) look their row up through this, never by a hard-coded index.
int modern_row_for(land_class c);

/// The row every seeded campaign force opens with: modern infantry
/// (`modern_row_for(land_class::infantry)`). Falls back to row 0 only if the
/// table were ever to lose that row — a data problem, not a reason to seed nothing.
uint16_t campaign_opening_unit_row();

/// @p u's stats: its row's class plus the kit of the design it recorded
/// (`kit_stats(class, u.kit)`, unit_designs.hpp — BL-1434), then attacks, defence and
/// breakthrough scaled by the row's quality (`roster_type_quality_permille`).
/// Hardness is the class's plus its kit's, unscaled.
/// An unknown row fights as infantry, as `unit_to_stack_entry` reads it.
land_combat_stats unit_land_stats(const unit_component& u);

/// What a unit fights at against a regular of its row, in thousandths (MILITARY.md § Conscripts).
inline int64_t unit_conscript_scale(const unit_component& u) { return u.conscript_permille > 0 ? u.conscript_permille : 1000; }

/// BL-1435 (muster queue; MILITARY.md § The muster interface): the days a hire of
/// roster row @p roster_type takes to muster, by the land class it fights as —
/// foot and trucks a quarter, guns and air defence a quarter and a half, tracked
/// vehicles two quarters. An unknown row musters as infantry.
int muster_days_for(uint16_t roster_type);

/// The unit size every per-head rate, and every per-man combat number, was authored
/// at: the campaign's original 50-man unit. A unit's REFERENCE MEN are its elements x
/// this over its establishment (`unit_reference_men_milli`), so a full unit of any
/// class counts exactly this many (BL-1748; MILITARY.md § The unit model).
inline constexpr int hire_batch_manpower = k_land_reference_men;
inline constexpr int k_reference_men     = k_land_reference_men;

/// BL-1748 (Ben, 2026-11-25; MILITARY.md § The unit model): a land class's size. A
/// unit's `count` is its ELEMENTS (men for the foot classes, else vehicles, guns or
/// launchers); a hire raises `establishment` of them in `subunits` equal sub-units,
/// and spends `recruits_per_element` recruits for each (a vehicle's crew).
struct land_class_size
{
    int         establishment        = k_reference_men;
    int         subunits             = 5;
    int         recruits_per_element = 1;
    const char* element              = "men";  ///< Plural noun, for surfaces.
    const char* element_one          = "man";  ///< Singular.
};

/// The authored size of @p c. `none` keeps the reference size (a ship ashore).
const land_class_size& land_class_size_of(land_class c);
/// The size of roster row @p roster_type, through `land_class_for`. An unknown row
/// sizes as infantry, as it fights.
const land_class_size& row_size(uint16_t roster_type);
/// Elements a hire of @p roster_type raises: its class's establishment.
inline int row_establishment(uint16_t roster_type) { return row_size(roster_type).establishment; }
/// Recruits a hire of @p roster_type spends: establishment x recruits per element.
inline int row_hire_recruits(uint16_t roster_type)
{
    const land_class_size& s = row_size(roster_type);
    return s.establishment * s.recruits_per_element;
}

/// @p u's REFERENCE MEN in milli-men: count x k_reference_men x 1000 / its recorded
/// establishment. A unit with NO recorded establishment (a fixture, a pre-BL-1421
/// save) counts its count directly (count x 1000), the reading it always had. Every
/// per-head rate and every per-man combat number reads this, never `count`.
/// BL-1748: the elements per 50 reference men for @p u - its CLASS's establishment, so a
/// class-sized unit of any size (a 4000-man garrison, a 600-man remnant) reads
/// elements x 50 / this reference men. 0 when its count IS reference men: the unit is not
/// `class_sized` (a fixture, a unit from a stream before v102), or records no establishment.
int unit_scale_establishment(const unit_component& u);
int64_t unit_reference_men_milli(const unit_component& u);
/// The same as a float in men, for the float economy readers.
float unit_reference_men(const unit_component& u);
/// Recruits one element of @p u takes (a vehicle's crew). A unit with no recorded
/// establishment reads 1, as it always did.
int unit_recruits_per_element(const unit_component& u);
/// Reference men one element of @p u stands for: k_reference_men / establishment, or
/// 1 with none recorded. A per-recruit rate that must keep its per-unit total (the
/// refill's Logistic Points) is scaled by this.
float unit_reference_per_element(const unit_component& u);
/// BL-1748: the HP half of a banked hit from outside the round (an air strike, a
/// bombardment): the elements of @p u that @p hp_bank milli-hits kill at @p hp_cost
/// milli-hits a REFERENCE man, capped at its count; @p hp_bank keeps the remainder.
/// With no establishment recorded an element is a reference man, as it always was.
int64_t land_bank_kill(const unit_component& u, int64_t& hp_bank, int hp_cost);
/// The readiness half's denominator: milli-hits that spend one per-mille of @p u's
/// readiness, `readiness_cost` per REFERENCE man (count, with none recorded).
int64_t land_readiness_per_permille(const unit_component& u, int readiness_cost);
/// BL-1748: @p u's PERSONNEL - its elements x each element's recruits (a tank's crew),
/// the headcount a sum across classes prints. Its count, with no establishment recorded.
int64_t unit_personnel(const unit_component& u);
/// Its establishment's personnel: what `unit_personnel` reads at full.
int64_t unit_personnel_full(const unit_component& u);
/// The noun @p u's count is in ("men", "tanks", "guns"), singular when @p n is 1.
const char* unit_element_noun(const unit_component& u, int64_t n);
/// Elements of @p u that @p ref_men reference men stand for (floor), for damage
/// read in reference men (an air strike, a bombardment) landing as elements.
int64_t unit_elements_for_reference_men(const unit_component& u, int64_t ref_men);

/// BL-1437 (obsolete unit types): a row starts obsolete when it sits below the modern
/// band — Recruit opens on the modern types (Ben, 2026-10-27).
bool roster_row_obsolete_by_default(const roster_row& r);

/// Whether @p nation holds roster row @p row obsolete: the default, flipped if the
/// nation flipped it (`nation_component::roster_obsolete_flips`). An unknown row or
/// nation reads the default (an unknown row: obsolete).
bool roster_row_obsolete(const world& w, entity_id nation, uint16_t row);

// ---------------------------------------------------------------------------
// Refit to a newer type (Ben, 2026-10-27; MILITARY.md § The muster interface)
// ---------------------------------------------------------------------------

/// Is roster row @p to a newer model of row @p from — the same land class
/// (`land_class_for`), and a later band, or the same band with a higher
/// `power_mod`? A row is never newer than itself. Unknown rows: false.
bool refit_row_newer(uint16_t from, uint16_t to);

/// The rows a unit of row @p from, owned by @p nation, may refit to now: every row
/// `refit_row_newer` than it that `available_rows(w, nation, band)` fields, in table
/// order. Obsolete rows are included (the seam allows them; the card lists the
/// live ones first).
std::vector<uint16_t> refit_targets(const world& w, entity_id nation, uint16_t from, roster_band band);

/// BL-1434 (unit designs): the refit targets of unit @p u itself — its own row first
/// when its recorded design differs from its owner's live design for its class (a
/// DESIGN refit: "a newer compatible model" includes a newer design), then
/// `refit_targets(w, nation, u.type, band)`. A refit to any target brings the unit to
/// the live design.
std::vector<uint16_t> refit_targets(const world& w, entity_id nation, const unit_component& u,
                                    roster_band band);
