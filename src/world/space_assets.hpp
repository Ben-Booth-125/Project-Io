#pragma once

#include "components.hpp" // resource_type, building_component (BL-1922)
#include "entity.hpp"
#include "orbital_node.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

struct world;

// ---------------------------------------------------------------------------
// Space assets (BL-1327) — the data model and the one legal verb
// ---------------------------------------------------------------------------
// docs/economy/SPACE_ASSETS.md § Era 1 near space (Ben, 2026-10-15). A space
// asset is a NATION's owned object beyond the planetary surface: launched and
// paid for from its treasury, placed after a travel time, kept by a quarterly
// upkeep, and — unpaid — decaying and then lost. Corporations supply the goods
// through the ordinary market; they never own one in Era 1.
//
// BL-1581 (SPACE_ASSETS.md § The orbital graph, § Orbital slots): A DESTINATION
// IS AN ORBITAL NODE (orbital_node.hpp). Nothing finer exists: no altitude, no
// inclination. A launch names a node; its PRICE and TRAVEL TIME come from the
// cheapest `orbital_path` from the owner's home SURFACE to it (thrust cost ->
// credits and propellant; days -> quarters). The legacy (body, slot) pair is
// kept on the asset, DERIVED from the node (surface node -> surface slot, any
// other -> orbit), because the v51 save section and the station cross-checks
// read it. The REACH tier survives only as the travel-time FLOOR — derived,
// never stored — so nothing arrives faster than it did before the graph:
//
//   home_orbit    any orbital node of the owner's home body
//   moon_orbit    an orbital node of a body whose parent IS the home body
//   moon_surface  that body's surface node
//   far_orbit     any other body's orbital node   (+ a per-AU floor term)
//   far_surface   any other body's surface node   (+ a per-AU floor term)
//
// WHICH CLASS MAY GO WHERE (space_launch_legal_node): a satellite or a station
// core any orbital node; a rover a surface node off the home body; a crewed
// mission that, or any orbital node; a station module or truss any orbital node
// (the station layer sends it to its station's node and nowhere else). The home
// surface is never a destination; the star carries no node.
//
// SLOTS. A satellite or a station core, in transit or in place, HOLDS one slot
// of its node (`orbital_slots_held`); a lost one frees it at once; a launch to a
// full node is refused whole. Modules ride inside their core's slot.
//
// BL-1582 (SPACE_ASSETS.md § Launching): THE LAUNCH GATE AND ITS GOODS. A launch
// is refused whole unless the nation holds `space_dispatch` (Rocketry), owns a
// STAFFED Launchpad on its home body (`space_has_staffed_pad`), and holds the
// class's key (the station core's key — the module and
// upgrade keys are the station layer's). BL-1637 (§ Boost): it SPENDS the pad's
// BOOST — `space_launch_boost`, a lot of components per class plus propellant per
// class per Δv of the path — which the pad's daily intake already bought off its
// own market's shelf (`run_pad_intake`, economy_system). The treasury pays the
// class's base credits plus the path's thrust credits. A pad holding too little
// boost, or a treasury that cannot pay the whole sum, refuses the launch whole.
//
// WHAT IS NOT HERE, deliberately: any scorer that chooses to launch
// (AI_OPPONENT.md § 11 — no grant exists for it) and any UI. The nation-level
// command seam over these verbs is space_command.hpp.
//
// DETERMINISM. `world::space_assets` is a std::map: the quarterly step walks it
// ascending id with no sort. Costs are float arithmetic over static inputs
// (authored params, a body's fixed orbital radius); no RNG, no clock.
// ---------------------------------------------------------------------------

/// Drop every crewed mission a save still holds; its crew rejoin their nation's pool
/// (retired, Ben, 2026-12-28). A no-op on a world without one.
void retire_crewed_missions(world& w);

/// The Era 1 classes (SPACE_ASSETS.md). Launch infrastructure is a BUILDING,
/// not a space asset, so it is not a class here. Append-only: the value is
/// written to the save.
enum class space_asset_class : uint8_t
{
    satellite      = 0, ///< Uncrewed orbital instrument.
    rover          = 1, ///< Uncrewed surface unit landed on another body.
    crewed_mission = 2, ///< RETIRED (Ben, 2026-12-28): never launched; the value stays for old saves.
    station_module = 3, ///< One launch of a crewed orbital platform: a module or a truss (stations.hpp).
    station_core   = 4, ///< BL-1583: a station's core — opens the grid (stations.hpp). Saved from v81.
};
inline constexpr std::size_t space_asset_class_count = 5;

