#pragma once

#include "components.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

// Forward-declared so this header carries no sol2/Lua dependency — hard_coded_world.cpp
// (world/*, SDL- and Lua-free) includes it and stays headlessly buildable. Only
// world_gen_config.cpp pulls in the Lua state to populate it. Mirrors the
// recipe_registry.hpp split (see its header comment).
class lua_state;

/// THE LAKE SIZE CAP's default and domain (BL-1200, TILES.md § Water kinds).
///
/// RULED, NOT MEASURED (Ben, 2026-10-22, BL-1397: "we can retune later again if
/// needed"). The first value, 150, was read off the thinnest band of enclosed-body
/// sizes (NR-975). 75 halves it: on the 16 curated seeds' home bodies
/// (tools/verify/lake_census.cpp) the 360 enclosed water bodies split 293 lakes
/// (2325 tiles) and 67 seas (62422 tiles), against 301 / 59 at 150 -- eight
/// bodies of 75 to 149 tiles become seas, so their shores take ports and lose the
/// Well's fresh water.
///
/// The domain: at least 1 (1 = every enclosed body is a sea, no lakes) and at
/// most 1,000,000 (above any grid, i.e. no cap -- every enclosed body a lake).
inline constexpr int lake_size_cap_default = 75;
inline constexpr int lake_size_cap_min     = 1;
inline constexpr int lake_size_cap_max     = 1000000;

constexpr bool lake_size_cap_valid(int cap)
{
    return cap >= lake_size_cap_min && cap <= lake_size_cap_max;
}

/// Kepler market-carving tunables, authored in scripts/world_gen.lua under
/// `world_gen.kepler_market.carving`. Classifies a nation's tradeable-resource
/// concentration against the cross-nation mean to fracture or fold its market
/// count (BL-096). See hard_coded_world.cpp's market-seeding block.
struct market_carving_params
{
    float rich_factor   = 1.30f; ///< concentration >= mean * this -> fracture (more markets).
    float barren_factor = 0.70f; ///< concentration <  mean * this -> fold (fewer markets).
    /// BL-132 change (3): each distinct corporation holding an asset in a
    /// nation's territory multiplies its concentration by (1 + this), nudging
    /// a commercially-contested territory toward fracture on top of raw
    /// geology. 0 = corp presence has no effect (the pre-BL-132 formula).
    float corp_presence_gain = 0.15f;
    /// BL-1125 (markets can die), the GRAVITY FOLD's reach: a market whose
    /// centre lies within this traversal cost of a larger market's centre
    /// (travel toward the larger, over the edge weights intra_body_path's flood
    /// relaxes: landform x road x river, water at the sea weight -- a path
    /// cost, not a convoy's bill; water only between two ported centres, as a
    /// convoy's sea leg requires) folds into it. A COST THRESHOLD, never a
    /// count cap. CALIBRATED: set so a 1960 world
    /// carries roughly 20-40 markets, about one per major city, measured on the
    /// curated seeds (MARKETS.md § Market centres and seeding). 0 = no gravity
    /// fold. Not authored in Lua: one named constant, here.
    ///
    /// MEASURED 2026-10-02 (tools/verify/market_gravity_ladder.cpp, the 16
    /// curated seeds, rungs 0/6/8/10/12/14/16/20, with the port gate on water
    /// and the catchment passing whole to the absorber): the median seed
    /// carries 394 markets unfolded, 42 at 12, 34 at 14, 31 at 16, 26 at 20;
    /// 16 is the rung with the most seeds inside 20-40 (15 of 16; seed 43
    /// reads 17). Ungated water put 14 there instead -- the gate refuses most
    /// of the folds across water, so the reach that hits the aim grew.
    float gravity_reach = 16.0f;
};

/// Endemic-good distance pricing tunables (BL-191), authored in scripts/world_gen.lua
/// under `world_gen.kepler_market.endemic`. A good is cheap where it grows and dearer
/// with distance from its source tiles.
struct endemic_pricing_params
{
    float source_price  = 1.5f; ///< price at the source tile.
    float distance_gain = 7.0f; ///< multiplier applied across the globe (half-diagonal = 1.0 norm).
};

