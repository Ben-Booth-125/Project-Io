// recruits_harness.cpp — BL-1463 (recruits; MILITARY.md § Recruits, Ben 2026-10-30).
//
// Bases make recruits from the nation's people; each nation holds one land and one
// air pool, held with the men serving to a share of the people; a hire spends its men or its crew and
// is refused before money moves when the pool cannot fill it; a land unit below its
// establishment refills from its pool at a Logistic Point cost, paid at its road within
// 8 tiles; bases carry no upkeep. Measured against the AUTHORED numbers
// (scripts/economy.lua § economy.military.recruits):
//
//   R1  output per base: a military base makes 50 land recruits a quarter and an airbase
//       20 air; a base under construction, idled or state-idled makes none;
//   R2  the draw on every town of the nation, in proportion to its heads, none of
//       another nation's; a thousand heads takes one off the centre's population;
//   R3  the limit: a share of the people, the men serving counted; at it the bases take
//       no heads, more bases never raise it, and a nation over it is never cut;
//   R4  the hire: a unit spends 50 land recruits and a wing its crew; a hire the pool
//       cannot fill is refused rejected_no_recruits, by the seam and its check, and
//       mutates nothing; the shortfall's words;
//   R5  the refill: a unit below its establishment draws what it lacks while its pool
//       lasts, ascending unit id; its recruits x 1 LP join its supply request; on the
//       road and exactly 8 tiles off it refills whole, 9 off it refills nothing;
//   R6  bases carry no upkeep: zero maintenance and wage, so zero opex;
//   R7  the save (v72, now under v73's trailing sea section): pools and carries round-trip; v71 and v67 streams read with empty pools and
//       are today's less exactly the later sections; a corrupt row is refused whole;
//   R8  determinism: the same quarters twice are byte-identical, and the real economy
//       step makes the quarter's recruits;
//   R9  the loader rejects a bad recruits value, and a rate past its 1000 ceiling;
//   R10 wings refill from the air pool (Ben, 2026-10-31): HP maps to crew, whole
//       recruits, conservation, the 8-tile draw, ascending wing id, determinism;
//   R11 a dropped muster refunds its men, uncapped; credits are not refunded;
//   R12 ports make sea recruits (Ben, 2026-11-02): 20 a port a quarter from the
//       nation's towns, one sea pool per nation under the sea share, any owner;
//       nothing spends it; the v73 save section, a v72 stream read empty; determinism.
//
// Build: bash tools/verify/build_lua_harness.sh recruits_harness. Run from the repo root.

#include "world/air_combat.hpp"
#include "world/budget_system.hpp"
#include "world/components.hpp"
#include "world/corp_command.hpp"
#include "world/economy_system.hpp"
#include "world/logistic_points.hpp"
#include "world/logistics.hpp"
#include "world/province.hpp"
#include "world/recipe_registry.hpp"
#include "world/recruits.hpp"
#include "world/river_generation.hpp" // hex_side_for_offset
#include "world/unit_roster.hpp"
#include "world/world.hpp"
#include "world/world_save.hpp"
#include "scripting/lua_state.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int g_pass = 0, g_fail = 0;

void check(bool ok, const std::string& what)
{
    std::printf("  %s  %s\n", ok ? "PASS" : "FAIL", what.c_str());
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

constexpr int GW = 40;

/// One row of GW plains tiles, every one the nation's; two provinces, columns 0..19 (A)
/// and 20..39 (B); a market at column 1 with every good shelved, so every land and air
/// row is fieldable.
struct fixture
{
    world     w;
    entity_id body   = null_entity;
    entity_id nation = null_entity;
    entity_id market = null_entity;
    std::vector<entity_id> grid;
    uint32_t  prov_a = 0, prov_b = 0;
};

entity_id tile(const fixture& f, int c) { return f.grid[static_cast<std::size_t>(c)]; }

void build(fixture& f)
{
    world& w = f.w;
    f.body = w.create_entity();
    body_component bc{};
    bc.name = "Field"; bc.type = body_type::planet; bc.grid_width = GW; bc.grid_height = 1;
    w.bodies[f.body] = bc;
    for (int c = 0; c < GW; ++c)
    {
        const entity_id t = w.create_entity();
        tile_component tc{};
        tc.body = f.body; tc.grid_x = c; tc.grid_y = 0;
        tc.substrate = terrain_substrate::sedimentary; tc.cover = terrain_cover::grass;
        tc.cover_density = 150; tc.landform = terrain_landform::plains; tc.habitability = 0.5f;
        w.tiles[t] = tc;
        f.grid.push_back(t);
    }
    w.provinces.provinces.clear();
    for (int k = 0; k < 2; ++k)
    {
        province p;
        p.body = f.body;
        for (int c = k * 20; c < (k + 1) * 20; ++c)
            p.tiles.push_back(tile(f, c));
        std::sort(p.tiles.begin(), p.tiles.end());
        p.id = p.tiles.front();
        for (const entity_id t : p.tiles)
            w.provinces.tile_province[t] = p.id;
        (k == 0 ? f.prov_a : f.prov_b) = p.id;
        w.provinces.provinces.push_back(std::move(p));
    }
    f.nation = w.create_entity();
    nation_component nc{};
    nc.name = "Hosts"; nc.treasury = 100000.0f;
    w.nations[f.nation] = nc;
    w.player_entity = f.nation;
    for (int c = 0; c < GW; ++c)
        w.set_tile_nation(tile(f, c), f.nation);
    w.province_holder.assign(w.provinces.provinces.size(), f.nation);

    f.market = w.create_entity();
    market_component mc{};
    mc.body = f.body;
    mc.centre_tile = tile(f, 1);
    for (std::size_t i = 0; i < resource_count; ++i)
    {
        mc.base_price[i] = 10.0f; mc.price[i] = 10.0f; mc.inventory[i] = 1000.0f;
    }
    w.markets[f.market] = mc;
}

entity_id add_building(fixture& f, int c, building_type t, int ticks = 0)
{
    const entity_id id = f.w.create_entity();
    building_component b{};
    b.tile = tile(f, c);
    b.type = t;
    b.ticks_remaining = ticks;
    f.w.buildings[id] = b;
    f.w.nations.at(f.nation).state_assets.push_back(id);
    return id;
}

entity_id add_centre(fixture& f, int c, int population, int carry = 0)
{
    const entity_id id = f.w.create_entity();
    population_centre_component p{};
    p.scale = 1;
    p.population = population;
    p.recruit_heads_taken = carry;
    f.w.population_centres[id] = p;
    f.w.population_centre_tile[id] = tile(f, c);
    return id;
}

entity_id add_unit(fixture& f, int c, int count, int establishment)
{
    const entity_id u = f.w.create_entity();
    unit_component uc{};
    uc.owner = f.nation;
    uc.position = tile(f, c);
    uc.count = count;
    uc.establishment = establishment;
    f.w.units[u] = uc;
    return u;
}

void lay_row_road(fixture& f, int from, int to)
{
    const int east = hex_side_for_offset(1, 0, /*odd_row=*/false);
    for (int c = from; c < to; ++c)
        lay_road_edge(f.w, tile(f, c), east, 1);
}

nation_component& nat(fixture& f) { return f.w.nations.at(f.nation); }
const population_centre_component& centre(fixture& f, entity_id c) { return f.w.population_centres.at(c); }

corp_command_result hire_unit(fixture& f, const recipe_registry& reg, int c, uint16_t row)
{
    corp_command cmd;
    cmd.tick = 1; cmd.corp = f.nation; cmd.verb = corp_verb::hire_unit;
    cmd.tile = tile(f, c); cmd.unit_type = row;
    return apply_corp_command(f.w, reg, cmd);
}

corp_command_result hire_wing(fixture& f, const recipe_registry& reg, int c, uint16_t row)
{
    corp_command cmd;
    cmd.tick = 1; cmd.corp = f.nation; cmd.verb = corp_verb::hire_wing;
    cmd.tile = tile(f, c); cmd.unit_type = row;
    return apply_corp_command(f.w, reg, cmd);
}

const lp_supply_row* supply_row(const lp_tick& t, entity_id unit)
{
    for (const lp_supply_row& r : t.supplies)
        if (r.unit == unit)
            return &r;
    return nullptr;
}

const recruit_refill* plan_row(const std::vector<recruit_refill>& p, entity_id unit)
{
    for (const recruit_refill& r : p)
        if (r.unit == unit)
            return &r;
    return nullptr;
}

/// BL-1642 (the tick is a month): one QUARTER of recruiting - three monthly
/// run_recruitment calls on consecutive econ ticks, each granting its share of the
/// quarter's rate (quarter_count_this_tick) - with the three rows summed, so the
/// mechanic rows read the ruling's per-quarter numbers.
recruitment_tick recruit_quarter(world& w, const recipe_registry& reg)
{
    recruitment_tick sum;
    for (int m = 0; m < k_econ_ticks_per_quarter; ++m)
    {
        const recruitment_tick t = run_recruitment(w, reg);
        ++w.current_econ_tick;
        sum.heads_taken += t.heads_taken;
        sum.centres_lost_thousand += t.centres_lost_thousand;
        for (const recruitment_row& r : t.nations)
        {
            auto it = std::find_if(sum.nations.begin(), sum.nations.end(),
                                   [&](const recruitment_row& x) { return x.nation == r.nation; });
            if (it == sum.nations.end())
            {
                sum.nations.push_back(recruitment_row{});
                it = std::prev(sum.nations.end());
                it->nation = r.nation;
            }
            it->land_made += r.land_made;   it->air_made += r.air_made;   it->sea_made += r.sea_made;
            it->land_short += r.land_short; it->air_short += r.air_short; it->sea_short += r.sea_short;
        }
    }
    std::sort(sum.nations.begin(), sum.nations.end(),
              [](const recruitment_row& a, const recruitment_row& b) { return a.nation < b.nation; });
    return sum;
}

/// The quarter's refill as the economy step runs it.
struct refill_result
{
    std::vector<recruit_refill> plan;
    lp_tick lp;
    int delivered = 0;
};
refill_result refill_quarter(fixture& f, const recipe_registry& reg)
{
    refill_result r;
    r.plan = plan_recruit_refills(f.w, reg);
    r.lp = preview_supply_bills(f.w, reg, collect_supply_claims(f.w, reg, r.plan));
    r.delivered = apply_recruit_refills(f.w, r.plan, r.lp);
    return r;
}

} // namespace

