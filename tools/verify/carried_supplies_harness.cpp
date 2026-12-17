// carried_supplies_harness.cpp — BL-1452 (carried supplies; MILITARY.md § Carried
// supplies, Ben 2026-10-29).
//
// A unit carries food, ammunition and equipment, each per-mille of full, drained daily
// and refilled at its supply factor's share of each stock's daily need. Measured against
// the AUTHORED rates (scripts/economy.lua § economy.military.carried_supplies):
//
//   S1  full cover stays full — in camp for a quarter, and fighting;
//   S2  half cover drains more slowly than its need: share x (need + restock), the
//       restock half a day's full rate (Ben, 2026-10-29);
//   S3  the hunger step: at 999 food the attack and readiness recovery take a flat -15%;
//   S4  starvation kills a unit in exactly 180 days at zero food — alive on day 179,
//       gone from the world by day 181 — and returning food stops the loss;
//   S5  a starving unit's readiness is capped at its men over establishment;
//   S6  ammunition is floored at 20%; equipment is not: at 0 equipment a unit lands no hits;
//   S7  the save round-trips the stocks and the carry; v66 (air then supplies), v65
//       (air, stocks full) and v64 (neither) streams all read; a
//       corrupt record is refused whole;
//   S8  determinism: the same fixture twice is byte-identical;
//   S9  the loader rejects a rate that is not an integer per-mille;
//   S10 the remainder carry: cover at or past break-even never drains a full stock,
//       a fractional gain accrues exactly, and an exact break-even holds for years;
//   S11 the quiet world: a fed world at peace costs no daily churn;
//   S12 the settle keeps every stock full: a settle-stamped day moves none;
//   S13 only the road gap starves: an unpaid unit on covered ground keeps its stocks
//       full while its supply factor (and so its morale) falls;
//   S14 the ground wears kit (BL-1455's hook): light armour on dunes (authored wear 1.5)
//       drains its equipment half again as fast as on plains.
//
// Build: bash tools/verify/build_lua_harness.sh carried_supplies_harness. Run from the
// repo root.

#include "world/battle_system.hpp"
#include "world/campaign_battle.hpp"
#include "world/campaign_settle.hpp"
#include "world/carried_supplies.hpp"
#include "world/components.hpp"
#include "world/corp_command.hpp"
#include "world/economy_system.hpp"
#include "world/province.hpp"
#include "world/recipe_registry.hpp"
#include "world/stance.hpp"
#include "world/unit_roster.hpp"
#include "world/world.hpp"
#include "world/world_save.hpp"
#include "scripting/lua_state.hpp"

#include <algorithm>
#include <cstdio>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int g_pass = 0, g_fail = 0;

/// The first LIVE day stamp (Ben, 2026-10-29: starvation runs from the handoff). Every
/// fixture day below is stamped from here, as the campaign's are; a day stamped below
/// it is a settle day and leaves the stocks full (S12).
const int k_live = military_quarter_day_base(k_campaign_settle_ticks);

void check(bool ok, const char* what)
{
    std::printf("  %s  %s\n", ok ? "PASS" : "FAIL", what);
    ok ? ++g_pass : ++g_fail;
}

std::string to_bytes(const world& w)
{
    std::ostringstream o(std::ios::binary);
    write_world_snapshot(w, o);
    return o.str();
}

bool from_bytes(const std::string& b, world& w)
{
    std::istringstream in(b, std::ios::binary);
    return read_world_snapshot(w, in);
}

entity_id make_row_body(world& w, int gw)
{
    const entity_id body = w.create_entity();
    body_component bc{};
    bc.grid_width  = gw;
    bc.grid_height = 1;
    w.bodies[body] = bc;
    for (int c = 0; c < gw; ++c)
    {
        const entity_id t = w.create_entity();
        tile_component tc{};
        tc.body          = body;
        tc.grid_x        = c;
        tc.grid_y        = 0;
        tc.substrate     = terrain_substrate::sedimentary;
        tc.cover         = terrain_cover::grass;
        tc.cover_density = 150;
        tc.landform      = terrain_landform::plains;
        w.tiles[t]       = tc;
    }
    return body;
}

entity_id tile_at(world& w, entity_id body, int c)
{
    return body_tile_grid(w, body)[static_cast<std::size_t>(c)];
}

entity_id add_nation(world& w, entity_id body, int from, int to)
{
    const entity_id n = w.create_entity();
    nation_component nc{};
    nc.name     = "Fixture";
    nc.treasury = 100000.0f;
    for (int c = from; c <= to; ++c)
    {
        const entity_id t = tile_at(w, body, c);
        nc.tiles.push_back(t);
        w.tile_to_nation[t] = n;
    }
    w.nations[n] = nc;
    return n;
}

entity_id add_unit(world& w, entity_id owner, entity_id tile, uint16_t type, int count)
{
    const entity_id u = w.create_entity();
    unit_component uc{};
    uc.owner         = owner;
    uc.position      = tile;
    uc.count         = count;
    uc.establishment = count;
    uc.type          = type;
    w.units[u]       = uc;
    return u;
}

/// The day's net change of a stock in millionths of full: share x (spend + restock) - spend.
int64_t net_u(const carried_supply_params& p, int spend, int full_rate, int share)
{
    return static_cast<int64_t>(share) * (static_cast<int64_t>(spend) * 1000
                                          + static_cast<int64_t>(full_rate) * p.restock_permille)
         - static_cast<int64_t>(spend) * k_supply_remainder_unit;
}

/// A stock after @p days from @p from at a constant net (clamped), per-mille.
int after_days(int from, int64_t net, int days)
{
    const int64_t v = std::clamp<int64_t>(static_cast<int64_t>(from) * k_supply_remainder_unit
                                              + net * days, 0, 1000LL * k_supply_remainder_unit);
    return static_cast<int>(v / k_supply_remainder_unit);
}

uint16_t infantry() { return static_cast<uint16_t>(modern_row_for(land_class::infantry)); }

/// A lone unit in camp on its own ground, at @p supply.
struct camp
{
    world     w;
    entity_id u = null_entity;
};

