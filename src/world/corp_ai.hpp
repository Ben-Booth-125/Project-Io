#pragma once

#include "components.hpp"
#include "corp_command.hpp"
#include <map>
#include <set>
#include "entity.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <map>
#include <string>
#include <utility>
#include <vector>

struct world;
class recipe_registry;
struct economy_report;
struct building_report;

// ---------------------------------------------------------------------------
// Corp AI stage A — the scored utility layer (BL-202, AI_OPPONENT.md § 5)
// ---------------------------------------------------------------------------
// Per-corp strategic evaluation over a bounded candidate set, scored with
// existing estimators only, applied through the corp-command seam. Runs inside
// run_economy_step after the BL-079 reflex tier (tier 0). Deterministic by
// construction: sorted iteration, lowest-id tie-breaks, and the only
// "randomness" is a per-corp hash used as a fixed personality jitter.

// ---------------------------------------------------------------------------
// Standing — what a corporation's position is measured in (BL-700)
// ---------------------------------------------------------------------------
// AI_OPPONENT.md § "Standing — what the margin is measured in". Ben, 2026-08-31:
// a corporation's standing is "an aggregate of net worth, research, military
// strength… maybe others too".
//
// Balance alone is the wrong measure and would misread the game constantly — a
// corp that has just spent its treasury on a smelter is not behind, and a corp
// hoarding cash while its rivals arm is not ahead. Everything in the codebase
// measures balance today; this is the one quantity that does not.
//
// NOT `standing.hpp`'s `corp_standing`, and the two are worth telling apart
// because the word is overloaded. That one is a DISCLOSURE-GATED PROFILE for
// the Corporations panel — reach, capital, market share, each shown or withheld
// by the observed firm's own filing status. This one is a single scalar the
// scorer compares corps by, computed from full world state with no visibility
// filter at all, and it is deliberately NOT player-facing: a coalition scores
// against it, and what the player may READ about a rival is that other type's
// question. Hence `standing_index` rather than a second `corp_standing`.

/// The components of the composite standing index.
///
/// APPEND-ONLY, and that is the point of the enum rather than three named
/// fields: Ben's wording left the list deliberately open, so a FOURTH COMPONENT
/// MUST BE AN ADDITION, NOT A REWRITE. Adding one is four edits and no
/// restructuring — an enumerator here (appended, never inserted), one more
/// initialiser in `corp_ai_params::standing_weights`, one `case` in
/// `corp_ai.cpp`'s measurement switch, and a label in
/// `standing_component_name`. Nothing sums the components by hand: the weighted
/// total is a loop over this enum, so no arithmetic anywhere has to change.
enum class standing_component : uint8_t
{
    economic = 0, ///< Net worth: cash + the assessed value of buildings and held stock.
    research,     ///< Zero since BL-1273: the nation holds technology, not the firm.
    military,     ///< Summed `unit_strength` over the corp's fielded units.
};

/// One past the highest component — the count every array here is sized by.
/// Bound to the append-only rule above: appending a component moves this with it.
inline constexpr std::size_t standing_component_count =
    static_cast<std::size_t>(standing_component::military) + 1;

/// Canonical prose label for a component ("economic", "research", "military").
const char* standing_component_name(standing_component c);

/// Tunables for the stage-A scorer. Defaults are the accepted-design values;
/// a harness may tighten them to force behaviour into few ticks.
struct corp_ai_params
{
    /// Corp c evaluates when tick % k == index(c) % k. ONE: every actor decides every month
    /// (Ben, 2026-11-14: "AI decisions take place over months rather than years"; was 12).
    int   cadence_k       = 1;
    /// Ben, 2026-11-14: an embargo's enactment or repeal keeps a quarterly clock, staggered
    /// by the same index. (A declaration is checked DAILY: score_nation_declarations_day.)
    int   embargo_k       = 3;     ///< months between a nation's embargo turns (Ben: quarterly)
    /// BL-711: build-site pre-filter width, PER RESOURCE - not a global cap.
    ///
    /// It was `top_m_sites = 8`, a global top-M over deposit x affinity x
    /// demand_weight. Deposit magnitudes span three orders, so all 8 rows came
    /// back iron_ore and clay, peat, sand, hides and fibre were never candidates
    /// anywhere, for any corp, in any world (AI_OPPONENT.md - Selection must be
    /// scale-free). Per-resource, every extractable reaches the scorer and the
    /// scorer decides, which is what the scorer is for.
    ///
    /// 2 rather than 1 deliberately: one site per resource is a single point of
    /// failure against the placement and glut vetoes downstream, so a resource
    /// whose best tile is unbuildable would silently lose its whole category
    /// again - the same second-chance argument as BL-712's per-group build
    /// candidates. Upper bound on the returned list is K x extractables, ~36
    /// today against the old flat 8. 0 disables enumeration entirely.
    int   top_k_sites_per_resource = 2;
    /// BL-440: how hard an UNMET RECIPE INPUT pulls a site's suitability up.
    ///
    /// A tile offers every extractable deposit it carries as a candidate target,
    /// not just its richest, and this weights those candidates by what the economy
    /// cannot currently get. Without it, a resource that is common but rarely
    /// dominant is structurally unmineable: it loses every richness comparison it
    /// is ever entered into, so no scorer ever picks it, however badly a recipe
    /// wants it. Measured 2026-08-17: SEVEN wanted inputs sat on 200+ tiles apiece
    /// with zero sites named for them, one of them on 16,361 tiles.
    ///
    /// Deliberately NOT routed through the price signal, which cannot work here:
    /// a processor must be RUNNING to bid a scarce input's price up, and it cannot
    /// run without that input. The deadlock is the defect, so the pull is taken
    /// from the recipe graph, which is a static, deterministic world fact.
    ///
    /// Self-limiting by construction — the bonus divides by the sites already
    /// targeting the resource, so it decays as the shortage is answered rather
    /// than driving the whole map onto one good. 0 restores pre-BL-440 behaviour.
    float input_demand_pull = 4.0f;
    float theta           = 0.15f; ///< Hysteresis: beat do-nothing/incumbent by this relative margin.
    int   cooldown_evals  = 12;    ///< Evals a touched building holds before re-dialling: a year of monthly evaluations (was 4 yearly ones).
    int   max_builds      = 1;     ///< Constructions per corp per evaluation.
    /// BL-1651 (NATIONS.md § 3, "A rich nation builds more", Ben 2026-11-14): max_builds
    /// binds a CORPORATION only. A nation has no build limit - it takes every build the
    /// solvency gate admits, best first.
    /// BL-1651 (MILITARY.md § Force sizing): the force target's surplus is the uncommitted
    /// treasury above this many months of the nation's running bill (expenditure,
    /// maintenance and wages, averaged over a year of returns). First cut: a year.
    float surplus_bill_months = 12.0f;
    int   max_dials       = 3;     ///< Dial changes (recipe/workforce/idle/resume) per evaluation.
    int   max_trades      = 1;     ///< Manual-trade pins/unpins per corp per evaluation (BL-1267; was BL-293's order-book budget). The reserve correction is free of it.
    /// BL-1267 (a rival sets its own trades, AI_OPPONENT.md § 11): the share of
    /// the trade points a corporation MAKES that its manual trades may hold
    /// together; the rest stays with auto. A pin is sized to what its
    /// destination absorbs and capped by what this leaves. First cut, 0.5.
    float trade_pin_share = 0.5f;
    int   max_dispatches  = 1;     ///< Directed convoy dispatches per corp per evaluation (BL-600).

