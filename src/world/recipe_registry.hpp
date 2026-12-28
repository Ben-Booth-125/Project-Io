#pragma once

#include "components.hpp"
#include "nation_ai.hpp"   // BL-542: nation_ai_params — the nation scorer's tunables (light: entity.hpp + nation_budget.hpp only)
#include "sentiment.hpp"   // BL-545/BL-546: sentiment_params — the authored factor table
#include "corp_command.hpp"    // BL-743: firm_exit_params — the insolvency wind-up trigger
#include "network_upkeep.hpp"  // BL-643: network_upkeep_params — the logistics_maintenance line's material rates
#include "nation_tech.hpp"     // BL-1273: research_params — the research dials
#include "space_programme.hpp" // BL-644: space_programme_params — the tenth budget line's purchase lumps
#include "space_assets.hpp"    // BL-1327: space_asset_params — launch, reach, travel and upkeep dials
#include "stations.hpp"        // BL-1583/BL-1585: station_params — module roster, core, astronaut dials
#include "rocket_trade.hpp"    // BL-1920: rocket_params - payload, range, wear, pad storage
#include "space_units.hpp"     // BL-1594/BL-1595: space_unit_params — launch, repair, depot, upkeep-loss dials
#include "debris.hpp"          // BL-1598: space_debris_params — debris yield, wear, drag, tugs
#include "space_battle.hpp"    // BL-1597: space_battle_params — Defence module fire, report history
#include "nation_tax.hpp"       // BL-1335: tax_params — the tax tiers and Discontent dials
#include "air_params.hpp"  // BL-1449: air_params — the air theatre's authored numbers
#include "sea_params.hpp"  // BL-1430: sea_params — the sea theatre's authored numbers
#include "shq_params.hpp"  // BL-1868: shq_params — the SHQ's default intake
#include "missile_params.hpp" // BL-1431: missile_params — missiles' first-cut numbers
#include "artillery_params.hpp" // BL-1643: artillery_params — artillery's range and fire
#include "land_recon_params.hpp" // BL-1453: land_recon_params — land recon's authored rates
#include "recruit_params.hpp" // BL-1463: recruit_params — what bases make and a refill costs
#include "unit_roster.hpp" // BL-454: unit_upkeep_params — per-type unit data lives with the roster
#include "carried_supplies.hpp" // BL-1452: carried_supply_params — the daily stock rates
#include "terrain_class.hpp" // BL-1455: terrain_class_params — the per-class terrain rows

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

// Forward-declared so this header carries no sol2/Lua dependency — the economy
// systems (world/*, SDL- and Lua-free) include it and stay headlessly buildable.
// Only recipe_registry.cpp pulls in the Lua state to populate the tables.
class lua_state;

// BL-433's era band — `era_band`, `era_band_count`, `era_band_name`,
// `era_permits` — lives in era_band.hpp (BL-744) so world_gen_config.hpp can
// read it without this header's include set. Nothing here changed meaning.
// (The year-to-band function lived there too until BL-1101 retired it: a
// registry is banded from `world::campaign_band`, never from a year.)
#include "era_band.hpp"

/// BL-640: one era-banded tranche of a demand basket.
///
/// Authored as a row in `economy.population_demand.baskets` /
/// `economy.background_demand.baskets`, each row carrying the SAME `era = "..."`
/// field a recipe carries (BL-433) and read through the SAME `read_era` reader —
/// so an unknown band string is a load-time error here exactly as it is there,
/// never a silent fallback. This is deliberately not a parallel mechanism: the
/// mask below is `era_permits`, the same predicate the recipe browse mask uses.
///
/// Why the baskets needed one at all (MARKETS.md § Demand channels, property 2):
/// recipes have been banded since BL-433 but the demand baskets never were, so
/// a basket authored in industrial goods left an ancient campaign wanting things
/// nothing in that band can make. Era decides WHICH value chain a household
/// consumes; the stratum ladder (POPULATION.md § Population demand) decides how
/// far up it — the two compose, and this field is the first half.
struct era_basket
{
    era_band                          era           = era_band::any;
    std::array<float, resource_count> demand_basket = {};
    /// BL-1891 (Ben, 2026-12-12; POPULATION.md § Computers join the rungs): a GATED
    /// household row. `mechanic` names the technology key the centre's nation must hold
    /// (empty: none), `min_scale` the least centre scale the row reaches (0: every
    /// centre). A gated row is kept OUT of the registry's fold - it varies by centre - and
    /// inject_population_demand adds it per centre. Only the population basket may gate.
    std::string                       mechanic;
    int                               min_scale     = 0;
    bool gated() const { return !mechanic.empty() || min_scale > 0; }
};

/// Which bodies a recipe may run on, by their air (Ben, 2026-10-09). `any` for
/// every recipe but the two propellant routes.
enum class recipe_air : uint8_t
{
    any,        ///< No restriction.
    atmosphere, ///< Only on a body with an atmosphere (`!atmosphere_is_airless`).
    airless,    ///< Only on an airless body (`atmosphere_is_airless`).
};

/// A processing recipe: per-batch input and output quantities, indexed by
/// resource_type. Reagents are simply inputs with no matching output. Authored
/// in scripts/recipes.lua; the recipe's id is its index in recipe_registry::recipes.
struct recipe
{
    std::string                       name;
    std::array<float, resource_count> inputs  = {};
    std::array<float, resource_count> outputs = {};

    /// BL-433: the product this recipe belongs to. Authored as `era = "..."` in
    /// recipes.lua; absent means `any`.
    era_band era = era_band::any;

    /// BL-429: the building's player-facing NAME — "Bloomery", "Smithy" — as
    /// opposed to `name`, which stays the raw lookup key `recipe_id` indexes by
    /// and never changes once a save references it. Authored as
    /// `display_name = "..."` in recipes.lua; if absent, `load_from_lua` fills it
    /// with a title-cased `name` (the old Build-door behaviour), so every recipe
    /// always carries a legible label without requiring one to be authored.
    std::string display_name;
    /// Whether `display_name` was authored (the loader title-cases `name` otherwise): an
    /// authored name is the building's own; an unnamed plain method is its product's building.
    bool display_authored = false;

    /// THE PRODUCT BUILDING this recipe is a method of (Ben, 2026-11-11, BL-1641;
    /// PRODUCTION.md § One building per product): "Steel Mill", "Copper Refinery".
    /// Every processing building makes one product, and every recipe whose primary
    /// output is that product shares this name — the loader refuses a group whose
    /// recipes make two different goods. It is the building's identity: the Build
    /// door's row, the card's title, the map stamp's form, the stack key, and the
    /// research scope `group:<name>`. A recipe is a METHOD of the building, never a
    /// way to make something else. Authored as `group = "..."` in recipes.lua;
    /// absent means the literal "General" (a hand-built harness registry's one
    /// building), so every recipe always has a building to compare against.
    std::string group = "General";

    /// How this method relates to the building's other methods (Ben, 2026-11-11;
    /// PRODUCTION.md § Upgrades and variants). Authored as `upgrade_of = "<recipe>"`
    /// or `variant_of = "<recipe>"`, naming a recipe of the same building; empty =
    /// the building's root method. A VARIANT draws different raws at the same depth
    /// and switches both ways at the switch cost; an UPGRADE is the deeper route
    /// needing a good the other does not, and for a works it is ANOTHER BUILDING, one
    /// tier up (Ben, 2026-12-17), never a switch: `recipe_registry::building_tier`.
    std::string variant_of;
    std::string upgrade_of;

    /// BL-615: per-recipe stratum-gate radius — this NAMED processing building
    /// must stand within this grid distance of a population centre (the heavy
    /// processor class: steel-mill-like recipes). 0 (the default) = ungated.
    /// Per-recipe rather than per-type because a recipe IS the named-building
    /// identity for processing (the BL-590 override precedent): a steel mill
    /// needs a workforce pool nearby, a miller does not, and both are the one
    /// processing_facility type. Overrides the type-level gate's radius when
    /// non-zero — see `placement_gate_for`.
    int centre_proximity_radius = 0;
    /// Propellant routes follow the body's air (Ben, 2026-10-09; PRODUCTION.md
    /// § Propellant Plant, "And it runs only there"): which bodies this recipe may
    /// run on. Authored as `air = "atmosphere"` or `air = "airless"` in
    /// recipes.lua; absent means `any`. Read through `recipe_runs_on_body`, the
    /// one predicate every door asks.
    recipe_air air = recipe_air::any;
    /// BL-1604 (propellant loop; ERAS.md § The propellant loop): the MECHANIC key a
    /// nation must hold for this recipe to run on its ground, authored as
    /// `mechanic = "<key>"` in recipes.lua (a space_tech_keys.hpp key); absent =
    /// empty = no key. `propellant_electrolysis` is the Electrolysis Plant and names
    /// `electrolysis_plant` (the Early Space tree's Electrolysis Plants). Asked of the
    /// TILE'S OWNER through `recipe_runs_at_tile`, so every door that asks a recipe's
    /// air asks its key too. Not a research unlock (`recipe_unlocked` stays the
    /// research-opened list): a recipe that names a key stays offered to every nation
    /// and runs only on the ground of one that holds it.
    std::string mechanic;
    /// BL-613 / BL-1885 (qualification ladder; docs/economy/POPULATION.md
    /// § Qualification): the fraction of this recipe's labour that must be
    /// qualified at the TECHNICAL tier, in [0, 1]. 0 (the default, and the value
    /// for every hand-built harness recipe) means no technical heads. Authored as
    /// `qualified_workforce = ...` in recipes.lua; validated at load as a finite
    /// rate in [0, 1] and REJECTED otherwise, never clamped.
    float qualified_workforce = 0.0f;
    /// BL-1885: the fraction qualified at the ADVANCED tier (`advanced_workforce`).
    float advanced_workforce = 0.0f;
    /// BL-1885: the fraction qualified at the EXPERT tier (`expert_workforce`).
    /// The three fractions together are at most 1, refused at load otherwise.
    float expert_workforce = 0.0f;

    /// BL-1885: the fraction of this recipe's labour qualified at tier @p t.
    float tier_workforce(int t) const
    {
        return t == 0 ? qualified_workforce : t == 1 ? advanced_workforce : expert_workforce;
    }
    /// BL-1885: what one unit of this recipe's labour draws from the score a
    /// month — each tier's fraction times its weight (1, 2, 3). 0 = no draw.
    float qualification_draw() const
    {
        return qualified_workforce + 2.0f * advanced_workforce + 3.0f * expert_workforce;
    }
    /// A RETIRED SLOT (Ben, 2026-10-27, BL-1438 retire construction capacity).
    /// A recipe's id is its index in the registry and that id is STORED in
    /// building_component.recipe, so a recipe the design retires cannot be
    /// deleted from scripts/recipes.lua without repointing every later id in
    /// every save. It stays as a slot instead: authored `retired = true`, with
    /// no inputs and no outputs (the loader refuses a retired row that names
    /// either). The browse path never lists it — no Build door, no scorer, no
    /// seeder, no default — and a building an old save holds on one is idle at
    /// the production pass: it draws nothing and makes nothing.
    bool retired = false;

    /// A nation opens this recipe by research (authored `research_opened = true`; a
    /// node's `unlock_recipe` effect names it). It is on the play list only:
    /// `recipe_registry::play_recipe_at`.
    bool research_opened = false;

    /// AN EXTRACTION METHOD (BL-1867; Ben, 2026-12-11; PRODUCTION.md § Extraction methods):
    /// a way of working a deposit, authored `extraction = true`, not a processing recipe.
    /// It names no outputs (a site makes its tile's good), its `inputs` are PER UNIT OF
    /// OUTPUT, and `output_multiplier` is its yield over the hand rate when fully supplied.
    /// The browse lists never hold one, so no door, seeder or scorer reads it as a works.
    /// A site storing `no_recipe` runs the root (Hand); the root's id is never stored.
    bool  extraction        = false;
    float output_multiplier = 1.0f;
};

/// BL-1867: the share of its method's bonus a site earns on a shelf fill of @p fill (0..1):
/// the output over the hand rate, between 1 (nothing supplied) and `output_multiplier`.
/// Linear, with no idle threshold: a site never falls below the hand rate.
inline float extraction_method_scalar(const recipe& m, float fill)
{
    const float f = fill > 0.0f ? (fill < 1.0f ? fill : 1.0f) : 0.0f; // NaN reads 0
    return 1.0f + (m.output_multiplier - 1.0f) * f;
}

/// ONE BUILDING PER METHOD (Ben, 2026-12-17; PRODUCTION.md § A method is a building): the
/// processing buildings on @p tile running method @p recipe (`recipe_registry::same_building`),
/// ascending id —
/// every stage, decommissioned and under construction included, the population
/// the placement caps count. @p except is left out (a building asking about the
/// stack it is joining). A building whose recipe is unset is in no product's
/// stack. Defined in construction.cpp (a Lua-free TU).
struct world;
class recipe_registry;
std::vector<entity_id> product_stack_members(const world& w, const recipe_registry& reg,
                                             entity_id tile, std::uint16_t recipe,
                                             entity_id except = null_entity);
/// The method @p recipe's stack on @p tile runs — its oldest member's recipe — or
/// `no_recipe` where no such building stands. Every building joining
/// the stack takes it (one method per stack). construction.cpp.
std::uint16_t product_stack_method(const world& w, const recipe_registry& reg,
                                   entity_id tile, std::uint16_t recipe,
                                   entity_id except = null_entity);
/// Make every product stack run one method: each member takes its oldest member's
/// recipe. Generation's last word on the rule (finish_campaign_world, after the
/// fold), so no pass that wrote a recipe can leave a mixed stack. Returns the
/// buildings re-set. Deterministic (ascending ids). construction.cpp.
int unify_product_stack_methods(world& w, const recipe_registry& reg);

/// THE ONE PREDICATE every door asks of a recipe's air (Ben, 2026-10-09;
/// PRODUCTION.md § Propellant Plant, "And it runs only there"): may @p rc run on
/// body @p b? `propellant_electrolysis` only where `atmosphere_is_airless`,
/// `propellant_atmospheric` only where it is not; every other recipe anywhere.
/// Asked by construct_building, try_switch_recipe (the set_recipe seam and the
/// scorer's switch), the reflex rescue, the scorer's build candidates and
/// generation's chain placement.
inline bool recipe_runs_on_body(const recipe& rc, const body_component& b)
{
    switch (rc.air)
    {
        case recipe_air::any:        return true;
        case recipe_air::atmosphere: return !atmosphere_is_airless(b.atmosphere);
        case recipe_air::airless:    return atmosphere_is_airless(b.atmosphere);
    }
    return true;
}