/// BL-1268 — THE RETROFIT'S RATES (TRADE.md § Trade in generation: "how many
/// points a nation earns per unit of history trade or relation, and how the
/// record converts into Marketplaces ... are proposed by measurement and
/// approved by Ben"). Authored in scripts/world_gen.lua under
/// `world_gen.trade_retrofit`; these defaults equal the authored values, so a
/// Lua-free harness retrofits the world the app does. NOT FINAL until Ben has
/// approved them. The measured reading (16 curated seeds) is in the Lua block.
struct trade_retrofit_params
{
    /// Trade points per 1000 units of history flow volume x years (both ends
    /// of a flow each earn it, at their own capital).
    std::int64_t flow_points_per_1000 = 40;
    /// Trade points per partner-year of a standing mutual treaty.
    std::int64_t relation_points_per_year = 1;
    /// Points one retrofitted Marketplace costs. <= 0 places none.
    std::int64_t points_per_marketplace = 40000;
    /// The most Marketplaces one market's record may buy.
    int          max_per_market = 3;
};

/// BL-1473 — A MAJOR'S OPENING KIT, as data (CORPORATION_GENERATION.md § A major's
/// opening kit, "The kit is data"; Ben, 2026-11-02). Authored in
/// `world_gen.opening_kit`; laid by `lay_major_opening_kits` (opening_kit.hpp).
/// A slot names a building and the good it is for, in one of three categories.
enum class kit_slot_category : std::uint8_t { extraction, processing, civic };

struct opening_kit_slot
{
    kit_slot_category category = kit_slot_category::extraction;
    /// The slot as authored ("agricultural_produce", "flex", "steel",
    /// "schooling"): the report's name for it.
    std::string label;
    /// Extraction: the raw dug (unused when `flex`). Processing: the good made.
    resource_type good = resource_type::iron_ore;
    /// Extraction only: the flex slot, the raw the kit's own processors are
    /// shortest of at `t_idle`, decided after every fixed slot.
    bool flex = false;
    /// Processing only: the recipes the slot names, in preference order, by
    /// their scripts/recipes.lua `name`. Resolved against the registry when the
    /// kit is laid (the registry is not loaded when world_gen.lua is parsed); an
    /// unknown name throws there. Empty: every in-band recipe making `good`.
    std::vector<std::string> recipes;
    /// Civic only: the building.
    building_type building = building_type::none;
};

struct opening_kit_config
{
    std::string                   name;
    float                         treasury = 0.0f; ///< every major's chest through the SETTLE (credits)
    /// Every major's treasury AT THE HANDOFF, set after the settle as the kit's grant
    /// (NATION_GENERATION.md § Pass 7). Negative (the default): the settle's close stands.
    float                         handoff_treasury = -1.0f;
    /// A minor's kit only: the two figures above are a CEILING on what the nation holds
    /// rather than the figure it is set to.
    bool                          treasury_ceiling = false;
    std::vector<opening_kit_slot> slots;           ///< extraction, then processing, then civic
    /// The logistics slots (Ben, 2026-11-03: "the count is a cap"), beside the
    /// capital's source: the nodes a major keeps after the Logistic Point seeding.
    /// All three -1 (no `logistics` table authored): no cap.
    int hubs = -1, stations = -1, ports = -1;
    bool logistics_capped() const { return hubs >= 0 && stations >= 0 && ports >= 0; }
    /// THE FIXED ARMY (MILITARY.md § Nation garrisons, "A major's opening army is
    /// fixed", Ben 2026-11-02), authored with the kit. Each entry a `land_class`
    /// (unit_roster.hpp) as its integer: the capital post's units, then the units
    /// dealt one each to the border posts in descending grudge order, wrapping.
    /// Both empty (no `army` table authored): garrisons are treasury-scaled.
    std::vector<std::uint8_t> army_capital, army_border;
    int army_men      = 50; ///< men in each unit (`hire_batch_manpower`'s figure)
    int land_recruits = 0;  ///< the major's land pool at the opening
    bool has_army() const { return !army_capital.empty() || !army_border.empty(); }
    /// THE FIXED FLEET (MILITARY.md § Sea, "A major's opening fleet is fixed", Ben
    /// 2026-11-07), authored with the kit. Each entry a `ship_class` as its integer, in
    /// berthing order: the capital port takes the first `fleet_per_port`, the next-nearest
    /// sea-mouthed port the next, wrapping. Empty (no `fleet` table authored): no ships.
    std::vector<std::uint8_t> fleet;
    int fleet_per_port = 3; ///< opening ships one port berths before the rest spill
    int sea_recruits   = 0; ///< the major's sea pool at the opening
    bool has_fleet() const { return !fleet.empty(); }
};