void build_camp(camp& c, int supply, int men = 1000)
{
    const entity_id body = make_row_body(c.w, 6);
    const entity_id n    = add_nation(c.w, body, 0, 5);
    c.u = add_unit(c.w, n, tile_at(c.w, body, 2), infantry(), men);
    c.w.units.at(c.u).supply_factor_permille = c.w.units.at(c.u).lp_share_permille = supply;
}

/// Two hostile nations, the attacker's stack adjacent to the defender's and ordered onto it.
struct duel
{
    world     w;
    entity_id ua = null_entity, ud = null_entity;
};

void build_duel(duel& d, int att_men, int def_men)
{
    const entity_id body = make_row_body(d.w, 8);
    const entity_id att  = add_nation(d.w, body, 0, 0);
    const entity_id def  = add_nation(d.w, body, 1, 7);
    d.w.provinces.seed = 0x1452u;
    build_province_partition(d.w, 0x1452u);
    (void)declare_hostile(d.w, att, def);
    d.ua = add_unit(d.w, att, tile_at(d.w, body, 0), infantry(), att_men);
    d.ud = add_unit(d.w, def, tile_at(d.w, body, 1), infantry(), def_men);
    movement_order mo;
    mo.path       = { tile_at(d.w, body, 0), tile_at(d.w, body, 1) };
    mo.dest       = mo.path.back();
    mo.next_index = 1;
    d.w.units.at(d.ua).order = mo;
}

/// The combatant the round builds from @p u (battle_system.cpp `build_combatants`).
land_combatant combatant_of(entity_id id, const unit_component& u)
{
    land_combatant c;
    c.unit      = id;
    c.men       = u.count;
    c.readiness = u.readiness_permille;
    c.morale    = u.morale_permille;
    c.supply    = carried_attack_permille(u);
    c.carried   = carried_combat_permille(u);
    c.stats     = unit_land_stats(u);
    return c;
}

/// The milli-hits an attacker of @p a lands in ONE round against a fresh defender.
int first_round_power(const unit_component& a)
{
    unit_component d = a;
    d.food_permille = d.ammo_permille = d.equipment_permille = 1000;
    std::vector<land_combatant> att = { combatant_of(1, a) };
    std::vector<land_combatant> def = { combatant_of(2, d) };
    campaign_battle_identity id;
    id.attacker = 10; id.defender = 11; id.tile = 12; id.tick = 1;
    campaign_battle_state st = begin_campaign_battle(id, att, def, terrain_substrate::sedimentary,
                                                     terrain_cover::grass, 150,
                                                     terrain_landform::plains);
    (void)step_campaign_battle(st, att, def);
    return st.rounds.empty() ? -1 : st.rounds[0].attacker_power;
}

} // namespace

