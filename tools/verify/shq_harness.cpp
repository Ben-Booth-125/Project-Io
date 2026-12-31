// shq_harness.cpp — BL-1868 (MILITARY_STANDING_WANTS). A GATE over the Strategic
// Headquarters' military stockpile (docs/economy/MARKETS.md § The one held stock) on the
// shipped start: the intake's rate against price and its cap, the opening laid on the
// SHQs, the nearest SHQ per good, an army abroad fed from home, capture destroying the
// stock, the verb's untrusted-input checks, the save round trip and determinism.
//
//   build_gen/verify/shq_harness.exe [--seed N] [--ticks T]
//
// Build: bash tools/verify/build_lua_harness.sh shq_harness. Run from the repo root.

#include "harness_params.hpp"
#include "scripting/lua_state.hpp"
#include "world/carried_supplies.hpp"
#include "world/components.hpp"
#include "world/corp_command.hpp"
#include "world/economy_system.hpp"
#include "world/lp_bill.hpp"
#include "world/nation_ai.hpp"
#include "world/recruits.hpp"
#include "world/shq.hpp"
#include "world/spawn_seat.hpp"
#include "world/world.hpp"
#include "world/world_save.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

int g_failed = 0;

void check(bool ok, const char* what)
{
    std::printf("  %s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++g_failed;
}

constexpr std::size_t idx(resource_type r) { return static_cast<std::size_t>(r); }

std::string to_bytes(const world& w)
{
    std::ostringstream o(std::ios::binary);
    write_world_snapshot(w, o);
    return o.str();
}

float total_stock(const world& w, std::size_t r)
{
    float t = 0.0f;
    for (const auto& [mid, s] : w.shqs) t += s.stock[r];
    return t;
}

} // namespace

