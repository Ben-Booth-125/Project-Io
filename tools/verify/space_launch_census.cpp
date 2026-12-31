// space_launch_census.cpp - BL-1637 (launch boost). A MEASUREMENT, not a gate: on a generated
// campaign world (the app's start, its settle, the seat, then live months as the app steps
// them), when do the RIVALS launch, and what do their pads hold?
//
// Per seed it prints, every five years and at the end: staffed Launchpads (rival / player),
// pads that have banked a home-orbit satellite's boost (75), the mean boost a staffed pad
// holds, pads at their cap, and the rival launches so far (assets a rival nation owns, by
// class). Then the year of the first rival launch and the launches by 2000 and by the last
// year. BL-1630 / BL-1637's done-line ("a spectated run shows rival launches before 2000,
// without pooling markets") is READ off this, never asserted: the bound depends on trade,
// and a world may legitimately launch late.
//
// BL-1927: beside it, the ROCKET LADDER - how many rivals hold a pad, a rocket, a Rocket Works
// and a base, and what the pure picks say stops the rest (lines tagged [rockets]).
//
// The one invariant asserted: --replay runs a seed twice and the state hashes match.
//
// --stage-space: a STAGED reading, not the shipped game. At the handover every rival nation
// is handed each Digitisation node that carries a near-space key (Rocketry, the satellite
// roles, astronaut training, the modules) with its requirement chain, one side of each
// pick-one pair. It answers what boost does once rivals reach space, where the shipped
// research pace may not reach Rocketry inside the run at all.
//
// --stage-bases: staged further (BL-1927), with the two Early Space keys a base takes
// (prospecting, base founding) as well: how far rivals settle once they can.
//
// The calendar: tick 0 is January of the epoch year (1960), a tick is a month (BL-1642).
//
//   build_gen/verify/space_launch_census.exe [--seeds a,b,c] [--year Y] [--replay] [--stage-space] [--stage-bases] [--startups]
//
// Build: cmd //c tools\verify\build_lua_harness.bat space_launch_census. Run from the repo root.

#include "harness_params.hpp"
#include "scripting/lua_state.hpp"
#include "world/campaign_settle.hpp"
#include "world/corp_ai.hpp"
#include "world/resource_names.hpp"
#include "world/digitisation_tree_data.hpp"
#include "world/early_space_tree_data.hpp"
#include "world/market_clearing.hpp"
#include "world/nation_ai.hpp" // BL-1927: the far-space pick, previewed
#include "world/nation_tech.hpp"
#include "world/offworld_base.hpp"
#include "world/rocket_flights.hpp" // BL-1929: the supply line of a base
#include "world/rocket_trade.hpp"
#include "world/space_tech_keys.hpp"
#include "world/orbital_system.hpp"
#include "world/space_assets.hpp"
#include "world/spawn_seat.hpp"
#include "world/survey_system.hpp"
#include "world/world.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace {

constexpr int k_epoch_year = 1960;

int year_of(int tick) { return k_epoch_year + tick / k_econ_ticks_per_year; }

struct pad_read
{
    int staffed_rival = 0, staffed_player = 0, banked_one = 0, full = 0;
    int rocketry = 0, building = 0; ///< nations holding Rocketry; pads still under construction
    int most_nodes = 0;             ///< Digitisation nodes the leading nation holds
    int no_market = 0;              ///< staffed pads whose tile resolves to no market
    int sc_stocked = 0, pr_stocked = 0;   ///< staffed pads whose market holds the good
    int sc_admitted = 0, pr_admitted = 0; ///< ... at a price under the fair-price ceiling
    double sc_units = 0.0, pr_units = 0.0; ///< summed over those pads' markets (a shared market counts each time)
    double boost_sum = 0.0;
};