/// BL-1583 (SPACE_ASSETS.md § Space stations): what a `station_module` asset
/// is. The roster's thirteen fittable kinds, then `truss` — an upgrade's segment,
/// which rides in no slot. Append-only: the value is written to the save (v81).
/// The roster's dials are `station_params` (stations.hpp).
enum class station_module_kind : uint8_t
{
    research             = 0,
    defence              = 1,
    power                = 2,
    dock                 = 3, ///< Edge only.
    habitation           = 4,
    life_support         = 5,
    fuel_depot           = 6,
    shipyard             = 7, ///< Edge only.
    microgravity_factory = 8,
    observatory          = 9,
    comms_relay          = 10,
    cargo_hold           = 11,
    market               = 12,
    truss                = 13, ///< An upgrade's truss segment: no slot, never fitted.
};
/// Every kind, truss included (the dial table's width).
inline constexpr std::size_t station_module_kind_count = 14;
/// The kinds a slot may hold: every kind before `truss`.
inline constexpr std::size_t station_fittable_kind_count = 13;
/// Kinds no longer fitted (Ben, 2026-12-28; SPACE_ASSETS.md § Space stations): the Dock does
/// the Fuel depot's work and the rest are gone. The values stay: old saves hold them, and
/// `retire_station_modules` (stations.hpp) converts them as the save is read.
inline constexpr bool station_module_retired(uint8_t k)
{
    return k == static_cast<uint8_t>(station_module_kind::research)
        || k == static_cast<uint8_t>(station_module_kind::fuel_depot)
        || k == static_cast<uint8_t>(station_module_kind::observatory)
        || k == static_cast<uint8_t>(station_module_kind::comms_relay)
        || k == static_cast<uint8_t>(station_module_kind::cargo_hold)
        || k == static_cast<uint8_t>(station_module_kind::market);
}
/// May a slot be given a module of kind @p k?
inline constexpr bool station_module_fittable(uint8_t k)
{
    return k < station_fittable_kind_count && !station_module_retired(k);
}
/// "No module": a core, a non-station asset, or an empty template slot.
inline constexpr uint8_t k_no_station_module = 0xFF;

/// Which slot of a body a destination names. Append-only (saved).
enum class space_slot : uint8_t
{
    orbit   = 0,
    surface = 1,
};

/// A destination: a named slot on a body. `body` is any body entity; the reach
/// tier is derived from it (`space_reach_of`).
struct space_destination
{
    entity_id  body = null_entity;
    space_slot slot = space_slot::orbit;
};

/// The reach tier — DERIVED from (owner's home body, destination), never stored.
enum class space_reach : uint8_t
{
    home_orbit   = 0,
    moon_orbit   = 1,
    moon_surface = 2,
    far_orbit    = 3,
    far_surface  = 4,
};
inline constexpr std::size_t space_reach_count = 5;

/// Lifecycle. Append-only (saved).
enum class space_asset_state : uint8_t
{
    in_transit = 0, ///< Launched; arrives at `arrival_tick`.
    active     = 1, ///< In place, upkeep paid.
    decaying   = 2, ///< In place, upkeep unpaid for `unpaid_quarters` (>= 1) econ ticks (months, BL-1642).
    lost       = 3, ///< Gone. Kept as a record; never steps again.
};

/// One space asset. SERIALISED (world_save.cpp, the v51 trailing section).
struct space_asset
{
    entity_id         id    = null_entity; ///< From the world's entity allocator.
    entity_id         owner = null_entity; ///< A NATION entity.
    space_asset_class cls   = space_asset_class::satellite;
    space_destination dest{};
    space_asset_state state = space_asset_state::in_transit;
    int32_t           launch_tick  = 0;    ///< Econ tick (month) of launch.
    int32_t           arrival_tick = 0;    ///< Econ tick it becomes active; >= launch_tick.
    float             upkeep       = 0.0f; ///< Credits per econ tick (a month), fixed at launch.
    int32_t           unpaid_quarters = 0; ///< Consecutive unpaid econ ticks (months); 0 when paid.
    float             launch_cost  = 0.0f; ///< Credits the launch debited (the quote), for the tick's report.

