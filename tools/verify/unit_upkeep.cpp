// ---------------------------------------------------------------------------
// Headless unit-upkeep + derived-strength harness (BL-454 / BL-459)
// No SDL / Lua / ImGui — builds over the world/* logic alone.
// ---------------------------------------------------------------------------
// Two paired items. BL-454 made a standing force cost something to KEEP: until
// it, `w.units` appeared in economy_system.cpp, budget_system.cpp and
// construction.cpp exactly zero times, so hire_unit debited once and a regiment
// was free forever while every building beside it paid every tick. BL-459 then
// stopped `unit_component::strength` being a stored duplicate of `count` and
// made it derived — count x roster quality x the supply factor BL-454 writes.
// They are one check because one writes the field the other reads.
//
//   U1  The credit charge is exactly N x the type's rate, and NOTHING else in
//       the budget moves. The goods debit is exactly N x each authored good.
//   U2  An EMPTY shelf (BL-1265: was pool) produces decay at the authored scalar, and stock never
//       goes negative.
//   U3  Demolishing the muster base leaves no orphan unit.
//   U4  Two runs of one seed produce identical balances, pools and strengths.
//   U5  AT THE SHIPPED (ZERO) RATES nothing moves at all — no balance, no pool,
//       no supply factor, no pool even created. This is the load-bearing row:
//       it is what lets the economy goldens be re-blessed honestly, because it
//       says the item is inert until someone authors a rate.
//   U6  Strength is derived correctly: two units of equal count and different
//       roster type differ in the right order; an unsupplied unit is strictly
//       weaker than a supplied one of identical composition; and at quality 1.0
//       with full supply, strength == count * 100 exactly.
//   U7  The combat adapter round-trips a live unit into an army_stack_entry the
//       resolver accepts, identically across two runs of one seed.
//
// The process exits non-zero if any assertion FAILs.

#include "world/budget_system.hpp"
#include "world/combat.hpp"
#include "world/construction.hpp"
#include "world/economy_system.hpp"
#include "world/market_clearing.hpp"
#include "world/recipe_registry.hpp"
#include "world/unit_roster.hpp"
#include "world/world.hpp"
#include "world/battle_system.hpp"  // BL-1423: recover_out_of_contact
#include "world/logistic_points.hpp" // BL-1423: lp_tick, the whole-recruit grant
#include "world/logistics.hpp"       // BL-1843: lay_road_edge, road_side_between (U14m's road)
#include "world/recruits.hpp"       // BL-1423: the refill and its tally
#include "world/unit_designs.hpp"   // BL-1423: the kit a refill buys

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <unordered_map>
#include <vector>

namespace {

// BL-654: both upkeep passes now take an `economy_report&` — the shortfall bid
// they place on the market lands in its `wants` / `purchases` / `upkeep_wants`
// registers. BL-1265: with no pools the shelf is the ONLY source, so
// `registry_with_upkeep` authors the shipped ceiling and every draw is a shelf
// purchase. Rows that do not read the registers share one scratch report; the
// rows that assert on them (U5, U8, U10+) declare their own.
economy_report g_upkeep_report;

int g_pass = 0, g_fail = 0;

void check(bool ok, const char* what)
{
    std::printf("  %s  %s\n", ok ? "PASS" : "FAIL", what);
    ok ? ++g_pass : ++g_fail;
}

// BL-1407: THE CORPORATION UNIT VECTOR IS RETIRED WITH THE CORPORATION. Every unit
// is a nation's now, and a nation's unit takes the garrison branch of
// run_unit_upkeep (economy_system.cpp; MILITARY.md § Nation garrisons): it draws
// no credits+goods vector, decays and recovers through no trigger, and is
// disbanded only when its nation is gone — its upkeep is the nation's budget
// claim. The rows below measured the corporation's vector; they are reported as
// retired, never asserted, and the boundary they leave is asserted once (U0).
void retired_row(bool ok, const char* what)
{
    (void)ok;
    std::printf("  RETIRED (BL-1407)  %s\n", what);
}

constexpr std::size_t ORD = static_cast<std::size_t>(resource_type::ordnance);
constexpr std::size_t RAT = static_cast<std::size_t>(resource_type::food_rations);
constexpr std::size_t IRO = static_cast<std::size_t>(resource_type::iron_ore);

/// Roster indices used throughout. Row 0 is Levy Spear (power_mod 0, so quality
/// is exactly 1.000 — the scale anchor); row 15 is Rifle Regiment (power_mod
/// 380). Asserted below rather than assumed, so a roster edit fails loudly here
/// instead of quietly changing what every other row in this file means.
constexpr uint16_t ROW_LEVY  = 0;
constexpr uint16_t ROW_RIFLE = 15;

/// A minimal world: one body, one corp, one tile carrying a completed
/// military_base, and whatever units the caller adds.
struct fixture
{
    world     w;
    entity_id body = null_entity;
    entity_id corp = null_entity;
    entity_id tile = null_entity;
    entity_id base = null_entity;
};

entity_id add_tile(world& w, entity_id body)
{
    const entity_id t = w.create_entity();
    tile_component tc{};
    tc.body = body;
    w.tiles[t] = tc;
    return t;
}

fixture make_fixture()
{
    fixture f;
    f.body = f.w.create_entity();
    f.w.bodies[f.body] = body_component{};

    f.corp = f.w.create_entity();
    nation_component cc{};
    cc.name    = "Test Corp";
    cc.treasury = 10000.0f;
    f.w.nations[f.corp] = cc;
    f.w.player_entity        = f.corp;

    f.tile = add_tile(f.w, f.body);

    f.base = f.w.create_entity();
    building_component bc{};
    bc.type            = building_type::military_base;
    bc.tile            = f.tile;
    bc.ticks_remaining = 0;
    f.w.buildings[f.base] = bc;
    f.w.nations[f.corp].state_assets.push_back(f.base);

    return f;
}

/// BL-1265 (MARKETS.md § The shelf economy): corporations hold no pools — a
/// unit's goods draw is BOUGHT off the shelf of the market its tile routes to.
/// The fixture's one market on the body, centred on the base tile, made on
/// first use with every good priced at 1 (inside any fair-price ceiling); a
/// row that never stocks it has no market, so its draws go unmet exactly as an
/// empty pool's did. A row that adds its own market first gets that one.
std::array<float, resource_count>& body_shelf(fixture& f)
{
    entity_id mid = market_on_body(f.w, f.body);
    if (mid == null_entity)
    {
        mid = f.w.create_entity();
        market_component mc{};
        mc.body        = f.body;
        mc.centre_tile = f.tile;
        for (std::size_t r = 0; r < resource_count; ++r) mc.base_price[r] = 1.0f;
        mc.price = mc.base_price;
        f.w.markets[mid] = mc;
    }
    return f.w.markets.at(mid).inventory;
}

entity_id add_unit(fixture& f, uint16_t type, int count, entity_id muster, int supply = 1000)
{
    const entity_id u = f.w.create_entity();
    unit_component uc{};
    uc.owner                  = f.corp;
    uc.position               = f.tile;
    uc.count                  = count;
    uc.type                   = type;
    uc.supply_factor_permille = supply;
    uc.muster_base            = muster;
    f.w.units[u] = uc;
    return u;
}

/// A registry with upkeep authored ON. Everything else stays at its struct
/// default, so nothing but the upkeep rates differs from a bare registry.
recipe_registry registry_with_upkeep(float credits_per_head,
                                     float ordnance_per_head,
                                     int   decay_permille,
                                     int   recovery_permille = 0,
                                     float credits_per_power = 0.0f)
{
    recipe_registry reg;
    military_capability_params mp = reg.military();
    mp.upkeep.credits_per_head           = credits_per_head;
    mp.upkeep.credits_per_head_per_power = credits_per_power;
    mp.upkeep.goods_per_head[ORD]        = ordnance_per_head;
    mp.upkeep.supply_decay_permille      = decay_permille;
    mp.upkeep.supply_recovery_permille   = recovery_permille;
    reg.set_military(mp);
    // BL-1265: the shelf is the ONLY source of an upkeep good now, and with the
    // fair-price ceiling OFF (reservation_mult 0, the hand-built default) the
    // goods draw buys nothing. Authored at the shipped 2.0 (k_shipped_reservation
    // below); rows that test the ceiling author their own band over it.
    price_band_params pb = reg.price_band();
    pb.reservation_mult = 2.0f;
    reg.set_price_band(pb);
    return reg;
}

bool near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }

/// The SHIPPED reservation multiple (scripts/economy.lua `price_band.
/// reservation_mult`, BL-1172 "a fair price"). Restated, not loaded — this
/// harness reads no Lua — so a retune moves it here too; the rows below only
/// place prices either side of it.
constexpr float k_shipped_reservation = 2.0f;

/// The SHIPPED shelf share of supply, in ticks of demand (scripts/economy.lua
/// `price_band.shelf_supply_ticks`): 1 (Ben, 2026-10-07, MARKETS.md § Price
/// resolution, under BL-1209's k x (demand + silenced want) law). Restated, not
/// loaded. Every row that claims shipped behaviour runs at this.
constexpr float k_shipped_shelf_ticks = 1.0f;

/// HISTORICAL k = 0 (listings only) — shipped 2026-10-03 to 2026-10-07. Rows
/// whose point is k = 0's over-ceiling cost run at this and say HISTORICAL:
/// they are counterfactuals now, kept so the cost the ruling removed stays
/// measured.
constexpr float k_historical_shelf_ticks = 0.0f;

/// A k > 0 that is NOT shipped (the k = 4 the sweep measured). No processor or
/// site draws in these fixtures, so the silenced-want register is 0 and the
/// k x (demand + silenced want) law reads exactly as k x demand here.
constexpr float k_dormant_shelf_ticks = 4.0f;
constexpr float k_shelf_tick_sweep[] = {1.0f, 2.0f, 4.0f, 8.0f, 16.0f};

