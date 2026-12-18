// opening_army_census.cpp — BL-1868 (NR-1446). A READING, not a gate: what each nation's
// opening army is, what the handoff trims off it, and what the live months then take, split
// so a smaller opening army is never mistaken for a better fed one.
//
//   build_gen/verify/opening_army_census.exe [--seed N] [--ticks T] [--nations]
//
// "men" is `unit_component::count` summed, the figure carried_supplies_census prints. Men
// are followed unit by unit, month by month: a man lost by a unit at zero food (this month
// or the last) is STARVED, any other fall is OTHER (battle, disbanding, orphaning), and men
// of units raised after the handoff are told apart from the opening army's.
// Compiles on a tree with no SHQ (a base to compare against): the SHQ columns then read 0.
//
// Build: bash tools/verify/build_lua_harness.sh opening_army_census. Run from the repo root.

#include "harness_params.hpp"
#include "scripting/lua_state.hpp"
#include "world/carried_supplies.hpp"
#include "world/components.hpp"
#include "world/economy_system.hpp"
#include "world/market_clearing.hpp"
#include "world/nation_budget.hpp"
#include "world/world.hpp"
#if __has_include("world/shq.hpp")
#include "world/shq.hpp"
#define IO_HAS_SHQ 1
#endif

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace {

constexpr std::size_t k_rations = static_cast<std::size_t>(resource_type::food_rations);

bool major_of(const world& w, entity_id n)
{
    const auto it = w.nations.find(n);
    return it != w.nations.end() && it->second.is_major;
}

struct side { int units = 0; long long men = 0; int nations = 0; int empty = 0; };
using sides = std::array<side, 2>; // [0] minors, [1] majors

sides read(const world& w)
{
    sides s;
    std::map<entity_id, long long> men;
    for (const auto& [uid, u] : w.units)
        if (u.count > 0)
        {
            side& x = s[major_of(w, u.owner) ? 1 : 0];
            ++x.units;
            x.men += u.count;
            men[u.owner] += u.count;
        }
    for (const auto& [nid, nc] : w.nations)
        if (!nc.ended)
        {
            side& x = s[nc.is_major ? 1 : 0];
            ++x.nations;
            x.empty += men.count(nid) == 0 ? 1 : 0;
        }
    return s;
}

void print(std::uint32_t seed, const char* when, const sides& s)
{
    std::printf("  ARMY seed %u %-8s men %6lld (majors %6lld minors %6lld) units %3d (majors %3d minors %3d) "
                "nations with no army %2d of %d (majors %d minors %d)\n",
                seed, when, s[0].men + s[1].men, s[1].men, s[0].men, s[0].units + s[1].units, s[1].units,
                s[0].units, s[0].empty + s[1].empty, s[0].nations + s[1].nations, s[1].empty, s[0].empty);
}

struct pre_tap { sides before; bool last = false; };

void after_lap(const world& w, int lap, void* ctx)
{
    auto* t = static_cast<pre_tap*>(ctx);
    if (t->last && lap == k_campaign_settle_lap_count - 2) // the trim runs in the last lap
        t->before = read(w);
}

float monthly_rations(const world& w, const recipe_registry& reg, entity_id nation)
{
    const carried_supply_params& sp = reg.military().supplies;
    float need = 0.0f;
    std::vector<entity_id> ids;
    for (const auto& [uid, u] : w.units)
        if (u.owner == nation && u.count > 0)
            ids.push_back(uid);
    std::sort(ids.begin(), ids.end());
    for (const entity_id id : ids)
    {
        const unit_component& u = w.units.at(id);
        need += carried_stock_goods(w, sp, u, carried_month_drain(sp, u)[0], 0, 0, 0)[k_rations];
    }
    return need;
}

/// The strategic_reserve line and treasury a nation's rations would be bought on.
void nation_rows(const world& w, const recipe_registry& reg, std::uint32_t seed)
{
    std::vector<entity_id> nids;
    for (const auto& [nid, nc] : w.nations) nids.push_back(nid);
    std::sort(nids.begin(), nids.end());
    for (const entity_id nid : nids)
    {
        const nation_component& nc = w.nations.at(nid);
        long long men = 0; int units = 0;
        for (const auto& [uid, u] : w.units)
            if (u.owner == nid && u.count > 0) { men += u.count; ++units; }
        const auto bit = w.nation_budgets.find(nid);
        float line = 0.0f, share = 0.0f, spendable = 0.0f;
        if (bit != w.nation_budgets.end())
        {
            float total = 0.0f;
            for (const float x : bit->second.weights) total += x > 0.0f ? x : 0.0f;
            const float x = bit->second.weights[static_cast<std::size_t>(budget_priority::strategic_reserve)];
            share = total > 0.0f ? std::max(0.0f, x) / total : 0.0f;
            spendable = std::max(0.0f, budget_tick_spendable(nc.treasury, std::clamp(bit->second.reserve_fraction, 0.0f, 1.0f)));
            line = spendable * share;
        }
        const auto m = w.markets.find(market_for_tile(w, nc.capital_tile));
        const float price = m != w.markets.end() ? posted_price(m->second, k_rations) : 0.0f;
        const float base  = m != w.markets.end() ? m->second.base_price[k_rations] : 0.0f;
        const float shelf = m != w.markets.end() ? m->second.inventory[k_rations] : 0.0f;
        const float need = monthly_rations(w, reg, nid);
        float stock = 0.0f;
#ifdef IO_HAS_SHQ
        stock = shq_nation_stock(w, nid, k_rations);
#endif
        std::printf("  NATION seed %u %llu %s men %6lld units %2d | treasury %8.1f line %7.2f (share %.3f) | "
                    "rations/mo %7.3f at %6.2f (base %5.2f, shelf %7.1f) = %7.2f/mo | SHQ %7.2f\n",
                    seed, static_cast<unsigned long long>(nid), nc.is_major ? "MAJOR" : "minor", men, units,
                    nc.treasury, line, share, need, price, base, shelf, need * price, stock);
    }
}

#ifdef IO_HAS_SHQ
/// Every major's SHQs: what each bought and holds, and why its rations did or did not come.
void shq_rows(const world& w, const recipe_registry& reg, std::uint32_t seed, int k)
{
    for (const auto& [site, s] : w.shqs)
    {
        if (!major_of(w, s.nation)) continue;
        const auto m = w.markets.find(shq_site_market(w, site));
        if (m == w.markets.end()) continue;
        const nation_component& nc = w.nations.at(s.nation);
        float food = 0.0f, rest = 0.0f;
        for (const resource_type rt : k_shq_goods)
        {
            const std::size_t r = static_cast<std::size_t>(rt);
            (r == k_rations ? food : rest) += s.intake[r] * posted_price(m->second, r);
        }
        std::printf("  SHQ seed %u t%-2d major %llu site %llu treasury %8.1f | rations stock %.2f target %.2f cap %.2f "
                    "price %.2f shelf %.2f bought %.2f | spent on rations %.2f, on the rest %.2f | army needs %.2f/mo\n",
                    seed, k, static_cast<unsigned long long>(s.nation), static_cast<unsigned long long>(site), nc.treasury,
                    s.stock[k_rations], s.target[k_rations], s.cap[k_rations], posted_price(m->second, k_rations),
                    m->second.inventory[k_rations], s.intake[k_rations], food, rest, monthly_rations(w, reg, s.nation));
    }
}
#endif

} // namespace