int main()
{
    std::printf("=== carried supplies (BL-1452; MILITARY.md § Carried supplies) ===\n");

    lua_state lua;
    lua.load("scripts/recipes.lua");
    lua.load("scripts/economy.lua");
    recipe_registry reg;
    reg.load_from_lua(lua);
    const carried_supply_params& sp = reg.military().supplies;
    std::printf("  authored: food %d/day, ammunition %d/battle day, equipment %d/month + %d/battle day, "
                "restock %d permille of the full rate (break-even %.1f permille)\n",
                sp.food_per_day, sp.ammo_per_battle_day, sp.equipment_attrition_per_month,
                sp.equipment_per_battle_day, sp.restock_permille,
                1000.0 * 1000.0 / (1000.0 + sp.restock_permille));
    const carried_supply_params defaults{};
    check(sp.food_per_day == defaults.food_per_day && sp.ammo_per_battle_day == defaults.ammo_per_battle_day
              && sp.equipment_attrition_per_month == defaults.equipment_attrition_per_month
              && sp.fuel_per_day == defaults.fuel_per_day && sp.fuel_per_march_day == defaults.fuel_per_march_day
              && sp.fuel_per_battle_day == defaults.fuel_per_battle_day
              && sp.food_fill_rations_per_head == defaults.food_fill_rations_per_head
              && sp.ammo_fill_ordnance_per_head == defaults.ammo_fill_ordnance_per_head
              && sp.fuel_fill_refined_fuel_per_head == defaults.fuel_fill_refined_fuel_per_head
              && sp.equipment_per_battle_day == defaults.equipment_per_battle_day
              && sp.restock_permille == defaults.restock_permille,
          "S0 the C++ defaults match the authored rates");

    // -----------------------------------------------------------------------
    std::printf("\nS1 - full cover stays full\n");
    {
        camp c;
        build_camp(c, 1000);
        (void)advance_quarter_to(c.w, reg, 90, k_live);
        const unit_component& u = c.w.units.at(c.u);
        check(u.food_permille == 1000 && u.ammo_permille == 1000 && u.equipment_permille == 1000,
              "S1a a fully supplied unit in camp ends a quarter full");
        check(!carried_supplies_pending(c.w, sp), "S1b and is inert: no day is spent on it");

        duel d;
        build_duel(d, 2000, 2000);
        int fought_days = 0;
        bool full = true;
        for (int day = 1; day <= 6; ++day)
        {
            (void)run_military_day(d.w, reg, k_live + day);
            fought_days += d.w.battles.empty() ? 0 : 1;
            for (const entity_id id : { d.ua, d.ud })
                if (d.w.units.count(id) != 0)
                {
                    const unit_component& x = d.w.units.at(id);
                    full = full && x.ammo_permille == 1000 && x.equipment_permille == 1000
                        && x.food_permille == 1000;
                }
        }
        std::printf("      a 2000-a-side fight at full supply: %d days in battle\n", fought_days);
        check(fought_days > 0 && full, "S1c fighting at full cover, every stock stays full");
    }

    // -----------------------------------------------------------------------
    std::printf("\nS2 - half cover drains more slowly than its need\n");
    {
        camp c;
        build_camp(c, 500);
        (void)advance_quarter_to(c.w, reg, 10, k_live);
        const unit_component& u = c.w.units.at(c.u);
        const int64_t food_net = net_u(sp, sp.food_per_day, sp.food_per_day, 500);
        std::printf("      after 10 days at 500 supply: food %d (net %.2f a day), ammunition %d, equipment %d\n",
                    u.food_permille, static_cast<double>(food_net) / k_supply_remainder_unit,
                    u.ammo_permille, u.equipment_permille);
        check(food_net < 0 && -food_net < static_cast<int64_t>(sp.food_per_day) * k_supply_remainder_unit / 2
                  && u.food_permille == after_days(1000, food_net, 10),
              "S2a food falls by need - share x (need + restock): less than half the ration a day");
        check(u.ammo_permille == 1000 && u.equipment_permille == 1000,
              "S2b out of battle no ammunition is spent, and half cover more than meets camp wear");

        duel d;
        build_duel(d, 2000, 2000);
        d.w.units.at(d.ua).supply_factor_permille = d.w.units.at(d.ua).lp_share_permille = 500;
        (void)run_military_day(d.w, reg, k_live + 1); // the march opens the battle
        (void)run_military_day(d.w, reg, k_live + 2); // a day fought
        const unit_component& a = d.w.units.at(d.ua);
        const int64_t ammo_net = net_u(sp, sp.ammo_per_battle_day, sp.ammo_per_battle_day, 500);
        std::printf("      a day fought at 500 supply: ammunition %d, equipment %d\n",
                    a.ammo_permille, a.equipment_permille);
        check(!d.w.battles.empty() && a.ammo_permille == after_days(1000, ammo_net, 1),
              "S2c a day fought at half cover spends a quarter of a battle day's ammunition net");
    }

    // -----------------------------------------------------------------------
    std::printf("\nS3 - the hunger step at 999 food\n");
    {
        unit_component u{};
        u.count = 1000; u.establishment = 1000; u.type = infantry();
        const int full_atk = carried_attack_permille(u);
        const int full_pow = first_round_power(u);
        u.food_permille = 999;
        const int hungry_atk = carried_attack_permille(u);
        const int hungry_pow = first_round_power(u);
        u.food_permille = 1;
        const int low_atk = carried_attack_permille(u);
        std::printf("      attack term: full %d, 999 food %d, 1 food %d; first-round power %d -> %d\n",
                    full_atk, hungry_atk, low_atk, full_pow, hungry_pow);
        check(full_atk == 1000 && hungry_atk == 850 && low_atk == 850,
              "S3a below full food the attack is a flat 850 - a step, not a slope");
        check(full_pow > 0 && hungry_pow < full_pow && hungry_pow >= full_pow * 850 / 1000 - 1000
                  && hungry_pow <= full_pow * 850 / 1000 + 1000,
              "S3b and the round lands ~85% of the hits");

        camp a, b;
        build_camp(a, 1000);
        build_camp(b, 1000);
        a.w.units.at(a.u).readiness_permille = 0;
        b.w.units.at(b.u).readiness_permille = 0;
        b.w.units.at(b.u).food_permille = 999;
        b.w.units.at(b.u).supply_factor_permille = b.w.units.at(b.u).lp_share_permille = 1000;
        const campaign_battle_params bp{};
        recover_out_of_contact(a.w, bp);
        recover_out_of_contact(b.w, bp);
        const int ra = a.w.units.at(a.u).readiness_permille, rb = b.w.units.at(b.u).readiness_permille;
        std::printf("      one day's readiness recovery: fed %d, hungry %d\n", ra, rb);
        check(ra == bp.readiness_recovery_permille && rb == ra * 850 / 1000,
              "S3c a hungry unit recovers readiness 15% slower");
    }

    // -----------------------------------------------------------------------
    std::printf("\nS4 - starvation: the establishment over 180 days\n");
    {
        bool exact = true;
        for (const int men : { 1000, 997, 180, 7 })
        {
            camp c;
            build_camp(c, 0, men);
            c.w.units.at(c.u).food_permille = 0;
            const std::set<entity_id> none;
            int alive179 = -1, at180 = -1;
            for (int day = 1; day <= 180; ++day)
            {
                (void)run_carried_supplies_day(c.w, sp, none);
                if (day == 179) alive179 = c.w.units.at(c.u).count;
                if (day == 180) at180 = c.w.units.at(c.u).count;
            }
            std::printf("      establishment %4d: %d men on day 179, %d on day 180\n", men, alive179, at180);
            exact = exact && alive179 > 0 && at180 == 0;
        }
        check(exact, "S4a at zero food a unit is alive on day 179 and has no men on day 180");

        camp c;
        build_camp(c, 0, 1000);
        c.w.units.at(c.u).food_permille = 0;
        int gone_day = -1;
        for (int day = 1; day <= 200 && gone_day < 0; ++day)
        {
            (void)run_military_day(c.w, reg, k_live + day);
            if (c.w.units.count(c.u) == 0) gone_day = day;
        }
        std::printf("      through the daily pass: removed on day %d\n", gone_day);
        check(gone_day == 180, "S4b the daily pass removes it on day 180 - gone by day 181, not on 179");

        camp f;
        build_camp(f, 0, 1000);
        f.w.units.at(f.u).food_permille = 0;
        for (int day = 1; day <= 30; ++day) (void)run_military_day(f.w, reg, k_live + day);
        const int men30 = f.w.units.at(f.u).count;
        f.w.units.at(f.u).supply_factor_permille = f.w.units.at(f.u).lp_share_permille = 1000; // food returns
        for (int day = 31; day <= 60; ++day) (void)run_military_day(f.w, reg, k_live + day);
        const unit_component& fu = f.w.units.at(f.u);
        std::printf("      30 days starving: %d men; 30 more fed: %d men, food %d\n", men30, fu.count, fu.food_permille);
        check(men30 == 1000 - 1000 * 30 / 180 && fu.count == men30 && fu.starvation_carry == 0,
              "S4c returning food stops the loss, and does not return the men");
    }

    // -----------------------------------------------------------------------
    std::printf("\nS5 - a starving unit's readiness is capped at its men over establishment\n");
    {
        // 600 cover, below break-even: food stays at zero, but morale holds at 600, above
        // the HP share, so the ceiling read is starvation's, not morale's.
        camp c;
        build_camp(c, 600, 1000);
        c.w.units.at(c.u).food_permille = 0;
        for (int day = 1; day <= 90; ++day) (void)run_military_day(c.w, reg, k_live + day);
        const unit_component& u = c.w.units.at(c.u);
        std::printf("      after 90 days starving: %d of %d men, readiness %d, morale %d\n",
                    u.count, u.establishment, u.readiness_permille, u.morale_permille);
        check(u.count == 500 && u.readiness_permille == 500, "S5a readiness sits at the HP share, 500");
        check(carried_readiness_cap(u) == 500, "S5b the cap reads men over establishment");
    }

    // -----------------------------------------------------------------------
    std::printf("\nS6 - ammunition floored at 20%%, equipment unfloored\n");
    {
        unit_component u{};
        u.count = 1000; u.establishment = 1000; u.type = infantry();
        const int full_pow = first_round_power(u);
        u.ammo_permille = 0;
        const int dry = carried_combat_permille(u);
        const int dry_pow = first_round_power(u);
        u.ammo_permille = 500;
        const int half = carried_combat_permille(u);
        u.ammo_permille = 1000;
        u.equipment_permille = 0;
        const int bare = carried_combat_permille(u);
        const int bare_pow = first_round_power(u);
        u.equipment_permille = 500; u.ammo_permille = 500;
        const int both = carried_combat_permille(u);
        std::printf("      combat term: no ammunition %d, half %d, no equipment %d, half of both %d; "
                    "power full %d, dry %d, bare %d\n", dry, half, bare, both, full_pow, dry_pow, bare_pow);
        check(dry == 200 && dry_pow > 0, "S6a out of ammunition the unit still fights at 20%");
        check(half == 500 && both == 250, "S6b each stock scales in proportion, and the two multiply");
        check(bare == 0 && bare_pow == 0, "S6c at 0 equipment a unit lands no hits at all");

        // And in the world: an attacker with no equipment lands nothing on the defender.
        duel d;
        build_duel(d, 2000, 2000);
        d.w.units.at(d.ua).equipment_permille = 0;
        d.w.units.at(d.ua).supply_factor_permille = d.w.units.at(d.ua).lp_share_permille = 0;
        for (int day = 1; day <= 4; ++day) (void)run_military_day(d.w, reg, k_live + day);
        const int def_men = d.w.units.count(d.ud) ? d.w.units.at(d.ud).count : -1;
        std::printf("      a bare attacker after 4 days: defender %d of 2000\n", def_men);
        check(def_men == 2000, "S6d the round reads the stocks: the bare attacker kills no one");
    }

    // -----------------------------------------------------------------------
    std::printf("\nS7 - the save round-trips the stocks\n");
    {
        camp c;
        build_camp(c, 500, 1000); // half cover: food stays at 0, equipment refills with a remainder
        c.w.units.at(c.u).food_permille = 0;
        c.w.units.at(c.u).ammo_permille = 400;
        c.w.units.at(c.u).equipment_permille = 730;
        for (int day = 1; day <= 7; ++day) (void)run_military_day(c.w, reg, k_live + day);
        const unit_component& src = c.w.units.at(c.u);
        const std::string bytes = to_bytes(c.w);
        world back;
        const bool ok = from_bytes(bytes, back);
        const bool same = ok && back.units.count(c.u) != 0
            && back.units.at(c.u).food_permille == src.food_permille
            && back.units.at(c.u).ammo_permille == src.ammo_permille
            && back.units.at(c.u).equipment_permille == src.equipment_permille
            && back.units.at(c.u).starvation_carry == src.starvation_carry
            && back.units.at(c.u).equipment_remainder == src.equipment_remainder;
        std::printf("      saved food %d ammunition %d equipment %d (+%d/1e6) carry %d (v%u)\n", src.food_permille,
                    src.ammo_permille, src.equipment_permille, src.equipment_remainder, src.starvation_carry,
                    static_cast<unsigned>(world_save_version));
        check(src.starvation_carry != 0 && src.equipment_remainder != 0 && same,
              "S7a the stocks, their remainders and the starvation carry round-trip");
        check(ok && back.state_hash(7) == c.w.state_hash(7) && to_bytes(back) == bytes,
              "S7b the loaded world hashes and re-saves as the original");
        for (int day = 8; day <= 20; ++day)
        {
            (void)run_military_day(c.w, reg, k_live + day);
            (void)run_military_day(back, reg, k_live + day);
        }
        check(to_bytes(back) == to_bytes(c.w), "S7c and starves on identically");

        // THE SAVE STACK (v64 designs, v65 air, v66 supplies, v67 the battle carry, BL-1453):
        // a damaged building is the
        // air section's witness (its condition is that section's last record).
        const entity_id hub = c.w.create_entity();
        {
            building_component bc{};
            bc.type               = building_type::inland_logistics_hub;
            bc.tile               = c.w.units.at(c.u).position;
            bc.ticks_remaining    = 0;
            bc.condition_permille = 700;
            c.w.buildings[hub]    = bc;
        }
        const auto stocks_full = [&](const world& x) {
            return x.units.count(c.u) != 0 && unit_supplies_full(x.units.at(c.u));
        };
        const auto read_as = [&](void (*writer)(const world&, std::ostream&), world& into) {
            std::ostringstream o(std::ios::binary);
            writer(c.w, o);
            return from_bytes(o.str(), into);
        };
        world v67, v66, v65, v64;
        const bool r67 = from_bytes(to_bytes(c.w), v67);
        const bool r66 = read_as(&write_world_snapshot_pre_battle_carry, v66);
        const bool r65 = read_as(&write_world_snapshot_pre_supplies, v65);
        const bool r64 = read_as(&write_world_snapshot_pre_air, v64);
        const auto cond = [&](const world& x) {
            return x.buildings.count(hub) != 0 ? x.buildings.at(hub).condition_permille : -1;
        };
        std::printf("      v67 read %d | v66 read %d (stocks off full %d, condition %d) | v65 read %d (%d, %d) | v64 read %d (%d, %d)\n",
                    r67, r66, r66 && !stocks_full(v66), cond(v66), r65, r65 && !stocks_full(v65), cond(v65),
                    r64, r64 && !stocks_full(v64), cond(v64));
        check(r67 && !stocks_full(v67) && cond(v67) == 700 && to_bytes(v67) == to_bytes(c.w),
              "S7d today's (v67) stream round-trips the air, the supplies and the battle carry, byte for byte");
        check(r66 && !stocks_full(v66) && cond(v66) == 700,
              "S7d1 a v66 stream (air and supplies, no battle carry) loads its air and the stocks off full");
        check(r65 && stocks_full(v65) && cond(v65) == 700,
              "S7d2 a v65 stream (air, no supplies) loads its air and every unit's stocks full");
        check(r64 && stocks_full(v64) && cond(v64) == 1000,
              "S7d3 a v64 stream (no air, no supplies) loads whole buildings and full stocks");
        c.w.buildings.erase(hub);

        // Corrupt the food of the one record. The supplies section is followed by v67's
        // battle-carry section (BL-1453), so the record ends that far from the tail.
        std::string bad = bytes;
        world as_saved; // the section's size as `bytes` wrote it
        (void)from_bytes(bytes, as_saved);
        const std::size_t food_at = bad.size()
                                  - world_save_tail_bytes_after(k_world_save_version_pre_battle_carry, as_saved) // BL-1632: v67 on
                                  - 32; // (id, food, ammo, equip, carry, 3 remainders, share)
        bad[food_at] = static_cast<char>(0xE9); bad[food_at + 1] = static_cast<char>(0x03); // 1001
        world untouched;
        const bool refused = !from_bytes(bad, untouched) && untouched.units.empty();
        check(refused, "S7e a FOOD stock past 1000 is refused whole, and the destination is untouched");
    }

    // -----------------------------------------------------------------------
    std::printf("\nS8 - determinism\n");
    {
        duel a, b;
        build_duel(a, 2000, 1500);
        build_duel(b, 2000, 1500);
        for (duel* d : { &a, &b })
        {
            d->w.units.at(d->ua).supply_factor_permille = d->w.units.at(d->ua).lp_share_permille = 300;
            d->w.units.at(d->ud).supply_factor_permille = d->w.units.at(d->ud).lp_share_permille = 700;
            for (int day = 1; day <= 40; ++day) (void)run_military_day(d->w, reg, k_live + day);
        }
        check(to_bytes(a.w) == to_bytes(b.w) && a.w.state_hash(40) == b.w.state_hash(40),
              "S8 the same under-supplied fight twice is byte-identical");
    }

    // -----------------------------------------------------------------------
    std::printf("\nS9 - the loader rejects a rate that is not an integer per-mille\n");
    {
        const auto rejects = [](const char* patch) {
            lua_state l;
            l.load("scripts/recipes.lua");
            l.load("scripts/economy.lua");
            l.state().safe_script(patch);
            recipe_registry r;
            try { r.load_from_lua(l); }
            catch (const std::exception& e) { std::printf("      rejected: %s\n", e.what()); return true; }
            return false;
        };
        check(rejects("economy.military.carried_supplies.food_per_day = -1"), "S9a a negative rate");
        check(rejects("economy.military.carried_supplies.ammo_per_battle_day = 1001"), "S9b a rate past 1000");
        check(rejects("economy.military.carried_supplies.equipment_per_battle_day = 2.5"), "S9c a fraction");
        check(rejects("economy.military.carried_supplies.oil_per_day = 3"), "S9d an unknown key"); // BL-1678: fuel_per_day is a rate now
    }

    // -----------------------------------------------------------------------
    std::printf("\nS10 - the remainder carry: no drift from rounding\n");
    {
        const std::set<entity_id> none;
        bool held = true;
        for (const int share : { 999, 900, 700, 667 })
        {
            camp c;
            build_camp(c, share);
            for (int day = 1; day <= 360; ++day) (void)run_carried_supplies_day(c.w, sp, none);
            const unit_component& u = c.w.units.at(c.u);
            held = held && u.food_permille == 1000 && u.equipment_permille == 1000 && u.food_remainder == 0;
        }
        check(held, "S10a at 999, 900, 700 and 667 cover a full stock stays full for a year (floor no longer drains)");

        camp g;
        build_camp(g, 700);
        g.w.units.at(g.u).food_permille = 500;
        for (int day = 1; day <= 100; ++day) (void)run_carried_supplies_day(g.w, sp, none);
        const int64_t gain = net_u(sp, sp.food_per_day, sp.food_per_day, 700);
        std::printf("      500 food at 700 cover, 100 days: %d (+%d/1e6); exact %.2f a day\n",
                    g.w.units.at(g.u).food_permille, g.w.units.at(g.u).food_remainder,
                    static_cast<double>(gain) / k_supply_remainder_unit);
        check(g.w.units.at(g.u).food_permille == after_days(500, gain, 100),
              "S10b a fractional daily gain accrues exactly (1.65 a day, not 1)");

        camp h;
        build_camp(h, 666);
        for (int day = 1; day <= 360; ++day) (void)run_carried_supplies_day(h.w, sp, none);
        const int64_t loss = net_u(sp, sp.food_per_day, sp.food_per_day, 666);
        std::printf("      full food at 666 cover, a year: %d (exact net %.3f a day)\n",
                    h.w.units.at(h.u).food_permille, static_cast<double>(loss) / k_supply_remainder_unit);
        check(h.w.units.at(h.u).food_permille == after_days(1000, loss, 360) && h.w.units.at(h.u).food_permille >= 985,
              "S10c just below break-even the drain is its true 0.033 a day, not a floored 1");

        // An EXACT break-even (rates chosen so share x (need + restock) == need): a
        // half stock holds for ten years, remainder and all.
        carried_supply_params e = sp;
        e.food_per_day = 30; e.restock_permille = 250; // 800 x (30 + 7.5) = 30
        camp x;
        build_camp(x, 800);
        x.w.units.at(x.u).food_permille = 500;
        for (int day = 1; day <= 3600; ++day) (void)run_carried_supplies_day(x.w, e, none);
        check(x.w.units.at(x.u).food_permille == 500 && x.w.units.at(x.u).food_remainder == 0,
              "S10d at exact break-even a half stock holds for ten years, to the millionth");
    }

    // -----------------------------------------------------------------------
    std::printf("\nS11 - the quiet world\n");
    {
        bool quiet = true;
        for (const int share : { 1000, 700 })
        {
            camp c;
            build_camp(c, share);
            c.w.units.at(c.u).morale_permille = share; // morale already at its supply
            c.w.units.at(c.u).readiness_permille = share;
            const uint64_t before = c.w.state_hash(1);
            const std::string bytes = to_bytes(c.w);
            quiet = quiet && !carried_supplies_pending(c.w, sp);
            // The military days alone (advance_quarter_to also moves the construction
            // cursor, which is not the military pass's to keep still).
            for (int day = 1; day <= 90; ++day) (void)run_military_day(c.w, reg, k_live + day);
            quiet = quiet && c.w.state_hash(1) == before && to_bytes(c.w) == bytes;
        }
        check(quiet, "S11 a full unit at full or past-break-even cover is inert: no pending day, a quarter writes nothing");
    }

    // -----------------------------------------------------------------------
    std::printf("\nS12 - the settle keeps every stock full\n");
    {
        camp c;
        build_camp(c, 0);
        c.w.units.at(c.u).food_permille = 0; // even a unit already starving starves no more in the settle
        const int men = c.w.units.at(c.u).count;
        for (int day = 1; day <= 360; ++day) (void)run_military_day(c.w, reg, day);
        camp d;
        build_camp(d, 0);
        for (int day = 1; day <= 360; ++day) (void)run_military_day(d.w, reg, day);
        std::printf("      four settle quarters uncovered: food %d (a fresh unit), men %d of %d (one at zero food)\n",
                    d.w.units.at(d.u).food_permille, c.w.units.at(c.u).count, men);
        check(d.w.units.at(d.u).food_permille == 1000 && c.w.units.at(c.u).count == men,
              "S12 a day stamped in the settle neither drains a stock nor starves a man");
        // The boundary: the settle's last quarter (closed by econ tick 11) stamps its days
        // up to k_live itself; the first live day is k_live + 1.
        camp e;
        build_camp(e, 0);
        (void)run_military_day(e.w, reg, k_live);
        const int after_last_settle_day = e.w.units.at(e.u).food_permille;
        (void)run_military_day(e.w, reg, k_live + 1);
        check(after_last_settle_day == 1000 && e.w.units.at(e.u).food_permille < 1000,
              "S12b the settle's last day (stamp = live base) keeps the stock full; the next day drains it");
    }

    // -----------------------------------------------------------------------
    std::printf("\nS13 - only the road gap starves\n");
    {
        camp c;
        build_camp(c, 1000);
        c.w.units.at(c.u).supply_factor_permille = 0; // the wage unpaid: the factor falls...
        c.w.units.at(c.u).lp_share_permille      = 1000; // ...but the road reaches it
        for (int day = 1; day <= 90; ++day) (void)run_military_day(c.w, reg, k_live + day);
        const unit_component& u = c.w.units.at(c.u);
        std::printf("      unpaid, on covered ground, a quarter: food %d, morale %d\n",
                    u.food_permille, u.morale_permille);
        check(u.food_permille == 1000 && u.ammo_permille == 1000 && u.equipment_permille == 1000
                  && u.morale_permille < 1000,
              "S13 an unpaid unit on covered ground stays fed; its morale falls through the supply factor");
    }

    // -----------------------------------------------------------------------
    std::printf("\nS14 - the ground wears kit (BL-1455: unit_terrain_effects(...).wear)\n");
    {
        const uint16_t la = static_cast<uint16_t>(modern_row_for(land_class::light_armour));
        const auto equip_after = [&](terrain_cover cover, float& wear_out) {
            camp c;
            build_camp(c, 0);
            c.w.units.at(c.u).type = la;
            c.w.tiles.at(c.w.units.at(c.u).position).cover = cover;
            wear_out = unit_terrain_effects(c.w, reg.military(), c.w.units.at(c.u)).wear;
            for (int day = 1; day <= 10; ++day) (void)run_military_day(c.w, reg, k_live + day);
            // BL-1678: the wear is a thirtieth of the month's 50 a day, so the drain is read to
            // the millionth (stock and remainder), not in whole per-mille.
            const unit_component& eu = c.w.units.at(c.u);
            return 1000LL * k_supply_remainder_unit
                 - (static_cast<long long>(eu.equipment_permille) * k_supply_remainder_unit + eu.equipment_remainder);
        };
        float wear_dunes = 0.0f, wear_plain = 0.0f;
        const long long dunes = equip_after(terrain_cover::dunes, wear_dunes);
        const long long plain = equip_after(terrain_cover::grass, wear_plain);
        std::printf("      light armour, no cover, 10 days: drain %.3f permille on grass (wear %.2f), %.3f on dunes (wear %.2f)\n",
                    plain / 1e6, static_cast<double>(wear_plain), dunes / 1e6, static_cast<double>(wear_dunes));
        // Each day's drain rounds to a thousandth of a per-mille (1000 millionths): ten days
        // may differ from x1.5 exactly by at most ten of those.
        check(wear_dunes > 1.0f && wear_plain == 1.0f && plain > 0
                  && std::llabs(dunes * 2 - plain * 3) <= 2 * 10 * 1000,
              "S14 on dunes the equipment drain is x1.5 the plains drain (25 against 16.67 over ten days)");
    }

    // BL-1540 (rival march supply): the rival scorer reads these forward, so they must be the
    // day's own arithmetic, walked out as far as the read looks: to the last man's death, which
    // for a cover a hair under break-even is decades off.
    std::printf("\nS15 - the hunger reads are what the days do\n");
    {
        bool loss_ok = true, food_ok = true, death_ok = true, price_ok = true;
        int last_price = 1001;
        for (const int share : { 0, 100, 300, 500, 555, 600, 640, 660, 666, 667, 800, 1000 })
            for (const int start_food : { 1000, 400 })
            {
                camp c;
                build_camp(c, 0);
                { unit_component& u = c.w.units.at(c.u);
                  u.count = 1800; u.establishment = 1800; u.food_permille = start_food; u.lp_share_permille = share; }
                const std::set<entity_id> none;
                const int read_death = carried_days_to_death(sp, start_food, share);
                const int walk = read_death > 0 ? read_death + 5 : 720;
                int death_day = -1;
                for (int day = 1; day <= walk && c.w.units.at(c.u).count > 0; ++day)
                {
                    (void)run_carried_supplies_day(c.w, sp, none);
                    const unit_component& u = c.w.units.at(c.u);
                    if (day == 30 || day == 90 || day == 180 || day == 483)
                    {
                        loss_ok = loss_ok && (1800 - u.count) * 1000 / 1800
                                                 == carried_hunger_loss_permille(sp, start_food, share, day);
                        food_ok = food_ok && u.food_permille == carried_food_after_days(sp, start_food, share, day);
                    }
                    if (u.count <= 0)
                        death_day = day;
                }
                const int price = carried_hunger_price_permille(sp, start_food, share);
                std::printf("      share %4d, food %4d: dead on day %5d, the read says %5d; price %4d\n", share,
                            start_food, death_day, read_death, price);
                death_ok = death_ok && death_day == read_death;
                price_ok = price_ok && (share >= 667 ? price == 0 : price > 0);
                if (start_food == 1000)
                {
                    price_ok = price_ok && (share >= 667 || price < last_price);
                    last_price = price;
                }
            }
        check(loss_ok, "S15a the loss read is the men the days take, at 30, 90, 180 and 483 days");
        check(food_ok, "S15b the food read is the stock the days leave");
        check(death_ok, "S15c the death read is the day the last man goes, at every share, or never at break-even");
        check(price_ok && carried_hunger_price_permille(sp, 1000, 0) == 1000,
              "S15d every share below break-even is priced, falling as it rises; zero at 667 and past");
    }

    // -----------------------------------------------------------------------
    std::printf("\nS16 - the stocks are bought; fuel (BL-1678, Ben 2026-11-19)\n");
    {
        const uint16_t la = static_cast<uint16_t>(modern_row_for(land_class::light_armour));
        unit_component probe_la, probe_inf;
        probe_la.type = la;
        probe_inf.type = infantry();
        check(unit_carries_fuel(probe_la) && !unit_carries_fuel(probe_inf),
              "S16a light armour (energy-gated) carries fuel; infantry (ungated) does not");

        // An unbought ration starves on a covered road: the lower of the two shares.
        const auto food_after = [&](int road, int bought, int days) {
            camp c;
            build_camp(c, road);
            c.w.units.at(c.u).food_permille        = 500;
            c.w.units.at(c.u).food_bought_permille = bought;
            for (int day = 1; day <= days; ++day) (void)run_military_day(c.w, reg, k_live + day);
            return c.w.units.at(c.u).food_permille;
        };
        const int unbought = food_after(1000, 0, 10);
        const int low_road = food_after(300, 800, 20), low_shelf = food_after(800, 300, 20);
        std::printf("      covered road, nothing bought, 10 days: food %d; road 300/shelf 800 %d, road 800/shelf 300 %d\n",
                    unbought, low_road, low_shelf);
        check(unbought == 500 - 10 * sp.food_per_day, "S16b a ration the shelf did not sell is not delivered, road or no road");
        check(low_road == low_shelf, "S16c a stock refills at the lower of the road share and the bought share");

        // Fuel: camp, march, and the combat scale.
        camp f;
        build_camp(f, 0);
        f.w.units.at(f.u).type = la;
        for (int day = 1; day <= 10; ++day) (void)run_military_day(f.w, reg, k_live + day);
        camp g;
        build_camp(g, 0);
        for (int day = 1; day <= 10; ++day) (void)run_military_day(g.w, reg, k_live + day);
        std::printf("      unsupplied 10 days: light armour fuel %d, infantry fuel %d\n",
                    f.w.units.at(f.u).fuel_permille, g.w.units.at(g.u).fuel_permille);
        check(f.w.units.at(f.u).fuel_permille == 1000 - 10 * sp.fuel_per_day && g.w.units.at(g.u).fuel_permille == 1000,
              "S16d a carrier burns fuel in camp; a unit that carries none never moves it");

        unit_component half = probe_la, empty = probe_la, inf_empty = probe_inf;
        half.fuel_permille = 500;
        empty.fuel_permille = 0;
        inf_empty.fuel_permille = 0; // not a carrier: unreachable, but the scale must still read it
        std::printf("      combat term: fuel 500 -> %d, fuel 0 -> %d\n", carried_combat_permille(half),
                    carried_combat_permille(empty));
        check(carried_combat_permille(half) == 500 && carried_combat_permille(empty) == k_ammo_floor_permille,
              "S16e fuel scales every combat stat as ammunition does, floored at 20%");
        check(unit_out_of_fuel(empty) && !unit_out_of_fuel(half) && !unit_out_of_fuel(inf_empty),
              "S16f only a carrier with no fuel is out of fuel");

        // An empty tank holds: march_check refuses, and an order in flight does not step. The
        // destination is EMPTY ground, so nothing but the tank can hold it; the same order with
        // fuel steps.
        const auto march_10 = [&](int fuel, corp_command_result* mc_out) {
            camp m;
            build_camp(m, 0); // no road: nothing refuels the empty tank on the way
            unit_component& mu = m.w.units.at(m.u);
            mu.type = la;
            mu.fuel_permille = fuel;
            const entity_id from = mu.position;
            const entity_id body = m.w.tiles.at(from).body;
            movement_order mo;
            mo.path       = { from, tile_at(m.w, body, 3) };
            mo.dest       = mo.path.back();
            mo.next_index = 1;
            if (mc_out != nullptr)
                *mc_out = march_check(m.w, mu.owner, m.u, mo.dest, null_entity, nullptr, &reg.military());
            mu.order = mo;
            for (int day = 1; day <= 10; ++day) (void)run_military_day(m.w, reg, k_live + day);
            return m.w.units.at(m.u).position != from;
        };
        corp_command_result mc = corp_command_result::applied;
        const bool moved_empty = march_10(0, &mc);
        const bool moved_fuel  = march_10(1000, nullptr);
        std::printf("      out of fuel: march_check %d, moved in 10 days: empty %s, fuelled %s%s", static_cast<int>(mc),
                    moved_empty ? "yes" : "no", moved_fuel ? "yes" : "no", "\n");
        check(mc == corp_command_result::rejected_state && !moved_empty && moved_fuel,
              "S16g a unit out of fuel cannot march: the order is refused, and one in flight holds (a fuelled one steps)");

        // Fighting at full cover keeps a stock full - and runs an account: the next purchase pays
        // for the shells it was delivered (the review's case: never billed before).
        duel acct;
        build_duel(acct, 3000, 3000);
        for (int day = 1; day <= 5; ++day) (void)run_military_day(acct.w, reg, k_live + day);
        const unit_component& au = acct.w.units.at(acct.ua);
        std::printf("      5 days fighting at full cover: ammunition %d, ammunition account %d thousandths%s",
                    au.ammo_permille, au.ammo_owed, "\n");
        check(au.ammo_owed > 0, "S16k a fight's deliveries go on account, to be paid at the next purchase");

        // A quiet unit at full moves nothing day to day: no account, no churn.
        camp q;
        build_camp(q, 1000);
        q.w.units.at(q.u).type = la;
        for (int day = 1; day <= 30; ++day) (void)run_military_day(q.w, reg, k_live + day);
        const unit_component& qu = q.w.units.at(q.u);
        check(qu.food_owed == 0 && qu.ammo_owed == 0 && qu.equipment_owed == 0 && qu.fuel_owed == 0
                  && qu.food_permille == 1000 && qu.fuel_permille == 1000 && qu.equipment_permille == 1000,
              "S16l a quiet unit at full cover holds full with nothing on account");

        // The one conversion: 1000 men, a full food stock is a month's ration.
        unit_component men = probe_inf;
        men.count = 1000;
        const auto goods = carried_stock_goods(f.w, sp, men, 1000, 1000, 0, 1000);
        const float rations  = goods[static_cast<std::size_t>(resource_type::food_rations)];
        const float ordnance = goods[static_cast<std::size_t>(resource_type::ordnance)];
        const float fuel     = goods[static_cast<std::size_t>(resource_type::refined_fuel)];
        std::printf("      1000 infantry, full food/ammunition/fuel: rations %.4f, ordnance %.4f, fuel %.4f\n",
                    static_cast<double>(rations), static_cast<double>(ordnance), static_cast<double>(fuel));
        check(std::fabs(rations - 1000.0f * sp.food_fill_rations_per_head) < 1e-4f
                  && std::fabs(ordnance - 1000.0f * sp.ammo_fill_ordnance_per_head) < 1e-4f && fuel == 0.0f,
              "S16h the conversion: a man's full stock is its authored fill; a non-carrier buys no fuel");

        // The save (v100) and the hash carry the fuel stock and the bought shares.
        camp sv;
        build_camp(sv, 1000);
        sv.w.units.at(sv.u).type = la;
        const std::uint64_t h_full = sv.w.state_hash(1);
        unit_component& su = sv.w.units.at(sv.u);
        su.fuel_permille = 640;
        su.fuel_remainder = 12345;
        su.food_bought_permille = 900;
        su.ammo_bought_permille = 0;
        su.equipment_bought_permille = 250;
        su.fuel_bought_permille = 777;
        su.ammo_owed = 41000;
        su.fuel_owed = -500;
        const std::string b = to_bytes(sv.w);
        world back;
        const bool ok = from_bytes(b, back);
        const unit_component* bu = ok && back.units.count(sv.u) ? &back.units.at(sv.u) : nullptr;
        const bool same = bu != nullptr && bu->fuel_permille == 640 && bu->fuel_remainder == 12345
            && bu->food_bought_permille == 900 && bu->ammo_bought_permille == 0
            && bu->equipment_bought_permille == 250 && bu->fuel_bought_permille == 777
            && bu->ammo_owed == 41000 && bu->fuel_owed == -500 && bu->food_owed == 0;
        check(same && to_bytes(back) == b && back.state_hash(1) == sv.w.state_hash(1)
                  && sv.w.state_hash(1) != h_full && world_save_unit_stocks_section_bytes(sv.w) == 4 + 44,
              "S16i the v100 section round-trips the fuel stock, the bought shares and the accounts, hashed off the defaults");
        std::ostringstream o96(std::ios::binary);
        write_world_snapshot_pre_unit_stocks(sv.w, o96);
        world w96;
        const bool ok96 = from_bytes(o96.str(), w96);
        check(ok96 && o96.str().size() + world_save_unit_stocks_section_bytes(sv.w) + world_save_army_group_section_bytes(sv.w) /* BL-1737 (v101) */ + (world_save_class_sized_section_bytes(sv.w) + world_save_sub_unit_section_bytes(sv.w) /* BL-1749 (v103) */) /* BL-1748 (v102) */ + (world_save_build_queue_section_bytes(sv.w) + world_save_space_books_section_bytes(sv.w) /* BL-1802 (v107) */ + world_save_province_prospects_section_bytes(sv.w) /* BL-1798 (v108) */ + world_save_design_labels_section_bytes(sv.w) /* BL-1819 (v109) */ + (world_save_space_raises_section_bytes(sv.w) + (world_save_migration_carry_section_bytes(sv.w) + world_save_carve_pricing_section_bytes(sv.w) /* BL-1841 (v112) */ + world_save_era_goods_bytes(sv.w) /* BL-1891 (v113) */ + world_save_seats_section_bytes(sv.w) /* BL-1899 (v117) */ + (world_save_rival_held_section_bytes(sv.w) + world_save_qualification_score_section_bytes(sv.w) /* BL-1885 (v121) */ + world_save_rockets_section_bytes(sv.w) /* BL-1920 (v122) */) /* BL-1880 (v119) */) /* BL-1840 (v111) */) /* BL-1828 (v110) */) /* the build queue (v105) */ == b.size()
                  && w96.units.count(sv.u) && unit_stocks_bought_default(w96.units.at(sv.u)),
              "S16j a v99 stream (the strict prefix) reads with full fuel and every stock bought in full");
    }

    std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
