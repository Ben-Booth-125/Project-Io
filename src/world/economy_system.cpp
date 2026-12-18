#include "economy_system.hpp"
#include "army_groups.hpp" // BL-1737: prune_army_groups
#include "space_units.hpp" // BL-1595: run_space_unit_day
#include "space_battle.hpp" // BL-1597: run_space_battle_day
#include "debris.hpp"       // BL-1598: run_space_debris_day
#include "space_bombard.hpp" // BL-1599: run_space_strike_day
#include "war.hpp" // BL-1428: note_war_battles, run_war_quarter
#include "logistic_points.hpp"
#include "lp_bill.hpp" // BL-1843: the Logistic Point bill gates production

#include "import_rule.hpp"     // shelf_imports: a body imports only what it makes (BL-1921)
#include "input_reach.hpp"     // recipe_inputs_obtainable (BL-1206 recipe rescue gate)

#include "battle_system.hpp"   // run_battles (BL-467 engagement trigger)
#include "budget_system.hpp"   // compute_building_opex, body_mean_habitability (BL-181 solver)
#include "building_profit.hpp" // estimate_building_profit (BL-079 corp agency)
#include "corp_ai.hpp"         // run_corp_strategic_step (BL-202 strategic tier)
#include "fronts.hpp"          // reanchor_fronts, advance_fronts (BL-1427)
#include "logistics.hpp"       // invalidate_logistics_caches, tile_traversal_cost, intra_body_path (BL-470)
#include "market_clearing.hpp" // market_for_tile (BL-095 construction gate)
#include "placement_rules.hpp" // stack_output_scalar (BL-193 building stacks)
#include "road_generation.hpp"  // lay_port_lanes: a port lays its lanes on completion (Ben, 2026-10-25)
#include "river_generation.hpp" // BL-1340: hex_side_for_offset — a march pays the edge's road tier
#include "population_generation.hpp" // k_population_for_scale (BL-616 promotion/decline rungs)
#include "sentiment_emitters.hpp" // BL-1458/BL-1432: the emitters and the once-a-tick fold
#include "stance.hpp"          // is_hostile (BL-470's NR-344 march queue; BL-617 migration gate)
#include "nation_tech.hpp"     // recipe_unlocked, nation_scalar (BL-1273; BL-588 before it)
#include "space_assets.hpp"    // BL-1637: space_asset_params, the pad's boost dials
#include "rocket_flights.hpp"  // BL-1925: rocket_day_report, the losses a day reports
#include "space_tech_keys.hpp" // BL-1637: space_keys::dispatch, the intake's gate
#include "state_industry.hpp"  // BL-1296: plan_state_funding, the state ledger
#include "unit_roster.hpp"     // resolve_unit_upkeep (BL-454 unit pass), unit_roster_table (BL-470)
#include "workforce.hpp"
#include "campaign_settle.hpp" // BL-1452: k_campaign_settle_ticks - the settle keeps the stocks full
#include "carried_supplies.hpp" // BL-1678: the stocks the monthly draw buys
#include "construction.hpp"     // the build queue (Ben, 2026-11-25): start_queued_builds

#include <algorithm>
#include <array>
#include <chrono>
#include <memory>
#include <cmath>
#include <limits>
#include <tuple>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <set>
#include <functional>
#include <utility>
#include <vector>

namespace {

// --- Deposit depletion constants (backlog.json § Environment, settled 2026-06-15) ---
/// BL-428: record that @p corp has now produced @p r. Called from the two places
/// a good is actually created (run_extraction, run_processing) rather than from a
/// per-tick sweep, so the bit is set by the *event* of making something — a corp
/// cannot inherit depth from stock it merely bought.
///
/// Set-only. See corporation_component::produced_ever for why it never clears.
///
/// ⚠ WRITE-ONLY SINCE BL-692 (2026-08-29), AND DELIBERATELY SO. Retiring the
/// chain-depth gate removed the only *consumer* of this bit in the simulation:
/// nothing in `world/*` now reads `produced_ever` to decide anything. It is kept
/// — and still written every tick — for exactly one binding reason: it is PINNED
/// BY THE SAVE FORMAT (`world_save.cpp` writes it in field order for
/// `world_save_version` 16), so dropping it would break every existing save.
/// `corp_reached_depth` survives beside it as a computation with no caller in
/// `world/*`; `chain_depth.cpp`'s G-rows still exercise both.
///
/// This annotation is the point. NR-718's dead `panel_view` was a field written
/// and never read that LOOKED live, and it cost a session to rediscover. If you
/// are here because you found a write with no read: that is expected, it is
/// recorded, and the save seam is why. Do not delete it without moving the save
/// format, and do not assume it still gates anything — it gates nothing.
void mark_produced(world& w, entity_id corp, resource_type r)
{
    // BL-1407: the produced-ever record was the corporation's and is deleted
    // with it (the save seam that pinned it moved to v56); a nation keeps none.
    (void)w;
    (void)corp;
    (void)r;
}

/// Body that a building sits on (via its tile). null_entity if the tile is gone.
entity_id building_body(const world& w, const building_component& b)
{
    const auto it = w.tiles.find(b.tile);
    return (it != w.tiles.end()) ? it->second.body : null_entity;
}

/// World history log (BL-208): push an additional, non-evicting `agency`-topic
/// entry for a BL-079 reflex-tier action. Self-contained — history_topic and
/// world::history_log are already visible via world.hpp (this file already
/// includes it through economy_system.hpp), so this adds no new translation-
/// unit dependency for the existing tools/verify/README.md hand-written recipes
/// that link economy_system.cpp.
void log_reflex_agency(world& w, entity_id corp, entity_id body, const char* what)
{
    world_history_entry e;
    e.timestamp = w.current_day_tick;
    e.topic     = history_topic::agency;
    e.body      = body;
    e.corp      = corp;
    e.event     = std::string("Corp ") + std::to_string(corp) + " " + what;
    w.history_log.push_back(std::move(e));
}

/// BL-193 building stacks: the per-tick state one extraction site shares with the
/// rest of its tile's stack, handed down by the pre-pass in run_economy_step.
///
/// `rank` is the site's 1-based place in stored order (every rank yields in full
/// since the per-site decay was retired, Ben 2026-10-26). `taper` is computed ONCE per stack, against
/// the stack's COMBINED nominal draw rather than each site's own — that is what
/// makes a stack exhaust *together* instead of dribbling out of a spent deposit
/// one site at a time, and what makes a five-site stack burn its taper band five
/// sites' worth faster.
///
/// Only a stack of MORE THAN ONE site ever gets one of these (BL-347). A lone site's
/// combined nominal is its own nominal, so its shared taper is arithmetically the
/// self taper `run_extraction` computes anyway — pre-computing it bought nothing and
/// cost an entry per site in the world.
struct stack_draw
{
    int   rank             = 1;    ///< 1-based position in the tile's stack.
    float combined_nominal = 0.0f; ///< What the whole stack draws this tick, decay included.
    float taper            = 1.0f; ///< Shared depletion scalar (1 = reserve is ample).
};

} // namespace

// Exported (BL-346): declared in economy_system.hpp so the prospective estimator
// (building_profit.cpp) sizes a stack's combined draw from the same figure the tick
// draws, rather than re-deriving it. The anonymous namespace re-opens below.
float extraction_nominal(const world& w, const recipe_registry& reg,
                         const building_component& b, float contention,
                         entity_id corp)
{
    const auto tile_it = w.tiles.find(b.tile);
    if (tile_it == w.tiles.end())
        return 0.0f;
    const tile_component& tc = tile_it->second;
    const std::size_t     ri = static_cast<std::size_t>(b.target_resource);
    // Apply the player's workforce target (0–200 % of nominal capacity).
    const float wt_scalar = std::clamp(b.workforce_target / 100.0f, 0.0f, 2.0f);
    const building_economics& e = reg.economics(building_type::extraction_site);
    // BL-641: an under-supplied site runs badly. `building_supply_scalar`
    // returns exactly 1.0f for a fully-supplied building — the only state
    // reachable while the authored upkeep rates are zero — so the arithmetic
    // here is bit-for-bit what it was before the field existed.
    // BL-1198/BL-1199: a Well or a Fishing Wharf has no deposit; it runs at a
    // typical deposit's rate.
    const bool  depositless = placement_rules::is_depositless_site(w, b.tile, b.target_resource);
    const float rich = depositless
                     ? placement_rules::depositless_rate_scalar(b.target_resource)
                     : richness_rate_scalar(e, tc.resource_deposit[ri]);
    const float nominal = e.base_rate
         * rich
         * (b.workforce_assigned * contention)
         * wt_scalar
         * building_supply_scalar(b)
         * (1.0f - tc.hazard_level);
    // BL-1273/BL-1274: the owning corp's home nation's held-node
    // extraction_rate modifiers (scoped to this site's resource, or "all"),
    // folded into the single definition of the draw. A nation holding nothing
    // gets `nominal` back untouched — no arithmetic.
    // BL-1296: a state building answers to its own nation (owner_home_nation).
    const entity_id nation = owner_home_nation(w, corp);
    effect_target at;
    at.resource = static_cast<int>(b.target_resource);
    at.site     = extraction_site_name(b.target_resource, depositless); // "farm" is not a Fishing Wharf
    const float modified = nation_scalar(w, nation, modifier_subject::extraction_rate, at, nominal);
    // BL-1335 (NATIONS.md § Taxes and Discontent): Discontent on the GROUND the
    // site stands on — whoever owns it — cuts the draw, at the same point the
    // held-node modifiers apply. Exactly 1.0f (no arithmetic) below the bite.
    const float ground = discontent_output_scalar(w, b.tile, reg.tax());
    return ground == 1.0f ? modified : modified * ground;
}

// PRODUCTION.md § Extraction methods (BL-1867). Contracts in economy_system.hpp.
float extraction_method_shelf_fill(const world& w, const recipe_registry& reg, const market_component& mkt,
                                   const recipe& m, float root_units)
{
    const float res_mult = reg.price_band().reservation_mult;
    float fill = 1.0f;
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        const float need = extraction_method_need(m, r, root_units);
        if (!(need > 0.0f) || shelf_imports(w, reg, mkt, r)) // an empty shelf imports: never the binding input
            continue;
        const float held = shelf_admits(mkt, r, res_mult, /*off_buys=*/true)
                         ? std::max(0.0f, mkt.inventory[r]) : 0.0f;
        fill = std::min(fill, held / need);
    }
    return fill;
}

std::uint16_t extraction_stack_method(const world& w, const recipe_registry& reg, entity_id tile,
                                      resource_type target)
{
    return extraction_stack_method(w, reg,
        placement_rules::stack_members(w, tile, building_type::extraction_site, target));
}

std::uint16_t extraction_stack_method(const world& w, const recipe_registry& reg,
                                      const std::vector<entity_id>& members)
{
    for (const entity_id m : members)
        if (const auto it = w.buildings.find(m); it != w.buildings.end()
            && reg.extraction_method(it->second.recipe) != nullptr)
            return it->second.recipe;
    return no_recipe;
}

float extraction_stack_root(const world& w, const recipe_registry& reg, entity_id tile,
                            resource_type target, const building_component* except)
{
    float root = 0.0f;
    for (const entity_id m : placement_rules::stack_members(w, tile, building_type::extraction_site, target))
    {
        const auto it = w.buildings.find(m);
        if (it == w.buildings.end() || &it->second == except || it->second.decommissioned
            || it->second.ticks_remaining > 0 || it->second.state_idle)
            continue;
        root += std::max(0.0f, extraction_nominal(w, reg, it->second, 1.0f));
    }
    return root;
}

float extraction_full_units(const recipe_registry& reg, const building_component& b, float root_units)
{
    const recipe* m = reg.extraction_method(b.recipe);
    return m != nullptr ? root_units * m->output_multiplier : root_units;
}

float method_input_unit_cost(const world& w, const recipe_registry& reg, const market_component& mkt, std::size_t r)
{
    return shelf_imports(w, reg, mkt, r)
        ? import_price(mkt, r, reg.price_band().import_mult, reg.price_band().ceil_mult) * k_import_quantity_mult
        : posted_price(mkt, r);
}

float extraction_method_input_cost(const world& w, const recipe_registry& reg, const market_component& mkt,
                                   const recipe& m, float root_units, float fill)
{
    float cost = 0.0f;
    for (std::size_t r = 0; r < resource_count; ++r)
        if (const float need = extraction_method_need(m, r, root_units); need > 0.0f)
            cost += need * fill * method_input_unit_cost(w, reg, mkt, r);
    return cost;
}

// PRODUCTION.md § Power is an input (Ben, 2026-12-11). Contract in economy_system.hpp.
float building_power_need(const recipe_registry& reg, const building_component& b,
                          float contention)
{
    if (b.type != building_type::extraction_site && b.type != building_type::processing_facility)
        return 0.0f;
    constexpr std::size_t pw = static_cast<std::size_t>(resource_type::power);
    if (!reg.grid_goods().grid(pw))
        return 0.0f;
    const float rate = building_upkeep_goods(reg.building_upkeep(), b.type, reg.era())[pw];
    if (!(rate > 0.0f))
        return 0.0f;
    if (b.type == building_type::processing_facility)
    {
        const recipe* rc = reg.get_recipe(b.recipe);
        if (rc == nullptr || rc->retired || rc->outputs[pw] > 0.0f)
            return 0.0f; // no recipe, a retired one, or a power plant: draws none
    }
    constexpr float default_staffing = 0.5f; // construction_initial_workforce
    const float wt_scalar = std::clamp(b.workforce_target / 100.0f, 0.0f, 2.0f);
    return rate * (b.workforce_assigned * contention * wt_scalar / default_staffing)
         * building_output_share(b);
}

// BL-1209 (MARKETS.md § Price resolution, "A short shelf is shared pro-rata",
// Ben 2026-10-07). Contract in economy_system.hpp. The rule this replaces is
// first-come by id: a dip under the ceiling let the lowest-numbered plants
// empty the shelf while the rest starved (BL-1207, handoff starvation).
shelf_ration_plan plan_short_shelves(const world& w, const std::vector<shelf_claimant>& cl,
                                     const std::map<entity_id, std::array<float, resource_count>>* held_back)
{
    using row = std::array<float, resource_count>;
    const std::size_t n = cl.size();
    shelf_ration_plan plan;
    plan.contends.assign(n, 0);
    plan.hopeless.assign(n, 0);
    plan.floor.assign(n, row{});
    plan.reserved_after.assign(n, row{});
    plan.on_contended.assign(n, std::array<bool, resource_count>{});
    if (n == 0)
        return plan;

    // The shelf as the phase opens. Lookups only; nothing iterates a hash map.
    auto shelf_of = [&](entity_id m, std::size_t r) -> float {
        const auto it = w.markets.find(m);
        if (it == w.markets.end())
            return 0.0f;
        float held = 0.0f;
        if (held_back != nullptr)
            if (const auto hb = held_back->find(m); hb != held_back->end())
                held = hb->second[r];
        return std::max(0.0f, it->second.inventory[r] - held);
    };

    // Total admitted want per (shelf, good), summed in visit order (a fixed
    // order, so the float sum replays). `skip` leaves the hopeless out.
    auto totals = [&](const std::vector<char>* skip) {
        std::unordered_map<entity_id, row> t;
        for (std::size_t i = 0; i < n; ++i)
        {
            if (skip != nullptr && (*skip)[i])
                continue;
            row* tr = nullptr;
            for (std::size_t r = 0; r < resource_count; ++r)
            {
                if (!(cl[i].claim[r] > 0.0f))
                    continue;
                if (tr == nullptr)
                    tr = &t[cl[i].market]; // value-initialised: zeros
                (*tr)[r] += cl[i].claim[r];
            }
        }
        return t;
    };

    const std::unordered_map<entity_id, row> t_all = totals(nullptr);
    auto contended = [&](entity_id m, std::size_t r) {
        const auto it = t_all.find(m);
        return it != t_all.end() && it->second[r] > shelf_of(m, r);
    };
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t r = 0; r < resource_count; ++r)
            if (cl[i].claim[r] > 0.0f && contended(cl[i].market, r))
            {
                plan.contends[i] = 1;
                plan.on_contended[i][r] = true;
                plan.any = true;
            }
    if (!plan.any)
        return plan;

    // HOPELESS at the best case: each gating good met by the pool's take plus
    // as much of the claim as the whole shelf holds. An empty co-input shelf
    // is a share of 0, so the draw is marked here, once — no drop loop.
    for (std::size_t i = 0; i < n; ++i)
    {
        if (!plan.contends[i])
            continue;
        const shelf_claimant& c = cl[i];
        float cov = std::numeric_limits<float>::infinity();
        bool gated = false;
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            if (!c.gates[r] || !(c.need[r] > 0.0f))
                continue;
            gated = true;
            const float got = c.own[r] + std::min(c.claim[r], shelf_of(c.market, r));
            cov = std::min(cov, got / c.need[r]);
        }
        if (gated && !(cov > 0.0f && cov >= c.threshold))
            plan.hopeless[i] = 1;
    }

    // The FLOOR: the same share of every hopeful claimant's want.
    const std::unordered_map<entity_id, row> t = totals(&plan.hopeless);
    for (std::size_t i = 0; i < n; ++i)
    {
        if (!plan.contends[i] || plan.hopeless[i])
            continue;
        const auto it = t.find(cl[i].market);
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            if (!(cl[i].claim[r] > 0.0f) || !contended(cl[i].market, r) || it == t.end())
                continue;
            const float total = it->second[r];
            const float shelf = shelf_of(cl[i].market, r);
            plan.floor[i][r] = (total > shelf) ? cl[i].claim[r] * (shelf / total) : cl[i].claim[r];
        }
    }

    // RESERVED AFTER: the floors of the claimants still to come, per shelf — a
    // suffix sum, accumulated in reverse visit order.
    std::unordered_map<entity_id, row> suffix;
    for (std::size_t k = n; k-- > 0;)
    {
        auto& sfx = suffix[cl[k].market];
        plan.reserved_after[k] = sfx;
        for (std::size_t r = 0; r < resource_count; ++r)
            sfx[r] += plan.floor[k][r];
    }
    return plan;
}

namespace {

/// Extraction: credit the site's tile market with its TARGET and draw it from
/// the target's finite reserve. Nominal output is
/// base_rate × richness × workforce × (1 − hazard), in full at every stack rank
/// (BL-193; Ben 2026-10-26); it tapers as the *stack's* shared reserve nears
/// empty and the building reports `exhausted` once it can draw nothing. Deposits
/// never refill.
///
/// A SITE MINES ITS TARGET (Ben, 2026-11-27; PRODUCTION.md § A site mines its
/// target): the good it is named for, and no other deposit on its tile.
building_report run_extraction(world& w, const recipe_registry& reg,
                               entity_id corp, entity_id building_id,
                               const building_component& b, float contention,
                               const stack_draw* stack, float power_run = 1.0f,
                               float method_scalar = 1.0f)
{
    building_report rep;
    rep.building        = building_id;
    rep.corp            = corp;
    rep.type            = b.type;
    rep.target_resource = b.target_resource;

    // Effective labour: the requested target throttled by the (corp, body) pool's
    // contention scalar (POPULATION.md § Workforce model, step 1).
    const float effective_workforce = b.workforce_assigned * contention;
    rep.effective_workforce = effective_workforce;

    const entity_id body = building_body(w, b);
    rep.body = body;

    const auto tile_it = w.tiles.find(b.tile);
    if (body == null_entity || tile_it == w.tiles.end())
    {
        rep.idle = true;
        return rep;
    }

    tile_component& tc = tile_it->second;
    const std::size_t ri = static_cast<std::size_t>(b.target_resource);

    // BL-1265 (MARKETS.md § The shelf economy): output LANDS on the shelf of the
    // site's own tile market and is sold there at this tick's clear. A site with
    // no market under it has no shelf to land on, so it works nothing — the
    // reserve is not drawn for goods that would land nowhere. (Completing a
    // building spawns its body's first market, so a working site has one.)
    const entity_id land_market = market_for_tile(w, b.tile);
    if (land_market == null_entity)
    {
        rep.idle = true;
        return rep;
    }

    // Rate the deposit would yield at full reserve (richness sets the rate). Every
    // site in a stack yields in full (BL-193; the per-site decay was retired, Ben
    // 2026-10-26: "There's already depletion") — a stack of k makes k x, and the
    // brake is the shared taper below, sized against the stack's combined draw.
    const float root_nominal = extraction_nominal(w, reg, b, contention, corp)
                             * placement_rules::stack_output_scalar(stack != nullptr ? stack->rank : 1);
    // PRODUCTION.md § Extraction methods: what its method's inputs bought over the hand
    // rate (Pass 4d). A hand-dug or unsupplied site takes no arithmetic.
    const float nominal = method_scalar == 1.0f ? root_nominal : root_nominal * method_scalar;
    if (nominal <= 0.0f)
    {
        rep.idle = true; // unstaffed, no deposit of the target, or fully hazardous
        return rep;
    }

    // --- BL-1198/BL-1199: the Well and the Fishing Wharf — no deposit -------
    //
    // A Well (water from a river or lake) or a Wharf (produce from the sea)
    // works no reserve: the river keeps running and the sea keeps fishing, so
    // there is no taper and no exhaustion. Output is its
    // nominal, all target, onto the shelf of its own tile market — exactly where
    // a deposit site's output lands.
    // PRODUCTION.md § Power is an input: a site short of power mines that share
    // (@p power_run, already put through the two thresholds by the caller); none
    // below t_idle. The taper below still reads the unpowered nominal, so a dark
    // month does not stretch the reserve's curve.
    if (!(power_run > 0.0f))
    {
        rep.idle = true;
        return rep;
    }
    if (placement_rules::is_depositless_site(w, b.tile, b.target_resource))
    {
        const float made = nominal * power_run;
        w.land_goods(corp, land_market, ri, made);
        mark_produced(w, corp, b.target_resource);
        rep.active          = true;
        rep.output_quantity = made;
        return rep;
    }

    float& remaining = tc.resource_remaining[ri];

    // Taper output as the reserve approaches empty: full until the last
    // (taper_ticks × nominal) of reserve, then linearly down toward the floor.
    // The nominal in question is the whole STACK's (BL-193) — every site on this
    // deposit rides the same curve and reports exhausted on the same tick, and a
    // full stack reaches that tick sooner than a lone site would.
    //
    // No pre-pass entry means this site is the only one working this (tile, target),
    // so the stack's combined nominal IS its own and the shared taper collapses to
    // the self taper computed here (BL-347) — the same expression, the same floats,
    // and nobody else can have moved this reserve earlier in the tick.
    const float taper = (stack != nullptr)
        ? stack->taper
        : std::clamp(remaining / (deposit_taper_ticks * nominal), 0.0f, 1.0f);
    if (taper < deposit_min_taper)
    {
        rep.exhausted = true; // out of resources — the reserve is spent
        return rep;
    }

    // The site's capacity this tick, all of it its target, capped by what the
    // target's reserve still holds.
    //
    // A SITE MINES ITS TARGET (Ben, 2026-11-27). It shared its capacity across every
    // deposit on its tile by richness (BL-437), because the scorer then offered a
    // tile only its richest deposit, so coal - richest on about 1% of the tiles that
    // carry it - was mined by no one. BL-440 made every deposit a candidate, which
    // took that reason away, and the basket became the overbuild's engine: a "coal
    // mine" dug mostly the iron beside it, so coal stayed short while iron glutted,
    // and the mine lost, was idled and was built again (16 seeds to 2040, 2026-11-27:
    // 4,517 new coal mines, 69% of them ended).
    float produced_total = 0.0f;
    if (nominal * taper > 0.0f)
    {
        const float got = std::min(nominal * taper * power_run, remaining);
        if (got > 0.0f)
        {
            remaining -= got;
            w.land_goods(corp, land_market, ri, got); // BL-1265: the site's own tile market
            mark_produced(w, corp, b.target_resource);
            produced_total = got;
        }
    }

    if (produced_total > 0.0f)
    {
        rep.active          = true;
        rep.output_quantity = produced_total;
    }
    else
    {
        // A site reports exhausted when it can draw nothing.
        rep.exhausted = true;
    }
    return rep;
}

/// A processor's full-run batch count — the one expression run_processing and
/// BL-1209's processor pre-pass both read, so the pre-pass claims exactly the
/// need the draw will meet. Same operand order as before the split (float).
float processing_batches_full(const recipe_registry& reg, const building_component& b,
                              float contention)
{
    const float effective_workforce = b.workforce_assigned * contention;
    // Apply the player's workforce target (0–200 % of nominal capacity).
    const float wt_scalar = std::clamp(b.workforce_target / 100.0f, 0.0f, 2.0f);
    // BL-641: an under-supplied facility runs badly — the same scalar the
    // extraction path folds in, from the same helper. Exactly 1.0f while the
    // building is fully supplied, so a zero-rate world is bit-identical.
    return reg.economics(building_type::processing_facility).base_rate * effective_workforce * wt_scalar
           * building_supply_scalar(b);
}

/// BL-1209 — one processor's turn at a contended shelf (`plan_short_shelves`):
/// what the later draws' floors hold back, and (out) what the shelf offered it
/// and what it took, for the report row.
struct proc_shelf_turn
{
    const std::array<float, resource_count>* reserved_after = nullptr;
    std::array<float, resource_count> access{};
    std::array<float, resource_count> drawn{};
};

/// BL-1265: the stock a market's shelf will hold of each good once this tick's
/// landings so far reach it — what the BL-708 store ceiling is read against.
/// With no corporation pools the store a generator runs into is the shelf.
std::array<float, resource_count> shelf_stock_with_landings(const world& w, entity_id market)
{
    std::array<float, resource_count> q{};
    const auto mit = w.markets.find(market);
    if (mit == w.markets.end())
        return q;
    for (std::size_t r = 0; r < resource_count; ++r)
        q[r] = std::max(0.0f, mit->second.inventory[r]);
    for (auto it = w.landed_this_tick.begin(); it != w.landed_this_tick.end(); ++it)
        if (it->first.second == market)
            for (std::size_t r = 0; r < resource_count; ++r)
                q[r] += it->second.quantities[r];
    return q;
}

/// BL-1265: is @p market's centre on the network a grid good travels? A grid
/// good made at a market off the grid has no wire to sell it down, so it is not
/// made (the BL-708 rule, "it stays where the store ceiling stops the
/// generator", now read at the shelf). Warmed reach field; finite = wired.
bool market_wired(world& w, entity_id market)
{
    const auto mit = w.markets.find(market);
    if (mit == w.markets.end() || mit->second.centre_tile == null_entity)
        return false;
    body_reach_field(w, mit->second.body);
    const float rc = tile_reach_cost(w, mit->second.centre_tile);
    return rc >= 0.0f && std::isfinite(rc);
}

/// BL-1274: one output good of one run, as the owning corp's home nation's
/// held processing_yield modifiers make it (scope "all", the good, the recipe or
/// its group). A nation holding nothing gets @p outq back untouched. The ONE
/// expression the credit and the store-ceiling run limit both read, so a run is
/// never sized against a smaller output than it is credited.
float processing_output(const world& w, entity_id corp, const recipe& rcp, std::size_t r, float outq,
                        float ground = 1.0f)
{
    // BL-1402: any owner — a state building answers to its own nation, as the
    // extraction draw already does (owner_home_nation).
    const entity_id nation = owner_home_nation(w, corp);
    effect_target   at;
    at.group    = rcp.group;
    at.recipe   = rcp.name;
    at.resource = static_cast<int>(r);
    const float modified = nation_scalar(w, nation, modifier_subject::processing_yield, at, outq);
    // BL-1335: the ground's Discontent (`discontent_output_scalar` of the
    // building's tile), applied where the yield modifiers apply.
    return ground == 1.0f ? modified : modified * ground;
}

} // namespace

float processing_output_at(const world& w, const recipe_registry& reg, entity_id corp,
                           const recipe& rcp, std::size_t r, float outq, entity_id tile)
{
    return processing_output(w, corp, rcp, r, outq, discontent_output_scalar(w, tile, reg.tax()));
}

// Exported (BL-1274): declared in economy_system.hpp so nation_tech_harness can
// measure a processing_yield node at the one place output accrues. The
// anonymous namespace re-opens below.
/// Land one run's outputs on @p market under the BL-708 store ceiling. Returns
/// what was produced. Shared by the draw and BL-1209's top-up.
float credit_processing_outputs(world& w, const recipe_registry& reg, entity_id corp,
                                entity_id market, const recipe& rcp, float batches,
                                entity_id ground_tile)
{
    // BL-1335: the building's ground's Discontent, read once for the run.
    const float ground = ground_tile == null_entity
                       ? 1.0f : discontent_output_scalar(w, ground_tile, reg.tax());
    // BL-708 — THE STOCKPILE CEILING, and it is power's one genuinely novel
    // property against the rest of the roster (PRODUCTION.md § Power: "a
    // generator running into a full store is producing nothing anyone will ever
    // buy — a real decision rather than an accounting detail").
    //
    // Applied HERE, where output ACCRUES, so the overflow is never produced
    // rather than produced and then deleted: `rep.output_quantity` is what the
    // profitability model and the corp AI's idle reflex both read, so a plant
    // backed up against a full store must report that it made nothing. BL-1265:
    // the store is the market's shelf (plus what has already landed on it this
    // tick), since no corporation holds goods.
    //
    // ZERO CEILING = UNCAPPED, which is every other good in the roster, so this
    // block is arithmetically inert in a world that authors no ceiling.
    const grid_goods_params& grid = reg.grid_goods();

    std::array<float, resource_count> stock{};
    bool stock_read = false;
    // BL-1274: the held-node processing_yield modifiers, per output good,
    // applied where the output accrues (processing_output). The run's INPUTS
    // are unchanged — a yield node makes more from the same draw.
    float produced = 0.0f;
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        float outq = rcp.outputs[r] * batches;
        if (outq <= 0.0f)
            continue;
        if (grid.any() && grid.grid(r) && !market_wired(w, market))
            continue; // BL-708: no wire to sell it down
        outq = processing_output(w, corp, rcp, r, outq, ground);
        const float cap = grid.ceiling(r);
        if (cap > 0.0f)
        {
            if (!stock_read)
            {
                stock = shelf_stock_with_landings(w, market);
                stock_read = true;
            }
            const float room = cap - stock[r];
            outq = std::max(0.0f, std::min(outq, room)); // a store already over cap makes nothing
            if (outq <= 0.0f)
                continue;
            stock[r] += outq;
        }
        w.land_goods(corp, market, r, outq);
        produced += outq;
        mark_produced(w, corp, static_cast<resource_type>(r)); // BL-428 growth spine
    }
    return produced;
}

namespace {

/// BL-1265: does any of @p rcp's outputs carry a BL-708 store ceiling? Only
/// then is the shelf stock read for `store_run_limit`.
bool any_capped_output(const recipe_registry& reg, const recipe& rcp)
{
    const grid_goods_params& grid = reg.grid_goods();
    for (std::size_t r = 0; r < resource_count; ++r)
        if (rcp.outputs[r] > 0.0f && grid.ceiling(r) > 0.0f)
            return true;
    return false;
}

/// BL-1209: the most extra run a processor's outputs can still be credited for
/// under the BL-708 store ceiling. Infinite while any output is uncapped (a run
/// still makes that output); else the largest run any capped output has room for.
/// @p stock is the shelf as `shelf_stock_with_landings` reads it. Sized with
/// the output the run will actually be credited — BL-1274's yield modifiers
/// included (processing_output) — so no input is drawn for output the
/// ceiling then clamps away.
float store_run_limit(const world& w, entity_id corp, const recipe_registry& reg, const recipe& rcp,
                      const std::array<float, resource_count>& stock, float batches_full,
                      entity_id ground_tile = null_entity)
{
    // BL-1335: sized against the output the run will be credited, Discontent
    // included, exactly as credit_processing_outputs credits it.
    const float ground = ground_tile == null_entity
                       ? 1.0f : discontent_output_scalar(w, ground_tile, reg.tax());
    const grid_goods_params& grid = reg.grid_goods();
    float limit = 0.0f;
    bool any_output = false;
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        if (!(rcp.outputs[r] * batches_full > 0.0f))
            continue;
        const float outq = processing_output(w, corp, rcp, r, rcp.outputs[r] * batches_full, ground);
        any_output = true;
        const float cap = grid.ceiling(r);
        if (!(cap > 0.0f))
            return std::numeric_limits<float>::infinity();
        limit = std::max(limit, std::max(0.0f, cap - stock[r]) / outq);
    }
    return any_output ? limit : std::numeric_limits<float>::infinity();
}

/// Processing: run the recipe off the local market's shelf (BL-130, BL-1265 —
/// a processor holds no stock of its own and buys every input there, under the
/// two-threshold model), recording the want into `wants` and the drawn quantity
/// into `purchases`; its outputs land on the same market's shelf.
///
/// `turn` (BL-1209): set when this processor draws a CONTENDED shelf. It may
/// take its full need from what the shelf holds beyond the floors reserved for
/// the draws after it (`reserved_after`); null = the shelf as it stands.
building_report run_processing(world& w, const recipe_registry& reg,
                               entity_id corp, entity_id building_id,
                               const building_component& b,
                               entity_id market_id,
                               float contention,
                               economy_report& out,
                               proc_shelf_turn* turn = nullptr,
                               float power_fill = 1.0f)
{
    // What the shelf offers this draw of good r. With nothing reserved it is
    // max(0, inventory) exactly.
    auto access_of = [&](const market_component& m, std::size_t r) {
        const float held = (turn != nullptr) ? (*turn->reserved_after)[r] : 0.0f;
        return std::max(0.0f, m.inventory[r] - held);
    };
    building_report rep;
    rep.building = building_id;
    rep.corp     = corp;
    rep.type     = b.type;
    rep.recipe   = b.recipe;

    // Effective labour: the requested target throttled by the (corp, body) pool's
    // contention scalar (POPULATION.md § Workforce model, step 1).
    const float effective_workforce = b.workforce_assigned * contention;
    rep.effective_workforce = effective_workforce;

    const entity_id body = building_body(w, b);
    rep.body = body;

    const recipe* rcp = reg.get_recipe(b.recipe);
    const float batches_full = processing_batches_full(reg, b, contention);

    // BL-1265: a processor with no market under it has no shelf to buy from or
    // land on, so it cannot run. A RETIRED recipe slot (BL-1438: an old save's
    // construction yard) is idle the same way: it draws nothing and makes nothing.
    if (body == null_entity || rcp == nullptr || rcp->retired || batches_full <= 0.0f
        || market_id == null_entity)
    {
        rep.idle = true; // misconfigured, unstaffed, detached, market-less, or retired
        return rep;
    }

    market_component& mc = w.markets.at(market_id);
    const float res_mult = reg.price_band().reservation_mult; // BL-1172: the fair-price ceiling

    // Coverage of a full run = the scarcest input's admitted-shelf fraction.
    //
    // BL-441: this loop is also where the WANT becomes known, so it is where the
    // want is recorded. `need` here is the FULL-RUN need — what the building set
    // out to consume — computed before any coverage decision, so it is the same
    // number whether the draw goes on to succeed, run short, or fail outright.
    // BL-1265: the whole need is a bid on the shelf — no pool covers any of it.
    std::array<float, resource_count> wanted{};
    std::array<float, resource_count> suppressed{}; // BL-1203: hauler-only (below)
    float coverage = std::numeric_limits<float>::infinity();
    bool  has_input = false;
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        const float in = rcp->inputs[r];
        if (in <= 0.0f)
            continue;
        has_input = true;
        const float need   = in * batches_full;
        // BL-1172: the shelf counts only where the ceiling admits the posted price.
        const bool  shelf  = shelf_admits(mc, r, res_mult, /*off_buys=*/true);
        // BL-1209: a short shelf offers this draw its pro-rata share only.
        // MARKETS.md § An empty shelf imports: a shelf holding none offers the
        // whole need, from outside the world (drawn below at 1.5x).
        const float offer  = shelf_imports(w, reg, mc, r) ? need : (shelf ? access_of(mc, r) : 0.0f);
        if (turn != nullptr)
            turn->access[r] = offer;
        const float cov    = (need > 0.0f) ? offer / need : std::numeric_limits<float>::infinity();

        // BL-1172: a draw over the ceiling does not bid (FINANCE.md, Ben
        // 2026-10-03) — its want leaves the price so the price can ease. BL-1203:
        // the want the ceiling silenced goes to the HAULER-ONLY register instead
        // (never `wanted`, never the price).
        if (shelf)
            wanted[r] += need;
        else
            suppressed[r] += need;

        if (cov < coverage)
        {
            coverage              = cov;
            rep.limiting_input    = static_cast<resource_type>(r);
            rep.has_limiting      = true;
        }
    }

    // Registered BEFORE the run decision below, because the case this item exists
    // for is the one that takes the early `rep.idle` return: a building too
    // starved to run at all still wanted every unit of its input, and that is
    // precisely when the market most needs to hear it.
    if (has_input)
    {
        rep.wanted     = wanted;
        rep.suppressed = suppressed;
        auto& want_row = out.wants[std::make_pair(corp, market_id)];
        for (std::size_t r = 0; r < resource_count; ++r)
            want_row[r] += wanted[r];
        // BL-1217 G1b R3: the processor part of the same want, mirrored (the
        // background pull leaves one tick of it on the shelf) — PLUS the want
        // the fair-price ceiling silenced (Ben, 2026-10-09: a processor priced
        // out still came for the input). This register never prices.
        auto& proc_row = out.processor_wants[std::make_pair(corp, market_id)];
        for (std::size_t r = 0; r < resource_count; ++r)
            proc_row[r] += wanted[r] + suppressed[r];
        // BL-1203: a row only where something was suppressed (a std::map, so
        // the merge in clear_markets walks it sorted).
        if (std::any_of(suppressed.begin(), suppressed.end(), [](float v) { return v > 0.0f; }))
        {
            auto& hw = out.hauler_wants[std::make_pair(corp, market_id)];
            for (std::size_t r = 0; r < resource_count; ++r)
                hw[r] += suppressed[r];
        }
    }

    if (!has_input)
        coverage = 1.0f; // degenerate no-input recipe runs full

    // PRODUCTION.md § Power is an input (Ben, 2026-12-11): power is one more input,
    // and what the grid could fill (@p power_fill, 1 where the building draws none)
    // is its coverage. Its want is posted by the power pass, not here.
    if (power_fill < coverage)
    {
        coverage           = power_fill;
        rep.limiting_input = resource_type::power;
        rep.has_limiting   = true;
    }

    // Run fraction — the two-threshold model.
    float run = 0.0f;
    if (coverage >= reg.t_full())
    {
        run = 1.0f;
    }
    else if (coverage >= reg.t_idle())
    {
        run = coverage; // scale output to the limiting input
    }
    else
    {
        rep.idle = true; // too little on the shelf to bootstrap
        return rep;
    }
    rep.run = run;

    const float batches = batches_full * run;

    // Buy the inputs off the shelf — guaranteed sufficient at this `run` level
    // by the coverage-min construction above. Recorded into `bought` — the
    // FILL, what actually arrived, and what the corp is billed for at the
    // posted price. Since BL-441 this is not what prices the resource (that is
    // `out.wants`, above).
    auto& bought = out.purchases[std::make_pair(corp, market_id)];
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        const float in = rcp->inputs[r];
        if (in <= 0.0f)
            continue;
        const float need = in * batches;
        if (shelf_imports(w, reg, mc, r)) // MARKETS.md § An empty shelf imports
        {
            if (need > 0.0f)
                out.imports[std::make_pair(corp, market_id)][r] += need * k_import_quantity_mult;
            continue;
        }
        // BL-1172: never off a shelf the ceiling refuses (coverage above already
        // excluded it, so the need there is zero up to rounding).
        if (!shelf_admits(mc, r, res_mult, /*off_buys=*/true))
            continue;
        const float from_market = std::min(std::min(std::max(0.0f, mc.inventory[r]), need),
                                           access_of(mc, r));
        mc.inventory[r] = std::max(0.0f, mc.inventory[r] - from_market);
        bought[r] += from_market;
        if (turn != nullptr)
            turn->drawn[r] += from_market;
    }

    const float produced = credit_processing_outputs(w, reg, corp, market_id, *rcp, batches, b.tile);

    rep.active          = true;
    rep.output_quantity = produced;
    return rep;
}

