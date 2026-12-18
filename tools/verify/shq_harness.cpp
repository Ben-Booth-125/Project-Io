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
#include "world/shq.hpp"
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

entity_id centre_of(const world& w, entity_id market)
{
    const auto it = w.markets.find(market);
    return it == w.markets.end() ? null_entity : it->second.centre_tile;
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
        bool one_per_centre = true;
        for (const auto& [mid, m] : w.markets)
        {
            const entity_id holder = shq_holder(w, mid);
            if (holder != null_entity && shq_of(w, mid, holder) == nullptr) one_per_centre = false;
        }
        for (const auto& [nid, nc] : w.nations)
        {
            ++nations;
            const auto mids = shq_markets_of(w, nid);
            if (mids.empty())
            {
                // NR-1445 (Ben, 2026-12-18): a nation holding no market centre keeps its SHQ at its
                // capital, so a nation with units and no SHQ at all is a failure.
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
                    "%d nations with units and no SHQ (%d units, NR-1445)\n",
                    nations, with_shq, capital_kit, fed, armies, unhoused, unhoused_units);
        check(one_per_centre, "O1 every held market centre stands its holder's SHQ");
        check(with_shq > 0 && capital_kit == with_shq, "O2 every nation with an SHQ opens with the kit reserve");
        check(armies > 0 && fed == armies, "O3 every nation with an SHQ and an army opens with rations and ordnance stocked");
        bool shelf_clear = true; // the kit reserve no longer opens on a shelf
        for (const auto& [mid, m] : w.markets)
            if (m.inventory[idx(resource_type::small_arms)] > 1e3f) shelf_clear = false;
        check(shelf_clear, "O4 no shelf carries the old arms reserve's mass");
        int capital_sites = 0;
        for (const auto& [site, s] : w.shqs) capital_sites += shq_site_is_capital(w, site) ? 1 : 0;
        std::printf("  CAPITAL SHQs: %d (nations holding no market centre)\n", capital_sites);
        check(unhoused == 0 && capital_sites > 0, "O5 every nation with units has an SHQ: a nation with no centre keeps one at its capital (NR-1445)");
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
                if (site == null_entity || !shq_site_is_capital(probe, site)) continue;
                const auto st = probe.tiles.find(u.position);
                const auto ct = probe.tiles.find(site);
                if (st == probe.tiles.end() || ct == probe.tiles.end() || st->second.body != ct->second.body) continue;
                if (lp_quote_unit(probe, *routes, u.owner, u.position).road_tile == null_entity) continue;
                ++on_road;
                for (const shq_source& s : shq_sources(probe, routes.get(), u.owner, u.position, fr, false))
                    if (s.market == site) { ++routed; break; }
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
                    i1_over += s.stock[idx(r)] > s.target[idx(r)] * 1.0001f + 1e-3f ? 1 : 0;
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
        check(i1_buys > 0 && i1_over == 0, "I1 the intake never buys a stock past its target");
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
            for (const entity_id s : shq_buying_sites_of(w, nid)) fed_stock += w.shqs.at(s).stock[idx(resource_type::food_rations)];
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
            const auto sites = shq_buying_sites_of(f, nid);
            if (!nc.is_major || sites.size() < 2) continue;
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

    // ---- F: AN UNSET SHQ (A NEW CENTRE, A CAPTURE, A v123 LOAD) TAKES THE DEFAULTS ----
    {
        world f = w;
        shq_component& q = f.shqs.begin()->second;
        q.settled = false;
        q.target.fill(0.0f);
        q.cap.fill(0.0f);
        // The intake alone: a full tick would also run the rival scorer, which retunes SHQs.
        economy_report rf;
        (void)run_shq_intake(f, reg, rf);
        const shq_component& after = f.shqs.begin()->second;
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

    // ---- N: THE NEAREST SHQ PER GOOD; A: AN ARMY ABROAD FED FROM HOME ----
    {
        entity_id nation = null_entity, near_mid = null_entity, far_mid = null_entity;
        for (const auto& [nid, nc] : w.nations)
        {
            const auto mids = shq_markets_of(w, nid);
            for (const entity_id a : mids)
            {
                for (const entity_id b : mids)
                    if (b != a && w.tiles.at(centre_of(w, a)).body == w.tiles.at(centre_of(w, b)).body)
                    { nation = nid; near_mid = a; far_mid = b; break; }
                if (nation != null_entity) break;
            }
            if (nation != null_entity) break;
        }
        check(nation != null_entity, "N0 a nation holds two SHQs on one body");
        if (nation != null_entity)
        {
            world k = w;
            const std::size_t ra = idx(resource_type::food_rations), ord = idx(resource_type::ordnance);
            for (const entity_id m : shq_markets_of(k, nation)) { k.shqs.at(m).stock[ra] = 0.0f; k.shqs.at(m).stock[ord] = 0.0f; }
            k.shqs.at(near_mid).stock[ra]  = 10.0f;
            k.shqs.at(far_mid).stock[ra]   = 50.0f;
            k.shqs.at(far_mid).stock[ord]  = 30.0f;
            const entity_id at = centre_of(k, near_mid);
            const auto src = shq_sources(k, nullptr, nation, at, ra, false);
            check(!src.empty() && src.front().market == near_mid, "N1 the nearest SHQ holding a good is first");
            const float took = shq_take(k, nullptr, nation, at, ra, 25.0f, false);
            check(took == 25.0f && k.shqs.at(near_mid).stock[ra] == 0.0f && k.shqs.at(far_mid).stock[ra] == 35.0f,
                  "N2 the nearest is drawn dry first, the rest from the next nearest");
            const float tord = shq_take(k, nullptr, nation, at, ord, 5.0f, false);
            check(tord == 5.0f && k.shqs.at(far_mid).stock[ord] == 25.0f,
                  "N3 per good: a good the nearest lacks comes from the nearest that holds it");
            const float none = shq_take(k, nullptr, nation, at, idx(resource_type::steel), 5.0f, true);
            check(none == 0.0f, "N4 a non-military good is never drawn off an SHQ");

            // An army abroad: a tile another nation holds, on the same body.
            entity_id abroad = null_entity, foreign = null_entity;
            const entity_id body = k.tiles.at(at).body;
            for (const auto& [tid, owner] : k.tile_to_nation)
                if (owner != nation && k.tiles.count(tid) && k.tiles.at(tid).body == body)
                { abroad = tid; foreign = owner; break; }
            check(abroad != null_entity, "A0 a foreign tile stands on the nation's body");
            if (abroad != null_entity)
            {
                const float own0 = shq_nation_stock(k, nation, ra), their0 = shq_nation_stock(k, foreign, ra);
                const float t = shq_take(k, nullptr, nation, abroad, ra, 7.0f, true);
                check(t == 7.0f && std::fabs(shq_nation_stock(k, nation, ra) - (own0 - 7.0f)) < 1e-3f
                          && shq_nation_stock(k, foreign, ra) == their0,
                      "A1 an army abroad is fed from its own SHQs, never the host's");
            }

            // ---- C: CAPTURE DESTROYS THE STOCK ----
            if (foreign != null_entity)
            {
                world c = k;
                c.shqs.at(far_mid).stock[ra] = 40.0f;
                const float before = shq_nation_stock(c, nation, ra);
                c.tile_to_nation[centre_of(c, far_mid)] = foreign;
                (void)shq_take(c, nullptr, nation, centre_of(c, far_mid), ra, 1.0f, false);
                check(shq_of(c, far_mid, nation) == nullptr && c.shqs.at(far_mid).stock[ra] == 40.0f,
                      "C1 a captured centre's stock is out of the old holder's reach at once");
                const int destroyed = sync_shqs(c);
                const shq_component* s = shq_of(c, far_mid, foreign);
                bool empty = s != nullptr;
                if (s != nullptr) for (const float q : s->stock) empty = empty && q == 0.0f;
                check(destroyed >= 1 && empty && shq_nation_stock(c, nation, ra) < before,
                      "C2 capture destroys the stock: the taker opens an empty SHQ there");
            }
        }
    }

    // ---- K: A CAPITAL SHQ CLOSES EMPTY, NEVER WITH STOCK IN IT (NR-1447) ----
    {
        world k = w;
        const std::size_t ra = idx(resource_type::food_rations);
        entity_id nation = null_entity, cap = null_entity, centre_market = null_entity;
        for (const auto& [site, s] : k.shqs)
            if (shq_site_is_capital(k, site)) { cap = site; nation = s.nation; break; }
        for (const auto& [site, s] : k.shqs)
            if (nation != null_entity && !shq_site_is_capital(k, site) && s.nation != nation
                && k.tiles.at(centre_of(k, site)).body == k.tiles.at(cap).body) { centre_market = site; break; }
        check(cap != null_entity && centre_market != null_entity, "K0 a capital SHQ and a centre to take stand on one body");
        if (cap != null_entity && centre_market != null_entity)
        {
            for (float& q : k.shqs.at(cap).stock) q = 0.0f;
            k.shqs.at(cap).stock[ra] = 40.0f;
            k.nations.at(nation).treasury = 1.0e5f;
            k.tile_to_nation[centre_of(k, centre_market)] = nation; // the nation takes its first centre
            (void)sync_shqs(k);
            check(k.shqs.count(cap) == 1 && k.shqs.at(cap).stock[ra] == 40.0f && shq_closing(k, cap)
                      && shq_of(k, centre_market, nation) != nullptr,
                  "K1 the capital SHQ stands, its stock whole, beside the new centre's");
            check(!shq_setting_legal(k, nation, cap, ra, 100.0f, 5.0f)
                      && shq_setting_legal(k, nation, centre_market, ra, 100.0f, 5.0f)
                      && shq_capital_site(k, nation) == centre_market,
                  "K2 a closing SHQ takes no setting; the centre's does, and is the nation's main one");
            economy_report rk;
            (void)run_shq_intake(k, reg, rk);
            float bought = 0.0f, want = 0.0f;
            for (const float q : k.shqs.at(cap).intake) bought += q;
            for (const float q : k.shqs.at(cap).target) want += q;
            check(bought == 0.0f && want == 0.0f && k.shqs.at(cap).stock[ra] == 40.0f,
                  "K3 a closing SHQ buys nothing");
            // Losing the capital still destroys what it holds.
            {
                world lost = k;
                entity_id taker = null_entity;
                for (const auto& [n, nc] : lost.nations) if (n != nation && (taker == null_entity || n < taker)) taker = n;
                lost.tile_to_nation[cap] = taker;
                check(sync_shqs(lost) >= 1 && lost.shqs.count(cap) == 0, "K4 losing the capital destroys a closing SHQ's stock");
            }
            {
                world back = k; // it loses the centre again before the stock is gone
                back.tile_to_nation[centre_of(back, centre_market)] = w.tile_to_nation.at(centre_of(w, centre_market));
                (void)sync_shqs(back);
                economy_report rb;
                (void)run_shq_intake(back, reg, rb);
                check(back.shqs.count(cap) == 1 && !shq_closing(back, cap) && back.shqs.at(cap).settled,
                      "K5 with no centre again, the capital SHQ stands and buys again");
            }
            {
                std::istringstream in(to_bytes(k), std::ios::binary);
                world back;
                check(read_world_snapshot(back, in) && back.state_hash(1) == k.state_hash(1) && shq_closing(back, cap),
                      "K6 a closing SHQ round-trips a save");
            }
            const float took = shq_take(k, nullptr, nation, cap, ra, 40.0f, false);
            const int destroyed = sync_shqs(k);
            check(took == 40.0f && destroyed == 0 && k.shqs.count(cap) == 0, "K7 drawn empty, it closes, and nothing is destroyed");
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
        // V3 (NR-1445): the verb reaches a capital SHQ, keyed by its tile, as it does a centre's.
        entity_id cap_site = null_entity, cap_nation = null_entity;
        for (const auto& [m, s] : w.shqs) if (shq_site_is_capital(w, m) && shq_holder(w, m) == s.nation) { cap_site = m; cap_nation = s.nation; break; }
        bool v3 = false;
        if (cap_site != null_entity)
        {
            world x = w;
            corp_command c;
            c.corp = cap_nation; c.verb = corp_verb::set_shq_intake; c.subject = cap_site;
            c.target = resource_type::food_rations; c.quantity = 42.0f; c.floor_price = 7.0f;
            v3 = apply_corp_command(x, reg, c) == corp_command_result::applied
                 && x.shqs.at(cap_site).target[ra] == 42.0f && x.shqs.at(cap_site).cap[ra] == 7.0f;
        }
        check(v3, "V3 set_shq_intake applies to a capital SHQ (NR-1445)");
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
