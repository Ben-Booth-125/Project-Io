#pragma once

#include "components.hpp" // building_type
#include "digitisation_tree_data.hpp"
#include "early_space_tree_data.hpp"
#include "entity.hpp"
#include "modifier_set.hpp"

#include <bitset>
#include <cstdint>
#include <string_view>
#include <string>
#include <vector>

struct world;
class recipe_registry;

// ---------------------------------------------------------------------------
// Nation tech state (BL-1273) — docs/economy/RESEARCH.md is the authority
// ---------------------------------------------------------------------------
// The NATION holds technology (Ben, 2026-10-10): a held set over the current
// age's tree (the Digitisation tree, `io::dg::nodes`), a research-point pool
// and a queue. A corporation reaches technology through its nation
// (`corp_nation_holds`). Every nation opens holding nothing.
//
// WHERE IT LIVES. A world-level `std::map<entity_id, nation_tech_state>`
// (`world::nation_tech`), keyed by nation, beside `world::nation_budgets` and
// for the same reasons: a std::map walks ascending with no sort (the save leg
// and the quarterly pass), and an ABSENT entry is a nation holding nothing with
// an empty pool — so a fresh world and a fixture need no seeding.
//
// THE POOL IS THE IN-PROGRESS REMAINDER. RP flow to the head of the queue; what
// the head has not yet consumed stays in `pool`. There is no second "progress"
// counter that could disagree with the pool: the head's progress is
// `min(pool_milli, cost(head))`, and the remainder after a completion is simply what
// is left in the pool, which flows on to the next entry in the same pass.
//
// Deterministic: nations walked ascending, queue walked in stored order, every
// RP sum in integer milli-RP. Nothing here reads the clock or a RNG.
// ---------------------------------------------------------------------------

/// The research dials (RESEARCH.md § What is open: the line's conversion rate,
/// the University's RP and the RP unit are dials for the sweep).
///
/// THE CONVERSION. A nation's RP for a quarter is
///
///     base_rp_per_nation
///   + rp_per_research_credit      x credits_spent
///   + rp_per_research_credit_sqrt x sqrt(credits_spent)
///   + rp_per_university x staffed Universities x the University factor
///   + rp_per_institute  x staffed institutes
///   + rp_per_economy_unit x the economy measure (BL-1324: home firms' income)
///
/// (the University factor: the held national_research multiplies scoped
/// "building:university"; 1 when none is held)
/// all times `research_multiplier`. A node's cost is its tier base x the RP unit,
/// flat through the age (Ben, 2026-12-10, BL-1872: no ring multiplier, no price
/// index). Its SHAPE is a dial change, not a code change. The defaults are Ben's ruling (2026-10-10): base + sqrt — 120 RP a
/// quarter for every nation plus 20 x sqrt(credits the line spends) (re-fit to
/// 10 x sqrt by BL-1305 once real treasuries landed), linear 0,
/// 200 RP per cost unit (an age is about 80 years; Ben's correction of the
/// 100-RP measurement, which ran about twice too fast). Why a base and a
/// concave term: treasuries span orders of magnitude, and about a third of
/// nations have almost none, so no line-only conversion reaches them; a
/// linear one lets the richest buy the tree in quarters. nation_tech_harness
/// R0 measures it on the 16 curated seeds.
///
/// THE LINE PAYS WHAT THE QUEUE OWES. The academic-research line spends
/// min(its share, the credits that would buy the RP the queue still owes) —
/// the garrison-upkeep precedent of min(share, bill). An empty queue spends
/// nothing; the treasury keeps the share.
///
/// No University or institute stands on any curated seed at the seat, so their
/// two rates are UNMEASURED placeholders (one and half a cost unit a quarter).
struct research_params
{
    /// RP every nation gets each tick (a month), at no treasury cost. A third of the
    /// quarter tick's 120 (BL-1642: the tick is a month, per-year RP unchanged).
    float base_rp_per_nation = 40.0f;
    /// RP per credit the academic-research budget line spends (the linear term).
    float rp_per_research_credit = 0.0f;
    /// RP per sqrt(credit) the line spends (the concave term).
    float rp_per_research_credit_sqrt = 5.7735027f; // BL-1642: 10 / sqrt(3) a month (BL-1305 re-fit 20 -> 10 a quarter)
    /// RP per quarter per STAFFED University (completed, standing, workforce
    /// assigned > 0) in the nation's territory (RESEARCH.md § Research points).
    float rp_per_university = 100.0f / 3.0f; // a month (a quarter 100, BL-1642)
    /// RP per quarter per STAFFED research institute whose owner corp's home
    /// nation is this nation (NR-1023: the institute's corp `science` folds in).
    float rp_per_institute = 50.0f / 3.0f; // a month (a quarter 50, BL-1642)
    /// The RP unit: a node costs `cost_units x rp_per_cost_unit`, flat (BL-1872). The
    /// game's value is economy.lua's (1750, Ben 2026-12-10); this default is the harnesses'.
    /// 600: three times the 2026-10-10 price (Ben, 2026-11-11; was 200).
    float rp_per_cost_unit = 600.0f;