    /// BL-409 — spectator mode: the session has no human seat.
    ///
    /// The standing prohibition on auto-acting strategically covers the
    /// PLAYER'S corp, and it protects that corp *because a human owns it*.
    /// Under spectate nobody does, so the rule's precondition is absent rather
    /// than excepted, and every corp evaluates on the same staggered cadence —
    /// including `world::player_entity`, which degrades to a camera/ledger
    /// anchor with no ownership meaning. Default false: an ordinary played
    /// session is unchanged, byte for byte.
    bool  spectating      = false;

    /// Ben, 2026-12-23 (a trial: "Try monthly updates"): rivals choose their roads one after
    /// another on the network the month opened with, and every road is laid at the end of the
    /// pass, in the order chosen, with one rebuild of the paths. Off: each road stands before
    /// the next rival decides. The road's price is held back from its nation's later spending
    /// that month; a road refused when it comes to be laid (its ground claimed by an earlier
    /// one) costs nothing. PLAY ONLY: while `spectating` it is not read, so generation's
    /// settle, and every opening world, stays as it was.
    bool  roads_together  = false;

    // --- Trading (BL-293). DELIBERATELY CONSERVATIVE FIRST CUT, AND TUNABLE ---
    // "Can trade" is not "trades well": a scorer that dumps stock at the floor
    // price is worse than one that does not trade at all, because it drags the
    // resolved price down for everyone including itself. So the rule here is the
    // narrowest one that is still genuine trading — list what has visibly piled
    // up, and refuse to sell it cheap — and it is expressed as two numbers rather
    // than as a market strategy, so tuning it is a data change. A real strategy
    // (reading price trend, timing releases, targeting a rival's shortage) is a
    // later item; see AI_OPPONENT.md.

    /// Stock a corp holds on a body before any of it is considered surplus worth
    /// listing. Well above a processor's per-tick input draw, so the trade
    /// candidate cannot compete with feeding the corp's own chain — the pool has
    /// to have genuinely accumulated.
    float trade_hold_threshold = 50.0f;

    /// Scale on the trade candidate's score (expected cash at the floor over the
    /// excess). It was `trade_release_fraction`, the share of the excess one
    /// order listed; BL-1201 (orders are price floors) made the order uncapped,
    /// so nothing is sized any more, and the factor survives only so the score
    /// keeps the scale it had. Trade candidates compete only inside their own
    /// family budget, where a common factor cannot reorder them.
    float trade_score_fraction = 0.5f;

    /// Floor price as a multiple of the market's BASE price. The floor is a
    /// reservation price — an order whose floor exceeds the resolved price holds
    /// its stock rather than selling (market_clearing.cpp § auto-clear) — and the
    /// resolved price pegs at 0.25× base on a glutted market (the price-band
    /// floor). So 0.25 IS the band floor: the lowest price the market can ever
    /// resolve, which means surplus always clears at whatever it does resolve.
    /// Anything above 0.25 makes the corp hold on a deep glut — a strategy call,
    /// not a default. Note the sell-candidate score (corp_ai.cpp) is valued at
    /// the floor, so this multiple scales trade-candidate scores with it; the
    /// conservative estimate stays honest.
    float trade_floor_multiple = 0.25f;

    /// Solvency reserve floor = max(floor_constant, floor_wage_mult × the corp's
    /// per-tick wage bill). A tick is one month (BL-1642), so the default is six
    /// months (two quarters) of wages — the accepted design's "≈ 2× quarterly wage bill".
    float floor_wage_mult = 6.0f; ///< BL-1642: six months of wages, the two quarters.
    float floor_constant  = 50.0f / 3.0f; // BL-1751 currency rescale (was 50)

    /// Seed folded into the per-corp personality hash. The world does not store
    /// its generation seed, so this is supplied by the caller (0 by default —
    /// the corp id alone still yields a stable, campaign-constant jitter).
    uint64_t personality_seed = 0;

    /// Predictive-spending horizon padding (AI_OPPONENT.md §2B): a build's
    /// forecast horizon is its own build_duration_ticks (post-completion,
    /// so the projection lands after the building is live) plus this many
    /// ticks for "one clearing pass": a quarter, the span the forecast weighs
    /// demand over (forecast_glut_multiplier).
    int forecast_clearing_ticks = k_econ_ticks_per_quarter;