pad_read read_pads(const world& w, const space_asset_params& sp, float res_mult, entity_id player)
{
    pad_read r;
    for (const auto& [nid, n] : w.nations)
    {
        if (nation_has_mechanic(w, nid, space_keys::dispatch))
            ++r.rocketry;
        const auto tit = w.nation_tech.find(nid);
        if (tit != w.nation_tech.end())
            r.most_nodes = std::max(r.most_nodes, static_cast<int>(tit->second.held.count()));
        for (const entity_id bid : n.state_assets)
        {
            const auto bit = w.buildings.find(bid);
            if (bit == w.buildings.end())
                continue;
            const building_component& b = bit->second;
            if (b.type == building_type::launchpad && b.ticks_remaining > 0 && !b.decommissioned)
                ++r.building;
            if (b.type != building_type::launchpad || b.ticks_remaining > 0 || b.decommissioned
                || !(b.workforce_assigned > 0.0f))
                continue;
            (nid == player ? r.staffed_player : r.staffed_rival) += 1;
            {
                constexpr std::size_t SC = static_cast<std::size_t>(resource_type::spacecraft_components);
                constexpr std::size_t PR = static_cast<std::size_t>(resource_type::propellant);
                const auto mit = w.markets.find(market_for_tile(w, b.tile));
                if (mit == w.markets.end())
                    ++r.no_market;
                else
                {
                    const market_component& m = mit->second;
                    r.sc_units += m.inventory[SC];
                    r.pr_units += m.inventory[PR];
                    r.sc_stocked += m.inventory[SC] > 0.0f ? 1 : 0;
                    r.pr_stocked += m.inventory[PR] > 0.0f ? 1 : 0;
                    r.sc_admitted += shelf_admits(m, SC, res_mult, true) ? 1 : 0;
                    r.pr_admitted += shelf_admits(m, PR, res_mult, true) ? 1 : 0;
                }
            }
            r.boost_sum += b.boost;
            if (b.boost >= 75.0f)
                ++r.banked_one;
            if (b.boost >= sp.boost_cap)
                ++r.full;
        }
    }
    return r;
}