int main(int argc, char** argv)
{
    std::uint32_t seed = 0;
    int ticks = 60;
    bool rows = false;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--seed") == 0 && i + 1 < argc) seed = static_cast<std::uint32_t>(std::atoi(argv[++i]));
        else if (std::strcmp(argv[i], "--ticks") == 0 && i + 1 < argc) ticks = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--nations") == 0) rows = true;
    }
    lua_state lua;
    world_params p;
    p.seed = seed;
    auto start = std::make_unique<app_start_world>();
    build_app_start_world(lua, p, *start);
    world& w = start->w;
    print(seed, "start", read(w));

    pre_tap tap;
    for (int t = 0; t < k_app_validation_ticks; ++t)
    {
        tap.last = t == k_app_validation_ticks - 1;
        run_app_validation_tick(w, start->reg, t, nullptr, &after_lap, &tap);
#ifdef IO_HAS_SHQ
        if (rows) shq_rows(w, start->reg, seed, t - k_app_validation_ticks);
#endif
    }
    clear_research_at_handover(w);
    print(seed, "pretrim", tap.before);
    const sides hand = read(w);
    print(seed, "handoff", hand);
    if (rows) nation_rows(w, start->reg, seed);

    struct row { int men; bool major; bool starving; bool opening; };
    std::map<entity_id, row> last;
    for (const auto& [uid, u] : w.units)
        if (u.count > 0) last[uid] = { u.count, major_of(w, u.owner), unit_starving(u), true };

    long long starved[2] = {}, other[2] = {}, raised[2] = {};
    int dead_starved[2] = {}, dead_other[2] = {}, dead_starved_50[2] = {}, raised_units[2] = {};
    for (int k = 1; k <= ticks; ++k)
    {
        const int day = k * 90; // as carried_supplies_census steps it
        advance_orbits(w, 90.0);
        w.current_day_tick = day;
        (void)run_settle_tick(w, start->reg, k_app_validation_ticks + (k - 1), day, /*spectating=*/false);
#ifdef IO_HAS_SHQ
        if (rows && k <= 6) shq_rows(w, start->reg, seed, k);
#endif
        std::map<entity_id, row> now;
        for (const auto& [uid, u] : w.units)
            if (u.count > 0)
            {
                const auto it = last.find(uid);
                const bool opening = it != last.end() && it->second.opening;
                now[uid] = { u.count, major_of(w, u.owner), unit_starving(u), opening };
                if (it == last.end())
                {
                    const int x = now[uid].major ? 1 : 0;
                    ++raised_units[x];
                    raised[x] += u.count;
                }
            }
        for (const auto& [uid, r] : last)
        {
            const int x = r.major ? 1 : 0;
            const auto it = now.find(uid);
            const int left = it != now.end() ? it->second.men : 0;
            const bool hungry = r.starving || (it != now.end() && it->second.starving);
            if (left < r.men)
                (hungry ? starved : other)[x] += r.men - left;
            else
                raised[x] += left - r.men; // reinforcement
            if (it == now.end())
            {
                ++(hungry ? dead_starved : dead_other)[x];
                if (hungry && k <= 50) ++dead_starved_50[x];
            }
        }
        last = std::move(now);
        if (k == 12 || k == ticks)
        {
            char label[16];
            std::snprintf(label, sizeof(label), "t%d", k);
            print(seed, label, read(w));
        }
    }
    const long long trimmed = tap.before[0].men + tap.before[1].men - hand[0].men - hand[1].men;
    std::printf("  SPLIT seed %u trimmed at the handoff %lld men (majors %lld minors %lld) | after it, %d months: "
                "starved %lld men (majors %lld minors %lld), other losses %lld (majors %lld minors %lld), "
                "raised or refilled %lld (majors %lld minors %lld)\n",
                seed, trimmed, tap.before[1].men - hand[1].men, tap.before[0].men - hand[0].men, ticks,
                starved[0] + starved[1], starved[1], starved[0], other[0] + other[1], other[1], other[0],
                raised[0] + raised[1], raised[1], raised[0]);
    std::printf("  UNITS seed %u lost to starvation t1-t50 %d (majors %d minors %d), whole run %d; lost otherwise %d "
                "(majors %d minors %d); raised %d (majors %d minors %d)\n",
                seed, dead_starved_50[0] + dead_starved_50[1], dead_starved_50[1], dead_starved_50[0],
                dead_starved[0] + dead_starved[1], dead_other[0] + dead_other[1], dead_other[1], dead_other[0],
                raised_units[0] + raised_units[1], raised_units[1], raised_units[0]);
    return 0;
}
