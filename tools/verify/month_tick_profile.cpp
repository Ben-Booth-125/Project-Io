// month_tick_profile - what one live month costs, by lap, by phase and by function.
//
// Steps play as the app does: the days of the month one at a time (advance_quarter_to, the
// app's day loop), then the month boundary (run_settle_tick), which the app runs whole on the
// main thread inside one frame. Prints, per block of ticks, the days' cost apart from the
// boundary's, the boundary's laps and the economy step's phases, and the slowest ticks. With
// --sample it also stops the stepping thread every millisecond or so and walks its stack, and
// prints the functions the boundary spends its time in (inclusive and self).
//
// Wall-clock is READ ONLY, for this report; it feeds nothing in the world. The digest at the
// end is the before/after check for a pure performance change.
//
// Build:  bash tools/verify/build_lua_harness.sh month_tick_profile   (names need a PDB:
//         set CL="/Zi" and LINK="/DEBUG /OPT:REF" for the build)
// Run:    build_gen/verify/month_tick_profile.exe [--seed N] [--nations N] [--majors N]
//                                                 [--ticks N] [--block N] [--sample]
#include "scripting/lua_state.hpp"
#include "harness_params.hpp"
#include "world_digest.hpp"
#include "world/campaign_settle.hpp"
#include "world/economy_system.hpp"
#include "world/finish_campaign_world.hpp"
#include "world/orbital_system.hpp"
#include "world/spawn_seat.hpp"
#include "world/world.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")

namespace {

using clk = std::chrono::steady_clock;
double ms_of(clk::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }

constexpr int k_depth = 48;
struct stack_sample { int n = 0; std::array<DWORD64, k_depth> pc{}; };

std::atomic<bool> g_on{false}, g_quit{false};
std::vector<stack_sample> g_samples; // reserved up front: no allocation while the target is stopped

void sampler(HANDLE target)
{
    while (!g_quit.load())
    {
        Sleep(1);
        if (!g_on.load() || g_samples.size() == g_samples.capacity()) continue;
        stack_sample s;
        if (SuspendThread(target) == static_cast<DWORD>(-1)) continue;
        CONTEXT c{};
        c.ContextFlags = CONTEXT_FULL;
        if (GetThreadContext(target, &c))
            while (s.n < k_depth && c.Rip != 0)
            {
                s.pc[static_cast<std::size_t>(s.n++)] = c.Rip;
                DWORD64 base = 0;
                PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &base, nullptr);
                if (f == nullptr)
                {
                    if (s.n > 1) break;
                    c.Rip = *reinterpret_cast<DWORD64*>(c.Rsp); // a leaf
                    c.Rsp += 8;
                    continue;
                }
                void* hd = nullptr; DWORD64 ef = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &hd, &ef, nullptr);
            }
        ResumeThread(target);
        if (s.n > 0) g_samples.push_back(s);
    }
}

std::string name_of(DWORD64 pc)
{
    alignas(SYMBOL_INFO) char buf[sizeof(SYMBOL_INFO) + 512] = {};
    auto* si = reinterpret_cast<SYMBOL_INFO*>(buf);
    si->SizeOfStruct = sizeof(SYMBOL_INFO);
    si->MaxNameLen = 500;
    DWORD64 off = 0;
    return SymFromAddr(GetCurrentProcess(), pc, &off, si) ? std::string(si->Name) : std::string("?");
}

std::string line_of(DWORD64 pc)
{
    IMAGEHLP_LINE64 l{};
    l.SizeOfStruct = sizeof l;
    DWORD d = 0;
    if (!SymGetLineFromAddr64(GetCurrentProcess(), pc, &d, &l)) return "?";
    std::string f = l.FileName;
    const auto p = f.find_last_of("\\/");
    return f.substr(p == std::string::npos ? 0 : p + 1) + ":" + std::to_string(l.LineNumber);
}

void print_top(const char* title, const std::map<std::string, int>& m, std::size_t total, int rows)
{
    std::vector<std::pair<int, std::string>> v;
    for (const auto& [k, n] : m) v.push_back({n, k});
    std::sort(v.rbegin(), v.rend());
    std::printf("\n%s (%zu samples)\n", title, total);
    for (int i = 0; i < rows && i < static_cast<int>(v.size()); ++i)
        std::printf("  %5.1f%%  %s\n", 100.0 * v[i].first / static_cast<double>(total), v[i].second.substr(0, 150).c_str());
}

} // namespace

