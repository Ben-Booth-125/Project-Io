#pragma once

#include "entity.hpp"
#include "nation_budget.hpp"
#include "nation_tax.hpp" // BL-1335: tax_params, tax_ai_pick (header-only)
#include "orbital_node.hpp"  // BL-1589: the space pick's node
#include "space_assets.hpp"  // BL-1589: station_module_kind, k_no_station_module
#include "space_command.hpp" // BL-1589: space_command_result
#include "space_units.hpp"   // BL-1608: space_design (the far-space pick's design)
#include "corp_command.hpp"  // BL-1868: corp_command_result (the SHQ pick's verb)

#include <array>

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <vector>

struct world;
struct research_params; // BL-1613: research_queue_idle's gate dial (nation_tech.hpp)
class recipe_registry;
struct economy_report;

// ---------------------------------------------------------------------------
// The nation scorer (BL-542) — what a nation CARES ABOUT
// ---------------------------------------------------------------------------
// `run_national_budget` (BL-537) consumes a `nation_budget` weight vector and
// nothing authored one. This authors it. It is the FIRST USE anyone has made of
// the 2026-08-18 nation-behaviour grant (io-standing-rules.md § Determinism &
// data model, ruling 4 of NR-331), and the grant's terms are this file's
// contract, not a preamble to it:
//
//   PURE, SEEDED, DETERMINISTIC, REPLAYABLE. `score_national_budgets` takes a
//   const world and returns weights. It writes no world state, reads no clock,
//   draws no random number, and every accumulation whose result reaches a float
//   is walked in a pinned order (ascending entity id; the authored enum order
//   for resources and lines). `w.nations`, `w.tiles`, `w.units` and
//   `w.corporations` are unordered_maps and float addition is not associative,
//   so an unordered walk that summed into a float would make the campaign
//   unreplayable. There is exactly one unordered walk here — building the
//   per-body raster in `raster_index` — and it WRITES each cell once from a
//   unique key, so no accumulation and no ordering can reach the result.
//
//   A SCORED-UTILITY LAYER, NEVER A PLANNER. Three terms are evaluated over
//   facts the world already holds, mapped onto the ten authored lines, and
//   returned. Nothing here looks ahead, holds a goal across ticks, remembers a
//   previous decision, or carries state of its own.
//
//   NOTHING THAT VARIES THE GENERATED WORLD. This runs in the campaign tick and
//   reads generation output; it never writes back into it.
//
// NOT WIRED. No caller in the shipped tick invokes this, deliberately: a world
// runs bit-identical to the pre-BL-542 build. Wiring it is the item that gives
// the weights a consumer.
//
// ---------------------------------------------------------------------------
// THE OBJECTIVE IS POSITIONAL, NOT ACCUMULATIVE
// ---------------------------------------------------------------------------
// (NATIONS.md § Settled 5, Ben 2026-08-22.) A corporation maximises profit —
// unbounded, accumulative, identical for every firm. A nation does not want to
// be rich; it wants to be NEEDED and UNTHREATENED. Three terms, in this fixed
// order, and the order is fixed because the third biases the first two:
//
//   1. NICHE FIT. How well this nation's output profile complements what its
//      NEIGHBOURS lack. Read from `nation_component::resource_abundance` as a
//      SHARE, never a magnitude — a nation scores well by producing what others
//      need and cannot make, never by producing the most. Weighted by the
//      resolved market price on its own ground, so a niche in something nobody
//      values is not a niche.
//
//   2. CONFLICT AVOIDANCE. A NEGATIVE term on the expected cost of war, read
//      from force standing on the far side of its own borders and from
//      `stance.hpp`'s pair-state between the corps involved. A well-played
//      nation in Io stays out of fights; that is intended, and it is much of
//      why the layer is worth having — nations avoiding each other leaves the
//      Conflict pillar to the companies, which is where the player lives.
//
//   3. GRUDGES AS WEIGHTS, NOT GOALS. The pre-history residue does not give a
//      nation a target. It BIASES the first two, multiplicatively and
//      per-neighbour: a grudge makes that neighbour's niche LESS attractive to
//      complement (`niche_grudge_bias`) and a conflict with them LESS costly to
//      accept (`conflict_grudge_bias`). It contributes to no line of its own,
//      which is the property that keeps the pre-history load-bearing instead of
//      turning it into a revenge goal. With terms 1 and 2 both at zero a grudge
//      changes NOTHING — asserted, not assumed.
//
// "TERRESTRIAL" IS A CONSTRAINT, NOT A FLAVOUR WORD (Ben). A nation's horizon
// is its neighbours and its own ground — never the whole world, never off it.
// So: neighbours are the nations sharing a tile edge; prices are read from the
// markets on the bodies this nation actually holds tiles on; force is counted
// only where it stands against this nation's own border. Nothing here sums over
// every nation, every market, or every body. It is also what keeps the scorer
// cheap across ~43 of them, and it is what makes the locality row (R6) a real
// assertion rather than a tautology.
// ---------------------------------------------------------------------------

/// Tunables for the nation scorer. EVERY constant the scorer uses lives here, so
/// tuning it is a data change — the `corp_ai_params` discipline, for the same
/// reason: a number buried in the .cpp is a number nobody re-tunes.
struct nation_ai_params
{
    // --- Cadence ------------------------------------------------------------
    /// Nation n is re-scored on the tick where `tick % cadence_k == index(n) %
    /// cadence_k`, with `index` its position in the ASCENDING-ID nation set —
    /// the `corp_ai.cpp` stagger, and for its reason. Keying on the sorted set
    /// (rather than on the raw id, or on a hash) is what makes admitting a
    /// nation shift nobody else's slot when the new id sorts last, which is the
    /// case a world that grows a nation actually produces. Verified by R2.
    int cadence_k = 1; // months: every month (Ben, 2026-11-14: national policy monthly; was 12)

