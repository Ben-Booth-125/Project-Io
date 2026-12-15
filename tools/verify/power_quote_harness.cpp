// ---------------------------------------------------------------------------
// tools/verify/power_quote_harness.cpp - BL-1905 (forecast short of power).
//
// Holds the quote to the tick. On the real path (make_hard_coded_world, then
// finish_campaign_world), each month: quote every running powered building with the last
// report, run the month, and compare what the quote said of its power with the power fill
// the month gave it. ui/ledgers/construction.md § What the quote asks.
//
//   P1  a quote short of power is a building the month left under t_idle, and a building the
//       month left under t_idle for power was quoted short: at least 95% agreement. (The
//       month may re-staff a plant or finish one between the two, so not 100%.)
//   P2  a starved-for-power quote carries no revenue, input, power or haul.
//   P3  both kinds were seen, so P1 is not vacuous (reported, not failed, when one is absent).
//
// Usage: build_gen/verify/power_quote_harness.exe [seed] [months]
// Build: bash tools/verify/build_lua_harness.sh power_quote_harness
// ---------------------------------------------------------------------------
#include "harness_params.hpp"
#include "scripting/lua_state.hpp"
#include "world/campaign_settle.hpp"
#include "world/components.hpp"
#include "world/economy_system.hpp"
#include "world/finish_campaign_world.hpp"
#include "world/hard_coded_world.hpp"
#include "world/orbital_system.hpp"
#include "world/recipe_registry.hpp"
#include "world/site_quote.hpp"
#include "world/works_roster.hpp"
#include "world/world.hpp"
#include "world/world_gen_config.hpp"

#include <cstdio>
#include <cstdlib>
#include <map>

int main(int argc, char** argv)
{
    const int seed   = argc > 1 ? std::atoi(argv[1]) : 0;
    const int months = argc > 2 ? std::atoi(argv[2]) : 4;
    lua_state        lua;
    world_gen_config cfg{};
    works_registry   works;
    recipe_registry  reg;
    lua.load("scripts/world_gen.lua");
    cfg.load_from_lua(lua);
    lua.load("scripts/works.lua");
    works.load_from_lua(lua);
    lua.load("scripts/recipes.lua");
    lua.load("scripts/economy.lua");
    reg.load_from_lua(lua);
    world_params p = arc_params(world_arc::shipped);
    p.seed = static_cast<uint32_t>(seed);
    generation_report rep{};
    world w = make_hard_coded_world(p, &rep, cfg, nullptr, &works);
    (void)finish_campaign_world(w, rep, reg, p, cfg, nullptr);

    struct said { bool power_short; bool other_short; };
    int both = 0, neither = 0, only_quote = 0, only_month = 0, dirty = 0;
    economy_report last;
    for (int k = 1; k <= months; ++k)
    {
        std::map<entity_id, said> quotes;
        if (k > 1)
        {
            site_quote_context cx = make_site_quote_context(w, reg, &last);
            for (const auto& [id, b] : w.buildings)
            {
                if (b.decommissioned || b.state_idle || b.ticks_remaining > 0 || !(building_power_need(reg, b, 1.0f) > 0.0f))
                    continue;
                const site_quote q = quote_site(w, reg, cx, b.tile, b.type, b.target_resource, b.recipe, 1.0f, id, &b);
                if (!q.profit.has_data) continue;
                const bool ps = q.starved && q.short_of == resource_type::power;
                if (ps && (q.profit.revenue != 0.0f || q.profit.input_cost != 0.0f || q.profit.power_cost != 0.0f || q.profit.haul != 0.0f))
                    ++dirty;
                quotes[id] = said{ps, q.starved && !ps};
            }
        }
        const int day = k * k_econ_tick_days;
        advance_orbits(w, static_cast<double>(k_econ_tick_days));
        w.current_day_tick = day;
        settle_tick_result tick = run_settle_tick(w, reg, k_campaign_settle_ticks + (k - 1), day, /*spectating=*/true, nullptr);
        int m_both = 0, m_neither = 0, m_q = 0, m_m = 0;
        for (const building_report& r : tick.report.buildings)
        {
            const auto it = quotes.find(r.building);
            if (it == quotes.end() || !(r.power_need > 0.0f) || it->second.other_short) continue;
            const bool month_short = r.power_fill < reg.t_idle();
            if (it->second.power_short && month_short) ++m_both;
            else if (it->second.power_short) ++m_q;
            else if (month_short) ++m_m;
            else ++m_neither;
        }
        if (k > 1)
            std::printf("month %d: short in both %d, powered in both %d, quote only short %d, month only short %d\n", k, m_both, m_neither, m_q, m_m);
        both += m_both; neither += m_neither; only_quote += m_q; only_month += m_m;
        last = std::move(tick.report);
    }
    const int n = both + neither + only_quote + only_month;
    const double agree = n > 0 ? 100.0 * (both + neither) / n : 0.0;
    int fails = 0;
    const auto check = [&](bool ok, const char* what) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", what); fails += ok ? 0 : 1; };
    std::printf("seed %d: %d readings, %.1f%% agree\n", seed, n, agree);
    check(n > 0 && agree >= 95.0, "P1 the quote and the month agree on who is short of power");
    check(dirty == 0, "P2 a quote short of power carries no revenue, input, power or haul");
    std::printf("%s P3 both kinds were seen (%d short, %d powered)\n", (both > 0 && neither > 0) ? "PASS" : "NOTE", both, neither);
    return fails == 0 ? 0 : 1;
}