/// The predicate at a tile: the tile's body's air, and (BL-1604) the recipe's
/// mechanic key held by the tile's owner — a recipe naming a key runs on no
/// unowned ground. True for an unknown tile or body (no air to read, nothing to
/// refuse on — the callers' own existence checks refuse those).
struct world;
bool recipe_runs_at_tile(const world& w, const recipe& rc, entity_id tile); // defined in construction.cpp (a Lua-free TU)
/// The key half alone: does the owner of @p tile hold @p rc's mechanic key (true
/// for a recipe naming none)? The build and retool doors ask it first so the
/// refusal reads `tech_locked`, not `wrong_air`.
bool recipe_mechanic_held_at_tile(const world& w, const recipe& rc, entity_id tile); // construction.cpp

/// The primary output resource of a recipe — the argmax of its outputs. Used
/// to key a processing method's resource pip (construction_panel.cpp) and,
/// BL-429 slice 2, its Build-door / on-canvas glyph (`ui::icons::building`):
/// two recipes that reach the same good (Charcoal Burner and the Peat Kiln,
/// both -> charcoal) share one glyph by design, since the glyph identifies
/// WHAT a building makes, not which specific recipe. Shared here (not just in
/// construction_panel.cpp, its original home) so every UI file that draws a
/// processing building's icon reads the same identity.
inline resource_type primary_output_resource(const recipe& r)
{
    std::size_t best   = 0;
    float       best_v = -1.0f;
    for (std::size_t i = 0; i < resource_count; ++i)
        if (r.outputs[i] > best_v) { best_v = r.outputs[i]; best = i; }
    return static_cast<resource_type>(best);
}

/// Per-building-type economic constants, authored in scripts/economy.lua.
struct building_economics
{
    float base_rate   = 0.0f; ///< Extraction units/tick at richness 1, workforce 1; or processing batches/tick at workforce 1.
    float maintenance = 0.0f; ///< Flat per-tick upkeep charged to the owning corp.
    float base_wage   = 0.0f; ///< Wage per unit workforce per tick.
    float build_cost  = 0.0f; ///< One-off construction cost (Layer 4 build UI).
    /// Per-resource material cost of construction (BL-044). Indexed by
    /// static_cast<std::size_t>(resource_type). Bought from the tile's local
    /// market at its prevailing price, folded into the credit cost
    /// (construction.cpp). Zero = no requirement for that good.
    std::array<float, resource_count> resource_build_cost = {};

    /// The build's duration IN QUARTERS at full rate (playtest patch, 2026-07-06).
    /// 0 = instant. Authored in scripts/economy.lua as `build_duration_days` and held
    /// here as days / 90 (Ben, 2026-10-24: construction is measured in days;
    /// `construction_build_days` turns it back into the site's days).
    float build_duration_ticks = 0.0f;

    /// BL-436: how a deposit's richness converts into an extraction RATE
    /// multiplier. Extraction only; ignored for every other building type.
    ///
    /// `base_rate` above has always documented itself as "units/tick AT RICHNESS
    /// 1", but `tile_component::resource_deposit` is generated as a quantity —
    /// measured mean 53.3, max 72,321 — and was fed in raw. A mine therefore ran
    /// at ~1067 units/tick against a processor's flat 8: a 133:1 structural gap
    /// that no price or wage could offset, and the reason refining could not pay.
    ///
    /// The fix restores the documented contract rather than inventing a new one.
    /// Richness is divided by `richness_reference` and clamped to
    /// [`richness_min`, `richness_max`], so a typical deposit lands near 1.0 and
    /// a mine runs at roughly its authored base_rate.
    ///
    /// The DESIGN statement behind the clamp: richness should decide how LONG a
    /// deposit lasts, not how fast you can pull it out. Reserve still scales with
    /// raw richness (`resource_remaining`, seeded at generation), so a rich tile
    /// is still worth far more over its life — it simply cannot also run a
    /// thousand times faster. A reference of 0 disables the conversion entirely
    /// and restores the raw pre-BL-436 behaviour.
    float richness_reference = 0.0f;
    float richness_min       = 0.25f;
    float richness_max       = 2.0f;

    /// BL-433: the product this building type belongs to. Authored as
    /// `era = "..."` in economy.lua; absent means `any`. Unlike recipes, a
    /// building type is addressed by its enum value rather than by position, so
    /// gating it needs no mask — `recipe_registry::building_available` reads
    /// this directly.
    era_band era = era_band::any;

    /// BL-615: this type's stratum placement gate (components.hpp holds the
    /// struct and its contract; POPULATION.md § Strata gate buildings the
    /// design). Authored per building in scripts/economy.lua
    /// (`requires_centre` / `min_centre_scale` / `centre_proximity_radius`);
    /// the default gates nothing, so an unauthored type — and every
    /// hand-built harness registry — places exactly as before.
    placement_gate gate = {};
};

/// Convert a raw deposit richness into the extraction RATE multiplier, per the
/// contract on `building_economics::richness_reference`. A free function rather
/// than a member so every preview path — building_profit's expected-output
/// estimate, the AI scorer's candidate valuation — applies exactly the same
/// conversion as the live tick. A preview that disagreed with the tick would
/// have the AI and the Build door pricing a site the economy will not deliver.
inline float richness_rate_scalar(const building_economics& e, float richness)
{
    if (e.richness_reference <= 0.0f)
        return richness; // conversion disabled: raw, pre-BL-436 behaviour
    const float s = richness / e.richness_reference;
    return (s < e.richness_min) ? e.richness_min
         : (s > e.richness_max) ? e.richness_max
                                : s;
}

// ---------------------------------------------------------------------------
// BL-641 — building upkeep in goods
// ---------------------------------------------------------------------------
//
// A unit pays upkeep in credits AND a goods vector (`unit_upkeep_params`); a
// building paid credits only. That asymmetry was an omission, not a design, and
// it is the largest single reason the goods roster has more producers than
// consumers — nothing in the world consumed on a scale that GROWS with the
// world. Closing it makes every firm a consumer, so demand scales with how much
// industry exists rather than with a weight somebody has to maintain
// (docs/economy/MARKETS.md § Demand channels, the Industry channel; the design
// is FINANCE.md § Upkeep is credits AND goods — for buildings too).
//
// The shape is NOT new. It is § Standing-force upkeep's, applied to the other
// kind of asset: a per-type goods vector drawn from the owner's pool on the
// asset's own body, in a fixed order, with an unmet draw WEAKENING the asset by
// the same subtraction rather than destroying it.
//
// WHY THE RATES LIVE HERE AND NOT IN `building_economics`. The credit half
// (maintenance, base_wage) is per-type and nothing else; the goods half is per
// type AND per era band, because an ancient workshop runs on tools and planks
// while an industrial one runs on machinery and computers. One table keyed by
// both, plus the one decay curve that governs every type, reads as one feature
// rather than as a field scattered across nine building entries.

/// Per-tick building upkeep rates, authored in scripts/economy.lua under
/// `economy.building_upkeep`. Reached through `recipe_registry::building_upkeep()`.
///
/// EVERY RATE DEFAULTS TO ZERO, and that is the BL-454 precedent restated: the
/// shape lands INERT. With the goods table at zero no pool is touched (not even
/// created), no draw can go unmet, and no building's supply factor ever moves —
/// so the economy is bit-identical to the pre-BL-641 build and turning the sink
/// on is a DATA change rather than a code change. A zero entry is skipped
/// exactly as an absent one is.
struct building_upkeep_params
{
    /// Goods drawn per COMPLETED, non-decommissioned building per tick, keyed
    /// [building_type][era_band] and resource-indexed. Authored as ordinary
    /// `{resource_name = qty}` tables so naming a good is a one-line economy.lua
    /// change and never a code change.
    ///
    /// THE BAND RULE, and it is `era_permits` restated for a vector: a basket
    /// authored under `any` applies in every campaign, a basket authored under a
    /// band applies only in that band, and a building's draw is the SUM of the
    /// baskets that apply. That lets a line common to both arcs be authored once
    /// while a band-specific line stays band-specific. See `building_upkeep_goods`.
    std::array<std::array<std::array<float, resource_count>, era_band_count>,
               building_type_count> goods = {};

    /// The ONE decay subtraction, per-mille of supply factor per tick, applied
    /// when a building's draw goes unmet. Deliberately the same quantity and the
    /// same rule as `unit_upkeep_params::supply_decay_permille` — a building has
    /// only the ONE trigger (a unit's out-of-reach trigger has no building
    /// counterpart; a building cannot march out of supply).
    int supply_decay_permille = 0;

    /// Regained per tick while the draw is met (or while there is nothing to
    /// draw). Ceilinged at 1000 (fully supplied).
    int supply_recovery_permille = 0;
    /// BL-746 (Ben, 2026-09-02, ruling NR-782 (a)): the FLOOR an unmet draw can
    /// decay the factor to. "The lights go dim, not out" — PRODUCTION.md § A
    /// shortfall scales output — was a rule the decay did not honour: at floor 0
    /// a building whose draw is never met is dark exactly 1000/decay ticks in,
    /// and in the industrial band that was every building the power grid could
    /// not reach, at tick 20, in one tick. 0 keeps the old behaviour (every
    /// hand-built harness registry); the authored value is economy.lua's.
    int supply_floor_permille = 0;
};

/// Resolve @p bt's upkeep basket for a campaign running in band @p campaign,
/// per the band rule on `building_upkeep_params::goods`. A building type outside
/// the table resolves to an all-zero basket rather than failing — an unknown
/// type is a data problem, not a reason to make a building free.
///
/// Free function, not a member, so every reader — the live pass, a harness, the
/// census — composes the bands identically. `any` as the CAMPAIGN band (the
/// unset default every hand-built harness registry carries) draws the `any`
/// basket alone, never the union of both arcs: a registry that was never told
/// which era it is in must not be handed an ancient workshop's tools AND an
/// industrial one's computers.
inline std::array<float, resource_count>
building_upkeep_goods(const building_upkeep_params& p, building_type bt, era_band campaign)
{
    std::array<float, resource_count> out{};
    const std::size_t bi = static_cast<std::size_t>(bt);
    if (bi >= building_type_count)
        return out;
    const auto& per_band = p.goods[bi];
    const auto& base     = per_band[static_cast<std::size_t>(era_band::any)];
    for (std::size_t r = 0; r < resource_count; ++r)
        out[r] = base[r];
    if (campaign != era_band::any)
    {
        const auto& banded = per_band[static_cast<std::size_t>(campaign)];
        for (std::size_t r = 0; r < resource_count; ++r)
            out[r] += banded[r];
    }
    return out;
}

/// BL-365 population-growth-gate tunables, authored in scripts/economy.lua under
/// `economy.population_growth`. Read only by the population-growth step in
/// run_economy_step (economy_system.cpp). BL-1163 (play villages decline)
/// retired the gate's own `demand_basket`: the growth basket IS the household
/// basket a centre bids (`population_demand_basket()`, read through
/// `population_met_ratio`), so there is no second list — only the threshold.
///
/// POPULATION_GROWTH_RATE (Ben, 2026-11-10; POPULATION.md § Growth, decline and
/// razing, "Growth is a rate, anchored on Earth's history"): growth is an annual
/// RATE, a quarter of it a tick. base(q) = base_rate_raw + (base_rate_qualified -
/// base_rate_raw) x q, multiplied by (1 + consumer_bonus x upper-rung fill);
/// below either floor the centre declines at decline_rate a year. Defaults match
/// scripts/economy.lua; the loader refuses an out-of-range value, never clamps.
struct growth_params
{
    /// The STAPLES floor: the shared tranche's fill a centre needs to grow
    /// (the name predates the split; it gated the whole basket before it).
    float growth_met_threshold = 0.50f;
    float base_rate_raw        = 0.030f; ///< annual base at qualification 0.
    float base_rate_qualified  = 0.003f; ///< annual base at qualification 1.
    float consumer_bonus       = 0.50f;  ///< base x (1 + this x upper-rung fill).
    float decline_rate         = 0.016f; ///< annual decline below either floor.
};

/// BL-617 (population migration) tunables, authored in scripts/economy.lua
/// under `economy.migration` (docs/economy/POPULATION.md § Migration). Read
/// only by run_population_migration (economy_system.cpp). First-cut-then-tune
/// (the NR-600 idiom): the SHAPE — a per-tick permille flow from low- toward
/// high-attractiveness centres, stance-gated between nations, carrying
/// qualification — is the design; every number here is a tuning dial.
///
/// The defaults reproduce the shipped Lua values, so a harness that hand-builds
/// a registry gets live-shaped flows without Lua.
struct migration_params
{
    /// Share (thousandths) of a below-mean centre's heads that seeks to move
    /// each tick (a month). Fractional since BL-1642 (a third of the quarter's 10);
    /// the flow arithmetic stays integer-exact - the rate is read in millionths
    /// (llround(rate x 1000)) - so heads are conserved head-for-head. [0, 1000];
    /// loader rejects outside.
    float rate_permille = 10.0f / 3.0f;

    /// Throttle (thousandths) on a flow between two NEUTRAL nations — neither
    /// friends nor hostile in the stance store. Friendly pairs pass at 1000,
    /// hostile pairs at 0, same-nation moves ungated. [0, 1000].
    int neutral_gate_permille = 250;

    /// Credits→attractiveness conversion on the clearing-wage signal:
    /// attractiveness = habitability + wage_weight × clearing_wage(nation, body).
    /// Finite, >= 0; loader rejects otherwise.
    float wage_weight = 0.02f;

    /// Brain-drain selectivity: migrants carry min(1, origin qualification ×
    /// this) as their own qualified share — movers skew qualified, so
    /// emigration debits the origin nation's FRACTION, not just its headcount.
    /// >= 1 (loader-enforced): below 1 would make emigration RAISE the origin's
    /// fraction, inverting the design.
    float qualified_selectivity = 1.5f;
};

/// BL-442 price-band tunables, authored in scripts/economy.lua under
/// `economy.price_band`. THE single authority for how far a market price may
/// travel from its rarity-derived `base_price`: the clamp `resolve_price`
/// (market_clearing.cpp) applies to every market price each tick, and the
/// identical clamp the BL-181 workforce auto-solver applies to its forward price
/// estimate (`wf_target_price`, economy_system.cpp) so the solver prices a
/// candidate against the same band the market will actually clear it in.
///
/// Both sites used to hold their own `constexpr` copy, hand-synchronised — the
/// second literally commented "mirror market_clearing.cpp price band". That is
/// what this struct removes: the band is authored once, in data, and both sites
/// read it off the registry. `tools/verify/price_band_harness.cpp` is the guard
/// that they cannot drift apart again.
///
/// The defaults reproduce the pre-BL-442 hard-coded band exactly, so a harness
/// that hand-builds a registry and never authors this table is unchanged. See
/// docs/economy/MARKETS.md § The price band.
struct price_band_params
{
    float floor_mult = 0.25f; ///< Lowest a price may fall: 0.25x base_price.
    float ceil_mult  = 4.0f;  ///< Highest a price may rise: 4x base_price.