    // --- Term 1: niche fit --------------------------------------------------
    /// A neighbour is counted as LACKING resource r by how far its own output
    /// share falls below this nation's. Raising this makes a nation harder to
    /// impress by a neighbour's shortfall; it does not change the ordering.
    float lack_scale = 1.0f;

    /// Floor on the price weight, so a resource with no resolved market price on
    /// this nation's ground still counts for something rather than vanishing.
    /// A niche nobody prices is a weak niche, not a non-existent one.
    float price_floor = 0.25f;

    /// Divisor turning summed complement into the [0, 1] band the line mapping
    /// reads. Set so a nation with two neighbours and a clean complement lands
    /// near 0.4 rather than pinned at the clamp — a term sitting ON a clamp is a
    /// term no mutation can move, which is how a scorer passes a suite while
    /// computing nothing. It is a scale, not a threshold; nothing branches on it.
    float niche_scale = 1.00f;

    /// Same, for the UNFILLABLE half — what neighbours lack that this nation
    /// cannot supply either. That is the term that pushes exploration and the
    /// civil tech ladder rather than charters.
    float gap_scale = 0.50f;

    // --- Term 2: conflict avoidance ----------------------------------------
    /// Force standing on the far side of a border is scaled by this before it is
    /// read as threat. One unit of `count` at full supply contributes 1.0.
    float force_scale = 1.0f;

    /// How much a HOSTILE pair-state amplifies a border force. A neighbour's
    /// army whose owner has declared hostility toward a corp registered here is
    /// worth `1 + hostility_amplifier` of the same army with no declaration —
    /// the declared state is a multiplier on force, never a substitute for it,
    /// so a hostile corp with no army near the border threatens nothing.
    float hostility_amplifier = 2.0f;

    /// Own force standing on this nation's own ground DAMPS the threat rather
    /// than cancelling it: `threat / (1 + deterrence_scale * own_force)`. A
    /// nation that already holds the ground it is worried about spends less on
    /// worrying. Zero disables deterrence entirely.
    float deterrence_scale = 0.5f;

    /// Divisor turning summed threat into the [0, 1] band the mapping reads:
    /// roughly "the supplied unit-equivalents standing hostile on a border at
    /// which this nation feels fully threatened". A power of two so the division
    /// is exact and a low-bit difference upstream survives into the weights
    /// rather than being rounded away — which is what makes the determinism row
    /// able to fail.
    float threat_scale = 1024.0f;

    // --- Term 3: grudges ----------------------------------------------------
    /// A grudge of 1.0 multiplies a neighbour's niche contribution by
    /// `1 - niche_grudge_bias` — "less attractive to complement".
    float niche_grudge_bias = 0.6f;

    /// A grudge of 1.0 multiplies that neighbour's threat contribution by
    /// `1 - conflict_grudge_bias` — "a conflict with them less costly to
    /// accept", so the nation buys less avoidance against an old enemy.
    float conflict_grudge_bias = 0.5f;

    /// The border length (in shared tile edges) at which the border-contest half
    /// of the grudge saturates. See `nation_grudge` in the .cpp for what the
    /// grudge is derived FROM and what it is standing in for.
    float grudge_border_saturation = 24.0f;

    /// Weight of the two grudge halves — contested border, and the pair's
    /// generated `expansionism` posture. They sum to the grudge, clamped to 1.
    float grudge_border_weight  = 0.5f;
    float grudge_posture_weight = 0.5f;

    // --- The line mapping ---------------------------------------------------
    // Which term pushes which of the ten `budget_priority` lines, and why, is
    // the table in nation_ai.cpp § The mapping. These are its coefficients.
    /// Floor every line carries before any term is applied. Keeps the vector
    /// non-degenerate (a nation always has SOME opinion) and sets how strongly
    /// the terms can differentiate two nations. Zero is legal and makes an
    /// unthreatened nation with no niche spend on nothing at all.
    float base_weight = 0.02f;

    float niche_charters   = 1.00f; ///< Pay a corp to exist where the niche is.
    float niche_works      = 0.60f; ///< Build the capacity the niche needs.
    float niche_logistics  = 0.80f; ///< A niche you cannot deliver is not one.
    float gap_exploration  = 0.90f; ///< Look for the ground you do not know you have.
    float gap_academic     = 0.70f; ///< Make what you cannot dig up.
    float calm_schooling   = 0.80f; ///< The long-horizon civil line, deferred under threat.
    float calm_academic    = 0.40f;
    float calm_works       = 0.30f;
    float calm_space       = 0.30f; ///< The state's stake in the gate into space (BL-644) —
                                    ///< prestige spending a threatened nation defers first.
    float threat_contracted = 1.20f; ///< Buy force it does not raise (CONTRACTS.md).
    float threat_reserve    = 0.70f; ///< Hold goods against disruption.
    float threat_milres     = 0.60f; ///< Lower the cost of the war you cannot avoid.

    // --- The savings dial ---------------------------------------------------
    /// `reserve_fraction = base_reserve + calm_reserve_bonus * calm`, clamped to
    /// [0, 1]. A nation with nothing to fear withholds more of its treasury; a
    /// threatened one spends. Both are `nation_budget`'s own dial, not a line.
    float base_reserve       = 0.10f;
    float calm_reserve_bonus = 0.25f;