    // ---- BL-1583 / BL-1585: the station fields (stations.hpp). SERIALISED in
    // the v81 station section, only for an asset where any differs from these
    // defaults; folded into state_hash in the station block.
    entity_id station      = null_entity; ///< The station this core/module/truss belongs to (its core's id).
    int16_t   station_slot = -1;          ///< Grid slot index (row * width + col); -1 for a truss.
    uint8_t   module       = k_no_station_module; ///< A station_module's `station_module_kind`.
    int32_t   crew         = 0;           ///< Astronauts aboard, drawn from the pool at launch (BL-1585).
    int32_t   refit_done_tick = -1;       ///< A refit's first working econ tick; -1 when not refitting.

    // ---- BL-1581: where it sits on the orbital graph. SERIALISED in the v82 node section (world_save.cpp);
    // folded into state_hash with the asset. `dest` is derived from `node`.
    orbital_node node{};                          ///< The orbital node it occupies (or travels to).

    // ---- BL-1598 (SPACE_ASSETS.md § Debris): a satellite's or station core's
    // debris WEAR, in [0, 1); lost at 1 (debris.hpp). SERIALISED in the BL-1598
    // section only where above zero; folded into state_hash there.
    float wear = 0.0f;

    // ---- BL-1614 (CIRCUMPLANETARY.md, the transit segment): where an IN-TRANSIT
    // asset left from and the econ tick it left, so the canvas can draw the path
    // and the share travelled. A launch records the home surface and its launch
    // tick; a move the node it left and the tick of the order. Cleared (body
    // null, tick 0) when the asset arrives — only a travelling asset carries it.
    // SERIALISED in the BL-1614 section only where `transit_from.body` is set;
    // folded into state_hash there.
    orbital_node transit_from{};      ///< Origin of the current transit; body null when none.
    int32_t      depart_tick = 0;     ///< Econ tick the current transit left; in [launch_tick, arrival_tick].

    // ---- FITTED BY THE DAY (Ben, 2026-12-29; SPACE_ASSETS.md § The station): the days until a
    // station part on its way works, or a moved module works again. Set when the order is given,
    // counted down by `run_station_fitting_day`; while above zero the ticks above decide nothing.
    // 0 = nothing under way (or an older save's part, which its ticks still land).
    // SERIALISED in the v129 section only where above zero; folded into state_hash there.
    int32_t fit_days = 0;
};

/// BL-1614: does @p a carry a recorded transit origin?
inline bool space_asset_has_transit_origin(const space_asset& a)
{
    return a.transit_from.body != null_entity;
}

/// The hard ceiling on `space_asset_params::quarters_to_loss`. The step clamps
/// the dial into [1, this]; the save reader, which cannot see the registry,
/// validates an asset's unpaid count against it.
/// Counted in econ ticks (months): 192, the 64 quarters (BL-1642; the name is kept).
inline constexpr int32_t k_space_quarters_to_loss_ceiling = 192;

//// The dials. Defaults are the BL-1327 first cut, re-cut for the graph and the
/// goods by BL-1581/1582 (in-band; see that report). Credits are the
/// treasury's units. Not yet a Lua key: the registry carries these defaults
/// (`recipe_registry::space_assets`).
struct space_asset_params
{
    /// Per class: the payload's BASE credits, before thrust and goods.
    /// 0 = NO CREDIT CHARGE AT ALL, thrust included (Ben, 2026-12-24): every class is paid for
    /// in its rocket and its boost. Were 3333, 6667, 20000, 13333 and 16667.
    std::array<float, space_asset_class_count> launch_cost{};

    /// Per class: upkeep a tick (a month), fixed onto the asset at launch. About a quarter of
    /// what it was, 19.4 to 116.7 (Ben, 2026-12-28).
    std::array<float, space_asset_class_count> upkeep{5.0f, 10.0f, 30.0f, 20.0f, 25.0f};

    /// BL-1581: credits per Δv unit of the path (the thrust cost's own price,
    /// beside the propellant it burns), for a class with a base charge. Home low orbit climbs ~10 Δv.
    float credits_per_dv = 250.0f / 3.0f; // BL-1751 currency rescale (was 250)