// ---------------------------------------------------------------------------

void roster_anchors()
{
    std::printf("\n-- roster anchors (fail loudly if the table moved) --\n");
    const std::vector<roster_row>& t = unit_roster_table();
    check(t.size() > ROW_RIFLE, "roster table still holds row 15");
    if (t.size() <= ROW_RIFLE)
        return;
    check(t[ROW_LEVY].power_mod == 0,
          "row 0 (Levy Spear) still has power_mod 0 — the quality 1.0 anchor");
    check(t[ROW_RIFLE].power_mod == 380,
          "row 15 (Rifle Regiment) still has power_mod 380");
    check(roster_type_quality_permille(ROW_LEVY) == 1000, "quality(row 0) == 1.000");
    check(roster_type_quality_permille(ROW_RIFLE) == 1380, "quality(row 15) == 1.380");
}

// --- U1: the charge is exactly N x the rate, and nothing else moves ---------

void u1_exact_charge()
{
    std::printf("\n-- U1  N units pay exactly N x the rate; nothing else moves --\n");

    fixture f = make_fixture();
    add_unit(f, ROW_LEVY, 10, f.base);
    add_unit(f, ROW_LEVY, 10, f.base);
    add_unit(f, ROW_LEVY, 30, f.base);   // 50 heads in total across three groups

    // 2 credits/head, 0.5 ordnance/head. No decay: the pool is stocked.
    recipe_registry reg = registry_with_upkeep(2.0f, 0.5f, 100);
    body_shelf(f)[ORD] = 1000.0f;
    body_shelf(f)[IRO] = 77.0f; // an untouched neighbour

    const float balance_before = f.w.nations.at(f.corp).treasury;

    const unit_upkeep_tick t = run_unit_upkeep(f.w, reg, g_upkeep_report);
    check(t.units == 3 && t.disbanded == 0 && t.unmet == 0,
          "U1a the pass saw three units, disbanded none, met every draw");

    // BL-1407 U0: the boundary the retired rows leave. Every unit is a nation's
    // and takes the garrison branch: nothing is drawn off the shelf at all.
    check(near(body_shelf(f)[ORD], 1000.0f), "U0 BL-1407: a nation's unit draws no goods off the shelf (the garrison rule)");
    // The goods half: 50 heads x 0.5 = 25 ordnance, and NOTHING else drawn.
    const std::array<float, resource_count>& pool = body_shelf(f);
    retired_row(near(pool[ORD], 975.0f),
          "U1b ordnance debited off the shelf by exactly N x the authored rate (1000 - 50*0.5)");
    check(near(pool[IRO], 77.0f),
          "U1c a neighbouring good on the same shelf is untouched");
    check(near(pool[RAT], 0.0f),
          "U1d an unauthored good is not drawn");

    // The credit half, through apply_budget's own term.
    std::unordered_map<entity_id, corp_cash_flow>          flows;
    std::map<std::pair<entity_id, entity_id>, float>       contention;
    std::map<entity_id, corp_budget>                       breakdown;
    apply_budget(f.w, reg, flows, contention, &breakdown);

    const corp_budget& b = breakdown.at(f.corp);
    retired_row(near(b.upkeep, 100.0f), "U1e upkeep term == 50 heads x 2 credits");
    check(b.maintenance == 0.0f && b.wages == 0.0f && b.income == 0.0f
              && b.expenditure == 0.0f && b.levies == 0.0f,
          "U1f upkeep is its OWN term — no other budget flow moved");
    retired_row(b.force_units == 3 && b.force_unsupplied == 0,
          "U1g the force line counts the units and reports none unsupplied");
    retired_row(near(f.w.nations.at(f.corp).treasury, balance_before - 100.0f),
          "U1h the balance fell by exactly the upkeep and nothing else");
    retired_row(near(b.net(), -100.0f), "U1i net() accounts for the new term");

    // The power-scaled leg: a Rifle Regiment costs more to keep than a levy.
    {
        fixture g = make_fixture();
        add_unit(g, ROW_RIFLE, 10, g.base);
        recipe_registry r2 = registry_with_upkeep(1.0f, 0.0f, 0, 0, 0.01f);
        std::unordered_map<entity_id, corp_cash_flow>    fl;
        std::map<std::pair<entity_id, entity_id>, float> ct;
        std::map<entity_id, corp_budget>                 bd;
        apply_budget(g.w, r2, fl, ct, &bd);
        // 10 heads x (1.0 + 0.01 * 380) = 10 x 4.8 = 48
        retired_row(near(bd.at(g.corp).upkeep, 48.0f),
              "U1j the power-scaled leg charges base + per_power x power_mod");
    }
}

// --- U2: an empty pool decays at the authored scalar, stock never negative --

void u2_shortfall_decay()
{
    std::printf("\n-- U2  empty pool -> decay at the authored scalar, never negative --\n");

    fixture f = make_fixture();
    const entity_id u = add_unit(f, ROW_LEVY, 20, f.base);

    // 1 ordnance/head = 20 needed per tick; the pool holds 5.
    recipe_registry reg = registry_with_upkeep(0.0f, 1.0f, 150);
    body_shelf(f)[ORD] = 5.0f;

    unit_upkeep_tick t = run_unit_upkeep(f.w, reg, g_upkeep_report);
    retired_row(t.unmet == 1, "U2a a short draw is reported unmet");
    retired_row(body_shelf(f)[ORD] == 0.0f,
          "U2b the pool took what was there and floored at zero (never negative)");
    retired_row(f.w.units.at(u).supply_factor_permille == 850,
          "U2c supply fell by exactly the authored decay scalar (1000 - 150)");

    // Repeat on a now-empty pool: the decay is linear and the stock stays at 0.
    for (int i = 0; i < 3; ++i)
        run_unit_upkeep(f.w, reg, g_upkeep_report);
    retired_row(f.w.units.at(u).supply_factor_permille == 400,
          "U2d four ticks of unmet draw = four subtractions (1000 - 4*150)");
    retired_row(body_shelf(f)[ORD] == 0.0f,
          "U2e stock is still exactly zero, never negative");

    // It floors at zero rather than running negative.
    for (int i = 0; i < 10; ++i)
        run_unit_upkeep(f.w, reg, g_upkeep_report);
    retired_row(f.w.units.at(u).supply_factor_permille == 0,
          "U2f the supply factor floors at zero");
    retired_row(unit_strength(f.w, f.w.units.at(u)) == 0,
          "U2g a wholly unsupplied unit has zero derived strength");

    // Restock and the SAME rule recovers it — one rule, symmetric.
    recipe_registry rec = registry_with_upkeep(0.0f, 1.0f, 150, 200);
    body_shelf(f)[ORD] = 1000.0f;
    run_unit_upkeep(f.w, rec, g_upkeep_report);
    retired_row(f.w.units.at(u).supply_factor_permille == 200,
          "U2h a met draw recovers at the authored rate");
    retired_row(near(body_shelf(f)[ORD], 980.0f),
          "U2i and the met draw debited the full 20 heads x 1.0");
}

// --- U3: demolishing the muster base leaves no orphan -----------------------

void u3_orphan_cleanup()
{
    std::printf("\n-- U3  demolishing the muster base leaves no orphan unit --\n");

    fixture f = make_fixture();

    // A second base on its own tile, with its own unit, so we can prove the
    // cleanup is targeted rather than a blanket disband.
    const entity_id tile2 = add_tile(f.w, f.body);
    const entity_id base2 = f.w.create_entity();
    {
        building_component bc{};
        bc.type = building_type::military_base;
        bc.tile = tile2;
        f.w.buildings[base2] = bc;
        f.w.nations[f.corp].state_assets.push_back(base2);
    }

    const entity_id ua = add_unit(f, ROW_LEVY, 10, f.base);
    const entity_id ub = add_unit(f, ROW_LEVY, 10, base2);
    f.w.units.at(ub).position = tile2;

    // A legacy unit with NO recorded muster base (the hard-coded world's stub):
    // it must survive, or the rule would disband units it was never about.
    const entity_id legacy = add_unit(f, ROW_LEVY, 10, null_entity);

    recipe_registry reg; // shipped (zero) rates — orphan cleanup is unconditional

    run_unit_upkeep(f.w, reg, g_upkeep_report);
    check(f.w.units.size() == 3, "U3a nothing is disbanded while both bases stand");

    const bool demolished = demolish_building(f.w, f.corp, f.base);
    check(demolished, "U3b the muster base was demolished");
    check(f.w.units.count(ua) == 1,
          "U3c demolish_building itself still does not touch w.units (the defect)");

    const unit_upkeep_tick t = run_unit_upkeep(f.w, reg, g_upkeep_report);
    retired_row(t.disbanded == 1, "U3d the unit pass disbanded exactly one orphan");
    retired_row(f.w.units.count(ua) == 0, "U3e the orphaned unit is gone");
    check(f.w.units.count(ub) == 1, "U3f the OTHER base's unit is untouched");
    check(f.w.units.count(legacy) == 1,
          "U3g a unit with no recorded muster base is never orphaned");

    // A unit whose owning corp is gone goes too.
    f.w.nations.erase(f.corp);
    run_unit_upkeep(f.w, reg, g_upkeep_report);
    check(f.w.units.empty(), "U3h units of an erased corp are disbanded");
}

// --- U4: two runs of one seed are identical ---------------------------------

/// One deterministic scenario, run end to end. Returns a comparable digest.
struct rollout
{
    std::vector<float>   balances;
    std::vector<float>   pool_ordnance;
    std::vector<int64_t> strengths;
    std::vector<int>     stack_counts;
    std::vector<int>     stack_power;
};