    // --- The research pick (BL-1275) ----------------------------------------
    /// RP one unit of relief is worth when it is weighed against a node's
    /// priced cost. A unit of relief is one home building-equivalent moved by
    /// 100% (see `choose_research_node`), so at 20000 a +1% lever on ONE home
    /// building is worth 200 RP — a ring-1 travel node's opening price.
    float research_relief_rp = 20000.0f;
    /// Relief units per thing a node unlocks — a recipe, a building or
    /// placement, the space gate (Ben, 2026-10-15: a major scores for what it
    /// unlocks), before the line emphasis. Calibrated (nation_tech_harness R7).
    float research_unlock_relief = 0.5f;
    /// Relief units per cost unit of the next cluster a major brings within reach.
    float research_cluster_relief = 0.02f;
    /// Relief units per cost unit of a major itself: a major is the cluster it
    /// closes, so a ring-4 major is worth about twice a ring-2.
    float research_major_relief = 0.04f;
    /// BL-1486 (Ben, 2026-11-04, AI_OPPONENT.md § 11, "A node that opens kit is
    /// worth that kit"): relief units per kit item a node opens (one `unlock_kit`
    /// row), at a kit weight of 1. The weight is the nation's OWN
    /// 0.5 x military_research share x priority_count (an average line 1, an
    /// unfunded line 0) + 0.5 x fielded / (fielded + research_kit_units_half),
    /// fielded = its own unit groups standing. Zero for a nation that funds no
    /// military research and fields nothing: kit no one will carry is worth nothing.
    float research_kit_relief = 0.25f;
    /// Unit groups at which the fielded half of the kit weight reaches 0.5 of its 1.
    float research_kit_units_half = 8.0f;
    /// The most nodes one nation may pick in one quarter AFTER the research
    /// pass (Ben, 2026-10-15: re-pick within the quarter while the pool covers
    /// the next node; a bounded loop, one node queued at a time).
    int research_repicks_per_quarter = 8;
    /// BL-1589 (rival space AI): relief units per near-space MECHANIC key a node
    /// carries (`space_tech_keys.hpp`'s `near_space`, Rocketry's `space_dispatch`
    /// excepted — it already scores as the space gate, `research_unlock_relief`),
    /// before the space_programme line's emphasis. Half an unlock: a key is a
    /// promise of a verb, not a building. Without it a node whose only effect is
    /// a key (Communication Satellites, every module key) weighs nothing and the
    /// picker reaches it only on the way to something else.
    float research_space_key_relief = 0.25f;

    // --- The space pick (BL-1589; AI_OPPONENT.md § 11, Ben 2026-11-10) ------
    /// The treasury a nation keeps after any space action: the action is taken
    /// only when `treasury - cost >= space_reserve_share x treasury +
    /// space_reserve_upkeep_quarters x (its space upkeep a quarter, the new
    /// asset's included)` — one launch spends at most (1 - share) of what the
    /// treasury holds, and leaves the upkeep of what it then owns for that many
    /// quarters. A share, not a credit floor, because treasuries differ by orders
    /// of magnitude between worlds and nations. A reserve rule, not a forecast.
    float space_reserve_share           = 0.5f;
    int   space_reserve_upkeep_quarters = 24; // counted in ticks: 24 months, the 8 quarters (BL-1642; name kept)
    /// The station the scorer fills, one launch at a time, in this order: the
    /// next entry whose kind the station holds fewer of than the list has up to
    /// that entry, whose key is held, whose crew the pool covers and which the
    /// station's power, crew room and life support (every fitted part counted,
    /// in transit or in place) would still cover. Fourteen entries: a 5x3 grid
    /// less its core. `k_no_station_module` ends the list early.
    std::array<uint8_t, 14> space_station_target{{
        static_cast<uint8_t>(station_module_kind::power),
        static_cast<uint8_t>(station_module_kind::research),
        static_cast<uint8_t>(station_module_kind::habitation),
        static_cast<uint8_t>(station_module_kind::life_support),
        static_cast<uint8_t>(station_module_kind::power),
        static_cast<uint8_t>(station_module_kind::research),
        static_cast<uint8_t>(station_module_kind::observatory),
        static_cast<uint8_t>(station_module_kind::comms_relay),
        static_cast<uint8_t>(station_module_kind::power),
        static_cast<uint8_t>(station_module_kind::habitation),
        static_cast<uint8_t>(station_module_kind::life_support),
        static_cast<uint8_t>(station_module_kind::research),
        static_cast<uint8_t>(station_module_kind::fuel_depot),
        static_cast<uint8_t>(station_module_kind::cargo_hold),
    }};

    // --- The far-space pick (BL-1608; AI_OPPONENT.md § 11, Ben 2026-11-10) ---
    // Lua: economy.nation_ai (scripts/economy.lua). The reserve rule above
    // (`space_reserve_*`) prices every far-space spend as it prices a launch.
    /// Off-world bases a rival keeps founding toward, by Lander (`launch_lander`), under the
    /// base limit its technology sets. Its bases and its Landers in flight count together.
    int far_space_bases_max = 1;
    /// BL-1927: how much better a pad setting (boost method, arrivals) must read than the one
    /// it has before a rival changes it, as a share of the standing one. The band that stops
    /// a setting flapping on a month's prices. [0, 1]
    float far_space_pad_switch_margin = 0.08f;
    /// BL-1929: a rival orders life support to its base once either good would last less than
    /// `low` months beyond the flight there, and enough of both to last `fill`. [0, 120]
    int far_space_base_low_months  = 4;
    int far_space_base_fill_months = 7;
    /// Armed hulls a rival keeps per nation it is hostile to, and its ceiling in
    /// all: a war is the reason to raise one, and the count is how many.
    int far_space_warships_per_hostile = 2;
    int far_space_warships_max         = 6;
    /// NR-1206 (RAISED, NOT GRANTED): when 1, the land-front scorer keeps a
    /// rival's off-world base province garrisoned as it keeps its capital's.
    /// Granted (Ben, 2026-11-10, NR-1206): on by default.
    int far_space_keep_base_home = 1;
};