    /// BL-1582: `spacecraft_components` per launch, by class (the payload).
    std::array<float, space_asset_class_count> components_lot{2.5f, 4.0f, 6.0f, 3.0f, 5.0f}; // a tenth (Ben, 2026-12-28)

    /// BL-1582: `propellant` per Δv unit of the path, by class (a heavier
    /// payload burns more). A satellite to home low orbit (~10 Δv) burns 5:
    /// a tenth of the BL-644 lump (Ben, 2026-12-28: a launch costs a tenth of the boost).
    std::array<float, space_asset_class_count> propellant_per_dv{0.5f, 0.8f, 1.2f, 0.6f, 1.0f};

    /// BL-1581: in-game days per quarter, for the path's days -> quarters.
    /// The path's quarters are its days over this, ROUNDED DOWN, then held to
    /// the reach floor below — so a home orbit is still reached the quarter it
    /// launches, and nothing arrives sooner than before the graph.
    /// BL-1642: the tick is a month, so this is 30 days per TICK (the "quarters" in
    /// these names count econ ticks, now months).
    float days_per_quarter = 30.0f;

    /// Per reach tier: the travel-time FLOOR in ticks (further = slower). Months:
    /// three times the quarter tick's {0, 1, 1, 2, 3} (BL-1642).
    std::array<int32_t, space_reach_count> travel_quarters{0, 3, 3, 6, 9};

    /// Far tiers only: extra FLOOR ticks per AU of heliocentric separation
    /// between the home body's system position and the target's, floored.
    /// 3 months, the quarter (BL-1642).
    float far_quarters_per_au = 3.0f;

    /// Consecutive unpaid quarters at which a decaying asset is LOST. The first
    /// unpaid quarter makes it decaying; a paid quarter restores it to active.
    /// Clamped into [1, k_space_quarters_to_loss_ceiling] where it is read.
    int32_t quarters_to_loss = 12; // months: a year, the 4 quarters (BL-1642)

    /// Far tiers only: the AU-derived extra quarters are clamped to this before
    /// the integer cast, so no separation can overflow a tick.
    int32_t max_extra_quarters = 1200; // months (BL-1642; was 400 quarters)

    /// BL-1637 (SPACE_ASSETS.md § Boost): a staffed pad's intake, in boost a DAY.
    /// A satellite to home low orbit (2.5 + 5) spends 7.5. A tick
    /// takes `k_econ_tick_days` of it: 15 boost a month, two such launches. Was 5 (Ben,
    /// 2026-12-28: a tenth of the boost, and a tenth of what a launch spends).
    float boost_per_day = 0.5f;

    /// BL-1637: the most boost a pad banks — enough for its largest launch (a
    /// rover to the far reaches, or the heaviest hull's climb). A full pad
    /// stops drawing.
    float boost_cap = 150.0f; // was 1500, scaled with the launches (Ben, 2026-12-28)

    /// BL-1637: the components' share of a unit of boost; the rest is propellant.
    /// One third is a satellite to home low orbit's own ratio (25 : 50).
    float boost_components_share = 1.0f / 3.0f;

    /// The goods in a unit of boost, every method's quantities times this. 1 with the tenth
    /// intake: a full month draws 10 propellant and 5 components, where 0.25 at the old
    /// intake drew 25 and 12.5 (Ben, 2026-12-28: "we consume 10 per launchpad").
    float boost_goods_scale = 1.0f;

    /// BL-1582: the fair-price ceiling (`price_band_params::reservation_mult`,
    /// BL-1172: it governs every goods draw). NOT a space dial: the command seam
    /// (space_command.cpp) copies the registry's value in; 0 = off, which for a
    /// launch means "buy whatever the shelf holds" (`shelf_admits`, off_buys).
    float reservation_mult = 0.0f;
};

/// BL-1922 (SPACE_ASSETS.md § Boost, "A pad makes boost by a production method"): ONE WAY
/// A PAD MAKES BOOST - the goods a unit of boost takes, the most it banks a day, and the
/// technology that opens it. Data: a method is a row of `k_later_boost_methods`
/// (space_assets.cpp), never a branch.
struct boost_good
{
    resource_type resource = resource_type::propellant;
    float         qty      = 0.0f; ///< Units per unit of boost.
};
struct boost_method
{
    std::string_view          name;
    std::string_view          mechanic; ///< The key its nation must hold; empty = none beyond Rocketry.
    std::array<boost_good, 2> goods{};
    float                     per_day = 0.0f; ///< Boost a staffed pad banks a day at a full draw.
};
inline constexpr uint8_t k_boost_method_count = 4;

