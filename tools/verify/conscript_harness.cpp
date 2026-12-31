// conscript_harness.cpp - conscription (docs/military/MILITARY.md § Conscripts; Ben, 2026-12-29)
// on the shipped start: who may call up and when, how many and from where, the men leaving the
// towns and coming home, what the SHQ gives and holds, the techs, the save and determinism.
//
//   build_gen/verify/conscript_harness.exe [--seed N]
//
// Build: bash tools/verify/build_lua_harness.sh conscript_harness. Run from the repo root.

#include "harness_params.hpp"
#include "scripting/lua_state.hpp"
#include "world/components.hpp"
#include "world/corp_ai.hpp"
#include "world/corp_command.hpp"
#include "world/economy_system.hpp"
#include "world/fronts.hpp"
#include "world/nation_tech.hpp"
#include "world/recruits.hpp"
#include "world/shq.hpp"
#include "world/unit_roster.hpp"
#include "world/war.hpp"
#include "world/world.hpp"
#include "world/world_save.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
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

corp_command_result call_up(world& w, const recipe_registry& reg, entity_id nation)
{
    corp_command c;
    c.corp = nation;
    c.verb = corp_verb::raise_conscripts;
    return apply_corp_command(w, reg, c);
}

std::string to_bytes(const world& w)
{
    std::ostringstream o(std::ios::binary);
    write_world_snapshot(w, o);
    return o.str();
}

/// @p days of the conscripts' own daily pass.
void pass_days(world& w, const recipe_registry& reg, int days)
{
    for (int d = 0; d < days; ++d) (void)run_conscripts_day(w, reg);
}

} // namespace