/// The three terms, per nation, exactly as they were computed. Reported, never
/// stored: a harness asserts on them and a future surface can say "this nation
/// is spending on force because of the army on its northern border", which is
/// the difference between a legible scorer and an opaque one.
struct nation_score_terms
{
    entity_id nation = null_entity;

    /// Term 1a — complement this nation CAN supply, grudge-biased. [0, 1].
    float niche_fit = 0.0f;
    /// Term 1b — complement its neighbours want that it CANNOT supply. [0, 1].
    float niche_gap = 0.0f;
    /// Term 2 — expected war cost, grudge-biased and deterrence-damped. [0, 1].
    float threat = 0.0f;
    /// `1 - threat`. Named because the mapping reads it directly.
    float calm = 1.0f;

    /// Term 3, reported only — the mean grudge over this nation's neighbours.
    /// It weights nothing on its own; it appears here so a row can assert that
    /// a grudge moved terms 1 and 2 and introduced no line of its own.
    float mean_grudge = 0.0f;

    /// Neighbours sharing at least one tile edge, ascending. THE HORIZON: every
    /// term above is summed over exactly this set and nothing wider.
    std::vector<entity_id> neighbours;

    /// Border force read as threatening, before deterrence damping. Diagnostic.
    float border_force = 0.0f;
    /// This nation's own force on its own ground. Diagnostic.
    float own_force = 0.0f;
};

/// What one sweep did. The anti-vacuity record: a sweep that covered no nation,
/// or covered nations and produced nothing, says so here rather than passing
/// silently as an empty map.
struct nation_scorer_report
{
    /// Nations DUE this tick, ascending — the same set the returned map keys on.
    std::vector<nation_score_terms> scored;

    /// Nations that exist and hold territory, whether due this tick or not.
    /// `scored.size()` should be roughly `eligible / cadence_k`.
    int eligible = 0;

    /// Nations skipped because they hold no tiles (a nation with no ground has
    /// no neighbours, no niche and no border, so it has no opinion).
    int skipped_landless = 0;
};

/// Score one economy tick's national budgets.
///
/// Returns the weight vector for exactly the nations DUE on `econ_tick` under
/// the staggered cadence — not for every nation. That is the `corp_ai` shape and
/// it is deliberate: a caller holding a persistent per-nation map OVERWRITES the
/// returned entries and leaves the rest standing, so re-scoring on a rotation
/// does not make a nation spend one tick in `cadence_k`. A caller that instead
/// passes the returned map straight to `run_national_budget` gets exactly that
/// one-in-k behaviour, and should not.
///
/// Weights are returned already NORMALISED to sum to 1.0 (`nation_budget`
/// normalises on read anyway; doing it here means the vector has one meaning
/// rather than two). `reserve_fraction` is in [0, 1].
///
/// PURE. `w` is not modified, and no static or thread-local state is touched.
///
/// @param w         World. Read-only; nations, tiles, markets, units,
///                  corporations and the stance tables are all read.
/// @param p         Tunables. Defaults are the accepted-design values.
/// @param econ_tick The economy tick, for the cadence stagger only. Nothing
///                  else in the scorer reads it — there is no history term.
/// @param report    Optional sink for the per-nation term breakdown and the
///                  coverage counts. Null for callers that only want weights.
std::map<entity_id, nation_budget> score_national_budgets(const world& w,
                                                          const nation_ai_params& p,
                                                          int econ_tick,
                                                          nation_scorer_report* report = nullptr);

/// True iff nation `n` is re-scored on `econ_tick` under `p`'s cadence. Exposed
/// so a caller (and R2) can ask the question without running the sweep. Returns
/// false for a nation `w` does not hold.
bool nation_is_due(const world& w, entity_id n, int econ_tick, const nation_ai_params& p);

/// The grudge this nation holds toward `other`, in [0, 1]. Exposed so R5 can
/// assert on it directly, and so the SUBSTITUTE it currently is (see the .cpp)
/// is replaceable in one place when BL-541 lands the real Era -1 pair outcomes.
/// Zero for a pair that shares no border, and for `n == other`.
float nation_grudge(const world& w, entity_id n, entity_id other, const nation_ai_params& p);

/// The nation `n` shares its highest grudge with, among nations bordering it
/// on at least one tile edge — deterministic argmax over `nation_grudge`,
/// ties broken by ascending id (the same idiom `seed_nation_garrisons`,
/// nation_generation.cpp, uses for its own highest-grudge pick, and
/// `score_national_budgets`'s own tie-breaks throughout this file).
///
/// Exposed so a second consumer (`derive_contract_offers`, BL-572,
/// nation_step.cpp) can name the same neighbour a garrison would be seeded
/// against, without re-deriving the border walk a third time.
///
/// `null_entity` for a nation `w` does not hold, or one with no bordering
/// nation at all (a landless nation, or an island with no tile-adjacent
/// neighbour).
entity_id nation_highest_grudge_neighbour(const world& w, entity_id n, const nation_ai_params& p);

// ---------------------------------------------------------------------------
// The research pick (BL-1275) — an AI nation fills its own research queue
// ---------------------------------------------------------------------------
// The grant (AI_OPPONENT.md § 11, "An AI nation may fill its own research
// queue", Ben 2026-10-10; RESEARCH.md § The research queue): a non-player
// nation's scorer appends ONE frontier node at a time to its own queue, chosen
// by the relief the node's effects give the nation's binding terms, less its
// cost. One verb (`enqueue_node`), the nation's own state and the tree's public
// shape; no plan beyond the next node, no deed pursued. Pure choice, seeded by
// nothing, ties to the lower node index.