    /// BL-654 — the BUYER'S RESERVATION CEILING, x base_price. "Go without
    /// rather than buy above this."
    ///
    /// It lives in THIS family and not in upkeep (Ben, 2026-08-26) because it
    /// is a statement about what a good is worth PAYING, not about who is
    /// buying: one number per world, read by every goods draw, exactly as
    /// `floor_mult`/`ceil_mult` are read by every price resolution.
    ///
    /// It is the exact mirror of `sell_order::floor_price`, the seller's
    /// reservation (BL-386): both sides may decline a trade, neither may
    /// dictate one. A short pool bids its shortfall onto the market while the
    /// good prices at or below `reservation_mult x base_price`, and declines to
    /// bid at all above it — the shortfall then stands and the existing
    /// shortfall rule weakens the building or unit, which is an outcome the
    /// design already knows how to express.
    ///
    /// ZERO MEANS THE DRAW NEVER BUYS, which is the pre-BL-654 pool-only
    /// behaviour exactly — and it is the DEFAULT, so a harness that hand-builds
    /// a registry and never authors this table is byte-identical. A resource
    /// with `base_price <= 0` is unbuyable for the same arithmetic reason (its
    /// ceiling is 0 and no price clears it), which is `run_construction`'s own
    /// "unpriced == unbuyable" reading rather than a second rule.
    ///
    /// Bounded above by `ceil_mult` in practice, and meaningfully BELOW it: a
    /// resource pegged at `ceil_mult` is a generation-calibration signal
    /// (MARKETS.md § Price resolution), not a legitimate purchase, so a
    /// reservation equal to the ceiling would decline nothing and the rule
    /// would be inert. See docs/economy/MARKETS.md § Settled: a short pool BUYS.
    float reservation_mult = 0.0f;

    /// The unit price of an import, x base_price (MARKETS.md § An empty shelf
    /// imports). It was the fair-price ceiling's multiple; the ceiling is retired
    /// (Ben, 2026-12-11) and an import keeps the price it had. 0 falls back to
    /// `ceil_mult`.
    float import_mult = 0.0f;

    /// BL-1921: does the HOME WORLD keep the import rule too (import_rule.hpp: a body
    /// imports only what it makes)? Every other body always does. False: home
    /// imports freely (Ben, 2026-12-16, NR-1431), because no home building makes the stone
    /// and timber its upkeep and construction draw.
    bool imports_need_a_maker_at_home = false;

    /// BL-1172 — HOW MUCH OF THE SHELF IS SUPPLY, in ticks of demand
    /// (MARKETS.md § Price resolution, Ben 2026-10-03: "the shelf's share of
    /// supply is at most what the market's demand would take off it within k
    /// ticks, min(inventory, k x demand)"); BL-1209 (Ben, 2026-10-07) widens
    /// the cap to k x (demand + the want the ceiling silenced). Read by
    /// `pricing_supply` (market_clearing.hpp) for both callers of the price law.
    ///
    /// ZERO (or below) MEANS THE SHELF IS NOT SUPPLY — listings only, the price
    /// law before the ruling — and it is the default, so a hand-built registry
    /// keeps the law it was written against.
    float shelf_supply_ticks = 0.0f;

    /// THE SHELVES OPEN DEEP (Ben, 2026-12-22; MARKETS.md § The shelf economy): what every
    /// good on every market's shelf is multiplied by as the settle ends. 1 leaves them as
    /// the settle did, and is the default. Finite, >= 1.
    float handoff_shelf_mult = 1.0f;
};

/// BL-1266 — TRADE'S AUTHORED DATA (economy.trade in scripts/economy.lua;
/// docs/economy/TRADE.md). Every field defaults to the inert value: no building
/// makes points and no good has capacity, so a hand-built harness registry ships
/// nothing by trade.
struct trade_params
{
    /// TRADE.md § Trade capacity: the units of each good ONE trade point moves
    /// per tick, authored per resource (Ben, 2026-10-10). 0 = trade moves none
    /// of it. Proposed by measurement, approved by Ben (BL-1270).
    std::array<float, resource_count> capacity{};
    /// TRADE.md § The Marketplace: trade points a Marketplace makes
    /// per tick per unit of effective workforce — its staffed rate, as a
    /// processor's `base_rate` is its output per unit of effective workforce.
    float marketplace_points = 0.0f;
    /// Trade points a completed Port makes per tick (Ben, 2026-10-10: "Ports
    /// make trade points too", at a lower rate). Flat: a Port staffs at zero.
    float port_points = 0.0f;
    /// LOGISTICS.md § A shipment draws points again, "Points are drawn by value" (Ben,
    /// 2026-11-07, BL-1549): the authored base value one Logistic Point carries. A
    /// shipment's draw is its cargo's base value over this. 0 = the per-unit rule (one
    /// point a unit), which a world authoring no figure keeps.
    float lp_value_per_point = 0.0f;
};

/// BL-708 — what makes a good a GRID GOOD, as authored data.
///
/// `power` is the roster's first good whose MOVEMENT and MARKET are separate
/// questions (docs/economy/PRODUCTION.md § Power; docs/economy/LOGISTICS.md
/// § 3a). It has a price and it clears like any other good — that half needs no
/// new machinery at all, which is the design's whole claim. What is new is two
/// properties, and they are carried HERE, per resource, rather than as a branch
/// on `resource_type::power` in the four places that read them. A branch would
/// make "is this power?" a question logic asks; a table makes it a fact the data
/// states, which is the difference between a rule and a special case.
///
/// EVERY FIELD DEFAULTS TO THE INERT VALUE — `is_grid` all false, every ceiling
/// zero — so a harness that hand-builds a registry and never authors
/// `economy.grid_goods` behaves exactly as it did before this struct existed,
/// the same tolerance `price_band_params::reservation_mult = 0` carries.
struct grid_goods_params
{
    /// True for a good transmitted on the ROAD NETWORK rather than carried by a
    /// convoy. Two consequences, and they are the two the design names:
    ///
    ///   * NEVER CARGO. `price_convoy_leg` refuses a leg for a grid good, so
    ///     neither auto-dispatch nor the player's/rival's `dispatch_convoy` verb
    ///     can ship it — one refusal at the one shared seam, not three.
    ///   * CONNECTION-GATED. It only moves to or from a tile the network
    ///     reaches, and connectivity is `tile_reach_cost` read as a BOOLEAN:
    ///     finite means connected, infinity means not. That is the multi-source
    ///     Dijkstra § 3 already computes — no second graph and no second field,
    ///     which is LOGISTICS.md § 3a's own reduction of the problem.
    ///
    /// Latency is deliberately absent from this struct: it is a flat one tick
    /// regardless of distance, which is the tick the draw already runs on, so
    /// there is nothing to author.
    std::array<bool, resource_count> is_grid = {};

    /// Per-resource stockpile CEILING — the store may not hold more than this.
    /// ZERO MEANS UNCAPPED, which is every other good in the roster and the
    /// reason this lands inert.
    ///
    /// Power's one genuinely novel property against the rest of the roster
    /// (PRODUCTION.md § Power): "a generator running into a full store is
    /// producing nothing anyone will ever buy — a real decision rather than an
    /// accounting detail." Applied where output ACCRUES, so the overflow is
    /// never produced rather than produced and then deleted; a corp that has
    /// filled its store has to find a buyer, sell down, or throttle.
    ///
    /// Deliberately per (corp, body) — the grain the pool itself is held at —
    /// rather than per building, so it is a statement about a corp's storage on
    /// a body, not about any one generator's tank.
    std::array<float, resource_count> stockpile_ceiling = {};

    /// Is @p r transmitted on the network rather than carried? Bounds-checked so
    /// every reader can pass a raw index without repeating the guard.
    bool grid(std::size_t r) const
    {
        return (r < resource_count) && is_grid[r];
    }

    /// @p r's stockpile ceiling, or 0 for "uncapped". Bounds-checked, as above.
    float ceiling(std::size_t r) const
    {
        return (r < resource_count) ? stockpile_ceiling[r] : 0.0f;
    }

    /// Does ANY resource carry a grid rule? The zero-cost early out every
    /// per-tick reader takes first, so a world that authors no grid good pays
    /// one bool for the whole feature rather than a per-resource test per draw.
    bool any() const
    {
        for (std::size_t r = 0; r < resource_count; ++r)
            if (is_grid[r] || stockpile_ceiling[r] > 0.0f)
                return true;
        return false;
    }
};

/// BL-263 spontaneous-market-emergence tunables, authored in scripts/economy.lua
/// under `economy.market_emergence`: the opening prices of a newly-spawned outpost
/// market (maybe_spawn_market), by distance from the home body (world::home_body),
/// the only body with a market at world generation. Nothing of the home body's WANT
/// is carried out to an outpost (BL-1921, Ben 2026-12-15). See docs/economy/MARKETS.md § Spontaneous market
/// emergence.
struct market_emergence_params
{
    /// Opening-price markup per AU of distance from the home body: a spawned
    /// market's base_price[r] = home_market.base_price[r] * (1 + price_distance_gain
    /// * distance_au) — haul cost makes goods dearer the further they must travel,
    /// mirroring BL-191's endemic-good distance pricing but keyed to a real
    /// per-resource base price rather than a flat source price.
    float price_distance_gain = 0.08f;
};

/// BL-368 population-demand model tunables, authored in scripts/economy.lua under
/// `economy.population_demand`. Applied at tick time by inject_population_demand:
/// each population centre pulls DEMAND = pcc.scale × basket[r] × elasticity(price)
/// from its catchment market for every resource in the basket — no supply term;
/// population is a pure consumer here. Generalises the BL-190
/// agricultural_produce-only stub into a real per-centre basket across the
/// tradeable set. See docs/economy/MARKETS.md and docs/economy/POPULATION.md
/// for the full model.
struct population_demand_params
{
    /// The SHARED (`any`) tranche: per-scale-point demand weight per resource,
    /// indexed by static_cast<std::size_t>(resource_type). Unlisted resources
    /// get 0. BL-640: this is no longer the whole basket — see `baskets` below,
    /// and read the era-resolved sum through
    /// recipe_registry::population_demand_basket(), which is what the injector
    /// multiplies by.
    std::array<float, resource_count> demand_basket = {};
    /// BL-640 era-banded tranches, in authored order. The registry folds every
    /// row `era_permits` admits onto the shared tranche above; a row the current
    /// band excludes contributes nothing. Authored order, so the fold is a pure
    /// function of the script and not of any container layout.
    std::vector<era_basket> baskets;
    float demand_elasticity = 0.80f; ///< exponent on (base_price / price).
    float elasticity_min    = 0.30f; ///< clamp lo on the elasticity factor.
    float elasticity_max    = 2.50f; ///< clamp hi on the elasticity factor.
    float demand_scale      = 0.3333333f; ///< global population → demand scale, per month (BL-1642: a third of the quarter's 1.0).
};

/// BL-340/BL-365 background-industrial-demand tunables, authored in
/// scripts/economy.lua under `economy.background_demand`. A world-scale pull
/// (not per-centre, unlike population_demand_params above) representing the
/// aggregate offstage economy's appetite for mid-chain processing goods —
/// silicon, refined_copper, ree_alloy, machinery, alloys, computers.
/// Deliberately excludes spacecraft_components: BL-340's design keeps the
/// militia's procurement contracts as that good's only buyer. Applied at tick
/// time by inject_background_demand (market_clearing.cpp), called from
/// clear_markets alongside inject_population_demand. Same price-elastic shape;
/// scaled per market by that market's body's total population scale.
struct background_demand_params
{
    /// The SHARED (`any`) tranche: per-population-scale-point demand weight per
    /// resource, indexed by static_cast<std::size_t>(resource_type). Unlisted
    /// resources get 0. BL-640: read the era-resolved sum through
    /// recipe_registry::background_demand_basket().
    std::array<float, resource_count> demand_basket = {};
    /// BL-640 era-banded tranches, in authored order — same fold, same mask as
    /// population_demand_params::baskets. All six of this stopgap's goods are
    /// industrial, so today every row here is banded `industrial` and an ancient
    /// campaign draws nothing from this pass. BANDED, NOT DELETED: the pass is
    /// still the stand-in for the Industry channel until BL-641 lands.
    std::vector<era_basket> baskets;
    float demand_elasticity = 0.80f; ///< exponent on (base_price / price).
    float elasticity_min    = 0.30f; ///< clamp lo on the elasticity factor.
    float elasticity_max    = 2.50f; ///< clamp hi on the elasticity factor.
    float demand_scale      = 0.3333333f; ///< global scale → demand scale, per month (BL-1642: a third of the quarter's 1.0).
    /// BL-1217 lever D: authored TRUE in scripts/economy.lua; false here (the
    /// pre-lever behaviour, for hand-built registries): when true the background basket DRAWS its bid
    /// off the market's shelf after the households' draw (draw_background_basket).
    bool  consumes          = false;
};

/// BL-647 endemic-luxury-demand tunables, authored in scripts/economy.lua under
/// `economy.endemic_demand`. The Endemic trade channel (MARKETS.md § Demand
/// channels): a household pull for the endemic luxury goods (tobacco, spices,
/// coffee, furs) that scales with a nation's WEALTH rather than its headcount,
/// flavoured per (nation, good) by a seeded, campaign-fixed preference weight —
/// so different nations crave different luxuries and the trade route is
/// directional by construction. Applied at tick time by inject_endemic_demand
/// (market_clearing.cpp), called from clear_markets alongside the population and
/// background injectors. Same price-elastic shape as both siblings — deliberately
/// not a second elasticity model.
struct endemic_demand_params
{
    /// The SHARED (`any`) tranche: per-credit-of-national-wealth demand weight
    /// per resource (see wealth_scale for the units), indexed by
    /// static_cast<std::size_t>(resource_type). Unlisted resources get 0.
    /// Luxuries are DEPOSITS — band-independent by construction, like
    /// agricultural_produce and water in the population basket's shared tranche
    /// — so the authored basket lives here; the era rows below exist for
    /// symmetry with the two sibling params and for any future banded luxury.
    /// Read the era-resolved sum through
    /// recipe_registry::endemic_demand_basket().
    std::array<float, resource_count> demand_basket = {};
    /// Era-banded tranches, same fold, same mask as
    /// population_demand_params::baskets (BL-640's mechanism, reused).
    std::vector<era_basket> baskets;
    float demand_elasticity = 0.80f; ///< exponent on (base_price / price).
    float elasticity_min    = 0.30f; ///< clamp lo on the elasticity factor.
    float elasticity_max    = 2.50f; ///< clamp hi on the elasticity factor.
    /// Credits of national wealth → demand units, multiplied by the basket
    /// weight: demand[r] = wealth_share × wealth_scale × basket[r] × pref ×
    /// elastic. DEFAULTS OFF (0.0) so a hand-built harness registry — and every
    /// pre-BL-647 golden — injects nothing; scripts/economy.lua authors the
    /// real value (the building_upkeep zero-default precedent).
    float wealth_scale = 0.0f;
    /// Half-width of the per-(nation, good) preference band around 1.0:
    /// pref ∈ [1 − spread, 1 + spread), mean 1 regardless of spread, so tuning
    /// asymmetry never moves the channel's total. 0 = every nation craves
    /// identically; 1 = a nation may ignore a luxury entirely or want double.
    float preference_spread = 0.0f;
};