int main(int argc, char** argv)
{
    std::uint32_t seed = 0;
    for (int i = 1; i + 1 < argc; ++i)
        if (std::strcmp(argv[i], "--seed") == 0) seed = static_cast<std::uint32_t>(std::atoi(argv[i + 1]));
    std::printf("=== conscripts, seed %u ===\n", seed);

    lua_state lua;
    world_params p;
    p.seed = seed;
    auto start = std::make_unique<app_start_world>();
    build_app_start_world(lua, p, *start);
    world& w = start->w;
    const recipe_registry& reg = start->reg;
    w.settle_build_gate = false;
    const entity_id seat = w.player_entity;
    check(is_seated(w, seat) && shq_capital_site(w, seat) != null_entity, "A0 the world seats a nation with an SHQ");

    entity_id foe = null_entity;
    for (const auto& [nid, nc] : w.nations)
        if (nid != seat && !is_seated(w, nid) && (foe == null_entity || nid < foe)) foe = nid;
    for (const front& f : nation_fronts(w, seat)) // a land neighbour, so the war has a front
        if (!is_seated(w, f.neighbour)) { foe = f.neighbour; break; }

    const int64_t people = nation_people_heads(w, seat);
    const int     limit  = conscript_limit(w, reg, seat);
    std::printf("  seat %u: %lld people, up to %d units\n", seat, static_cast<long long>(people), limit);
    check(limit == std::min<int64_t>(30, people / 1000 * 35 / 1000), "A1 a unit for each 1000 of 3.5% of the people, at most 30");
    const uint64_t before = w.state_hash(1);
    check(call_up(w, reg, seat) == corp_command_result::rejected_state && w.state_hash(1) == before,
          "A2 a nation at peace calls up nobody, and the refusal changes nothing");

    // At war, by the real verb, for the foe's capital province.
    uint32_t goal = 0;
    if (const auto it = w.nations.find(foe); it != w.nations.end())
        goal = w.provinces.province_of(it->second.capital_tile);
    check(declare_war(w, reg.sentiment(), seat, foe, {goal}) == war_result::applied && nation_at_war(w, seat), "A4 the seat goes to war");
    {
        corp_command c;
        c.corp = seat; c.verb = corp_verb::raise_conscripts; c.order = 1001;
        const uint64_t h = w.state_hash(1);
        check(apply_corp_command(w, reg, c) == corp_command_result::rejected_invalid && w.state_hash(1) == h,
              "A3 a cap out of range is refused, and changes nothing");
        world g = w;
        for (const resource_type r : k_shq_goods) g.shqs.at(shq_capital_site(g, seat)).stock[static_cast<std::size_t>(r)] = 1.0e4f;
        c.order = 3;
        check(apply_corp_command(g, reg, c) == corp_command_result::applied && conscripts_mustering(g, seat) == 3, "A5 a cap of 3 calls up 3");
    }

    // ---- S: the SHQ holds their goods over its targets ----
    {
        world g = w;
        const entity_id site = shq_capital_site(g, seat);
        for (const shq_auto_setting& a : shq_auto_settings(g, reg, seat))
        {
            corp_command c;
            c.corp = seat; c.verb = corp_verb::set_shq_intake; c.subject = site; c.target = a.good; c.quantity = a.target; c.floor_price = a.cap;
            (void)apply_corp_command(g, reg, c);
        }
        const auto levy = conscript_reserve_goods(g, reg, seat);
        const std::size_t food = static_cast<std::size_t>(resource_type::food_rations);
        shq_component& s = g.shqs.at(site);
        s.stock[food] = s.target[food];
        g.nations.at(seat).treasury = 1.0e6f;
        g.markets.at(shq_site_market(g, site)).inventory[food] = 1.0e5f;
        economy_report r;
        (void)run_shq_intake(g, reg, r);
        std::printf("  reserve: food %.2f; bought %.2f at a full target\n", levy[food], g.shqs.at(site).intake[food]);
        check(levy[food] > 0.0f && g.shqs.at(site).intake[food] > 0.0f && g.shqs.at(site).stock[food] <= s.target[food] + levy[food] + 1e-3f,
              "S1 at its own target it still buys rations for the expected conscripts, and no more than them");
        g.shqs.at(site).limit[food] = 0.0f;
        economy_report r2;
        (void)run_shq_intake(g, reg, r2);
        check(g.shqs.at(site).intake[food] == 0.0f, "S2 a limit of 0 still buys none");
        for (const auto& [nid, nc] : g.nations)
            if (nid == foe) check(!is_seated(g, nid), "S3 a rival has no such reserve: only a seat's intake reads it");
    }

    // ---- R: the call-up ----
    std::printf("  the start's SHQ holds the goods for %d units\n", conscripts_supplied(w, reg, seat));
    world opened = w; // this start skips the settle, so take its last step: the handoff's stock
    (void)shq_handoff_floor(opened, reg);
    std::printf("  and after the handoff for %d\n", conscripts_supplied(opened, reg, seat));
    check(conscripts_supplied(opened, reg, seat) >= limit, "G1 the opening SHQ holds the goods for the whole call-up");
    for (const resource_type r : k_shq_goods) w.shqs.at(shq_capital_site(w, seat)).stock[static_cast<std::size_t>(r)] = 1.0e4f;
    const std::vector<conscript_share> plan = conscript_plan(w, reg, seat);
    std::map<entity_id, int> at;
    int planned = 0;
    bool ascending = true;
    for (std::size_t i = 0; i < plan.size(); ++i)
    {
        planned += plan[i].units;
        at[plan[i].tile] += plan[i].units;
        ascending = ascending && (i == 0 || plan[i - 1].province < plan[i].province);
    }
    std::printf("  plan: %d units over %d provinces\n", planned, static_cast<int>(plan.size()));
    check(planned == limit && ascending, "R1 the plan is the whole limit, province by province");
    std::set<entity_id> old;
    for (const auto& [uid, u] : w.units) old.insert(uid);
    const world twin = w;
    check(call_up(w, reg, seat) == corp_command_result::applied, "R2 at war the seat calls them up");
    // M: the 30 days (Ben, 2026-12-31).
    check(conscripts_serving(w, seat) == 0 && conscripts_mustering(w, seat) == planned, "M1 none stands on the day of the call-up");
    check(nation_people_heads(w, seat) == people - int64_t{planned} * 1000 && conscript_limit(w, reg, seat) == limit,
          "M2 their men have left the towns, and the limit does not move");
    check(call_up(w, reg, seat) == corp_command_result::rejected_no_recruits, "M3 those on their way count: there are no more");
    {
        world g = w;
        g.wars.clear();
        (void)run_conscripts_day(g, reg);
        const std::size_t food = static_cast<std::size_t>(resource_type::food_rations);
        const entity_id site = shq_capital_site(g, seat);
        check(conscripts_called(g, seat) == 0 && nation_people_heads(g, seat) == people
                  && std::abs(g.shqs.at(site).stock[food] - 1.0e4f) < 0.01f,
              "M4 a peace before they stand sends the men home and the goods back");
        pass_days(w, reg, 12);
        world back;
        const std::string b = to_bytes(w);
        std::istringstream in(b, std::ios::binary);
        check(read_world_snapshot(back, in) && back.state_hash(1) == w.state_hash(1) && to_bytes(back) == b
                  && conscripts_mustering(back, seat) == planned && back.conscript_musters.front().days == 18,
              "M5 a save keeps a call-up under way, 18 days left after 12");
        std::ostringstream old129(std::ios::binary);
        write_world_snapshot_pre_conscript_musters(w, old129);
        std::istringstream in129(old129.str(), std::ios::binary);
        world prior;
        check(read_world_snapshot(prior, in129) && prior.conscript_musters.empty(), "M6 the version before is still read");
        std::string bad = b;
        const int32_t zero = 0;
        std::memcpy(&bad[bad.size() - 4], &zero, 4); // the last call-up's days
        std::istringstream in0(bad, std::ios::binary);
        world refused;
        check(!read_world_snapshot(refused, in0), "M7 a call-up with no days left is refused");
    }
    pass_days(w, reg, 17);
    check(conscripts_serving(w, seat) == 0, "M8 after 29 days none stands");
    pass_days(w, reg, 1);
    check(conscripts_serving(w, seat) == planned && w.conscript_musters.empty(), "M9 on the 30th they all do");
    std::map<entity_id, int> stood;
    const unit_component* one = nullptr;
    for (const auto& [uid, u] : w.units)
        if (old.count(uid) == 0) { ++stood[u.position]; one = &u; }
    check(stood == at && conscripts_serving(w, seat) == planned, "R3 they stand at each province's town, as planned");
    check(nation_people_heads(w, seat) == people - int64_t{planned} * 1000, "R4 their men left the towns, to the head");
    check(one != nullptr && one->food_permille == 1000 && one->ammo_permille == 1000 && w.shqs.at(shq_capital_site(w, seat)).stock[static_cast<std::size_t>(resource_type::food_rations)] < 1.0e4f,
          "R5 a stocked SHQ fills them, and pays for it from its stock");
    check(call_up(w, reg, seat) == corp_command_result::rejected_no_recruits, "R6 with all of them standing there are no more");
    {
        world bare = twin;
        for (float& s : bare.shqs.at(shq_capital_site(bare, seat)).stock) s = 0.0f;
        const uint64_t h = bare.state_hash(1);
        check(call_up(bare, reg, seat) == corp_command_result::rejected_funds && bare.state_hash(1) == h,
              "R7 an empty SHQ raises none, and the refusal changes nothing");
        // Goods for 5 units and a half: 5 are raised, full, and one good short of a unit then stops them.
        const std::array<float, resource_count> per = conscript_fill_goods(bare, reg, seat);
        for (std::size_t r = 0; r < resource_count; ++r) if (per[r] > 0.0f) std::printf("  a unit takes %.2f of good %zu\n", per[r], r);
        for (std::size_t r = 0; r < resource_count; ++r) bare.shqs.at(shq_capital_site(bare, seat)).stock[r] = per[r] * 5.5f;
        bool full = call_up(bare, reg, seat) == corp_command_result::applied;
        check(call_up(bare, reg, seat) == corp_command_result::rejected_funds, "R7c and no sixth");
        pass_days(bare, reg, 30);
        full = full && conscripts_serving(bare, seat) == std::min(5, planned);
        for (const auto& [uid, u] : bare.units)
            if (old.count(uid) == 0) full = full && u.food_permille == 1000 && u.ammo_permille == 1000 && u.equipment_permille == 1000;
        check(full, "R7b goods for five and a half raise five, each fully supplied");
        world again = twin;
        (void)call_up(again, reg, seat);
        pass_days(again, reg, 30);
        check(again.state_hash(1) == w.state_hash(1), "R8 the same call-up raises the same world");
    }

    // ---- T: strength and the techs ----
    if (one != nullptr)
    {
        unit_component regular = *one;
        regular.conscript_permille = 0;
        const land_combat_stats a = unit_land_stats(*one), b = unit_land_stats(regular);
        std::printf("  conscript soft %d defence %d; rifle unit %d %d\n", a.soft, a.defence, b.soft, b.defence);
        check(a.soft < b.soft && a.defence < b.defence && unit_strength(w, *one) < unit_strength(w, regular),
              "T1 a conscript unit is weaker than a rifle unit");
        world g = w;
        for (int i = 0; i < io::dg::node_count; ++i)
            if (std::string(io::dg::nodes[static_cast<std::size_t>(i)].id).rfind("DG-ST-FO-K", 0) == 0)
                g.nation_tech[seat].held.set(static_cast<std::size_t>(i));
        (void)run_conscripts_day(g, reg);
        bool raised = true;
        for (const auto& [uid, u] : g.units)
            if (u.conscript_permille > 0) raised = raised && u.conscript_permille == 900;
        check(raised && conscript_quality_permille(w, reg, seat) == 600, "T2 the three techs raise those standing from 60% to 90%");
        check(refit_targets(w, seat, *one, campaign_roster_band_for(reg.era())).empty(), "T3 a conscript never refits");
    }

    // ---- N: a rival's own call-up (AI_OPPONENT.md § 11) ----
    {
        world g = w;
        int most = conscript_limit(g, reg, foe);
        score_nation_war(g, reg, seat, g.current_econ_tick);
        check(conscripts_serving(g, seat) == planned, "N1 the war pass never acts for the seat");
        g.nations.at(foe).treasury = 1.0e6f;
        std::printf("  rival's own SHQ holds the goods for %d units\n", conscripts_supplied(g, reg, foe));
        for (const resource_type r : k_shq_goods) g.shqs.at(shq_capital_site(g, foe)).stock[static_cast<std::size_t>(r)] = 1.0e4f;
        score_nation_war(g, reg, foe, g.current_econ_tick);
        const int rich = conscripts_called(g, foe);
        std::printf("  rival %u: up to %d, raised %d with a full treasury\n", foe, most, rich);
        check(rich > 0 && rich <= most, "N2 an outmatched rival with the money to feed them calls conscripts up");
        // Ben, 2026-12-31: they go to the fronts of the war, not evenly round the border.
        pass_days(g, reg, 30);
        // one conscript starts on the wrong front, if there is one
        entity_id quiet = null_entity;
        for (const front& f : nation_fronts(g, foe))
            if (!at_war(g, foe, f.neighbour)) { quiet = f.key; break; }
        for (auto& [uid, u] : g.units)
            if (quiet != null_entity && u.owner == foe && u.conscript_permille > 0) { u.front = quiet; break; }
        score_nation_fronts_for_harness(g, reg, foe, g.current_econ_tick);
        int at_the_war = 0, elsewhere = 0, none = 0, kinds = 0;
        for (const front& f : nation_fronts(g, foe)) kinds += at_war(g, foe, f.neighbour) ? 0 : 1;
        for (const auto& [uid, u] : g.units)
        {
            if (u.owner != foe || u.conscript_permille <= 0) continue;
            if (u.front == null_entity) { ++none; continue; }
            bool war = false;
            for (const front& f : nation_fronts(g, foe)) war = war || (f.key == u.front && at_war(g, foe, f.neighbour));
            ++(war ? at_the_war : elsewhere);
        }
        std::printf("  its conscripts: %d on the war's fronts, %d on its %d other fronts, %d on none\n", at_the_war, elsewhere, kinds, none);
        check(at_the_war > 0 && elsewhere == 0, "N2b its conscripts go to the fronts of its war, and to no other");
        world b = w;
        b.nations.at(foe).treasury = 0.0f;
        score_nation_war(b, reg, foe, b.current_econ_tick);
        check(conscripts_called(b, foe) == 0, "N3 one that could not feed them calls up none");
        world s = w;
        s.nations.at(foe).treasury = 1.0e6f;
        for (auto it = s.units.begin(); it != s.units.end();)
            it = it->second.owner == seat ? s.units.erase(it) : std::next(it);
        s.wings.clear(); s.ships.clear();
        if (nation_force_value(s, reg, foe) > 0.0f)
        {
            score_nation_war(s, reg, foe, s.current_econ_tick);
            check(conscripts_called(s, foe) == 0, "N4 one clearly ahead calls up none");
        }
    }

    // ---- V: the save ----
    {
        const std::string b = to_bytes(w);
        world back;
        std::istringstream in(b, std::ios::binary);
        const bool read = read_world_snapshot(back, in);
        check(read && back.state_hash(1) == w.state_hash(1) && conscripts_serving(back, seat) == planned,
              "V1 a save keeps them");
        check(to_bytes(back) == b, "V1b and writes the same bytes again");
        std::string bad = b;
        const int32_t over = 1001;
        std::memcpy(&bad[bad.size() - 8], &over, 4); // the last conscript's figure
        world refused;
        std::istringstream in2(bad, std::ios::binary);
        check(!read_world_snapshot(refused, in2), "V2 a figure over a regular's is refused");
    }

    // ---- H: peace ----
    {
        const std::set<entity_id> kept = old;
        const auto disband = [&](world& g) {
            corp_command c;
            c.corp = seat; c.verb = corp_verb::disband_conscripts;
            return apply_corp_command(g, reg, c);
        };
        uint64_t h = w.state_hash(1);
        check(disband(w) == corp_command_result::rejected_state && w.state_hash(1) == h, "H0 at war none are sent home, and the refusal changes nothing");
        {
            world g = w;
            g.shqs.at(shq_capital_site(g, foe)).stock.fill(1.0e4f);
            (void)raise_conscripts(g, reg, foe, 3);
            pass_days(g, reg, 30);
            const int stood_foe = conscripts_serving(g, foe);
            g.wars.clear();
            check(run_conscripts_day(g, reg) == stood_foe && stood_foe == 3 && conscripts_serving(g, foe) == 0,
                  "H0b a rival's go home by themselves on the first day of peace");
        }
        w.wars.clear();
        pass_days(w, reg, 5);
        check(conscripts_serving(w, seat) == planned, "H0c the player's stand until they are disbanded");
        const int home = conscripts_serving(w, seat);
        check(disband(w) == corp_command_result::applied, "H0d the press is taken at peace");
        h = w.state_hash(1);
        check(disband(w) == corp_command_result::rejected_state && w.state_hash(1) == h, "H0e and refused with none left");
        bool only = true;
        for (const auto& [uid, u] : w.units) only = only && kept.count(uid) != 0;
        check(home == planned && conscripts_serving(w, seat) == 0 && only, "H1 every one goes home, and no other unit");
        check(nation_people_heads(w, seat) == people, "H2 their men are back in the towns, to the head");
    }

    std::printf("%s (%d failed)\n", g_failed == 0 ? "ALL PASS" : "FAILED", g_failed);
    return g_failed == 0 ? 0 : 1;
}