/// Method @p index. Method 0 is the dials' own (`boost_components_share`, `boost_per_day`),
/// so it is always there; an index past the table reads as method 0. Pure.
boost_method boost_method_at(const space_asset_params& p, uint8_t index);

/// May @p nation's pads run method @p index: in the table, and its technology held.
bool boost_method_open(const world& w, entity_id nation, uint8_t index);

/// The method pad @p b of @p nation's runs: its setting, or method 0 where that is not open
/// to the nation that holds the pad now (a pad taken from a nation that knew more).
uint8_t pad_boost_method(const world& w, entity_id nation, const building_component& b);

/// THE SETTING. Put @p nation's Launchpad @p pad on method @p index. False, nothing written,
/// when the pad is not the nation's or the method is not open to it.
bool set_pad_boost_method(world& w, entity_id nation, entity_id pad, uint8_t index);

/// BL-1581: may @p cls occupy node kind @p k of a body, given whether that body
/// is the owner's home? The class/node legality table (see the file comment).
bool space_launch_legal_node(space_asset_class cls, orbital_node_kind k, bool home_body);

/// The home-independent half of the table: may @p cls ever occupy @p slot?
/// satellite and station_module are orbit-only, rover surface-only, a crewed
/// mission either. The save reader holds every stored asset to this.
bool space_slot_legal(space_asset_class cls, space_slot slot);

/// The legacy slot a node names: surface for the surface node, else orbit.
inline space_slot space_slot_of(orbital_node_kind k)
{
    return k == orbital_node_kind::surface ? space_slot::surface : space_slot::orbit;
}

/// Does @p cls hold a slot of its node? Satellites and station cores do.
inline bool space_class_holds_slot(space_asset_class cls)
{
    return cls == space_asset_class::satellite || cls == space_asset_class::station_core;
}

/// BL-1581: the slots of @p n held now — every satellite and station core at
/// it that is not lost (in transit to it, or in place). Pure.
int orbital_slots_held(const world& w, orbital_node n);

/// BL-1582: does @p nation own a STAFFED Launchpad on @p body — completed, not
/// decommissioned, not idle, workforce assigned, not on an occupied tile (the
/// astronaut-centre rule)? Its state buildings, walked ascending.
bool space_has_staffed_pad(const world& w, entity_id nation, entity_id body);

/// BL-1582: the market a nation's launch buys off: its capital tile's market
/// when that stands on the home body, else the lowest-id market on the home
/// body. `null_entity` when the home body has none.
entity_id space_home_market(const world& w, entity_id nation);

/// Outcome of a launch, or of a quote. Not saved (only reported).
enum class space_launch_result : uint8_t
{
    launched = 0,
    rejected_invalid,              ///< Class or node kind out of range; non-finite cost.
    rejected_unknown_nation,       ///< `nation` names no nation.
    rejected_unknown_body,         ///< The destination body does not exist, or the owner has no home body.
    rejected_illegal_destination,  ///< The star, the home surface, or a class/node pair the table refuses.
    rejected_insufficient_treasury,///< The nation's treasury cannot pay the whole cost.
    // ---- BL-1581 / BL-1582, appended ----
    rejected_tech_locked,          ///< Rocketry or the core's key is not held.
    rejected_no_launchpad,         ///< No staffed Launchpad of the nation's on the launch body (BL-1807: home unless named).
    rejected_no_slot,              ///< The node's slots are all held.
    rejected_no_route,             ///< No orbital path from the home surface reaches the node.
    rejected_shelf,                ///< A satellite move: the home shelf cannot fill its propellant.
    // ---- BL-1599, appended ----
    rejected_blockaded,            ///< The home body is blockaded (space_bombard.hpp): no launch reaches orbit.
    // ---- BL-1637, appended ----
    rejected_boost,                ///< The launch pad holds too little boost for the path.
    // ---- BL-1922, appended ----
    rejected_no_rocket,            ///< The launch pad holds no whole rocket (TRADE.md § The rocket is a good).
};