/// BL-095 construction-gate tunables, authored in scripts/economy.lua under
/// `economy.construction`. Read by run_economy_step's construction step, which
/// paces each build against the local market's recent supply of its materials.
struct construction_params
{
    float max_stretch = 10.0f; ///< longest a material-starved build stretches to (×base duration); below 1/max_stretch it pauses.

    /// THE OPENING COST CURVE (Ben, 2026-11-05; PRODUCTION.md § What construction costs at
    /// the opening): what a live build pays against the authored rows. A building's authored
    /// `build_cost` stays its book value and what a founding is priced at; `material_cost_mult`
    /// is applied to every material row as it loads, so `resource_build_cost_for` is what a
    /// live site draws (`authored_build_cost_for` keeps the row as authored). 1 in an unloaded
    /// registry (a harness's hand-built economics).
    float credit_cost_mult   = 1.0f;
    float material_cost_mult = 1.0f;

    /// BL-323 S2: furthest a new building may sit from its nearest supply anchor,
    /// in `logistics.hpp`'s weighted cost units. Negative disables the rule.
    ///
    /// DEFAULTS OFF, unlike its siblings above, and deliberately: reach is only
    /// meaningful against a GENERATED world, where cities exist to anchor supply.
    /// A hand-built harness world has no population centres, so every tile on it
    /// is infinitely far from an anchor and the rule would refuse every placement
    /// — turning a construction test into a reach test by accident. scripts/
    /// economy.lua authors the real value (24.0), so the shipped game enforces it;
    /// a harness that wants the rule passes a budget explicitly, as
    /// tools/verify/logistics_reach_harness.cpp does.
    float max_logistics_reach = -1.0f;

    // BL-323 S3 — build time depends on the site, not just the type. Three
    // multipliers on the base build_duration_ticks, applied once at placement
    // (construct_building): landform reuses logistics.hpp's own cost function
    // (no second terrain table); reach and stack are new knobs below.

    /// Extra time at the FURTHEST placeable reach (max_logistics_reach), as a
    /// fraction of base duration — linear from 0 at reach 0 to this at reach ==
    /// max_logistics_reach. E.g. 1.0 means a site right at the budget's edge
    /// takes 2x base; a site at an anchor takes 1x. Ignored (treated as 0) when
    /// max_logistics_reach is disabled (< 0), since there is then no scale to
    /// normalise against.
    float site_time_reach_scale = 1.0f;

    /// Per-existing-building discount on a tile that already carries a site of
    /// the SAME building type — an established stack builds faster, one less
    /// multiplier step per prior building. E.g. 0.15 means the second building
    /// on a tile takes 0.85x, the third 0.70x, floored at site_time_stack_min.
    float site_time_stack_discount = 0.15f;

    /// Floor on the stack discount, so an old, heavily-stacked site never
    /// reaches implausibly-instant (or zero/negative) build time.
    float site_time_stack_min = 0.5f;

    // BL-709's two construction-capacity dials (`capacity_per_build_tick`, the
    // draw a live site made on the construction sector, and
    // `seed_capacity_per_building`, generation's yard provisioning target) are
    // RETIRED with the system (Ben, 2026-10-27, BL-1438 retire construction
    // capacity; PRODUCTION.md § Construction as a rate). A site progresses on
    // its materials and its days alone. The loader refuses either key by name.
};

/// The upgrade tunables (economy.recipe_switch in Lua; the table keeps the name of the
/// method switch it once priced). A METHOD IS A BUILDING (Ben, 2026-12-17; PRODUCTION.md
/// § A method is a building): no building switches its method, so BL-430's switch cost and
/// retool cooldown are retired with the switch.
struct recipe_switch_params
{
    /// UPGRADES ARE BUILDINGS (Ben, 2026-12-17): what an upgrade's building costs over the
    /// building it replaces, credits and materials alike. Always above 1.
    float upgrade_build_mult = 1.5f;

    // BL-434 added a `cross_group_multiplier` here (a steep price tier on a
    // cross-group retool) and it was removed again minutes later in the same
    // session: Ben reconsidered and cross-group switching is now REFUSED
    // outright (recipe_switch_result::cross_group in economy_system.hpp), not
    // priced — see try_switch_recipe's doc comment for the full call. Noted
    // here so a future reader isn't left wondering why a tunable was added and
    // pulled back-to-back rather than assuming it was reverted by accident.
};

/// BL-148/149 logistics-node discount tunables, authored in scripts/economy.lua under
/// the top-level `logistics.node_discount`. A convoy's intra-body haul cost is discounted
/// for each population-centre (BL-148) and inland_logistics_hub (BL-149) tile its A* path
/// crosses, so the world's cities and the player's hubs form a cheap logistics network the
/// player plugs into. See docs/economy/SUPPLY.md (on landing).
struct logistics_node_params
{
    float city_discount_per_scale = 0.04f; ///< discount fraction per population-centre `scale` point (1–5) on the path.
    float hub_discount            = 0.12f; ///< flat discount fraction per inland_logistics_hub tile on the path.
    float discount_cap            = 0.50f; ///< ceiling on the summed node discount (fraction of the haul cost).
};

/// The `military` table of scripts/economy.lua. Its two research-flavoured rates
/// are gone: `military_points_per_base_tick` with its field (BL-455, 2026-08-17)
/// and `science_per_research_institute_tick` with `corporation_component::science`
/// (BL-1273, NR-1023 — institutes feed the nation's research pool now, at
/// `research_params::rp_per_institute`). The struct keeps its name because
/// BL-394's hire costs live in it.
struct military_capability_params
{
    /// BL-394: hire_unit's credit cost, debited from the corp's balance at
    /// apply time — cost = hire_base_cost + hire_cost_per_power × the roster
    /// row's power_mod. The base is a FLOOR: row 0's gate is all-zero, so the
    /// resource debit alone made the cheapest rows free and hiring unbounded
    /// for any seam caller. Defaults match economy.lua so a hand-built harness
    /// registry charges hires sensibly without Lua.
    float hire_base_cost      = 40.0f;
    float hire_cost_per_power = 0.5f;

    /// BL-454: standing-force UPKEEP — what it costs to KEEP a unit, as opposed
    /// to `hire_*` above, which is what it costs to raise one. Authored under
    /// `economy.military.unit_upkeep`; see unit_upkeep_params (unit_roster.hpp)
    /// for the field-by-field contract and for why every rate defaults to zero.
    /// BL-394's own comment flagged upkeep as "deliberately absent" and pointed
    /// at the contract loop; this is where it actually landed.
    unit_upkeep_params upkeep = {};

    /// UNITS MARCH BY THE DAY, AT THEIR CLASS'S SPEED (Ben, 2026-10-28; MILITARY.md
    /// § Marching; BL-1445 move by days). The DAYS a unit takes to cross one plains
    /// tile (traversal cost 1.0), keyed by its LAND CLASS (`land_class_for`, indexed
    /// by `land_class`): terrain multiplies them by the hop's traversal cost and a
    /// road divides them by its own discount (`edge_traversal_cost`, the one hop
    /// price). Authored under `economy.military.march_days_per_tile`. Read for every
    /// row that DECLARES a land class (every modern row); 0 = cannot march (`none`).
    std::array<float, land_class_count> march_days_per_land_class = {};

    /// The same, for a PRE-MODERN row (an Era -1 row, declaring no land class), keyed
    /// by its `unit_class` (`cls`). Authored under
    /// `economy.military.march_days_per_tile_by_cls`; 0 = cannot march (naval: a sea
    /// unit moves under § The campaign force model's Sea, not this land table). A
    /// composite unit (BL-472, not built here) reads its SLOWEST member's entry.
    std::array<float, unit_class_count> march_days_per_cls = {};

    /// BL-1452 (carried supplies; MILITARY.md § Carried supplies): the daily drain
    /// rates of a unit's food, ammunition and equipment, per-mille of a full stock.
    /// Authored under `economy.military.carried_supplies`; the defaults are the
    /// authored values. Each must be an integer in [0, 1000] (the loader rejects
    /// anything else, and any unknown key).
    carried_supply_params supplies = {};

    /// TERRAIN AND THE CLASSES (Ben, 2026-10-29; MILITARY.md § Terrain and the classes;
    /// BL-1455). A row per (land class, terrain) - move, blocked unless roaded, dismount,
    /// fight, wear, stealth - plus the open-ground stealth rule. Authored under
    /// `economy.military.terrain_class` and `economy.military.terrain_open_ground_stealth`;
    /// read through `terrain_class_effects` (terrain_class.hpp), never cell by cell.
    /// Absent = every cell neutral = ground treats every class alike.
    terrain_class_params terrain = {};

    // RETIRED (BL-1352): `active_lp_per_anchor_tick`, the per-anchor rate of the
    // second Logistic Point system. A march now draws the HOST NATION's pool —
    // made by hubs, stations and ports, consumed by production, claimed first by
    // the march (logistic_points.hpp) — so there is no second rate to author. The
    // exchange: one point admits one unit of traversal cost (a plains tile is 1.0),
    // whatever the class's speed — speed decides how many DAYS a tile takes, never
    // how many points it costs (BL-1445).

    /// BL-596: credits charged per (active-LP-unit x head) an active march
    /// draws — "it should cost actual money to resolve LP usage... moving
    /// units" (Ben, 2026-08-22). LP stays the CAP (rule 1: "LP is a cap, not
    /// a price"); this is the separate price. First-cut derivation against
    /// `logistics.base_cost_per_unit_distance.land` in scripts/economy.lua —
    /// see that file's comment. Authored under
    /// `economy.military.active_lp_credit_per_unit_distance`.
    float active_lp_credit_per_unit_distance = 0.0f;

    /// BL-1449 (MILITARY.md § Air): the six air classes and the air rules' dials,
    /// authored under `economy.military.air`. Defaults equal the Lua values.
    air_params air = default_air_params();

    /// BL-1430 (MILITARY.md § Sea): the sea theatre's numbers, authored under
    /// `economy.military.sea`. Defaults equal the Lua values.
    sea_params sea = default_sea_params();

    /// BL-1868 (MARKETS.md § The one held stock): the Strategic Headquarters' default
    /// intake and opening stock, authored under `economy.military.shq`. Defaults equal
    /// the Lua values.
    shq_params shq = {};

    /// BL-1431 (MILITARY.md § Missiles): the missile kinds, interceptors and the rival
    /// strike dials. C++ defaults only; Lua authoring is owed (missile_params.hpp).
    missile_params missile = default_missile_params();
    /// BL-1643 (MILITARY.md § Artillery fires shells): artillery's range and bombardment.
    /// C++ defaults only, as the missiles' (artillery_params.hpp).
    artillery_params artillery{};

    /// BL-1453 (MILITARY.md § Recon): the rates a battle's recon points are built
    /// from, authored under `economy.military.recon`. Defaults equal the Lua values.
    land_recon_params recon = {};

    /// BL-1463 (MILITARY.md § Recruits): what a military base and an airbase make a
    /// quarter, and the Logistic Points one refilled recruit costs. Authored under
    /// `economy.military.recruits`. Defaults equal the Lua values.
    recruit_params recruits = {};
};

/// BL-350 procurement/contract tunables, authored in scripts/economy.lua under the top-level
/// `procurement` table.
struct procurement_params
{
    /// Fraction of the contract's total price (quantity x unit_price) debited at
    /// accept_quote; the remainder is drawn evenly across lead_time_ticks. First
    /// cut 0.25 — see BL-350's Q1 (both alternatives, on-delivery-only and
    /// on-order-only, fail concretely; the design's own reasoning is in the item).
    float deposit_fraction = 0.25f;

    /// Base lead time, ticks — multiplied by ceil(quantity / supplier_throughput)
    /// to get the quote's lead_time_ticks.
    float base_lead_ticks = 6.0f; // months: the two quarters (BL-1642)

    /// (buyer, supplier) reputation floor below which request_quote declines
    /// outright (BL-350 Q2's fourth condition). Reputation starts at 0 for an
    /// unseen pair, so a floor at or below 0 never gates a first-ever quote.
    float reputation_floor = -5.0f;

    /// Reputation delta on a contract's completion (+) / cancellation (-).
    float reputation_on_complete = 1.0f;
    float reputation_on_cancel   = -2.0f;

    // --- BL-392: a commitment has to BUY something --------------------------
    // Before this, unit_price was spot and the goods liquidated at spot, so a
    // measured 20-unit iron round trip settled at -0.14 credits: break-even
    // minus friction, by construction, and a rational agent never contracts.
    // The discount is what the buyer gets for committing volume ahead of time;
    // the freight is what the distance costs. Both are data.

    /// Ceiling on the commitment discount off spot, as a fraction. The realised
    /// discount is `max * q / (q + half_quantity)` — asymptotic, so no order can
    /// drive the price to zero however large it is.
    float volume_discount_max = 0.15f;

    /// Order quantity at which HALF the ceiling discount is reached. Larger =
    /// the discount is reserved for bigger commitments.
    float volume_discount_half_quantity = 100.0f;

    /// Carriage when the goods land on a body other than the one the supplier
    /// fulfils from, as a fraction of the order's pre-discount goods value.
    /// Paid TO THE SUPPLIER, who arranges the shipping — a transfer, not a burn.
    /// Below `volume_discount_max`, so a volume order still beats spot after
    /// carriage; a same-body delivery pays nothing.
    float offbody_freight_fraction = 0.05f;
};

/// BL-628 whole-firm acquisition tunables, authored in scripts/economy.lua under
/// the top-level `acquisition` table. One number today, and a table rather than a
/// loose float because the acquisition market is the kind of thing that grows a
/// second term (a control premium, a minimum-filings gate) the moment it is
/// played with.
struct acquisition_params
{
    /// `k_acquisition_multiple` — how many quarters of trailing earnings the
    /// profit term is worth (FINANCE.md § Whole-firm acquisition). One economy
    /// tick is one quarter, so 8 is TWO YEARS of purchase against the eight
    /// quarters of observation `k_acquisition_trailing_quarters` averages: the
    /// buyer pays two years of what the last two years actually earned. A round,
    /// legible first cut, to be moved by playtest and nothing else — it is
    /// authored precisely so that moving it is a data change.
    ///
    /// The term is SIGNED and unclamped by design: a loss-making firm prices
    /// below its book value, which is the ledger telling the truth about it.
    float multiple = 24.0f; // months of trailing net: two years (BL-1642; was 8 quarters)
};