    // --- Standing (BL-700). WEIGHTS ARE DATA, SO TUNING IS A DATA CHANGE ------
    //
    // Indexed by `standing_component`, and the array (rather than three named
    // floats) is what keeps a fourth component an addition: one more
    // initialiser here and the weighted sum in corp_ai.cpp picks it up
    // untouched.
    //
    // EVERY WEIGHT IS "CREDITS PER UNIT OF THIS COMPONENT", so the composite is
    // denominated in credits and stays legible: a corp's standing reads as a
    // sum of money it holds, money it has spent reaching a research level, and
    // money it has spent putting an army in the field. Three components in
    // three unrelated units cannot be added without SOME conversion, and a
    // conversion nobody can state is a magic number; this one anyone can check.
    //
    // The defaults below are DERIVED FIRST CUTS, not tuned values — each is an
    // anchor read off the shipped `scripts/economy.lua`, and each is stated so
    // it can be argued with. None has been calibrated against play; the
    // coalition layer that scores against this composite is the thing that will
    // want them revisited.
    std::array<float, standing_component_count> standing_weights = {
        // ECONOMIC — 1.0. Net worth is already in credits; it is the unit the
        // other two convert INTO, so this weight is 1 by definition and moving
        // it is really a rescaling of the other two.
        1.0f,
        // RESEARCH — 25 credits per point. Anchored on the retired per-corp
        // `science` float (a research institute's 1.0/tick against its 25
        // credits/tick of upkeep). That float retired with BL-1273 (the nation
        // holds technology), so the component reads 0 and this weight
        // multiplies nothing; it is kept so a corporation research stake —
        // RESEARCH.md's open question — lands as data, not a rewrite.
        25.0f / 3.0f, // BL-1751 currency rescale (was 25)
        // MILITARY — 1.35 credits per point of `unit_strength`. The anchor is
        // the SUSTAINED cost of a fielded regiment over its service life, not
        // its one-off raise price: `unit_upkeep` pays `credits_per_head` (0.15)
        // x `hire_batch_manpower` (50) = 7.5 credits of wages per tick, and
        // `value_anchor.cpp` asserts the goods half of the same vector at
        // ~2 x wage — so keeping one regiment in the field costs ~22.5 credits
        // a tick, all in. Over a 300-tick campaign that is ~6,750 credits
        // against the 5,000 `unit_strength` a fully-supplied Levy Spear stands
        // at, and 6750/5000 = 1.35.
        //
        // THE HORIZON IS THE REAL TUNABLE HERE, and it was chosen by
        // measurement rather than taste. A hundred ticks gives 0.45, and 0.45
        // was measured to reorder the field on NO seed — because corps come out
        // bimodal at 3 regiments or 0, so adjacent pairs usually carry the same
        // military term and no weight on a uniform component can separate them.
        // At 1.35 the composite starts disagreeing with cash: a corp holding
        // three regiments and slightly negative cash outranks one holding no
        // army and slightly positive cash, which is § Standing's own stated
        // intent — *"a corp hoarding cash while its rivals arm is not ahead"*.
        //
        // IT WAS 0.02, the RAISE cost (a Levy Spear at 40 credits for 5,000
        // strength, a Rifle Regiment at 230 for 6,900, and 0.02 between them),
        // and the block that carried it flagged its own defect rather than
        // hiding it: *"this prices an army at what it cost to raise, which is
        // not what it is worth to the corp holding it... military barely
        // registers today. That is a tuning question for whoever scores
        // coalitions against this."* BL-699 (rival coalitions) is that scorer,
        // so the question came due.
        //
        // WHAT MADE IT DUE, measured rather than argued (BL-697's margin read,
        // `ai_skill_harness`, five seeds): research read 0.0 on all 35
        // corp-rows and military was quantised to {0, 5000, 10000, 15000},
        // weighting to at most 300 credits against economic values spanning
        // +/-250,000. The composite REORDERED THE FIELD AGAINST NET WORTH IN
        // NO SEED — so a coalition scoring against it would have been scoring
        // against cash with extra steps, which is the failure AI_OPPONENT.md
        // § Standing exists to prevent and calls "hardest to notice because it
        // still looks like diplomacy". Ben's ruling, 2026-09-01: raise it until
        // a fielded army can visibly change who leads.
        //
        // STILL A COST ANCHOR, not a combat valuation, because the world
        // prices no such thing yet. What changed is WHICH cost: what holding
        // an army commits a corp to, rather than what buying it took.
        1.35f / 3.0f, // BL-1751 currency rescale (was 1.35)
    };

    /// Projected supply/demand ratio at which a build's score starts to taper
    /// (>1.0 = the forecast expects the market to be adequately served) and
    /// the ratio at which it is vetoed outright (a hard glut). Linear taper
    /// between the two; ratio <= glut_taper_ratio is unpenalised.
    float glut_taper_ratio = 1.0f;
    float glut_veto_ratio  = 2.0f;

    /// BL-1981 (price ahead; AI_OPPONENT.md § 2B): the share of its revenue a new works must
    /// clear at the prices it and the plants to come will leave. 0 asks only that it pays:
    /// 0.15 and 0.35 were measured and cost rivals their Computer Works (NR-1468).
    float new_works_min_margin = 0.0f;

    /// BL-1980 (AI_OPPONENT.md § 11, "A rival saves for its Launchpad"): a rival holds its
    /// plants back for a Launchpad only when its own surplus would reach the sum within
    /// this many months. A poorer one goes on building. 0 turns the saving off.
    int launchpad_saving_months = 36;
};

/// One corporation's standing, component by component plus the weighted total.
///
/// The components are kept ALONGSIDE the total rather than collapsed into it,
/// and that is not convenience: a coalition that forms against a leader has to
/// be able to say WHY it formed, and "ahead on military" is a different
/// statement from "ahead on net worth" even when the totals match. It is also
/// what makes the weights auditable — a reader can recompute the total.
struct standing_index
{
    /// Raw, UNWEIGHTED component values, indexed by `standing_component`.
    /// Economic is in credits, research in science points, military in
    /// `unit_strength` (the x100 fixed point).
    std::array<float, standing_component_count> component{};

    /// Sum of `component[i] * p.standing_weights[i]`, in credits.
    float total = 0.0f;
};

/// The composite standing of `corp` (BL-700) — AI_OPPONENT.md § "Standing".
/// An unknown corp stands at zero on every component; this never throws.
///
/// READ POINT — BINDING, and the reason this is a free function over a const
/// world rather than something the scorer computes inline.
///
/// Standing must be read at the ECON-TICK BOUNDARY: after `apply_budget` has
/// written the closing balances and `clear_markets` has resolved the prices
/// that value held stock, and BEFORE any corp's strategic evaluation mutates
/// the world. `run_corp_strategic_step` walks corps in SORTED ID ORDER and
/// applies each one's commands as it goes, so a standing read from inside that
/// walk would answer differently for the first corp than for the last — the
/// evaluation cadence would silently become the tiebreak of every comparison
/// built on it, which is exactly the class of thing that makes a deterministic
/// simulation replay differently for a reason nobody can see. A consumer that
/// needs the whole field's standings must therefore SNAPSHOT them once at the
/// boundary and score against the snapshot; it must never call this per corp
/// from inside the walk.
///
/// DETERMINISTIC BY CONSTRUCTION, in three separate places:
///   * cash and building value walk `corporation_component::assets`, a vector
///     in authored order;
///   * held stock walks `world::corp_market_pools`, a std::map, so key-ordered;
///   * the military term accumulates `unit_strength` as an INTEGER over
///     `world::units`, which is an unordered_map — a float accumulator there
///     would make the sum depend on hash layout, since float addition is not
///     associative. This is the same guard `condition_set.cpp`'s
///     `military_strength` subject applies, for the same reason.
standing_index corp_standing_index(const world& w, const recipe_registry& reg,
                                  entity_id corp, const corp_ai_params& p = {});

// ---------------------------------------------------------------------------
// Stage B — strategy, priority buckets, predictive spending (BL-203,
// AI_OPPONENT.md §2B). The Victoria-3 import that replaces BL-202's crude
// reserve-floor gate with a solvency answer that scales with the AI's actual
// commitments, so it can stay solvent honestly rather than needing a cheat.
// ---------------------------------------------------------------------------

/// A corp's coarse strategy — currently a direct read of its generated
/// industrial focus (CORPORATION_GENERATION.md's specialist premise); kept as
/// its own named concept (rather than inlining `industrial_focus` everywhere)
/// so the scorer's strategy bias is legible and can diverge from the
/// generation-time focus later without a signature break.
using corp_strategy = industrial_focus;