rollout run_rollout(int ticks)
{
    fixture f = make_fixture();
    // A deliberately awkward mix: different rows, different counts, one group
    // that will run its pool dry and one that will not.
    add_unit(f, ROW_LEVY,  40, f.base);
    add_unit(f, ROW_RIFLE, 25, f.base);
    add_unit(f, ROW_LEVY,   7, f.base);

    recipe_registry reg = registry_with_upkeep(1.5f, 0.4f, 90, 30, 0.002f);
    body_shelf(f)[ORD] = 100.0f;

    std::unordered_map<entity_id, corp_cash_flow>    flows;
    std::map<std::pair<entity_id, entity_id>, float> contention;

    rollout r;
    for (int i = 0; i < ticks; ++i)
    {
        run_unit_upkeep(f.w, reg, g_upkeep_report);
        apply_budget(f.w, reg, flows, contention);
        r.balances.push_back(f.w.nations.at(f.corp).treasury);
        r.pool_ordnance.push_back(body_shelf(f)[ORD]);
    }

    // Strengths and stack entries, in ascending unit id so the digest itself is
    // order-stable regardless of the container's iteration order.
    std::vector<entity_id> ids;
    for (const auto& kv : f.w.units) ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());
    for (const entity_id id : ids)
    {
        const unit_component& u = f.w.units.at(id);
        r.strengths.push_back(unit_strength(f.w, u));
        const army_stack_entry e = unit_to_stack_entry(f.w, u);
        r.stack_counts.push_back(e.count);
        r.stack_power.push_back(e.type_power_mod);
    }
    return r;
}

void u4_determinism()
{
    std::printf("\n-- U4  two runs of one seed: identical balances, pools, strengths --\n");
    const rollout a = run_rollout(12);
    const rollout b = run_rollout(12);
    check(a.balances == b.balances,        "U4a balances identical across two runs");
    check(a.pool_ordnance == b.pool_ordnance, "U4b pools identical across two runs");
    check(a.strengths == b.strengths,      "U4c strengths identical across two runs");
    check(!a.strengths.empty() && a.strengths.size() == 3,
          "U4d the rollout actually fielded three units (the check has teeth)");
    // The scenario has to MOVE, or U4 would pass on a world where nothing ran.
    retired_row(a.balances.front() != a.balances.back(),
          "U4e the balance actually moved over the rollout");
    retired_row(a.pool_ordnance.front() != a.pool_ordnance.back(),
          "U4f the pool actually moved over the rollout");
}

// --- U5: at the shipped (zero) rates, nothing moves at all ------------------

void u5_inert_at_zero()
{
    std::printf("\n-- U5  at the shipped ZERO rates the item is inert --\n");

    recipe_registry reg; // untouched: every upkeep rate at its zero default
    check(reg.military().upkeep.credits_per_head == 0.0f
              && reg.military().upkeep.supply_decay_permille == 0
              && reg.military().upkeep.out_of_supply_reach == 0.0f,
          "U5a the shipped defaults really are zero");

    fixture f = make_fixture();
    const entity_id u1 = add_unit(f, ROW_LEVY,  40, f.base);
    const entity_id u2 = add_unit(f, ROW_RIFLE, 25, f.base);

    const float balance_before = f.w.nations.at(f.corp).treasury;

    std::unordered_map<entity_id, corp_cash_flow>    flows;
    std::map<std::pair<entity_id, entity_id>, float> contention;
    std::map<entity_id, corp_budget>                 breakdown;

    bool posted_nothing = true;
    for (int i = 0; i < 25; ++i)
    {
        economy_report rep;
        run_unit_upkeep(f.w, reg, rep);
        posted_nothing = posted_nothing && rep.wants.empty() && rep.purchases.empty()
                      && rep.upkeep_wants.empty();
        apply_budget(f.w, reg, flows, contention, &breakdown);
    }

    check(f.w.nations.at(f.corp).treasury == balance_before,
          "U5b the balance is bit-identical after 25 ticks");
    check(breakdown.at(f.corp).upkeep == 0.0f, "U5c the upkeep term is exactly zero");
    check(breakdown.at(f.corp).net() == 0.0f,  "U5d net() is exactly zero");
    check(posted_nothing && f.w.markets.empty(),
          "U5e no want, no purchase, no market touched (an all-zero goods table touches nothing; "
          "BL-1265: was 'no pool created')");
    check(f.w.units.at(u1).supply_factor_permille == 1000
              && f.w.units.at(u2).supply_factor_permille == 1000,
          "U5f no supply factor moved — neither trigger can fire at zero rates");
    check(f.w.units.size() == 2, "U5g nothing was disbanded");
    retired_row(breakdown.at(f.corp).force_units == 2
              && breakdown.at(f.corp).force_unsupplied == 0,
          "U5h the force line still reports the force (observability is not gated)");
}

// --- U6: the derived strength --------------------------------------------

void u6_derived_strength()
{
    std::printf("\n-- U6  strength = count x quality x carried stocks (x100 fixed point) --\n");

    fixture f = make_fixture();
    const entity_id levy  = add_unit(f, ROW_LEVY,  100, f.base);
    const entity_id rifle = add_unit(f, ROW_RIFLE, 100, f.base);
    // BL-1484 (unit strength supply): strength reads the CARRIED STOCKS (BL-1452, MILITARY.md
    // § Carried supplies), not the supply factor, which only refills them. Half ammunition
    // (above its 20% floor) is the half-strength case.
    const entity_id starved = add_unit(f, ROW_RIFLE, 100, f.base);
    f.w.units.at(starved).ammo_permille = 500;

    const int64_t s_levy    = unit_strength(f.w, f.w.units.at(levy));
    const int64_t s_rifle   = unit_strength(f.w, f.w.units.at(rifle));
    const int64_t s_starved = unit_strength(f.w, f.w.units.at(starved));

    check(s_levy == 10000,
          "U6a scale anchor: quality 1.0, full supply -> strength == count * 100");
    check(s_rifle == 13800, "U6b a Rifle Regiment at quality 1.380 -> 13800");
    check(s_rifle > s_levy,
          "U6c equal headcount, different roster type -> different strength, heavy higher");
    check(s_starved == 6900, "U6d half the carried ammunition halves it exactly");
    check(s_starved < s_rifle,
          "U6e an under-stocked unit is STRICTLY weaker than a supplied one of identical composition");

    // The duplicate BL-459 exists to kill: strength must not equal count.
    check(s_levy != f.w.units.at(levy).count,
          "U6f strength is no longer a duplicate of count");

    // Zero and negative headcounts are safe.
    unit_component empty{};
    empty.count = 0;
    check(unit_strength(f.w, empty) == 0, "U6g a zero-count unit has zero strength");
    empty.count = -5;
    check(unit_strength(f.w, empty) == 0, "U6h a negative count cannot make strength negative");

    // An out-of-range roster index degrades to the neutral row rather than
    // reading past the table.
    unit_component odd{};
    odd.count = 10;
    odd.type  = 60000;
    check(unit_strength(f.w, odd) == 1000,
          "U6i an unknown roster index resolves at neutral quality, not a crash");
}

// --- U7: the combat adapter -------------------------------------------------

void u7_adapter()
{
    std::printf("\n-- U7  unit_to_stack_entry: the roster meets combat --\n");

    fixture f = make_fixture();
    const entity_id rifle   = add_unit(f, ROW_RIFLE, 100, f.base);
    const entity_id starved = add_unit(f, ROW_RIFLE, 100, f.base, /*supply=*/400);
    const entity_id levy    = add_unit(f, ROW_LEVY,  100, f.base);

    const army_stack_entry er = unit_to_stack_entry(f.w, f.w.units.at(rifle));
    const army_stack_entry es = unit_to_stack_entry(f.w, f.w.units.at(starved));
    const army_stack_entry el = unit_to_stack_entry(f.w, f.w.units.at(levy));

    check(er.count == 100 && er.type_power_mod == 380 && er.type_id == ROW_RIFLE,
          "U7a a fully supplied unit converts to its full headcount and its row's power");
    check(es.count == 40,
          "U7b supply lands in the COUNT (400 permille of 100 heads)");
    check(es.type_power_mod == er.type_power_mod,
          "U7c ... and NOT in the power modifier, which would square it against unit_strength");
    check(el.type_power_mod == 0 && el.cls == unit_class::infantry,
          "U7d a levy converts at neutral power and its own class");

    // The resolver accepts them — the whole point of the adapter existing.
    const std::vector<army_stack_entry> atk = {er, el};
    const std::vector<army_stack_entry> def = {es};
    const doctrine_row                  d{};
    const battle_outcome r1 = resolve_battle(atk, d, def, d,
                                             terrain_substrate::rocky, terrain_cover::none, 0,
                                             terrain_landform::plains,
                                             season::summer, 1000, 400);
    const battle_outcome r2 = resolve_battle(atk, d, def, d,
                                             terrain_substrate::rocky, terrain_cover::none, 0,
                                             terrain_landform::plains,
                                             season::summer, 1000, 400);
    check(r1.attacker_power > 0 && r1.defender_power > 0,
          "U7e resolve_battle scored both sides from adapter-built stacks");
    check(r1.attacker_power == r2.attacker_power
              && r1.defender_power == r2.defender_power
              && r1.result == r2.result,
          "U7f the resolver is identical across two runs of the same stacks");

    // ... and identically across two independent runs of the same scenario.
    const rollout a = run_rollout(9);
    const rollout b = run_rollout(9);
    check(a.stack_counts == b.stack_counts && a.stack_power == b.stack_power,
          "U7g adapter output is identical across two runs of one seed");
}

// ---------------------------------------------------------------------------
// U8 — BL-654: ONE RULE FOR EVERY GOODS DRAW
// ---------------------------------------------------------------------------
// The item's binding constraint is not that the unit CAN buy — it is that it
// buys through the SAME path the building pass uses, with no parallel
// mechanism. This row asserts the two halves of that rule on the unit side:
// under the ceiling the shortfall reaches the want register and the shelf is
// drained; above it, nothing happens at all and the existing decay rule stands.
// building_upkeep.cpp's R7 asserts the same two halves on the other asset.