/// BL-1209 — A PROCESSOR'S SECOND TURN at the shelves (MARKETS.md § Price
/// resolution, "A short shelf is shared pro-rata"). After every processor has
/// drawn, one left short (run < 1, idle included) runs the increment the
/// shelves now hold: `new_run = min(1, run + min over inputs of (admitted
/// shelf) / full need)`, taken only if it reaches t_idle. The increment draws
/// the shelf and lands its outputs, exactly as the first turn does (the run is
/// linear). The increment is also capped at what the BL-708 store ceiling lets
/// its outputs take (`store_run_limit`). Returns true iff it ran more.
bool top_up_processing(world& w, const recipe_registry& reg, entity_id corp,
                       const building_component& b, entity_id market_id, float contention,
                       economy_report& out, building_report& rep, proc_shelf_turn* turn,
                       float power_fill = 1.0f)
{
    if (rep.run >= 1.0f || market_id == null_entity)
        return false;
    const recipe* rcp = reg.get_recipe(b.recipe);
    const float batches_full = processing_batches_full(reg, b, contention);
    if (rcp == nullptr || rcp->retired || !(batches_full > 0.0f))
        return false;
    market_component& mc = w.markets.at(market_id);
    const float res_mult = reg.price_band().reservation_mult;

    float extra = std::numeric_limits<float>::infinity();
    bool has_input = false;
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        const float in = rcp->inputs[r];
        if (in <= 0.0f)
            continue;
        has_input = true;
        const float need  = in * batches_full;
        const bool  shelf = shelf_admits(mc, r, res_mult, /*off_buys=*/true);
        if (shelf_imports(w, reg, mc, r))
            continue; // an empty shelf imports: never the binding input
        const float avail = shelf ? std::max(0.0f, mc.inventory[r]) : 0.0f;
        extra = std::min(extra, avail / need);
    }
    if (!has_input)
        return false;
    if (any_capped_output(reg, *rcp))
        extra = std::min(extra, store_run_limit(w, corp, reg, *rcp, shelf_stock_with_landings(w, market_id), batches_full, b.tile));
    // PRODUCTION.md § Power is an input: never past what the grid filled.
    const float new_run = std::min(std::min(1.0f, rep.run + extra), power_fill);
    // A meaningful increment only: float dust left by the first turn is not a run.
    if (!(new_run >= reg.t_idle()) || !(new_run - rep.run > 1e-5f))
        return false;

    const float delta = new_run - rep.run;
    const float batches = batches_full * delta;
    auto& bought = out.purchases[std::make_pair(corp, market_id)];
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        const float in = rcp->inputs[r];
        if (in <= 0.0f)
            continue;
        const float need = in * batches;
        if (shelf_imports(w, reg, mc, r))
        {
            if (need > 0.0f)
                out.imports[std::make_pair(corp, market_id)][r] += need * k_import_quantity_mult;
            continue;
        }
        if (!shelf_admits(mc, r, res_mult, /*off_buys=*/true))
            continue;
        const float from_market = std::min(std::max(0.0f, mc.inventory[r]), need);
        mc.inventory[r] = std::max(0.0f, mc.inventory[r] - from_market);
        bought[r] += from_market;
        if (turn != nullptr)
            turn->drawn[r] += from_market;
    }
    rep.output_quantity += credit_processing_outputs(w, reg, corp, market_id, *rcp, batches, b.tile);
    rep.run    = new_run;
    rep.active = true;
    rep.idle   = false;
    // The binding input is now whichever is scarcest of what is left.
    float scarcest = std::numeric_limits<float>::infinity();
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        const float in = rcp->inputs[r];
        if (in <= 0.0f)
            continue;
        const bool  shelf = shelf_admits(mc, r, res_mult, /*off_buys=*/true);
        if (shelf_imports(w, reg, mc, r))
            continue;
        const float cov = (shelf ? std::max(0.0f, mc.inventory[r]) : 0.0f) / (in * batches_full);
        if (cov < scarcest)
        {
            scarcest           = cov;
            rep.limiting_input = static_cast<resource_type>(r);
            rep.has_limiting   = true;
        }
    }
    return true;
}

/// BL-1209 — THE PROCESSING PHASE'S INVARIANT, AUDITED INDEPENDENTLY of the
/// top-up (report-only; writes nothing). After the phase, every processor that
/// ran under its labour-granted run (run < 1) is checked against the REAL
/// shelves: could it run more, by at least 1e-4 and to at least t_idle, within
/// its store ceiling, with some input of that increment taken off a shelf
/// holding stock? Each such draw is stranded stock, counted on a shelf that
/// was contended as the phase opened (`contended`) or not.
void audit_processing_shelves(const world& w, const recipe_registry& reg, const economy_report& report,
                              const std::set<std::pair<entity_id, std::size_t>>& contended,
                              const std::function<float(entity_id, entity_id, entity_id)>& labour_for,
                              shelf_phase_audit& audit)
{
    const float res_mult = reg.price_band().reservation_mult;
    for (const building_report& rep : report.buildings)
    {
        if (rep.type != building_type::processing_facility || !(rep.run < 1.0f))
            continue;
        const auto bit = w.buildings.find(rep.building);
        if (bit == w.buildings.end())
            continue;
        const building_component& b = bit->second;
        const entity_id mid = market_for_tile(w, b.tile);
        const recipe* rcp = reg.get_recipe(b.recipe);
        if (mid == null_entity || rcp == nullptr)
            continue;
        const float bf = processing_batches_full(reg, b, labour_for(rep.building, rep.corp, building_body(w, b)));
        if (!(bf > 0.0f))
            continue;
        const market_component& mc = w.markets.at(mid);
        float more = std::numeric_limits<float>::infinity();
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            const float in = rcp->inputs[r];
            if (in <= 0.0f)
                continue;
            if (shelf_imports(w, reg, mc, r))
                continue; // the top-up's rule: an empty shelf imports
            const float on_shelf = shelf_admits(mc, r, res_mult, true) ? std::max(0.0f, mc.inventory[r]) : 0.0f;
            more = std::min(more, on_shelf / (in * bf));
        }
        if (!std::isfinite(more))
            continue; // no inputs
        if (any_capped_output(reg, *rcp))
            more = std::min(more, store_run_limit(w, rep.corp, reg, *rcp, shelf_stock_with_landings(w, mid), bf, b.tile));
        const float could = std::min(1.0f, rep.run + more);
        if (!(could >= reg.t_idle()) || !(could - rep.run > 1e-4f))
            continue;
        // The increment must reach a shelf holding stock.
        bool on_contended = false, on_shelf = false;
        float units = 0.0f;
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            const float in = rcp->inputs[r];
            if (in <= 0.0f)
                continue;
            const float from_shelf = in * bf * (could - rep.run);
            if (from_shelf > 1e-6f && mc.inventory[r] > 1e-6f)
            {
                on_shelf = true;
                units += from_shelf;
                if (contended.count({mid, r}))
                    on_contended = true;
            }
        }
        if (!on_shelf)
            continue;
        if (on_contended)
            ++audit.stranded;
        else
            ++audit.stranded_open;
        audit.stranded_units += units;
    }
}

// --- Player workforce auto-solver (BL-181) --------------------------------------
// Chooses the workforce target that maximises a player building's estimated net profit
// this tick. The underlying model is otherwise LINEAR in the workforce target (output,
// wages, and the labour part of maintenance all scale with it), so at fixed prices the
// optimum would be degenerate bang-bang (0 or max). The interior optimum comes from the
// local market PRICE RESPONSE: more output → more supply → a lower clearing price
// (market_clearing's base·sqrt(demand/supply)). The search reprices each candidate
// against that response and picks the best net.
//
// First-pass heuristic: contention is held at its current value; input-price response is
// ignored (inputs valued at the current price); the search is over coarse tiers, so the
// result can hunt by ±one tier. A finer model + hysteresis is future work (BL-181).
// Deterministic — reads last tick's market state only. Player corp: the target steps
// toward this answer one 25 % step a quarter, with no opt-out (BL-1322; AI_OPPONENT.md
// § 11, amended 2026-10-13). Rivals: the scorer's workforce dial reuses it.
// BL-442: the band used to be two constexpr copies here, commented "mirror
// market_clearing.cpp price band" — a hand-synchronised duplicate of the game's
// most load-bearing economic tunable. It is now authored once in
// scripts/economy.lua (economy.price_band) and reaches this file, exactly as it
// reaches resolve_price, through recipe_registry::price_band(). Guarded by
// tools/verify/price_band_harness.cpp, which fails if the two sites diverge.

// The market's target (pre-smoothing) clearing price for one resource at a hypothetical
// supply — the same formula resolve_price aims at, used here as a forward estimate.
float wf_target_price(float base, float supply, float demand,
                      float wf_price_floor_mult, float wf_price_ceil_mult)
{
    if (base <= 0.0f)
        return 0.0f;
    float target;
    if (supply <= 0.0f && demand <= 0.0f) target = base;
    else if (supply <= 0.0f)              target = base * wf_price_ceil_mult;
    else                                  target = base * std::sqrt(demand / supply);
    return std::clamp(target, base * wf_price_floor_mult, base * wf_price_ceil_mult);
}

} // namespace

// Exported (BL-202): declared in economy_system.hpp so the strategic scorer
// (corp_ai.cpp) reuses the one solver. The anonymous namespace re-opens below.
int solve_workforce_target(world& w, const recipe_registry& reg,
                           const building_component& b, float contention,
                           int stack_rank, float* out_gain, int bid_hold_ticks,
                           int grid_step)
{
    if (out_gain)
        *out_gain = 0.0f; // every early return below is "no move, so no gain"

    const entity_id body = building_body(w, b);
    if (body == null_entity)
        return b.workforce_target;

    const market_component* mkt = nullptr;
    if (const entity_id mid = market_for_tile(w, b.tile); mid != null_entity)
        if (const auto it = w.markets.find(mid); it != w.markets.end())
            mkt = &it->second;

    const building_economics& e   = reg.economics(b.type);
    const float               hab = body_mean_habitability(w, body);
    const float               eff = b.workforce_assigned * contention;
    const float               now = std::clamp(b.workforce_target / 100.0f, 0.0f, 2.0f);

    // BL-1232 (power plants per grid; LOGISTICS.md § 3a, the BL-1230 ruling): a
    // grid good that crosses markets (power) is drawn from every shelf on its
    // grid and PRICES against the grid's pooled registers, so the forecast reads
    // the same pooled supply and demand clear_markets resolves it on
    // (`pool_grid_good_figures`, the one pooling) — not this building's own
    // market, where a plant's buyers elsewhere on the grid bid nothing and the
    // solver read a glut that zeroed a profitable plant. Pooled only for a
    // processor whose recipe touches such a good and whose market centre is on
    // a grid; every other read is the market's own, exactly as before.
    grid_good_pool             gpool;
    const grid_good_figures*   gsd = nullptr;
    if (mkt != nullptr && b.type == building_type::processing_facility && reg.grid_goods().any())
        if (const recipe* rcp = reg.get_recipe(b.recipe))
        {
            bool touches = false;
            for (std::size_t r = 0; r < resource_count && !touches; ++r)
                touches = reg.grid_goods().grid(r) && grid_good_crosses_markets(r)
                       && (rcp->outputs[r] > 0.0f || rcp->inputs[r] > 0.0f);
            if (touches)
            {
                gpool = pool_grid_good_figures(w, reg);
                if (const auto mg = gpool.market_grid.find(market_for_tile(w, b.tile));
                    mg != gpool.market_grid.end())
                    gsd = &gpool.grid_sd.at(mg->second);
            }
        }

    // Clearing price for resource r if this building's supply of it shifts by delta.
    //
    // BL-1217 (AI_OPPONENT.md § 11, the dial's buyer signal, Ben 2026-10-09 as
    // narrowed): on the background dial (bid_hold_ticks >= 0, passed by the
    // scorer as its cadence) the buyer signal is posted demand PLUS what running
    // processors drew from their owners' pools and did not post as demand, held
    // for the cadence (`dial_bid`, components.hpp) — nothing else. The player's
    // auto-solver passes -1 and reads posted demand alone, as before. A
    // grid-pooled read (BL-1232) keeps its pooled demand.
    //
    // And where the market lists none of the output, no such bid exists and the
    // market has NEVER cleared, the dial forecasts the output at its BASE price,
    // not the floor (AI_OPPONENT.md, "The dial forecasts at base where no fact
    // exists yet" — the veto's "no clear yet: no signal";
    // `dial_forecasts_at_base`). A cleared market with nothing listed and no
    // bid is dead for the good and reads as it always has.
    const auto price_of = [&](std::size_t r, float supply_delta) -> float {
        if (mkt == nullptr)
            return 0.0f;
        const bool  pooled = gsd != nullptr && reg.grid_goods().grid(r) && grid_good_crosses_markets(r);
        const float base   = pooled ? grid_good_pricing_supply(*gsd, r, reg.price_band().shelf_supply_ticks)
                                    : mkt->supply[r];
        float bid = pooled ? gsd->demand[r] : mkt->demand[r];
        if (!pooled && bid_hold_ticks >= 0)
        {
            if (dial_forecasts_at_base(*mkt, r, w.current_econ_tick, bid_hold_ticks))
                return std::max(0.0f, mkt->base_price[r]); // no fact yet: forecast at base
            bid = dial_bid(*mkt, r, w.current_econ_tick, bid_hold_ticks);
        }
        const float supply = std::max(0.0f, base + supply_delta);
        return wf_target_price(mkt->base_price[r], supply, bid,
                               reg.price_band().floor_mult, reg.price_band().ceil_mult);
    };

    const auto tit = w.tiles.find(b.tile);

    // BL-1922 (TRADE.md § The rocket is a good): a Rocket Works that loses while its
    // nation's pads have room is topped up to break even, so no staffing of it reads as
    // a loss the dial should cut.
    const recipe* const works_rc = b.type == building_type::processing_facility ? reg.get_recipe(b.recipe) : nullptr;
    entity_id works_nation = null_entity;
    entity_id works_body   = null_entity;
    if (works_rc != nullptr && works_rc->outputs[static_cast<std::size_t>(resource_type::rockets)] > 0.0f)
        if (const auto nit = w.tile_to_nation.find(b.tile); nit != w.tile_to_nation.end())
        {
            works_nation = nit->second;
            works_body   = w.tiles.at(b.tile).body;
        }
    // What else of a method site's stack draws on the same inputs (0 for a hand-dug site).
    const float stack_beside = b.type == building_type::extraction_site && reg.extraction_method(b.recipe) != nullptr
        ? extraction_stack_root(w, reg, b.tile, b.target_resource, &b) : 0.0f;

    // The modelled net at one candidate target. Hoisted out of the search loop so
    // the building's CURRENT target can be priced by the identical model — the
    // caller needs the difference, and re-deriving it outside got the sign wrong
    // (see the out_gain note in the header).
    const auto net_at = [&](int wt) -> float {
        const float wts = wt / 100.0f;

        building_component probe = b;
        probe.workforce_target   = wt;
        // Ben, 2026-10-24: `contention` (labour_for) already carries a mid-quarter
        // completion's output share, so the probe must not apply it a second time.
        probe.output_share_permille = 1000;
        const building_opex opex = compute_building_opex(probe, e, contention, hab,
                                                         reg.idle_maintenance_floor());

        float revenue = 0.0f, input_cost = 0.0f;
        if (b.type == building_type::extraction_site && tit != w.tiles.end())
        {
            const std::size_t ri = static_cast<std::size_t>(b.target_resource);
            // BL-436: the same richness->rate conversion the live tick uses.
            // The workforce solver optimises against this curve, so a raw
            // richness here would solve for a rate the building cannot reach.
            // BL-1198/BL-1199: a Well or Wharf runs at the typical-deposit rate.
            const float rich = placement_rules::is_depositless_site(w, b.tile, b.target_resource)
                ? placement_rules::depositless_rate_scalar(b.target_resource)
                : richness_rate_scalar(reg.economics(building_type::extraction_site),
                                       tit->second.resource_deposit[ri]);
            // Stack share (BL-193), read here for the same reason run_extraction
            // reads it, so the dial is solved against the curve the building
            // realises (BL-346). Every rank now yields in full (Ben, 2026-10-26).
            const float decay = placement_rules::stack_output_scalar(stack_rank);
            const float k    = e.base_rate * rich * eff * (1.0f - tit->second.hazard_level) * decay;
            const float root = k * wts;
            float q = root, q_now = k * now;
            // PRODUCTION.md § Extraction methods: the yield the shelf would supply at each
            // target, and its bill at posted prices.
            if (const recipe* m = reg.extraction_method(b.recipe); m != nullptr && mkt != nullptr)
            {
                const float fill = extraction_method_shelf_fill(w, reg, *mkt, *m, root + stack_beside);
                q          = root * extraction_method_scalar(*m, fill);
                q_now      = k * now * extraction_method_scalar(*m, extraction_method_shelf_fill(w, reg, *mkt, *m, k * now + stack_beside));
                input_cost = extraction_method_input_cost(w, reg, *mkt, *m, root, fill);
            }
            revenue = q * price_of(ri, q - q_now); // supply delta vs this building's current output
        }
        else if (b.type == building_type::processing_facility)
        {
            if (const recipe* rcp = reg.get_recipe(b.recipe))
            {
                const float runs     = e.base_rate * eff * wts;
                const float runs_now = e.base_rate * eff * now;
                for (std::size_t r = 0; r < resource_count; ++r)
                {
                    if (rcp->outputs[r] > 0.0f)
                        revenue += rcp->outputs[r] * runs *
                                   price_of(r, rcp->outputs[r] * (runs - runs_now));
                    // BL-1232 (PRODUCTION.md, "An input is priced at what the
                    // draw pays", Ben 2026-10-08): an input is valued at its
                    // market's POSTED price — the price the draw is billed at
                    // (FINANCE.md § the ceiling) — never forecast from this
                    // tick's listings, which read a stocked shelf with little
                    // listed as a good at the cap and zeroed a plant paying
                    // ~3.2 a unit for petroleum it was forecast at the ceiling.
                    if (rcp->inputs[r] > 0.0f)
                        input_cost += rcp->inputs[r] * runs * (mkt ? posted_price(*mkt, r) : 0.0f);
                }
            }
        }

        const float net = revenue - input_cost - opex.maintenance - opex.wages;
        return works_nation == null_entity
            ? net
            : net + rocket_works_topup(w, reg.rockets(), works_nation, works_body, works_rc, net, wt > 0 && eff > 0.0f);
    };

    // BL-1322 (PRODUCTION.md § Workforce target and the auto-solver, Ben
    // 2026-10-13): the grid is 0, 25, 50, 75, 100 % — the maximum is 100 %, and
    // the player's target moves one 25 % step a quarter toward this answer.
    int   best_wt  = 0;
    float best_net = -std::numeric_limits<float>::infinity();
    for (int wt = 0; wt <= workforce_target_max; wt += (grid_step > 0 ? grid_step : workforce_dial_grid))
    {
        const float net = net_at(wt);
        // A topped-up works comes to the same nothing at every staffing: then the fullest,
        // which fills the pads soonest. Any other building keeps the least staffing that ties.
        if (net > best_net || (works_nation != null_entity && net == best_net)) { best_net = net; best_wt = wt; }
    }

    if (out_gain)
    {
        // Price the incumbent through the same model. b.workforce_target is not
        // necessarily on the 25-step grid (a rival's set_workforce accepts any
        // 0-100, and an older save may hold any value), so it is evaluated
        // directly rather than looked up.
        const float gain = best_net - net_at(b.workforce_target);
        // Floored, not clamped-for-noise: an off-grid incumbent can legitimately
        // beat every grid point, and a negative gain and a zero gain say the same
        // thing to the only caller — the move is not worth making.
        *out_gain = (gain > 0.0f) ? gain : 0.0f;
    }
    return best_wt;
}

namespace {

// BL-095: pace each under-construction building against its local market's shelf,
// drawing its materials in arrears as it builds (credits are paid once, at
// placement — Ben, 2026-10-25). Runs at the very top of the economy step, before production, so a building that
// completes this tick is immediately eligible below. Visits buildings in ascending
// id order (deterministic) because it mutates the shared want/fill registers
// (report.wants / report.purchases) and corp balances.
void run_construction(world& w, const recipe_registry& reg, economy_report& report)
{
    const float max_stretch = reg.construction().max_stretch;
    const float pause_below  = (max_stretch > 1.0f) ? (1.0f / max_stretch) : 0.0f;
    // No construction-capacity draw: the system is retired (Ben, 2026-10-27,
    // BL-1438 retire construction capacity; PRODUCTION.md § Construction as a
    // rate). A site progresses on its materials and its days alone.

    // CREDITS UP FRONT, MATERIALS IN ARREARS (Ben, 2026-10-25, ruling NR-1073;
    // PRODUCTION.md § Construction is measured in days). The whole flat build cost
    // was paid once, at placement (`begin_construction_on_placement`); no tick pays
    // credits. This pass, at each economy tick:
    //   A. draws the materials for the days built since the last tick, IN
    //      ARREARS — `build_arrears_milli`, which also holds
    //      any shortfall carried from the tick before, so that is drawn first: a
    //      tick draws at most one quarter of work plus what was carried;
    //   B. sets the quarter-ahead rate from the shelf LEFT after A, less the
    //      materials still owed (they are claimed first), each site CLAIMING its
    //      share in ascending id — nothing is drawn for the quarter ahead until the
    //      tick after, and a quarter's claims on one shelf never exceed it.
    // It advances NO day itself — progress is daily (`advance_construction_to`).
    const float res_mult = reg.price_band().reservation_mult;
    const int   q        = k_construction_quarter_days;
    std::vector<entity_id> ids;
    for (auto& [bid, b] : w.buildings)
        if (b.ticks_remaining > 0 || b.build_arrears_milli > 0)
        {
            sync_construction_days(b); // a writer that set ticks only (fixture, v56 save)
            b.build_rate_permille = 0; // until this tick sets it
            b.build_paid_days     = 0;
            ids.push_back(bid);
        }
    std::sort(ids.begin(), ids.end());

    // A site's row for @p share of a quarter's work — ONE expression, read by the
    // arrears draw, the forward claim and the want alike, so they cannot disagree.
    // BL-590: the material cost of THIS named building, over its duration in
    // quarters.
    auto row_for = [&](const building_component& b, float duration, float share) {
        const auto& material_cost_row = reg.resource_build_cost_for(b.type, b.target_resource, b.recipe);
        std::array<float, resource_count> row{};
        for (std::size_t r = 0; r < resource_count; ++r)
            row[r] = material_cost_row[r] / duration * share;
        return row;
    };
    // The materials owed (A's need): the milli-days built and not yet drawn.
    auto owed_share = [&](const building_component& b) {
        return b.build_arrears_milli > 0
                   ? static_cast<float>(b.build_arrears_milli) / (1000.0f * static_cast<float>(q))
                   : 0.0f;
    };
    // THE SETTLE'S DAYS ARE BILLED AT THE SETTLE'S PRICE (PRODUCTION.md § What construction
    // costs at the opening: "a site still building at the handoff draws the live bill for the
    // days it has left"). The first play tick draws, in arrears, the days the settle's last
    // quarter built - days admitted, rated and claimed at the authored bill - so its owed
    // row is the authored one; the quarter ahead, set this tick, is the first live quarter.
    const bool owed_from_settle = w.current_econ_tick == k_campaign_settle_ticks;
    auto owed_row = [&](const building_component& b, float duration) {
        if (!owed_from_settle)
            return row_for(b, duration, owed_share(b));
        const auto& authored = reg.authored_build_cost_for(b.type, b.target_resource, b.recipe);
        const float share = owed_share(b);
        std::array<float, resource_count> row{};
        for (std::size_t r = 0; r < resource_count; ++r)
            row[r] = authored[r] / duration * share;
        return row;
    };
    // The quarter ahead (B's need): a quarter, or the days left in the last one.
    auto ahead_share = [&](const building_component& b) {
        return b.ticks_remaining > 0 ? construction_quarter_fraction(b.days_remaining) : 0.0f;
    };

    // A site's FORWARD rate from what each good offers it (`avail_of`). The
    // scarcest MATERIAL sets it and below 1/max_stretch it pauses.
    auto site_rate = [&](const std::array<float, resource_count>& need_row, auto&& avail_of) {
        float rate = 1.0f;
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            const float need = need_row[r];
            if (need <= 0.0f)
                continue;
            rate = std::min(rate, avail_of(r) / need);
        }
        rate = std::clamp(rate, 0.0f, 1.0f);
        if (rate < pause_below)
            rate = 0.0f; // paused: market can't supply even the max-stretched rate
        return rate;
    };
    // The share of a DEBT the shelf settles: the scarcest owed material sets it,
    // with no pause (any part of a debt is worth paying).
    auto debt_cover = [&](const std::array<float, resource_count>& need_row, auto&& avail_of) {
        float f = 1.0f;
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            if (!(need_row[r] > 0.0f))
                continue;
            f = std::min(f, avail_of(r) / need_row[r]);
        }
        return std::clamp(f, 0.0f, 1.0f);
    };

    // Each site's market, owner and body, read once.
    struct site_ref
    {
        entity_id mid = null_entity, corp = null_entity, body = null_entity;
        market_component* m = nullptr;
        float duration = 0.0f;
        bool  live  = false; // durationed and not idled by the state gate
        bool  draws = false; // live, with a market, an owner and a body
    };
    std::map<entity_id, site_ref> refs;
    for (const entity_id bid : ids)
    {
        building_component& b = w.buildings.at(bid);
        site_ref s;
        s.duration = reg.economics(b.type).build_duration_ticks;
        if (s.duration <= 0.0f) { b.ticks_remaining = 0; sync_construction_days(b); b.build_arrears_milli = 0; } // instant safety
        s.mid  = market_for_tile(w, b.tile);
        s.m    = (s.mid != null_entity) ? &w.markets.at(s.mid) : nullptr;
        s.corp = building_owner_of(w, bid).id;
        s.body = building_body(w, b);
        // BL-1296: a state site its treasury could not fund this tick waits — it
        // draws nothing, claims nothing, and registers no want. Its debt stays owed.
        s.live  = s.duration > 0.0f && !b.state_idle;
        s.draws = s.live && s.m != nullptr && s.corp != null_entity && s.body != null_entity;
        refs.emplace(bid, s);
    }
    // CONSTRUCTION BUYS OVER THE CEILING (Ben, 2026-12-10; MARKETS.md § Settled):
    // a site's draw is exempt from the fair-price ceiling - a stocked good is
    // drawn, claimed, bid for and billed at its posted price however dear, so
    // the site never pauses on price. Only an unpriced good stays out.
    auto admitted_at = [&](const site_ref& s, std::size_t r) {
        return s.m != nullptr && construction_admits(*s.m, r, res_mult);
    };
    // MARKETS.md § An empty shelf imports: a material whose shelf holds none
    // arrives from outside the world — it never binds a site's rate, claims no
    // shelf, and its arrears are bought at the ceiling at 1.5x the quantity.
    auto imports_at = [&](const site_ref& s, std::size_t r) {
        return s.m != nullptr && shelf_imports(w, reg, *s.m, r);
    };
    constexpr float k_unbounded = std::numeric_limits<float>::max();
    const price_band_params& band = reg.price_band();

    // BL-1209 (MARKETS.md § Price resolution, "A short shelf is shared pro-rata",
    // Ben 2026-10-07) — THE SOLVER, used by both halves: on a CONTENDED shelf
    // (`plan_short_shelves`) each claimant has a floor reserved; in visit order it
    // takes its rate from what the shelf holds beyond the floors of the claimants
    // after it, then claimants left short top up from what is left. Solved whole on
    // a copy of the shelves (less @p held), so it is EXACT before anything moves.
    struct site_alloc { std::size_t claimant; float rate; std::array<float, resource_count> drawn; std::array<float, resource_count> real; std::array<float, resource_count> first; };
    using held_map = std::map<entity_id, std::array<float, resource_count>>;
    auto solve = [&](const std::vector<shelf_claimant>& claimants, const shelf_ration_plan& plan,
                     const held_map* held, auto&& rate_fn) {
        std::unordered_map<entity_id, site_alloc> out;
        if (!plan.any)
            return out;
        std::unordered_map<entity_id, std::array<float, resource_count>> sim;
        auto sim_of = [&](entity_id mid) -> std::array<float, resource_count>& {
            auto it = sim.find(mid);
            if (it == sim.end())
            {
                std::array<float, resource_count> sh{};
                const market_component& m = w.markets.at(mid);
                const std::array<float, resource_count>* hb = nullptr;
                if (held != nullptr)
                    if (const auto h = held->find(mid); h != held->end())
                        hb = &h->second;
                for (std::size_t r = 0; r < resource_count; ++r)
                    sh[r] = std::max(0.0f, m.inventory[r] - (hb ? (*hb)[r] : 0.0f));
                it = sim.emplace(mid, sh).first;
            }
            return it->second;
        };
        for (std::size_t i = 0; i < claimants.size(); ++i)
        {
            if (!plan.contends[i])
                continue;
            const shelf_claimant& c = claimants[i];
            auto& inv = sim_of(c.market);
            std::array<float, resource_count> offer{};
            for (std::size_t r = 0; r < resource_count; ++r)
                if (c.claim[r] > 0.0f)
                    offer[r] = std::max(0.0f, inv[r] - plan.reserved_after[i][r]);
            site_alloc a{i, rate_fn(c.need, [&](std::size_t r) { return offer[r]; }), {}, {}, offer};
            if (a.rate > 0.0f)
                for (std::size_t r = 0; r < resource_count; ++r)
                    if (c.claim[r] > 0.0f)
                    {
                        a.drawn[r] = std::min(c.need[r] * a.rate, offer[r]);
                        inv[r]    -= a.drawn[r];
                    }
            out.emplace(c.building, a);
        }
        for (int sweep = 0; sweep < 8; ++sweep)
        {
            int moved = 0;
            for (std::size_t i = 0; i < claimants.size(); ++i)
            {
                if (!plan.contends[i])
                    continue;
                const shelf_claimant& c = claimants[i];
                site_alloc& a = out.at(c.building);
                if (a.rate >= 1.0f)
                    continue;
                auto& inv = sim_of(c.market);
                std::array<float, resource_count> offer{};
                for (std::size_t r = 0; r < resource_count; ++r)
                    if (c.claim[r] > 0.0f)
                        offer[r] = a.drawn[r] + std::max(0.0f, inv[r]);
                const float rate2 = rate_fn(c.need, [&](std::size_t r) { return offer[r]; });
                if (!(rate2 - a.rate > 1e-5f))
                    continue;
                for (std::size_t r = 0; r < resource_count; ++r)
                    if (c.claim[r] > 0.0f)
                    {
                        const float d2 = std::min(c.need[r] * rate2, offer[r]);
                        inv[r]    -= (d2 - a.drawn[r]);
                        a.drawn[r] = d2;
                    }
                a.rate = rate2;
                ++moved;
            }
            report.shelf_audit[0].topups += moved;
            if (moved == 0)
                break;
        }
        return out;
    };
    auto claimant_of = [&](entity_id bid, const site_ref& s, const std::array<float, resource_count>& need,
                           float threshold, shelf_claimant& c) {
        c.building  = bid;
        c.market    = s.mid;
        c.threshold = threshold;
        bool claims = false;
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            if (!(need[r] > 0.0f) || imports_at(s, r))
                continue; // an imported material never contends a shelf
            c.need[r]  = need[r];
            c.gates[r] = true;
            if (admitted_at(s, r))
            {
                c.claim[r] = need[r];
                claims = true;
            }
        }
        return claims;
    };

    // ---- A. THE ARREARS DRAW: the days built since the last tick, plus any
    // shortfall carried, off the shelf as it stands. Ascending id; a short shelf is
    // shared pro-rata (BL-1209) with no pause threshold.
    std::map<entity_id, std::array<float, resource_count>> owed_before; // the want's debt half
    {
        std::vector<shelf_claimant> claimants;
        for (const entity_id bid : ids)
        {
            const site_ref& s = refs.at(bid);
            const building_component& b = w.buildings.at(bid);
            if (!s.draws || b.build_arrears_milli <= 0)
                continue;
            shelf_claimant c;
            if (claimant_of(bid, s, owed_row(b, s.duration), 0.0f, c))
                claimants.push_back(c);
        }
        const shelf_ration_plan plan_a = plan_short_shelves(w, claimants);
        std::unordered_map<entity_id, site_alloc> alloc_a = solve(claimants, plan_a, nullptr, debt_cover);

        for (const entity_id bid : ids)
        {
            const site_ref& s = refs.at(bid);
            building_component& b = w.buildings.at(bid);
            if (!s.live || b.build_arrears_milli <= 0)
                continue;
            const std::array<float, resource_count> owed = owed_row(b, s.duration);
            owed_before.emplace(bid, owed);
            if (s.corp == null_entity || s.body == null_entity)
                continue; // no owner to bill: the debt waits
            const auto ap = alloc_a.find(bid);
            site_alloc* alloc = (ap != alloc_a.end()) ? &ap->second : nullptr;
            auto avail = [&](std::size_t r) {
                if (imports_at(s, r))
                    return k_unbounded;
                return admitted_at(s, r) ? std::max(0.0f, s.m->inventory[r]) : 0.0f;
            };
            const float f = alloc ? alloc->rate : debt_cover(owed, avail);
            if (f > 0.0f && s.m != nullptr)
            {
                auto& bought = report.purchases[std::make_pair(s.corp, s.mid)];
                for (std::size_t r = 0; r < resource_count; ++r)
                {
                    if (owed[r] > 0.0f && imports_at(s, r))
                    {
                        const float got = owed[r] * f * k_import_quantity_mult;
                        report.imports[std::make_pair(s.corp, s.mid)][r] += got;
                        b.construction_paid += got * import_price(*s.m, r, band.import_mult, band.ceil_mult);
                        continue;
                    }
                    if (!(owed[r] > 0.0f) || !admitted_at(s, r))
                        continue; // unpriced - not drawn, not billed (over the ceiling IS drawn)
                    // Bill only what the shelf gives (`f` covers the materials;
                    // the min is the shelf's own floor).
                    float drawn = std::min(owed[r] * f, std::max(0.0f, s.m->inventory[r]));
                    if (alloc != nullptr)
                    {
                        drawn = std::min(drawn, alloc->drawn[r]);
                        alloc->real[r] = drawn;
                    }
                    if (!(drawn > 0.0f))
                        continue;
                    bought[r]           += drawn;
                    s.m->inventory[r]   -= drawn;
                    // BL-1206: the site's record of what it cost, at the posted price
                    // the clearing bills the draw at.
                    b.construction_paid += drawn * posted_price(*s.m, r);
                }
            }
            // What the shelf could not cover stays owed, and is drawn first next tick.
            b.build_arrears_milli = (f >= 1.0f) ? 0
                : static_cast<int>(std::lround(static_cast<float>(b.build_arrears_milli) * (1.0f - f)));
        }
    }

    // What is still OWED is claimed first: the quarter ahead reads the shelf less
    // it.
    held_map held;
    for (const entity_id bid : ids)
    {
        const building_component& b = w.buildings.at(bid);
        const site_ref& s = refs.at(bid);
        if (b.build_arrears_milli <= 0 || s.mid == null_entity || s.duration <= 0.0f)
            continue;
        const std::array<float, resource_count> owed = owed_row(b, s.duration);
        auto& h = held[s.mid];
        for (std::size_t r = 0; r < resource_count; ++r)
            if (owed[r] > 0.0f && admitted_at(s, r))
                h[r] += owed[r];
    }

    // ---- B. THE QUARTER AHEAD: each site claims its share of what is left, in
    // ascending id (pro-rata on a contended shelf, BL-1209). Nothing is drawn.
    std::vector<shelf_claimant> claimants;
    for (const entity_id bid : ids)
    {
        const site_ref& s = refs.at(bid);
        const building_component& b = w.buildings.at(bid);
        if (!s.draws || b.ticks_remaining <= 0)
            continue;
        shelf_claimant c;
        if (claimant_of(bid, s, row_for(b, s.duration, ahead_share(b)), pause_below, c))
            claimants.push_back(c);
    }
    const shelf_ration_plan plan = plan_short_shelves(w, claimants, &held);
    std::unordered_map<entity_id, site_alloc> site_plan = solve(claimants, plan, &held, site_rate);
    held_map tally = held; // owed + this phase's claims so far, per market

    for (const entity_id bid : ids)
    {
        building_component& b = w.buildings.at(bid);
        const site_ref& s     = refs.at(bid);
        if (!s.live)
            continue;
        const std::array<float, resource_count> need_row =
            (b.ticks_remaining > 0) ? row_for(b, s.duration, ahead_share(b)) : std::array<float, resource_count>{};
        const auto sp = site_plan.find(bid);
        site_alloc* alloc = (sp != site_plan.end()) ? &sp->second : nullptr;
        auto avail = [&](std::size_t r) {
            if (imports_at(s, r))
                return k_unbounded;
            if (!admitted_at(s, r))
                return 0.0f;
            float t = 0.0f;
            if (const auto it = tally.find(s.mid); it != tally.end())
                t = it->second[r];
            return std::max(0.0f, s.m->inventory[r] - t);
        };

        // BL-441: register the WANT whether or not the shelf can meet it — the
        // number a price answers. Per good, the larger of the debt this tick drew
        // against and the quarter ahead at full rate: one quarter's want in the
        // steady state, the debt for a building finishing, the whole quarter for a
        // paused site. BL-1003 books it at the site's own market (the body key on a
        // market-less body).
        if (s.corp != null_entity && s.body != null_entity)
        {
            const entity_id pool_key = (s.mid != null_entity) ? s.mid : s.body;
            const auto ob = owed_before.find(bid);
            std::array<float, resource_count> want_row = need_row;
            if (ob != owed_before.end())
                for (std::size_t r = 0; r < resource_count; ++r)
                    want_row[r] = std::max(want_row[r], ob->second[r]);
            auto& want = report.wants[std::make_pair(s.corp, pool_key)];
            for (std::size_t r = 0; r < resource_count; ++r)
                if (want_row[r] > 0.0f && (s.m == nullptr || admitted_at(s, r)))
                    want[r] += want_row[r]; // over the ceiling still bids: the site buys it (Ben, 2026-12-10)
            // BL-1203: a material the site cannot buy (unpriced) goes to the
            // hauler-only register instead (never `wants`, never the price).
            if (s.m != nullptr)
            {
                std::map<std::pair<entity_id, entity_id>,
                         std::array<float, resource_count>>::iterator hw = report.hauler_wants.end();
                for (std::size_t r = 0; r < resource_count; ++r)
                {
                    if (!(want_row[r] > 0.0f) || admitted_at(s, r))
                        continue;
                    if (hw == report.hauler_wants.end())
                        hw = report.hauler_wants.try_emplace(std::make_pair(s.corp, pool_key)).first;
                    hw->second[r] += want_row[r];
                }
            }
        }

        if (b.ticks_remaining <= 0)
            continue; // a completed building paying its debt builds nothing ahead

        // The rate: a site on a contended shelf takes its solved share; every other
        // reads the shelf less what is owed and claimed before it.
        const float rate = alloc ? alloc->rate : site_rate(need_row, avail);
        if (rate <= 0.0f)
            continue; // paused: claims nothing, builds nothing this quarter
        if (s.m != nullptr)
        {
            auto& t = tally[s.mid];
            for (std::size_t r = 0; r < resource_count; ++r)
            {
                if (!(need_row[r] > 0.0f) || !admitted_at(s, r) || imports_at(s, r))
                    continue;
                const float claim = alloc ? alloc->drawn[r] : std::min(need_row[r] * rate, avail(r));
                if (alloc != nullptr)
                    alloc->real[r] = claim;
                t[r] += claim;
            }
        }
        // Over the quarter the site makes rate x days of progress — daily, in
        // `advance_construction_to` — on at most 90 days (or the days left in its
        // last quarter); each day built is owed to the next tick's draw.
        b.build_rate_permille = std::clamp(static_cast<int>(std::lround(rate * 1000.0f)), 1, 1000);
        b.build_paid_days     = std::min(b.days_remaining, q);
    }

    // BL-1209 — the report rows (report-only) for the quarter ahead's contended
    // shelves: each claim against its floor.
    if (plan.any)
    {
        shelf_phase_audit& audit = report.shelf_audit[0];
        for (std::size_t i = 0; i < claimants.size(); ++i)
        {
            if (!plan.contends[i])
                continue;
            const shelf_claimant& c = claimants[i];
            const site_alloc& a = site_plan.at(c.building);
            ++audit.claimants;
            for (std::size_t r = 0; r < resource_count; ++r)
                if (plan.on_contended[i][r])
                    report.shelf_rations.push_back({c.market, c.building, static_cast<std::uint16_t>(r), 'c',
                                                    plan.hopeless[i] != 0, c.claim[r], plan.floor[i][r],
                                                    a.first[r], a.real[r], a.rate});
        }
    }
}

} // namespace