int main(int argc, char** argv)
{
    std::uint32_t seed = 0;
    int ticks = 60, block = 12, nations = 0, majors = 0;
    bool sample = false, sample_days = false;
    for (int i = 1; i < argc; ++i)
    {
        const auto num = [&] { return i + 1 < argc ? std::strtoul(argv[++i], nullptr, 0) : 0ul; };
        if (!std::strcmp(argv[i], "--seed")) seed = num();
        else if (!std::strcmp(argv[i], "--ticks")) ticks = static_cast<int>(num());
        else if (!std::strcmp(argv[i], "--block")) block = std::max(1, static_cast<int>(num()));
        else if (!std::strcmp(argv[i], "--nations")) nations = static_cast<int>(num());
        else if (!std::strcmp(argv[i], "--majors")) majors = static_cast<int>(num());
        else if (!std::strcmp(argv[i], "--sample")) sample = true;
        else if (!std::strcmp(argv[i], "--sample-days")) sample = sample_days = true; // the days, not the month end
    }

    // THE APP'S START, as run_spectate_headless (main.cpp) builds it.
    lua_state lua;
    lua.load("scripts/world_gen.lua");
    world_gen_config cfg{};
    cfg.load_from_lua(lua);
    works_registry works;
    lua.load("scripts/works.lua");
    works.load_from_lua(lua);
    lua.load("scripts/recipes.lua");
    lua.load("scripts/economy.lua");
    recipe_registry reg;
    reg.load_from_lua(lua);
    world_params params{};
    params.seed = seed;
    params.nation_total_target = nations;
    params.major_target = majors;
    const auto g0 = clk::now();
    generation_report rep;
    auto wp = std::make_unique<world>(make_hard_coded_world(params, &rep, cfg, nullptr, &works));
    world& w = *wp;
    const finish_campaign_result fin = finish_campaign_world(w, rep, reg, params, cfg, nullptr);
    seat_player_corporation(w, params.seed, fin.search.winner_score);
    const int first = w.current_econ_tick + 1;
    std::printf("\nmonth_tick_profile seed=%08X built in %.0f s: tiles %zu nations %zu buildings %zu markets %zu units %zu\n",
                seed, ms_of(clk::now() - g0) / 1000.0, w.tiles.size(), w.nations.size(), w.buildings.size(),
                w.markets.size(), w.units.size());

    std::thread smp;
    if (sample)
    {
        g_samples.reserve(200000);
        HANDLE h = nullptr;
        DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &h, 0, FALSE, DUPLICATE_SAME_ACCESS);
        smp = std::thread(sampler, h);
    }

    constexpr int L = k_campaign_settle_lap_count, P = k_economy_step_phase_count;
    std::array<double, L> lap{};
    std::array<double, P> ph{};
    double days_ms = 0, day_max = 0, tick_ms = 0;
    std::vector<double> all, in_block;
    const auto flush = [&](int upto) {
        const double n = static_cast<double>(in_block.size());
        if (n == 0) return;
        std::sort(in_block.begin(), in_block.end());
        std::printf("\nmonths ..%d  BOUNDARY mean %.0f median %.0f max %.0f ms | days: %.1f ms/month, worst day %.1f ms"
                    " | buildings %zu units %zu convoys %zu\n",
                    upto, tick_ms / n, in_block[in_block.size() / 2], in_block.back(), days_ms / n, day_max,
                    w.buildings.size(), w.units.size(), w.convoys.size());
        std::printf("  laps:  ");
        for (int i = 0; i < L; ++i) std::printf(" [%s %.1f]", k_campaign_settle_lap_names[i], lap[i] / n);
        std::printf("\n  phases:");
        for (int i = 0; i < P; ++i) std::printf(" [%s %.1f]", k_economy_step_phase_names[i], ph[i] / n);
        std::printf("\n");
        std::fflush(stdout);
        lap.fill(0); ph.fill(0); days_ms = day_max = tick_ms = 0; in_block.clear();
    };

    const int dpm = k_construction_quarter_days;
    for (int k = 0; k < ticks; ++k)
    {
        const int step = first + k;
        g_on = sample_days;
        for (int d = 1; d <= dpm; ++d)
        {
            advance_orbits(w, 1.0);
            w.current_day_tick = k * dpm + d;
            const auto t0 = clk::now();
            advance_quarter_to(w, reg, d, military_quarter_day_base(step));
            const double v = ms_of(clk::now() - t0);
            days_ms += v; day_max = std::max(day_max, v);
        }
        g_on = false;
        std::array<clk::time_point, L + 1> lc{};
        settle_tick_hooks hooks;
        hooks.lap_clock = &lc;
        economy_step_phase_clock pc;
        economy_step_phase_clock_sink() = &pc;
        g_on = !sample_days;
        const auto t0 = clk::now();
        run_settle_tick(w, reg, step, (k + 1) * dpm, /*spectating=*/false, &hooks);
        const double v = ms_of(clk::now() - t0);
        g_on = false;
        economy_step_phase_clock_sink() = nullptr;
        tick_ms += v; in_block.push_back(v); all.push_back(v);
        for (int i = 0; i < L; ++i) lap[i] += ms_of(lc[i + 1] - lc[i]);
        for (int i = 0; i < P; ++i) ph[i] += ms_of(pc.stamps[i + 1] - pc.stamps[i]);
        if ((k + 1) % block == 0) flush(k + 1);
    }
    flush(ticks);
    std::printf("\nper-tick ms:");
    for (const double v : all) std::printf(" %.0f", v);
    std::printf("\ndigest after %d months: %016llx\n", ticks, static_cast<unsigned long long>(world_state_digest(w)));

    if (sample)
    {
        g_quit = true;
        smp.join();
        SymSetOptions(SYMOPT_UNDNAME | SYMOPT_LOAD_LINES);
        SymInitialize(GetCurrentProcess(), nullptr, TRUE);
        std::map<DWORD64, std::string> names;
        const auto nm = [&](DWORD64 a) -> const std::string& {
            auto it = names.find(a);
            return it != names.end() ? it->second : names.emplace(a, name_of(a)).first->second;
        };
        std::map<std::string, int> incl, self, lines, edges;
        for (const stack_sample& s : g_samples)
        {
            std::set<std::string> seen, seen_l, seen_e;
            for (int i = 0; i < s.n; ++i)
            {
                const DWORD64 a = s.pc[i] - (i ? 1 : 0); // a return address names the call before it
                const std::string& f = nm(a);
                if (i == 0) ++self[f];
                if (seen.insert(f).second) ++incl[f];
                const std::string l = f + "  @ " + line_of(a);
                if (seen_l.insert(l).second) ++lines[l];
            }
        }
        print_top("INCLUSIVE by function", incl, g_samples.size(), 70);
        print_top("SELF by function", self, g_samples.size(), 40);
        print_top("INCLUSIVE by source line", lines, g_samples.size(), 110);
    }
    return 0;
}