int main()
{
    std::printf("=== recruits (BL-1463) ===\n");
    lua_state lua;
    lua.load("scripts/recipes.lua");
    lua.load("scripts/economy.lua");
    recipe_registry sreg;
    sreg.load_from_lua(lua);
    const recruit_params& rp = sreg.military().recruits;
    // BL-1642 (the tick is a month): the rates stay authored a QUARTER (50 / 20 / 20)
    // and each month grants its share (quarter_count_this_tick). The mechanic rows run
    // a quarter at a time through recruit_quarter (three monthly ticks, summed); R1h
    // checks the monthly split itself. The fixture registry pins the round rates.
    lua_state flua;
    flua.load("scripts/recipes.lua");
    flua.load("scripts/economy.lua");
    flua.state().safe_script("economy.military.recruits.land_per_base = 50; "
                             "economy.military.recruits.air_per_base = 20; "
                             "economy.military.recruits.sea_per_port = 20; "
                             // every theatre 2%, so a small fixture town still crews a wing and a port
                             "economy.military.recruits.air_share_permille = 20; "
                             "economy.military.recruits.sea_share_permille = 20");
    recipe_registry reg;
    reg.load_from_lua(flua);
    std::printf("  authored: land_per_base %d, air_per_base %d, lp_per_recruit %.2f\n",
                rp.land_per_base, rp.air_per_base, rp.lp_per_recruit);
    {
        const recruit_params def{};
        check(rp.land_per_base == def.land_per_base && rp.air_per_base == def.air_per_base
                  && rp.sea_per_port == def.sea_per_port
                  && rp.lp_per_recruit == def.lp_per_recruit
                  && rp.land_share_permille == def.land_share_permille
                  && rp.air_share_permille == def.air_share_permille
                  && rp.sea_share_permille == def.sea_share_permille,
              "R0 the authored recruits equal the C++ defaults (a harness registry recruits what the game does)");
        const air_params defa = default_air_params();
        bool crew_eq = true;
        for (std::size_t c = 0; c < air_class_count; ++c)
            crew_eq = crew_eq && sreg.military().air.cls[c].crew == defa.cls[c].crew;
        check(crew_eq, "R0 every air class's authored crew equals its C++ default");
        // BL-1430 (R6): the sea table's Lua is the same numbers as sea_params.hpp.
        const sea_params defs = default_sea_params();
        const sea_params& lua = sreg.military().sea;
        bool sea_eq = lua.patrol_detection_permille == defs.patrol_detection_permille
            && lua.morale_per_hp_permille == defs.morale_per_hp_permille
            && lua.dock_morale_per_day == defs.dock_morale_per_day
            && lua.resume_hp_permille == defs.resume_hp_permille
            && lua.resume_morale_permille == defs.resume_morale_permille
            && lua.refit_ppm_per_quarter == defs.refit_ppm_per_quarter
            && lua.bomb_hp_per_hit_permille == defs.bomb_hp_per_hit_permille
            && lua.refit_goods == defs.refit_goods
            && lua.ship_upkeep_goods == defs.ship_upkeep_goods;
        for (std::size_t c = 0; c < ship_class_count; ++c)
        {
            const ship_class_stats& a = lua.cls[c];
            const ship_class_stats& b = defs.cls[c];
            sea_eq = sea_eq && a.hp == b.hp && a.attack == b.attack && a.detection == b.detection
                && a.stealth == b.stealth && a.range == b.range
                && a.days_per_tile_permille == b.days_per_tile_permille
                && a.break_hp_permille == b.break_hp_permille
                && a.break_morale_permille == b.break_morale_permille
                && a.muster_days == b.muster_days && a.crew == b.crew && a.hire_cost == b.hire_cost
                && a.hire_goods == b.hire_goods && a.missions == b.missions && a.targets == b.targets;
        }
        check(sea_eq, "R0 the authored sea table equals its C++ defaults, every class and field");
    }

    // -----------------------------------------------------------------------
    std::printf("\nR1 - output per base\n");
    {
        fixture f; build(f);
        const entity_id big   = add_centre(f, 4, 5);  // 5000 heads
        const entity_id small = add_centre(f, 3, 3);  // 3000 heads
        add_building(f, 5, building_type::military_base);
        add_building(f, 6, building_type::airbase);
        check(recruit_quarter_output(f.w, reg, f.nation, recruit_theatre::land) == 50
                  && recruit_quarter_output(f.w, reg, f.nation, recruit_theatre::air) == 20,
              "R1a one military base makes 50 land recruits a quarter, one airbase 20 air");
        check(nation_people_heads(f.w, f.nation) == 8000
                  && recruit_cap(f.w, reg, f.nation, recruit_theatre::land) == 160
                  && recruit_cap(f.w, reg, f.nation, recruit_theatre::air) == 160,
              "R1b each cap is 2% of the nation's 8,000 people: 160");
        const recruitment_tick t = recruit_quarter(f.w, reg);
        std::printf("      pools land %d air %d; heads taken %lld; big carry %d, small carry %d\n",
                    nat(f).land_recruits, nat(f).air_recruits, static_cast<long long>(t.heads_taken),
                    centre(f, big).recruit_heads_taken, centre(f, small).recruit_heads_taken);
        check(nat(f).land_recruits == 50 && nat(f).air_recruits == 20 && t.heads_taken == 70,
              "R1c a quarter fills the land pool by 50 and the air pool by 20, 70 heads taken");
        check(t.nations.size() == 1 && t.nations[0].land_made == 50 && t.nations[0].air_made == 20
                  && t.nations[0].land_short == 0 && t.nations[0].air_short == 0,
              "R1d the tick's row reports what each theatre made, none short");
        add_building(f, 7, building_type::military_base);
        check(recruit_quarter_output(f.w, reg, f.nation, recruit_theatre::land) == 100,
              "R1e two bases make 100: the nation's ONE land pool takes both");
        (void)recruit_quarter(f.w, reg);
        check(nat(f).land_recruits == 150 && nat(f).air_recruits == 40,
              "R1f the next quarter: land 50 + 100, air 20 + 20");

        fixture g; build(g);
        add_centre(g, 4, 5);
        add_building(g, 5, building_type::military_base, /*ticks=*/3);   // under construction
        const entity_id idle = add_building(g, 6, building_type::military_base);
        g.w.buildings.at(idle).decommissioned = true;
        const entity_id sidle = add_building(g, 7, building_type::airbase);
        g.w.buildings.at(sidle).state_idle = true;
        const recruitment_tick tg = recruit_quarter(g.w, reg);
        check(nat(g).land_recruits == 0 && nat(g).air_recruits == 0 && tg.heads_taken == 0
                  && recruit_quarter_output(g.w, reg, g.nation, recruit_theatre::land) == 0,
              "R1g a base under construction, idled, or idled by the state's funding makes none");

        // R1h (BL-1642): a quarter's 50 / 20 is granted month by month, 16 + 17 + 17 and
        // 6 + 7 + 7 - exactly the ruling's count, with no rounding drift over a year.
        fixture h; build(h);
        add_centre(h, 4, 50);
        add_building(h, 5, building_type::military_base);
        add_building(h, 6, building_type::airbase);
        int land_m[12] = {}, air_m[12] = {};
        for (int m = 0; m < 12; ++m)
        {
            h.w.current_econ_tick = m;
            const int l0 = nat(h).land_recruits, a0 = nat(h).air_recruits;
            (void)run_recruitment(h.w, reg);
            land_m[m] = nat(h).land_recruits - l0;
            air_m[m]  = nat(h).air_recruits - a0;
        }
        std::printf("      months 1-3: land %d %d %d, air %d %d %d; a year land %d air %d\n",
                    land_m[0], land_m[1], land_m[2], air_m[0], air_m[1], air_m[2],
                    nat(h).land_recruits, nat(h).air_recruits);
        check(land_m[0] == 16 && land_m[1] == 17 && land_m[2] == 17 && air_m[0] == 6 && air_m[1] == 7
                  && air_m[2] == 7 && nat(h).land_recruits == 200 && nat(h).air_recruits == 80,
              "R1h a month grants its share of the quarter (16/17/17 land, 6/7/7 air); a year is 200 and 80");
    }

    // -----------------------------------------------------------------------
    std::printf("\nR2 - the draw on every town\n");
    {
        fixture f; build(f);
        const entity_id small = add_centre(f, 3, 30);
        const entity_id big   = add_centre(f, 4, 50);
        const entity_id other = add_centre(f, 25, 100); // another province
        add_building(f, 5, building_type::military_base);
        f.w.current_econ_tick = 0; // the month that grants 16
        (void)run_recruitment(f.w, reg);
        check(centre(f, small).recruit_heads_taken == 3 && centre(f, big).recruit_heads_taken == 4
                  && centre(f, other).recruit_heads_taken == 9,
              "R2a 16 recruits off towns of 30, 50 and 100 thousand: 3, 4 and 9, whatever province the base is in");

        fixture t; build(t);
        const entity_id lo = add_centre(t, 3, 4);
        const entity_id hi = add_centre(t, 4, 4);
        add_building(t, 5, building_type::military_base);
        t.w.current_econ_tick = 0;
        (void)run_recruitment(t.w, reg);
        check(lo < hi && centre(t, lo).recruit_heads_taken == 8 && centre(t, hi).recruit_heads_taken == 8,
              "R2b two equal towns give alike");
        t.w.current_econ_tick = 1;
        (void)run_recruitment(t.w, reg);
        check(centre(t, lo).recruit_heads_taken == 17 && centre(t, hi).recruit_heads_taken == 16,
              "R2c an odd head goes to the lower centre id on a tie");

        // THE CASE THE RULE IS FOR (NR-1454): a base on a small town for thirty years.
        fixture s; build(s);
        const entity_id last = add_centre(s, 3, 10);
        add_building(s, 5, building_type::military_base);
        for (int q = 0; q < 120; ++q) (void)recruit_quarter(s.w, reg);
        std::printf("      a town of 10,000 after thirty years of a base: pool %d, people %lld\n", nat(s).land_recruits,
                    static_cast<long long>(centre_heads_available(centre(s, last))));
        check(nat(s).land_recruits == 200 && centre_heads_available(centre(s, last)) == 9800,
              "R2d a base never empties a small town: it stops at 2%, 200 men of 10,000");

        // Share 1000 is the whole people, the only way to take the last head.
        recipe_registry whole = reg;
        military_capability_params wp = whole.military();
        wp.recruits.land_share_permille = 1000;
        whole.set_military(wp);
        fixture l; build(l);
        const entity_id lc = add_centre(l, 3, 1, /*carry=*/970); // 30 heads left
        add_building(l, 5, building_type::military_base);
        (void)recruit_quarter(l.w, whole);
        (void)recruit_quarter(l.w, whole);
        check(nat(l).land_recruits == 30 && centre(l, lc).population == 0 && centre(l, lc).recruit_heads_taken == 0,
              "R2e it never takes a head that is not there: 30 left gives 30, and then none");

        fixture e; build(e);
        add_building(e, 5, building_type::military_base);
        add_centre(e, 25, 50); // only in the other province
        (void)recruit_quarter(e.w, reg);
        check(nat(e).land_recruits == 50, "R2f a base in a province with no town draws on the nation's towns elsewhere");
        const entity_id foreign = e.w.create_entity();
        nation_component fc{}; fc.name = "Others"; e.w.nations[foreign] = fc;
        e.w.set_tile_nation(tile(e, 25), foreign);
        (void)recruit_quarter(e.w, reg);
        check(nat(e).land_recruits == 50, "R2i a town another nation holds gives it none");

        fixture k; build(k);
        const entity_id kc = add_centre(k, 3, 5, /*carry=*/990);
        add_building(k, 5, building_type::military_base);
        const recruitment_tick tk = recruit_quarter(k.w, reg);
        check(centre(k, kc).population == 4 && centre(k, kc).recruit_heads_taken == 40
                  && tk.centres_lost_thousand == 1,
              "R2g a thousand heads takes one off the centre's population (5 at 990 + 50 -> 4 at 40)");

        fixture r; build(r);
        const entity_id rz = add_centre(r, 3, 9);
        r.w.population_centres.at(rz).razed = true;
        add_building(r, 5, building_type::military_base);
        (void)recruit_quarter(r.w, reg);
        check(nat(r).land_recruits == 0, "R2h a razed centre gives no heads");
    }

    // -----------------------------------------------------------------------
    std::printf("\nR3 - the limit is a share of the people\n");
    {
        fixture f; build(f);
        const entity_id c = add_centre(f, 3, 50);
        add_building(f, 5, building_type::military_base);
        const auto cap = [&] { return recruit_cap(f.w, reg, f.nation, recruit_theatre::land); };
        check(cap() == 1000, "R3a 2% of 50,000 is 1,000");
        add_building(f, 6, building_type::military_base);
        add_building(f, 7, building_type::military_base);
        check(cap() == 1000, "R3b two more bases fill it faster and do not raise it");
        int quarters = 0, moved = 0;
        while (nat(f).land_recruits < cap() && quarters < 100)
        {
            (void)recruit_quarter(f.w, reg);
            moved += cap() != 1000;
            ++quarters;
        }
        check(quarters == 7 && moved == 0 && nat(f).land_recruits == 1000 && centre_heads_available(centre(f, c)) == 49000,
              "R3c three bases fill it in 7 quarters, and drawing men out of the towns never moves it");
        const recruitment_tick t = recruit_quarter(f.w, reg);
        check(nat(f).land_recruits == 1000 && t.heads_taken == 0, "R3d at the limit no recruit is made and no head taken");

        // Men serving count: spend the pool on a unit and nothing new is drawn.
        const entity_id u = add_unit(f, 1, 50, 50);
        const int men = static_cast<int>(unit_personnel(f.w.units.at(u)));
        nat(f).land_recruits -= men;
        check(men > 0 && recruits_serving(f.w, reg, f.nation, recruit_theatre::land) == men && cap() == 1000 - men,
              "R3e a unit raised from the pool still fills the limit: the pool may hold what it leaves");
        const recruitment_tick tu = recruit_quarter(f.w, reg);
        check(tu.heads_taken == 0, "R3f ...so hiring does not draw more men out of the towns");
        muster_order m; m.owner = f.nation;
        f.w.musters.push_back(m);
        check(recruits_serving(f.w, reg, f.nation, recruit_theatre::land) == men + hire_unit_recruits(0),
              "R3g a unit still mustering counts as serving");
        f.w.musters.clear();
        f.w.units.erase(u); // lost
        const int room = cap() - nat(f).land_recruits;
        (void)recruit_quarter(f.w, reg); (void)recruit_quarter(f.w, reg);
        check(room == men - men * 20 / 1000 - (men * 20 % 1000 ? 1 : 0) && nat(f).land_recruits == cap(),
              "R3h men lost make room, less their own share of a smaller people, and the bases fill it");
        nat(f).land_recruits = 5000;
        (void)recruit_quarter(f.w, reg);
        check(nat(f).land_recruits == 5000, "R3i a nation over the limit is never cut");
        // Each theatre has its own share.
        fixture z; build(z);
        add_centre(z, 3, 50);
        add_building(z, 5, building_type::airbase);
        nat(z).land_recruits = 1000;
        (void)recruit_quarter(z.w, reg);
        check(nat(z).air_recruits == 20, "R3j a full land pool leaves an airbase its crews");
    }

    // -----------------------------------------------------------------------
    std::printf("\nR4 - the hire spends and refuses\n");
    {
        fixture f; build(f);
        add_building(f, 5, building_type::military_base);
        add_building(f, 6, building_type::airbase);
        const auto avail = available_rows(f.w, f.nation, campaign_roster_band_for(reg.era()));
        check(!avail.empty(), "R4a the fixture fields a land row");
        const uint16_t row = avail.empty() ? 0
            : static_cast<uint16_t>(avail.front() - unit_roster_table().data());
        // BL-1748 (MILITARY.md § The unit model): a hire spends its class's establishment x
        // its recruits per element - 1000 for a rifle row, 200 for a tank row.
        const int H = hire_unit_recruits(row);
        check(H == row_size(row).establishment * row_size(row).recruits_per_element && H > hire_batch_manpower,
              "R4b a land hire's recruits are its class's establishment x recruits per element ("
                  + std::to_string(H) + ")");

        nat(f).land_recruits = H - 1;
        const std::string before = to_bytes(f.w);
        const float treasury = nat(f).treasury;
        check(hire_unit_check(f.w, reg, f.nation, tile(f, 5), row) == corp_command_result::rejected_no_recruits,
              "R4c hire_unit_check refuses a hire the pool cannot fill: rejected_no_recruits");
        const corp_command_result r = hire_unit(f, reg, 5, row);
        check(r == corp_command_result::rejected_no_recruits && to_bytes(f.w) == before
                  && nat(f).treasury == treasury && f.w.musters.empty(),
              "R4d the seam refuses it before money moves, and mutates nothing");
        check(recruit_shortfall_text(50, 49) == "Needs 50 recruits; the pool holds 49",
              "R4e the shortfall in the shelf's words: \"" + recruit_shortfall_text(50, 49) + "\"");
        nat(f).land_recruits = H;
        check(hire_unit_check(f.w, reg, f.nation, tile(f, 5), row) == corp_command_result::applied,
              "R4f with the hire's recruits the check passes");
        const corp_command_result r2 = hire_unit(f, reg, 5, row);
        check(r2 == corp_command_result::applied && nat(f).land_recruits == 0 && f.w.musters.size() == 1
                  && nat(f).treasury < treasury,
              "R4g the hire applies, pays, and spends its recruits");
        check(hire_unit_check(f.w, reg, f.nation, tile(f, 7), row) == corp_command_result::rejected_placement,
              "R4h the pool is checked after the base: no base is still rejected_placement");

        // Wings.
        const std::vector<uint16_t> air = available_air_rows(f.w, f.nation);
        check(!air.empty(), "R4i the fixture fields an air row");
        static const int k_crew[air_class_count] = {20, 24, 40, 12, 6, 30};
        bool crew_ok = air_roster_table().size() == air_class_count;
        for (std::size_t i = 0; i < air_roster_table().size(); ++i)
            crew_ok = crew_ok && wing_crew(reg, static_cast<uint16_t>(i))
                                     == k_crew[static_cast<std::size_t>(air_roster_table()[i].cls)];
        check(crew_ok, "R4j crews: fighter 20, multirole 24, bomber 40, helicopter 12, drone 6, recon 30");
        const uint16_t fighter = 0;
        nat(f).air_recruits = 19;
        const std::string wb = to_bytes(f.w);
        check(hire_wing_check(f.w, reg, f.nation, tile(f, 6), fighter) == corp_command_result::rejected_no_recruits,
              "R4k hire_wing_check refuses a fighter wing (crew 20) on 19 air recruits");
        check(hire_wing(f, reg, 6, fighter) == corp_command_result::rejected_no_recruits
                  && to_bytes(f.w) == wb && f.w.wings.empty(),
              "R4l the seam refuses it before money moves, and mutates nothing");
        nat(f).air_recruits = 20;
        check(hire_wing(f, reg, 6, fighter) == corp_command_result::applied && nat(f).air_recruits == 0
                  && f.w.wings.size() == 1,
              "R4m with 20 the wing is raised and spends its crew");
        check(nat(f).land_recruits == 0, "R4n a wing draws on the air pool only");
    }

    // -----------------------------------------------------------------------
    std::printf("\nR5 - the refill, its LP cost and the 8-tile draw\n");
    {
        // A hub at column 0 and a road 0..2. u_on stands on the road, u_eight 6 tiles past
        // its end, u_nine 7 past (BL-1843: the 6-tile reach replaced the 8-tile draw; rows
        // R5e/R5f moved to it, and R5h reads the bill's credits, not pool points).
        fixture f; build(f);
        add_building(f, 0, building_type::inland_logistics_hub);
        lay_row_road(f, 0, 2);
        const entity_id u_on    = add_unit(f, 2, 30, 50);
        const entity_id u_eight = add_unit(f, 8, 40, 50);
        const entity_id u_nine  = add_unit(f, 9, 10, 50);
        const entity_id u_full  = add_unit(f, 1, 50, 50);
        nat(f).land_recruits = 1000;

        const std::vector<recruit_refill> plan = plan_recruit_refills(f.w, reg);
        const recruit_refill* p_on = plan_row(plan, u_on);
        const recruit_refill* p_eight = plan_row(plan, u_eight);
        const recruit_refill* p_nine = plan_row(plan, u_nine);
        check(p_on && p_on->planned == 20 && p_eight && p_eight->planned == 10 && p_nine && p_nine->planned == 40
                  && plan_row(plan, u_full) == nullptr,
              "R5a the plan: each unit what it lacks (20, 10, 40); a full unit plans nothing");

        // The LP cost: each planned recruit adds lp_per_recruit to the supply request.
        const std::vector<lp_supply_claim> with = collect_supply_claims(f.w, reg, plan);
        const std::vector<lp_supply_claim> without = collect_supply_claims(f.w, reg, {});
        float d_on = -1.0f, d_eight = -1.0f;
        for (std::size_t i = 0; i < with.size() && i < without.size(); ++i)
        {
            if (with[i].unit == u_on) d_on = with[i].need - without[i].need;
            if (with[i].unit == u_eight) d_eight = with[i].need - without[i].need;
        }
        std::printf("      LP added to the request: on the road %.3f, 8 off %.3f\n", d_on, d_eight);
        // BL-1551: a man's equipment joins the request by its quantity (2 small arms / 50 men).
        check(d_on > 20.799f && d_on < 20.801f && d_eight > 10.399f && d_eight < 10.401f,
              "R5b each recruit adds 1 LP and his equipment's 0.04 to its unit's supply request (20.8 and 10.4)");
        check(collect_supply_claims(f.w, reg).size() == with.size(),
              "R5c the plan-less form computes the same plan itself");

        world no_refill = f.w;
        no_refill.nations.at(f.nation).land_recruits = 0;
        const lp_tick base_lp = preview_supply_bills(no_refill, reg, collect_supply_claims(no_refill, reg));
        const refill_result r = refill_quarter(f, reg);
        const lp_supply_row* s_on = supply_row(r.lp, u_on);
        const lp_supply_row* s_eight = supply_row(r.lp, u_eight);
        const lp_supply_row* s_nine = supply_row(r.lp, u_nine);
        float base_granted = 0.0f, granted = 0.0f;
        for (const lp_nation_row& n : base_lp.nations) if (n.nation == f.nation) base_granted = n.supply_granted;
        for (const lp_nation_row& n : r.lp.nations) if (n.nation == f.nation) granted = n.supply_granted;
        std::printf("      shares on %d / 8 off %d / 9 off %d; granted %.3f vs %.3f with no refill; delivered %d\n",
                    s_on ? s_on->share_permille : -1, s_eight ? s_eight->share_permille : -1,
                    s_nine ? s_nine->share_permille : -1, granted, base_granted, r.delivered);
        check(s_on && s_on->share_permille == 1000 && f.w.units.at(u_on).count == 50,
              "R5d on the road: share 1000, refilled whole (30 -> 50)");
        check(s_eight && s_eight->draw_steps == 6 && s_eight->share_permille == 1000
                  && f.w.units.at(u_eight).count == 50,
              "R5e exactly 6 tiles off: hauled to the road's end, refilled whole (40 -> 50)");
        check(s_nine && s_nine->paid_tile == null_entity && s_nine->share_permille == 0
                  && f.w.units.at(u_nine).count == 10,
              "R5f 7 tiles off: past its roads, nothing refills (10 stays 10)");
        check(r.delivered == 30 && nat(f).land_recruits == 970,
              "R5g 30 recruits delivered, 30 taken from the pool (1000 -> 970); the unfilled 40 stay in it");
        check(granted > base_granted,
              "R5h the nation paid a larger supply bill (credits) for the 30 recruits and their equipment (BL-1843)");

        // A short pool: ascending unit id while it lasts.
        fixture g; build(g);
        add_building(g, 0, building_type::inland_logistics_hub);
        lay_row_road(g, 0, 2);
        const entity_id a = add_unit(g, 1, 30, 50);
        const entity_id b = add_unit(g, 2, 30, 50);
        nat(g).land_recruits = 25;
        const refill_result rg = refill_quarter(g, reg);
        check(a < b && g.w.units.at(a).count == 50 && g.w.units.at(b).count == 35 && nat(g).land_recruits == 0
                  && rg.delivered == 25,
              "R5i a short pool (25) refills in ascending unit id: 20 to the first, 5 to the second");
        fixture h; build(h);
        add_building(h, 0, building_type::inland_logistics_hub);
        const entity_id hu = add_unit(h, 0, 30, 50);
        const refill_result rh = refill_quarter(h, reg);
        check(rh.plan.empty() && h.w.units.at(hu).count == 30, "R5j an empty pool refills nothing");

        // WHOLE RECRUITS ON A SHORT PURSE (BL-1843, LP cost model; LOGISTICS.md § A unit pays
        // its haul from the nearest road): the pool's fading road is retired - a unit within 6
        // of its road is fed whole, or not at all. What leaves a FRACTION is the purse: the
        // share is paid / billed (economy_system.hpp `bill_unit_supplies`), and the treasury
        // pays only for the recruits who ARRIVE - each with his equipment (MILITARY.md § Land),
        // so a recruit is granted only when the purse covers his haul AND his kit, and the
        // kit is bought from the same purse after the bill. A road 0..7 and the market centre
        // at column 1, where the nation's military base stands (its shelf: the kit is bought
        // there); the unit on the road at 7. @p men_room < 0: the purse holds 0.833 of the
        // whole bill; else it holds the supplies' haul plus @p men_room recruits' haul and kit.
        struct purse_case { int share = -1, delivered = -1, recruits = -1, billed_men = -1; float granted = -1.0f,
                            expect = -2.0f, debit = -3.0f, bill = 0.0f, kit_bought = -4.0f, expect_kit = -5.0f;
                            int rule_men = -2; };
        const auto short_purse = [&](int missing, float men_room) {
            purse_case out;
            fixture q; build(q);
            lay_row_road(q, 0, 7);
            (void)add_building(q, 1, building_type::military_base); // the nation's shelf, at the centre
            const entity_id u = add_unit(q, 7, 50 - missing, 50);
            nat(q).land_recruits = 1000;
            nat(q).treasury = 1.0e6f; // the plan sees a purse that buys the kit; the bill's purse is set below
            const std::vector<recruit_refill> plan = plan_recruit_refills(q.w, reg);
            const std::vector<lp_supply_claim> claims = collect_supply_claims(q.w, reg, plan);
            const lp_supply_claim* c = nullptr;
            for (const lp_supply_claim& k : claims) if (k.unit == u) c = &k;
            const lp_tick whole = preview_supply_bills(q.w, reg, claims); // a full purse: no charge
            const lp_supply_row* ws = supply_row(whole, u);
            if (c == nullptr || ws == nullptr || !(ws->need > 0.0f) || !(c->weight > 0.0f))
                return out;
            out.bill     = ws->need;
            out.recruits = c->recruits;
            const float per_weight   = ws->need / c->weight;                 // the route's credits per unit weight
            const float recruit_unit = c->weight_per_recruit * per_weight;   // one recruit's haul, in credits
            const float supplies     = ws->need - static_cast<float>(c->recruits) * recruit_unit;
            const float kit          = c->kit_cost_per_recruit;              // one recruit's kit, in credits
            const float room = men_room < 0.0f ? 0.833f * ws->need
                                               : supplies + men_room * (recruit_unit + kit);
            nat(q).treasury = room;
            const lp_tick t = preview_supply_bills(q.w, reg, claims, /*charge=*/true);
            const float after_bill = nat(q).treasury;
            (void)apply_recruit_refills(q.w, plan, t);
            const lp_supply_row* s = supply_row(t, u);
            out.share     = s ? s->share_permille : -1;
            out.billed_men = s ? s->recruits_delivered : -1;
            out.delivered = q.w.units.at(u).count - (50 - missing);
            out.granted   = s ? s->granted : -1.0f;
            out.debit     = room - nat(q).treasury;
            out.kit_bought = after_bill - nat(q).treasury;
            // What the doc owes: the supplies at the paid share, plus each recruit DELIVERED at
            // his whole haul - and nothing for a man nobody received.
            out.expect = std::min(1.0f, room / ws->need) * supplies + static_cast<float>(out.delivered) * recruit_unit;
            out.expect_kit = static_cast<float>(out.delivered) * kit;
            // The rule, restated: whole recruits at the share, as far as the purse left after
            // the supplies' paid part covers each one's haul and kit.
            const float ratio = std::min(1.0f, room / ws->need);
            out.rule_men = std::min(c->recruits * out.share / 1000,
                static_cast<int>(std::floor(std::max(0.0f, room - ratio * supplies) / (recruit_unit + kit) + 1e-5f)));
            return out;
        };
        const purse_case p1 = short_purse(1, -1.0f), p6 = short_purse(6, -1.0f), p4 = short_purse(6, 4.5f);
        std::printf("      short purse: share %d / %d; 1 missing (%d planned, %d billed) -> %d delivered, paid %.5f (owed %.5f, debit %.5f); "
                    "6 missing (%d planned, %d billed, rule %d) -> %d delivered, paid %.5f (owed %.5f, debit %.5f); "
                    "room for 4.5 men: share %d, %d billed -> %d delivered, paid %.5f (owed %.5f), kit %.5f (owed %.5f), debit %.5f\n",
                    p1.share, p6.share, p1.recruits, p1.billed_men, p1.delivered, p1.granted, p1.expect, p1.debit,
                    p6.recruits, p6.billed_men, p6.rule_men, p6.delivered, p6.granted, p6.expect, p6.debit,
                    p4.share, p4.billed_men, p4.delivered, p4.granted, p4.expect, p4.kit_bought, p4.expect_kit, p4.debit);
        const auto near_ = [](float a, float b, float bill) { return std::fabs(a - b) <= 1e-4f * std::max(1.0f, bill); };
        check(p1.recruits == 1 && p1.share > 0 && p1.share < 1000 && p1.share == 833 && p1.delivered == 0
                  && near_(p1.granted, p1.expect, p1.bill) && near_(p1.debit, p1.granted, p1.bill),
              "R5k a short purse (0.833 of the bill) gives share 833: ONE missing man gets none, and the treasury "
              "pays the supplies' share and nothing for him");
        // Six missing on the same 0.833 purse: of the share's floor(6 x 833) men, only those whose
        // haul and kit the purse covers are granted - only they are billed a haul - and all of them
        // arrive (the purse the bill left buys their kit).
        check(p6.recruits == 6 && p6.share == p1.share && p6.billed_men == p6.delivered && p6.delivered == p6.rule_men
                  && near_(p6.granted, p6.expect, p6.bill) && near_(p6.debit, p6.granted + p6.expect_kit, p6.bill),
              "R5l six missing at that share: no recruit is billed a haul whose kit the purse cannot then buy - "
              "every man billed arrives, each with his equipment");
        check(p4.recruits == 6 && p4.billed_men == 4 && p4.delivered == 4
                  && near_(p4.granted, p4.expect, p4.bill) && near_(p4.kit_bought, p4.expect_kit, p4.bill)
                  && near_(p4.debit, p4.granted + p4.kit_bought, p4.bill),
              "R5m a purse for the supplies and 4.5 men's haul and kit: four whole recruits arrive, each with his "
              "equipment; the treasury pays their haul and kit and the supplies', and nothing for the rest");
    }

    // -----------------------------------------------------------------------
    std::printf("\nR10 - wings refill from the air pool (Ben, 2026-10-31)\n");
    {
        // A hub at 0 and a road 0..7. Airbases at column 2 and 7 (both on the road: BL-1843
        // bills a haul, it no longer fades with road steps); the off-road cases are set up
        // separately (R10g), and the short purse below (R10c-e).
        const auto make_wing = [&](fixture& f, entity_id base, int hp) {
            const entity_id id = f.w.create_entity();
            air_wing wg;
            wg.owner = f.nation; wg.airbase = base; wg.type = 0; // fighter, crew 20
            wg.hp_ppm = hp; wg.muster_days = 0;
            f.w.wings.emplace(id, wg);
            return id;
        };
        const auto wing_quarter = [&](fixture& f) {
            refill_result r;
            const std::vector<wing_refill> wp = plan_wing_refills(f.w, reg);
            r.plan = plan_recruit_refills(f.w, reg);
            r.lp = preview_supply_bills(f.w, reg, collect_supply_claims(f.w, reg, r.plan, wp));
            r.delivered = apply_wing_refills(f.w, reg, wp, r.lp);
            return std::make_pair(wp, r);
        };
        constexpr int full = k_wing_hp_full;

        fixture f; build(f);
        add_building(f, 0, building_type::inland_logistics_hub);
        lay_row_road(f, 0, 7);
        const entity_id on   = add_building(f, 2, building_type::airbase);
        const entity_id fade = add_building(f, 7, building_type::airbase);
        const entity_id w_half  = make_wing(f, on, full / 2);
        const entity_id w_hair  = make_wing(f, on, full - 1);
        const entity_id w_fhalf = make_wing(f, fade, full / 2);
        const entity_id w_fhair = make_wing(f, fade, full - 1);
        const entity_id w_full  = make_wing(f, on, full);
        nat(f).air_recruits = 1000;
        const int pool0 = nat(f).air_recruits;
        const std::vector<wing_refill> plan = plan_wing_refills(f.w, reg);
        const auto planned_of = [&](entity_id wid) {
            for (const wing_refill& r : plan) if (r.wing == wid) return r.planned;
            return -1;
        };
        check(planned_of(w_half) == 10 && planned_of(w_hair) == 1 && planned_of(w_full) == -1,
              "R10a the plan maps HP to crew: half of a fighter's 20 is 10; a wing one ppm short plans 1 "
              "(ceil, never 0 below full); a full wing plans nothing");
        world dry = f.w;
        dry.nations.at(f.nation).air_recruits = 0;
        const lp_tick base_lp = preview_supply_bills(dry, reg, collect_supply_claims(dry, reg));
        float base_granted = 0.0f;
        for (const lp_nation_row& n : base_lp.nations) if (n.nation == f.nation) base_granted = n.supply_granted;
        auto [wp, r] = wing_quarter(f);
        float granted = 0.0f;
        for (const lp_nation_row& n : r.lp.nations) if (n.nation == f.nation) granted = n.supply_granted;
        const int hp_half  = f.w.wings.at(w_half).hp_ppm,  hp_hair  = f.w.wings.at(w_hair).hp_ppm;
        const int hp_fhalf = f.w.wings.at(w_fhalf).hp_ppm, hp_fhair = f.w.wings.at(w_fhair).hp_ppm;
        std::printf("      on road: half -> %d, hair -> %d; the road's far end (col 7): half -> %d, hair -> %d; "
                    "delivered %d, pool %d -> %d, credits %.4f vs %.4f\n",
                    hp_half, hp_hair, hp_fhalf, hp_fhair, r.delivered, pool0, nat(f).air_recruits,
                    granted, base_granted);
        check(hp_half == full && hp_hair == full,
              "R10b on the road both refill to exactly full (10 recruits, and 1)");

        // BL-1843 (LP cost model): the pool's fading road is retired - the airbase at the
        // road's far end (column 7) is ON its road and refills whole. A FRACTION comes from a
        // short PURSE. Each recruit costs his haul (`bill_unit_supplies`) AND his goods, bought
        // after the bill from the same purse (MILITARY.md § Land: "each with his equipment"),
        // so a recruit is granted - and billed a haul - only when the purse covers both. One
        // wing per fixture, so each meets the same rule: an airbase on the road at 2, the purse
        // 0.833 of what its whole refill costs (every planned recruit's haul and goods).
        struct wing_case { int share = -1, planned = -1, delivered = -1, hp = -1, pool_drop = -1;
                           float bill = 0.0f, granted = -1.0f, debit = -2.0f, kit = -3.0f; };
        const auto short_wing = [&](int hp) {
            wing_case out;
            fixture q; build(q);
            lay_row_road(q, 0, 7);
            const entity_id ab = add_building(q, 2, building_type::airbase);
            const entity_id wid = make_wing(q, ab, hp);
            nat(q).air_recruits = 1000;
            const std::vector<wing_refill> wp = plan_wing_refills(q.w, reg);
            const std::vector<recruit_refill> lp_plan = plan_recruit_refills(q.w, reg);
            const std::vector<lp_supply_claim> claims = collect_supply_claims(q.w, reg, lp_plan, wp);
            for (const wing_refill& k : wp) if (k.wing == wid) out.planned = k.planned;
            const lp_tick whole = preview_supply_bills(q.w, reg, claims);
            for (const lp_supply_row& s : whole.supplies) if (s.unit == wid) out.bill = s.need;
            for (const lp_supply_claim& k : claims) if (k.unit == wid) out.kit = k.kit_cost_per_recruit;
            if (!(out.bill > 0.0f) || !(out.kit >= 0.0f))
                return out;
            const float room = 0.833f * (out.bill + static_cast<float>(out.planned) * out.kit);
            nat(q).treasury = room;
            const lp_tick t = preview_supply_bills(q.w, reg, claims, /*charge=*/true);
            out.delivered = apply_wing_refills(q.w, reg, wp, t);
            for (const lp_supply_row& s : t.supplies)
                if (s.unit == wid) { out.share = s.share_permille; out.granted = s.granted; }
            out.hp        = q.w.wings.at(wid).hp_ppm;
            out.pool_drop = 1000 - nat(q).air_recruits;
            out.debit     = room - nat(q).treasury;
            return out;
        };
        const wing_case wh = short_wing(full / 2), wr = short_wing(full - 1);
        std::printf("      short purse: half wing share %d, %d of %d delivered, hp %d, paid %.5f of %.5f; "
                    "a recruit's goods %.5f, debit %.5f; hair wing share %d, %d of %d delivered, paid %.5f, debit %.5f\n",
                    wh.share, wh.delivered, wh.planned, wh.hp, wh.granted, wh.bill, wh.kit, wh.debit,
                    wr.share, wr.delivered, wr.planned, wr.granted, wr.debit);
        check(wh.kit > 0.0f && wh.hp == full / 2 + 8 * (full / 20) && wr.hp == full - 1,
              "R10c on a purse of 0.833 of the refill's haul and goods the half wing gets 8 whole recruits "
              "(+8/20 HP), each with his goods; the hair-short wing gets none and stays put");
        check(r.delivered == 22 && nat(f).air_recruits == pool0 - 22
                  && wh.delivered == 8 && wh.pool_drop == 8 && wr.delivered == 0 && wr.pool_drop == 0,
              "R10d conservation: on the road all 22 delivered and 22 taken; on the short purse 8 and 8, "
              "and 0 and 0 for the hair-short wing");
        const auto near_w = [](float a, float b, float bill) { return std::fabs(a - b) <= 1e-4f * std::max(1.0f, bill); };
        check(wh.planned == 10 && near_w(wh.granted, 8.0f * wh.bill / 10.0f, wh.bill)
                  && near_w(wh.debit, wh.granted + 8.0f * wh.kit, wh.bill)
                  && wr.planned == 1 && near_w(wr.granted, 0.0f, wr.bill) && near_w(wr.debit, 0.0f, wr.bill),
              "R10e the treasury pays exactly the 8 recruits' haul (8/10 of the bill) and their goods, and "
              "nothing for the men nobody received");
        check(nat(f).land_recruits == 0, "R10f a wing draws on the air pool only");

        fixture g; build(g);
        add_building(g, 0, building_type::inland_logistics_hub);
        lay_row_road(g, 0, 2);
        const entity_id far  = add_building(g, 9, building_type::airbase); // 7 tiles past the road (BL-1843: 6-tile reach)
        const entity_id near = add_building(g, 8, building_type::airbase); // 6 tiles past
        const entity_id w_far  = make_wing(g, far, full / 2);
        const entity_id w_near = make_wing(g, near, full / 2);
        nat(g).air_recruits = 1000;
        (void)wing_quarter(g);
        check(g.w.wings.at(w_near).hp_ppm == full && g.w.wings.at(w_far).hp_ppm == full / 2
                  && nat(g).air_recruits == 990,
              "R10g an airbase 6 tiles off its road refills whole; 7 off, nothing");

        fixture s; build(s);
        add_building(s, 0, building_type::inland_logistics_hub);
        lay_row_road(s, 0, 2); // BL-1843: a unit is supplied from a ROAD of its network, not a hub's cover
        const entity_id sb = add_building(s, 0, building_type::airbase);
        const entity_id a = make_wing(s, sb, full / 2);
        const entity_id b = make_wing(s, sb, full / 2);
        nat(s).air_recruits = 14;
        (void)wing_quarter(s);
        check(a < b && s.w.wings.at(a).hp_ppm == full && s.w.wings.at(b).hp_ppm == full / 2 + 4 * (full / 20)
                  && nat(s).air_recruits == 0,
              "R10h a short air pool (14) refills in ascending wing id: 10 to the first, 4 to the second");

        const auto twice = [&]() {
            fixture q; build(q);
            add_building(q, 0, building_type::inland_logistics_hub);
            lay_row_road(q, 0, 7);
            const entity_id b1 = add_building(q, 3, building_type::airbase);
            const entity_id b2 = add_building(q, 7, building_type::airbase);
            make_wing(q, b1, 300000); make_wing(q, b2, 610000); make_wing(q, b1, 999000);
            add_unit(q, 1, 20, 50);
            nat(q).air_recruits = 25; nat(q).land_recruits = 100;
            for (int k = 0; k < 4; ++k)
            {
                const std::vector<wing_refill> p = plan_wing_refills(q.w, reg);
                const std::vector<recruit_refill> lpn = plan_recruit_refills(q.w, reg);
                const lp_tick t = preview_supply_bills(q.w, reg, collect_supply_claims(q.w, reg, lpn, p));
                (void)apply_recruit_refills(q.w, lpn, t);
                (void)apply_wing_refills(q.w, reg, p, t);
            }
            return to_bytes(q.w);
        };
        check(twice() == twice(), "R10i determinism: four quarters of land and wing refills, twice, byte-identical");
    }

    // -----------------------------------------------------------------------
    std::printf("\nR11 - a dropped muster refunds its men (Ben, 2026-10-31)\n");
    {
        fixture f; build(f);
        const entity_id base = add_building(f, 5, building_type::military_base);
        const auto avail = available_rows(f.w, f.nation, campaign_roster_band_for(reg.era()));
        const uint16_t row = avail.empty() ? 0
            : static_cast<uint16_t>(avail.front() - unit_roster_table().data());
        const int H = hire_unit_recruits(row); // BL-1748: the class's recruits, above the 750 cap
        nat(f).land_recruits = H + 50;
        check(hire_unit(f, reg, 5, row) == corp_command_result::applied && nat(f).land_recruits == 50
                  && f.w.musters.size() == 1,
              "R11a the hire spends its recruits (" + std::to_string(H + 50) + " -> 50)");
        f.w.buildings.erase(base); // the base is lost mid-muster
        const float treasury = nat(f).treasury;
        advance_musters(f.w);
        check(f.w.musters.empty() && nat(f).land_recruits == H + 50 && f.w.units.empty(),
              "R11b the dropped muster returns its recruits, uncapped by the pool's cap of 750 (50 -> "
                  + std::to_string(H + 50) + ")");
        check(nat(f).treasury == treasury, "R11c credits stay as they are: no refund of money");

        fixture d; build(d);
        const entity_id db = add_building(d, 5, building_type::military_base);
        nat(d).land_recruits = H;
        const bool hired_d = hire_unit(d, reg, 5, row) == corp_command_result::applied && nat(d).land_recruits == 0;
        d.w.buildings.at(db).decommissioned = true;
        advance_musters(d.w);
        check(hired_d && d.w.musters.empty() && nat(d).land_recruits == H,
              "R11d a muster at a decommissioned base is dropped and refunded too");

        muster_order m;
        m.owner = f.nation; m.unit_type = row;
        nat(f).land_recruits = k_recruit_pool_max - 10;
        check(refund_muster_recruits(f.w, m) == 10 && nat(f).land_recruits == k_recruit_pool_max,
              "R11e a refund stops only at the save's pool ceiling (2^30)");
    }

    // -----------------------------------------------------------------------
    std::printf("\nR6 - bases carry no upkeep\n");
    {
        const building_economics& mb = reg.economics(building_type::military_base);
        const building_economics& ab = reg.economics(building_type::airbase);
        std::printf("      military base maintenance %.2f wage %.2f; airbase %.2f / %.2f\n",
                    mb.maintenance, mb.base_wage, ab.maintenance, ab.base_wage);
        check(mb.maintenance == 0.0f && mb.base_wage == 0.0f, "R6a a military base: no maintenance, no wage");
        check(ab.maintenance == 0.0f && ab.base_wage == 0.0f, "R6b an airbase: no maintenance, no wage");
        building_component b{};
        b.type = building_type::military_base;
        const building_opex o = compute_building_opex(b, mb, 1.0f, 1.0f, reg.idle_maintenance_floor());
        b.type = building_type::airbase;
        const building_opex o2 = compute_building_opex(b, ab, 1.0f, 1.0f, reg.idle_maintenance_floor());
        check(o.maintenance == 0.0f && o.wages == 0.0f && o2.maintenance == 0.0f && o2.wages == 0.0f,
              "R6c so a completed base's opex is zero");
    }

    // -----------------------------------------------------------------------
    std::printf("\nR7 - the save\n");
    {
        fixture f; build(f);
        const entity_id c = add_centre(f, 3, 5, /*carry=*/0);
        add_building(f, 5, building_type::military_base);
        add_building(f, 6, building_type::airbase);
        (void)recruit_quarter(f.w, reg);
        const std::string bytes = to_bytes(f.w);
        world back;
        const bool ok = from_bytes(bytes, back);
        check(ok && back.nations.at(f.nation).land_recruits == 50 && back.nations.at(f.nation).air_recruits == 20
                  && back.population_centres.at(c).recruit_heads_taken == 70,
              "R7a pools (50, 20) and the centre's carry (70) round-trip");
        check(ok && to_bytes(back) == bytes && back.state_hash(1) == f.w.state_hash(1),
              "R7b the loaded world re-writes byte-identical and hashes the same");
        check(f.w.state_hash(1) != [&] { world z = f.w; z.nations.at(f.nation).land_recruits = 0; return z.state_hash(1); }(),
              "R7c the pool is in the state hash");

        std::ostringstream o67(std::ios::binary);
        write_world_snapshot_pre_recruits(f.w, o67);
        const std::string v67 = o67.str();
        world old;
        const bool old_ok = from_bytes(v67, old);
        check(old_ok && old.nations.at(f.nation).land_recruits == 0 && old.nations.at(f.nation).air_recruits == 0
                  && old.population_centres.at(c).recruit_heads_taken == 0,
              "R7d a v71 stream reads, its pools empty and its carries 0");
        check(v67.size() + world_save_tail_bytes_after(k_world_save_version_pre_recruits, f.w) /* BL-1632: v72's recruits and every later section */ + world_save_kit_goods_bytes(f.w) /* BL-1422 */ == bytes.size()
                  && world_save_recruits_section_bytes(f.w) == 4 + 12 + 4 + 8,
              "R7e a v71 stream is today's less exactly the recruits section (28 bytes here) and v73's sea section");
        {
            std::ostringstream o(std::ios::binary);
            write_world_snapshot_pre_alarm(f.w, o);
            const std::string v67s = o.str();
            world w67;
            const bool ok67 = from_bytes(v67s, w67);
            check(ok67 && w67.nations.at(f.nation).land_recruits == 0
                      && v67s.size() + world_save_tail_bytes_after(k_world_save_version_pre_alarm, f.w) /* BL-1632: v68's Alarm and every later section */
                             + world_save_kit_goods_bytes(f.w) /* BL-1422 (v74) */
                             == bytes.size(),
                  "R7e2 a v67 stream reads with empty pools and is today's less the Alarm (v68), war (v69), embargo (v70), generation-capital (v71) recruits (v72) AND sea (v73) sections");
        }

        // Corrupt rows. The section ends where v73's sea section (empty here: its count) begins:
        // [n=1][id][land][air][m=1][cid][carry][sea n=0].
        const std::size_t rtail = bytes.size() - world_save_tail_bytes_after(k_world_save_version_recruits, f.w); // BL-1632: v73's sea section and every later one
        const std::size_t land_at = rtail - 8 - 4 - 8; // land is 8 bytes into the nation row
        {
            std::string bad = bytes;
            const int32_t neg = -1;
            std::memcpy(&bad[land_at], &neg, sizeof neg);
            world z;
            check(!from_bytes(bad, z) && z.nations.empty(), "R7f a negative pool is refused whole");
        }
        {
            std::string bad = bytes;
            const int32_t zero = 0;
            std::memcpy(&bad[land_at], &zero, sizeof zero);
            std::memcpy(&bad[land_at + 4], &zero, sizeof zero);
            world z;
            check(!from_bytes(bad, z) && z.nations.empty(), "R7g a nation row with both pools 0 is refused whole");
        }
        {
            std::string bad = bytes;
            const int32_t big = 1000;
            std::memcpy(&bad[rtail - 4], &big, sizeof big);
            world z;
            check(!from_bytes(bad, z) && z.nations.empty(), "R7h a centre carry of 1000 is refused whole");
        }
        {
            std::string bad = bytes;
            const entity_id ghost = 0x7FFFFFF0u;
            std::memcpy(&bad[rtail - 8], &ghost, sizeof ghost);
            world z;
            check(!from_bytes(bad, z) && z.nations.empty(), "R7i a carry naming no centre is refused whole");
        }
    }

    // -----------------------------------------------------------------------
    std::printf("\nR8 - determinism and the real step\n");
    {
        const auto run = [&]() {
            fixture f; build(f);
            add_centre(f, 3, 3); add_centre(f, 4, 3); add_centre(f, 25, 7);
            add_building(f, 5, building_type::military_base);
            add_building(f, 22, building_type::military_base);
            add_building(f, 6, building_type::airbase);
            add_building(f, 0, building_type::inland_logistics_hub);
            lay_row_road(f, 0, 2);
            add_unit(f, 1, 10, 50); add_unit(f, 2, 20, 50);
            for (int q = 0; q < 6; ++q)
            {
                (void)recruit_quarter(f.w, reg);
                (void)refill_quarter(f, reg);
            }
            return to_bytes(f.w);
        };
        check(run() == run(), "R8a six quarters of recruiting and refilling, twice: byte-identical");

        fixture f; build(f);
        add_centre(f, 3, 5);
        add_building(f, 5, building_type::military_base);
        add_building(f, 6, building_type::airbase);
        int64_t heads = 0;
        for (int m = 0; m < k_econ_ticks_per_quarter; ++m)
        {
            f.w.current_econ_tick = m; // as the sim loop stamps each step (campaign_settle, main)
            heads += run_economy_step(f.w, reg, /*spectating=*/false).recruitment.heads_taken;
        }
        std::printf("      after three economy steps: land %d air %d; report heads %lld\n",
                    nat(f).land_recruits, nat(f).air_recruits, static_cast<long long>(heads));
        check(nat(f).land_recruits == 50 && nat(f).air_recruits == 20 && heads == 70,
              "R8b three economy steps (a quarter of months) make the quarter's recruits");
    }

    // -----------------------------------------------------------------------
    std::printf("\nR9 - the loader rejects a bad recruits value\n");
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
        check(rejects("economy.military.recruits.land_per_base = -1"), "R9a a negative rate");
        check(rejects("economy.military.recruits.air_per_base = 2.5"), "R9b a fractional rate");
        check(rejects("economy.military.recruits.lp_per_recruit = 1/0"), "R9c an infinite LP cost");
        check(rejects("economy.military.recruits.sea_per_base = 3"), "R9d an unknown key");
        check(rejects("economy.military.air.classes.fighter.crew = -4"), "R9e a negative crew");
        check(rejects("economy.military.recruits.land_per_base = 1001"),
              "R9f a rate past the ceiling (1000 a base a quarter) is refused");
        check(rejects("economy.military.recruits.sea_per_port = 1001"),
              "R9f2 a sea rate past the same ceiling (1000 a port a quarter) is refused");
        check(rejects("economy.military.recruits.sea_per_port = -1"), "R9f3 a negative sea rate");
        {
            lua_state l;
            l.load("scripts/recipes.lua");
            l.load("scripts/economy.lua");
            l.state().safe_script("economy.military.recruits.sea_per_port = 1000");
            recipe_registry r;
            bool ok = true;
            try { r.load_from_lua(l); } catch (const std::exception&) { ok = false; }
            check(ok && r.military().recruits.sea_per_port == k_recruit_rate_max,
                  "R9g2 the sea ceiling itself (1000) loads");
        }
        {
            lua_state l;
            l.load("scripts/recipes.lua");
            l.load("scripts/economy.lua");
            l.state().safe_script("economy.military.recruits.land_per_base = 1000");
            recipe_registry r;
            bool ok = true;
            try { r.load_from_lua(l); } catch (const std::exception&) { ok = false; }
            check(ok && r.military().recruits.land_per_base == k_recruit_rate_max,
                  "R9g the ceiling itself (1000) loads");
        }
        check(rejects("economy.military.recruits.land_share_permille = 1001"), "R9h a share over the whole people");
        check(rejects("economy.military.recruits.air_share_permille = -1"), "R9h2 a negative share");
        check(rejects("economy.military.recruits.sea_share_permille = 2.5"), "R9h3 a fractional share");
        {
            // The limit is clamped to the save's pool ceiling, never wrapped, and a draw off
            // towns of the largest size a save holds stays exact.
            recipe_registry all = reg;
            military_capability_params mp = all.military();
            mp.recruits.land_share_permille = k_recruit_share_max_permille;
            mp.recruits.land_per_base = k_recruit_rate_max;
            all.set_military(mp);
            fixture f; build(f);
            add_centre(f, 3, std::numeric_limits<int32_t>::max());
            add_centre(f, 4, std::numeric_limits<int32_t>::max());
            check(recruit_cap(f.w, all, f.nation, recruit_theatre::land) == k_recruit_pool_max,
                  "R9i the whole of a four-trillion people: the limit is clamped to 2^30");
            for (int i = 0; i < 6000; ++i) add_building(f, 5, building_type::military_base);
            const int64_t before = nation_people_heads(f.w, f.nation);
            const recruitment_tick t = recruit_quarter(f.w, all);
            check(t.heads_taken == 6000000 && nat(f).land_recruits == 6000000
                      && before - nation_people_heads(f.w, f.nation) == 6000000,
                  "R9j six million drawn in a quarter off them, to the man");
        }
    }

    // -----------------------------------------------------------------------
    std::printf("\nR12 - ports make sea recruits (Ben, 2026-11-02)\n");
    {
        check(rp.sea_per_port == 20, "R12a the authored rate is 20 sea recruits a port a quarter");

        // Output per port, and the tick's row.
        fixture f; build(f);
        const entity_id big   = add_centre(f, 4, 5); // 5000 heads
        const entity_id small = add_centre(f, 3, 3);
        add_building(f, 5, building_type::port);
        check(recruit_quarter_output(f.w, reg, f.nation, recruit_theatre::sea) == 20
                  && recruit_cap(f.w, reg, f.nation, recruit_theatre::sea) == 160
                  && recruit_quarter_output(f.w, reg, f.nation, recruit_theatre::land) == 0,
              "R12b one port makes 20 sea recruits a quarter, held to the sea share of the people; it is no base");
        const recruitment_tick t = recruit_quarter(f.w, reg);
        std::printf("      sea %d land %d air %d; heads %lld; big carry %d small carry %d\n",
                    nat(f).sea_recruits, nat(f).land_recruits, nat(f).air_recruits,
                    static_cast<long long>(t.heads_taken), centre(f, big).recruit_heads_taken,
                    centre(f, small).recruit_heads_taken);
        check(recruit_pool(f.w, f.nation, recruit_theatre::sea) == 20 && nat(f).sea_recruits == 20
                  && nat(f).land_recruits == 0 && nat(f).air_recruits == 0 && t.heads_taken == 20,
              "R12c a quarter puts 20 into the sea pool, 20 heads taken, land and air untouched");
        check(t.nations.size() == 1 && t.nations[0].sea_made == 20 && t.nations[0].sea_short == 0
                  && t.nations[0].land_made == 0,
              "R12d the tick's row reports the sea theatre's 20, none short");
        add_building(f, 8, building_type::port);
        check(recruit_quarter_output(f.w, reg, f.nation, recruit_theatre::sea) == 40
                  && recruit_cap(f.w, reg, f.nation, recruit_theatre::sea) == 160,
              "R12e two ports make 40 into the ONE sea pool, the limit unmoved");

        fixture g; build(g);
        add_centre(g, 4, 5);
        add_building(g, 5, building_type::port, /*ticks=*/3);
        const entity_id dp = add_building(g, 6, building_type::port);
        g.w.buildings.at(dp).decommissioned = true;
        const entity_id sp = add_building(g, 7, building_type::port);
        g.w.buildings.at(sp).state_idle = true;
        const recruitment_tick tg = recruit_quarter(g.w, reg);
        check(nat(g).sea_recruits == 0 && tg.heads_taken == 0
                  && recruit_quarter_output(g.w, reg, g.nation, recruit_theatre::sea) == 0,
              "R12f a port under construction, idled, or idled by the state's funding makes none");

        // The towns' draw, exactly a base's.
        check(centre(f, big).recruit_heads_taken + centre(f, small).recruit_heads_taken == 20
                  && centre(f, big).recruit_heads_taken > centre(f, small).recruit_heads_taken
                  && centre(f, small).recruit_heads_taken > 0,
              "R12g the port draws on every town, the larger the more");
        fixture p; build(p);
        const entity_id pa = add_centre(p, 3, 5);
        const entity_id pb = add_centre(p, 25, 100); // the other province
        add_building(p, 5, building_type::port);
        add_building(p, 6, building_type::military_base);
        (void)recruit_quarter(p.w, reg);
        check(centre(p, pa).recruit_heads_taken + centre(p, pb).recruit_heads_taken == 70
                  && centre(p, pb).recruit_heads_taken > 60
                  && nat(p).land_recruits == 50 && nat(p).sea_recruits == 20,
              "R12h a port and a base draw 50 + 20 = 70 heads off one people");

        // Any owner nation: a second nation's port fills its own pool.
        fixture n2; build(n2);
        add_centre(n2, 3, 50); add_centre(n2, 25, 50);
        add_building(n2, 5, building_type::port);
        const entity_id other = n2.w.create_entity();
        nation_component oc{}; oc.name = "Others"; oc.treasury = 1000.0f;
        n2.w.nations[other] = oc;
        n2.w.set_tile_nation(tile(n2, 25), other);
        const entity_id op = n2.w.create_entity();
        building_component ob{}; ob.tile = tile(n2, 25); ob.type = building_type::port;
        n2.w.buildings[op] = ob;
        n2.w.nations.at(other).state_assets.push_back(op);
        (void)recruit_quarter(n2.w, reg);
        check(nat(n2).sea_recruits == 20 && n2.w.nations.at(other).sea_recruits == 20
                  && recruit_cap(n2.w, reg, other, recruit_theatre::sea) == 1000,
              "R12k a port of any owner nation fills that nation's own sea pool, off its own towns");

        // The cap.
        fixture c; build(c);
        const entity_id cc = add_centre(c, 3, 15);
        add_building(c, 5, building_type::port);
        int quarters = 0;
        while (nat(c).sea_recruits < recruit_cap(c.w, reg, c.nation, recruit_theatre::sea) && quarters < 100)
        {
            (void)recruit_quarter(c.w, reg);
            ++quarters;
        }
        const int carry_full = centre(c, cc).recruit_heads_taken;
        const recruitment_tick tc = recruit_quarter(c.w, reg);
        check(quarters == 15 && nat(c).sea_recruits == 300,
              "R12l an empty sea pool fills to 2% of 15,000 people, 300, in 15 quarters (" + std::to_string(quarters) + ")");
        check(nat(c).sea_recruits == 300 && tc.heads_taken == 0 && centre(c, cc).recruit_heads_taken == carry_full,
              "R12m a full sea pool takes no more: no recruit, no head");
        nat(c).sea_recruits = 1000;
        (void)recruit_quarter(c.w, reg);
        check(nat(c).sea_recruits == 1000, "R12n a sea pool above its cap is never cut");

        // Nothing spends it: a hire, a wing, a land refill, a wing's plan, a refund.
        fixture s; build(s);
        add_building(s, 0, building_type::inland_logistics_hub);
        lay_row_road(s, 0, 2);
        add_building(s, 5, building_type::military_base);
        add_building(s, 6, building_type::airbase);
        add_building(s, 7, building_type::port);
        add_unit(s, 1, 10, 50);
        nat(s).land_recruits = 1500; nat(s).air_recruits = 200; nat(s).sea_recruits = 250; // BL-1748: a hire is 1000
        const auto avail = available_rows(s.w, s.nation, campaign_roster_band_for(reg.era()));
        const uint16_t row = avail.empty() ? 0
            : static_cast<uint16_t>(avail.front() - unit_roster_table().data());
        const corp_command_result hu = hire_unit(s, reg, 5, row);
        const corp_command_result hw = hire_wing(s, reg, 6, 0);
        const refill_result rr = refill_quarter(s, reg);
        muster_order m; m.owner = s.nation; m.unit_type = row;
        (void)refund_muster_recruits(s.w, m);
        std::printf("      after hire, wing, refill (%d) and refund: land %d air %d sea %d\n", rr.delivered,
                    nat(s).land_recruits, nat(s).air_recruits, nat(s).sea_recruits);
        check(hu == corp_command_result::applied && hw == corp_command_result::applied && rr.delivered > 0
                  && nat(s).sea_recruits == 250,
              "R12o a unit hire, a wing hire, a land refill and a muster refund leave the sea pool alone");
        nat(s).land_recruits = 0; nat(s).air_recruits = 0;
        check(hire_unit_check(s.w, reg, s.nation, tile(s, 5), row) == corp_command_result::rejected_no_recruits
                  && hire_wing_check(s.w, reg, s.nation, tile(s, 6), 0) == corp_command_result::rejected_no_recruits,
              "R12p an empty land or air pool is refused even with 250 sea recruits held");

        // The real step: ports fill the pool to its cap and it stops there.
        fixture r; build(r);
        add_centre(r, 3, 10);
        add_building(r, 5, building_type::port);
        int first = -1;
        for (int q = 0; q < 48; ++q)
        {
            r.w.current_econ_tick = q; // as the sim loop stamps each step
            (void)run_economy_step(r.w, reg, /*spectating=*/false);
            if (q == k_econ_ticks_per_quarter - 1) first = nat(r).sea_recruits;
        }
        std::printf("      economy steps: after 3 sea %d, after 48 sea %d\n", first, nat(r).sea_recruits);
        check(first == 20 && nat(r).sea_recruits < 320
                  && nat(r).sea_recruits >= recruit_cap(r.w, reg, r.nation, recruit_theatre::sea),
              "R12q three economy steps make the port's quarter of 20, and 48 months stop at the share, short of 320");

        // The save (v73).
        fixture v; build(v);
        add_centre(v, 3, 5);
        add_building(v, 5, building_type::military_base);
        add_building(v, 6, building_type::port);
        (void)recruit_quarter(v.w, reg);
        const std::string bytes = to_bytes(v.w);
        world back;
        const bool ok = from_bytes(bytes, back);
        check(ok && back.nations.at(v.nation).sea_recruits == 20 && back.nations.at(v.nation).land_recruits == 50
                  && to_bytes(back) == bytes && back.state_hash(1) == v.w.state_hash(1),
              "R12r the sea pool (20) round-trips; the reload re-writes byte-identical and hashes the same");
        check(v.w.state_hash(1) != [&] { world z = v.w; z.nations.at(v.nation).sea_recruits = 0; return z.state_hash(1); }(),
              "R12s the sea pool is in the state hash");
        check(world_save_sea_recruits_section_bytes(v.w) == 4 + 8, "R12t the sea section is 12 bytes here");
        std::ostringstream o72(std::ios::binary);
        write_world_snapshot_pre_sea_recruits(v.w, o72);
        const std::string v72 = o72.str();
        world old;
        const bool old_ok = from_bytes(v72, old);
        check(old_ok && old.nations.at(v.nation).sea_recruits == 0 && old.nations.at(v.nation).land_recruits == 50
                  && v72.size() + world_save_tail_bytes_after(k_world_save_version_pre_sea_recruits, v.w) /* BL-1632: v73's sea section and every later one */ + world_save_kit_goods_bytes(v.w) /* BL-1422: v72 is 49 wide */ == bytes.size(),
              "R12u a v72 stream reads, its sea pool empty (land kept), and is today's less exactly the sea section");
        {
            std::ostringstream o(std::ios::binary);
            write_world_snapshot_pre_recruits(v.w, o);
            world w71;
            check(from_bytes(o.str(), w71) && w71.nations.at(v.nation).sea_recruits == 0
                      && w71.nations.at(v.nation).land_recruits == 0,
                  "R12v a v71 stream reads with every pool empty, sea included");
        }
        // The sea section's tail: [n=1][id][sea], then BL-1480's v75 refusals section and
        // every later one (BL-1632).
        const std::size_t sea_at = bytes.size() - world_save_tail_bytes_after(k_world_save_version_sea_recruits, v.w) - 4;
        const auto refused = [&](std::size_t at, int32_t v32) {
            std::string bad = bytes;
            std::memcpy(&bad[at], &v32, sizeof v32);
            world z;
            return !from_bytes(bad, z) && z.nations.empty();
        };
        check(refused(sea_at, 0), "R12w a sea row holding 0 is refused whole");
        check(refused(sea_at, -5), "R12x a negative sea pool is refused whole");
        check(refused(sea_at, (1 << 30) + 1), "R12y a sea pool past 2^30 is refused whole");
        check(refused(sea_at - 4, static_cast<int32_t>(0x7FFFFFF0)), "R12z a sea row naming no nation is refused whole");

        // Determinism.
        const auto run = [&]() {
            fixture q; build(q);
            add_centre(q, 3, 3); add_centre(q, 4, 3); add_centre(q, 25, 7);
            add_building(q, 5, building_type::port);
            add_building(q, 22, building_type::port);
            add_building(q, 6, building_type::military_base);
            add_building(q, 23, building_type::airbase);
            for (int k = 0; k < 20; ++k)
                (void)recruit_quarter(q.w, reg);
            return to_bytes(q.w);
        };
        check(run() == run(), "R12aa twenty quarters of ports and bases recruiting, twice: byte-identical");
    }

    std::printf("\nrecruits_harness: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
