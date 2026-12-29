// deed_census — how close ordinary play comes to each Digitisation deed (DIGITISATION_TREE.md
// § Quests and the next age). A measurement, not a pass/fail. Played campaigns, the seat idle.
//
//   deed_census [--seeds a,b,c] [--months N]
//
// Per nation, the longest run of months each reading held:
//   mines  - five Mines or Oil Platforms; chips - one Computer Works; prop - one Propellant Plant.
//            "staffed" is the deed's own reading: every worker asked for came, at any target;
//            "at_100" asks for a target of 100 % shown (200 internal) besides.
//   units  - ten land units at full supply.
// Then the pooled count of nations whose run reached each deed's length.

#include "scripting/lua_state.hpp"
#include "harness_params.hpp"
#include "world/campaign_settle.hpp"

#include "world/components.hpp"
#include "world/economy_system.hpp"
#include "world/finish_campaign_world.hpp"
#include "world/nation_tech.hpp"
#include "world/recipe_registry.hpp"
#include "world/spawn_seat.hpp"
#include "world/supply_system.hpp"
#include "world/workforce.hpp"
#include "world/world.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace {

enum reading { mines_full, mines_at_100, chips_full, chips_at_100, prop_full, prop_at_100, units_full, reading_count };
constexpr const char* k_names[reading_count] = { "mines_staffed", "mines_at_100", "chips_staffed", "chips_at_100",
                                                 "prop_staffed", "prop_at_100", "units" };
constexpr int k_need[reading_count]  = { 5, 5, 1, 1, 1, 1, 10 };
constexpr int k_months[reading_count] = { 12, 12, 24, 24, 24, 24, 24 };

struct tally
{
    std::array<int, reading_count> run{}, best{}, most{};
};

bool is_mine(resource_type r)
{
    switch (r)
    {
        case resource_type::iron_ore: case resource_type::coal: case resource_type::copper_ore:
        case resource_type::rare_earth_ore: case resource_type::silica: case resource_type::peat:
        case resource_type::petroleum: return true;
        default: return false;
    }
}