/// BL-546: THE TWO PROCUREMENT RATES ARE TWO SENTIMENT FACTOR WEIGHTS.
///
/// Reputation stopped being its own store (`world::corp_reputation`) and became
/// the TRUST dimension of sentiment at (buyer, supplier) grain. Nothing about
/// the two rates' MEANING changed with it — a completed contract still raises
/// the axis by `reputation_on_complete`, a cancelled one still lowers it by
/// `reputation_on_cancel`. This function is where that is guaranteed once,
/// rather than restated at each writer: whatever `procurement` authors, the two
/// Trust weights follow it.
///
/// It is also what makes the migration work WITHOUT a Lua edit. `sentiment_params`
/// defaults every weight to zero — BL-545's inertness rule, which must stay true
/// of the substrate itself — so unseeded, a build that had not yet authored
/// `economy.sentiment` would have silently stopped moving reputation at all.
/// `scripts/economy.lua`'s own `sentiment.factors` rows are applied AFTER this
/// (recipe_registry.cpp) and win where they name a row.
///
/// ACCESS IS DELIBERATELY UNTOUCHED. Procurement conduct says nothing about
/// whether the observer would LET the subject operate; that dimension belongs to
/// BL-540, and seeding it here would invent a meaning the rates never had.
///
/// @param sp Sentiment parameters to seed, mutated in place.
/// @param pp The authored procurement rates.
inline void seed_procurement_sentiment(sentiment_params& sp, const procurement_params& pp)
{
    sp.factors[static_cast<std::size_t>(sentiment_factor_kind::contract_completed)].trust =
        pp.reputation_on_complete;
    sp.factors[static_cast<std::size_t>(sentiment_factor_kind::contract_cancelled)].trust =
        pp.reputation_on_cancel;
}

/// Player road-placement cost for a single tier (BL-147 core, BL-172 ladder), authored in
/// scripts/economy.lua under `economy.roads.{track,road,highway}`. A placed road tile costs a
/// flat credit sum plus per-resource materials bought from the local market — the same cost
/// shape as building construction, but paid up front (roads are instant, per-tile, not
/// durative). The registry holds one of these per tier; see `recipe_registry::road_econ(tier)`.
/// See docs/economy/SUPPLY.md / docs/ui/PLANETARY.md.
struct road_economics
{
    float build_cost = 40.0f; ///< flat credit cost of a road tile of this tier.
    /// Per-resource material cost, indexed by static_cast<std::size_t>(resource_type); bought
    /// from the tile's local market at its prevailing price. Zero = no requirement.
    std::array<float, resource_count> resource_build_cost = {};
};

/// Startup-loaded registry of processing recipes and economy constants. Pure
/// data once built; constructed either from Lua (load_from_lua) in the real
/// build or by hand in a headless test harness.
class recipe_registry
{
public:
    /// Populate the registry from scripts/recipes.lua and scripts/economy.lua via
    /// the embedded Lua state (protected calls only).
    ///
    /// @param lua A loaded lua_state.
    /// @throws std::runtime_error on a Lua error or malformed data.
    void load_from_lua(lua_state& lua);

    /// Look up a recipe by its id (index). Returns nullptr for `no_recipe` or any
    /// out-of-range id.
    const recipe* get_recipe(uint16_t id) const
    {
        if (id == no_recipe || id >= m_recipes.size())
            return nullptr;
        return &m_recipes[id];
    }

    /// Recipe id for a recipe name, or `no_recipe` if none matches. Used at
    /// placement to author building_component.recipe from a stable name. Inline
    /// (pure data) so player-construction logic stays headless-buildable without
    /// linking the Lua-bound translation unit.
    uint16_t recipe_id(const std::string& name) const
    {
        for (std::size_t i = 0; i < m_recipes.size(); ++i)
            if (m_recipes[i].name == name)
                return static_cast<uint16_t>(i);
        return no_recipe;
    }

    /// BL-429: the recipe an unconfigured processing facility should default to —
    /// the first recipe the CURRENT ERA allows, as an absolute id.
    ///
    /// This exists because the obvious spelling, `recipe_id("steel")`, became a
    /// trap the moment BL-429 tagged the coal-fired steel route `industrial`: it
    /// still resolves (the storage path is band-independent, by design), so an
    /// ancient campaign would silently seed its processors with a recipe that is
    /// not part of its economy — and nothing would refuse it, since the era gates
    /// browsing and placement, not execution. Callers that want "a sensible
    /// default" must ask for one, not name a recipe and hope.
    ///
    /// Returns `no_recipe` for an empty or fully-masked roster.
    uint16_t default_recipe_id() const
    {
        if (m_allowed.empty())
            return no_recipe;
        return static_cast<uint16_t>(m_allowed.front());
    }

    /// default_recipe_id(), honouring the body's air at @p tile (Ben, 2026-10-09):
    /// the first era-allowed recipe that `recipe_runs_at_tile`. Every path that
    /// seeds a processor's recipe without naming one asks THIS, so no default
    /// can land a route the body cannot run. `no_recipe` if none qualifies.
    uint16_t default_recipe_id_at(const world& w, entity_id tile) const
    {
        for (const std::size_t i : m_allowed)
            if (recipe_runs_at_tile(w, m_recipes[i], tile))
                return static_cast<uint16_t>(i);
        return no_recipe;
    }

    /// BL-434: same contract as default_recipe_id() above, narrowed to one GROUP —
    /// the first era-allowed recipe whose `group` matches. Used by the Build door
    /// to seed a freshly-placed processing_facility with a group's own default
    /// recipe when the caller wants "the Metal Foundry" rather than "a recipe".
    /// Returns `no_recipe` if the group has no era-allowed recipe (should not
    /// happen for an authored group, but a caller passing a stale/typo'd group
    /// name gets a clean no-op rather than an out-of-range id).
    uint16_t default_recipe_id(const std::string& group) const
    {
        for (const std::size_t i : m_allowed)
            if (m_recipes[i].group == group)
                return static_cast<uint16_t>(i);
        return no_recipe;
    }

    /// BL-1867: the extraction method a site storing @p id runs, or nullptr for the root
    /// (Hand, stored as `no_recipe`) and for any id that is no extraction method.
    const recipe* extraction_method(uint16_t id) const
    {
        const recipe* r = get_recipe(id);
        return (r != nullptr && r->extraction && !r->upgrade_of.empty()) ? r : nullptr;
    }
    /// The extraction root's id (Hand), or `no_recipe` in a registry that authors none.
    uint16_t extraction_root_id() const
    {
        for (std::size_t i = 0; i < m_recipes.size(); ++i)
            if (m_recipes[i].extraction && m_recipes[i].upgrade_of.empty())
                return static_cast<uint16_t>(i);
        return no_recipe;
    }
    /// The id a site's stored method reads as for `method_step_between`: its own method,
    /// or the root's id where it stores none.
    uint16_t extraction_method_id(uint16_t stored) const
    {
        return extraction_method(stored) != nullptr ? stored : extraction_root_id();
    }
    /// BL-1867: the extraction methods this era permits, ids in authored order, the root
    /// first. Each still asks `recipe_unlocked`.
    std::vector<uint16_t> extraction_methods() const
    {
        std::vector<uint16_t> out;
        for (std::size_t i = 0; i < m_recipes.size(); ++i)
            if (m_recipes[i].extraction && era_permits(m_era, m_recipes[i].era))
                out.push_back(static_cast<uint16_t>(i));
        return out;
    }

    // --- A METHOD IS A BUILDING (Ben, 2026-12-17; PRODUCTION.md § A method is a building).
    // No building changes its method: each method of a product is a building of its own,
    // chosen when it is built. A method tagged `upgrade_of` is one TIER above the one it
    // names; a product's untagged and variant methods are its first tier.

    /// The method @p id's building is the upgrade of, or `no_recipe` for a first-tier
    /// building. A mine's method is one too (Ben, 2026-12-17): Tooled and Mechanised are
    /// mines one tier above a hand-dug one.
    uint16_t upgrade_base_id(uint16_t id) const
    {
        const recipe* r = get_recipe(id);
        if (r == nullptr || r->upgrade_of.empty())
            return no_recipe;
        return recipe_id(r->upgrade_of);
    }
    /// Is @p id a method a building of @p type is built on, one tier above another? The
    /// question every price and trade-in asks before it scales anything.
    bool is_upgrade_method(building_type type, uint16_t id) const
    {
        const recipe* r = get_recipe(id);
        return r != nullptr && upgrade_base_id(id) != no_recipe
            && (r->extraction ? type == building_type::extraction_site : type == building_type::processing_facility);
    }
    /// 1 for a product's first building, one more for each upgrade above it.
    int building_tier(uint16_t id) const
    {
        int tier = 1;
        for (uint16_t b = upgrade_base_id(id); b != no_recipe && tier <= static_cast<int>(m_recipes.size());
             b = upgrade_base_id(b))
            ++tier;
        return tier;
    }
    /// The first-tier method @p id's chain of upgrades starts from (itself, on tier one).
    uint16_t tier_root_id(uint16_t id) const
    {
        for (std::size_t n = 0; n < m_recipes.size(); ++n)
        {
            const uint16_t b = upgrade_base_id(id);
            if (b == no_recipe)
                break;
            id = b;
        }
        return id;
    }
    /// What @p id's building costs over its product's first: `upgrade_build_mult` a tier.
    float tier_cost_factor(uint16_t id) const
    {
        float f = 1.0f;
        for (int t = building_tier(id); t > 1; --t)
            f *= m_recipe_switch.upgrade_build_mult;
        return f;
    }
    /// Are methods @p a and @p b run by the same building? Only when they are one method of
    /// a works: every method is a building of its own.
    bool same_building(uint16_t a, uint16_t b) const
    {
        const recipe* ra = get_recipe(a);
        return a == b && ra != nullptr && !ra->extraction;
    }
    /// Are @p a and @p b two first-tier methods of one product that one campaign can both run -
    /// a root and its variants, or two roots whose era bands meet? Pure data.
    bool same_tier_siblings(uint16_t a, uint16_t b) const
    {
        const recipe* ra = get_recipe(a);
        const recipe* rb = get_recipe(b);
        if (ra == nullptr || rb == nullptr || a == b || ra->retired || rb->retired || ra->extraction
            || rb->extraction || ra->group != rb->group || !ra->upgrade_of.empty() || !rb->upgrade_of.empty())
            return false;
        const bool tagged = ra->variant_of == rb->name || rb->variant_of == ra->name;
        return tagged || ra->era == era_band::any || rb->era == era_band::any || ra->era == rb->era;
    }
    /// Is a building running @p from the one @p to's building is the upgrade of? Any method
    /// of the tier below counts, a variant as well as the one the tag names.
    bool is_upgrade_of(uint16_t to, uint16_t from) const
    {
        const uint16_t base = upgrade_base_id(to);
        if (base == no_recipe)
            return false;
        if (const recipe* r = get_recipe(to); r != nullptr && r->extraction)
            return extraction_method_id(from) == base; // a hand-dug site stores no method
        return from == base || same_tier_siblings(from, base);
    }
    /// The share of an upgrade's own bill still to pay, per-mille, once the building below it
    /// is traded in: the rest is that building's full cost.
    int trade_in_bill_permille() const
    {
        return 1000 - static_cast<int>(1000.0f / m_recipe_switch.upgrade_build_mult + 0.5f);
    }
    /// What the player calls @p id's building: its authored name ("Bessemer Converter",
    /// "Bloomery Furnace"); else, for a product's plain method, the product's building
    /// (`group`, "Steel Mill"); else its method's display name or name.
    const std::string& building_name(uint16_t id) const
    {
        static const std::string none;
        const recipe* r = get_recipe(id);
        if (r == nullptr)
            return none;
        if (r->display_authored && !r->display_name.empty())
            return r->display_name;
        const bool root = r->upgrade_of.empty() && r->variant_of.empty();
        if (root && !r->group.empty())
            return r->group;
        return r->display_name.empty() ? r->name : r->display_name;
    }

    /// Economy constants for a building type.
    const building_economics& economics(building_type type) const
    {
        return m_building_econ[static_cast<std::size_t>(type)];
    }

    /// BL-590: the material cost for a SPECIFIC named building, falling back
    /// to `economics(type).resource_build_cost` when no override is authored.
    /// `extraction_site` is keyed by its `target_resource`, `processing_facility`
    /// by its recipe id — the same two identities every other per-building
    /// lookup in this codebase already uses (a building's TYPE says what kind
    /// of thing it is; its target/recipe says which named building it is).
    /// No building_type parameter is needed in the override keys themselves:
    /// only `extraction_site` ever carries a target and only
    /// `processing_facility` ever carries a recipe, so the type dispatch below
    /// is unambiguous without one.
    ///
    /// The single lookup every material-cost call site goes through, so a
    /// preview (the Build door's capex, the management view's rate) can never
    /// disagree with the real per-tick draw — the same argument BL-436 makes
    /// about richness, applied here to materials.
    ///
    /// An UPGRADE's building (Ben, 2026-12-17) costs its product's first building's bill,
    /// times `tier_cost_factor`: no row of its own is read.
    std::array<float, resource_count>
    resource_build_cost_for(building_type type, resource_type target, std::uint16_t recipe) const
    {
        if (is_upgrade_method(type, recipe))
            return scaled_row(resource_build_cost_for(type, target, tier_root_id(recipe)), tier_cost_factor(recipe));
        if (type == building_type::extraction_site)
        {
            const auto it = m_extraction_material_overrides.find(target);
            if (it != m_extraction_material_overrides.end())
                return it->second;
        }
        else if (type == building_type::processing_facility)
        {
            const auto it = m_processing_material_overrides.find(recipe);
            if (it != m_processing_material_overrides.end())
                return it->second;
        }
        return economics(type).resource_build_cost;
    }

    /// The row as AUTHORED: what generation prices a founding at and what the settle's sites
    /// draw (PRODUCTION.md § What a building costs and earns). The live row where no
    /// curve is loaded, so a harness's hand-built economics answer one bill.
    std::array<float, resource_count>
    authored_build_cost_for(building_type type, resource_type target, std::uint16_t recipe) const
    {
        if (is_upgrade_method(type, recipe))
            return scaled_row(authored_build_cost_for(type, target, tier_root_id(recipe)), tier_cost_factor(recipe));
        if (!m_has_cost_curve)
            return resource_build_cost_for(type, target, recipe);
        if (type == building_type::extraction_site)
        {
            const auto it = m_authored_extraction_overrides.find(target);
            if (it != m_authored_extraction_overrides.end())
                return it->second;
        }
        else if (type == building_type::processing_facility)
        {
            const auto it = m_authored_processing_overrides.find(recipe);
            if (it != m_authored_processing_overrides.end())
                return it->second;
        }
        return m_authored_type_cost[static_cast<std::size_t>(type)];
    }