// CREDITS UP FRONT, MATERIALS IN ARREARS (Ben, 2026-10-25) — see the declaration.
std::array<float, resource_count> construction_claims_on(const world& w, const recipe_registry& reg,
                                                         entity_id market)
{
    std::array<float, resource_count> out{};
    if (market == null_entity)
        return out;
    const auto mit = w.markets.find(market);
    if (mit == w.markets.end())
        return out;
    const market_component& m = mit->second;
    const int q = k_construction_quarter_days;
    const float res_mult  = reg.price_band().reservation_mult;
    // Ascending id: the float sum replays (buildings is a hash map).
    std::vector<entity_id> ids;
    for (const auto& [bid, b] : w.buildings)
        if ((b.ticks_remaining > 0 || b.build_arrears_milli > 0) && market_for_tile(w, b.tile) == market)
            ids.push_back(bid);
    std::sort(ids.begin(), ids.end());
    for (const entity_id bid : ids)
    {
        const building_component& b = w.buildings.at(bid);
        const float duration = reg.economics(b.type).build_duration_ticks;
        if (duration <= 0.0f)
            continue;
        // Owed materials, and the days
        // still to build this quarter at the rate the tick set.
        const float owed  = static_cast<float>(std::max(0, b.build_arrears_milli))
                          / (1000.0f * static_cast<float>(q));
        const float ahead = (b.ticks_remaining > 0 && !b.state_idle)
            ? static_cast<float>(std::max(0, b.build_paid_days)) * static_cast<float>(std::clamp(b.build_rate_permille, 0, 1000))
                  / (1000.0f * static_cast<float>(q))
            : 0.0f;
        const auto& row = reg.resource_build_cost_for(b.type, b.target_resource, b.recipe);
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            if (!construction_admits(m, r, res_mult)) // a site buys over the ceiling
                continue;
            const float per_q = row[r] / duration;
            out[r] += per_q * owed + per_q * ahead;
        }
    }
    return out;
}

float construction_credit_cost(const recipe_registry& reg, const building_component& b)
{
    // The flat build cost over the site's WHOLE days: build_cost x days / (the
    // authored quarters x 90) — the site multiplier stretches cash as well as time
    // (PRODUCTION.md § Construction site time), and this is the flat part of
    // construction_capex exactly.
    const float duration = reg.economics(b.type).build_duration_ticks;
    if (duration <= 0.0f || b.days_remaining <= 0)
        return 0.0f;
    return reg.live_build_credits(b.type, b.target_resource, b.recipe) * static_cast<float>(b.days_remaining)
         / (duration * static_cast<float>(k_construction_quarter_days));
}

void begin_construction_on_placement(world& w, const recipe_registry& reg, entity_id payer,
                                     building_component& b, bool founding)
{
    if (b.ticks_remaining <= 0 || b.days_remaining <= 0)
        return;
    const int q        = k_construction_quarter_days;
    const int left_q   = q - std::clamp(w.construction_quarter_day, 0, q);
    const int days     = std::min(b.days_remaining, left_q);
    b.build_rate_permille = 0;
    b.build_paid_days     = 0;
    b.build_arrears_milli = 0;
    b.build_credit_paid   = 0.0f;
    const float duration = reg.economics(b.type).build_duration_ticks;
    if (duration <= 0.0f)
        return;

    // 1. THE CREDITS, ONCE (Ben, 2026-10-25): the whole flat build cost leaves the
    // payer's treasury now. The build door admitted the site only if the treasury's
    // uncommitted part covers the whole capex, so this never overdraws it. A
    // founding site (generation's) is priced by its caller, never here.
    if (!founding)
    {
        const auto nit = w.nations.find(payer);
        const float credit = construction_credit_cost(reg, b);
        if (nit != w.nations.end() && credit > 0.0f)
        {
            nit->second.treasury -= credit;
            b.construction_paid  += credit;
            b.build_credit_paid   = credit;
            w.state_ledger[payer].construction += credit;
        }
    }

    // 2. THE RATE for the days left in this quarter: `site_rate`'s rule (the
    // scarcest admitted material sets it, below
    // 1/max_stretch it pauses), read off the shelf LESS every claim already on it
    // — the materials other sites owe and the days they will build before the tick
    // (`construction_claims_on`). So a later site in the same quarter reads what
    // earlier claims left, and nothing is drawn until the tick.
    if (days <= 0)
        return;
    const float qf = static_cast<float>(days) / static_cast<float>(q);
    const float max_stretch = reg.construction().max_stretch;
    const float pause_below = (max_stretch > 1.0f) ? (1.0f / max_stretch) : 0.0f;
    const entity_id mid = market_for_tile(w, b.tile);
    const market_component* m = nullptr;
    if (mid != null_entity)
        if (const auto mit = w.markets.find(mid); mit != w.markets.end())
            m = &mit->second;
    const std::array<float, resource_count> claimed = construction_claims_on(w, reg, mid);
    const float res_mult = reg.price_band().reservation_mult;
    auto avail = [&](std::size_t r) {
        if (m != nullptr && shelf_imports_now(w, reg, *m, r))
            return std::numeric_limits<float>::max(); // MARKETS.md § An empty shelf imports
        return (m != nullptr && construction_admits(*m, r, res_mult)) // over the ceiling buys
                   ? std::max(0.0f, m->inventory[r] - claimed[r]) : 0.0f;
    };
    const auto& row = reg.resource_build_cost_for(b.type, b.target_resource, b.recipe);
    float rate = 1.0f;
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        const float need = row[r] / duration * qf;
        if (need > 0.0f)
            rate = std::min(rate, avail(r) / need);
    }
    rate = std::clamp(rate, 0.0f, 1.0f);
    if (rate < pause_below || rate <= 0.0f)
        return; // paused: it waits for the tick, owing nothing
    b.build_rate_permille = std::clamp(static_cast<int>(std::lround(rate * 1000.0f)), 1, 1000);
    b.build_paid_days     = days;
}

// Construction is measured in DAYS (Ben, 2026-10-24; PRODUCTION.md § Construction is
// measured in days) — see the declaration in economy_system.hpp. Integer days and
// milli-days only; days outer, sites inner in ascending id, so a day-by-day caller
// (the app) and a whole-quarter catch-up (run_economy_step) walk the identical
// sequence and complete every site on the same day.
int advance_construction_to(world& w, const recipe_registry& reg, int day_in_quarter)
{
    const int q    = k_construction_quarter_days;
    const int to   = std::clamp(day_in_quarter, 0, q);
    const int from = std::clamp(w.construction_quarter_day, 0, q);
    if (to <= from)
        return 0;

    // The sites with paid work this quarter. None can be added mid-walk (nothing
    // here places a building), so the list is taken once.
    std::vector<entity_id> ids;
    // Centre Works completed on day d promote at the day's end (BL-1776), ascending id.
    std::vector<entity_id> works_done;
    for (auto& [bid, b] : w.buildings)
        if (b.ticks_remaining > 0)
        {
            sync_construction_days(b);
            if (b.build_rate_permille > 0 && b.build_paid_days > 0)
                ids.push_back(bid);
        }
    std::sort(ids.begin(), ids.end());

    for (int d = from + 1; d <= to; ++d)
    {
        for (const entity_id bid : ids)
        {
            const auto bit = w.buildings.find(bid);
            if (bit == w.buildings.end())
                continue;
            building_component& b = bit->second;
            if (b.ticks_remaining <= 0 || b.build_paid_days <= 0 || b.build_rate_permille <= 0)
                continue;
            --b.build_paid_days;
            b.build_day_milli += std::clamp(b.build_rate_permille, 0, 1000);
            // Ben, 2026-10-25: every day built is owed its materials, drawn in
            // arrears at the next economy tick.
            b.build_arrears_milli += std::clamp(b.build_rate_permille, 0, 1000);
            while (b.build_day_milli >= 1000 && b.days_remaining > 0)
            {
                b.build_day_milli -= 1000;
                --b.days_remaining;
            }
            if (b.days_remaining > 0)
            {
                b.ticks_remaining = (b.days_remaining + q - 1) / q;
                continue;
            }

            // COMPLETION, on day d. The building is operational from today: it
            // produces for the rest of the quarter (`completion_day` becomes its
            // output share when the quarter closes).
            b.ticks_remaining       = 0;
            b.days_remaining        = 0;
            b.build_day_milli       = 0;
            b.build_rate_permille   = 0;
            b.build_paid_days       = 0;
            b.build_credit_paid     = 0.0f;  // standing: no refund is owed; materials owed stay owed
            b.construction_progress = 0.0f;
            b.completion_day        = d;
            const building_type   type = b.type;
            const entity_id       tile = b.tile;
            const entity_id       body = building_body(w, b);
            // CENTRE PROMOTION (Ben, 2026-11-25): the works promote or found today.
            if (type == building_type::centre_works)
            {
                works_done.push_back(bid);
                continue;
            }
            // COMPLETION is when a port/hub starts anchoring supply
            // (is_supply_anchor's ticks_remaining contract, 2026-08-08), so the
            // reach field goes stale on this day too, not only at placement.
            // Port/hub ONLY (2026-08-12): a mine or farm completing changes no
            // cached answer — see invalidate_logistics_caches' narrowing note.
            if (building_affects_logistics(type))
                invalidate_logistics_caches(w);
            // EVERY PORT LAYS LANES (Ben, 2026-10-25; LOGISTICS.md § 4b): a port joins
            // every standing port within fifty water tiles the day it completes. Sites
            // complete in ascending id within a day, and each joins its pairs in
            // ascending id of the other port, so the water taken is a pure function.
            if (type == building_type::port)
                lay_port_lanes(w, bid);
            // BL-263: COMPLETION is also the spontaneous-market-emergence
            // trigger. No-op if the body already has a market (including an
            // instant build that already spawned one at placement, construction.cpp).
            if (body != null_entity)
                maybe_spawn_market(w, reg, body, tile);
            // A state site completing used to be idled for the rest of its
            // funded tick (BL-1296 fix round). Completion no longer happens
            // inside a funded tick: the economy step catches the quarter up
            // BEFORE plan_state_funding, so the next gate funds it as a running
            // building, at its prorated share.
        }
        for (const entity_id bid : works_done) // promoted today; taken down after the next draw
            (void)complete_centre_works(w, bid);
        works_done.clear();
    }

    w.construction_quarter_day = to;
    return to - from;
}

namespace {

/// Close the quarter (Ben, 2026-10-24): catch the quarter's days up to its 90th —
/// construction and, since BL-1445, the military; a path with no day loop advances
/// the whole quarter here — then turn each
/// completion day into the output share THIS tick reads, and reset the cursor
/// for the quarter ahead. Every building whose share is not pending reads 1000.
/// Order-free: each building is written against itself only.
void close_construction_quarter(world& w, const recipe_registry& reg,
                                std::vector<battle_dispatch>* dispatches,
                                std::vector<rocket_loss>* rocket_losses)
{
    const int q = k_construction_quarter_days;
    // BL-1445: the quarter's days are construction's AND the military's, walked one
    // day at a time (`advance_quarter_to`), so a headless driver that steps quarters
    // walks the very sequence the app's day loop does. Day d is stamped (for the
    // battle streams it opens) `military_quarter_day_base(T) + d`, T the counter THIS
    // step runs under - the one base the app's day loop stamps with too (it hands in
    // the counter its next step will run under), so the two paths seed alike.
    advance_quarter_to(w, reg, q, military_quarter_day_base(w.current_econ_tick), dispatches, rocket_losses);
    for (auto& [bid, b] : w.buildings)
    {
        if (b.completion_day > 0)
        {
            const int stood = q - std::clamp(b.completion_day, 0, q);
            b.output_share_permille = stood * 1000 / q;
            b.completion_day        = 0;
        }
        else if (b.output_share_permille != 1000)
            b.output_share_permille = 1000;
    }
    w.construction_quarter_day = 0;
}

} // namespace

// BL-430: see the declaration in economy_system.hpp for the full rationale —
// the single implementation shared by corp_command's set_recipe verb (also the
// AI's dial_recipe margin-chase path) and construction_panel's method dropdown.
recipe_switch_result try_switch_recipe(world& w, const recipe_registry& reg,
                                       entity_id corp, building_component& b,
                                       uint16_t new_recipe_id)
{
    if (reg.get_recipe(new_recipe_id) == nullptr)
        return recipe_switch_result::invalid;
    const bool site = b.type == building_type::extraction_site;
    if ((site ? reg.extraction_method_id(b.recipe) : b.recipe) == new_recipe_id)
        return recipe_switch_result::invalid; // no-op (a hand-dug site stores no recipe)

    // BL-1296: @p corp may name a NATION switching one of its own buildings
    // (NATIONS.md § What a nation owns). Then the cost comes out of the
    // treasury's uncommitted part. BL-1399 (Ben, 2026-10-23): the nation is its
    // own actor - the tech gate reads its own tree, so a minor with no champion
    // retools too.
    const auto nit = w.nations.find(corp); // BL-1407: every owner is a nation
    if (nit == w.nations.end())
        return recipe_switch_result::invalid;
    const entity_id gate_corp = corp;

    const recipe_switch_params& sw = reg.recipe_switch();

    // ONE BUILDING PER PRODUCT (Ben, 2026-11-11; PRODUCTION.md § One building per
    // product). A method is a way the one building makes its one product, so a
    // switch to another building's method is REFUSED (`cross_group`, the BL-434
    // retraction's refusal: another building is dismantle and rebuild). Within the
    // building the step must be legal: a VARIANT (both ways, `switch_cost`) or the
    // UPGRADE of the running method (one way, `upgrade_cost`, paid in place); the way
    // back down from an upgrade is `one_way`. A building with no method set keeps the
    // old fallback - permitted at the variant cost, alone - so this seam never
    // crashes on missing data.
    //
    // AN EXTRACTION SITE'S METHOD (BL-1867; PRODUCTION.md § Extraction methods) takes the same
    // door: its stack is the tile's sites on the same deposit, its root is Hand (stored as
    // no recipe at all). Its steps are its era's methods, both ways, and they cost nothing
    // and set no retool lock (Ben, 2026-12-16).
    const recipe* old_r = reg.get_recipe(site ? reg.extraction_method_id(b.recipe) : b.recipe);
    const recipe* new_r = reg.get_recipe(new_recipe_id);
    if (new_r->extraction != site)
        return recipe_switch_result::cross_group;
    if (site && (old_r == nullptr || !era_permits(reg.era(), new_r->era)))
        return recipe_switch_result::invalid;
    method_step step = method_step::variant;
    if (site)
    {
        step = reg.method_step_between(reg.extraction_method_id(b.recipe), new_recipe_id);
        if (step == method_step::none)
            return recipe_switch_result::one_way;
    }
    else if (old_r != nullptr)
    {
        if (old_r->group != new_r->group)
            return recipe_switch_result::cross_group;
        step = reg.method_step_between(b.recipe, new_recipe_id);
        if (step == method_step::none)
            return recipe_switch_result::one_way;
    }

    // ONE METHOD PER STACK: the switch is the whole stack's - every building of this
    // product on the tile - and none of them may be mid-retool.
    std::vector<building_component*> stack;
    if (site)
        for (const entity_id m : placement_rules::stack_members(w, b.tile, b.type, b.target_resource))
            stack.push_back(&w.buildings.at(m));
    else if (old_r != nullptr)
        for (const entity_id m : product_stack_members(w, reg, b.tile, old_r->group))
            stack.push_back(&w.buildings.at(m));
    if (std::find(stack.begin(), stack.end(), &b) == stack.end())
        stack.push_back(&b); // a building outside w.buildings (a harness's own) still switches
    for (const building_component* m : stack)
        if (m->recipe_switch_cooldown > 0)
            return recipe_switch_result::on_cooldown;

    // BL-692 (2026-08-29): chain depth no longer gates a retool; tech is the only
    // method lock. BL-588's tech-recipe gate, mirroring construct_building's.
    if (!recipe_unlocked(w, reg, gate_corp, new_recipe_id))
        return recipe_switch_result::tech_locked;

    // Propellant routes follow the body's air (Ben, 2026-10-09; PRODUCTION.md
    // § Propellant Plant): the build door's gate, mirrored at the retool door - its
    // key half first (BL-1604), as the build door asks it.
    if (!recipe_mechanic_held_at_tile(w, *new_r, b.tile))
        return recipe_switch_result::tech_locked;
    if (!recipe_runs_at_tile(w, *new_r, b.tile))
        return recipe_switch_result::wrong_air;

    const std::uint16_t stored       = site && new_recipe_id == reg.extraction_root_id() ? no_recipe : new_recipe_id;
    const float         per_building = reg.method_step_cost(step, new_recipe_id);
    const float cost         = per_building * static_cast<float>(stack.size());
    // BL-1296 fix round: a state retool must also fund what the NEW recipe's
    // inputs add to this tick's bill (the gate priced the old recipe), so the
    // switch cost and that increase both come out of the uncommitted treasury,
    // and the increase is committed when the retool applies - for every member.
    float bill_rise = 0.0f;
    float bill_fall = 0.0f;
    for (const building_component* m : stack)
    {
        if (m->state_idle)
            continue;
        building_component after = *m;
        after.recipe = stored;
        const float change = (state_building_cost_bound(w, reg, after)
                              - state_building_cost_bound(w, reg, *m)) * 1.0005f;
        bill_rise += std::max(0.0f, change);
        bill_fall += std::max(0.0f, -change);
    }
    if (!std::isfinite(bill_rise) || !std::isfinite(bill_fall))
        return recipe_switch_result::insufficient_funds;
    // A step that asks for no money is never refused for the want of it: the way back to the
    // hand method stays open to a nation whose treasury is spent.
    const float funds = state_uncommitted_treasury(w, corp) - bill_rise;
    if (cost + bill_rise > 0.0f && funds < cost)
        return recipe_switch_result::insufficient_funds;
    if (bill_rise > 0.0f)
        w.state_ledger[corp].committed += bill_rise;
    // An extraction method goes back as freely as it came (Ben, 2026-12-16), so the step back
    // returns what the step forward committed: toggling ties up no money. A works' switch
    // releases nothing, as before.
    if (site && bill_fall > 0.0f)
        if (const auto lit = w.state_ledger.find(corp); lit != w.state_ledger.end())
            lit->second.committed = std::max(0.0f, lit->second.committed - bill_fall);

    nit->second.treasury -= cost; // a one-off retool, paid from the treasury

    for (building_component* m : stack)
    {
        m->recipe                 = stored;
        if (!site)
            m->active_recipe_index = static_cast<int>(new_recipe_id); // registry index == id (recipe_at)
        m->loss_streak            = 0;                                // give the new recipe a chance
        m->recipe_switch_cooldown = site ? 0 : sw.cooldown_ticks;
    }
    return recipe_switch_result::applied;
}

economy_step_phase_clock*& economy_step_phase_clock_sink()
{
    thread_local economy_step_phase_clock* sink = nullptr;
    return sink;
}

void advance_musters_days(world& w, int days, int raised_day_stamp)
{
    // BL-1435 (muster queue; MILITARY.md § The muster interface). Each order takes
    // @p days off its count; one that reaches zero becomes a unit on its base's tile,
    // raised exactly as a hire used to raise it. BL-1704 (raising ticks daily, Ben
    // 2026-11-19): the day walk calls this once a day (`advance_quarter_to`), so a
    // muster completes on its own day, not at the next month's close. Walked in
    // ISSUE order — the vector's own order — so the entity ids the completed units
    // take are a pure function of the queue. An order whose base is gone or
    // decommissioned is dropped with no unit: the force had nowhere to muster, as a
    // unit whose base is torn down is disbanded (§ Upkeep, orphan cleanup).
    if (w.musters.empty())
        return;
    std::vector<muster_order> still;
    still.reserve(w.musters.size());
    for (muster_order m : w.musters)
    {
        const auto bit = w.buildings.find(m.base);
        if (bit == w.buildings.end() || bit->second.decommissioned)
        {
            (void)refund_muster_recruits(w, m); // Ben, 2026-10-31: its men go back to the pool
            continue;
        }
        m.days_remaining -= days;
        if (m.days_remaining > 0)
        {
            still.push_back(m);
            continue;
        }
        // ONE NATION PER TILE (Ben, 2026-10-27): a base's tile is the nation's own
        // ground, but another nation's stack may be marching through it. The
        // finished muster waits — at zero days, so it completes the first tick the
        // tile is clear — rather than raise a unit onto a foreign stack.
        bool foreign = false;
        for (const auto& [uid, u] : w.units) // a test: the walk order cannot matter
            foreign = foreign || (u.count > 0 && u.position == bit->second.tile && u.owner != m.owner);
        if (foreign)
        {
            m.days_remaining = 0;
            still.push_back(m);
            continue;
        }
        const entity_id unit = w.create_entity();
        w.units[unit] = unit_component{
            .position = bit->second.tile,
            .owner    = m.owner,
            .count    = row_establishment(m.unit_type), // BL-1748: the class's size
            .type     = m.unit_type,
            .supply_factor_permille = 1000, // raised fully supplied (BL-454)
            .muster_base            = m.base,
            .establishment          = row_establishment(m.unit_type), // BL-1421: the HP bar's full mark
            .kit                    = m.kit, // BL-1434: the design the hire paid for
        };
        // BL-1453 (MILITARY.md § Recon, "Only haste attacks blind"): raised NOW, at the
        // close of the day stamped @p raised_day_stamp. The next day is stamped one on,
        // so a raised unit counts toward an opening from the next day on; it has not
        // stood a day before that.
        w.units[unit].tile_since_day = raised_day_stamp;
        w.units[unit].class_sized    = true; // BL-1748: counted in its class's elements
    }
    w.musters.swap(still);
}

void advance_musters(world& w)
{
    // A harness's whole month: the days the walk would take, the unit stamped at the
    // month's close (military_quarter_day_base(T + 1) is the stamp of its last day).
    advance_musters_days(w, k_construction_quarter_days, military_quarter_day_base(w.current_econ_tick + 1));
}

void advance_refits_days(world& w, int days)
{
    // Each unit's refit is its own: no unit's outcome reads another's, so the
    // unordered walk cannot change the result. BL-1704: daily, as a muster is.
    for (auto& [uid, u] : w.units)
    {
        if (!unit_refitting(u))
            continue;
        u.refit_days -= days;
        if (u.refit_days > 0)
            continue;
        u.type       = u.refit_type;
        u.kit        = u.refit_kit; // BL-1434: the design the refit paid for
        if (!unit_carries_fuel(u))
        {
            // BL-1678: a unit refitted off the vehicles carries no tank - its fuel stock and
            // account return to the defaults, so nothing stale is read or saved.
            u.fuel_permille = 1000;
            u.fuel_remainder = 0;
            u.fuel_bought_permille = 1000;
            u.fuel_owed = 0;
        }
        u.refit_type = k_no_refit;
        u.refit_kit  = unit_design{};
        u.refit_days = 0;
    }
}

void advance_refits(world& w)
{
    advance_refits_days(w, k_construction_quarter_days);
}

// BL-1637 (SPACE_ASSETS.md § Boost; MARKETS.md § Demand channels, property 3):
// THE PAD'S INTAKE. Every staffed Launchpad of a nation holding Rocketry is a
// processor: each tick it takes its boost method's daily rate x the tick's days (no
// more than the room under `boost_cap`) of launch goods off ITS OWN market's shelf,
// in the method's ratio (BL-1922, `boost_method_at`), and banks them as boost. The full intake is posted as a want (`report.wants`, so the
// clear prices it and plants are called forth), or to the hauler-only register for
// a good over the fair-price ceiling, which is not drawn. The draw is the
// processor's run: the share of the intake the scarcer good covers, so the two
// goods leave in ratio; no more than the treasury can pay at the posted price,
// which the clear bills (`report.purchases`). A full pad posts and draws nothing.
// Every nation, the player's included: it is a building's input, not a decision.
// Ascending nation id, each nation's pads ascending id.
//
// BL-1922 (TRADE.md § The rocket is a good): AND THE ROCKETS. The same pads bid for
// every rocket they have room for, whether or not the nation has a use for one, and
// draw what the shelf holds and the treasury can spare. Rockets are dear and no
// launch waits on the last of them, so this draw also leaves what the tick's funded
// buildings are committed to (`state_uncommitted_treasury`).
std::array<float, resource_count> pad_intake_basket(const space_asset_params& sp, uint8_t method)
{
    std::array<float, resource_count> basket{};
    for (const boost_good& g : boost_method_at(sp, method).goods)
        if (g.qty > 0.0f)
            basket[static_cast<std::size_t>(g.resource)] += g.qty;
    return basket;
}

void run_pad_intake(world& w, const space_asset_params& sp, float res_mult, economy_report& report,
                    const rocket_params& rp)
{
    const float cap = std::isfinite(sp.boost_cap) ? std::max(0.0f, sp.boost_cap) : 0.0f;
    if (!research_age_open(w))
        return;
    std::vector<entity_id> ids;
    ids.reserve(w.nations.size());
    for (const auto& kv : w.nations)
        ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());
    for (const entity_id n : ids)
    {
        if (!nation_has_mechanic(w, n, space_keys::dispatch))
            continue;
        const nation_component& nc = w.nations.at(n);
        // What the clear will already bill this nation: every draw booked so far this
        // tick (processor inputs, construction, upkeep) at the posted price, then the
        // intake's own bills as they are drawn. The intake spends only what is left.
        float committed = 0.0f;
        for (auto it = report.purchases.lower_bound(std::make_pair(n, entity_id{0}));
             it != report.purchases.end() && it->first.first == n; ++it)
        {
            const auto pm = w.markets.find(it->first.second);
            if (pm == w.markets.end())
                continue;
            for (std::size_t r = 0; r < resource_count; ++r)
                if (it->second[r] > 0.0f)
                    committed += it->second[r] * posted_price(pm->second, r);
        }
        float pads_spent = 0.0f; // of `committed`, what this pass drew
        std::vector<entity_id> pads(nc.state_assets.begin(), nc.state_assets.end());
        std::sort(pads.begin(), pads.end());
        for (const entity_id bid : pads)
        {
            const auto bit = w.buildings.find(bid);
            if (bit == w.buildings.end())
                continue;
            building_component& b = bit->second;
            if (!rocket_pad_running(b))
                continue;
            const entity_id mid = market_for_tile(w, b.tile);
            const auto mit = w.markets.find(mid);
            if (mit == w.markets.end())
                continue;
            market_component& m = mit->second;

            // THE ROCKETS, after the boost below (a lambda, so a pad full of boost
            // still bids for them).
            const auto bid_rockets = [&]() {
                const std::size_t r    = static_cast<std::size_t>(resource_type::rockets);
                const float       room = rocket_pad_room(b, rp);
                if (!(room > 0.0f))
                    return; // a full pad stops bidding
                const bool admitted = shelf_admits(m, r, res_mult, /*off_buys=*/true);
                const float price   = posted_price(m, r);
                const float purse   = std::max(0.0f, std::min(nc.treasury - committed,
                                                              state_uncommitted_treasury(w, n) - pads_spent));
                if (!(price > 0.0f) || !std::isfinite(price))
                    return;
                // THE BID IS BACKED BY MONEY: the room, or what of it the treasury can pay
                // for. A price must not rise on a buyer that cannot come.
                const float want = std::min(room, purse / price);
                if (!(want > 1.0e-6f))
                    return;
                (admitted ? report.wants : report.hauler_wants)[std::make_pair(n, mid)][r] += want;
                if (!admitted)
                    return;
                const float drawn = std::min(want, std::max(0.0f, m.inventory[r]));
                if (!(drawn > 1.0e-6f))
                    return;
                m.inventory[r] -= drawn;
                report.purchases[std::make_pair(n, mid)][r] += drawn;
                committed  += drawn * price;
                pads_spent += drawn * price;
                b.rockets   = std::min(rp.pad_storage, b.rockets + drawn);
            };

            const uint8_t method  = pad_boost_method(w, n, b);
            const float   per_day = boost_method_at(sp, method).per_day;
            const float   room    = cap - b.boost;
            if (!(room > 0.0f) || !(per_day > 0.0f))
            {
                bid_rockets(); // a full pad stops drawing boost goods
                continue;
            }
            const std::array<float, resource_count> basket = pad_intake_basket(sp, method);
            const float intake = std::min(per_day * static_cast<float>(k_econ_tick_days), room);
            std::vector<std::pair<std::size_t, float>> need;
            for (std::size_t r = 0; r < resource_count; ++r)
                if (basket[r] > 0.0f)
                    need.emplace_back(r, intake * basket[r]);

            // The want, at the full intake: the number a price answers.
            float run = 1.0f;
            for (const auto& [r, q] : need)
            {
                if (!(q > 0.0f))
                    continue;
                const bool admitted = shelf_admits(m, r, res_mult, /*off_buys=*/true);
                (admitted ? report.wants : report.hauler_wants)[std::make_pair(n, mid)][r] += q;
                run = std::min(run, admitted ? std::max(0.0f, m.inventory[r]) / q : 0.0f);
            }
            // What the treasury can pay at the posted price.
            float bill = 0.0f;
            for (const auto& [r, q] : need)
                if (q > 0.0f)
                    bill += q * posted_price(m, r);
            if (bill > 0.0f && std::isfinite(bill))
                run = std::min(run, std::max(0.0f, nc.treasury - committed) / bill);
            if (!(run > 1.0e-6f) || !std::isfinite(run))
            {
                bid_rockets();
                continue;
            }
            auto& bought = report.purchases[std::make_pair(n, mid)];
            for (const auto& [r, q] : need)
            {
                const float drawn = std::min(q * run, std::max(0.0f, m.inventory[r]));
                if (!(drawn > 0.0f))
                    continue;
                m.inventory[r] -= drawn;
                bought[r] += drawn;
            }
            committed  += bill * run;
            pads_spent += bill * run;
            b.boost = std::min(cap, b.boost + intake * run);
            bid_rockets();
        }
        if (pads_spent > 0.0f)
            report.pad_spend[n] = pads_spent;
    }
}