struct space_launch_quote
{
    space_launch_result result = space_launch_result::rejected_invalid;
    space_reach         reach  = space_reach::home_orbit;
    float               cost   = 0.0f;  ///< Credits, the whole order: credits + goods_value.
    float               credits = 0.0f; ///< Base credits + thrust credits.
    float               goods_value = 0.0f; ///< A satellite move's propellant x price (0 on a launch: its goods are boost).
    float               propellant  = 0.0f; ///< A satellite move's propellant, off the home shelf.
    entity_id           market = null_entity; ///< A satellite move's shelf.
    float               boost  = 0.0f;  ///< BL-1637: the boost the launch spends.
    float               boost_held = 0.0f; ///< BL-1637: the boost the pad holds now.
    bool                rocket_ready = false; ///< BL-1922: the pad holds a whole rocket, which the launch uses up.
    entity_id           pad    = null_entity; ///< BL-1637: the pad the boost comes off.
    double              dv     = 0.0;   ///< The path's thrust cost.
    double              days   = 0.0;   ///< The path's days.
    int32_t             travel_quarters = 0;
    entity_id           asset  = null_entity; ///< Set by a successful launch only.
};

/// A body's distance from the star in AU: its own orbital radius if it orbits
/// the star, else its top-level ancestor's (a moon reads its planet's). 0 for an
/// unknown body. Bounded walk. (BL-1583: the station's solar falloff reads it.)
float space_heliocentric_au(const world& w, entity_id body);

/// The owner's home body: its capital tile's body, else `w.home_body`.
/// `null_entity` when neither resolves.
entity_id space_home_body_of(const world& w, entity_id nation);

/// BL-1637 (SPACE_ASSETS.md § Boost): @p nation's STAFFED Launchpad on @p body,
/// as `space_has_staffed_pad` tests it (one pad per nation per body; the lowest id
/// should a stream ever hold two), or `null_entity`.
entity_id space_launch_pad_of(const world& w, entity_id nation, entity_id body);

/// BL-1637: the boost a launch of @p cls along a path of @p dv spends —
/// `components_lot[cls] + propellant_per_dv[cls] x dv`, the goods the launch
/// burned when it bought a lot. Non-finite or negative inputs give +infinity (a
/// launch no pad can pay). Pure.
/// @p propellant_scale: the launching nation's `launch_propellant_scale` (BL-1968).
float space_launch_boost(const space_asset_params& p, space_asset_class cls, double dv, float propellant_scale);

/// BL-1637: the boost @p pad holds (0 for a missing building). Pure.
float space_pad_boost(const world& w, entity_id pad);

/// BL-1637: spend @p need of @p pad's boost. False, and nothing written, when the
/// pad is missing, @p need is not finite and non-negative, or the pad holds less.
bool space_spend_boost(world& w, entity_id pad, float need);

/// BL-1637: the most boost the save reader admits on one pad (corruption guard,
/// far above any authored cap).
inline constexpr float k_pad_boost_max = 1.0e7f;

/// PURE. Price @p cls to @p node for @p nation and say whether it is legal,
/// gated open, slotted, stocked and affordable — `result` is what
/// `launch_space_asset` would return. Reads only. Checked in this
/// order, so each refusal is reachable alone: invalid, nation, body, legality,
/// technology, launchpad, slot, route, boost, rocket, treasury.
///
/// BL-1807 (pad selector; ledgers/space.md, the Launch view): @p from_body is the
/// body whose pad the launch rises from - its pad's boost is spent, the path and the
/// reach tier run from its surface, its blockade refuses, and its surface (not the
/// home one) is the node no launch may go to. `null_entity` = the home body, so
/// every caller that names none launches as before. A body that is not in the world,
/// or the star, is `rejected_unknown_body`; a body with no staffed pad of the
/// nation's is `rejected_no_launchpad`.
space_launch_quote quote_space_launch(const world& w, const space_asset_params& p,
                                      entity_id nation, space_asset_class cls,
                                      orbital_node node,
                                      entity_id from_body = null_entity);