    /// RETIRED from the cost by BL-1872 (Ben, 2026-12-10): the index still computes
    /// (`research_price_ppm`) but no cost reads it; economy.lua holds it at 0.
    /// BL-1324 (rising tech prices; RESEARCH.md § Cost, Ben 2026-10-15): the
    /// price index's growth a year through the age, compounded quarterly as a
    /// nominal annual rate (each quarter adds rate/4 of the index, in integer
    /// ppm — `research_price_ppm`). 0 = flat prices.
    ///
    /// CALIBRATED TO THE MEDIAN NATION'S RP GROWTH (nation_tech_harness R4, 16
    /// seeds, 80 years): the median nation has no firms of its own (its economy
    /// measure is 0) and a flat population, so its RP grow only through the
    /// research line on a slowly recovering treasury — about 0.5% a year from
    /// 1970. A faster price slows the median nation by the difference; 0.5%
    /// holds its standard interval level 1970 -> 2040 (index 1.49 at 2040).
    float price_growth_per_year = 0.005f;
    /// BL-1324: RP a quarter per unit of the nation's economy measure
    /// (`nation_economy_milli`: its domestic firms' previous filed quarterly
    /// income, in credits). The term that lets a GROWING nation outrun the
    /// prices; 0 = none. 0.03: the richest nation (8-12k credits a quarter at
    /// the open, 18-27k by 2040) researches at ~600 -> ~1200 RP a quarter and
    /// holds 27 of the 30 majors by 2040 (RESEARCH.md § Cost: the richest
    /// completes the tree inside the age), while R0's opening pacing holds
    /// (fastest decile 11 quarters to its first major, floor 8).
    float rp_per_economy_unit = 0.03f;

    /// BL-1612 (ERAS.md § Era 1 -> Era 2 gate, condition 3): the propellant a
    /// market on the nation's home body must hold on its shelf for the gate into
    /// space to be met — "the minimum propellant quantity required for an initial
    /// launch ... a Lua balance value" (economy.research.space_gate_min_propellant).
    /// No such value existed before this dial; 1.0 is one launch's draw
    /// when the dial was set; a rocket's boost is its own sum now (rocket_flights.hpp).
    float space_gate_min_propellant = 1.0f;

    /// BL-1606 (ERAS.md § Firsts): the one-time research grant, in RP, the first
    /// nation to do each space deed earns (space_firsts.hpp). ERAS.md fixes no
    /// size; 400 RP is two cost units at the age's opening price, a bit over three
    /// quarters of the base accrual (economy.research.space_first_grant_rp).
    float space_first_grant_rp = 1200.0f; // two cost units: x3 with the RP unit (BL-1642; was 400)
};

/// The price index (ppm: 1'000'000 = the age's opening price) after
/// @p age_quarter quarters of the age (<= 0: the opening price). Integer
/// compounding, so every platform reaches the same index.
std::int64_t research_price_ppm_at(int age_quarter, const research_params& p = {});

/// The age quarter the world stands in: live quarters since the campaign
/// opened (`current_econ_tick` less the settle's ticks), never negative.
int research_age_quarter(const world& w);

/// BL-1275: whether the age has opened — the world is past the campaign settle
/// (`current_econ_tick >= k_campaign_settle_ticks`). Research in the settle is
/// erased at the handover, so the nation research AI queues nothing before it.
bool research_age_open(const world& w);