economy_report run_economy_step(world& w, const recipe_registry& reg, bool spectating)
{
    // BL-1117: the phase clock, WRITE-ONLY (economy_system.hpp). Null
    // outside a finish's settle; nothing below reads a stamp back.
    economy_step_phase_clock* const phase_clock = economy_step_phase_clock_sink();
    const auto phase_stamp = [phase_clock](int i) {
        if (phase_clock != nullptr)
            phase_clock->stamps[static_cast<std::size_t>(i)] = std::chrono::steady_clock::now();
    };
    phase_stamp(0);

    economy_report report;
    // BL-1868 (MARKETS.md § The one held stock): one SHQ per held market centre, the captured
    // emptied, before anything this step draws on them.
    sync_shqs(w);

    // BL-1427 (fronts): re-anchor before anything this tick reads a front. On a
    // freshly loaded world this builds the front cache from the territory the save
    // carried — the same fronts the saving world held at the end of its last tick
    // (it re-anchors there too, below) — so a load replays as the original does.
    reanchor_fronts(w);

    // BL-545/BL-546: one tick of the relational substrate's DECAY half, before
    // anything this tick can observe. `run_sentiment_step` is decay-then-fold
    // and the fold half is spread across this tick's writers (a contract
    // completing below, a cancellation arriving through corp_command), so the
    // two halves are split here rather than called together — the ORDER is the
    // contract, and this preserves it: conduct that happens this tick is worth
    // exactly what it was authored to be worth, not that minus one forgetting.
    //
    // THIS LINE IS BL-391's FIX. A quantity that decays has no permanent floor,
    // so the procurement reputation deadlock — below the floor, refused a quote,
    // and no mechanic anywhere able to move the number back — has nowhere left
    // to live. It is a no-op until `economy.sentiment` authors a decay rate
    // (decay_sentiment returns without visiting a row), which is what keeps an
    // unauthored build byte-identical to the pre-migration one.
    //
    // BL-1432: Alarm decays here too, and a nation holding an "Alarm toward you
    // decays N% faster" node has the Alarm held TOWARD it shed faster
    // (`alarm_decay_scales` resolves the held nodes into a plain map, so the
    // substrate still never sees the world).
    {
        const std::map<entity_id, float> alarm_scale = alarm_decay_scales(w);
        decay_sentiment(w.sentiment, reg.sentiment(), &alarm_scale);
    }

    // Build-time pacing (playtest 2026-07-06 → BL-095): advance every building's
    // construction before anything else runs, so a building finishing this tick is
    // already eligible for production/workforce demand below. BL-095 replaces the
    // flat one-tick-per-tick decrement with a market-gated rate: each build draws +
    // pays for its materials as real market demand and progresses only as fast as
    // the local market can supply them (full / stretched / paused).
    // BL-1296 (state industry; NATIONS.md § State industry, "A losing building
    // idles"): BEFORE anything this tick charges an owner, each nation's
    // treasury funds the state buildings it can pay for and idles the rest for
    // the tick (`plan_state_funding`). Every pass below skips a `state_idle`
    // building — it builds, staffs, draws, produces and pays nothing — so the
    // state never runs into debt. No state industry anywhere: a no-op.
    //
    // Construction is measured in DAYS (Ben, 2026-10-24; PRODUCTION.md
    // § Construction is measured in days): FIRST the quarter just past is closed —
    // any of its days the day loop did not advance (all 90 on a headless path)
    // are advanced now, sites completing on their own days, and each completion
    // becomes the output share this tick reads. Before the funding plan, so a
    // state site that completed last quarter is funded as a running building.
    close_construction_quarter(w, reg, &report.battle_dispatches, &report.rocket_losses);
    // THE BUILD QUEUE (Ben, 2026-11-25; PRODUCTION.md § The build queue): a tile whose
    // site completed in the quarter just closed takes its next queued order now, on the
    // fresh quarter - before the funding plan, as any placement made today would be.
    start_queued_builds(w, reg);
    // BL-1843 fix round: the gate funds each producer's Logistic Point bill inside its
    // bound; what it committed for each bill is kept here for the bill pass to charge
    // against and release (derived, this tick only).
    std::map<entity_id, float> lp_reserved;
    std::shared_ptr<lp_route_cache> lp_routes_tick; // the network the gate funded the bills on
    // NR-1370 (Ben, 2026-12-08; NR-917 kept): the gate holds each nation's units' supply bill
    // back before it funds a producer - previewed here on the gate's own routes, the refills
    // planned as the bill pass plans them (the quarter's recruits are made later this tick,
    // so a refill the preview did not see pays from what the producers left).
    const auto unit_bills = [&w, &reg](lp_route_cache& routes) {
        std::map<entity_id, float> out;
        const std::vector<lp_supply_claim> claims =
            collect_supply_claims(w, reg, plan_recruit_refills(w, reg, &routes), plan_wing_refills(w, reg));
        lp_tick preview;
        bill_unit_supplies(w, reg, claims, routes, preview, /*charge=*/false);
        for (const lp_nation_row& r : preview.nations)
            if (r.supply_granted > 0.0f)
                out[r.nation] = r.supply_granted;
        return out;
    };
    plan_state_funding(w, reg, &lp_reserved, &lp_routes_tick, unit_bills);
    const auto tick_routes = [&]() {
        if (lp_routes_tick == nullptr)
            lp_routes_tick = lp_tick_routes(w, &reg);
        return lp_routes_tick;
    };

    // BL-1921 (MARKETS.md § An empty shelf imports): what each body makes, walked once,
    // after the sites that completed and the treasuries that could not pay have settled
    // who is producing. Every draw below - sites, processors, upkeep - reads this set.
    const import_makers_scope import_scope(w, reg);

    run_construction(w, reg, report);
    // CENTRE PROMOTION (BL-1776): a Centre Works that completed is taken down once the
    // draw above has charged the goods its last days owed.
    (void)take_down_centre_works(w);
    phase_stamp(1); // construction (sentiment decay included)

    // BL-430: tick down every building's player-recipe-switch cooldown. Order-
    // independent (each building's counter is decremented against itself only),
    // so iterating w.buildings directly is deterministic without a sort.
    for (auto& [bid, b] : w.buildings)
        if (b.recipe_switch_cooldown > 0)
            --b.recipe_switch_cooldown;

    // BL-1273 (NR-1023): the BL-332 per-corp `science` credit that sat here is
    // gone. A completed research institute now feeds its owner corp's home
    // nation's research pool, once a quarter, in the nation step's research
    // pass (`advance_research`, nation_tech.hpp) — the nation holds technology.

    // BL-613 / BL-1885 education: the schooling COUNT the qualified pass refills
    // the score from (POPULATION.md § Qualification, "Raised by schooling
    // buildings and universities"). Each COMPLETED schooling building and
    // university standing on a nation's ground is counted to that nation; the
    // qualified pass below turns the counts into score, once it knows the
    // nation's workforce (the score's ceiling). Integers per nation, so the walk
    // order cannot move them.
    std::map<entity_id, int> schools_by_nation, universities_by_nation;
    {
        // BL-1402: every economic owner's buildings (corporations and nations
        // holding buildings), ascending id; the count is an integer per nation.
        for (const entity_id owner : economic_owner_ids(w))
        {
            const std::vector<entity_id>* assets = assets_of(w, owner);
            if (assets == nullptr)
                continue;
            for (const entity_id bid : *assets)
            {
                const auto bit = w.buildings.find(bid);
                if (bit == w.buildings.end())
                    continue;
                const building_component& b = bit->second;
                if (b.ticks_remaining > 0 || b.decommissioned)
                    continue;
                if (b.type != building_type::schooling && b.type != building_type::university)
                    continue;
                if (const auto tn = w.tile_to_nation.find(b.tile);
                    tn != w.tile_to_nation.end())
                    ++(b.type == building_type::schooling ? schools_by_nation
                                                          : universities_by_nation)[tn->second];
            }
        }
    }

    // BL-1407: the BL-350 procurement-contract pacing pass is DELETED with the
    // corporation (CONTRACTS.md: named-supplier procurement is retired; the seam
    // refuses the quote / accept / cancel verbs, so no contract can exist).
    phase_stamp(2); // credits+contracts (cooldowns, research, education, procurement)

    // BL-042: Derive workforce supply from population centres. LABOUR FOLLOWS
    // THE PEOPLE (Ben, 2026-11-25): a centre supplies a fixed share of its own heads
    // (centre_labour_units), in units of a thousand workers - no longer a table by scale.
    // BL-613: the same labour, attributed to the NATION whose tile the centre
    // stands on — the base the qualified pool below is a fraction of. A centre
    // on an unclaimed tile contributes to no nation's qualified pool (it still
    // contributes to the body total above).
    std::map<std::pair<entity_id, entity_id>, float> pop_supply_by_body_nation; // (body, nation)
    // BL-1745 (labour per province; Ben, 2026-12-06; POPULATION.md § The labour pool): the
    // ORDINARY pool's supply, per (nation, body, province) - the centres standing in the
    // province on that nation's tiles. A province's pool is its owner nation's; labour
    // does not cross a province border. A tile in no province reads province 0, one pool
    // per (nation, body).
    std::map<std::tuple<entity_id, entity_id, uint32_t>, float> pop_supply_by_pool;
    // BL-041: Habitability cap — weighted mean habitability of population centres per body.
    // weight = centre scale; cap = min(1, mean_hab / 0.6); default 1.0 (uncapped) when no centres.
    std::map<entity_id, float> hab_weighted_sum;
    std::map<entity_id, float> hab_weight_total;
    // Ascending centre id: these are float accumulations, so the summation order
    // must not be read off population_centres' unordered layout.
    std::vector<entity_id> centre_ids;
    centre_ids.reserve(w.population_centres.size());
    for (const auto& kv : w.population_centres)
        centre_ids.push_back(kv.first);
    std::sort(centre_ids.begin(), centre_ids.end());
    for (const entity_id cid : centre_ids)
    {
        const population_centre_component& pcc = w.population_centres.at(cid);
        if (pcc.razed)
            continue; // BL-624: a razed centre supplies no labour and carries
                      // no habitability weight — ash has no workforce.
        const auto tile_it = w.population_centre_tile.find(cid);
        if (tile_it == w.population_centre_tile.end())
            continue;
        const auto tc_it = w.tiles.find(tile_it->second);
        if (tc_it == w.tiles.end())
            continue;
        const int   sc     = std::clamp(pcc.scale, 1, 5);
        const float labour = centre_labour_units(pcc);
        if (const auto tn = w.tile_to_nation.find(tile_it->second); tn != w.tile_to_nation.end())
        {
            pop_supply_by_body_nation[{tc_it->second.body, tn->second}] += labour;
            pop_supply_by_pool[{ tn->second, tc_it->second.body,
                                 w.provinces.province_of(tile_it->second) }] += labour;
        }
        const entity_id body = tc_it->second.body;
        const float weight = static_cast<float>(sc);
        // BL-1601: a fed base's life support makes up its body's shortfall.
        hab_weighted_sum[body]  += offworld_base_habitability(w, cid, pcc.habitability) * weight;
        hab_weight_total[body]  += weight;
    }
    // Derive hab_cap_by_body: min(1, mean_hab / 0.6). Bodies with no centres get cap 1.0.
    auto hab_cap_for = [&](entity_id body) -> float {
        const auto wit = hab_weight_total.find(body);
        if (wit == hab_weight_total.end() || wit->second <= 0.0f)
            return 1.0f;
        const float mean_hab = hab_weighted_sum.at(body) / wit->second;
        return std::min(1.0f, mean_hab / 0.6f);
    };
    // BL-1296: every ECONOMIC OWNER - corporations and the nations holding
    // state industry (economic_owner_ids) - ascending id. A state building the
    // treasury idled this tick is skipped by every walk below: it staffs, draws
    // and produces nothing. BL-1745: the building-count share between nations that
    // used to be counted here is retired - a province's pool is its owner nation's.
    std::vector<entity_id> corp_ids = economic_owner_ids(w);

    // Visit owners in ascending id order for deterministic output (`corp_ids`,
    // built above — corporations and state-holding nations, BL-1296).

    // ── Pass 1: labour contention for every (corp, body).
    //
    // Hoisted out of the production loop (BL-193). The stack pre-pass below has to
    // size a stack's combined draw across ALL its members, and a member may belong
    // to a corp the production loop has not reached yet — so every corp's scalar
    // has to exist before any building produces.
    //
    // `report.workforce_contention` IS the store — the private duplicate this pass
    // used to keep alongside it held the same keys and the same values (BL-347), and
    // the report's copy is not rescaled by habitability until after production.

    // Reused across corporations rather than allocated per corporation (BL-347): a
    // corp's labour lands on one or two bodies, and a linear scan over that handful
    // beats a tree whose nodes are allocated and freed once per corp per tick. The
    // walk becomes first-touch order over `cc.assets` (stored order) instead of
    // ascending body id — still deterministic, and the result is keyed either way.
    //
    // BL-614 (wage competition; POPULATION.md § Contention): when a pool is
    // contended (demand > supply), the uniform proportional scalar is SUPERSEDED —
    // scarce labour allocates building by building, offered wage descending
    // (offered = base_wage × (1 + wage_bid)), building id ascending on a tie, each
    // building granted up to its demand until the pool is spent. The marginal
    // building gets a partial grant; those below it get none. The pool-level
    // min(1, supply/demand) survives in `report.workforce_contention` as the
    // reporting aggregate (and the wage fallback for hand-built reports); the
    // factor a building actually runs at is `report.building_labour[id]`.
    struct labour_claim
    {
        entity_id body;
        uint32_t  province; ///< BL-1745: the pool's province (0 = none; and 0 on a centreless body).
        entity_id id;
        entity_id nation; ///< BL-617: tile_to_nation of the building's tile (null = stateless).
        float     demand;
        float     offered;
    };
    struct pool_demand
    {
        entity_id body;
        uint32_t  province;
        float     demand;
    };
    std::vector<pool_demand>                 demand_by_body;
    std::vector<labour_claim>                claims;
    std::vector<const labour_claim*>         pool_claims;
    // BL-617: the CLEARING-WAGE signal the migration pass reads — per
    // (nation, province) since BL-1745, Σ(granted labour × offered wage) and Σ(granted labour),
    // accumulated as each pool clears below. Sorted-corp walk, keyed map slots:
    // the float accumulation order is fixed.
    std::map<std::pair<entity_id, entity_id>, std::pair<float, float>> wage_signal_acc;
    for (const entity_id corp : corp_ids)
    {
        const std::vector<entity_id>& owned = *assets_of(w, corp); // BL-1296: corp or nation

        // Workforce pool, step 1: sum this corp's labour demand on each body
        // (the requested workforce_assigned of every producing building there),
        // then derive the per-body supply and clear each pool — by wage when
        // contended, everyone staffed at request when not.
        // BL-041: demand is capped by the body's habitability scalar before summing.
        demand_by_body.clear();
        claims.clear();
        for (const entity_id building_id : owned)
        {
            const auto bit = w.buildings.find(building_id);
            if (bit == w.buildings.end())
                continue;
            const building_component& b = bit->second;
            if (b.ticks_remaining > 0)
                continue; // still under construction — no labour demand yet
            if (b.state_idle)
                continue; // BL-1296: unfunded this tick — staffs nobody
            if (b.type != building_type::extraction_site &&
                b.type != building_type::processing_facility)
                continue; // ports and none demand no labour in L3
            const entity_id body = building_body(w, b);
            if (body == null_entity)
                continue;
            // Ben, 2026-10-24: a building that stood complete only part of the
            // quarter claims only that share of a quarter's labour.
            const float add = b.workforce_assigned * hab_cap_for(body) * building_output_share(b);
            const auto  tn  = w.tile_to_nation.find(b.tile);
            const entity_id claim_nation =
                (tn != w.tile_to_nation.end()) ? tn->second : null_entity;
            // BL-1745: the pool is the building's province. A body with no centre at all
            // keeps its authored workforce_supply figure as ONE pool (province 0) - the
            // centre model does not reach it, so there is no province labour to read.
            const uint32_t province = (hab_weight_total.count(body) != 0)
                                          ? w.provinces.province_of(b.tile) : 0u;
            claims.push_back({ body, province, building_id, claim_nation, add,
                               reg.economics(b.type).base_wage * (1.0f + b.wage_bid) });
            const auto  it  = std::find_if(demand_by_body.begin(), demand_by_body.end(),
                                           [body, province](const pool_demand& e) {
                                               return e.body == body && e.province == province;
                                           });
            if (it != demand_by_body.end()) it->demand += add;
            else                            demand_by_body.push_back({ body, province, add });
        }

        // The (corp, body) reporting aggregate: granted over demand across the owner's
        // province pools on the body (BL-1745).
        std::vector<std::pair<entity_id, std::pair<float, float>>> body_grant; // body -> (granted, demand)
        auto note_grant = [&](entity_id body, float granted, float demand) {
            const auto it = std::find_if(body_grant.begin(), body_grant.end(),
                                         [body](const auto& e) { return e.first == body; });
            if (it != body_grant.end()) { it->second.first += granted; it->second.second += demand; }
            else                        body_grant.push_back({ body, { granted, demand } });
        };

        for (const pool_demand& pd : demand_by_body)
        {
            const entity_id body     = pd.body;
            const uint32_t  province = pd.province;
            const float     demand   = pd.demand;
            // BL-1745: the province's labour, its owner nation's - the centres standing in
            // it on this owner's tiles. None there: no labour (POPULATION.md § The labour
            // pool). A body with no centre at all reads its authored figure (above).
            const float supply = [&]() -> float {
                if (hab_weight_total.count(body) == 0)
                    return w.workforce_supply(corp, body);
                const auto it = pop_supply_by_pool.find({ corp, body, province });
                return (it != pop_supply_by_pool.end()) ? it->second : 0.0f;
            }();
            const float scalar = (demand > supply && demand > 0.0f) ? supply / demand : 1.0f;
            note_grant(body, std::min(demand, supply), demand);
            {
                province_labour_row& row = report.province_labour[{ corp, province }];
                row.body = body;
                row.supply += supply;
                row.demand += demand;
                row.granted += std::min(demand, supply);
            }

            // BL-614: clear the pool building by building. Uncontended, every
            // claim is granted in full — the factor is 1.0, exactly the scalar
            // above, so the shipped uncontended world is bit-identical to the
            // proportional model it supersedes.
            if (scalar >= 1.0f)
            {
                for (const labour_claim& c : claims)
                    if (c.body == body && c.province == province)
                    {
                        report.building_labour[c.id] = 1.0f;
                        auto& acc = wage_signal_acc[{ c.nation, province }];
                        acc.first  += c.demand * c.offered; // fully granted
                        acc.second += c.demand;
                    }
                continue;
            }
            // Contended: offered wage descending, building id ascending — the
            // deterministic order POPULATION.md § Contention rules. With no
            // wage_bid set anywhere (the data-only first cut) every offered
            // wage inside one type ties and the id order decides, so a corp's
            // OLDEST buildings staff first — priced scarcity replaces silent
            // averaging the moment anything bids.
            pool_claims.clear();
            for (const labour_claim& c : claims)
                if (c.body == body && c.province == province)
                    pool_claims.push_back(&c);
            std::sort(pool_claims.begin(), pool_claims.end(),
                      [](const labour_claim* a, const labour_claim* b) {
                          if (a->offered != b->offered) return a->offered > b->offered;
                          return a->id < b->id;
                      });
            float remaining = supply;
            for (const labour_claim* c : pool_claims)
            {
                const float alloc = (remaining > 0.0f) ? std::min(c->demand, remaining) : 0.0f;
                report.building_labour[c->id] =
                    (c->demand > 0.0f) ? alloc / c->demand : 1.0f;
                remaining -= alloc;
                auto& acc = wage_signal_acc[{ c->nation, province }];
                acc.first  += alloc * c->offered; // paid at the offered rate (BL-614)
                acc.second += alloc;
            }
        }
        for (const auto& [body, gd] : body_grant)
            report.workforce_contention[std::make_pair(corp, body)] =
                (gd.second > 0.0f && gd.first < gd.second) ? gd.first / gd.second : 1.0f;
    }

    // ── Pass 1b (BL-613 / BL-1885): THE QUALIFICATION SCORE, per nation.
    //
    // POPULATION.md § Qualification, "One national score" (Ben, 2026-12-12). Each
    // nation holds one stock of trained people (`nation_component::
    // qualification_score`, technical-worker equivalents in labour units). A
    // recipe names, per tier, the fraction of its labour qualified at that tier;
    // one unit of its labour occupies `recipe::qualification_draw()` — 1 per
    // technical head, 2 per advanced, 3 per expert. This month, per nation:
    //
    //   1. SEED an unseeded score (the sentinel) to the opening score, (0.05 + 0.6
    //      x the history fraction) x 3 x workforce (Ben, 2026-12-13: "start
    //      relatively high", scaled by history), and keep it as
    //      qualification_base. A nation with no workforce yet stays unseeded.
    //   2. EXPIRE 1/480 of the score (a 40-year working life) and REFILL: the
    //      people replace 1/480 of the opening score, then each completed
    //      schooling building and university adds its rate; the result is capped
    //      at 3 x workforce (every worker an expert). With no schooling the score
    //      holds the opening level.
    //   3. CLEAR the claims by the wage rule — offered wage descending, building
    //      id ascending — against the score, BEFORE the ordinary pool (§
    //      Contention). A claim the score cannot cover runs partial; its grant
    //      folds into the building's labour as a product, as the BL-613 pool did.
    //   4. The granted claims OCCUPY the score; they do not spend it (Ben,
    //      2026-12-13: a job holds its qualified workers, only expiry removes them).
    //   5. DERIVE the qualification fraction: heads employed at any tier plus
    //      the unoccupied score as technical heads, over the workforce, at most 1.
    //
    // One pool, so a higher tier fills a lower job by construction (Ben,
    // 2026-12-12). A building outside every nation (unclaimed tile) is ungated —
    // no nation, no score to draw on or be throttled by — as before.
    {
        // The nation's workforce: its centres' labour on every body, summed in
        // ascending (body, nation) order.
        std::map<entity_id, float> workforce_by_nation;
        for (const auto& [key, units] : pop_supply_by_body_nation)
            workforce_by_nation[key.second] += units;

        struct qual_claim
        {
            entity_id     id;
            float         base;    // the labour request the tier fractions apply to
            float         claim;   // base x the recipe's tier-weighted draw
            float         offered;
            const recipe* rcp;
        };
        std::map<entity_id, std::vector<qual_claim>> qual_claims;
        for (const entity_id corp : corp_ids)
        {
            for (const entity_id building_id : *assets_of(w, corp))
            {
                const auto bit = w.buildings.find(building_id);
                if (bit == w.buildings.end())
                    continue;
                const building_component& b = bit->second;
                if (b.decommissioned || b.ticks_remaining > 0 || b.state_idle)
                    continue;
                if (b.type != building_type::processing_facility)
                    continue; // extraction has no recipe, hence no qualified draw
                const recipe* rcp = reg.get_recipe(b.recipe);
                if (rcp == nullptr || rcp->qualification_draw() <= 0.0f)
                    continue;
                const entity_id body = building_body(w, b);
                if (body == null_entity)
                    continue;
                const auto tn = w.tile_to_nation.find(b.tile);
                if (tn == w.tile_to_nation.end())
                    continue; // outside every jurisdiction: ungated
                // Mirror the ordinary pool's demand shape: the assigned request,
                // capped by habitability, prorated (Ben, 2026-10-24).
                const float base = b.workforce_assigned * hab_cap_for(body) * building_output_share(b);
                qual_claims[tn->second].push_back(
                    { building_id, base, base * rcp->qualification_draw(),
                      reg.economics(b.type).base_wage * (1.0f + b.wage_bid), rcp });
            }
        }

        std::vector<entity_id> qual_nations;
        qual_nations.reserve(w.nations.size());
        for (const auto& [nid, nc] : w.nations)
            if (!nc.ended)
                qual_nations.push_back(nid);
        std::sort(qual_nations.begin(), qual_nations.end());
        for (const entity_id nid : qual_nations)
        {
            nation_component& nc = w.nations.at(nid);
            qualification_ladder_row row;
            if (const auto wit = workforce_by_nation.find(nid); wit != workforce_by_nation.end())
                row.workforce = wit->second;

            // 1. Seed.
            if (nc.qualification_score < 0.0f)
            {
                if (row.workforce <= 0.0f)
                {
                    report.qualification_ladder[nid] = row; // nothing to seed from yet
                    continue;
                }
                const float open_ceiling =
                    qualification_tier_weight(k_qualification_tier_count - 1) * row.workforce;
                nc.qualification_base = open_ceiling
                    * (k_qualification_open_floor
                       + k_qualification_open_history * std::clamp(nc.qualification, 0.0f, 1.0f));
                nc.qualification_score = nc.qualification_base;
            }

            // 2. Expire and refill, capped at the top tier times the workforce.
            const auto count_of = [nid](const std::map<entity_id, int>& m) {
                const auto it = m.find(nid);
                return it != m.end() ? static_cast<float>(it->second) : 0.0f;
            };
            // Ben, 2026-12-13: the trained retire over a working life and the people
            // replace them up to the opening level; buildings add on top.
            row.expired   = nc.qualification_score / k_qualification_life_months;
            row.produced  = nc.qualification_base / k_qualification_life_months
                          + k_score_per_school_month * count_of(schools_by_nation)
                          + k_score_per_university_month * count_of(universities_by_nation);
            const float ceiling = qualification_tier_weight(k_qualification_tier_count - 1) * row.workforce;
            row.available = std::clamp(nc.qualification_score - row.expired + row.produced, 0.0f, ceiling);
            nc.qualification_score = row.available;

            // 3. Clear the claims; 4. they occupy, not spend.
            if (const auto lit = qual_claims.find(nid); lit != qual_claims.end())
            {
                std::vector<qual_claim>& list = lit->second;
                for (const qual_claim& c : list)
                    row.claimed += c.claim; // insertion order (sorted corp walk) — fixed
                const float scalar =
                    (row.claimed > row.available && row.claimed > 0.0f) ? row.available / row.claimed : 1.0f;
                report.qualified_contention[nid] = scalar;
                if (scalar < 1.0f)
                    std::sort(list.begin(), list.end(),
                              [](const qual_claim& a, const qual_claim& b) {
                                  if (a.offered != b.offered) return a.offered > b.offered;
                                  return a.id < b.id;
                              });
                float remaining = row.available;
                for (const qual_claim& c : list)
                {
                    const float alloc = (scalar >= 1.0f) ? c.claim
                                      : (remaining > 0.0f) ? std::min(c.claim, remaining) : 0.0f;
                    const float grant = (c.claim > 0.0f) ? alloc / c.claim : 1.0f;
                    remaining -= alloc;
                    row.occupied += alloc;
                    for (int t = 0; t < k_qualification_tier_count; ++t)
                        row.heads[t] += grant * c.base * c.rcp->tier_workforce(t);
                    if (grant >= 1.0f)
                        continue;
                    // Fold into the building's ordinary grant: the product of the
                    // two independent constraints. The ordinary pass above wrote an
                    // entry for every producing building, this one included.
                    const auto blit = report.building_labour.find(c.id);
                    if (blit != report.building_labour.end())
                        blit->second *= grant;
                    else
                        report.building_labour[c.id] = grant;
                }
            }
            // The score persists: a job holds its share and frees it when it stops
            // (Ben, 2026-12-13). `spare` is the unoccupied share this month.
            row.spare = std::max(0.0f, row.available - row.occupied);

            // 5. The qualification fraction: the share of the workforce qualified.
            float qualified_heads = row.spare;
            for (int t = 0; t < k_qualification_tier_count; ++t)
                qualified_heads += row.heads[t];
            nc.qualification = std::clamp(qualified_heads / row.workforce, 0.0f, 1.0f);
            report.qualification_ladder[nid] = row;
        }
    }

    /// The labour a building actually runs at this tick: its per-building grant
    /// (ordinary × qualified), falling back to the pool aggregate for a
    /// building the allocation pass never saw.
    // BL-1309 (LOGISTICS.md § Logistic Points, "One pool"): once the tick's
    // Logistic Points are resolved (just before production), a producing
    // building runs at its labour x the share of its point need the host
    // nation's pool granted — half the points, half the output. Before that
    // (the stacks and the workforce solve) labour alone is read.
    bool lp_ready = false;
    auto labour_for = [&](entity_id building_id, entity_id corp, entity_id body) -> float {
        float lab = 1.0f;
        const auto it = report.building_labour.find(building_id);
        if (it != report.building_labour.end())
            lab = it->second;
        else
        {
            const auto cit = report.workforce_contention.find({corp, body});
            lab = (cit != report.workforce_contention.end()) ? cit->second : 1.0f;
        }
        if (lp_ready)
        {
            const auto lit = report.logistic_points.fraction.find(building_id);
            if (lit != report.logistic_points.fraction.end())
                lab *= lit->second;
        }
        // Construction is measured in days (Ben, 2026-10-24): a building that
        // completed mid-quarter runs this tick for the share of the quarter it
        // stood complete — its output and the inputs that output takes.
        if (const auto bit = w.buildings.find(building_id);
            bit != w.buildings.end() && bit->second.output_share_permille != 1000)
            lab *= building_output_share(bit->second);
        return lab;
    };
    phase_stamp(3); // labour (supply, pass 1, pass 1b)

    // ── Pass 2: BL-193 stack grouping — who shares a deposit, and at what rank.
    //
    // Split out ahead of the auto-solve (BL-346): a site's RANK is its place in its
    // tile's build order and depends on nothing the solver touches, while the shared
    // taper below depends on the very workforce targets the solver sets. Ranks first,
    // then the solve, then the taper — no circle.
    //
    // Only tiles carrying MORE THAN ONE site of the same target appear here (BL-347).
    // A lone site has nobody to share a taper with, its combined nominal is its own,
    // and run_extraction reaches the same answer unaided — so the common tile costs
    // this pass one slot in a flat vector and nothing else. The pass used to spend a
    // map node per site plus a heap vector per tile, every tick, in a world that might
    // contain no stack at all.
    //
    // Everything below walks in stored order (ascending entity id, which is creation
    // order): that order picks each site's rank, so it can never be read off
    // world::buildings' own iteration.

    /// One extraction site, keyed so that sorting groups a tile's stack together with
    /// its members already in stored order.
    struct site_slot
    {
        entity_id   tile   = null_entity;
        std::size_t target = 0;
        entity_id   id     = null_entity;

        bool same_stack_as(const site_slot& o) const
        {
            return tile == o.tile && target == o.target;
        }
        bool operator<(const site_slot& o) const
        {
            if (tile   != o.tile)   return tile   < o.tile;
            if (target != o.target) return target < o.target;
            return id < o.id; // stored order inside the stack
        }
    };

    std::vector<site_slot> sites;
    sites.reserve(w.buildings.size());
    for (const auto& [bid, bc] : w.buildings)
        if (bc.type == building_type::extraction_site)
            sites.push_back({bc.tile, static_cast<std::size_t>(bc.target_resource), bid});
    std::sort(sites.begin(), sites.end());

    // Half-open [first, last) ranges into `sites`, one per genuine stack. Empty in a
    // world where nothing is stacked, which is the world the tick is usually in.
    std::vector<std::pair<std::size_t, std::size_t>> stack_runs;
    std::map<entity_id, stack_draw>                  stack_by_building;
    for (std::size_t first = 0; first < sites.size(); )
    {
        std::size_t last = first + 1;
        while (last < sites.size() && sites[last].same_stack_as(sites[first]))
            ++last;
        if (last - first > 1)
        {
            stack_runs.emplace_back(first, last);
            for (std::size_t i = first; i < last; ++i)
            {
                stack_draw sd;
                sd.rank = static_cast<int>(i - first) + 1; // taper filled in Pass 4
                stack_by_building[sites[i].id] = sd;
            }
        }
        first = last;
    }

    auto rank_of = [&](entity_id bid) -> int {
        const auto it = stack_by_building.find(bid);
        return (it != stack_by_building.end()) ? it->second.rank : 1;
    };

    // ── Pass 3: BL-181 workforce auto-solve, player corp only; BL-1322 (Ben,
    //    2026-10-13): STEPPED and without the opt-out — each QUARTER (the quarter tick, BL-1642) the target
    //    moves ONE 25 % step toward the solver's best (stays when equal), and
    //    `workforce_auto` is no longer read for the player (the field stays in
    //    the save and still records a rival's dial pin, `dial_idled`).
    //    AI_OPPONENT.md § 11, amended 2026-10-13.
    //
    // Runs after contention (which reads workforce_assigned, not the target) and
    // ahead of the stack taper, rather than inline in the production loop where it
    // used to sit: the targets the taper sizes a stack's combined draw from must be
    // the same targets the sites then produce at. The solver reads only market and
    // tile state, neither of which production moves, so hoisting it changes nothing
    // else. It is handed the site's rank so it maximises against the curve the site
    // actually rides (BL-346).
    // BL-1296: the player runs its nation's state industry beside its champion
    // (NATIONS.md § State industry, "Who runs it"), so the same stepped dial
    // reaches the player's STATE buildings too — the player's own, not a rival's.
    std::vector<std::pair<entity_id, const std::vector<entity_id>*>> auto_solve_sets;
    // BL-1407: the player IS its nation; its buildings are the nation's own.
    // BL-1899: every seat's dial, ascending nation id (one seat: exactly as before).
    {
        std::vector<entity_id> seats = seated_nations(w);
        std::sort(seats.begin(), seats.end());
        for (const entity_id s : seats)
            if (const auto pn = w.nations.find(s); pn != w.nations.end() && !pn->second.state_assets.empty())
                auto_solve_sets.emplace_back(pn->first, &pn->second.state_assets);
    }
    // BL-1642: the ruling's step is ONE a quarter (AI_OPPONENT.md § 11, 2026-10-13); on
    // the monthly tick the dial moves one month in three, so its rate is the ruling's.
    // Stays quarterly under the monthly AI turn (Ben, 2026-11-14): this dial sets the
    // PLAYER's workforce too (PRODUCTION.md, "one step a quarter"), not a rival decision.
    if (!is_quarter_tick(w.current_econ_tick))
        auto_solve_sets.clear();
    for (const auto& [solve_owner, solve_assets] : auto_solve_sets)
    {
        for (const entity_id building_id : *solve_assets)
        {
            const auto bit = w.buildings.find(building_id);
            if (bit == w.buildings.end())
                continue;
            building_component& b = bit->second; // mutable: the auto-solver sets the target
            if (b.decommissioned || b.ticks_remaining > 0 || b.state_idle)
                continue;
            // BL-1322: no opt-out — the player runs these, and the player has no
            // workforce control, so workforce_auto is not read here.
            // BL-1296 fix round: a STATE building's target is solved like a
            // corporation's, but a raise is taken only when the uncommitted
            // treasury funds what it adds to this tick's bill (committed then);
            // otherwise the target the gate funded stands.
            const bool state_set = w.nations.count(solve_owner) != 0; // BL-1407: always, a nation
            if (b.type != building_type::extraction_site &&
                b.type != building_type::processing_facility)
                continue;
            // BL-613/BL-614: the solver optimises against the labour the
            // building can actually reach — its own per-building grant,
            // ordinary and qualified constraints folded.
            // BL-1322: one 50-internal step (25 % shown) toward the solver's best
            // on the 0/50/100/150/200 grid; a STATE building's raise is still
            // taken only when the uncommitted treasury funds it (BL-1296).
            const int best = solve_workforce_target(
                w, reg, b,
                labour_for(building_id, solve_owner, building_body(w, b)),
                rank_of(building_id), nullptr, -1, workforce_step); // the 50-grid
            const int next = step_workforce_target(b.workforce_target, best);
            if (state_set && next > b.workforce_target)
            {
                building_component after = b;
                after.workforce_target = next;
                // BL-1843 fix round: the raise's haul bill rides with it, funded together
                // (the gate reserved the bill at the target it funded).
                float bill_rise = 0.0f, bill_committed = 0.0f;
                {
                    const std::shared_ptr<lp_route_cache> routes = tick_routes();
                    bill_rise = lp_gate_bill(w, reg, *routes, after, solve_owner)
                              - lp_gate_bill(w, reg, *routes, b, solve_owner);
                }
                if (!state_commit_change(w, reg, solve_owner, b, after, bill_rise, &bill_committed))
                    continue; // unfunded raise: the funded target stands
                if (bill_committed > 0.0f)
                    lp_reserved[building_id] += bill_committed;
            }
            b.workforce_target = next;
        }
    }

    // ── Pass 4: BL-193 shared depletion taper, one figure per stack.
    //
    // A tile's stack works one shared reserve, so the taper is sized ONCE against the
    // stack's COMBINED nominal draw and handed to every member. Taper each site
    // against its own nominal instead and the stack desynchronises: the members drop
    // off one at a time and the deposit dribbles out. Sizing it here, before any site
    // draws, also stops the sites that run first from tapering the sites that run
    // after them within the same tick.
    if (!stack_runs.empty())
    {
        // Owner of a stacked site. Built once, and only because some tile IS stacked:
        // the taper has to price a stack's members whoever owns them (a rival may
        // stack onto the same deposit) and ownership is only readable the other way
        // round, corp → assets.
        std::map<entity_id, entity_id> corp_of_building;
        for (const auto& [n, nc] : w.nations) // BL-1407: every owner is a nation // BL-1296: a state owner, by nation id
            for (const entity_id asset : nc.state_assets)
                corp_of_building[asset] = n;
        const auto owner_of = [&](entity_id bid) -> entity_id {
            const auto it = corp_of_building.find(bid);
            return (it != corp_of_building.end()) ? it->second : null_entity;
        };

        for (const auto& [first, last] : stack_runs)
        {
            // Combined draw: what the whole stack takes off this deposit this tick,
            // every member in full. A mothballed or half-built site keeps its RANK — rank is
            // simply place in the tile's build order, the same population the placement
            // ceiling counts — but contributes nothing to the draw.
            float combined = 0.0f;
            for (std::size_t i = first; i < last; ++i)
            {
                const building_component& b = w.buildings.at(sites[i].id);
                if (b.decommissioned || b.ticks_remaining > 0 || b.state_idle)
                    continue;
                const entity_id body = building_body(w, b);
                if (body == null_entity)
                    continue;
                // BL-479: the member's own owner, so a modified corp's rate
                // sizes the shared taper at the figure that member will draw.
                const entity_id member_owner = owner_of(sites[i].id);
                const float n =
                    extraction_nominal(w, reg, b,
                                       labour_for(sites[i].id, member_owner, body),
                                       member_owner)
                    * placement_rules::stack_output_scalar(static_cast<int>(i - first) + 1);
                if (n > 0.0f)
                    combined += n;
            }

            float taper = 1.0f;
            if (const auto tit = w.tiles.find(sites[first].tile);
                tit != w.tiles.end() && combined > 0.0f)
            {
                const float remaining = tit->second.resource_remaining[sites[first].target];
                taper = std::clamp(remaining / (deposit_taper_ticks * combined), 0.0f, 1.0f);
            }

            for (std::size_t i = first; i < last; ++i)
            {
                stack_draw& sd      = stack_by_building.at(sites[i].id);
                sd.combined_nominal = combined;
                sd.taper            = taper;
            }
        }
    }
    phase_stamp(4); // stacks+solve (passes 2-4)

    // ── BL-1309: this tick's Logistic Points — each nation's pool from its
    // sources, each producing building's claim and grant (logistic_points.hpp).
    //
    // BL-1445 (Ben, 2026-10-28): MOVEMENT TAKES NO LOGISTIC POINTS - a march is paid in
    // days. What a unit costs is its SUPPLY: since BL-1843 a bill (below), billed before
    // every producer (NR-917 kept), and the share it paid is what the one decay rule reads
    // (`run_nation_garrison_upkeep`, through `lp_tick::supply_share`).
    //
    // BL-1463 (MILITARY.md § Recruits): FIRST the bases make the quarter's recruits from
    // their provinces' people; then every land unit below its establishment plans its
    // refill from its pool, and the plan's recruits join its supply bill, on the same
    // haul; after the bill each receives its plan at the share it paid (0 past its roads).
    report.recruitment = run_recruitment(w, reg);
    const std::vector<recruit_refill> refill_plan = plan_recruit_refills(w, reg, tick_routes().get()); // BL-1843: on the bill's routes
    const std::vector<wing_refill> wing_plan = plan_wing_refills(w, reg); // Ben, 2026-10-31
    // BL-1843 (LP cost model; LOGISTICS.md § A unit pays its haul from the nearest road):
    // the pool no longer serves a unit. Its supplies pay a BILL - quantity x haul weight,
    // hauled from the market centre by road to the nearest road of its nation's network
    // (within 6 tiles), then off-road to it - out of its nation's treasury, ascending unit
    // id, BEFORE the production bill reserves its room (units claim first, NR-917 kept).
    // An unpaid share is a shortage (`lp_supply_row::share_permille`).
    report.logistic_points = resolve_logistic_points(w);
    {
        // BL-1843 fix round: the tick's routes (the network the gate funded the production
        // bills on), shared with the production bill below.
        lp_route_cache& unit_routes = *tick_routes();
        bill_unit_supplies(w, reg, collect_supply_claims(w, reg, refill_plan, wing_plan), unit_routes,
                           report.logistic_points, /*charge=*/true);
        // NR-1370: what the gate held for the units and they did not pay is released.
        for (auto& [nid, led] : w.state_ledger)
        {
            (void)nid;
            led.committed            = std::max(0.0f, led.committed - led.unit_supply_reserved);
            led.unit_supply_reserved = 0.0f;
        }
    }
    report.recruits_refilled = apply_recruit_refills(w, refill_plan, report.logistic_points, &report.refit);
    report.air_recruits_refilled = apply_wing_refills(w, reg, wing_plan, report.logistic_points);

    // ── BL-1843 (LP cost model; LOGISTICS.md § Logistic Points, Ben 2026-12-06): THE BILL
    // REPLACES THE POOL AS PRODUCTION'S GATE. The resolve above still runs - a unit's supply
    // still draws its nation's pool (the army lane's to move) - but no producer is rationed
    // by it any more. Each producing building instead owes a bill in credits for its
    // production cargo (recipe outputs to its market centre, recipe inputs from it; upkeep
    // goods and construction materials never pay), sized here at its run at this tick's
    // labour, in ascending building id.
    //
    // THE FUNDING GATE ALREADY FUNDED IT (BL-1843 fix round; FINANCE.md, the funding gate):
    // `plan_state_funding` bound each producer at its running cost PLUS its bill at a full
    // labour grant, so the building that reaches here was funded with its bill and runs -
    // BL-1482's earners at an empty treasury included. `lp_reserved` holds what the gate
    // committed for each bill. A bill above its reservation (a route that moved since the
    // gate) must fit the purse's uncommitted room, else the building idles UNPAID. A
    // building with no haul route idles (NO_ROUTE), one whose bill is not a finite number
    // idles (BAD_BILL) - and an idled building's reservation is released at once. A
    // building whose haul weighs nothing, or whose market has no centre (nothing to haul
    // to), owes 0 and runs, route or none. After production the bill is CHARGED on what
    // ran (`lp_bill_charge` below), a sink.
    //
    // The reading lands on the pool's own rows (`lp_tick::buildings`), already on the save
    // path, so no new persistent field: `need` the bill (planned here; after the charge,
    // owed on what ran), `granted` what was charged, `coverage` 1 unless it idled for no
    // route, `fraction` 1 ran and 0 idled (`lp_bill_status_of` names the cause, and
    // `lp_bill_shortfall` what a charge fell short).
    struct lp_bill_plan
    {
        entity_id owner       = null_entity;
        float     planned     = 0.0f; ///< credits, at this tick's labour
        float     out_planned = 0.0f; ///< output units at that run (the charge's base)
    };
    std::map<entity_id, lp_bill_plan> lp_bill_plans; // ascending building id
    const auto commit_sum = [&w]() {
        float sum = 0.0f;
        for (const auto& [nid, led] : w.state_ledger) // std::map: ascending nation id
        {
            (void)nid;
            sum += led.committed;
        }
        return sum;
    };
    for (const auto& [bid, r] : lp_reserved) // std::map: ascending building id
    {
        (void)bid;
        report.lp_bill_reserved += r;
    }
    report.lp_bill_commit_before = commit_sum();
    const auto release_reserved = [&](entity_id bid, entity_id owner) {
        const auto rit = lp_reserved.find(bid);
        if (rit == lp_reserved.end())
            return 0.0f;
        const float r = rit->second;
        lp_reserved.erase(rit);
        if (const auto lit = w.state_ledger.find(owner); lit != w.state_ledger.end())
            lit->second.committed = std::max(0.0f, lit->second.committed - r);
        return r;
    };
    std::map<entity_id, entity_id> lp_owner_of; // building -> owner, ascending
    for (const entity_id corp : corp_ids)
        if (const std::vector<entity_id>* a = assets_of(w, corp))
            for (const entity_id bid : *a)
                lp_owner_of.emplace(bid, corp);
    {
        // The network the gate funded the bills on (THE TICK'S ROUTES): a road laid or a
        // cache dropped between the gate and here prices from the next tick.
        const std::shared_ptr<lp_route_cache> lp_routes = tick_routes();
        std::map<entity_id, float> room; // owner -> uncommitted room spent on bills over reservation
        std::vector<lp_building_row> rows;
        for (const auto& [bid, owner] : lp_owner_of)
        {
            const auto bit = w.buildings.find(bid);
            if (bit == w.buildings.end())
                continue;
            const building_component& b = bit->second;
            if (!lp_consumer(b))
                continue; // not producing this tick: nothing to haul
            const auto tit = w.tiles.find(b.tile);
            if (tit == w.tiles.end())
                continue;
            const float lab = labour_for(bid, owner, building_body(w, b)); // lp_ready is false: labour only
            float out_units = 0.0f;
            const float weight = lp_building_haul_weight(w, reg, b, owner, lab, &out_units);
            const bool rig = placement_rules::is_offshore_rig(tit->second.substrate, b.type, b.target_resource);
            const lp_haul_quote q =
                lp_quote_tile(w, *lp_routes, owner, market_for_tile(w, b.tile), b.tile, rig);
            const bool  hauls   = weight > 0.0f && !q.unanchored; // a 0 bill never idles for no route
            const float bill    = (hauls && q.reachable) ? lp_bill_for(q, weight) : 0.0f;
            const float reserve = [&] {
                const auto it = lp_reserved.find(bid);
                return (it != lp_reserved.end()) ? it->second : 0.0f;
            }();
            lp_building_row row;
            row.building = bid;
            row.owner    = owner;
            const auto tn = w.tile_to_nation.find(b.tile);
            row.nation   = (tn != w.tile_to_nation.end()) ? tn->second : null_entity;
            row.cls      = lp_class::state;
            row.granted  = 0.0f; // charged after production
            bool runs = true;
            if (hauls && !q.reachable)
            {
                runs         = false; // NO_ROUTE
                row.need     = 0.0f;
                row.coverage = 0.0f;
            }
            else if (!std::isfinite(bill))
            {
                runs         = false; // BAD_BILL: a reachable route priced at no finite number
                row.need     = 0.0f;
                row.coverage = 1.0f;
            }
            else
            {
                row.need     = bill;
                row.coverage = 1.0f;
                const float over = bill - reserve;
                if (over > 0.0f)
                {
                    auto rit = room.find(owner);
                    if (rit == room.end())
                        rit = room.emplace(owner, std::max(0.0f, purse_room_ungated_of(w, owner))).first;
                    if (over <= rit->second)
                        rit->second -= over;
                    else
                        runs = false; // UNPAID: the bill outgrew its reservation and the purse
                }
            }
            row.fraction = runs ? 1.0f : 0.0f;
            rows.push_back(row);
            if (runs)
                lp_bill_plans.emplace(bid, lp_bill_plan{owner, row.need, out_units});
            else
                (void)release_reserved(bid, owner); // an idled building releases its commitment
        }
        report.logistic_points.buildings = std::move(rows);
        report.logistic_points.fraction.clear();
        for (const lp_building_row& r : report.logistic_points.buildings)
            report.logistic_points.fraction[r.building] = r.fraction;
    }
    lp_ready = true;

    // ── Pass 5 pre-pass, BL-1209 (MARKETS.md § Price resolution, "A short shelf
    // is shared pro-rata", Ben 2026-10-07): every processor's draw on its shelf,
    // listed in pass 5's own visit order BEFORE anything is drawn, so a short
    // shelf is shared in the same share of each want rather than emptied by the
    // lowest ids. The claim is what run_processing would take off the shelf at a
    // full run: its whole need (BL-1265 — no pool covers any of it), on goods
    // the ceiling admits. Nothing here writes the
    // world; with no shelf contended, nothing is reserved and pass 5 is unchanged.
    // `plan_short_shelves` (economy_system.hpp) gives each draw on a contended
    // shelf a FLOOR; the draw takes its need from what the shelf holds beyond the
    // floors of the draws after it; pass 5b below tops up the draws left short.
    // PRODUCTION.md § Extraction methods (BL-1867): a site on a method draws its inputs off
    // the same shelves, so its claim joins this list - listed ahead of the processors,
    // because what it got sets its stack's taper before anything digs (Pass 4d). The floors
    // hold back every processor's equal share that has one; Pass 5b tops a short site up
    // after the processors.
    struct method_site
    {
        entity_id     owner   = null_entity;
        entity_id     market  = null_entity;
        const recipe* method  = nullptr;
        float         root    = 0.0f; // the hand rate this tick, before any taper
        float         taper   = 1.0f; // the stack's taper at the method's full yield
        std::size_t   claim   = static_cast<std::size_t>(-1); // its claimant row
        float         fill    = 0.0f;
        float         scalar  = 1.0f;
        float         units   = 0.0f; // the units of output its drawn inputs were for
        float         bill    = 0.0f; // what those inputs cost
        std::size_t   row     = static_cast<std::size_t>(-1); // its report row
        building_report wants;        // what it bid (wanted / suppressed), for its report row
    };
    std::map<entity_id, method_site> method_sites; // ascending building id
    std::vector<entity_id>           method_order; // visit order
    std::vector<shelf_claimant> claimants;
    shelf_ration_plan proc_plan;
    std::unordered_map<entity_id, std::size_t> proc_claimant; // building -> claimant row
    std::vector<proc_shelf_turn> proc_turns;
    std::vector<std::size_t> proc_report_row;
    {
        const float res_mult = reg.price_band().reservation_mult;
        for (const entity_id corp : corp_ids)
            for (const entity_id building_id : *assets_of(w, corp))
            {
                const auto bit = w.buildings.find(building_id);
                if (bit == w.buildings.end())
                    continue;
                const building_component& b = bit->second;
                if (b.type != building_type::extraction_site || b.recipe == no_recipe
                    || b.decommissioned || b.ticks_remaining > 0 || b.state_idle)
                    continue;
                const recipe*   m    = reg.extraction_method(b.recipe);
                const entity_id body = building_body(w, b);
                const entity_id mkt  = market_for_tile(w, b.tile);
                const auto      tit  = w.tiles.find(b.tile);
                if (m == nullptr || body == null_entity || mkt == null_entity || tit == w.tiles.end())
                    continue;
                const auto  sit  = stack_by_building.find(building_id);
                const int   rank = (sit != stack_by_building.end()) ? sit->second.rank : 1;
                const float root = extraction_nominal(w, reg, b, labour_for(building_id, corp, body), corp)
                                 * placement_rules::stack_output_scalar(rank);
                if (!(root > 0.0f))
                    continue;
                method_site ms;
                ms.owner  = corp;
                ms.market = mkt;
                ms.method = m;
                ms.root   = root;
                if (!placement_rules::is_depositless_site(w, b.tile, b.target_resource))
                {
                    // A deposit too nearly spent for the method's rate asks for nothing and
                    // is dug by hand to its end.
                    const float all = (sit != stack_by_building.end()) ? sit->second.combined_nominal : root;
                    const float remaining =
                        tit->second.resource_remaining[static_cast<std::size_t>(b.target_resource)];
                    ms.taper = std::clamp(remaining / (deposit_taper_ticks * all * m->output_multiplier),
                                          0.0f, 1.0f);
                    if (ms.taper < deposit_min_taper)
                        ms.taper = 0.0f;
                }
                const market_component& mc = w.markets.at(mkt);
                shelf_claimant c;
                c.building = building_id;
                c.market   = mkt;
                for (std::size_t r = 0; r < resource_count; ++r)
                {
                    const float need = extraction_method_need(*m, r, root * ms.taper);
                    if (!(need > 0.0f))
                        continue;
                    c.need[r]  = need;
                    c.gates[r] = !shelf_imports(w, reg, mc, r); // an empty shelf imports: it gates nothing
                    // The bid, as a processor's input bids: on the price where the fair-price
                    // ceiling admits it, else to the haulers alone.
                    if (shelf_admits(mc, r, res_mult, /*off_buys=*/true))
                    {
                        c.claim[r]         = need;
                        ms.wants.wanted[r] = need;
                    }
                    else
                        ms.wants.suppressed[r] = need;
                }
                // A row even where the ceiling silenced every bid: an empty shelf still imports.
                if (ms.taper > 0.0f)
                {
                    ms.claim = claimants.size();
                    claimants.push_back(c);
                }
                method_order.push_back(building_id);
                method_sites.emplace(building_id, std::move(ms));
            }
        for (const entity_id corp : corp_ids)
        {
            for (const entity_id building_id : *assets_of(w, corp))
            {
                const auto bit = w.buildings.find(building_id);
                if (bit == w.buildings.end())
                    continue;
                const building_component& b = bit->second;
                if (b.decommissioned || b.ticks_remaining > 0 || b.state_idle
                    || b.type != building_type::processing_facility)
                    continue;
                const entity_id body = building_body(w, b);
                const recipe* rcp = reg.get_recipe(b.recipe);
                const entity_id market_id = market_for_tile(w, b.tile);
                if (body == null_entity || rcp == nullptr || market_id == null_entity)
                    continue;
                const float batches_full =
                    processing_batches_full(reg, b, labour_for(building_id, corp, body));
                if (!(batches_full > 0.0f))
                    continue;
                const market_component& mc = w.markets.at(market_id);
                shelf_claimant c;
                c.building  = building_id;
                c.market    = market_id;
                c.threshold = reg.t_idle();
                bool claims = false;
                for (std::size_t r = 0; r < resource_count; ++r)
                {
                    const float in = rcp->inputs[r];
                    if (in <= 0.0f)
                        continue;
                    const float need = in * batches_full;
                    c.need[r]  = need;
                    c.gates[r] = true;
                    if (need > 0.0f && shelf_admits(mc, r, res_mult, /*off_buys=*/true))
                    {
                        c.claim[r] = need;
                        claims = true;
                    }
                }
                if (claims)
                    claimants.push_back(c);
            }
        }
        proc_plan = plan_short_shelves(w, claimants);
        if (proc_plan.any)
        {
            proc_turns.resize(claimants.size());
            proc_report_row.assign(claimants.size(), static_cast<std::size_t>(-1));
            for (std::size_t i = 0; i < claimants.size(); ++i)
            {
                if (!proc_plan.contends[i])
                    continue;
                proc_claimant.emplace(claimants[i].building, i);
                proc_turns[i].reserved_after = &proc_plan.reserved_after[i];
            }
        }
    }

    // ── Pass 4c: POWER IS AN INPUT (PRODUCTION.md § Power is an input, Ben
    // 2026-12-11). Every powered building's full-run want is bid on its own market,
    // as input demand, and its grid fills it: in full where the grid's shelves cover
    // every bid on it, pro rata where they do not, so no building's id decides who
    // goes short (LOGISTICS.md § 3a). The fill is the building's power coverage in
    // production below; what it then ran on is drawn off the shelves in Pass 5c.
    // Production lands its output only at the clear, so the shelves this reads are
    // the ones Pass 5c draws. std::map / ascending ids: no hash order reaches a sum.
    struct power_draw
    {
        entity_id     owner  = null_entity;
        entity_id     market = null_entity;
        std::uint32_t grid   = 0;     // 0: no wire, or priced out: nothing to fill
        float         need   = 0.0f;  // the full-run want
        float         fill   = 0.0f;  // the share of it the grid covers
        std::size_t   row    = static_cast<std::size_t>(-1); // its report row
    };
    constexpr std::size_t power_r = static_cast<std::size_t>(resource_type::power);
    std::map<entity_id, power_draw>                  power_draws;
    std::map<std::uint32_t, std::vector<entity_id>>  power_shelves; // grid -> markets, ascending
    std::map<std::uint32_t, float>                   power_held;    // grid -> shelf stock
    {
        const float pres_mult = reg.price_band().reservation_mult;
        std::map<std::uint32_t, float> asked;
        for (const entity_id corp : corp_ids)
            for (const entity_id building_id : *assets_of(w, corp))
            {
                const auto bit = w.buildings.find(building_id);
                if (bit == w.buildings.end())
                    continue;
                const building_component& b = bit->second;
                if (b.decommissioned || b.state_idle || b.ticks_remaining > 0)
                    continue;
                const entity_id body = building_body(w, b);
                if (body == null_entity)
                    continue;
                const float need = building_power_need(reg, b, labour_for(building_id, corp, body));
                if (!(need > 0.0f))
                    continue;
                power_draw d;
                d.owner  = corp;
                d.market = market_for_tile(w, b.tile);
                d.need   = need;
                // The bid, as any input's: only where the fair-price ceiling admits it.
                if (d.market != null_entity
                    && shelf_admits(w.markets.at(d.market), power_r, pres_mult, /*off_buys=*/true))
                {
                    report.wants[std::make_pair(corp, d.market)][power_r] += need;
                    if (b.type == building_type::processing_facility)
                        report.processor_wants[std::make_pair(corp, d.market)][power_r] += need;
                    d.grid = tile_power_grid(w, b.tile);
                    if (d.grid != 0)
                        asked[d.grid] += need;
                }
                power_draws.emplace(building_id, d);
            }
        if (!asked.empty())
        {
            std::vector<entity_id> mids;
            mids.reserve(w.markets.size());
            for (const auto& [mid, mc] : w.markets)
            {
                (void)mc;
                mids.push_back(mid);
            }
            std::sort(mids.begin(), mids.end());
            for (const entity_id mid : mids)
            {
                const market_component& mc = w.markets.at(mid);
                if (mc.centre_tile == null_entity)
                    continue;
                const std::uint32_t g = tile_power_grid(w, mc.centre_tile);
                if (g == 0 || asked.count(g) == 0)
                    continue;
                power_shelves[g].push_back(mid);
                power_held[g] += std::max(0.0f, mc.inventory[power_r]);
            }
        }
        for (auto& [bid, d] : power_draws)
        {
            if (d.grid == 0)
                continue;
            const float a = asked[d.grid];
            const auto  hit = power_held.find(d.grid);
            const float h = (hit != power_held.end()) ? hit->second : 0.0f;
            d.fill = (h >= a) ? 1.0f : ((a > 0.0f) ? h / a : 0.0f);
        }
    }
    // A building's power coverage: 1 where it draws none.
    const auto power_fill_of = [&](entity_id bid) -> float {
        const auto it = power_draws.find(bid);
        return (it != power_draws.end()) ? it->second.fill : 1.0f;
    };

    // PRODUCTION.md § Power is an input: a site's power coverage under the two thresholds.
    const auto power_run_of = [&](entity_id bid) -> float {
        const float fill = power_fill_of(bid);
        return (fill >= reg.t_full()) ? 1.0f : ((fill >= reg.t_idle()) ? fill : 0.0f);
    };

    // ── Pass 4d: METHOD INPUTS (PRODUCTION.md § Extraction methods, BL-1867). Each site on
    // a method posts its full-run want as any input's, then draws what its shelf offers it,
    // up to what the power it has lets it run. The share it got (its scarcest input) buys
    // that share of the method's extra yield; with none it digs at the hand rate. An input
    // whose shelf is empty imports, as a processor's does (MARKETS.md § An empty shelf
    // imports), so only a shelf holding too little runs a site short. Then every stack
    // holding such a site re-sizes its shared taper on what its members will really dig, so a
    // method drains the deposit as fast as it yields. A world with no site on a method does nothing here.
    for (const entity_id bid : method_order)
    {
        method_site& ms = method_sites.at(bid);
        const std::pair<entity_id, entity_id> key{ms.owner, ms.market};
        auto& want_row = report.wants[key];
        auto& proc_row = report.processor_wants[key];
        bool  silenced = false;
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            want_row[r] += ms.wants.wanted[r];
            proc_row[r] += ms.wants.wanted[r] + ms.wants.suppressed[r];
            silenced = silenced || ms.wants.suppressed[r] > 0.0f;
        }
        if (silenced)
        {
            auto& hw = report.hauler_wants[key];
            for (std::size_t r = 0; r < resource_count; ++r)
                hw[r] += ms.wants.suppressed[r];
        }
        const float ran = power_run_of(bid);
        if (ms.claim == static_cast<std::size_t>(-1) || !(ran > 0.0f))
            continue;
        market_component&     mc = w.markets.at(ms.market);
        const shelf_claimant& c  = claimants[ms.claim];
        float fill    = 1.0f;
        float binding = std::numeric_limits<float>::infinity();
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            if (!(c.need[r] > 0.0f) || !c.gates[r])
                continue;
            const float held  = proc_plan.any ? proc_plan.reserved_after[ms.claim][r] : 0.0f;
            const float offer = c.claim[r] > 0.0f ? std::max(0.0f, mc.inventory[r] - held) : 0.0f;
            const float cov   = offer / (c.need[r] * ran);
            if (cov < binding)
            {
                binding                 = cov;
                ms.wants.limiting_input = static_cast<resource_type>(r);
            }
            fill = std::min(fill, cov);
        }
        if (!(fill > 0.0f))
            continue;
        ms.fill   = fill;
        ms.units  = ms.root * ms.taper * ms.method->output_multiplier * ran * fill;
        ms.scalar = extraction_method_scalar(*ms.method, fill);
        auto& bought = report.purchases[key];
        for (std::size_t r = 0; r < resource_count; ++r)
            if (c.need[r] > 0.0f && !c.gates[r])
            {
                const float got = c.need[r] * ran * fill * k_import_quantity_mult;
                report.imports[key][r] += got;
                ms.bill += got * import_price(mc, r, reg.price_band().import_mult, reg.price_band().ceil_mult);
            }
            else if (c.need[r] > 0.0f)
            {
                const float take = std::min(std::max(0.0f, mc.inventory[r]), c.need[r] * ran * fill);
                mc.inventory[r]  = std::max(0.0f, mc.inventory[r] - take);
                bought[r] += take;
                ms.bill += take * posted_price(mc, r);
            }
    }
    if (!method_sites.empty())
        for (const auto& [first, last] : stack_runs)
        {
            float extra = 0.0f;
            for (std::size_t i = first; i < last; ++i)
                if (const auto it = method_sites.find(sites[i].id); it != method_sites.end())
                    extra += it->second.root * (it->second.scalar - 1.0f);
            const auto tit = w.tiles.find(sites[first].tile);
            if (!(extra > 0.0f) || tit == w.tiles.end())
                continue;
            const float combined  = stack_by_building.at(sites[first].id).combined_nominal + extra;
            const float remaining = tit->second.resource_remaining[sites[first].target];
            for (std::size_t i = first; i < last; ++i)
            {
                stack_draw& sd      = stack_by_building.at(sites[i].id);
                sd.combined_nominal = combined;
                sd.taper            = std::clamp(remaining / (deposit_taper_ticks * combined), 0.0f, 1.0f);
            }
        }

    // ── Pass 5: production.
    for (const entity_id corp : corp_ids)
    {
        for (const entity_id building_id : *assets_of(w, corp))
        {
            const auto bit = w.buildings.find(building_id);
            if (bit == w.buildings.end())
                continue;
            building_component& b = bit->second;
            const entity_id body = building_body(w, b);

            // Decommissioned buildings produce nothing — skip production entirely.
            if (b.decommissioned)
                continue;
            // BL-1296: nor does a state building its treasury could not fund.
            if (b.state_idle)
                continue;
            // Still under construction — no production yet (playtest patch, 2026-07-06).
            if (b.ticks_remaining > 0)
                continue;
            // BL-1772 (MILITARY.md § Occupation; Ben, 2026-11-28): a building on taken ground
            // is the occupier's and produces for it, as any of its own does.

            switch (b.type)
            {
                case building_type::extraction_site:
                {
                    // No entry means this site is not stacked with anything — the
                    // common case — and run_extraction tapers it against its own
                    // nominal, which is what a stack of one shares anyway (BL-347).
                    const auto ms  = method_sites.find(building_id);
                    const auto sit = stack_by_building.find(building_id);
                    const stack_draw* stack =
                        (sit != stack_by_building.end()) ? &sit->second : nullptr;
                    // PRODUCTION.md § Power is an input: a site's only input is power,
                    // so its fill is its coverage under the same two thresholds.
                    const float power_run = power_run_of(building_id);
                    if (const auto pd = power_draws.find(building_id); pd != power_draws.end())
                        pd->second.row = report.buildings.size();
                    report.buildings.push_back(
                        run_extraction(w, reg, corp, building_id, b,
                                       labour_for(building_id, corp, body), stack, power_run,
                                       ms != method_sites.end() ? ms->second.scalar : 1.0f));
                    if (ms != method_sites.end())
                    {
                        building_report& row = report.buildings.back();
                        ms->second.row       = report.buildings.size() - 1;
                        row.method_fill      = ms->second.fill;
                        row.method_scalar    = ms->second.scalar;
                        row.method_units     = ms->second.units;
                        row.method_bill      = ms->second.bill;
                        row.wanted           = ms->second.wants.wanted;
                        row.suppressed       = ms->second.wants.suppressed;
                        if (ms->second.fill < 1.0f && ms->second.claim != static_cast<std::size_t>(-1))
                        {
                            row.has_limiting   = true;
                            row.limiting_input = ms->second.wants.limiting_input;
                        }
                    }
                    if (power_run < 1.0f && !report.buildings.back().active)
                    {
                        report.buildings.back().has_limiting   = true;
                        report.buildings.back().limiting_input = resource_type::power;
                    }
                    break;
                }
                case building_type::processing_facility:
                {
                    // BL-130: the building's own catchment market (not just "any
                    // market on the body" — a multi-market body, BL-096/BL-263,
                    // must draw its own centre's stock, not a sibling market's).
                    const entity_id market_id = market_for_tile(w, b.tile);
                    // BL-613/BL-614: the building's own grant — ordinary pool
                    // cleared by wage, qualified constraint folded in.
                    // BL-1209: its turn at a contended shelf (floors reserved for
                    // the draws after it).
                    const auto pc = proc_claimant.find(building_id);
                    proc_shelf_turn* turn = nullptr;
                    if (pc != proc_claimant.end())
                    {
                        turn = &proc_turns[pc->second];
                        proc_report_row[pc->second] = report.buildings.size();
                    }
                    if (const auto pd = power_draws.find(building_id); pd != power_draws.end())
                        pd->second.row = report.buildings.size();
                    report.buildings.push_back(
                        run_processing(w, reg, corp, building_id, b, market_id,
                                       labour_for(building_id, corp, body),
                                       report, turn, power_fill_of(building_id)));
                    break;
                }
                default:
                    break; // ports and none take no production action in L3
            }
        }
    }

    // ── Pass 5b, BL-1209: THE TOP-UP. Every draw on a contended shelf has had
    // its turn; one left short now runs what its pool and the shelves still
    // hold, in visit order, sweeping again while any sweep draws more (a top-up
    // can feed a later plant's pool; stock only leaves the shelves, so this
    // ends). Then the audit: no draw may still be able to run more.
    if (proc_plan.any)
    {
        shelf_phase_audit& audit = report.shelf_audit[1];
        // A SITE'S SECOND TURN (BL-1867): what its shelf still holds buys more of the method's
        // yield, so no stock is stranded. Only a shelf that OPENED empty imports: one that
        // held too little scales the site back (PRODUCTION.md § Extraction methods), and the
        // forecasts read it so. The site has dug, so the extra comes off the reserve now at
        // the full rate: a deposit inside its last taper band digs as its first turn left it,
        // because more yield there would also re-size the taper the whole stack dug at.
        const auto top_up_method = [&](entity_id bid, method_site& ms) -> bool {
            if (ms.claim == static_cast<std::size_t>(-1) || ms.row == static_cast<std::size_t>(-1)
                || !(ms.fill < 1.0f) || ms.taper < 1.0f)
                return false;
            building_report& row = report.buildings[ms.row];
            const float      ran = power_run_of(bid);
            if (!row.active || !(row.output_quantity > 0.0f) || !(ran > 0.0f))
                return false;
            market_component&     mc = w.markets.at(ms.market);
            const shelf_claimant& c  = claimants[ms.claim];
            const float res_mult     = reg.price_band().reservation_mult;
            float more = 1.0f - ms.fill;
            for (std::size_t r = 0; r < resource_count; ++r)
            {
                if (!(c.need[r] > 0.0f) || !c.gates[r])
                    continue;
                const float held = shelf_admits(mc, r, res_mult, /*off_buys=*/true)
                                 ? std::max(0.0f, mc.inventory[r]) : 0.0f;
                more = std::min(more, held / (c.need[r] * ran));
            }
            if (!(more > 1e-5f))
                return false;
            const building_component& b = w.buildings.at(bid);
            const float scalar = extraction_method_scalar(*ms.method, ms.fill + more);
            float extra = row.output_quantity * (scalar / ms.scalar - 1.0f);
            if (!placement_rules::is_depositless_site(w, b.tile, b.target_resource))
            {
                float& remaining =
                    w.tiles.at(b.tile).resource_remaining[static_cast<std::size_t>(b.target_resource)];
                if (!(extra > 0.0f) || !(remaining >= extra))
                    return false; // the reserve is spent: nothing to buy inputs for
                remaining -= extra;
            }
            const std::pair<entity_id, entity_id> key{ms.owner, ms.market};
            for (std::size_t r = 0; r < resource_count; ++r)
            {
                if (!(c.need[r] > 0.0f))
                    continue;
                const float need = c.need[r] * ran * more;
                if (!c.gates[r])
                {
                    report.imports[key][r] += need * k_import_quantity_mult;
                    ms.bill += need * k_import_quantity_mult
                             * import_price(mc, r, reg.price_band().import_mult, reg.price_band().ceil_mult);
                    continue;
                }
                const float take = std::min(std::max(0.0f, mc.inventory[r]), need);
                mc.inventory[r]  = std::max(0.0f, mc.inventory[r] - take);
                report.purchases[key][r] += take;
                ms.bill += take * posted_price(mc, r);
            }
            w.land_goods(ms.owner, ms.market, static_cast<std::size_t>(b.target_resource), extra);
            ms.fill += more;
            ms.units += ms.root * ms.taper * ms.method->output_multiplier * ran * more;
            ms.scalar = scalar;
            row.output_quantity += extra;
            row.method_fill   = ms.fill;
            row.method_scalar = ms.scalar;
            row.method_units  = ms.units;
            row.method_bill   = ms.bill;
            if (!(ms.fill < 1.0f - 1e-5f))
                row.has_limiting = false;
            return true;
        };
        auto top_up_all = [&]() {
            int n = 0;
            for (std::size_t i = 0; i < claimants.size(); ++i)
            {
                if (proc_report_row[i] == static_cast<std::size_t>(-1))
                    continue;
                building_report& rep = report.buildings[proc_report_row[i]];
                const building_component& b = w.buildings.at(claimants[i].building);
                const entity_id body = building_body(w, b);
                if (top_up_processing(w, reg, rep.corp, b, claimants[i].market,
                                      labour_for(claimants[i].building, rep.corp, body),
                                      report, rep, &proc_turns[i],
                                      power_fill_of(claimants[i].building)))
                    ++n;
            }
            for (const entity_id bid : method_order)
                n += top_up_method(bid, method_sites.at(bid)) ? 1 : 0;
            return n;
        };
        for (int sweep = 0; sweep < 8; ++sweep)
        {
            const int n = top_up_all();
            audit.topups += n;
            if (n == 0)
                break;
        }
        for (std::size_t i = 0; i < claimants.size(); ++i)
        {
            if (proc_report_row[i] == static_cast<std::size_t>(-1))
                continue;
            ++audit.claimants;
            const float run = report.buildings[proc_report_row[i]].run;
            for (std::size_t r = 0; r < resource_count; ++r)
                if (proc_plan.on_contended[i][r])
                    report.shelf_rations.push_back({claimants[i].market, claimants[i].building,
                                                    static_cast<std::uint16_t>(r), 'p',
                                                    proc_plan.hopeless[i] != 0, claimants[i].claim[r],
                                                    proc_plan.floor[i][r], proc_turns[i].access[r],
                                                    proc_turns[i].drawn[r], run});
        }
    }

    // ── Pass 5c (PRODUCTION.md § Power is an input): the power each building ran on —
    // its want at the run it reached, never past its fill (a fill over t_full runs
    // full; that rounding is not drawn twice) — taken off its grid's shelves in
    // proportion to what each held, and billed to the buyer's own market at its
    // posted price, where the bid was placed.
    if (!power_draws.empty())
    {
        std::map<std::uint32_t, float> used_on;
        for (auto& [bid, d] : power_draws)
        {
            float used = 0.0f;
            if (d.row < report.buildings.size())
            {
                building_report& rr = report.buildings[d.row];
                const float ran = (rr.type == building_type::processing_facility)
                                ? rr.run
                                : (rr.active ? ((d.fill >= reg.t_full()) ? 1.0f : d.fill) : 0.0f);
                if (d.grid != 0)
                    used = d.need * std::min(ran, d.fill);
                rr.power_need  = d.need;
                rr.power_fill  = d.fill;
                rr.power_drawn = used;
            }
            if (used > 0.0f)
            {
                used_on[d.grid] += used;
                report.purchases[std::make_pair(d.owner, d.market)][power_r] += used;
            }
        }
        for (const auto& [g, u] : used_on)
        {
            const float h = power_held[g];
            if (!(u > 0.0f) || !(h > 0.0f))
                continue;
            const float take = std::min(1.0f, u / h);
            for (const entity_id mid : power_shelves[g])
            {
                float& inv = w.markets.at(mid).inventory[power_r];
                if (inv > 0.0f)
                    inv = std::max(0.0f, inv - inv * take);
            }
        }
    }

    // BL-1209: the invariant, audited on the real pools and shelves over EVERY
    // processor (contended shelves and not), independent of the top-up.
    {
        std::set<std::pair<entity_id, std::size_t>> contended;
        if (proc_plan.any)
            for (std::size_t i = 0; i < claimants.size(); ++i)
                for (std::size_t r = 0; r < resource_count; ++r)
                    if (proc_plan.on_contended[i][r])
                        contended.insert({claimants[i].market, r});
        audit_processing_shelves(w, reg, report, contended, labour_for, report.shelf_audit[1]);
    }

    // Index the report rows once (BL-360): estimate_building_profit resolves its
    // row through building_row rather than scanning `buildings` per call.
    report.building_row.reserve(report.buildings.size());
    for (std::size_t i = 0; i < report.buildings.size(); ++i)
        report.building_row.emplace(report.buildings[i].building, i);

    // BL-1843: CHARGE THE BILL on what ran - the planned bill x the share of its planned
    // output the building made (inputs move in proportion to outputs within a recipe), in
    // ascending building id, out of the owner's purse. A sink: paid to nobody.
    // BL-1843 fix round: what the funding gate RESERVED for the bill is charged in full and
    // its commitment released (the gate funded it - an earner at an empty treasury may take
    // the treasury briefly below zero, FINANCE.md, never clamped); only a part above the
    // reservation is clamped to the purse's uncommitted room. The row then reads the bill
    // OWED on what ran (`need`) against what was paid (`granted`): a clamp is a recorded
    // shortfall (`lp_bill_shortfall`), never a silent one.
    for (lp_building_row& row : report.logistic_points.buildings)
    {
        const auto pit = lp_bill_plans.find(row.building);
        if (pit == lp_bill_plans.end())
            continue;
        const entity_id owner = pit->second.owner;
        const float reserve = release_reserved(row.building, owner);
        const auto rit = report.building_row.find(row.building);
        const float made  = (rit != report.building_row.end()) ? report.buildings[rit->second].output_quantity : 0.0f;
        const float share = (pit->second.out_planned > 0.0f)
                                ? std::clamp(made / pit->second.out_planned, 0.0f, 1.0f)
                                : 0.0f;
        const float owed = pit->second.planned * share;
        row.need = owed;
        float paid = 0.0f;
        if (float* purse = purse_of(w, owner); purse != nullptr && owed > 0.0f)
        {
            const float from_reserve = std::min(owed, reserve);
            *purse -= from_reserve;
            const float above = std::min(owed - from_reserve, std::max(0.0f, purse_room_ungated_of(w, owner)));
            if (above > 0.0f)
                *purse -= above;
            paid = from_reserve + above;
        }
        row.granted = paid;
        if (paid > 0.0f) // rule 6, "Surfaced": the bill is a line of the state ledger
            w.state_ledger[owner].haul += paid;
    }
    // Every reservation left (a building the bill pass never saw run) is released.
    for (auto it = lp_reserved.begin(); it != lp_reserved.end();)
    {
        const entity_id bid = it->first;
        ++it;
        if (const auto oit = lp_owner_of.find(bid); oit != lp_owner_of.end())
            (void)release_reserved(bid, oit->second);
        else
            lp_reserved.erase(bid);
    }
    report.lp_bill_commit_after = commit_sum();
    phase_stamp(5); // production (pass 5, the row index)

    // BL-1227 (AI_OPPONENT.md § 2B; DISCOVERY.md, Ben 2026-10-08: a running plant
    // and what it consumes are observable): what each RUNNING processor, or site on a method, drew
    // this pass is an unposted bid on its market. An idled plant produced
    // nothing and records nothing.
    for (const auto& [key, q] : running_consumer_draws(w, reg, report))
        if (const auto rmit = w.markets.find(key.first); rmit != w.markets.end())
            note_unposted_bid(rmit->second, key.second, q, w.current_econ_tick);


    // Population food demand (BL-190) is injected by inject_population_demand,
    // called from clear_markets AFTER its per-tick demand reset — injected here
    // it was erased by that reset the same tick and never reached price
    // resolution (2026-07-31 ordering fix; see market_clearing.cpp).

    // BL-048A: Body habitability aggregate — weighted mean of population-centre
    // tile habitability, where weight = population centre scale.
    {
        std::map<entity_id, std::pair<float, float>> hab_sum; // body → (weighted_sum, weight)
        // centre_ids (sorted above): float accumulation, fixed summation order.
        for (const entity_id cid : centre_ids)
        {
            const population_centre_component& pcc = w.population_centres.at(cid);
            if (pcc.razed)
                continue; // BL-624: no habitability weight from a razed centre.
            const auto tile_it = w.population_centre_tile.find(cid);
            if (tile_it == w.population_centre_tile.end())
                continue;
            const auto tc_it = w.tiles.find(tile_it->second);
            if (tc_it == w.tiles.end())
                continue;
            const float w_scale = static_cast<float>(std::max(1, pcc.scale));
            // BL-1601: a fed base's life support makes up its body's shortfall.
            hab_sum[tc_it->second.body].first  += offworld_base_habitability(w, cid, pcc.habitability) * w_scale;
            hab_sum[tc_it->second.body].second += w_scale;
        }
        for (const auto& [body, acc] : hab_sum)
            report.body_habitability[body] = (acc.second > 0.0f) ? acc.first / acc.second : 1.0f;

        // Apply habitability efficiency multiplier to effective_workforce via the
        // economy-report contention entries.  The curve lives in workforce.hpp
        // (BL-069) so the Population lens / Selection panel show exactly what the
        // simulation applies — full labour at/above 0.6, ramping to 0.5× at 0.
        for (auto& [key, contention] : report.workforce_contention)
        {
            const entity_id body = key.second;
            const auto hit = report.body_habitability.find(body);
            const float hab = (hit != report.body_habitability.end()) ? hit->second : 1.0f;
            contention *= workforce_efficiency(hab);
        }
        // BL-614: the per-building grants ride the same rescale, so the wages
        // apply_budget pays off them carry exactly the efficiency the pool
        // aggregate always carried. std::map walk — ascending building id.
        for (auto& [bid, grant] : report.building_labour)
        {
            const auto bit = w.buildings.find(bid);
            if (bit == w.buildings.end())
                continue;
            const entity_id body = building_body(w, bit->second);
            const auto hit = report.body_habitability.find(body);
            const float hab = (hit != report.body_habitability.end()) ? hit->second : 1.0f;
            grant *= workforce_efficiency(hab);
        }
    }

    // BL-048B / BL-078 / BL-616: Population growth, promotion and decline
    // (docs/economy/POPULATION.md § Growth, decline and razing). Each tick a
    // centre's conditions either hold — body habitability >= 0.5 AND the
    // household basket it bids met at >= growth_met_threshold at its own
    // market (BL-1163; population_met_ratio) — or fail. `growth_accumulator` counts the
    // CONSECUTIVE streak, positive while conditions hold, negative while they
    // fail; flipping direction resets it, and it rides the existing serialised
    // field (negative values round-trip — save_roundtrip R10), so BL-616 adds
    // no persistent state.
    //
    //  - GROWTH (POPULATION_GROWTH_RATE, Ben 2026-11-10, superseding the old
    //    every-10-ticks pop/25 step): each tick the heads move by a quarter of
    //    an annual RATE (centre_growth_from below) — base(q) falling with the
    //    owning nation's qualification, times (1 + bonus x upper-rung fill)
    //    while the staples and habitability floors hold, else -decline_rate —
    //    with the fractional thousands carried in `growth_carry`.
    //  - PROMOTION is no longer this pass's (Ben, 2026-11-25): a centre rises a
    //    tier only when its nation's Centre Works completes on its tile
    //    (construction.cpp complete_centre_works; POPULATION.md § Promotion is a
    //    build). The window below survives as the razed re-settle's base.
    //  - DECLINE: a failing tick sheds at the decline rate (above), and a
    //    population below its CURRENT tier's rung
    //    demotes one tier. Asymmetric by design: passive failure only shrinks
    //    — scale floors at 1, population floors at 1, the centre is NEVER
    //    destroyed, and its urban ground (BL-612) is never unstamped. Outright
    //    destruction is the deliberate raze_centre corp_verb (corp_command.cpp).
    //
    // The met-supply is read from last tick's cleared market (this step precedes
    // clear_markets in the tick), so it is deterministic and price-consistent.
    // Step sizes/windows are first-cut tuning constants, not commitments.
    constexpr int k_promotion_window_ticks = 150; ///< sustained ticks above the rung to promote (50 quarters as months, BL-1642).
    /// BL-624 (razed settlement tier): sustained-met ticks to RE-SETTLE a
    /// razed centre back to scale 1 with a village-rung seed population.
    /// HALF the promotion window, by design ("rebuilding there is cheap" —
    /// the urban ground and the entity already exist, so re-settling costs
    /// less patience than climbing a tier). First-cut constant, derived from
    /// the window rather than chosen fresh.
    constexpr int k_resettle_window_ticks  = k_promotion_window_ticks / 2;

    // BL-1163 (play villages decline): the met ratio is judged PER CENTRE, at
    // the centre's own market, over the household basket it bids there
    // (population_met_ratio, market_clearing.cpp) — no longer a body-wide sum
    // over every want (BL-357's aggregate). One market's shortage shrinks only
    // the centres that clear there. Memoised per market; std::map, so no hash
    // order reaches the result (each entry is a pure function of its market).
    // Review fix (household stack): the memo also carries whether the market
    // has a recorded household bid at all (population_met_ratio's `recorded`).
    // POPULATION_GROWTH_RATE (Ben, 2026-11-10): the fill splits into staples and
    // upper rungs (population_basket_fill), so the memo holds the split.
    std::map<entity_id, population_fill> market_met;

    // centre_ids (sorted above): per-centre integer arithmetic, but walk in
    // ascending id anyway so any future cross-centre coupling stays ordered.
    for (const entity_id cid : centre_ids)
    {
        population_centre_component& pcc = w.population_centres.at(cid);

        const auto tile_it = w.population_centre_tile.find(cid);
        if (tile_it == w.population_centre_tile.end())
            continue;
        const auto tc_it = w.tiles.find(tile_it->second);
        if (tc_it == w.tiles.end())
            continue;

        // The household fill at this centre's catchment market (BL-1163), the
        // owning nation's qualification and the body habitability this step's
        // report holds — gathered by read_centre_growth, the SAME function the
        // centre's card reads (review fix: one gatherer, so the card cannot
        // drift from the pass). A centre whose body has no market reads met.
        const centre_growth_reading gr = read_centre_growth(w, reg, cid, &report, &market_met);
        // Review fix (household stack): a market made since the last clear has
        // recorded no household bid, so its 1.0 is no reading at all. CARRY the
        // streak -- no growth, decline, promotion or re-settle step this tick --
        // rather than let one spurious met tick reset a decline streak. A centre
        // whose body has no market keeps reading met (centre_market null above).
        if (!gr.recorded)
            continue;

        // POPULATION_GROWTH_RATE: the floors are the staples (not the whole
        // basket) and habitability; the upper rungs only raise the rate.
        const bool conditions_met = gr.grows();

        // BL-624: a RAZED centre sits outside the ordinary ladder — nothing
        // to grow, shed or demote (the decline arm's max(1, ...) floor would
        // otherwise conjure a head from ash). The same conditions gate the
        // same streak accumulator; held met for k_resettle_window_ticks —
        // half the promotion window — the centre RE-SETTLES: razed cleared,
        // scale 1, the village-rung seed population (the same figure an
        // anchor founding starts at).
        if (pcc.razed)
        {
            if (conditions_met)
            {
                pcc.growth_accumulator = std::max(pcc.growth_accumulator, 0) + 1;
                if (pcc.growth_accumulator >= k_resettle_window_ticks)
                {
                    pcc.razed              = false;
                    pcc.scale              = 1;
                    pcc.population         = k_population_for_scale[0];
                    pcc.growth_accumulator = 0; // the ladder restarts settled
                    pcc.growth_carry       = 0.0f;
                }
            }
            else
            {
                pcc.growth_accumulator = std::min(pcc.growth_accumulator, 0) - 1;
            }
            continue;
        }

        // POPULATION_GROWTH_RATE (Ben, 2026-11-10; POPULATION.md § Growth,
        // decline and razing): heads move by a twelfth of the signed annual rate
        // EVERY tick, both ways, the fractional thousands carried in
        // `growth_carry` (kept in [0, 1) by the floor). Double arithmetic on one
        // centre's own fields: no cross-centre accumulation, so no order reaches
        // it. The population floors at 1 (passive failure never destroys).
        // Review fix: a centre ALREADY at 0 heads (drained by recruiting,
        // recruits.cpp take_heads) takes no rate step at all — a rate of
        // nothing is nothing, and the floor would conjure a head every tick.
        if (pcc.population > 0)
        {
            const double total = static_cast<double>(pcc.growth_carry)
                               + static_cast<double>(pcc.population)
                                     * static_cast<double>(gr.annual_rate)
                                     / static_cast<double>(k_econ_ticks_per_year);
            const double whole = std::floor(total);
            int   add   = static_cast<int>(whole);
            float carry = static_cast<float>(total - whole);
            // Review fix: a fraction just under 1 can ROUND to 1.0f in the
            // narrowing. That is a whole head: add it, and carry nothing.
            if (!(carry < 1.0f))
            {
                add  += 1;
                carry = 0.0f;
            }
            if (!(carry >= 0.0f))
                carry = 0.0f;
            pcc.population   = std::max(1, pcc.population + add);
            pcc.growth_carry = carry;
        }

        if (conditions_met)
        {
            // Extend (or restart) the positive streak. PROMOTION IS A BUILD (Ben,
            // 2026-11-25; POPULATION.md § Promotion is a build): a centre past the next
            // tier's headcount waits for its nation's Centre Works, never rising here.
            pcc.growth_accumulator = std::max(pcc.growth_accumulator, 0) + 1;
        }
        else
        {
            // Extend (or restart) the negative streak.
            pcc.growth_accumulator = std::min(pcc.growth_accumulator, 0) - 1;
            // DEMOTION: population below the CURRENT tier's rung. Floors at
            // scale 1 / population 1 — passive failure never destroys a centre
            // (BL-616's asymmetry), and its urban ground stays stamped.
            if (pcc.scale > 1
                && pcc.population < k_population_for_scale[pcc.scale - 1])
            {
                --pcc.scale;
            }
        }
    }
    phase_stamp(6); // growth (habitability, growth/decline)

    // BL-617: the migration pass (docs/economy/POPULATION.md § Migration) —
    // after growth/decline so a tick's flows act on this tick's populations,
    // before agency so a scorer reads post-migration state. The clearing-wage
    // signal is derived from what the BL-614 wage pass granted above.
    {
        std::map<std::pair<entity_id, entity_id>, float> clearing_wage;
        for (const auto& [key, acc] : wage_signal_acc)
            if (acc.second > 0.0f)
                clearing_wage[key] = acc.first / acc.second;
        run_population_migration(w, reg, clearing_wage);
    }
    phase_stamp(7); // migration

    // BL-079: scoped background-corp agency (SCOPED RULE EXCEPTION — narrow, local,
    // deterministic; recorded in .claude/rules/io-standing-rules.md on landing). After
    // production, each NON-player corp may make one small mechanical choice per
    // building: switch a processor stuck on a floored (near-worthless) output to a
    // recipe with a healthier one, else idle a building that has run at a loss for a
    // sustained streak. No relocation, planning, or global optimisation. Visits corps
    // (corp_ids, sorted above) and their assets in stored order for determinism;
    // composes with the deposit-depletion throttle already live in run_extraction.
    {
        constexpr int   loss_streak_to_idle = k_loss_streak_to_idle; // consecutive loss ticks before idling.
        constexpr float floored_frac        = 0.30f; // output within ~30% of the price floor reads as "floored".
        // BL-1206: the reach context the recipe rescue asks "is this input
        // obtainable here?" of — built on first use, shared by every corp this
        // tick, and reading this tick's production (corp_ai.cpp's `reach`, the
        // same construction): a snapshot taken at a fixed point of the sorted
        // corp walk, so it is replayable.
        std::unique_ptr<input_reach> rescue_reach_ctx;
        const auto rescue_reach = [&]() -> input_reach& {
            if (!rescue_reach_ctx)
            {
                rescue_reach_ctx = std::make_unique<input_reach>(make_input_reach(w, reg));
                rescue_reach_ctx->report = &report;
            }
            return *rescue_reach_ctx;
        };
        for (const entity_id owner : corp_ids)
        {
            // BL-1296 (AI_OPPONENT.md § 11, the 2026-10-11 grant): a rival
            // nation's buildings take the same reflexes a corporation's take.
            // BL-1401 (§ 11, Ben 2026-10-23): read off the NATION itself, not its
            // champion, so a minor's buildings take them too, and logged under
            // the nation (`corp` below is the acting owner). Never the player's
            // nation's — the player's economy is the player's.
            const entity_id corp = owner;
            const bool nation_owner = true; // BL-1407: every owner is a nation
            // Under `spectating` (BL-409) the session has no human seat, so the
            // strategic tier already acts for the seat's nation; its reflexes run
            // too, or what the scorer builds there is never idled however it loses.
            if (!spectating && w.nations.count(owner) != 0 && is_seated(w, owner)) // BL-1899: any seat
                continue; // the player's nation's buildings are the player's

            for (const entity_id bid : *assets_of(w, owner))
            {
                const auto bit = w.buildings.find(bid);
                if (bit == w.buildings.end())
                    continue;
                building_component& b = bit->second;
                if (b.ticks_remaining > 0 || b.decommissioned)
                    continue; // not operating
                if (b.state_idle)
                    continue; // BL-1296: unfunded this tick — nothing ran to judge
                // BL-1255: a railway station is never judged a loser: it earns
                // nothing by design (its value is the network's), and no grant
                // lets the AI build, idle or tear down rail (AI_OPPONENT.md § 11).
                if (b.type == building_type::railway_station)
                    continue;

                // (1) Recipe rescue: a processor whose current output is floored
                // switches to the recipe with the healthiest output, if better.
                if (b.type == building_type::processing_facility)
                {
                    const entity_id mid       = market_for_tile(w, b.tile);
                    const market_component* m = (mid != null_entity) ? &w.markets.at(mid) : nullptr;
                    auto output_ratio = [&](uint16_t recipe_id) -> float {
                        const recipe* rc = reg.get_recipe(recipe_id);
                        if (!rc || !m)
                            return 1.0f;
                        float worst = 1.0f; // lowest price/base over the recipe's outputs
                        for (std::size_t r = 0; r < resource_count; ++r)
                        {
                            if (rc->outputs[r] <= 0.0f)
                                continue;
                            const float base = m->base_price[r];
                            // BL-1217 D4 (AI_OPPONENT.md, "The reflex rescue
                            // reads an unpriced output as floored", Ben
                            // 2026-10-09): an output with no base price is no
                            // evidence of health. It reads as floored -- at
                            // zero, not at the band's floor_mult, so that no
                            // float rounding of a floored incumbent's price/base
                            // (which sits at ~floor_mult) can let a recipe the
                            // rescue cannot price beat it (strictly greater,
                            // below). An incumbent with an unpriced output reads
                            // as floored too (<= floored_frac), as ruled.
                            if (!(base > 0.0f))
                            {
                                worst = 0.0f;
                                continue;
                            }
                            worst = std::min(worst, m->price[r] / base);
                        }
                        return worst;
                    };
                    if (output_ratio(b.recipe) <= floored_frac)
                    {
                        const int n      = reg.play_recipe_count(building_type::processing_facility);
                        int   best_i     = -1;
                        float best_ratio = output_ratio(b.recipe);
                        // BL-1206 (seat day-1 profit): the rescue proposes only a
                        // recipe whose every input is OBTAINABLE here — AI_OPPONENT.md
                        // § Build only what runs: "a processor decision — build,
                        // recipe switch, resume — is taken only on inputs the
                        // building can obtain". The same test the scorer's switch
                        // asks (`recipe_inputs_obtainable`, input_reach.hpp), with
                        // the scorer's batches and pool. Ungated, the rescue chased
                        // the dearest output and moved own-fed refined-fuel plants
                        // onto steel with no coal in reach (seeds 40, 43) or onto
                        // food rations with no produce (seed 37) at settle tick 4,
                        // and the seat was handed a plant that never ran again.
                        // The incumbent is not gated (a floored plant whose own
                        // inputs are gone may still leave for one that runs). The
                        // run is judged at `judged_batches` (an unstaffed plant at
                        // its authored staffing, never a zero need), and its own
                        // output is never its own stock cover (input_reach.cpp
                        // § STOCK) — one rule for the reflex and the scorer.
                        const float sw_batches = judged_batches(reg, b);
                        // BL-1217 G1b R1 (AI_OPPONENT.md, "A recipe switch is
                        // judged on supply too", Ben 2026-10-09): the rescue's
                        // switch adds a draw the plant did not have, so it is
                        // judged by the SUPPLY clause alone, as a build is — the
                        // opening shelf no longer admits it (so no pool is read).
                        for (int i = 0; i < n; ++i)
                        {
                            const recipe& cand = reg.play_recipe_at(building_type::processing_facility, i);
                            const float ratio  = output_ratio(reg.recipe_id(cand.name));
                            // ONE BUILDING PER PRODUCT (Ben, 2026-11-11): the rescue
                            // takes only a VARIANT of the running method - never
                            // another building's method, never an upgrade for free.
                            // THE RESCUE IS THEREFORE INERT: it switches only on an
                            // output ratio STRICTLY greater than the incumbent's, and
                            // a variant makes the same product, so its ratio is equal
                            // and it never fires; a floored plant idles by its loss
                            // streak instead. The path is kept, not redesigned: what a
                            // failing plant should do is Ben's pending ruling (the
                            // BL-1641 report). PRODUCTION.md § One building per product.
                            if (ratio > best_ratio
                                && reg.method_step_between(b.recipe, reg.recipe_id(cand.name)) == method_step::variant
                                && recipe_unlocked(w, reg, corp, reg.recipe_id(cand.name)) // this writes b.recipe past the retool door
                                && recipe_runs_at_tile(w, cand, b.tile) // the body's air (Ben, 2026-10-09)
                                // BL-1399: a nation's building takes any recipe; the
                                // strategic-sector limit retired (Ben, 2026-10-23).
                                && recipe_inputs_supplied(w, reg, rescue_reach(), mid, cand,
                                                          sw_batches, bid))
                            {
                                best_ratio = ratio;
                                best_i     = i;
                            }
                        }
                        // BL-1296 fix round: a state plant's rescue retool adds
                        // its new inputs to this tick's bill — funded, or not taken.
                        if (best_i >= 0 && nation_owner)
                        {
                            building_component after = b;
                            after.recipe = reg.recipe_id(reg.play_recipe_at(building_type::processing_facility, best_i).name);
                            if (!state_commit_change(w, reg, owner, b, after))
                                best_i = -1;
                        }
                        if (best_i >= 0)
                        {
                            const recipe& chosen  = reg.play_recipe_at(building_type::processing_facility, best_i);
                            // One method per stack: the whole stack takes it.
                            if (const recipe* was = reg.get_recipe(b.recipe); was != nullptr)
                                for (const entity_id m : product_stack_members(w, reg, b.tile, was->group, bid))
                                {
                                    building_component& mb = w.buildings.at(m);
                                    mb.recipe              = reg.recipe_id(chosen.name);
                                    mb.active_recipe_index = static_cast<int>(mb.recipe);
                                    mb.loss_streak         = 0;
                                }
                            b.recipe              = reg.recipe_id(chosen.name);
                            b.active_recipe_index = best_i;
                            b.loss_streak         = 0; // give the new recipe a chance before idling
                            report.agency_events.push_back(
                                {corp, bid, agency_event::kind::recipe_switch, b.recipe});
                            log_reflex_agency(w, corp, building_body(w, b), "switched recipe (floored output)");
                            // The producer index no longer describes this plant:
                            // forget it so the next question sees the switch.
                            if (rescue_reach_ctx)
                                input_reach_invalidate(*rescue_reach_ctx);
                            continue;
                        }
                    }
                }

                // (2) Idle a persistent loser (composes with the depletion throttle:
                // an exhausted deposit drives extraction losses that end in an idle).
                // BL-1235: a plant the workforce dial set to zero is not losing —
                // its idle maintenance is the cost the dial chose to carry — so it
                // counts no streak, and the dial (not this reflex) decides when it
                // runs again (AI_OPPONENT.md, "A plant the dial idled is not losing").
                if (dial_idled(b))
                {
                    b.loss_streak = 0;
                    continue;
                }
                const building_profit bp = estimate_building_profit(w, reg, report, bid);
                if (bp.has_data && bp.net() < 0.0f)
                {
                    if (++b.loss_streak >= loss_streak_to_idle)
                    {
                        b.decommissioned = true;
                        // An idled building supplies nothing: forget the index
                        // the rescue reads (BL-1206 cold review). An idled port
                        // or hub also stops anchoring supply, so the node set and
                        // the haul memo are stale too: drop the whole context and
                        // let the next question rebuild it.
                        if (building_affects_logistics(b.type))
                            rescue_reach_ctx.reset();
                        else if (rescue_reach_ctx)
                            input_reach_invalidate(*rescue_reach_ctx);
                        // Hold the strategic tier off this building for the same
                        // span its own state changes hold for (AI_OPPONENT.md
                        // § "Hysteresis & action budget": a building that changed
                        // state holds for C evals). This tier changed state and
                        // used not to set the cooldown, so BL-202's resume
                        // candidate could reverse an 8-tick-loss idling on the
                        // very next evaluation — the two tiers owned the same flag
                        // and neither knew the other existed. That was the larger
                        // half of the measured idle/resume oscillation.
                        // Default-constructed params, matching the default
                        // argument run_corp_strategic_step is called with at the
                        // bottom of this same function. If that call ever passes
                        // tuned params, this needs the same object — the two
                        // writers of this field must agree or the hold is
                        // asymmetric.
                        b.ai_cooldown = corp_ai_params{}.cooldown_evals;
                        // An idled port/hub stops anchoring supply — reach stale.
                        // Any other type idling changes nothing cached (2026-08-12).
                        if (building_affects_logistics(b.type))
                            invalidate_logistics_caches(w);
                        report.agency_events.push_back(
                            {corp, bid, agency_event::kind::idled, 0});
                        log_reflex_agency(w, corp, building_body(w, b), "idled a loss-making building");
                    }
                }
                else
                {
                    b.loss_streak = 0;
                }
            }
        }
    }
    phase_stamp(8); // reflex_agency (BL-079)

    // BL-202: strategic tier — the scored utility layer. Runs AFTER the BL-079
    // reflex tier (tier 0, unchanged above): due non-player corps evaluate a
    // bounded candidate set, emit corp_commands, and apply them through the
    // player-grade seams (apply_corp_command). The tick source is
    // w.current_econ_tick — the quarter counter, NOT the day tick — which
    // drives the staggered cadence; every driver sets it before stepping
    // (BL-568: the day tick is 90n in the app and only ever rotates half the
    // cadence slots). The player corp is never
    // evaluated or commanded (io-standing-rules.md) — EXCEPT under `spectating`
    // (BL-409), where the session has no human seat at all, so the prohibition
    // has no subject and every corp evaluates on the same cadence.
    {
        corp_ai_params p;
        p.spectating = spectating;
        run_corp_strategic_step(w, reg, report, w.current_econ_tick, p);
    }
    phase_stamp(9); // corp_strategic (BL-202)

    // BL-1445 (move by days; MILITARY.md § Marching, § Battles ruling 3): THE MARCH,
    // THE FRONTS' ORDERS, THE BATTLES, OUT-OF-CONTACT RECOVERY AND THE REMOVAL OF A
    // UNIT A BATTLE KILLED ARE DAILY NOW. They run in the daily military pass
    // (`run_military_day`), from the app's day loop between ticks and, for every
    // driver that steps quarters, from this step's own catch-up at its top
    // (`close_construction_quarter` -> `advance_quarter_to`), which walks the quarter
    // just closed day by day. What stays HERE is what is economic, once a quarter:
    //
    //   - (BL-1704, Ben 2026-11-19: musters and refits are DAILY now, at the close of
    //     each day of the walk - `advance_quarter_to` - so they no longer run here);
    //   - the units' supply requests on the Logistic Point resolve (above);
    //   - the unit upkeep pass and its orphan cleanup (below) - the same cleanup the
    //     daily pass runs (`disband_orphaned_units`), here for a base torn down this tick.
    //
    // NR-344 ("war flips the queue") lives in the daily march's visit order.

    // BL-1449 (MILITARY.md § Air): the air missions, still flown over the quarter's 90
    // days HERE rather than in the daily military pass (run_military_day), until they
    // move onto it (owed). The superiority they leave is read by the next quarter's
    // daily marches and battles.
    report.air = run_air_missions(w, reg, report, econ_tick_days_world);
    phase_stamp(10); // (the battle phase is daily now: run_military_day)
    phase_stamp(11); // (recovery and the march are daily now: run_military_day)

    // BL-1428 (RELATIONS.md § 7): the wars' quarter — field days and held provinces
    // raise exhaustion, a nation at peace sheds it, expired truces go, the morale
    // ceiling holds. A no-op with no wars, residual or truces.
    run_war_quarter(w);

    // BL-454: the unit pass — goods draw, the decay rule, orphan cleanup. LAST,
    // deliberately: the strategic tier above demolishes at tick rate, so running
    // after it means a muster base torn down THIS tick orphans its units in the
    // same tick rather than leaving them live for one. See run_unit_upkeep.
    run_unit_upkeep(w, reg, report);
    // BL-1449: the wings' half of the same pass — orphans disbanded, supply drawn at
    // the airbase — straight after, on the same rule and for the same reason (last).
    report.wing_upkeep = run_wing_upkeep(w, reg, report);
    // BL-1430 (MILITARY.md § Sea): the ships' half, on the same rule.
    report.ship_upkeep = run_ship_upkeep(w, reg, report);
    phase_stamp(12); // unit_upkeep

    // BL-641: the building pass — the goods half of a building's upkeep and the
    // same decay rule, on the other kind of asset. Beside the unit pass rather
    // than earlier, for the same reason it is last: the strategic tier above
    // demolishes at tick rate, so a building torn down THIS tick is already gone
    // from `w.buildings` and never draws. (BL-1265: this tick's output lands on
    // the shelf only at the clear, so upkeep draws what earlier ticks left there.)
    run_building_upkeep(w, reg, report);
    phase_stamp(13); // building_upkeep

    // BL-1637: the staffed pads' intake - drawn now, billed at this tick's clear.
    run_pad_intake(w, reg.space_assets(), reg.price_band().reservation_mult, report, reg.rockets());

    // BL-1868 (MARKETS.md § The one held stock): THE SHQ INTAKE - each Strategic Headquarters
    // buys toward its targets off its own shelf under its caps, paid by the strategic_reserve
    // line and billed at this tick's clear. After every draw this step makes (the units' supply
    // above included), so the month's draws roll into `drawn_last` here and the stockpile it
    // leaves is what the next month's draws find.
    report.shq_intake = run_shq_intake(w, reg, report);

    // BL-1427 (fronts): re-anchor once more at the tick's end, after everything
    // that can move a border or kill a unit, so a save taken between ticks holds
    // keys that name live fronts and the cache (which a load drops) is current.
    reanchor_fronts(w);

    // BL-1458 / BL-1432 (RELATIONS.md § Who emits, § 6): Alarm's capability
    // factors read this tick's end state (after the re-anchor, so the fronts
    // are current), then ONE fold of everything gathered since the last one -
    // this tick's landings, the quarter's battle days, any accepted friendship -
    // as one canonicalised batch. After decay (at the top), so conduct is worth
    // what it was authored to be worth.
    emit_alarm_capability(w, reg);
    fold_pending_sentiment(w, reg);

    return report;
}