int run(std::uint32_t seed, int months, std::array<int, reading_count>& reached, int& nations)
{
    lua_state lua;
    world_params wp;
    wp.seed = seed;
    auto start = std::make_unique<app_start_world>();
    build_app_start_world(lua, wp, *start);
    world& w = start->w;
    recipe_registry& reg = start->reg;
    run_app_validation_settle(w, reg);
    const spawn_seat_result seat = seat_player_corporation(w, seed, start->land.search.winner_score);
    if (seat.seated == null_entity)
        return 1;

    std::map<entity_id, tally> t;
    std::map<int, int> targets; // producing buildings by target, the last month
    int chips_standing = 0, prop_standing = 0; // works that exist at all, the last month
    for (int m = 1; m <= months; ++m)
    {
        const int day = m * k_econ_tick_days;
        advance_orbits(w, static_cast<double>(k_econ_tick_days));
        w.current_day_tick = day;
        const settle_tick_result r = run_settle_tick(w, reg, k_app_validation_ticks + (m - 1), day, /*spectating=*/false);
        std::map<entity_id, std::array<int, reading_count>> n;
        if (m == months)
            targets.clear();
        for (const auto& [bid, grant] : r.report.building_labour)
        {
            const auto bit = w.buildings.find(bid);
            if (bit == w.buildings.end())
                continue;
            const building_component& b = bit->second;
            const auto oit = w.tile_to_nation.find(b.tile);
            if (oit == w.tile_to_nation.end())
                continue;
            if (m == months)
                ++targets[b.workforce_target];
            // The grant is stored after the body's habitability rescale; undo it, so the
            // reading is "every worker it asked for came" and nothing about the air.
            const auto hit = r.report.body_habitability.find(w.tiles.at(b.tile).body);
            const float eff = workforce_efficiency(hit != r.report.body_habitability.end() ? hit->second : 1.0f);
            if (b.workforce_target < workforce_target_max || grant < 0.995f * eff)
                continue;
            int k = -1;
            if (b.type == building_type::extraction_site && is_mine(b.target_resource))
                k = mines_full;
            else if (b.type == building_type::processing_facility)
                if (const recipe* rc = reg.get_recipe(b.recipe); rc != nullptr)
                    k = rc->group == "Computer Works" ? chips_full : rc->group == "Propellant Plant" ? prop_full : -1;
            if (k < 0)
                continue;
            n[oit->second][static_cast<std::size_t>(k) + 1] += 1;
        }
        // What the deeds themselves count is the game's own reading (nation_deeds.cpp).
        for (const auto& [nid, nc] : w.nations)
        {
            auto& row = n[nid];
            row[mines_full] = deed_counter_now(w, reg, r.report, nid, deed_counter::mines_staffed);
            row[chips_full] = deed_counter_now(w, reg, r.report, nid, deed_counter::computer_works_staffed);
            row[prop_full]  = deed_counter_now(w, reg, r.report, nid, deed_counter::propellant_plants_staffed);
            row[units_full] = deed_counter_now(w, reg, r.report, nid, deed_counter::land_units_supplied);
        }
        for (const auto& [nid, nc] : w.nations)
        {
            if (nc.ended)
                continue;
            tally& ty = t[nid];
            for (int k = 0; k < reading_count; ++k)
            {
                const int have = n[nid][static_cast<std::size_t>(k)];
                ty.most[k] = std::max(ty.most[k], have);
                ty.run[k]  = have >= k_need[k] ? ty.run[k] + 1 : 0;
                ty.best[k] = std::max(ty.best[k], ty.run[k]);
            }
        }
    }
    for (const auto& [nid, ty] : t)
    {
        const std::string mark = nid == seat.seated ? " SEAT" : "";
        std::printf("%u %u%s", seed, static_cast<unsigned>(nid), mark.c_str());
        for (int k = 0; k < reading_count; ++k)
        {
            std::printf("  %s %d (most %d)", k_names[k], ty.best[k], ty.most[k]);
            reached[k] += ty.best[k] >= k_months[k] ? 1 : 0;
        }
        std::printf("\n");
        ++nations;
    }
    for (const auto& [bid, b] : w.buildings)
        if (const recipe* rc = b.type == building_type::processing_facility ? reg.get_recipe(b.recipe) : nullptr)
        {
            chips_standing += rc->group == "Computer Works" ? 1 : 0;
            prop_standing += rc->group == "Propellant Plant" ? 1 : 0;
        }
    int wars_won = 0, rockets = 0;
    for (const auto& [nid, d] : w.nation_deeds)
    {
        wars_won += d.has(deed_mark::war_won) ? 1 : 0;
        rockets += d.has(deed_mark::rocket_delivered) ? 1 : 0;
    }
    std::printf("# seed %u marks: %d nations won a war, %d landed a rocket's cargo; %zu wars closed\n", seed, wars_won,
                rockets, w.war_history.size());
    std::printf("# seed %u standing: %d Computer Works, %d Propellant Plants\n", seed, chips_standing, prop_standing);
    std::printf("# seed %u targets:", seed);
    for (const auto& [tg, c] : targets)
        std::printf(" %d:%d", tg, c);
    std::printf("\n");
    std::fflush(stdout);
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    std::vector<std::uint32_t> seeds{0u, 46u};
    int months = 120;
    for (int i = 1; i < argc; ++i)
    {
        const bool more = i + 1 < argc;
        if (!std::strcmp(argv[i], "--months") && more)
            months = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--seeds") && more)
        {
            seeds.clear();
            const std::string s(argv[++i]);
            std::size_t at = 0;
            while (at <= s.size())
            {
                const std::size_t c = std::min(s.find(',', at), s.size());
                seeds.push_back(static_cast<std::uint32_t>(std::strtoul(s.substr(at, c - at).c_str(), nullptr, 10)));
                at = c + 1;
            }
        }
    }
    std::array<int, reading_count> reached{};
    int nations = 0, bad = 0;
    for (const std::uint32_t s : seeds)
        bad += run(s, months, reached, nations);
    std::printf("POOLED over %d nations, %d months:", nations, months);
    for (int k = 0; k < reading_count; ++k)
        std::printf(" %s %d", k_names[k], reached[k]);
    std::printf("\n");
    return bad;
}