    static std::array<float, resource_count> scaled_row(std::array<float, resource_count> row, float by)
    {
        for (float& v : row)
            v *= by;
        return row;
    }

    /// What site @p b draws in materials and pays in credits over its whole build: its
    /// building's bill, at the share a traded-in building left (`building_component::bill_permille`).
    std::array<float, resource_count> site_build_cost(const building_component& b) const
    {
        return scaled_row(resource_build_cost_for(b.type, b.target_resource, b.recipe),
                          static_cast<float>(b.bill_permille) / 1000.0f);
    }
    float site_build_credits(const building_component& b) const
    {
        return live_build_credits(b.type, b.target_resource, b.recipe) * static_cast<float>(b.bill_permille) / 1000.0f;
    }

    /// True once a loaded table authored a cost curve.
    bool has_cost_curve() const { return m_has_cost_curve; }

    /// Puts THIS registry on the authored bills, credits and materials: the settle's prices
    /// (`run_settle_tick`). The opening position is generation's, so the curve never reaches it.
    /// In the header: the settle runs in the Lua-free world build.
    void use_authored_costs()
    {
        if (!m_has_cost_curve)
            return;
        for (std::size_t t = 0; t < m_building_econ.size(); ++t)
            m_building_econ[t].resource_build_cost = m_authored_type_cost[t];
        m_extraction_material_overrides = m_authored_extraction_overrides;
        m_processing_material_overrides = m_authored_processing_overrides;
        m_construction.credit_cost_mult   = 1.0f;
        m_construction.material_cost_mult = 1.0f;
        m_has_cost_curve = false;
    }

    /// BL-615: the stratum placement gate for a SPECIFIC named building — the
    /// type's authored gate, with a processing recipe's own
    /// `centre_proximity_radius` overriding the type's when non-zero. The same
    /// per-named-building fallback shape as `resource_build_cost_for` above,
    /// and for the same reason: the caller that gates placement
    /// (construct_building) and any preview must resolve the SAME gate.
    /// Pass `no_recipe` for non-processing types (it is ignored for them).
    placement_gate placement_gate_for(building_type type, std::uint16_t id) const
    {
        placement_gate g = economics(type).gate;
        if (type == building_type::processing_facility)
            if (const recipe* r = get_recipe(id); r != nullptr && r->centre_proximity_radius > 0)
                g.centre_proximity_radius = r->centre_proximity_radius;
        return g;
    }

    float t_full() const { return m_t_full; }
    float t_idle() const { return m_t_idle; }

    /// BL-365 population-growth-gate tunables (economy.population_growth in Lua).
    const growth_params& growth() const { return m_growth; }

    /// BL-617 population-migration tunables (economy.migration in Lua).
    const migration_params& migration() const { return m_migration; }

    /// BL-368 population-demand model tunables (economy.population_demand in Lua).
    const population_demand_params& population_demand() const { return m_population_demand; }

    /// BL-640: the population basket AS MASKED BY THE CURRENT ERA — the shared
    /// (`any`) tranche plus every banded row `era_permits` admits, summed in
    /// authored order. THIS, not `population_demand().demand_basket` (the shared
    /// tranche alone), is the vector inject_population_demand multiplies by, and
    /// it is what any check asking "does this pass want this good" must read.
    /// An unset band (`era_band::any`, the default) admits every row, exactly as
    /// it admits every recipe.
    const std::array<float, resource_count>& population_demand_basket() const
    {
        return m_population_basket;
    }

    /// BL-1891: the GATED household rows the current band admits, in authored order -
    /// kept out of population_demand_basket() above because each one reaches only the
    /// centres its key and scale floor admit. inject_population_demand adds them per centre.
    const std::vector<era_basket>& population_gated_baskets() const { return m_population_gated; }

    /// BL-340/BL-365 background-industrial-demand tunables (economy.background_demand in Lua).
    const background_demand_params& background_demand() const { return m_background_demand; }

    /// BL-640: the background-industrial basket as masked by the current era.
    /// Same fold, same caveat as population_demand_basket() above.
    const std::array<float, resource_count>& background_demand_basket() const
    {
        return m_background_basket;
    }

    /// BL-647 endemic-luxury-demand tunables (economy.endemic_demand in Lua).
    const endemic_demand_params& endemic_demand() const { return m_endemic_demand; }

    /// BL-647: the endemic luxury basket as masked by the current era.
    /// Same fold, same caveat as population_demand_basket() above.
    const std::array<float, resource_count>& endemic_demand_basket() const
    {
        return m_endemic_basket;
    }

    /// BL-442 price band (economy.price_band in Lua) — the ONE authority for the
    /// [floor x, ceil x] clamp around base_price, read by both resolve_price
    /// (market_clearing.cpp) and wf_target_price (economy_system.cpp).
    const price_band_params& price_band() const { return m_price_band; }

    /// BL-1179 (shelf spoilage; MARKETS.md § The shelf spoils) — the share of
    /// each good standing on a market's SHELF (`market_component::inventory`)
    /// that leaves it every economy tick, per resource, authored in
    /// `economy.shelf_spoilage` (scripts/economy.lua). Applied by
    /// `spoil_market_shelves` (market_clearing.cpp) and nowhere else: a corp's
    /// own pool never spoils.
    ///
    /// ALL ZERO BY DEFAULT — no good spoils — so a harness that hand-builds a
    /// registry and never authors the table keeps the shelf it was written
    /// against. An AUTHORED rate is in (0, 1]: zero is rejected at load
    /// ("never zero", the ruling), as is anything non-finite or above 1.
    /// `unspoiled_priced_goods` names a good some market prices that carries
    /// no rate.
    const std::array<float, resource_count>& shelf_spoilage() const { return m_shelf_spoilage; }

    /// BL-708 grid-good rules (economy.grid_goods in Lua): which goods ride the
    /// road network instead of a convoy, and what their stockpile ceiling is.
    /// Defaults to all-inert, so a hand-built registry authors nothing and
    /// behaves exactly as it did before the table existed.
    const grid_goods_params& grid_goods() const { return m_grid_goods; }

    /// BL-263 spontaneous-market-emergence tunables (economy.market_emergence in Lua).
    const market_emergence_params& market_emergence() const { return m_market_emergence; }

    /// BL-095 construction-gate tunables (economy.construction in Lua).
    const construction_params& construction() const { return m_construction; }

    /// The flat credits a building is authored at: its own figure where the table names one
    /// (an extraction target's or a processing recipe's `credit_overrides`, PRODUCTION.md
    /// § What a building costs and earns), else the type's `build_cost`. Book value and a
    /// founding's price.
    float build_credits_for(building_type type, resource_type target, std::uint16_t recipe) const
    {
        if (is_upgrade_method(type, recipe))
            return build_credits_for(type, target, tier_root_id(recipe)) * tier_cost_factor(recipe);
        if (type == building_type::extraction_site)
        {
            const auto it = m_extraction_credit_overrides.find(target);
            if (it != m_extraction_credit_overrides.end())
                return it->second;
        }
        else if (type == building_type::processing_facility)
        {
            const auto it = m_processing_credit_overrides.find(recipe);
            if (it != m_processing_credit_overrides.end())
                return it->second;
        }
        return economics(type).build_cost;
    }

    /// The flat credits a LIVE build pays, before the site multiplier: the authored figure
    /// times the construction curve's credit scale.
    float live_build_credits(building_type type, resource_type target, std::uint16_t recipe) const
    {
        return build_credits_for(type, target, recipe) * m_construction.credit_cost_mult;
    }

    /// BL-332 capability-point accumulation rates (economy.military in Lua).
    const military_capability_params& military() const { return m_military; }

    /// BL-641 building-upkeep rates (economy.building_upkeep in Lua): the
    /// per-type, era-banded goods vector plus the one decay curve. Every rate
    /// defaults to zero, so a hand-built harness registry draws nothing.
    const building_upkeep_params& building_upkeep() const { return m_building_upkeep; }
    /// BL-1266: trade's authored data (economy.trade; TRADE.md).
    const trade_params& trade() const { return m_trade; }

    /// BL-350 procurement/contract tunables (economy.procurement in Lua).
    const procurement_params& procurement() const { return m_procurement; }

    /// BL-545/BL-546 relational substrate tunables (economy.sentiment in Lua):
    /// the authored factor table plus the per-dimension decay rates. The two
    /// `contract_*` Trust weights are seeded from `procurement()` and overridden
    /// by Lua — see `seed_procurement_sentiment`.
    const sentiment_params& sentiment() const { return m_sentiment; }

    /// BL-542 nation-scorer tunables (economy.nation_ai in Lua). Defaults are
    /// the accepted-design values in `nation_ai_params` itself; the Lua table,
    /// where it exists, overrides field by field, and every value it names is
    /// range-checked at load (finite; `cadence_k` >= 1; every float >= 0) and
    /// REJECTED by key rather than clamped -- a scorer tuned by a NaN is a
    /// scorer nobody can replay. Sprint N3 T1: no caller yet; the registry is
    /// the home so that wiring the scorer (T6) reads one authored object.
    const nation_ai_params& nation_ai() const { return m_nation_ai; }

    /// BL-644 space-programme purchase lumps (economy.space_programme in Lua).
    /// Both default ZERO — an unauthored registry derives no state purchase —
    /// and every authored value is range-checked at load and rejected by key
    /// rather than clamped, the nation_ai discipline.
    const space_programme_params& space_programme() const { return m_space_programme; }

    /// BL-1327 space-asset dials (launch cost, reach cost, travel time, upkeep,
    /// loss). Defaults are space_asset_params' own first-cut calibration; there
    /// is no Lua key yet, so every registry carries the defaults.
    const space_asset_params& space_assets() const { return m_space_assets; }

    /// BL-1583 / BL-1585 station and astronaut dials (stations.hpp). No Lua key
    /// yet: every registry carries station_params' first-cut defaults.
    const station_params& stations() const { return m_stations; }

    /// BL-1594 / BL-1595 space-unit dials (space_units.hpp). No Lua key yet: every
    /// registry carries space_unit_params' first-cut defaults.
    const space_unit_params& space_units() const { return m_space_units; }

    /// BL-1920 rocket dials (rocket_trade.hpp). No Lua key yet, as its siblings.
    const rocket_params& rockets() const { return m_rockets; }

    /// BL-1597 space-battle dials (space_battle.hpp). No Lua key yet: every
    /// registry carries space_battle_params' first-cut defaults.
    const space_battle_params& space_battles() const { return m_space_battles; }

    /// BL-1598 debris dials (debris.hpp). No Lua key yet: every registry carries
    /// space_debris_params' first-cut defaults.
    const space_debris_params& space_debris() const { return m_space_debris; }

    /// BL-1335 the tax tiers and Discontent dials (economy.tax in Lua;
    /// nation_tax.hpp). Defaults are tax_params' own (the shipped values); every
    /// authored value is range-checked at load and rejected by key.
    const tax_params& tax() const { return m_tax; }

    /// BL-643 network-upkeep material rates (economy.network_upkeep in Lua).
    /// All default ZERO — an unauthored registry derives no upkeep draw — and
    /// every authored value is range-checked at load and rejected by key
    /// rather than clamped, the space_programme discipline.
    const network_upkeep_params& network_upkeep() const { return m_network_upkeep; }

    /// BL-1273 the research dials (economy.research in Lua; nation_tech.hpp
    /// documents the conversion). Defaults are research_params' own.
    const research_params& research() const { return m_research; }

    /// BL-628 whole-firm acquisition tunables (economy.acquisition in Lua).
    /// One number, `multiple`, range-checked at load and rejected rather than
    /// clamped. The trailing WINDOW is not here: it is
    /// `k_acquisition_trailing_quarters` (components.hpp), a constant on purpose.
    const acquisition_params& acquisition() const { return m_acquisition; }

    /// The upgrade tunables (economy.recipe_switch in Lua).
    const recipe_switch_params& recipe_switch() const { return m_recipe_switch; }

    /// Base logistics cost per unit distance per unit cargo for the given convoy mode.
    float logistics_cost(convoy_mode m) const
    {
        return m_logistics_costs[static_cast<std::size_t>(m)];
    }

    /// BL-148/149 logistics-node discount tunables (logistics.node_discount in Lua).
    const logistics_node_params& logistics_nodes() const { return m_logistics_nodes; }

    /// BL-995 (trade reaches for price): the auto-dispatch margin threshold
    /// (logistics.dispatch_margin in Lua). A pool's good is hauled to market d
    /// only when `net(d) - price_src > dispatch_margin() * price_src`
    /// (SUPPLY.md § A shipment). Never zero: see m_dispatch_margin.
    float dispatch_margin() const { return m_dispatch_margin; }
    /// BL-1203: whether the dispatcher's room reads the hauler's view (households
    /// at the landed price + the ceiling-suppressed want). Always on in the game
    /// (Ben, 2026-10-05); the setter exists so a harness can prove the price law
    /// never reads the register (tools/verify/hauler_room.cpp). Not authored in Lua.
    bool hauler_room() const { return m_hauler_room; }

    /// BL-1186: the per-unit HANDLING fee at each port a cargo passes through
    /// (logistics.port_handling in Lua; SUPPLY.md § Logistical cost). A route with a
    /// sea leg passes two ports and pays it twice per unit, independent of distance.
    float port_handling() const { return m_port_handling; }

    /// BL-1255 (LOGISTICS.md § 4c): the railway's prices (logistics.rail in Lua).
    /// `cost_per_step` — credits per unit of cargo per track step of a rail leg;
    /// `station_handling` — credits per unit at EACH station (boarding and
    /// alighting, so twice a route); `track_build_cost` and `track_steel_per_tile`
    /// — what laying one tile costs the treasury (the steel priced at the tile's
    /// market); `track_upkeep_per_tile` — credits per track tile per econ tick.
    struct rail_params
    {
        float cost_per_step         = 0.0025f; // measured: scripts/economy.lua logistics.rail
        float station_handling      = 0.05f;
        float track_build_cost      = 20.0f;
        float track_steel_per_tile  = 2.0f;
        float track_upkeep_per_tile = 0.0833333f; // per month (BL-1642: a third of the quarter's 0.25)
    };
    const rail_params& rail() const { return m_rail; }
    void set_rail(const rail_params& r) { m_rail = r; }

    /// Player road-placement cost for a tier (BL-172): 1=Track, 2=Road, 3=Highway; clamped to
    /// [1,3]. Authored in economy.roads.{track,road,highway}. Default arg keeps BL-147 callers
    /// (Track) unchanged.
    const road_economics& road_econ(std::uint8_t tier = 1) const
    {
        const std::size_t i = (tier < 1u ? 1u : (tier > 3u ? 3u : tier)) - 1u;
        return m_road_econ[i];
    }