/// The age quarter the NEXT quarterly pass will charge: econ step
/// `current_econ_tick + 1` less the settle's ticks, never negative. Between
/// passes `current_econ_tick` is the step the last pass ran at — straight
/// after the settle and after a load alike (`econ_tick_after_live_steps`).
int research_next_age_quarter(const world& w);

/// The price index the world's current quarter charges (`research_price_ppm_at`
/// of `research_age_quarter`). Every priced cost the pass, the projection and the
/// panel show reads this one value.
std::int64_t research_price_ppm(const world& w, const research_params& p = {});

/// BL-1324: the economy measure RP scale with — the summed `income` of the
/// PREVIOUS quarter's filed return (`returns[size - 2]`; none before two are
/// filed) of every corporation whose home nation is @p nation, in
/// milli-credits (integer and saturating, so the unordered corporation walk
/// cannot reorder or overflow the sum). Negative incomes count as zero. Not
/// the latest return: the research pass runs in the tick that filed it, and
/// FINANCE.md § The monthly return holds that no branch reads a return
/// during the tick that writes it.
std::int64_t nation_economy_milli(const world& w, entity_id nation);

/// RP are held in MILLI-RP, an integer: a pool accrues small increments for
/// years, and a float pool stops registering them once it is large.
inline constexpr std::int64_t k_milli_per_rp = 1000;

/// One nation's tech state.
///
/// BL-1612: TWO TREES, ONE POOL, ONE QUEUE. The Early Space tree (`io::es`) has
/// its own held set and its own queue tail beside the Digitisation ones, and both
/// are paid from the one pool. RESEARCH.md gives a nation one pool and one queue
/// ("RP flow to the head of the queue"), so the two tails are ONE LOGICAL QUEUE:
/// every Digitisation entry stands ahead of every Early Space entry, and the pool
/// reaches `es_queue` only once the Digitisation tail has no entry waiting on
/// funding. Stored as two vectors rather than one tagged one so that every
/// existing reader of `queue` (an `io::dg` index: the panel, the AI, the play log)
/// stays exactly as it was, and a world with no Early Space progress is the same
/// bytes and the same hash it was before this tree could be researched.
struct nation_tech_state
{
    std::bitset<io::dg::node_count> held;           ///< Nodes held, by `io::dg` index.
    std::int64_t                    pool_milli = 0; ///< RP in hand (milli-RP); the head's progress.
    std::vector<std::uint16_t>      queue;          ///< Node indices, head first.
    std::bitset<io::es::node_count> es_held;        ///< BL-1612: Early Space nodes held, by `io::es` index.
    std::vector<std::uint16_t>      es_queue;       ///< BL-1612: Early Space node indices, behind `queue`.

    bool es_empty() const { return es_held.none() && es_queue.empty(); }
    bool empty() const { return held.none() && pool_milli == 0 && queue.empty() && es_empty(); }
};

/// What `enqueue_node` did.
enum class enqueue_result : std::uint8_t
{
    queued = 0,      ///< The node (and any unheld requirements ahead of it) was queued.
    already_held,    ///< Nothing to do.
    already_queued,  ///< Nothing to do.
    refused_pair,    ///< The node, or every route to it, crosses a pick-one pair whose
                     ///< other side is held or queued. Nothing was queued.
    invalid,         ///< Unknown nation or out-of-range node. Nothing was queued.
    refused_locked,  ///< BL-1612: an Early Space node whose age is not open to the nation -
                     ///< the gate into space unmet, or its branch not keyed. Nothing was queued.
};

/// One nation's accrual this quarter — reported, not stored.
struct research_accrual
{
    entity_id    nation       = null_entity;
    float        line_share   = 0.0f; ///< The research line's share of the treasury this quarter.
    float        line_spend   = 0.0f; ///< Credits it actually spent: min(share, what the queue owes).
    std::int64_t owed_milli   = 0;    ///< RP the queue still owed before this quarter's accrual.
    int          universities = 0;
    int          institutes   = 0;
    float        multiplier   = 1.0f; ///< `research_multiplier`: 1 + the held national-research shares.
    double       economy      = 0.0;  ///< BL-1324: the economy measure, credits (`nation_economy_milli` / 1000).
    std::int64_t price_ppm    = 1'000'000; ///< BL-1324: the price index this quarter charged.
    std::int64_t rp_milli     = 0;    ///< Milli-RP added to the pool.
    int          completed    = 0;    ///< Nodes completed this quarter.
};