/// What the pick weighed for one nation. Reported, never stored.
struct research_ai_pick
{
    entity_id    nation      = null_entity;
    int          node        = -1; ///< The node queued (or that would be); -1 = none legal.
    std::int64_t relief_milli = 0; ///< The node's relief, priced in milli-RP.
    std::int64_t cost_milli   = 0; ///< Its cost at today's price index.
    std::int64_t score_milli  = 0; ///< relief - cost.
    int          candidates   = 0; ///< Legal frontier nodes weighed.
    bool         queued       = false; ///< `enqueue_node` returned `queued`.
    /// BL-1613: `node` is an Early Space (`io::es`) index, queued through
    /// `enqueue_early_space_node`, rather than a Digitisation one.
    bool         early_space  = false;
};

/// The frontier node @p nation would queue next, and why — PURE (reads @p w,
/// writes nothing). The candidates are exactly the nodes `enqueue_node` would
/// queue ALONE: not held, not queued, every requirement group held (so the plan
/// is the node itself), not refused by a pick-one pair, and — for a quest — its
/// deed already met (a deed is read, never acted toward: a quest whose deed is
/// unmet would sit in the queue forever, so it is never chosen). A pair's two
/// sides are both candidates until one is held or queued; the score picks the
/// side, and a tie between them breaks by the nation's own seed. The scoring
/// rule is the comment over the definition (nation_ai.cpp).
///
/// BL-1613: once the nation meets the gate into space, the Early Space nodes it
/// could queue alone (`preview_enqueue_early_space` plans just the node; no quest,
/// every Early Space deed being unread) are candidates beside the Digitisation
/// ones, scored by the same rule; a tie keeps the Digitisation node.
research_ai_pick choose_research_node(const world& w, const recipe_registry& reg,
                                      entity_id nation, const nation_ai_params& p);

/// Whether @p nation's queue holds no entry research can flow into — empty, or
/// only quests waiting on unmet deeds. The pick runs only then. BL-1613: an Early
/// Space tail entry flows while the gate is met (@p rp's dial) and it is not a
/// quest; a tail locked by a lapsed gate leaves the queue idle, so the nation
/// keeps picking rather than waiting on ground it has lost.
bool research_queue_idle(const world& w, entity_id nation);
bool research_queue_idle(const world& w, entity_id nation, const research_params& rp);

/// BL-1552: each nation's land neighbours, by shared tile edges. Ascending at both levels.
std::map<entity_id, std::set<entity_id>> nation_land_borders(const world& w);

/// The quarterly pass: for every nation (ascending id) whose queue is idle,
/// queue `choose_research_node`'s pick through `enqueue_node`. NEVER the
/// player's nation (NATIONS.md: the player's nation is never scored) — unless
/// @p spectating, where nobody is seated and the session has no player's
/// nation to protect (AI_OPPONENT.md § 10i; Ben 2026-10-15: under spectate the
/// seat's nation researches too). Does nothing in the settle
/// (`research_age_open`): the handover erases what it researches, so queuing
/// then only spends treasury. Returns how many nodes it queued.
int run_nation_research_ai(world& w, const recipe_registry& reg, bool spectating,
                           std::vector<research_ai_pick>* out = nullptr);

/// The re-pick (Ben, 2026-10-15), run AFTER the quarter's research pass: for
/// the same nations, while a nation's queue is idle and its pool already covers
/// the next pick's whole cost, queue that pick and flow the pool into it, up
/// to `research_repicks_per_quarter` times. Spends no treasury — the line paid
/// only what the queue owed. Returns how many nodes it queued.
int run_nation_research_repick(world& w, const recipe_registry& reg, bool spectating,
                               std::vector<research_ai_pick>* out = nullptr);

// ---------------------------------------------------------------------------
// BL-1589 — THE SPACE PICK (AI_OPPONENT.md § 11, "Rival nations go to space as
// the player does", Ben 2026-11-10; SPACE_ASSETS.md § Launching, § Satellites,
// § Space stations). At most ONE near-space action per nation per quarter,
// issued through the near-space command seam (`apply_space_command`) and
// nothing else. In order, the first that is wanted, keyed and affordable:
//
//   1. comms_satellite  no comms satellite of its own (not lost) and it holds
//                       `space_role_comms`: one to its home body's LOW orbit.
//   2. station_core     no station of its own and it holds `space_station_core`:
//                       a core at the cheapest free orbital node of its home
//                       body (quote order low, high, L1, L2, L4, L5; ties to the
//                       earlier), crewed from the pool.
//   3. station_module   its lowest-id station is short of `space_station_target`:
//                       the next entry (see the dial) into the lowest empty slot.
//
// AFFORDABLE is the launch quote's own answer (pad, shelf, slot, treasury) and
// the reserve rule (`space_reserve_*`). CREW is the pool: a crewed launch the
// pool cannot cover is not issued; the scorer issues no training (an Astronaut
// Training Centre is a building, not a near-space verb) and reports `crew_short`.
// Every order lands at once (signal delay is retired, NR-1284), so none waits.
//
// NEVER the player's nation — not under spectate either (the grant: "Not
// admitted: any space verb for the player's nation"). Not in the settle
// (`research_age_open`). Pure choice, ascending nation id, no memory, no plan:
// the target layout is filled one launch at a time.
// ---------------------------------------------------------------------------

enum class space_ai_action : uint8_t
{
    none = 0,
    comms_satellite,
    station_core,
    station_module,
};

/// Why a nation took no space action this quarter (the first wall it met).
enum class space_ai_block : uint8_t
{
    none = 0,         ///< It acted.
    no_rocketry,      ///< `space_dispatch` not held.
    no_launchpad,     ///< No staffed Launchpad on its home body.
    crew_short,       ///< The only wanted launch needs crew the pool lacks.
    reserve,          ///< The wanted launch would breach the treasury reserve.
    refused,          ///< The wanted launch's quote refused it (shelf, slot, treasury...).
    nothing_wanted,   ///< Nothing keyed is wanted (or the station is full).
};

