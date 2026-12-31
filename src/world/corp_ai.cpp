#include "corp_ai.hpp"
#include "terrain_bonus.hpp" // TILES.md § Terrain as a throughput quantity
#include "logistic_points.hpp" // BL-1309: lp_plan_chain, lp_site_request_tile
#include "lp_bill.hpp"         // BL-1843: the bill a site, a front and a depot are scored on

#include "budget_system.hpp"  // compute_building_opex, body_mean_habitability
#include "construction.hpp"   // construction_capex (BL-1066: the scorer prices a build as the gate does)
#include "corporation_generation.hpp" // body_power_grid_gap (BL-1485: the power candidate reads its grid's gap)
#include "building_profit.hpp"
#include "decision_trace.hpp"  // BL-704: opt-in streaming decision sink
#include "economy_system.hpp"  // economy_report, agency_event, solve_workforce_target
#include "battle_system.hpp"   // unit_in_battle (BL-1427: a rival assigns only idle units)
#include "fronts.hpp"          // BL-1427: a rival uses its fronts
#include "carried_supplies.hpp" // BL-1540: what a march's supply does to the men
#include "nation_generation.hpp" // BL-1540: unit_tile_cover_permille, the claim's own read
#include "air_combat.hpp"      // BL-1451: a rival flies air wings
#include "sea_combat.hpp"      // BL-1533: a rival sails its fleet
#include "military_estimate.hpp" // public_strength_memo: what a war is weighed on
#include "missiles.hpp"        // BL-1431: a rival fires missiles
#include "unit_designs.hpp"    // BL-1533: the ship kit a rival designs with
#include "campaign_settle.hpp" // BL-1452: k_campaign_settle_ticks - the settle assigns no fronts
#include "stance.hpp"          // is_hostile (BL-1451)
#include "war.hpp"             // BL-1461: declaration_price, war_score, the war verbs' reads
#include "sentiment_emitters.hpp" // BL-1461: sentiment_conduct_live (no war in the settle)
#include "import_rule.hpp"     // BL-1921: a body imports only what it makes
#include "input_reach.hpp"     // BL-1187: obtainable inputs (the BL-1185 reach)
#include "logistics.hpp"       // body_reach_field (BL-379: warm before the reach-checked muster scan)
#include "market_clearing.hpp" // market_for_tile
#include "nation_ai.hpp"       // BL-1552: nation_land_borders
#include "nation_budget.hpp"   // budget_claim (Sprint N3 T5: the cash-gated survey asks its nation)
#include "placement_rules.hpp"
#include "province.hpp"        // province_ceiling_scope (BL-1079: the muster scan's memo)
#include "recipe_registry.hpp"
#include "space_assets.hpp"    // BL-1615: space_home_body_of (the pad's body)
#include "space_tech_keys.hpp" // BL-1615: the Rocketry and astronaut-training keys
#include "offworld_base.hpp"   // BL-1608: a base province kept home (NR-1206, dial OFF)
#include "space_battle.hpp"    // BL-1608: space_hostile (the battery's reason)
#include "space_units.hpp"     // BL-1608: space_armed_units_at (the battery's reason)
#include "supply_system.hpp"   // price_convoy_leg / commit_convoy (BL-600, the shared dispatch seam)
#include "survey_system.hpp"
#include "recruits.hpp"        // BL-1552: wing_crew
#include "nation_tech.hpp"     // recipe_unlocked, nation_scalar (BL-1273; BL-588 before it)
#include "state_industry.hpp"  // state_uncommitted_treasury (BL-1401: a nation actor's money)
#include "embargo.hpp"         // BL-1418: embargo_refuses (a dead pin is unpinned, earns no reserve)
#include "trade.hpp"           // BL-1267: rank_trade_routes, corp_trade_markets (the shared route estimate)
#include "unit_roster.hpp"
#include "shq.hpp"        // BL-1955: shq_feeds - a rival hires only what it can feed
#include "world.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <memory> // BL-1187: the lazily-built reach context
#include <optional> // BL-1205: the candidate stretch's placement memo
#include <set> // BL-1003: the trade candidate's per-(body, resource) seen set
#include <ostream>
#include <string>
#include <tuple> // BL-1050: the haul destination's written-out id tie-break
#include <utility>

namespace {

/// splitmix64 — a small, well-mixed integer hash (public domain constants).
uint64_t mix64(uint64_t x)
{
    x += 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}

entity_id tile_body(const world& w, entity_id tile)
{
    const auto it = w.tiles.find(tile);
    return (it != w.tiles.end()) ? it->second.body : null_entity;
}

// ---------------------------------------------------------------------------
// World history log (BL-208) — decision + agency narration for the strategic
// tier. Deliberately self-contained (no history_log.hpp include): both new
// world_history_entry fields it needs (history_topic, world::history_log) are
// already visible via world.hpp, which this file already includes, so wiring
// the log here adds no new translation-unit dependency for the existing
// hand-written tools/verify/README.md recipes that link corp_ai.cpp.
// ---------------------------------------------------------------------------

/// Body tag for a corp_command's log entry, resolved BEFORE apply_corp_command
/// runs (a demolish erases its subject from w.buildings, so resolving after
/// would silently lose the tag).
entity_id resolve_command_body(const world& w, const corp_command& cmd)
{
    switch (cmd.verb)
    {
        case corp_verb::build:
        case corp_verb::place_road:
        case corp_verb::hire_unit: // keys off cmd.tile, same as build/place_road.
            return tile_body(w, cmd.tile);
        case corp_verb::survey:
        case corp_verb::place_sell_order:
            return cmd.subject; // subject IS the body for these verbs
        case corp_verb::dispatch_convoy:
        {
            // subject is the SOURCE MARKET (corp_command.hpp), not a body or a
            // building — the default branch below would wrongly probe
            // w.buildings with it. Tagged by the source body, matching every
            // other verb's "where did the corp act FROM" reading.
            const auto mit = w.markets.find(cmd.subject);
            return (mit != w.markets.end()) ? mit->second.body : null_entity;
        }
        case corp_verb::remove_sell_order:
            return null_entity; // BL-1265: retired, rejected — names nothing
        case corp_verb::set_trade:
        {
            // BL-1266: subject is the SOURCE MARKET, as dispatch_convoy's was.
            const auto mit = w.markets.find(cmd.subject);
            return (mit != w.markets.end()) ? mit->second.body : null_entity;
        }
        case corp_verb::clear_trade:
        case corp_verb::set_trade_reserve:
            return null_entity; // names a trade or the corp, not a place
        default:
        {
            const auto bit = w.buildings.find(cmd.subject);
            return (bit != w.buildings.end()) ? tile_body(w, bit->second.tile) : null_entity;
        }
    }
}

/// One-line narration of a strategic decision for the log's `event` column.
std::string narrate_corp_decision(const corp_decision& d)
{
    char buf[96];
    std::snprintf(buf, sizeof buf, " (%s, score %.2f vs %.2f)",
                  corp_decision_reason_label(d.reason), d.winning_score, d.runner_up);
    std::string s = "Corp ";
    s += std::to_string(d.corp);
    s += " ordered a ";
    s += corp_verb_label(d.command.verb);
    s += buf;
    return s;
}

const char* agency_kind_label(agency_event::kind k)
{
    switch (k)
    {
        case agency_event::kind::recipe_switch:     return "switched recipe";
        case agency_event::kind::idled:              return "idled a loss-making building";
        case agency_event::kind::built:               return "built a new facility";
        case agency_event::kind::demolished:          return "demolished a facility";
        case agency_event::kind::workforce_set:       return "adjusted workforce";
        case agency_event::kind::resumed:             return "resumed an idled facility";
        case agency_event::kind::road_placed:         return "placed a road";
        case agency_event::kind::survey_dispatched:   return "dispatched a survey";
        case agency_event::kind::hired:               return "raised a unit";
        case agency_event::kind::order_placed:        return "listed stock for sale";
        case agency_event::kind::order_removed:       return "withdrew a sell order";
    }
    return "took an agency action";
}

/// One-line narration of an agency_event for the log's `event` column.
std::string narrate_agency_event(const agency_event& ev)
{
    std::string s = "Corp ";
    s += std::to_string(ev.corp);
    s += " ";
    s += agency_kind_label(ev.what);
    return s;
}

/// Price the market at `tile` would pay for resource `r` right now — last
/// tick's cleared price, base before the first clear, 0 with no market.
float local_price(const world& w, entity_id tile, std::size_t r)
{
    const entity_id mid = market_for_tile(w, tile);
    if (mid == null_entity)
        return 0.0f;
    const auto mit = w.markets.find(mid);
    if (mit == w.markets.end())
        return 0.0f;
    const market_component& m = mit->second;
    return (m.price[r] > 0.0f) ? m.price[r] : m.base_price[r];
}

/// BL-709 / NR-592 — a build candidate is priced at its whole capital cost:
/// flat cost, materials at the serving market's LOCAL price (a material the
/// local market has ceiled is genuinely dearer to build with there, and the
/// scorer should prefer the site where it is not), and the construction
/// capacity the project will draw. A contended capacity pool the scorer cannot
/// see makes it propose builds the pool cannot serve, every evaluation — the
/// thrash BL-696 measured. BL-1066 (Ben, 2026-09-23) moved the figure into
/// `construction_capex` (construction.hpp), which the affordability gate charges
/// too, so the scorer's spend and the gate's refusal can no longer disagree.

/// BL-1187 (build only what runs) — per-batch margin of `recipe_id` at the
/// market serving `tile`, its INPUTS priced at what the processor would actually
/// pay for them (input_reach.hpp § OBTAINABLE: the posted price where the stock
/// is at hand, the landed cost from a producer within reach otherwise). Outputs
/// at the posted price. Returns whether EVERY input is
/// obtainable; the margin is written either way (an unobtainable input priced
/// at the posted price).
///
/// `pool` is the corp's (corp, market) pool; `batches` sizes the run the stock
/// clause must cover; `self` is the building asking (never its own producer).
/// `allow_stock` false judges the inputs by the SUPPLY clause alone and prices
/// them at its landed cost (a recipe switch: AI_OPPONENT.md, "A recipe switch is
/// judged on supply too", Ben 2026-10-09).
bool recipe_margin_obtainable(world& w, const recipe_registry& reg, input_reach& ir,
                              entity_id tile, uint16_t recipe_id,
                              const stockpile_component* pool, float batches,
                              entity_id self, float& margin, bool allow_stock = true)
{
    margin = 0.0f;
    const recipe* rc = reg.get_recipe(recipe_id);
    if (!rc)
        return false;
    std::array<float, resource_count> cost{};
    const bool ok = recipe_inputs_obtainable(w, reg, ir, market_for_tile(w, tile), pool,
                                             *rc, batches, self, cost,
                                             /*allow_supply=*/true, allow_stock);
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        if (rc->outputs[r] > 0.0f) margin += rc->outputs[r] * local_price(w, tile, r);
        if (rc->inputs[r]  > 0.0f) margin -= rc->inputs[r]  * cost[r];
    }
    return ok;
}

/// BL-1183 (ceiling stalls construction) — the per-tick MATERIAL draw of every
/// site already under construction, summed per market (the site's catchment
/// market, the shelf run_construction draws). Ascending building id, so the
/// float sums are a function of the world, not of the map's layout.
using construction_draw_map = std::map<entity_id, std::array<float, resource_count>>;

construction_draw_map standing_construction_draws(const world& w, const recipe_registry& reg)
{
    std::vector<entity_id> ids;
    for (const auto& [bid, b] : w.buildings)
        if (b.ticks_remaining > 0)
            ids.push_back(bid);
    std::sort(ids.begin(), ids.end());
    construction_draw_map out;
    for (const entity_id bid : ids)
    {
        const building_component& b = w.buildings.at(bid);
        const float duration = reg.economics(b.type).build_duration_ticks;
        if (duration <= 0.0f)
            continue;
        const entity_id mid = market_for_tile(w, b.tile);
        if (mid == null_entity)
            continue;
        const auto row = reg.site_build_cost(b);
        auto& acc = out[mid];
        for (std::size_t r = 0; r < resource_count; ++r)
            if (row[r] > 0.0f)
                acc[r] += row[r] / duration;
    }
    return out;
}

/// BL-1183 — BL-1187's OBTAINABLE rule (input_reach.hpp), asked of a build's own
/// MATERIALS. A site draws the shelf of its catchment market only, and a
/// material over the fair-price ceiling or absent from that shelf pauses it
/// (run_construction; MARKETS.md § a short pool BUYS, up to a reservation
/// ceiling). So a site is worth starting only where each material is
/// obtainable for the draw it would JOIN: this site's per-tick need plus every
/// standing site's in the same market — the shelf the ceiling admits, or spare
/// output within reach, at the same idle threshold a processor input is held to.
/// No pool term: a site never draws its owner's pool. A tile with no market
/// draws nothing off a shelf (run_construction's market-less branch), so it is
/// never refused here; nor is an instant (undurationed) build.
bool construction_materials_obtainable(world& w, const recipe_registry& reg, input_reach& ir,
                                       const construction_draw_map& standing, entity_id tile,
                                       building_type type, resource_type target, uint16_t recipe)
{
    const float duration = reg.economics(type).build_duration_ticks;
    if (duration <= 0.0f)
        return true;
    const entity_id mid = market_for_tile(w, tile);
    if (mid == null_entity)
        return true;
    const auto  row = quoted_build_cost(w, reg, tile, type, target, recipe); // a trade-in draws its share
    const auto  sit = standing.find(mid);
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        if (!(row[r] > 0.0f))
            continue;
        const float need = row[r] / duration + (sit != standing.end() ? sit->second[r] : 0.0f);
        if (!input_obtainable(w, reg, ir, mid, nullptr, r, need, null_entity).obtainable)
            return false;
    }
    return true;
}

/// The resource a recipe mostly makes — its largest output. Names what a
/// processor is FOR, which is the argument the glut forecast and the placement
/// rules both want (BL-439). Ties resolve to the lowest resource index, so the
/// answer is a function of the recipe rather than of iteration order.
resource_type primary_output(const recipe& rc)
{
    std::size_t best = 0;
    float       q    = 0.0f;
    for (std::size_t r = 0; r < resource_count; ++r)
        if (rc.outputs[r] > q) { q = rc.outputs[r]; best = r; }
    return static_cast<resource_type>(best);
}

/// Whether `tile` is mapped for @p nation (geographic fog).
///
/// NR-1409 (Ben, 2026-12-14: fix now): a rival reads ITS OWN NATION's survey
/// knowledge (`survey_tile_mapped`), never a human seat's fog mirror. Before, every
/// rival read the first seat's mirror (`body_component::survey`), so a human's
/// mapping moved what rivals built and a second human's did not. The home world is
/// mapped for every nation, as the mirror opened it, so only off-world picks move.
bool tile_surveyed(const world& w, entity_id nation, const tile_component& tc)
{
    if (tc.body == w.home_body)
        return true; // the fast path: every nation's home world is mapped
    return survey_tile_mapped(w, nation, tc.body, tc.grid_x, tc.grid_y);
}

/// One scored candidate action awaiting selection.
struct candidate
{
    corp_command          cmd;
    float                 score  = 0.0f;
    float                 spend  = 0.0f; ///< Committed capex (build cost / survey cost).
    corp_decision_reason  reason = corp_decision_reason::best_build;
    corp_priority_bucket  bucket = corp_priority_bucket::nice_to_have;
    /// BL-1309 grant (AI_OPPONENT.md § 11, Ben 2026-10-15): this producing build
    /// stands beyond its host nation's Logistic Point reach, so it is scored and
    /// paid WITH a logistics hub beside it, built right after it applies.
    bool                  needs_source = false;
    /// BL-1395: the hubs the build was priced with; never more are laid. BL-1843: 0 or 1.
    int                   chain_hubs   = 0;
    /// BL-1843: the road tile of the depot the build was priced with (it cuts the site's bill).
    entity_id             depot_tile   = null_entity;
    /// BL-1651 (Ben, 2026-11-15): a producing build's forecast inputs, so a nation's
    /// pick can be re-asked after an earlier build of the SAME evaluation landed - with
    /// no build limit, two plants scored against one spare would both draw it.
    float                 glut_rate    = 0.0f; ///< its primary output per tick (the glut forecast's added rate)
    std::uint16_t         upgrades_from = no_recipe; ///< an upgrade's build: the method of the plant it trades in
    bool                  grid_fed     = false; ///< a generator on a short grid: the grid measure is its forecast
    int                   glut_horizon = 0;    ///< the forecast horizon it was scored at
    float                 batches      = 0.0f; ///< a processor's batches (its draw = inputs x batches)
    /// A STARTUP (Ben, 2026-11-16): admitted without spare input, so the same-evaluation
    /// re-check does not re-ask the input gates of it.
    bool                  startup      = false;
};

/// The BUDGET CLASS a candidate competes in — and, by construction, the only
/// grouping in which two candidate scores are COMPARABLE (BL-696).
///
/// Each family is scored by ONE formula in ONE unit: a build by `net^2 / capex`
/// (capital efficiency), a dial by the estimator's modelled `gain` (credits per
/// tick), a trade by `quantity x floor` (credits), a dispatch by
/// `revenue - leg cost` (credits), a survey by `area / cost`, a hire by the
/// roster row's weight. Those numbers live on wildly different scales — a
/// listing of accumulated stock routinely scores in the hundreds while a
/// perfectly good workforce dial scores 3 — so a comparison ACROSS families
/// states nothing. Each family also has its own action budget below, which is
/// what makes this the grouping a candidate genuinely competed in.
///
/// The classification mirrors the per-candidate booleans the selection loop
/// already used, and is now their single definition so the two cannot drift.
enum class candidate_family : uint8_t
{
    build = 0, ///< `construct_building` — one per evaluation (`max_builds`).
    dial,      ///< recipe / workforce / idle / resume — `max_dials` per evaluation.
    survey,    ///< paid discovery — one per evaluation.
    hire,      ///< `hire_unit` — one per evaluation.
    trade,     ///< manual trades (BL-1267) — `max_trades` pins/unpins per evaluation; the reserve is free.
    dispatch,  ///< directed convoys — `max_dispatches` per evaluation.
    /// `place_road` (BL-1837) — one per evaluation. Its subject is a tile's crossing,
    /// never a building, so it takes no dial slot and records no building cooldown;
    /// its own cap of one keeps a rival from out-laying the player by frequency.
    road,
};

inline constexpr std::size_t candidate_family_count =
    static_cast<std::size_t>(candidate_family::road) + 1;

/// The family a command competes in. `dial` is the default arm deliberately:
/// it is the "acts on one of my own buildings" case, which is what every verb
/// not named below is, and what the one-touch-per-building rule keys off.
candidate_family family_of(const corp_command& cmd)
{
    switch (cmd.verb)
    {
        case corp_verb::build:             return candidate_family::build;
        case corp_verb::survey:            return candidate_family::survey;
        case corp_verb::hire_unit:         return candidate_family::hire;
        // A trade's subject is a BODY and a dispatch's is a MARKET, so neither
        // takes a dial slot nor records a building cooldown — see the selection
        // loop, where that reasoning is spelt out.
        case corp_verb::place_sell_order:
        case corp_verb::remove_sell_order:
        // BL-1267: a manual trade names markets and a trade id, never a building.
        case corp_verb::set_trade:
        case corp_verb::clear_trade:
        case corp_verb::set_trade_reserve: return candidate_family::trade;
        case corp_verb::dispatch_convoy:   return candidate_family::dispatch;
        case corp_verb::place_road:        return candidate_family::road; // BL-1837
        default:                           return candidate_family::dial;
    }
}

/// Deterministic ordering: bucket asc FIRST (a lower bucket may never starve
/// a higher one — AI_OPPONENT.md §2B), then score desc, then verb, subject,
/// tile as the existing BL-202 tie-break, then target and recipe (BL-712).
bool candidate_before(const candidate& a, const candidate& b)
{
    if (a.bucket != b.bucket) return a.bucket < b.bucket;
    if (a.score != b.score) return a.score > b.score;
    if (a.cmd.verb != b.cmd.verb) return a.cmd.verb < b.cmd.verb;
    if (a.cmd.subject != b.cmd.subject) return a.cmd.subject < b.cmd.subject;
    if (a.cmd.tile != b.cmd.tile) return a.cmd.tile < b.cmd.tile;
    // BL-712: one tile can now emit one build candidate PER RECIPE GROUP,
    // so tile alone no longer separates two rows. Without this, equal-score
    // siblings fall to std::sort's unspecified order among equivalents —
    // stable for one binary, not a property the simulation may rest on.
    if (a.cmd.target != b.cmd.target) return a.cmd.target < b.cmd.target;
    if (a.cmd.recipe != b.cmd.recipe) return a.cmd.recipe < b.cmd.recipe;
    // BL-1267 (cold review): two trade commands can tie on every field above
    // (two unrunnable trades both clear at score 0 with defaulted subjects), so
    // the trade they name and its far end break the tie — never std::sort's
    // unspecified order among equivalents.
    if (a.cmd.order != b.cmd.order) return a.cmd.order < b.cmd.order;
    return a.cmd.counterparty < b.cmd.counterparty;
}

/// Strategy weight for a verb family under the corp's industrial focus —
/// the specialist premise (CORPORATION_GENERATION.md) as a legible bias.
float focus_weight(industrial_focus f, corp_verb v)
{
    switch (v)
    {
        case corp_verb::build:
            return (f == industrial_focus::extraction) ? 1.25f
                 : (f == industrial_focus::processing) ? 1.00f : 0.90f;
        case corp_verb::survey:
            return (f == industrial_focus::extraction) ? 1.20f : 1.00f;
        default:
            return 1.0f; // dials are focus-neutral corrections
    }
}

/// What a building costs per tick while it sits idle — the only outflow that
/// survives decommissioning (BL-049's fixed material share of maintenance; the
/// labour share and all wages stop).
///
/// This is the correct counterfactual for BOTH the idle and the resume gain, and
/// it is deliberately obtained by asking `compute_building_opex` rather than by
/// re-deriving it: the split lives in one place (budget_system.cpp), the budget
/// charges exactly this figure, and a constant copied here would be a second
/// definition to keep in step. Probes a copy so nothing is mutated.
float idle_maintenance(const world& w, const recipe_registry& reg, const building_component& b)
{
    building_component probe = b;
    probe.decommissioned     = true;
    const entity_id body     = tile_body(w, b.tile);
    const float     hab      = (body != null_entity) ? body_mean_habitability(w, body) : 1.0f;
    return compute_building_opex(probe, reg, 1.0f, hab).maintenance;
}

} // namespace

const char* corp_verb_label(corp_verb v)
{
    switch (v)
    {
        case corp_verb::build:         return "build";
        case corp_verb::demolish:      return "demolish";
        case corp_verb::set_recipe:    return "recipe change";
        case corp_verb::set_workforce: return "workforce change";
        case corp_verb::idle:          return "idle";
        case corp_verb::resume:        return "resume";
        case corp_verb::place_road:    return "road placement";
        case corp_verb::lay_track:     return "track laying"; // BL-1255
        case corp_verb::set_logistics_shares: return "logistics shares"; // BL-1309
        case corp_verb::set_tax_tier:  return "tax tier"; // BL-1335
        case corp_verb::set_unit_obsolete: return "unit obsolete"; // BL-1437
        case corp_verb::refit_unit:    return "unit refit"; // 2026-10-27: never issued by a rival
        case corp_verb::assign_front:  return "front assignment"; // BL-1427
        case corp_verb::defend_province: return "defend province"; // BL-1504
        case corp_verb::set_front_order: return "front order";    // BL-1427
        case corp_verb::set_unit_design: return "unit design";    // BL-1434: never issued by a rival
        case corp_verb::hire_wing:       return "hire wing";      // BL-1449
        case corp_verb::assign_air_mission: return "air mission"; // BL-1449
        case corp_verb::hire_ship:       return "hire ship";      // BL-1430
        case corp_verb::assign_sea_mission: return "sea mission"; // BL-1430
        case corp_verb::set_ship_design: return "ship design";    // BL-1527; BL-1533: a rival designs
        case corp_verb::refit_ship:      return "ship refit";     // BL-1527
        case corp_verb::set_air_design:  return "air design";     // BL-1449: never issued by a rival
        case corp_verb::declare_war:     return "war declaration"; // BL-1459
        case corp_verb::answer_war:      return "war answer";      // BL-1459
        case corp_verb::offer_peace:     return "peace offer";     // BL-1428
        case corp_verb::accept_peace:    return "peace acceptance"; // BL-1428
        case corp_verb::refuse_peace:    return "peace refusal";   // BL-1428
        case corp_verb::impose_peace:    return "imposed peace";   // BL-1428
        case corp_verb::set_embargo:     return "embargo";         // BL-1418; a rival's under BL-1481
        case corp_verb::survey:        return "survey";
        case corp_verb::hire_unit:     return "hire unit";
        case corp_verb::place_sell_order:   return "sell order";
        case corp_verb::remove_sell_order:  return "sell-order withdrawal";
        case corp_verb::set_workforce_auto: return "workforce auto";
        // BL-350's procurement trio. Absent, these fell through to the generic
        // "action" below, so a contract decision would narrate itself into the
        // world history log as "Corp 34590 ordered a action". Exhaustive now —
        // though -Wswitch had been warning about it all along, under -Wall
        // without -Werror, so the omission was visible on every build.
        case corp_verb::request_quote:      return "quote request";
        case corp_verb::accept_quote:       return "quote acceptance";
        case corp_verb::cancel_contract:    return "contract cancellation";
        // BL-452's convoy pair. The scorer does not emit either verb (the
        // auto-dispatcher still runs the AI's logistics), but an agent on the
        // MCP seam can, and this label is what the world history log narrates
        // whatever the seam applied.
        case corp_verb::dispatch_convoy:    return "convoy dispatch";
        case corp_verb::hold_convoy:        return "convoy hold";
        // BL-1266's trade verbs; the scorer emits them under the BL-1267 grant.
        case corp_verb::set_trade:          return "trade";
        case corp_verb::clear_trade:        return "trade withdrawal";
        case corp_verb::set_trade_reserve:  return "trade reserve";
        // BL-1613: the seat's Early Space verbs; no scorer issues them.
        case corp_verb::queue_space_research:   return "Early Space research";
        case corp_verb::unqueue_space_research: return "Early Space unqueue";
    }
    return "action";
}

const char* corp_decision_reason_label(corp_decision_reason r)
{
    switch (r)
    {
        case corp_decision_reason::best_build:     return "best available build site";
        case corp_decision_reason::dial_workforce: return "workforce margin";
        case corp_decision_reason::dial_recipe:    return "recipe margin";
        case corp_decision_reason::dial_idle:      return "sustained losses";
        case corp_decision_reason::dial_resume:    return "now profitable";
        case corp_decision_reason::survey_expand:  return "discovery within budget";
        case corp_decision_reason::hire_available: return "roster row available";
        case corp_decision_reason::trade_surplus:  return "stock piled up past the hold threshold";
        case corp_decision_reason::trade_pin:      return "route margin per point";
        case corp_decision_reason::trade_unpin:    return "route now loses";
        case corp_decision_reason::trade_reserve:  return "reserve matches manual trades";
        case corp_decision_reason::rocket_works:   return "no works supplies its Launchpad";
    }
    return "unspecified";
}

float corp_personality_jitter(entity_id corp, uint64_t personality_seed)
{
    const uint64_t h = mix64(personality_seed ^ (static_cast<uint64_t>(corp) * 0x9e3779b97f4a7c15ull));
    // Map to [0.9, 1.1]: constant per campaign, deterministic by construction.
    return 0.9f + 0.2f * static_cast<float>(h % 10000ull) / 10000.0f;
}

bool& proc_trace_armed()
{
    static bool armed = false;
    return armed;
}

bool& industry_startup_enabled()
{
    static bool on = false;
    return on;
}

std::map<entity_id, nation_build_tally>& nation_build_tally_log()
{
    static std::map<entity_id, nation_build_tally> log;
    return log;
}

float corp_reserve_floor(const world& w, const recipe_registry& reg,
                         entity_id corp, const corp_ai_params& p)
{
    // BL-1401: the actor may be a nation (its state_assets are its buildings).
    const std::vector<entity_id>* assets = assets_of(w, corp);
    if (assets == nullptr)
        return p.floor_constant;
    float wage_bill = 0.0f;
    for (const entity_id bid : *assets)
    {
        const auto bit = w.buildings.find(bid);
        if (bit == w.buildings.end())
            continue;
        const building_component& b = bit->second;
        if (b.decommissioned || b.ticks_remaining > 0)
            continue;
        wage_bill += reg.economics(b.type).base_wage * b.workforce_assigned;
    }
    // One tick is one quarter, so wage_bill IS the quarterly wage bill.
    return std::max(p.floor_constant, p.floor_wage_mult * wage_bill);
}

product_stack_retool product_stack_retool_speaker(const world& w, const recipe_registry& reg,
                                                  entity_id building,
                                                  const std::set<entity_id>& actor_assets)
{
    product_stack_retool out;
    const auto bit = w.buildings.find(building);
    if (bit == w.buildings.end())
        return out;
    const building_component& me = bit->second;
    const bool site = me.type == building_type::extraction_site; // BL-1867: its deposit's stack
    if (!site && me.type != building_type::processing_facility)
        return out;
    const recipe* rc = site ? nullptr : reg.get_recipe(me.recipe);
    if (!site && rc == nullptr)
        return out;
    const std::vector<entity_id> mates = site
        ? placement_rules::stack_members(w, me.tile, me.type, me.target_resource)
        : product_stack_members(w, reg, me.tile, me.recipe);
    out.billed = mates.size();
    for (const entity_id m : mates) // ascending: the first eligible is the lowest id
    {
        const auto it = w.buildings.find(m);
        if (it == w.buildings.end() || actor_assets.count(m) == 0)
            continue;
        const building_component& mb = it->second;
        if (mb.ticks_remaining > 0 || mb.state_idle || mb.decommissioned || mb.ai_cooldown > 0)
            continue;
        if (out.speaker == null_entity)
            out.speaker = m;
        ++out.active;
    }
    return out;
}

corp_priority_bucket bucket_for_reason(corp_decision_reason reason)
{
    switch (reason)
    {
        case corp_decision_reason::dial_idle:
            return corp_priority_bucket::must_have; // stops wage/maintenance bleed now
        case corp_decision_reason::dial_recipe:
        case corp_decision_reason::dial_workforce:
        case corp_decision_reason::dial_resume:
            return corp_priority_bucket::should_have; // feeds/tunes a running asset
        case corp_decision_reason::trade_surplus:
            // Should-Have, not Nice-to-Have: listing accumulated stock carries no
            // capex — it BRINGS cash in — so it can never starve a higher bucket,
            // which is the whole test the buckets apply. It is not Must-Have
            // because nothing breaks if the stock sits another quarter.
            return corp_priority_bucket::should_have;
        case corp_decision_reason::trade_unpin:
            // Must-Have, as dial_idle is: a manual trade that loses runs "until
            // its owner changes it" (TRADE.md § A trade), so every tick it stands
            // is a bleed, and clearing it carries no capex.
            return corp_priority_bucket::must_have;
        case corp_decision_reason::trade_reserve:
            // Bookkeeping that keeps a pinned trade supplied with points; no spend.
            return corp_priority_bucket::should_have;
        case corp_decision_reason::trade_pin:
            // Nice-to-Have: a new route lays cash out at the source every tick
            // before the landing pays it back — expansion, under the stricter floor.
        case corp_decision_reason::best_build:
        case corp_decision_reason::survey_expand:
        case corp_decision_reason::hire_available:
        case corp_decision_reason::rocket_works:
        default:
            return corp_priority_bucket::nice_to_have; // expansion
    }
}

// ---------------------------------------------------------------------------
// Standing — the composite index (BL-700, AI_OPPONENT.md § "Standing")
// ---------------------------------------------------------------------------

const char* standing_component_name(standing_component c)
{
    switch (c)
    {
        case standing_component::economic: return "economic";
        case standing_component::research: return "research";
        case standing_component::military: return "military";
    }
    return "unknown";
}

namespace {

/// NET WORTH: cash, plus the assessed value of the corp's buildings, plus the
/// assessed value of the stock it holds. In credits.
float standing_economic(const world& w, const recipe_registry& reg,
                        entity_id corp, const nation_component& cc)
{
    (void)corp;
    // Accumulated in double and narrowed once at the end. The terms differ by
    // orders of magnitude (a five-figure balance against a fractional pool
    // quantity), which is exactly where float accumulation loses the small
    // ones; the walk order is fixed, so this stays a deterministic answer.
    double worth = cc.treasury; // BL-1407: the actor is a nation

    // BUILDINGS, AT HISTORICAL COST — the registry's flat `build_cost`, summed
    // over `assets` (a vector: authored order, deterministic). This is
    // DELIBERATELY the same definition `budget_system.cpp` files as
    // `quarterly_return::book_value`, and it is one definition rather than a
    // second: the build press charges `build_cost + material_cost`, where that
    // second term is priced at the CURRENT MARKET, and folding it in would make
    // a corp's standing move on commodity prices it does not own.
    for (const entity_id bid : cc.state_assets)
    {
        const auto bit = w.buildings.find(bid);
        if (bit == w.buildings.end())
            continue;
        worth += reg.build_credits_for(bit->second.type, bit->second.target_resource, bit->second.recipe);
    }

    // BL-1265 (MARKETS.md § The shelf economy): corporations hold no stock —
    // every good is the market's from the moment it lands — so there is no
    // held-stock term; worth is cash and buildings.

    return static_cast<float>(worth);
}

/// MILITARY: summed `unit_strength` over the units this corp fields.
float standing_military(const world& w, entity_id corp)
{
    // BL-459: strength is DERIVED — there is no stored `strength` field, and
    // `unit_roster.hpp`'s function is the only place the roster's per-type
    // quality and the unit's supply factor are applied.
    //
    // Accumulated as an INTEGER, exactly as condition_set.cpp's
    // `military_strength` subject does and for the same reason: `w.units` is an
    // unordered_map, so the walk order follows hash layout, and float addition
    // is not associative. An int64 accumulator makes the sum order-independent
    // by construction rather than by luck.
    int64_t s = 0;
    for (const auto& [uid, u] : w.units)
        if (u.owner == corp)
            s += unit_strength(w, u);
    return static_cast<float>(s);
}

} // namespace

standing_index corp_standing_index(const world& w, const recipe_registry& reg,
                                  entity_id corp, const corp_ai_params& p)
{
    standing_index out;

    const auto cit = w.nations.find(corp); // BL-1407: the actor is a nation
    if (cit == w.nations.end())
        return out; // an unknown actor stands at zero on every component
    const nation_component& cc = cit->second;

    // The measurement switch. A FOURTH COMPONENT ADDS ONE LINE HERE and nothing
    // else in this function — see `standing_component`'s append-only note.
    out.component[static_cast<std::size_t>(standing_component::economic)] =
        standing_economic(w, reg, corp, cc);
    // RESEARCH: zero. The per-corp BL-332 accumulator it read retired with
    // BL-1273 (NR-1023): the NATION holds technology, so a firm holds no
    // research level of its own. The slot stays (append-only enum, and a
    // corporation's research stake is RESEARCH.md's open question); it read
    // 0.0 on every measured corp-row before the retirement too (BL-697).
    out.component[static_cast<std::size_t>(standing_component::research)] = 0.0f;
    out.component[static_cast<std::size_t>(standing_component::military)] =
        standing_military(w, corp);

    // A LOOP, not three hand-written terms: this is what makes a fourth
    // component an addition rather than a rewrite.
    double total = 0.0;
    for (std::size_t i = 0; i < standing_component_count; ++i)
        total += static_cast<double>(out.component[i]) *
                 static_cast<double>(p.standing_weights[i]);
    out.total = static_cast<float>(total);
    return out;
}

float corp_should_have_buffer(const world& w, const recipe_registry& reg,
                              const economy_report& report, entity_id corp)
{
    // BL-1401: the actor may be a nation (its state_assets are its buildings).
    const std::vector<entity_id>* assets = assets_of(w, corp);
    if (assets == nullptr)
        return 0.0f;
    float buffer = 0.0f;
    for (const entity_id bid : *assets)
    {
        const auto bit = w.buildings.find(bid);
        if (bit == w.buildings.end())
            continue;
        const building_component& b = bit->second;
        if (b.type != building_type::processing_facility)
            continue;
        if (b.decommissioned || b.ticks_remaining > 0)
            continue;
        const building_profit bp = estimate_building_profit(w, reg, report, bid);
        if (bp.has_data)
            buffer += std::max(0.0f, bp.input_cost);
    }
    return buffer;
}

namespace {
/// BL-1227 (AI_OPPONENT.md § 2B, "A market with no bid is read by what it
/// lists"): for a good with NO posted demand in market @p m, does the build
/// veto fire? true = vetoed (no bid against listed supply, or a dead market
/// in play); false = a bid exists after all (the silenced want) or no signal
/// (a market that has never cleared). Only meaningful when demand[r] <= 0.
bool zero_bid_veto(const world& w, const market_component& m, std::size_t r, int hold_ticks)
{
    // WHAT COUNTS AS A BID for the veto test (Ben, 2026-10-07; AI_OPPONENT.md
    // § 2B): demand PLUS the want the fair-price ceiling silenced
    // (`hauler_want`, the last clear's aggregate, serialised like demand).
    // Processors priced out of an input post no demand for it, yet they are
    // its buyers — vetoing a mine there would refuse it exactly when it is
    // needed most. A silenced want is a bid with no posted quantity to
    // forecast against, so the build takes no penalty (no ratio to read).
    //
    // PLUS the UNPOSTED bid (Ben, 2026-10-07/08): the space programme, network
    // upkeep and procurement WANT, filled or not; launch fuel and own-pool
    // building upkeep; what a running processor here consumes (observable,
    // DISCOVERY.md § Competitor visibility). Held for the scorer's cadence:
    // a record no older than `hold_ticks` still counts, so every corporation
    // that evaluates between two records sees it. A buyer that takes or wants
    // goods without posting a bid is still a buyer.
    //
    // The sum is `composite_bid` (components.hpp), the veto's own definition,
    // read for presence. The workforce dial does NOT read it: its narrower
    // buyer signal is `dial_bid` (§ 11, the dial reads stock-fed consumers).
    // Called only with demand[r] <= 0, so a positive composite here is exactly
    // the silenced want or the held unposted bid.
    if (composite_bid(m, r, w.current_econ_tick, hold_ticks) > 0.0f)
        return false;
    // BL-1227 (idle mines, the boom): ZERO BID AGAINST LISTED SUPPLY IS A
    // GLUT, not a missing signal. Both halves are public: the market lists
    // supply and nobody bids for it, so the projected ratio
    // (supply + added) / demand is unbounded — past any veto. Reading it as
    // "no signal" let the scorer build 1,745 fibre and 461 hides sites into
    // markets with no buyer (no Weaver, no Tannery, no household bid;
    // 100% of them at demand 0, fibre's listed supply ~412k), pricing
    // output nobody buys at the band floor (~0.26 base) as revenue.
    if (m.supply[r] > 0.0f)
        return true;
    // No bid AND nothing listed (Ben, 2026-10-07; AI_OPPONENT.md, "A market
    // with no bid is read by what it lists"): once the market has CLEARED,
    // that is a DEAD market — the clear ran and nobody bid or listed — and
    // the build is vetoed (peat: 80 sites placed this way in play, every
    // one idled). Only before the market has ever cleared is it no signal.
    //
    // "Has cleared" from existing state, no new field: clear_markets runs
    // once per econ step, AFTER the economy step the scorer runs in, so at
    // econ step k > 0 every market standing at step k-1 has cleared. A
    // market that has cleared bids or lists SOMETHING (households bid every
    // tick wherever people live); one whose every supply and demand slot is
    // still zero is read as not yet cleared — the market emergence carves
    // mid-tick (market_clearing.cpp) opens exactly so, with nothing written
    // until its first clear.
    //
    // The test is `market_has_cleared` (components.hpp), shared with the
    // workforce dial's base forecast (BL-1217): true = dead for this good,
    // false = never cleared (nothing written yet), no signal.
    return market_has_cleared(m, w.current_econ_tick);
}

/// The same test at a tile's market: true when a build there of @p target is
/// vetoed by the zero-bid rule (no demand posted AND zero_bid_veto) — the one
/// veto the chain start (§ 11) may lift. False with no market, or with demand.
/// BL-1442 (post-capacity starvation; AI_OPPONENT.md, "A plant the treasury
/// cannot run is not built"): what one tick of a producing building @p cmd would
/// build costs its owner to RUN once it stands, read exactly as the funding
/// gate will read it (`state_building_cost_bound`, state_industry.hpp) on the
/// building as `construct_building` authors it — its type, tile, target and
/// recipe, the staffing construction gives it, complete. Public prices only (the
/// bound reads its market's posted prices). 0 for any build that is not an
/// extraction site or a processing facility: only a plant runs a recipe or a
/// deposit, and only those are what this reserve is for.
float build_run_bound(const world& w, const recipe_registry& reg, const corp_command& cmd)
{
    if (cmd.type != building_type::extraction_site && cmd.type != building_type::processing_facility)
        return 0.0f;
    building_component b;
    b.tile               = cmd.tile;
    b.type               = cmd.type;
    b.workforce_assigned = construction_initial_workforce(cmd.type);
    b.workforce_target   = default_workforce_target(cmd.type);
    if (cmd.type == building_type::extraction_site)
        b.target_resource = cmd.target;
    else
        b.recipe = (cmd.recipe != no_recipe) ? cmd.recipe : reg.default_recipe_id_at(w, cmd.tile);
    const float bound = state_building_cost_bound(w, reg, b);
    return std::isfinite(bound) && bound > 0.0f ? bound : 0.0f;
}

bool zero_bid_veto_at(const world& w, entity_id tile, resource_type target, int hold_ticks)
{
    const entity_id mid = market_for_tile(w, tile);
    const auto      mit = w.markets.find(mid);
    if (mid == null_entity || mit == w.markets.end())
        return false;
    const std::size_t r = static_cast<std::size_t>(target);
    return mit->second.demand[r] <= 0.0f && zero_bid_veto(w, mit->second, r, hold_ticks);
}
} // namespace

std::vector<extraction_trace_row>*& corp_extraction_trace_sink()
{
    thread_local std::vector<extraction_trace_row>* sink = nullptr;
    return sink;
}

entity_id running_consumer_market(const world& w, const recipe_registry& reg,
                                  const building_report& br, float* runs_out)
{
    if (br.type != building_type::processing_facility || !br.active || !(br.output_quantity > 0.0f))
        return null_entity;
    const auto bit = w.buildings.find(br.building);
    if (bit == w.buildings.end() || bit->second.decommissioned || bit->second.ticks_remaining > 0)
        return null_entity;
    const recipe* rc = reg.get_recipe(br.recipe);
    if (rc == nullptr)
        return null_entity;
    float total_out = 0.0f;
    for (const float o : rc->outputs)
        total_out += o;
    if (!(total_out > 0.0f))
        return null_entity;
    if (runs_out != nullptr)
        *runs_out = br.output_quantity / total_out;
    return market_for_tile(w, bit->second.tile);
}

market_good_draw running_consumer_draws(const world& w, const recipe_registry& reg,
                                        const economy_report& report)
{
    market_good_draw out;
    for (const building_report& br : report.buildings)
    {
        // A site's method draws as a plant does (PRODUCTION.md § Extraction methods, BL-1867).
        if (br.type == building_type::extraction_site && br.method_units > 0.0f)
        {
            const auto    bit = w.buildings.find(br.building);
            const recipe* m   = bit != w.buildings.end() ? reg.extraction_method(bit->second.recipe) : nullptr;
            const entity_id at = m != nullptr ? market_for_tile(w, bit->second.tile) : null_entity;
            if (at != null_entity)
                for (std::size_t r = 0; r < resource_count; ++r)
                    if (m->inputs[r] > 0.0f)
                        out[std::make_pair(at, r)] += m->inputs[r] * br.method_units;
            continue;
        }
        float           runs = 0.0f;
        const entity_id mid  = running_consumer_market(w, reg, br, &runs);
        if (mid == null_entity)
            continue;
        const recipe* rc = reg.get_recipe(br.recipe);
        for (std::size_t r = 0; r < resource_count; ++r)
            if (rc->inputs[r] > 0.0f)
                out[std::make_pair(mid, r)] += rc->inputs[r] * runs;
    }
    return out;
}

pending_output_map pending_plant_output(const world& w, const recipe_registry& reg)
{
    std::vector<entity_id> ids;
    for (const auto& [bid, b] : w.buildings)
        if (b.ticks_remaining > 0 && !b.decommissioned
            && (b.type == building_type::extraction_site || b.type == building_type::processing_facility))
            ids.push_back(bid);
    std::sort(ids.begin(), ids.end());
    pending_output_map out;
    for (const entity_id bid : ids)
    {
        const building_component& b = w.buildings.at(bid);
        const entity_id mid = market_for_tile(w, b.tile);
        if (mid == null_entity)
            continue;
        // Read as the site will stand: complete, at the staffing construction
        // gave it (building_output's NOMINAL form - no report).
        building_component done = b;
        done.ticks_remaining = 0;
        done.days_remaining  = 0;
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            const float o = building_output(w, reg, bid, done, r, nullptr);
            if (o > 0.0f)
                out[std::make_pair(mid, r)] += o;
        }
    }
    return out;
}

plants_to_come coming_plants(const world& w, const recipe_registry& reg, entity_id viewer)
{
    plants_to_come out;
    // What @p b makes and draws a month as it stands complete, added or (an upgrade's old
    // plant, whose figures the market already carries) taken off.
    const auto add = [&](building_component b, float sign) {
        const entity_id mid = market_for_tile(w, b.tile);
        if (mid == null_entity)
            return;
        b.ticks_remaining = 0;
        b.days_remaining  = 0;
        const recipe* const method = b.type == building_type::extraction_site ? reg.extraction_method(b.recipe) : nullptr;
        const float root = method != nullptr ? extraction_nominal(w, reg, b, 1.0f) : 0.0f;
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            const float made  = building_output(w, reg, null_entity, b, r, nullptr);
            const float drawn = method != nullptr ? std::max(0.0f, extraction_method_need(*method, r, root))
                                                  : building_draw(reg, b, r);
            if (made > 0.0f)
                out.makes[std::make_pair(mid, r)] += sign * made;
            if (drawn > 0.0f)
                out.draws[std::make_pair(mid, r)] += sign * drawn;
        }
    };
    const auto take_off = [&](entity_id old) {
        if (const auto it = w.buildings.find(old); it != w.buildings.end())
            add(it->second, -1.0f);
    };
    const auto is_plant = [](building_type t) {
        return t == building_type::extraction_site || t == building_type::processing_facility;
    };

    std::vector<entity_id> ids;
    for (const auto& [bid, b] : w.buildings)
        if (b.ticks_remaining > 0 && !b.decommissioned && is_plant(b.type))
            ids.push_back(bid);
    std::sort(ids.begin(), ids.end());
    for (const entity_id bid : ids)
    {
        const building_component& b = w.buildings.at(bid);
        add(b, 1.0f);
        if (b.replaces != null_entity)
            take_off(b.replaces);
    }

    // The viewer's own orders waiting (another nation's are private), as the building each will be, at construction's staffing.
    std::map<std::tuple<entity_id, building_type, resource_type, std::uint16_t>, int> ahead; // like orders before this one
    for (const world::queued_build& q : w.build_queue) // issue order: a fixed sum
    {
        if (q.nation != viewer || !is_plant(q.type))
            continue;
        building_component b{};
        b.tile               = q.tile;
        b.type               = q.type;
        b.target_resource    = q.target;
        b.recipe             = q.type == building_type::processing_facility && q.recipe == no_recipe
                                   ? reg.default_recipe_id_at(w, q.tile) : q.recipe;
        b.workforce_assigned = construction_initial_workforce(q.type);
        b.workforce_target   = default_workforce_target(q.type);
        add(b, 1.0f);
        int& skip = ahead[std::make_tuple(q.tile, q.type, q.target, b.recipe)];
        if (const entity_id old = trade_in_building(w, reg, q.tile, q.type, q.target, b.recipe, skip); old != null_entity)
            take_off(old);
        ++skip;
    }
    return out;
}

float price_ahead(const recipe_registry& reg, const market_component& m, std::size_t r,
                  float add_supply, float add_demand)
{
    const float wanted = std::max(0.0f, m.demand[r]) + std::max(0.0f, add_demand);
    // Nothing wanted in public is no quantity to forecast against, not a want of none: the
    // good's buyer may post no demand (the space programme). `zero_bid_veto` judges it.
    if (!(m.base_price[r] > 0.0f) || reg.grid_goods().is_grid[r] || !(wanted > 0.0f))
        return posted_price(m, r);
    const price_band_params& pb   = reg.price_band();
    const float              base = m.base_price[r];
    const float listed = std::max(0.0f, m.supply[r]) + std::max(0.0f, add_supply);
    const auto target = [&](float want) {
        const float shelf = listed > want ? std::max(0.0f, pb.shelf_supply_ticks) * want : 0.0f;
        return price_target(base, listed + shelf, want, pb.floor_mult, pb.ceil_mult);
    };
    // The people's bids answer the price (POPULATION.md § Population demand), so the want is
    // re-read at the price it leads to: a good with no maker stands at the ceiling and few bid
    // for it, and more will once a plant brings it down. The plants' wants do not move.
    const float elastic = std::min(wanted, std::max(0.0f, m.household_bid[r]) + std::max(0.0f, m.background_bid[r]));
    if (!(elastic > 0.0f))
        return target(wanted);
    const population_demand_params& pd = reg.population_demand();
    const auto answer = [&](float price) {
        return std::clamp(std::pow(base / price, pd.demand_elasticity), pd.elasticity_min, pd.elasticity_max);
    };
    const float now = answer(posted_price(m, r));
    if (!(now > 0.0f))
        return target(wanted);
    // The target only falls as the price asked rises, so one price answers itself: halve to it.
    float lo = base * pb.floor_mult, hi = base * pb.ceil_mult;
    for (int i = 0; i < 20; ++i)
    {
        const float mid = 0.5f * (lo + hi);
        if (target(wanted - elastic + elastic * answer(mid) / now) > mid)
            lo = mid;
        else
            hi = mid;
    }
    return 0.5f * (lo + hi);
}

/// The quarters an authored build spans, by the arithmetic the construction gate uses
/// (`construction_build_ticks` at a site multiplier of 1). A duration is authored in days
/// and need not be a whole number of quarters, and a 120-day site gates for two ticks,
/// so a truncating cast would read its horizon one quarter short.
static int authored_build_ticks(const building_economics& e)
{
    const int q    = k_construction_quarter_days;
    const int days = std::max(0, static_cast<int>(std::lround(e.build_duration_ticks * static_cast<float>(q))));
    return (days + q - 1) / q;
}

float forecast_glut_multiplier(const world& w, entity_id tile, resource_type target,
                               float added_rate_per_tick, int horizon_ticks,
                               const corp_ai_params& p, const pending_output_map* pending)
{
    if (added_rate_per_tick <= 0.0f)
        return 1.0f;
    const entity_id mid = market_for_tile(w, tile);
    if (mid == null_entity)
        return 1.0f; // no market to glut — nothing to forecast against
    const auto mit = w.markets.find(mid);
    if (mit == w.markets.end())
        return 1.0f;
    const market_component& m = mit->second;
    const std::size_t r = static_cast<std::size_t>(target);
    const float demand = m.demand[r]; // PUBLIC aggregate only (BL-068) — same fact a rival sees.
    if (demand <= 0.0f)
        return zero_bid_veto(w, m, r, std::max(1, p.cadence_k)) ? 0.0f : 1.0f; // BL-1227: read by what it lists
    // BL-1979 (demand test scale): the run is weighed against a QUARTER of the market's demand,
    // so the horizon is read in quarters. `demand` and `supply` are one tick's, and a tick is a
    // month (BL-1642): read in ticks, the run was months of output against one month's demand,
    // and a plant was refused wherever the market wanted under three or four times its output.
    const float horizon = static_cast<float>(std::max(1, horizon_ticks))
                        / static_cast<float>(k_econ_ticks_per_quarter);
    // BL-1442 (AI_OPPONENT.md, "The glut forecast counts the plants already
    // building"): the sites under construction at this market list their output
    // here once they stand, so their nominal rate joins the listed supply - a
    // public fact, as the draw side's pending processors are (input_reach.cpp,
    // BL-1234 round 2). Blind to them, every actor due while they built read the
    // same thin supply and built into one glut (seed 37: 14 oil-fired plants
    // started on one market in 42 ticks, power at 0.55 of base by tick 50).
    float pending_supply = 0.0f;
    if (pending != nullptr)
        if (const auto pit = pending->find(std::make_pair(mid, r)); pit != pending->end())
            pending_supply = pit->second;
    const float projected_supply = m.supply[r] + pending_supply + added_rate_per_tick * horizon;
    const float ratio = projected_supply / demand;
    if (ratio <= p.glut_taper_ratio)
        return 1.0f;
    if (ratio >= p.glut_veto_ratio)
        return 0.0f;
    const float span = std::max(1.0e-6f, p.glut_veto_ratio - p.glut_taper_ratio);
    return 1.0f - (ratio - p.glut_taper_ratio) / span;
}

namespace {
// ---------------------------------------------------------------------------
// BL-1401 — the actor the scorer runs (AI_OPPONENT.md § 11, "Every AI nation
// builds its own economy", Ben 2026-10-23; NATIONS.md § What a nation owns)
// ---------------------------------------------------------------------------
// The scorer's actor is EITHER a corporation or a nation, read through one view
// so no scorer read names the kind it is reading. Every corporation still acts
// (they are folded away by BL-1402); every nation acts beside them, majors and
// minors alike, through the as_nation verbs (cmd.corp == cmd.as_nation == the
// nation), paid from its uncommitted treasury and building only on its own
// ground. The player's nation is the player's: skipped exactly as the player's
// corp is, and lifted by the same spectate override.
struct ai_actor
{
    entity_id id          = null_entity;
    bool      is_nation   = false;
    /// The nation whose ground it builds on and whose tree it reads: a corp's
    /// home nation, or the nation itself.
    entity_id home_nation = null_entity;
    /// Its buildings: a corporation's `assets`, a nation's `state_assets`.
    const std::vector<entity_id>* assets = nullptr;
    /// Its specialist premise: a corporation's focus, or the nation's
    /// economic_focus read onto the same three values (the enums mirror).
    industrial_focus focus = industrial_focus::extraction;
    /// The human seat: the player's corp, or the player's nation.
    bool      is_player   = false;
    /// A corporation's HQ (the muster-base anchor); null for a nation.
    entity_id hq_building = null_entity;
};

/// BL-1401: the scorer's per-actor books, keyed by owner — the trade purse and
/// reserve the trade candidates read. A corporation's come from its record; a
/// nation holds none yet (trade.cpp makes points for corporations only), so its
/// books read zero and it proposes no trade. NOT SERIALISED and not persistent:
/// rebuilt from the world on every read, so there is nothing to save.
struct ai_books
{
    float trade_points  = 0.0f;
    float trade_reserve = 0.0f;
};

industrial_focus focus_of_nation(economic_focus f)
{
    switch (f)
    {
        case economic_focus::extraction: return industrial_focus::extraction;
        case economic_focus::processing: return industrial_focus::processing;
        case economic_focus::trade:      return industrial_focus::trade;
    }
    return industrial_focus::extraction;
}

/// The view of @p id as an actor, or false when it is neither a corporation nor
/// a nation. Pointers into the world's maps: valid for the evaluation (nothing
/// in the scorer adds or removes a corporation or a nation).
bool make_actor(const world& w, entity_id id, ai_actor& out)
{
    out = ai_actor{};
    out.id = id;
    // BL-1407: every actor is a nation (the corporation actor path is deleted).
    // BL-1562 (NATIONS.md § Elimination): an ended nation drops out of every scorer. It
    // keeps its slot in `sorted_actor_ids`, so the survivors' cadence never shifts.
    if (const auto nit = w.nations.find(id); nit != w.nations.end() && !nit->second.ended)
    {
        out.is_nation   = true;
        out.home_nation = id;
        out.assets      = &nit->second.state_assets;
        out.focus       = focus_of_nation(nit->second.focus);
        out.is_player   = is_seated(w, id); // BL-1899: any seat, not only the first
        return true;
    }
    return false;
}

/// What the actor may spend now: a corporation's balance, a nation's
/// uncommitted treasury (state_industry.hpp).
float actor_money(const world& w, const ai_actor& a)
{
    return a.is_nation ? state_uncommitted_treasury(w, a.id) : 0.0f; // BL-1407: always a nation
}

ai_books actor_books(const world& w, const ai_actor& a)
{
    // BL-1651 (Ben, 2026-11-15, "export to other markets"; TRADE.md § Who may trade): a
    // nation's own books - the points its trade buildings made last pass and its reserve -
    // so an AI nation sets its own manual trades, the grant TRADE.md names. The
    // corporation's books are deleted (BL-1407).
    ai_books b;
    if (const auto nit = w.nations.find(a.id); a.is_nation && nit != w.nations.end())
    {
        b.trade_points  = nit->second.trade_points;
        b.trade_reserve = nit->second.trade_reserve;
    }
    return b;
}

/// The actor set, ascending id: every corporation and every nation. Sorted, so
/// the visit order and the cadence index are functions of the ids alone. The
/// player's corp and nation are IN the set (they are skipped by the guard, not
/// by the set), so a spectated run changes who acts, never when the rest do.
std::vector<entity_id> sorted_actor_ids(const world& w)
{
    // BL-1407: the actors are the NATIONS — generation creates no corporation,
    // so the scorer's corporation actor path is dropped.
    std::vector<entity_id> ids;
    ids.reserve(w.nations.size());
    for (const auto& kv : w.nations)
        ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    return ids;
}

/// A surveyed, deposit-bearing tile ranked as a build-candidate site.
/// Corp-independent: survey state and deposit richness are world facts, not
/// per-corp knowledge (BL-068's activity fog gates market visibility, not
/// geographic survey). Populated once per tick and read by every due corp,
/// rather than rescanned per corp — see BL-253.
struct extraction_site
{
    entity_id     tile;
    float         suitability;
    resource_type target;
    /// BL-1401: the nation whose ground the tile is — the only actor that may
    /// build there (NATIONS.md § Own ground). Never null in a ranked list.
    entity_id     nation = null_entity;
};

/// BL-1401: the ranked sites, per nation (ascending id). Each nation's list is
/// the BL-711 per-resource top-K over ITS OWN tiles only, so the shared cut is
/// never spent on ground the actor's door refuses (BL-1399's own-ground rule):
/// a global top-K put every actor's few candidates on whichever nation held the
/// world's richest deposits, and every other actor's builds were refused at the
/// seam. Ground no nation holds offers nothing to anyone.
using ranked_site_map = std::map<entity_id, std::vector<extraction_site>>;

/// The O(tiles) half of the build-candidate scan, hoisted out of the per-corp
/// loop (BL-253): `run_corp_strategic_step` used to walk every tile for every
/// due corp this tick, an O(corps x tiles) term that dominates the tick at
/// scale (measured: time ~ size^1.28 in BL-250's scaling sweep). Everything
/// this function reads — composition, survey, deposit richness, landform —
/// is a world fact, not per-corp state, so the ranked top-M list is identical
/// for every corp evaluating this tick; only the later can_place_in_world
/// filter (tech gate, logistics reach) and scoring are genuinely per-corp,
/// and both run over this already-truncated top-M list, not the full tile set.
/// Per-resource siting pull from unmet recipe demand (BL-440).
///
/// `wanted` counts the loaded recipes naming the resource as an input — a static
/// property of the recipe graph, so it is identical for every corp and every
/// tick. `sites` counts the extraction sites in the world already NAMED for it,
/// which is what makes the pull self-limiting: the first mine for a starved good
/// halves the bonus, the third quarters it, and a well-supplied resource gets
/// essentially nothing.
///
/// Deliberately keyed on sites-named-for-it rather than on units produced: the
/// count answers "has anyone opened a mine for this", which a production figure
/// lags by a whole construction. (Under the retired BL-437 basket a starved good
/// also trickled in as a by-product of mines placed for something richer; a site
/// now mines its target, PRODUCTION.md § A site mines its target.)
std::array<float, resource_count> input_demand_weights(const world& w,
                                                       const recipe_registry& reg,
                                                       const corp_ai_params& p)
{
    std::array<float, resource_count> weight;
    weight.fill(1.0f);
    if (p.input_demand_pull <= 0.0f)
        return weight; // conversion disabled: pre-BL-440 behaviour

    std::array<int, resource_count> wanted{};
    const int n = reg.recipe_count(building_type::processing_facility);
    for (int i = 0; i < n; ++i)
    {
        const recipe& rc = reg.recipe_at(building_type::processing_facility, i);
        for (std::size_t r = 0; r < resource_count; ++r)
            if (rc.inputs[r] > 0.0f)
                ++wanted[r];
    }

    std::array<int, resource_count> sites{};
    for (const auto& [bid, b] : w.buildings)
        if (b.type == building_type::extraction_site)
            ++sites[static_cast<std::size_t>(b.target_resource)];

    for (std::size_t r = 0; r < resource_count; ++r)
        if (wanted[r] > 0)
            weight[r] = 1.0f + p.input_demand_pull * static_cast<float>(wanted[r])
                                                   / static_cast<float>(1 + sites[r]);
    return weight;
}

/// Rank the world's buildable extraction sites, keeping the best K OF EACH
/// RESOURCE (BL-711; AI_OPPONENT.md - Selection must be scale-free).
///
/// This used to keep a global top-M over `deposit x affinity x demand_weight`.
/// Deposit magnitudes span three orders for reasons that have nothing to do
/// with desirability - ore is physically a larger number than clay - so that
/// truncation did not rank the field, it deleted most of it. Measured on the
/// ancient band: all 8 surviving rows were iron_ore, from 12287.6 down to a
/// 7859.8 cut-off, against a best-in-world of 297.2 for clay, 75.0 for peat and
/// 507.2 for hides. Those resources were not rarely chosen; they were never
/// CANDIDATES, anywhere, for any corp, in any world.
///
/// The symptom surfaced far downstream and looked like a different bug entirely:
/// 30 Peat Kilns standing against 0 peat mines, 22 Potter's Kilns against 0 clay
/// mines. The scorer was not wrong - it correctly declined every candidate it
/// was shown, and the only resource it was ever shown was the glutted one.
///
/// `input_demand_pull` (BL-440) fires here and cannot fix it: bounded at
/// 1 + pull x wanted/(1 + sites), it reached 9x for clay and could not close a
/// 60x gap. A bounded multiplier cannot rescue an unbounded ordering.
///
/// THIS IS BL-440's OWN TRAP, ONE ALTITUDE UP. That item fixed the TILE-LOCAL
/// version - a tile used to offer only its richest deposit - and its comment
/// named the shape exactly: pre-selecting the richest was a TILE-LOCAL
/// heuristic answering a WORLD-level question. The world-level truncation was
/// left standing, which is the identical defect written at a different
/// altitude. Hence the rule now sits in AI_OPPONENT.md rather than in a comment.
///
/// Buckets walk in ASCENDING RESOURCE INDEX, not in `k_extractable` order, so
/// the returned order is a function of the resource enum rather than of a
/// list's authoring order - registering a new extractable appends, it does not
/// reshuffle. Within a bucket the comparator is the one the global sort used,
/// tile-id tie-break included.
ranked_site_map rank_extraction_sites(const world& w, const recipe_registry& reg,
                                      int top_k_per_resource,
                                      const std::array<float, resource_count>& demand_weight)
{
    std::vector<extraction_site> sites;
    sites.reserve(w.tiles.size() / 2); // most land tiles carry some deposit
    // BL-1198: the Well bucket's candidates, ranked below on their own keys.
    struct well_candidate
    {
        entity_id tile;
        float     unmet;        ///< Uncovered water bid at the tile's own market (see below).
        float     habitability; ///< Secondary key: where people can live.
        entity_id nation;       ///< BL-1401: whose ground (the per-nation K).
    };
    std::vector<well_candidate> wells;
    // Tiles already holding a water extraction site. A Well's stack cap is 1
    // (stack_capacity: no richness), so such a tile can never take another —
    // one building walk here replaces a full placement check per tile.
    //
    // The same walk sums the water CAPACITY already standing in each market's
    // catchment — every water site, Well or ice, built or under construction —
    // at the rate the scorer itself prices a new site at (construct_building's
    // 0.5 staffing, the site's own rate scalar, its tile's hazard). Capacity, not
    // this tick's output: a site still building, or one its dial idles, is water
    // already committed to that market, and counting only what is listed today
    // let a market with a hundred Wells keep reading as thirsty (review round 3).
    const std::size_t rw = static_cast<std::size_t>(resource_type::water);
    const building_economics& ex = reg.economics(building_type::extraction_site);
    std::set<entity_id> water_site_tiles;
    std::map<entity_id, float> standing_capacity; // market -> water units/tick committed
    for (const auto& [bid, b] : w.buildings)
    {
        if (b.type != building_type::extraction_site || b.target_resource != resource_type::water)
            continue;
        water_site_tiles.insert(b.tile);
        if (b.decommissioned)
            continue;
        const auto tit = w.tiles.find(b.tile);
        if (tit == w.tiles.end())
            continue;
        const float rate = placement_rules::is_well_site(w, b.tile, b.target_resource)
            ? placement_rules::k_well_rate_scalar
            : richness_rate_scalar(ex, tit->second.resource_deposit[rw]);
        standing_capacity[market_for_tile(w, b.tile)] +=
            ex.base_rate * rate * 0.5f * (1.0f - tit->second.hazard_level);
    }
    // The UNCOVERED water bid at a candidate's own market: the last clear's
    // demand (household + firm want) less what is listed, less the capacity
    // already standing there. Public aggregates plus the visible building set,
    // what every rival reads (BL-068). A market whose standing capacity covers
    // its bid offers no Well at all — the bucket saturates by market, so Wells
    // spread to where water is still wanted instead of piling where it once was.
    std::map<entity_id, float> uncovered_memo;
    const auto uncovered_water = [&](entity_id tile) -> float {
        const entity_id mid = market_for_tile(w, tile);
        if (const auto it = uncovered_memo.find(mid); it != uncovered_memo.end())
            return it->second;
        float v = 0.0f;
        if (const auto mit = w.markets.find(mid); mit != w.markets.end())
        {
            const auto cap = standing_capacity.find(mid);
            v = mit->second.demand[rw] - mit->second.supply[rw]
              - (cap != standing_capacity.end() ? cap->second : 0.0f);
        }
        uncovered_memo[mid] = v;
        return v;
    };

    // NR-1409: tile_surveyed takes the home-world fast path with no lookup, so the
    // one-entry body memo (BL-253 follow-on) it replaced is gone; off-world tiles a
    // nation holds are few.

    // BL-1522: the port sets the rig candidates read, once per nation for this ranking.
    lp_reach_memo rig_memo;
    std::map<entity_id, bool> rig_held; // nation -> holds Offshore Drilling

    for (const auto& [tid, tc] : w.tiles)
    {
        // Water takes no candidate - save a rig on shelf sea (BL-1522, below).
        if (placement_rules::is_water_tile(tc.substrate) && !is_coastal_water(tc.substrate))
            continue;
        // BL-1401 (own ground): a tile no nation holds is no actor's to build on.
        const auto tn = w.tile_to_nation.find(tid);
        if (tn == w.tile_to_nation.end() || tn->second == null_entity)
            continue;
        const entity_id tile_nation = tn->second;
        if (is_coastal_water(tc.substrate))
        {
            // BL-1522 (offshore drilling; Ben 2026-11-10): an Oil Platform on the nation's
            // OWN shelf, offered only once the nation holds Offshore Drilling and a port of
            // its OWN lies within reach to supply it (rig_supply_port_tile). Reads its own
            // tech, ground and ports - nothing of another nation's. Survey as for land.
            const float rich = tc.resource_deposit[static_cast<std::size_t>(resource_type::petroleum)];
            if (!(rich > 0.0f))
                continue;
            auto [hit, fresh] = rig_held.try_emplace(tile_nation, false);
            if (fresh)
                hit->second = nation_mechanic(w, tile_nation, placement_rules::k_offshore_mechanic);
            if (!hit->second)
                continue;
            if (!tile_surveyed(w, tile_nation, tc)) // NR-1409: the picking nation's own survey
                continue;
            // const_cast: the walk only builds the body's derived raster index.
            if (rig_supply_port_tile(const_cast<world&>(w), tile_nation, tid, nullptr, &rig_memo)
                == null_entity)
                continue;
            sites.push_back({tid,
                             rich * demand_weight[static_cast<std::size_t>(resource_type::petroleum)],
                             resource_type::petroleum, tile_nation});
            continue;
        }
        if (!tile_surveyed(w, tile_nation, tc))
            continue; // geographic fog (NR-1409: the picking nation's own): unmapped tiles are not candidates
        // Terrain affinity: mountains/canyons expose minerals (TILES.md), read
        // here as a mild suitability bonus. Tile-wide, so it is hoisted out of
        // the per-target loop below.
        float affinity = 1.0f;
        if (tc.landform == terrain_landform::mountain ||
            tc.landform == terrain_landform::canyon)
            affinity = 1.15f;

        // EVERY extractable deposit on this tile is a candidate, not just the
        // richest (BL-440). This used to call richest_extractable and emit one
        // site per tile, which meant a resource that is common but rarely
        // dominant was never offered to the scorer AT ALL — it lost every
        // richness comparison it was entered into, so no amount of demand could
        // reach it. Seven wanted recipe inputs sat on 200+ tiles apiece with
        // zero sites named for them; one of them on 16,361 tiles.
        //
        // Pre-selecting the richest was a TILE-LOCAL heuristic answering a
        // WORLD-level question. Enumerating is what lets the demand weight (and
        // the existing net/glut/solvency scoring downstream) decide instead.
        // A land tile with no road takes no building (BL-1347, can_place_in_world's
        // needs_road), and the buckets below keep only tiles that pass placement, so
        // a roadless tile is dropped here, before the sort, with the same answer.
        if (tile_has_road(tc))
        for (const resource_type rt : placement_rules::k_extractable)
        {
            const std::size_t ri   = static_cast<std::size_t>(rt);
            const float       rich = tc.resource_deposit[ri];
            if (rich <= 0.0f)
                continue;
            sites.push_back({tid, rich * affinity * demand_weight[ri], rt, tile_nation});
        }

        // BL-1198 (water where people live): a Well is a candidate on any land
        // tile fresh water touches and no ice deposit sits (the deposit route
        // above already offers that tile as an Ice Extractor). It has no
        // richness to rank by, and its rank must not be a contest against ice
        // magnitudes (BL-711: selection must be scale-free), so wells go to their
        // OWN bucket below. Only the CHEAP tests run here, per tile, per tick;
        // the full placement check runs below, only while filling the top K.
        if (tc.resource_deposit[rw] <= 0.0f
            && tc.cover != terrain_cover::urban // can_place: built over (BL-366)
            && water_site_tiles.count(tid) == 0
            && placement_rules::is_fresh_water_adjacent(w, tid))
            if (const float uncovered = uncovered_water(tid); uncovered > 0.0f)
                wells.push_back({tid, uncovered, tc.habitability, tile_nation});
    }
    // PARTIAL SORT within each bucket, not a full one (the 2026-08-12 reason,
    // unchanged): only the first K survive, and `std::partial_sort` orders
    // exactly those under the same comparator while leaving the tail
    // unspecified - which is precisely what is then discarded.
    const auto cmp = [](const extraction_site& a, const extraction_site& b) {
        if (a.suitability != b.suitability) return a.suitability > b.suitability;
        return a.tile < b.tile;
    };
    const std::size_t k = static_cast<std::size_t>(std::max(0, top_k_per_resource));
    if (k == 0)
        return {}; // enumeration disabled; no site is a candidate anywhere

    // One pass to bucket, then K out of each. Bucketing by the target's own
    // index rather than by a search per resource keeps this O(sites), which
    // matters: the ancient band offers ~36,700 (tile, resource) pairs and this
    // runs once per tick. BL-1401: the buckets are per (nation, resource), so
    // every nation keeps K of each resource on its own ground.
    std::map<entity_id, std::array<std::vector<extraction_site>, resource_count>> by_target;
    for (const extraction_site& s : sites)
        by_target[s.nation][static_cast<std::size_t>(s.target)].push_back(s);

    // The province-ceiling memo (BL-1079) holds every placement read below to one
    // building walk; nothing in this function writes the world.
    const province_ceiling_scope ceiling_memo(w);

    ranked_site_map out;
    for (auto& [nation, buckets] : by_target) // ascending nation id
    {
        std::vector<extraction_site>& list = out[nation];
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            std::vector<extraction_site>& bucket = buckets[r];
            if (bucket.empty())
                continue;
            // A FULL TILE DOES NOT HOLD A SLOT (2026-11-27, the build funnel): the
            // bucket is walked in suitability order, running the world placement
            // check (slot, stack, province ceiling; reach and tech stay per-actor, in
            // the scorer), until K pass - the Wells rule below, now every bucket's.
            // Ranked by richness alone, the K richest tiles of a resource kept their
            // slots after they filled, and richness never moves, so that resource
            // offered no mine for the rest of the campaign: over 16 seeds to 2040 a
            // major's every evaluation walked ~20 sites and placement refused ~18.
            // A partial sort of the first 4K, so a bucket whose head is free costs
            // what it did; past that, the rest is sorted once.
            std::size_t kept = 0, sorted = 0, i = 0;
            while (kept < k && i < bucket.size())
            {
                if (i == sorted)
                {
                    const auto from = bucket.begin() + static_cast<std::ptrdiff_t>(sorted);
                    if (sorted == 0)
                    {
                        sorted = std::min(bucket.size(), 4 * k);
                        std::partial_sort(from, bucket.begin() + static_cast<std::ptrdiff_t>(sorted),
                                          bucket.end(), cmp);
                    }
                    else
                    {
                        std::sort(from, bucket.end(), cmp);
                        sorted = bucket.size();
                    }
                }
                const extraction_site& s = bucket[i++];
                if (!placement_rules::can_place_in_world(w, s.tile, building_type::extraction_site, s.target))
                    continue;
                list.push_back(s);
                ++kept;
            }
        }
    }
    // BL-1198: the Well bucket, K of its own, appended last so every deposit
    // bucket keeps the order it had. Ranked by the UNCOVERED water bid at the
    // tile's own market (wanted, not listed, not already being built for), then habitability
    // (where people can live), then tile id. Walked in that order, running the
    // full world placement check (slot, province ceiling — reach and tech stay
    // per-corp, in the scorer) until K pass: a tile whose slot or province is
    // full is skipped rather than pinning the bucket for the campaign. The
    // province-ceiling memo (BL-1079) holds the province reads to one pass;
    // nothing below writes the world.
    if (!wells.empty())
    {
        std::sort(wells.begin(), wells.end(), [](const well_candidate& a, const well_candidate& b) {
            if (a.unmet != b.unmet) return a.unmet > b.unmet;
            if (a.habitability != b.habitability) return a.habitability > b.habitability;
            return a.tile < b.tile;
        });
        // BL-1401: K Wells per nation, each nation's from its own ground.
        std::map<entity_id, std::size_t> kept;
        for (const well_candidate& c : wells)
        {
            std::size_t& n = kept[c.nation];
            if (n >= k)
                continue;
            if (!placement_rules::can_place_in_world(w, c.tile, building_type::extraction_site,
                                                     resource_type::water))
                continue;
            out[c.nation].push_back({c.tile, c.unmet, resource_type::water, c.nation});
            ++n;
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// BL-1427 — a rival nation uses its fronts (AI_OPPONENT.md § 11, "Rival nations
// use fronts", Ben 2026-10-27; MILITARY.md § Fronts). The grant and nothing
// wider: the nation's OWN idle units onto its OWN fronts, and each of its OWN
// fronts set to hold or push, through the same two verbs the player's front card
// issues. It never declares the hostility a push needs (the stance scorer's,
// BL-450) and never plans past the next order. Pure arithmetic on sorted ids.
//
//   ASSIGN. An idle unit — its own, unassigned, no march order, not in a battle,
//   not refitting, and not standing in the capital province (the capital's force
//   stays home) — goes to the front with the fewest assigned units per span tile,
//   ties to the first in (neighbour, key) order, among the fronts it can reach
//   (`front_reachable`, BL-1441). Units are taken in ascending id,
//   and each assignment counts before the next is placed.
//   ORDER. A front is set to PUSH when the nation is hostile to its neighbour, a
//   push target exists, and the strength assigned to it (summed `unit_strength`)
//   exceeds `k_front_push_margin` times the target province's defence; otherwise
//   HOLD. Issued only where it differs from the stored order.
//
// BL-1540 (rival march supply; AI_OPPONENT.md § 11, "A rival's march may weigh supply", Ben
// 2026-11-07; MILITARY.md § Fronts, "A rival's fronts"). Every score below reads what the march
// would cost: the PRICE of the ground, the cover where the unit would stand
// (`unit_tile_cover_permille`) run through the stock's own days to the unit's death
// (`carried_hunger_price_permille`): 0 at or past break-even, and something at every cover below
// it. The pool is not read. No handicap and no cap: on fed ground every term is zero.
//   A REASON. A front has one when it is at odds with this nation, hostile either way, unless
//   this nation holds every goal of a war across it AND neither side holds occupied ground of
//   the other on that body. A held prize keeps its reason until peace: the hunger on it is the
//   prize's cost. A goal a third party holds, or that a merge removed, is not taken.
//   ASSIGN. The hunger is what the assignment does to the front's whole slot set, since one
//   more unit respaces the others. It counts as that share of one more unit in the
//   fewest-per-span-tile preference. A front with no reason refuses a unit whose OWN slot is
//   priced or that raises the sum; a unit that cannot stand fed (below) takes one no costlier
//   than where it stands.
//   RE-WEIGH. A unit on a front with no reason comes off it (`assign_front` with a null tile) and
//   is idle like any other, under the joiner's test at its own slot.
//   FALL BACK. An idle unit on priced ground that no front takes marches to its nation's nearest
//   fed ground, if any. The next order only. This is a rule on the price, not a score. It holds
//   for a nation with no front at all, and it never shares a tile: another nation's stack on it
//   and it is not fed ground. A unit CAN STAND FED where its own tile is, or that order exists.
//   ORDER. A push is scored unit by unit, at the tile `advance_fronts` would march THAT unit
//   onto: strength x (worth - price). Ground is worth half a unit's men. A goal the neighbour
//   still holds, stack or no stack, is worth all of them on it and on the way to it, within
//   `k_goal_way_steps` straight hex steps (water and walls are not read): a cover-0 price then
//   scores nothing against it, so a war marches. The
//   price has no credit for where the unit stands unless it cannot stand fed. A unit the push
//   would leave on the neighbour's ground, with no war to take it, is priced where it stands, for
//   no ground. The front pushes when the sum is not negative and the 3:2 passes. The 3:2 reads
//   each unit's strength less what it would lose by the time it fights: its stock, on the cover
//   at the target, over the straight march's days.
// ---------------------------------------------------------------------------

/// How much stronger a front's assigned force must be than the weakest adjacent
/// province's defence before a rival pushes: 3:2, a clear but not crushing edge.
constexpr int64_t k_front_push_margin_num = 3;
constexpr int64_t k_front_push_margin_den = 2;

/// A RIVAL PUSHES IN WAVES (Ben, 2026-11-27; AI_OPPONENT.md § 11, the fronts grant; MILITARY.md
/// § Fronts). Readiness recovers only out of a battle, so a line that pushes without pause
/// arrives worn at every fight. A rival STARTS a push only when its line is rested - its
/// strength-weighted readiness at least this share of what the line can recover to (each
/// unit's morale, under its stock's cap) - and KEEPS a push it holds until the line's mean
/// readiness falls under the stop mark; then it holds and refills before the next wave. The
/// stored order is the memory, so the gap between the marks is what makes it a wave.
constexpr int64_t k_front_wave_start_permille = 750; // of the recoverable ceiling
constexpr int64_t k_front_wave_stop_permille  = 400; // absolute mean readiness

// BL-1504 (AI_OPPONENT.md § 11, "Defend province moves units", Ben 2026-11-05): the grant
// and nothing wider. The nation's OWN idle units standing in its capital province, the
// force § Fronts keeps home, defend it from where they stand. No other province is weighed;
// the daily step is what reacts, and it plans nothing past the next move.
void score_nation_defence(world& w, const recipe_registry& reg, entity_id nation, int tick)
{
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end() || nit->second.capital_tile == null_entity)
        return;
    const uint32_t cap = w.provinces.province_of(nit->second.capital_tile);
    if (cap == 0) // province_of: 0 is absent
        return;
    std::vector<entity_id> own;
    for (const auto& [uid, u] : w.units)
        if (u.owner == nation && u.count > 0 && u.position != null_entity && u.front == null_entity
            && u.defend_province == no_province && u.order.dest == null_entity
            && w.provinces.province_of(u.position) == cap)
            own.push_back(uid);
    std::sort(own.begin(), own.end());
    for (const entity_id uid : own)
    {
        if (unit_refitting(w.units.at(uid)) || unit_in_battle(w, uid))
            continue;
        corp_command cmd;
        cmd.tick = tick; cmd.corp = nation; cmd.as_nation = nation;
        cmd.verb = corp_verb::defend_province; cmd.subject = uid; cmd.province = cap;
        (void)apply_corp_command(w, reg, cmd); // a naval row is refused, and mutates nothing
    }
}

/// BL-1540: what @p tile costs a unit holding @p food_permille: the cover its claim would get
/// there, through the stock's own days (`carried_hunger_price_permille`). BL-1678: the cover is
/// the lower of the road's and the share of its rations the shelf last sold it (@p food_bought),
/// the rule the day refills by.
int march_price_permille(world& w, const recipe_registry& reg, unit_draw_memo& memo, entity_id nation,
                         entity_id tile, int food_permille, int food_bought = 1000)
{
    return carried_hunger_price_permille(reg.military().supplies, food_permille,
                                         std::min(unit_tile_cover_permille(w, memo, nation, tile), food_bought));
}

/// BL-1540: @p nation's goal provinces in a war with @p neighbour; empty when it has none.
std::vector<uint32_t> war_goals_of(const world& w, entity_id nation, entity_id neighbour)
{
    if (const auto it = w.wars.find({ nation, neighbour }); it != w.wars.end())
        return it->second.declarer_goals;
    if (const auto it = w.wars.find({ neighbour, nation }); it != w.wars.end())
        return it->second.defender_goals;
    return {};
}

/// BL-1540: the tiles of @p goals @p neighbour still holds, ascending.
std::vector<entity_id> goal_tiles_left(const world& w, const std::vector<uint32_t>& goals, entity_id neighbour)
{
    std::vector<entity_id> out;
    for (const uint32_t g : goals)
        if (const province* p = w.provinces.find(g); p != nullptr)
            for (const entity_id t : p->tiles)
                if (w.tile_controller(t) == neighbour)
                    out.push_back(t);
    std::sort(out.begin(), out.end());
    return out;
}

/// BL-1540: has @p nation itself taken all of @p goals? A goal a third party holds is not taken,
/// nor is one a merge removed.
bool goals_all_taken(const world& w, const std::vector<uint32_t>& goals, entity_id nation)
{
    for (const uint32_t g : goals)
    {
        const province* p = w.provinces.find(g);
        if (p == nullptr)
            return false;
        for (const entity_id t : p->tiles)
            if (w.tile_controller(t) != nation)
                return false;
    }
    return true;
}

/// BL-1540: does either of the pair occupy ground of the other on @p body?
bool pair_holds_ground(const world& w, entity_id a, entity_id b, entity_id body)
{
    for (const auto& [tile, rightful] : w.tile_rightful_owner) // BL-1772: the occupier owns it now
    {
        const entity_id occupier = w.tile_controller(tile);
        if (occupier != a && occupier != b)
            continue;
        const auto tit = w.tiles.find(tile);
        if (rightful == (occupier == a ? b : a) && tit != w.tiles.end() && tit->second.body == body)
            return true;
    }
    return false;
}

/// BL-1540: how far from a goal the ground on the way to it is worth the goal, in hex steps:
/// 8 (MILITARY.md § Fronts, "the ground within 8 steps of it"). It was read off the off-road
/// draw's reach; BL-1843 moved that to 6 and the doc keeps the goal's 8, so it stands alone.
constexpr int k_goal_way_steps = 8;
constexpr int64_t k_ground_worth_permille = 500, k_goal_worth_permille = 1000;

/// BL-1540: what taking @p tile is worth, per-mille of the men who take it (header above).
int64_t ground_worth_permille(const world& w, const std::vector<entity_id>& goals_left, entity_id tile)
{
    for (const entity_id g : goals_left)
        if (const int d = g == tile ? 0 : tile_hex_steps(w, tile, g); d >= 0 && d <= k_goal_way_steps)
            return k_goal_worth_permille;
    return k_ground_worth_permille;
}

/// BL-1540: the nearest tile of @p nation's own ground a march would accept, on the unit's body,
/// that feeds it (price 0) and holds no other nation's stack. Hex steps, the capital province
/// last, ties to the lower id; no plan past this order. Null when the nearest few fed tiles of
/// each tier all refuse, or there are none.
entity_id nearest_fed_ground(world& w, const recipe_registry& reg, unit_draw_memo& memo, entity_id nation, entity_id uid,
                             const std::set<entity_id>& foreign_stacks)
{
    const auto nit = w.nations.find(nation);
    const unit_component& u = w.units.at(uid);
    const auto here = w.tiles.find(u.position);
    if (nit == w.nations.end() || here == w.tiles.end())
        return null_entity;
    const std::function<bool(const tile_component&)> wall =
        march_wall(u.type, class_wall(reg.military(), u.type));
    constexpr int k_home_last = 1 << 20; // past any hex distance
    const uint32_t capital = nit->second.capital_tile != null_entity ? w.provinces.province_of(nit->second.capital_tile) : 0u;
    std::vector<std::pair<int, entity_id>> order;
    for (const entity_id t : nit->second.tiles)
    {
        const auto tit = w.tiles.find(t);
        if (t != u.position && tit != w.tiles.end() && tit->second.body == here->second.body
            && !is_water(tit->second.substrate) && !(wall && wall(tit->second)) && w.tile_controller(t) == nation
            && foreign_stacks.count(t) == 0)
        {
            // The capital province last: a unit arriving there is posted home for good
            // (`score_nation_defence`), which is better than death but no way to fall back.
            const bool home = capital != 0 && w.provinces.province_of(t) == capital;
            order.emplace_back(tile_hex_steps(w, u.position, t) + (home ? k_home_last : 0), t);
        }
    }
    std::sort(order.begin(), order.end());
    constexpr int k_asks_per_tier = 8; // the capital's own: refusals elsewhere must not spend them
    int asked[2] = { 0, 0 };
    for (const auto& [d, t] : order)
    {
        int& spent = asked[d >= k_home_last ? 1 : 0];
        if (spent == k_asks_per_tier || march_price_permille(w, reg, memo, nation, t, u.food_permille, u.food_bought_permille) != 0)
            continue;
        if (march_check(w, nation, uid, t, null_entity, nullptr, &reg.military()) == corp_command_result::applied)
            return t;
        ++spent;
    }
    return null_entity;
}

/// BL-1608 / NR-1206: does @p tile stand in the province of one of @p nation's
/// off-world bases (a base centre whose tile it holds)? Read only when the
/// `far_space_keep_base_home` dial is on.
static bool base_province_of(const world& w, entity_id nation, entity_id tile)
{
    const uint32_t pid = w.provinces.province_of(tile);
    if (pid == 0)
        return false;
    for (const auto& [cid, b] : w.offworld_bases)
    {
        (void)b;
        const entity_id bt = offworld_base_tile(w, cid);
        const auto nt = w.tile_to_nation.find(bt);
        if (bt != null_entity && nt != w.tile_to_nation.end() && nt->second == nation
            && w.provinces.province_of(bt) == pid)
            return true;
    }
    return false;
}

/// Ben, 2026-11-14: its own fed units standing on its front, per front tile, a declaration
/// needs. First cut, calibrated by war_census.
constexpr float k_war_ai_min_front_cover = 0.10f;
/// The motive a declaration needs - (adverse Trust + Alarm) / limit - unless a
/// justification holds: sentiment's ordinary drift is not a grievance.
constexpr float k_war_ai_min_motive   = 0.025f;

/// BL-1651 (2026-11-15): every plant's nominal draw of @p r at market @p m, standing and
/// building (`committed_draw`), as the reach index holds it - the index is built by the
/// supply clause this is asked beside. 0 for a market with no plant drawing it.
float market_plant_draw(const input_reach& ir, entity_id m, std::size_t r)
{
    const auto& v = ir.draws[r]; // sorted by market
    const auto it = std::lower_bound(v.begin(), v.end(), m,
                                     [](const std::pair<entity_id, float>& e, entity_id k) { return e.first < k; });
    return (it != v.end() && it->first == m) ? it->second : 0.0f;
}

/// PRE-WAR STAGING (Ben, 2026-11-15; AI_OPPONENT.md § 11, "A rival may stage a supplied
/// front"; RELATIONS.md § Who declares). A staging front is staged to this many times the
/// fed units the declaration's cover test needs, so the edge has men to read.
constexpr float k_war_stage_margin   = 1.5f;
/// The share of the capital province's own posted units staging never takes: the capital's
/// force stays home (§ Fronts), in part.
constexpr float k_war_stage_home_keep = 0.5f;

/// Does @p nation hold the declaration's MOTIVE toward @p target - (adverse Trust + Alarm) /
/// limit at k_war_ai_min_motive, or a justification that names no goal? The declaration's own
/// first test, read without goals (LOST GROUND, which reads the goals, is the declaration's).
bool war_motive_toward(const world& w, const recipe_registry& reg, entity_id nation, entity_id target)
{
    const sentiment_params& sp = reg.sentiment();
    const float limit = sp.limit > 0.0f ? sp.limit : 100.0f;
    const sentiment_value sv = sentiment_toward(w.sentiment, nation, target);
    if (std::max(0.0f, -sv.trust) / limit + std::max(0.0f, sv.alarm) / limit >= k_war_ai_min_motive)
        return true;
    const auto j = war_justifications(w, sp, nation, target, {});
    return std::any_of(j.begin(), j.end(), [](bool b) { return b; });
}

void score_nation_fronts(world& w, const recipe_registry& reg, entity_id nation, int tick)
{
    const std::vector<front> fronts = nation_fronts(w, nation); // a copy: the verbs below may re-anchor

    const auto nit = w.nations.find(nation);
    const uint32_t capital_prov = nit != w.nations.end() && nit->second.capital_tile != null_entity
                                      ? w.provinces.province_of(nit->second.capital_tile)
                                      : 0u;

    std::vector<entity_id> own;
    for (const auto& [uid, u] : w.units)
        if (u.owner == nation)
            own.push_back(uid);
    std::sort(own.begin(), own.end());

    std::vector<std::size_t> count(fronts.size(), 0);
    std::vector<int64_t>     strength(fronts.size(), 0);
    std::vector<std::vector<entity_id>> assigned(fronts.size()); // ascending: `own` is
    unit_draw_memo supply_memo; // this evaluation's reads: the network does not move inside it
    const auto index_of = [&](entity_id key) -> int {
        for (std::size_t i = 0; i < fronts.size(); ++i)
            if (fronts[i].key == key) return static_cast<int>(i);
        return -1;
    };
    for (const entity_id uid : own)
    {
        const unit_component& u = w.units.at(uid);
        const int i = u.front != null_entity ? index_of(u.front) : -1;
        if (i >= 0)
        {
            ++count[static_cast<std::size_t>(i)];
            strength[static_cast<std::size_t>(i)] += unit_strength(w, u);
            assigned[static_cast<std::size_t>(i)].push_back(uid);
        }
    }

    rival_march_tally* const tally = rival_march_tally_sink(); // the census's, else null: nothing reads it

    // BL-1540: where each unit could fall back to, asked once and only of a unit a price touches.
    std::set<entity_id> foreign_stacks;
    for (const auto& [uid, u] : w.units)
        if (u.count > 0 && u.owner != nation)
            foreign_stacks.insert(u.position);
    std::map<entity_id, entity_id> fed_ground_memo;
    const auto fed_ground_of = [&](entity_id uid) {
        const auto [it, fresh] = fed_ground_memo.try_emplace(uid, null_entity);
        if (fresh)
            it->second = nearest_fed_ground(w, reg, supply_memo, nation, uid, foreign_stacks);
        return it->second;
    };
    const auto can_stand_fed = [&](entity_id uid) {
        const unit_component& u = w.units.at(uid);
        return march_price_permille(w, reg, supply_memo, nation, u.position, u.food_permille, u.food_bought_permille) == 0
               || fed_ground_of(uid) != null_entity;
    };

    // A REASON (header above), per front, and each front's goals still held across it.
    std::vector<char> reason(fronts.size(), 0);
    std::vector<std::vector<entity_id>> goals_left(fronts.size());
    for (std::size_t i = 0; i < fronts.size(); ++i)
    {
        const entity_id them = fronts[i].neighbour;
        const std::vector<uint32_t> goals = war_goals_of(w, nation, them);
        goals_left[i] = goal_tiles_left(w, goals, them);
        const auto kit = w.tiles.find(fronts[i].key);
        reason[i] = (is_hostile(w, nation, them) || is_hostile(w, them, nation))
                    && (goals.empty() || !goals_all_taken(w, goals, nation)
                        || (kit != w.tiles.end() && pair_holds_ground(w, nation, them, kit->second.body)));
    }

    // BL-1643: every member's hold tile on a front, read once per (front, member list) this
    // pass (`front_hold_slots`: the split, the tiles across and each battery's walk). Nothing
    // this pass issues moves a unit or a border before the pass ends, so the memo holds.
    std::map<std::pair<entity_id, std::vector<entity_id>>, std::vector<entity_id>> hold_memo;
    const auto hold_slots = [&](const front& f, const std::vector<entity_id>& members) -> const std::vector<entity_id>& {
        auto key = std::make_pair(f.key, members);
        auto it = hold_memo.find(key);
        if (it == hold_memo.end())
            it = hold_memo.emplace(std::move(key), front_hold_slots(w, reg, f, members)).first;
        return it->second;
    };

    // The hunger of @p members standing on f's slots, each at its index, ascending id.
    const auto slot_hunger = [&](const front& f, const std::vector<entity_id>& members) {
        int64_t sum = 0;
        const std::vector<entity_id>& slots = hold_slots(f, members);
        for (std::size_t m = 0; m < members.size(); ++m)
        {
            const unit_component& mu = w.units.at(members[m]);
            const entity_id slot = slots[m];
            sum += march_price_permille(w, reg, supply_memo, nation, slot != null_entity ? slot : mu.position,
                                        mu.food_permille, mu.food_bought_permille);
        }
        return sum;
    };

    // CONSCRIPTS GO WHERE THE WAR IS (Ben, 2026-12-31; MILITARY.md § Fronts, "A rival's fronts"):
    // a conscript joins only fronts toward a nation this one is at war with, while it can reach
    // one, those raised in the capital province included, and one posted elsewhere comes off.
    std::vector<char> war_front(fronts.size(), 0);
    for (std::size_t i = 0; i < fronts.size(); ++i)
        war_front[i] = at_war(w, nation, fronts[i].neighbour);
    const auto to_the_war = [&](entity_id uid) {
        if (w.units.at(uid).conscript_permille <= 0)
            return false;
        for (std::size_t i = 0; i < fronts.size(); ++i)
            if (war_front[i] && front_reachable(w, reg, uid, fronts[i]))
                return true;
        return false;
    };
    for (std::size_t i = 0; i < fronts.size(); ++i)
    {
        if (war_front[i])
            continue;
        const std::vector<entity_id> members = assigned[i];
        for (const entity_id uid : members)
        {
            const unit_component& u = w.units.at(uid);
            if (u.count <= 0 || unit_refitting(u) || unit_in_battle(w, uid) || !to_the_war(uid))
                continue;
            const int64_t s = unit_strength(w, u);
            corp_command off;
            off.tick = tick; off.corp = nation; off.as_nation = nation;
            off.verb = corp_verb::assign_front; off.subject = uid; off.tile = null_entity;
            if (apply_corp_command(w, reg, off) != corp_command_result::applied)
                continue;
            if (w.units.at(uid).order.dest != null_entity)
            {
                corp_command halt;
                halt.tick = tick; halt.corp = nation; halt.as_nation = nation;
                halt.verb = corp_verb::halt_unit; halt.subject = uid;
                (void)apply_corp_command(w, reg, halt);
            }
            --count[i];
            strength[i] -= s;
            assigned[i].erase(std::find(assigned[i].begin(), assigned[i].end(), uid));
        }
    }

    // RE-WEIGH (header above): off a front with no reason, where its slot is priced, while the
    // nation has fed ground to stand on. The verb is the player's: a null tile unassigns.
    for (std::size_t i = 0; i < fronts.size(); ++i)
    {
        if (reason[i] || assigned[i].empty())
            continue;
        const std::vector<entity_id> members = assigned[i];
        for (std::size_t m = 0; m < members.size(); ++m)
        {
            const entity_id uid = members[m];
            const unit_component& u = w.units.at(uid);
            if (u.count <= 0 || unit_refitting(u) || unit_in_battle(w, uid))
                continue;
            // The joiner's test: no slot of its own prices where it stands; one that cannot stand
            // fed pays only what the slot adds over that.
            const entity_id slot = hold_slots(fronts[i], members)[m];
            const int64_t own = march_price_permille(w, reg, supply_memo, nation, slot != null_entity ? slot : u.position,
                                                     u.food_permille, u.food_bought_permille);
            if (own == 0
                || (!can_stand_fed(uid)
                    && own <= march_price_permille(w, reg, supply_memo, nation, u.position, u.food_permille, u.food_bought_permille)))
                continue;
            const int64_t s = unit_strength(w, u);
            corp_command off;
            off.tick = tick; off.corp = nation; off.as_nation = nation;
            off.verb = corp_verb::assign_front; off.subject = uid; off.tile = null_entity;
            if (apply_corp_command(w, reg, off) != corp_command_result::applied)
                continue;
            if (w.units.at(uid).order.dest != null_entity)
            {
                corp_command halt;
                halt.tick = tick; halt.corp = nation; halt.as_nation = nation;
                halt.verb = corp_verb::halt_unit; halt.subject = uid;
                (void)apply_corp_command(w, reg, halt);
            }
            --count[i];
            strength[i] -= s;
            assigned[i].erase(std::find(assigned[i].begin(), assigned[i].end(), uid));
            if (tally != nullptr)
                ++tally->reweigh;
        }
    }

    // STAGE (Ben, 2026-11-15; AI_OPPONENT.md § 11, "A rival may stage a supplied front"):
    // a front at peace toward a neighbour this nation holds the declaration's MOTIVE against
    // (`war_motive_toward`), with no truce, is a staging front while its own units on it fall
    // short of k_war_stage_margin x the fed units the declaration's cover test needs, and
    // while enough of its tiles stand fed to hold them. Staging changes only WHO may join:
    // units the capital province holds may go, down to k_war_stage_home_keep of them. The
    // supply test is the joiner's test unchanged - a staging front has no reason, so it
    // refuses a priced slot - so every staged unit stands fed. The declaration is the war
    // pass's, on its own tests; staging plans nothing past this order.
    std::vector<int> stage_need(fronts.size(), 0);
    int stage_total = 0;
    if (tick >= k_campaign_settle_ticks && sentiment_conduct_live(w))
        for (std::size_t i = 0; i < fronts.size(); ++i)
        {
            const entity_id them = fronts[i].neighbour;
            const auto tit = w.nations.find(them);
            if (reason[i] || tit == w.nations.end() || tit->second.ended || at_war(w, nation, them)
                || truce_between(w, nation, them) || !war_motive_toward(w, reg, nation, them))
                continue;
            const int want = static_cast<int>(std::ceil(k_war_ai_min_front_cover * k_war_stage_margin
                                                        * static_cast<float>(fronts[i].span.size())));
            int fed_tiles = 0;
            for (const entity_id t : fronts[i].span)
                fed_tiles += march_price_permille(w, reg, supply_memo, nation, t, 1000) == 0 ? 1 : 0;
            if (tally != nullptr)
                ++tally->stage_motive;
            if (fed_tiles < want)
                continue; // the network does not hold that many men there: nothing to stage
            stage_need[i] = std::max(0, want - static_cast<int>(count[i]));
            stage_total += stage_need[i];
        }
    if (tally != nullptr)
        for (std::size_t i = 0; i < fronts.size(); ++i)
            tally->stage_fronts += stage_need[i] > 0 ? 1 : 0;
    // RELEASE ROOM: how many idle capital defenders may leave their post for a staging front
    // while the province keeps k_war_stage_home_keep of its posted units. A defender leaves only
    // once a staging front has taken it (ASSIGN, below): none is unposted to stand idle.
    int home_room = 0;
    if (stage_total > 0 && capital_prov != 0)
    {
        int posted = 0;
        for (const entity_id uid : own)
        {
            const unit_component& u = w.units.at(uid);
            if (u.count > 0 && u.defend_province == capital_prov && u.front == null_entity
                && u.order.dest == null_entity && !unit_refitting(u) && !unit_in_battle(w, uid))
                ++posted;
        }
        home_room = posted - static_cast<int>(std::ceil(k_war_stage_home_keep * static_cast<float>(posted)));
    }

    // ASSIGN.
    for (const entity_id uid : own)
    {
        const unit_component& u = w.units.at(uid);
        if (u.front != null_entity || u.order.dest != null_entity || u.count <= 0
            || u.position == null_entity || unit_refitting(u) || unit_in_battle(w, uid))
            continue;
        // BL-1504: it has its order - save a capital defender a staging front may take (STAGE).
        const bool defender = u.defend_province != no_province;
        const bool levy = to_the_war(uid); // it leaves home for the war, whatever the staging
        if (defender && !(u.defend_province == capital_prov && (levy || (stage_total > 0 && home_room > 0))))
            continue;
        // The capital's force stays home - save for a staging front still short (STAGE above).
        const bool at_home = capital_prov != 0 && w.provinces.province_of(u.position) == capital_prov;
        if (at_home && stage_total <= 0 && !levy)
            continue;
        // BL-1608 / NR-1206 (RAISED, NOT GRANTED; dial OFF): a base province is a home kept too.
        if (reg.nation_ai().far_space_keep_base_home != 0 && base_province_of(w, nation, u.position))
            continue;
        // BL-1441 (front edge cases): only a front the unit can REACH (`front_reachable`:
        // a march onto its lone slot the game would accept). Assigning one it cannot
        // reach re-issued a refused march every tick. Fronts are tried in preference
        // order; the first reachable wins, and a unit that reaches none stays idle.
        // BL-1540: what joining each front would cost (header above).
        std::vector<int64_t> hunger(fronts.size(), 0);
        const int64_t here = march_price_permille(w, reg, supply_memo, nation, u.position, u.food_permille, u.food_bought_permille);
        std::vector<char> tried(fronts.size(), 0);
        for (std::size_t i = 0; i < fronts.size(); ++i)
        {
            if (levy ? !war_front[i] : (at_home && stage_need[i] <= 0))
            {
                tried[i] = 1; // a home unit goes only to a staging front still short
                continue;
            }
            std::vector<entity_id> joined = assigned[i];
            const auto at = std::upper_bound(joined.begin(), joined.end(), uid);
            const std::size_t m = static_cast<std::size_t>(at - joined.begin());
            joined.insert(at, uid);
            hunger[i] = slot_hunger(fronts[i], joined) - slot_hunger(fronts[i], assigned[i]);
            if (reason[i])
                continue;
            // No reason to go hungry there, on this unit's OWN slot (the difference in the sum is
            // zero when one more unit respaces the others) or by what it does to the others.
            const entity_id slot = hold_slots(fronts[i], joined)[m];
            const int64_t own = march_price_permille(w, reg, supply_memo, nation, slot != null_entity ? slot : u.position,
                                                     u.food_permille, u.food_bought_permille);
            if ((own > 0 || hunger[i] > 0) && std::max(own, hunger[i]) > (can_stand_fed(uid) ? 0 : here))
            {
                tried[i] = 1;
                if (tally != nullptr)
                    ++tally->assign_refused;
            }
        }
        const auto load = [&](std::size_t i) { // one unit is 1000; hunger is that share of one more
            return static_cast<int64_t>(count[i]) * 1000 + std::max<int64_t>(0, hunger[i]);
        };
        std::size_t best = fronts.size();
        for (std::size_t left = fronts.size(); left > 0; --left)
        {
            std::size_t pick = fronts.size();
            for (std::size_t i = 0; i < fronts.size(); ++i)
            {
                if (tried[i])
                    continue;
                // load_i / span_i < load_pick / span_pick, cross-multiplied
                if (pick == fronts.size()
                    || load(i) * static_cast<int64_t>(fronts[pick].span.size())
                           < load(pick) * static_cast<int64_t>(fronts[i].span.size()))
                    pick = i;
            }
            if (pick == fronts.size())
                break; // every front is refused
            tried[pick] = 1;
            if (front_reachable(w, reg, uid, fronts[pick]))
            {
                best = pick;
                break;
            }
        }
        if (best == fronts.size())
        {
            if (defender)
                continue; // no staging front takes it: it keeps its post
            // FALL BACK (header above): no front takes it, and it stands on priced ground.
            if (here > 0)
                if (const entity_id fed = fed_ground_of(uid); fed != null_entity)
                {
                    corp_command back;
                    back.tick = tick; back.corp = nation; back.as_nation = nation;
                    back.verb = corp_verb::march_unit; back.subject = uid; back.tile = fed;
                    if (apply_corp_command(w, reg, back) == corp_command_result::applied && tally != nullptr)
                    {
                        ++tally->fall_back;
                        if (capital_prov != 0 && w.provinces.province_of(fed) == capital_prov)
                            ++tally->fall_back_home;
                    }
                }
            continue;
        }
        if (defender)
        {
            // Off its post, then onto the staging front (the two verbs the player's card issues).
            corp_command off;
            off.tick = tick; off.corp = nation; off.as_nation = nation;
            off.verb = corp_verb::defend_province; off.subject = uid; off.province = no_province;
            if (apply_corp_command(w, reg, off) != corp_command_result::applied)
                continue;
        }
        corp_command cmd;
        cmd.tick = tick; cmd.corp = nation; cmd.as_nation = nation;
        cmd.verb = corp_verb::assign_front; cmd.subject = uid; cmd.tile = fronts[best].key;
        const int64_t s = unit_strength(w, u);
        const bool assigned_ok = apply_corp_command(w, reg, cmd) == corp_command_result::applied;
        if (defender)
        {
            if (assigned_ok)
            {
                home_room -= levy ? 0 : 1;
                if (tally != nullptr && !levy)
                    ++tally->stage_released;
            }
            else
            {
                corp_command back; // the front refused it after all: back on its post
                back.tick = tick; back.corp = nation; back.as_nation = nation;
                back.verb = corp_verb::defend_province; back.subject = uid; back.province = capital_prov;
                (void)apply_corp_command(w, reg, back);
            }
        }
        if (assigned_ok)
        {
            ++count[best];
            strength[best] += s;
            assigned[best].insert(std::upper_bound(assigned[best].begin(), assigned[best].end(), uid), uid);
            if (stage_need[best] > 0)
            {
                --stage_need[best];
                --stage_total;
                if (tally != nullptr)
                    ++tally->staged;
            }
            if (tally != nullptr && hunger[best] > 0 && reason[best])
            {
                ++tally->odds_hungry;
                if (!at_war(w, nation, fronts[best].neighbour))
                    ++tally->odds_hungry_no_war;
            }
        }
    }

    // ORDER.
    for (std::size_t i = 0; i < fronts.size(); ++i)
    {
        const front& f = fronts[i];
        bool push = false;
        if (front_may_push(w, f) && strength[i] > 0)
        {
            int64_t defence = 0;
            if (front_push_target(w, f, &defence) != null_entity) // the weakest tile (2026-10-27)
            {
                // BL-1540: scored unit by unit, at the tile the step would march THAT unit onto.
                const std::vector<entity_id> targets = front_push_tiles(w, reg, f, assigned[i]);
                const carried_supply_params& sp = reg.military().supplies;
                int64_t score = 0, force = 0;
                bool priced = false, any_target = false, goal_priced = false;
                // The price, with no credit for where the unit stands if it can stand fed.
                const auto extra_at = [&](entity_id uid, entity_id tile) -> int64_t {
                    const unit_component& mu = w.units.at(uid);
                    const int64_t there = march_price_permille(w, reg, supply_memo, nation, tile, mu.food_permille, mu.food_bought_permille);
                    if (there == 0 || can_stand_fed(uid))
                        return there;
                    return std::max<int64_t>(0, there - march_price_permille(w, reg, supply_memo, nation, mu.position, mu.food_permille, mu.food_bought_permille));
                };
                for (std::size_t m = 0; m < assigned[i].size(); ++m)
                {
                    const unit_component& u = w.units.at(assigned[i][m]);
                    const int64_t s = unit_strength(w, u);
                    const entity_id t = targets[m];
                    if (t == null_entity)
                    {
                        force += s;
                        // No war to take the neighbour's ground it stands on: it pays for it, for nothing.
                        const auto stood = w.tile_to_nation.find(u.position);
                        if (stood != w.tile_to_nation.end() && stood->second == f.neighbour && !at_war(w, nation, f.neighbour)
                            && !unit_refitting(u) && !unit_in_battle(w, assigned[i][m]))
                        {
                            const int64_t extra = extra_at(assigned[i][m], u.position);
                            priced = priced || extra > 0;
                            score -= s * extra / 1000;
                        }
                        continue;
                    }
                    any_target = true;
                    // What those men have lost by the time they fight: the stock, on the cover at
                    // the target (the price's own read; the pool is not read), over the straight
                    // march. `unit_strength` already reads any hunger it has now; the flat step
                    // counts only if the march brings it on.
                    const int cover = std::min(unit_tile_cover_permille(w, supply_memo, nation, t),
                                               u.food_bought_permille); // BL-1678: road and shelf
                    const int days = static_cast<int>(std::ceil(
                        static_cast<float>(tile_hex_steps(w, u.position, t)) * march_days_per_tile(reg.military(), u.type)));
                    const int loss = carried_hunger_loss_permille(sp, u.food_permille, cover, days);
                    int64_t arrives = s * (1000 - loss) / 1000;
                    if (!unit_hungry(u) && carried_food_after_days(sp, u.food_permille, cover, days) < 1000)
                        arrives = arrives * (1000 - k_hunger_penalty_permille) / 1000;
                    force += arrives;
                    const int64_t extra = extra_at(assigned[i][m], t);
                    const int64_t worth = ground_worth_permille(w, goals_left[i], t);
                    priced = priced || extra > 0;
                    goal_priced = goal_priced || (extra > 0 && worth == k_goal_worth_permille);
                    score += s * (worth - extra) / 1000;
                    if (tally != nullptr && extra > 0)
                        if (const auto own = w.tile_to_nation.find(t); own != w.tile_to_nation.end() && own->second == nation)
                            ++tally->liberation;
                }
                const bool raw  = strength[i] * k_front_push_margin_den > defence * k_front_push_margin_num;
                const bool land = force * k_front_push_margin_den > defence * k_front_push_margin_num;
                // BL-1707 (MILITARY.md § Fronts, "A push stops where supply stops"): the step
                // marches only onto fed ground, so a front none of whose units has a fed target
                // would push nowhere. It holds rather than store a push nobody can walk.
                push = any_target && score >= 0 && land;
                bool waved = false;
                // THE WAVE: rested to start, worn to stop (k_front_wave_*). Read over the
                // front's assigned units by strength, so a fresh battalion weighs as it fights.
                {
                    int64_t ready = 0, ceiling = 0, weight = 0;
                    for (const entity_id uid : assigned[i])
                    {
                        const unit_component& wu = w.units.at(uid);
                        if (wu.count <= 0)
                            continue;
                        const int64_t s = std::max<int64_t>(1, unit_strength(w, wu));
                        ready   += s * std::clamp(wu.readiness_permille, 0, 1000);
                        ceiling += s * std::clamp(std::min(wu.morale_permille, carried_readiness_cap(wu)), 0, 1000);
                        weight  += s;
                    }
                    const bool pushing = front_order_of(w, nation, f.key) == front_order::push;
                    const bool rested  = ceiling > 0 && ready * 1000 >= ceiling * k_front_wave_start_permille;
                    const bool worn    = weight > 0 && ready < weight * k_front_wave_stop_permille;
                    if (push && !(pushing ? !worn : rested))
                    {
                        push  = false;
                        waved = true;
                        if (tally != nullptr)
                            ++tally->wave_rest;
                    }
                }
                if (tally != nullptr)
                {
                    if (push)
                        ++(!any_target ? tally->no_target_push
                           : !priced   ? tally->fed_push
                           : goal_priced ? tally->prize_push
                                         : tally->priced_push);
                    else if (!waved && raw && score < 0)
                    {
                        ++tally->refused_supply;
                        if (!goals_left[i].empty())
                            ++tally->refused_supply_goal;
                    }
                    else if (!waved && raw)
                        ++tally->refused_battle;
                }
            }
        }
        const front_order want = push ? front_order::push : front_order::hold;
        if (front_order_of(w, nation, f.key) == want)
            continue;
        corp_command cmd;
        cmd.tick = tick; cmd.corp = nation; cmd.as_nation = nation;
        cmd.verb = corp_verb::set_front_order; cmd.tile = f.key; cmd.order = push ? 1u : 0u;
        (void)apply_corp_command(w, reg, cmd);
    }
}
} // namespace

void score_nation_fronts_for_harness(world& w, const recipe_registry& reg, entity_id nation, int tick)
{
    score_nation_fronts(w, reg, nation, tick);
}

// ---------------------------------------------------------------------------
// BL-1451 — a rival nation flies air wings (AI_OPPONENT.md § 11, "Rival nations fly
// air wings", Ben 2026-10-28; MILITARY.md § Air). The grant and nothing wider: the
// nation's OWN airbase built on its OWN ground, wings hired at it, and each of its
// OWN wings given a mission over provinces in its range, all through the verbs the
// player uses (build, hire_wing, assign_air_mission). Bombing only a nation it is
// ALREADY hostile to: tactical strikes only that nation's units (over any province,
// its own soil included), strategic only over a province that nation holds (the verb
// refuses anything else, and this scorer never proposes it); it never declares the hostility (the stance scorer's,
// BL-450). It plans nothing past the next assignment: each evaluation picks, per wing,
// the one best province for the one best mission its class flies. Never the player's
// nation — not even under spectate, the grant naming the player's wings among what
// is not admitted. Pure arithmetic on sorted ids; no RNG.
//
//   AIRBASE. A nation party to a declared hostility (either way: `corp_is_mobilised`)
//   with no airbase of its own, built or building, builds one: on its capital tile, or
//   failing that its own tile nearest the capital that the door admits, ties to the
//   lowest id — only while its uncommitted treasury holds twice the build's capex.
//   HIRE. Mobilised, with a completed airbase, under the soft cap of
//   `k_rival_wing_cap` wings (mustering ones count), it hires ONE wing an evaluation:
//   the available row of best `value / hire_cost`, ties to the lowest row, only while
//   its uncommitted treasury holds twice the price. Value: a fighter 3 while a hostile
//   nation flies wings and 1 else; a strike wing 2; a bomber 1.5 and a helicopter 1
//   while a province held by a nation it is hostile to lies in their range, else 0; a
//   drone 1; recon 0.5.
//   MISSION. Each of its raised wings, ascending id, scores every province in range
//   for every mission its class flies: superiority — hostile superiority power there
//   plus 1000 a unit of its own in battle there; tactical — over ANY province, 2000 a
//   unit of a nation it is hostile to in battle there and 1000 one out of battle;
//   strategic — over a province held by a nation it is hostile to, 1000 a completed
//   building of a hostile nation whose output its condition scales; recon — 500 a
//   hostile unit. The best (score, then lowest province, then mission order) is
//   assigned when it beats the wing's current assignment's own score by
//   `k_rival_air_switch` per-mille, or the current one has become illegal; with
//   nothing scoring above 0, a wing whose mission went illegal is grounded.
// ---------------------------------------------------------------------------

constexpr int64_t k_rival_air_switch    = 1250; ///< per-mille: a 25 % better target to switch

namespace {

int64_t rival_air_score(const world& w, entity_id nation, const air_wing& wg, air_mission m,
                        uint32_t p, const std::set<entity_id>& fighting)
{
    const ::province* pr = w.provinces.find(p);
    if (pr == nullptr)
        return 0;
    const entity_id holder = province_holder_for(w, p);
    const bool bomb_ok = holder != null_entity && holder != nation && is_hostile(w, nation, holder);
    int64_t s = 0;
    switch (m)
    {
        case air_mission::superiority:
        {
            for (auto it = w.air_superiority.lower_bound({p, null_entity});
                 it != w.air_superiority.end() && it->first.first == p; ++it)
                if (it->first.second != nation
                    && (is_hostile(w, nation, it->first.second) || is_hostile(w, it->first.second, nation)))
                    s += it->second;
            for (const auto& [uid, u] : w.units)
                if (u.owner == nation && u.count > 0 && fighting.count(uid) != 0
                    && w.provinces.province_of(u.position) == p)
                    s += 1000;
            break;
        }
        case air_mission::tactical:
            // Any province — its own soil included (close air support): the
            // hostility rule is on the target unit, as the verb's (cold review).
            for (const auto& [uid, u] : w.units)
                if (u.count > 0 && u.owner != nation && is_hostile(w, nation, u.owner)
                    && w.provinces.province_of(u.position) == p)
                    s += fighting.count(uid) != 0 ? 2000 : 1000;
            break;
        case air_mission::strategic:
        {
            if (!bomb_ok)
                return 0;
            for (const auto& [nid, nc] : w.nations)
            {
                if (nid == nation || !is_hostile(w, nation, nid))
                    continue;
                for (const entity_id bid : nc.state_assets)
                {
                    const auto bit = w.buildings.find(bid);
                    // BL-1426 (cold review): NEVER a bunker. The bunker grant does not
                    // admit degrading another nation's bunker, so the scorer gives one
                    // no weight; a mission flown for other reasons may still hit it.
                    if (bit != w.buildings.end() && bit->second.ticks_remaining <= 0
                        && condition_bites(bit->second.type) && bit->second.type != building_type::bunker
                        && bit->second.condition_permille > 0
                        && w.provinces.province_of(bit->second.tile) == p)
                        s += 1000;
                }
            }
            break;
        }
        case air_mission::recon:
            for (const auto& [uid, u] : w.units)
                if (u.count > 0 && u.owner != nation
                    && (is_hostile(w, nation, u.owner) || is_hostile(w, u.owner, nation))
                    && w.provinces.province_of(u.position) == p)
                    s += 500;
            break;
        case air_mission::none:
            break;
    }
    (void)wg;
    return s;
}

} // namespace

int64_t rival_air_province_score(const world& w, entity_id nation, air_mission m, uint32_t province)
{
    const std::set<entity_id> fighting = units_in_live_battles(w);
    return rival_air_score(w, nation, air_wing{}, m, province, fighting);
}

void score_nation_air(world& w, const recipe_registry& reg, entity_id nation, int tick)
{
    // Never the player's nation (AI_OPPONENT.md § 11: "Not admitted: any wing,
    // airbase or mission of another nation, the player's included").
    if (nation == null_entity || is_seated(w, nation) || w.nations.find(nation) == w.nations.end())
        return;
    // Copies: the verbs below may grow the nation's asset list.
    const nation_component nc = w.nations.at(nation);
    const bool mobilised = corp_is_mobilised(w, nation);

    // --- AIRBASE --------------------------------------------------------------
    entity_id base = null_entity;   // a completed, working airbase of its own
    bool      any_base = false;     // built or building
    {
        std::vector<entity_id> own = nc.state_assets;
        std::sort(own.begin(), own.end());
        for (const entity_id bid : own)
        {
            const auto bit = w.buildings.find(bid);
            if (bit == w.buildings.end() || bit->second.type != building_type::airbase
                || bit->second.decommissioned)
                continue;
            any_base = true;
            if (bit->second.ticks_remaining <= 0 && base == null_entity)
                base = bid;
        }
    }
    if (mobilised && !any_base)
    {
        const entity_id cap = nc.capital_tile;
        const auto cit = w.tiles.find(cap);
        entity_id best = null_entity;
        long long best_d = std::numeric_limits<long long>::max();
        std::vector<entity_id> tiles = nc.tiles;
        std::sort(tiles.begin(), tiles.end());
        const float reach_budget = reg.construction().max_logistics_reach;
        for (const entity_id tid : tiles)
        {
            const auto tit = w.tiles.find(tid);
            if (tit == w.tiles.end())
                continue;
            long long d = 0;
            if (cit != w.tiles.end())
            {
                if (tit->second.body != cit->second.body)
                    continue;
                const long long dx = tit->second.grid_x - cit->second.grid_x;
                const long long dy = tit->second.grid_y - cit->second.grid_y;
                d = dx * dx + dy * dy;
            }
            if (d >= best_d)
                continue;
            body_reach_field(w, tit->second.body);
            if (!placement_rules::can_place_in_world(w, tid, building_type::airbase,
                                                     resource_type::iron_ore, reach_budget, nation))
                continue;
            best = tid;
            best_d = d;
        }
        if (best != null_entity)
        {
            const float capex = construction_capex(w, reg, best, building_type::airbase,
                                                   resource_type::iron_ore);
            if (state_uncommitted_treasury(w, nation) >= 2.0f * capex)
            {
                corp_command cmd;
                cmd.tick = tick; cmd.corp = nation; cmd.as_nation = nation;
                cmd.verb = corp_verb::build; cmd.tile = best; cmd.type = building_type::airbase;
                (void)apply_corp_command(w, reg, cmd);
            }
        }
    }

    // --- HIRE -------------------------------------------------------------------
    // Wings are hired by force sizing (score_nation_force, Ben 2026-11-08).

    // --- MISSION ------------------------------------------------------------------
    std::vector<entity_id> mine;
    for (const auto& [wid, wg] : w.wings)
        if (wg.owner == nation && wg.muster_days <= 0 && wg.hp_ppm > 0)
            mine.push_back(wid); // std::map: ascending
    if (mine.empty())
        return;
    const std::set<entity_id> fighting = units_in_live_battles(w);
    for (const entity_id wid : mine)
    {
        const air_wing wg = w.wings.at(wid); // a copy: the verb below writes the live one
        const air_class c = wing_class(wg);
        const std::vector<uint32_t> in_range = air_provinces_in_range(w, reg, wid);
        air_mission best_m = air_mission::none;
        uint32_t    best_p = 0;
        int64_t     best_s = 0;
        for (int mi = 1; mi < air_mission_count; ++mi)
        {
            const air_mission m = static_cast<air_mission>(mi);
            if (!air_class_flies(reg, c, m))
                continue;
            for (const uint32_t p : in_range) // ascending
            {
                const int64_t s = rival_air_score(w, nation, wg, m, p, fighting);
                if (s > best_s)
                {
                    best_s = s;
                    best_m = m;
                    best_p = p;
                }
            }
        }
        // The wing's current assignment, scored the same way, and whether the verb
        // would still admit it.
        int64_t cur_s = 0;
        bool    cur_legal = wg.mission == air_mission::none;
        if (wg.mission != air_mission::none)
        {
            for (const uint32_t p : wg.provinces)
                cur_s += rival_air_score(w, nation, wg, wg.mission, p, fighting);
            cur_legal = true;
            for (const uint32_t p : wg.provinces)
                if (!air_province_in_range(w, reg, wg, p)
                    || (wg.mission == air_mission::strategic
                        && !is_hostile(w, nation, province_holder_for(w, p))))
                    cur_legal = false;
        }
        corp_command cmd;
        cmd.tick = tick; cmd.corp = nation; cmd.as_nation = nation;
        cmd.verb = corp_verb::assign_air_mission; cmd.subject = wid;
        if (best_s > 0)
        {
            if (cur_legal && wg.mission != air_mission::none
                && best_s * 1000 <= cur_s * k_rival_air_switch)
                continue; // the current target is good enough: no thrash
            if (wg.mission == best_m && wg.provinces.size() == 1 && wg.provinces[0] == best_p)
                continue;
            cmd.order = static_cast<uint32_t>(best_m);
            cmd.air_provinces[0] = best_p;
            (void)apply_corp_command(w, reg, cmd);
        }
        else if (!cur_legal)
        {
            cmd.order = static_cast<uint32_t>(air_mission::none); // ground it
            (void)apply_corp_command(w, reg, cmd);
        }
    }
}

// ---------------------------------------------------------------------------
// BL-1533 — a rival nation sails its own fleet (AI_OPPONENT.md § 11, "Rival nations
// sail fleets", Ben 2026-11-05, read and bounded 2026-11-08; MILITARY.md § Sea). The
// grant and nothing wider: ships hired at its OWN ports to its OWN design, each of its
// OWN raised warships given one mission over sea provinces in range, its OWN idle
// units embarked and landed, all through the verbs the player presses (set_ship_design,
// hire_ship, assign_sea_mission, embark_unit, land_units). Raids and blockades only
// against a nation it is ALREADY hostile to; it never declares. Of another nation's
// ships it reads only its OWN SIGHTINGS (`world::sea_sightings`); ports, cargo lanes
// and ground are the map's. It plans nothing past the next verb: each evaluation
// scores each ship's one best move as the sea stands now. Never the player's nation.
// Pure integer arithmetic on ordered ids; no RNG.
//
//   GATE. Only while mobilised (`corp_is_mobilised`); out of a war, a ship holding a
//   mission is recalled to port.
//   DESIGN + HIRE. Under the soft cap of `k_rival_ship_cap` own ships (mustering ones
//   count), ONE hire an evaluation: the row of best value / hire cost, ties to the
//   lowest row, only while its uncommitted treasury holds twice the price, at its
//   lowest-id port the door admits. Value: destroyer 2; capital ship 1.5; submarine
//   1.5 while hostile cargo crosses water in its reach, else 0; transport 1 while it
//   owns none, else 0. Before the hire it fits, per slot of that class, the latest
//   researched item whose goods (with the class's hire goods) its shelves hold.
//   MISSION. Each raised, unbroken warship, ascending id, scores every province in its
//   class's reach for every mission its class works: patrol 50 a sighted hostile ship
//   there, plus 25 if an own port's mouth lies there; escort its own cargo (whole
//   units) whose sea legs cross it; raid hostile cargo crossing it, x2 for a surface
//   raider (the prize and the owner's loss) and x1 for a submarine, which sinks what it
//   takes; blockade 100 a hostile standing port whose mouth lies there. The best
//   (score, then lowest province, then mission order) the door admits is assigned when
//   it beats the current zone's own score by `k_rival_sea_switch` per-mille; with
//   nothing above 0, a ship whose zone left its reach is recalled.
//   LAND. A transport lying at its home port first commits to ONE target - the best hostile
//   coast tile beside water it HOLDS (`held_water_hostile_coast`): 2000 a tile no hostile
//   unit stands on, else 500, ties to the lowest id - that the landing door's placement
//   legs admit from where it lies. Only then does it take aboard, one verb each, its idle
//   own units (no front, no defend order) that may stand on that target, and land them
//   there. No verb but a landing takes a unit off a ship, so a transport holding units
//   with no target - its water lost, or the war over - lands them on its own ground.
// ---------------------------------------------------------------------------

constexpr int64_t k_rival_sea_switch = 1250; ///< per-mille: a 25 % better zone to switch

namespace {

/// What the rival sea scorer may see of the water, per province, read once an evaluation.
struct rival_sea_view
{
    std::map<uint32_t, int64_t> hostile_cargo;  ///< whole units of hostile cargo whose sea legs cross it
    std::map<uint32_t, int64_t> own_cargo;      ///< whole units of its own
    std::map<uint32_t, int64_t> sighted;        ///< ships in its OWN sightings standing there
    std::map<uint32_t, int64_t> hostile_mouths; ///< hostile standing ports whose mouth lies there
    std::set<uint32_t>          own_mouths;     ///< provinces holding an own port's mouth
};

rival_sea_view read_rival_sea(world& w, entity_id nation)
{
    rival_sea_view v;
    for (const convoy_component& cv : w.convoys) // a vector: its own fixed order
    {
        if (cv.port_a == null_entity || cv.port_b == null_entity || cv.corp == null_entity
            || !std::isfinite(cv.cargo_qty) || cv.cargo_qty <= 0.0f)
            continue;
        const bool own = cv.corp == nation;
        const bool hostile = !own && is_hostile(w, nation, cv.corp) && !are_friends(w, nation, cv.corp);
        if (!own && !hostile)
            continue;
        const convoy_route lane = convoy_route_tiles(w, cv);
        std::set<uint32_t> crossed;
        for (int li = 0; li < static_cast<int>(lane.tiles.size()); ++li)
        {
            if (!lane.on_sea_leg(li))
                continue;
            const uint32_t p = w.provinces.province_of(lane.tiles[static_cast<std::size_t>(li)]);
            if (p != 0 && province_kind_of(w, p) != province_kind::land)
                crossed.insert(p);
        }
        const int64_t qty = static_cast<int64_t>(std::llround(std::min(cv.cargo_qty, 1.0e9f)));
        for (const uint32_t p : crossed)
            (own ? v.own_cargo : v.hostile_cargo)[p] += qty;
    }
    for (auto it = w.sea_sightings.lower_bound({nation, null_entity});
         it != w.sea_sightings.end() && it->first == nation; ++it)
    {
        const auto sit = w.ships.find(it->second);
        if (sit == w.ships.end() || sit->second.tile == null_entity)
            continue;
        if (const uint32_t p = w.provinces.province_of(sit->second.tile); p != 0)
            v.sighted[p] += 1;
    }
    for (const auto& [nid, nc] : w.nations)
    {
        const bool mine = nid == nation;
        if (!mine && !is_hostile(w, nation, nid))
            continue;
        for (const entity_id port : own_standing_ports(w, nid))
        {
            const entity_id mouth = port_mouth_tile(w, port);
            const uint32_t p = mouth == null_entity ? 0 : w.provinces.province_of(mouth);
            if (p == 0)
                continue;
            if (mine)
                v.own_mouths.insert(p);
            else
                v.hostile_mouths[p] += 1;
        }
    }
    return v;
}

int64_t rival_sea_score(const rival_sea_view& v, ship_class c, sea_mission m, uint32_t p)
{
    const auto at = [p](const std::map<uint32_t, int64_t>& mp) {
        const auto it = mp.find(p);
        return it == mp.end() ? int64_t{0} : it->second;
    };
    switch (m)
    {
        case sea_mission::patrol:   return 50 * at(v.sighted) + (v.own_mouths.count(p) != 0 ? 25 : 0);
        case sea_mission::escort:   return at(v.own_cargo);
        case sea_mission::raid:     return at(v.hostile_cargo) * (c == ship_class::submarine ? 1 : 2);
        case sea_mission::blockade: return 100 * at(v.hostile_mouths);
        default:                    return 0;
    }
}

/// Fit, per slot of class @p c, the latest researched item whose goods (with the class's
/// hire goods) @p nation's shelves hold. One verb per slot that changes; a refusal
/// mutates nothing.
void rival_fit_ship_design(world& w, const recipe_registry& reg, entity_id nation, ship_class c, int tick)
{
    const std::vector<ship_kit_item>& cat = ship_kit_catalogue();
    const ship_class_stats& cs = reg.military().sea.cls[static_cast<std::size_t>(c)];
    for (int slot = 0; slot < static_cast<int>(k_ship_kit_slot_count); ++slot)
    {
        const uint16_t fitted = ship_design_fitted(w, nation, c, slot);
        uint16_t best = k_no_kit_item;
        for (uint16_t id = 0; id < cat.size(); ++id)
        {
            if (cat[id].cls != c || cat[id].slot != slot || !ship_kit_item_researched(w, nation, id))
                continue;
            unit_design d = ship_design_of(w, nation, c);
            d.fit[static_cast<std::size_t>(slot)] = static_cast<uint8_t>(ship_kit_variant_of(id));
            const std::array<float, resource_count> goods = ship_kit_goods(c, d);
            bool held = true;
            for (std::size_t g = 0; g < resource_count && held; ++g)
            {
                const float need = goods[g] + cs.hire_goods[g];
                held = !(need > 0.0f) || corp_stockpile_total(w, nation, static_cast<resource_type>(g)) >= need;
            }
            if (held)
                best = id; // ascending: the last that holds is the latest
        }
        if (best == k_no_kit_item || best == fitted)
            continue;
        corp_command cmd;
        cmd.tick = tick; cmd.corp = nation; cmd.as_nation = nation;
        cmd.verb = corp_verb::set_ship_design;
        cmd.order = static_cast<uint32_t>(c);
        cmd.recipe = static_cast<decltype(cmd.recipe)>(slot);
        cmd.unit_type = best;
        (void)apply_corp_command(w, reg, cmd);
    }
}

/// Land @p ship's units on its OWN ground: its home port's tile, else any of its own standing
/// ports' tiles, ascending, the first the door admits. A landing on own ground is the one way
/// a unit leaves a ship, so a transport whose target is gone is never left holding them.
void rival_land_home(world& w, const recipe_registry& reg, entity_id nation, entity_id ship, int tick)
{
    std::vector<entity_id> tiles;
    if (const auto hp = w.buildings.find(w.ships.at(ship).home_port); hp != w.buildings.end())
        tiles.push_back(hp->second.tile);
    for (const entity_id port : own_standing_ports(w, nation))
        tiles.push_back(w.buildings.at(port).tile);
    for (const entity_id t : tiles)
        if (land_units_check(w, reg, nation, ship, t) == corp_command_result::applied)
        {
            corp_command cmd;
            cmd.tick = tick; cmd.corp = nation; cmd.as_nation = nation;
            cmd.verb = corp_verb::land_units; cmd.subject = ship; cmd.tile = t;
            (void)apply_corp_command(w, reg, cmd);
            return;
        }
}

/// The landing force's hire (Ben, 2026-11-08; MILITARY.md § The muster interface: rival
/// nations hire through the same verb): ONE land unit at the nation's lowest-id completed
/// military base, of the available, non-obsolete row of highest power that may stand on
/// @p target, ties to the lowest row, while its uncommitted treasury holds twice the price.
/// The door (hire_unit_check, then the payment legs) refuses anything else and mutates nothing.
void rival_hire_landing_unit(world& w, const recipe_registry& reg, entity_id nation, entity_id ship,
                             entity_id target, int tick)
{
    entity_id base_tile = null_entity, base_id = null_entity;
    const std::vector<entity_id>* assets = assets_of(w, nation);
    if (assets == nullptr)
        return;
    for (const entity_id bid : *assets)
    {
        const auto bit = w.buildings.find(bid);
        if (bit != w.buildings.end() && bit->second.type == building_type::military_base
            && bit->second.ticks_remaining <= 0 && !bit->second.decommissioned
            && (base_id == null_entity || bid < base_id))
        {
            base_id = bid;
            base_tile = bit->second.tile;
        }
    }
    if (base_tile == null_entity)
        return;
    const military_capability_params& mil = reg.military();
    const auto& table = unit_roster_table();
    int best = -1, best_power = std::numeric_limits<int>::min();
    for (const roster_row* row : available_rows(w, nation, campaign_roster_band_for(reg.era())))
    {
        const auto idx = static_cast<uint16_t>(row - table.data());
        if (roster_row_obsolete(w, nation, idx) || (row->domains & domain_bit(traversal_domain::land)) == 0
            || hire_unit_check(w, reg, nation, base_tile, idx) != corp_command_result::applied
            || landing_would_admit(w, reg, nation, ship, target, idx) != corp_command_result::applied)
            continue;
        const float price = mil.hire_base_cost + mil.hire_cost_per_power * static_cast<float>(row->power_mod);
        const hire_goods_reading g = read_land_hire_goods(w, nation, idx);
        if (!g.goods_ok || state_uncommitted_treasury(w, nation) < 2.0f * price + g.price_bound)
            continue;
        if (row->power_mod > best_power || (row->power_mod == best_power && idx < best))
        {
            best = idx;
            best_power = row->power_mod;
        }
    }
    if (best < 0)
        return;
    corp_command cmd;
    cmd.tick = tick; cmd.corp = nation; cmd.as_nation = nation;
    cmd.verb = corp_verb::hire_unit; cmd.tile = base_tile; cmd.unit_type = static_cast<uint16_t>(best);
    (void)apply_corp_command(w, reg, cmd);
}

} // namespace

void score_nation_sea(world& w, const recipe_registry& reg, entity_id nation, int tick)
{
    // Never the player's nation (AI_OPPONENT.md § 11: "Not admitted: any ship, port or
    // unit of another nation, the player's included").
    if (nation == null_entity || is_seated(w, nation) || w.nations.find(nation) == w.nations.end())
        return;
    const std::vector<entity_id> ports = own_standing_ports(w, nation);
    std::vector<entity_id> mine;
    for (const auto& [sid, s] : w.ships)
        if (s.owner == nation)
            mine.push_back(sid); // std::map: ascending
    if (ports.empty() && mine.empty())
        return;
    const sea_params& sp = reg.military().sea;

    if (!corp_is_mobilised(w, nation))
    {
        // Out of a war: a ship still holding a mission comes home, and a transport lying at
        // home with units aboard puts them ashore on its own ground.
        for (const entity_id sid : mine)
        {
            const sea_ship& s = w.ships.at(sid);
            if (ship_class_of(s) == ship_class::transport && !s.aboard.empty() && s.landing_tile == null_entity
                && s.route.empty() && s.tile == port_mouth_tile(w, s.home_port))
                rival_land_home(w, reg, nation, sid, tick);
            if (w.ships.at(sid).mission == sea_mission::none)
                continue;
            corp_command cmd;
            cmd.tick = tick; cmd.corp = nation; cmd.as_nation = nation;
            cmd.verb = corp_verb::assign_sea_mission; cmd.subject = sid;
            cmd.order = static_cast<uint32_t>(sea_mission::none);
            cmd.air_provinces.fill(no_province);
            (void)apply_corp_command(w, reg, cmd);
        }
        return;
    }

    const rival_sea_view view = read_rival_sea(w, nation);

    // Ships are hired by force sizing (score_nation_force, Ben 2026-11-08).

    // --- MISSION -------------------------------------------------------------------
    std::map<int, std::set<uint32_t>> reach_by_range; // one walk per range
    for (const entity_id sid : mine)
    {
        const auto sit = w.ships.find(sid);
        if (sit == w.ships.end())
            continue;
        const sea_ship s = sit->second; // a copy: the verb below writes the live one
        const ship_class c = ship_class_of(s);
        if (c == ship_class::transport || s.muster_days > 0 || s.returning)
            continue;
        const int range = sp.cls[static_cast<std::size_t>(c)].range;
        if (reach_by_range.find(range) == reach_by_range.end())
            reach_by_range[range] = sea_provinces_in_range(w, nation, range);
        const std::set<uint32_t>& reach = reach_by_range.at(range);

        struct cand { int64_t score; uint32_t province; int mission; };
        std::vector<cand> cands;
        for (int mi = 1; mi < sea_mission_count; ++mi)
        {
            const sea_mission m = static_cast<sea_mission>(mi);
            if (!ship_class_works(reg, c, m))
                continue;
            for (const uint32_t p : reach) // ascending
            {
                if (province_kind_of(w, p) == province_kind::land)
                    continue;
                const int64_t sc = rival_sea_score(view, c, m, p);
                if (sc > 0)
                    cands.push_back({sc, p, mi});
            }
        }
        std::sort(cands.begin(), cands.end(), [](const cand& a, const cand& b) {
            return a.score != b.score ? a.score > b.score
                 : a.province != b.province ? a.province < b.province : a.mission < b.mission;
        });

        int64_t cur_s = 0;
        bool cur_legal = s.mission == sea_mission::none;
        if (s.mission != sea_mission::none)
        {
            cur_legal = true;
            for (const uint32_t p : s.provinces)
            {
                cur_s += rival_sea_score(view, c, s.mission, p);
                if (reach.count(p) == 0)
                    cur_legal = false;
            }
        }
        corp_command cmd;
        cmd.tick = tick; cmd.corp = nation; cmd.as_nation = nation;
        cmd.verb = corp_verb::assign_sea_mission; cmd.subject = sid;
        cmd.air_provinces.fill(no_province);
        bool assigned = false;
        for (const cand& k : cands)
        {
            if (cur_legal && s.mission != sea_mission::none && k.score * 1000 <= cur_s * k_rival_sea_switch)
                break; // the current zone is good enough: no thrash
            if (static_cast<int>(s.mission) == k.mission && s.provinces.size() == 1 && s.provinces[0] == k.province)
                break;
            const uint32_t one[1] = {k.province};
            if (sea_mission_check(w, reg, nation, sid, static_cast<uint32_t>(k.mission), one, 1)
                != corp_command_result::applied)
                continue; // unreachable from here: the next best
            cmd.order = static_cast<uint32_t>(k.mission);
            cmd.air_provinces[0] = k.province;
            (void)apply_corp_command(w, reg, cmd);
            assigned = true;
            break;
        }
        if (!assigned && !cur_legal)
        {
            cmd.order = static_cast<uint32_t>(sea_mission::none); // recall it
            (void)apply_corp_command(w, reg, cmd);
        }
    }

    // --- EMBARK + LAND ---------------------------------------------------------------
    std::vector<entity_id> targets;
    bool targets_read = false;
    for (const entity_id sid : mine)
    {
        const auto sit = w.ships.find(sid);
        if (sit == w.ships.end() || ship_class_of(sit->second) != ship_class::transport)
            continue;
        const sea_ship& s0 = sit->second;
        if (s0.muster_days > 0 || s0.returning || !s0.route.empty() || s0.landing_tile != null_entity
            || s0.tile != port_mouth_tile(w, s0.home_port))
            continue;
        if (!targets_read)
        {
            targets = held_water_hostile_coast(w, reg, nation,
                                               sp.cls[static_cast<std::size_t>(ship_class::transport)].range);
            targets_read = true;
        }
        // The ONE target this transport commits to before anything boards (cold review: no
        // verb but a landing takes a unit off a ship, so a unit boarded for a landing the
        // door then refuses would be stranded): the best whose placement legs admit it.
        std::set<entity_id> hostile_stood;
        for (const auto& [uid, u] : w.units)
            if (u.count > 0 && u.owner != nation && u.position != null_entity && is_hostile(w, nation, u.owner))
                hostile_stood.insert(u.position);
        std::vector<std::pair<int, entity_id>> ranked;
        for (const entity_id t : targets)
            ranked.push_back({hostile_stood.count(t) != 0 ? 500 : 2000, t});
        std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) {
            return a.first != b.first ? a.first > b.first : a.second < b.second;
        });
        entity_id target = null_entity;
        for (const auto& rk : ranked)
            if (landing_would_admit(w, reg, nation, sid, rk.second, -1) == corp_command_result::applied)
            {
                target = rk.second;
                break;
            }
        if (target == null_entity)
        {
            if (!s0.aboard.empty())
                rival_land_home(w, reg, nation, sid, tick); // nothing to take: put them back ashore
            continue;
        }
        // Its idle own units, ascending id: no front, no defend order, no march, out of battle.
        const auto idle_units = [&]() {
            std::vector<entity_id> v;
            for (const auto& [uid, u] : w.units)
                if (u.owner == nation && u.count > 0 && u.position != null_entity && u.front == null_entity
                    && u.defend_province == no_province && u.order.dest == null_entity
                    && !unit_refitting(u) && !unit_in_battle(w, uid))
                    v.push_back(uid);
            std::sort(v.begin(), v.end());
            return v;
        };
        const auto may_land = [&](uint16_t type) {
            return landing_would_admit(w, reg, nation, sid, target, type) == corp_command_result::applied;
        };
        // Board those beside the port that may stand on that target, one verb each.
        for (const entity_id uid : idle_units())
        {
            const auto uit = w.units.find(uid);
            if (uit == w.units.end() || !may_land(uit->second.type)
                || embark_check(w, reg, nation, uid, sid) != corp_command_result::applied)
                continue;
            corp_command cmd;
            cmd.tick = tick; cmd.corp = nation; cmd.as_nation = nation;
            cmd.verb = corp_verb::embark_unit; cmd.subject = uid;
            cmd.order = static_cast<uint32_t>(sid);
            (void)apply_corp_command(w, reg, cmd);
        }
        // THE LANDING FORCE (Ben, 2026-11-08: "hire a landing force at the port"). Room still
        // aboard is filled by units already marching to the port, then by the nation's musters
        // under way, then by idle units marched to it, and last by ONE hire an evaluation at
        // its own base. Each is its own verb; a marching unit is not idle, so no front takes it.
        const sea_ship& s1 = w.ships.at(sid);
        const auto hp = w.buildings.find(s1.home_port);
        const entity_id port_tile = hp != w.buildings.end() ? hp->second.tile : null_entity;
        int room = std::max(0, ship_stats(reg, s1).capacity - static_cast<int>(s1.aboard.size()));
        int inbound = 0;
        for (const auto& [uid, u] : w.units)
            if (u.owner == nation && u.count > 0 && port_tile != null_entity && u.order.dest == port_tile)
                ++inbound;
        int mustering = 0;
        for (const muster_order& m : w.musters)
            mustering += m.owner == nation ? 1 : 0;
        int need = room - inbound - mustering;
        if (need > 0 && port_tile != null_entity)
            for (const entity_id uid : idle_units())
            {
                if (need <= 0)
                    break;
                const auto uit = w.units.find(uid);
                if (uit == w.units.end() || uit->second.position == port_tile || !may_land(uit->second.type))
                    continue;
                corp_command cmd;
                cmd.tick = tick; cmd.corp = nation; cmd.as_nation = nation;
                cmd.verb = corp_verb::march_unit; cmd.subject = uid; cmd.tile = port_tile;
                if (apply_corp_command(w, reg, cmd) == corp_command_result::applied)
                {
                    --need;
                    ++inbound;
                }
            }
        if (need > 0)
            rival_hire_landing_unit(w, reg, nation, sid, target, tick);
        if (w.ships.at(sid).aboard.empty())
            continue;
        // Sail once full, or once nothing more is on its way.
        if (std::max(0, ship_stats(reg, w.ships.at(sid)).capacity - static_cast<int>(w.ships.at(sid).aboard.size())) > 0
            && inbound + mustering > 0)
            continue;
        corp_command cmd;
        cmd.tick = tick; cmd.corp = nation; cmd.as_nation = nation;
        cmd.verb = corp_verb::land_units; cmd.subject = sid; cmd.tile = target;
        (void)apply_corp_command(w, reg, cmd);
    }
}

// ---------------------------------------------------------------------------
// BL-1552 - force sizing (MILITARY.md § Force sizing; AI_OPPONENT.md § 11, Ben 2026-11-08)
// ---------------------------------------------------------------------------
namespace {

constexpr float k_force_base_share = 0.30f;  ///< Of income, with no neighbour stronger (Ben, 2026-11-18: x1.5 of the first cut 0.20).
constexpr float k_force_threat_span = 3.0f;  ///< Threat over 1 that reaches the ceiling. First cut.
constexpr int   k_force_income_returns = 12; ///< Returns averaged: a year of months (BL-1642; was 4 quarters).

float land_row_price(const recipe_registry& reg, uint16_t type)
{
    const military_capability_params& mil = reg.military();
    const auto& table = unit_roster_table();
    return type < table.size() ? mil.hire_base_cost + mil.hire_cost_per_power * static_cast<float>(table[type].power_mod) : 0.0f;
}

float nation_good_price(const world& w, entity_id nation, std::size_t r)
{
    float px = 0.0f;
    for (const entity_id mid : corp_markets(w, nation))
        if (const auto mit = w.markets.find(mid); mit != w.markets.end())
            px = std::max(px, posted_price(mit->second, r));
    return px;
}

float goods_at_price(const world& w, entity_id nation, const std::array<float, resource_count>& goods)
{
    float total = 0.0f;
    for (std::size_t g = 0; g < resource_count; ++g)
        if (goods[g] > 0.0f)
            total += goods[g] * nation_good_price(w, nation, g);
    return total;
}

/// The running cost of ONE land unit of @p heads REFERENCE men (BL-1748: a full unit of any
/// class is k_reference_men): its wage and its goods at posted prices.
/// BL-1678 (Ben, 2026-11-19): the goods are what the unit DRAWS - BL-1868: off its SHQs, which
/// buy them at the posted price, so the price is still the cost - a month's peace drain of its
/// four carried stocks (`carried_month_drain`), turned into goods by the one conversion the
/// monthly draw uses (`carried_stock_goods`), at the base kit a hire of this row takes.
float land_unit_running(const world& w, const recipe_registry& reg, entity_id nation, uint16_t type, int heads)
{
    const unit_upkeep_params& up = reg.military().upkeep;
    const auto& table = unit_roster_table();
    const float power = type < table.size() ? static_cast<float>(table[type].power_mod) : 0.0f;
    float wage = (up.credits_per_head + up.credits_per_head_per_power * power) * static_cast<float>(heads);
    unit_component probe;
    probe.type  = type;
    probe.owner = nation;
    probe.count = heads;
    const carried_supply_params& sp = reg.military().supplies;
    const std::array<int, 4> drain = carried_month_drain(sp, probe);
    return wage + goods_at_price(w, nation, carried_stock_goods(w, sp, probe, drain[0], drain[1], drain[2], drain[3]));
}

float wing_running(const world& w, const recipe_registry& reg, entity_id nation, uint16_t type)
{
    return reg.military().upkeep.credits_per_head * static_cast<float>(wing_crew(reg, type))
        + goods_at_price(w, nation, reg.military().air.wing_upkeep_goods);
}

float ship_running(const world& w, const recipe_registry& reg, entity_id nation, uint16_t type)
{
    return reg.military().upkeep.credits_per_head * static_cast<float>(ship_crew(reg, type))
        + goods_at_price(w, nation, reg.military().sea.ship_upkeep_goods);
}

struct theatre_cost { float land = 0.0f, air = 0.0f, sea = 0.0f; };

theatre_cost nation_running_by_theatre(const world& w, const recipe_registry& reg, entity_id nation)
{
    theatre_cost c;
    for (const auto& [uid, u] : w.units)
        if (u.owner == nation && u.count > 0)
            c.land += land_unit_running(w, reg, nation, u.type, static_cast<int>((unit_reference_men_milli(u) + 500) / 1000));
    for (const muster_order& m : w.musters)
        if (m.owner == nation)
            c.land += land_unit_running(w, reg, nation, m.unit_type, k_reference_men); // a full unit
    for (const auto& [wid, wg] : w.wings)
        if (wg.owner == nation)
            c.air += wing_running(w, reg, nation, wg.type);
    for (const auto& [sid, s] : w.ships)
        if (s.owner == nation)
        {
            c.sea += ship_running(w, reg, nation, s.type);
            for (const auto& [uid, u] : s.aboard)
                c.land += land_unit_running(w, reg, nation, u.type, static_cast<int>((unit_reference_men_milli(u) + 500) / 1000));
        }
    return c;
}

/// A theatre's part of the target, by the nation's position.
struct theatre_parts { float land = 1.0f, air = 0.0f, sea = 0.0f; };

theatre_parts nation_theatre_parts(world& w, entity_id nation, entity_id airbase)
{
    theatre_parts t;
    const int ports = static_cast<int>(own_standing_ports(w, nation).size());
    if (ports > 0)
    {
        const rival_sea_view view = read_rival_sea(w, nation);
        t.sea = std::min(0.60f, 0.15f + 0.05f * static_cast<float>(ports) + 0.05f * static_cast<float>(view.own_cargo.size()));
    }
    if (airbase != null_entity)
        t.air = 0.20f;
    t.land = 1.0f - t.sea - t.air;
    return t;
}

// BL-1955 (FEED_BEFORE_HIRE; AI_OPPONENT.md § 11, Ben 2026-12-21, NR-1450): a rival raises
// men only while its SHQ could feed the whole force with them - every standing unit, every
// muster, wing and ship still forming, and the hire - at the posted price and its treasury.
// A narrowing of the hiring grant: it stops a hire, never makes one.
bool rival_feeds_with(const world& w, const recipe_registry& reg, entity_id nation,
                      const std::array<float, resource_count>& extra)
{
    std::array<float, resource_count> draw = shq_monthly_army_draw(w, reg, nation);
    for (const muster_order& m : w.musters) // issue order
        if (m.owner == nation)
        {
            unit_component u{};
            u.owner = nation; u.type = m.unit_type;
            u.count = row_establishment(m.unit_type); u.establishment = u.count;
            const std::array<float, resource_count> d = shq_unit_monthly_draw(w, reg, u);
            for (std::size_t r = 0; r < resource_count; ++r)
                draw[r] += d[r];
        }
    for (const auto& [wid, wg] : w.wings) // forming wings: the army draw counts the ready ones
        if (wg.owner == nation && wg.muster_days > 0)
            for (std::size_t r = 0; r < resource_count; ++r)
                draw[r] += reg.military().air.wing_upkeep_goods[r];
    for (const auto& [sid, s] : w.ships)
        if (s.owner == nation && s.muster_days > 0)
            for (std::size_t r = 0; r < resource_count; ++r)
                draw[r] += reg.military().sea.ship_upkeep_goods[r];
    for (std::size_t r = 0; r < resource_count; ++r)
        draw[r] += shq_good(r) ? extra[r] : 0.0f;
    return shq_feeds(w, reg, nation, w.nations.at(nation).treasury, draw);
}

bool rival_hire_wing(world& w, const recipe_registry& reg, entity_id nation, entity_id base, float budget, int tick)
{
    if (!rival_feeds_with(w, reg, nation, reg.military().air.wing_upkeep_goods)) // BL-1955
        return false;
    const entity_id base_tile = w.buildings.at(base).tile;
    bool hostile_air = false;
    for (const auto& [wid, wg] : w.wings)
        if (wg.owner != nation && (is_hostile(w, nation, wg.owner) || is_hostile(w, wg.owner, nation)))
            hostile_air = true;
    int nearest_hostile = -1;
    for (const ::province& p : w.provinces.provinces)
    {
        const entity_id holder = province_holder_for(w, p.id);
        if (holder == null_entity || holder == nation || !is_hostile(w, nation, holder))
            continue;
        const int d = air_province_distance(w, base_tile, p.id);
        if (d >= 0 && (nearest_hostile < 0 || d < nearest_hostile))
            nearest_hostile = d;
    }
    const air_params& ap = reg.military().air;
    const auto in_reach = [&](air_class c) {
        return nearest_hostile >= 0 && nearest_hostile <= ap.cls[static_cast<std::size_t>(c)].range;
    };
    int best_row = -1;
    double best = 0.0;
    for (const uint16_t row : available_air_rows(w, nation)) // ascending
    {
        if (hire_wing_check(w, reg, nation, base_tile, row) != corp_command_result::applied)
            continue;
        const air_class c = air_roster_table()[row].cls;
        double value = 0.0;
        switch (c)
        {
            case air_class::fighter:    value = hostile_air ? 3.0 : 1.0; break;
            case air_class::multirole:  value = 2.0; break;
            case air_class::bomber:     value = in_reach(c) ? 1.5 : 0.0; break;
            case air_class::helicopter: value = in_reach(c) ? 1.0 : 0.0; break;
            case air_class::drone:      value = 1.0; break;
            case air_class::recon:      value = 0.5; break;
        }
        const float price = ap.cls[static_cast<std::size_t>(c)].hire_cost;
        const hire_goods_reading g = read_air_hire_goods(w, reg, nation, row);
        if (value <= 0.0 || price <= 0.0f || !g.goods_ok || budget < price + g.price_bound)
            continue;
        const double score = value / static_cast<double>(price);
        if (score > best)
        {
            best = score;
            best_row = row;
        }
    }
    if (best_row < 0)
        return false;
    corp_command cmd;
    cmd.tick = tick; cmd.corp = nation; cmd.as_nation = nation;
    cmd.verb = corp_verb::hire_wing; cmd.tile = base_tile;
    cmd.unit_type = static_cast<uint16_t>(best_row);
    return apply_corp_command(w, reg, cmd) == corp_command_result::applied;
}

bool rival_hire_ship(world& w, const recipe_registry& reg, entity_id nation, const std::vector<entity_id>& ports, float budget, int tick)
{
    if (!rival_feeds_with(w, reg, nation, reg.military().sea.ship_upkeep_goods)) // BL-1955
        return false;
    const sea_params& sp = reg.military().sea;
    const rival_sea_view view = read_rival_sea(w, nation);
    bool owns_transport = false;
    for (const auto& [sid, s] : w.ships)
        owns_transport |= s.owner == nation && ship_class_of(s) == ship_class::transport;
    bool cargo_in_reach = false;
    for (const uint32_t p : sea_provinces_in_range(w, nation, sp.cls[static_cast<std::size_t>(ship_class::submarine)].range))
        cargo_in_reach |= view.hostile_cargo.count(p) != 0;
    int       best_row  = -1;
    double    best      = 0.0;
    entity_id best_tile = null_entity;
    for (const uint16_t row : available_ship_rows(w, nation)) // ascending
    {
        const ship_class c = ship_roster_table()[row].cls;
        double value = 0.0;
        switch (c)
        {
            case ship_class::destroyer: value = 2.0; break;
            case ship_class::capital:   value = 1.5; break;
            case ship_class::submarine: value = cargo_in_reach ? 1.5 : 0.0; break;
            case ship_class::transport: value = owns_transport ? 0.0 : 1.0; break;
            default: break;
        }
        const float price = sp.cls[static_cast<std::size_t>(c)].hire_cost;
        const hire_goods_reading g = read_ship_hire_goods(w, reg, nation, row);
        if (value <= 0.0 || price <= 0.0f || !g.goods_ok || budget < price + g.price_bound)
            continue;
        entity_id tile = null_entity;
        for (const entity_id port : ports) // ascending: the lowest the door admits
            if (hire_ship_check(w, reg, nation, w.buildings.at(port).tile, row) == corp_command_result::applied)
            {
                tile = w.buildings.at(port).tile;
                break;
            }
        if (tile == null_entity)
            continue;
        const double score = value / static_cast<double>(price);
        if (score > best)
        {
            best = score; best_row = row; best_tile = tile;
        }
    }
    if (best_row < 0)
        return false;
    rival_fit_ship_design(w, reg, nation, ship_roster_table()[static_cast<std::size_t>(best_row)].cls, tick);
    corp_command cmd;
    cmd.tick = tick; cmd.corp = nation; cmd.as_nation = nation;
    cmd.verb = corp_verb::hire_ship; cmd.tile = best_tile;
    cmd.unit_type = static_cast<uint16_t>(best_row);
    return apply_corp_command(w, reg, cmd) == corp_command_result::applied;
}

/// The land hire: the row of best power per credit the base door and the goods admit.
bool rival_hire_land(world& w, const recipe_registry& reg, entity_id nation, entity_id base_tile, float budget, int tick)
{
    const auto& table = unit_roster_table();
    int best = -1;
    double best_score = 0.0;
    for (const roster_row* row : available_rows(w, nation, campaign_roster_band_for(reg.era())))
    {
        const auto idx = static_cast<uint16_t>(row - table.data());
        if (roster_row_obsolete(w, nation, idx) || (row->domains & domain_bit(traversal_domain::land)) == 0
            || hire_unit_check(w, reg, nation, base_tile, idx) != corp_command_result::applied)
            continue;
        const float price = land_row_price(reg, idx);
        const hire_goods_reading g = read_land_hire_goods(w, nation, idx);
        const float all_in = price + g.price_bound;
        if (!g.goods_ok || all_in <= 0.0f || budget < all_in)
            continue;
        {
            unit_component u{}; // BL-1955: the hire at full strength
            u.owner = nation; u.type = idx;
            u.count = row_establishment(idx); u.establishment = u.count;
            if (!rival_feeds_with(w, reg, nation, shq_unit_monthly_draw(w, reg, u)))
                continue;
        }
        const double score = static_cast<double>(std::max(1, static_cast<int>(row->power_mod))) / static_cast<double>(all_in);
        if (score > best_score)
        {
            best_score = score;
            best = idx;
        }
    }
    if (best < 0)
        return false;
    corp_command cmd;
    cmd.tick = tick; cmd.corp = nation; cmd.as_nation = nation;
    cmd.verb = corp_verb::hire_unit; cmd.tile = base_tile; cmd.unit_type = static_cast<uint16_t>(best);
    return apply_corp_command(w, reg, cmd) == corp_command_result::applied;
}

} // namespace

float nation_force_value(const world& w, const recipe_registry& reg, entity_id nation)
{
    float v = 0.0f;
    for (const auto& [uid, u] : w.units)
        if (u.owner == nation && u.count > 0)
            v += land_row_price(reg, u.type);
    for (const muster_order& m : w.musters)
        if (m.owner == nation)
            v += land_row_price(reg, m.unit_type);
    for (const auto& [wid, wg] : w.wings)
        if (wg.owner == nation)
            v += reg.military().air.cls[static_cast<std::size_t>(air_roster_table()[wg.type].cls)].hire_cost;
    for (const auto& [sid, s] : w.ships)
        if (s.owner == nation)
        {
            v += reg.military().sea.cls[static_cast<std::size_t>(ship_class_of(s))].hire_cost;
            for (const auto& [uid, u] : s.aboard)
                v += land_row_price(reg, u.type);
        }
    return v;
}

float nation_force_income(const nation_component& nc)
{
    const auto& returns = nc.returns;
    const int n = std::min<int>(k_force_income_returns, static_cast<int>(returns.size()));
    float sum = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const quarterly_return& q = returns[returns.size() - 1 - static_cast<std::size_t>(i)];
        sum += q.income + q.taxes - q.expenditure - q.maintenance - q.wages;
    }
    return n > 0 ? std::max(0.0f, sum / static_cast<float>(n)) : 0.0f;
}

float nation_running_bill(const nation_component& nc)
{
    const auto& returns = nc.returns;
    const int n = std::min<int>(k_force_income_returns, static_cast<int>(returns.size()));
    float sum = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const quarterly_return& q = returns[returns.size() - 1 - static_cast<std::size_t>(i)];
        sum += q.expenditure + q.maintenance + q.wages;
    }
    return n > 0 ? std::max(0.0f, sum / static_cast<float>(n)) : 0.0f;
}

float nation_surplus(const world& w, entity_id nation, float bill_months)
{
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end())
        return 0.0f;
    const float line = std::max(0.0f, bill_months) * nation_running_bill(nit->second);
    const float s = state_uncommitted_treasury(w, nation) - line;
    return std::isfinite(s) ? std::max(0.0f, s) : 0.0f;
}

force_reading read_nation_force(const world& w, const recipe_registry& reg, entity_id nation,
                                const std::map<entity_id, std::set<entity_id>>& borders)
{
    force_reading r;
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end())
        return r;
    r.income = nation_force_income(nit->second);
    const theatre_cost c = nation_running_by_theatre(w, reg, nation);
    r.running = c.land + c.air + c.sea;
    r.own_value = nation_force_value(w, reg, nation);
    std::set<entity_id> neighbours;
    if (const auto bit = borders.find(nation); bit != borders.end())
        neighbours = bit->second;
    for (const auto& [a, b] : w.corp_hostile_pairs)
    {
        if (a == nation) neighbours.insert(b);
        if (b == nation) neighbours.insert(a);
    }
    float largest = 0.0f;
    for (const entity_id other : neighbours) // the one read of another nation: its total
        if (other != nation && w.nations.find(other) != w.nations.end())
            largest = std::max(largest, nation_force_value(w, reg, other));
    r.threat = largest / std::max(1.0f, r.own_value);
    const float climb = std::clamp((r.threat - 1.0f) / k_force_threat_span, 0.0f, 1.0f);
    r.share = k_force_base_share + (k_force_max_share - k_force_base_share) * climb;
    // BL-1651 (MILITARY.md § Force sizing, "A surplus raises the target"; Ben 2026-11-14):
    // the running cost its own surplus could carry for k_force_surplus_months is added.
    r.surplus = nation_surplus(w, nation, corp_ai_params{}.surplus_bill_months);
    r.target = r.income * r.share + r.surplus / k_force_surplus_months;
    return r;
}

void score_nation_force(world& w, const recipe_registry& reg, entity_id nation, int tick,
                        const std::map<entity_id, std::set<entity_id>>& borders)
{
    if (nation == null_entity || is_seated(w, nation) || w.nations.find(nation) == w.nations.end())
        return;
    const force_reading r = read_nation_force(w, reg, nation, borders);
    if (!(r.target > 0.0f) || r.running >= r.target)
        return; // at or over target it hires nothing and disbands nothing
    // The shortfall sets how much of the uncommitted treasury may arm; the rest builds.
    float budget = (1.0f - r.running / r.target) * state_uncommitted_treasury(w, nation);
    float room   = r.target - r.running;

    // What it has to hire at.
    entity_id airbase = null_entity, base_tile = null_entity, base_id = null_entity;
    if (const std::vector<entity_id>* assets = assets_of(w, nation))
        for (const entity_id bid : *assets)
        {
            const auto bit = w.buildings.find(bid);
            if (bit == w.buildings.end() || bit->second.ticks_remaining > 0 || bit->second.decommissioned)
                continue;
            if (bit->second.type == building_type::airbase && (airbase == null_entity || bid < airbase))
                airbase = bid;
            if (bit->second.type == building_type::military_base && (base_id == null_entity || bid < base_id))
            {
                base_id = bid;
                base_tile = bit->second.tile;
            }
        }
    const std::vector<entity_id> ports = own_standing_ports(w, nation);
    const theatre_parts parts = nation_theatre_parts(w, nation, airbase);
    const theatre_cost held = nation_running_by_theatre(w, reg, nation);

    // A theatre under its part hires first: the largest fraction still unfilled.
    std::array<std::pair<float, int>, 3> order{{
        {parts.land > 0.0f ? held.land / (r.target * parts.land) : 2.0f, 0},
        {parts.air > 0.0f ? held.air / (r.target * parts.air) : 2.0f, 1},
        {parts.sea > 0.0f ? held.sea / (r.target * parts.sea) : 2.0f, 2},
    }};
    std::sort(order.begin(), order.end());
    for (const auto& [filled, theatre] : order)
    {
        if (filled >= 1.0f || budget <= 0.0f || room <= 0.0f)
            continue;
        const float before = state_uncommitted_treasury(w, nation);
        const float running_before = nation_running_by_theatre(w, reg, nation).land
            + nation_running_by_theatre(w, reg, nation).air + nation_running_by_theatre(w, reg, nation).sea;
        bool hired = false;
        if (theatre == 0 && base_tile != null_entity)
            hired = rival_hire_land(w, reg, nation, base_tile, budget, tick);
        else if (theatre == 1 && airbase != null_entity)
            hired = rival_hire_wing(w, reg, nation, airbase, budget, tick);
        else if (theatre == 2 && !ports.empty())
            hired = rival_hire_ship(w, reg, nation, ports, budget, tick);
        if (hired)
        {
            budget -= before - state_uncommitted_treasury(w, nation);
            const theatre_cost now = nation_running_by_theatre(w, reg, nation);
            room -= now.land + now.air + now.sea - running_before;
        }
    }
}

// ---------------------------------------------------------------------------
// BL-1426 — a rival nation builds bunkers on its own ground (AI_OPPONENT.md § 11,
// "Rival nations build bunkers on their own ground", Ben 2026-10-31; MILITARY.md
// § Fortifications). The grant and nothing wider: a bunker on a tile of its OWN
// ground, chosen by scored utility over what it can see - its fronts, its own units,
// the build price - through the build verb the player uses. Never another nation's
// ground (the verb's own-ground gate refuses it, and only its own front spans are
// candidates), never for the player's nation, never a repair or a strike on another
// nation's bunker, and never a line: at most ONE build an evaluation, the best tile
// as the ground stands now. Pure arithmetic on sorted ids; no RNG.
//
//   WHEN. Live play only (not the settle), on a front toward a nation it is hostile
//   to, or that is hostile to it, with fewer than `k_rival_bunker_cap` bunkers of its
//   own built or building, and its uncommitted treasury holding twice the capex.
//   WHERE. Every tile on which its own units stand (men > 0) and the door admits a
//   bunker (`can_place_in_world`: own ground, a road, one site and one bunker to a
//   tile), that is EITHER a tile of such a front's span OR a POST ON A HOSTILE BORDER
//   (Ben, 2026-11-03, NR-1124; MILITARY.md § Fortifications): a tile of its own
//   ground in a province that holds a tile of such a span, so a garrison posted in a
//   border province is a candidate where it stands. Score = its men standing there
//   x 1000 / the tile's capex: the most men covered per credit, ties to the lowest
//   tile id.
// ---------------------------------------------------------------------------

constexpr int k_rival_bunker_cap = 4;

void score_nation_bunkers(world& w, const recipe_registry& reg, entity_id nation, int tick)
{
    // Never the player's nation (AI_OPPONENT.md § 11: "Not admitted: ... or for the player").
    if (nation == null_entity || is_seated(w, nation) || w.nations.find(nation) == w.nations.end())
        return;
    if (tick < k_campaign_settle_ticks || !reg.building_available(building_type::bunker))
        return;

    int owned = 0;
    for (const entity_id bid : w.nations.at(nation).state_assets)
        if (const auto bit = w.buildings.find(bid);
            bit != w.buildings.end() && bit->second.type == building_type::bunker && !bit->second.decommissioned)
            ++owned;
    if (owned >= k_rival_bunker_cap)
        return;

    // Candidate tiles: its own spans toward a hostile neighbour, deduplicated, sorted;
    // and the provinces those spans touch (a post on a hostile border).
    std::vector<entity_id> cands;
    for (const front& f : nation_fronts(w, nation))
        if (f.neighbour != null_entity
            && (is_hostile(w, nation, f.neighbour) || is_hostile(w, f.neighbour, nation)))
            cands.insert(cands.end(), f.span.begin(), f.span.end());
    if (cands.empty())
        return;
    std::sort(cands.begin(), cands.end());
    cands.erase(std::unique(cands.begin(), cands.end()), cands.end());
    std::vector<uint32_t> border_provs;
    for (const entity_id t : cands)
        if (const uint32_t p = w.provinces.province_of(t); p != 0)
            border_provs.push_back(p);
    std::sort(border_provs.begin(), border_provs.end());
    border_provs.erase(std::unique(border_provs.begin(), border_provs.end()), border_provs.end());

    // Its own men standing on each candidate (a sum: walk order cannot reach it): on a
    // span tile, or on its own ground in a border province.
    std::map<entity_id, int64_t> men;
    for (const auto& [uid, u] : w.units)
    {
        if (u.owner != nation || u.count <= 0 || u.position == null_entity)
            continue;
        bool cand = std::binary_search(cands.begin(), cands.end(), u.position);
        if (!cand)
        {
            const auto own = w.tile_to_nation.find(u.position);
            const uint32_t p = w.provinces.province_of(u.position);
            cand = own != w.tile_to_nation.end() && own->second == nation && p != 0
                && std::binary_search(border_provs.begin(), border_provs.end(), p);
        }
        if (cand)
            men[u.position] += static_cast<int>(unit_reference_men_milli(u) / 1000); // BL-1748
    }
    if (men.empty())
        return;

    const float reach_budget = reg.construction().max_logistics_reach;
    entity_id best = null_entity;
    int64_t   best_s = 0;
    float     best_capex = 0.0f;
    for (const auto& [tid, m] : men) // ascending tile id: ties keep the lowest
    {
        const auto tit = w.tiles.find(tid);
        if (tit == w.tiles.end())
            continue;
        body_reach_field(w, tit->second.body);
        if (!placement_rules::can_place_in_world(w, tid, building_type::bunker,
                                                 resource_type::iron_ore, reach_budget, nation))
            continue;
        const float capex = construction_capex(w, reg, tid, building_type::bunker, resource_type::iron_ore);
        const int64_t s = m * 1000 / std::max<int64_t>(1, static_cast<int64_t>(std::lround(capex)));
        if (best == null_entity || s > best_s)
        {
            best = tid;
            best_s = s;
            best_capex = capex;
        }
    }
    if (best == null_entity || state_uncommitted_treasury(w, nation) < 2.0f * best_capex)
        return;
    corp_command cmd;
    cmd.tick = tick; cmd.corp = nation; cmd.as_nation = nation;
    cmd.verb = corp_verb::build; cmd.tile = best; cmd.type = building_type::bunker;
    (void)apply_corp_command(w, reg, cmd);
}

// ---------------------------------------------------------------------------
// BL-1776 — a rival nation promotes its own centres (AI_OPPONENT.md § 11, "Rival
// nations promote their centres", Ben 2026-11-25; POPULATION.md § Promotion is a
// build). The grant and nothing wider: a Centre Works on its OWN ground, through the
// build verb the player uses, paid from its treasury, scored as a building is. Never
// for the player's nation, never on another nation's centre, and never a line: one
// promotion in flight at a time, at most one build an evaluation. Pure integer
// arithmetic on sorted ids; no RNG.
//
//   PROMOTE first. Every centre on its own ground whose tile admits the works (the
//   door's own gate: the next tier's headcount reached, a road, one site to a tile).
//   Score = heads x 1000 / capex - the most people raised per credit - ties to the
//   lowest tile id.
//   FOUND otherwise. The province whose centre has the most heads to spare past a
//   village's seed; in it, the own-ground tile the door admits with the best
//   habitability, ties to the lowest tile id.
//   PAY. Its uncommitted treasury holds twice the capex, the bunker's margin.
// ---------------------------------------------------------------------------

void score_nation_promotion(world& w, const recipe_registry& reg, entity_id nation, int tick)
{
    if (nation == null_entity || is_seated(w, nation) || w.nations.find(nation) == w.nations.end())
        return;
    if (!reg.building_available(building_type::centre_works))
        return;
    for (const entity_id bid : w.nations.at(nation).state_assets)
        if (const auto bit = w.buildings.find(bid);
            bit != w.buildings.end() && bit->second.type == building_type::centre_works)
            return; // one in flight at a time
    const auto own = [&](entity_id tile) {
        const auto it = w.tile_to_nation.find(tile);
        return it != w.tile_to_nation.end() && it->second == nation;
    };
    const float reach_budget = reg.construction().max_logistics_reach;
    const auto admits = [&](entity_id tile) {
        const auto tit = w.tiles.find(tile);
        if (tit == w.tiles.end())
            return false;
        body_reach_field(w, tit->second.body);
        return static_cast<bool>(placement_rules::can_place_in_world(
            w, tile, building_type::centre_works, resource_type::iron_ore, reach_budget, nation));
    };

    // PROMOTE: its own centres' tiles, ascending.
    std::vector<std::pair<entity_id, entity_id>> centres; // (tile, centre)
    for (const auto& [cid, ctile] : w.population_centre_tile)
        if (own(ctile))
            centres.push_back({ctile, cid});
    std::sort(centres.begin(), centres.end());
    entity_id best = null_entity;
    int64_t   best_s = 0;
    float     best_capex = 0.0f;
    for (const auto& [tile, cid] : centres)
    {
        if (placement_rules::promotion_tier_at(w, tile) < 2 || !admits(tile))
            continue;
        const auto pit = w.population_centres.find(cid);
        if (pit == w.population_centres.end())
            continue;
        const float capex = construction_capex(w, reg, tile, building_type::centre_works, resource_type::iron_ore);
        const int64_t s = static_cast<int64_t>(pit->second.population) * 1000
                        / std::max<int64_t>(1, static_cast<int64_t>(std::lround(capex)));
        if (best == null_entity || s > best_s)
        {
            best = tile;
            best_s = s;
            best_capex = capex;
        }
    }

    // FOUND: the province whose centre has the most to spare.
    if (best == null_entity)
    {
        const province* seed_prov = nullptr;
        int64_t spare_best = 0;
        for (const province& pr : w.provinces.provinces) // ascending id: ties keep the lowest
        {
            const entity_id anchor = province_anchor_tile(w, pr);
            if (anchor == null_entity || !own(anchor))
                continue;
            const entity_id c = placement_rules::live_centre_on_tile(w, anchor);
            if (c == null_entity)
                continue;
            const int64_t spare = static_cast<int64_t>(w.population_centres.at(c).population)
                                - placement_rules::village_seed_threshold(w.population_centres.at(c).scale);
            if (spare >= 0 && (seed_prov == nullptr || spare > spare_best))
            {
                seed_prov = &pr;
                spare_best = spare;
            }
        }
        if (seed_prov != nullptr)
        {
            float best_hab = -1.0f;
            for (const entity_id tile : seed_prov->tiles) // ascending: ties keep the lowest
            {
                if (!own(tile) || placement_rules::promotion_tier_at(w, tile) != 1)
                    continue;
                const auto tit = w.tiles.find(tile);
                if (tit == w.tiles.end() || !(tit->second.habitability > best_hab) || !admits(tile))
                    continue;
                best = tile;
                best_hab = tit->second.habitability;
            }
            if (best != null_entity)
                best_capex = construction_capex(w, reg, best, building_type::centre_works, resource_type::iron_ore);
        }
    }
    if (best == null_entity || state_uncommitted_treasury(w, nation) < 2.0f * best_capex)
        return;
    corp_command cmd;
    cmd.tick = tick; cmd.corp = nation; cmd.as_nation = nation;
    cmd.verb = corp_verb::build; cmd.tile = best; cmd.type = building_type::centre_works;
    (void)apply_corp_command(w, reg, cmd);
}

// ---------------------------------------------------------------------------
// BL-1615 — a rival nation lays its own space groundwork (AI_OPPONENT.md § 11,
// "Rival nations go to space as the player does", Ben 2026-11-10, which names
// astronaut training among the verbs; "Every AI nation builds its own economy",
// Ben 2026-10-23, which admits the build verb on its own ground; SPACE_ASSETS.md
// § Launching, § Astronauts). The grant and nothing wider: the two ground buildings
// a launch and a crew need, on its own ground on its home body, through the build
// verb the player uses, paid from its treasury. Never for the player's nation,
// never on another nation's ground, at most ONE build an evaluation, live play only.
//
//   PAD. Once it holds Rocketry (`space_keys::dispatch`) and has no Launchpad of its
//   own on its home body (built or building - any not decommissioned).
//   ROCKET WORKS (BL-1927; "Rivals trade and settle by rocket", Ben 2026-12-15). Once its
//   running pad on its home body has room for rockets, it owns no Rocket Works, and none -
//   anybody's, running or building - stands in that pad's market. The general build scorer
//   asks a positive net, which a works need not show (TRADE.md § The rocket is a good); the
//   step stands here, with the pad it feeds.
//   Where: in the pad's market. Its score is the rockets the pad has room for.
//   CENTRE. Once it holds `space_keys::astronaut_training`, has a COMPLETED pad of its
//   own on its home body, and no Astronaut Training Centre of its own.
//   ORDER. As listed; a want it cannot site or pay for gives way to the next.
//   WHERE. Its own tiles on the home body that the door admits (`can_place_in_world`
//   with the type's placement gate), nearest its capital - where its market, its
//   roads and its labour are thickest. Ties to the lowest tile id.
//   WHEN PAID. Its uncommitted treasury holds twice the capex (the airbase's rule).
// Pure arithmetic on sorted ids; no RNG.
// ---------------------------------------------------------------------------

namespace {

/// The tile on @p nation's own ground on @p body nearest its capital that the door
/// admits for @p type, or null. Squared grid distance (as the airbase's); ties keep
/// the lowest tile id. @p recipe: a processor's. @p market: only tiles it clears, when named.
entity_id nearest_own_site(world& w, const recipe_registry& reg, entity_id nation,
                           entity_id body, building_type type, uint16_t recipe = no_recipe,
                           entity_id market = null_entity)
{
    const nation_component& nc = w.nations.at(nation);
    const auto cit = w.tiles.find(nc.capital_tile);
    std::vector<std::pair<long long, entity_id>> order;
    for (const entity_id tid : nc.tiles)
    {
        const auto tit = w.tiles.find(tid);
        if (tit == w.tiles.end() || tit->second.body != body)
            continue;
        long long d = 0;
        if (cit != w.tiles.end() && cit->second.body == body)
        {
            const long long dx = tit->second.grid_x - cit->second.grid_x;
            const long long dy = tit->second.grid_y - cit->second.grid_y;
            d = dx * dx + dy * dy;
        }
        order.emplace_back(d, tid);
    }
    std::sort(order.begin(), order.end());
    order.erase(std::unique(order.begin(), order.end()), order.end());
    if (order.empty())
        return null_entity;
    body_reach_field(w, body);
    const float reach_budget = reg.construction().max_logistics_reach;
    const placement_gate gate = reg.placement_gate_for(type, recipe);
    for (const auto& [d, tid] : order)
        if ((market == null_entity || market_for_tile(w, tid) == market)
            && placement_rules::can_place_in_world(w, tid, type, resource_type::iron_ore,
                                                reach_budget, nation, gate))
            return tid;
    return null_entity;
}

/// Is @p b a Rocket Works, built or building?
bool is_rocket_works(const recipe_registry& reg, const building_component& b)
{
    const recipe* rc = b.type == building_type::processing_facility ? reg.get_recipe(b.recipe) : nullptr;
    return rc != nullptr && rc->outputs[static_cast<std::size_t>(resource_type::rockets)] > 0.0f;
}

/// The Rocket Works' recipe, the lowest id that makes rockets, or `no_recipe`.
uint16_t rocket_works_recipe(const recipe_registry& reg)
{
    for (std::size_t i = 0; i < reg.recipe_count() && i < no_recipe; ++i)
        if (const recipe* rc = reg.get_recipe(static_cast<uint16_t>(i));
            rc != nullptr && rc->outputs[static_cast<std::size_t>(resource_type::rockets)] > 0.0f)
            return static_cast<uint16_t>(i);
    return no_recipe;
}

/// BL-1927: the market of @p nation's running pad on @p home when that pad has room for
/// rockets and no works supplies it, with the room in @p room; else null. An idled or
/// unfunded works of its own still counts as its own: the dial resumes it.
entity_id unsupplied_pad_market(const world& w, const recipe_registry& reg, entity_id nation, entity_id home,
                                float& room)
{
    const entity_id pad = space_launch_pad_of(w, nation, home);
    if (pad == null_entity)
        return null_entity;
    room = rocket_pad_room(w.buildings.at(pad), reg.rockets());
    const entity_id market = market_for_tile(w, w.buildings.at(pad).tile);
    if (!(room > 0.0f) || market == null_entity)
        return null_entity;
    for (const entity_id bid : w.nations.at(nation).state_assets) // any-of
        if (const auto bit = w.buildings.find(bid); bit != w.buildings.end() && is_rocket_works(reg, bit->second))
            return null_entity;
    for (const auto& [bid, b] : w.buildings) // any-of
        if (is_rocket_works(reg, b) && !b.decommissioned && !b.state_idle && market_for_tile(w, b.tile) == market)
            return null_entity;
    return market;
}

} // namespace

space_ground_pick score_nation_space_ground(world& w, const recipe_registry& reg, entity_id nation, int tick, bool apply)
{
    space_ground_pick pick;
    pick.nation = nation;
    // Never the player's nation (AI_OPPONENT.md § 11: "Not admitted: any space verb
    // for the player's nation"), spectated or not, as run_nation_space_ai.
    if (nation == null_entity || is_seated(w, nation) || w.nations.find(nation) == w.nations.end())
        return pick;
    if (tick < k_campaign_settle_ticks)
        return pick;
    if (!nation_has_mechanic(w, nation, space_keys::dispatch))
    {
        pick.block = space_ground_block::no_rocketry;
        return pick;
    }
    const entity_id home = space_home_body_of(w, nation);
    if (home == null_entity)
    {
        pick.block = space_ground_block::no_home;
        return pick;
    }

    bool any_pad = false, done_pad = false, any_centre = false, any_battery = false;
    {
        std::vector<entity_id> own = w.nations.at(nation).state_assets;
        std::sort(own.begin(), own.end());
        for (const entity_id bid : own)
        {
            const auto bit = w.buildings.find(bid);
            if (bit == w.buildings.end() || bit->second.decommissioned)
                continue;
            const building_component& b = bit->second;
            if (b.type == building_type::astronaut_training_centre)
                any_centre = true;
            if (b.type == building_type::orbital_defence_battery)
            {
                const auto bt = w.tiles.find(b.tile);
                if (bt != w.tiles.end() && bt->second.body == home)
                    any_battery = true;
                continue;
            }
            if (b.type != building_type::launchpad)
                continue;
            const auto tit = w.tiles.find(b.tile);
            if (tit == w.tiles.end() || tit->second.body != home)
                continue;
            any_pad = true;
            if (b.ticks_remaining <= 0)
                done_pad = true;
        }
    }

    // BL-1608 (the same grant: "space combat"; SPACE_FLEETS.md § Bombardment and fire at
    // orbit): a BATTERY first, while an armed unit of a nation hostile to it stands in its
    // home body's low orbit and it has no battery of its own on that body.
    bool orbit_held = false;
    if (!any_battery && nation_has_mechanic(w, nation, space_keys::orbital_defence_battery)
        && reg.building_available(building_type::orbital_defence_battery))
    {
        std::vector<entity_id> others;
        for (const auto& [oid, onc] : w.nations)
            if (oid != nation)
                others.push_back(oid);
        std::sort(others.begin(), others.end());
        for (const entity_id o : others)
            if (space_hostile(w, nation, o)
                && !space_armed_units_at(w, o, orbital_node{home, orbital_node_kind::low_orbit}).empty())
            {
                orbit_held = true;
                break;
            }
    }

    // What it wants now, in order.
    struct want
    {
        building_type type;
        uint16_t      recipe = no_recipe;
        entity_id     market = null_entity;
        float         score  = 0.0f;
    };
    std::vector<want> wants;
    if (orbit_held)
        wants.push_back({building_type::orbital_defence_battery});
    else if (!any_pad && reg.building_available(building_type::launchpad))
        wants.push_back({building_type::launchpad});
    else if (done_pad)
    {
        const uint16_t works = rocket_works_recipe(reg); // BL-1927
        float          room  = 0.0f;
        if (works != no_recipe && reg.building_available(building_type::processing_facility))
            if (const entity_id market = unsupplied_pad_market(w, reg, nation, home, room); market != null_entity)
                wants.push_back({building_type::processing_facility, works, market, room});
        if (!any_centre && nation_has_mechanic(w, nation, space_keys::astronaut_training)
            && reg.building_available(building_type::astronaut_training_centre))
            wants.push_back({building_type::astronaut_training_centre});
    }
    if (wants.empty())
    {
        pick.block = space_ground_block::nothing_wanted;
        return pick;
    }

    space_ground_pick first_wall; // what stops the first want, reported when none is met
    bool walled = false;
    for (const want& x : wants)
    {
        pick.type   = x.type;
        pick.recipe = x.recipe;
        pick.score  = x.score;
        pick.tile   = nearest_own_site(w, reg, nation, home, x.type, x.recipe, x.market);
        pick.cost   = 0.0f;
        pick.block  = space_ground_block::no_site;
        if (pick.tile != null_entity)
        {
            pick.cost  = construction_capex(w, reg, pick.tile, x.type, resource_type::iron_ore, x.recipe);
            pick.block = state_uncommitted_treasury(w, nation) >= 2.0f * pick.cost ? space_ground_block::none
                                                                                  : space_ground_block::treasury;
        }
        if (pick.block == space_ground_block::none)
            break;
        if (!walled)
            first_wall = pick;
        walled = true;
    }
    if (pick.block != space_ground_block::none)
        return first_wall;
    if (!apply) // a preview (the spectate census): the pick, no verb
        return pick;

    corp_command cmd;
    cmd.tick = tick; cmd.corp = nation; cmd.as_nation = nation;
    cmd.verb = corp_verb::build; cmd.tile = pick.tile; cmd.type = pick.type; cmd.recipe = pick.recipe;
    pick.result = apply_corp_command(w, reg, cmd);
    if (pick.result != corp_command_result::applied)
    {
        pick.block = space_ground_block::refused;
        return pick;
    }
    if (pick.recipe != no_recipe)
    {
        // BL-1927: the works is written to the decision log as the general scorer's builds are.
        corp_decision d;
        d.tick          = tick;
        d.corp          = nation;
        d.command       = cmd;
        d.winning_score = pick.score;
        d.reason        = corp_decision_reason::rocket_works;
        w.ai_decisions.push(d);
        decision_trace::record(d);
        world_history_entry e;
        e.timestamp = tick;
        e.topic     = history_topic::decision;
        e.body      = home;
        e.corp      = nation;
        e.event     = narrate_corp_decision(d);
        w.history_log.push_back(std::move(e));
    }
    return pick;
}

float launchpad_saving(const world& w, entity_id nation, const space_ground_pick& pick, const corp_ai_params& p)
{
    if (pick.type != building_type::launchpad || pick.block != space_ground_block::treasury
        || !(pick.cost > 0.0f) || p.launchpad_saving_months <= 0)
        return 0.0f;
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end() || nit->second.returns.empty())
        return 0.0f;
    const std::vector<quarterly_return>& r = nit->second.returns;
    const std::size_t n = std::min<std::size_t>(r.size(), static_cast<std::size_t>(k_econ_ticks_per_year));
    double net = 0.0;
    for (std::size_t i = r.size() - n; i < r.size(); ++i)
        net += r[i].net;
    net /= static_cast<double>(n);
    const float target = 2.0f * pick.cost; // what the build asks to see in hand
    const float short_ = target - state_uncommitted_treasury(w, nation);
    return net > 0.0 && static_cast<double>(short_) <= net * static_cast<double>(p.launchpad_saving_months) ? target : 0.0f;
}

// ---------------------------------------------------------------------------
// BL-1773 — a nation at war lays truck stations behind its armies (AI_OPPONENT.md
// § 11, "AI lays stations to feed its armies at war", Ben 2026-11-28). The grant and
// nothing wider:
//
//   WHO. A non-player nation at war with any nation. Never the player's nation.
//   WHY. Re-ruled by BL-1843 (Ben, 2026-12-06): a FRONT whose land units, standing on
//   ground it HOLDS (its own, or ground it occupies - BL-1772), run a supply bill past
//   `k_war_hub_bill_income_share` of the nation's income. Each such tile scores its
//   units' bill summed.
//   WHAT. Re-ruled (Ben, 2026-12-08, NR-1367): THE CUT, not the pool-era chain. On the
//   route the worst tile's supplies are hauled by (`lp_unit_quote::route`): where rail
//   serves the front, a railway station level at its rail hop's weaker end; and on each
//   road side, the truck depots that raise every one of its least-covered road tiles one
//   level (the weakest link is per side, so a part of a side buys nothing) - every site on
//   ground it holds that the build door admits. Highest-scoring tile first, ties to the
//   lowest tile id; the first tile with a cut to lay is the one taken.
//   HOW FAR. One level of cut an evaluation: the next reads the raised cover from the world.
//   WHEN PAID. The uncommitted treasury holds the set's capex (1x). One decision: priced
//   and laid in the tick it is chosen, in order, the first refusal ending it; nothing carried.
//   BRAKE. No new hub while a depot or station of its own is still being built on that body.
// Pure arithmetic on sorted ids; no RNG.
// ---------------------------------------------------------------------------

/// BL-1843 (Ben, 2026-12-06: "the chain is laid when a front's supply bill passes a share of the
/// nation's income (calibrated)"): the share, of the nation's last monthly return's income, a
/// front's monthly supply bill must pass before the chain is laid. calibrated, BL-1843 - unmeasured
/// against a war census in this lane; read it before trusting it.
constexpr float k_war_hub_bill_income_share = 0.02f;

war_hub_pick score_nation_war_hub(world& w, const recipe_registry& reg, entity_id nation, int tick, bool apply)
{
    war_hub_pick pick;
    pick.nation = nation;
    if (!war_hub_pass_enabled()) // a census switch only (fronts.hpp); the simulation never clears it
        return pick;
    if (nation == null_entity || is_seated(w, nation) || w.nations.find(nation) == w.nations.end())
        return pick;
    if (tick < k_campaign_settle_ticks)
        return pick;
    {
        bool any_war = false;
        std::vector<entity_id> others;
        for (const auto& [oid, onc] : w.nations)
            if (oid != nation)
                others.push_back(oid);
        std::sort(others.begin(), others.end());
        for (const entity_id o : others)
            if (at_war(w, nation, o))
            {
                any_war = true;
                break;
            }
        if (!any_war)
        {
            pick.block = war_hub_block::at_peace;
            return pick;
        }
    }
    if (!reg.building_available(building_type::inland_logistics_hub)
        && !reg.building_available(building_type::railway_station))
    {
        pick.block = war_hub_block::no_site;
        return pick;
    }

    // The bodies with a depot or station of its own still being built: no new hub there.
    std::set<entity_id> building_on;
    for (const entity_id bid : w.nations.at(nation).state_assets)
    {
        const auto bit = w.buildings.find(bid);
        if (bit == w.buildings.end() || bit->second.decommissioned
            || (bit->second.type != building_type::inland_logistics_hub
                && bit->second.type != building_type::railway_station)
            || bit->second.ticks_remaining <= 0)
            continue;
        if (const auto bt = w.tiles.find(bit->second.tile); bt != w.tiles.end())
            building_on.insert(bt->second.body);
    }

    // THE TRIGGER, RE-RULED (Ben, 2026-12-06, sprint 76 form; LOGISTICS.md § A unit pays its
    // haul from the nearest road): with Logistic Points a bill, no front lacks cover, so the
    // chain is laid when A FRONT'S SUPPLY BILL PASSES A SHARE OF THE NATION'S INCOME
    // (`k_war_hub_bill_income_share`). A front's bill: the summed supply bill of its land
    // units standing on ground the nation holds (`lp_quote_unit` x `unit_supply_weight`,
    // the bill pass's own arithmetic, refills aside). Income: the nation's last return.
    // The units that ask are those of the fronts past the share; each tile scores its
    // units' bill summed. A unit past its roads has no haul to cut, so it asks nothing here.
    lp_route_cache bill_routes;
    lp_route_cache_prepare(w, &reg, bill_routes);
    const unit_upkeep_params& upk = reg.military().upkeep;
    const auto& rows = unit_roster_table();
    std::vector<entity_id> ids;
    for (const auto& [uid, u] : w.units)
        if (u.owner == nation && u.count > 0)
            ids.push_back(uid);
    std::sort(ids.begin(), ids.end());
    std::map<entity_id, float> front_bill;                          // front key -> its bill
    std::vector<std::tuple<entity_id, entity_id, float>> billed;     // (front, tile, bill), ascending unit id
    std::map<entity_id, centre_route> route_at;                      // tile -> its lowest-id unit's haul route
    for (const entity_id uid : ids)
    {
        const unit_component& u = w.units.at(uid);
        if (u.type >= rows.size() || (rows[u.type].domains & domain_bit(traversal_domain::land)) == 0)
            continue;
        if (u.front == null_entity)
            continue; // not on a front: the trigger is a front's
        const auto tit = w.tiles.find(u.position);
        if (tit == w.tiles.end() || w.tile_controller(u.position) != nation)
            continue;
        if (building_on.count(tit->second.body) != 0)
            continue;
        const lp_unit_quote uq = lp_quote_unit(w, bill_routes, nation, u.position);
        if (!uq.quote.reachable)
            continue;
        // BL-1868: the bill as charged - each military good hauled from its nearest SHQ.
        const float bill = unit_supplies_haul_bill(w, bill_routes, nation, u.position, unit_supply_goods(u, upk),
                                                   uq.quote.per_weight);
        if (!(bill > 0.0f) || !std::isfinite(bill))
            continue;
        front_bill[u.front] += bill;
        billed.emplace_back(u.front, u.position, bill);
        route_at.emplace(u.position, uq.route);
    }
    float income = 0.0f;
    if (const auto nit = w.nations.find(nation); nit != w.nations.end() && !nit->second.returns.empty())
        income = std::max(0.0f, nit->second.returns.back().income);
    const float threshold = k_war_hub_bill_income_share * income;
    std::map<entity_id, float> short_at;
    for (const auto& [front, tile, bill] : billed)
    {
        if (!(front_bill.at(front) > threshold))
            continue;
        short_at[tile] += bill;
        ++pick.short_units;
    }
    if (short_at.empty())
    {
        pick.block = building_on.empty() ? war_hub_block::fed : war_hub_block::building;
        return pick;
    }
    std::vector<std::pair<float, entity_id>> order; // (-score, tile): highest first, lowest id on a tie
    for (const auto& [tile, s] : short_at)
        order.emplace_back(-s, tile);
    std::sort(order.begin(), order.end());

    // THE CUT (Ben, 2026-12-08, NR-1367): the sites on a tile's haul route, in the order the
    // ruling names - a station level where rail serves the front, then depots on its road
    // tiles, least-covered first. Read under the nation's own view of the cover (an enemy's
    // depot cuts nothing for it, NR-1360).
    const lp_cover_map& cover = lp_owner_view(w, bill_routes, nation).cover;
    const float max_reach = reg.construction().max_logistics_reach;
    const bool depots_ok   = reg.building_available(building_type::inland_logistics_hub);
    const bool stations_ok = reg.building_available(building_type::railway_station);
    const auto admits = [&](entity_id t, building_type type) {
        if (w.tile_controller(t) != nation || placement_rules::tile_has_site_under_construction(w, t))
            return false;
        const auto gate = reg.placement_gate_for(type, corp_command{}.recipe);
        return placement_rules::can_place_in_world(w, t, type, resource_type::iron_ore, max_reach, nation, gate).ok();
    };
    // THE CUT ONE DECISION LAYS on a route: per ROAD SIDE (the road legs between two hub
    // ends - the weakest link is per side), depots enough to raise every one of its
    // least-covered road tiles one level, walking the side from the front's end: the first
    // weakest tile not yet raised takes a depot up to `lp_depot_cover_steps` further along
    // (nearest that far first, then back toward it), the first site the door admits. A side
    // that cannot be raised whole is left as it is - a part of it buys nothing. Where rail
    // serves (the first rail hop), a station level at its end with fewer levels (the front's
    // end on a tie): the hop's cut is its weaker end's.
    const auto levels_at = [&](entity_id t) {
        const auto it = cover.station_levels.find(t);
        return it != cover.station_levels.end() ? it->second : 0;
    };
    const auto cut_on = [&](const centre_route& r) {
        std::vector<std::pair<entity_id, building_type>> out;
        bool asked = false; // the route has a side or a hop to cut
        if (!r.reachable)
            return std::make_pair(out, asked);
        if (stations_ok)
            for (const centre_route_leg& leg : r.legs)
                if (leg.kind == centre_leg_kind::rail)
                {
                    asked = true;
                    const entity_id end = levels_at(leg.hub_to) < levels_at(leg.hub_from) ? leg.hub_to : leg.hub_from;
                    if (end != null_entity && admits(end, building_type::railway_station))
                        out.emplace_back(end, building_type::railway_station);
                    break;
                }
        if (!depots_ok)
            return std::make_pair(out, asked);
        // A side with any off-road step takes factor 1 whatever covers its roads
        // (`lp_quote_route`): no depot buys it anything, so it asks for none.
        std::vector<std::vector<entity_id>> sides(1);
        std::vector<bool> off_side(1, false);
        for (const centre_route_leg& leg : r.legs)
        {
            if (leg.kind == centre_leg_kind::road)
            {
                for (const entity_id t : leg.tiles)
                    if (sides.back().empty() || sides.back().back() != t)
                        sides.back().push_back(t);
            }
            else if (leg.kind == centre_leg_kind::off_road)
                off_side.back() = true;
            else
            {
                sides.emplace_back();
                off_side.push_back(false);
            }
        }
        for (std::size_t si = 0; si < sides.size(); ++si)
        {
            const std::vector<entity_id>& side = sides[si];
            if (side.empty() || off_side[si])
                continue;
            asked = true;
            const auto bonus = [&](entity_id t) {
                const auto it = cover.road_bonus.find(t);
                return it != cover.road_bonus.end() ? it->second : 0.0f;
            };
            float least = bonus(side.front());
            for (const entity_id t : side)
                least = std::min(least, bonus(t));
            std::set<entity_id> raised;
            std::vector<entity_id> spots;
            bool whole = true;
            const int n = static_cast<int>(side.size());
            for (int k = 0; k < n && whole; ++k)
            {
                const entity_id t = side[static_cast<std::size_t>(k)];
                if (bonus(t) != least || raised.count(t) != 0)
                    continue;
                entity_id spot = null_entity;
                std::vector<int> tries;
                for (int d = lp_depot_cover_steps; d >= 0; --d)
                    if (k + d < n) tries.push_back(k + d);
                for (int d = 1; d <= lp_depot_cover_steps; ++d)
                    if (k - d >= 0) tries.push_back(k - d);
                for (const int at : tries)
                {
                    const entity_id cand = side[static_cast<std::size_t>(at)];
                    if (!admits(cand, building_type::inland_logistics_hub))
                        continue;
                    const std::vector<entity_id> reach = lp_depot_cover_tiles(w, cand);
                    if (std::find(reach.begin(), reach.end(), t) == reach.end())
                        continue;
                    spot = cand;
                    raised.insert(reach.begin(), reach.end());
                    break;
                }
                if (spot == null_entity)
                    whole = false;
                else
                    spots.push_back(spot);
            }
            if (whole)
                for (const entity_id t : spots)
                    out.emplace_back(t, building_type::inland_logistics_hub);
        }
        return std::make_pair(out, asked);
    };
    std::vector<std::pair<entity_id, building_type>> lay;
    bool any_site = false;
    for (const auto& [neg, tile] : order)
    {
        const auto rit = route_at.find(tile);
        if (rit == route_at.end())
            continue;
        auto [sites, asked] = cut_on(rit->second);
        any_site = any_site || asked;
        if (sites.empty())
            continue;
        lay = std::move(sites);
        pick.target = tile;
        pick.score  = -neg;
        break;
    }
    if (lay.empty())
    {
        pick.block = any_site ? war_hub_block::door : war_hub_block::no_site;
        return pick;
    }
    pick.planned = static_cast<int>(lay.size());
    pick.hubs    = static_cast<int>(lay.size());
    for (const auto& [t, type] : lay)
        pick.cost += construction_capex(w, reg, t, type, resource_type::iron_ore);
    // 1x (Ben, 2026-11-28): the treasury holds what this tick's hubs cost.
    if (!(state_uncommitted_treasury(w, nation) >= pick.cost))
    {
        pick.block = war_hub_block::treasury;
        return pick;
    }
    if (!apply) // a preview: the pick, no verb
    {
        pick.block = war_hub_block::none;
        return pick;
    }
    // Laid as priced, in order, through the build verb; the first refusal ends it and
    // nothing is carried - a later evaluation reads the cut from the world.
    for (const auto& [t, type] : lay)
    {
        corp_command hc;
        hc.tick = tick; hc.corp = nation; hc.as_nation = nation;
        hc.verb = corp_verb::build; hc.type = type; hc.tile = t;
        if (apply_corp_command(w, reg, hc) != corp_command_result::applied)
            break;
        ++pick.laid;
    }
    pick.block = pick.laid > 0 ? war_hub_block::none : war_hub_block::refused;
    return pick;
}

// ---------------------------------------------------------------------------
// BL-1461 — a rival nation wages war (AI_OPPONENT.md § 11: the stance grant,
// BL-450, covers a rival DECLARING war, goals included (Ben, 2026-10-30); "Rival
// nations wage war whole" grants answering, offering, accepting, refusing and
// imposing peace on the same terms (NR-1100); RELATIONS.md § 1 Who declares, § 7).
// The grant and nothing wider:
//
//   * Only the nation's OWN wars and offers, through the legal verbs the player's
//     Diplomacy ledger issues (declare_war, answer_war, offer_peace, accept_peace,
//     refuse_peace, impose_peace) via apply_corp_command. Never declare_hostile:
//     a bare hostility is not a rival war path.
//   * Never FOR the player's nation (refused outright, as score_nation_air does):
//     "whose wars only the player answers and ends" means a rival never answers or
//     offers FOR the player. It does not make the player immune: a rival at a
//     score of 100 IMPOSES on the player's nation as on any (Ben, 2026-11-03,
//     NR-1119). Under spectate nobody holds the seat, so the pass scores the
//     player's nation like any rival (BL-409's rule; Ben, 2026-11-03, NR-1120).
//   * A refused offer is not repeated while it cools (`peace_offer_cooling`, four
//     ticks; NR-1120): the offer branch skips the war rather than try a verb the
//     world would refuse.
//   * Never a planner: every choice is the next verb, scored on the world as it
//     stands. Nothing models the other side's reply.
//   * Reads only what the nation may read: ITS OWN sentiment row toward a target
//     (Trust, Alarm), the declaration's public price and justifications
//     (`declaration_price`, the preview the player sees), standing force on the
//     shared front's provinces (visible on the map; the reading Alarm's
//     standing-force factor and front_push_target take), the pair's trade streaks
//     (cargo landing in its markets, and its own cargo landing in theirs), its own
//     exhaustion, and the public war score.
//   * NEVER ON ONE THRESHOLD: a declaration needs a MOTIVE (an adverse Trust, an
//     Alarm, or a justification that holds), an EDGE on the shared front, and a
//     summed utility over every term - grievance, alarm, warmth, edge, goals, the
//     price, trade exposure, exhaustion, the wars it already fights - above a bar.
//     Sentiment informs; no sentiment value alone makes a declaration (RELATIONS.md
//     § The invariant).
//   * No war in the settle: run_corp_strategic_step calls this only on a live
//     tick (econ tick >= k_campaign_settle_ticks), and it also refuses while
//     `sentiment_conduct_live` is false (the settle's build gate is up).
// Pure arithmetic on sorted ids; one declaration at most per evaluation, and at
// most one verb per open war.
// ---------------------------------------------------------------------------

std::vector<war_ai_trace_row>*& war_ai_trace_sink()
{
    static std::vector<war_ai_trace_row>* sink = nullptr;
    return sink;
}

namespace {

// Calibration (BL-1461, delegated in band: across the 16 library seeds by econ
// tick 40 at least one war, and no seed with every nation at war).
constexpr float k_war_ai_w_grievance  = 4.0f;  ///< x max(0, -Trust) / limit
constexpr float k_war_ai_w_alarm      = 4.0f;  ///< x max(0, Alarm) / limit
constexpr float k_war_ai_w_warmth     = 6.0f;  ///< x max(0, Trust) / limit (warmth deters)
constexpr float k_war_ai_w_edge       = 0.3f;  ///< x the front edge in [-1, 1]
constexpr float k_war_ai_w_goal       = 0.05f; ///< x goals named (what is to be won)
constexpr float k_war_ai_w_price      = 0.10f; ///< x the price relative to one unjustified goal
constexpr float k_war_ai_w_trade      = 0.20f; ///< x trade exposure in [0, 1]
constexpr float k_war_ai_w_exhaustion = 1.0f;  ///< x own exhaustion / 100
constexpr float k_war_ai_w_open_wars  = 0.40f; ///< x wars it already fights
constexpr float k_war_ai_declare_bar  = 0.32f; ///< the summed utility a declaration must clear
constexpr float k_war_ai_min_edge     = 0.33f; ///< the front edge a declaration needs (2:1), FED strength (Ben, 2026-11-14)
// k_war_ai_min_front_cover and k_war_ai_min_motive: above score_nation_fronts (staging reads them).

/// Peace: a war younger than this is neither offered nor accepted (a declaration
/// is not withdrawn the quarter it is made).
constexpr int   k_war_ai_min_peace_ticks    = 12; // months: a year, the 4 quarters (BL-1642)
constexpr float k_war_ai_peace_w_exhaustion = 0.8f; ///< x own exhaustion / 100
constexpr float k_war_ai_peace_w_losing     = 0.6f; ///< x max(0, -score) / 100
constexpr float k_war_ai_peace_w_duration   = 0.4f; ///< x min(1, ticks at war / truce length)
constexpr float k_war_ai_peace_w_stake      = 0.5f; ///< x provinces gained less lost by the terms
constexpr float k_war_ai_peace_w_winning    = 0.4f; ///< x max(0, score) / 100
constexpr float k_war_ai_peace_bar          = 0.3f; ///< accept / offer when the sum clears it
constexpr int   k_war_ai_demand_score       = 25;   ///< an offer asks for held goals from this score

/// One shared border, read from the nation's side.
struct war_pair_front
{
    /// Standing strength on the front's provinces, each side's technology included (Ben,
    /// 2026-12-29: strength is public; AI_OPPONENT.md § 11).
    int64_t mine = 0, theirs = 0;
    /// Ben, 2026-11-14 (MILITARY.md § Force sizing, "A war is declared only on a supplied
    /// front"): the declarer's strength in the front zone that stands on its OWN network's
    /// cover at or past break-even - a unit that would not starve where it stands.
    int64_t mine_fed = 0;
    int     front_tiles = 0;           ///< its own front span toward this neighbour, in tiles
    int     fed_on_front = 0;          ///< its own fed units standing on those tiles
    std::vector<uint32_t> their_provs; ///< the target's provinces on the front, ranked as goals
};

/// The land provinces on the spans of @p fronts toward @p neighbour, politically
/// owned by @p owner: ascending id.
std::vector<uint32_t> span_provinces(const world& w, const std::vector<front>& fronts,
                                     entity_id neighbour, entity_id owner)
{
    std::set<uint32_t> s;
    for (const front& f : fronts)
        if (f.neighbour == neighbour)
            for (const entity_id t : f.span)
                if (const uint32_t p = w.provinces.province_of(t); p != 0)
                    s.insert(p);
    std::vector<uint32_t> out;
    for (const uint32_t p : s)
        if (province_kind_of(w, p) == province_kind::land && province_owner(w, p) == owner)
            out.push_back(p);
    return out;
}

/// Rank provinces as goals: the most tiles first, ties to the lower id.
void rank_goal_provinces(const world& w, std::vector<uint32_t>& provs)
{
    std::sort(provs.begin(), provs.end(), [&w](uint32_t a, uint32_t b) {
        const province* pa = w.provinces.find(a);
        const province* pb = w.provinces.find(b);
        const std::size_t na = pa ? pa->tiles.size() : 0, nb = pb ? pb->tiles.size() : 0;
        return na != nb ? na > nb : a < b;
    });
}

/// Every shared border of @p nation, keyed by neighbour (ascending).
std::map<entity_id, war_pair_front> war_pair_fronts(world& w, const recipe_registry& reg, entity_id nation)
{
    std::map<entity_id, war_pair_front> out;
    const std::vector<front> mine = nation_fronts(w, nation); // a copy: the next call may re-anchor
    for (const front& f : mine)
        out[f.neighbour];
    std::map<entity_id, std::set<uint32_t>> zone; // neighbour -> both sides' front provinces
    for (auto& [nb, pf] : out)
    {
        const std::vector<front> theirs = nation_fronts(w, nb);
        pf.their_provs = span_provinces(w, theirs, nation, nb);
        rank_goal_provinces(w, pf.their_provs);
        std::set<uint32_t>& z = zone[nb];
        for (const uint32_t p : pf.their_provs) z.insert(p);
        for (const uint32_t p : span_provinces(w, mine, nb, nation)) z.insert(p);
    }
    if (out.empty())
        return out;
    // Standing strength per (province, owner): integer sums, so the unordered
    // unit walk cannot reach the result.
    std::map<std::pair<uint32_t, entity_id>, int64_t> force;
    std::map<uint32_t, int64_t> fed_force; // the declarer's own fed strength, per province
    std::map<entity_id, int> fed_at;       // the declarer's own fed units, per tile
    unit_draw_memo memo; // its OWN network's cover; the network does not move inside the pass
    public_strength_memo strength; // each owner's technology, folded once
    const carried_supply_params& sup = reg.military().supplies;
    for (const auto& [uid, u] : w.units)
        if (u.count > 0 && u.position != null_entity)
            if (const uint32_t p = w.provinces.province_of(u.position); p != 0)
            {
                const int64_t st = strength.of(w, u);
                force[{ p, u.owner }] += st;
                if (u.owner == nation
                    && carried_hunger_price_permille(sup, 1000, std::min(unit_tile_cover_permille(w, memo, nation, u.position),
                                                                         u.food_bought_permille)) == 0) // BL-1678
                {
                    fed_force[p] += st;
                    ++fed_at[u.position];
                }
            }
    for (auto& [nb, pf] : out)
        for (const uint32_t p : zone[nb])
        {
            if (const auto it = force.find({ p, nation }); it != force.end()) pf.mine += it->second;
            if (const auto it = force.find({ p, nb }); it != force.end()) pf.theirs += it->second;
            if (const auto it = fed_force.find(p); it != fed_force.end()) pf.mine_fed += it->second;
        }
    for (const front& f : mine)
    {
        war_pair_front& pf = out[f.neighbour];
        pf.front_tiles += static_cast<int>(f.span.size());
        for (const entity_id t : f.span)
            if (const auto it = fed_at.find(t); it != fed_at.end()) pf.fed_on_front += it->second;
    }
    return out;
}

/// The front edge in [-1, 1]: (mine - theirs) / (mine + theirs); 0 when neither stands there.
float front_edge(const war_pair_front& pf)
{
    const int64_t sum = pf.mine + pf.theirs;
    return sum > 0 ? static_cast<float>(static_cast<double>(pf.mine - pf.theirs) / static_cast<double>(sum))
                   : 0.0f;
}

/// Trade exposure in [0, 1]: half for live trade landing in each direction.
float trade_exposure(const world& w, entity_id nation, entity_id other)
{
    const auto live = [&w](entity_id shipper, entity_id receiver) {
        const auto it = w.sentiment_trade_streaks.find({ shipper, receiver });
        return it != w.sentiment_trade_streaks.end() && (it->second.traded > 0 || it->second.armed);
    };
    return 0.5f * (live(other, nation) ? 1.0f : 0.0f) + 0.5f * (live(nation, other) ? 1.0f : 0.0f);
}

/// A nation's land provinces (ascending), for an answer with no shared front.
std::vector<uint32_t> owned_land_provinces(const world& w, entity_id nation)
{
    std::vector<uint32_t> out;
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end())
        return out;
    std::set<uint32_t> touched;
    for (const entity_id t : nit->second.tiles)
        if (const uint32_t p = w.provinces.province_of(t); p != 0)
            touched.insert(p);
    for (const uint32_t p : touched)
        if (province_kind_of(w, p) == province_kind::land && province_owner(w, p) == nation)
            out.push_back(p);
    return out;
}

corp_command war_cmd(entity_id nation, int tick, corp_verb v, entity_id other,
                     const std::vector<uint32_t>& provs, uint32_t order = 0)
{
    corp_command cmd;
    cmd.tick = tick; cmd.corp = nation; cmd.as_nation = nation;
    cmd.verb = v; cmd.counterparty = other; cmd.order = order;
    for (std::size_t i = 0; i < provs.size() && i < k_war_goals_max; ++i)
        cmd.air_provinces[i] = provs[i];
    return cmd;
}

void war_trace(int tick, entity_id nation, entity_id target, war_ai_choice c, float u,
               float g, float a, float s, float p, float x, int goals, bool applied)
{
    if (std::vector<war_ai_trace_row>* sink = war_ai_trace_sink())
        sink->push_back(war_ai_trace_row{ tick, nation, target, c, u, g, a, s, p, x, goals, applied });
}

/// The goals @p gainer holds that are still the loser's - a cession's candidates,
/// ascending - trimmed from the back until the terms are legal. Empty when none is.
std::vector<uint32_t> legal_cession(const world& w, const war_record& war, entity_id gainer)
{
    const entity_id loser = gainer == war.declarer ? war.defender : war.declarer;
    const std::vector<uint32_t>& goals = gainer == war.declarer ? war.declarer_goals : war.defender_goals;
    std::vector<uint32_t> held;
    for (const uint32_t g : goals) // ascending
        if (province_holder_for(w, g) == gainer && province_owner(w, g) == loser)
            held.push_back(g);
    while (!held.empty())
    {
        peace_terms t;
        t.kind = peace_kind::cession; t.gainer = gainer; t.provinces = held;
        if (check_peace_terms(w, war, t) == war_result::applied)
            return held;
        held.pop_back();
    }
    return held;
}

// ---- BL-1706 (wars draw in allies; AI_OPPONENT.md § 11, "Rival nations join wars", Ben
// 2026-11-19; RELATIONS.md § Joining a war, § Capitulation) ---------------------------
// The grant and nothing wider: ask to join an open war on a side (a declaration's motive
// against a member across, or the defender's friend); as a side's LEADER accept or refuse
// a request on its side; as a JOINER make a separate peace with the other side's leader.
// Capitulation is the war-whole grant's ("the threshold is the war scorer's calibration",
// RELATIONS.md § Capitulation). Never for the player's nation; never both sides (the
// world refuses it); never a war planned beyond the next verb.

/// A FRIEND'S DEFENCE (RELATIONS.md § Who asks: "A friend of a war's defender may ask to
/// join the defender's side"). "Friend" is the STANCE - an accepted friendship
/// (`are_friends`), the same reading the *a friend attacked* justification takes - never a
/// sentiment band. The weight stands in the join utility where a declaration's grievance
/// and alarm stand, so a friend joins only when the sum - less the price, trade with the
/// declarer, its own exhaustion and the wars it already fights - clears the declaration's
/// own bar. First cut (in band, BL-1706): one open war already (0.40) or full exhaustion
/// (1.0) keeps a friend out; a fresh, unengaged friend joins.
constexpr float k_war_ai_join_w_friend = 0.6f;

/// A LEADER ANSWERS (BL-1706): it REFUSES a nation asking to join its side when its own
/// Trust toward the asker is at or below -this x limit, and ACCEPTS otherwise. 0.10 is the
/// figure the wary band's near edge carries (`band_edge_near`), held here as the scorer's
/// own number because `band_of` is presentation only: a leader does not take into its war
/// a nation it already distrusts. A request that no longer holds is left for the quarter's
/// sweep to lapse, not refused (a refusal would start the asker's twelve-tick cooldown).
constexpr float k_war_ai_join_refuse_trust = 0.10f;

/// CAPITULATION (RELATIONS.md § Capitulation: "when its war is going badly and its last
/// offer was refused"): its side's score at or below -this AND its last peace offer to the
/// other side's leader refused within the cooldown (`peace_offer_cooling`). 50 is
/// 2 x k_war_ai_demand_score - the score at which the offer branch already offers to cede
/// its own held ground; refused even that, it gives up the goals instead.
constexpr int k_war_ai_capitulate_score = 2 * k_war_ai_demand_score;

/// True iff @p nation is a member of any open war (a leader or a joiner).
bool in_any_war(const world& w, entity_id nation)
{
    for (const auto& [key, war] : w.wars)
        if (war_side(war, nation) >= 0)
            return true;
    return false;
}

/// The accept sum the leaders' peace reads (score_nation_war § 1), shared by a separate
/// peace: exhaustion, a war going badly and its length for, the stake and a war going
/// well against. -1 under k_war_ai_min_peace_ticks.
float peace_accept_sum(float exhaustion, int mine, int dur, float stake)
{
    if (dur < k_war_ai_min_peace_ticks)
        return -1.0f;
    const float losing  = static_cast<float>(std::max(0, -mine)) / 100.0f;
    const float winning = static_cast<float>(std::max(0, mine)) / 100.0f;
    const float lasted  = std::min(1.0f, static_cast<float>(std::max(0, dur)) / static_cast<float>(k_war_truce_ticks));
    return k_war_ai_peace_w_exhaustion * exhaustion + k_war_ai_peace_w_losing * losing
         + k_war_ai_peace_w_duration * lasted + k_war_ai_peace_w_stake * stake
         - k_war_ai_peace_w_winning * winning;
}

/// @p nation's side's score in the war (positive in its side's favour).
int side_score(const world& w, const war_record& war, entity_id nation)
{
    const int s = war_score(w, war);
    return war_side(war, nation) == 0 ? s : -s;
}

} // namespace

void score_nation_declarations_day(world& w, const recipe_registry& reg)
{
    const int tick = w.current_econ_tick;
    if (tick < k_campaign_settle_ticks || !sentiment_conduct_live(w))
        return;
    std::vector<entity_id> ids;
    ids.reserve(w.nations.size());
    for (const auto& [n, nc] : w.nations)
        ids.push_back(n);
    std::sort(ids.begin(), ids.end());
    for (const entity_id n : ids)
        score_nation_war(w, reg, n, tick, /*spectating=*/false, /*own_wars=*/false);
}

std::vector<war_front_reading> read_war_fronts(world& w, const recipe_registry& reg, entity_id nation)
{
    std::vector<war_front_reading> out;
    std::map<entity_id, int> fed_tiles; // neighbour -> its own front tiles a unit would stand fed on
    {
        unit_draw_memo memo;
        const carried_supply_params& sup = reg.military().supplies;
        const std::vector<front> mine = nation_fronts(w, nation);
        for (const front& f : mine)
            for (const entity_id t : f.span)
                if (carried_hunger_price_permille(sup, 1000, unit_tile_cover_permille(w, memo, nation, t)) == 0)
                    ++fed_tiles[f.neighbour];
    }
    for (const auto& [nb, pf] : war_pair_fronts(w, reg, nation)) // ascending neighbour
    {
        war_front_reading r;
        r.neighbour = nb;
        r.front_tiles = pf.front_tiles;
        r.fed_on_front = pf.fed_on_front;
        r.fed_tiles = fed_tiles[nb];
        r.edge_all = front_edge(pf);
        war_pair_front fed = pf;
        fed.mine = pf.mine_fed;
        r.edge_fed = front_edge(fed);
        out.push_back(r);
    }
    return out;
}

void score_nation_war(world& w, const recipe_registry& reg, entity_id nation, int tick, bool spectating,
                      bool own_wars)
{
    // Never the player's nation (AI_OPPONENT.md § 11: "Not admitted: ... acting for
    // the player's nation"), never an unknown one, never in the settle. Under
    // spectate there is no seat to protect (BL-409; NR-1120), so no nation is the
    // player's here.
    const bool seated = !spectating && is_seated(w, nation); // BL-1899: any seat
    if (nation == null_entity || seated || w.nations.find(nation) == w.nations.end()
        || w.nations.at(nation).ended) // BL-1562: an ended nation scores nothing
        return;
    if (!sentiment_conduct_live(w))
        return;
    const sentiment_params& sp = reg.sentiment();
    const float limit = sp.limit > 0.0f ? sp.limit : 100.0f;

    std::map<entity_id, war_pair_front> fronts; // built on first use
    bool fronts_built = false;
    const auto pair_fronts = [&]() -> const std::map<entity_id, war_pair_front>& {
        if (!fronts_built) { fronts = war_pair_fronts(w, reg, nation); fronts_built = true; }
        return fronts;
    };
    const float exhaustion = nation_war_exhaustion(w, nation) / 100.0f;

    // ---- 1a. REQUESTS TO JOIN ITS SIDE (BL-1706): a leader accepts or refuses -----
    // Rule (k_war_ai_join_refuse_trust): refuse a nation it distrusts - its own Trust
    // toward the asker at or below the wary edge - and accept any other. One verb per
    // request, in (war key, asker) order. A request that no longer holds is skipped.
    if (own_wars)
    {
        std::vector<std::pair<war_join_key_t, join_request>> asks;
        for (const auto& [jk, req] : w.join_requests) // ascending (war key, asker)
            if (const auto wit = w.wars.find(jk.first);
                wit != w.wars.end() && war_leader(wit->second, req.side) == nation)
                asks.emplace_back(jk, req);
        for (const auto& [jk, req] : asks)
        {
            const entity_id asker = jk.second;
            if (w.join_requests.count(jk) == 0 || w.wars.count(jk.first) == 0)
                continue;
            if (check_join(w, jk.first, asker, req.side, req.goals, /*allow_pending=*/true) != war_result::applied)
                continue; // lapsing: the quarter's sweep removes it
            const float trust = sentiment_toward(w.sentiment, nation, asker).trust / limit; // its OWN row
            const bool accept = trust > -k_war_ai_join_refuse_trust;
            const corp_command cmd = war_cmd(nation, tick, accept ? corp_verb::accept_join : corp_verb::refuse_join,
                                             asker, {});
            const bool ok = apply_corp_command(w, reg, cmd) == corp_command_result::applied;
            war_trace(tick, nation, asker, accept ? war_ai_choice::accept_join : war_ai_choice::refuse_join,
                      trust, 0, 0, 0, 0, 0, static_cast<int>(req.goals.size()), ok);
        }
    }

    // ---- 1. ITS OWN OPEN WARS: answer, impose, accept or refuse, offer ---------
    std::vector<std::pair<entity_id, entity_id>> keys;
    for (const auto& [key, war] : w.wars) // ascending
        if (war.declarer == nation || war.defender == nation)
            keys.push_back(key);
    if (!own_wars)
        keys.clear(); // the daily check: step 2 alone (the open-war count below still reads w.wars)
    for (const auto& key : keys)
    {
        const auto wit = w.wars.find(key);
        if (wit == w.wars.end())
            continue;
        const war_record war = wit->second; // a copy: the verbs below may close it
        const bool is_declarer = war.declarer == nation;
        const entity_id other = is_declarer ? war.defender : war.declarer;

        // ANSWER: free, and it names goals, so a defender always answers.
        if (!is_declarer && !war.answered)
        {
            std::vector<uint32_t> goals;
            float s = 0.0f;
            const auto& pf = pair_fronts();
            if (const auto it = pf.find(other); it != pf.end() && !it->second.their_provs.empty())
            {
                s = front_edge(it->second);
                goals = it->second.their_provs;
                const std::size_t k = 1 + (s > 0.0f ? 1 : 0) + (s > 0.5f ? 1 : 0);
                if (goals.size() > k) goals.resize(k);
            }
            else
            {
                // No shared front: the declarer's capital province, else its first.
                const auto dn = w.nations.find(other);
                const uint32_t cp = dn != w.nations.end() && dn->second.capital_tile != null_entity
                                        ? w.provinces.province_of(dn->second.capital_tile) : 0u;
                if (cp != 0 && province_kind_of(w, cp) == province_kind::land && province_owner(w, cp) == other)
                    goals.push_back(cp);
                else if (const std::vector<uint32_t> own = owned_land_provinces(w, other); !own.empty())
                    goals.push_back(own.front());
            }
            if (goals.empty())
                continue;
            const corp_command cmd = war_cmd(nation, tick, corp_verb::answer_war, other, goals);
            const bool ok = apply_corp_command(w, reg, cmd) == corp_command_result::applied;
            war_trace(tick, nation, other, war_ai_choice::answer, 0.0f, 0, 0, s, 0, 0,
                      static_cast<int>(goals.size()), ok);
            continue; // one verb per war
        }

        const int score = war_score(w, war);
        const int mine  = is_declarer ? score : -score; // in this nation's favour
        const int dur   = tick - war.opened_tick;
        const float losing  = static_cast<float>(std::max(0, -mine)) / 100.0f;
        const float winning = static_cast<float>(std::max(0, mine)) / 100.0f;
        const float lasted  = std::min(1.0f, static_cast<float>(std::max(0, dur))
                                              / static_cast<float>(k_war_truce_ticks));

        // IMPOSE at 100 - on any nation, the player's included (Ben, 2026-11-03, NR-1119).
        if (mine >= 100)
        {
            const std::vector<uint32_t> held = legal_cession(w, war, nation);
            const corp_command cmd = war_cmd(nation, tick, corp_verb::impose_peace, other, held,
                                             held.empty() ? 0u : 1u);
            const bool ok = apply_corp_command(w, reg, cmd) == corp_command_result::applied;
            war_trace(tick, nation, other, war_ai_choice::impose, static_cast<float>(mine), 0, 0, 0, 0, 0,
                      static_cast<int>(held.size()), ok);
            continue;
        }

        // A PENDING OFFER from the other side: accept or refuse.
        const auto oit = w.peace_offers.find(key);
        if (oit != w.peace_offers.end() && oit->second.offerer == other)
        {
            const peace_terms t = oit->second.terms;
            // STALE TERMS ARE REFUSED FIRST. accept_peace re-validates and refuses
            // terms that no longer hold (a ceded goal re-taken, a holder moved), but
            // it leaves the offer standing - and the offerer skips a war while its own
            // offer stands - so a stale offer would freeze the war until someone
            // reached 100. Refusing clears it, and either side may offer again.
            if (check_peace_terms(w, war, t) != war_result::applied)
            {
                const corp_command cmd = war_cmd(nation, tick, corp_verb::refuse_peace, other, {});
                const bool ok = apply_corp_command(w, reg, cmd) == corp_command_result::applied;
                war_trace(tick, nation, other, war_ai_choice::refuse, 0.0f, 0, 0, 0, 0, 0,
                          static_cast<int>(t.provinces.size()), ok);
                continue;
            }
            float stake = 0.0f;
            if (t.kind == peace_kind::cession)
                stake = (t.gainer == nation ? 1.0f : -1.0f) * static_cast<float>(t.provinces.size());
            const float a = dur < k_war_ai_min_peace_ticks ? -1.0f
                : k_war_ai_peace_w_exhaustion * exhaustion + k_war_ai_peace_w_losing * losing
                + k_war_ai_peace_w_duration * lasted + k_war_ai_peace_w_stake * stake
                - k_war_ai_peace_w_winning * winning;
            const bool accept = a > k_war_ai_peace_bar;
            const corp_command cmd = war_cmd(nation, tick,
                                             accept ? corp_verb::accept_peace : corp_verb::refuse_peace,
                                             other, {});
            const bool ok = apply_corp_command(w, reg, cmd) == corp_command_result::applied;
            war_trace(tick, nation, other, accept ? war_ai_choice::accept : war_ai_choice::refuse, a,
                      stake, 0, 0, 0, 0, static_cast<int>(t.provinces.size()), ok);
            continue;
        }
        if (oit != w.peace_offers.end())
            continue; // its own offer stands; the other side answers it

        // CAPITULATE (BL-1706; RELATIONS.md § Capitulation): losing badly and its last
        // offer refused (k_war_ai_capitulate_score). A leader's capitulation ends the war.
        if (mine <= -k_war_ai_capitulate_score && peace_offer_cooling(w, nation, other))
        {
            const corp_command cmd = war_cmd(nation, tick, corp_verb::capitulate, other, {});
            const bool ok = apply_corp_command(w, reg, cmd) == corp_command_result::applied;
            war_trace(tick, nation, other, war_ai_choice::capitulate, static_cast<float>(mine), 0, 0, 0, 0, 0, 0, ok);
            continue;
        }

        // OFFER: weariness, a war going badly, or one going well enough to cash in.
        if (dur < k_war_ai_min_peace_ticks)
            continue;
        if (peace_offer_cooling(w, nation, other))
            continue; // its last offer was refused under a year ago (NR-1120; twelve monthly ticks)
        std::vector<uint32_t> provs;
        uint32_t order = 0; // white
        if (mine >= k_war_ai_demand_score)
        {
            provs = legal_cession(w, war, nation);
            if (!provs.empty()) order = 1; // ceded to the actor
        }
        else if (mine <= -2 * k_war_ai_demand_score)
        {
            provs = legal_cession(w, war, other);
            if (!provs.empty()) order = 2; // ceded to the counterparty: its own ground
        }
        const float d = k_war_ai_peace_w_exhaustion * exhaustion + k_war_ai_peace_w_losing * losing
                      + k_war_ai_peace_w_duration * lasted
                      + (order == 1 ? k_war_ai_peace_w_winning * winning : 0.0f);
        if (d <= k_war_ai_peace_bar)
            continue;
        const corp_command cmd = war_cmd(nation, tick, corp_verb::offer_peace, other, provs, order);
        const bool ok = apply_corp_command(w, reg, cmd) == corp_command_result::applied;
        war_trace(tick, nation, other, war_ai_choice::offer, d, 0, 0, 0, 0, 0,
                  static_cast<int>(provs.size()), ok);
    }

    // ---- 1a2. CONSCRIPTS (Ben, 2026-12-29; AI_OPPONENT.md § 11; MILITARY.md § Conscripts) ----
    // At war, a nation whose force is worth no more than its enemies' together calls up as many
    // conscripts as its SHQ could feed on top of its army (`rival_feeds_with`, NR-1450). A nation
    // clearly ahead leaves its people at work. One reading of now: nothing is laid in ahead of a war.
    if (own_wars && nation_at_war(w, nation))
    {
        std::vector<entity_id> against; // sorted: a float sum must not follow the map's order
        for (const auto& [other, nc] : w.nations)
            if (other != nation && at_war(w, nation, other))
                against.push_back(other);
        std::sort(against.begin(), against.end());
        float theirs = 0.0f;
        for (const entity_id other : against)
            theirs += nation_force_value(w, reg, other);
        const float ours = nation_force_value(w, reg, nation);
        int units = 0;
        if (ours <= theirs)
            for (const conscript_share& s : conscript_plan(w, reg, nation))
                units += s.units;
        const std::array<float, resource_count> one = shq_unit_monthly_draw(w, reg, conscript_unit(nation));
        for (; units > 0; --units) // down from the most: the feeding test is not monotone
        {
            std::array<float, resource_count> all{};
            for (std::size_t r = 0; r < resource_count; ++r)
                all[r] = one[r] * static_cast<float>(units);
            if (rival_feeds_with(w, reg, nation, all))
                break;
        }
        if (units > 0)
        {
            const corp_command cmd = war_cmd(nation, tick, corp_verb::raise_conscripts, null_entity, {},
                                             static_cast<uint32_t>(units));
            const bool ok = apply_corp_command(w, reg, cmd) == corp_command_result::applied;
            war_trace(tick, nation, null_entity, war_ai_choice::conscript, 0.0f, 0, 0,
                      theirs > 0.0f ? ours / theirs : 0.0f, 0, 0, units, ok);
        }
    }

    // ---- 1b. SEPARATE PEACE OFFERED TO IT AS A LEADER (BL-1706) -----------------
    // A joiner across offered to leave: the leader weighs it with the leaders' accept
    // sum (its side's score, its exhaustion, the joiner's time in the war, the stake). A
    // refusal, or an accept the world refuses (stale terms), refuses - so a stale offer
    // never freezes the pair, as the leaders' branch above reasons.
    if (own_wars)
    {
        std::vector<std::pair<std::pair<entity_id, entity_id>, peace_offer>> sep;
        for (const auto& [k, o] : w.separate_peace_offers) // ascending (joiner, leader)
            if (k.second == nation && o.offerer == k.first)
                sep.emplace_back(k, o);
        for (const auto& [k, o] : sep)
        {
            const entity_id joiner = k.first;
            const war_record* wr = war_of_member(w, nation, joiner);
            if (wr == nullptr || w.separate_peace_offers.count(k) == 0)
                continue;
            int32_t joined = wr->opened_tick;
            for (const war_member& m : wr->joiners)
                if (m.nation == joiner) joined = m.joined_tick;
            const int mine = side_score(w, *wr, nation);
            float stake = 0.0f;
            if (o.terms.kind == peace_kind::cession)
                stake = (o.terms.gainer == nation ? 1.0f : -1.0f) * static_cast<float>(o.terms.provinces.size());
            const float a = peace_accept_sum(exhaustion, mine, tick - joined, stake);
            bool accept = a > k_war_ai_peace_bar;
            bool ok = false;
            if (accept)
            {
                ok = apply_corp_command(w, reg, war_cmd(nation, tick, corp_verb::accept_peace, joiner, {}))
                  == corp_command_result::applied;
                accept = ok;
            }
            if (!accept)
                ok = apply_corp_command(w, reg, war_cmd(nation, tick, corp_verb::refuse_peace, joiner, {}))
                  == corp_command_result::applied;
            war_trace(tick, nation, joiner, accept ? war_ai_choice::accept : war_ai_choice::refuse, a, stake, 0, 0, 0,
                      0, static_cast<int>(o.terms.provinces.size()), ok);
        }
    }

    // ---- 1c. THE WARS IT JOINED (BL-1706): a separate peace, or capitulation ------
    // Per war, at most one verb, against the other side's LEADER (the only nation a
    // separate peace is made with): answer its offer (the leaders' accept sum); else,
    // losing badly and refused, capitulate; else, losing, offer a WHITE separate peace
    // when the leaders' offer sum (exhaustion, losing, time in the war) clears the bar.
    // A joiner never offers while it is ahead: a joined war is the leaders' to end.
    if (own_wars)
    {
        std::vector<war_key_t> joined_keys;
        for (const auto& [key, war] : w.wars) // ascending
            if (war_side(war, nation) >= 0 && war.declarer != nation && war.defender != nation)
                joined_keys.push_back(key);
        for (const war_key_t& key : joined_keys)
        {
            const auto wit = w.wars.find(key);
            if (wit == w.wars.end() || war_side(wit->second, nation) < 0)
                continue;
            const war_record war = wit->second; // a copy: the verbs below may change it
            const int side = war_side(war, nation);
            const entity_id leader = war_leader(war, 1 - side);
            int32_t joined = war.opened_tick;
            for (const war_member& m : war.joiners)
                if (m.nation == nation) joined = m.joined_tick;
            const int dur  = tick - joined;
            const int mine = side_score(w, war, nation);

            const auto sit = w.separate_peace_offers.find({ nation, leader });
            if (sit != w.separate_peace_offers.end() && sit->second.offerer == leader)
            {
                const peace_terms t = sit->second.terms;
                float stake = 0.0f;
                if (t.kind == peace_kind::cession)
                    stake = (t.gainer == nation ? 1.0f : -1.0f) * static_cast<float>(t.provinces.size());
                const float a = peace_accept_sum(exhaustion, mine, dur, stake);
                bool accept = a > k_war_ai_peace_bar;
                bool ok = false;
                if (accept)
                {
                    ok = apply_corp_command(w, reg, war_cmd(nation, tick, corp_verb::accept_peace, leader, {}))
                      == corp_command_result::applied;
                    accept = ok;
                }
                if (!accept)
                    ok = apply_corp_command(w, reg, war_cmd(nation, tick, corp_verb::refuse_peace, leader, {}))
                      == corp_command_result::applied;
                war_trace(tick, nation, leader, accept ? war_ai_choice::accept : war_ai_choice::refuse, a, stake, 0, 0,
                          0, 0, static_cast<int>(t.provinces.size()), ok);
                continue;
            }
            if (sit != w.separate_peace_offers.end())
                continue; // its own offer stands; the leader answers it

            if (mine <= -k_war_ai_capitulate_score && peace_offer_cooling(w, nation, leader))
            {
                const corp_command cmd = war_cmd(nation, tick, corp_verb::capitulate, leader, {});
                const bool ok = apply_corp_command(w, reg, cmd) == corp_command_result::applied;
                war_trace(tick, nation, leader, war_ai_choice::capitulate, static_cast<float>(mine), 0, 0, 0, 0, 0, 0,
                          ok);
                continue;
            }

            if (mine >= 0 || dur < k_war_ai_min_peace_ticks || peace_offer_cooling(w, nation, leader))
                continue;
            const float losing = static_cast<float>(-mine) / 100.0f;
            const float lasted = std::min(1.0f, static_cast<float>(dur) / static_cast<float>(k_war_truce_ticks));
            const float d = k_war_ai_peace_w_exhaustion * exhaustion + k_war_ai_peace_w_losing * losing
                          + k_war_ai_peace_w_duration * lasted;
            if (d <= k_war_ai_peace_bar)
                continue;
            const corp_command cmd = war_cmd(nation, tick, corp_verb::offer_peace, leader, {}, 0);
            const bool ok = apply_corp_command(w, reg, cmd) == corp_command_result::applied;
            war_trace(tick, nation, leader, war_ai_choice::offer, d, 0, 0, 0, 0, 0, 0, ok);
        }
    }

    // ---- 2. A DECLARATION OR A JOIN: at most one verb, toward a neighbour across a front
    // BL-1706 (RELATIONS.md § Who asks): "A rival declares a new war only on a nation at
    // peace." Where it would have declared on a nation already at war - the same gates,
    // the same motive, the same utility - it asks to join the side opposite that nation
    // instead, priced by `join_price` (hostility on every member across). And it may ask
    // to join a FRIEND's defence (k_war_ai_join_w_friend). Every candidate - declaration
    // or join - competes in one pool; the best clears the declaration's bar or nothing does.
    int open_wars = 0;
    for (const auto& [key, war] : w.wars)
        if (war_side(war, nation) >= 0) // BL-1706: a war it joined weighs as one it leads
            ++open_wars;
    // The third parties a declaration prices: every nation but the pair.
    std::size_t live = 0; // BL-1562: an ended nation prices no declaration
    for (const auto& [n, nc] : w.nations)
        live += nc.ended ? 0u : 1u;
    const std::size_t others = live >= 2 ? live - 2 : 0;
    const float base_trust = sp.factors[static_cast<std::size_t>(sentiment_factor_kind::war_declared)].trust;
    const auto price_term = [&](const war_price& price) {
        return (base_trust < 0.0f && others > 0) ? price.sum_trust / (base_trust * static_cast<float>(others)) : 0.0f;
    };
    /// A join it may file: not pending, not cooling, and never turning on a friend.
    const auto joinable = [&](const war_key_t& key, const war_record& war, uint8_t side) {
        if (w.join_requests.count({ key, nation }) != 0 || join_cooling(w, key, nation))
            return false;
        for (const entity_id m : war_side_members(war, 1 - side))
            if (are_friends(w, nation, m))
                return false;
        return true;
    };

    struct pick
    {
        float u = 0.0f;
        entity_id t = null_entity;
        std::vector<uint32_t> goals;
        float g = 0, a = 0, s = 0, p = 0, x = 0;
        bool join = false;     ///< BL-1706: request_join_war rather than declare_war
        war_key_t key{};
        uint8_t side = 0;
    };
    pick best;
    bool have = false;
    const auto consider = [&](pick c) {
        if (!have || c.u > best.u) // strict: ties keep the earlier candidate
        {
            have = true;
            best = std::move(c);
        }
    };
    for (const auto& [target, pf] : pair_fronts()) // ascending neighbour
    {
        if (target == nation || w.nations.find(target) == w.nations.end() || pf.their_provs.empty())
            continue;
        if (at_war(w, nation, target) || truce_between(w, nation, target))
            continue;
        const sentiment_value sv = sentiment_toward(w.sentiment, nation, target); // its OWN row
        const float g    = std::max(0.0f, -sv.trust) / limit;
        const float a    = std::max(0.0f, sv.alarm) / limit;
        const float warm = std::max(0.0f, sv.trust) / limit;
        // A WAR IS DECLARED ONLY ON A SUPPLIED FRONT (Ben, 2026-11-14): its own fed units
        // must hold its front at k_war_ai_min_front_cover units a tile, and the 2:1 edge is
        // read with its FED strength only - so a war needs units marched to the front and a
        // network that feeds them there.
        if (pf.front_tiles <= 0
            || static_cast<float>(pf.fed_on_front) < k_war_ai_min_front_cover * static_cast<float>(pf.front_tiles))
            continue;
        war_pair_front fed = pf;
        fed.mine = pf.mine_fed;
        const float s    = front_edge(fed);
        if (s < k_war_ai_min_edge)
            continue; // no supplied edge on the shared front
        const float x = trade_exposure(w, nation, target);
        const auto utility = [&](std::size_t k, float p) {
            return k_war_ai_w_grievance * g + k_war_ai_w_alarm * a - k_war_ai_w_warmth * warm
                 + k_war_ai_w_edge * s + k_war_ai_w_goal * static_cast<float>(k)
                 - k_war_ai_w_price * p - k_war_ai_w_trade * x
                 - k_war_ai_w_exhaustion * exhaustion
                 - k_war_ai_w_open_wars * static_cast<float>(open_wars);
        };
        // The MOTIVE first, and cheaply: the sentiment test needs no price, and when it
        // fails only the justification rows are read (war_justifications skips the
        // price's bordering walk over every tile). The price is taken only for a
        // candidate with a motive. NOT a `break` on failure: LOST GROUND reads the goals
        // themselves (a goal the declarer once ceded to the target), so a larger goal set
        // can hold a justification the smaller one lacks. Grievance, embargo and a friend
        // attacked do not depend on the goals.
        const auto motive = [&](const std::vector<uint32_t>& goals) {
            if (g + a >= k_war_ai_min_motive)
                return true;
            const auto j = war_justifications(w, sp, nation, target, goals);
            return std::any_of(j.begin(), j.end(), [](bool b) { return b; });
        };

        if (!in_any_war(w, target))
        {
            const std::size_t kmax = std::min<std::size_t>(k_war_goals_max, pf.their_provs.size());
            for (std::size_t k = 1; k <= kmax; ++k)
            {
                const std::vector<uint32_t> goals(pf.their_provs.begin(),
                                                  pf.their_provs.begin() + static_cast<std::ptrdiff_t>(k));
                if (!motive(goals))
                    continue; // no motive at this goal count
                const war_price price = declaration_price(w, sp, nation, target, goals);
                if (!price.valid)
                    continue;
                const float p = price_term(price);
                const float u = utility(k, p);
                war_trace(tick, nation, target, war_ai_choice::candidate, u, g, a, s, p, x,
                          static_cast<int>(k), false);
                consider(pick{ u, target, goals, g, a, s, p, x, false, {}, 0 });
            }
            continue;
        }
        // BL-1706: the target is at war - ask to join the side opposite it, in each war it
        // fights (ascending key). Never a member already, never a side with a friend across.
        for (const auto& [key, war] : w.wars)
        {
            const int ts = war_side(war, target);
            if (ts < 0 || war_side(war, nation) >= 0)
                continue;
            const uint8_t side = static_cast<uint8_t>(1 - ts);
            if (!joinable(key, war, side))
                continue;
            std::vector<uint32_t> provs; // the target's front provinces its side has not named
            for (const uint32_t pr : pf.their_provs)
                if (war_goal_namer(war, side, pr) == null_entity)
                    provs.push_back(pr);
            const std::size_t kmax = std::min<std::size_t>(k_war_goals_max, provs.size());
            for (std::size_t k = 1; k <= kmax; ++k)
            {
                const std::vector<uint32_t> goals(provs.begin(), provs.begin() + static_cast<std::ptrdiff_t>(k));
                if (!motive(goals))
                    continue;
                const war_price price = join_price(w, sp, key, nation, side, goals);
                if (!price.valid)
                    continue; // check_join refuses it (at war with a member across, a truce...)
                const float p = price_term(price);
                const float u = utility(k, p);
                war_trace(tick, nation, target, war_ai_choice::join_candidate, u, g, a, s, p, x,
                          static_cast<int>(k), false);
                consider(pick{ u, target, goals, g, a, s, p, x, true, key, side });
            }
        }
    }
    // BL-1706: a FRIEND's defence (RELATIONS.md § Who asks) - the defender's side only,
    // naming ONE goal: the first declarer-side member's front province it borders, else
    // the declarer's capital province, else its first unnamed one (the answer's fallback).
    // No front gate: a friend's defence needs no supplied edge, but the edge it has toward
    // the declarer still counts, and its own sentiment toward the declarer still weighs.
    for (const auto& [key, war] : w.wars) // ascending
    {
        if (war.defender == nation || war_side(war, nation) >= 0 || !are_friends(w, nation, war.defender))
            continue;
        if (!joinable(key, war, 1))
            continue;
        std::vector<uint32_t> goal;
        const auto& pfs = pair_fronts();
        for (const entity_id m : war_side_members(war, 0))
        {
            if (const auto it = pfs.find(m); it != pfs.end())
                for (const uint32_t pr : it->second.their_provs)
                    if (war_goal_namer(war, 1, pr) == null_entity) { goal.push_back(pr); break; }
            if (!goal.empty())
                break;
        }
        if (goal.empty())
        {
            const auto dn = w.nations.find(war.declarer);
            const uint32_t cp = dn != w.nations.end() && dn->second.capital_tile != null_entity
                                    ? w.provinces.province_of(dn->second.capital_tile) : 0u;
            if (cp != 0 && province_kind_of(w, cp) == province_kind::land && province_owner(w, cp) == war.declarer
                && war_goal_namer(war, 1, cp) == null_entity)
                goal.push_back(cp);
            else
                for (const uint32_t pr : owned_land_provinces(w, war.declarer)) // ascending
                    if (war_goal_namer(war, 1, pr) == null_entity) { goal.push_back(pr); break; }
        }
        if (goal.empty())
            continue;
        const war_price price = join_price(w, sp, key, nation, 1, goal);
        if (!price.valid)
            continue;
        const sentiment_value sv = sentiment_toward(w.sentiment, nation, war.declarer); // its OWN row
        const float g    = std::max(0.0f, -sv.trust) / limit;
        const float a    = std::max(0.0f, sv.alarm) / limit;
        const float warm = std::max(0.0f, sv.trust) / limit;
        float s = 0.0f;
        if (const auto it = pfs.find(war.declarer); it != pfs.end())
        {
            war_pair_front fed = it->second;
            fed.mine = it->second.mine_fed;
            s = front_edge(fed);
        }
        const float x = trade_exposure(w, nation, war.declarer);
        const float p = price_term(price);
        const float u = k_war_ai_join_w_friend + k_war_ai_w_grievance * g + k_war_ai_w_alarm * a
                      - k_war_ai_w_warmth * warm + k_war_ai_w_edge * s + k_war_ai_w_goal * 1.0f
                      - k_war_ai_w_price * p - k_war_ai_w_trade * x - k_war_ai_w_exhaustion * exhaustion
                      - k_war_ai_w_open_wars * static_cast<float>(open_wars);
        war_trace(tick, nation, war.declarer, war_ai_choice::join_candidate, u, g, a, s, p, x, 1, false);
        consider(pick{ u, war.declarer, goal, g, a, s, p, x, true, key, 1 });
    }
    if (have && best.u > k_war_ai_declare_bar)
    {
        corp_command cmd;
        if (best.join)
        {
            // corp_command names a war by its two leaders: counterparty leads the side joined.
            const war_record& war = w.wars.at(best.key);
            cmd = war_cmd(nation, tick, corp_verb::request_join_war, war_leader(war, best.side), best.goals);
            cmd.subject = war_leader(war, 1 - best.side);
        }
        else
            cmd = war_cmd(nation, tick, corp_verb::declare_war, best.t, best.goals);
        const bool ok = apply_corp_command(w, reg, cmd) == corp_command_result::applied;
        war_trace(tick, nation, best.t, best.join ? war_ai_choice::join : war_ai_choice::declare, best.u, best.g,
                  best.a, best.s, best.p, best.x, static_cast<int>(best.goals.size()), ok);
    }
}

// ---------------------------------------------------------------------------
// BL-1481 - a rival nation enacts and repeals embargoes (AI_OPPONENT.md § 11, "Rival
// nations embargo", Ben 2026-11-03, NR-1117; RELATIONS.md § 3). The grant and nothing
// wider:
//
//   * Only the nation's OWN embargo, through the one legal verb the player's
//     Diplomacy ledger issues (`set_embargo`, via apply_corp_command): enact against
//     a nation, or repeal one it holds. Toward any nation, the player's included
//     (the NR-1026 grant: the same verbs toward a human-played nation).
//   * Never FOR the player's nation in a seated session; under spectate nobody holds
//     the seat, so it is scored like any rival (BL-409's rule).
//   * Scored over what the grant names and nothing else: ITS OWN sentiment row
//     toward the target (Access and Trust below neutral - the hostility), its own
//     Alarm toward it, and the trade exposure an embargo would cut (the target's cargo
//     landing in its markets, and its own in theirs). Sentiment informs; no single
//     value enacts (RELATIONS.md § The invariant): enactment needs the summed utility
//     past a bar, and repeal waits until it falls under a lower one, so a pair
//     hovering at the bar does not flip every evaluation.
//   * Never a planner: one verb at most an evaluation, on the world as it stands.
//     Nothing models the target's reply.
//   * No embargo in the settle: refused while `sentiment_conduct_live` is false,
//     and the caller runs it only on a live tick.
// Pure arithmetic over sorted ids.
// ---------------------------------------------------------------------------

namespace {

// Calibration (BL-1481, first cut). Measured by war_census over the 16 library seeds to
// econ tick 40 (2026-11-03): no pair's Trust fell below -9.6, so the utility is mostly
// Alarm; it passed 0.10 on 718 rival pair-ticks, 0.20 on 28, 0.30 on 1. The enact bar
// sits at 0.20 so an embargo is rare and answers a real threat; repeal waits for 0.10.
constexpr float k_embargo_ai_w_hostility = 1.0f; ///< x (max(0, -Access) + max(0, -Trust)) / limit
constexpr float k_embargo_ai_w_alarm     = 1.0f; ///< x max(0, Alarm) / limit
constexpr float k_embargo_ai_w_trade     = 0.3f; ///< x trade exposure in [0, 1]
constexpr float k_embargo_ai_enact_bar   = 0.20f; ///< enact when the sum clears it
constexpr float k_embargo_ai_repeal_bar  = 0.10f; ///< repeal when the sum falls below it

} // namespace

float rival_embargo_utility(const world& w, const recipe_registry& reg, entity_id nation, entity_id target)
{
    const sentiment_params& sp = reg.sentiment();
    const float limit = sp.limit > 0.0f ? sp.limit : 100.0f;
    const sentiment_value sv = sentiment_toward(w.sentiment, nation, target); // its OWN row
    const float h = (std::max(0.0f, -sv.access) + std::max(0.0f, -sv.trust)) / limit;
    const float a = std::max(0.0f, sv.alarm) / limit;
    const float x = trade_exposure(w, nation, target);
    return k_embargo_ai_w_hostility * h + k_embargo_ai_w_alarm * a - k_embargo_ai_w_trade * x;
}

void score_nation_embargo(world& w, const recipe_registry& reg, entity_id nation, int tick, bool spectating)
{
    const bool seated = !spectating && is_seated(w, nation); // BL-1899: any seat
    if (nation == null_entity || seated || w.nations.find(nation) == w.nations.end()
        || w.nations.at(nation).ended) // BL-1562: an ended nation scores nothing
        return;
    if (!sentiment_conduct_live(w))
        return;

    std::vector<entity_id> others; // the nations map is unordered: walk sorted ids
    others.reserve(w.nations.size());
    for (const auto& [n, nc] : w.nations)
        if (n != nation && !nc.ended) // BL-1562: no embargo names an ended nation
            others.push_back(n);
    std::sort(others.begin(), others.end());

    // The one verb: the candidate furthest past its bar (enact: u - enact bar; repeal:
    // repeal bar - u). Strict '>' over ascending ids: a tie keeps the lower target.
    entity_id best = null_entity;
    bool best_on = false;
    float best_margin = 0.0f;
    for (const entity_id t : others)
    {
        const float u = rival_embargo_utility(w, reg, nation, t);
        const bool holds = embargoes(w, nation, t);
        const float margin = holds ? k_embargo_ai_repeal_bar - u : u - k_embargo_ai_enact_bar;
        if (margin > best_margin)
        {
            best        = t;
            best_on     = !holds;
            best_margin = margin;
        }
    }
    if (best == null_entity)
        return;
    corp_command cmd;
    cmd.tick = tick; cmd.corp = nation; cmd.as_nation = nation;
    cmd.verb = corp_verb::set_embargo; cmd.counterparty = best; cmd.order = best_on ? 1u : 0u;
    (void)apply_corp_command(w, reg, cmd);
}

bool corp_strategic_eval_due(const world& w, entity_id corp, int tick, const corp_ai_params& p)
{
    // The player-corp skip, and the ONE condition that removes it (BL-409).
    //
    // In a played session the prohibition is absolute: the player's corp is
    // never strategically evaluated, so this returns false for it on every
    // tick regardless of cadence (io-standing-rules.md § Determinism & data
    // model). Do not soften that — the standing exceptions are narrow and
    // local (BL-079 reflexes, BL-181's single workforce dial), and none of
    // them reaches this tier.
    //
    // Under `p.spectating` the rule is not excepted, it is *unsubscribed*:
    // the prohibition protects a corp because a human owns it, and a
    // spectated session has no human seat, so there is no owner to protect
    // (Ben, 2026-08-14 — "'who plays your corp' collapses as a question").
    // `world::player_entity` survives only as a camera/ledger anchor.
    // Not a corporation at all: an existence check, not an ownership one, so
    // it binds in both modes.
    // BL-1401: a NATION is an actor too (every nation but the player's), on the
    // same cadence over the same sorted actor set.
    ai_actor actor;
    if (!make_actor(w, corp, actor))
        return false;
    // The prohibition itself — same shape as the guard in
    // run_corp_strategic_step below, so the two read as one rule.
    if (!p.spectating && actor.is_player)
        return false;

    const std::vector<entity_id> corp_ids = sorted_actor_ids(w);
    const auto it = std::lower_bound(corp_ids.begin(), corp_ids.end(), corp);
    if (it == corp_ids.end() || *it != corp)
        return false;
    const int k     = std::max(1, p.cadence_k);
    const int index = static_cast<int>(it - corp_ids.begin());
    return (tick % k) == (index % k);
}

void run_corp_strategic_step(world& w, const recipe_registry& reg,
                             economy_report& report, int tick,
                             const corp_ai_params& p)
{
    // The flood fields the last cache clear dropped, rebuilt at once on worker
    // threads before the first actor asks for them one at a time (rewarm_flood_fields:
    // the same fields, bit for bit; only the wait moves).
    rewarm_flood_fields(w);

    // BL-1921: what each body makes, once for the whole pass, so every quote below
    // assumes an import only where the tick would grant one.
    const import_makers_scope import_scope(w, reg);

    // Sorted actor ids: the deterministic visit order AND the stable per-actor
    // index the cadence stagger keys on. BL-1401: every corporation and every
    // nation (sorted_actor_ids), so the stagger moved with the actor set.
    const std::vector<entity_id> corp_ids = sorted_actor_ids(w);

    const int k = std::max(1, p.cadence_k);

    // BL-253: the ranked build-candidate site list is a world fact, not a
    // per-corp one — compute it once for the whole tick rather than once per
    // due corp. Cheap to build unconditionally even on ticks with no due
    // corp (rare, and still O(tiles) once rather than O(tiles) per corp).
    // BL-440: the demand weights are a world fact too (recipe graph + the sites
    // standing in the world), so they are computed once per tick alongside the
    // site ranking they feed, not once per due corp — the same BL-253 hoist.
    const std::array<float, resource_count> demand_weight = input_demand_weights(w, reg, p);
    // BL-1401: ranked per nation, so each actor reads the list of its own ground.
    const ranked_site_map ranked_by_nation =
        rank_extraction_sites(w, reg, p.top_k_sites_per_resource, demand_weight);
    static const std::vector<extraction_site> no_sites;

    // BL-1485: whether power is sized per grid in this band, and one plant's
    // output (the half-a-plant rule) - registry facts, read once per tick for
    // the power-plant candidate's grid gate below.
    const bool  power_per_grid     = power_sized_per_grid(reg);
    const float power_plant_output = one_power_plant_output(reg);

    // BL-1187 (build only what runs): the reach context every processor
    // decision below asks "is this input obtainable here?" of — build, recipe
    // switch and resume alike. Built on first use and shared by every corp this
    // tick: the producer index is a snapshot of the buildings standing when the
    // first question is asked (a fixed point in the sorted corp walk, so it is
    // replayable), and the haul memo is per market pair. A world fact, hoisted
    // as BL-253 hoisted the site ranking.
    std::unique_ptr<input_reach> reach_ctx;
    const auto reach = [&]() -> input_reach& {
        if (!reach_ctx)
        {
            reach_ctx = std::make_unique<input_reach>(make_input_reach(w, reg));
            // This tick's production: a processor that made nothing supplies
            // nothing (input_reach.hpp § report).
            reach_ctx->report = &report;
        }
        return *reach_ctx;
    };
    // BL-1183: the standing construction draw per market, built on first use
    // and forgotten with the reach index below (an earlier corp's builds
    // this tick join it).
    std::optional<construction_draw_map> standing_ctx;
    const auto standing = [&]() -> const construction_draw_map& {
        if (!standing_ctx)
            standing_ctx = standing_construction_draws(w, reg);
        return *standing_ctx;
    };
    // BL-1442: every site under construction's output per (market, good), the
    // glut forecast's pending supply - built on first use and forgotten with the
    // reach index below (an earlier actor's builds this tick join it).
    std::optional<pending_output_map> pending_ctx;
    const auto pending_out = [&]() -> const pending_output_map& {
        if (!pending_ctx)
            pending_ctx = pending_plant_output(w, reg);
        return *pending_ctx;
    };
    // BL-1981 (price ahead): every building to come, the actor's own build queue included (Ben,
    // 2026-12-29, "Pricing should include the buildings in the queue as well"; another nation's
    // queue is private, Ben, 2026-12-31): what they will make, and what they will draw.
    entity_id coming_for = null_entity;
    std::optional<plants_to_come> coming_ctx;
    const auto coming = [&]() -> const plants_to_come& {
        if (!coming_ctx)
            coming_ctx = coming_plants(w, reg, coming_for);
        return *coming_ctx;
    };
    // BL-1981 (price ahead; AI_OPPONENT.md § 2B): a new works is priced at the prices it and the
    // sites already building will leave - its output at the lower of today's and those, its inputs
    // at the dearer. @p today: what its inputs would cost it now.
    const auto works_ahead = [&](entity_id tile, entity_id mid, uint16_t rid, const recipe& rc, float batches,
                                 const std::array<float, resource_count>& today) -> building_profit {
        const auto mit = w.markets.find(mid);
        const auto tt  = w.tiles.find(tile);
        if (mit == w.markets.end() || tt == w.tiles.end())
            return building_profit{};
        const market_component& m = mit->second;
        const auto pend = [&](const pending_output_map& of, std::size_t r) {
            const auto it = of.find(std::make_pair(mid, r));
            return it == of.end() ? 0.0f : it->second;
        };
        const float bonus = terrain_bonus::processing_scalar(tt->second, rc.group, rc.name);
        std::array<float, resource_count> in{}, out{};
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            if (rc.inputs[r] > 0.0f)
            {
                in[r] = today[r];
                if (!input_imports(w, reg, mid, r))
                    in[r] = std::max(in[r], price_ahead(reg, m, r, pend(coming().makes, r),
                                                        pend(coming().draws, r) + rc.inputs[r] * batches));
            }
            if (rc.outputs[r] > 0.0f)
                out[r] = std::min(posted_price(m, r),
                                  price_ahead(reg, m, r, pend(coming().makes, r) + rc.outputs[r] * batches * bonus,
                                              pend(coming().draws, r)));
        }
        return estimate_prospective_profit(w, reg, tile, building_type::processing_facility, primary_output(rc), rid,
                                           nullptr, &in, 1.0f, &out);
    };
    const auto clears_margin = [&](const building_profit& bp) { return bp.net() > p.new_works_min_margin * bp.revenue; };

    std::optional<std::map<entity_id, std::set<entity_id>>> force_borders; // BL-1552: built once a step, if any nation is due
    // `roads_together`: the roads chosen this pass, laid after its last actor (below).
    const bool roads_together = p.roads_together && !p.spectating;
    std::vector<corp_command> chosen_roads;
    // Every body's supply reach, worked out before the first actor. Some readers take a field
    // that is not there as "not asked" (`tile_reach_cost` -1), so whether it stood would decide
    // for them: a game just loaded holds none. Laying as it goes, the first road of the pass
    // drops them all and hides it.
    if (roads_together)
    {
        std::vector<entity_id> bodies;
        for (const auto& kv : w.bodies)
            bodies.push_back(kv.first);
        std::sort(bodies.begin(), bodies.end());
        for (const entity_id b : bodies)
            body_reach_field(w, b);
    }

    for (std::size_t index = 0; index < corp_ids.size(); ++index)
    {
        const entity_id corp = corp_ids[index];
        // BL-1401 (AI_OPPONENT.md § 11, Ben 2026-10-23): the actor is a
        // corporation or a nation, and every read below goes through the view.
        ai_actor actor;
        if (!make_actor(w, corp, actor))
            continue;
        // The nation a nation's every command is issued for (cmd.corp ==
        // cmd.as_nation == the nation, BL-1399's door); null for a corporation.
        const entity_id act_nation = actor.is_nation ? corp : null_entity;
        // Own ground (NATIONS.md § Own ground): the ranked sites of the actor's
        // own nation only, never a list another nation's ground fills.
        const auto rs_it = ranked_by_nation.find(actor.home_nation);
        const std::vector<extraction_site>& ranked_sites =
            rs_it != ranked_by_nation.end() ? rs_it->second : no_sites;
        const auto on_own_ground = [&](entity_id tile) {
            const auto tn = w.tile_to_nation.find(tile);
            return actor.home_nation != null_entity && tn != w.tile_to_nation.end()
                && tn->second == actor.home_nation;
        };

        // NEVER act on the player corp — no strategic command, no cooldown
        // bookkeeping, nothing (io-standing-rules.md). This is the guard that
        // makes the prohibition real; the one in corp_strategic_eval_due only
        // reports the schedule.
        //
        // `p.spectating` (BL-409) lifts it, and ONLY it: nothing else in this
        // loop distinguishes the player's corp, so once past here it is scored,
        // built, dialled, surveyed and traded exactly as a rival is. That is
        // the point — a spectated race with one runner standing still is not a
        // demonstration of the AI, and it leaves one specialist corp's worth of
        // demand out of the economy. The prohibition still holds in full for a
        // PLAYED session: `spectating` defaults false and no gameplay path
        // sets it (app.cpp passes the session's own spectator flag).
        // BL-1401: the player's NATION is the player's exactly as its corp is —
        // never built for in a seated session (NATIONS.md § What a nation owns,
        // "the player's economy grows only by the player's builds").
        if (!p.spectating && actor.is_player)
            continue;

        // Staggered cadence (Victoria-3 tick-task idea): due this tick?
        if ((tick % k) != (static_cast<int>(index) % k))
        {
            // A RIVAL SCORES ITS FRONTS EVERY QUARTER (Ben, 2026-11-09; AI_OPPONENT.md § 11,
            // "A rival's march may weigh supply"): that one pass, on the live-only gate it
            // has below. Everything else in the evaluation keeps the staggered clock, and a
            // due actor still scores its fronts after its war, embargo and defence passes.
            // BL-1642: "every quarter" holds on the monthly tick - one month in three.
            if (actor.is_nation && tick >= k_campaign_settle_ticks && is_quarter_tick(tick))
                score_nation_fronts(w, reg, corp, tick);
            continue;
        }
        report.corps_evaluated.push_back(corp);

        // BL-1427 (AI_OPPONENT.md § 11, "Rival nations use fronts", Ben 2026-10-27):
        // a nation's own units onto its own fronts, and each front's order. Past the
        // player guard above, so never the player's nation in a seated session.
        // NO UNIT IS ASSIGNED TO A FRONT BY DEFAULT (Ben, 2026-10-29; MILITARY.md
        // § Nation garrisons): the pre-game settle (econ ticks 0..35, three years of months, under spectate,
        // when every nation - the player's too - is evaluated) runs no front scoring at
        // all, so every garrison opens on its post. This NARROWS the BL-1427 grant to
        // live play; it widens nothing. Keyed on the econ tick, the same settle/live
        // boundary the day stamps use (economy_system.cpp `carried_supplies_live`).
        // BL-1461 (AI_OPPONENT.md § 11: the stance grant and "Rival nations wage war
        // whole"): its own wars - answer, peace, at most one declaration - on the same
        // live-only gate as the fronts (no war begins in the settle), and BEFORE the
        // fronts, so a front reads the hostility as it stands after this evaluation's
        // verbs. score_nation_war refuses the player's nation itself as well, save under
        // spectate (BL-409; Ben, 2026-11-03, NR-1120), where it is scored like any rival.
        if (actor.is_nation && tick >= k_campaign_settle_ticks)
            score_nation_war(w, reg, corp, tick, p.spectating);

        // BL-1481 (AI_OPPONENT.md § 11, "Rival nations embargo", Ben 2026-11-03,
        // NR-1117): at most one enactment or repeal of its own embargo, on the same
        // live-only gate as the war pass. Past the player guard above (lifted only by
        // spectate), and score_nation_embargo refuses the seated player's nation itself.
        if (actor.is_nation && tick >= k_campaign_settle_ticks
            && (tick % std::max(1, p.embargo_k)) == (static_cast<int>(index) % std::max(1, p.embargo_k)))
            score_nation_embargo(w, reg, corp, tick, p.spectating); // Ben, 2026-11-14: quarterly

        // BL-1533 (AI_OPPONENT.md § 11, "Rival nations sail fleets", Ben 2026-11-05,
        // read 2026-11-08): its own ports, ships and landings. Past the player guard
        // above, and score_nation_sea refuses the player's nation itself as well.
        // BEFORE defence and the fronts (Ben, 2026-11-08: a landing force): a unit
        // it marches to a ready transport is no longer idle when they look.
        if (actor.is_nation && tick >= k_campaign_settle_ticks) // BL-1552: live play only, as the fronts
        {
            if (!force_borders.has_value())
                force_borders = nation_land_borders(w);
            score_nation_force(w, reg, corp, tick, *force_borders);
        }
        if (actor.is_nation)
            score_nation_sea(w, reg, corp, tick);

        // BL-1431 (AI_OPPONENT.md § 11, "Rival nations fire missiles", Ben 2026-11-10): its
        // own magazine, air defence stocks and at most one strike at a sighted target of a
        // nation it is already hostile to. Live play only, as the fronts; past the player
        // guard above, and score_nation_missiles refuses the player's nation itself as well.
        if (actor.is_nation && tick >= k_campaign_settle_ticks)
            score_nation_missiles(w, reg, corp, tick);

        if (actor.is_nation && tick >= k_campaign_settle_ticks)
            score_nation_defence(w, reg, corp, tick); // BL-1504: before the front's assign

        if (actor.is_nation && tick >= k_campaign_settle_ticks) // Ben, 2026-11-14: monthly (was a quarter)
            score_nation_fronts(w, reg, corp, tick);

        // BL-1451 (AI_OPPONENT.md § 11, "Rival nations fly air wings", Ben 2026-10-28):
        // its own airbase, its own wings and their missions. Past the player guard
        // above, and score_nation_air refuses the player's nation itself as well.
        if (actor.is_nation)
            score_nation_air(w, reg, corp, tick);

        // BL-1426 (AI_OPPONENT.md § 11, "Rival nations build bunkers on their own
        // ground", Ben 2026-10-31): at most one bunker an evaluation, where its own
        // units stand on its own front or a post on a hostile border (Ben, 2026-11-03). score_nation_bunkers refuses the player's nation
        // and the settle itself as well.
        if (actor.is_nation)
            score_nation_bunkers(w, reg, corp, tick);

        // BL-1776 (AI_OPPONENT.md § 11, "Rival nations promote their centres", Ben
        // 2026-11-25): one Centre Works in flight, on its own ground. Refuses the
        // player's nation itself as well.
        if (actor.is_nation)
            score_nation_promotion(w, reg, corp, tick);

        // BL-1615 (AI_OPPONENT.md § 11, "Rival nations go to space as the player does",
        // Ben 2026-11-10): its own Launchpad, then its own Astronaut Training Centre,
        // once the keys are held - at most one build an evaluation. Refuses the
        // player's nation (spectated or not) and the settle itself as well.
        space_ground_pick space_ground;
        if (actor.is_nation)
            space_ground = score_nation_space_ground(w, reg, corp, tick);
        // BL-1773 grant (§ 11, Ben 2026-11-28): at war, the hub chain to its worst-fed
        // army on ground it holds - at most one chain an evaluation.
        if (actor.is_nation)
        {
            const war_hub_pick wh = score_nation_war_hub(w, reg, corp, tick);
            if (rival_march_tally* const census = rival_march_tally_sink(); census != nullptr)
            {
                census->war_hub_building += wh.block == war_hub_block::building ? 1 : 0;
                if (wh.short_units > 0)
                {
                    ++census->war_hub_short;
                    census->war_hub_chains   += wh.laid > 0 ? 1 : 0;
                    census->war_hub_hubs     += wh.laid;
                    census->war_hub_treasury += wh.block == war_hub_block::treasury ? 1 : 0;
                    census->war_hub_no_site  += wh.block == war_hub_block::no_site ? 1 : 0;
                    census->war_hub_door     += wh.block == war_hub_block::door ? 1 : 0;
                }
            }
        }

        // BL-1843 (LP cost model; LOGISTICS.md § Logistic Points, Ben 2026-12-06): A SITE IS
        // SCORED ON ITS BILL. Logistic Points no longer ration production, so the pool's
        // chain to full cover (BL-1309 / BL-1395, `lp_plan_chain`) no longer gates a build.
        // Instead a producing build reads the bill it would pay (`lp_quote_tile`, the bill
        // pass's own quote, rigs through their port): a site with NO HAUL ROUTE is not a
        // candidate (it would idle every tick), and its expected bill per tick - its full
        // run's cargo x haul weight x the route's rate - comes off its net.
        //
        // THE CUT (LOGISTICS.md rule 3, "a rival must be able to build the cut"; the 2026-10-15
        // grant: a source built WHERE IT BUILDS, for what that build needs): one truck depot
        // on the road tile nearest the site (a road of the site's nation within 6 steps), if
        // the depot would lower the site's bill - the cover read as if it stood
        // (`lp_cover_add_depot`), the weakest-link rule unchanged, so a depot that leaves a
        // stretch uncovered cuts nothing and is never chosen. The build takes the depot when
        // its score with the depot's capex and the cut bill beats its score without; the
        // depot is then laid with it in the same decision, through the same build verb.
        // Never for the player's nation or on its ground (NR-1060).
        lp_route_cache lp_bill_routes;
        lp_route_cache_prepare(w, &reg, lp_bill_routes);
        // BL-1899: no seat's champion, whichever seat.
        bool lp_seat_champion = false;
        for (const entity_id s : seated_nations(w))
            if (w.nations.count(s) != 0 && champion_of(w, s) == corp)
                lp_seat_champion = true;
        const bool lp_may_source = !actor.is_player && !lp_seat_champion;
        struct sourcing
        {
            bool      reachable = true;
            float     bill      = 0.0f;       ///< expected bill per tick, no depot
            int       hubs      = 0;          ///< 1 when the depot is worth taking
            float     capex     = 0.0f;       ///< the depot's capex
            float     bill_cut  = 0.0f;       ///< the bill with the depot
            entity_id depot     = null_entity;
        };
        // @p weight: the site's haul weight per tick at a full run.
        const auto source_capex = [&](entity_id tile, building_type type, resource_type target,
                                      float weight) -> sourcing {
            sourcing out;
            const auto tt = w.tiles.find(tile);
            if (tt == w.tiles.end())
            {
                out.reachable = false;
                return out;
            }
            const bool rig = placement_rules::is_offshore_rig(tt->second.substrate, type, target);
            const lp_haul_quote q = lp_quote_tile(w, lp_bill_routes, corp, market_for_tile(w, tile), tile, rig);
            if (!q.reachable)
            {
                out.reachable = false;
                return out;
            }
            out.bill = lp_bill_for(q, std::max(0.0f, weight));
            const auto tn = w.tile_to_nation.find(tile);
            if (!lp_may_source || rig || tn == w.tile_to_nation.end()
                || (w.nations.count(tn->second) != 0 && is_seated(w, tn->second)) // BL-1899: any seat's ground
                || !(out.bill > 0.0f) || !(q.weakest_road_factor >= 1.0f) || !(q.transport > 0.0f))
                return out; // nothing a depot here could cut (already cut, or no road leg to cut)
            int steps = -1;
            const entity_id spot = unit_supply_draw_tile(
                w, [&](entity_id t) { return t != tile && lp_unit_road_tile(w, tn->second, t); },
                tile, lp_offroad_draw_steps, &steps);
            if (spot == null_entity || placement_rules::tile_has_site_under_construction(w, spot))
                return out;
            body_reach_field(w, tt->second.body); // the door builds it before its check; so do we
            const auto gate = reg.placement_gate_for(building_type::inland_logistics_hub, corp_command{}.recipe);
            if (!placement_rules::can_place_in_world(w, spot, building_type::inland_logistics_hub,
                                                     resource_type::iron_ore,
                                                     reg.construction().max_logistics_reach, corp, gate).ok())
                return out;
            lp_cover_map with = lp_owner_view(w, lp_bill_routes, corp).cover; // NR-1360: no enemy depot's cut
            lp_cover_add_depot(w, with, spot);
            // The site's routes read off the standing field, priced against the cover WITH the
            // depot (`lp_quote_route(cover, ..)`, the planner's form). Not a second
            // `lp_quote_tile` on a swapped cover: the cache memoises each tile's quote (and its
            // field and cut spec), so that read returned the depot-less bill and no depot ever cut.
            float cut = out.bill;
            if (const auto mit = w.markets.find(market_for_tile(w, tile));
                mit != w.markets.end() && mit->second.centre_tile != null_entity)
            {
                const centre_route_field& f = lp_route_field(w, lp_bill_routes, corp, mit->second.centre_tile);
                float pw = std::numeric_limits<float>::infinity();
                for (const centre_route_pick pick : {centre_route_pick::road, centre_route_pick::hub})
                {
                    const centre_route r = centre_route_from_field(w, f, tile, pick);
                    if (r.reachable)
                        pw = std::min(pw, lp_quote_route(with, r).per_weight);
                }
                if (std::isfinite(pw))
                    cut = std::min(out.bill, std::max(0.0f, weight) * pw);
            }
            if (!(cut < out.bill))
                return out;
            out.hubs     = 1;
            out.depot    = spot;
            out.bill_cut = cut;
            out.capex    = construction_capex(w, reg, spot, building_type::inland_logistics_hub,
                                              resource_type::iron_ore);
            return out;
        };
        // The build's score with and without the depot: the better is taken (the depot only
        // when it pays for itself in the same return-on-capital the build is ranked by).
        const auto sourced_score = [](float net, float capex, const sourcing& src, bool& take_depot,
                                      float& spend) {
            const float plain = (net - src.bill) / capex;
            take_depot = false;
            spend      = capex;
            if (src.hubs > 0)
            {
                const float all  = capex + src.capex;
                const float with = (net - src.bill_cut) / all;
                if (with > plain)
                {
                    take_depot = true;
                    spend      = all;
                    return with;
                }
            }
            return plain;
        };

        // BL-1187: the producer index describes the buildings when it was
        // built; an earlier corp this tick may have switched, idled, resumed
        // or built since. Forget it (the haul memo stays — markets and nodes
        // do not move inside the walk), so this corp sees what stands now.
        if (reach_ctx)
            input_reach_invalidate(*reach_ctx);
        standing_ctx.reset(); // BL-1183: likewise the standing construction draw
        pending_ctx.reset();  // BL-1442: likewise the pending output
        coming_ctx.reset();   // BL-1981: and the buildings to come
        coming_for = corp;    // ... as this actor may see them

        // BL-1401: the champion's state-industry branch (BL-1296) RETIRED. A
        // champion no longer dials its nation's buildings: the nation is its own
        // actor in this same walk, and dials them itself.
        //
        // This actor is evaluating: tick down its buildings' dial cooldowns.
        for (const entity_id bid : *actor.assets)
        {
            const auto bit = w.buildings.find(bid);
            if (bit != w.buildings.end() && bit->second.ai_cooldown > 0)
                --bit->second.ai_cooldown;
        }

        const float jitter  = corp_personality_jitter(corp, p.personality_seed);
        const float floor_  = corp_reserve_floor(w, reg, corp, p);
        // Should-Have buffer (BL-203): cash reserved for feeding this corp's
        // own running processors, ahead of any Nice-to-Have (build/survey)
        // spend — the concrete "a lower bucket may never starve a higher
        // one" enforcement for the only bucket that carries capex.
        const float should_have_buffer = corp_should_have_buffer(w, reg, report, corp);
        const float nice_to_have_floor = floor_ + should_have_buffer;
        // BL-1980 (AI_OPPONENT.md § 11, "A rival saves for its Launchpad"): what its plants
        // must leave in hand this evaluation, 0 when it is not saving.
        const float pad_saving = actor.is_nation ? launchpad_saving(w, corp, space_ground, p) : 0.0f;

        std::vector<candidate> cands;

        // BL-1205 (scorer cost at density): every candidate block below, up to
        // the greedy selection, is a READ of the building set, the population
        // centres and the tiles — the writes they make are the logistics caches
        // (reach fields, A* paths, the haul memo) and nothing the placement
        // rule reads. So one province_ceiling_scope spans the whole stretch:
        // each can_place_in_world call reads the province ceilings, the standing
        // counts and the tile occupancy from one building walk instead of
        // walking the building set (and every population centre) per candidate.
        // Same answers (province.hpp § province_ceiling_scope); it closes before
        // the greedy loop, which is where this corp's commands write the world.
        std::optional<province_ceiling_scope> candidate_scope;
        candidate_scope.emplace(w);
#ifndef NDEBUG
        // Guard the scope's read-only contract: a candidate block that adds or
        // removes a building inside the stretch would leave the memo stale with
        // no error. Checked (debug builds) when the scope closes.
        const std::size_t scope_buildings_at_open = w.buildings.size();
#endif

        // BL-1227, the chain start (AI_OPPONENT.md § 11, Ben 2026-10-07/08):
        // PRIVATE to this corporation and to THIS evaluation — both die at the
        // end of it (no memory across evaluations). `held_mines` are this corp's
        // mine candidates the zero-bid veto stopped; `refused_draw` is the
        // prospective input draw of this corp's own processor candidates refused
        // ONLY because that input is not obtainable, keyed (market, good). Never
        // the player's corp, even under spectate.
        struct held_mine
        {
            candidate c;
            entity_id market = null_entity;
        };
        std::vector<held_mine>                              held_mines;
        std::map<std::pair<entity_id, std::size_t>, float> refused_draw;
        const bool chain_start_eligible = !actor.is_player;

        // ---- Build candidates: surveyed, deposit-bearing tiles, top-M ------
        // Site ranking is precomputed once per tick above (BL-253); only the
        // per-corp filter (tech gate, logistics reach) and scoring run here.
        {
            // Known accepted divergence (BL-162): estimate_prospective_profit
            // (world/building_profit.hpp) is the same model done properly — it takes
            // opex through compute_building_opex, so it carries habitability-scaled
            // wages and the depletion taper, which the inline scorer below omits.
            // Deliberately NOT switched: it would move AI build scoring, hence world
            // evolution, hence every blessed golden, for no player-visible gain.
            const building_economics& ex = reg.economics(building_type::extraction_site);
            std::vector<extraction_trace_row>* const ext_trace = corp_extraction_trace_sink();
            for (const extraction_site& s : ranked_sites)
            {
                // BL-1227 diagnosis: write-only, null outside a probe.
                const auto trace = [&](extraction_trace_outcome o, float tnet, float tscore) {
                    if (ext_trace != nullptr)
                        ext_trace->push_back({tick, corp, s.tile, s.target, o, tnet, tscore});
                };
                // Deliberately checked WITHOUT the seam's logistics-reach budget
                // (BL-379 gave the muster-base candidate parity; this site keeps
                // the default-disabled reach on purpose): enforcing it here would
                // reshuffle which economic builds every rival attempts, hence
                // world evolution, hence every blessed golden — the same
                // no-player-visible-gain call as the BL-162 note above. A pick
                // the seam refuses as out_of_range costs one wasted seam call
                // and no build slot (APPLY THEN COUNT, below).
                if (!placement_rules::can_place_in_world(w, s.tile, building_type::extraction_site, s.target))
                {
                    trace(extraction_trace_outcome::placement, 0.0f, 0.0f);
                    continue;
                }
                const tile_component& tc  = w.tiles.at(s.tile);
                const std::size_t     ri  = static_cast<std::size_t>(s.target);
                const float           wf  = 0.5f; // construct_building staffs at 0.5
                // BL-436: same conversion as the tick. A raw richness made the
                // scorer expect ~50x the revenue a site actually delivers.
                // BL-1198/BL-1199: a Well or Wharf runs at the typical-deposit rate.
                const float rich          = placement_rules::is_depositless_site(w, s.tile, s.target)
                    ? placement_rules::depositless_rate_scalar(s.target)
                    : richness_rate_scalar(ex, tc.resource_deposit[ri]);
                // BL-1227 (idle mines; AI_OPPONENT.md, "An extraction candidate
                // is priced at the rank it would take"): the new site joins the
                // stack already working this deposit, at its BOTTOM. Every rank
                // now yields in full (PRODUCTION.md § Building stacks; Ben,
                // 2026-10-26), so the scalar reads 1. Priced at rank 1 under the
                // retired decay, the scorer stacked up to 85 sites on one
                // tile whose deep members earned about a tenth of their running
                // cost, and the loss reflex then idled them. The rank is BL-162's
                // own model (placement_rules::prospective_stack_rank, what
                // estimate_prospective_profit prices a hypothetical at), not a
                // second copy. It scales the OUTPUT only — revenue and the glut
                // forecast's added supply; a deep site's upkeep and wages are
                // a first site's.
                // One scan of the buildings serves the rank and the method below; the rank is
                // prospective_stack_rank's own definition, members + 1.
                const std::vector<entity_id> mates = placement_rules::stack_members(
                    w, s.tile, building_type::extraction_site, s.target);
                const float stack_scalar  = placement_rules::stack_output_scalar(
                    static_cast<int>(mates.size()) + 1);
                const float price         = local_price(w, s.tile, ri);
                // A new mine is dug by hand (Ben, 2026-12-17: a method is a mine of its own, built
                // over a hand-dug one by the upgrade candidate), so it takes no method's arithmetic.
                const recipe* const joined = nullptr;
                float joined_scalar = 1.0f, joined_cost = 0.0f, joined_weight = 0.0f;
                if (joined != nullptr)
                    if (const auto jm = w.markets.find(market_for_tile(w, s.tile)); jm != w.markets.end())
                    {
                        const float hand = ex.base_rate * rich * wf * (1.0f - tc.hazard_level) * stack_scalar;
                        const float fill = extraction_method_shelf_fill(
                            w, reg, jm->second, *joined, hand + extraction_stack_root(w, reg, s.tile, s.target));
                        joined_scalar = extraction_method_scalar(*joined, fill);
                        joined_cost   = extraction_method_input_cost(w, reg, jm->second, *joined, hand, fill);
                        for (std::size_t r = 0; r < resource_count; ++r)
                            joined_weight += extraction_method_need(*joined, r, hand) * fill
                                           * lp_haul_weight(static_cast<resource_type>(r));
                    }
                // TILES.md § Terrain as a throughput quantity: the tick's landform bonus.
                const float terrain       = terrain_bonus::extraction_scalar(tc, s.target, placement_rules::is_depositless_site(w, s.tile, s.target));
                const float revenue       = ex.base_rate * rich * wf * (1.0f - tc.hazard_level)
                                          * stack_scalar * joined_scalar * terrain * price;
                const float net           = revenue - joined_cost
                                          - reg.building_maintenance(building_type::extraction_site, s.target, 0) - ex.base_wage * wf;
                if (net <= 0.0f)
                {
                    trace(extraction_trace_outcome::net_le0, net, 0.0f);
                    continue; // never build into an expected loss
                }
                // BL-1183 (ceiling stalls construction): never start a site
                // whose materials it cannot get — it would sit paused, paying
                // its upkeep, while the shelf it waits on serves no one.
                if (!construction_materials_obtainable(w, reg, reach(), standing(), s.tile,
                                                       building_type::extraction_site, s.target,
                                                       no_recipe))
                {
                    trace(extraction_trace_outcome::materials, net, 0.0f);
                    continue;
                }
                // BL-709 / NR-592: capex is now CASH PLUS MATERIALS PLUS the
                // capacity the project will draw. It feeds both `c.score` (via
                // the net^2/capex curve) and `c.spend` (the solvency gate), so
                // a rival now prefers the site whose materials are cheap and
                // reserves against what the build will really cost it.
                //
                // THIS MOVES NUMBERS, and knowingly: every economy golden
                // records a world evolved under a materials-blind scorer. Ben
                // scheduled it with this item precisely because the shared
                // capacity pool makes the blindness a correctness problem
                // rather than a missed opportunity.
                // BL-1066: the shared figure the gate charges — flat cost,
                // materials and capacity, times the site's build ticks.
                const float capex = std::max(1.0f, construction_capex(
                    w, reg, s.tile, building_type::extraction_site, s.target, no_recipe));

                // Predictive spending (BL-203): forecast this build's added
                // supply against the local market's PUBLIC demand over its
                // construction horizon + one clearing pass, so the corp does
                // not build into its own glut. Visibility-honest: reads only
                // market_component.supply/demand, the same public aggregates
                // export_corp_blackboard shows a rival (BL-068).
                const float added_rate = ex.base_rate * rich * wf * (1.0f - tc.hazard_level)
                                       * stack_scalar * joined_scalar * terrain;
                const int   horizon    = authored_build_ticks(ex) + p.forecast_clearing_ticks;
                float       glut       = forecast_glut_multiplier(w, s.tile, s.target, added_rate, horizon, p, &pending_out());
                // BL-1227, the chain start (AI_OPPONENT.md § 11): a mine vetoed
                // ONLY by the zero-bid rule is held back, not dropped — it is
                // admitted below iff this same corporation, in this same
                // evaluation, refuses one of its own processor candidates for
                // want of this good in this market. Lifted, it scores on the
                // ordinary estimate with no forecast penalty (a bid with no
                // posted quantity, as the silenced want), and nothing else.
                bool held = false;
                if (glut <= 0.0f)
                {
                    const bool zero_bid = zero_bid_veto_at(w, s.tile, s.target, std::max(1, p.cadence_k));
                    if (ext_trace != nullptr)
                    {
                        // Recorded as the veto branch; a held mine the chain
                        // start then lifts shows in report.chain_start_lifts.
                        extraction_trace_outcome o = extraction_trace_outcome::veto_ratio;
                        if (zero_bid)
                        {
                            const auto vm = w.markets.find(market_for_tile(w, s.tile));
                            o = (vm != w.markets.end() && vm->second.supply[ri] > 0.0f)
                                    ? extraction_trace_outcome::veto_listed
                                    : extraction_trace_outcome::veto_dead;
                        }
                        trace(o, net, 0.0f);
                    }
                    if (!chain_start_eligible || !zero_bid)
                        continue; // forecast hard glut — veto, do not even enumerate
                    held = true;
                    glut = 1.0f;
                }

                candidate c;
                c.cmd.tick   = tick;
                c.cmd.corp   = corp;
                c.cmd.verb   = corp_verb::build;
                c.cmd.tile   = s.tile;
                c.cmd.type   = building_type::extraction_site;
                c.cmd.target = s.target;
                // BL-417 STEP 2 (Ben, 2026-09-01, ruling on NR-769): the score is
                // RETURN ON CAPITAL PER TICK — `net / capex` — and nothing else.
                //
                // It was `net^2 / capex`, which reads as capital efficiency and
                // behaves as a margin bias: doubling the margin quadruples the
                // score, doubling the cost only halves it. Step 1 (BL-417,
                // 2026-08-17) made the expression say that out loud and left the
                // decision open. This is the decision.
                //
                // WHY IT HAD TO GO, and it is measured rather than argued:
                // AI_OPPONENT.md § Selection must be scale-free says a cheap good
                // can never win an ABSOLUTE contest however badly the world needs
                // it — and `net^2 / capex` is an absolute contest. BL-712 put
                // `Power Generation` and `Construction` in front of the scorer for
                // the first time (168 and 430 candidates, against zero before) and
                // the scorer refused them anyway, peaking at 31.9 and 105.3 against
                // Advanced Fabrication's 1884. BL-711 left the same fingerprint
                // from the other side: peat reaches the scorer, both its slots are
                // placeable, and it still never gets a site. Two independent fixes
                // both ran into the same wall one level down, which is what made
                // this the curve's problem rather than theirs.
                //
                // A RATE, WITH A UNIT. `net / capex` is credits per tick per credit
                // of capital — dimension 1/tick — so a rival now ranks builds by
                // how fast capital comes back, not by how fat the margin is. The
                // multipliers are unchanged and still unitless: focus_weight is the
                // corp's specialist premise, jitter is its personality, glut is the
                // forecast veto.
                //
                // THE GOLDEN RESHUFFLE IS THE POINT, not a side effect: every
                // blessed golden recorded a world evolved under the quadratic, and
                // this item was held for as long as it was precisely because
                // nobody wanted to pay that. Measured distribution over one
                // industrial warm start, 15,549 build candidates — quadratic
                // median 13.54 / max 1884.33, linear median 0.106 / max 2.81.
                {
                    // BL-1843: the site's bill comes off its net; a site with no haul
                    // route is not a candidate; a depot is taken where it cuts the bill.
                    const auto src = source_capex(s.tile, building_type::extraction_site, s.target,
                                                  added_rate * lp_haul_weight(s.target) + joined_weight);
                    if (!src.reachable)
                    {
                        trace(extraction_trace_outcome::no_chain, net, 0.0f);
                        continue;
                    }
                    bool take_depot = false;
                    float spend = capex;
                    const float rate = sourced_score(net, capex, src, take_depot, spend);
                    c.needs_source  = take_depot;
                    c.chain_hubs    = take_depot ? 1 : 0;
                    c.depot_tile    = take_depot ? src.depot : null_entity;
                    c.score  = rate * focus_weight(actor.focus, corp_verb::build) * jitter * glut;
                    c.spend  = spend;
                }
                c.glut_rate    = added_rate;
                c.glut_horizon = horizon;
                c.reason = corp_decision_reason::best_build;
                c.bucket = bucket_for_reason(c.reason);
                if (held)
                    held_mines.push_back({c, market_for_tile(w, s.tile)});
                else
                {
                    trace(extraction_trace_outcome::emitted, net, c.score);
                    cands.push_back(c);
                }
            }
        }

        // ---- Build candidates: a processing facility on the corp's own ground -
        //
        // BL-439. Until 2026-08-17 this scorer emitted `corp_verb::build` from
        // exactly two places — the extraction loop above and the muster base
        // below — so a rival owned only the processors it was GENERATED with,
        // for the whole campaign. Three shipped claims rested on that not being
        // true (NR-265/266/267): "the AI prefers mines" read as a scoring-curve
        // artefact when it was structural; BL-436's calibration narrative
        // explained a collapse by corps building processors, which they cannot
        // do; and BL-428's chain-depth ladder had exactly one climber.
        //
        // The seam was never the problem: corp_command/construct_building build
        // a processor, recipe and all, when a command asks for one (BL-388). The
        // scorer simply never asked.
        // The grid measure, shared by the build walk below and the upgrade candidate.
        // BL-1485 (power grid measure; Ben, 2026-11-04: "fix the measure,
        // keep the rule") under BL-1232 (power plants per grid;
        // AI_OPPONENT.md, "A power-plant candidate is priced against its
        // grid's shortfall"). Power moves only within its grid (LOGISTICS.md
        // § 3a), so a generator is a candidate only where the grid its
        // listings FEED is short: the grid's actual draw over the output of
        // the plants feeding it, standing and under construction. The
        // measure is the charter walk's own (`body_power_grid_gap`,
        // corporation_generation.hpp), read as the grid runs - not a second
        // copy. Without it the forecast never vetoes a power build: power
        // carries no posted demand (its draw is an upkeep bid), so the glut
        // test reads "a buyer exists" and stops there. Read fresh for each
        // evaluating actor (an earlier actor's build this tick is a plant
        // under construction by now), memoised per body for this actor
        // only. The candidate stands on the actor's own ground, so the grid
        // it asks after is the one its own listings would feed. Where power
        // is not sized per grid nothing here is read.
        std::map<entity_id, std::set<std::uint32_t>> short_grids_of;
        // Each counted grid's gap (need less output), read with the set above: a
        // generator's forecast is sized at what its grid is short of (below).
        std::map<std::pair<entity_id, std::uint32_t>, float> grid_gap_of;
        // A GENERATOR'S FORECAST IS ITS GRID (AI_OPPONENT.md, "A power-plant candidate is
        // priced against its grid's shortfall"; Ben 2026-12-11, power is an input): power
        // stores only to a cap, so a plant whose grid draws less than it makes runs down
        // to the draw (store_run_limit) and never piles a glut on a shelf. The glut
        // forecast - listed supply plus a run over a horizon, against posted demand - is a
        // storable good's test; for a generator on a grid the measure above counts short,
        // that measure (plants under construction included) is the whole forecast. Read
        // only after grid_is_short has filled the memo for this body.
        const auto feeds_short_grid = [&](entity_id gbody, entity_id gtile, resource_type out) -> bool {
            return power_per_grid && out == resource_type::power
                && grid_gap_of.count(std::make_pair(gbody, tile_feed_power_grid(w, gtile))) != 0;
        };
        const auto grid_is_short = [&](entity_id gbody, entity_id gtile) -> bool {
            auto it = short_grids_of.find(gbody);
            if (it == short_grids_of.end())
            {
                std::set<std::uint32_t> grids;
                std::map<std::uint32_t, std::pair<float, float>> need_out;
                (void)body_power_grid_gap(w, reg, gbody, power_plant_output, grids, nullptr, &need_out,
                                          actor.is_nation ? actor.id : null_entity); // own buildings live
                // A dark grid (no generator feeding it) is short however small - the
                // measure's own rule since 2026-12-11 (PRODUCTION.md § Power is an input).
                for (const std::uint32_t g : grids)
                    if (const auto nit = need_out.find(g); nit != need_out.end())
                        grid_gap_of[std::make_pair(gbody, g)] = std::max(0.0f, nit->second.first - nit->second.second);
                it = short_grids_of.emplace(gbody, std::move(grids)).first;
            }
            const std::uint32_t g = tile_feed_power_grid(w, gtile); // the grid its listings feed
            return g != 0 && it->second.count(g) != 0;
        };
        {
            const building_economics& pe = reg.economics(building_type::processing_facility);

            // SITING. A processor is not sited by a deposit, so `ranked_sites`
            // offers it nothing — it needs its own rule, and the corp's OWN
            // asset tiles are the legible one: same body, so the same stockpile
            // pool its extraction feeds; same tile, so the same market; and
            // O(assets) rather than another O(tiles) scan. Nothing stops two
            // buildings sharing a tile (only the launchpad is capped), so this
            // is a real placement, not a workaround.
            //
            // One processor per tile, deliberately: without it a corp would
            // stack processors on its best tile every evaluation. Collected in
            // the same single walk that finds the tiles.
            std::vector<entity_id> own_tiles;
            std::vector<entity_id> tiles_with_processor;
            own_tiles.reserve(actor.assets->size());
            for (const entity_id bid : *actor.assets)
            {
                const auto bit = w.buildings.find(bid);
                if (bit == w.buildings.end())
                    continue;
                if (bit->second.type == building_type::processing_facility)
                    tiles_with_processor.push_back(bit->second.tile);
                // BL-1401 (own ground): a building that stands abroad (a
                // corporation's, from generation) offers no site — the door
                // refuses any build off the actor's own nation's tiles.
                if (on_own_ground(bit->second.tile))
                    own_tiles.push_back(bit->second.tile);
            }
            // Sorted + deduped so the candidate order is a function of the world,
            // not of insertion history — the same determinism contract
            // rank_extraction_sites keeps for the extraction half.
            std::sort(own_tiles.begin(), own_tiles.end());
            own_tiles.erase(std::unique(own_tiles.begin(), own_tiles.end()), own_tiles.end());
            std::sort(tiles_with_processor.begin(), tiles_with_processor.end());

            const int   n_recipes = reg.play_recipe_count(building_type::processing_facility);
            const float wf        = 0.5f; // construct_building staffs at 0.5, as above
            const float batches   = pe.base_rate * wf;

            // STARTUPS (Ben, 2026-11-16; NATIONS.md § 3, "A rival starts new industries"): the
            // products this nation's own ground already makes, standing or building - a method of
            // any other product is a new industry. One startup an evaluation.
            const bool startups_on = industry_startup_enabled() && actor.is_nation && !actor.is_player;
            std::set<std::string> own_groups;
            if (startups_on)
                for (const entity_id bid : *actor.assets)
                    if (const auto bit = w.buildings.find(bid);
                        bit != w.buildings.end() && bit->second.type == building_type::processing_facility
                        && !bit->second.decommissioned)
                        if (const recipe* orc = reg.get_recipe(bit->second.recipe); orc != nullptr)
                            own_groups.insert(orc->group);
            bool startup_taken = false;

            for (const entity_id tile : own_tiles)
            {
                // A PLANT THAT EATS THE GLUT (BL-1651; Ben, 2026-11-15, "processors that eat the
                // glut"): a tile already standing one of its processors is no site for a SECOND -
                // save, for a nation, a method whose input its own market holds in glut: listed
                // supply, with the plants building there, beyond posted demand by the plant's
                // whole draw. The rich nation's mines are refused for want of a buyer; this is
                // the buyer it may build. Joining a stack of its product, it prices the stack's
                // own method (PRODUCTION.md § One building per product: one method per stack).
                const bool stacked = std::binary_search(tiles_with_processor.begin(),
                                                        tiles_with_processor.end(), tile);
                if (stacked && !actor.is_nation)
                    continue;
                const auto tit = w.tiles.find(tile);
                if (tit == w.tiles.end())
                    continue;
                const entity_id body = tit->second.body;

                // BL-1234: a NEW processor is judged and priced on supply
                // alone; the shelf is the stock clause's one source (BL-1265:
                // corporations hold no pools), read only to price a REFUSED
                // candidate for the chain start (BL-1227).
                const stockpile_component* pool = nullptr;
                const entity_id mid = market_for_tile(w, tile);

                // RECIPE CHOICE. Walk the BROWSE space (this era's roster) and
                // cross to the ABSOLUTE id through recipe_id(name) — the two id
                // spaces recipe_registry.hpp keeps apart, and the exact crossing
                // NR-254 caught the build door getting wrong.
                //
                // Each surviving recipe is priced by `estimate_prospective_profit`
                // (BL-162) rather than by the inline revenue-minus-wages sum the
                // extraction candidate above uses. That inline model is kept
                // there ONLY because switching it would move every blessed
                // golden for no player-visible gain (the BL-162 note). This
                // candidate is new, so it has no golden to protect and no reason
                // to inherit the weaker model: the proper one takes opex through
                // compute_building_opex, so it carries habitability-scaled wages,
                // real input cost at local prices, and the BL-193 stack share.
                //
                // What it still does NOT model is input STARVATION — it prices a
                // full run. Measured at 30.9% of processing building-ticks
                // (NR-266), so this remains an over-estimate; the INPUT ACCESS
                // gate below (BL-1187) is the guard against the worst of it.
                //
                // ONE BUILDING PER PRODUCT (Ben, 2026-11-11): `group` now names the
                // product building ("Steel Mill", "Power Plant"), so "per group" is
                // the best METHOD per PRODUCT - one candidate a product.
                //
                // BL-712: the best is kept PER GROUP, not once. A single argmax
                // over net margin is a category exclusion rather than a ranking
                // (AI_OPPONENT.md § Selection must be scale-free): margins span
                // three orders, so `power` at net 3.98 could never out-rank
                // price-ceiled `computers` at net 290 and NO rival ever built a
                // plant, in any world, at any time. `recipe::group` is the
                // category the design already authors (BL-434) — "Power
                // Generation" is its own — so the
                // pre-filter now narrows WITHIN a group and hands every group to
                // the scorer, which is what the scorer is for.
                //
                // std::map, so the emission order below is the group's collation
                // order rather than registry-walk order — a function of the
                // roster, not of iteration.
                std::map<std::string, std::pair<uint16_t, float>> product_best;
                std::set<uint16_t> startup_rids; // methods admitted on this tile as a startup
                // Ben, 2026-12-17: an upgrade's building costs more than the one below it, so
                // a product's methods are ranked on net per credit of their tier, not on net.
                const auto beats = [&reg](uint16_t rid, float net, const std::pair<uint16_t, float>& held) {
                    const float a = net / reg.tier_cost_factor(rid);
                    const float b = held.second / reg.tier_cost_factor(held.first);
                    return a > b || (a == b && rid < held.first);
                };
                for (int i = 0; i < n_recipes; ++i)
                {
                    const recipe&  rc  = reg.play_recipe_at(building_type::processing_facility, i);
                    const uint16_t rid = reg.recipe_id(rc.name);
                    const recipe*  abs = reg.get_recipe(rid);
                    if (abs == nullptr)
                        continue; // the name did not round-trip; never emit it

                    // BL-692: BL-428's growth gate used to sit here, skipping any
                    // recipe deeper than the corp had reached. construct_building
                    // no longer refuses on depth, so mirroring it here would make
                    // the scorer stricter than the seam it is predicting. The
                    // candidates are still visited in registry order, so admitting
                    // more of them changes WHAT is considered, never the ORDER.

                    // BL-588's tech gate — now the only lock asked here rather
                    // than discovered at the seam: construct_building refuses a
                    // tech-locked recipe, so a candidate that can only ever be
                    // refused costs a build slot to learn nothing.
                    // NR-1229 trace (observability only; armed by a harness): this method's fate.
                    nation_build_tally::proc_trace* sct =
                        (actor.is_nation && proc_trace_armed())
                            ? &nation_build_tally_log()[actor.id].by_product[static_cast<int>(primary_output(*abs))]
                            : nullptr;
                    if (sct != nullptr) ++sct->visit;
                    if (!recipe_unlocked(w, reg, corp, rid))
                    { if (sct != nullptr) ++sct->locked; continue; }
                    // The body's air (Ben, 2026-10-09): construct_building refuses
                    // a propellant route the body cannot run.
                    if (!recipe_runs_at_tile(w, *abs, tile))
                    { if (sct != nullptr) ++sct->air; continue; }
                    // ONE METHOD PER STACK (Ben, 2026-11-11; PRODUCTION.md § One
                    // building per product): only the glut-eater below reaches a tile
                    // standing one of this actor's processors, and it prices the
                    // stack's own method - so the build door's seating rule never
                    // changes what a candidate was priced at.
                    // BL-1485: a generator only where its grid is short (above).
                    // Inside the argmax, as the forecast veto is (BL-1227), so a
                    // refused generator never claims its group's slot.
                    if (power_per_grid
                        && abs->outputs[static_cast<std::size_t>(resource_type::power)] > 0.0f
                        && !grid_is_short(body, tile))
                        { if (sct != nullptr) ++sct->grid; continue; }
                    if (stacked)
                    {
                        // The glut-eater (above): the stack's own method where its product
                        // already stands here, and an input its own market holds in glut.
                        if (const std::uint16_t m = product_stack_method(w, reg, tile, rid);
                            m != no_recipe && m != rid)
                            continue;
                        // UPGRADES ARE BUILDINGS (Ben, 2026-12-17): where one would trade a
                        // plant in, the upgrade candidate below weighs it, on the gain.
                        if (trade_in_building(w, reg, tile, building_type::processing_facility,
                                              primary_output(*abs), rid) != null_entity)
                            continue;
                        const auto gm = mid != null_entity ? w.markets.find(mid) : w.markets.end();
                        if (gm == w.markets.end())
                            continue;
                        const pending_output_map& pend = pending_out();
                        bool eats = false;
                        for (std::size_t r = 0; r < resource_count && !eats; ++r)
                        {
                            const float draw = abs->inputs[r] * batches;
                            if (!(draw > 0.0f))
                                continue;
                            float pending = 0.0f;
                            if (const auto pit = pend.find(std::make_pair(mid, r)); pit != pend.end())
                                pending = pit->second;
                            const float spare = gm->second.supply[r] + pending - std::max(0.0f, gm->second.demand[r]);
                            eats = std::isfinite(spare) && spare >= draw;
                        }
                        if (!eats)
                        { if (sct != nullptr) ++sct->stacked; continue; }
                    }

                    // INPUT ACCESS (BL-1187, build only what runs). A processor
                    // with an input it cannot obtain is an immediate loss-maker, so
                    // each input must have enough SPARE output from producers
                    // within reach (the same market, or a lane the dispatcher's
                    // own export gate would ship). Opening stock alone does not
                    // make a chain run.
                    //
                    // BL-1234 (settle scorer starves; AI_OPPONENT.md § a build is
                    // judged on supply, not stock): for a NEW processor the gate is
                    // the SUPPLY clause alone — spare reachable output covering the
                    // plant's draw at t_idle, the same sized test generation places
                    // by (`input_supply_covers` per input — the clause
                    // `recipe_inputs_supplied` asks, input_reach.hpp). A shelf with
                    // nothing replacing it is opening stock being drawn down: on
                    // seed 0 one steel shelf at negative spare admitted 63 builds in
                    // eight ticks. The stock clause still counts where a plant
                    // already stands and keeps its recipe (a resume); a recipe
                    // switch — the chase and the reflex rescue — adds a draw and
                    // is judged on supply too (Ben, 2026-10-09).
                    //
                    // And PRICED by the same clause: each input at the landed cost
                    // of the cheapest producer the supply clause found, never the
                    // local posted price a glut on the shelf would quote — the
                    // shelf is not what feeds the plant once it is drawn down.
                    // Resume and recipe switch keep the OBTAINABLE pricing.
                    //
                    // BL-1442 (post-capacity starvation; PRODUCTION.md § A new
                    // plant buys at its own market's price): and the plant's OWN
                    // shelf must offer the input at a price a plant pays. A
                    // processor buys only off its own market, at that market's
                    // posted price, and declines over the fair-price ceiling
                    // (run_processing, BL-1172). Where the input already sits
                    // over the ceiling there, the market is short of it beyond
                    // what any plant pays, and a new plant only joins the plants
                    // already starving on it. A public price, and the ceiling
                    // every draw reads.
                    const market_component* own_mkt = nullptr;
                    if (mid != null_entity)
                        if (const auto omit = w.markets.find(mid); omit != w.markets.end())
                            own_mkt = &omit->second;
                    std::array<float, resource_count> input_cost{};
                    bool supplied = true;
                    for (std::size_t r = 0; r < resource_count && supplied; ++r)
                    {
                        if (!(abs->inputs[r] > 0.0f))
                            continue;
                        float landed = -1.0f;
                        // MARKETS.md § An empty shelf imports: an input its own shelf
                        // holds none of arrives from outside, priced at the ceiling.
                        if (input_imports(w, reg, mid, r))
                        {
                            input_cost[r] = import_unit_cost(w, reg, mid, r);
                            continue;
                        }
                        const bool cover_ok = input_supply_covers(w, reg, reach(), mid, r,
                                                       abs->inputs[r] * batches,
                                                       null_entity, &landed)
                                && landed >= 0.0f;
                        const bool ceil_ok = cover_ok && (own_mkt == nullptr
                                    || shelf_admits(*own_mkt, r, reg.price_band().reservation_mult,
                                                    /*off_buys=*/true));
                        if (sct != nullptr && !ceil_ok)
                        { ++(cover_ok ? sct->ceiling : sct->supply); ++sct->shorts[static_cast<int>(r)]; }
                        else if (sct != nullptr && actor.is_nation && own_mkt != nullptr
                                 && !(own_mkt->supply[r] >= market_plant_draw(reach(), mid, r) + abs->inputs[r] * batches))
                        { ++sct->arrive; ++sct->shorts[static_cast<int>(r)]; }
                        supplied = input_supply_covers(w, reg, reach(), mid, r,
                                                       abs->inputs[r] * batches,
                                                       null_entity, &landed)
                                && landed >= 0.0f
                                && (own_mkt == nullptr
                                    || shelf_admits(*own_mkt, r, reg.price_band().reservation_mult,
                                                    /*off_buys=*/true))
                                // SUPPLY THAT ARRIVES (BL-1651, 2026-11-15; NATIONS.md § 3, "Each
                                // build is asked of the world the last one left"): a nation's new
                                // plant needs its OWN market's last month of listed supply - made
                                // there or hauled in - to cover what every plant there will draw of
                                // the input, standing and building, and its own draw besides. The
                                // supply clause reads spare anywhere a leg reaches, and the haul does
                                // not always bring it: measured on seeds 0 and 46, the uncapped settle
                                // stacked steel mills on one market's coal - demand there 27 -> 257 a
                                // month, the shelf drained - and 57 and 34 mills starved at the
                                // handoff. A price lags the mills still building; their draw does not.
                                && (own_mkt == nullptr || !actor.is_nation
                                    || own_mkt->supply[r] >= market_plant_draw(reach(), mid, r)
                                                             + abs->inputs[r] * batches);
                        input_cost[r] = landed;
                    }
                    // A startup answers a BUILDING's want, not a household's (NR-1231, tuned
                    // 2026-11-17): some plant at its market draws the product, standing or
                    // building, starved or not; or the ceiling silenced a plant's bid for it;
                    // or an off-book want - a pad's lump, upkeep - is held there. Ordinary
                    // goods with only a household bid are left to the ordinary walk.
                    const auto building_wants = [&](resource_type out) {
                        const std::size_t o = static_cast<std::size_t>(out);
                        return market_plant_draw(reach(), mid, o) > 0.0f
                            || (own_mkt != nullptr
                                && (own_mkt->hauler_want[o] > 0.0f
                                    || unposted_bid_held(*own_mkt, o, w.current_econ_tick,
                                                         std::max(1, p.cadence_k))));
                    };
                    if (!supplied && startups_on && !startup_taken && !stacked && mid != null_entity
                        && own_groups.count(abs->group) == 0 && building_wants(primary_output(*abs)))
                    {
                        // A STARTUP (Ben, 2026-11-16): a product this nation makes nowhere, admitted
                        // without spare input. Priced as the chain start is - each input at the posted
                        // price where it cannot be had - and asked every other test below: a profit
                        // once fed, its output's buyer, placement, materials, the solvency gate.
                        (void)recipe_inputs_obtainable(w, reg, reach(), mid, pool, *abs,
                                                       batches, null_entity, input_cost);
                        const resource_type srt = primary_output(*abs);
                        const building_profit sbp = estimate_prospective_profit(
                            w, reg, tile, building_type::processing_facility, srt, rid,
                            nullptr, &input_cost);
                        const float s_rate = abs->outputs[static_cast<std::size_t>(srt)] * batches;
                        const int   s_hz   = authored_build_ticks(pe) + p.forecast_clearing_ticks;
                        if (sbp.has_data && sbp.net() > 0.0f
                            && forecast_glut_multiplier(w, tile, srt, s_rate, s_hz, p, &pending_out()) > 0.0f)
                        {
                            const float sn = sbp.net();
                            auto slot = product_best.find(abs->group);
                            if (slot == product_best.end()
                                || beats(rid, sn, slot->second))
                            {
                                product_best[abs->group] = std::make_pair(rid, sn);
                                startup_rids.insert(rid);
                            }
                            continue;
                        }
                    }
                    if (!supplied)
                    {
                        // BL-1227, the chain start (§ 11): refused ONLY for an
                        // input it cannot get (since BL-1234, a new processor's
                        // input gate is the SUPPLY clause)? Then everything else
                        // the candidate must pass — a profit at its inputs'
                        // posted cost, placement, its output's forecast, its
                        // materials — is asked, and if all pass, its draw of each
                        // input supply does not cover is this corp's private bid
                        // on it in this market for the rest of this evaluation.
                        if (!chain_start_eligible || mid == null_entity)
                            continue;
                        // Priced as the chain start was ruled: OBTAINABLE cost,
                        // the posted price for an input it cannot get.
                        (void)recipe_inputs_obtainable(w, reg, reach(), mid, pool, *abs,
                                                       batches, null_entity, input_cost);
                        const resource_type ort = primary_output(*abs);
                        const building_profit rbp = estimate_prospective_profit(
                            w, reg, tile, building_type::processing_facility, ort, rid,
                            nullptr, &input_cost);
                        if (!rbp.has_data || rbp.net() <= 0.0f)
                            continue;
                        if (!placement_rules::can_place_in_world(w, tile, building_type::processing_facility, ort))
                            continue;
                        const float out_rate = abs->outputs[static_cast<std::size_t>(ort)] * batches;
                        const int   out_hz   = authored_build_ticks(pe) + p.forecast_clearing_ticks;
                        if (forecast_glut_multiplier(w, tile, ort, out_rate, out_hz, p, &pending_out()) <= 0.0f)
                            continue;
                        if (!construction_materials_obtainable(w, reg, reach(), standing(), tile,
                                                               building_type::processing_facility, ort, rid))
                            continue;
                        for (std::size_t r = 0; r < resource_count; ++r)
                        {
                            const float in = abs->inputs[r];
                            if (!(in > 0.0f))
                                continue;
                            if (!input_imports(w, reg, mid, r)
                                && !input_supply_covers(w, reg, reach(), mid, r, in * batches, null_entity))
                                refused_draw[std::make_pair(mid, r)] += in * batches;
                        }
                        continue;
                    }

                    const resource_type    rt = primary_output(*abs);
                    // Priced on what the inputs would COST it here (BL-1187),
                    // not on the posted price of a shelf it may not draw.
                    // BL-1981 (price ahead): and at the prices it and the plants to come will leave,
                    // save a generator on a short grid, which is judged on its grid, as below.
                    const bool priced_ahead = mid != null_entity && !feeds_short_grid(body, tile, rt);
                    const building_profit bp = priced_ahead
                        ? works_ahead(tile, mid, rid, *abs, batches, input_cost)
                        : estimate_prospective_profit(w, reg, tile, building_type::processing_facility, rt, rid,
                                                      nullptr, &input_cost);
                    if (!bp.has_data)
                    { if (sct != nullptr) ++sct->nodata; continue; }
                    if (priced_ahead && !clears_margin(bp))
                    { if (sct != nullptr) ++sct->net; continue; }
                    // BL-1227 (review round 1): the forecast HARD VETO runs here,
                    // inside the argmax, so a vetoed recipe never claims its
                    // group's slot. Run after the pick, a vetoed winner left the
                    // whole group empty though a sibling would have passed — and
                    // a dead good (no bid, its price drifted to base) tends to
                    // WIN the net argmax. The taper (0 < glut < 1) still scales
                    // the chosen candidate's score below.
                    {
                        const auto  ttile      = w.tiles.find(tile); // the terrain bonus the tick credits
                        const float added_rate = abs->outputs[static_cast<std::size_t>(rt)] * batches
                            * (ttile == w.tiles.end() ? 1.0f : terrain_bonus::processing_scalar(ttile->second, abs->group, abs->name));
                        const int   horizon    = authored_build_ticks(pe) + p.forecast_clearing_ticks;
                        if (!feeds_short_grid(body, tile, rt)
                            && forecast_glut_multiplier(w, tile, rt, added_rate, horizon, p, &pending_out()) <= 0.0f)
                        { if (sct != nullptr) ++sct->veto; continue; }
                    }
                    if (sct != nullptr) ++sct->best;
                    const float n = bp.net();
                    auto  slot = product_best.find(abs->group);
                    if (slot == product_best.end())
                    {
                        product_best.emplace(abs->group, std::make_pair(rid, n));
                        continue;
                    }
                    // Same tie-break as the single argmax had, now applied
                    // within the group: lowest absolute id wins a draw.
                    if (beats(rid, n, slot->second))
                        slot->second = std::make_pair(rid, n);
                }
                if (product_best.empty())
                    continue; // nothing this corp can reach, run and profit from

                // ONE candidate per group, scored on the same curve as the
                // extraction candidate. The forecast's HARD VETO already ran
                // inside the argmax above (BL-1227), so a glutted or dead-market
                // recipe never claimed the slot; the taper multiplier is read
                // again below for the score. Placement and the materials gate
                // still run AFTER the pick: a group whose winner fails either
                // yields no candidate this evaluation, rather than falling
                // through to its runner-up.
                for (const auto& [grp, pick] : product_best)
                {
                    (void)grp; // the key is the category; the pick is what to build
                    const uint16_t best_recipe = pick.first;
                    const float    best_net    = pick.second;
                    const bool     is_startup  = startup_rids.count(best_recipe) != 0;
                    if (is_startup && startup_taken)
                        continue; // one startup an evaluation
                    const recipe* rc = reg.get_recipe(best_recipe);
                    // The target names the primary output. It is what the glut
                    // forecast is run against, and it is the argument placement_rules
                    // reads for the Hydroponics Bay rule (BL-166).
                    const resource_type target    = primary_output(*rc);
                    const float         primary_q = rc->outputs[static_cast<std::size_t>(target)];
                    nation_build_tally::proc_trace* sct =
                        (actor.is_nation && proc_trace_armed())
                            ? &nation_build_tally_log()[actor.id].by_product[static_cast<int>(target)]
                            : nullptr; // NR-1229 trace

                    if (!placement_rules::can_place_in_world(w, tile, building_type::processing_facility, target))
                    { if (sct != nullptr) ++sct->placement; continue; }

                    const float net = best_net;
                    if (net <= 0.0f)
                    { if (sct != nullptr) ++sct->net; continue; } // never build into an expected loss, same as above
                    // BL-1183: its materials obtainable, as the extraction half.
                    if (!construction_materials_obtainable(w, reg, reach(), standing(), tile,
                                                           building_type::processing_facility,
                                                           target, best_recipe))
                    { if (sct != nullptr) ++sct->materials; continue; }
                    if (sct != nullptr) ++sct->cand;

                    // BL-709 / NR-592, the processing half — same reasoning as the
                    // extraction candidate above. The recipe travels into the
                    // lookup, because since BL-590 the material basket is keyed by
                    // it: a Sawmill and a Smithy do not cost the same to build, and
                    // the scorer should not pretend they do.
                    const float capex      = std::max(1.0f, construction_capex(   // BL-1066
                        w, reg, tile, building_type::processing_facility, target, best_recipe));
                    const float added_rate = primary_q * batches;
                    const int   horizon    = authored_build_ticks(pe) + p.forecast_clearing_ticks;
                    const bool  grid_fed   = feeds_short_grid(body, tile, target); // a generator: its grid is its forecast
                    const float glut       = grid_fed ? 1.0f
                                           : forecast_glut_multiplier(w, tile, target, added_rate, horizon, p, &pending_out());
                    if (glut <= 0.0f)
                        continue; // forecast hard glut — veto, as the extraction half does

                    candidate c;
                    c.cmd.tick   = tick;
                    c.cmd.corp   = corp;
                    c.cmd.verb   = corp_verb::build;
                    c.cmd.tile   = tile;
                    c.cmd.type   = building_type::processing_facility;
                    c.cmd.target = target;
                    // The recipe MUST travel with the command. construct_building
                    // substitutes steel for `no_recipe` — right for a caller with no
                    // opinion, wrong for one that chose — and BL-388 closed exactly
                    // that trap by making corp_command assert the built processor
                    // kept the recipe it was given.
                    c.cmd.recipe = best_recipe;
                    c.startup      = is_startup;
                    c.glut_rate    = added_rate;
                    c.grid_fed     = grid_fed;
                    c.glut_horizon = horizon;
                    c.batches      = batches;
                    // Same curve as the extraction candidate, deliberately: BL-417
                    // step 2 was taken ONCE for both rather than forked here. See
                    // that candidate for the full reasoning.
                    {
                        // BL-1843: the plant's bill (its recipe's outputs and inputs at a
                        // full run, each at its haul weight) comes off its net; no haul
                        // route, no candidate; a depot is taken where it cuts the bill.
                        float weight = 0.0f;
                        if (const recipe* br = reg.get_recipe(best_recipe); br != nullptr)
                            for (std::size_t r = 0; r < resource_count; ++r) // resource order: a fixed sum
                                weight += batches * (br->outputs[r] + br->inputs[r])
                                        * lp_haul_weight(static_cast<resource_type>(r));
                        const auto src = source_capex(tile, building_type::processing_facility, target, weight);
                        if (!src.reachable)
                            continue;
                        bool take_depot = false;
                        float spend = capex;
                        const float rate = sourced_score(net, capex, src, take_depot, spend);
                        c.needs_source  = take_depot;
                        c.chain_hubs    = take_depot ? 1 : 0;
                        c.depot_tile    = take_depot ? src.depot : null_entity;
                        c.score  = rate * focus_weight(actor.focus, corp_verb::build) * jitter * glut;
                        c.spend  = spend;
                    }
                    c.reason = corp_decision_reason::best_build;
                    c.bucket = bucket_for_reason(c.reason);
                    cands.push_back(c);
                    if (is_startup)
                        startup_taken = true;
                }
            }
        }

        // BL-1227, the chain start (§ 11): a held mine whose good this corp's own
        // refused processor would draw in the mine's market has a bid — lift the
        // veto and let it compete on its ordinary score. Nothing else changes.
        for (const held_mine& hm : held_mines)
        {
            const auto it = refused_draw.find(
                std::make_pair(hm.market, static_cast<std::size_t>(hm.c.cmd.target)));
            if (it == refused_draw.end() || !(it->second > 0.0f))
                continue;
            cands.push_back(hm.c);
            report.chain_start_lifts.push_back({corp, hm.c.cmd.tile, hm.c.cmd.target});
        }

        // ---- Road & anchor candidates: extend the network toward ground -----
        // the corp cannot yet reach (BL-599, LOGISTICS.md § Roads / § Reach;
        // dated grant in io-standing-rules.md § Determinism & data model —
        // "Rivals may EXTEND THE NETWORK... place_road, plus port/inland-hub
        // build candidates scored like any building", Ben, 2026-08-24).
        //
        // The extraction build-candidate loop above deliberately proposes a
        // site WITHOUT checking the logistics-reach budget (the BL-162 /
        // BL-379 note a few screens up: checking it there would reshuffle
        // which sites every rival attempts, hence world evolution, hence
        // every blessed golden, for no player-visible gain). That means an
        // out-of-reach site is proposed, scored, and then silently refused by
        // the REAL seam (construction.cpp's `max_logistics_reach`) every
        // single evaluation until something extends the network. This block
        // is that something: it re-derives the same reach refusal
        // construct_building would hit at apply time, so it only ever
        // targets ground actually blocked by distance, never an arbitrary
        // tile.
        {
            const float reach_budget = reg.construction().max_logistics_reach;
            // BL-1837: observability only (nation_build_tally::road_trace); read by no logic.
            nation_build_tally::road_trace* rt =
                (actor.is_nation && proc_trace_armed()) ? &nation_build_tally_log()[actor.id].road : nullptr;
            if (rt != nullptr) ++rt->evals;
            if (reach_budget >= 0.0f)
            {
                const building_economics& ex = reg.economics(building_type::extraction_site);
                entity_id    best_tile = null_entity;
                entity_id    best_body = null_entity;
                float        best_net  = 0.0f;
                std::uint8_t best_tier = 1;
                std::uint8_t best_side = k_road_side_auto; // BL-1340: the crossing to raise

                // THE SITES A ROAD WOULD OPEN (BL-1837 fix A; Ben, 2026-12-04; AI_OPPONENT.md
                // § 11, rival roads). `ranked_sites` carries only ROADED tiles -
                // rank_extraction_sites drops the roadless before its sort, and the build
                // block must go on seeing exactly that list - so a deposit no road reached was
                // never shown to this block, and every rival laid no road at all (0 lays, 0
                // candidates in ~222,600 site visits over six seeds). So the block reads a
                // list of its own beside the ranked one: the actor's OWN deposit tiles no road
                // reaches yet, and the NEUTRAL deposit tiles a crossing from its road would
                // claim (the neutral-claim grant, § 11 - weighed on the site's net alone, never
                // for the claim). Each is named only where it lies ONE crossing from a roaded
                // tile of the actor's own: a deposit further out is not proposed, since getting
                // there is a walk, and a walk is a plan. Own tiles in ascending id, then
                // neutral tiles in ascending id, every extractable deposit on each in
                // k_extractable order; survey fog as rank_extraction_sites reads it.
                enum class site_kind : std::uint8_t { ranked, own_unroaded, neutral };
                struct road_site { extraction_site s; site_kind kind; };
                std::vector<road_site> road_sites;
                road_sites.reserve(ranked_sites.size());
                for (const extraction_site& s : ranked_sites)
                    road_sites.push_back({s, site_kind::ranked});
                if (actor.is_nation && actor.home_nation != null_entity)
                    if (const auto hn = w.nations.find(actor.home_nation); hn != w.nations.end())
                    {
                        const auto visible = [&](const tile_component& t) {
                            return tile_surveyed(w, actor.home_nation, t); // NR-1409
                        };
                        const auto has_deposit = [](const tile_component& t) {
                            for (const resource_type r : placement_rules::k_extractable)
                                if (t.resource_deposit[static_cast<std::size_t>(r)] > 0.0f)
                                    return true;
                            return false;
                        };
                        const auto roaded_neighbour = [&](entity_id tid, const tile_component& t) {
                            for (int sd = 0; sd < 6; ++sd)
                            {
                                if (!road_side_is_crossable(sd, t.grid_y))
                                    continue;
                                const auto nit = w.tiles.find(road_edge_neighbour(w, tid, sd));
                                if (nit != w.tiles.end() && tile_has_road(nit->second))
                                    return true;
                            }
                            return false;
                        };
                        std::vector<entity_id> own_tiles, neutral_tiles;
                        for (const entity_id tid : hn->second.tiles)
                        {
                            const auto tit = w.tiles.find(tid);
                            if (tit == w.tiles.end())
                                continue;
                            const tile_component& t = tit->second;
                            if (!tile_has_road(t))
                            {
                                if (!placement_rules::is_water_tile(t.substrate) && has_deposit(t)
                                    && roaded_neighbour(tid, t) && visible(t))
                                    own_tiles.push_back(tid);
                                continue;
                            }
                            // A roaded tile of its own: the unroaded neutral deposits beside it
                            // that a crossing would claim (construction.cpp's place_road rule:
                            // no holder for the tile, none for its province).
                            for (int sd = 0; sd < 6; ++sd)
                            {
                                if (!road_side_is_crossable(sd, t.grid_y))
                                    continue;
                                const entity_id nb = road_edge_neighbour(w, tid, sd);
                                const auto nit = w.tiles.find(nb);
                                if (nit == w.tiles.end() || tile_has_road(nit->second))
                                    continue;
                                const tile_component& nt = nit->second;
                                if (placement_rules::is_water_tile(nt.substrate) || !has_deposit(nt)
                                    || w.tile_controller(nb) != null_entity || !visible(nt))
                                    continue;
                                const uint32_t pid = w.provinces.province_of(nb);
                                if (pid != 0 && province_holder_for(w, pid) != null_entity)
                                    continue;
                                neutral_tiles.push_back(nb);
                            }
                        }
                        std::sort(own_tiles.begin(), own_tiles.end());
                        own_tiles.erase(std::unique(own_tiles.begin(), own_tiles.end()), own_tiles.end());
                        std::sort(neutral_tiles.begin(), neutral_tiles.end());
                        neutral_tiles.erase(std::unique(neutral_tiles.begin(), neutral_tiles.end()),
                                            neutral_tiles.end());
                        // A ROAD ONLY TO A SITE THE BUILD BLOCK WOULD THEN BE SHOWN. Once
                        // roaded, a deposit joins the build block's list only if
                        // rank_extraction_sites keeps it: K per (nation, resource), by
                        // suitability (richness x terrain affinity x demand weight). A road to
                        // a deposit that ranks below the K this nation already holds open
                        // opens nothing the scorer will ever look at, so it is not proposed.
                        // Read from the ranked list itself, deposit sites only (a Well ranks
                        // on its own key): fewer than K of a resource means any site enters.
                        const std::size_t top_k =
                            static_cast<std::size_t>(std::max(0, p.top_k_sites_per_resource));
                        std::array<std::size_t, resource_count> ranked_n{};
                        std::array<float, resource_count>       ranked_min{};
                        for (const extraction_site& s : ranked_sites)
                        {
                            const std::size_t ri = static_cast<std::size_t>(s.target);
                            if (!(w.tiles.at(s.tile).resource_deposit[ri] > 0.0f))
                                continue;
                            ranked_min[ri] = (ranked_n[ri] == 0) ? s.suitability
                                                                 : std::min(ranked_min[ri], s.suitability);
                            ++ranked_n[ri];
                        }
                        const auto push_sites = [&](const std::vector<entity_id>& tiles, site_kind kind) {
                            for (const entity_id tid : tiles)
                            {
                                const tile_component& t = w.tiles.at(tid);
                                const float affinity = (t.landform == terrain_landform::mountain
                                                        || t.landform == terrain_landform::canyon) ? 1.15f : 1.0f;
                                for (const resource_type r : placement_rules::k_extractable)
                                {
                                    const std::size_t ri = static_cast<std::size_t>(r);
                                    if (!(t.resource_deposit[ri] > 0.0f))
                                        continue;
                                    const float suit = t.resource_deposit[ri] * affinity * demand_weight[ri];
                                    if (ranked_n[ri] >= top_k && !(suit > ranked_min[ri]))
                                    { if (rt != nullptr) ++rt->below_rank; continue; }
                                    road_sites.push_back({{tid, suit, r, actor.home_nation}, kind});
                                }
                            }
                        };
                        // K = 0 disables the ranking, so there is no list a road could open
                        // a site onto: propose nothing unroaded.
                        // NEUTRAL deposits are counted, not proposed: a road whose only return
                        // is a site on ground it would claim is a new reason to claim, which
                        // the section 11 claim grant does not cover. Raised (NR-1318), not
                        // assumed.
                        if (top_k > 0)
                            push_sites(own_tiles, site_kind::own_unroaded);
                        if (rt != nullptr)
                        {
                            rt->unroaded_own     += static_cast<int>(own_tiles.size());
                            rt->unroaded_neutral += static_cast<int>(neutral_tiles.size());
                        }
                    }

                for (const road_site& rs : road_sites)
                {
                    const extraction_site& s = rs.s;
                    if (rt != nullptr) ++rt->sites;
                    // The refusal a road answers: out of reach (a roaded site) or no road.
                    placement_rules::placement_reason kept_as = placement_rules::placement_reason::out_of_logistics_range;
                    if (rs.kind == site_kind::ranked)
                    {
                        // Tile-level placement must still hold (terrain, tech,
                        // stack) — only the REACH half is this block's concern,
                        // so it asks the question both ways: viable without the
                        // budget, refused with it.
                        if (!placement_rules::can_place_in_world(w, s.tile, building_type::extraction_site,
                                                                  s.target))
                        { if (rt != nullptr) ++rt->unplaceable; continue; }
                        if (placement_rules::can_place_in_world(w, s.tile, building_type::extraction_site,
                                                                 s.target, reach_budget, corp))
                        { if (rt != nullptr) ++rt->reachable; continue; } // already reachable — nothing here for a road to fix
                    }
                    else
                    {
                        // An unroaded site is kept only where the ROAD is what it lacks:
                        // asked as if a road had arrived (`assume_road`), every other rule
                        // must pass - slot, stack, province ceiling, tech - and the real
                        // refusal must be the road's or the reach budget's.
                        const entity_id sb = tile_body(w, s.tile);
                        if (sb == null_entity)
                            continue;
                        body_reach_field(w, sb); // warm, so the reach rule is asked, not skipped
                        if (rs.kind == site_kind::own_unroaded)
                        {
                            if (!placement_rules::can_place_in_world(w, s.tile, building_type::extraction_site,
                                                                      s.target, -1.0f, corp, {}, false,
                                                                      /*assume_road=*/true))
                            { if (rt != nullptr) ++rt->unplaceable; continue; }
                            const placement_rules::placement_result real = placement_rules::can_place_in_world(
                                w, s.tile, building_type::extraction_site, s.target, reach_budget, corp);
                            if (real)
                            { if (rt != nullptr) ++rt->reachable; continue; }
                            if (real.reason != placement_rules::placement_reason::needs_road
                                && real.reason != placement_rules::placement_reason::out_of_logistics_range)
                            { if (rt != nullptr) ++rt->unplaceable; continue; }
                            kept_as = real.reason;
                        }
                        else
                        {
                            // NEUTRAL: refused as this actor only for being no one's ground
                            // (the tech gates ahead of that rule passed), and placeable once
                            // the claim and the road arrive.
                            if (placement_rules::can_place_in_world(w, s.tile, building_type::extraction_site,
                                                                     s.target, -1.0f, corp).reason
                                != placement_rules::placement_reason::not_own_ground)
                            { if (rt != nullptr) ++rt->unplaceable; continue; }
                            if (!placement_rules::can_place_in_world(w, s.tile, building_type::extraction_site,
                                                                      s.target, -1.0f, null_entity, {}, false,
                                                                      /*assume_road=*/true))
                            { if (rt != nullptr) ++rt->unplaceable; continue; }
                            kept_as = placement_rules::placement_reason::needs_road;
                        }
                    }

                    const entity_id body = tile_body(w, s.tile);
                    if (body == null_entity)
                        continue;
                    body_reach_field(w, body); // warm before tile_reach_cost, as the muster-base block does
                    if (tile_reach_cost(w, s.tile) < 0.0f)
                    { if (rt != nullptr) ++rt->no_field; continue; } // reach field not computed for this body — skip, do not guess

                    const tile_component& tc  = w.tiles.at(s.tile);
                    const std::size_t     ri  = static_cast<std::size_t>(s.target);
                    const float wf      = 0.5f; // construct_building staffs at 0.5, as the build candidate above
                    // BL-1198/BL-1199: a Well or Wharf runs at the typical-deposit rate.
                    const float rich    = placement_rules::is_depositless_site(w, s.tile, s.target)
                        ? placement_rules::depositless_rate_scalar(s.target)
                        : richness_rate_scalar(ex, tc.resource_deposit[ri]);
                    // BL-1227: the site the road would open is priced at the
                    // stack rank it would take, as the build candidate above.
                    const float stack   = placement_rules::stack_output_scalar(
                        placement_rules::prospective_stack_rank(w, s.tile, building_type::extraction_site,
                                                                s.target));
                    const float price   = local_price(w, s.tile, ri);
                    const float revenue = ex.base_rate * rich * wf * (1.0f - tc.hazard_level) * stack
                                        * terrain_bonus::extraction_scalar(tc, s.target, placement_rules::is_depositless_site(w, s.tile, s.target)) * price;
                    const float net     = revenue - ex.base_wage * wf
                                        - reg.building_maintenance(building_type::extraction_site, s.target, 0);
                    if (net <= best_net)
                    { if (rt != nullptr) ++rt->net; continue; } // never extend toward a loss, and keep only the single best

                    // A ROAD IS LAID FROM A ROAD (BL-1348), SO THE CANDIDATE NAMES A
                    // TILE THAT CARRIES ONE. Before BL-1348 this named the unreached site
                    // tile itself; under the rule that tile is nowhere to build out of
                    // while it carries no crossing, and the command would be refused at
                    // the door every evaluation. So:
                    //   * the site tile already roaded -> name it and RAISE its best
                    //     crossing (the pre-BL-1348 behaviour, unchanged: ONE TILE, ONE
                    //     CROSSING TO IMPROVE, review of 0831de6d — asking
                    //     `max_road_tier + 1` with the side unnamed bought a fresh edge
                    //     every time, paying for one tile up to eighteen times);
                    //   * otherwise -> name a NEIGHBOUR that is roaded and cross INTO the
                    //     site, which is the one legal step toward it. Lowest side index
                    //     of the site, so the pick is deterministic and world-order
                    //     independent. No plan is stored: each evaluation re-reads the
                    //     network and proposes one crossing, so a chain out to a far
                    //     deposit is the emergent product of repeated scoring, never a
                    //     route this scorer holds.
                    // A site with no roaded neighbour at all proposes NOTHING — a road
                    // the rules refuse is not a candidate (BL-1357 included: the gate is
                    // asked with this corp, so another nation's ground is never named).
                    entity_id    cand_from = null_entity;
                    std::uint8_t cand_side = k_road_side_auto;
                    std::uint8_t cand_tier = 1;
                    if (tile_has_road(tc))
                    {
                        std::uint8_t have = 0;
                        for (int sd = 0; sd < 6; ++sd)
                        {
                            const std::uint8_t t = road_tier_on_side(tc, sd);
                            if (t > have && road_side_is_crossable(sd, tc.grid_y))
                            {
                                have      = t;
                                cand_side = static_cast<std::uint8_t>(sd);
                            }
                        }
                        cand_from = s.tile;
                        cand_tier = std::min<std::uint8_t>(3, static_cast<std::uint8_t>(have + 1));
                    }
                    else
                    {
                        // BL-1837: the FIRST side, in index order, whose crossing the door
                        // admits - a roaded neighbour on another nation's ground is passed
                        // over for the next side rather than dropping the site.
                        for (int sd = 0; sd < 6 && cand_from == null_entity; ++sd)
                        {
                            if (!road_side_is_crossable(sd, tc.grid_y))
                                continue;
                            const entity_id nb = road_edge_neighbour(w, s.tile, sd);
                            const auto      nit = w.tiles.find(nb);
                            if (nit == w.tiles.end() || !tile_has_road(nit->second))
                                continue;
                            const int back = road_side_between(w, nb, s.tile);
                            if (back < 0)
                                continue;
                            const std::uint8_t tier = std::min<std::uint8_t>(
                                3, static_cast<std::uint8_t>(road_tier_on_side(nit->second, back) + 1));
                            if (!placement_rules::can_place_road(w, nb, back, tier, corp))
                                continue;
                            cand_from = nb;
                            cand_side = static_cast<std::uint8_t>(back);
                            cand_tier = tier;
                        }
                    }
                    if (cand_from == null_entity)
                    { if (rt != nullptr) ++rt->no_from; continue; } // nothing legal to lay toward this site
                    if (!placement_rules::can_place_road(w, cand_from, static_cast<int>(cand_side),
                                                         cand_tier, corp))
                    { if (rt != nullptr) ++rt->door; continue; } // the door would refuse it: not a candidate
                    if (rt != nullptr)
                    {
                        ++rt->kept;
                        ++(kept_as == placement_rules::placement_reason::needs_road ? rt->kept_needs_road
                                                                                    : rt->kept_reach);
                    }

                    best_net  = net;
                    best_tile = cand_from;
                    best_body = body;
                    best_side = cand_side;
                    best_tier = cand_tier;
                }

                if (best_tile != null_entity)
                {
                    // ROAD candidate: a road is an EDGE (BL-1340), so the command names
                    // the tile AND the side it crosses — resolved above as the one legal
                    // crossing toward the site (BL-1348/BL-1357), never a guess left to
                    // the auto-pick. That discounts the edge (road_edge_discount), which
                    // feeds directly into body_reach_field's Dijkstra. The scorer picks a
                    // crossing and a tier; the
                    // laying is the verb's, not a plan.
                    {
                        const road_economics& rex = reg.road_econ(best_tier);
                        candidate c;
                        c.cmd.tick      = tick; c.cmd.corp = corp;
                        c.cmd.verb      = corp_verb::place_road;
                        c.cmd.tile      = best_tile;
                        c.cmd.road_tier = best_tier;
                        c.cmd.road_side = best_side;
                        // Modest relative to the site it targets: a road does
                        // not itself earn revenue, it unlocks a FUTURE build's,
                        // so it is priced UNDER the build curve rather than
                        // matching it. It tracks that curve by construction, so
                        // BL-417 step 2 moves it in lockstep — leaving the
                        // quadratic here while the builds went linear would have
                        // made a road outscore the site it exists to reach by two
                        // orders of magnitude.
                        c.score  = 0.3f * best_net / std::max(1.0f, rex.build_cost) * jitter;
                        // BL-1837: the spend is what `place_road` charges - the tier's
                        // credits AND its goods at the local price (a Track is steel too) -
                        // so the solvency gate cannot admit a lay the verb then refuses.
                        c.spend  = std::max(1.0f, road_lay_cost(w, reg, best_tile, best_tier));
                        c.reason = corp_decision_reason::best_build;
                        c.bucket = bucket_for_reason(c.reason);
                        cands.push_back(c);
                        if (rt != nullptr) { ++rt->cands; rt->score += c.score; rt->spend += c.spend; ++rt->cands_by_body[best_body]; }
                    }

                    // ANCHOR candidate: only where the road above can never be
                    // enough — a body with NO supply anchor at all fails
                    // every tile's reach check, because there is no anchor
                    // for the Dijkstra to run from; a road only discounts a
                    // PATH between two anchors, and none exists yet to path
                    // from. Placing the first port/hub is the one placement
                    // `can_place_in_world` exempts from the reach rule while
                    // a body holds zero of them (the bootstrap rule,
                    // LOGISTICS.md § Reach), so it is the only way out of
                    // that state. This is LP constraint 5 answered directly —
                    // "a rival must be able to build the generator".
                    // `best_tile` is the ROADED end of the crossing above (BL-1348), which
                    // is also the only end an anchor may stand on: BL-1347 refuses a
                    // building on a tile no road reaches, so siting the bootstrap anchor on
                    // the unreached site tile would be a candidate the door throws out.
                    if (!body_has_supply_anchor(w, best_body))
                    {
                        const building_type atype = placement_rules::is_coastal(w, best_tile)
                                                   ? building_type::port
                                                   : building_type::inland_logistics_hub;
                        if (placement_rules::can_place_in_world(w, best_tile, atype,
                                                                 resource_type::iron_ore, reach_budget, corp))
                        {
                            const building_economics& aex = reg.economics(atype);
                            candidate c;
                            c.cmd.tick = tick; c.cmd.corp = corp;
                            c.cmd.verb = corp_verb::build;
                            c.cmd.tile = best_tile;
                            c.cmd.type = atype;
                            // Flat, modest score — same shape and reasoning as
                            // the muster-base candidate below: neither
                            // building produces a tradeable good, so there is
                            // no net/capex curve to price it against, and it
                            // must never out-bid a genuine economic build.
                            c.score  = 0.4f * jitter;
                            // BL-1066: priced as the gate prices it, so the
                            // solvency check cannot admit a refused build.
                            c.spend  = std::max(1.0f, construction_capex(
                                w, reg, best_tile, atype, resource_type::iron_ore));
                            c.reason = corp_decision_reason::best_build;
                            c.bucket = bucket_for_reason(c.reason);
                            cands.push_back(c);
                        }
                    }
                }
            }
        }

        // ---- Dial candidates: per owned, operating, off-cooldown building --
        // The same per-building decisions over the actor's own buildings. A
        // NATION's are issued with `as_nation` so the seam pays them from the
        // treasury (BL-1296's door). BL-1401: a nation dials its own buildings
        // as its own actor — the champion no longer dials them for it — and the
        // player's nation is never reached in a played session (the guard at
        // the top of this loop; only spectate lifts it).
        const auto emit_dials = [&](const std::vector<entity_id>& dial_assets,
                                    entity_id dial_nation) {
        // ONE METHOD PER STACK: the actor's own buildings, for the retool speaker below
        // (product_stack_retool_speaker).
        const std::set<entity_id> dial_set(dial_assets.begin(), dial_assets.end());
        for (const entity_id bid : dial_assets)
        {
            const auto bit = w.buildings.find(bid);
            if (bit == w.buildings.end())
                continue;
            const building_component& b = bit->second;
            if (b.ticks_remaining > 0)
                continue;
            if (b.state_idle)
                continue; // BL-1296: unfunded this tick — nothing ran to judge
            // BL-1255: no dial on a railway station — no grant lets the AI act on
            // rail (AI_OPPONENT.md § 11); a station's value is the network's.
            if (b.type == building_type::railway_station)
                continue;
            // BL-1235 (dial hold outlasts reflex): the hold on a plant the dial
            // zeroed ends the moment that plant's own forecast recovers — the
            // solver, asked exactly as the dial candidate below asks it, would
            // staff it above zero — so it is dialled again on this evaluation,
            // not after the fixed hold (AI_OPPONENT.md, "A plant the dial idled
            // is not losing"). Evaluated only for zeroed plants under hold; the
            // answer is reused by the dial candidate so the two cannot disagree.
            float     held_gain     = 0.0f;
            int       held_proposed = -1;
            if (b.ai_cooldown > 0)
            {
                if (!dial_idled(b))
                    continue;
                held_proposed = solve_workforce_target(w, reg, b, 1.0f, /*stack_rank=*/1, &held_gain,
                                                       /*bid_hold_ticks=*/std::max(1, p.cadence_k));
                if (held_proposed <= 0)
                    continue;
            }

            const building_profit bp = estimate_building_profit(w, reg, report, bid);
            const float incumbent    = bp.has_data ? std::fabs(bp.net()) : 1.0f;
            const float margin_gate  = p.theta * std::max(1.0f, incumbent);

            if (b.decommissioned)
            {
                // Resume: would this asset make money if it ran again?
                //
                // This MUST use the same estimator the idle decision uses, or the
                // two fight. It used to hand-roll revenue − wages: no maintenance,
                // no input cost, no stack share, no depletion taper, no supply
                // response. That reads high on exactly the buildings the reflex
                // tier (economy_system.cpp's BL-079 block) has just idled on
                // `estimate_building_profit`'s fuller number, so the scorer
                // resumed what the reflex had idled and the pair oscillated —
                // measured at 134–255 resumes against 12–17 idles over 30 ticks
                // in ai_skill_harness, more than every other verb put together
                // and around 10x the next single verb.
                //
                // `estimate_prospective_profit` (BL-162) is the existing answer to
                // "what would this earn if it ran": a pure read producing the same
                // building_profit fields `estimate_building_profit` reports, so the
                // two sides of the idle/resume pair finally compare like with like.
                // No new oracle — the standing § 5 rule.
                //
                // The build candidate above deliberately does NOT use it (see its
                // own note): there the divergence is cosmetic and switching would
                // move every blessed golden for no behavioural gain. Here the
                // divergence IS the defect, so the same argument points the other
                // way. Processors are now resumable too — the old branch was
                // extraction-only, so an idled processing facility stayed idled
                // for the rest of the campaign.
                //
                // Dropping the type filter is safe by arithmetic, not by luck.
                // estimate_prospective_profit models revenue for extraction_site
                // and processing_facility only; every other type gets revenue 0,
                // so the gain below is −wages − (running maintenance − idle
                // maintenance), i.e. −wages − 0.7 × maintenance: strictly
                // negative for every type, and never clearing `margin_gate`. No
                // candidate is ever enumerated for a building whose output this
                // estimator cannot price. Infrastructure therefore still cannot be resumed on
                // profit grounds, exactly as before this change; that it also
                // cannot be resumed on REACH grounds is a real gap, but an older
                // and separate one.
                // BL-1187 (build only what runs): a processor resumes only when
                // every input is OBTAINABLE at its market (input_reach.hpp) — at
                // hand (pool + the shelf the fair-price ceiling admits, at the
                // idle threshold), or covered by the SPARE output of producers in
                // reach that actually produced this tick — and its estimate
                // prices those inputs at what they cost there. The price-only
                // estimate read a starved plant's dear OUTPUT and resumed it into
                // the same starvation the reflex had idled it for (seed 0 ticks
                // 100-200: 73 consumer-goods plants built or resumed against 85
                // idled). Stock alone is not enough either: an idled processor
                // posts no demand, so a convoy-fed input may never restock its
                // shelf, and a stock-only gate would leave it idled for good —
                // the spare-supply clause is what lets it come back when its
                // input is genuinely being made within reach.
                bool                              inputs_ok = true;
                std::array<float, resource_count> input_cost{};
                const recipe* res_rc = (b.type == building_type::processing_facility)
                                           ? reg.get_recipe(b.recipe) : nullptr;
                if (res_rc != nullptr)
                {
                    // BL-1206: judged at the staffing it would run at, never a
                    // zero need (input_reach.hpp § judged_batches).
                    const float res_batches = judged_batches(reg, b);
                    inputs_ok = recipe_inputs_obtainable(
                        w, reg, reach(), market_for_tile(w, b.tile),
                        /*pool=*/nullptr, // BL-1265: no corporation pools; the shelf alone
                        *res_rc, res_batches, bid, input_cost);
                }
                const building_profit pp = inputs_ok
                    ? estimate_prospective_profit(w, reg, b.tile, b.type, b.target_resource, b.recipe, &b,
                                                  res_rc != nullptr ? &input_cost : nullptr)
                    : building_profit{};
                if (pp.has_data)
                {
                    // Exact mirror of the idle gain below. An idled building is
                    // worth −`idle_maintenance` per tick; a running one is worth
                    // pp.net(). So resuming gains pp.net() − (−idle_maintenance).
                    //
                    // It is NOT `+ pp.maintenance`. "Maintenance is paid either
                    // way" is the intuitive claim and it is false: BL-049 splits
                    // maintenance into a fixed material share that survives
                    // decommissioning and a labour share that does not, so idling
                    // saves 70% of it. Crediting the full running figure
                    // overstates every resume by 0.7 × maintenance — a
                    // systematic bias toward running, in the one estimate whose
                    // whole purpose is to stop the AI resuming things it should
                    // leave idle.
                    const float gain = pp.net() + idle_maintenance(w, reg, b);

                    // NOT glut-forecast. Tried and reverted 2026-08-13: adding
                    // forecast_glut_multiplier here (mirroring the build path)
                    // moved not one number on any of the five benchmark seeds,
                    // because the forecast is bimodal on this world rather than
                    // graded — measured at tick 30, every (market, resource) slot
                    // carrying a demand signal sits at supply/demand 78–339
                    // against a veto ratio of 2.0, and the rest carry no demand
                    // signal at all, so the taper band (1.0–2.0) has zero
                    // occupancy. It would therefore hard-veto resumes wherever it
                    // bound at all, which is a behaviour change with no evidence
                    // behind it. See the review queue for the underlying
                    // supply/demand question, which is the thing to settle first.
                    if (gain > margin_gate)
                    {
                        candidate c;
                        c.cmd.tick = tick; c.cmd.corp = corp; c.cmd.as_nation = dial_nation;
                        c.cmd.verb = corp_verb::resume; c.cmd.subject = bid;
                        c.score = gain * jitter;
                        c.reason = corp_decision_reason::dial_resume;
                        c.bucket = bucket_for_reason(c.reason);
                        cands.push_back(c);
                    }
                }
                continue; // an idled building offers no other dial
            }

            // Idle: sustained loss where stopping (wages saved, the fixed share
            // of maintenance still owed) beats running. Rides the BL-079
            // loss_streak; the one-year gate (12 months, the quarter tick's 4)
            // keeps "no idling without a sustained streak" true while letting the
            // strategic tier act ahead of the two-year reflex (k_loss_streak_to_idle).
            // BL-1642: counted in calendar time - left at 4 it idled after 4 months.
            if (bp.has_data && bp.net() < 0.0f && b.loss_streak >= k_econ_ticks_per_year)
            {
                // net idle − net running. Same correction as the resume side
                // above, in the opposite direction: subtracting the RUNNING
                // maintenance understated the gain from idling by 0.7 × it,
                // because BL-049's material share is owed whether the building
                // runs or not. The two errors were mirror images and so never
                // produced a single-tick flip — they just both leaned toward
                // keeping loss-makers running.
                const float gain = -bp.net() - idle_maintenance(w, reg, b);
                if (gain > margin_gate)
                {
                    candidate c;
                    c.cmd.tick = tick; c.cmd.corp = corp; c.cmd.as_nation = dial_nation;
                    c.cmd.verb = corp_verb::idle; c.cmd.subject = bid;
                    c.score = gain * jitter;
                    c.reason = corp_decision_reason::dial_idle;
                    c.bucket = bucket_for_reason(c.reason);
                    cands.push_back(c);
                }
            }

            // Workforce dial: reuse the BL-181 solver as the estimator.
            // BL-1322: never on the player's corp — even when spectating (the
            // settle, a spectate session), the economy tick's stepped solver is
            // the only writer of the player's workforce, and the seam refuses
            // set_workforce for it.
            if (!actor.is_player &&
                (b.type == building_type::extraction_site ||
                 b.type == building_type::processing_facility))
            {
                // The solver reports its own gain (BL-181 model, both endpoints).
                // The previous estimate took its sign from `revenue − inputs − wages`
                // rather than from the model, so it could only ever score RAISING a
                // profitable building's target and CUTTING a loss-maker's — the
                // interior optimum the solver exists to find scored negative in both
                // directions and was discarded.
                float     gain     = held_gain;
                const int proposed = (held_proposed >= 0)
                    ? held_proposed
                    : solve_workforce_target(w, reg, b, 1.0f, /*stack_rank=*/1, &gain,
                                             /*bid_hold_ticks=*/std::max(1, p.cadence_k));
                if (proposed != b.workforce_target && bp.has_data)
                {
                    if (gain > margin_gate)
                    {
                        candidate c;
                        c.cmd.tick = tick; c.cmd.corp = corp; c.cmd.as_nation = dial_nation;
                        c.cmd.verb = corp_verb::set_workforce; c.cmd.subject = bid;
                        c.cmd.workforce = proposed;
                        c.score = gain * jitter;
                        c.reason = corp_decision_reason::dial_workforce;
                        c.bucket = bucket_for_reason(c.reason);
                        cands.push_back(c);
                    }
                }
            }

            // BL-1235: a recovered forecast lifts the hold for the dial only; the
            // building's other levers keep the fixed hold.
            if (held_proposed >= 0)
                continue;

            // ---- UPGRADE CANDIDATES (Ben, 2026-12-17; AI_OPPONENT.md § 11; PRODUCTION.md
            // § A method is a building). No building changes its method; a nation may build
            // the tier above one of its own works or mines where it stands. The build door
            // trades the old one in, so the candidate is judged on what the upgrade ADDS -
            // over the building it replaces - per credit of the traded-in price, and asked what
            // any new building is: its inputs on supply, its materials, its buyer. Only the
            // building the door would trade in proposes it, one site a tile at a time. Never on
            // the player's nation, spectated or seated.
            if (dial_nation == null_entity || actor.is_player
                || placement_rules::tile_has_site_under_construction(w, b.tile)
                || tile_has_queued_build(w, b.tile))
                continue;
            const auto      tt  = w.tiles.find(b.tile);
            const entity_id mid = market_for_tile(w, b.tile);
            const auto      mit = w.markets.find(mid);
            if (tt == w.tiles.end() || mit == w.markets.end())
                continue;
            candidate up;
            float     up_score = 0.0f;
            const auto offer = [&](uint16_t rid, resource_type out, float extra, float gain, float weight,
                                   float batches) {
                const auto src = source_capex(b.tile, b.type, out, std::max(0.0f, weight));
                if (!src.reachable)
                    return;
                gain -= src.bill;
                if (gain <= margin_gate
                    || !construction_materials_obtainable(w, reg, reach(), standing(), b.tile, b.type, out, rid))
                    return;
                const float capex = std::max(1.0f, construction_capex(w, reg, b.tile, b.type, out, rid));
                const float score = gain / capex * focus_weight(actor.focus, corp_verb::build) * jitter;
                if (score <= up_score)
                    return; // ascending roster: the first keeps a tie
                up_score = score;
                up = candidate{};
                up.cmd.tick = tick; up.cmd.corp = corp;
                up.cmd.verb = corp_verb::build;
                up.cmd.tile = b.tile;
                up.cmd.type = b.type;
                up.cmd.target = out;
                up.cmd.recipe = rid;
                up.glut_rate    = extra;
                up.glut_horizon = authored_build_ticks(reg.economics(b.type)) + p.forecast_clearing_ticks;
                up.batches      = batches;
                up.upgrades_from = b.recipe;
                up.score  = score;
                up.spend  = capex;
                up.reason = corp_decision_reason::best_build;
                up.bucket = bucket_for_reason(up.reason);
            };

            if (b.type == building_type::extraction_site)
            {
                // A MINE: Hand to the deeper method of its era, for the ore it adds.
                const std::size_t ri = static_cast<std::size_t>(b.target_resource);
                const bool  well      = placement_rules::is_depositless_site(w, b.tile, b.target_resource);
                const float remaining = tt->second.resource_remaining[ri];
                const auto  taper_t   = [&](float draw) { // the share of a draw a deposit this deep yields
                    const float t = well ? 1.0f : std::clamp(remaining / (deposit_taper_ticks * draw), 0.0f, 1.0f);
                    return t < deposit_min_taper ? 0.0f : t;
                };
                float stack_root = 0.0f; // the deposit's draw at the hand rate, every working mine on it
                for (const entity_id m : placement_rules::stack_members(w, b.tile, b.type, b.target_resource))
                {
                    const building_component& mb = w.buildings.at(m);
                    if (mb.ticks_remaining <= 0 && !mb.decommissioned && !mb.state_idle)
                        stack_root += std::max(0.0f, extraction_nominal(w, reg, mb, 1.0f, act_nation));
                }
                const float root = std::max(0.0f, extraction_nominal(w, reg, b, 1.0f, act_nation));
                const lp_haul_quote haul = lp_quote_tile(
                    w, lp_bill_routes, corp, mid, b.tile,
                    placement_rules::is_offshore_rig(tt->second.substrate, b.type, b.target_resource));
                if (root > 0.0f && haul.reachable && reg.extraction_method(b.recipe) == nullptr)
                    for (const uint16_t rid : reg.extraction_methods())
                    {
                        if (!reg.is_upgrade_of(rid, b.recipe) || !recipe_unlocked(w, reg, corp, rid)
                            || trade_in_building(w, reg, b.tile, b.type, b.target_resource, rid) != bid)
                            continue;
                        const recipe& m = *reg.get_recipe(rid);
                        const float made  = root * m.output_multiplier
                                          * taper_t(stack_root + root * (m.output_multiplier - 1.0f));
                        const float extra = made - root * taper_t(stack_root);
                        if (!(extra > 0.0f))
                            continue;
                        float cost   = 0.0f;
                        float weight = extra * lp_haul_weight(b.target_resource);
                        bool  have   = true;
                        for (std::size_t r = 0; r < resource_count && have; ++r)
                        {
                            const float need = m.inputs[r] * made;
                            if (!(need > 0.0f))
                                continue;
                            weight += need * lp_haul_weight(static_cast<resource_type>(r));
                            if (input_imports(w, reg, mid, r)) // MARKETS.md § An empty shelf imports
                            {
                                cost += need * import_unit_cost(w, reg, mid, r);
                                continue;
                            }
                            float landed = 0.0f;
                            have = shelf_admits(mit->second, r, reg.price_band().reservation_mult, true)
                                && input_supply_covers(w, reg, reach(), mid, r, need, bid, &landed);
                            cost += need * std::max(landed, posted_price(mit->second, r));
                        }
                        if (!have)
                            continue;
                        const float glut = forecast_glut_multiplier(w, b.tile, b.target_resource, extra,
                                                                    p.forecast_clearing_ticks, p, &pending_out());
                        const float gain = extra * local_price(w, b.tile, ri) * glut - cost;
                        offer(rid, b.target_resource, extra, gain, weight, 1.0f);
                    }
            }
            else if (b.type == building_type::processing_facility && b.recipe != no_recipe)
            {
                // A WORKS: the tier above its method, for the margin over the one it replaces.
                const recipe* run = reg.get_recipe(b.recipe);
                const float sw_batches = judged_batches(reg, b); // BL-1206: at the staffing it runs at
                float cur_margin = 0.0f;
                (void)recipe_margin_obtainable(w, reg, reach(), b.tile, b.recipe, nullptr,
                                               sw_batches, bid, cur_margin);
                const int n = reg.play_recipe_count(building_type::processing_facility);
                for (int i = 0; i < n && run != nullptr; ++i)
                {
                    const uint16_t rid = reg.recipe_id(reg.play_recipe_at(building_type::processing_facility, i).name);
                    if (!reg.is_upgrade_of(rid, b.recipe))
                        continue;
                    const recipe& nr = *reg.get_recipe(rid); // is_upgrade_of found it
                    if (!recipe_unlocked(w, reg, corp, rid) || !recipe_runs_at_tile(w, nr, b.tile)
                        || trade_in_building(w, reg, b.tile, b.type, primary_output(nr), rid) != bid)
                        continue;
                    // A switch onto inputs is judged on supply (Ben, 2026-10-09), as a build is.
                    float m = 0.0f;
                    if (!recipe_margin_obtainable(w, reg, reach(), b.tile, rid, nullptr,
                                                  sw_batches, bid, m, /*allow_stock=*/false))
                        continue;
                    // As the build walk: a price a plant pays, and supply that arrives.
                    bool fed = true;
                    for (std::size_t r = 0; r < resource_count && fed; ++r)
                        if (nr.inputs[r] > run->inputs[r] && !input_imports(w, reg, mid, r))
                            fed = shelf_admits(mit->second, r, reg.price_band().reservation_mult, /*off_buys=*/true)
                               && mit->second.supply[r] >= market_plant_draw(reach(), mid, r)
                                                           + (nr.inputs[r] - run->inputs[r]) * sw_batches;
                    if (!fed)
                        continue;
                    const resource_type out = primary_output(nr);
                    const float extra = std::max(0.0f, nr.outputs[static_cast<std::size_t>(out)]
                                                           - run->outputs[static_cast<std::size_t>(out)]) * sw_batches;
                    // BL-1485: a grid that is not short wants no more power; a short one is its forecast.
                    const bool generator = power_per_grid && out == resource_type::power && extra > 0.0f;
                    if (generator && !grid_is_short(tt->second.body, b.tile))
                        continue;
                    const bool  grid_fed = generator && feeds_short_grid(tt->second.body, b.tile, out);
                    const int   horizon  = authored_build_ticks(reg.economics(b.type)) + p.forecast_clearing_ticks;
                    const float glut = grid_fed || extra <= 0.0f ? 1.0f
                                     : forecast_glut_multiplier(w, b.tile, out, extra, horizon, p, &pending_out());
                    if (glut <= 0.0f)
                        continue;
                    float weight = 0.0f; // the haul it adds, in resource order: a fixed sum
                    for (std::size_t r = 0; r < resource_count; ++r)
                        weight += sw_batches * (nr.outputs[r] + nr.inputs[r] - run->outputs[r] - run->inputs[r])
                                * lp_haul_weight(static_cast<resource_type>(r));
                    const float before = up_score;
                    offer(rid, out, extra, (m - cur_margin) * sw_batches * glut, weight, sw_batches);
                    if (up_score != before)
                        up.grid_fed = grid_fed;
                }
            }
            if (up_score > 0.0f)
                cands.push_back(up);
        }
        };
        emit_dials(*actor.assets, act_nation);

        // ---- Survey candidates: retired with the survey probe (BL-1639 (retire
        // survey probe)); a nation maps and prospects a body with its satellites,
        // stations and landers instead (DISCOVERY.md).

        // ---- Muster-base build candidate: BL-325 S2 made hire depend on a ---
        // completed military_base, but the ordinary build-candidate loop above
        // only ever proposes extraction_site — it never
        // proposed military_base, so no rival corp could ever satisfy the new
        // hire precondition (caught by ai_skill_harness: hire_unit dropped
        // from 21/seed to 0 the moment S2 landed without this). One flat,
        // deliberately simple candidate — no market/glut forecasting, since
        // the base produces nothing and has no market footprint — that fires
        // only while the corp holds no completed base of its own, so it never
        // competes with real economic builds once satisfied. BL-1401: a
        // corporation's only — a nation raises force by the muster
        // (MILITARY.md), and its door carries no hire.
        if (!actor.is_nation)
        {
            // Gate on ANY base — complete or still under construction — not
            // just a completed one. The first cut of this check required
            // ticks_remaining<=0 and re-fired a fresh candidate on a NEW tile
            // every eval for the whole build_duration_ticks window, since a
            // corp's one in-flight base never counted as "having" one; caught
            // by this same golden collapsing to hundreds of builds/seed.
            bool has_or_building_base = false;
            for (const entity_id bid : *actor.assets)
            {
                const auto bit = w.buildings.find(bid);
                if (bit != w.buildings.end() && bit->second.type == building_type::military_base
                    && !bit->second.decommissioned)
                {
                    has_or_building_base = true;
                    break;
                }
            }
            if (!has_or_building_base)
            {
                entity_id hq_tile = null_entity;
                const auto hqb = w.buildings.find(actor.hq_building);
                if (hqb != w.buildings.end())
                    hq_tile = hqb->second.tile;

                const auto nation_it = w.nations.find(actor.home_nation);
                entity_id  best_tile = null_entity;
                long long  best_dist2 = std::numeric_limits<long long>::max();
                if (nation_it != w.nations.end())
                {
                    long long anchor_x = 0, anchor_y = 0;
                    bool have_anchor = false;
                    if (hq_tile != null_entity)
                    {
                        const auto hit = w.tiles.find(hq_tile);
                        if (hit != w.tiles.end())
                        {
                            anchor_x = hit->second.grid_x;
                            anchor_y = hit->second.grid_y;
                            have_anchor = true;
                        }
                    }
                    // BL-379: check with the SAME logistics-reach budget
                    // construct_building enforces at apply time, so the scorer
                    // never picks a best_tile the seam then refuses as
                    // out_of_range (benign — see APPLY THEN COUNT below — but
                    // one wasted seam call per eval for as long as the corp
                    // held no base). The reach rule reads a lazily-built field
                    // and treats not-built as pass, so it must be warmed here
                    // exactly as construct_building warms it; the field is a
                    // pure, cached per-body Dijkstra, so warming it at
                    // enumeration time instead of apply time changes no value.
                    const float reach_budget = reg.construction().max_logistics_reach;
                    // BL-1079 (live tick speedups): nearly every tile of the home
                    // nation reaches the province ceiling, and each reach used to
                    // rebuild a map over every population centre in the world and
                    // walk every building. The scan below mutates none of what the
                    // ceiling reads (body_reach_field writes only its own reach
                    // cache), so the reads are memoised for the scan's length —
                    // the same answers, once per province instead of once per tile.
                    // BL-1205: the candidate stretch's own scope (`candidate_scope`,
                    // above) is that memo now — a second scope opened here would
                    // only shadow it with an empty one and rebuild the same maps.
                    for (const entity_id tid : nation_it->second.tiles)
                    {
                        body_reach_field(w, tile_body(w, tid));
                        // Pass `corp` (unlike the un-owned tile-only checks
                        // elsewhere in this file) so the tech gate is live
                        // here: a corp whose nation does not hold a node that
                        // locks the military base gets NO candidate rather than
                        // one re-proposed and rejected every eval. Since BL-1273
                        // no node locks it (NR-1022 retired BL-344's E0-ML-01),
                        // so every corp sees military_base candidates.
                        if (!placement_rules::can_place_in_world(w, tid, building_type::military_base,
                                                                  resource_type::iron_ore, reach_budget, corp))
                            continue;
                        if (!have_anchor)
                        {
                            best_tile = tid;
                            break;
                        }
                        const auto tit = w.tiles.find(tid);
                        if (tit == w.tiles.end())
                            continue;
                        const long long dx = tit->second.grid_x - anchor_x;
                        const long long dy = tit->second.grid_y - anchor_y;
                        const long long d2 = dx * dx + dy * dy;
                        if (d2 < best_dist2 || (d2 == best_dist2 && tid < best_tile))
                        {
                            best_dist2 = d2;
                            best_tile  = tid;
                        }
                    }
                }
                // BL-1183: a muster base whose materials it cannot get would
                // stand unbuilt (the 2026-10-04 finding: most background firms
                // held only an unbuilt base). Same rule as the economic builds.
                if (best_tile != null_entity
                    && !construction_materials_obtainable(w, reg, reach(), standing(), best_tile,
                                                          building_type::military_base,
                                                          resource_type::iron_ore, no_recipe))
                    best_tile = null_entity;
                if (best_tile != null_entity)
                {
                    const building_economics& mex = reg.economics(building_type::military_base);
                    candidate c;
                    c.cmd.tick   = tick;
                    c.cmd.corp   = corp;
                    c.cmd.verb   = corp_verb::build;
                    c.cmd.tile   = best_tile;
                    c.cmd.type   = building_type::military_base;
                    // Flat, modest score: real enough to win an otherwise-quiet
                    // eval, never enough to out-bid a genuine extraction
                    // net-positive candidate (those score net^2/capex, typically
                    // well above 1.0 for a viable site).
                    //
                    // Said "extraction/processing" until BL-439: there is no
                    // processing_facility build candidate anywhere in this
                    // scorer, so the comparison could only ever be against an
                    // extraction site. See BL-439 (AI never builds processors).
                    c.score  = 0.35f * jitter;
                    c.spend  = std::max(1.0f, construction_capex(   // BL-1066
                        w, reg, best_tile, building_type::military_base, resource_type::iron_ore));
                    c.reason = corp_decision_reason::best_build;
                    c.bucket = bucket_for_reason(c.reason);
                    cands.push_back(c);
                }
            }
        }

        // ---- Marketplace build candidate (Ben, 2026-10-10, NR-1013;
        // AI_OPPONENT.md § 11, "a rival may build a Marketplace") ---
        // A Marketplace makes trade points for the market it stands in
        // (TRADE.md; NR-1018), so a rival weighs one in each market where it
        // holds ground and has no trade building yet. It is scored as every
        // build is (Ben, 2026-10-10): its NET is the profit of the trades its
        // points would carry — the trade pass's own ranking
        // (`rank_trade_routes`, public prices and the network's haul) walked
        // best first, each route filled only as far as the source shelf and
        // the destination's room allow — less its maintenance, its wage and
        // its upkeep goods at the shelf price; the score is `net / capex`.
        // The estimate reads what the LAST tick actually left over, never the
        // standing shelf: a good's SPARE on a market is what landed there less
        // everything its buyers wanted (`supply - demand - hauler_want`), and
        // each route's margin is net of its haul BILL (BL-1843: no pool caps a
        // shipment any more, so no Logistic Point spare caps the estimate). A market whose spare cannot
        // carry the Marketplace's own upkeep is no site: a Marketplace makes no
        // points on a tick its upkeep goes unmet.
        // One at a time: none while another of its trade buildings is still
        // under construction. Never the player's nation. BL-1651 (Ben, 2026-11-15,
        // "export to other markets"): a nation's too - trade.cpp makes every owner's
        // points (BL-1407), and the nation's books are now read.
        if (!actor.is_player)
        {
            bool building_one = false;
            for (const entity_id bid : *actor.assets)
            {
                const auto bit = w.buildings.find(bid);
                if (bit != w.buildings.end() && is_trade_building(bit->second.type)
                    && bit->second.ticks_remaining > 0 && !bit->second.decommissioned)
                {
                    building_one = true;
                    break;
                }
            }
            const auto nation_it = w.nations.find(actor.home_nation);
            if (!building_one && nation_it != w.nations.end())
            {
                const std::vector<entity_id> trading = corp_trade_markets(w, corp);
                const logistics_nodes        mp_nodes = collect_logistics_nodes(w);
                trade_haul_memo              mp_memo;
                std::vector<trade_route_offer> routes;
                const trade_params&       tp  = reg.trade();
                const building_economics& mex = reg.economics(building_type::planetary_marketplace);
                const float mp_wf  = 0.5f; // construct_building staffs at 0.5
                const float mp_pts = tp.marketplace_points * mp_wf;
                const std::array<float, resource_count> mp_upkeep = building_upkeep_goods(
                    reg.building_upkeep(), building_type::planetary_marketplace, reg.era());
                entity_id best_market = null_entity;
                float     best_net    = 0.0f; // never toward a loss
                // Last tick's spare of good r on market m: landed less wanted.
                auto spare_of = [](const market_component& m, std::size_t r) {
                    const float s = m.supply[r] - std::max(0.0f, m.demand[r])
                                  - std::max(0.0f, m.hauler_want[r]);
                    return (std::isfinite(s) && s > 0.0f) ? s : 0.0f;
                };
                for (const entity_id mid : corp_markets(w, corp)) // ascending
                {
                    if (std::binary_search(trading.begin(), trading.end(), mid))
                        continue; // already trades from here
                    const market_component& um = w.markets.at(mid);
                    std::array<float, resource_count> spare{};
                    for (std::size_t r = 0; r < resource_count; ++r)
                        spare[r] = spare_of(um, r);
                    float upkeep_cost     = 0.0f;
                    bool  upkeep_on_shelf = true;
                    for (std::size_t ur = 0; ur < resource_count && upkeep_on_shelf; ++ur)
                    {
                        if (!(mp_upkeep[ur] > 0.0f))
                            continue;
                        if (!(spare[ur] >= mp_upkeep[ur]))
                            upkeep_on_shelf = false;
                        spare[ur]   -= mp_upkeep[ur]; // its own upkeep comes first
                        upkeep_cost += mp_upkeep[ur] * dispatch_market_price(um, ur);
                    }
                    if (!upkeep_on_shelf)
                        continue;
                    rank_trade_routes(w, reg, mp_nodes, mp_memo, corp, std::vector<entity_id>{mid}, routes);
                    // BL-1843 (LP cost model; LOGISTICS.md § Rail: "Trades pay the same bill"):
                    // the pool no longer caps a shipment, so neither does the estimate. The
                    // haul is the trade's BILL, already inside each route's margin
                    // (`rank_trade_routes` prices it through `price_trade_leg` ->
                    // `lp_quote_trade`), exactly as the commit path charges it.
                    float pts_left = mp_pts;
                    float earn     = 0.0f;
                    for (const trade_route_offer& o : routes)
                    {
                        if (!(pts_left > 1e-6f))
                            break;
                        const float cap  = tp.capacity[o.r];
                        const float room = trade_room(w, reg, o.b, o.r, o.landed);
                        const float units = std::min({pts_left * cap, spare[o.r], room});
                        if (!(units > 1e-4f) || !(cap > 0.0f))
                            continue;
                        earn       += o.margin_per_unit * units;
                        spare[o.r] -= units;
                        pts_left   -= units / cap;
                    }
                    const float net = earn - mex.maintenance - mex.base_wage * mp_wf - upkeep_cost;
                    if (std::isfinite(net) && net > best_net)
                    {
                        best_net    = net;
                        best_market = mid;
                    }
                }
                entity_id best_tile = null_entity;
                if (best_market != null_entity)
                {
                    const market_component& bm = w.markets.at(best_market);
                    long long cx = 0, cy = 0;
                    const auto ct = w.tiles.find(bm.centre_tile);
                    if (ct != w.tiles.end()) { cx = ct->second.grid_x; cy = ct->second.grid_y; }
                    const float mp_reach = reg.construction().max_logistics_reach;
                    long long best_d2 = std::numeric_limits<long long>::max();
                    for (const entity_id tid : nation_it->second.tiles)
                    {
                        if (market_for_tile(w, tid) != best_market)
                            continue;
                        const auto tit = w.tiles.find(tid);
                        if (tit == w.tiles.end())
                            continue;
                        const long long dx = tit->second.grid_x - cx;
                        const long long dy = tit->second.grid_y - cy;
                        const long long d2 = dx * dx + dy * dy;
                        if (!(d2 < best_d2 || (d2 == best_d2 && tid < best_tile)))
                            continue;
                        body_reach_field(w, tit->second.body);
                        if (!placement_rules::can_place_in_world(w, tid, building_type::planetary_marketplace,
                                                                  resource_type::iron_ore, mp_reach, corp))
                            continue;
                        best_d2   = d2;
                        best_tile = tid;
                    }
                }
                if (best_tile != null_entity
                    && !construction_materials_obtainable(w, reg, reach(), standing(), best_tile,
                                                          building_type::planetary_marketplace,
                                                          resource_type::iron_ore, no_recipe))
                    best_tile = null_entity;
                if (best_tile != null_entity)
                {
                    const float capex = std::max(1.0f, construction_capex(
                        w, reg, best_tile, building_type::planetary_marketplace, resource_type::iron_ore));
                    candidate c;
                    c.cmd.tick = tick;
                    c.cmd.corp = corp;
                    c.cmd.verb = corp_verb::build;
                    c.cmd.tile = best_tile;
                    c.cmd.type = building_type::planetary_marketplace;
                    c.score  = (best_net / capex) * focus_weight(actor.focus, corp_verb::build) * jitter;
                    c.spend  = capex;
                    c.reason = corp_decision_reason::best_build;
                    c.bucket = bucket_for_reason(c.reason);
                    cands.push_back(c);
                }
            }
        }

        // ---- Hire candidates: campaign roster, AVAILABILITY gated on the ----
        // corp's OWN stockpile/market access (unit_roster.hpp), never on cash.
        //
        // The credit cost BL-394 gave the seam (economy.lua § military, on top
        // of the resource debit) is carried in each candidate's `spend`, so the
        // solvency gate and the within-tick `committed` total both see it —
        // Ben's ruling on NR-218, 2026-08-13: "never on cash" governs which
        // rows are OFFERED, not whether a corp may spend past its own reserve
        // floor. Availability is cash-free; spending is gated like every other
        // spend. See io-standing-rules.md § the BL-324 paragraph.
        //
        // Widening the AI-agency exception list to include hiring is a
        // deliberate call (2026-08-08, recorded in io-standing-rules.md) —
        // rival corps raise units through the exact seam the player uses.
        // BL-1401: a corporation's only (the nation's door carries no hire).
        if (!actor.is_nation)
        {
            // BL-325 S2: hire moves onto the base. A corp with no COMPLETED
            // military_base of its own has no muster tile at all — it must
            // build one first, which the existing build-candidate machinery
            // above already prices (military_base is an ordinary buildable
            // type, no special-casing needed here beyond finding it).
            const entity_id muster_tile = [&]() -> entity_id
            {
                for (const entity_id bid : *actor.assets)
                {
                    const auto bit = w.buildings.find(bid);
                    if (bit != w.buildings.end() && bit->second.type == building_type::military_base
                        && bit->second.ticks_remaining <= 0 && !bit->second.decommissioned)
                        return bit->second.tile;
                }
                return null_entity;
            }();

            // Soft cap: the campaign gate is presence-based (any stockpile at all
            // makes every eval eligible forever), so without a ceiling a corp with
            // steady extraction hires literally every eval — an unconditional extra
            // action outside build/dial's competition for the same budget, measured
            // to drag net worth out of the ai_skill_harness golden band. A corp's
            // own existing unit count is the simplest brake: a modest garrison, not
            // full mobilisation, which matches this being a first cut of the seam.
            constexpr int max_units_per_corp = 3;
            int owned_units = 0;
            for (const auto& [uid, u] : w.units)
                if (u.owner == corp) ++owned_units;
            // BL-1435: a hire that is still mustering counts against the cap, or a
            // nation would queue a hire every evaluation until the first one landed.
            for (const muster_order& m : w.musters)
                if (m.owner == corp) ++owned_units;

            if (muster_tile != null_entity && owned_units < max_units_per_corp)
            {
                const auto& table = unit_roster_table();
                const auto  avail = available_rows(w, corp, campaign_roster_band_for(reg.era()));
                for (const roster_row* row : avail)
                {
                    const auto idx = static_cast<std::size_t>(row - table.data());
                    // BL-1437: a nation never raises a row it holds obsolete — by
                    // default every row below the modern band (MILITARY.md § Land —
                    // the classes), so a rival stops raising levies in 1960.
                    if (roster_row_obsolete(w, corp, static_cast<uint16_t>(idx)))
                        continue;
                    candidate c;
                    c.cmd.tick      = tick; c.cmd.corp = corp;
                    c.cmd.verb      = corp_verb::hire_unit;
                    c.cmd.tile      = muster_tile;
                    c.cmd.unit_type = static_cast<uint16_t>(idx);
                    c.score  = static_cast<float>(row->weight) * 0.01f * jitter;
                    // The credit half of the cost BL-394 gave the seam, mirrored
                    // from apply_corp_command's formula so the solvency gate and
                    // the within-tick `committed` running total both see it. It
                    // was 0.0f when hiring was free; leaving it at 0.0f once the
                    // seam charged for it let a rival hire itself BELOW its own
                    // reserve floor (the gate short-circuits on `spend > 0`) and
                    // let a later build in the same evaluation be scored against
                    // a balance the hire had already spent.
                    //
                    // This does not gate AVAILABILITY on cash — which rows are
                    // offered still comes from stockpile/market access alone
                    // (available_rows above), exactly as the standing-rules
                    // grant requires. It gates the SPEND, like every other spend.
                    const military_capability_params& mil = reg.military();
                    c.spend  = mil.hire_base_cost
                             + mil.hire_cost_per_power * static_cast<float>(row->power_mod);
                    c.reason = corp_decision_reason::hire_available;
                    c.bucket = bucket_for_reason(c.reason);
                    cands.push_back(c);
                }
            }
        }

        // ---- The sell-order and directed-dispatch candidates RETIRED --------
        // (BL-1265 / BL-1266; MARKETS.md § The shelf economy, TRADE.md § What
        // trade replaces.) With no corporation pools there is no stock to list
        // and no pool to haul: production sells on landing, and goods move
        // between markets only by a trade. A rival's own trades are the
        // AI_OPPONENT.md § 11 grant "a rival may set its own trades" (BL-1267),
        // scored below.

        // ---- Trade candidates (BL-1267; AI_OPPONENT.md § 11, Ben 2026-10-10) ----
        // The grant, and nothing wider: this corporation's OWN manual trades on
        // the points its OWN Marketplaces and Ports made last pass, chosen by
        // the ordinary estimate auto trade spends by — `rank_trade_routes`, one
        // code path — reading public prices and the network's haul only. Never
        // another corporation's trades, points or plans. Never the player's
        // corp, EVEN UNDER SPECTATE (the BL-1227 precedent: the grant names
        // "nothing for the player's corp", and widening it to the spectated
        // seat is a call this code does not make). Reads and the logistics
        // caches only — no world write inside the BL-1205 stretch.
        // BL-1401: read off the actor's books; a nation's are empty (see ai_books).
        const ai_books books = actor_books(w, actor);
        const bool trade_eligible =
            !actor.is_player && books.trade_points > 0.0f; // BL-1651: a nation too
        if (trade_eligible)
        {
            const trade_params& tp = reg.trade();
            std::vector<standing_trade> mine; // placement order
            float pinned_points = 0.0f;
            for (const standing_trade& t : w.trades)
                if (t.owner == corp)
                {
                    mine.push_back(t);
                    pinned_points += t.points;
                }
            const logistics_nodes trade_nodes = collect_logistics_nodes(w);
            trade_haul_memo       trade_memo;

            // UNPIN: a trade of its own whose route now loses — margin per unit
            // <= 0 at current prices and haul — or cannot run at all. Scored by
            // the loss avoided per tick: -margin x the units its points move.
            // A route that cannot run ships nothing and costs nothing, so it
            // scores 0: cleared only to free its points, never ahead of a loss.
            for (const standing_trade& t : mine)
            {
                float loss = 0.0f;
                // BL-1418: a trade into a market whose nation embargoes it ships
                // nothing and never will while the embargo holds — a dead pin,
                // cleared (scored as a route that cannot run) to free its points.
                if (!embargo_refuses(w, corp, t.to_market) && trade_is_valid(w, reg, t))
                {
                    const std::size_t ri = static_cast<std::size_t>(t.resource);
                    const float price_a = posted_price(w.markets.at(t.from_market), ri);
                    const float price_b = dispatch_market_price(w.markets.at(t.to_market), ri);
                    const float haul = trade_haul_per_unit(w, reg, trade_nodes, trade_memo, corp,
                                                           t.from_market, t.to_market, ri);
                    if (std::isfinite(haul))
                    {
                        const float m = price_b - price_a - haul;
                        if (m > 0.0f)
                            continue; // still earns: keep it
                        loss = -m * t.points * tp.capacity[ri];
                    }
                }
                candidate c;
                c.cmd.tick  = tick;
                c.cmd.corp  = corp;
                c.cmd.verb  = corp_verb::clear_trade;
                c.cmd.order = t.id;
                c.score     = (std::isfinite(loss) ? loss : 0.0f) * jitter;
                c.reason    = corp_decision_reason::trade_unpin;
                c.bucket    = bucket_for_reason(c.reason);
                cands.push_back(c);
            }

            // SHRINK (cold review): the share cap is read when a pin is made, so
            // if the points the corporation makes fall after it pinned (labour,
            // a lost building), its manual trades can come to hold more than
            // `trade_pin_share` of them and starve auto. The LAST-placed trade is
            // cut back by the excess — set_trade on its own id, smaller points —
            // or cleared when the excess covers it. Must-Have, as an unpin is:
            // it returns points the share rule says belong to auto.
            {
                const float excess = pinned_points - p.trade_pin_share * books.trade_points;
                if (excess > 1e-4f && !mine.empty())
                {
                    const standing_trade& t = mine.back();
                    candidate c;
                    c.cmd.tick  = tick;
                    c.cmd.corp  = corp;
                    c.cmd.order = t.id;
                    if (t.points - excess > 1e-4f)
                    {
                        c.cmd.verb         = corp_verb::set_trade;
                        c.cmd.subject      = t.from_market;
                        c.cmd.counterparty = t.to_market;
                        c.cmd.target       = t.resource;
                        c.cmd.quantity     = t.points - excess;
                    }
                    else
                        c.cmd.verb = corp_verb::clear_trade;
                    c.score  = 0.0f;
                    c.reason = corp_decision_reason::trade_unpin;
                    c.bucket = bucket_for_reason(c.reason);
                    cands.push_back(c);
                }
            }

            // PIN: the best-ranked route it does not already hold, sized to what
            // the destination absorbs above the landed cost (`trade_room`) and
            // the source shelf holds, capped so its manual trades together hold
            // at most `trade_pin_share` of the points it makes. Scored as the
            // expected cash per tick, margin per unit x units, x jitter. Its
            // `spend` is one tick's outlay at the landed cost, under the
            // solvency gate.
            const std::vector<entity_id> trade_reach = corp_trade_markets(w, corp);
            const float pin_room = p.trade_pin_share * books.trade_points - pinned_points;
            // A full book (`max_trades_per_corp`) would refuse every pin: none
            // is proposed then (cold review).
            if (!trade_reach.empty() && pin_room > 1e-4f && mine.size() < max_trades_per_corp)
            {
                // NR-1018: a market's points pay for trades leaving it, so a
                // pin is also capped at what its source market makes.
                const std::map<entity_id, float> src_points = market_trade_points(w, reg, nullptr, corp);
                std::vector<trade_route_offer> routes;
                rank_trade_routes(w, reg, trade_nodes, trade_memo, corp, trade_reach, routes);
                for (const trade_route_offer& r : routes)
                {
                    bool held = false;
                    for (const standing_trade& t : mine)
                        if (static_cast<std::size_t>(t.resource) == r.r && t.from_market == r.a
                            && t.to_market == r.b)
                        {
                            held = true;
                            break;
                        }
                    if (held)
                        continue;
                    const float cap   = tp.capacity[r.r];
                    const float shelf = std::max(0.0f, w.markets.at(r.a).inventory[r.r]);
                    const float room  = trade_room(w, reg, r.b, r.r, r.landed);
                    const float fit   = std::min(shelf, room);
                    const auto  sp    = src_points.find(r.a);
                    const float at_src = (sp != src_points.end()) ? sp->second : 0.0f;
                    const float pts   = std::min({fit / cap, pin_room, at_src, max_trade_points});
                    if (!(pts > 1e-4f) || !std::isfinite(pts))
                        continue;
                    const float units = pts * cap;
                    candidate c;
                    c.cmd.tick         = tick;
                    c.cmd.corp         = corp;
                    c.cmd.verb         = corp_verb::set_trade;
                    c.cmd.subject      = r.a;
                    c.cmd.counterparty = r.b;
                    c.cmd.target       = static_cast<resource_type>(r.r);
                    c.cmd.quantity     = pts;
                    c.cmd.order        = 0; // a new trade
                    c.score  = r.margin_per_unit * units * jitter;
                    c.spend  = units * r.landed;
                    c.reason = corp_decision_reason::trade_pin;
                    c.bucket = bucket_for_reason(c.reason);
                    cands.push_back(c);
                    break; // the best route only
                }
            }
        }

#ifndef NDEBUG
        assert(w.buildings.size() == scope_buildings_at_open
               && "BL-1205: the candidate stretch must not add or remove buildings while its scope is open");
#endif
        candidate_scope.reset(); // the world is written from here on (BL-1205)
        // BL-1401: a nation issues every command for itself — as_nation names it,
        // so the seam takes its door (apply_state_command) and the treasury pays.
        if (actor.is_nation)
            for (candidate& cand : cands)
                cand.cmd.as_nation = corp;
        if (cands.empty() && !trade_eligible)
            continue;
        std::sort(cands.begin(), cands.end(), candidate_before);

        // ---- Greedy selection under the action budget + solvency gate -------
        int   builds = 0, dials = 0, surveys = 0, hires = 0, trades = 0, dispatches = 0, roads = 0;
        bool  eval_dirty = false; // BL-1651: a build landed since the reach index was last refreshed
        // BL-1651: observability only (nation_build_tally_log, corp_ai.hpp).
        nation_build_tally* bt = actor.is_nation ? &nation_build_tally_log()[actor.id] : nullptr;
        if (bt != nullptr)
        {
            ++bt->evals;
            bt->uncommitted += actor_money(w, actor);
            bt->treasury += w.nations.at(actor.id).treasury;
            bt->floor += nice_to_have_floor;
        }
        // BL-1296: a nation's dials count against their own `max_dials`.
        // BL-1401: the champion branch is gone, so an actor's dials are all of
        // one book; the split counter stays so either book dials as fully.
        int   state_dials = 0;
        float state_spent = 0.0f; // BL-1296: this evaluation's treasury spend
        float run_reserved = 0.0f; // BL-1442: the running bounds this evaluation's builds reserved

        float committed = 0.0f;
        std::vector<entity_id> touched_this_eval;


        // The decision log's runner-up (NR-232, 2026-08-14). It used to be
        // `cands[i + 1].score` — the next candidate in SORT order — which was
        // wrong in a way that mattered: this loop applies up to seven commands
        // per evaluation (max_builds + max_dials + survey + hire + max_trades),
        // so cands[i + 1] was frequently a command that ALSO RAN. The feed built
        // on that field then reported a near-tie as a coin-flip the tuning could
        // have flipped, when in truth nothing had been foregone at all.
        //
        // It now records **the best option this corp did NOT take** — the
        // highest-scoring candidate rejected anywhere in the walk, by an action
        // budget, the one-touch rule or the solvency gate. That is what the
        // field's name always claimed, and it is the counterfactual a reader
        // actually wants: "what did it pass up?"
        //
        // "or the seam itself" was in that list until BL-696 and is now
        // deliberately absent — a command the seam refuses was never an option
        // to pass up. See the refusal branch below, which is where the whole
        // argument lives.
        //
        // Consequences, both deliberate:
        //  - It is knowable only once the WHOLE list has been walked (a
        //    candidate rejected at i+5 is as foregone as one rejected at i+1),
        //    so decisions are collected here and pushed after the loop, in
        //    application order. The ring and the history log are still written
        //    one-for-one in that same order, so the feed's positional pairing
        //    between them is unchanged.
        //  - Every decision from one evaluation carried the SAME runner-up.
        //    That much is now qualified by BL-696 below: the value is per
        //    FAMILY, so two decisions from one evaluation share a runner-up
        //    only when they competed for the same budget. The foregone option
        //    still belongs to the evaluation rather than to the individual
        //    command — it just belongs to one competition within it.
        //
        // Zero still means "nothing was passed up" — every enumerated candidate
        // of that family was acted on — which the feed renders as "uncontested".
        //
        // BL-696 (the decision feed reads zero) narrows the field ONE further
        // step, and the narrowing is what makes it mean anything at all. It was
        // a single scalar broadcast onto every decision from the evaluation —
        // the best foregone candidate of ANY family — and the feed divides the
        // pair (`win / (win + run)`, decision_feed.cpp § read_margin) to draw a
        // conviction bar. That division is only defined if the two numbers share
        // a scale, and across families they do not: a foregone sell order scores
        // in the hundreds of credits while a good workforce dial scores 3. So
        // `runner_up >= winning_score` became the ORDINARY case, every row read
        // "overridden", every bar pinned to zero, and the one surface onto rival
        // reasoning stated nothing. Measured on the shipped world (24 quarters,
        // spectated): every dial row read `3.62 v 307.02` / `8.93 v 328.16`,
        // the same runner-up on each, because one listing dominated the whole
        // evaluation.
        //
        // The runner-up is therefore now PER FAMILY (`candidate_family` above):
        // the best candidate this corp passed up IN THE COMPETITION THIS ONE
        // WON. It is still NR-232's counterfactual — the best option not taken,
        // rejected by a budget, the one-touch rule, the solvency gate or the
        // seam — with the qualifier that was missing and load-bearing. NR-226
        // still holds: a runner-up may legitimately exceed its winner, because
        // candidates sort by BUCKET before score, so a Must-Have idle can
        // displace a higher-scoring Should-Have dial in the same family.
        //
        // Nothing about SELECTION changes. `best_rejected` is written and read
        // for the record only; the greedy walk never consults it, so the world
        // this scorer produces is byte-identical either side of this change and
        // only the logged margin moves.
        struct pending_decision { corp_decision d; entity_id log_body; };
        std::vector<pending_decision> pending;
        std::array<float, candidate_family_count> best_rejected{}; // value-initialised: all 0
        const auto forgo = [&best_rejected](const candidate& cand) {
            float& slot = best_rejected[static_cast<std::size_t>(family_of(cand.cmd))];
            slot = std::max(slot, cand.score);
        };
        // RESERVE (BL-1267): once the walk has applied any pin or unpin, the
        // reserve is brought to the sum of this corporation's manual trades'
        // points — appended as one more candidate at the walk's end, so it is
        // applied, logged and fed exactly as every other command is, and a pin
        // made this evaluation is supplied with points on the very next pass.
        // Free of the trade budget (bookkeeping, no spend).
        bool reserve_pending = trade_eligible;
        for (std::size_t i = 0;; ++i)
        {
            if (i >= cands.size())
            {
                if (!reserve_pending)
                    break;
                reserve_pending = false;
                float manual = 0.0f;
                for (const standing_trade& t : w.trades)
                    if (t.owner == corp && !embargo_refuses(w, corp, t.to_market)) // BL-1418: a dead pin earns no reserve
                        manual += t.points;
                const float held_reserve = actor_books(w, actor).trade_reserve;
                if (!(std::fabs(manual - held_reserve) > 1e-4f) || !(manual <= max_trade_points))
                    break;
                candidate rc;
                rc.cmd.tick     = tick;
                rc.cmd.corp     = corp;
                rc.cmd.verb     = corp_verb::set_trade_reserve;
                rc.cmd.quantity = manual;
                rc.score        = std::fabs(manual - held_reserve);
                rc.reason       = corp_decision_reason::trade_reserve;
                rc.bucket       = bucket_for_reason(rc.reason);
                cands.push_back(rc);
            }
            const candidate& c = cands[i];
            // One classification, used by the budgets, the one-touch rule, the
            // cooldown and the runner-up alike (BL-696 hoisted it into
            // `family_of` so a seventh verb family cannot be added to one of
            // those and forgotten in another).
            //
            // Trade gets its own budget rather than sharing the dial budget: its
            // subject is a BODY, not a building, so neither the dial cap nor the
            // one-touch-per-building rule below means anything for it, and folding
            // it in would let a listing consume a dial slot a loss-maker needed.
            // Hire is excluded from the dial budget for the same reason (its
            // subject is a tile), and capped at one per evaluation besides.
            // Directed dispatch (BL-600) is excluded for the identical reason:
            // its subject is a MARKET. Its own cap, same shape as hire's.
            const candidate_family fam = family_of(c.cmd);
            const bool is_build    = (fam == candidate_family::build);
            const bool is_survey   = (fam == candidate_family::survey);
            const bool is_hire     = (fam == candidate_family::hire);
            const bool is_trade    = (fam == candidate_family::trade);
            const bool is_dispatch = (fam == candidate_family::dispatch);
            const bool is_dial     = (fam == candidate_family::dial);
            const bool is_road     = (fam == candidate_family::road); // BL-1837
            if (bt != nullptr && is_build) ++bt->cands;
            // Every `continue` below is a FOREGONE candidate, and each one calls
            // forgo() so it can compete to be the decision log's runner-up.
            // A budget-capped candidate is the purest case of the thing the
            // field is for: the corp wanted it and had no slot left.
            // BL-1651 (NATIONS.md § 3, "A rich nation builds more", Ben 2026-11-14): a
            // NATION has no build limit - every build the solvency gate below admits is
            // taken, in score order, never a plan. max_builds binds a corporation only.
            if (is_build && !actor.is_nation && builds >= p.max_builds)
            { if (bt != nullptr) ++bt->capped; forgo(c); continue; }
            // BL-1651 (Ben, 2026-11-15): and with no limit, each pick is re-asked against the
            // world its earlier picks THIS evaluation left - a plant already started counts as
            // pending supply (the glut forecast) and as a pending draw (the supply clause), the
            // same public facts a later actor reads. Scored against one spare, two plants would
            // otherwise both draw it, and the second starve.
            if (is_build && actor.is_nation && builds > 0 && (c.glut_rate > 0.0f || c.upgrades_from != no_recipe)
                && (c.cmd.type == building_type::extraction_site
                    || c.cmd.type == building_type::processing_facility))
            {
                if (eval_dirty)
                {
                    input_reach_refresh(w, reg, reach());
                    pending_ctx.reset();
                    coming_ctx.reset();
                    eval_dirty = false;
                }
                bool still = c.grid_fed || !(c.glut_rate > 0.0f) || forecast_glut_multiplier(w, c.cmd.tile, c.cmd.target, c.glut_rate,
                                                      c.glut_horizon, p, &pending_out()) > 0.0f;
                if (still && c.cmd.type == building_type::processing_facility && !c.startup)
                    if (const recipe* rc = reg.get_recipe(c.cmd.recipe); rc != nullptr)
                    {
                        const entity_id mid = market_for_tile(w, c.cmd.tile);
                        const market_component* own_mkt = nullptr;
                        if (mid != null_entity)
                            if (const auto omit = w.markets.find(mid); omit != w.markets.end())
                                own_mkt = &omit->second;
                        // An upgrade draws only what it needs over the plant it trades in.
                        const recipe* const was = reg.get_recipe(c.upgrades_from);
                        const auto draw = [&](std::size_t r) {
                            return (rc->inputs[r] - (was != nullptr ? was->inputs[r] : 0.0f)) * c.batches;
                        };
                        std::array<float, resource_count> input_cost{}; // as the pick priced it
                        for (std::size_t r = 0; r < resource_count && still; ++r)
                            if (draw(r) > 0.0f && input_imports(w, reg, mid, r))
                                input_cost[r] = import_unit_cost(w, reg, mid, r);
                            else if (draw(r) > 0.0f)
                                still = input_supply_covers(w, reg, reach(), mid, r,
                                                            draw(r), null_entity, &input_cost[r])
                                     // and the supply that arrives, as the pick asked it
                                     && (own_mkt == nullptr
                                         || own_mkt->supply[r] >= market_plant_draw(reach(), mid, r)
                                                                  + draw(r));
                        // BL-1981: and it still pays at the prices the earlier picks now leave.
                        if (still && was == nullptr && !c.grid_fed && mid != null_entity)
                        {
                            const building_profit ahead =
                                works_ahead(c.cmd.tile, mid, c.cmd.recipe, *rc, c.batches, input_cost);
                            still = !ahead.has_data || clears_margin(ahead);
                        }
                    }
                if (!still)
                { if (bt != nullptr) ++bt->rechecked; forgo(c); continue; }
            }
            const bool is_state_dial = is_dial && c.cmd.as_nation != null_entity;
            if (is_dial && (is_state_dial ? state_dials : dials) >= p.max_dials) { forgo(c); continue; }
            if (is_survey && surveys >= 1)            { forgo(c); continue; }
            // One hire per evaluation, same cadence as survey — a rival corp
            // hiring every tick would out-hire the player by pure frequency.
            if (is_hire   && hires   >= 1)            { forgo(c); continue; }
            const bool is_reserve = (c.cmd.verb == corp_verb::set_trade_reserve);
            if (is_trade  && !is_reserve && trades >= p.max_trades) { forgo(c); continue; }
            // One directed dispatch per evaluation, same cadence as trade —
            // a rival redirecting cargo every tick would out-haul the player
            // by pure frequency, and the enumeration above already keeps only
            // its single best-scoring opportunity.
            if (is_dispatch && dispatches >= p.max_dispatches) { forgo(c); continue; }
            // BL-1837: one road an evaluation, its own budget (a crossing is no dial).
            if (is_road && roads >= 1) { forgo(c); continue; }
            // One touch per building per evaluation: a second dial on a
            // building already commanded this eval is contradictory.
            if (is_dial && std::find(touched_this_eval.begin(), touched_this_eval.end(),
                                     c.cmd.subject) != touched_this_eval.end())
            {
                // Counted as foregone too, though it is the weakest case — the
                // corp did not pass this up so much as already act on that
                // building. Included because excluding it would need the reader
                // to know this rule to interpret the number, and a runner-up
                // that silently omits some rejections is the same class of
                // half-truth this whole change is undoing.
                forgo(c);
                continue;
            }

            // Solvency gate (BL-203 bucket-aware): Must-Have/Should-Have carry
            // no capex so they are never floor-gated (they cannot starve
            // themselves); only Nice-to-Have (build/survey) spend is checked,
            // and against the STRICTER should-have-aware floor — the "a lower
            // bucket may never starve a higher one" rule, concretely enforced.
            // BL-1296 fix round: a STATE command's spend is the treasury's,
            // gated against what the treasury has uncommitted (less what this
            // evaluation already spent from it) — never the corp's balance.
            // BL-1401: one gate for either actor, through the view — the money
            // (actor_money: balance | uncommitted treasury) less this
            // evaluation's spend, above the same bucket-aware floor, which a
            // nation computes over its own buildings (corp_reserve_floor).
            {
            const float required_floor =
                (c.bucket == corp_priority_bucket::nice_to_have) ? nice_to_have_floor : floor_;
            const float spent_now = (c.cmd.as_nation != null_entity) ? state_spent : committed;
            // BL-1402 fix: the FLOOR is read against money BEFORE this tick's
            // operating costs, as a corporation's balance is - a nation's
            // treasury, not its uncommitted part, which has already set those
            // costs aside, so reading the floor against it counted them twice
            // and, once the fold gave a nation every building, starved its
            // builds. The uncommitted part stays the hard cap: a build never
            // spends what this tick's running needs.
            const float floor_money = actor.is_nation
                ? w.nations.at(actor.id).treasury : actor_money(w, actor);
            // BL-1442 (post-capacity starvation; AI_OPPONENT.md, "A plant the
            // treasury cannot run is not built"): a nation's producing build
            // must also leave, uncommitted, the funding gate's own bound for one
            // tick of the finished plant's running (`build_run_bound`, the
            // gate's `state_building_cost_bound` on the plant as it will stand),
            // over and above what this evaluation's earlier builds reserved the
            // same way. A plant the gate cannot fund idles the day it stands and
            // every day after while its owner's income does not grow — measured
            // 2026-11-03 on the 16 library seeds, 45 state plants built in play
            // standing unfunded at tick 50, most of them on treasuries that
            // spent their last credits on the build.
            const float run_bound = (actor.is_nation && is_build)
                ? build_run_bound(w, reg, c.cmd) : 0.0f;
            // BL-1980: while it saves for its Launchpad, a plant waits (the saving is more than
            // it holds). A generator its grid is short of does not: a dark grid idles the
            // plants the saving is made from.
            const bool a_plant = is_build && !c.grid_fed
                && (c.cmd.type == building_type::extraction_site
                    || c.cmd.type == building_type::processing_facility);
            const bool over_room = actor.is_nation
                && actor_money(w, actor) - spent_now - c.spend - run_reserved - run_bound
                       < (a_plant ? pad_saving : 0.0f);
            if (c.spend > 0.0f &&
                (floor_money - spent_now - c.spend <= required_floor || over_room))
            {
                if (bt != nullptr && is_build)
                    ++((floor_money - spent_now - c.spend <= required_floor) ? bt->floor_gated : bt->room_gated);
                if (bt != nullptr && is_build)
                    bt->spend_gated += c.spend;
                if (bt != nullptr && c.cmd.verb == corp_verb::place_road) ++bt->road.gated; // BL-1837
                forgo(c); // could not afford it — foregone in the strongest sense

                // (BL-1639 (retire survey probe): a cash-gated survey no longer asks
                // its home nation to fund it; there is no survey to buy.)
                continue;
            }
            } // the solvency gate (BL-1296, BL-1401)

            // Resolve the log's body tag BEFORE the command mutates the world —
            // a demolish erases its subject from w.buildings, so resolving
            // after apply_corp_command would silently lose the tag.
            const entity_id log_body = resolve_command_body(w, c.cmd);

            entity_id built = null_entity;
            const bool laid_later = roads_together && is_road;
            if (laid_later)
                chosen_roads.push_back(c.cmd);
            const corp_command_result applied_as = laid_later ? corp_command_result::applied
                                                              : apply_corp_command(w, reg, c.cmd, &built);
            if (bt != nullptr && is_road && !laid_later) // BL-1837: observability only
            {
                if (applied_as == corp_command_result::applied) { ++bt->road.applied; ++bt->road.applied_by_body[tile_body(w, c.cmd.tile)]; }
                else { ++bt->road.refused; ++bt->road.refused_by[static_cast<int>(applied_as)]; }
            }
            if (applied_as != corp_command_result::applied)
            {
                // A SEAM REFUSAL IS NOT A FOREGONE OPTION, and this line is
                // BL-696's actual cause (it called forgo(c) until 2026-08-31).
                //
                // NR-232's definition folded "rejected by the seam" in with
                // "rejected by a budget or the solvency gate", and the three are
                // not the same fact. A budget-capped candidate is an option the
                // corp HAD and did not take — the counterfactual the feed's
                // margin column exists to show. A seam-refused one was never
                // available to take at all: `apply_corp_command` mutates nothing
                // on refusal, and the corp made no choice about it.
                //
                // It matters because refusals are not rare, they are STRUCTURAL,
                // and they carry the largest scores in the list. The recipe
                // margin-chase (above) is deliberately enumerated WITHOUT the
                // switch cost and WITHOUT the cooldown the seam enforces at
                // apply time — BL-430's stated call — so the same handful of
                // high-scoring chases are proposed and refused every evaluation.
                // Measured on the shipped world (24 quarters, spectated):
                // 160 of 249 rejections scoring over 50 were seam-refused
                // `set_recipe` candidates, so the top refused chase became the
                // runner-up on EVERY decision that corp took, every row in the
                // feed read "overridden", and the conviction bar sat at zero on
                // all of them. The one surface onto rival reasoning reported the
                // same thing about every decision, which is the same as
                // reporting nothing.
                //
                // Not counting a refusal is therefore the fix at the cause. The
                // refusal itself is unchanged and still benign (see the
                // apply-then-count note below): the candidate consumes no action
                // slot and the next-best candidate is still tried.
                if (bt != nullptr && is_build) ++bt->refused;
                continue; // a seam rejection mutates nothing; just skip it
            }

            // APPLY THEN COUNT, and the order is load-bearing rather than
            // incidental. Every budget counter below is incremented only after
            // the seam has actually applied the command, so a rejected candidate
            // consumes no action slot and the next-best candidate is still tried
            // in the same evaluation.
            //
            // This is what makes every enumeration/seam disagreement in this file
            // BENIGN instead of a stall. Enumeration re-checks placement itself,
            // but not always with the seam's exact budget — the extraction-site
            // candidate above deliberately skips the logistics-reach rule that
            // construct_building enforces (the muster-base candidate agreed with
            // the seam's budget in BL-379) — so a candidate the seam refuses is a
            // thing that can happen by construction. Counting first would let one
            // such candidate spend the corp's single build slot every evaluation
            // and starve genuine economic builds indefinitely.
            //
            // Nothing asserts this ordering. Reordering these lines, or moving the
            // increments above the apply, reintroduces that starvation silently.
            if (c.cmd.as_nation != null_entity)
                state_spent += c.spend;
            else
                committed += c.spend;
            if (is_build && actor.is_nation)
                run_reserved += build_run_bound(w, reg, c.cmd); // BL-1442 (above)
            if (is_build)  ++builds;
            if (is_build)  eval_dirty = true;
            if (bt != nullptr && is_build) ++bt->applied;
            // BL-1309 / BL-1395 grants: the hubs the build was scored with, laid in the
            // same decision through the same legal verb, paid by the same book. The chain
            // is RE-PLANNED from the world as it stands after each hub (the build itself
            // now stands), stops the moment the site is covered, and never lays more hubs
            // than it was priced with. A hub the verb refuses ends it: nothing is carried
            // to a later tick. On the player's nation's ground: the 2026-10-15 rule as it
            // was - one hub, on the tile or the first land neighbour that takes it.
            if (is_build && c.needs_source && built != null_entity && lp_may_source
                && c.depot_tile != null_entity)
            {
                // BL-1843: the one depot the build was priced with, laid in the same decision
                // through the same verb; a refusal ends it, nothing carried to a later tick.
                corp_command hc;
                hc.tick = c.cmd.tick; hc.corp = c.cmd.corp; hc.as_nation = c.cmd.as_nation;
                hc.verb = corp_verb::build; hc.type = building_type::inland_logistics_hub; hc.tile = c.depot_tile;
                entity_id hub = null_entity;
                if (!placement_rules::tile_has_site_under_construction(w, c.depot_tile)
                    && apply_corp_command(w, reg, hc, &hub) == corp_command_result::applied)
                {
                    lp_bill_routes = lp_route_cache{};
                    lp_route_cache_prepare(w, &reg, lp_bill_routes);
                    agency_event hev{};
                    hev.corp = corp; hev.building = hub; hev.what = agency_event::kind::built; hev.tile = c.depot_tile;
                    report.agency_events.push_back(hev);
                }
            }
            if (is_dial)   ++(is_state_dial ? state_dials : dials);

            if (is_survey) ++surveys;
            if (is_hire)   ++hires;
            if (is_trade && !is_reserve) ++trades;
            if (is_dispatch) ++dispatches;
            if (is_road)     ++roads;

            // Cooldown on the touched building (anti-thrash). A trade command's
            // subject is a body, so it records no touch — the anti-duplicate rule
            // in the trade block above is what stops it thrashing. A dispatch's
            // subject is a market, for the identical reason — nothing here to
            // cool down, and the enumeration's own single-best-candidate cap is
            // what stops it thrashing.
            // BL-1837: a road's subject is a crossing, not a building - no touch either.
            if (!is_trade && !is_dispatch && !is_road)
            {
                const entity_id touched = is_build ? built : c.cmd.subject;
                if (const auto tb = w.buildings.find(touched); tb != w.buildings.end())
                {
                    tb->second.ai_cooldown = p.cooldown_evals;
                }
                touched_this_eval.push_back(touched);
            }

            // Decision log: command + winning score. The runner-up is filled in
            // after the loop, once every foregone candidate has been seen
            // (NR-232 — see the `pending` declaration above). Held here in
            // application order; the flush below preserves it.
            pending_decision pd;
            pd.d.tick          = tick;
            pd.d.corp          = corp;
            pd.d.command       = c.cmd;
            pd.d.winning_score = c.score;
            pd.d.reason        = c.reason;
            pd.log_body        = log_body;
            pending.push_back(std::move(pd));

            // Agency event so the chat feed can render the command (BL-205).
            agency_event ev{};
            ev.corp     = corp;
            ev.building = (is_build || is_hire) ? built : c.cmd.subject;
            switch (c.cmd.verb)
            {
                case corp_verb::build:
                    ev.what = agency_event::kind::built; ev.tile = c.cmd.tile; break;
                case corp_verb::demolish:
                    ev.what = agency_event::kind::demolished; break;
                case corp_verb::set_recipe:
                    ev.what = agency_event::kind::recipe_switch; ev.new_recipe = c.cmd.recipe; break;
                case corp_verb::set_workforce:
                    ev.what = agency_event::kind::workforce_set; ev.value = c.cmd.workforce; break;
                case corp_verb::idle:
                    ev.what = agency_event::kind::idled; break;
                case corp_verb::resume:
                    ev.what = agency_event::kind::resumed; break;
                case corp_verb::place_road:
                    ev.what = agency_event::kind::road_placed; ev.tile = c.cmd.tile;
                    ev.value = c.cmd.road_tier; break;
                case corp_verb::survey:
                    ev.what = agency_event::kind::survey_dispatched; ev.tile = c.cmd.subject; break;
                case corp_verb::hire_unit:
                    ev.what = agency_event::kind::hired; ev.tile = c.cmd.tile;
                    ev.value = c.cmd.unit_type; break;
                case corp_verb::place_sell_order:
                    ev.what = agency_event::kind::order_placed; ev.tile = c.cmd.subject;
                    ev.value = static_cast<int>(c.cmd.target); break;
                case corp_verb::remove_sell_order:
                    ev.what = agency_event::kind::order_removed; ev.tile = log_body; break;
                case corp_verb::set_workforce_auto:
                    // No agency kind of its own: handing one dial back to the
                    // solver is not an event the chat feed should narrate, and the
                    // scorer never emits it (it is a player/agent press). Reported
                    // as a workforce move, which is what it is.
                    ev.what = agency_event::kind::workforce_set;
                    ev.value = w.buildings.count(c.cmd.subject)
                                   ? w.buildings.at(c.cmd.subject).workforce_target : 0;
                    break;
                // BL-350's procurement trio. There is no agency_event::kind for a
                // contract yet, and inventing one here would put a kind in the
                // chat feed that nothing renders. What matters is that these no
                // longer fall out of the switch UNHANDLED: `agency_event ev{}`
                // zero-initialises, and kind 0 is `recipe_switch`, so an
                // unhandled verb would have narrated a contract as "switched
                // recipe" — a wrong statement rather than a missing one. The
                // scorer does not emit these today; an agent on the MCP seam
                // can, and this path runs for whatever the seam applies.
                //
                // Reported as a recipe_switch would be a lie, so instead the
                // event is not pushed at all: `continue` past the feed for verbs
                // the feed has no vocabulary for, leaving the world history log
                // below (which narrates from the verb label, and now knows all
                // fifteen) as the record.
                case corp_verb::request_quote:
                case corp_verb::accept_quote:
                case corp_verb::cancel_contract:
                // BL-452's convoy pair joins them for the same reason: the chat
                // feed has no vocabulary for a convoy, and kind 0 is
                // `recipe_switch`, so falling out of the switch would narrate a
                // dispatch as a recipe change — a wrong statement rather than a
                // missing one.
                case corp_verb::dispatch_convoy:
                case corp_verb::hold_convoy:
                // BL-1266's trade verbs: no feed vocabulary for a trade yet.
                case corp_verb::set_trade:
                case corp_verb::clear_trade:
                case corp_verb::set_trade_reserve:
                    ev.corp = null_entity; // sentinel: "no feed event for this verb"
                    break;
            }
            if (ev.corp != null_entity)
                report.agency_events.push_back(ev);

            // World history log (BL-208): additive; economy_report's own
            // agency_events flow (chat feed, BL-205) is untouched. A verb with no
            // feed vocabulary (the sentinel above) writes no agency entry either:
            // narrating its zero-initialised event would read "Corp 0 switched
            // recipe" - a wrong statement. Its `decision` entry still records it.
            if (ev.corp != null_entity)
            {
                world_history_entry log_entry;
                log_entry.timestamp = tick;
                log_entry.topic     = history_topic::agency;
                log_entry.body      = log_body;
                log_entry.corp      = corp;
                log_entry.event     = narrate_agency_event(ev);
                w.history_log.push_back(std::move(log_entry));
            }
        }

        // ---- Flush this evaluation's decisions (NR-232) ---------------------
        // Deferred to here because `best_rejected` is only complete once the
        // whole candidate list has been walked. Order is application order, and
        // the ring push and the `decision`-topic log append stay one-for-one in
        // that order — the positional pairing the decision feed relies on to
        // recover pre-ring rows (BL-407) is unchanged.
        //
        // What DID change: `decision` and `agency` entries no longer alternate
        // within one evaluation — the agency entries are appended above, per
        // command, and the decision entries all land here. Nothing reads the
        // two topics as an interleaved sequence (the feed filters by topic and
        // ignores `agency` entirely), but a future reader that wants to pair a
        // decision with its agency event must match on fields, not on adjacency.
        for (pending_decision& pd : pending)
        {
            // BL-696: the best option foregone IN THIS DECISION'S OWN FAMILY —
            // the only comparison that is on one scale (see `candidate_family`).
            pd.d.runner_up =
                best_rejected[static_cast<std::size_t>(family_of(pd.d.command))];
            w.ai_decisions.push(pd.d);

            // BL-704: stream the decision to the opt-in trace sink, HERE rather
            // than by reading the ring later, because the ring wraps at 256 --
            // and once it has, an end-of-run dump reports the tail and silently
            // drops everything before it. (Measured on decision_trace_harness's
            // fixture: the first wrap lands near tick 2200, later than a
            // back-of-envelope estimate suggests but a certainty over a
            // campaign. Streaming costs the same and removes the failure mode
            // rather than deferring it.) Off by default; when off this
            // is one always-false branch (decision_trace.hpp). Write-only: the
            // sink is an observation the simulation never reads back, and
            // `decision_trace_harness` T1 pins that by requiring an identical
            // state_hash with tracing on and off.
            decision_trace::record(pd.d);

            world_history_entry log_entry;
            log_entry.timestamp = tick;
            log_entry.topic     = history_topic::decision;
            log_entry.body      = pd.log_body;
            log_entry.corp      = corp;
            log_entry.event     = narrate_corp_decision(pd.d);
            w.history_log.push_back(std::move(log_entry));
        }
    }

    // `roads_together`: the month's roads, in the order chosen, through the same verb.
    if (!chosen_roads.empty())
    {
        const road_lay_batch batch(w); // one rebuild of the paths, after the last
        for (const corp_command& cmd : chosen_roads)
        {
            const corp_command_result r = apply_corp_command(w, reg, cmd);
            if (w.nations.count(cmd.corp) == 0)
                continue;
            auto& tally = nation_build_tally_log()[cmd.corp].road; // BL-1837: observability only
            if (r == corp_command_result::applied) { ++tally.applied; ++tally.applied_by_body[tile_body(w, cmd.tile)]; }
            else { ++tally.refused; ++tally.refused_by[static_cast<int>(r)]; }
        }
    }
}

// ---------------------------------------------------------------------------
// State export — the visibility-honest per-corp blackboard
// ---------------------------------------------------------------------------

namespace {

void add_fact(corp_blackboard& bb, int tick, entity_id subject, std::string predicate,
              double value, float confidence, fact_provenance prov)
{
    corp_fact f;
    f.tick       = tick;
    f.subject    = subject;
    f.predicate  = std::move(predicate);
    f.value      = value;
    f.confidence = confidence;
    f.provenance = prov;
    bb.facts.push_back(std::move(f));
}

std::string res_pred(const char* stem, std::size_t r)
{
    char buf[48];
    std::snprintf(buf, sizeof buf, "%s:%zu", stem, r);
    return buf;
}

} // namespace

corp_blackboard export_corp_blackboard(const world& w, entity_id corp, int tick)
{
    corp_blackboard bb;
    bb.corp = corp;
    bb.tick = tick;

    // BL-1407: the actor is a NATION (the corporation is deleted).
    const auto cit = w.nations.find(corp);
    if (cit == w.nations.end())
        return bb;
    const nation_component& cc = cit->second;

    // Section 0 — own nation: cash (its treasury), buildings in full. own_asset.
    add_fact(bb, tick, corp, "cash", cc.treasury, 1.0f, fact_provenance::own_asset);
    add_fact(bb, tick, corp, "treasury", cc.treasury, 1.0f, fact_provenance::own_asset);
    {
        std::vector<entity_id> own = cc.state_assets;
        std::sort(own.begin(), own.end());
        for (const entity_id bid : own)
        {
            const auto bit = w.buildings.find(bid);
            if (bit == w.buildings.end())
                continue;
            const building_component& b = bit->second;
            add_fact(bb, tick, bid, "building_type", static_cast<double>(b.type), 1.0f, fact_provenance::own_asset);
            add_fact(bb, tick, bid, "building_tile", static_cast<double>(b.tile), 1.0f, fact_provenance::own_asset);
            add_fact(bb, tick, bid, "building_recipe", static_cast<double>(b.recipe), 1.0f, fact_provenance::own_asset);
            add_fact(bb, tick, bid, "building_workforce_target", b.workforce_target, 1.0f, fact_provenance::own_asset);
            add_fact(bb, tick, bid, "building_decommissioned", b.decommissioned ? 1.0 : 0.0, 1.0f, fact_provenance::own_asset);
        }
        // BL-1407: every building above is the nation's own (state industry and
        // private retired into one); the idle flag the funding gate sets rides it.
        for (const entity_id bid : own)
            if (const auto bit = w.buildings.find(bid); bit != w.buildings.end())
                add_fact(bb, tick, bid, "building_idle", bit->second.state_idle ? 1.0 : 0.0, 1.0f,
                         fact_provenance::own_asset);

        // BL-1265 / BL-1266: no pools (the corporation holds no stock); its own
        // TRADE state instead — the points it made, its reserve, and each of its
        // manual trades as a fact on the trade's source market whose predicate
        // names the good and whose value is the points it assigns.
        add_fact(bb, tick, corp, "trade_points", cc.trade_points, 1.0f, fact_provenance::own_asset);
        add_fact(bb, tick, corp, "trade_reserve", cc.trade_reserve, 1.0f, fact_provenance::own_asset);
        for (const standing_trade& t : w.trades) // placement order: the spending order
            if (t.owner == corp)
                add_fact(bb, tick, t.from_market,
                         res_pred("trade_points", static_cast<std::size_t>(t.resource)),
                         t.points, 1.0f, fact_provenance::own_asset);

        // BL-470 Rider 1 — the blackboard export takes over BL-393's open
        // half (units were write-only and inert, so no scorer could see them
        // to command them). Own force only: reading the corp's OWN units
        // engages no BL-068 visibility rule, exactly like the cash/buildings/
        // pools above. Rivals stay gated as everywhere else in this function
        // — this section has no rival counterpart.
        {
            std::vector<entity_id> own_units;
            for (const auto& [uid, u] : w.units)
                if (u.owner == corp)
                    own_units.push_back(uid);
            std::sort(own_units.begin(), own_units.end());
            for (const entity_id uid : own_units)
            {
                const unit_component& u = w.units.at(uid);
                add_fact(bb, tick, uid, "unit_tile", static_cast<double>(u.position), 1.0f, fact_provenance::own_asset);
                // BL-511: the unit STORES a tile and DERIVES its province. Since
                // 2026-10-27 march_unit takes a TILE again (`unit_tile` is the
                // vocabulary a destination is named in); the province stays as a
                // reading. 0 = the tile is unpartitioned.
                add_fact(bb, tick, uid, "unit_province",
                         static_cast<double>(w.provinces.province_of(u.position)), 1.0f,
                         fact_provenance::own_asset);
                add_fact(bb, tick, uid, "unit_type", static_cast<double>(u.type), 1.0f, fact_provenance::own_asset);
                add_fact(bb, tick, uid, "unit_count", static_cast<double>(u.count), 1.0f, fact_provenance::own_asset);
                add_fact(bb, tick, uid, "unit_strength", static_cast<double>(unit_strength(w, u)), 1.0f, fact_provenance::own_asset);
                // order state: 0 = holding (no order), 1 = marching to unit_order_dest.
                const bool has_order = u.order.dest != null_entity;
                add_fact(bb, tick, uid, "unit_order_state", has_order ? 1.0 : 0.0, 1.0f, fact_provenance::own_asset);
                if (has_order)
                {
                    add_fact(bb, tick, uid, "unit_order_dest", static_cast<double>(u.order.dest), 1.0f, fact_provenance::own_asset);
                    // The province the destination tile lies in — a reading, since
                    // every march goes to a tile (2026-10-27): `unit_order_dest` is
                    // the command.
                    add_fact(bb, tick, uid, "unit_order_dest_province",
                             static_cast<double>(w.provinces.province_of(u.order.dest)), 1.0f,
                             fact_provenance::own_asset);
                }
            }
        }

        // BL-1449 (air combat): the corp's OWN wings — base, class row, HP, mission
        // and its provinces — and the hostile units its air has REVEALED (superiority
        // or recon over their province). No unit fog consumes the reveal set yet, so
        // this export (and the verify API) is its reader. Own facts only, as above.
        {
            for (const auto& [wid, wg] : w.wings) // ascending id
            {
                if (wg.owner != corp)
                    continue;
                add_fact(bb, tick, wid, "wing_airbase", static_cast<double>(wg.airbase), 1.0f, fact_provenance::own_asset);
                add_fact(bb, tick, wid, "wing_type", static_cast<double>(wg.type), 1.0f, fact_provenance::own_asset);
                add_fact(bb, tick, wid, "wing_hp_ppm", static_cast<double>(wg.hp_ppm), 1.0f, fact_provenance::own_asset);
                add_fact(bb, tick, wid, "wing_muster_days", static_cast<double>(wg.muster_days), 1.0f, fact_provenance::own_asset);
                add_fact(bb, tick, wid, "wing_mission", static_cast<double>(wg.mission), 1.0f, fact_provenance::own_asset);
                for (const uint32_t p : wg.provinces)
                    add_fact(bb, tick, wid, "wing_province", static_cast<double>(p), 1.0f, fact_provenance::own_asset);
            }
            for (const auto& [viewer, uid] : w.air_revealed) // ordered
            {
                if (viewer != corp)
                    continue;
                const auto uit = w.units.find(uid);
                if (uit == w.units.end())
                    continue;
                add_fact(bb, tick, uid, "revealed_unit_tile", static_cast<double>(uit->second.position),
                         1.0f, fact_provenance::rival_visible);
            }
        }
    }

    // Section 1 — markets: prices + supply/demand aggregates. Public (BL-068).
    {
        std::vector<entity_id> mids;
        for (const auto& kv : w.markets)
            mids.push_back(kv.first);
        std::sort(mids.begin(), mids.end());
        for (const entity_id mid : mids)
        {
            const market_component& m = w.markets.at(mid);
            for (std::size_t r = 0; r < resource_count; ++r)
            {
                if (m.base_price[r] <= 0.0f)
                    continue; // untraded resource — no public quote
                add_fact(bb, tick, mid, res_pred("price", r),
                         (m.price[r] > 0.0f) ? m.price[r] : m.base_price[r],
                         1.0f, fact_provenance::public_market);
                add_fact(bb, tick, mid, res_pred("supply", r), m.supply[r], 1.0f, fact_provenance::public_market);
                add_fact(bb, tick, mid, res_pred("demand", r), m.demand[r], 1.0f, fact_provenance::public_market);
            }
        }
    }

    // Section 2 — rival buildings: existence, type, tile ONLY (BL-068 —
    // internals private: no cash, no pools, no recipe, no workforce).
    {
        // BL-1407: every rival is a NATION; its buildings on public terms —
        // existence, type, tile and owner.
        std::vector<entity_id> state_nations;
        for (const auto& [nid, nc] : w.nations)
            if (!nc.state_assets.empty() && nid != corp)
                state_nations.push_back(nid);
        std::sort(state_nations.begin(), state_nations.end());
        for (const entity_id nid : state_nations)
        {
            std::vector<entity_id> theirs = w.nations.at(nid).state_assets;
            std::sort(theirs.begin(), theirs.end());
            for (const entity_id bid : theirs)
            {
                const auto bit = w.buildings.find(bid);
                if (bit == w.buildings.end())
                    continue;
                add_fact(bb, tick, bid, "rival_building_type",
                         static_cast<double>(bit->second.type), 1.0f, fact_provenance::rival_visible);
                add_fact(bb, tick, bid, "rival_building_tile",
                         static_cast<double>(bit->second.tile), 1.0f, fact_provenance::rival_visible);
                add_fact(bb, tick, bid, "rival_building_owner",
                         static_cast<double>(nid), 1.0f, fact_provenance::rival_visible);
            }
        }
    }


    // Section 3 — tile deposits for SURVEYED regions only (geographic fog).
    // Fog design call (header): the world survey state applies uniformly per
    // corp; provenance `survey` tags the facts a per-corp fog would filter.
    {
        std::vector<entity_id> tids;
        for (const auto& [tid, tc] : w.tiles)
        {
            if (placement_rules::is_water_tile(tc.substrate))
                continue;
            if (!tile_surveyed(w, corp, tc)) // NR-1409: the blackboard's own nation
                continue;
            if (placement_rules::extractable_deposit(tc) <= 0.0f)
                continue;
            tids.push_back(tid);
        }
        std::sort(tids.begin(), tids.end());
        for (const entity_id tid : tids)
        {
            const tile_component& tc = w.tiles.at(tid);
            for (const resource_type rt : placement_rules::k_extractable)
            {
                const std::size_t r = static_cast<std::size_t>(rt);
                if (tc.resource_deposit[r] > 0.0f)
                    add_fact(bb, tick, tid, res_pred("tile_deposit", r),
                             tc.resource_deposit[r], 1.0f, fact_provenance::survey);
            }
        }
    }

    // Section 4 — activity fog: body tiers for KNOWN bodies only. The tier
    // store is player-derived (BL-089); applied uniformly per corp (see header).
    {
        std::vector<entity_id> body_ids;
        for (const auto& kv : w.bodies)
            body_ids.push_back(kv.first);
        std::sort(body_ids.begin(), body_ids.end());
        for (const entity_id body : body_ids)
        {
            const activity_vis v = body_activity_visibility(w, body, tick);
            if (v == activity_vis::unknown)
                continue;
            const float conf = (v == activity_vis::visible) ? 1.0f
                             : (v == activity_vis::known)   ? 0.7f : 0.4f;
            add_fact(bb, tick, body, "body_activity",
                     static_cast<double>(static_cast<uint8_t>(v)), conf, fact_provenance::route);
        }
    }

    return bb;
}

// ---------------------------------------------------------------------------
// JSONL serialisation (BL-206) — one writer, deterministic bytes.
// ---------------------------------------------------------------------------

const char* fact_provenance_name(fact_provenance p)
{
    switch (p)
    {
    case fact_provenance::own_asset:     return "own-asset";
    case fact_provenance::public_market: return "public-market";
    case fact_provenance::rival_visible: return "rival-visible";
    case fact_provenance::survey:        return "survey";
    case fact_provenance::route:         return "route";
    }
    return "unknown";
}

void to_jsonl(const corp_blackboard& bb, std::ostream& out)
{
    char buf[64];
    for (const corp_fact& f : bb.facts)
    {
        out << "{\"_v\":" << bb._v
            << ",\"t\":" << f.tick
            << ",\"subject\":" << f.subject
            << ",\"predicate\":\"" << f.predicate << '"';
        std::snprintf(buf, sizeof buf, "%.9g", f.value);
        out << ",\"value\":" << buf;
        std::snprintf(buf, sizeof buf, "%.4g", static_cast<double>(f.confidence));
        out << ",\"confidence\":" << buf
            << ",\"provenance\":\"" << fact_provenance_name(f.provenance) << "\"}\n";
    }
}