/// Spending priority — a lower bucket may NEVER starve a higher one
/// (AI_OPPONENT.md §2B). Must-Have candidates carry no capex (idling a
/// loss-maker only saves wages/maintenance) so they are never floor-gated;
/// Should-Have dials (recipe/workforce/resume — feeding a running processor)
/// are likewise free; only Nice-to-Have (build/survey — expansion) spends
/// cash, and it alone is gated against the stricter should-have-aware floor.
enum class corp_priority_bucket : uint8_t
{
    must_have    = 0, ///< Solvency defense: stop a sustained loss (wages/maintenance bleed).
    should_have  = 1, ///< Keep running assets fed/tuned (recipe, workforce, resume).
    nice_to_have = 2, ///< Expansion: new construction, survey.
};

/// The bucket a decision reason belongs to — a pure, deterministic mapping.
corp_priority_bucket bucket_for_reason(corp_decision_reason reason);

/// ONE METHOD PER STACK (BL-1641; PRODUCTION.md § One building per product): who speaks
/// for a product stack's retool this pass, and how many members the step's gain counts.
/// A member is ELIGIBLE when it is one of @p actor_assets, standing (no build ticks
/// left), funded (not `state_idle`), running (not decommissioned) and off the scorer's
/// cooldown - the skips the dial loop applies before its margin chase. The speaker is
/// the LOWEST-ID eligible member of @p building's stack (so an idled oldest member does
/// not silence the stack); `active` counts the eligible members, `billed` every member
/// (the seam moves and charges the whole stack). Speaker `null_entity` when @p building
/// is not a processing building with a method, or no member is eligible.
struct product_stack_retool
{
    entity_id   speaker = null_entity;
    std::size_t active  = 0;
    std::size_t billed  = 0;
};
product_stack_retool product_stack_retool_speaker(const world& w, const recipe_registry& reg,
                                                  entity_id building,
                                                  const std::set<entity_id>& actor_assets);

/// Canonical prose label for a corp_command's verb — what the world history
/// log and the AI Decision Feed both narrate (BL-420: hoisted out of
/// corp_ai.cpp's anonymous namespace so the feed no longer keeps its own
/// word-for-word copy). Exhaustive over corp_verb; falls back to "action"
/// for any verb the switch has not yet been extended to cover.
const char* corp_verb_label(corp_verb v);

/// Canonical prose label for a corp_decision_reason — companion to
/// `corp_verb_label` (BL-420). Falls back to "unspecified".
const char* corp_decision_reason_label(corp_decision_reason r);

/// The cash a corp must reserve, beyond the BL-202 wage/maintenance floor, to
/// keep feeding its currently-running processing facilities this tick — the
/// Should-Have buffer that a Nice-to-Have (build/survey) spend may never dip
/// into. Sum of `estimate_building_profit(...).input_cost` over the corp's
/// running processing facilities. Exposed for the harness.
float corp_should_have_buffer(const world& w, const recipe_registry& reg,
                              const economy_report& report, entity_id corp);

/// BL-1227 (Ben, 2026-10-07/08: "a buyer that takes goods without posting a bid
/// is still a buyer"): what RUNNING processors drew of each good in each market
/// this tick's production pass, keyed (market, good) — derived from the
/// economy report's per-building rows. run_economy_step records it as an
/// unposted bid (market_component::unposted_bid) right after the production
/// pass (a running plant and what it consumes are observable, DISCOVERY.md).
using market_good_draw = std::map<std::pair<entity_id, std::size_t>, float>;

/// Build `market_good_draw` from @p report: every processor row that produced
/// (active, output > 0) on a building still standing, not decommissioned and
/// complete, contributes its recipe's inputs x the runs it made, at its tile's
/// market. An idled or decommissioned processor draws nothing and is no buyer.
/// A site on an extraction method (PRODUCTION.md § Extraction methods) draws its
/// inputs the same way.
market_good_draw running_consumer_draws(const world& w, const recipe_registry& reg,
                                        const economy_report& report);

/// The one RUNNING-CONSUMER filter `running_consumer_draws` applies, per report
/// row: the processor's tile market if @p br is a processor that produced on a
/// standing, complete, not-decommissioned building with a priced-quantity
/// recipe (and its runs in @p runs_out), else null_entity. Shared with the
/// dial's pool-draw register (BL-1217, `collect_dial_pool_draws`) so a draw by a
/// processor this skips is never credited to its market.
entity_id running_consumer_market(const world& w, const recipe_registry& reg,
                                  const building_report& br, float* runs_out = nullptr);

/// Predictive-spending score multiplier for a candidate build of `type`
/// producing `target` at `tile`, given its expected per-tick output
/// `added_rate_per_tick` once live. Forecasts the added supply over
/// `horizon_ticks` (read in quarters) against the LOCAL MARKET'S supply/demand aggregates and
/// returns 1.0 (no penalty) when the forecast supply/demand ratio stays at or
/// below `p.glut_taper_ratio`, tapering linearly to 0.0 (veto) at
/// `p.glut_veto_ratio`. With NO posted demand (BL-1227, AI_OPPONENT.md § 2B) the
/// market is read by what it lists and what else bids: the silenced want
/// (`hauler_want`) or an unposted bid held for the cadence
/// (`unposted_bid`: off-book want, launch fuel, own-pool upkeep, a running
/// processor's consumption — observable facts, DISCOVERY.md) is a bid, no
/// penalty; otherwise listed supply vetoes, and so does a market that has
/// cleared with nothing listed (a dead market). Only a market that has never
/// cleared returns 1.0 for "no bid, nothing listed" (no signal). Exposed for
/// the harness; also used internally by the build-candidate scorer.
///
/// BL-1442 (post-capacity starvation; AI_OPPONENT.md, "The glut forecast counts
/// the plants already building"): @p pending, when given, is every site UNDER
/// CONSTRUCTION's nominal output per (market, good) (`pending_plant_output`);
/// the market's output at @p tile is added to its listed supply before the
/// ratio is read — a public fact (DISCOVERY.md), the supply those sites will
/// list once they stand. Null reads listed supply alone (the harness form).
using pending_output_map = std::map<std::pair<entity_id, std::size_t>, float>;
float forecast_glut_multiplier(const world& w, entity_id tile, resource_type target,
                               float added_rate_per_tick, int horizon_ticks,
                               const corp_ai_params& p = {},
                               const pending_output_map* pending = nullptr);

/// BL-1442: every extraction site and processing facility under construction
/// (not decommissioned), its nominal output per tick once it stands — rate x
/// the staffing construction gave it, its recipe's outputs or its deposit's
/// yield (`building_output`'s nominal reading, read as if complete) — summed per
/// (its tile's market, good). Ascending building id. Pure.
pending_output_map pending_plant_output(const world& w, const recipe_registry& reg);