// ---------------------------------------------------------------------------
// BL-454 — the unit pass
// ---------------------------------------------------------------------------

migration_tick run_population_migration(world& w, const recipe_registry& reg,
    const std::map<std::pair<entity_id, entity_id>, float>& clearing_wage)
{
    // BL-617 / BL-1840 (docs/economy/POPULATION.md § Migration). See the header's doc
    // comment for the model; every walk below is sorted and every head is an
    // integer, so the pass is replay-identical by construction.
    migration_tick t;
    const migration_params& mp = reg.migration();
    // BL-1840 (Ben, 2026-12-06): the pass runs EVERY month at the authored monthly rate.
    // Heads move whole, so each donor carries the share of a head its month did not send
    // (`migration_carry_ppb`, billionths of a head) into the next month - a small centre
    // still sheds at the rate instead of rounding to nothing. The quarterly gate that
    // stood in for the carry (BL-1642) is retired.
    constexpr int64_t k_head_ppb = 1000000000;
    const int64_t rate_ppb = std::llround(static_cast<double>(mp.rate_permille) * 1.0e6);
    if (rate_ppb <= 0 || w.population_centres.size() < 2)
        return t;

    struct centre_row
    {
        entity_id id;
        int       pop;
        double    attract;
    };

    // Snapshot: per (body, nation), centres in ascending id. Migration stays inside the
    // nation (Ben, 2026-12-06): no flow crosses a border, so no stance gate and no
    // qualification moves with the people. A stateless centre (no tile_to_nation record)
    // neither sends nor receives. All flows are computed from this pre-pass state and
    // applied at the end, so no flow sees another's effect within the tick.
    std::map<std::pair<entity_id, entity_id>, std::vector<centre_row>> groups;
    {
        std::vector<entity_id> ids;
        ids.reserve(w.population_centres.size());
        for (const auto& kv : w.population_centres)
            ids.push_back(kv.first);
        std::sort(ids.begin(), ids.end());
        for (const entity_id cid : ids)
        {
            const population_centre_component& pcc = w.population_centres.at(cid);
            if (pcc.razed)
                continue; // BL-624: migration ignores a razed centre entirely -
                          // it sheds nobody (population 0) and RECEIVES nobody;
                          // re-settlement is the growth pass's reduced gate, not
                          // a migrant stream into ash.
            const auto tit = w.population_centre_tile.find(cid);
            if (tit == w.population_centre_tile.end())
                continue;
            const auto tc_it = w.tiles.find(tit->second);
            if (tc_it == w.tiles.end())
                continue;
            const auto tn = w.tile_to_nation.find(tit->second);
            if (tn == w.tile_to_nation.end() || tn->second == null_entity)
                continue; // stateless: outside every nation's migration
            const entity_id body   = tc_it->second.body;
            const entity_id nation = tn->second;
            // BL-1745: the clearing wage of the centre's own province.
            const auto wit = clearing_wage.find({ nation, w.provinces.province_of(tit->second) });
            const float wage = (wit != clearing_wage.end()) ? wit->second : 0.0f;
            groups[{ body, nation }].push_back({ cid,
                                                 pcc.population,
                                                 static_cast<double>(pcc.habitability)
                                                     + static_cast<double>(mp.wage_weight) * wage });
        }
    }

    std::map<entity_id, int> pop_delta; // per centre

    for (const auto& [key, rows] : groups)
    {
        if (rows.size() < 2)
            continue;
        double mean = 0.0;
        for (const centre_row& r : rows)
            mean += r.attract;
        mean /= static_cast<double>(rows.size());

        // Receivers: strictly above the mean, weighted by their excess.
        std::vector<const centre_row*> recv;
        double wsum = 0.0;
        for (const centre_row& r : rows)
            if (r.attract > mean)
            {
                recv.push_back(&r);
                wsum += r.attract - mean;
            }
        if (recv.empty() || wsum <= 0.0)
            continue;

        for (const centre_row& donor : rows)
        {
            if (donor.attract >= mean)
                continue;
            // The month's emigrant pool in billionths of a head, plus what last month
            // carried. Whole heads leave; a centre never empties (cap at pop - 1).
            uint32_t& carry = w.population_centres.at(donor.id).migration_carry_ppb;
            const int64_t exact = static_cast<int64_t>(donor.pop) * rate_ppb + static_cast<int64_t>(carry);
            int64_t em = exact / k_head_ppb;
            const int64_t cap = std::max<int64_t>(0, static_cast<int64_t>(donor.pop) - 1);
            if (em > cap)
            {
                em    = cap;
                carry = 0; // capped: nothing owed beyond what the centre can give
            }
            else
            {
                carry = static_cast<uint32_t>(exact - em * k_head_ppb); // in [0, 1e9)
            }
            if (em <= 0)
                continue;

            // Split the whole heads across the receivers by largest remainder, so every
            // head that left arrives somewhere (ties to the lower centre id - recv is in
            // ascending id).
            std::vector<int64_t> share(recv.size(), 0);
            std::vector<double>  rem(recv.size(), 0.0);
            int64_t given = 0;
            for (std::size_t i = 0; i < recv.size(); ++i)
            {
                const double q = static_cast<double>(em) * ((recv[i]->attract - mean) / wsum);
                share[i] = static_cast<int64_t>(q);
                rem[i]   = q - static_cast<double>(share[i]);
                given += share[i];
            }
            std::vector<std::size_t> order(recv.size());
            for (std::size_t i = 0; i < order.size(); ++i)
                order[i] = i;
            std::stable_sort(order.begin(), order.end(),
                             [&](std::size_t a, std::size_t b) { return rem[a] > rem[b]; });
            for (std::size_t k = 0; given < em && k < order.size(); ++k, ++given)
                ++share[order[k]];

            for (std::size_t i = 0; i < recv.size(); ++i)
            {
                if (share[i] <= 0)
                    continue;
                const int moved = static_cast<int>(share[i]);
                pop_delta[donor.id]    -= moved;
                pop_delta[recv[i]->id] += moved;
                ++t.flows;
                t.moved += moved;
            }
        }
    }

    // Apply the centre deltas (ascending id - the map walk).
    for (const auto& [cid, d] : pop_delta)
    {
        auto& pcc = w.population_centres.at(cid);
        pcc.population += d; // >= 1 by the em cap above
    }
    return t;
}