/// BL-1927: how far each rival is along the rocket ladder - Rocketry, a pad, a whole rocket on
/// it, a Rocket Works, the base key, a base - and, read off the pure picks, what stops the
/// rest now. A census, not a target.
void print_rocket_census(world& w, const recipe_registry& reg, std::uint32_t seed, int year, int tick)
{
    std::vector<entity_id> ids;
    for (const auto& [nid, n] : w.nations)
        if (!n.ended && !is_seated(w, nid))
            ids.push_back(nid);
    std::sort(ids.begin(), ids.end());
    int rocketry = 0, pad = 0, running = 0, rocket = 0, works = 0, works_up = 0, works_run = 0, key = 0,
        base = 0, flying = 0, rover = 0, survey = 0, one_way = 0;
    std::map<int, int> far, ground, method, lander, launch;
    for (const entity_id n : ids)
    {
        if (!nation_has_mechanic(w, n, space_keys::dispatch))
            continue;
        ++rocketry;
        key        += nation_has_mechanic(w, n, space_keys::base_founding) ? 1 : 0;
        bool p = false, r = false, k = false, wk = false, wu = false, wr = false;
        for (const entity_id bid : w.nations.at(n).state_assets)
        {
            const auto bit = w.buildings.find(bid);
            if (bit == w.buildings.end())
                continue;
            const building_component& b = bit->second;
            if (b.type == building_type::launchpad)
            {
                p = true;
                r = r || rocket_pad_running(b);
                k = k || b.rockets >= 1.0f;
                ++method[b.boost_method];
                one_way += b.one_way_arrivals ? 1 : 0;
            }
            const recipe* rc = b.type == building_type::processing_facility ? reg.get_recipe(b.recipe) : nullptr;
            if (rc != nullptr && rc->outputs[static_cast<std::size_t>(resource_type::rockets)] > 0.0f)
            {
                wk = true;
                wu = wu || b.ticks_remaining <= 0;
                wr = wr || (b.ticks_remaining <= 0 && !b.decommissioned && !b.state_idle && b.workforce_assigned > 0.0f);
            }
        }
        pad += p; running += r; rocket += k; works += wk; works_up += wu; works_run += wr;
        base   += offworld_base_count(w, n) > 0 ? 1 : 0;
        flying += landers_in_flight(w, n);
        const far_space_pick fp = choose_far_space_action(w, reg, n, reg.nation_ai());
        ++far[fp.action != far_space_action::none ? -static_cast<int>(fp.action) : static_cast<int>(fp.block)];
        if (fp.block == far_space_block::lander_refused) ++lander[static_cast<int>(fp.lander)];
        if (fp.block == far_space_block::launch_refused) ++launch[static_cast<int>(fp.launch)];
        const space_ground_pick gp = score_nation_space_ground(w, reg, n, tick, /*apply=*/false);
        ++ground[static_cast<int>(gp.type) * 100 + static_cast<int>(gp.block)];
    }
    for (const auto& [id, a] : w.space_assets)
        if (a.state != space_asset_state::lost && !is_seated(w, a.owner))
        {
            rover  += a.cls == space_asset_class::rover ? 1 : 0;
            survey += a.cls == space_asset_class::satellite ? 1 : 0;
        }
    double shelf = 0.0;
    for (const auto& [mid, m] : w.markets)
        shelf += m.inventory[static_cast<std::size_t>(resource_type::rockets)];
    std::printf("  [rockets] seed %u %d: %zu rivals; Rocketry %d; pad %d (running %d); a whole rocket on it %d; "
                "works %d (standing %d, running %d); base key %d; base %d (Landers in flight %d)\n",
                seed, year, ids.size(), rocketry, pad, running, rocket, works, works_up, works_run, key, base, flying);
    std::printf("  [rockets]   satellites %d, rovers %d, flights ever %u, rockets on shelves %.1f, one-way pads %d; pads by method:",
                survey, rover, w.next_rocket_id - 1, shelf, one_way);
    for (const auto& [m, c] : method) std::printf(" [%d]=%d", m, c);
    std::printf("\n  [rockets]   far pick now (block, or -action):");
    for (const auto& [b, c] : far) std::printf(" [%d]=%d", b, c);
    std::printf("; Lander refused:");
    for (const auto& [b, c] : lander) std::printf(" [%d]=%d", b, c);
    std::printf("; launch refused:");
    for (const auto& [b, c] : launch) std::printf(" [%d]=%d", b, c);
    std::printf("; ground pick now (type*100+block):");
    for (const auto& [b, c] : ground) std::printf(" [%d]=%d", b, c);
    std::printf("\n");
    std::fflush(stdout);
}

/// BL-1929: every off-world base, year by year - its people, its months unfed, what its shelf
/// holds of life support, and the supply line behind it. A census, not a target.
void print_base_trace(const world& w, const recipe_registry& reg, int year)
{
    constexpr std::size_t WA = static_cast<std::size_t>(resource_type::water);
    constexpr std::size_t FR = static_cast<std::size_t>(resource_type::food_rations);
    for (const auto& [cid, b] : w.offworld_bases)
    {
        const entity_id tile = offworld_base_tile(w, cid);
        const auto pit = w.population_centres.find(cid);
        if (tile == null_entity || pit == w.population_centres.end())
            continue;
        const entity_id n    = w.tile_to_nation.count(tile) != 0 ? w.tile_to_nation.at(tile) : null_entity;
        const entity_id body = w.tiles.at(tile).body;
        const auto far = w.markets.find(market_for_tile(w, tile));
        entity_id from = null_entity, to = null_entity;
        if (w.nations.count(n) != 0)
            for (const entity_id pad : launch_pads_of(w, n))
                (rocket_pad_body(w, n, pad) == body ? to : from) = pad;
        int orders = 0, flights = 0;
        for (const auto& [id, o] : w.rocket_orders) orders  += o.nation == n ? 1 : 0;
        for (const auto& [id, f] : w.rocket_flights) flights += f.nation == n && f.to_body == body ? 1 : 0;
        std::printf("  [base] %d: nation %u body %u founded %d: %d thousand, unfed %d, razed %d; shelf water %.1f rations %.1f; "
                    "far pad running %d; orders %d, flights %d", year, n, body, b.founded_tick, pit->second.population,
                    b.unfed_quarters, pit->second.razed ? 1 : 0,
                    far != w.markets.end() ? far->second.inventory[WA] : -1.0f,
                    far != w.markets.end() ? far->second.inventory[FR] : -1.0f, to != null_entity ? 1 : 0, orders, flights);
        if (from != null_entity && to != null_entity)
        {
            const rocket_trip_quote q = quote_rocket_trip(w, reg, n, from, to);
            const auto home = w.markets.find(q.from_market);
            std::printf("; home pad: rockets %.2f, boost %.0f, shelf water %.0f rations %.0f; trip now: block %d, %.1f of %.1f dv",
                        w.buildings.at(from).rockets, q.boost_held,
                        home != w.markets.end() ? home->second.inventory[WA] : -1.0f,
                        home != w.markets.end() ? home->second.inventory[FR] : -1.0f,
                        static_cast<int>(q.block), q.dv_out + q.dv_back, q.range);
        }
        std::printf("\n");
    }
    std::fflush(stdout);
}