/// BL-1981 (price ahead; AI_OPPONENT.md § 2B): what every mine and works still to come - under
/// construction, or waiting in @p viewer's own `world::build_queue` orders (Ben, 2026-12-29) - will make and
/// draw a month, per (its tile's market, good), at the staffing construction gives it. An upgrade
/// counts by what it changes: the plant it replaces is taken off. Another nation's waiting
/// orders are private and never read (Ben, 2026-12-31). Fixed order. Pure.
struct plants_to_come
{
    pending_output_map makes, draws;
};
plants_to_come coming_plants(const world& w, const recipe_registry& reg, entity_id viewer);

/// BL-1981: the price of good @p r market @p m is heading for once @p add_supply more is listed
/// and @p add_demand more is wanted a month - the clearing's own law (`price_target`)
/// on the market's public figures. The shelf is not today's: it is read where it is heading:
/// a market listing more than is wanted fills it, so its share is whole; one listing less
/// drains it, so its share is none. The people's bids are re-read at the price they lead
/// to, on their own elasticity curve. The posted price where the good is unpriced or shared
/// over a grid, or where no one wants it in public. Pure.
float price_ahead(const recipe_registry& reg, const market_component& m, std::size_t r,
                  float add_supply, float add_demand);

/// The corp's solvency reserve floor under `p` (exposed for the harness).
/// BL-1651 (majors hoard treasury): what happened to a nation's build candidates,
/// summed over its evaluations. OBSERVABILITY ONLY - nothing in the sim reads it,
/// it is not saved and not hashed; a harness clears and reads it (opening_parity).
struct nation_build_tally
{
    int    evals = 0, cands = 0, applied = 0, capped = 0, floor_gated = 0, room_gated = 0, refused = 0;
    int    rechecked = 0; ///< re-asked after an earlier build of the same evaluation, and refused
    double uncommitted = 0.0, floor = 0.0; ///< summed at each evaluation's start
    double treasury = 0.0, spend_gated = 0.0; ///< the treasury at each evaluation's start; a gated build's spend, summed
    /// NR-1229 (observability only): where a processor method dies in the candidate walk,
    /// by its product (resource id), one count per (own tile, method) visit at each stage.
    /// Written only while `proc_trace_armed()` is set (a harness arms it); read by no logic.
    struct proc_trace
    {
        int visit = 0, locked = 0, air = 0, stacked = 0, supply = 0, ceiling = 0, arrive = 0,
            nodata = 0, veto = 0, best = 0, placement = 0, net = 0, materials = 0, cand = 0,
            grid = 0; ///< a generator refused for its grid (not short)
        std::map<int, int> shorts; ///< the first input that failed, by resource id
    };
    std::map<int, proc_trace> by_product;
    /// BL-1837 (observability only): the road block's funnel, one count per site visit at
    /// the stage that dropped it, and what became of the road candidate it emitted.
    struct road_trace
    {
        int evals = 0, sites = 0, unplaceable = 0, reachable = 0, no_field = 0, net = 0,
            no_from = 0, door = 0, kept = 0, cands = 0, gated = 0, applied = 0, refused = 0;
        double score = 0.0, spend = 0.0;
        std::map<int, int> refused_by; ///< corp_command_result -> count
        /// Fix A: sites the unroaded list offered (own / neutral ground), and which
        /// refusal each kept site carried (needs_road or out of reach).
        int unroaded_own = 0, unroaded_neutral = 0, kept_needs_road = 0, kept_reach = 0;
        int below_rank = 0; ///< unroaded deposits passed over: they would not enter the build list

        /// Per body (tile's body id): candidates emitted, and lays the verb applied.
        std::map<entity_id, int> cands_by_body, applied_by_body;
    } road;
};
/// NR-1229: arms the processor trace above. Off unless a harness sets it.
bool& proc_trace_armed();
/// A rival nation's STARTUP (Ben, 2026-11-16; AI_OPPONENT.md § 11, NATIONS.md § 3): a plant
/// for a product its own ground makes nowhere, admitted without spare input. Behind this
/// switch while it is measured; off, the scorer is byte-identical to before.
bool& industry_startup_enabled();
std::map<entity_id, nation_build_tally>& nation_build_tally_log();

float corp_reserve_floor(const world& w, const recipe_registry& reg,
                         entity_id corp, const corp_ai_params& p = {});

/// BL-1227 (diagnosis) — one extraction build candidate's fate in the scorer,
/// for a verify probe. WRITE-ONLY observability, the
/// `economy_step_phase_clock_sink` shape: null by default (nothing is written,
/// nothing reads it back), armed by a harness around its own run.
enum class extraction_trace_outcome : uint8_t
{
    placement = 0, ///< can_place_in_world refused the tile
    net_le0,       ///< the estimate's net <= 0
    materials,     ///< construction materials not obtainable
    veto_listed,   ///< glut veto: no bid against listed supply (BL-1227)
    veto_dead,     ///< glut veto: a cleared market with no bid, nothing listed (BL-1227)
    veto_ratio,    ///< glut veto: (supply + added) / demand >= glut_veto_ratio
    emitted,       ///< a candidate went to the greedy selection
    no_chain,      ///< BL-1395: no legal hub chain this tick can bring it to its capital
    count
};
struct extraction_trace_row
{
    int           tick   = 0;
    entity_id     corp   = null_entity;
    entity_id     tile   = null_entity;
    resource_type target = resource_type::iron_ore;
    extraction_trace_outcome outcome = extraction_trace_outcome::placement;
    float         net    = 0.0f;
    float         score  = 0.0f;
};
std::vector<extraction_trace_row>*& corp_extraction_trace_sink();

/// Fixed personality jitter for a corp in [0.9, 1.1] — a pure hash of
/// (personality_seed, corp id); constant for the whole campaign.
float corp_personality_jitter(entity_id corp, uint64_t personality_seed);

/// True when `corp` is due to evaluate at `tick` under the staggered cadence
/// (sorted-corp-id index % cadence_k == tick % cadence_k) — the same schedule
/// `run_corp_strategic_step` uses internally. Exposed so callers outside the
/// scorer (e.g. the persona counsel layer, BL-207) can key their own bounded,
/// per-eval work to the identical deterministic boundary without duplicating
/// the corp-sort.
///
/// Always false for the player corp — UNLESS `p.spectating` (BL-409), where
/// the session has no human seat and the player corp is due on its own cadence
/// slot like any other. Do not read the unconditional form into this: for a
/// played session the answer is still always false.
///
/// BL-1401 (AI_OPPONENT.md § 11, Ben 2026-10-23): `corp` may name a NATION. The
/// actor set is every corporation and every nation, ascending id; the player's
/// nation is false exactly as the player's corp is (spectate lifts both).
bool corp_strategic_eval_due(const world& w, entity_id corp, int tick,
                             const corp_ai_params& p = {});

