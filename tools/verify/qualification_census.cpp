// ---------------------------------------------------------------------------
// qualification_census — BL-1885 (qualification ladder; Ben, 2026-12-12), the
// calibration instrument for POPULATION.md § Qualification ("One national
// score").
// ---------------------------------------------------------------------------
// On the shipped start (`build_app_start_world`), run the settle, then N play
// ticks (months, default 36), and print per nation at the handoff and at the
// end: workforce (labour units), the score, what schooling added and what the
// month's qualified heads drew, the heads per tier, the qualification
// fraction, and the qualified grant (1 = every claim covered). A `ROW` line
// per seed carries absolute numerators, so par_seeds.sh can pool by summing.
//
// The question it answers: does a nation's opening schooling refill what its
// opening chains spend, and how many nations' deep methods throttle because
// it does not?
//
// Usage (repo root): qualification_census [--seeds a,b] [--ticks N]
// Lua harness: bash tools/verify/build_lua_harness.sh qualification_census
// ---------------------------------------------------------------------------

#include "scripting/lua_state.hpp"
#include "harness_params.hpp"
#include "world/campaign_settle.hpp"
#include "world/economy_system.hpp"
#include "world/recipe_registry.hpp"
#include "world/world.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

void print_nation(const world& w, const economy_report& r, entity_id nid, const char* when)
{
    const nation_component& nc = w.nations.at(nid);
    const auto lit = r.qualification_ladder.find(nid);
    const auto cit = r.qualified_contention.find(nid);
    const qualification_ladder_row row = (lit != r.qualification_ladder.end()) ? lit->second
                                                                                : qualification_ladder_row{};
    std::printf("    %-5s n%-4u %-18.18s wf %7.2f avail %8.2f +%6.3f -%6.3f spare %8.2f heads %6.3f/%6.3f/%6.3f grant %.3f frac %.3f\n",
                when, static_cast<unsigned>(nid), nc.name.c_str(), row.workforce, row.available,
                row.produced, row.occupied, row.spare, row.heads[0], row.heads[1], row.heads[2],
                cit != r.qualified_contention.end() ? cit->second : 1.0f, nc.qualification);
}

} // namespace

int main(int argc, char** argv)
{
    int ticks = 36;
    std::vector<uint32_t> seeds = {0};
    for (int i = 1; i < argc; ++i)
    {
        if (!std::strcmp(argv[i], "--ticks") && i + 1 < argc) ticks = std::max(1, std::atoi(argv[++i]));
        else if (!std::strcmp(argv[i], "--seeds") && i + 1 < argc)
        {
            seeds.clear();
            std::stringstream ss(argv[++i]);
            std::string t;
            while (std::getline(ss, t, ',')) if (!t.empty()) seeds.push_back(std::strtoul(t.c_str(), nullptr, 10));
        }
    }
    std::printf("qualification_census - %d play months after the settle\n", ticks);
    for (const uint32_t seed : seeds)
    {
        lua_state lua;
        world_params p;
        p.seed = seed;
        auto start = std::make_unique<app_start_world>();
        build_app_start_world(lua, p, *start);
        world& w = start->w;
        const recipe_registry& reg = start->reg;
        run_settle(w, reg, k_campaign_settle_ticks);

        std::vector<entity_id> nids;
        for (const auto& [nid, nc] : w.nations)
            if (!nc.ended) nids.push_back(nid);
        std::sort(nids.begin(), nids.end());

        std::printf("seed %u\n", seed);
        economy_report first, last;
        double produced = 0.0, occupied = 0.0, claimed = 0.0;
        long long throttled_nation_months = 0, claiming_nation_months = 0;
        for (int i = 0; i < ticks; ++i)
        {
            const int step = k_campaign_settle_ticks + i;
            settle_tick_result res = run_settle_tick(w, reg, step, step, /*spectating=*/false);
            for (const auto& [nid, row] : res.report.qualification_ladder)
            {
                produced += row.produced;
                occupied += row.occupied;
                claimed  += row.claimed;
                if (row.claimed > 0.0f)
                {
                    ++claiming_nation_months;
                    if (row.occupied < row.claimed - 1e-6f)
                        ++throttled_nation_months;
                }
            }
            if (i == 0) first = res.report;
            last = std::move(res.report);
        }
        for (const entity_id nid : nids)
            print_nation(w, first, nid, "m1");
        for (const entity_id nid : nids)
            print_nation(w, last, nid, "end");

        double heads[3] = {}, wf = 0.0, spare = 0.0;
        for (const auto& [nid, row] : last.qualification_ladder)
        {
            for (int t = 0; t < 3; ++t) heads[t] += row.heads[t];
            wf += row.workforce;
            spare += row.spare;
        }
        std::printf("ROW seed=%u months=%d nations=%zu produced=%.3f occupied=%.3f claimed=%.3f"
                    " claiming_nm=%lld throttled_nm=%lld wf_end=%.3f spare_end=%.3f"
                    " tech_end=%.3f adv_end=%.3f exp_end=%.3f\n",
                    seed, ticks, nids.size(), produced, occupied, claimed, claiming_nation_months,
                    throttled_nation_months, wf, spare, heads[0], heads[1], heads[2]);
        std::fflush(stdout);
    }
    return 0;
}