/// The cost of node @p node under @p p at the price index @p price_ppm
/// (`research_price_ppm`; IGNORED since BL-1872 - the cost is flat), in milli-RP
/// (0 for an unknown node). The enqueue planner compares routes at the
/// opening price: the index scales every node alike, so it cannot change a choice.
std::int64_t node_cost_milli(int node, const research_params& p = {},
                             std::int64_t price_ppm = 1'000'000);

/// RP (as milli-RP) the line converts @p credits into, before the multiplier:
/// the linear and sqrt terms only (no base, no buildings).
std::int64_t line_rp_milli(float credits, const research_params& p = {});

/// The credits the line must spend to convert into @p milli RP — the inverse
/// of `line_rp_milli` (+infinity when the line converts nothing).
double line_credits_for(std::int64_t milli, const research_params& p = {});

/// Whether @p nation holds node @p node. Unknown nation or index: false.
bool nation_holds(const world& w, entity_id nation, int node);

/// Whether @p corp's home nation holds node @p node — the read a corporation's
/// technology goes through (RESEARCH.md § Who holds technology).
bool corp_nation_holds(const world& w, entity_id corp, int node);

/// Whether every requirement group of @p node has a held member for @p nation.
bool node_requirements_met(const world& w, entity_id nation, int node);

/// Whether a quest's deed is met. Non-quest nodes: true. A quest's deed has a
/// machine form or is declared unread (`io::dg::node::deed_waits_on`, from the
/// store's `deed_effect`); an unread deed reads false, so its quest waits in
/// the queue. The five Digitisation deeds are read off the nation's deed record
/// (nation_deeds.hpp, BL-1968).
bool deed_met(const world& w, entity_id nation, int node);

/// BL-1968: what @p nation's held nodes scale the propellant of a launch by
/// (subject `launch_propellant`). 1 for a nation holding none.
float launch_propellant_scale(const world& w, entity_id nation);

/// BL-1968: a muster or refit of @p days in @p nation's hands (subject
/// `muster_time`), rounded to the day and at least 1. The table's own days for a
/// nation holding none. An order under way keeps the days it was given.
int nation_muster_days(const world& w, entity_id nation, int days);

/// Queue @p node for @p nation with its unheld requirements ahead of it —
/// every group, the cheapest member where a group offers a choice (cheapest =
/// fewest RP to reach, its own unheld path included; ties to the lower store
/// index), recursively (RESEARCH.md § The research queue). Refuses — mutating
/// nothing — when the node or its only routes cross a pick-one pair whose
/// other side is held or queued.
enqueue_result enqueue_node(world& w, entity_id nation, int node);

// ---------------------------------------------------------------------------
// Node effects (BL-1274) — RESEARCH.md § Effects no system reads yet
// ---------------------------------------------------------------------------
// The store (docs/economy/tech/digitisation_tree.json) gives every node a list
// of machine effects, rendered into `io::dg::effects`. Which of them CODE reads
// is declared HERE (`classify_effect`), and nation_tech_harness's R1 audit
// fails when the store and this declaration disagree — so a node never
// silently does nothing: it moves its lever or is listed as waiting for one.
//
// FOLD ORDER. A nation's held set is a bitset with no earn order, so every
// fold over held effects runs in NODE-INDEX order (then the node's own effect
// order) — deterministic, and it needs nothing saved.
// ---------------------------------------------------------------------------

/// What a modifier is being asked about: the thing at the read site. A
/// modifier's scope matches when it is "all", or names this target's resource
/// ("resource:<good>"), recipe group ("group:<group>"), recipe
/// ("recipe:<name>"), building type ("building:<type>") or named extraction
/// site ("site:<farm|fishing_wharf|well>", `extraction_site_name`).
struct effect_target
{
    int              resource = -1;   ///< resource_type index, or -1.
    std::string_view group;           ///< recipe::group, or empty.
    std::string_view recipe;          ///< recipe::name, or empty.
    std::string_view site;            ///< A named extraction site, or empty.
    building_type    building = building_type::none;
    /// Match ONLY effects scoped to this target — "all" does not match. The
    /// University term uses it, so a nation-wide research share is not
    /// applied to it twice.
    bool             scoped_only = false;
};