/// Run the strategic evaluation for every due corp at `tick`, emit
/// corp_commands, apply them through apply_corp_command, and record both the
/// world's decision ring and the report's agency_events. Called from
/// run_economy_step after the BL-079 reflex tier; deterministic.
///
/// The player's corp is skipped entirely — never evaluated, never commanded,
/// not even its dial cooldowns ticked (io-standing-rules.md). The sole
/// exception is `p.spectating` (BL-409): with no human seat the prohibition
/// has no subject, and every corp including `world::player_entity` evaluates
/// on the same staggered cadence.
///
/// Admitting the player corp does not perturb the others. The cadence keys on
/// a corp's index in the SORTED FULL corp set, which already contains the
/// player — so a spectated run changes who acts, never when the rest do.
///
/// BL-1401 (AI_OPPONENT.md § 11, "Every AI nation builds its own economy", Ben
/// 2026-10-23): the actor set is every corporation PLUS every nation, majors and
/// minors alike, read through one actor view (money, buildings, focus, home
/// nation). A nation issues every command for itself (cmd.corp == cmd.as_nation
/// == the nation), paid from its uncommitted treasury, and every build candidate
/// is drawn from the actor's own nation's ground. The player's nation is skipped
/// as the player's corp is; spectate lifts both. A nation proposes builds, roads,
/// anchors and dials — not surveys, hires, Marketplaces or trades, whose doors or
/// books are a corporation's (the champion's state-industry branch is retired).
///
/// BUDGET CLAIMS (BL-537 / Sprint N3 T5). Besides commands, the step emits
/// `economy_report::budget_claims`: when a due corp's top-scoring survey is
/// foregone at the SOLVENCY GATE and the corp has a `home_nation`, it files one
/// `budget_claim` on `public_exploration` for that survey's FULL cost, subject =
/// the body (NR-568: earmarked, not a top-up). At most one per corp per
/// evaluation; none from a corp that could afford its survey, none from a corp
/// with no home nation, and never from the player corp (never evaluated).
/// Recorded only — the national budget pass that pays it runs later in the
/// tick, and is not this function's.
/// BL-1451 (AI_OPPONENT.md § 11, "Rival nations fly air wings", Ben 2026-10-28):
/// a rival nation's air pass — build its own airbase while mobilised, hire a wing
/// there under a soft cap of three, and give each of its own raised wings the one
/// best mission over one province in range — all through the legal verbs. Bombing
/// only a nation it is already hostile to (tactical: its units, anywhere; strategic:
/// over a province it holds); it never declares. Does nothing for the player's nation (or an unknown one). Called by
/// run_corp_strategic_step for each due nation; exported for the harness.
void score_nation_air(world& w, const recipe_registry& reg, entity_id nation, int tick);

/// The rival air pass's score for mission @p m over @p province, as @p nation would
/// weigh it (the per-province term `score_nation_air` maximises). Read-only; exported
/// for the harness - BL-1426: a province holding only a hostile bunker scores 0 for
/// strategic bombing, the bunker grant admitting no strike on another's bunker.
int64_t rival_air_province_score(const world& w, entity_id nation, air_mission m, uint32_t province);

/// BL-1552 (MILITARY.md § Force sizing): the most of its income a nation's force may cost.
inline constexpr float k_force_max_share = 0.75f; ///< The ceiling threat climbs to (Ben, 2026-11-18: x1.5 of the first cut 0.50).
/// Its operating surplus before military pay, averaged over a year of returns; never negative.
float nation_force_income(const nation_component& nc);
/// BL-1651: a month's running bill - expenditure, maintenance and wages - averaged over a
/// year of returns (the same window as `nation_force_income`); never negative.
float nation_running_bill(const nation_component& nc);
/// BL-1651 (NATIONS.md § 3; MILITARY.md § Force sizing, "A surplus raises the target"):
/// the nation's OWN uncommitted treasury above @p bill_months of its running bill, never
/// negative. The only reading the surplus grant adds (AI_OPPONENT.md § 11, Ben 2026-11-14).
float nation_surplus(const world& w, entity_id nation, float bill_months);
/// BL-1651: a surplus raises the force target by the running cost it could carry for
/// this many months. First cut: five years.
inline constexpr float k_force_surplus_months = 60.0f;

/// BL-1552 (MILITARY.md § Force sizing): what sizes a nation's forces.
struct force_reading
{
    float income = 0.0f, running = 0.0f, share = 0.0f, target = 0.0f, threat = 0.0f, own_value = 0.0f;
    float surplus = 0.0f; ///< BL-1651: the nation's own surplus, at a year of its bill
};
/// What a nation's whole force would cost to hire: the ONE number another nation may read.
float nation_force_value(const world& w, const recipe_registry& reg, entity_id nation);
force_reading read_nation_force(const world& w, const recipe_registry& reg, entity_id nation,
                                const std::map<entity_id, std::set<entity_id>>& borders);
/// At most one hire in each theatre towards the income target. Never the player's nation.
void score_nation_force(world& w, const recipe_registry& reg, entity_id nation, int tick,
                        const std::map<entity_id, std::set<entity_id>>& borders);

/// BL-1533 (AI_OPPONENT.md § 11, "Rival nations sail fleets", Ben 2026-11-05, read
/// 2026-11-08): a rival nation's sea pass - while mobilised, design and hire one ship
/// at its own port under a soft cap of three, give each of its own raised warships the
/// one best zone its class works, and board and land its idle units on a hostile coast
/// beside water it holds - all through the legal verbs. Of other nations' ships it reads
/// only its own sightings. Does nothing for the player's nation (or an unknown one).
/// Called by run_corp_strategic_step after the air pass; exported for the harness.
void score_nation_sea(world& w, const recipe_registry& reg, entity_id nation, int tick);

/// BL-1426 (AI_OPPONENT.md § 11, "Rival nations build bunkers on their own ground",
/// Ben 2026-10-31; MILITARY.md § Fortifications): a rival nation's bunker pass - in
/// live play, at most ONE bunker an evaluation, through the build verb, on a tile of
/// its own front toward a nation hostile either way where its own units stand: the
/// most men covered per credit of capex, ties to the lowest tile, under a cap of four
/// bunkers built or building and only while its uncommitted treasury holds twice the
/// capex. Never another nation's ground, never for the player's nation, never a line.
/// Called by run_corp_strategic_step for each due nation; exported for the harness.
void score_nation_bunkers(world& w, const recipe_registry& reg, entity_id nation, int tick);

/// BL-1615: why the space-groundwork pass built nothing (none = it built).
enum class space_ground_block : uint8_t
{
    none = 0,       ///< A build was applied.
    not_scored,     ///< The player's nation, an unknown nation, or the settle.
    no_rocketry,    ///< It does not hold Rocketry (`space_keys::dispatch`).
    no_home,        ///< It has no home body.
    nothing_wanted, ///< It has its pad (and its centre, or not the key / no completed pad yet).
    no_site,        ///< No tile of its own ground on the home body admits the building.
    treasury,       ///< Its uncommitted treasury holds less than twice the capex.
    refused,        ///< The build verb refused the command.
};