// ---------------------------------------------------------------------------
// BL-654 — ONE RULE FOR EVERY GOODS DRAW
// ---------------------------------------------------------------------------

namespace {

/// BL-1172 — what one upkeep draw asked for and got, per good (see
/// `draw_goods_or_bid`'s `rec`).
struct draw_outcome
{
    std::array<float, resource_count> need{};
    std::array<float, resource_count> met{};
};

/// Draw one tick of `need` for (`corp`, `body`) standing at `tile`: the corp's
/// own pool first, then the local market for whatever the pool could not cover
/// — declining outright any good the market prices above the buyer's
/// reservation ceiling. Returns true iff some required good is STILL short
/// after both, which is the trigger the caller's own shortfall rule takes.
///
/// THIS IS THE ONE PATH, and that is the item's whole point (Ben, 2026-08-26).
/// `run_unit_upkeep` and `run_building_upkeep` both call it; neither carries a
/// parallel mechanism, and a third goods draw added later calls this rather
/// than copying it. Before BL-654 both were POOL-ONLY: they consumed goods
/// without pricing them, so wanting tools never raised the price of tools, no
/// rival ever scored building a Toolmaker, and the supply that would have met
/// the draw was never induced (MARKETS.md § Demand channels, property 3 — a
/// channel that consumes without pricing cannot bootstrap its own supply).
///
/// THE SHAPE IS `run_construction`'s, deliberately and to the letter, because
/// that is the buy path the market already has:
///
///   * the WANT registered is the full shortfall, UNREDUCED by what the shelf
///     can actually supply — `report.wants` is the bid, and BL-441's finding
///     was that registering the fill instead silences the very shortage that
///     should have priced the good;
///   * the PURCHASE recorded is what was actually drawn off `market.inventory`
///     — the fill, which is what `clear_markets` bills the corp for at this
///     tick's resolved price;
///   * the market is the one the TILE clears against (`market_for_tile`), the
///     shelf the buyer is standing at, while the want/fill are keyed by
///     (corp, tile market) exactly as construction's are (BL-1003).
///
/// THE CEILING IS READ AGAINST THE PRIOR RESOLVED PRICE, one tick stale, since
/// this pass runs before `clear_markets` resolves the new one. That lag is
/// `run_construction`'s too — it commits its draw before `ref_price` exists —
/// so it is the model's existing tolerance rather than a new one.
///
/// BL-708 — THE ONE PATH ALSO CARRIES THE GRID RULE, and it is a narrowing of
/// this path rather than a second one. A GRID GOOD (`grid_goods_params::is_grid`
/// — `power` today) is transmitted on the road network instead of being carried,
/// so it only reaches a tile the network reaches. Connectivity is
/// `tile_reach_cost` READ AS A BOOLEAN — finite means connected, infinity means
/// not — which is LOGISTICS.md § 3a's own reduction: the multi-source Dijkstra of
/// § 3 already answers the question, so there is no second graph and no second
/// field. Latency is a flat ONE TICK regardless of distance, which is the tick
/// this draw already runs on, so it needs no expression at all.
///
/// The gate covers BOTH halves of the draw, and that is deliberate. A pool half
/// exempted would let a corp's own generation reach a stranded site with no wire
/// to it, which is exactly the "power is private infrastructure" reading Ben
/// overturned. Cut off is cut off, whoever generated it.
///
/// A grid good's shortfall on an unreached tile therefore stands, and the
/// caller's shortfall rule takes it unchanged: the building SCALES ITS OUTPUT
/// DOWN (`building_supply_scalar`), it is not idled — the lights go dim, not out.
///
/// BL-1230 (power crosses markets) — `grid_residual`, when non-null, is the
/// BUILDING path (LOGISTICS.md § 3a, "The province is the grid's cell"): the
/// caller has already decided the building is wired by its PROVINCE, so for a
/// good that crosses markets (`grid_good_crosses_markets` — power only; the
/// ruling names power) the tile-reach gate above is not read, and its admitted
/// shortfall is bid on the tile's market as usual but NOT filled from that
/// shelf — it is added to `*grid_residual` for the caller's grid clear, and
/// does not count as unmet here. Every other grid good (construction
/// capacity) keeps the tile-reach gate and the local shelf exactly as before.
/// The unit path passes nullptr and is unchanged.
///
/// BL-1172 — THE OUTCOME. `rec`, when non-null, receives what the draw asked
/// for (`need`) and what it got per good (`met`: pool take plus market fill,
/// stored as `need - shortfall` so a fully met good is exactly `need`). The unit
/// pass reads its supply share off it (`draw_share_permille`). The market fill
/// is bought at the POSTED price — decided here, billed at it by clear_markets
/// (FINANCE.md § Standing-force upkeep, Ben 2026-10-03) — so the outcome is
/// final when the draw returns.
///
/// Deterministic: resource index order, no RNG, no container-order dependence.
/// `tile_reach_cost` is a const read off a field the caller warms.
bool draw_goods_or_bid(world& w, const recipe_registry& reg, economy_report& report,
                       entity_id corp, entity_id body, entity_id tile,
                       const std::array<float, resource_count>& need,
                       draw_outcome* rec = nullptr,
                       std::array<float, resource_count>* grid_residual = nullptr,
                       bool may_import = false)
{
    // BL-1265: the draw is from the shelf of the TILE's market — the shelf the
    // buyer stands at — and the want/fill book under that market. A buyer with
    // no market under it has no shelf: every good is short.
    (void)body;
    const entity_id  mid = market_for_tile(w, tile);
    market_component* m  = (mid != null_entity) ? &w.markets.at(mid) : nullptr;
    const entity_id pool_key = mid;
    const float res_mult = reg.price_band().reservation_mult;
    if (rec != nullptr)
    {
        rec->need = need;
        rec->met.fill(0.0f);
    }

    // BL-708. `any()` first, so a world that authors no grid good pays one bool
    // for the whole feature and never reads the reach field at all. `rc < 0` is
    // "not computed" (the caller did not warm it) and reads as NOT connected,
    // the same conservative direction run_unit_upkeep's own reach trigger takes.
    const grid_goods_params& grid = reg.grid_goods();
    bool connected = true;
    if (grid.any())
    {
        const float rc = tile_reach_cost(w, tile);
        connected = (rc >= 0.0f) && std::isfinite(rc);
    }

    // `wants` / `purchases` are std::maps keyed by (corp, pool key); touching them
    // only when there is a bid keeps a pool-covered tick from inserting empty
    // rows the census would then have to explain.
    std::array<float, resource_count>* want   = nullptr;
    std::array<float, resource_count>* bought = nullptr;
    std::array<float, resource_count>* upk    = nullptr;

    bool unmet = false;
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        const float required = need[r];
        if (required <= 0.0f)
            continue;

        // BL-708: a grid good on an unreached tile draws NOTHING — not from the
        // pool, not from the shelf. The whole requirement falls through as
        // shortfall to the caller's rule below.
        const bool via_grid = grid_residual != nullptr && grid_good_crosses_markets(r);
        if (grid.grid(r) && !connected && !via_grid)
        {
            unmet = true;
            continue; // met stays 0: contributes 0 to the share
        }

        float shortfall = required; // BL-1265: no pool — the whole need is a bid

        // --- the market backstop, gated on the reservation ceiling ----------
        // `base <= 0` is untradeable, and its ceiling is 0, so no price clears
        // it — "unpriced == unbuyable" falls out of the arithmetic rather than
        // needing a rule of its own. `res_mult <= 0` is the authored OFF switch.
        // BL-1172: the one rule every goods draw shares (`shelf_admits`).
        // BL-1265: with the ceiling OFF (res_mult <= 0) the draw BUYS freely,
        // as every other shelf draw does. Before, off meant the pre-BL-654
        // pool-only draw; with no pools that would leave upkeep no source at all.
        if (m != nullptr && shelf_admits(*m, r, res_mult, /*off_buys=*/true))
        {
            if (want == nullptr)
            {
                want = &report.wants[std::make_pair(corp, pool_key)];
                upk  = &report.upkeep_wants[std::make_pair(corp, pool_key)];
            }
            (*want)[r] += shortfall; // the BID: the whole shortfall
            (*upk)[r]  += shortfall; // attribution mirror; nothing pays it

            // BL-1230 (power crosses markets): a grid good's bid is placed HERE,
            // on the buyer's own market at its own price, but its FILL is not
            // this shelf's to give — it is the grid's. The caller pools every
            // such residual on a grid and fills them together, pro rata, from
            // every shelf on the grid (run_building_upkeep). Not unmet yet: the
            // caller decides that once the grid has been cleared.
            if (via_grid && grid.grid(r))
            {
                (*grid_residual)[r] += shortfall;
                if (rec != nullptr)
                    rec->met[r] = required - shortfall;
                continue;
            }

            const float avail = std::max(0.0f, m->inventory[r]);
            const float drawn = std::min(shortfall, avail);
            if (drawn > 0.0f)
            {
                m->inventory[r] -= drawn;
                if (bought == nullptr)
                    bought = &report.purchases[std::make_pair(corp, pool_key)];
                (*bought)[r] += drawn; // the FILL: billed at the posted price
                shortfall -= drawn;
            }
        }
        // AN EMPTY SHELF IMPORTS (MARKETS.md): a building's upkeep on a shelf
        // holding none of the good buys the whole need from outside, at 1.5x the
        // quantity, billed at the ceiling. Whether or not the price admitted a bid.
        if (may_import && shortfall > 0.0f && m != nullptr && shelf_imports(w, reg, *m, r)
            && !(grid.grid(r) && !connected))
        {
            report.imports[std::make_pair(corp, pool_key)][r] += shortfall * k_import_quantity_mult;
            shortfall = 0.0f;
        }

        if (shortfall > 0.0f)
            unmet = true;
        if (rec != nullptr)
            rec->met[r] = required - std::max(0.0f, shortfall);
    }
    return unmet;
}

/// BL-1868 (MARKETS.md § The one held stock; MILITARY.md § Carried supplies): THE MILITARY
/// DRAW. A military good (`shq_good`) comes off the owner's SHQ stockpiles only, nearest
/// first (`shq_take`): no shelf, no bid, no bill - the SHQ bought it. Every other good the
/// draw names goes the one shelf path (`draw_goods_or_bid`). @p routes orders the SHQs by
/// the haul the unit pays and admits only those that reach it; null orders by grid distance
/// on the tile's body. Returns true when anything went unmet, as draw_goods_or_bid does.
bool draw_military_or_bid(world& w, const recipe_registry& reg, economy_report& report,
                          entity_id owner, entity_id body, entity_id tile,
                          const std::array<float, resource_count>& need,
                          draw_outcome* rec, lp_route_cache* routes)
{
    std::array<float, resource_count> shelf_need{};
    bool any_shelf = false;
    bool unmet = false;
    if (rec != nullptr)
    {
        rec->need = need;
        rec->met.fill(0.0f);
    }
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        if (!(need[r] > 0.0f))
            continue;
        if (!shq_good(r))
        {
            shelf_need[r] = need[r];
            any_shelf = true;
            continue;
        }
        const float got = shq_take(w, routes, owner, tile, r, need[r], /*any_body=*/false);
        if (rec != nullptr)
            rec->met[r] = got;
        if (got < need[r] * (1.0f - 1.0e-5f))
            unmet = true;
    }
    if (any_shelf)
    {
        draw_outcome shelf;
        if (draw_goods_or_bid(w, reg, report, owner, body, tile, shelf_need, &shelf))
            unmet = true;
        if (rec != nullptr)
            for (std::size_t r = 0; r < resource_count; ++r)
                if (shelf_need[r] > 0.0f)
                    rec->met[r] = shelf.met[r];
    }
    return unmet;
}