/// What the space pick did for one nation. Reported, never stored.
struct space_ai_pick
{
    entity_id            nation  = null_entity;
    space_ai_action      action  = space_ai_action::none;
    space_ai_block       block   = space_ai_block::nothing_wanted;
    orbital_node         node{};
    entity_id            station = null_entity;
    int                  slot    = -1;
    uint8_t              module  = k_no_station_module;
    float                cost    = 0.0f;   ///< The quote's whole cost (credits).
    space_command_result result  = space_command_result::rejected_invalid; ///< When issued.
    /// BL-1615: the first launch quote's own refusal met behind a wall (which
    /// shelf, treasury or slot); `launched` when no quote refused.
    space_launch_result  quote   = space_launch_result::launched;
};

/// The pick @p nation would make now — PURE (reads @p w, writes nothing).
space_ai_pick choose_space_action(const world& w, const recipe_registry& reg, entity_id nation,
                                  const nation_ai_params& p);

/// The quarterly pass, inside the nation step after research and before the
/// pending-order queue: every non-player nation, ascending id, issues its pick
/// through `apply_space_command`. Returns how many commands applied or queued.
int run_nation_space_ai(world& w, const recipe_registry& reg,
                        std::vector<space_ai_pick>* out = nullptr);

// ---------------------------------------------------------------------------
// BL-1608 — THE FAR-SPACE PICK (AI_OPPONENT.md § 11, "Rival nations go to space
// as the player does", Ben 2026-11-10; SPACE_FLEETS.md; NATIONS.md § Off-world
// bases; DISCOVERY.md § Mapping, then prospecting). The near-space pick's sibling
// faculty: at most ONE far-space verb per nation per quarter, the same verbs the
// player holds (space_units.hpp, space_bombard.hpp), chosen on the world as it stands. In
// order, the first that is wanted and legal:
//
//   1. DESIGN    a researched hull with no live design, or whose best design
//                (below) differs from the live one: `set_space_unit_design`.
//                Every slot takes the best item it holds the key for (drive:
//                exhaust; tanks: capacity; armament: firepower; armour: armour;
//                ties to the lowest catalogue id). Never a retired hull
//                (`space_hull_retired`). One live design per class.
//   2. WAR       (hostile to someone, `space_hostile`):
//      a. BOMBARD   an own missile-armed unit idle in a hostile-held body's low
//                   orbit, with no standing order: `order_space_bombard` on the
//                   hostile building there in best condition (ties lowest id).
//      b. FLEET     its idle armed units at one node (lowest unit id first) to
//                   the war's node: the low orbit of a body where its own ground
//                   is blockaded, else of a hostile's base body, else of a
//                   hostile's home body; `order_space_fleet`.
//      c. RAISE     a Frigate at its home pad while it keeps fewer armed hulls
//                   than `far_space_warships_per_hostile` x hostiles (ceiling
//                   `far_space_warships_max`).
//   3. THE BASE (BL-1927; § 11, "Rivals trade and settle by rocket", Ben 2026-12-15), while
//      it holds `base_founding` and its bases plus its Landers in flight are fewer than
//      `far_space_bases_max` and its base limit. TARGET: of the bodies with ground a Lander
//      could reach from one of its running pads (the path's thrust cost one way inside the
//      rocket's range), where it has no base and which are not prospected out with no site
//      left: the one it has mapped most of; mapping none, the nearest by thrust cost; ties
//      to the lowest id. Then the one thing that target lacks:
//      a. LANDER    it has a site (`offworld_base_candidates`): the province with the most
//                   deposit on its free ground (ties lowest id), from the pad that quotes
//                   the mission (`quote_lander`) cheapest (ties lowest id).
//      b. ROVER     it has mapped ground left to prospect and no rover of its own there.
//      c. SURVEY    it has none: a Survey satellite, when none of its own is there.
//      A rover on the ground or a satellite overhead is waited for. Each goes through
//      `apply_space_command`. One thing a turn, read off the world: no mission is planned.
//
// Cargo between bodies flies by rocket from the trade pass for every nation
// (rocket_flights.hpp, BL-1923), so it is no part of this pick; the pads' settings it
// flies under are the pad pass's, below.
//
// Every spend passes the near pick's reserve rule (`space_reserve_*`) on a quote
// of its own (the raise lot, the refuel, the launch, the mission). The fair-price ceiling
// is the registry's, as the launch seam copies it.
//
// NEVER the player's nation — not under spectate either. Not in the settle.
// Ascending nation id, no memory, no plan: every step reads the world as it is.
// ---------------------------------------------------------------------------

enum class far_space_action : uint8_t
{
    none = 0,
    design,
    bombard,
    fleet_move,
    raise_warship,
    refuel,
    launch_lander,  ///< BL-1927: step 3a.
    launch_rover,   ///< BL-1927: step 3b.
    launch_survey,  ///< BL-1927: step 3c, a Survey satellite.
};