/// THE VERB. Launch @p cls to @p node for @p nation: the boost and one whole rocket
/// leave the pad, the whole cost leaves the treasury. Rejected WHOLE — the world is not
/// touched, not even the entity allocator — when the quote is not `launched`.
///
/// THE TICK CONTRACT. The launch tick is `w.current_econ_tick`, read from the
/// world and never passed in: the econ tick ABOUT TO RUN, which every driver
/// mirrors onto the world before stepping it. The asset is stored `in_transit`
/// with `arrival_tick = launch_tick + travel_quarters`, and the nation step of
/// that same tick runs `run_space_asset_step` — so travel 0 is active (and pays
/// its first upkeep) in the launch quarter, travel 1 in the next, and each
/// further quarter of travel is exactly one more step.
space_launch_quote launch_space_asset(world& w, const space_asset_params& p,
                                      entity_id nation, space_asset_class cls,
                                      orbital_node node,
                                      entity_id from_body = null_entity);

/// Outcome of a satellite order. Not saved.
enum class satellite_order_result : uint8_t
{
    ok = 0,
    rejected_invalid,       ///< A node out of range; not a satellite.
    rejected_unknown_nation,
    rejected_unknown_asset,
    rejected_not_owner,
    rejected_state,         ///< Lost.
    rejected_tech_locked,   ///< Unused: the retask verb's, retired.
    rejected_launch,        ///< move: the move's quote refused it (see `launch`).
    // BL-1787, appended: a satellite holds the orbit it is launched to (Ben, 2026-12-02).
    rejected_fixed_orbit,   ///< move: every move. A satellite is never moved.
    rejected_retired,       ///< retask: every one. One satellite does every job, so there is no role to change (Ben, 2026-12-28).
};

struct satellite_order
{
    satellite_order_result result = satellite_order_result::rejected_invalid;
    space_launch_result    launch = space_launch_result::rejected_invalid; ///< move only.
    float                  cost   = 0.0f; ///< move: credits debited (thrust + propellant).
};

/// PURE: what `move_satellite` would do. A satellite holds the orbit it is
/// launched to until it is lost (SPACE_ASSETS.md § Satellites; Ben, 2026-12-02),
/// so every move of a known, owned satellite is refused `rejected_fixed_orbit`
/// and nothing is charged or moved. The verb stays in the enum (append-only, saved):
/// a move queued in an old save is dropped as it lands; a satellite already in
/// transit from an old save's move still arrives (`run_space_asset_step`).
satellite_order quote_move_satellite(const world& w, const space_asset_params& p, entity_id nation,
                                     entity_id asset, orbital_node to, space_launch_quote* detail = nullptr);
satellite_order move_satellite(world& w, const space_asset_params& p, entity_id nation,
                               entity_id asset, orbital_node to);

// What one quarterly step did — reported, never stored.
struct space_asset_step_report
{
    int   launched = 0;  ///< Assets whose launch_tick is this quarter.
    float launch_spent = 0.0f; ///< Their launch costs: the quarter's launch debit.
    int   arrived = 0;   ///< in_transit -> active this quarter.
    int   paid    = 0;   ///< Assets whose upkeep was paid.
    int   unpaid  = 0;   ///< Assets whose upkeep was not.
    int   lost    = 0;   ///< Assets lost this quarter.
    float upkeep_paid = 0.0f; ///< Credits debited from treasuries.
};

/// The quarterly step, once per econ tick inside the nation step. Ascending
/// asset id: an in-transit asset whose arrival tick has come becomes active;
/// every active or decaying asset then pays its upkeep WHOLE from its owner's
/// treasury, or pays nothing and counts an unpaid quarter (decaying; lost at
/// `quarters_to_loss`). A paid quarter clears the count and restores active.
/// Lost assets do nothing. An empty store does nothing at all. @p out, when
/// given, also receives the quarter's launches (assets whose launch tick is
/// @p econ_tick) and their summed cost, so the report carries the launch debit
/// beside the upkeep debit.
void run_space_asset_step(world& w, const space_asset_params& p, int econ_tick,
                          space_asset_step_report* out = nullptr);

/// A save from before the upkeep cut (Ben, 2026-12-28) holds assets fixed at the old rate:
/// bring each down to its class's upkeep. Never raises one; idempotent.
void cut_old_space_upkeep(world& w, const space_asset_params& p);

/// Hold every pad's banked boost to `boost_cap`: a save from before boost was cut to a tenth
/// (Ben, 2026-12-28) may hold ten times as much. Idempotent.
void cap_old_pad_boost(world& w, const space_asset_params& p);