/// The named site an extraction site of @p target is, where a node can name it:
/// "farm" (produce from a deposit), "fishing_wharf" (produce with no deposit),
/// "well" (water with no deposit); empty otherwise (Mines and Oil Platforms are
/// scoped by their resources). @p depositless is placement_rules'
/// is_depositless_site for the site's tile.
std::string_view extraction_site_name(resource_type target, bool depositless);

/// How code treats one effect row. Two states, no third (RESEARCH.md): a
/// system reads it, or it is declared unread.
enum class effect_reading : std::uint8_t
{
    read = 0,  ///< A consumer reads it: the held node moves its lever.
    unread,    ///< Declared unread: waits on a system named in `declared_unread_systems`.
    invalid,   ///< The store and this code disagree (unknown subject/scope/key/system,
               ///< an unlock naming nothing, a modifier on an unwired subject).
};

/// The code's declaration for one effect row. @p reg, when given, also checks
/// that an unlock names a recipe the registry carries and a group/recipe scope
/// names one; without it those are judged by shape alone.
effect_reading classify_effect(const io::dg::effect& e, const recipe_registry* reg = nullptr);

/// The systems the code declares effects (and deeds) may wait on — the
/// closed list an `unread` row's `waits_on` must come from.
const std::vector<std::string_view>& declared_unread_systems();

/// Whether code reads modifiers on @p subject (extraction_rate,
/// processing_yield, logistics_cost, national_research).
bool modifier_subject_read(modifier_subject subject);

/// The research multiplier a nation's held nodes give: 1 + the sum of every
/// held *+N% national research* share (subject national_research, scope
/// "all", op add), folded in node-index order.
float research_multiplier(const world& w, entity_id nation);

/// The research points a month one running building of @p type makes @p nation: its authored
/// rate, the University factor and the national multiplier (RESEARCH.md § Research points).
/// 0 for a type that makes none. The accrual's own terms, so a card cannot disagree with it.
float research_points_per_building(const world& w, const research_params& p, entity_id nation,
                                   building_type type);

/// What building @p bid adds a month as it stands: the rate above at its condition, 0 while it
/// does not run (a site, mothballed, idled, or unstaffed) - the accrual's own test.
float building_research_points(const world& w, const research_params& p, entity_id bid);

/// A nation's held-node modifiers on @p subject whose scope matches @p target,
/// applied to @p base in node-index order. The hook the economy calls where a
/// node moves a scalar. A nation holding nothing returns @p base untouched —
/// the same bits, no arithmetic — so a world where nothing is held is
/// bit-identical to one with no effect layer at all. BL-1613: the Early Space
/// held set's modifier rows fold after the Digitisation ones, in their own
/// node-index order.
///
/// KNOWN GAP: the read sites apply these to the TICK (the draw, the credited
/// output, the priced leg); the profitability estimates building_profit.cpp and
/// corp_ai.cpp score with (`estimate_prospective_profit`, the scorer's margins)
/// do not fold processing_yield in, so the AI under-prices a held yield node.
/// Deliberate for now (BL-1274 fix round): the AI's margins are not this
/// item's to move.
float nation_scalar(const world& w, entity_id nation, modifier_subject subject,
                    const effect_target& target, float base);

/// BL-1966 (MILITARY.md § Technology and strength): the per-mille @p nation's held nodes put on
/// its forces' strength, 1000 exactly when it holds none. A land unit's scales the hits it deals
/// and the hits it absorbs, with the attacking bonus on a battle's attacking side only; a wing's
/// and a ship's scale the strength their day is worth.
///
/// NOT folded into `unit_strength` (unit_roster.hpp), which stays the unit alone. The PUBLIC
/// figure - what a rival weighs a war on, and what the ledgers show - is that scaled by this:
/// `public_unit_strength` (military_estimate.hpp; Ben, 2026-12-29).
int land_tech_permille(const world& w, entity_id nation, bool attacking);
int wing_tech_permille(const world& w, entity_id nation);
int ship_tech_permille(const world& w, entity_id nation);

/// BL-1275: what node @p node's OWN read modifiers on @p subject do to @p base
/// at @p target — the `nation_scalar` fold over that one node's rows, as if it
/// were the only node held. @p base back untouched for a node with no matching
/// read row (an unread effect moves nothing, so it relieves nothing). The
/// nation research AI prices a candidate's relief with it.
float node_scalar_at(int node, modifier_subject subject, const effect_target& target,
                     float base = 1.0f);