/// Why a nation took no far-space action this quarter (the first wall it met).
enum class far_space_block : uint8_t
{
    none = 0,        ///< It acted.
    no_rocketry,     ///< `space_dispatch` not held.
    no_hull,         ///< No far-space hull key held, and no base wanted.
    no_pad,          ///< A raise wanted a staffed home pad it lacks, or the base step any running pad.
    no_target,       ///< The base step found no body a Lander could reach and settle.
    no_dv,           ///< A wanted move cannot be paid and no refuel is possible.
    reserve,         ///< The wanted spend would breach the treasury reserve.
    shelf_short,     ///< The wanted lot is not on the shelf (or over the ceiling).
    crew_short,      ///< The wanted raise needs crew the pool lacks.
    blockaded,       ///< The home body is blockaded for it.
    refused,         ///< The verb refused what the pick chose.
    nothing_wanted,  ///< Nothing far-space is wanted now.
    boost_short,     ///< BL-1637: the pad holds too little boost for the climb.
    no_rocket,       ///< BL-1922: the pad holds no whole rocket for the raise.
    // ---- BL-1927: the base step's waits and refusals.
    surveying,       ///< Its Survey satellite is on the way to the target, or mapping it.
    prospecting,     ///< Its rover is on the way to the target, or prospecting it.
    no_survey_key,   ///< The target wants a Survey satellite and `space_role_survey` is not held.
    launch_refused,  ///< The rover's or the satellite's quote refused: `launch` says why.
    lander_refused,  ///< The mission's quote refused: `lander` says why.
};

/// What the far-space pick did for one nation. Reported, never stored.
struct far_space_pick
{
    entity_id        nation = null_entity;
    far_space_action action = far_space_action::none;
    far_space_block  block  = far_space_block::nothing_wanted;
    uint8_t          hull   = 0xFF;        ///< space_hull, when a hull is named.
    entity_id        unit   = null_entity; ///< The unit acted on (or raised, once applied).
    orbital_node     from{}, to{};         ///< A move.
    entity_id        target = null_entity; ///< bombard: the building.
    float            cost   = 0.0f;        ///< The quote (credits), where a spend.
    int32_t          count  = 0;           ///< fleet_move: units.
    bool             fleet  = false;       ///< fleet_move: the whole fleet at `from` (every unit there armed).
    space_design     design{};             ///< design: the design set.
    uint8_t          result = 0;           ///< The verb's own result code (space_unit_result).
    // ---- BL-1927: the base step.
    entity_id        body = null_entity;   ///< The base step's target, whatever it did there.
    entity_id        pad  = null_entity;   ///< The pad a launch rises from.
    entity_id        tile = null_entity;   ///< launch_lander: the landing tile.
    space_launch_result launch = space_launch_result::launched; ///< A rover's or satellite's quote.
    offworld_base_result lander = offworld_base_result::ok;     ///< A mission's quote.
};

/// The pick @p nation would make now — PURE (reads @p w, writes nothing).
far_space_pick choose_far_space_action(const world& w, const recipe_registry& reg, entity_id nation,
                                       const nation_ai_params& p);

/// The quarterly pass, right after the near-space pick: every non-player nation,
/// ascending id, issues its far-space pick through the verb it names. Returns
/// how many verbs applied.
int run_nation_far_space_ai(world& w, const recipe_registry& reg,
                            std::vector<far_space_pick>* out = nullptr);

// ---------------------------------------------------------------------------
// BL-1927 — THE PAD SETTINGS (AI_OPPONENT.md § 11, "Rivals trade and settle by rocket",
// Ben 2026-12-15; TRADE.md § The receiving pad's setting; SPACE_ASSETS.md § Boost). Each
// month, for every running pad of a rival's, through `apply_space_command`:
//
//   BOOST METHOD  the cheapest per unit of boost at its market's posted prices, of those
//                 its technology opens and whose goods all carry a price; ties to the
//                 lower index. It replaces the standing one only when cheaper by more than
//                 `far_space_pad_switch_margin` of it.
//   ARRIVALS      "One way trip" on a pad off the home body when its market prices a rocket
//                 at no less than the home pad's does AND the round trip is out of range
//                 (one way being in it) or the best return load earns less than the boost
//                 it flies home on; otherwise, and always at home, "Round trip only". The
//                 margin above favours the standing setting in both price tests.
//                 BL-1929: where only a one-way trip is in range and the pad serves a base
//                 that needs life support, "One way trip" whatever rockets fetch there: no
//                 supply could reach that base otherwise.
//
// NEVER a seated nation, spectated or not;
// nothing in the settle. Ascending nation id, then pad id; no memory but the setting itself.
// ---------------------------------------------------------------------------

/// One setting a pad should change. Reported, never stored.
struct pad_setting_pick
{
    entity_id nation  = null_entity;
    entity_id pad     = null_entity;
    bool      arrivals = false;  ///< True: the arrivals setting; false: the boost method.
    uint8_t   value   = 0;       ///< The method's index, or 1 one way / 0 round trip.
    float     was     = 0.0f;    ///< Method: the standing one's cost per boost. Arrivals: the boost home.
    float     now     = 0.0f;    ///< Method: the chosen one's. Arrivals: the best return load's profit.
    space_command_result result = space_command_result::rejected_invalid; ///< When issued.
};

/// The changes @p nation's running pads want now. PURE.
std::vector<pad_setting_pick> choose_pad_settings(const world& w, const recipe_registry& reg,
                                                  entity_id nation, const nation_ai_params& p);

/// The monthly pass, right after the far-space pick. Returns how many settings changed.
int run_nation_pad_ai(world& w, const recipe_registry& reg, std::vector<pad_setting_pick>* out = nullptr);

// ---------------------------------------------------------------------------
// BL-1868 (MILITARY_STANDING_WANTS) — a rival sets its own SHQs' intake
// ---------------------------------------------------------------------------
// AI_OPPONENT.md § 11, granted 2026-12-18: a rival nation's scorer sets the target and price
// cap of each military good at its OWN SHQs, through the verb the player's Goods tab uses
// (`set_shq_intake`), priced from its own units' draw and its own treasury. Never the
// player's or another nation's SHQs; never stock moved; no schedule planned ahead of a war.
//
// THE RULE, re-read monthly from the nation's state as it stands:
//   target(good, SHQ) = default_months x its units' monthly draw of the good, split evenly
//                       over its SHQs (+ the kit reserve at its capital's) - shq_default_settings;
//   cap(good, SHQ)    = default_cap_mult x the market's base price x f, where
//                       f = clamp(treasury / (12 x the month's draw at base prices), 1/mult, 1):
//                       a treasury under a year of its army's goods buys only nearer the base.
// A setting is issued only when it moves by more than 5% (or from or to zero), so the verb is
// not churned by float noise. Pure, seeded, deterministic: nations ascending, SHQs ascending,
// goods in enum order.