/// One evaluation of the space-groundwork pass, for the harness and the census.
struct space_ground_pick
{
    entity_id           nation = null_entity;
    building_type       type   = building_type::none; ///< launchpad / orbital_defence_battery / processing_facility (a Rocket Works) / astronaut_training_centre / none
    entity_id           tile   = null_entity;
    uint16_t            recipe = no_recipe;           ///< BL-1927: the Rocket Works' recipe; else none
    float               score  = 0.0f;                ///< BL-1927: a Rocket Works: the rockets its pad has room for
    float               cost   = 0.0f;                ///< construction_capex at the tile
    space_ground_block  block  = space_ground_block::not_scored;
    corp_command_result result = corp_command_result::rejected_invalid;
};

/// BL-1615 (AI_OPPONENT.md § 11, "Rival nations go to space as the player does", Ben
/// 2026-11-10; SPACE_ASSETS.md § Launching, § Astronauts): a rival nation's space
/// groundwork - in live play, at most ONE build an evaluation through the build verb:
/// a Launchpad on its own ground on its home body once it holds Rocketry and has none
/// there; else a ROCKET WORKS (BL-1927; "Rivals trade and settle by rocket", Ben
/// 2026-12-15) while its running pad there has room for rockets, it owns no works
/// and none supplies that pad's market - built though its month may
/// lose, since the pad needs what it makes (TRADE.md § The rocket is a good), in
/// that market, and written to the decision log with its own reason; else an Astronaut
/// Training Centre once it holds the astronaut-training key, has a completed pad and no
/// centre. A want it cannot site or pay for gives way to the next. The admitted tile nearest its capital, ties to
/// the lowest id; only while its uncommitted treasury holds twice the capex. Never for
/// the player's nation. Called by run_corp_strategic_step for each due nation;
/// exported for the harness. @p apply false is a PREVIEW: the same pick, no verb
/// issued (the reach-field cache may warm; no state the hash reads moves).
space_ground_pick score_nation_space_ground(world& w, const recipe_registry& reg, entity_id nation, int tick,
                                            bool apply = true);

/// BL-1980 (AI_OPPONENT.md § 11, "A rival saves for its Launchpad", Ben 2026-12-29): what
/// @p nation's plants must leave uncommitted this evaluation, given its space-groundwork
/// pick: twice the Launchpad's capex while the pick is a Launchpad stopped by the treasury
/// ALONE and the nation's mean monthly net over its last year would close the gap within
/// `launchpad_saving_months`; else 0. Pure; nothing is stored, so it is read afresh monthly.
float launchpad_saving(const world& w, entity_id nation, const space_ground_pick& pick, const corp_ai_params& p);

/// BL-1773: why a war-hub pass laid nothing (none: it laid, or a preview would).
enum class war_hub_block : uint8_t
{
    none, not_scored, at_peace, fed, building, no_site, treasury, refused,
    door, ///< a chain exists, but the build door admits not even its first hub now
};

struct war_hub_pick
{
    entity_id      nation      = null_entity;
    entity_id      target      = null_entity; ///< the unit tile whose route the hub cuts
    float          score       = 0.0f;        ///< BL-1843: its units' supply bill summed (credits a tick)
    int            short_units = 0;           ///< BL-1843: land units on held ground on fronts whose bill passes the share
    int            planned     = 0;           ///< the sites on that route, in the ruled order
    int            hubs        = 0;           ///< hubs priced this evaluation (the cut's set)
    int            laid        = 0;           ///< hubs the verb took
    float          cost        = 0.0f;        ///< the set's capex
    war_hub_block  block       = war_hub_block::not_scored;
};

/// BL-1773 (AI_OPPONENT.md § 11, "AI lays stations to feed its armies at war", Ben
/// 2026-11-28; LOGISTICS.md § A unit draws off the road): a non-player nation at war
/// lays THE CUT on the haul route of its costliest-supplied land army (Ben, 2026-12-08,
/// NR-1367) - a station level at a rail hop's weaker end where rail serves the front, and the
/// depots raising each road side's least-covered tiles one level - on ground it holds, once a front's supply
/// bill passes `k_war_hub_bill_income_share` of its income (BL-1843 trigger, Ben 2026-12-06),
/// while its uncommitted treasury holds the set's capex and no depot or station of its own is
/// building on that body. One level of cut an evaluation, laid through the build verb. Never for the
/// player's nation. @p apply false is a PREVIEW.
war_hub_pick score_nation_war_hub(world& w, const recipe_registry& reg, entity_id nation, int tick,
                                  bool apply = true);

/// BL-1461 (AI_OPPONENT.md § 11: the stance grant covers a rival declaring war; "Rival
/// nations wage war whole" covers the rest; RELATIONS.md § 7): a rival nation's war
/// pass over its OWN wars - answer a declaration against it, impose at a score of 100
/// (on any nation, the player's included: NR-1119), accept or refuse an offer made to
/// it, or offer peace (not while its last refused offer cools, NR-1120) - then at most one declaration toward a neighbour it shares a front with,
/// scored from its own Trust and Alarm toward it, the front edge, the declaration's
/// price and justifications, trade exposure, its own exhaustion and the wars it already
/// fights. Legal verbs only (apply_corp_command), never a planner. Does nothing for the
/// player's nation (unless @p spectating: BL-409, NR-1120 - nobody holds the seat), an
/// unknown one, or while the settle gate is up. Called by run_corp_strategic_step for
/// each due nation on a live tick; exported for harnesses.
/// @p own_wars false skips its open wars (the daily declaration check runs only step 2).
/// BL-1706 (wars draw in allies; "Rival nations join wars", Ben 2026-11-19): as a side's
/// leader it also answers requests to join its side and separate-peace offers from
/// joiners across; as a joiner it accepts, refuses or offers a separate peace with the
/// other side's leader; as either it capitulates when losing badly and refused; and
/// step 2 asks to join a war instead of declaring on a nation already at war, or to
/// join a friend's defence.
void score_nation_war(world& w, const recipe_registry& reg, entity_id nation, int tick,
                      bool spectating = false, bool own_wars = true);

/// Ben, 2026-11-14 ("in daily intervals"): every live rival nation's declaration step
/// (score_nation_war's step 2 alone), on a day the military walks. Nothing a declaration
/// reads changes on the days the walk skips, and the monthly turn checks too, so this is
/// the declaration on a daily clock. Never the player's nation (no spectate here: under
/// spectate the seat's nation declares on its monthly turn only). Ascending nation id.
void score_nation_declarations_day(world& w, const recipe_registry& reg);