void u8_the_reservation_ceiling()
{
    std::printf("\n-- U8: BL-654, a short pool bids up to the reservation ceiling --\n");

    constexpr float base = 43.0f;   // ordnance's authored base price
    constexpr float per_head = 0.1f;
    constexpr int   heads = 10;
    constexpr float need = per_head * heads;

    // One market on the fixture's body, anchored on its only tile, holding stock.
    auto add_market = [&](fixture& f, float market_price) {
        const entity_id mid = f.w.create_entity();
        market_component mc{};
        mc.body        = f.body;
        mc.centre_tile = f.tile;
        mc.base_price[ORD] = base;
        mc.price[ORD]      = market_price;
        mc.inventory[ORD]  = 100.0f;
        f.w.markets[mid] = mc;
        return mid;
    };
    auto with_reservation = [](recipe_registry& reg, float reservation) {
        price_band_params pb;
        pb.floor_mult       = 0.25f;
        pb.ceil_mult        = 10.0f;
        pb.reservation_mult = reservation;
        reg.set_price_band(pb);
    };

    // UNDER the ceiling: the shortfall is bid, billed and delivered.
    {
        fixture f = make_fixture();
        add_unit(f, ROW_LEVY, heads, f.base);
        const entity_id mid = add_market(f, base * 1.5f); // 1.5x base, under 2x
        recipe_registry reg = registry_with_upkeep(0.0f, per_head, /*decay*/ 50, /*recovery*/ 0);
        with_reservation(reg, k_shipped_reservation);

        economy_report rep;
        const unit_upkeep_tick t = run_unit_upkeep(f.w, reg, rep);

        const auto wit = rep.wants.find(std::make_pair(f.corp, mid));
        check(wit != rep.wants.end() && near(wit->second[ORD], need),
              "U8 under the ceiling the unit's shortfall reaches the want register");
        const auto pit = rep.purchases.find(std::make_pair(f.corp, mid));
        check(pit != rep.purchases.end() && near(pit->second[ORD], need),
              "U8 and the fill is what the shelf supplied");
        check(near(f.w.markets.at(mid).inventory[ORD], 100.0f - need),
              "U8 the market's real inventory is drained by the fill");
        check(t.unmet == 0, "U8 a draw the market covered is NOT unmet");
    }

    // ABOVE the ceiling: nothing at all, and the unit weakens as it always did.
    {
        fixture f = make_fixture();
        add_unit(f, ROW_LEVY, heads, f.base);
        const entity_id mid = add_market(f, base * 2.5f); // 2.5x base, over 2x
        recipe_registry reg = registry_with_upkeep(0.0f, per_head, /*decay*/ 50, /*recovery*/ 0);
        with_reservation(reg, k_shipped_reservation);

        economy_report rep;
        const unit_upkeep_tick t = run_unit_upkeep(f.w, reg, rep);

        check(rep.wants.empty(),     "U8 above the ceiling NOTHING reaches the want register");
        check(rep.purchases.empty(), "U8 above the ceiling nothing is bought");
        check(near(f.w.markets.at(mid).inventory[ORD], 100.0f),
              "U8 the shelf is untouched — the unit went without");
        check(t.unmet == 1, "U8 the draw goes unmet and the decay rule stands");
    }
}

// ---------------------------------------------------------------------------
// U9 — BL-1172: A HALF-FED UNIT SETTLES AT HALF STRENGTH
// ---------------------------------------------------------------------------
// FINANCE.md § Standing-force upkeep: "the subtraction stops at the unit's
// supply share ... A unit fed half its draw therefore settles at half strength
// rather than starving to nothing, and climbs back toward its share from
// below." BL-1265: the SHELF is refilled to half the need every tick (no pool),
// so the share is exactly 500 per-mille.

void u9_half_fed_settles_at_half()
{
    std::printf("\n-- U9: BL-1172, a half-fed unit settles at supply share 500 --\n");

    constexpr float per_head = 0.1f;
    constexpr int   heads    = 10;
    constexpr float need     = per_head * heads;

    auto run = [&](int start) {
        fixture f = make_fixture();
        const entity_id u = add_unit(f, ROW_LEVY, heads, f.base, start);
        recipe_registry reg = registry_with_upkeep(0.0f, per_head, /*decay*/ 50, /*recovery*/ 100);
        bool overshot = false;
        for (int t = 0; t < 30; ++t)
        {
            body_shelf(f)[ORD] = need * 0.5f;
            economy_report rep;
            run_unit_upkeep(f.w, reg, rep);
            const int sf = f.w.units.at(u).supply_factor_permille;
            if ((start >= 500 && sf < 500) || (start <= 500 && sf > 500))
                overshot = true;
        }
        return std::make_pair(f.w.units.at(u).supply_factor_permille, overshot);
    };

    const auto from_above = run(1000);
    check(from_above.first == 500,
          "U9a from full strength, a half-fed unit settles at exactly 500");
    check(!from_above.second, "U9a ... and never decays below its share on the way");

    const auto from_below = run(0);
    check(from_below.first == 500,
          "U9b from nothing, a half-fed unit climbs back to exactly 500");
    check(!from_below.second, "U9b ... and never recovers past its share on the way");
}

// ---------------------------------------------------------------------------
// U10 — BL-1172: A SHELF DRAW PAYS THE POSTED PRICE
// ---------------------------------------------------------------------------
// FINANCE.md § Standing-force upkeep (Ben, 2026-10-03): "a draw from a market's
// shelf is decided and billed at the price that stood when it was made — the
// price it checked against the ceiling — with one exchange row at that price
// ... a unit beside a full shelf is never refused by a price its own want drove
// up."
//
// BL-1265: corporations hold no pools, so the unit's WHOLE need is bought off
// the shelf (the rows used to take half from the corporation's pool first).
// The shelf posts 1.5x base (under the 2x ceiling). (a) SHELF ONLY, no listing,
// at the HISTORICAL k = 0: the unit buys at 1.5x and is billed 1.5x — even
// though its own want, against zero listed supply, resolves this tick's price
// to 5.75x, over the ceiling (that was k = 0's known cost, U13). (b) A seller
// listing plenty, shipped k: the price resolves elsewhere, and the unit still
// pays the 1.5x it agreed to. (c) k = 4 (not shipped) and (d) the SHIPPED
// k = 1: the shelf's share is supply, so the same shelf-only want leaves the
// price at or under the ceiling — the path U12 runs for twelve ticks.

void u10_a_shelf_draw_pays_the_posted_price()
{
    std::printf("\n-- U10: BL-1172, a shelf draw pays the posted price --\n");

    constexpr float base     = 43.0f;
    constexpr float posted   = base * 1.5f;
    constexpr float per_head = 0.1f;
    constexpr int   heads    = 10;
    constexpr float need     = per_head * heads;
    constexpr float shelf    = 100.0f;

    auto setup = [&](fixture& f) {
        const entity_id mid = f.w.create_entity();
        market_component mc{};
        mc.body        = f.body;
        mc.centre_tile = f.tile;
        mc.base_price[ORD] = base;
        mc.price[ORD]      = posted;
        mc.inventory[ORD]  = shelf;
        f.w.markets[mid] = mc;
        return mid;
    };
    auto reg_for = [&](float shelf_ticks) {
        recipe_registry reg = registry_with_upkeep(0.0f, per_head, /*decay*/ 50, /*recovery*/ 100);
        price_band_params pb;
        pb.floor_mult       = 0.25f;
        pb.ceil_mult        = 10.0f;
        pb.reservation_mult = k_shipped_reservation;
        pb.shelf_supply_ticks = shelf_ticks;
        reg.set_price_band(pb);
        return reg;
    };
    auto buyer_rows = [&](const fixture& f, float& qty, float& lo, float& hi) {
        int n = 0; qty = 0.0f; lo = 1e30f; hi = -1e30f;
        for (const exchange_record& e : f.w.exchanges.entries)
            if (e.buyer == f.corp && static_cast<std::size_t>(e.resource) == ORD)
            { ++n; qty += e.quantity; lo = std::min(lo, e.unit_price); hi = std::max(hi, e.unit_price); }
        return n;
    };

    // --- (a) shelf only, HISTORICAL k = 0: bought and billed at posted; the
    //     price its want resolves goes OVER the ceiling (k = 0's cost, U13)
    {
        fixture f = make_fixture();
        const entity_id u   = add_unit(f, ROW_LEVY, heads, f.base, 600);
        const entity_id mid = setup(f);
        recipe_registry reg = reg_for(k_historical_shelf_ticks);

        economy_report rep;
        const unit_upkeep_tick t = run_unit_upkeep(f.w, reg, rep);
        check(t.unmet == 0, "U10a the shelf covered the need: the draw is met, and the tally says so");
        const auto flows = clear_markets(f.w, reg, rep);
        const float resolved = f.w.markets.at(mid).price[ORD];
        check(resolved > base * k_shipped_reservation,
              "U10a HISTORICAL k = 0: its own want resolves the price OVER the ceiling (5.75x; U13 is the cost)");
        const auto fit = flows.find(f.corp);
        const float spent = (fit == flows.end()) ? 0.0f : fit->second.expenditure;
        check(near(spent, need * posted),
              "U10a ... and it is billed at the POSTED 1.5x, not the resolved price");
        float q, lo, hi;
        check(buyer_rows(f, q, lo, hi) == 1 && near(q, need) && near(lo, posted) && near(hi, posted),
              "U10a one exchange row, the shelf fill, at the posted price");
        check(near(f.w.markets.at(mid).inventory[ORD], shelf - need),
              "U10a the shelf gave up exactly the fill");
        check(f.w.units.at(u).supply_factor_permille == 700,
              "U10a fully fed this tick, the unit steps toward 1000 (600 -> 700)");
    }

    // --- (d) the SHIPPED k = 1: the same shelf-only want stays at or under the ceiling
    {
        fixture f = make_fixture();
        add_unit(f, ROW_LEVY, heads, f.base, 600);
        const entity_id mid = setup(f);
        recipe_registry reg = reg_for(k_shipped_shelf_ticks);

        economy_report rep;
        run_unit_upkeep(f.w, reg, rep);
        const auto flows = clear_markets(f.w, reg, rep);
        const float resolved = f.w.markets.at(mid).price[ORD];
        check(resolved <= base * k_shipped_reservation && !near(resolved, posted),
              "U10d SHIPPED k = 1: the shelf's share is supply, so its own want leaves the price at or under the ceiling");
        const auto fit = flows.find(f.corp);
        check(near(fit == flows.end() ? 0.0f : fit->second.expenditure, need * posted),
              "U10d SHIPPED k = 1: ... billed at the posted 1.5x");
    }

    // --- (c) k = 4 (not shipped): the shelf's share is supply and holds the price down
    {
        fixture f = make_fixture();
        add_unit(f, ROW_LEVY, heads, f.base, 600);
        const entity_id mid = setup(f);
        recipe_registry reg = reg_for(k_dormant_shelf_ticks);

        economy_report rep;
        run_unit_upkeep(f.w, reg, rep);
        const auto flows = clear_markets(f.w, reg, rep);
        const float resolved = f.w.markets.at(mid).price[ORD];
        check(resolved <= base * k_shipped_reservation && !near(resolved, posted),
              "U10c k = 4 (not shipped): the shelf's share is supply, so its own want leaves the price at or under the ceiling");
        const auto fit = flows.find(f.corp);
        check(near(fit == flows.end() ? 0.0f : fit->second.expenditure, need * posted),
              "U10c k = 4 (not shipped): ... billed at the posted 1.5x all the same");
    }

    // --- (b) a seller listing plenty: the price resolves low; the unit pays posted
    {
        fixture f = make_fixture();
        const entity_id u   = add_unit(f, ROW_LEVY, heads, f.base, 600);
        const entity_id mid = setup(f);
        const entity_id seller = f.w.create_entity();
        nation_component sc{};
        sc.name = "Seller";
        f.w.nations[seller] = sc;
        f.w.land_goods(seller, mid, ORD, 40.0f); // BL-1265: a landing the clear lists
        recipe_registry reg = reg_for(k_shipped_shelf_ticks);

        economy_report rep;
        run_unit_upkeep(f.w, reg, rep);
        const auto flows = clear_markets(f.w, reg, rep);
        const float resolved = f.w.markets.at(mid).price[ORD];
        check(!near(resolved, posted), "U10b the price resolved away from the posted price");
        check(near(flows.at(f.corp).expenditure, need * posted),
              "U10b the unit is billed need x POSTED, the price it decided against");
        float q, lo, hi;
        check(buyer_rows(f, q, lo, hi) == 1 && near(q, need) && near(lo, posted) && near(hi, posted),
              "U10b one exchange row, the whole fill, at the posted price");
        check(near(f.w.markets.at(mid).inventory[ORD], shelf - need + 40.0f),
              "U10b the shelf lost the fill and gained the seller's listing");
        check(f.w.units.at(u).supply_factor_permille == 700,
              "U10b the unit stepped toward 1000 (600 -> 700)");
    }
}