/// BL-1275: whether node @p node carries a read `mechanic` effect keyed @p key.
bool node_has_mechanic(int node, std::string_view key);

/// Whether @p nation may use the mechanic @p key: true when no node carries a
/// read `mechanic` effect with that key, else true only once the nation holds
/// one that does.
bool nation_mechanic(const world& w, entity_id nation, std::string_view key);

/// BL-1592: whether @p nation holds a node carrying the read `mechanic` key
/// @p key - the query every space unlock goes through, with a constant from
/// space_tech_keys.hpp. Unlike `nation_mechanic`, a key no held node carries is
/// CLOSED: an unknown key is false for every nation. A far-space key
/// (`space_keys::far_space`, the Early Space tree's) is answered from the Early
/// Space held set (BL-1612). Pure; unknown nation: false.
bool nation_has_mechanic(const world& w, entity_id nation, std::string_view key);

/// BL-1607: the Early Space tree (`io::es`, early_space_tree_data.hpp) is keyed
/// branch by branch by the Digitisation quests (RESEARCH.md: Quests key the next
/// age). The `io::dg` index of the quest whose `keys_next_branch` names Early
/// Space branch @p es_branch (an `io::es::branches` index), or -1.
int early_space_branch_key_node(int es_branch);

/// Whether Early Space branch @p es_branch is keyed for @p nation: it holds the
/// Digitisation quest that keys it - or, under the STAND-IN (BL-1612; see
/// nation_tech.cpp `branch_keyed_in`, the one place it lives), the nation holds the
/// quest's own requirement (its cluster's major). The KEY half of a branch's availability only; the gate half is
/// `nation_meets_space_gate`.
bool early_space_branch_keyed(const world& w, entity_id nation, int es_branch);

// ---------------------------------------------------------------------------
// BL-1612 - the Early Space tree is researchable (ERAS.md § Far-space technology)
// ---------------------------------------------------------------------------

/// The Era 1 -> Era 2 gate (ERAS.md § Era 1 -> Era 2 gate - space access), PURE:
/// @p nation holds Rocketry (the `space_dispatch` mechanic), owns a completed,
/// standing, STAFFED (workforce_assigned > 0) Launchpad on its home body
/// (`space_home_body_of`), and a market on that body holds at least
/// `p.space_gate_min_propellant` propellant on its shelf. Unknown nation: false.
bool nation_meets_space_gate(const world& w, entity_id nation, const research_params& p = {});

/// BL-1613: the gate's three conditions, each reported, so a surface can name the
/// one that is missing. `met()` is exactly `nation_meets_space_gate`. Pure; unknown
/// nation: all false.
struct space_gate_status
{
    bool rocketry   = false; ///< Holds the node carrying `space_dispatch` (Rocketry).
    bool launchpad  = false; ///< A completed, standing, staffed Launchpad of its own on its home body.
    bool propellant = false; ///< A home-body market holds the dial's propellant on its shelf.
    bool met() const { return rocketry && launchpad && propellant; }
};
space_gate_status nation_space_gate_status(const world& w, entity_id nation,
                                           const research_params& p = {});

/// Whether @p nation holds Early Space node @p es_node. Unknown nation or index: false.
bool nation_holds_early_space(const world& w, entity_id nation, int es_node);

/// Whether Early Space node @p es_node is AVAILABLE to @p nation: not held, the
/// gate met, its branch keyed, and every one of its requirement groups held.
/// (A quest also waits on its deed in the queue; every Early Space deed is unread.)
bool early_space_node_available(const world& w, entity_id nation, int es_node,
                                const research_params& p = {});

/// The cost of Early Space node @p es_node - `node_cost_milli`'s arithmetic over
/// the Early Space node's cost units. 0 for an unknown node.
std::int64_t early_space_node_cost_milli(int es_node, const research_params& p = {},
                                         std::int64_t price_ppm = 1'000'000);

/// Queue Early Space node @p es_node for @p nation, with its unheld requirements
/// (all in its own branch: the tree has no choice group and no pick-one pair)
/// ahead of it, on `es_queue` - behind every Digitisation entry. Refused with
/// `refused_locked`, mutating nothing, unless the gate is met and the node's
/// branch is keyed. The pool pays an entry only while it is available.
enqueue_result enqueue_early_space_node(world& w, entity_id nation, int es_node,
                                        const research_params& p = {});