struct seed_result
{
    std::uint32_t seed = 0;
    int first_rival_launch_year = 0;
    int by_2000 = 0, by_end = 0;
    std::uint64_t hash = 0;
};

/// Hold @p n and, for each requirement group, its first member not excluded by a held
/// sibling - recursively.
void hold_with_chain(nation_tech_state& t, int n)
{
    if (n < 0 || t.held.test(static_cast<std::size_t>(n)))
        return;
    const io::dg::node& nd = io::dg::nodes[static_cast<std::size_t>(n)];
    if (nd.excludes >= 0 && t.held.test(static_cast<std::size_t>(nd.excludes)))
        return; // the pair's other side is held
    t.held.set(static_cast<std::size_t>(n));
    for (int g = 0; g < nd.group_count; ++g)
    {
        bool met = false;
        for (const std::int16_t m : nd.groups[static_cast<std::size_t>(g)])
            met = met || (m >= 0 && t.held.test(static_cast<std::size_t>(m)));
        for (const std::int16_t m : nd.groups[static_cast<std::size_t>(g)])
            if (!met && m >= 0)
            {
                hold_with_chain(t, m);
                met = t.held.test(static_cast<std::size_t>(m));
            }
    }
}

seed_result run_seed(std::uint32_t seed, int last_year, bool quiet, bool stage_space, bool stage_bases)
{
    seed_result res;
    res.seed = seed;
    lua_state lua;
    world_params wp;
    wp.seed = seed;
    auto start = std::make_unique<app_start_world>();
    build_app_start_world(lua, wp, *start);
    world& w = start->w;
    const recipe_registry& reg = start->reg;
    const space_asset_params& sp = reg.space_assets();

    for (int step = 0; step < k_campaign_settle_ticks; ++step)
        (void)run_settle_tick(w, reg, step, /*day_tick=*/0, /*spectating=*/true);
    clear_research_at_handover(w);
    nation_build_tally_log().clear(); // NR-1229: count the play window only
    proc_trace_armed() = true; // NR-1229: the processor walk, by product
    seat_player_corporation(w, seed, start->land.search.winner_score);
    const entity_id player = player_nation(w);
    if (stage_space)
        for (const auto& [nid, n] : w.nations)
        {
            if (nid == player)
                continue;
            nation_tech_state& t = w.nation_tech[nid];
            for (int i = 0; i < io::dg::node_count; ++i)
                for (const std::string_view k : space_keys::near_space)
                    if (node_has_mechanic(i, k))
                        hold_with_chain(t, i);
            if (stage_bases)
                for (const io::es::effect& e : io::es::effects)
                    if (e.kind == io::es::effect_kind::mechanic
                        && (space_keys::base_founding == e.target || space_keys::prospecting == e.target))
                        t.es_held.set(static_cast<std::size_t>(e.node));
        }

    std::set<entity_id> seen;
    for (const auto& [aid, a] : w.space_assets)
        seen.insert(aid);
    std::map<int, int> by_class;
    int rival_launches = 0;
    // BL-1980: how long each rival has held its plants back for a Launchpad without a break.
    // A save ends when the money is there and the pad goes up at the next evaluation, so an
    // ended run is judged two months on.
    std::map<entity_id, int> saving;
    std::vector<std::array<int, 3>> ended; // nation, length, month it ended
    int save_runs = 0, save_pad = 0, save_quit = 0, save_long = 0, save_long_pad = 0, save_most = 0;
    const int last_tick = (last_year - k_epoch_year + 1) * k_econ_ticks_per_year - 1;
    for (int step = k_campaign_settle_ticks, k = 1; step <= last_tick; ++step, ++k)
    {
        advance_orbits(w, static_cast<double>(k_econ_tick_days));
        w.current_day_tick = k * k_econ_tick_days;
        (void)run_settle_tick(w, reg, step, k * k_econ_tick_days, /*spectating=*/false);
        {
            const corp_ai_params ap;
            std::vector<entity_id> rivals;
            for (const auto& [nid, n] : w.nations)
                if (nid != player && !n.ended)
                    rivals.push_back(nid);
            for (const entity_id nid : rivals)
            {
                const space_ground_pick k = score_nation_space_ground(w, reg, nid, step, /*apply=*/false);
                if (launchpad_saving(w, nid, k, ap) > 0.0f)
                {
                    const int run = ++saving[nid];
                    if (run == 1) ++save_runs;
                    if (run == ap.launchpad_saving_months + 1) ++save_long;
                    save_most = std::max(save_most, run);
                }
                else if (const auto it = saving.find(nid); it != saving.end())
                {
                    ended.push_back({static_cast<int>(nid), it->second, step});
                    saving.erase(it);
                }
            }
            for (std::size_t i = 0; i < ended.size();)
            {
                if (step < ended[i][2] + 2)
                {
                    ++i;
                    continue;
                }
                bool pad = false;
                if (const auto nit = w.nations.find(static_cast<entity_id>(ended[i][0])); nit != w.nations.end())
                    for (const entity_id b : nit->second.state_assets)
                        if (const auto bi = w.buildings.find(b); bi != w.buildings.end() && bi->second.type == building_type::launchpad)
                            pad = true;
                ++(pad ? save_pad : save_quit);
                if (pad && ended[i][1] > ap.launchpad_saving_months)
                    ++save_long_pad;
                ended.erase(ended.begin() + static_cast<std::ptrdiff_t>(i));
            }
        }
        for (const auto& [aid, a] : w.space_assets)
        {
            if (!seen.insert(aid).second || a.owner == player)
                continue;
            ++rival_launches;
            ++by_class[static_cast<int>(a.cls)];
            if (res.first_rival_launch_year == 0)
                res.first_rival_launch_year = year_of(step);
            if (year_of(step) < 2000)
                ++res.by_2000;
        }
        const bool year_end = (step + 1) % k_econ_ticks_per_year == 0;
        if (!quiet && year_end)
            print_base_trace(w, reg, year_of(step));
        if (!quiet && year_end && (year_of(step) % 5 == 0 || step == last_tick))
        {
            print_rocket_census(w, reg, seed, year_of(step), step);
            const pad_read pr = read_pads(w, sp, reg.price_band().reservation_mult, player);
            const int staffed = pr.staffed_rival + pr.staffed_player;
            std::printf("  seed %u %d: most nodes %d; Rocketry %d nations; pads building %d; staffed pads rival %d player %d; "
                        "banked >= 75: %d; at cap: %d; mean boost %.0f; rival launches %d\n",
                        seed, year_of(step), pr.most_nodes, pr.rocketry, pr.building, pr.staffed_rival, pr.staffed_player,
                        pr.banked_one, pr.full,
                        staffed > 0 ? pr.boost_sum / staffed : 0.0, rival_launches);
            std::printf("      pad markets: none %d; components stocked %d (%.0f units) admitted %d; "
                        "propellant stocked %d (%.0f units) admitted %d\n",
                        pr.no_market, pr.sc_stocked, pr.sc_units, pr.sc_admitted,
                        pr.pr_stocked, pr.pr_units, pr.pr_admitted);
            std::printf("      saving for a pad: %zu now, %d runs, %d ended in a pad, %d ended without; "
                        "%d ran past the limit (%d of them ended in a pad), longest %d months\n",
                        saving.size(), save_runs, save_pad, save_quit, save_long, save_long_pad, save_most);
            // The five Digitisation deeds (nation_deeds.hpp): how many rivals have met each by now, and how
            // many of the five a rival has met. Four open the next age.
            {
                int met[5] = {}, by_count[6] = {};
                const char* const quest[5] = {"DG-PR-EX-Q", "DG-PR-PC-Q", "DG-PR-EN-Q", "DG-NE-MK-Q2", "DG-ST-FO-Q"};
                for (const auto& [nid, n] : w.nations)
                {
                    if (nid == player || n.ended)
                        continue;
                    int have = 0;
                    for (int q = 0; q < 5; ++q)
                        if (deed_met(w, nid, io::dg::find_node(quest[q])))
                        {
                            ++met[q];
                            ++have;
                        }
                    ++by_count[have];
                }
                std::printf("      deeds met: mines %d, chips %d, propellant %d, rocket %d, readiness %d; rivals by deeds met: "
                            "0:%d 1:%d 2:%d 3:%d 4:%d 5:%d\n", met[0], met[1], met[2], met[3], met[4], by_count[0],
                            by_count[1], by_count[2], by_count[3], by_count[4], by_count[5]);
            }
            // Who wants computers: the posted demand and any unposted bid, by market, beside the nations
            // holding the Internet (the key that opens the household buyer).
            {
                const std::size_t C = static_cast<std::size_t>(resource_type::computers);
                int posted = 0, bid = 0, net = 0;
                float total = 0.0f, most = 0.0f;
                for (const auto& [mid, m] : w.markets)
                {
                    if (m.demand[C] > 0.0f) ++posted;
                    if (composite_bid(m, C, w.current_econ_tick, 12) > 0.0f) ++bid;
                    total += m.demand[C];
                    most = std::max(most, m.demand[C]);
                }
                for (const auto& [nid, n] : w.nations)
                    if (!n.ended && nation_has_mechanic(w, nid, "internet")) ++net;
                std::printf("      computers wanted: %d of %zu markets post demand (total %.2f, most %.2f), %d hold any bid; "
                            "nations with the Internet %d\n", posted, w.markets.size(), total, most, bid, net);
            }
            // The chain beneath a launch (NR-1229): for each good, the plants whose recipe
            // makes it (built / standing / staffed and not idled), the world's spare (listed
            // supply over demand, summed over the markets where it is positive), and the
            // scorer's walk over methods making it since the handover, summed over every
            // nation (corp_ai.cpp's armed trace; cumulative).
            {
                const resource_type chain[] = {resource_type::spacecraft_components, resource_type::alloys,
                                               resource_type::machinery, resource_type::computers,
                                               resource_type::steel, resource_type::ree_alloy,
                                               resource_type::refined_copper,
                                               resource_type::silicon, resource_type::refined_fuel,
                                               resource_type::propellant};
                for (const resource_type g : chain)
                {
                    const std::size_t G = static_cast<std::size_t>(g);
                    int plants = 0, standing = 0, staffed_p = 0, spare_markets = 0;
                    double spare = 0.0, shelf = 0.0;
                    for (const auto& [bid, b] : w.buildings)
                    {
                        if (b.type != building_type::processing_facility || b.decommissioned)
                            continue;
                        const recipe* rc = reg.get_recipe(b.recipe);
                        if (rc == nullptr || !(rc->outputs[G] > 0.0f))
                            continue;
                        ++plants;
                        if (b.ticks_remaining > 0)
                            continue;
                        ++standing;
                        if (b.workforce_assigned > 0.0f && !b.state_idle)
                            ++staffed_p;
                    }
                    for (const auto& [mid, m] : w.markets)
                    {
                        shelf += m.inventory[G];
                        const double sp = static_cast<double>(m.supply[G]) - std::max(0.0f, m.demand[G]);
                        if (sp > 0.0)
                        {
                            spare += sp;
                            ++spare_markets;
                        }
                    }
                    nation_build_tally::proc_trace t{};
                    std::map<int, int> shorts;
                    for (const auto& [nid, bt] : nation_build_tally_log())
                    {
                        const auto it = bt.by_product.find(static_cast<int>(g));
                        if (it == bt.by_product.end())
                            continue;
                        const auto& q = it->second;
                        t.visit += q.visit; t.locked += q.locked; t.air += q.air; t.stacked += q.stacked;
                        t.supply += q.supply; t.ceiling += q.ceiling; t.arrive += q.arrive; t.nodata += q.nodata;
                        t.veto += q.veto; t.best += q.best; t.placement += q.placement; t.net += q.net;
                        t.materials += q.materials; t.cand += q.cand;
                        for (const auto& [r, n] : q.shorts)
                            shorts[r] += n;
                    }
                    std::printf("      %-21s plants %d (%d standing, %d staffed); shelves %.0f; spare %.1f on %d market(s)\n",
                                resource_names::name_of(g).c_str(), plants, standing, staffed_p, shelf, spare, spare_markets);
                    std::printf("        walk: visits %d locked %d air %d stacked %d | supply %d ceiling %d arrive %d"
                                " | nodata %d veto %d best %d | placement %d net %d materials %d cand %d | short:",
                                t.visit, t.locked, t.air, t.stacked, t.supply, t.ceiling, t.arrive,
                                t.nodata, t.veto, t.best, t.placement, t.net, t.materials, t.cand);
                    for (const auto& [r, n] : shorts)
                        std::printf(" %s %d", resource_names::name_of(static_cast<resource_type>(r)).c_str(), n);
                    std::printf("\n");
                }
            }
        }
    }
    res.by_end = rival_launches;
    res.hash = w.state_hash(0);
    if (!quiet)
    {
        std::printf("  seed %u: first rival launch %d; by 2000 %d; by %d %d; by class",
                    seed, res.first_rival_launch_year, res.by_2000, last_year, res.by_end);
        for (const auto& [c, n] : by_class)
            std::printf(" [%d]=%d", c, n);
        std::printf("\n");
    }
    return res;
}

} // namespace