/// BL-1172 — THE SUPPLY SHARE of one draw: the MEAN over the goods it names of
/// each good's met fraction, in integer per-mille (truncated). Each good counts
/// once, unweighted by price, so the share says "how much of what it needs it
/// got", not "how much it spent"; a fully met draw is exactly 1000, and a grid
/// good on an unreached tile is 0 for that good. The one place a float becomes
/// the integer the supply factor is steered by.
int draw_share_permille(const draw_outcome& d)
{
    int sum = 0, goods = 0;
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        if (d.need[r] <= 0.0f)
            continue;
        ++goods;
        if (d.met[r] >= d.need[r])
            sum += 1000;
        else
            sum += static_cast<int>(std::clamp(d.met[r] / d.need[r], 0.0f, 1.0f) * 1000.0f);
    }
    return (goods > 0) ? sum / goods : 1000;
}

/// BL-1172 — a unit's supply step toward its target, and the building's.
int step_unit_supply(int factor, int target_permille, const unit_upkeep_params& up)
{
    if (factor > target_permille)
        return std::max(target_permille, factor - up.supply_decay_permille);
    return std::min(target_permille, factor + up.supply_recovery_permille);
}

int step_building_supply(int factor, bool unmet, const building_upkeep_params& up)
{
    if (unmet)
        return std::max(up.supply_floor_permille, factor - up.supply_decay_permille);
    return std::min(1000, factor + up.supply_recovery_permille);
}

} // namespace

int draw_goods_at_tile(world& w, const recipe_registry& reg, economy_report& report,
                       entity_id owner, entity_id tile,
                       const std::array<float, resource_count>& need)
{
    bool any = false;
    for (const float q : need)
        any = any || q > 0.0f;
    if (!any)
        return 1000;
    const auto tit = w.tiles.find(tile);
    const entity_id body = (tit != w.tiles.end()) ? tit->second.body : null_entity;
    draw_outcome rec;
    if (!draw_goods_or_bid(w, reg, report, owner, body, tile, need, &rec))
        return 1000;
    return draw_share_permille(rec);
}

int draw_military_at_tile(world& w, const recipe_registry& reg, economy_report& report,
                          entity_id owner, entity_id tile,
                          const std::array<float, resource_count>& need)
{
    bool any = false;
    for (const float q : need)
        any = any || q > 0.0f;
    if (!any)
        return 1000;
    const auto tit = w.tiles.find(tile);
    const entity_id body = (tit != w.tiles.end()) ? tit->second.body : null_entity;
    draw_outcome rec;
    if (!draw_military_or_bid(w, reg, report, owner, body, tile, need, &rec, /*routes=*/nullptr))
        return 1000;
    return draw_share_permille(rec);
}

int step_unit_supply_toward(int factor, int target_permille, const unit_upkeep_params& up)
{
    return step_unit_supply(factor, target_permille, up);
}

unit_upkeep_tick run_unit_upkeep(world& w, const recipe_registry& reg, economy_report& report)
{
    unit_upkeep_tick out;
    if (w.units.empty())
        return out;

    const unit_upkeep_params& up = reg.military().upkeep;

    // Ascending unit id. `w.units` is an unordered_map and this pass writes a
    // SHARED pool (two units of one corp on one body draw the same stock), so
    // the visit order decides which one goes short — it is load-bearing, not
    // cosmetic. io-standing-rules § Determinism.
    std::vector<entity_id> ids;
    ids.reserve(w.units.size());
    for (const auto& kv : w.units)
        ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());

    // --- 1. Orphan cleanup: THE ONE DISBAND PATH (`disband_orphaned_units`) -------
    // The daily military pass runs the same function after each day's battles, so a
    // unit a battle kills is gone that day (BL-1445); here it catches what the
    // quarter's own passes orphaned (a muster base the strategic tier tore down).
    out.disbanded = disband_orphaned_units(w);
    ids.erase(std::remove_if(ids.begin(), ids.end(),
                             [&](entity_id id) { return w.units.find(id) == w.units.end(); }),
              ids.end());

    std::vector<entity_id> disband;
    std::shared_ptr<lp_route_cache> unit_routes; // BL-1868: the SHQ ordering's routes, on first need

    for (const entity_id id : ids)
    {
        unit_component& u = w.units.at(id);

        // BL-571: a nation-owned garrison is a FOURTH owner kind this pass
        // never saw before — `owner` names a nation, not a corp. It is not
        // orphaned by the corp-existence check below (it would never pass
        // it); it is disbanded only if its OWNING NATION no longer exists,
        // and it takes NONE of the corp vector past this point — no goods
        // draw, no out-of-reach trigger, no decay/recovery. Its upkeep is a
        // `military_research` budget-line claim in the nation's own budget
        // pass instead (`run_nation_garrison_upkeep`, nation_step.cpp), which
        // is also what moves its `supply_factor_permille`. See MILITARY.md
        // § Nation garrisons: "A garrison does not draw the credits+goods
        // vector run_unit_upkeep charges corp units."
        // BL-1407: every unit is a NATION's, so every unit takes this branch.
        // MILITARY.md § Upkeep, "Orphan cleanup": a unit whose owner, tile or
        // recorded muster base has been erased is disbanded. The muster-base and
        // tile checks sat after an always-true branch and never ran (BL-1439's
        // lane found it); they run here now.
        // (The orphan tests above in `disband_orphaned_units` have already removed a
        // unit whose nation, base or tile is gone, so every unit left is alive.)
        {
            ++out.units; // alive, counted, untouched by the rest of this loop
            // THE STOCKS ARE BOUGHT (BL-1678, Ben 2026-11-19; MILITARY.md § Carried supplies):
            // once a month each unit pays for what its stocks were delivered - a month's camp
            // drain at the ground it stands on (`carried_month_drain`, the equipment's x the
            // tile's wear) plus each stock's account (`*_owed`: what a fight, a march or a
            // refill was delivered beyond it), turned into goods by the one conversion
            // (`carried_stock_goods`). THE ONE GOODS PATH (`draw_goods_or_bid`): the whole want
            // is posted on the market the unit's tile clears against, and what the shelf holds
            // is sold, billed to the nation by the clear. Each stock's BOUGHT SHARE is the mean
            // met share of its goods; the day refills it at the lower of that and the road
            // share (carried_supplies.cpp). The accounts are then settled to zero.
            if (u.count > 0)
            {
                const auto wt = w.tiles.find(u.position);
                if (wt != w.tiles.end())
                {
                    const carried_supply_params& sp = reg.military().supplies;
                    const std::array<int, 4> drain = carried_month_drain(sp, u);
                    const float ground = unit_terrain_effects(w, reg.military(), u).wear;
                    const double wear  = (std::isfinite(ground) && ground > 0.0f) ? static_cast<double>(ground) : 1.0;
                    // Per-mille, rounded from the thousandths the accounts keep; never below 0.
                    const auto bill = [](int64_t camp_milli, int32_t owed) {
                        return static_cast<int>(std::max<int64_t>(0, (camp_milli + owed + 500) / 1000));
                    };
                    const std::array<int, 4> want = {
                        bill(int64_t{drain[0]} * 1000, u.food_owed),
                        bill(int64_t{drain[1]} * 1000, u.ammo_owed),
                        bill(std::llround(static_cast<double>(drain[2]) * 1000.0 * wear), u.equipment_owed),
                        unit_carries_fuel(u) ? bill(int64_t{drain[3]} * 1000, u.fuel_owed) : 0 };
                    std::array<std::array<float, resource_count>, 4> per{};
                    per[0] = carried_stock_goods(w, sp, u, want[0], 0, 0, 0);
                    per[1] = carried_stock_goods(w, sp, u, 0, want[1], 0, 0);
                    per[2] = carried_stock_goods(w, sp, u, 0, 0, want[2], 0);
                    per[3] = carried_stock_goods(w, sp, u, 0, 0, 0, want[3]);
                    std::array<float, resource_count> need{};
                    bool any = false;
                    for (const auto& g : per)
                        for (std::size_t r = 0; r < resource_count; ++r)
                        {
                            need[r] += g[r];
                            any = any || g[r] > 0.0f;
                        }
                    std::array<int, 4> bought = { 1000, 1000, 1000, 1000 };
                    if (any)
                    {
                        // BL-1868 (Ben, 2026-12-18; MILITARY.md § Carried supplies): A UNIT
                        // DRAWS FROM ITS SHQs, NEVER THE SHELF - each good off the nearest of
                        // its nation's own SHQs holding it, by the haul it pays (the tick's
                        // route cache, the bill's own). The bought share is the share those
                        // stockpiles held. A kit good no SHQ holds (computers) still buys.
                        if (unit_routes == nullptr)
                            unit_routes = lp_tick_routes(w, &reg);
                        draw_outcome rec;
                        (void)draw_military_or_bid(w, reg, report, u.owner, wt->second.body, u.position, need, &rec,
                                                   unit_routes.get());
                        ++out.stock_draws;
                        // A good bought for two stocks is met in the same share for both.
                        for (std::size_t k = 0; k < 4; ++k)
                        {
                            int sum = 0, goods = 0;
                            for (std::size_t r = 0; r < resource_count; ++r)
                            {
                                if (per[k][r] <= 0.0f || rec.need[r] <= 0.0f)
                                    continue;
                                ++goods;
                                sum += rec.met[r] >= rec.need[r]
                                    ? 1000
                                    : static_cast<int>(std::clamp(rec.met[r] / rec.need[r], 0.0f, 1.0f) * 1000.0f);
                            }
                            bought[k] = goods > 0 ? sum / goods : 1000;
                        }
                    }
                    u.food_bought_permille      = bought[0];
                    u.ammo_bought_permille      = bought[1];
                    u.equipment_bought_permille = bought[2];
                    u.fuel_bought_permille      = bought[3];
                    u.food_owed = u.ammo_owed = u.equipment_owed = u.fuel_owed = 0;
                }
            }
            continue;
        }
        if (u.muster_base != null_entity && w.buildings.find(u.muster_base) == w.buildings.end())
        {
            disband.push_back(id);
            continue;
        }
        const auto tit = w.tiles.find(u.position);
        if (tit == w.tiles.end())
        {
            disband.push_back(id);
            continue;
        }
        const entity_id body = tit->second.body;

        // BL-1172: the supply factor's TARGET, per-mille. A met draw in reach
        // steers it to 1000; out of reach steers it to 0; a short draw steers it
        // to the share of the draw actually met, so an army fed half its rations
        // settles at half strength rather than starving to nothing.
        int target_permille = 1000;

        // --- 2a. Trigger (a): beyond the reach field (BL-325 S3) --------------
        // Opt-in: a non-positive limit disables the trigger AND, with it, the
        // Dijkstra, so the default rates cost nothing.
        if (up.out_of_supply_reach > 0.0f)
        {
            body_reach_field(w, body); // builds/refreshes the cached field
            const float rc = tile_reach_cost(w, u.position);
            // `!(rc <= limit)` rather than `rc > limit` so infinity (unreachable)
            // and a NaN both read as out of supply; rc < 0 is "not computed".
            if (rc < 0.0f || !(rc <= up.out_of_supply_reach))
            {
                target_permille = 0;
                ++out.out_of_reach;
            }
        }

        // --- 2b. The goods draw ------------------------------------------------
        const unit_upkeep_draw d = resolve_unit_upkeep(u, up);
        if (d.any_goods)
        {
            // BL-654: THE SAME PATH the building pass takes, not a second one.
            // The pool is drawn first; whatever it cannot cover is bid onto the
            // unit's local market and paid for, unless the good prices above the
            // buyer's reservation ceiling — in which case the unit goes without
            // and the decay rule below does exactly what it always did.
            draw_outcome rec;
            if (draw_goods_or_bid(w, reg, report, u.owner, body, u.position, d.goods, &rec))
            {
                target_permille = std::min(target_permille, draw_share_permille(rec));
                ++out.unmet;
            }
        }

        // --- 3. The decay rule: ONE subtraction, TWO triggers ------------------
        // BL-1172: the subtraction and the recovery are unchanged in size; what
        // changed is where they stop. An unsupplied unit loses
        // `supply_decay_permille` a tick down to its target (0 out of reach, the
        // met share on a short draw), and a unit below its target regains
        // `supply_recovery_permille` a tick up to it. Integer, no RNG. A wholly
        // unmet draw has target 0, which is the pre-BL-1172 rule exactly.
        u.supply_factor_permille = step_unit_supply(u.supply_factor_permille, target_permille, up);

        ++out.units;
    }

    for (const entity_id id : disband)
    {
        w.units.erase(id);
        w.forget_air_unit(id); // BL-1449
        ++out.disbanded;
    }
    return out;
}

int disband_orphaned_units(world& w)
{
    if (w.units.empty())
        return 0;
    // Ascending unit id; each unit's test reads only itself and the world's stores,
    // so the order cannot change WHICH units go, only the order they are erased in.
    std::vector<entity_id> ids;
    ids.reserve(w.units.size());
    for (const auto& kv : w.units)
        ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());

    std::vector<entity_id> gone;
    for (const entity_id id : ids)
    {
        const unit_component& u = w.units.at(id);
        // A unit whose owner, tile, or muster base has been erased has nothing
        // holding it in the world. `muster_base == null_entity` means "no base
        // recorded" (a unit that predates the muster rule) and never orphans.
        //
        // BL-467 ADDED THE FIRST CONDITION: a unit ground to zero men. Without it a
        // destroyed unit would persist forever — holding a tile, pinning its
        // province, and folded into state_hash as a force that no longer exists.
        // The battle pass removes MEN; this removes the unit when there are none,
        // and there is deliberately no second disband site. BL-1445: it runs DAILY
        // too (`run_military_day`), so a unit a battle kills never stands on its
        // tile, blocking a step, until the quarter ends.
        //
        // BL-1407: every unit is a NATION's, so an owner that is not a live nation
        // orphans it (MILITARY.md § Upkeep, "Orphan cleanup").
        if (u.count <= 0
            || w.nations.find(u.owner) == w.nations.end()
            || (u.muster_base != null_entity && w.buildings.find(u.muster_base) == w.buildings.end())
            || w.tiles.find(u.position) == w.tiles.end())
            gone.push_back(id);
    }
    if (gone.empty())
        return 0;
    for (const entity_id id : gone)
    {
        w.units.erase(id);
        w.interceptor_stocks.erase(id); // BL-1431: no stock outlives its battery (the save drops none)
    }
    // A live battle may still list a removed unit; the rounds already skip a unit that
    // is gone (`build_combatants`), and its id is stripped here so no record names a
    // unit the world no longer holds. `gone` is ascending, so a binary search answers.
    const auto is_gone = [&](entity_id id) { return std::binary_search(gone.begin(), gone.end(), id); };
    for (active_battle& b : w.battles)
    {
        for (std::vector<entity_id>* v : {&b.attacker_units, &b.defender_units, &b.attacking_units})
            v->erase(std::remove_if(v->begin(), v->end(), is_gone), v->end());
    }
    return static_cast<int>(gone.size());
}

// ---------------------------------------------------------------------------
// BL-641 — the building pass
// ---------------------------------------------------------------------------

building_upkeep_tick run_building_upkeep(world& w, const recipe_registry& reg,
                                         economy_report& report)
{
    building_upkeep_tick out;
    if (w.buildings.empty())
        return out;

    const building_upkeep_params& up = reg.building_upkeep();
    const era_band band = reg.era();
    // BL-708: is ANY good on the grid this campaign? Hoisted out of the loop —
    // it is a property of the registry, and nothing below can change it.
    const bool grid_rules = reg.grid_goods().any();

    // Resolve each type's basket ONCE, not per building — the basket is per
    // (type, band) and nothing in the loop can change either. `any_goods` is the
    // zero-skip R3 requires: a zero entry costs exactly what an absent one does,
    // which is what lets this land inert.
    std::array<std::array<float, resource_count>, building_type_count> basket{};
    std::array<bool, building_type_count> any_goods{};
    for (std::size_t t = 0; t < building_type_count; ++t)
    {
        basket[t] = building_upkeep_goods(up, static_cast<building_type>(t), band);
        // PRODUCTION.md § Power is an input (Ben, 2026-12-11): power is drawn by
        // production as an input (Pass 4c / 5c), never here. The grid clear below
        // stays the general path for any other good that crosses markets.
        if (reg.grid_goods().grid(static_cast<std::size_t>(resource_type::power)))
            basket[t][static_cast<std::size_t>(resource_type::power)] = 0.0f;
        for (std::size_t r = 0; r < resource_count; ++r)
            if (basket[t][r] > 0.0f)
            {
                any_goods[t] = true;
                break;
            }
    }

    // OWNERSHIP. `building_component` carries no owner — a corp's `assets` vector
    // is the edge — so the reverse map is built here. `w.corporations` is
    // unordered and this walk is order-INDEPENDENT (each building has exactly one
    // owner, so the finished map is the same whatever order it was filled in);
    // the DRAW below then walks the std::map, which is sorted by building id.
    std::map<entity_id, entity_id> owner_of; // BL-1407: every owner is a nation
    // BL-1296: a state building draws its basket under its nation's id, billed
    // to the treasury at the clear — unless the gate idled it this tick.
    // BL-1452 (Ben, 2026-10-29): the capital's source runs free - it draws no basket,
    // and its supply factor reads full.
    for (const auto& [nid, nc] : w.nations)
        for (const entity_id bid : nc.state_assets)
            if (const auto bit = w.buildings.find(bid); bit != w.buildings.end())
            {
                if (capital_free_source(w, bid))
                    bit->second.supply_factor_permille = 1000;
                else if (!bit->second.state_idle)
                    owner_of[bid] = nid;
            }

    // Ascending building id. The pass writes a SHARED pool (two buildings of one
    // corp on one body draw the same stock), so the visit order decides which one
    // goes short — load-bearing, not cosmetic, exactly as run_unit_upkeep's is.
    // io-standing-rules § Determinism.
    // BL-1230: a wired building whose grid-good bid is still open after its
    // own pool waits here for the grid clear below; its supply step waits with
    // it. Pushed in ascending building id.
    struct grid_wait
    {
        entity_id                         building;
        entity_id                         corp;
        entity_id                         market;   // the buyer's own market: billed here
        std::uint32_t                     grid;
        std::array<float, resource_count> residual; // the grid goods' open bid
        bool                              other_unmet; // a non-grid good already short
    };
    std::vector<grid_wait> grid_waiting;

    // THE SHORTFALL RULE IS THE SAME RULE. An unmet draw takes the same
    // subtraction an out-of-supply unit takes; it never destroys, idles or
    // decommissions the building. A met draw recovers, ceilinged at 1000.
    // BL-746 (NR-782 (a)): the decay stops at the authored floor — the
    // lights go dim, not out — so an unmet draw scales output down and
    // never to zero. A factor already below the floor (a save from before
    // the rule) is lifted to it on its next unmet tick.
    auto step_building = [&](entity_id bid, building_component& b, bool unmet) {
        const int before = b.supply_factor_permille;
        if (unmet)
        {
            ++out.unmet;
            report.upkeep_unmet.insert(bid); // BL-1266: no trade points this tick
        }
        b.supply_factor_permille = step_building_supply(b.supply_factor_permille, unmet, up);
        if (b.supply_factor_permille < before)      ++out.weakened;
        else if (b.supply_factor_permille > before) ++out.recovered;
    };

    for (const auto& [bid, corp] : owner_of)
    {
        building_component& b = w.buildings.at(bid);

        // Under construction: already drawing through the CONSTRUCTION channel
        // (run_construction's per-tick material bid), so charging operating goods
        // as well would count the same building in two channels. Decommissioned:
        // not operating, so nothing to supply — it still pays its material
        // maintenance floor in CREDITS, which is the other half of the cost and
        // is not this pass's business. Neither state moves the supply factor: a
        // building that is not drawing cannot go short, and must not silently
        // heal either.
        if (b.ticks_remaining > 0 || b.decommissioned)
            continue;

        ++out.buildings;

        const std::size_t ti = static_cast<std::size_t>(b.type);
        if (ti >= building_type_count || !any_goods[ti])
            continue; // nothing authored for this type in this band — inert

        ++out.drawing;

        const entity_id body = building_body(w, b);
        if (body == null_entity)
            continue; // detached tile; nothing to draw against

        // BL-654: THE SAME PATH the unit pass takes, not a second one. The pool
        // is drawn first; whatever it cannot cover is BID onto the building's
        // local market — which is what finally makes the Industry channel a
        // price signal rather than a silent sink — and paid for, unless the good
        // prices above the buyer's reservation ceiling, in which case the
        // building goes without and the shortfall rule below applies unchanged.
        // BL-746 (Ben, 2026-09-02, ruling NR-782 (b)): NO WIRE, NO DRAW. A grid
        // good that cannot arrive is a fiction to draw, so the building must not
        // decay for want of it: the grid goods are struck from THIS building's
        // basket before the draw; the ordinary goods still draw and still bind.
        //
        // BL-1230 (power crosses markets; LOGISTICS.md § 3a, "The province is
        // the grid's cell", Ben 2026-10-07): the wire is the PROVINCE's, not
        // the tile's. A building in a province with a road is on that
        // province's grid (`tile_power_grid`); a building in a dark province is
        // the "no wire" case above. A wired building's grid goods are bid on
        // its own market and filled from the GRID below, once every building
        // has bid.
        std::array<float, resource_count> need = basket[ti];
        // Ben, 2026-10-24: a building complete for part of the quarter draws that
        // share of its upkeep goods.
        if (b.output_share_permille != 1000)
            for (float& q : need)
                q *= building_output_share(b);
        bool any_need = true;
        std::uint32_t grid_id = 0;
        if (grid_rules)
        {
            // Power (`grid_good_crosses_markets`) is wired by the PROVINCE;
            // every other grid good keeps the tile-reach wire it had (BL-708),
            // read off the body's reach field, warmed here as run_unit_upkeep
            // warms it (cached on `world.body_reach_cost`).
            grid_id = tile_power_grid(w, b.tile);
            body_reach_field(w, body);
            const float rc        = tile_reach_cost(w, b.tile);
            const bool  reached   = (rc >= 0.0f) && std::isfinite(rc);
            bool        stripped  = false;
            for (std::size_t r = 0; r < resource_count; ++r)
            {
                if (!reg.grid_goods().grid(r) || !(need[r] > 0.0f))
                    continue;
                const bool wired = grid_good_crosses_markets(r) ? (grid_id != 0) : reached;
                if (!wired)
                {
                    need[r]  = 0.0f;
                    stripped = true;
                }
            }
            if (stripped)
            {
                any_need = false;
                for (std::size_t r = 0; r < resource_count; ++r)
                    if (need[r] > 0.0f)
                        any_need = true;
            }
        }
        // A basket the strip emptied draws nothing and creates no pool; the
        // building counts as supplied for the tick (recovery below).
        std::array<float, resource_count> residual{};
        const bool unmet = any_need
            ? draw_goods_or_bid(w, reg, report, corp, body, b.tile, need, nullptr,
                                (grid_id != 0) ? &residual : nullptr, /*may_import=*/true)
            : false;

        bool on_grid = false;
        if (grid_id != 0)
            for (std::size_t r = 0; r < resource_count; ++r)
                if (residual[r] > 0.0f)
                {
                    on_grid = true;
                    break;
                }
        if (on_grid)
        {
            // The supply step waits for the grid's clear below.
            grid_waiting.push_back({ bid, corp, market_for_tile(w, b.tile), grid_id, residual, unmet });
            continue;
        }

        step_building(bid, b, unmet);
    }

    // BL-1230 — THE GRID CLEAR. Every shelf on a grid is one pool: the power its
    // generators listed last tick, wherever on the grid they listed it (the
    // one-tick latency of LOGISTICS.md § 3a). A market's shelf is on the grid of
    // its centre tile's province. Per (grid, good), the residual bids of every
    // wired building on the grid are filled together: in full when the pool
    // covers them, PRO RATA when it is short — so no building's id decides who
    // goes dark — and the pool is debited from each shelf in proportion to what
    // it held. Each fill is billed to the buyer's OWN market at its posted
    // price (the bid was placed there, `report.purchases` keyed (corp, own
    // market)); the shelf a unit came off was paid for when its seller listed.
    // std::map / ascending ids throughout: no hash order reaches a float sum.
    if (!grid_waiting.empty())
    {
        std::map<std::uint32_t, std::vector<entity_id>> shelves_on; // grid -> markets, ascending
        {
            std::vector<entity_id> mids;
            mids.reserve(w.markets.size());
            for (const auto& [mid, mc] : w.markets)
            {
                (void)mc;
                mids.push_back(mid);
            }
            std::sort(mids.begin(), mids.end());
            for (const entity_id mid : mids)
            {
                const entity_id centre = w.markets.at(mid).centre_tile;
                if (centre == null_entity)
                    continue;
                const std::uint32_t g = tile_power_grid(w, centre);
                if (g != 0)
                    shelves_on[g].push_back(mid);
            }
        }

        std::map<std::uint32_t, std::vector<std::size_t>> waiting_on; // grid -> grid_waiting idx
        for (std::size_t i = 0; i < grid_waiting.size(); ++i)
            waiting_on[grid_waiting[i].grid].push_back(i);

        for (const auto& [g, idxs] : waiting_on)
        {
            const auto sit = shelves_on.find(g);
            for (std::size_t r = 0; r < resource_count; ++r)
            {
                float asked = 0.0f;
                for (const std::size_t i : idxs)
                    asked += grid_waiting[i].residual[r];
                if (!(asked > 0.0f) || sit == shelves_on.end())
                    continue;
                float held = 0.0f;
                for (const entity_id mid : sit->second)
                    held += std::max(0.0f, w.markets.at(mid).inventory[r]);
                if (!(held > 0.0f))
                    continue;

                const bool  covered = held >= asked;
                const float fill    = covered ? 1.0f : held / asked;  // share of each bid met
                const float take    = covered ? asked / held : 1.0f;  // share of each shelf drawn
                for (const entity_id mid : sit->second)
                {
                    float& inv = w.markets.at(mid).inventory[r];
                    if (!(inv > 0.0f))
                        continue;
                    inv = covered ? std::max(0.0f, inv - inv * take) : 0.0f;
                }
                for (const std::size_t i : idxs)
                {
                    grid_wait& gw = grid_waiting[i];
                    const float want_r = gw.residual[r];
                    if (!(want_r > 0.0f))
                        continue;
                    const float got = covered ? want_r : want_r * fill;
                    if (got > 0.0f && gw.market != null_entity)
                        report.purchases[std::make_pair(gw.corp, gw.market)][r] += got;
                    gw.residual[r] = covered ? 0.0f : want_r - got;
                }
            }
        }

        // The deferred supply steps, ascending building id (the push order).
        for (const grid_wait& gw : grid_waiting)
        {
            bool unmet = gw.other_unmet;
            for (std::size_t r = 0; r < resource_count && !unmet; ++r)
                if (gw.residual[r] > 0.0f)
                    unmet = true;
            step_building(gw.building, w.buildings.at(gw.building), unmet);
        }
    }

    return out;
}


// ---------------------------------------------------------------------------
// BL-470 — the unit march pass
// ---------------------------------------------------------------------------

/// True iff `corp` is party to any declared hostility, either direction —
/// "being attacked mobilises too" (NR-344, BL-470's design). One pass over
/// the (small, corp-count-sized) set; membership only, so iteration order
/// over `w.corp_hostile_pairs` (a std::set, already sorted) cannot matter
/// here. Exposed (not file-local) so the march harness can assert the
/// mobilisation call directly rather than inferring it from a side effect
/// that does not exist yet (see run_unit_march's own doc comment).
bool corp_is_mobilised(const world& w, entity_id corp)
{
    for (const auto& [a, b] : w.corp_hostile_pairs)
        if (a == corp || b == corp)
            return true;
    return false;
}

// BL-1352: the march's visit order, ONE definition. Both the claim collector (which
// runs before the Logistic Point resolve, so the march can claim first) and the march
// pass itself walk this, so a claim and the spend it pays for cannot disagree about
// who goes first.
//
// Ascending unit id, same discipline as run_unit_upkeep, then NR-344's partition: a
// corp party to any declared hostility (either direction) has its units visited FIRST.
std::vector<entity_id> march_visit_order(const world& w)
{
    std::vector<entity_id> ids;
    ids.reserve(w.units.size());
    for (const auto& kv : w.units)
        ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());
    std::stable_sort(ids.begin(), ids.end(), [&](entity_id a, entity_id b) {
        const bool a_mob = corp_is_mobilised(w, w.units.at(a).owner);
        const bool b_mob = corp_is_mobilised(w, w.units.at(b).owner);
        return a_mob && !b_mob; // mobilised (true) sorts before peaceful (false)
    });
    return ids;
}

float march_days_per_tile(const military_capability_params& mil, uint16_t type)
{
    // An unknown roster type reads as Era -1 infantry — the "an unknown index is a
    // data problem, not a reason to make a unit free" tolerance resolve_unit_upkeep
    // already applies (unit_roster.cpp).
    const auto& table = unit_roster_table();
    if (type >= table.size())
        return mil.march_days_per_cls[static_cast<std::size_t>(unit_class::infantry)];
    const roster_row& r = table[type];
    // Speed keys on the LAND CLASS (Ben, 2026-10-28): every modern row declares one.
    // A pre-modern row declares none and marches by its Era -1 cls.
    if (r.land != k_land_class_from_cls)
    {
        const std::size_t i = static_cast<std::size_t>(r.land);
        return i < mil.march_days_per_land_class.size() ? mil.march_days_per_land_class[i] : 0.0f;
    }
    return mil.march_days_per_cls[static_cast<std::size_t>(r.cls)];
}

namespace {

/// The movement a unit gains in ONE DAY, in units of traversal cost: the reciprocal of
/// its days per plains tile. 0 = it cannot march.
float march_rate_per_day(const military_capability_params& mil, uint16_t type)
{
    const float days = march_days_per_tile(mil, type);
    return days > 0.0f ? 1.0f / days : 0.0f;
}

} // namespace

float unit_supply_need(const unit_component& u, const unit_upkeep_params& up)
{
    // THE SUPPLIES' QUANTITY (Ben, 2026-10-28; MILITARY.md § Upkeep, "Supply is drawn
    // where the unit stands"): the request is the quantity of the goods that keep the
    // unit in the field this quarter, as a shipment's draw is its cargo.
    //   - its upkeep goods: food rations and ordnance per head
    //     (`economy.military.unit_upkeep.goods_per_head`, `resolve_unit_upkeep`);
    //   - the manpower and equipment its HP refill draws while wounded: BL-1463 (MILITARY.md
    //     § Recruits) adds the quarter's refill plan, its recruits x `lp_per_recruit`,
    //     in `collect_supply_claims` - so that half is not computed here.
    if (u.count <= 0)
        return 0.0f;
    const unit_upkeep_draw d = resolve_unit_upkeep(u, up);
    float need = 0.0f;
    for (std::size_t r = 0; r < resource_count; ++r) // resource index order: a fixed sum
        if (d.goods[r] > 0.0f)
            need += d.goods[r];
    return need;
}

float unit_supply_weight(const unit_component& u, const unit_upkeep_params& up)
{
    // BL-1843 (LOGISTICS.md § A unit pays its haul from the nearest road): the supplies'
    // quantity, each good at its haul weight (`unit_supply_need`'s goods, weighted).
    if (u.count <= 0)
        return 0.0f;
    const unit_upkeep_draw d = resolve_unit_upkeep(u, up);
    float weight = 0.0f;
    for (std::size_t r = 0; r < resource_count; ++r) // resource index order: a fixed sum
        if (d.goods[r] > 0.0f)
            weight += d.goods[r] * lp_haul_weight(static_cast<resource_type>(r));
    return weight;
}

std::array<float, resource_count> unit_supply_goods(const unit_component& u, const unit_upkeep_params& up)
{
    if (u.count <= 0)
        return {};
    return resolve_unit_upkeep(u, up).goods;
}

float unit_supplies_haul_bill(world& w, lp_route_cache& routes, entity_id nation, entity_id tile,
                              const std::array<float, resource_count>& goods, float base_per_weight)
{
    float bill = 0.0f;
    for (std::size_t r = 0; r < resource_count; ++r) // resource order: a fixed sum
    {
        if (!(goods[r] > 0.0f))
            continue;
        const float hw = goods[r] * lp_haul_weight(static_cast<resource_type>(r));
        if (!shq_good(r))
        {
            bill += hw * base_per_weight;
            continue;
        }
        // THE BILL FOLLOWS THE DRAW (cold review, 2026-12-18): walk the sources nearest first
        // as shq_take does, each covering what it holds, so a near SHQ holding a sliver bills
        // the sliver at its rate and the rest at the next one's; what no SHQ holds bills nothing.
        // Per unit: two units at one SHQ may each be billed its stock (the draw serves the first).
        const float per_unit = hw / goods[r];
        float left = goods[r];
        for (const shq_source& s : shq_sources(w, &routes, nation, tile, r, /*any_body=*/false))
        {
            if (!(left > 0.0f))
                break;
            const float held = std::max(0.0f, w.shqs.at(s.market).stock[r]);
            const float q = std::min(left, held);
            bill += q * per_unit * s.per_weight;
            left -= q;
        }
    }
    return bill;
}

std::vector<lp_supply_claim> collect_supply_claims(world& w, const recipe_registry& reg)
{
    return collect_supply_claims(w, reg, plan_recruit_refills(w, reg), plan_wing_refills(w, reg));
}

std::vector<lp_supply_claim> collect_supply_claims(const world& w, const recipe_registry& reg,
                                                   const std::vector<recruit_refill>& plan,
                                                   const std::vector<wing_refill>& wing_plan)
{
    std::vector<lp_supply_claim> claims;
    if (w.units.empty() && wing_plan.empty())
        return claims;
    const unit_upkeep_params& up = reg.military().upkeep;
    // ASCENDING UNIT ID (Ben, 2026-10-28): the resolver serves the requests in the
    // order given, so the order is load-bearing when a pool runs short.
    std::vector<entity_id> ids;
    ids.reserve(w.units.size());
    for (const auto& kv : w.units)
        ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());
    for (const entity_id id : ids)
    {
        const unit_component& u = w.units.at(id);
        if (u.count <= 0)
            continue; // a dead unit asks for nothing (and is gone by the next day)
        lp_supply_claim c;
        c.unit = id;
        c.tile = u.position;
        c.need = unit_supply_need(u, up);
        c.weight = unit_supply_weight(u, up); // BL-1843: the bill's base
        c.goods  = unit_supply_goods(u, up);  // BL-1868: each hauled from its own SHQ
        // BL-1463: the refill's recruits, paid at the same road as the supplies. The
        // plan is ascending unit id, as this walk is: a lower_bound finds the row.
        const auto pit = std::lower_bound(plan.begin(), plan.end(), id,
            [](const recruit_refill& r, entity_id v) { return r.unit < v; });
        if (pit != plan.end() && pit->unit == id)
        {
            // BL-1423 (MILITARY.md § Upkeep: the supplies include "the recruits and
            // equipment that refill its HP"; the request is their quantity): each
            // recruit carries his share of the unit's kit, so a recruit's points are
            // the authored rate plus the quantity of that share.
            // BL-1748: per ELEMENT, the authored rate read per reference man, so a whole
            // unit's refill costs the points it did. BL-1843: each recruit's haul weight -
            // the man at the recruit weight, his kit at its goods' (recruits.hpp, the one
            // reading the plan prices too) - and his kit's credits, which the bill holds back
            // for every recruit it grants.
            float per_recruit = 0.0f;
            c.weight_per_recruit = refill_haul_weight_per_recruit(w, reg, u, &per_recruit);
            c.need          += static_cast<float>(pit->planned) * per_recruit;
            c.recruits       = pit->planned; // granted in whole recruits (bill_unit_supplies)
            c.lp_per_recruit = per_recruit;
            c.weight            += static_cast<float>(pit->planned) * c.weight_per_recruit;
            c.kit_cost_per_recruit = refill_kit_cost(w, u.owner, refill_goods_per_man(w, u));
        }
        // WHOSE POOL: THE UNIT'S OWN NATION'S, routed from its own sources - never the
        // ground's, which would fund an invasion out of the invaded nation's points.
        if (w.nations.find(u.owner) != w.nations.end()) // BL-1407: every unit is a nation's
            c.nation = u.owner;
        claims.push_back(c);
    }
    // BL-1463 (Ben, 2026-10-31): A WING REFILLS TOO. Each wing refilling this quarter
    // asks its planned air recruits x `lp_per_recruit`, routed from its airbase's tile -
    // the nearest road within 6 tiles (BL-1843), as a unit's supply is. Wings carry no supply
    // claim of their own (their upkeep draws goods at the airbase), so a wing claims
    // only while it refills, and a world with no wounded wing claims exactly as before.
    // Merged into the ONE ascending-id order the resolver serves (a wing's id is an
    // entity id like a unit's, never equal to one).
    if (!wing_plan.empty())
    {
        const float lp_per = reg.military().recruits.lp_per_recruit;
        for (const wing_refill& r : wing_plan)
        {
            lp_supply_claim c;
            c.unit           = r.wing;
            c.nation         = r.nation;
            c.tile           = r.tile;
            c.need           = static_cast<float>(r.planned) * lp_per;
            c.recruits       = r.planned;
            c.lp_per_recruit = lp_per;
            c.weight_per_recruit = lp_per * lp_recruit_haul_weight; // BL-1843
            c.weight             = static_cast<float>(r.planned) * c.weight_per_recruit;
            if (const auto wit = w.wings.find(r.wing); wit != w.wings.end())
                c.kit_cost_per_recruit = refill_kit_cost(w, r.nation, wing_refill_goods_per_recruit(reg, wit->second));
            claims.push_back(c);
        }
        std::stable_sort(claims.begin(), claims.end(),
                         [](const lp_supply_claim& a, const lp_supply_claim& b) { return a.unit < b.unit; });
    }
    return claims;
}