    /// Every AUTHORED recipe, era-filtered or not. This is the storage-side count
    /// (ids index into it); `recipe_count(building_type)` below is the browse-side
    /// count and respects the era.
    std::size_t recipe_count() const { return m_recipes.size(); }

    // --- BL-433 era band ------------------------------------------------------
    //
    // THE SPLIT THAT MAKES THIS SAFE. A recipe's id is its index in m_recipes and
    // that id is STORED in building_component.recipe, so the era filter masks
    // rather than removes — dropping a disallowed recipe from the vector would
    // silently repoint every building whose recipe sat after it.
    //
    //   * STORAGE path — get_recipe(id) / recipe_id(name). Absolute, band-independent.
    //     A building's stored id means the same recipe in every band.
    //   * BROWSE path  — recipe_count(bt) / recipe_at(bt, i). Maps through m_allowed,
    //     so a caller walking [0, recipe_count) walks THIS era's recipes.
    //
    // Every existing caller of the browse path already meant "the recipes available
    // to me" by it, which is why none of them needed rewriting when this landed.

    /// The campaign's band. `any` (the default) permits every authored entry.
    era_band era() const { return m_era; }

    // --- BL-428 chain depth ---------------------------------------------------
    //
    // THE GROWTH SPINE (Ben, 2026-08-15, chosen over building tiers / a tech
    // ladder / settlement scale). How far down the production graph a corp can
    // reach is what gates its next building — so progress is a consequence of the
    // economy it has built, not a parallel unlock system laid over it. The
    // decisive argument was that every alternative is a SECOND system that must be
    // kept in agreement with the economy; depth is read off the recipe graph that
    // has to exist anyway.
    //
    // DEFINITION, and the two different composition rules it needs:
    //
    //   depth(raw)  = 0            — a good no recipe produces (mined, grown, felled)
    //   depth(good) = min over the recipes that produce it of
    //                   ( 1 + max over that recipe's inputs of depth(input) )
    //
    // MAX within a recipe: you cannot run it until your deepest input exists, so
    // the recipe's difficulty is its hardest input. MIN across recipes: if two
    // routes make the same good, you have reached it as soon as the EASIER route
    // is open. That asymmetry starts mattering the moment BL-430 lands alternate
    // production methods, so it is settled here rather than discovered there.
    //
    // Depth is computed over the ERA-ALLOWED recipes only. A route filtered out by
    // BL-433 does not exist for that campaign, so it must not shorten anything.
    //
    // -1 means UNREACHABLE: no sequence of allowed recipes bottoms out in raws.
    // That covers a cycle (A needs B needs A never bottoms out) and an input
    // orphan (needs a good nothing produces or extracts) with one code, because
    // from the player's side they are the same fact — you cannot get there.

    /// Chain depth of a resource under the current era band, or -1 if unreachable.
    int depth_of(resource_type r) const
    {
        return m_depth[static_cast<std::size_t>(r)];
    }

    /// A good no allowed recipe produces — the graph's floor. Note this is a
    /// statement about the RECIPE graph only: whether a raw is actually extractable
    /// anywhere is a deposit question, and belongs to BL-432's roster audit.
    bool is_raw(resource_type r) const
    {
        return m_depth[static_cast<std::size_t>(r)] == 0;
    }

    /// BL-428 THE GATE: how far down the graph a corp must already have reached
    /// before it may run this recipe — the depth of the recipe's DEEPEST input,
    /// which is exactly the `deepest_input` term `rebuild_depth` already computes.
    ///
    /// DERIVED, never authored, and that is the ruling's own argument: a
    /// hand-authored per-building minimum would be a second system to keep in
    /// agreement with the economy, which is the cost chain depth was chosen to
    /// avoid. Build a Charcoal Burner (charcoal, depth 1) and the Bloomery becomes
    /// placeable because charcoal exists — not because a flag was set.
    ///
    /// Addressed by ABSOLUTE recipe id (the `get_recipe`/`recipe_id` space), not by
    /// browse position, because a gate is asked about a *stored*
    /// `building_component.recipe`.
    ///
    /// 0 for an input-free recipe (extraction — nothing must precede it), and -1
    /// when an input is unreachable under this band, matching `depth_of`'s code so
    /// the two never disagree about what "you cannot get there" means.
    int recipe_required_depth(uint16_t id) const
    {
        if (id == no_recipe || id >= m_required_depth.size())
            return -1;
        return m_required_depth[id];
    }

    /// The deepest reachable good under the current band — the ceiling a corp can
    /// climb to. Useful to a UI readout and as an anti-vacuity bound in tests.
    int max_depth() const
    {
        int best = 0;
        for (const int d : m_depth)
            best = (d > best) ? d : best;
        return best;
    }

    /// Set the campaign's band and rebuild the browse mask. Idempotent; safe to
    /// call again after load_from_lua (which resets the band to `any`).
    void set_era(era_band e)
    {
        m_era = e;
        rebuild_allowed();
        rebuild_baskets(); // BL-640: the demand baskets ride the same band change.
    }

    /// Is this building type part of the current era's roster? Types are addressed
    /// by enum value, not by position, so this needs no mask — placement and the
    /// Build door filter on it.
    bool building_available(building_type bt) const
    {
        return era_permits(m_era, economics(bt).era);
    }

    /// Returns the number of recipes available IN THE CURRENT ERA for the given
    /// building type. Only processing_facility has recipes; all other types return
    /// 0. Inline (pure data, no Lua) so the SDL/Lua-free world superset — and the
    /// headless harnesses that exclude recipe_registry.cpp — link without it
    /// (BL-079 uses this).
    int recipe_count(building_type bt) const
    {
        if (bt != building_type::processing_facility)
            return 0;
        return static_cast<int>(m_allowed.size());
    }

    /// Returns the @p i-th recipe available in the current era for building type
    /// @p bt. The index is clamped to [0, recipe_count(bt) - 1]; returns a dummy
    /// empty recipe if the type has no recipes. Inline for the same headless-link
    /// reason as above.
    ///
    /// NOTE the index is a position in the ERA'S list, not a recipe id. To store
    /// the result, go through `recipe_id(r.name)` — as every existing caller does.
    const recipe& recipe_at(building_type bt, int i) const
    {
        static const recipe empty{};
        const int n = recipe_count(bt);
        if (n == 0)
            return empty;
        const int clamped = (i < 0) ? 0 : (i >= n ? n - 1 : i);
        return m_recipes[m_allowed[static_cast<std::size_t>(clamped)]];
    }

    /// THE PLAY LIST: `recipe_at`'s list plus the recipes research opens. No nation
    /// holds a node before play, so generation, the chain depth and every other walk
    /// over "what the economy runs" read the list above, and a recipe the tree gates
    /// moves none of them. Only a door a nation can reach in play reads this one, and
    /// each still asks `recipe_unlocked`.
    int play_recipe_count(building_type bt) const
    {
        if (bt != building_type::processing_facility)
            return 0;
        return static_cast<int>(m_play_allowed.size());
    }
    const recipe& play_recipe_at(building_type bt, int i) const
    {
        static const recipe empty{};
        const int n = play_recipe_count(bt);
        if (n == 0)
            return empty;
        const int clamped = (i < 0) ? 0 : (i >= n ? n - 1 : i);
        return m_recipes[m_play_allowed[static_cast<std::size_t>(clamped)]];
    }

    // --- direct construction for tests (headless harness builds these by hand) ---
    void set_thresholds(float t_full, float t_idle) { m_t_full = t_full; m_t_idle = t_idle; }
    /// BL-739: the idle-maintenance floor (economy.thresholds.idle_maintenance_floor).
    float idle_maintenance_floor() const { return m_idle_maintenance_floor; }

    /// THE RUNNING COST (Ben, 2026-12-22; FINANCE.md § Building operating cost): the share of
    /// its own authored credits a mine or works costs to run each month, on top of the type's
    /// maintenance constant. 0 (the default) is the constant alone.
    float running_cost_rate() const { return m_running_cost_rate; }
    void  set_running_cost_rate(float r) { m_running_cost_rate = r; }

    /// A building's whole monthly maintenance at full staffing, credits: the type's constant
    /// plus the running cost. The one figure every opex reading starts from.
    float building_maintenance(building_type type, resource_type target, std::uint16_t recipe) const
    {
        const float flat = economics(type).maintenance;
        if (!(m_running_cost_rate > 0.0f)
            || (type != building_type::extraction_site && type != building_type::processing_facility))
            return flat;
        return flat + m_running_cost_rate * build_credits_for(type, target, recipe);
    }
    void  set_idle_maintenance_floor(float f) { m_idle_maintenance_floor = f; }
    void set_growth(const growth_params& s) { m_growth = s; }
    void set_migration(const migration_params& m) { m_migration = m; }
    void set_population_demand(const population_demand_params& p)
    {
        m_population_demand = p;
        rebuild_baskets(); // BL-640: keep the era-resolved basket in step.
    }
    void set_background_demand(const background_demand_params& b)
    {
        m_background_demand = b;
        rebuild_baskets();
    }
    void set_endemic_demand(const endemic_demand_params& e)
    {
        m_endemic_demand = e;
        rebuild_baskets(); // BL-647: same era-resolved fold as the two siblings.
    }
    void set_price_band(const price_band_params& p) { m_price_band = p; }
    void set_shelf_spoilage(const std::array<float, resource_count>& s) { m_shelf_spoilage = s; }
    void set_grid_goods(const grid_goods_params& g) { m_grid_goods = g; }
    void set_market_emergence(const market_emergence_params& m) { m_market_emergence = m; }
    void set_construction(const construction_params& c) { m_construction = c; }
    void set_military(const military_capability_params& m) { m_military = m; }
    void set_building_upkeep(const building_upkeep_params& b) { m_building_upkeep = b; }
    void set_trade(const trade_params& t) { m_trade = t; }
    /// BL-546: seeds the two `contract_*` Trust weights from @p p in the same
    /// call, so a harness that sets a procurement rate never gets a registry
    /// whose sentiment table disagrees with it.
    void set_procurement(const procurement_params& p)
    {
        m_procurement = p;
        seed_procurement_sentiment(m_sentiment, p);
    }

    /// Full control of the substrate's tunables (decay, epsilon, limit, every
    /// factor row). Call AFTER `set_procurement` — that one re-seeds the two
    /// `contract_*` Trust weights and would otherwise overwrite these.
    void set_sentiment(const sentiment_params& p) { m_sentiment = p; }
    void set_nation_ai(const nation_ai_params& p) { m_nation_ai = p; }
    void set_space_programme(const space_programme_params& p) { m_space_programme = p; }
    void set_space_assets(const space_asset_params& p) { m_space_assets = p; } // BL-1327
    void set_stations(const station_params& p) { m_stations = p; }             // BL-1583
    void set_space_units(const space_unit_params& p) { m_space_units = p; }    // BL-1594
    void set_rockets(const rocket_params& p) { m_rockets = p; }                // BL-1920
    void set_space_battles(const space_battle_params& p) { m_space_battles = p; } // BL-1597
    void set_space_debris(const space_debris_params& p) { m_space_debris = p; }   // BL-1598
    void set_tax(const tax_params& p) { m_tax = p; } // BL-1335
    /// BL-743: the firm-exit trigger (economy.firm_exit in Lua; inert defaults).
    const firm_exit_params& firm_exit() const { return m_firm_exit; }
    void set_firm_exit(const firm_exit_params& p) { m_firm_exit = p; }
    void set_network_upkeep(const network_upkeep_params& p) { m_network_upkeep = p; }
    void set_research(const research_params& p) { m_research = p; }
    void set_recipe_switch(const recipe_switch_params& p) { m_recipe_switch = p; }
    void set_acquisition(const acquisition_params& p) { m_acquisition = p; }
    void set_economics(building_type type, const building_economics& e)
    {
        m_building_econ[static_cast<std::size_t>(type)] = e;
    }
    /// BL-590: test-construction setters for the per-named-building material
    /// overrides, mirroring `set_economics` above — a harness builds these by
    /// hand rather than going through `load_from_lua`.
    void set_extraction_material_override(resource_type target,
                                          const std::array<float, resource_count>& cost)
    {
        m_extraction_material_overrides[target] = cost;
    }
    void set_processing_material_override(std::uint16_t recipe,
                                          const std::array<float, resource_count>& cost)
    {
        m_processing_material_overrides[recipe] = cost;
    }
    void set_logistics_cost(convoy_mode m, float v)
    {
        m_logistics_costs[static_cast<std::size_t>(m)] = v;
    }
    void set_logistics_nodes(const logistics_node_params& p) { m_logistics_nodes = p; }
    void set_dispatch_margin(float v) { m_dispatch_margin = v; }
    void set_hauler_room(bool on) { m_hauler_room = on; } // BL-1203: harness switch
    void set_port_handling(float v) { m_port_handling = v; }
    void set_road_econ(std::uint8_t tier, const road_economics& r)
    {
        const std::size_t i = (tier < 1u ? 1u : (tier > 3u ? 3u : tier)) - 1u;
        m_road_econ[i] = r;
    }
    uint16_t add_recipe(const recipe& r)
    {
        m_recipes.push_back(r);
        rebuild_allowed();
        return static_cast<uint16_t>(m_recipes.size() - 1);
    }

private:
    /// Recompute the browse mask from the authored recipes and the current band.
    /// Walks m_recipes in authored order, so the mask — and therefore every
    /// browse-order-dependent decision downstream of it — is a pure function of
    /// authored data, not of any container's iteration order.
    void rebuild_allowed()
    {
        m_allowed.clear();
        m_play_allowed.clear();
        for (std::size_t i = 0; i < m_recipes.size(); ++i)
            if (!m_recipes[i].retired && !m_recipes[i].extraction // BL-1867: never a works
                && era_permits(m_era, m_recipes[i].era))
            {
                m_play_allowed.push_back(i); // a retired slot is never browsable (BL-1438)
                if (!m_recipes[i].research_opened)
                    m_allowed.push_back(i);
            }
        rebuild_depth();
    }