/// One setting a rival's SHQ should change. Reported, never stored.
struct shq_setting_pick
{
    entity_id     nation = null_entity;
    entity_id     market = null_entity;
    resource_type good   = resource_type::food_rations;
    float         target = 0.0f;
    float         cap    = 0.0f;
    corp_command_result result = corp_command_result::rejected_invalid; ///< When issued.
};

/// The changes @p nation's SHQs want now. PURE.
std::vector<shq_setting_pick> choose_shq_settings(const world& w, const recipe_registry& reg, entity_id nation);

/// The monthly pass beside the pad settings: every unseated nation's picks through the verb.
/// Returns how many settings changed.
int run_nation_shq_ai(world& w, const recipe_registry& reg, std::vector<shq_setting_pick>* out = nullptr);

// ---------------------------------------------------------------------------
// BL-1929 — FOOD AND WATER FOR A RIVAL'S OWN BASES (AI_OPPONENT.md § 11, "A rival may order
// food and water to its own bases", Ben 2026-12-15). Each month, for every running pad of a
// rival's off its home body whose market feeds a base of its own:
//
//   SHORT   the shelf there and the cargo flying to it, of water or of food rations, last
//           less than `far_space_base_low_months` plus the flight's own months at what that
//           shelf loses a month: every base's life support off it, every other buyer's bids
//           (never the cargo rockets took away), and the rot of what stands on it. And a home
//           shelf can sell the short good's batch, the months between the two dials.
//   ORDER   then both, from the lowest running home pad that can load that batch (one with a
//           rocket and boost ready first), each up to `far_space_base_fill_months`
//           plus the flight. Both are cut by one share to the fewest whole payloads that
//           carry its OWN bases' month, so the first rocket cannot fly all water and no food.
//   CLEAR   any water or food order of its own that is not wanted now.
//
// Water and food rations only, its own bases only, through `apply_space_command`. The orders
// fly by the player's rule, so they wait for a rocket, boost and goods as any order does.
// NEVER a nation that holds a seat, even one whose human has dropped: that human's orders
// stand as they were left. Nothing in the settle. Ascending nation id, then pad, then good;
// no memory but the orders themselves.
// ---------------------------------------------------------------------------

/// One order set or cleared. Reported, never stored.
struct base_supply_pick
{
    entity_id     nation   = null_entity;
    entity_id     from     = null_entity;
    entity_id     to       = null_entity;
    resource_type resource = resource_type::water;
    float         qty      = 0.0f; ///< Units a month; 0 clears the order.
    uint32_t      order    = 0;    ///< The order it changes or clears; 0 = a new one.
    space_command_result result = space_command_result::rejected_invalid; ///< When issued.
};

/// The changes @p nation's life-support orders want now. PURE.
std::vector<base_supply_pick> choose_base_supply_orders(const world& w, const recipe_registry& reg,
                                                        entity_id nation, const nation_ai_params& p);

/// The monthly pass, right after the pad settings. Returns how many orders changed.
int run_nation_base_supply_ai(world& w, const recipe_registry& reg, std::vector<base_supply_pick>* out = nullptr);

// ---------------------------------------------------------------------------
// BL-1335 — THE NATION'S TAX TIER (NATIONS.md § Taxes and Discontent; the
// 2026-08-18 grant: "a nation setting a tariff or tax rate"). One tier step per
// scoring cadence at most, on the budget scorer's own stagger. Pure, seeded,
// deterministic, never a planner: the pick reads this quarter's observable
// state and the one-cadence projection of Discontent at a tier, keeps nothing.
// ---------------------------------------------------------------------------

/// The next tier for a nation at @p tier with Discontent @p discontent. The
/// projection of a tier t is `discontent + pressure(t) x cadence_k` — where
/// Discontent stands at the next scoring if the tier is held — and the limit is
/// `bite_threshold - ai_headroom`. In order:
///   1. the current tier's projection passes the limit -> one tier DOWN (lower
///      as Discontent nears the threshold);
///   2. @p budget_short and the next tier up stays within the limit -> one UP
///      (raise when the budget asks for more than the treasury funds and
///      Discontent is low);
///   3. not short and above the neutral tier -> one DOWN (no need for it);
///   4. not short and below the neutral tier -> one UP (back to neutral, if the
///      projection stays within the limit);
///   5. otherwise hold.
int choose_tax_tier(int tier, float discontent, bool budget_short, const tax_params& p,
                    int cadence_k);

/// Whether @p nation's budget asked for more than its treasury funded this
/// quarter: a line of the national budget rationed against real demand, or
/// the research line spending its whole share while the queue still owed.
bool nation_budget_short(const economy_report& report, entity_id nation);

/// The quarterly pass, after the rest of the nation step: every nation DUE on
/// `econ_tick` (the budget scorer's stagger over the sorted nation set) moves
/// to `choose_tax_tier`'s pick through `set_nation_tax_tier`, the verb's own
/// door. NEVER the player's nation in a seated session; under @p spectating it
/// is scored like any nation. Returns how many tiers moved.
int run_nation_tax_ai(world& w, const recipe_registry& reg, const economy_report& report,
                      int econ_tick, bool spectating, std::vector<tax_ai_pick>* out = nullptr);