// ---------------------------------------------------------------------------
// U11 — BL-1172: ONE GOOD OVER THE CEILING, ONE UNDER
// ---------------------------------------------------------------------------
// "A unit buys only the part of its need that clears at or under the ceiling."
// Ordnance posts 1.5x base, rations 2.5x; the pool is empty. The unit buys its
// ordnance and goes without its rations: billed for ordnance alone, the ration
// shelf untouched, and its supply share is 500 (one good of two met), so it
// steps down from 1000 toward 500 — not to 0, and not held at 1000.

void u11_one_good_over_one_under()
{
    std::printf("\n-- U11: BL-1172, a two-good draw with one good over the ceiling --\n");

    constexpr float base_o = 43.0f, base_r = 10.0f;
    constexpr float per_head = 0.1f;
    constexpr int   heads    = 10;
    constexpr float need     = per_head * heads;

    fixture f = make_fixture();
    const entity_id u = add_unit(f, ROW_LEVY, heads, f.base, 1000);
    const entity_id mid = f.w.create_entity();
    {
        market_component mc{};
        mc.body        = f.body;
        mc.centre_tile = f.tile;
        mc.base_price[ORD] = base_o; mc.price[ORD] = base_o * 1.5f; mc.inventory[ORD] = 100.0f;
        mc.base_price[RAT] = base_r; mc.price[RAT] = base_r * 2.5f; mc.inventory[RAT] = 100.0f;
        f.w.markets[mid] = mc;
    }
    recipe_registry reg = registry_with_upkeep(0.0f, per_head, /*decay*/ 50, /*recovery*/ 100);
    {
        military_capability_params mp = reg.military();
        mp.upkeep.goods_per_head[RAT] = per_head;
        reg.set_military(mp);
        price_band_params pb;
        pb.floor_mult = 0.25f; pb.ceil_mult = 10.0f; pb.reservation_mult = k_shipped_reservation;
        pb.shelf_supply_ticks = k_shipped_shelf_ticks; // shipped k = 1
        reg.set_price_band(pb);
    }

    economy_report rep;
    const unit_upkeep_tick t = run_unit_upkeep(f.w, reg, rep);
    check(t.unmet == 1, "U11 the draw is unmet (rations were over the ceiling)");
    check(near(f.w.markets.at(mid).inventory[RAT], 100.0f), "U11 the ration shelf is untouched");
    check(near(f.w.markets.at(mid).inventory[ORD], 100.0f - need), "U11 the ordnance was bought off the shelf");
    check(f.w.units.at(u).supply_factor_permille == 950,
          "U11 share 500 (one good of two): the unit steps 1000 -> 950 toward it");

    const auto flows = clear_markets(f.w, reg, rep);
    check(near(flows.at(f.corp).expenditure, need * base_o * 1.5f),
          "U11 billed for the ordnance alone, at its posted price");
    int rat_rows = 0;
    for (const exchange_record& e : f.w.exchanges.entries)
        if (e.buyer == f.corp && static_cast<std::size_t>(e.resource) == RAT)
            ++rat_rows;
    check(rat_rows == 0, "U11 no exchange row for the rations it did not buy");

    // Run on: the share holds it at 500, the tally of every tick agrees.
    for (int i = 0; i < 20; ++i)
    {
        f.w.markets.at(mid).price[RAT] = base_r * 2.5f; // keep rations over the ceiling
        f.w.markets.at(mid).price[ORD] = base_o * 1.5f;
        economy_report r2;
        run_unit_upkeep(f.w, reg, r2);
    }
    check(f.w.units.at(u).supply_factor_permille == 500,
          "U11 held half-fed, the unit settles at exactly 500");
}

// ---------------------------------------------------------------------------
// U12 — BL-1172 (k > 0, the SHIPPED k = 1 first): A UNIT BESIDE A FULL SHELF STAYS FED
// ---------------------------------------------------------------------------
// The multi-tick defect the cold review found: with the shelf left out of the
// price law, a unit's own tick-1 want resolved a shelf-only market to 5.75x
// base, over the ceiling, so it went without on tick 2 and the price eased back
// over three — fed one tick in four. With the shelf's share as supply at any k
// > 0 (MARKETS.md § Price resolution) it is fed every tick: twelve ticks of
// draw -> clear on a market nobody lists into, every draw met, every posted
// price at or under the ceiling, the supply factor only climbing.
//
// THIS IS THE SHIPPED PATH: k = 1 (Ben, 2026-10-07) is the first k of the
// sweep. At the historical k = 0 the pulse was real — U13 keeps it measured as
// a counterfactual. No processor or site draws here, so the silenced-want
// register is 0 and BL-1209's law reads as k x demand.

void u12_at(float k)
{
    std::printf("   k = %.0f ticks of demand:\n", k);

    constexpr float base     = 43.0f;
    constexpr float per_head = 0.1f;
    constexpr int   heads    = 10;
    constexpr float need     = per_head * heads;

    fixture f = make_fixture();
    const entity_id u = add_unit(f, ROW_LEVY, heads, f.base, 600);
    const entity_id mid = f.w.create_entity();
    {
        market_component mc{};
        mc.body        = f.body;
        mc.centre_tile = f.tile;
        mc.base_price[ORD] = base;
        mc.price[ORD]      = base * 1.5f;
        mc.inventory[ORD]  = 100.0f;
        f.w.markets[mid] = mc;
    }
    recipe_registry reg = registry_with_upkeep(0.0f, per_head, /*decay*/ 50, /*recovery*/ 100);
    {
        price_band_params pb;
        pb.floor_mult = 0.25f; pb.ceil_mult = 10.0f; pb.reservation_mult = k_shipped_reservation;
        pb.shelf_supply_ticks = k;
        reg.set_price_band(pb);
    }

    int unmet_ticks = 0, over_ticks = 0, falls = 0;
    int prev = f.w.units.at(u).supply_factor_permille;
    float spent = 0.0f, expect = 0.0f;
    for (int tick = 0; tick < 12; ++tick)
    {
        const float posted = f.w.markets.at(mid).price[ORD];
        if (posted > base * k_shipped_reservation)
            ++over_ticks;
        economy_report rep;
        const unit_upkeep_tick t = run_unit_upkeep(f.w, reg, rep);
        unmet_ticks += t.unmet;
        const auto flows = clear_markets(f.w, reg, rep);
        if (const auto it = flows.find(f.corp); it != flows.end())
            spent += it->second.expenditure;
        expect += need * posted;
        const int sf = f.w.units.at(u).supply_factor_permille;
        if (sf < prev)
            ++falls;
        prev = sf;
    }
    check(unmet_ticks == 0, "U12 every one of twelve draws is met (no one-in-four pulse)");
    check(over_ticks == 0, "U12 the posted price never rises over the ceiling");
    check(falls == 0 && f.w.units.at(u).supply_factor_permille == 1000,
          "U12 the supply factor only climbs, to full strength");
    check(near(spent, expect, 1e-2f), "U12 every tick billed need x that tick's posted price");
    check(near(f.w.markets.at(mid).inventory[ORD], 100.0f - 12.0f * need),
          "U12 the shelf gave up exactly twelve ticks of need");
}