struct opening_kit_table
{
    /// The configuration in play; empty means NO KIT (the walk's old opening).
    std::string                               active;
    std::map<std::string, opening_kit_config> configs;
    /// A MINOR'S OPENING KIT (Ben, 2026-12-20; CORPORATION_GENERATION.md § A minor's opening
    /// kit): the smaller configuration every minor is laid. Empty or "none": a minor keeps
    /// the walk. Read only where a major kit is active.
    std::string                               active_minor;

    /// The active configuration, or null for no kit ("" / "none" / absent).
    const opening_kit_config* active_config() const
    {
        if (active.empty() || active == "none")
            return nullptr;
        const auto it = configs.find(active);
        return it != configs.end() ? &it->second : nullptr;
    }
    /// The minors' configuration, or null when they keep the walk.
    const opening_kit_config* minor_config() const
    {
        if (active_config() == nullptr || active_minor.empty() || active_minor == "none")
            return nullptr;
        const auto it = configs.find(active_minor);
        return it != configs.end() ? &it->second : nullptr;
    }
};

/// World-generation balance values, authored in scripts/world_gen.lua. Pure data
/// once built; constructed either from Lua (load_from_lua) in the real build or
/// left at these defaults in a headless test harness — the defaults reproduce
/// the pre-BL-236 hard-coded generation exactly.
struct world_gen_config
{
    /// STOP GENERATION ONCE THE ANCIENT ERA HAS RUN, leaving the world
    /// half-built and the REPORT complete (Ben, 2026-09-09).
    ///
    /// WHAT IT IS FOR. The wizard's history round wants one thing from
    /// generation — the recorded Era -1 time-lapse — and the only entry point
    /// that produces it is `make_hard_coded_world`. Calling that ran all
    /// thirteen stages: the era is stage 8, and stages 9-12 (borders, roads,
    /// companies, finishing) were computed and thrown away. Measured, that is
    /// 10,805 ms of 11,316 — about 95% of the round's wait spent on passes it
    /// discards, and it is why the round visibly hung on "Laying roads".
    ///
    /// WHY A KNOB RATHER THAN A SECOND ENTRY POINT. A second function that
    /// "just runs the early passes" is a second construction of the
    /// invocation, which is precisely the drift `era_minus_one.hpp` exists to
    /// stop — six divergent axes, found the hard way by BL-462, and a seventh
    /// caller found again by NR-733. There is still exactly ONE path through
    /// generation; this only says where to stop walking it.
    ///
    /// THE WORLD IS NOT USABLE WHEN THIS IS SET, and that is the whole contract.
    /// No nations, no roads, no corporations, no markets. A caller that sets it
    /// wants `generation_report` and must discard the `world`. Nothing in the
    /// campaign path may ever set it.
    ///
    /// Default false: every existing caller builds a whole world, exactly as
    /// before. Authored nowhere in Lua — this is a call-site scope knob, not a
    /// balance value, and it is the one field here that is not.
    ///
    /// BL-1084: ALL FOUR STOP FLAGS NAME A STAGE. `make_hard_coded_world` is a
    /// composition of stage functions over one `generation_cursor`
    /// (world/generation_cursor.hpp), and a flag says which stage it runs up to
    /// (`generation_stop_stage`: the earliest flag set wins) before the stopped
    /// ending (`close_stopped_generation`). No flag gates a pass from inside it.
    bool stop_after_ancient_era = false;