/// BL-1613: what `enqueue_early_space_node` WOULD do, mutating nothing - the same
/// planner, so the panel's preview cannot disagree with the press. On `queued`,
/// @p plan (optional) receives the entries it would append, in queue order.
enqueue_result preview_enqueue_early_space(const world& w, entity_id nation, int es_node,
                                          std::vector<std::uint16_t>* plan = nullptr,
                                          const research_params& p = {});

/// BL-1613: `queued_dependents` over the Early Space tail - @p es_node, then every
/// later tail entry that needs it. Empty when it is not queued. Pure.
std::vector<std::uint16_t> queued_early_space_dependents(const world& w, entity_id nation, int es_node);

/// BL-1613: take @p es_node off the Early Space tail with every later tail entry
/// that needs it (the toggle a press on a queued node makes). The pool stays.
/// Returns how many entries were removed (0 = nothing touched).
int unqueue_early_space_with_dependents(world& w, entity_id nation, int es_node);

/// BL-1613: `node_scalar_at` for Early Space node @p es_node's own read modifier
/// rows - the rival research picker prices an Early Space candidate's relief with it.
float early_space_node_scalar_at(int es_node, modifier_subject subject, const effect_target& target,
                                 float base = 1.0f);

/// Whether @p corp may build @p type: true unless a node with a read
/// `unlock_structure` effect naming the type is not held by the corp's home
/// nation. The single read point the placement check and the construction
/// door share. No Digitisation node unlocks a structure the registry carries
/// (the Nuclear Plant and the Container Port are unread), so every type is
/// open to every nation. `null_entity` = open. BL-1582: the one exception is
/// the Astronaut Training Centre, which opens with the `astronaut_training`
/// mechanic key (Rocketry; `nation_has_mechanic`).
bool structure_unlocked(const world& w, entity_id corp, building_type type);

/// The recipes a read `unlock_recipe` effect names, in tree order. They are the ones
/// recipes.lua must author `research_opened`, which nation_tech_harness checks.
std::vector<std::string> research_opened_recipes();

/// The recipe counterpart of `structure_unlocked`, same contract: the build
/// door, the retool door, the corp scorer and the selection panel all ask it.
/// A recipe named by a read `unlock_recipe` effect is closed until the corp's
/// home nation holds the node. Only Wind Power names one today: the propellant
/// routes are open to every nation (Ben, 2026-10-10 — Propellant Synthesis is a
/// yield bonus), and fertiliser, plastics and microchips are unread.
/// What a door may LIST for @p viewer. `recipe_unlocked` reads a null actor as open, for
/// a caller with no nation to ask after. A viewer with none (a spectator: nobody is
/// seated) holds no node, so what research opens is not offered to it.
/// The goods a goods list names for @p viewer (Ben, 2026-12-13: "hide goods that haven't been
/// unlocked yet"). A good is known once any of these holds: a recipe offered to the viewer makes
/// it, and the viewer's home nation holds that recipe's mechanic key, if it names one; it is a
/// good the ground yields (`placement_rules::k_extractable`); or some market holds it on its
/// shelf - a good a rival makes and sells is one the viewer can see and buy. A retired good
/// (`is_retired_good`) never is. A null viewer (a spectator) knows every live good.
/// Pure: one pass over the recipes and the markets.
std::bitset<resource_count> goods_known_to(const world& w, const recipe_registry& reg, entity_id viewer);

bool recipe_offered(const world& w, const recipe_registry& reg, entity_id viewer,
                    std::uint16_t recipe_id);

/// The display name of the first node whose `unlock_recipe` opens @p recipe ("Offshore
/// Drilling"), or empty where no node names it: what a locked method says it waits for.
std::string_view recipe_unlock_node_name(std::string_view recipe);

bool recipe_unlocked(const world& w, const recipe_registry& reg, entity_id corp,
                     std::uint16_t recipe_id);