void u12_fed_every_tick_beside_a_full_shelf()
{
    std::printf("\n-- U12: BL-1172 k > 0 (shipped k = 1 first), twelve ticks beside a full shelf with no listing --\n");
    for (const float k : k_shelf_tick_sweep)
        u12_at(k);
}

// ---------------------------------------------------------------------------
// U13 — HISTORICAL (counterfactual since k = 1, 2026-10-07): THE KNOWN COST OF
// k = 0: A UNIT BESIDE A FULL SHELF PULSES
// ---------------------------------------------------------------------------
// NOT A STATEMENT THAT THE PATTERN IS RIGHT. Ben's ruling (2026-10-03,
// MARKETS.md § Price resolution): supply is listings only — k = 0 — until shelf
// spoilage (BL-1179) lets a glut drain, because every k above 0 left fewer
// firms. The price of that ruling is this pattern, measured and bounded here so
// it can only get BETTER unnoticed, never worse: U12's scenario (twelve ticks,
// a unit beside a 100-unit shelf, nobody listing) at the HISTORICAL k = 0.
//
// MEASURED TRACE (posted price as x base, outcome, supply factor after):
//   t1 1.50x met 700 | t2 5.75x refused 650 | t3 3.38x refused 600 | t4 2.19x refused 550
//    t5 1.59x met 650 | t6 5.80x refused 600 | t7 3.40x refused 550 | t8 2.20x refused 500
//    t9 1.60x met 600 | t10 5.80x refused 550 | t11 3.40x refused 500 | t12 2.20x refused 450
//    => fed 3 of 12, never more than 3 ticks running refused, lowest 450.
//    Carried to tick 48: fed 12 of 48; each 4-tick cycle nets -50 permille
//    (+100 on the met tick, -50 x 3 refused): over ticks 37-48 it falls
//    from 250 to 0, and from there it cycles 100, 50, 0, 0 for good — a unit
//    fed only from a shelf nobody lists into starves to (near) zero strength.
//
// Why: with no listing, its own want is demand against zero supply, so the
// price resolves toward 10x (1.5x -> 5.75x); over the 2x ceiling the unit does
// not bid, the price eases back over three ticks (EMA toward base), and it
// buys again. FINANCE.md § Standing-force upkeep states this as k = 0's cost.

void u13_known_cost_at_k0()
{
    std::printf("\n-- U13: HISTORICAL k = 0 (counterfactual) — a unit beside a full shelf, no listing --\n");

    constexpr float base     = 43.0f;
    constexpr float per_head = 0.1f;
    constexpr int   heads    = 10;

    fixture f = make_fixture();
    const entity_id u = add_unit(f, ROW_LEVY, heads, f.base, 600);
    const entity_id mid = f.w.create_entity();
    {
        market_component mc{};
        mc.body        = f.body;
        mc.centre_tile = f.tile;
        mc.base_price[ORD] = base;
        mc.price[ORD]      = base * 1.5f;
        mc.inventory[ORD]  = 100.0f;
        f.w.markets[mid] = mc;
    }
    recipe_registry reg = registry_with_upkeep(0.0f, per_head, /*decay*/ 50, /*recovery*/ 100);
    {
        price_band_params pb;
        pb.floor_mult = 0.25f; pb.ceil_mult = 10.0f; pb.reservation_mult = k_shipped_reservation;
        pb.shelf_supply_ticks = k_historical_shelf_ticks; // HISTORICAL k (Ben, 2026-10-03; k = 1 since 2026-10-07)
        reg.set_price_band(pb);
    }

    int fed = 0, longest_gap = 0, gap = 0, min_sf = 1000;
    for (int tick = 0; tick < 12; ++tick)
    {
        const float posted = f.w.markets.at(mid).price[ORD];
        economy_report rep;
        const unit_upkeep_tick t = run_unit_upkeep(f.w, reg, rep);
        clear_markets(f.w, reg, rep);
        const int sf = f.w.units.at(u).supply_factor_permille;
        const bool met = (t.unmet == 0);
        std::printf("     tick %2d  posted %5.2fx  %s  supply %4d\n", tick + 1, posted / base,
                    met ? "met    " : "refused", sf);
        if (met) { ++fed; gap = 0; } else { ++gap; longest_gap = std::max(longest_gap, gap); }
        min_sf = std::min(min_sf, sf);
    }
    std::printf("     fed %d of 12, longest run refused %d, lowest supply %d\n", fed, longest_gap, min_sf);
    check(fed >= 3, "U13 HISTORICAL k = 0: fed at least 3 of 12 ticks beside a full shelf");
    check(longest_gap <= 3, "U13 HISTORICAL k = 0: never refused more than 3 ticks running");
    check(min_sf >= 450, "U13 HISTORICAL k = 0: supply never falls below 450");

    // The same run carried on to tick 48: the cycle repeats (one met tick in
    // four), and each cycle nets -50 permille, so the factor walks down to the
    // cycle's floor (100, 50, 0, 0) and stays. Bounded at its measured value.
    int fed_long = fed, end_min = 1000, end_max = 0;
    for (int tick = 12; tick < 48; ++tick)
    {
        economy_report rep;
        const unit_upkeep_tick t = run_unit_upkeep(f.w, reg, rep);
        clear_markets(f.w, reg, rep);
        fed_long += (t.unmet == 0) ? 1 : 0;
        if (tick >= 36)
        {
            end_min = std::min(end_min, f.w.units.at(u).supply_factor_permille);
            end_max = std::max(end_max, f.w.units.at(u).supply_factor_permille);
        }
    }
    std::printf("     to tick 48: fed %d of 48; supply over ticks 37-48 cycles %d..%d\n",
                fed_long, end_min, end_max);
    check(fed_long >= 12 && end_max >= 250,
          "U13 HISTORICAL k = 0: over 48 ticks fed at least 12, and the late cycle peaks at 250 or more");
}


// --- U14: refit conserves men and goods (BL-1423) ---------------------------
//
// MILITARY.md § Land — equipment, refit and manpower: a wounded unit regains HP by
// drawing equipment off the shelf and men from its nation's recruit pool; a unit whose
// kit cannot be bought, or whose pool is empty, stays wounded. CONSERVATION: the men a
// unit regains equal the recruits its pool gives, and the goods its shelves lose equal
// those men x `refill_goods_per_man`. Driven through the economy step's own three calls
// (plan -> the resolver's whole-recruit grant -> apply), with the grant written by hand
// so the share is the row's choice.

/// The first MODERN infantry row: a campaign row with a land class and a gate.
uint16_t modern_infantry_row()
{
    const std::vector<roster_row>& t = unit_roster_table();
    for (std::size_t i = 0; i < t.size(); ++i)
        if (t[i].band == roster_band::modern && land_class_for(t[i]) == land_class::infantry)
            return static_cast<uint16_t>(i);
    return 0;
}

/// The lp_tick the resolver would write for @p plan at @p share_permille: each row's
/// recruits granted whole, floor(planned x share / 1000), ascending unit id.
lp_tick grant(const std::vector<recruit_refill>& plan, int share_permille)
{
    lp_tick lp;
    for (const recruit_refill& r : plan)
    {
        lp_supply_row s;
        s.unit               = r.unit;
        s.nation             = r.nation;
        s.share_permille     = share_permille;
        s.recruits_delivered = static_cast<int>(static_cast<int64_t>(r.planned) * share_permille / 1000);
        lp.supplies.push_back(s);
    }
    return lp;
}

/// Total shelf stock of every good on the fixture's markets.
std::array<float, resource_count> shelves(const fixture& f)
{
    std::array<float, resource_count> s{};
    for (const auto& [mid, mc] : f.w.markets)
        for (std::size_t r = 0; r < resource_count; ++r)
            s[r] += mc.inventory[r];
    return s;
}