void bill_unit_supplies(world& w, const recipe_registry& reg, const std::vector<lp_supply_claim>& claims,
                        lp_route_cache& routes, lp_tick& out, bool charge)
{
    // BL-1843 (LP cost model; LOGISTICS.md § A unit pays its haul from the nearest road,
    // Ben 2026-12-06): THE SUPPLY BILL replaces the pool's supply share. Each claim, in the
    // order given (ascending unit id), is quoted by `lp_quote_unit` - the market centre by
    // road to the nearest road of its nation's network within 6 tiles, then off-road to the
    // unit - and billed `weight x per_weight` credits, paid out of its nation's purse up to
    // its uncommitted room (never into debt, BL-1407). The SHARE is what was paid over what
    // was billed, per-mille: an unpaid bill is a shortage, and the stocks refill at that
    // share (MILITARY.md § Carried supplies), visibly on the row. Past its roads, or with no
    // haul route, the share is 0. A claim of no weight is whole (share 1000).
    // @p charge false is a PREVIEW (the handoff's read, a harness): the purse is read, not
    // moved. Deterministic: ascending claims, ascending nation rows, no hash-order sum.
    lp_route_cache_prepare(w, &reg, routes);
    out.supplies.clear();
    out.supply_share.clear();
    for (lp_nation_row& r : out.nations)
    {
        r.supply_claim   = 0.0f;
        r.supply_granted = 0.0f;
    }
    const auto nation_row = [&](entity_id nation) -> lp_nation_row& {
        auto it = std::lower_bound(out.nations.begin(), out.nations.end(), nation,
                                   [](const lp_nation_row& r, entity_id v) { return r.nation < v; });
        if (it == out.nations.end() || it->nation != nation)
        {
            lp_nation_row row;
            row.nation = nation;
            it = out.nations.insert(it, row);
        }
        return *it;
    };
    std::map<entity_id, float> room; // nation -> purse room left this pass
    std::map<entity_id, float> gated; // nation -> the refill's purse room (`purse_room_of`) left this pass
    constexpr float k_share_eps = 1e-5f; // the share's one relative tolerance (as before)
    for (const lp_supply_claim& c : claims)
    {
        lp_supply_row sr;
        sr.unit   = c.unit;
        sr.nation = c.nation;
        sr.tile   = c.tile;
        if (!(c.weight > 0.0f))
        {
            sr.share_permille     = 1000;
            sr.recruits_delivered = std::max(0, c.recruits); // a bill of nothing is paid whole
            sr.cover              = 1.0f;
            out.supplies.push_back(sr);
            out.supply_share[sr.unit] = sr.share_permille;
            continue;
        }
        sr.share_permille = 0;
        if (c.nation != null_entity && w.tiles.find(c.tile) != w.tiles.end())
        {
            const lp_unit_quote uq = lp_quote_unit(w, routes, c.nation, c.tile);
            sr.paid_tile  = uq.road_tile;
            sr.draw_steps = uq.steps;
            if (uq.quote.reachable && std::isfinite(uq.quote.per_weight))
            {
                sr.cover = 1.0f;
                // BL-1868 (MARKETS.md § The one held stock): the supplies hauled each from
                // where they come - a military good from the nearest SHQ holding it - and the
                // recruits (men and kit) at the unit quote's own market, as before. A claim
                // naming no goods (a wing's refill) is the quote's alone.
                const float recruit_w = c.recruits > 0 ? static_cast<float>(c.recruits) * c.weight_per_recruit : 0.0f;
                bool named = false;
                for (const float q : c.goods)
                    named = named || q > 0.0f;
                const float bill = named
                    ? unit_supplies_haul_bill(w, routes, c.nation, c.tile, c.goods, uq.quote.per_weight)
                          + recruit_w * uq.quote.per_weight
                    : c.weight * uq.quote.per_weight;
                sr.need = bill;
                // NR-1370: the gate held the units' bill back before any producer; it is
                // theirs to pay from, on top of the room the producers left.
                float held_for_units = 0.0f;
                if (charge)
                    if (const auto lit = w.state_ledger.find(c.nation); lit != w.state_ledger.end())
                        held_for_units = lit->second.unit_supply_reserved;
                auto rit = room.find(c.nation);
                if (rit == room.end())
                    rit = room.emplace(c.nation, std::max(0.0f, purse_room_ungated_of(w, c.nation)) + held_for_units).first;
                float paid = std::min(bill, rit->second);
                const float ratio = bill > 0.0f ? std::clamp(paid / bill, 0.0f, 1.0f) : 1.0f;
                sr.share_permille = ratio >= 1.0f - k_share_eps
                    ? 1000
                    : std::min(1000, static_cast<int>(std::floor((ratio + k_share_eps) * 1000.0f)));
                // Under the settle's surplus cap the refill's room stays the gated purse alone:
                // the hold came out of the ungated treasury (the chest included), and a recruit's
                // kit is bought through `purse_room_of` (BL-1452's one purse gate).
                auto git = gated.find(c.nation);
                if (git == gated.end())
                    git = gated.emplace(c.nation, std::max(0.0f, purse_room_of(w, c.nation))
                                                      + (w.settle_build_gate ? 0.0f : held_for_units)).first;
                // BL-1463: the refill arrives in WHOLE recruits at this share; the bill for
                // the fraction of a recruit nobody receives is not paid.
                if (c.recruits > 0)
                    sr.recruits_delivered = static_cast<int>(
                        static_cast<int64_t>(c.recruits) * sr.share_permille / 1000);
                float held = 0.0f; // the granted recruits' kit credits, held back for the buy
                if (c.recruits > 0 && bill > 0.0f)
                {
                    const float haul_each    = c.weight_per_recruit * uq.quote.per_weight;
                    const float recruit_bill = static_cast<float>(c.recruits) * haul_each;
                    // The supplies' part of what the share paid.
                    const float supplies_paid = paid * std::clamp(1.0f - recruit_bill / bill, 0.0f, 1.0f);
                    // BL-1843 (MILITARY.md § Land: "receives the whole recruits its granted
                    // share pays for, each with his equipment"): a recruit is granted only
                    // when the purse room a refill's kit is bought from (`purse_room_of`,
                    // after what this pass has already taken) covers his haul AND his kit,
                    // so the haul is never charged for a man who cannot then be equipped.
                    const float each = haul_each + std::max(0.0f, c.kit_cost_per_recruit);
                    if (each > 0.0f)
                    {
                        const float g = std::max(0.0f, git->second - supplies_paid);
                        sr.recruits_delivered = std::min<int>(sr.recruits_delivered,
                            static_cast<int>(std::floor(g / each + k_share_eps)));
                    }
                    paid = supplies_paid + static_cast<float>(sr.recruits_delivered) * haul_each;
                    held = static_cast<float>(sr.recruits_delivered) * std::max(0.0f, c.kit_cost_per_recruit);
                }
                sr.granted   = paid;
                rit->second  = std::max(0.0f, rit->second - paid - held);
                git->second  = std::max(0.0f, git->second - paid - held);
                if (charge && paid > 0.0f)
                {
                    if (float* purse = purse_of(w, c.nation); purse != nullptr)
                        *purse -= paid; // a sink: paid to nobody
                    w.state_ledger[c.nation].haul += paid; // rule 6, "Surfaced"
                }
            }
            lp_nation_row& r = nation_row(c.nation);
            r.supply_claim   += sr.need;
            r.supply_granted += sr.granted;
        }
        out.supplies.push_back(sr);
        out.supply_share[sr.unit] = sr.share_permille;
    }
}

lp_tick preview_supply_bills(world& w, const recipe_registry& reg, const std::vector<lp_supply_claim>& claims,
                             bool charge)
{
    lp_tick t = resolve_logistic_points(w);
    lp_route_cache routes;
    bill_unit_supplies(w, reg, claims, routes, t, charge);
    return t;
}

float march_hop_cost(const world& w, const recipe_registry& reg, const unit_component& u,
                     const tile_component& to, entity_id to_id, const tile_component& from)
{
    return march_hop_cost(w, reg.military(), u.type, u.owner, u.position, from, to_id, to);
}

float march_hop_cost(const world& w, const military_capability_params& mil, uint16_t type,
                     entity_id owner, entity_id from_id, const tile_component& from,
                     entity_id to_id, const tile_component& to)
{
    const int march_side = road_side_between(w, from_id, to_id);
    float step_cost = edge_traversal_cost(from, to, march_side);
    // BL-1455 (MILITARY.md § Terrain and the classes): the class's MOVE row on the
    // destination tile multiplies the hop's days - a dismount folded in as foot
    // infantry's days over the class's own. Exactly 1.0 on ground no row names.
    {
        const float move = terrain_class_effects_for_type(mil, type, to).move;
        if (move != 1.0f)
            step_cost *= move;
    }
    // BL-1449 (MILITARY.md § Air): air superiority SLOWS the side that lacks
    // it — a step into a province where the marcher's share is short costs up
    // to (1000 + march_slow) per-mille. Exactly 1000 (the unchanged path) when
    // no superiority is flown anywhere.
    if (!w.air_superiority.empty())
    {
        const int slow = air_march_cost_permille(w, mil, owner, to_id);
        if (slow != 1000)
            step_cost *= static_cast<float>(slow) / 1000.0f;
    }
    return step_cost;
}

float march_hop_fraction(const world& w, const recipe_registry& reg, const unit_component& u,
                         float day_fraction)
{
    if (u.order.dest == null_entity || u.order.next_index >= u.order.path.size())
        return -1.0f;
    const auto from = w.tiles.find(u.position);
    const entity_id next_id = u.order.path[u.order.next_index];
    const auto to = w.tiles.find(next_id);
    if (from == w.tiles.end() || to == w.tiles.end() || to->second.body != from->second.body)
        return -1.0f;
    const float rate = artillery_march_rate(w, reg, u, march_rate_per_day(reg.military(), u.type)); // BL-1643
    if (rate <= 0.0f)
        return -1.0f;
    const float cost = march_hop_cost(w, reg, u, to->second, next_id, from->second);
    if (cost <= 0.0f)
        return 0.0f; // a free hop: tomorrow's walk takes it whole
    return std::clamp((u.order.progress + rate * day_fraction) / cost, 0.0f, 1.0f);
}

bool march_glide_point(const world& w, const recipe_registry& reg, const unit_component& u,
                       float day_fraction, entity_id& from, entity_id& to, float& t)
{
    if (u.order.dest == null_entity || u.order.next_index >= u.order.path.size())
        return false;
    const float rate = artillery_march_rate(w, reg, u, march_rate_per_day(reg.military(), u.type)); // BL-1643
    if (rate <= 0.0f)
        return false;
    unit_component probe = u; // the hop price reads the unit's position: walk a copy
    float budget = u.order.progress + rate * std::clamp(day_fraction, 0.0f, 1.0f);
    entity_id walked_from = null_entity, walked_to = null_entity; // the last hop walked whole
    for (std::size_t i = u.order.next_index; i < u.order.path.size(); ++i)
    {
        const entity_id next_id = u.order.path[i];
        const auto cur = w.tiles.find(probe.position);
        const auto nxt = w.tiles.find(next_id);
        if (cur == w.tiles.end() || nxt == w.tiles.end() || nxt->second.body != cur->second.body)
        {
            if (walked_to == null_entity)
                return false;
            from = walked_from; // drawn at the end of the last hop it could walk
            to   = walked_to;
            t    = 1.0f;
            return true;
        }
        const float cost = march_hop_cost(w, reg, probe, nxt->second, next_id, cur->second);
        const bool last = i + 1 >= u.order.path.size();
        if (!last && (cost <= 0.0f || budget + 1e-6f >= cost))
        {
            budget -= std::max(cost, 0.0f);
            walked_from    = probe.position;
            walked_to      = next_id;
            probe.position = next_id;
            continue;
        }
        from = probe.position;
        to   = next_id;
        t    = cost > 0.0f ? std::clamp(budget / cost, 0.0f, 1.0f) : 0.0f;
        return true;
    }
    return false;
}

unit_march_tick run_unit_march(world& w, const recipe_registry& reg, int day_tick,
                               const std::vector<entity_id>* hold_today)
{
    unit_march_tick out;
    if (w.units.empty())
        return out;

    std::vector<entity_id> ids = march_visit_order(w);

    // A DEFENDER STEPS LAST, AND AIMS WHERE THE ENEMY NOW STANDS (MILITARY.md § Defend
    // province). Every unit on a defend order is visited after every other unit, the
    // visit order kept within each group, and the defenders re-aim (`advance_defenders`)
    // just before the first of them steps. A defender aimed at the tile a pushing stack
    // stood on at dawn would otherwise walk onto the tile it just left, every day, and
    // the two would never meet.
    const auto first_defender = std::stable_partition(ids.begin(), ids.end(), [&](entity_id id) {
        return w.units.at(id).defend_province == no_province;
    });
    const std::size_t defenders_from = static_cast<std::size_t>(first_defender - ids.begin());

    const military_capability_params& mil = reg.military();

    // A unit in a live battle does not march: walking away from contact is a
    // priced withdrawal, never a march (MILITARY.md § Marching). Its order, if it
    // has one, waits until the fight releases it.
    std::set<entity_id> fighting = units_in_live_battles(w);
    // BL-1750 (MILITARY.md § Battles, "The field"): a stack that won its field today walks
    // its advance from tomorrow - held today, as a unit in a battle holds.
    if (hold_today != nullptr)
        fighting.insert(hold_today->begin(), hold_today->end());

    // ONE NATION PER TILE (Ben, 2026-10-27). Who stands where, kept current as units
    // step: tile -> owner -> standing units there. Built in ascending unit id.
    std::map<entity_id, std::map<entity_id, int>> occupancy;
    // A RETREAT WALKS (Ben, 2026-11-27): of those, the units walking a retreat off the
    // tile. A tile whose holder has only such units there is being vacated: a march onto
    // it waits for it to clear - it neither attacks the retreating units nor steps on.
    std::map<entity_id, std::map<entity_id, int>> leaving;
    for (const auto& [uid, uu] : w.units)
        if (uu.count > 0 && uu.position != null_entity)
        {
            ++occupancy[uu.position][uu.owner];
            if (uu.order.retreat || (uu.order.leaving != null_entity && uu.order.leaving == uu.position))
                ++leaving[uu.position][uu.owner]; // a retreat, or a unit breaking off a battle here
        }
    const auto vacating = [&](entity_id tile, entity_id holder) {
        const auto o = occupancy.find(tile);
        const auto l = leaving.find(tile);
        if (o == occupancy.end() || l == leaving.end())
            return false;
        const auto on = o->second.find(holder);
        const auto ln = l->second.find(holder);
        return on != o->second.end() && ln != l->second.end() && on->second > 0 && on->second == ln->second;
    };
    const auto foreign_holder = [&](entity_id tile, entity_id owner, bool hostile_first) {
        // The nation holding @p tile against @p owner: one nation per tile, so at
        // most one in a world that keeps the rule; should two ever stand there, a
        // hostile one answers first, then the lowest id.
        entity_id found = null_entity;
        const auto it = occupancy.find(tile);
        if (it == occupancy.end())
            return found;
        for (const auto& [o, n] : it->second)
        {
            if (o == owner || n <= 0)
                continue;
            if (!hostile_first || is_hostile(w, owner, o))
                return o;
            if (found == null_entity)
                found = o;
        }
        return found;
    };
    const auto blocked_for = [&](entity_id owner) {
        std::set<entity_id> out;
        for (const auto& [t, owners] : occupancy)
            for (const auto& [o, n] : owners)
                if (o != owner && n > 0) { out.insert(t); break; }
        return out;
    };
    std::vector<tile_attack> attacks;
    bool occupation_batch = false; // BL-1502: the fronts re-anchor once, after the pass

    for (std::size_t vi = 0; vi < ids.size(); ++vi)
    {
        const entity_id id = ids[vi];
        if (vi == defenders_from)
            (void)advance_defenders(w, reg); // the re-aim, against where today's steps left them
        unit_component& u = w.units.at(id);
        if (u.order.dest == null_entity)
            continue; // halted / never ordered
        if (fighting.count(id) != 0)
            continue; // in a battle: it holds
        if (unit_out_of_fuel(u) && !u.order.retreat)
            continue; // BL-1678: its fuel is gone - it holds, its order kept, until resupplied
                      // (a retreat's one hop is walked whatever the fuel, Ben 2026-11-27)

        ++out.marching;

        // ONE DAY'S MOVEMENT (BL-1445): 1 / the class's days per plains tile, in units of
        // traversal cost. An unknown roster type reads as Era -1 infantry
        // (`march_days_per_tile`).
        // BL-1643: a self-propelled battery keeps its front's pace (artillery_march_rate).
        const float rate = artillery_march_rate(w, reg, u, march_rate_per_day(mil, u.type));
        if (rate <= 0.0f)
            continue; // this class cannot march under the authored data

        // MOVEMENT TAKES NO LOGISTIC POINTS (Ben, 2026-10-28; MILITARY.md § Marching): a
        // march is paid in days, never in points, so an order given mid-quarter moves at
        // once and nothing halts it but the ground. What a unit costs the network is its
        // supply, drawn once a quarter at the closest road (`collect_supply_claims`).
        float points = u.order.progress + rate; // today's movement, the bank included
        u.order.progress = 0.0f;

        // TERRAIN AND THE CLASSES (BL-1455; MILITARY.md § Terrain and the classes): the
        // class's wall - ground it cannot enter without a road - for every re-path below.
        // BL-1466 (MILITARY.md § Domains and traversal): and the class's DOMAIN wall, so
        // a re-path never routes a land class over water (Ben, 2026-11-09), bridges excepted.
        const std::function<bool(const tile_component&)> wall =
            march_wall(u.type, class_wall(mil, u.type));

        // Walked until the bank no longer covers the next hop (the else branch below
        // banks it and stops) - NOT while the bank is positive: a unit that steps onto
        // the tile beside a hostile stack with exactly nothing left registers its
        // attack TODAY, the day it got there (MILITARY.md § Battles ruling 3), whatever
        // its speed's rounding leaves in the bank.
        while (u.order.next_index < u.order.path.size())
        {
            const auto cur_it  = w.tiles.find(u.position);
            const entity_id next_id = u.order.path[u.order.next_index];
            const auto next_it = w.tiles.find(next_id);

            // A step is INVALIDATED when its tile is gone, or (defensive —
            // tiles/bodies never actually change post-generation in this
            // engine today, so this cannot fire in play; it is the guard the
            // design calls for and the determinism harness exercises
            // directly) the next hop is no longer on the same body as the
            // unit. Recompute ONCE from the CURRENT position to the SAME
            // dest — never a per-tick Dijkstra, only on an actual block.
            // BL-1455: a next hop the class cannot enter (a road lost since the order
            // was given) invalidates the step the same way, and re-paths around the wall.
            const bool blocked = (cur_it == w.tiles.end()) || (next_it == w.tiles.end())
                                || (next_it->second.body != cur_it->second.body)
                                || (wall && wall(next_it->second));
            if (blocked)
            {
                if (cur_it == w.tiles.end())
                {
                    u.order = movement_order{}; // the unit's own tile is gone — nothing to recompute from
                    break;
                }
                const std::vector<entity_id> rp =
                    march_path(w, cur_it->second.body, u.position, u.order.dest, {}, &wall, &mil, &u);
                ++out.recomputed;
                if (rp.size() < 2)
                {
                    u.order = movement_order{}; // no route remains — order dissolves, not a crash
                    break;
                }
                movement_order mo;
                mo.dest = u.order.dest;
                mo.path = rp; // travel order already (march_path)
                mo.next_index = 1;
                mo.progress   = 0.0f;
                mo.retreat    = u.order.retreat;
                mo.leaving    = u.order.leaving;
                u.order = mo;
                continue; // re-evaluate the loop condition against the fresh path
            }

            // ONE NATION PER TILE (Ben, 2026-10-27; MILITARY.md § Marching). A step
            // onto a tile another nation's units hold is never taken as a move.
            if (const entity_id holder = foreign_holder(next_id, u.owner, true); holder != null_entity)
            {
                if (u.order.retreat)
                {
                    // A retreat never attacks: another nation took the tile first, so the
                    // unit stands where it is and the retreat ends (Ben, 2026-11-27).
                    u.order = movement_order{};
                    break;
                }
                if (vacating(next_id, holder))
                {
                    // Its holder's units there are all walking a retreat off it: wait for
                    // the tile to clear, the day's points banked (Ben, 2026-11-27).
                    u.order.progress = std::max(0.0f, points);
                    break;
                }
                if (is_hostile(w, u.owner, holder))
                {
                    // AN ATTACK, wherever on the path it meets the stack: the march
                    // stops on the tile it stands on, and the battle opens over the
                    // defender's tile once every unit has moved (open_tile_battles).
                    // The order rides with the attack: only the battle it opens spends
                    // it, so a refused open (the stack walked off later in this pass)
                    // hands it back rather than leaving the unit idle.
                    attacks.push_back({ next_id, u.owner, holder, id, u.order });
                    u.order = movement_order{};
                    ++out.attacks;
                    break;
                }
                // BLOCKED: re-path around every foreign stack, once; with no path
                // (or none whose next step is clear) the order clears.
                ++out.recomputed;
                ++out.blocked;
                const std::vector<entity_id> rp =
                    march_path(w, cur_it->second.body, u.position, u.order.dest, blocked_for(u.owner),
                               &wall, &mil, &u);
                if (rp.size() < 2 || foreign_holder(rp[1], u.owner, false) != null_entity)
                {
                    u.order = movement_order{};
                    break;
                }
                const entity_id dest = u.order.dest;
                u.order            = movement_order{};
                u.order.dest       = dest;
                u.order.path       = rp;
                u.order.next_index = 1;
                continue; // the banked points are spent below, against the fresh path
            }

            // THE ONE HOP PRICE the floods use (`edge_traversal_cost`, BL-1340): the mean
            // of the two nodes, the crossing's road tier, its river discount, and a
            // bridged water node at its deck — so a unit marching over a bridge pays the
            // road, as a convoy does, and neither invents a second model.
            const float step_cost =
                march_hop_cost(w, reg, u, next_it->second, next_id, cur_it->second);
            if (step_cost <= 0.0f || points + 1e-6f >= step_cost)
            {
                points -= step_cost;
                // No price per hop: the active Logistic Point draw, and the credits it
                // is priced in, moved to the unit's supply (Ben, 2026-10-28; since BL-1843
                // its haul bill, `bill_unit_supplies`). Movement pays nothing.
                if (u.count > 0)
                {
                    --occupancy[u.position][u.owner];
                    ++occupancy[next_id][u.owner];
                    if (u.order.retreat || (u.order.leaving != null_entity && u.order.leaving == u.position))
                        --leaving[u.position][u.owner]; // it has left the tile
                }
                u.position = next_id;
                // BL-1502 (MILITARY.md § Occupation): at war, the ground it enters.
                if (u.count > 0)
                    (void)occupy_on_entry(w, u.owner, u.type, next_id, occupation_batch);
                // BL-1453 (MILITARY.md § Recon): the day it came onto this tile, which
                // the opening's "only haste attacks blind" test reads.
                u.tile_since_day = day_tick >= 0 ? day_tick : w.current_day_tick;
                ++u.order.next_index;
                // Every march goes to a TILE and ends on it (Ben, 2026-10-27): the
                // province grain BL-511 gave the march is retired, so the arrival
                // check below is the path's end and nothing else.
            }
            else
            {
                u.order.progress = std::max(0.0f, points); // bank the remainder for tomorrow
                break;
            }
        }

        if (u.order.dest != null_entity && u.order.next_index >= u.order.path.size())
        {
            u.order = movement_order{}; // arrived — order clears itself
            ++out.arrived;
        }
    }

    if (occupation_batch)
        reanchor_fronts(w); // BL-1502: so a save today holds no key on a moved front

    // THE ATTACKS THIS PASS REGISTERED open now, after every unit has moved, in
    // (tile, attacker, defender) order — so which battle claims an adjacent stack
    // first is a property of the ids, never of the visit order.
    if (!attacks.empty())
        out.battles_opened = open_tile_battles(w, day_tick >= 0 ? day_tick : w.current_day_tick,
                                               std::move(attacks), reg.military().recon);

    return out;
}

namespace {

/// STARVATION RUNS FROM THE HANDOFF (Ben, 2026-10-29; MILITARY.md § Carried supplies):
/// is @p day_tick a day of the campaign rather than of the pre-game settle? Keyed on the
/// ONE day-stamp base (`military_quarter_day_base`): a quarter closed by econ tick T
/// stamps its days base(T) + 1 .. base(T) + 90, so the settle's twelve (T = 0..11) end
/// on base(12) itself, and every live day - the app's day loop and the headless catch-up
/// alike - is stamped strictly above it. A negative stamp reads the world's day tick,
/// as the march does.
bool carried_supplies_live(const world& w, int day_tick)
{
    const int stamp = day_tick >= 0 ? day_tick : w.current_day_tick;
    return stamp > military_quarter_day_base(k_campaign_settle_ticks);
}

/// Is there anything for a military day to do? A unit with an order or a front, or a
/// live battle. Nothing else issues a march between economy ticks on a headless path
/// (the scorers are quarterly), so a quarter that goes quiet stays quiet.
bool military_active(const world& w, const recipe_registry& reg, int day_tick)
{
    // BL-1430: a ship keeps the day walking (MILITARY.md § Sea); BL-1530: so does a port closed
    // by a ship that has gone, or nothing would ever open it.
    if (!w.ships.empty() || !w.closed_ports.empty())
        return true;
    if (!w.battles.empty())
        return true;
    for (const auto& [uid, u] : w.units) // a pure any-of: walk order cannot reach it
        if (u.order.dest != null_entity || u.front != null_entity || u.count <= 0)
            return true;
    // BL-1504: a defender reacts the day a hostile stack stands in its province, or walks
    // home; at its post in a quiet province it keeps no day walking.
    if (defenders_awake(w))
        return true;
    // BL-1643: a battery with a hostile unit in range fires today.
    if (carried_supplies_live(w, day_tick) && artillery_fire_pending(w, reg))
        return true;
    // BL-1445: out-of-contact recovery is daily, so a day with a unit still
    // recovering is a day with something to do (no battle is live here, so every
    // unit is out of contact).
    // BL-1452: so is a day on which some unit's carried stocks still move (an
    // under-supplied or starving unit, or one refilling).
    // In the settle the stocks are held full, so they keep no day walking.
    return recovery_pending(w)
        || (carried_supplies_live(w, day_tick)
            && carried_supplies_pending(w, reg.military().supplies, &reg.military()));
}

} // namespace

military_day_result run_military_day(world& w, const recipe_registry& reg, int day_tick)
{
    military_day_result out;
    if (!military_active(w, reg, day_tick))
        return out;

    // THE FRONTS FIRST, after yesterday's musters and before today's battles, so a
    // front's orders are issued against today's contacts: a unit already in a battle
    // is left alone, and the orders issued here are walked by today's march, after
    // the battles — the "fight before you march out" rule every order obeys. Daily,
    // because a march now completes in days and a front must be able to send a unit
    // on the day its last one ends (0.01 ms a call on a generated world,
    // fronts_harness). Skipped outright when no unit is assigned: the re-anchor it
    // would run is then only the cache, which the economy step's own re-anchor keeps.
    bool any_front = false;
    for (const auto& [uid, u] : w.units) // a pure any-of
        if (u.front != null_entity) { any_front = true; break; }
    if (any_front)
        advance_fronts(w, reg);
    // BL-1504 (MILITARY.md § Defend province): the same place, the same reason.
    advance_defenders(w, reg);
    // Ben, 2026-11-14 ("in daily intervals"): the rivals' declaration check, on a day the
    // military walks - after the fronts have placed today's units, before today's battles.
    score_nation_declarations_day(w, reg);

    // BL-1452: the units in contact at the day's start fight today's rounds, so they
    // spend ammunition and battle-worn equipment today (read before the battles, which
    // may end and release them).
    const std::set<entity_id> fought = units_in_live_battles(w);
    out.battles = run_battles(w, reg, day_tick);
    // BL-1430 (MILITARY.md § Sea): the ships' day, on the same step. Nothing it does reaches
    // a land unit, so its place among the land passes decides nothing about them.
    out.sea = run_sea_day(w, reg, day_tick);
    // BL-1428 (RELATIONS.md § 7): today's battles between war parties feed the war's
    // battles score and each side's exhaustion, and exhaustion's morale ceiling.
    // A no-op with no wars.
    note_war_battles(w, out.battles);
    // BL-1643 (MILITARY.md § Artillery fires shells): THE DAY'S BOMBARDMENT, after the
    // battles (a battery in one fights in it) and before the disband, so a unit the shells
    // take to no men goes today as a battle-killed one does. Live days only, as starvation:
    // the settle's wars keep no battery firing.
    if (carried_supplies_live(w, day_tick))
    {
        out.artillery = run_artillery_day(w, reg, fought);
        // The shells' losses count as a battle's toward the war (MILITARY.md § Artillery
        // fires shells): the same battle inputs and exhaustion path the battles feed.
        std::vector<war_losses> shelled;
        shelled.reserve(out.artillery.losses.size());
        for (const artillery_loss& l : out.artillery.losses) // battery id order
            shelled.push_back({ l.firer, l.struck, 0, l.men });
        note_war_losses(w, shelled);
    }
    // THE CARRIED SUPPLIES' DAY (BL-1452; MILITARY.md § Carried supplies): after the
    // rounds that read the stocks, drain and refill them at the unit's road share, and
    // starve a unit with no food - before the disband, so a unit starvation takes to
    // zero men is removed today as a battle-killed one is. Live days only: the settle
    // keeps every stock full.
    if (carried_supplies_live(w, day_tick))
        out.supplies = run_carried_supplies_day(w, reg.military().supplies, fought, &reg.military());
    // A UNIT A BATTLE KILLS IS REMOVED THE SAME DAY (Ben, 2026-10-28; MILITARY.md
    // § Marching), by the one disband path the upkeep pass also runs, so it never
    // stands on its tile blocking today's march.
    out.disbanded = disband_orphaned_units(w);
    // BL-1737 (MILITARY.md § Army groups): a group whose last unit fell today ends today.
    prune_army_groups(w);
    out.march   = run_unit_march(w, reg, day_tick, &out.battles.advancing); // BL-1750
    // OUT OF CONTACT, READINESS AND MORALE RECOVER DAILY (Ben, 2026-10-28), after the
    // march, so a unit whose march opened a battle today is in contact and does not.
    recover_out_of_contact(w);
    // BL-1868 (MARKETS.md § The one held stock): a centre that changed hands today loses its
    // SHQ's stock today - before tomorrow's draws could reach it.
    sync_shqs(w);
    return out;
}

namespace {
/// One space day: the units (transit, docks), the rockets in flight, the battles, then the debris
/// (BL-1595 / BL-1597 / BL-1598). Every step on empty stores does nothing.
/// @p losses: the rockets the day destroyed are appended when given (BL-1925).
void run_space_day(world& w, const recipe_registry& reg, std::vector<rocket_loss>* losses)
{
    space_unit_day_report   ud;
    space_battle_day_report bd;
    run_space_unit_day(w, reg.space_units(), reg.stations(), &ud);
    rocket_day_report rd;
    run_rocket_day(w, reg, &rd); // BL-1920: the rockets in flight
    if (losses != nullptr)
        losses->insert(losses->end(), rd.losses.begin(), rd.losses.end());
    run_space_battle_day(w, reg.space_units(), reg.stations(), reg.space_battles(), &bd);
    run_space_strike_day(w, reg.space_battles()); // BL-1599: standing bombard orders and battery fire
    run_space_debris_day(w, reg.space_debris(), ud, bd);
    run_space_firsts(w, reg.research()); // BL-1606 (ERAS.md § Firsts): the day's deeds, read last
}
} // namespace

namespace
{
/// BL-1704: the fewest days until a muster or a refit next completes, so the day walk's
/// skip stops on that day; INT_MAX when nothing is raising. A finished muster waiting on a
/// foreign stack (at zero days) is retried every day.
int days_to_next_raise(const world& w)
{
    int n = std::numeric_limits<int>::max();
    for (const muster_order& m : w.musters)
        n = std::min(n, std::max(1, m.days_remaining));
    for (const auto& [uid, u] : w.units) // a pure minimum: walk order cannot reach it
        if (unit_refitting(u))
            n = std::min(n, std::max(1, u.refit_days));
    return n;
}

/// BL-1704 (raising ticks daily; MILITARY.md § The muster interface): @p days of raising,
/// closing on the day stamped @p last_day_stamp. Musters before refits, as the monthly step
/// ran them.
void advance_raising(world& w, int days, int last_day_stamp)
{
    if (!w.musters.empty())
        advance_musters_days(w, days, last_day_stamp);
    advance_refits_days(w, days);
}
} // namespace

int advance_quarter_to(world& w, const recipe_registry& reg, int day_in_quarter,
                       int quarter_first_day_tick, std::vector<battle_dispatch>* dispatches,
                       std::vector<rocket_loss>* rocket_losses)
{
    const int q    = k_construction_quarter_days;
    const int to   = std::clamp(day_in_quarter, 0, q);
    const int from = std::clamp(w.construction_quarter_day, 0, q);
    if (to <= from)
        return 0;
    // Day by day: construction's day d, then the military's — so a road a site
    // completes on day d is under the march from that day on, on every path alike.
    for (int d = from + 1; d <= to; ++d)
    {
        // BL-1595 (SPACE_FLEETS.md § Where a space unit is): the space units' day -
        // transit counts down, docked units repair. Independent of the ground's day,
        // so its place in the day is free; an empty store does nothing.
        // BL-1597 (SPACE_FLEETS.md § Battles): then the battles at the nodes - fought
        // after the day's arrivals, so a fleet that arrives joins the day's fire.
        // BL-1598 (SPACE_ASSETS.md § Debris): then the debris - the battles' wrecks
        // deposited, the units at (and passing through) a fouled node damaged.
        run_space_day(w, reg, rocket_losses);
        if (!military_active(w, reg, quarter_first_day_tick + d))
        {
            // BL-1704: the skip stops on the day a muster or refit completes, since a
            // unit raised then may give the military something to walk from tomorrow.
            const int last = static_cast<int>(std::min<long long>(to, static_cast<long long>(d) - 1 + days_to_next_raise(w)));
            // The space units walk the days the skip below jumps, one at a time.
            // (Stations count: two hostile defended stations at one node fight.)
            // BL-1923: so does a rocket in flight.
            for (int k = d + 1; k <= last && (!w.space_units.empty() || !w.stations.empty() || !w.rocket_flights.empty()); ++k)
            {
                // The space day reads the day's own calendar (a Lander's pad stamps its
                // completion), so construction closes the day before it, as the walk above does.
                advance_construction_to(w, reg, k - 1);
                run_space_day(w, reg, rocket_losses);
            }
            // Nothing military left to walk: construction takes the rest in one call,
            // which walks the identical days (advance_construction_to is days-outer).
            advance_construction_to(w, reg, last);
            // BL-1428: no unit moves and no battle runs on the days skipped, so each
            // party's field share is today's for all of them — charged in one call.
            accumulate_war_field_days(w, last - d + 1);
            advance_raising(w, last - d + 1, quarter_first_day_tick + last);
            d = last; // the loop's ++d resumes the walk the day after
            continue;
        }
        advance_construction_to(w, reg, d);
        military_day_result r = run_military_day(w, reg, quarter_first_day_tick + d);
        // BL-1428 (RELATIONS.md § 7, "each day its units stand in the field"): the
        // day's positions, after its march, count one day.
        accumulate_war_field_days(w, 1);
        // BL-1704: the day closes with its raising; a unit raised today is sent by a
        // front from tomorrow, as it was from the next month before.
        advance_raising(w, 1, quarter_first_day_tick + d);
        if (dispatches != nullptr)
            dispatches->insert(dispatches->end(),
                               std::make_move_iterator(r.battles.dispatches.begin()),
                               std::make_move_iterator(r.battles.dispatches.end()));
    }
    return to - from;
}

// inject_substrate_demand (BL-078) was removed by BL-365: the abstract
// nation-substrate demand/supply injection is replaced entirely by real
// background corporations (corporation_generation.cpp's
// generate_background_firms) trading through the normal recipe/workforce/
// market pipeline. See docs/economy/MARKETS.md.

centre_growth_reading centre_growth_from(float staples_fill, float upper_fill, bool recorded,
                                         float habitability, float qualification,
                                         const growth_params& gp)
{
    // POPULATION_GROWTH_RATE (Ben, 2026-11-10; POPULATION.md § Growth, decline and
    // razing, "Growth is a rate, anchored on Earth's history").
    centre_growth_reading r;
    r.recorded      = recorded;
    r.staples_fill  = staples_fill;
    r.upper_fill    = std::clamp(upper_fill, 0.0f, 1.0f);
    r.habitability  = habitability;
    r.qualification = std::clamp(qualification, 0.0f, 1.0f);
    r.staples_ok    = staples_fill >= gp.growth_met_threshold;
    r.hab_ok        = habitability >= 0.5f;
    // The demographic transition: a straight line from the raw base at q = 0 to
    // the qualified base at q = 1.
    r.base_rate  = gp.base_rate_raw + (gp.base_rate_qualified - gp.base_rate_raw) * r.qualification;
    r.bonus_rate = r.base_rate * gp.consumer_bonus * r.upper_fill;
    r.annual_rate = r.grows() ? (r.base_rate + r.bonus_rate) : -gp.decline_rate;
    return r;
}

float growth_body_habitability(const world& w, const economy_report* report, entity_id body)
{
    if (report != nullptr)
        if (const auto hit = report->body_habitability.find(body); hit != report->body_habitability.end())
            return hit->second;
    // No report entry: the figure the pass's BL-048A aggregate would compute —
    // the scale-weighted mean over the body's non-razed centres, accumulated in
    // ascending centre id (the pass's own order, so bit-identical), 1.0 for a
    // body with none (the pass's fallback for a body it holds no entry for).
    std::vector<entity_id> ids;
    ids.reserve(w.population_centres.size());
    for (const auto& [cid, pcc] : w.population_centres)
    {
        (void)pcc;
        ids.push_back(cid);
    }
    std::sort(ids.begin(), ids.end());
    float sum = 0.0f, weight = 0.0f;
    for (const entity_id cid : ids)
    {
        const population_centre_component& pcc = w.population_centres.at(cid);
        if (pcc.razed)
            continue;
        const auto tit = w.population_centre_tile.find(cid);
        if (tit == w.population_centre_tile.end())
            continue;
        const auto tc = w.tiles.find(tit->second);
        if (tc == w.tiles.end() || tc->second.body != body)
            continue;
        const float ws = static_cast<float>(std::max(1, pcc.scale));
        sum    += pcc.habitability * ws;
        weight += ws;
    }
    return (weight > 0.0f) ? sum / weight : 1.0f;
}

centre_growth_reading read_centre_growth(const world& w, const recipe_registry& reg, entity_id cid,
                                         const economy_report* report,
                                         std::map<entity_id, population_fill>* fill_memo)
{
    population_fill fill;
    float qual = 0.0f;
    float hab  = 1.0f;
    if (const auto tit = w.population_centre_tile.find(cid); tit != w.population_centre_tile.end())
    {
        const entity_id mid = market_for_tile(w, tit->second);
        if (mid != null_entity)
        {
            if (fill_memo != nullptr)
            {
                const auto it = fill_memo->find(mid);
                if (it != fill_memo->end())
                    fill = it->second;
                else
                    fill = fill_memo->emplace(mid, population_basket_fill(w, reg, mid)).first->second;
            }
            else
            {
                fill = population_basket_fill(w, reg, mid);
            }
        }
        if (const auto tn = w.tile_to_nation.find(tit->second); tn != w.tile_to_nation.end())
            if (const auto nit = w.nations.find(tn->second); nit != w.nations.end())
                qual = nit->second.qualification;
        if (const auto tc = w.tiles.find(tit->second); tc != w.tiles.end())
            hab = growth_body_habitability(w, report, tc->second.body);
    }
    return centre_growth_from(fill.staples, fill.upper, fill.recorded, hab, qual, reg.growth());
}