    /// BL-640: recompute the era-resolved demand baskets — the SAME mask, the
    /// same predicate and the same authored-order walk `rebuild_allowed` uses
    /// for recipes, applied to the two basket injectors' tranches. Effective
    /// basket = the shared (`any`) tranche + every banded row era_permits admits.
    ///
    /// Deterministic by construction: `baskets` is a vector in authored order,
    /// so nothing here depends on a container's layout.
    void rebuild_baskets()
    {
        auto fold = [this](const std::array<float, resource_count>& shared,
                           const std::vector<era_basket>&           rows,
                           std::array<float, resource_count>&       dst)
        {
            dst = shared;
            for (const era_basket& b : rows)
            {
                if (!era_permits(m_era, b.era) || b.gated()) // BL-1891: gated rows add per centre
                    continue;
                for (std::size_t r = 0; r < resource_count; ++r)
                    dst[r] += b.demand_basket[r];
            }
        };
        fold(m_population_demand.demand_basket, m_population_demand.baskets, m_population_basket);
        m_population_gated.clear();
        for (const era_basket& b : m_population_demand.baskets)
            if (b.gated() && era_permits(m_era, b.era))
                m_population_gated.push_back(b);
        fold(m_background_demand.demand_basket, m_background_demand.baskets, m_background_basket);
        fold(m_endemic_demand.demand_basket,    m_endemic_demand.baskets,    m_endemic_basket); // BL-647
    }

    /// BL-428: recompute chain depth over the era-allowed recipes.
    ///
    /// A FIXED POINT rather than a graph walk, and deliberately. It terminates
    /// obviously (a bounded loop), it is independent of any traversal or container
    /// order — the BL-406 lesson, where an unordered container decided a number the
    /// economy read — and it makes "cyclic" and "input-orphaned" the same
    /// observable outcome (a good that never settles), which is what they are from
    /// the player's side. No recursion, so no stack depth to reason about.
    ///
    /// Bound: `resource_count` passes. The longest simple chain cannot exceed the
    /// number of distinct goods, so anything still unsettled after that many
    /// relaxations never will be.
    void rebuild_depth()
    {
        constexpr int unreachable = -1;

        // Seed: a good produced by no allowed recipe is a raw at depth 0;
        // everything else starts unreachable and must earn a depth.
        for (std::size_t r = 0; r < resource_count; ++r)
            m_depth[r] = 0;
        // BL-1892: a good only a research-opened method makes (solar panels, intelligence) is
        // no raw either: it is settled by the second pass below, after the opening list.
        for (const std::size_t i : m_play_allowed)
            for (std::size_t r = 0; r < resource_count; ++r)
                if (m_recipes[i].outputs[r] > 0.0f)
                    m_depth[r] = unreachable;

        for (std::size_t pass = 0; pass < resource_count; ++pass)
        {
            bool changed = false;
            for (const std::size_t i : m_allowed) // authored order — see above
            {
                const recipe& rc = m_recipes[i];

                // The recipe is runnable only once every input has settled; its
                // cost is then its DEEPEST input (max within a recipe).
                int deepest_input = 0;
                bool inputs_ready = true;
                for (std::size_t r = 0; r < resource_count && inputs_ready; ++r)
                {
                    if (rc.inputs[r] <= 0.0f)
                        continue;
                    const int d = m_depth[r];
                    if (d == unreachable)
                        inputs_ready = false;
                    else if (d > deepest_input)
                        deepest_input = d;
                }
                if (!inputs_ready)
                    continue;

                const int cand = deepest_input + 1;
                for (std::size_t r = 0; r < resource_count; ++r)
                {
                    if (rc.outputs[r] <= 0.0f)
                        continue;
                    // MIN across recipes: the easiest route is the one that decides
                    // when you have reached this good.
                    if (m_depth[r] == unreachable || cand < m_depth[r])
                    {
                        m_depth[r] = cand;
                        changed    = true;
                    }
                }
            }
            if (!changed)
                break; // settled
        }

        // BL-1892: the second pass. Every good the opening list left unreached may now be
        // reached through the play list (its research-opened methods too), min across routes
        // as above. A good the opening list settled keeps its depth: research never shortens
        // generation's chain, it only places the goods research alone makes.
        {
            std::array<bool, resource_count> open = {};
            for (std::size_t r = 0; r < resource_count; ++r)
                open[r] = m_depth[r] == unreachable;
            for (std::size_t pass = 0; pass < resource_count; ++pass)
            {
                bool changed = false;
                for (const std::size_t i : m_play_allowed) // authored order
                {
                    const recipe& rc = m_recipes[i];
                    int deepest_input = 0;
                    bool inputs_ready = true;
                    for (std::size_t r = 0; r < resource_count && inputs_ready; ++r)
                    {
                        if (rc.inputs[r] <= 0.0f)
                            continue;
                        const int d = m_depth[r];
                        if (d == unreachable)
                            inputs_ready = false;
                        else if (d > deepest_input)
                            deepest_input = d;
                    }
                    if (!inputs_ready)
                        continue;
                    const int cand = deepest_input + 1;
                    for (std::size_t r = 0; r < resource_count; ++r)
                        if (open[r] && rc.outputs[r] > 0.0f && (m_depth[r] == unreachable || cand < m_depth[r]))
                        {
                            m_depth[r] = cand;
                            changed    = true;
                        }
                }
                if (!changed)
                    break;
            }
        }

        // Required depth per recipe, from the settled table. Walked over ALL
        // recipes in authored order (not m_allowed), so a stored recipe id always
        // indexes a valid entry even when the era mask hides that recipe from
        // browsing — the same absolute/browse split get_recipe keeps.
        m_required_depth.assign(m_recipes.size(), -1);
        for (std::size_t i = 0; i < m_recipes.size(); ++i)
        {
            const recipe& rc = m_recipes[i];
            int  deepest     = 0;
            bool ready       = true;
            for (std::size_t r = 0; r < resource_count && ready; ++r)
            {
                if (rc.inputs[r] <= 0.0f)
                    continue;
                const int d = m_depth[r];
                if (d == unreachable)
                    ready = false;
                else if (d > deepest)
                    deepest = d;
            }
            m_required_depth[i] = ready ? deepest : unreachable;
        }
    }

    std::vector<recipe> m_recipes;

    /// BL-433 browse mask: positions in m_recipes permitted by m_era, in authored
    /// order. Rebuilt by set_era / add_recipe / load_from_lua.
    std::vector<std::size_t> m_allowed;
    /// `m_allowed` plus the research-opened recipes, in the same authored order.
    std::vector<std::size_t> m_play_allowed;

    /// The campaign's band. `any` = unset = permit everything, which is what keeps
    /// every pre-BL-433 harness and the default world byte-identical.
    era_band m_era = era_band::any;

    /// BL-428 chain depth per resource under the current band; -1 = unreachable.
    /// Rebuilt with the mask, since a route the era filters out must not shorten
    /// anything. Every entry is 0 until the first rebuild — a registry with no
    /// recipes is all raws, which is the truthful answer for an empty graph.
    std::array<int, resource_count> m_depth = {};

    /// BL-428 gate: required reached-depth per recipe, indexed by ABSOLUTE recipe
    /// id. Rebuilt with m_depth from the same settled table, so the gate and the
    /// readout can never disagree. Sized to m_recipes (not m_allowed) — see
    /// rebuild_depth's tail.
    std::vector<int> m_required_depth;

    /// Indexed by building_type. Sized off `building_type_count` since BL-615
    /// (which appended schooling / university) rather than a hand-kept literal
    /// — appending a type means moving the enum's tail constant, and this
    /// array follows it.
    std::array<building_economics, building_type_count> m_building_econ = {};

    /// BL-590: per-named-building material overrides, populated by `load_from_lua`
    /// from `buildings.extraction_site.material_overrides` /
    /// `buildings.processing_facility.material_overrides`. See
    /// `resource_build_cost_for`'s comment for why no building_type is needed
    /// in either key.
    std::map<resource_type, std::array<float, resource_count>> m_extraction_material_overrides;
    std::map<std::uint16_t, std::array<float, resource_count>> m_processing_material_overrides;
    /// Per-building flat credits (PRODUCTION.md § What a building costs and earns): an extraction
    /// target's or a processing recipe's own `credit_overrides`, read by build_credits_for.
    std::map<resource_type, float> m_extraction_credit_overrides;
    std::map<std::uint16_t, float> m_processing_credit_overrides;
    /// The rows above before the cost curve (`authored_build_cost_for`), and each type's own.
    std::map<resource_type, std::array<float, resource_count>> m_authored_extraction_overrides;
    std::map<std::uint16_t, std::array<float, resource_count>> m_authored_processing_overrides;
    std::array<std::array<float, resource_count>, building_type_count> m_authored_type_cost{};
    bool m_has_cost_curve = false;

    float m_t_full = 1.0f;
    float m_t_idle = 0.2f;

    /// BL-739: fraction of `maintenance` charged even at workforce 0 or
    /// decommissioned. The C++ default is the pre-BL-739 constant so an
    /// unloaded registry (hand-built harness mirrors) runs the old arithmetic;
    /// the shipped Lua authors 0.15 (Ben, 2026-09-01).
    float m_idle_maintenance_floor = 0.3f;
    float m_running_cost_rate      = 0.0f; ///< economy.operating_cost.running_cost_rate

    /// BL-078 elastic-substrate model tunables (economy.substrate). Defaults match
    /// economy.lua so a hand-built harness registry behaves sensibly without Lua.
    growth_params m_growth = {};
    migration_params m_migration = {};
    population_demand_params m_population_demand = {};
    std::vector<era_basket>  m_population_gated; ///< BL-1891: see population_gated_baskets()
    background_demand_params m_background_demand = {};
    endemic_demand_params    m_endemic_demand    = {}; // BL-647
    /// BL-640: the era-resolved folds of the three above, rebuilt by
    /// rebuild_baskets() on every band change and every setter. Cached rather
    /// than recomputed per read: inject_population_demand walks it once per
    /// centre per tick.
    std::array<float, resource_count> m_population_basket = {};
    std::array<float, resource_count> m_background_basket = {};
    std::array<float, resource_count> m_endemic_basket    = {}; // BL-647
    price_band_params m_price_band = {};
    std::array<float, resource_count> m_shelf_spoilage = {}; // BL-1179
    grid_goods_params m_grid_goods = {};
    market_emergence_params m_market_emergence = {};

    /// BL-095 construction-gate tunables (economy.construction). Defaults match
    /// economy.lua so a hand-built harness registry paces builds sensibly.
    construction_params m_construction = {};

    /// BL-332 capability-point rates. Defaults match economy.lua so a
    /// hand-built harness registry behaves sensibly without Lua.
    military_capability_params m_military = {};

    /// BL-641 building-upkeep rates. Every rate defaults to ZERO — the goods
    /// sink is inert until `economy.building_upkeep` authors one, which is what
    /// keeps every pre-BL-641 harness (all of which hand-build their registry)
    /// bit-identical.
    building_upkeep_params m_building_upkeep = {};
    trade_params m_trade = {}; ///< BL-1266: see trade()

    /// BL-350 procurement tunables. Defaults match economy.lua.
    procurement_params m_procurement = {};

    /// BL-545/BL-546 relational substrate tunables. Decay defaults to ZERO —
    /// the substrate is inert until `economy.sentiment` authors a rate, so a
    /// build that never authors it replays bit-identically — but the two
    /// `contract_*` Trust weights are seeded from the procurement defaults, or
    /// the migration would have silently stopped moving reputation.
    sentiment_params m_sentiment = [] {
        sentiment_params sp;
        seed_procurement_sentiment(sp, procurement_params{});
        return sp;
    }();

    /// BL-542 nation-scorer tunables (economy.nation_ai). Default-constructed,
    /// so a hand-built harness registry scores exactly as the scorer's own
    /// defaults do -- the registry adds a home, not a second set of numbers.
    nation_ai_params m_nation_ai = {};

    /// BL-644 space-programme purchase lumps (economy.space_programme).
    /// Default-constructed — both lumps zero, so a hand-built harness registry
    /// derives no state purchase unless it sets them.
    space_programme_params m_space_programme = {};
    space_asset_params m_space_assets = {}; // BL-1327
    station_params     m_stations     = {}; // BL-1583 / BL-1585
    space_unit_params  m_space_units  = {}; // BL-1594 / BL-1595
    rocket_params       m_rockets       = {}; // BL-1920
    space_battle_params m_space_battles = {}; // BL-1597
    space_debris_params m_space_debris  = {}; // BL-1598
    tax_params m_tax = {}; // BL-1335

    /// BL-743 firm-exit trigger (economy.firm_exit). Inert defaults: an
    /// unloaded registry never winds a firm up.
    firm_exit_params m_firm_exit = {};

    /// BL-643 network-upkeep material rates (economy.network_upkeep).
    /// Default-constructed — every rate zero, so a hand-built harness registry
    /// derives no upkeep draw unless it sets them.
    network_upkeep_params m_network_upkeep = {};

    /// BL-1273 the research dials (economy.research).
    research_params m_research = {};

    /// BL-430 recipe-switch cost/cooldown. Defaults to free/instant so a
    /// hand-built harness registry that never sets this behaves as it always did.
    recipe_switch_params m_recipe_switch = {};

    /// BL-628 acquisition tunables. Defaults match economy.lua, so a hand-built
    /// harness registry prices a buyout exactly as the shipped game does.
    acquisition_params m_acquisition = {};

    /// Logistics base cost per unit distance per unit cargo, indexed by convoy_mode
    /// (land=0, sea=1, air=2, space=3). Defaults match economy.lua values.
    std::array<float, 4> m_logistics_costs = { 0.02f, 0.002f, 0.15f, 1.00f }; // BL-1194: sea < highway

    /// BL-148/149 node-discount tunables (logistics.node_discount). Defaults match economy.lua
    /// so a hand-built harness registry discounts city/hub routes sensibly without Lua.
    logistics_node_params m_logistics_nodes = {};

    /// BL-995 dispatch margin (logistics.dispatch_margin). The default mirrors
    /// economy.lua so a hand-built harness registry that never authors it still
    /// refuses a haul whose gain is a rounding error — SUPPLY.md: the threshold
    /// is "never zero". A non-finite or non-positive authored value is refused
    /// at load and this default stands.
    float m_dispatch_margin = 0.05f;
    bool  m_hauler_room     = true; ///< BL-1203: see hauler_room()

    /// BL-1186 port handling (logistics.port_handling): credits per unit of cargo at EACH
    /// port a cargo passes through (SUPPLY.md § Logistical cost) -- loading and again at
    /// unloading, so a sea route pays it twice. The default mirrors economy.lua; a
    /// non-finite or negative authored value is refused at load and this default stands.
    float m_port_handling = 0.10f;
    rail_params m_rail; ///< BL-1255: see rail()

    /// Road-placement cost per tier (BL-172): index 0..2 = Track/Road/Highway (road_level 1/2/3).
    /// Credit defaults are used by the Lua-free harnesses; the material line is seeded from Lua
    /// (a harness that skips Lua pays credits only).
    std::array<road_economics, 3> m_road_econ = { {
        road_economics{ 25.0f, {} }, // Track   (road_level 1)
        road_economics{ 45.0f, {} }, // Road    (road_level 2)
        road_economics{ 90.0f, {} }, // Highway (road_level 3)
    } };
};