void u14_refit_conserves()
{
    std::printf("\n-- U14  refit: men from the pool, kit off the shelf, conserved (BL-1423) --\n");
    const recipe_registry reg; // no supply-draw credit price: the money rows set their own
    const uint16_t row = modern_infantry_row();
    check(row != 0 && land_class_for(unit_roster_table()[row]) == land_class::infantry,
          "U14 anchor: a modern infantry row exists");

    // The fixture's design: an assault rifle in the weapon slot - kit goods of 2 small arms.
    unit_design kit{};
    const uint16_t ar = kit_item_by_id("inf.weapon.assault_rifle");
    kit.fit[0] = kit_variant_of(ar);

    const auto stocked = [&](fixture& f, float qty) {
        std::array<float, resource_count>& sh = body_shelf(f);
        for (std::size_t r = 0; r < resource_count; ++r) sh[r] = qty;
    };
    const auto wounded = [&](fixture& f, int count, int est) {
        const entity_id u = add_unit(f, row, count, f.base);
        f.w.units.at(u).establishment = est;
        f.w.units.at(u).kit = kit;
        return u;
    };

    // Per man: the kit (2 small arms) and each gated axis's 5 at its first candidate,
    // all over the 50 men a hire raises.
    fixture pf = make_fixture();
    stocked(pf, 100.0f);
    unit_component probe{};
    probe.type  = row;
    probe.kit   = kit;
    probe.owner = pf.corp;
    const std::array<float, resource_count> per = refill_goods_per_man(pf.w, probe);
    const std::size_t SA = static_cast<std::size_t>(resource_type::small_arms);
    check(near(per[SA], 2.0f / 50.0f, 1e-6f), "U14a a man's kit share is the design's kit goods over 50 men (2 small arms -> 0.04)");
    float per_sum = 0.0f;
    for (const float q : per) per_sum += q;
    int gated = 0;
    for (std::size_t i = 0; i < hire_axis_count; ++i)
        gated += gate_axis_q(unit_roster_table()[row].gate, static_cast<hire_axis>(i)) > 0 ? 1 : 0;
    check(near(per_sum, (2.0f + hire_axis_cost * static_cast<float>(gated)) / 50.0f, 1e-6f),
          "U14b the basket is the kit plus the row's gated hire goods (5 an axis), over 50 men");

    {
        fixture f = make_fixture();
        stocked(f, 100.0f);
        f.w.nations.at(f.corp).land_recruits = 100;
        const entity_id u = wounded(f, 30, 50);
        const std::array<float, resource_count> before = shelves(f);
        const float tre0 = f.w.nations.at(f.corp).treasury;
        const std::vector<recruit_refill> plan = plan_recruit_refills(f.w, reg);
        refit_tally t;
        const int n = apply_recruit_refills(f.w, plan, grant(plan, 1000), &t);
        const std::array<float, resource_count> after = shelves(f);
        bool goods_ok = true;
        float spent = 0.0f;
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            goods_ok = goods_ok && near(before[r] - after[r], per[r] * 20.0f, 1e-3f)
                                && near(t.goods[r], per[r] * 20.0f, 1e-3f);
            spent += t.goods[r] * 1.0f; // every good priced 1
        }
        check(plan.size() == 1 && n == 20 && f.w.units.at(u).count == 50
                  && f.w.nations.at(f.corp).land_recruits == 80 && t.men == 20,
              "U14c a unit 20 men short, full share, pool 100: regains 20 men, the pool gives 20");
        check(goods_ok, "U14d CONSERVATION: the shelves lose exactly 20 x the per-man basket, as the tally says");
        check(near(tre0 - f.w.nations.at(f.corp).treasury, spent, 1e-2f),
              "U14e the kit is bought at the posted price, from the treasury");
    }
    {
        fixture f = make_fixture();
        stocked(f, 100.0f);
        f.w.nations.at(f.corp).land_recruits = 0;
        const entity_id u = wounded(f, 30, 50);
        const std::array<float, resource_count> before = shelves(f);
        const std::vector<recruit_refill> plan = plan_recruit_refills(f.w, reg);
        refit_tally t;
        apply_recruit_refills(f.w, plan, grant(plan, 1000), &t);
        check(plan.empty() && f.w.units.at(u).count == 30 && shelves(f) == before && t.men == 0,
              "U14f an empty pool: the unit stays wounded and no kit is bought");
    }
    {
        fixture f = make_fixture();
        stocked(f, 100.0f);
        body_shelf(f)[SA] = 0.0f; // no small arms anywhere
        f.w.nations.at(f.corp).land_recruits = 100;
        const entity_id u = wounded(f, 30, 50);
        const std::vector<recruit_refill> plan = plan_recruit_refills(f.w, reg);
        refit_tally t;
        apply_recruit_refills(f.w, plan, grant(plan, 1000), &t);
        check(plan.empty() && f.w.units.at(u).count == 30 && f.w.nations.at(f.corp).land_recruits == 100,
              "U14g kit the shelves cannot supply: the unit stays wounded, the pool keeps its men");
    }
    {
        fixture f = make_fixture();
        stocked(f, 100.0f);
        body_shelf(f)[SA] = per[SA] * 7.0f; // the small arms for seven men
        f.w.nations.at(f.corp).land_recruits = 100;
        const entity_id u = wounded(f, 30, 50);
        const std::vector<recruit_refill> plan = plan_recruit_refills(f.w, reg);
        refit_tally t;
        const int n = apply_recruit_refills(f.w, plan, grant(plan, 1000), &t);
        check(n == 7 && f.w.units.at(u).count == 37 && f.w.nations.at(f.corp).land_recruits == 93
                  && near(t.goods[SA], per[SA] * 7.0f, 1e-4f),
              "U14h a shelf holding seven men's kit refits seven: men and goods conserved");
    }
    {
        fixture f = make_fixture();
        stocked(f, 100.0f);
        f.w.nations.at(f.corp).land_recruits = 100;
        const entity_id u = wounded(f, 30, 50);
        const std::vector<recruit_refill> plan = plan_recruit_refills(f.w, reg);
        const std::array<float, resource_count> before = shelves(f);
        refit_tally t;
        apply_recruit_refills(f.w, plan, grant(plan, 0), &t); // past the 8-tile draw: share 0
        check(f.w.units.at(u).count == 30 && f.w.nations.at(f.corp).land_recruits == 100 && shelves(f) == before,
              "U14i past the 8-tile draw (share 0) no recruit reaches it and no kit is bought");
        fixture g = make_fixture();
        stocked(g, 100.0f);
        g.w.nations.at(g.corp).land_recruits = 100;
        const entity_id v = wounded(g, 30, 50);
        const std::vector<recruit_refill> gp = plan_recruit_refills(g.w, reg);
        refit_tally gt;
        const int gn = apply_recruit_refills(g.w, gp, grant(gp, 500), &gt);
        check(gn == 10 && g.w.units.at(v).count == 40 && g.w.nations.at(g.corp).land_recruits == 90
                  && near(gt.goods[SA], per[SA] * 10.0f, 1e-4f),
              "U14j at half share, half the plan: 10 men, 10 recruits, 10 men's kit");
    }
    {
        // Two wounded units on one short pool: the lower id is served first.
        fixture f = make_fixture();
        stocked(f, 100.0f);
        f.w.nations.at(f.corp).land_recruits = 25;
        const entity_id a = wounded(f, 30, 50);
        const entity_id b = wounded(f, 30, 50);
        const std::vector<recruit_refill> plan = plan_recruit_refills(f.w, reg);
        refit_tally t;
        apply_recruit_refills(f.w, plan, grant(plan, 1000), &t);
        check(a < b && f.w.units.at(a).count == 50 && f.w.units.at(b).count == 35
                  && f.w.nations.at(f.corp).land_recruits == 0 && t.men == 25,
              "U14k a short pool serves the lower unit id first (20, then 5); men conserved");
    }
    {
        // Readiness recovers OUT OF CONTACT, never above morale (MILITARY.md § Land — the
        // unit's stats) - the existing daily recovery, asserted beside the refit.
        fixture f = make_fixture();
        const entity_id u = wounded(f, 50, 50);
        f.w.units.at(u).readiness_permille = 200;
        f.w.units.at(u).morale_permille    = 600;
        f.w.units.at(u).supply_factor_permille = 600;
        int peak = 0;
        for (int d = 0; d < 30; ++d)
        {
            recover_out_of_contact(f.w);
            peak = std::max(peak, f.w.units.at(u).readiness_permille);
        }
        check(f.w.units.at(u).readiness_permille == f.w.units.at(u).morale_permille && peak <= 600,
              "U14l out of contact, readiness climbs to its morale and never past it");
    }
    {
        // BL-1423 cold review, re-ruled by BL-1843 (LP cost model; LOGISTICS.md § A unit pays
        // its haul from the nearest road): NO HAUL AND NO CREDIT FOR A MAN NOBODY GETS. The
        // retired per-point credit price gives way to the SUPPLY BILL: each recruit's haul
        // (`lp_recruit_haul_weight` per man plus his kit's goods, at the route's rate) is billed
        // with his unit's supplies (`bill_unit_supplies`), and the treasury pays only for the
        // recruits that share delivers (MILITARY.md § Recruits: "The refill is granted in WHOLE
        // recruits"). Two nations share ONE market whose small arms cover 25 men; nation A's
        // treasury holds its supplies' haul plus 8.5 men's kit and haul. Through the step's own
        // order - plan, the bill (charged), apply - every recruit whose haul is paid is
        // delivered: nothing is short of kit or purse, the haul billed for recruits is exactly
        // the delivered men's, and each treasury pays exactly its men's kit and haul.
        //
        // The fixture body is a 4 x 1 road: the shared market's centre on A's base tile
        // (column 0), B's base on column 1, which clears in that market, and B's OWN market's
        // centre on column 3 (B's ground, an empty shelf). B's kit comes off the shared shelf
        // (its `corp_markets` include it); its haul from its own centre, 2 tiles - an army is
        // fed only from its own nation's market (Ben, 2026-12-08, NR-1366).
        const recipe_registry& creg = reg;
        fixture f = make_fixture();
        f.w.bodies.at(f.body).grid_width  = 4;
        f.w.bodies.at(f.body).grid_height = 1;
        stocked(f, 100.0f);
        body_shelf(f)[SA] = per[SA] * 25.0f; // small arms for 25 men, for both nations
        // Nation B: its own base on a second tile of the same body - the same market.
        const entity_id nb = f.w.create_entity();
        nation_component ncb{};
        ncb.name = "Second";
        ncb.treasury = 10000.0f;
        f.w.nations[nb] = ncb;
        const entity_id tb = add_tile(f.w, f.body);
        f.w.tiles.at(f.tile).grid_x = 0;
        f.w.tiles.at(tb).grid_x     = 1;
        for (const entity_id t : {f.tile, tb})
        {
            f.w.tiles.at(t).substrate = terrain_substrate::sedimentary;
            f.w.tiles.at(t).landform  = terrain_landform::plains;
        }
        const entity_id t2 = add_tile(f.w, f.body), t3 = add_tile(f.w, f.body);
        f.w.tiles.at(t2).grid_x = 2;
        f.w.tiles.at(t3).grid_x = 3;
        for (const entity_id t : {t2, t3})
        {
            f.w.tiles.at(t).substrate = terrain_substrate::sedimentary;
            f.w.tiles.at(t).landform  = terrain_landform::plains;
        }
        f.w.set_tile_nation(f.tile, f.corp);
        for (const entity_id t : {tb, t2, t3})
            f.w.set_tile_nation(t, nb);
        {
            const entity_id mb = f.w.create_entity();
            market_component mc{};
            mc.body        = f.body;
            mc.centre_tile = t3;
            for (std::size_t r = 0; r < resource_count; ++r) mc.base_price[r] = 1.0f;
            mc.price = mc.base_price;
            f.w.markets[mb] = mc;
        }
        lay_road_edge(f.w, f.tile, road_side_between(f.w, f.tile, tb), 1);
        lay_road_edge(f.w, tb, road_side_between(f.w, tb, t2), 1);
        lay_road_edge(f.w, t2, road_side_between(f.w, t2, t3), 1);
        invalidate_logistics_caches(f.w);
        const entity_id bb = f.w.create_entity();
        building_component bcb{};
        bcb.type = building_type::military_base;
        bcb.tile = tb;
        bcb.ticks_remaining = 0;
        f.w.buildings[bb] = bcb;
        f.w.nations[nb].state_assets.push_back(bb);
        f.w.nations.at(f.corp).land_recruits = 100;
        f.w.nations.at(nb).land_recruits     = 100;
        const entity_id a = wounded(f, 30, 50); // nation A, the lower id
        const entity_id b = wounded(f, 30, 50);
        f.w.units.at(b).owner = nb;
        f.w.units.at(b).position = tb;
        f.w.units.at(b).muster_base = bb;

        float per_sum = 0.0f;
        for (const float q : per) per_sum += q;
        // A's haul, read off a dry preview: its supplies' bill, and one recruit's haul.
        float a_supplies = -1.0f, recruit_haul = -1.0f;
        {
            const std::vector<recruit_refill> p0 = plan_recruit_refills(f.w, creg);
            const std::vector<lp_supply_claim> c0 = collect_supply_claims(f.w, creg, p0);
            const lp_tick t0 = preview_supply_bills(f.w, creg, c0);
            for (const lp_supply_claim& c : c0)
                if (c.unit == a)
                    for (const lp_supply_row& s : t0.supplies)
                        if (s.unit == a && c.weight > 0.0f && s.need > 0.0f)
                        {
                            const float per_weight = s.need / c.weight;
                            recruit_haul = c.weight_per_recruit * per_weight;
                            a_supplies   = s.need - static_cast<float>(c.recruits) * recruit_haul;
                        }
        }
        const float per_man_money = per_sum * 1.0f + recruit_haul; // kit at 1 + his haul
        f.w.nations.at(f.corp).treasury = a_supplies + per_man_money * 8.5f; // room for eight men
        const float ta0 = f.w.nations.at(f.corp).treasury, tb0 = f.w.nations.at(nb).treasury;

        const std::vector<recruit_refill> plan = plan_recruit_refills(f.w, creg);
        const std::vector<lp_supply_claim> claims = collect_supply_claims(f.w, creg, plan);
        const lp_tick lp = preview_supply_bills(f.w, creg, claims, /*charge=*/true);
        refit_tally t;
        const int n = apply_recruit_refills(f.w, plan, lp, &t);
        const int got_a = f.w.units.at(a).count - 30, got_b = f.w.units.at(b).count - 30;
        // The haul billed for RECRUITS: each row's payment less its supplies' share.
        float b_supplies = 0.0f, b_recruit_haul = 0.0f;
        for (const lp_supply_claim& c : claims)
            if (c.unit == b)
                for (const lp_supply_row& s : lp.supplies)
                    if (s.unit == b && c.weight > 0.0f)
                    {
                        b_recruit_haul = c.weight_per_recruit * (s.need / c.weight);
                        b_supplies     = s.need - static_cast<float>(c.recruits) * b_recruit_haul;
                    }
        float billed = 0.0f;
        for (const lp_supply_row& srow : lp.supplies) billed += srow.granted;
        const float recruit_billed = billed - a_supplies - b_supplies;
        std::printf("        A: supplies %.5f, a recruit's haul %.5f, kit %.5f; got A %d, B %d; "
                    "haul paid for recruits %.5f (owed for %d delivered: %.5f)\n",
                    a_supplies, recruit_haul, per_sum, got_a, got_b, recruit_billed, n,
                    static_cast<float>(got_a) * recruit_haul + static_cast<float>(got_b) * b_recruit_haul);
        check(a_supplies >= 0.0f && recruit_haul > 0.0f
                  && got_a == 8 && got_b == 17 && n == 25 && t.short_of_goods == 0,
              "U14m two nations, one 25-man shelf, A's room for 8 (kit and haul): A gets 8, B the shelf's other 17, "
              "none short of kit or purse");
        check(near(recruit_billed, static_cast<float>(got_a) * recruit_haul + static_cast<float>(got_b) * b_recruit_haul, 1e-3f),
              "U14n the haul billed for recruits is exactly the delivered men's (no credit for a man nobody gets)");
        check(near(ta0 - f.w.nations.at(f.corp).treasury, a_supplies + per_man_money * 8.0f, 1e-2f)
                  && near(tb0 - f.w.nations.at(nb).treasury, b_supplies + (per_sum + b_recruit_haul) * 17.0f, 1e-2f)
                  && f.w.nations.at(f.corp).land_recruits == 92 && f.w.nations.at(nb).land_recruits == 83,
              "U14o each treasury pays exactly its supplies' haul and its delivered men's kit and haul; "
              "each pool gives exactly its men");
        bool goods_ok = true;
        for (std::size_t r = 0; r < resource_count; ++r)
            goods_ok = goods_ok && near(t.goods[r], per[r] * 25.0f, 1e-3f);
        check(goods_ok, "U14p the goods bought are exactly 25 x the per-man basket (clamped to what the shelf sold)");
    }
}

} // namespace