int main(int argc, char** argv)
{
    std::vector<std::uint32_t> seeds{0};
    int last_year = 2015;
    bool replay = false, stage_space = false, stage_bases = false;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--seeds") == 0 && i + 1 < argc)
        {
            seeds.clear();
            std::string s = argv[++i];
            std::size_t p = 0;
            while (p <= s.size())
            {
                const std::size_t q = s.find(',', p);
                seeds.push_back(static_cast<std::uint32_t>(std::strtoul(s.substr(p, q - p).c_str(), nullptr, 10)));
                if (q == std::string::npos)
                    break;
                p = q + 1;
            }
        }
        else if (std::strcmp(argv[i], "--year") == 0 && i + 1 < argc)
            last_year = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--replay") == 0)
            replay = true;
        else if (std::strcmp(argv[i], "--stage-space") == 0)
            stage_space = true;
        else if (std::strcmp(argv[i], "--stage-bases") == 0)
            stage_space = stage_bases = true;
        else if (std::strcmp(argv[i], "--startups") == 0)
            industry_startup_enabled() = true; // Ben, 2026-11-16: the startup switch, measured
    }
    int fails = 0;
    for (const std::uint32_t seed : seeds)
    {
        const seed_result a = run_seed(seed, last_year, false, stage_space, stage_bases);
        if (replay)
        {
            const seed_result b = run_seed(seed, last_year, true, stage_space, stage_bases);
            const bool same = a.hash == b.hash && a.by_end == b.by_end;
            std::printf("  %s  seed %u: replay matches (hash %016llx)\n", same ? "PASS" : "FAIL", seed,
                        static_cast<unsigned long long>(a.hash));
            if (!same)
                ++fails;
        }
    }
    std::printf("space_launch_census: %s\n", fails == 0 ? "done" : "REPLAY FAILED");
    return fails == 0 ? 0 : 1;
}