/// The quarterly research pass, once per economy tick from the nation step:
/// for every nation (ascending id) accrue RP — the academic-research line pays
/// min(its share of the treasury, the credits that buy the RP its queue still
/// owes) as a direct expenditure (the garrison-upkeep precedent), converted by
/// the `research_params` conversion; STAFFED Universities and research
/// institutes (workforce_assigned > 0) and the per-nation base add RP at no treasury cost — scaled by
/// `research_multiplier`, then flow the pool down the queue: the head completes
/// when its cost is met and the remainder flows on; a quest with an unmet deed
/// (or an entry whose requirements are not yet held) is passed over and stays
/// queued. An empty queue lets the pool wait and spends no treasury.
///
/// A nation's entry in `world::nation_tech` is created only when it has
/// something to hold (RP, a queue, a held node), so a world where nothing
/// researches carries an empty map.
///
/// @param out Optional per-nation rows, ascending nation id (every nation).
void advance_research(world& w, const research_params& p = {},
                      std::vector<research_accrual>* out = nullptr);

/// Only the queue half of `advance_research` for one nation — no accrual.
/// Exposed so a harness can drive the queue semantics with a hand-set pool.
/// @return Nodes completed.
int flow_research_queue(world& w, entity_id nation, const research_params& p = {});

// ---------------------------------------------------------------------------
// The research panel's reads and the queue edits (BL-1276)
// ---------------------------------------------------------------------------

/// What `enqueue_node` WOULD do for @p nation and @p node, mutating nothing.
/// On `queued`, @p plan (optional) receives the entries it would append, in
/// queue order — the node's unheld requirements, then the node. The same
/// planner `enqueue_node` runs, so the preview cannot disagree with the press.
enqueue_result preview_enqueue(const world& w, entity_id nation, int node,
                               std::vector<std::uint16_t>* plan = nullptr);

/// The milli-RP @p nation accrues in a quarter while its queue owes more than
/// that quarter brings: the base, its buildings and the research line at its
/// whole share of the current treasury, times the multiplier. Read-only — the
/// same arithmetic `advance_research` applies, not a second formula.
std::int64_t estimate_rp_per_quarter_milli(const world& w, entity_id nation,
                                           const research_params& p = {});

/// For each entry of @p nation's queue (in queue order), the quarter it is
/// projected to complete in — 1 = the next quarterly pass — or -1 when it does
/// not complete within @p horizon_quarters (a quest waits on its deed, and an
/// entry needing it waits with it). Runs the quarterly pass's own accrual and
/// queue flow on a COPY of the state, holding the treasury where it stands.
/// BL-1613: the entries are the ONE logical queue - every `queue` entry, then
/// every `es_queue` entry - so the result has `queue.size() + es_queue.size()` rows.
std::vector<int> project_queue_arrivals(const world& w, entity_id nation,
                                        const research_params& p = {},
                                        int horizon_quarters = 1440); // ticks: 120 years of months (BL-1642; was 480 quarters)

/// Drop the LAST entry of @p nation's queue - the Early Space tail's last when it
/// has one (BL-1613: one logical queue). False (nothing touched) when both are empty. The pool is untouched: it is the head's progress.
bool remove_last_queued(world& w, entity_id nation);

/// What `unqueue_with_dependents` would take off @p nation's queue for @p node,
/// in queue order: the node, then every LATER entry that needs it — an entry
/// with a requirement group whose members include a removed entry and none of
/// which is held or still queued ahead of it. Empty when @p node is not queued.
/// Pure: reads the queue, mutates nothing.
std::vector<std::uint16_t> queued_dependents(const world& w, entity_id nation, int node);

/// Take @p node off @p nation's queue together with every later entry that
/// needs it (`queued_dependents`) — the toggle a press on a queued node makes
/// (NR-1033). The rest of the queue keeps its order; the pool stays. Returns how
/// many entries were removed (0 = nothing touched: the node was not queued).
int unqueue_with_dependents(world& w, entity_id nation, int node);

/// Empty @p nation's queue, the Early Space tail with it (BL-1613). False (nothing
/// touched) when both are already empty.
/// The pool stays, so nothing researched is stranded (RESEARCH.md § The research
/// queue: the pool IS the head's progress).
bool clear_research_queue(world& w, entity_id nation);

/// THE HANDOVER (RESEARCH.md § Who holds technology: no nation opens ahead in
/// technology). Empties every nation's tech state — pool, queue and held set —
/// so play opens with `world::nation_tech` empty. Called at the end of the
/// campaign settle (`run_settle`, and the harness mirror of it): the settle's
/// ticks run the nation step like any other, so Universities, institutes and
/// the base accrue through it; none of that may carry into play.
void clear_research_at_handover(world& w);