// BL-1748 (MILITARY.md § The unit model, "Only the people grow"): a full unit of any class,
// counted in its class's elements, costs exactly what a 50-man unit of its row did - its
// credit upkeep, its goods, its strength - and a half-strength one half of that.
void u15_class_sized_costs_as_fifty()
{
    std::printf("\n-- U15 a class-sized unit costs as the old 50 did (BL-1748) --\n");
    unit_upkeep_params p;
    p.credits_per_head           = 2.0f;
    p.credits_per_head_per_power = 0.001f;
    p.goods_per_head[static_cast<std::size_t>(resource_type::ordnance)] = 0.5f;
    fixture f = make_fixture();
    bool same = true, half = true, strength = true, any = false;
    for (int c = 0; c < land_class_count; ++c)
    {
        const land_class cls = static_cast<land_class>(c);
        if (cls == land_class::none) continue;
        const int row = modern_row_for(cls);
        if (row < 0) continue;
        any = true;
        const int est = land_class_size_of(cls).establishment;
        unit_component old{};
        old.type = static_cast<uint16_t>(row); old.owner = f.corp; old.position = f.base;
        old.count = k_reference_men; old.establishment = k_reference_men;
        old.supply_factor_permille = 1000;
        unit_component sized = old;
        sized.class_sized = true; sized.count = est; sized.establishment = est;
        unit_component halfu = sized;
        halfu.count = est / 2;
        const unit_upkeep_draw a = resolve_unit_upkeep(old, p), b = resolve_unit_upkeep(sized, p);
        const unit_upkeep_draw h = resolve_unit_upkeep(halfu, p);
        bool g_same = true, g_half = true;
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            g_same = g_same && near(a.goods[r], b.goods[r], 1e-4f);
            g_half = g_half && near(h.goods[r], a.goods[r] * static_cast<float>(est / 2) / static_cast<float>(est), 1e-4f);
        }
        std::printf("      %-6d %4d elements: credits %.3f / %.3f, half %.3f\n", row, est, a.credits, b.credits, h.credits);
        same = same && near(a.credits, b.credits, 1e-4f) && g_same && a.any_goods == b.any_goods;
        half = half && near(h.credits, a.credits * static_cast<float>(est / 2) / static_cast<float>(est), 1e-4f) && g_half;
        f.w.units.clear();
        const entity_id ua = f.w.create_entity(); f.w.units[ua] = old;
        const entity_id ub = f.w.create_entity(); f.w.units[ub] = sized;
        strength = strength && unit_strength(f.w, f.w.units.at(ua)) == unit_strength(f.w, f.w.units.at(ub));
    }
    check(any, "U15 anchor: the roster fields a modern row of every land class");
    check(same, "U15a a full class-sized unit draws the credits and goods a 50-man unit of its row did");
    check(half, "U15b a half-strength one draws half");
    check(strength, "U15c and its derived strength is the 50-man unit's");
}

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0); // every row reaches the log, even before a crash
    std::printf("=== unit upkeep + derived strength (BL-454 / BL-459 / BL-654) ===\n");

    roster_anchors();
    u1_exact_charge();
    u2_shortfall_decay();
    u3_orphan_cleanup();
    u4_determinism();
    u5_inert_at_zero();
    u6_derived_strength();
    u7_adapter();
    // BL-1407: U8-U13 (the reservation ceiling, half-fed settling, the posted-
    // price bill, the two-good draw, the fed-every-tick and known-cost rows) all
    // measure the unit's credits+goods DRAW, which only a corporation's unit
    // made; every unit is a nation's now and takes the garrison branch (see
    // retired_row above). RETIRED with the vector — not run.
    (void)&u8_the_reservation_ceiling;
    (void)&u9_half_fed_settles_at_half;
    (void)&u10_a_shelf_draw_pays_the_posted_price;
    (void)&u11_one_good_over_one_under;
    (void)&u12_fed_every_tick_beside_a_full_shelf;
    (void)&u13_known_cost_at_k0;
    u14_refit_conserves(); // BL-1423
    u15_class_sized_costs_as_fifty(); // BL-1748

    std::printf("\n=== %d passed, %d failed ===\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