/// BL-1427 / BL-1540 / Ben 2026-11-15 (pre-war staging): a rival nation's fronts pass -
/// re-weigh, stage, release, assign, order - exactly as its monthly turn runs it. Exported
/// for harnesses; the scorer calls the file-local pass itself.
void score_nation_fronts_for_harness(world& w, const recipe_registry& reg, entity_id nation, int tick);

/// BL-1481 (AI_OPPONENT.md § 11, "Rival nations embargo", Ben 2026-11-03, NR-1117;
/// RELATIONS.md § 3): a rival nation's embargo utility toward @p target - its own
/// hostility (Access and Trust below neutral) and Alarm toward it, over the sentiment
/// limit, less the trade exposure an embargo would cut. Pure; exported for harnesses.
float rival_embargo_utility(const world& w, const recipe_registry& reg, entity_id nation, entity_id target);

/// BL-1481: a rival nation's embargo pass - at most ONE `set_embargo` an evaluation:
/// enact against the nation whose utility clears the enact bar by the most, or repeal
/// a standing embargo of its own whose utility has fallen below the lower repeal bar,
/// whichever is further past its bar (ties to the lower target id). Legal verb only,
/// never a planner. Does nothing for the player's nation (unless @p spectating), an
/// unknown one, or while the settle gate is up. Called by run_corp_strategic_step for
/// each due nation on a live tick; exported for harnesses.
void score_nation_embargo(world& w, const recipe_registry& reg, entity_id nation, int tick,
                          bool spectating = false);

/// Ben, 2026-11-14 ("A war is declared only on a supplied front"): what the war pass reads
/// of each of @p nation's fronts - its tiles, its own fed units standing on them, and the
/// front edge with all its strength and with its fed strength only. Diagnostic; nothing in
/// the world reads it (war_census prints it).
struct war_front_reading
{
    entity_id neighbour = null_entity;
    int front_tiles = 0, fed_on_front = 0;
    int fed_tiles = 0; ///< front tiles its own network would feed a unit on (price 0)
    float edge_all = 0.0f, edge_fed = 0.0f;
};
std::vector<war_front_reading> read_war_fronts(world& w, const recipe_registry& reg, entity_id nation);

/// What the war pass chose (`war_ai_trace_row::choice`).
enum class war_ai_choice : uint8_t
{
    candidate = 0, ///< A declaration weighed (one target, one goal count).
    declare,
    answer,
    offer,
    accept,
    refuse,
    impose,
    // BL-1706 (wars draw in allies; AI_OPPONENT.md § 11, "Rival nations join wars").
    // Appended: a separate peace's offer / accept / refuse reuse the three rows above,
    // with the other side's leader as the target.
    join_candidate, ///< A join weighed (one war, one side, one goal count).
    join,           ///< request_join_war filed.
    accept_join,    ///< A leader accepted a request on its side.
    refuse_join,    ///< A leader refused one.
    capitulate,     ///< capitulate (RELATIONS.md § 7, Capitulation).
    conscript,      ///< raise_conscripts (Ben, 2026-12-29): `goals` carries the units, `edge` its force over its enemies'.
};

/// One row of the war pass's diagnostic trace. Written only while a harness holds
/// the sink; nothing in the world reads it.
struct war_ai_trace_row
{
    int           tick = 0;
    entity_id     nation = null_entity;
    entity_id     target = null_entity;
    war_ai_choice choice = war_ai_choice::candidate;
    float         utility = 0.0f;  ///< declaration: the sum; peace: the accept/offer sum; impose: the score
    float         grievance = 0.0f; ///< declaration terms (accept/refuse: g carries the stake)
    float         alarm = 0.0f;
    float         edge = 0.0f;
    float         price = 0.0f;
    float         trade = 0.0f;
    int           goals = 0;
    bool          applied = false;
};

/// Opt-in diagnostic sink for the war pass (the corp_extraction_trace_sink pattern):
/// null by default; a harness points it at a vector it owns.
std::vector<war_ai_trace_row>*& war_ai_trace_sink();

void run_corp_strategic_step(world& w, const recipe_registry& reg,
                             economy_report& report, int tick,
                             const corp_ai_params& p = {});

// ---------------------------------------------------------------------------
// State export — the per-corp blackboard (AI_OPPONENT.md § 6)
// ---------------------------------------------------------------------------
// A compact, tick-tagged, visibility-honest view of the world as one corp may
// see it: own buildings/pools/cash in full; market prices/aggregates public;
// rival buildings existence/type/tile ONLY (never cash, pools, recipes, or
// workforce — BL-068); tile facts only for surveyed regions; activity-fog
// facts only for known bodies.
//
// FOG DESIGN CALL (stated per the brief): the survey store (body_component
// .survey) and the activity fog (trade_routes + body_activity_visibility) are
// single, player-centric world stores — there is no per-corp fog state yet.
// The export applies the world's survey/activity state uniformly to every
// corp and tags each such fact's provenance (`survey` / `route`) so a future
// per-corp fog can tighten the filter without changing the schema.

/// Where a fact's knowledge comes from — the visibility rule that admitted it.
enum class fact_provenance : uint8_t
{
    own_asset = 0, ///< The corp's own building / pool / cash — full detail.
    public_market, ///< Market prices and aggregates — public to everyone.
    rival_visible, ///< A rival building's existence/type/tile — internals private.
    survey,        ///< Geographic fog: tile facts from surveyed regions.
    route,         ///< Activity fog: body-level commercial visibility.
};

/// One (tick, subject, predicate, value) fact with confidence + provenance.
struct corp_fact
{
    int             tick       = 0;
    entity_id       subject    = null_entity;
    std::string     predicate;            ///< e.g. "cash", "building_type", "price:steel".
    double          value      = 0.0;
    float           confidence = 1.0f;    ///< 1.0 = direct read; lower for stale/coarse tiers.
    fact_provenance provenance = fact_provenance::own_asset;
};

/// The per-corp state export. `_v` versions the schema from day one.
struct corp_blackboard
{
    int                    _v   = 1;          ///< Schema version.
    entity_id              corp = null_entity;
    int                    tick = 0;
    std::vector<corp_fact> facts;             ///< Deterministically ordered (see .cpp).
};

/// Build the visibility-honest blackboard for `corp` at `tick`. Pure read;
/// deterministic ordering (subject-kind section, then entity id, then predicate).
corp_blackboard export_corp_blackboard(const world& w, entity_id corp, int tick);

/// Canonical string for a provenance tag ("own-asset", "public-market", ...).
const char* fact_provenance_name(fact_provenance p);

/// Serialise the blackboard as JSONL (BL-206): one fact per line
/// `{"_v":1,"t":..,"subject":..,"predicate":"..","value":..,"confidence":..,
/// "provenance":".."}` in the blackboard's deterministic order. Numeric
/// formatting is fixed (%.9g) so same-seed runs are byte-identical.
void to_jsonl(const corp_blackboard& bb, std::ostream& out);