    /// STOP GENERATION ONCE THE EXPLORATION SPAN HAS RUN, before borders,
    /// roads and companies are built (BL-946) -- the Exploration round's own
    /// sibling to `stop_after_ancient_era` above, same contract, one round
    /// later. When both are set the earlier stop wins, so the Empires round's
    /// own launch (which stops right after the ancient era) never pays for a
    /// span it will discard.
    ///
    /// THE WORLD IS NOT USABLE WHEN THIS IS SET, for the same reason
    /// `stop_after_ancient_era` is not.
    ///
    /// Default false: every existing caller is unaffected.
    ///
    /// BL-1040: IT ALSO STOPS BEFORE THE INDUSTRIALISATION SPAN, which is the
    /// next stage (BL-1084) -- the Exploration round's launch,
    /// `exploration_sweep` and the seed-library fingerprints never pay for a
    /// span they would discard, and never read a world it moved.
    bool stop_after_exploration = false;

    /// STOP GENERATION ONCE THE INDUSTRIALISATION SPAN HAS RUN (BL-1040), before
    /// borders, roads and companies are built -- the next rung of the ladder
    /// `stop_after_exploration` sits on, same contract, one span later. A
    /// caller that wants the 1960 close (a harness reading
    /// `era_minus_one_fixture::industrialisation_handoff`, the wizard's Industrialisation
    /// round once it plays a record) stops here rather than paying for world
    /// setup it discards.
    ///
    /// When the span does not run (`world_params::industrialisation_span_enabled`
    /// off, or Exploration did not run) this stops at the same point
    /// `stop_after_exploration` does, on the world as generation left it.
    ///
    /// THE WORLD IS NOT USABLE WHEN THIS IS SET, for the same reason
    /// `stop_after_ancient_era` is not.
    ///
    /// Default false: every existing caller is unaffected.
    bool stop_after_industrialisation = false;

    /// STOP GENERATION ONCE THE MIGRATION HAS RUN, before the Empires round's
    /// history sim ever starts (BL-871).
    ///
    /// WHAT IT IS FOR. The wizard's round 3 (Culture) wants the migration's own
    /// record — colonisation's founding walk, 2400 BCE to wherever it
    /// terminates — and NOT the Empires round's conquest history that used to
    /// be fused into the same run. Mutually exclusive with
    /// `stop_after_ancient_era` in practice: a caller wants one stop point or
    /// the other, never both, though nothing here enforces that (the earlier
    /// stop wins if both are set, `generation_stop_stage`).
    ///
    /// THE WORLD IS NOT USABLE WHEN THIS IS SET, for the same reason
    /// `stop_after_ancient_era` is not: `run_history_sim` has not run at all,
    /// so no region founded after `sim_start_year` exists yet, there are no
    /// polities, and nothing downstream may be built from it.
    ///
    /// Default false: every existing caller is unaffected.
    bool stop_after_migration = false;

    /// Deposit-density multiplier per abundance_level (sparse/lean/standard),
    /// authored under `world_gen.deposit_scalar`. Indexed by abundance_level.
    std::array<float, 3> deposit_scalar = { 0.40f, 0.65f, 1.00f };

    /// THE LAKE SIZE CAP (BL-1200; Ben 2026-10-05, NR-974; value NR-975),
    /// authored under `world_gen.lake_size_cap`. An enclosed water component
    /// (any but a body's largest) of at least this many tiles is SEA -- coast
    /// ring plus open ocean, so ports and wharves and no Wells; only smaller
    /// ones are lakes (TILES.md § Water kinds). Validated on load: an integer
    /// in [lake_size_cap_min, lake_size_cap_max], rejected (never clamped)
    /// otherwise. The default and its measured reason live with the constant,
    /// `lake_size_cap_default`, below.
    int lake_size_cap = lake_size_cap_default;