int main(int argc, char** argv)
{
    std::uint32_t seed = 0;
    int ticks = k_app_validation_ticks;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--seed") == 0 && i + 1 < argc) seed = static_cast<std::uint32_t>(std::atoi(argv[++i]));
        else if (std::strcmp(argv[i], "--ticks") == 0 && i + 1 < argc) ticks = std::atoi(argv[++i]);
    }
    std::printf("=== SHQ harness (BL-1868), seed %u, %d settle ticks ===\n", seed, ticks);

    // ---- R: THE RATE (MARKETS.md: nothing at the cap, the whole gap at a price of nothing) ----
    check(shq_intake_rate(0.0f, 10.0f) == 1.0f, "R1 a price of nothing buys the whole gap");
    check(shq_intake_rate(10.0f, 10.0f) == 0.0f && shq_intake_rate(12.0f, 10.0f) == 0.0f,
          "R2 at or over the cap the rate is 0");
    check(std::fabs(shq_intake_rate(5.0f, 10.0f) - 0.5f) < 1e-6f
              && shq_intake_rate(2.0f, 10.0f) > shq_intake_rate(8.0f, 10.0f),
          "R3 the rate rises the further the price is under the cap");
    check(shq_intake_rate(1.0f, 0.0f) == 0.0f && shq_intake_rate(0.0f, 0.0f) == 0.0f,
          "R4 a cap of 0 buys nothing");

    lua_state lua;
    world_params p;
    p.seed = seed;
    auto start = std::make_unique<app_start_world>();
    build_app_start_world(lua, p, *start);
    world& w = start->w;
    const recipe_registry& reg = start->reg;

    // ---- O: THE OPENING ON THE SHQS (NR-1440) ----
    {
        int nations = 0, with_shq = 0, capital_kit = 0, fed = 0, armies = 0, unhoused = 0, unhoused_units = 0;
        bool one_per_capital = true;
        for (const auto& [site, s] : w.shqs)
            one_per_capital = one_per_capital && w.nations.at(s.nation).capital_tile == site;
        for (const auto& [nid, nc] : w.nations)
        {
            ++nations;
            if (shq_capital_site(w, nid) == null_entity)
            {
                // Every nation's SHQ is at its capital, so a nation with units and none is a failure.
                int n_units = 0;
                for (const auto& [uid, u] : w.units) n_units += (u.owner == nid && u.count > 0) ? 1 : 0;
                if (n_units > 0) { ++unhoused; unhoused_units += n_units; }
                continue;
            }
            ++with_shq;
            if (shq_nation_stock(w, nid, idx(resource_type::small_arms)) >= 12.0f) ++capital_kit;
            const auto monthly = shq_monthly_army_draw(w, reg, nid);
            if (monthly[idx(resource_type::food_rations)] > 0.0f)
            {
                ++armies;
                if (shq_nation_stock(w, nid, idx(resource_type::food_rations)) > 0.0f
                    && shq_nation_stock(w, nid, idx(resource_type::ordnance)) > 0.0f)
                    ++fed;
            }
        }
        std::printf("  OPENING: %d nations, %d with an SHQ, %d with the capital kit, %d of %d armies fed; "
                    "%d nations with units and no SHQ (%d units)\n",
                    nations, with_shq, capital_kit, fed, armies, unhoused, unhoused_units);
        check(one_per_capital && static_cast<int>(w.shqs.size()) == with_shq, "O1 every nation has one SHQ, at its capital (Ben, 2026-12-19)");
        check(with_shq > 0 && capital_kit == with_shq, "O2 every nation with an SHQ opens with the kit reserve");
        check(armies > 0 && fed == armies, "O3 every nation with an SHQ and an army opens with rations and ordnance stocked");
        bool shelf_clear = true; // the kit reserve no longer opens on a shelf
        for (const auto& [mid, m] : w.markets)
            if (m.inventory[idx(resource_type::small_arms)] > 1e3f) shelf_clear = false;
        check(shelf_clear, "O4 no shelf carries the old arms reserve's mass");
        check(unhoused == 0, "O5 every nation with units has an SHQ");
        // O6: the monthly draw passes the tick's route cache. A capital-SHQ nation's unit on
        // its roads must find that SHQ by the routed path, not only by grid distance.
        {
            world probe = w;
            const std::shared_ptr<lp_route_cache> routes = lp_tick_routes(probe, &reg);
            int on_road = 0, routed = 0;
            const std::size_t fr = idx(resource_type::food_rations);
            for (const auto& [uid, u] : probe.units)
            {
                if (u.count <= 0) continue;
                const entity_id site = shq_capital_site(probe, u.owner);
                if (site == null_entity) continue;
                const auto st = probe.tiles.find(u.position);
                const auto ct = probe.tiles.find(site);
                if (st == probe.tiles.end() || ct == probe.tiles.end() || st->second.body != ct->second.body) continue;
                if (lp_quote_unit(probe, *routes, u.owner, u.position).road_tile == null_entity) continue;
                ++on_road;
                for (const shq_source& s : shq_sources(probe, routes.get(), u.owner, u.position, fr, false))
                    if (s.site == site) { ++routed; break; }
            }
            std::printf("  CAPITAL ROUTES: %d of %d on-road units of capital-SHQ nations reach their SHQ by route\n",
                        routed, on_road);
            check(on_road > 0 && routed * 10 >= on_road * 9,
                  "O6 a capital SHQ is a routed source for its nation's units (at least 90% of those on its roads)");
        }
    }

    // ---- THE SETTLE ----
    const float rations0 = total_stock(w, idx(resource_type::food_rations));
    run_app_validation_settle(w, reg, ticks);
    // I1 is judged where the intake buys. A nation re-sets its targets AFTER the intake in the same
    // tick, so a tick-end reading holds a legal purchase against a later, smaller army's target.
    int i1_buys = 0, i1_over = 0;
    {
        // A READING (no check): twelve months after the settle, what binds the rations intake,
        // and whether hungry units belong to nations whose SHQs hold rations.
        world d = w;
        int dticks = ticks;
        for (int t = 1; t <= 12; ++t)
        {
            run_app_validation_tick(d, reg, dticks);
            world probe = d;
            economy_report pr;
            const shq_intake_tick it = run_shq_intake(probe, reg, pr);
            for (const auto& [mid, s] : probe.shqs)
                for (const resource_type r : k_shq_goods)
                {
                    if (!(s.intake[idx(r)] > 0.0f)) continue;
                    ++i1_buys;
                    // A seat's capital holds its expected conscripts' goods too (MILITARY.md § Conscripts).
                    const float levy = is_seated(d, s.nation) && mid == shq_capital_site(d, s.nation)
                                           ? conscript_reserve_goods(d, reg, s.nation)[idx(r)] : 0.0f;
                    i1_over += s.stock[idx(r)] > (s.target[idx(r)] + levy) * 1.0001f + 1e-3f ? 1 : 0;
                }
            int hungry = 0, hungry_stocked = 0, hungry_empty = 0;
            float stock = 0.0f, target = 0.0f, need = 0.0f;
            for (const auto& [mid, s] : d.shqs) { stock += s.stock[idx(resource_type::food_rations)]; target += s.target[idx(resource_type::food_rations)]; }
            for (const auto& [nid, nc] : d.nations) need += shq_monthly_army_draw(d, reg, nid)[idx(resource_type::food_rations)];
            for (const auto& [uid, u] : d.units)
            {
                if (!unit_hungry(u)) continue;
                ++hungry;
                (shq_nation_stock(d, u.owner, idx(resource_type::food_rations)) > 0.5f ? hungry_stocked : hungry_empty)++;
            }
            std::printf("  DIAG t%-2d rations stock %.1f target %.1f army need/mo %.1f | bind full %d purse-cut %d cap %d no-purse %d (line %d) refused %d shelf-short %d | hungry %d (nation stocked %d, empty %d)\n",
                        t, stock, target, need, it.ration_bind[0], it.ration_bind[1], it.ration_bind[2], it.ration_bind[3], it.ration_bind[6],
                        it.ration_bind[4], it.ration_bind[5], hungry, hungry_stocked, hungry_empty);
        }
    }
    {
        float drawn = 0.0f, intake = 0.0f;
        for (const auto& [mid, s] : w.shqs)
            for (const resource_type r : k_shq_goods)
            {
                drawn  += s.drawn[idx(r)] + s.drawn_last[idx(r)];
                intake += s.intake[idx(r)];
            }
        std::printf("  SETTLE: rations %.1f -> %.1f, drawn (this + last tick) %.1f, intake last tick %.1f, %zu SHQs\n",
                    static_cast<double>(rations0), static_cast<double>(total_stock(w, idx(resource_type::food_rations))),
                    static_cast<double>(drawn), static_cast<double>(intake), w.shqs.size());
        check(drawn > 0.0f, "U1 the units draw their supplies off the SHQs");
        std::printf("  I1: %d purchases over twelve months, %d past the target\n", i1_buys, i1_over);
        check(i1_buys > 0 && i1_over == 0, "I1 the intake never buys a stock past its target, and a seat's conscripts' goods");
    }

    // ---- I2: A CAP OF 0 BUYS NOTHING; I3: A HIGH CAP BUYS ----
    {
        world zero = w;
        for (auto& [mid, s] : zero.shqs) s.cap.fill(0.0f);
        run_app_validation_tick(zero, reg, ticks);
        float bought = 0.0f;
        for (const auto& [mid, s] : zero.shqs) for (const float q : s.intake) bought += q;
        check(bought == 0.0f, "I2 every cap at 0: no SHQ buys");

        world high = w;
        for (auto& [mid, s] : high.shqs)
            for (const resource_type r : k_shq_goods) { s.cap[idx(r)] = 1.0e6f; s.target[idx(r)] = 1.0e6f; }
        run_app_validation_tick(high, reg, ticks);
        float got = 0.0f;
        for (const auto& [mid, s] : high.shqs) for (const float q : s.intake) got += q;
        std::printf("  I3: a cap of 1e6 and a target of 1e6 everywhere buys %.1f in a tick\n", static_cast<double>(got));
        check(got > 0.0f, "I3 a cap far over the price, a target far over the stock: the SHQs buy");
    }

    // ---- T: THE OPENING ARMY IS SIZED TO WHAT ITS SHQs CAN FEED (NR-1446) ----
    {
        int fed_minors = 0, unfed_minors = 0, empty_minors = 0;
        std::set<long long> major_men;
        bool resettled = true;
        float fed_stock = 0.0f, fed_need = 0.0f;
        std::map<entity_id, long long> men;
        for (const auto& [uid, u] : w.units) if (u.count > 0) men[u.owner] += u.count;
        for (const auto& [nid, nc] : w.nations)
        {
            if (nc.ended) continue;
            if (nc.is_major) { major_men.insert(men[nid]); continue; }
            if (men[nid] == 0) { ++empty_minors; continue; }
            const std::array<float, resource_count> draw = shq_monthly_army_draw(w, reg, nid);
            const bool ok = shq_feeds(w, reg, nid, nc.treasury, draw);
            (ok ? fed_minors : unfed_minors)++;
            resettled = resettled && choose_shq_settings(w, reg, nid).empty();
            fed_stock += shq_nation_stock(w, nid, idx(resource_type::food_rations));
            fed_need += draw[idx(resource_type::food_rations)];
        }
        std::printf("  OPENING ARMIES: minors fed %d, not fed %d, with no army %d; the fed ones hold %.2f rations against %.2f a month\n",
                    fed_minors, unfed_minors, empty_minors, static_cast<double>(fed_stock), static_cast<double>(fed_need));
        check(fed_minors > 0 && unfed_minors == 0, "T1 every minor opens on an army its SHQs can buy a month's food for");
        check(resettled, "T2 every minor's SHQs are set for the army left after the cut, not the one before");
        check(major_men.size() == 1 && *major_men.begin() > 0, "T3 the majors' fixed armies are untouched, and equal");
        entity_id any = null_entity;
        for (const auto& [nid, nc] : w.nations) if (!nc.is_major && men[nid] > 0) { any = nid; break; }
        check(any != null_entity && !shq_feeds(w, reg, any, 0.0f, shq_monthly_army_draw(w, reg, any)),
              "T4 an empty treasury feeds nobody");
    }

    // ---- P: FOOD IS BOUGHT FIRST - the month's line never goes on fuel while rations wait ----
    {
        world f = w;
        const std::size_t ra = idx(resource_type::food_rations), fu = idx(resource_type::refined_fuel);
        bool pass = false;
        for (const auto& [nid, nc] : w.nations)
        {
            const std::vector<entity_id> sites{ shq_capital_site(f, nid) };
            if (!nc.is_major || sites.front() == null_entity) continue;
            // Every SHQ wants both goods without end; each shelf is full of both at a low price.
            for (const entity_id s : sites)
            {
                market_component& m = f.markets.at(shq_site_market(f, s));
                shq_component& q = f.shqs.at(s);
                q.settled = true; q.target.fill(0.0f); q.cap.fill(0.0f);
                for (const std::size_t r : { ra, fu }) { q.target[r] = q.stock[r] + 1.0e5f; q.cap[r] = 1.0e3f; m.inventory[r] = 1.0e6f; }
            }
            f.nations.at(nid).treasury = 1000.0f;
            economy_report rp;
            (void)run_shq_intake(f, reg, rp);
            float food = 0.0f, fuel = 0.0f;
            for (const entity_id s : sites) { food += f.shqs.at(s).intake[ra]; fuel += f.shqs.at(s).intake[fu]; }
            pass = food > 0.0f && fuel <= 1.0e-3f;
            break;
        }
        check(pass, "P1 a line too small for both buys rations, not fuel");
    }

    // ---- P2: A FUNDED BUILDING'S INPUTS ARE COUNTED ONCE (Ben, 2026-12-24: "the SHQ is never
    // going above 0 for food rations"). They sit in the tick's reservation AND in its purchases.
    {
        world f = w;
        const std::size_t ra = idx(resource_type::food_rations), st = idx(resource_type::steel);
        float bought = -1.0f, cost = 0.0f, none = -1.0f;
        for (const auto& [nid, nc] : w.nations)
        {
            const entity_id s = shq_capital_site(f, nid);
            if (!nc.is_major || s == null_entity) continue;
            const entity_id mid = shq_site_market(f, s);
            market_component& m = f.markets.at(mid);
            shq_component& q = f.shqs.at(s);
            q.settled = true; q.target.fill(0.0f); q.cap.fill(0.0f);
            q.target[ra] = q.stock[ra] + 1.0e5f; q.cap[ra] = 1.0e3f; m.inventory[ra] = 1.0e6f;
            f.nations.at(nid).treasury = 1000.0f;
            f.state_ledger[nid].committed = 700.0f;
            economy_report rp;
            rp.purchases[std::make_pair(nid, mid)][st] = 700.0f / posted_price(m, st);
            world g = f;
            economy_report rg = rp;
            (void)run_shq_intake(f, reg, rp);
            bought = f.shqs.at(s).intake[ra];
            cost   = bought * posted_price(m, ra);
            g.state_ledger[nid].committed = 1000.0f; // all of it reserved: nothing is left to spend
            (void)run_shq_intake(g, reg, rg);
            none = g.shqs.at(s).intake[ra];
            break;
        }
        check(bought > 0.0f && cost <= 300.0f * 1.001f, "P2 an SHQ spends what the reserved buildings leave, their inputs counted once");
        check(none == 0.0f, "P3 and nothing when the buildings have reserved the whole treasury");
    }

    // ---- F: AN UNSET SHQ TAKES THE DEFAULTS, BUT NOT A PLAYER'S ----
    {
        world f = w;
        f.settle_build_gate = false;
        entity_id rival = null_entity; // an unseated nation's SHQ
        for (const auto& [site, s] : f.shqs) if (!is_seated(f, s.nation)) { rival = site; break; }
        shq_component& q = f.shqs.at(rival);
        q.settled = false;
        q.target.fill(0.0f);
        q.cap.fill(0.0f);
        // The intake alone: a full tick would also run the rival scorer, which retunes SHQs.
        economy_report rf;
        (void)run_shq_intake(f, reg, rf);
        const shq_component& after = f.shqs.at(rival);
        float caps = 0.0f;
        for (const float c : after.cap) caps += c;
        check(after.settled && caps > 0.0f, "F1 an SHQ stood unset takes the default settings at its first intake");
        world g = w;
        shq_component& own = g.shqs.begin()->second;
        own.target.fill(0.0f);
        own.cap.fill(0.0f); // a setting the owner made: settled stays true
        economy_report rg;
        (void)run_shq_intake(g, reg, rg);
        float caps2 = 0.0f;
        for (const float c : g.shqs.begin()->second.cap) caps2 += c;
        check(caps2 == 0.0f || g.shqs.begin()->second.nation != own.nation,
              "F2 an owner's setting is never overwritten by the defaults");
    }

    // ---- G: A PLAYER'S SHQ OPENS WITH NO SETTINGS; THE ALERT; AUTO (Ben, 2026-12-19) ----
    {
        world g = w;
        g.settle_build_gate = false;
        const entity_id seat = g.player_entity;
        const entity_id site = shq_capital_site(g, seat);
        check(site != null_entity && is_seated(g, seat), "G0 the world seats a nation with an SHQ");
        if (site != null_entity && is_seated(g, seat))
        {
            const auto monthly = shq_monthly_army_draw(g, reg, seat);
            std::size_t needed = 0;
            for (const resource_type r : k_shq_goods) needed += monthly[idx(r)] > 0.0f ? 1 : 0;
            const std::array<float, resource_count> stock = g.shqs.at(site).stock;
            shq_clear_settings(g, seat);
            for (int i = 0; i < 3; ++i) { economy_report r; (void)run_shq_intake(g, reg, r); }
            float set = 0.0f, got = 0.0f;
            for (const resource_type r : k_shq_goods) { set += g.shqs.at(site).target[idx(r)] + g.shqs.at(site).cap[idx(r)]; got += g.shqs.at(site).intake[idx(r)]; }
            check(set == 0.0f && got == 0.0f && g.shqs.at(site).stock == stock, "G1 a player's SHQ takes no default and buys nothing; its stock stands");
            check(needed > 0 && shq_unset_goods(g, reg, seat).size() == needed, "G2 the alert names every good the army draws");
            const auto give = [&](corp_verb v, resource_type r, float q, float cap) {
                corp_command c;
                c.corp = seat; c.verb = v; c.subject = site; c.target = r; c.quantity = q; c.floor_price = cap; c.order = 1;
                return apply_corp_command(g, reg, c) == corp_command_result::applied;
            };
            const auto set_auto = shq_auto_settings(g, reg, seat);
            bool ok = set_auto.size() == needed, figures = true;
            const market_component& m = g.markets.at(shq_site_market(g, site));
            const shq_params& sp = reg.military().shq;
            for (const shq_auto_setting& a : set_auto)
            {
                const std::size_t r = idx(a.good);
                figures = figures && a.target >= sp.auto_months * monthly[r] && a.target < sp.auto_months * monthly[r] + 1.0f
                       && a.limit >= sp.auto_buy_months * monthly[r] && a.limit < sp.auto_buy_months * monthly[r] + (a.limit > 10.0f ? 1.0f : 0.101f)
                       && std::fabs(a.cap - (r == static_cast<std::size_t>(resource_type::food_rations) ? sp.auto_cap_mult_rations : sp.auto_cap_mult) * m.base_price[r]) <= 1e-3f * a.cap;
                if (&a == &set_auto.back()) check(!shq_unset_goods(g, reg, seat).empty(), "G3 the alert stands until every good is set");
                ok = ok && give(corp_verb::set_shq_intake, a.good, a.target, a.cap) && give(corp_verb::set_shq_limit, a.good, a.limit, 0.0f);
            }
            check(ok && figures, "G4 Auto names every good the army draws, at the authored months and price, and the verbs take it");
            check(shq_unset_goods(g, reg, seat).empty(), "G5 with every good set the alert clears");
            const resource_type first = set_auto.front().good;
            give(corp_verb::set_shq_limit, first, 0.0f, 0.0f);
            check(shq_unset_goods(g, reg, seat).size() == 1, "G6 a limit of 0 counts as not set");
        }
    }

    // ---- N: ONE STOCK; A: AN ARMY ABROAD FED FROM HOME; C: A LOST OR MOVED CAPITAL; B: ANOTHER BODY ----
    {
        world k = w;
        const std::size_t ra = idx(resource_type::food_rations);
        const entity_id nation = k.player_entity, site = shq_capital_site(k, nation);
        check(site != null_entity, "N0 the nation has an SHQ");
        if (site != null_entity)
        {
            k.shqs.at(site).stock[ra] = 40.0f;
            check(shq_take(k, nullptr, nation, site, ra, 25.0f, false) == 25.0f && k.shqs.at(site).stock[ra] == 15.0f,
                  "N1 a draw comes off the one stock");
            check(shq_take(k, nullptr, nation, site, ra, 25.0f, false) == 15.0f, "N2 and never more than it holds");
            check(shq_take(k, nullptr, nation, site, idx(resource_type::steel), 5.0f, true) == 0.0f, "N3 a non-military good is never drawn off an SHQ");
            k.shqs.at(site).stock[ra] = 40.0f;

            entity_id abroad = null_entity, foreign = null_entity;
            const entity_id body = k.tiles.at(site).body;
            for (const auto& [tid, owner] : k.tile_to_nation)
                if (owner != nation && k.tiles.count(tid) && k.tiles.at(tid).body == body && shq_capital_site(k, owner) != null_entity)
                { abroad = tid; foreign = owner; break; }
            check(abroad != null_entity, "A0 a foreign tile stands on the nation's body");
            if (abroad != null_entity)
            {
                const float their0 = shq_nation_stock(k, foreign, ra);
                check(shq_take(k, nullptr, nation, abroad, ra, 7.0f, true) == 7.0f && shq_nation_stock(k, nation, ra) == 33.0f
                          && shq_nation_stock(k, foreign, ra) == their0,
                      "A1 an army abroad is fed from its own SHQ, never the host's");
                world c = k;
                c.tile_to_nation[site] = foreign;
                check(shq_of(c, site, nation) == nullptr && shq_nation_stock(c, nation, ra) == 0.0f, "C1 a captured capital's stock is out of reach at once");
                check(sync_shqs(c) >= 1 && c.shqs.count(site) == 0, "C2 and is destroyed; its taker gains nothing");
                // The capital moves: the old stock is lost, the new SHQ opens empty and unset.
                entity_id other = null_entity;
                for (const auto& [tid, owner] : c.tile_to_nation)
                    if (owner == nation && tid != site && c.tiles.at(tid).body == body) { other = tid; break; }
                c.nations.at(nation).capital_tile = other;
                (void)sync_shqs(c);
                const shq_component* s = shq_of(c, other, nation);
                check(s != nullptr && !s->settled && shq_nation_stock(c, nation, ra) == 0.0f, "C3 a moved capital stands a new SHQ, empty and unset");
            }
            // ONE SHQ PER WORLD (Ben, 2026-12-21, NR-1452): another world is served only by the
            // nation's own SHQ at its base there - never the capital's stock, never a bare centre.
            entity_id away = null_entity;
            for (const auto& [tid, t] : k.tiles) if (t.body != body && t.body != null_entity) { away = tid; break; }
            check(away != null_entity, "B0 another body has ground");
            if (away != null_entity)
            {
                const entity_id ab = k.tiles.at(away).body;
                check(shq_serves_body(k, nation, body) && !shq_serves_body(k, nation, ab)
                          && shq_take(k, nullptr, nation, away, ra, 1.0f, false) == 0.0f,
                      "B1 a body where the nation holds no market centre is not served");
                const entity_id mid = k.create_entity();
                market_component mc{};
                mc.body = ab;
                mc.centre_tile = away;
                k.markets[mid] = mc;
                k.set_tile_nation(away, nation);
                check(!shq_serves_body(k, nation, ab) && shq_take(k, nullptr, nation, away, ra, 1.0f, false) == 0.0f,
                      "B2 a market centre there alone does not serve it: no stock crosses between worlds");
                const entity_id cid = k.create_entity();
                population_centre_component pc;
                pc.population = 1;
                k.population_centres.emplace(cid, pc);
                k.population_centre_tile[cid] = away;
                k.offworld_bases[cid] = offworld_base{};
                sync_shqs(k);
                const float home_before = shq_nation_stock(k, nation, ra);
                check(k.shqs.count(away) == 1 && shq_holder(k, away) == nation && shq_site_on(k, nation, ab) == away
                          && shq_site_on(k, nation, body) == site,
                      "B3 a base on another world stands a second SHQ of the nation there");
                check(shq_serves_body(k, nation, ab) && shq_take(k, nullptr, nation, away, ra, 1.0f, false) == 0.0f
                          && shq_nation_stock(k, nation, ra) == home_before,
                      "B4 a unit there draws on the base's SHQ only: empty, it gets nothing, and the capital's stock is untouched");
                k.shqs.at(away).stock[ra] = 4.0f;
                check(shq_take(k, nullptr, nation, away, ra, 6.0f, false) == 4.0f && k.shqs.at(away).stock[ra] == 0.0f
                          && shq_nation_stock(k, nation, ra) == home_before,
                      "B5 stocked, it gives what it holds, and only that");
                check(shq_take(k, nullptr, nation, away, ra, 1.0f, true) == 1.0f && shq_nation_stock(k, nation, ra) == home_before - 1.0f,
                      "B6 a hire's kit there comes off the capital's SHQ, as its recruits come from the whole nation");
                {
                    world y = k;
                    y.shqs.at(away).stock[ra] = 9.0f;
                    std::ostringstream os(std::ios::binary);
                    write_world_snapshot(y, os);
                    std::istringstream is(os.str(), std::ios::binary);
                    world z;
                    const bool loaded = read_world_snapshot(z, is);
                    check(loaded && z.shqs.count(away) == 1 && z.shqs.at(away).stock[ra] == 9.0f && z.shqs.size() == y.shqs.size(),
                          "B7 the save carries both SHQs of the nation");
                }
                k.offworld_bases.erase(cid);
                check(sync_shqs(k) >= 0 && k.shqs.count(away) == 0, "B8 the base gone, its SHQ is gone");
            }
        }
    }

    // ---- V: THE VERB'S UNTRUSTED INPUT ----
    {
        entity_id nid = null_entity, mid = null_entity, other = null_entity;
        for (const auto& [m, s] : w.shqs) if (shq_holder(w, m) == s.nation) { mid = m; nid = s.nation; break; }
        for (const auto& [n, nc] : w.nations) if (n != nid) { other = n; break; }
        const std::size_t ra = idx(resource_type::food_rations);
        const float nan = std::numeric_limits<float>::quiet_NaN();
        check(mid != null_entity && shq_setting_legal(w, nid, mid, ra, 100.0f, 5.0f), "V1 a sane setting is legal");
        check(!shq_setting_legal(w, nid, mid, ra, nan, 5.0f) && !shq_setting_legal(w, nid, mid, ra, 100.0f, nan)
                  && !shq_setting_legal(w, nid, mid, ra, -1.0f, 5.0f) && !shq_setting_legal(w, nid, mid, ra, 100.0f, 2.0e7f)
                  && !shq_setting_legal(w, nid, mid, idx(resource_type::steel), 100.0f, 5.0f)
                  && !shq_setting_legal(w, other, mid, ra, 100.0f, 5.0f),
              "V2 NaN, negative, past the max, a non-military good or another nation's SHQ is refused");
        // ---- L: THE TWO SPENDING LEVERS (BL-1940) ----
        const entity_id seat = w.player_entity;
        check(seat != null_entity && is_seated(w, seat) && shq_capital_site(w, seat) != null_entity, "L0 the world seats a nation with an SHQ");
        if (seat != null_entity && is_seated(w, seat) && shq_capital_site(w, seat) != null_entity)
        {
            const auto order = [&](world& x, corp_verb v, entity_id site, uint32_t o, float qty, entity_id who) {
                corp_command c;
                c.corp = who; c.verb = v; c.subject = site; c.target = resource_type::food_rations; c.order = o; c.quantity = qty;
                return apply_corp_command(x, reg, c);
            };
            // A world where the seat wants rations everywhere and the shelves hold them, cheap.
            world x = w;
            x.settle_build_gate = false;
            x.nations.at(seat).treasury = 1.0e6f;
            const std::vector<entity_id> sites{ shq_capital_site(x, seat) };
            for (const entity_id site : sites)
            {
                shq_component& s = x.shqs.at(site);
                s.settled = true;
                s.target.fill(0.0f);
                s.target[ra] = 1000.0f; s.cap[ra] = 1.0e6f; s.stock[ra] = 0.0f;
                x.markets.at(shq_site_market(x, site)).inventory[ra] = 5000.0f;
            }
            const auto bought = [&](const world& from, float& spent) {
                world y = from;
                economy_report r;
                run_shq_intake(y, reg, r);
                const auto sp = r.shq_spend.find(seat);
                spent = sp == r.shq_spend.end() ? 0.0f : sp->second;
                float n = 0.0f;
                for (const entity_id site : sites) n += y.shqs.at(site).intake[ra];
                return n;
            };
            float spent = 0.0f;
            const float open_buy = bought(x, spent);
            world lim = x;
            bool ok = true;
            for (const entity_id site : sites) ok = ok && order(lim, corp_verb::set_shq_limit, site, 1, 2.0f, seat) == corp_command_result::applied;
            const float lim_buy = bought(lim, spent);
            std::printf("  LIMIT: %.1f rations a month with none, %.1f with 2 at each of %zu SHQs\n", open_buy, lim_buy, sites.size());
            check(ok && open_buy > 2.5f * static_cast<float>(sites.size())
                      && std::fabs(lim_buy - 2.0f - conscript_reserve_goods(x, reg, seat)[ra] / 3.0f) < 1e-2f,
                  "L1 a monthly limit bounds what each SHQ buys, with a third of the conscripts' goods over it");
            for (const entity_id site : sites) order(lim, corp_verb::set_shq_limit, site, 1, 0.0f, seat);
            check(bought(lim, spent) == 0.0f, "L2 a limit of 0 buys none");
            for (const entity_id site : sites) order(lim, corp_verb::set_shq_limit, site, 0, 0.0f, seat);
            check(bought(lim, spent) == open_buy, "L3 clearing the limit restores the buying");
            // The purse: N units cost N times one, the spend never passes it, and 0 spends nothing.
            world p = x;
            const float c1 = shq_supply_cost(p, reg, seat, 1), c5 = shq_supply_cost(p, reg, seat, 5);
            check(c1 > 0.0f && std::fabs(c5 - 5.0f * c1) < 1e-3f * c5, "L4 the purse scales with the units");
            check(order(p, corp_verb::set_army_supply, null_entity, 1, 0.0f, seat) == corp_command_result::applied
                      && p.shq_supply_units.at(seat) == 1, "L5 set_army_supply sets the units");
            const float one_buy = bought(p, spent);
            std::printf("  PURSE: one unit's month costs %.2f, %u forces; spent %.2f, bought %.2f\n", c1, shq_force_units(p, seat), spent, one_buy);
            check(one_buy > 0.0f && spent <= c1 * 1.0001f && one_buy < open_buy, "L6 the month's spend stays inside the purse");
            order(p, corp_verb::set_army_supply, null_entity, 0, 0.0f, seat);
            check(bought(p, spent) == 0.0f, "L7 supply for 0 units spends nothing");
            check(order(p, corp_verb::set_army_supply, null_entity, k_shq_supply_no_cap, 0.0f, seat) == corp_command_result::applied
                      && p.shq_supply_units.empty() && bought(p, spent) == open_buy,
                  "L8 cleared, the purse has no cap");
            // A limit is a player's: one left on a nation nobody plays binds nothing.
            world away = x;
            for (const entity_id site : sites) away.shqs.at(site).limit[ra] = 0.0f;
            const float kept_shut = bought(away, spent);
            away.player_entity = null_entity;
            away.extra_seats.clear();
            check(kept_shut == 0.0f && bought(away, spent) > 0.0f, "L13 a limit binds only a player's nation");

            // TAKING A SEAT CLEARS THE SETTINGS, the stock standing (Ben, 2026-12-19), by each way in.
            const auto unset = [](const world& z, entity_id n) {
                const shq_component& q = z.shqs.at(z.nations.at(n).capital_tile);
                float set = 0.0f, stock = 0.0f;
                for (std::size_t r = 0; r < resource_count; ++r)
                {
                    set += q.target[r] + q.cap[r] + (q.limit[r] >= 0.0f ? 1.0f : 0.0f);
                    stock += q.stock[r];
                }
                return !q.settled && set == 0.0f && stock > 0.0f;
            };
            entity_id next = null_entity;
            for (const auto& [site, q] : x.shqs)
                if (q.nation != seat && q.settled && !unset(x, q.nation)
                    && (next == null_entity || q.nation < next)) next = q.nation;
            check(next != null_entity, "Z0 another nation stands a set SHQ");
            if (next != null_entity)
            {
                x.shqs.at(x.nations.at(next).capital_tile).stock[ra] = 5.0f;
                x.nations.at(next).is_major = true; // a seat is taken over majors
                world z1 = x, z2 = x, z3 = x;
                check(repoint_player(z1, next) && unset(z1, next), "Z1 the draw opens its SHQ unset, its stock standing");
                corp_command take;
                take.corp = z2.player_entity;
                take.verb = corp_verb::take_seat;
                take.corp = next;
                const corp_command_result tr = apply_corp_command(z2, reg, take);
                std::printf("  TAKE_SEAT: result %d\n", static_cast<int>(tr));
                check(tr == corp_command_result::applied && unset(z2, next), "Z2 so does the pick (take_seat)");
                check(add_seat(z3, next) && unset(z3, next), "Z3 and an extra seat");
                // A DROPPED PLAYER RETURNS TO THE SETTINGS AS LEFT: nothing retunes them meanwhile.
                const auto same = [&](const world& a, const world& b) {
                    const shq_component& p = a.shqs.at(a.nations.at(next).capital_tile);
                    const shq_component& q = b.shqs.at(b.nations.at(next).capital_tile);
                    return p.settled == q.settled && p.target == q.target && p.cap == q.cap && p.limit == q.limit;
                };
                world z4 = z3;
                check(hand_seat_to_rival(z4, next), "Z4 the seat is handed to a rival");
                run_nation_shq_ai(z4, reg);
                economy_report zr;
                (void)run_shq_intake(z4, reg, zr);
                check(same(z3, z4) && return_seat_to_human(z4, next) && same(z3, z4),
                      "Z5 a month away leaves the settings as the player left them");
                // A spectated session has no player: the viewpoint anchor's SHQ is a rival's.
                world z5 = z1;
                economy_report zs;
                (void)run_shq_intake(z5, reg, zs, /*spectating=*/true);
                check(z5.shqs.at(z5.nations.at(next).capital_tile).settled, "Z6 a spectated anchor takes the defaults");
            }
            world none = x;
            none.shq_supply_units.clear();
            for (auto& [uid, u] : none.units) if (u.owner == seat) u.count = 0;
            for (auto& [wid, wg] : none.wings) if (wg.owner == seat) wg.owner = null_entity;
            for (auto& [sid, sh] : none.ships) if (sh.owner == seat) sh.owner = null_entity;
            check(shq_supply_units(none, seat) == 1 && shq_supply_cost(none, reg, seat, 1) > 0.0f,
                  "L9 a nation with no army still has one unit's purse, so it can stock a first one's goods");
            // Refusals mutate nothing.
            world bad = x;
            const std::string before = to_bytes(bad);
            entity_id rival = null_entity;
            for (const auto& [id, nc] : w.nations) if (!is_seated(w, id) && (rival == null_entity || id < rival)) rival = id;
            const corp_command_result inv = corp_command_result::rejected_invalid;
            check(order(bad, corp_verb::set_shq_limit, sites.front(), 2, 1.0f, seat) == inv
                      && order(bad, corp_verb::set_shq_limit, sites.front(), 1, nan, seat) == inv
                      && order(bad, corp_verb::set_shq_limit, sites.front(), 1, -1.0f, seat) == inv
                      && order(bad, corp_verb::set_shq_limit, sites.front(), 1, 2.0e7f, seat) == inv
                      && order(bad, corp_verb::set_shq_limit, sites.front(), 1, 1.0f, rival) == inv
                      && order(bad, corp_verb::set_army_supply, null_entity, k_shq_supply_units_max + 1, 0.0f, seat) == inv
                      && order(bad, corp_verb::set_army_supply, null_entity, 3, 0.0f, rival) == inv
                      && to_bytes(bad) == before,
                  "L10 a figure out of range, another nation's SHQ or an unseated nation is refused, and nothing changes");
            // Both survive a save, and both are in the hash.
            world sv = x;
            sv.shq_supply_units[seat] = 7;
            sv.shqs.at(sites.front()).limit[ra] = 12.5f;
            const std::string sb = to_bytes(sv);
            world rd;
            std::istringstream is(sb, std::ios::binary);
            const bool rok = read_world_snapshot(rd, is);
            check(rok && rd.shq_supply_units == sv.shq_supply_units && rd.shqs.at(sites.front()).limit == sv.shqs.at(sites.front()).limit
                      && to_bytes(rd) == sb && rd.state_hash(1) == sv.state_hash(1),
                  "L11 both levers round-trip a save");
            world b1 = sv, b2 = sv, rb;
            b1.shq_supply_units[seat] = k_shq_supply_units_max + 1;
            std::istringstream i1(to_bytes(b1), std::ios::binary);
            const bool r1 = read_world_snapshot(rb, i1);
            b2.shqs.at(sites.front()).limit[ra] = 2.0e7f;
            std::istringstream i3(to_bytes(b2), std::ios::binary);
            world rb2;
            check(!r1 && !read_world_snapshot(rb2, i3), "L15 a save with a figure out of range is refused whole");
            world h1 = sv, h2 = sv;
            h1.shq_supply_units[seat] = 8;
            h2.shqs.at(sites.front()).limit[ra] = 13.0f;
            check(h1.state_hash(1) != sv.state_hash(1) && h2.state_hash(1) != sv.state_hash(1), "L12 both levers are in the state hash");
            // A reading (no check): the seat's default purse beside what its budget line gave it.
            world rv = w;
            rv.settle_build_gate = false;
            const float now = shq_supply_cost(rv, reg, seat, shq_supply_units(rv, seat));
            rv.player_entity = null_entity;
            rv.extra_seats.clear();
            std::printf("  SEAT PURSE: %u units cost Cr %.1f a month; the budget line gave Cr %.1f of a treasury of %.0f\n",
                        shq_supply_units(w, seat), now, shq_month_purse(rv, reg, seat, rv.nations.at(seat).treasury),
                        rv.nations.at(seat).treasury);
        }
    }

    // ---- S: SAVE ROUND TRIP; D: DETERMINISM ----
    {
        const std::string b = to_bytes(w);
        world back;
        std::istringstream in(b, std::ios::binary);
        const bool ok = read_world_snapshot(back, in);
        check(ok && back.shqs.size() == w.shqs.size() && back.state_hash(1) == w.state_hash(1) && to_bytes(back) == b,
              "S1 the settled world's SHQs round-trip, bytes and hash equal");
        world a = w, c = w;
        run_app_validation_tick(a, reg, ticks);
        run_app_validation_tick(a, reg, ticks + 1);
        run_app_validation_tick(c, reg, ticks);
        run_app_validation_tick(c, reg, ticks + 1);
        check(a.state_hash(1) == c.state_hash(1) && to_bytes(a) == to_bytes(c), "D1 two runs of the same ticks are byte-identical");
    }

    std::printf("\nSHQ HARNESS %s - %d failure(s).\n", g_failed == 0 ? "OK" : "FAIL", g_failed);
    return g_failed == 0 ? 0 : 1;
}