    /// Kepler's starting market base prices, authored under
    /// `world_gen.kepler_market.base_price`, indexed by resource_type.
    std::array<float, resource_count> kepler_base_price = [] {
        std::array<float, resource_count> a{};
        a[static_cast<std::size_t>(resource_type::iron_ore)]             = 2.5f;
        a[static_cast<std::size_t>(resource_type::petroleum)]            = 3.5f;
        a[static_cast<std::size_t>(resource_type::water)]                = 1.5f;
        a[static_cast<std::size_t>(resource_type::agricultural_produce)] = 3.0f;
        a[static_cast<std::size_t>(resource_type::steel)]                = 8.0f;
        a[static_cast<std::size_t>(resource_type::refined_fuel)]         = 10.0f;
        a[static_cast<std::size_t>(resource_type::food_rations)]         = 6.0f;
        // --- Logistics goods (BL-286, 2026-08-04) — mid-tier authored placeholders;
        // no consumption/gate mechanic reads these yet (BL-287-290). ---
        a[static_cast<std::size_t>(resource_type::charcoal)]           = 4.0f;
        a[static_cast<std::size_t>(resource_type::iron_blooms)]        = 6.0f;
        a[static_cast<std::size_t>(resource_type::trade_goods_misc)]   = 15.0f;
        return a;
    }();

    // ONE base-price table for both era bands (Ben, 2026-09-02, overturning
    // NR-778). A per-band override was tried when the ancient bloom chain priced
    // its own steel at 113; the ruling was to shorten that chain to depth 1
    // instead (recipes.lua's Bloomery) so one table clears the recipe margin
    // anchor in both bands. A good's price is the larger of the two bands'
    // anchor-route needs; recipe_margin checks both against this one table.

    market_carving_params  market_carving{};
    endemic_pricing_params endemic{};
    trade_retrofit_params  trade_retrofit{}; ///< BL-1268, `world_gen.trade_retrofit`.

    /// Non-player corporations generated alongside the player's own, authored
    /// under `world_gen.corporations.count`.
    int corporation_count = 8;

    /// Whether generation hands every specialist corporation an opening military
    /// base and a 50-head unit (`seed_starting_military`, BL-324). **False from
    /// 2026-08-26 (Ben): a new charter does not open with a standing army.**
    /// Forwarded to `corporation_params::seed_starting_force`, which carries the
    /// full reasoning. Kept as a knob rather than deleted so the seeding stays
    /// exercisable - `rival_military_seeding_harness` sets it true.
    bool seed_starting_force = false;

    /// BL-1473: the major opening kit (`world_gen.opening_kit`). Empty by default:
    /// a harness that builds without the script lays no kit and opens as before.
    opening_kit_table opening_kit;

    /// Populate from scripts/world_gen.lua via the embedded Lua state (protected
    /// calls only). Any table/key missing in the script leaves the matching field
    /// at its default above, so a partial script is safe to author against.
    ///
    /// @param lua A loaded lua_state.
    /// @throws std::runtime_error on a Lua error or malformed data.
    void load_from_lua(lua_state& lua);

    /// True while this object is the C++ FALLBACK rather than the parsed
    /// `scripts/world_gen.lua`. `load_from_lua` clears it.
    ///
    /// It exists because the difference is invisible and expensive (2026-08-26):
    /// the fallback prices **10 of 47** resources where the script authors **42**,
    /// markets are seeded from that table, and a harness that omits the argument
    /// silently measures a world in which a third of the ancient roster cannot be
    /// sold at any price. That defect invalidated a sprint of numbers and was
    /// found in THREE separate harnesses in one day. A caller that legitimately
    /// wants the fallback (the Lua-free logic harnesses, where prices are not the
    /// subject) is unaffected — this flag only lets a caller SAY which world it
    /// measured instead of leaving the reader to guess.
    bool is_fallback = true;
};
