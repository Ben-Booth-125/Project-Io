// ---------------------------------------------------------------------------
// space_effects_harness — the orbital market, BL-1586 (satellite roles),
// BL-1584 (station module effects)
// ---------------------------------------------------------------------------
// docs/economy/SPACE_ASSETS.md § Satellites, § Space stations, § The orbital market.
// A hand-built fixture: a star, a home planet at 1.0 AU, its moon (a 32x16 grid,
// eight survey regions, hidden), a far planet, and two nations on the home
// planet with one home market. Assets are STAGED by writing node and state
// directly — the launch path is another lane's. Rows:
//
//   M1  the orbital market: opens with a body's first station at the home market's base
//       prices, closes with its last; a glut falls, a wanted empty shelf climbs; a station
//       buys orbit first.
//   L1  Life support buys rations x crew off the home shelf at the posted price;
//       an empty shelf (or treasury) starves the station: its crewed modules stop
//       for the step. Water is drawn too when a shelf has it, and its lack starves nobody.
//   F1  a Microgravity factory buys a silicon lot and sells an orbital crystals
//       lot onto the orbital market, owed at the next clear;
//       an empty silicon shelf idles it with nothing moved.
//   S1  a Survey satellite maps its body, covered or not: hidden -> scanning,
//       four regions a quarter until mapped whole (not surveyed: that
//       needs prospecting, BL-1600).
//   N1  a Navigation satellite's factor: 0.9 for its owner on its body, 1 for
//       another nation, another body, or an asset not active.
//   N2  ...wired: on a GENERATED world, an intra-body trade leg priced for a
//       nation costs less once it has an active Navigation satellite at home,
//       by no more than the 10% of its haul; another nation's leg is unchanged.
//   V1  an Observation satellite lifts the vision fog covered or not, only
//       for its owner.
//   A1  the activity fog: a cold route reads known_stale; with an ACTIVE Comms
//       satellite AND Communication Satellites held it reads visible; either
//       alone does not. world.cpp's twin agrees with space_comms_lifts_activity_fog.
//   Z1  a world with no space assets: the step changes nothing (hash equal).
//   D1  two fixtures driven identically end with equal hash and equal stream.
//
// Build: node tools/verify/build_harness.js space_effects_harness --run
// ---------------------------------------------------------------------------

#include "world/hard_coded_world.hpp"
#include "world/nation_tech.hpp"
#include "world/recipe_registry.hpp"
#include "world/supply_system.hpp"
#include "world/orbital_graph.hpp"
#include "world/space_assets.hpp"
#include "world/orbital_market.hpp"
#include "world/space_effects.hpp"
#include "world/stations.hpp"
#include "world/survey_system.hpp"
#include "world/world.hpp"
#include "world/world_save.hpp"

#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>
#include <sstream>
#include <string>

namespace {

int g_fail = 0;
int g_pass = 0;

void check(bool ok, const char* row, const std::string& what)
{
    std::printf("  [%s] %s %s\n", ok ? "PASS" : "FAIL", row, what.c_str());
    if (ok) ++g_pass; else ++g_fail;
}

std::string fmt(const char* f, ...)
{
    char buf[600];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}

std::string to_bytes(const world& w)
{
    std::ostringstream os(std::ios::binary);
    write_world_snapshot(w, os);
    return os.str();
}

struct fixture
{
    world     w;
    entity_id star = null_entity, home = null_entity, moon = null_entity, far = null_entity;
    entity_id a = null_entity, b = null_entity, market = null_entity;
};

entity_id add_body(world& w, const char* name, body_type t, entity_id parent, float au, int gw, int gh)
{
    const entity_id id = w.create_entity();
    body_component bc;
    bc.name = name;
    bc.type = t;
    bc.parent = parent;
    bc.orbital_radius_au = au;
    bc.orbital_angle_rad = 0.0f;
    bc.grid_width = gw;
    bc.grid_height = gh;
    bc.survey = {};
    w.bodies.emplace(id, bc);
    return id;
}

constexpr std::size_t k_rations = static_cast<std::size_t>(resource_type::food_rations);
constexpr std::size_t k_silicon = static_cast<std::size_t>(resource_type::silicon);
constexpr std::size_t k_elec    = static_cast<std::size_t>(resource_type::computers);
constexpr std::size_t k_crystal = static_cast<std::size_t>(resource_type::orbital_crystals); // BL-1893

void build(fixture& f)
{
    world& w = f.w;
    f.star = add_body(w, "Star", body_type::star, null_entity, 0.0f, 0, 0);
    f.home = add_body(w, "Home", body_type::planet, null_entity, 1.0f, 0, 0);
    f.moon = add_body(w, "Moon", body_type::moon, f.home, 0.0026f, 32, 16);
    f.far  = add_body(w, "Far", body_type::planet, null_entity, 2.0f, 16, 16);
    w.star_body = f.star;
    w.home_body = f.home;
    w.bodies.at(f.home).survey.phase = survey_phase::surveyed;
    for (entity_id* n : {&f.a, &f.b})
    {
        *n = w.create_entity();
        nation_component nc;
        nc.name = (n == &f.a) ? "Alpha" : "Beta";
        nc.treasury = 10000.0f;
        w.nations.emplace(*n, nc);
    }
    w.player_entity = f.a;

    f.market = w.create_entity();
    market_component mc{};
    mc.body = f.home;
    mc.base_price[k_rations] = 13.6f;
    mc.base_price[k_silicon] = 9.6f;
    mc.base_price[k_elec]    = 41.6f;
    mc.base_price[k_crystal] = 38.7f; // BL-1893: the fixture's 3x scale of 12.9
    mc.inventory[k_rations]  = 100.0f;
    mc.inventory[k_silicon]  = 100.0f;
    w.markets.emplace(f.market, mc);
}

entity_id stage_sat(world& w, entity_id owner, orbital_node node,
                    space_asset_state state = space_asset_state::active)
{
    const entity_id id = w.create_entity();
    space_asset a;
    a.id = id;
    a.owner = owner;
    a.cls = space_asset_class::satellite;
    a.dest = {node.body, space_slot::orbit};
    a.state = state;
    a.node = node;
    w.space_assets.emplace(id, a);
    return id;
}

/// Stage a station at @p node: a core with @p core_crew aboard and one module per
/// kind in @p kinds, each in place in the next free slot. Returns the station id.
entity_id stage_station(world& w, entity_id owner, orbital_node node, int core_crew,
                        std::initializer_list<station_module_kind> kinds,
                        space_asset_state module_state = space_asset_state::active)
{
    const entity_id core = w.create_entity();
    space_station st;
    st.id = core;
    st.owner = owner;
    st.core = core;
    st.node = node;
    st.level = 0;
    st.slots.assign(static_cast<std::size_t>(st.width() * st.height()), null_entity);
    st.slots[static_cast<std::size_t>(st.centre())] = core;

    space_asset c;
    c.id = core;
    c.owner = owner;
    c.cls = space_asset_class::station_core;
    c.state = space_asset_state::active;
    c.node = node;
    c.station = core;
    c.station_slot = static_cast<int16_t>(st.centre());
    c.crew = core_crew;
    w.space_assets.emplace(core, c);

    int slot = 0;
    for (const station_module_kind k : kinds)
    {
        if (slot == st.centre())
            ++slot;
        const entity_id mid = w.create_entity();
        space_asset m;
        m.id = mid;
        m.owner = owner;
        m.cls = space_asset_class::station_module;
        m.state = module_state;
        m.node = node;
        m.station = core;
        m.station_slot = static_cast<int16_t>(slot);
        m.module = static_cast<uint8_t>(k);
        w.space_assets.emplace(mid, m);
        st.slots[static_cast<std::size_t>(slot)] = mid;
        ++slot;
    }
    w.stations.emplace(core, st);
    return core;
}

const recipe_registry k_reg{};

space_effects_report step(world& w, int tick = 1)
{
    w.current_econ_tick = tick;
    run_orbital_markets(w, k_reg);
    space_effects_report r;
    run_space_effects(w, space_effects_params{}, station_params{}, 1.5f, tick, &r);
    return r;
}

// BL-1642 (the monthly tick): a module's figures are per MONTH, a third of the quarter's.
// The rows read them off the params the step runs on, not a quarter's hand-typed number.
const space_effects_params k_p{};

constexpr std::size_t k_water = static_cast<std::size_t>(resource_type::water);

void rows_market()
{
    std::printf("\nM the orbital market\n");
    fixture f; build(f);
    run_orbital_markets(f.w, k_reg);
    check(f.w.orbital_markets.empty(), "M1", "no station: no market");
    const orbital_node low{f.home, orbital_node_kind::low_orbit};
    const entity_id s = stage_station(f.w, f.a, low, 2, {station_module_kind::power});
    run_orbital_markets(f.w, k_reg);
    check(f.w.orbital_markets.size() == 1 && f.w.orbital_markets.count(f.home) == 1
              && f.w.orbital_markets.at(f.home).price[k_crystal] == 38.7f && f.w.markets.count(f.home) == 0, "M1b",
          "the first station opens its body's, at the home market's base prices");
    const float earned = orbital_sell(f.w, f.b, f.home, resource_type::orbital_crystals, 10.0f);
    check(std::fabs(earned - 387.0f) < 0.01f && f.w.orbital_sales.at(f.b) == earned
              && f.w.nations.at(f.b).treasury == 10000.0f, "M2", "any nation sells there; the credits are owed, not paid");
    check(orbital_sell(f.w, f.a, f.home, resource_type::computers, 10.0f) == 0.0f, "M2b", "a good it does not trade sells for nothing");
    for (int i = 0; i < 24; ++i) run_orbital_markets(f.w, k_reg);
    const float glut = f.w.orbital_markets.at(f.home).price[k_crystal];
    check(glut < 38.7f, "M3", fmt("stock nobody buys falls: 38.70 -> %.2f", glut));
    for (int i = 0; i < 24; ++i)
    {
        (void)orbital_buy(f.w, f.a, f.home, resource_type::silicon, 5.0f, 1.5f);
        run_orbital_markets(f.w, k_reg);
    }
    const market_component& m = f.w.orbital_markets.at(f.home);
    check(m.price[k_silicon] > 9.6f && f.w.nations.at(f.a).treasury == 10000.0f, "M3b",
          fmt("wanted and never there, silicon climbs: 9.60 -> %.2f, nothing paid", m.price[k_silicon]));
    f.w.space_assets.erase(s);
    f.w.stations.erase(s);
    run_orbital_markets(f.w, k_reg);
    check(f.w.orbital_markets.empty(), "M4", "it closes with the last station");
}

void rows_life_support()
{
    std::printf("\nL life support\n");
    fixture f; build(f);
    stage_station(f.w, f.a, {f.home, orbital_node_kind::low_orbit}, 2,
                  {station_module_kind::power, station_module_kind::life_support,
                   station_module_kind::defence});
    const float t0 = f.w.nations.at(f.a).treasury;
    const auto r = step(f.w);
    const float drawn = 100.0f - f.w.markets.at(f.market).inventory[k_rations];
    const float paid  = t0 - f.w.nations.at(f.a).treasury;
    const float want_drawn = 2.0f * k_p.rations_per_crew;
    check(r.stations_fed == 1 && std::fabs(drawn - want_drawn) < 1e-4f && std::fabs(r.rations_bought - want_drawn) < 1e-6f,
          "L1", fmt("rations drawn = crew aboard x rations_per_crew: %.4f (want %.4f)", drawn, want_drawn));
    check(std::fabs(paid - want_drawn * 13.6f) < 0.01f && std::fabs(r.rations_spent - want_drawn * 13.6f) < 0.001f, "L1b",
          fmt("paid at the posted price: %.2f (want %.2f)", paid, want_drawn * 13.6f));
    f.w.markets.at(f.market).inventory[k_rations] = 0.0f;
    const float t1 = f.w.nations.at(f.a).treasury;
    const auto r2 = step(f.w, 2);
    check(r2.stations_starved == 1 && f.w.nations.at(f.a).treasury == t1, "L1d", "an empty shelf starves the station: no debit");
    {
        // The orbital shelf is bought before the home one, and water is drawn beside the rations.
        fixture o; build(o);
        stage_station(o.w, o.a, {o.home, orbital_node_kind::low_orbit}, 2,
                      {station_module_kind::power, station_module_kind::life_support});
        o.w.markets.at(o.market).base_price[k_water] = 1.0f;
        o.w.markets.at(o.market).inventory[k_water] = 50.0f;
        run_orbital_markets(o.w, k_reg);
        o.w.orbital_markets.at(o.home).inventory[k_rations] = 5.0f;
        const auto ro = step(o.w);
        check(ro.stations_fed == 1 && o.w.markets.at(o.market).inventory[k_rations] == 100.0f
                  && std::fabs(o.w.orbital_markets.at(o.home).inventory[k_rations] - (5.0f - want_drawn)) < 1e-4f, "L2",
              "rations in orbit are bought before the home shelf's");
        check(std::fabs(o.w.markets.at(o.market).inventory[k_water] - (50.0f - want_drawn)) < 1e-4f, "L2b",
              "it draws as much water, from the ground while orbit has none");
    }

    fixture g; build(g);
    stage_station(g.w, g.a, {g.home, orbital_node_kind::low_orbit}, 2,
                  {station_module_kind::power, station_module_kind::life_support, station_module_kind::defence});
    g.w.nations.at(g.a).treasury = 1.0f;
    const auto r3 = step(g.w);
    check(r3.stations_starved == 1 && g.w.markets.at(g.market).inventory[k_rations] == 100.0f
              && g.w.nations.at(g.a).treasury == 1.0f, "L1f", "a treasury that cannot pay starves it too, nothing drawn");

    fixture h; build(h);
    stage_station(h.w, h.a, {h.home, orbital_node_kind::low_orbit}, 2,
                  {station_module_kind::power, station_module_kind::defence});
    const auto r4 = step(h.w);
    check(r4.stations_fed == 0 && h.w.markets.at(h.market).inventory[k_rations] == 100.0f, "L1g",
          "no Life support module: no rations bought (the core's own life support needs none)");
}

void rows_factory()
{
    std::printf("\nF microgravity factory\n");
    fixture f; build(f);
    // crew need 1 + 2 = 3: habitation for room, life support for life.
    stage_station(f.w, f.a, {f.home, orbital_node_kind::low_orbit}, 3,
                  {station_module_kind::power, station_module_kind::habitation,
                   station_module_kind::life_support, station_module_kind::microgravity_factory});
    const float t0 = f.w.nations.at(f.a).treasury;
    const auto r = step(f.w);
    const market_component& m = f.w.markets.at(f.market);
    const market_component& o = f.w.orbital_markets.at(f.home);
    const float in_lot = k_p.factory_input_lot, out_lot = k_p.factory_output_lot;
    const float want = -3.0f * k_p.rations_per_crew * 13.6f - in_lot * 9.6f;
    check(r.factory_runs == 1 && std::fabs(m.inventory[k_silicon] - (100.0f - in_lot)) < 1e-4f
              && std::fabs(o.inventory[k_crystal] - out_lot) < 1e-4f, "F1",
          fmt("a lot of %.2f silicon bought, %.2f orbital crystals sold (shelf %.2f / %.2f)",
              in_lot, out_lot, m.inventory[k_silicon], o.inventory[k_crystal]));
    check(std::fabs((f.w.nations.at(f.a).treasury - t0) - want) < 0.01f
              && std::fabs(f.w.orbital_sales.at(f.a) - out_lot * 38.7f) < 0.01f, "F1b",
          fmt("treasury pays rations + input, the output owed at the next clear, at posted prices: %.2f", f.w.nations.at(f.a).treasury - t0));

    f.w.markets.at(f.market).inventory[k_silicon] = 0.0f;
    const float elec_before = f.w.orbital_markets.at(f.home).inventory[k_crystal];
    const auto r2 = step(f.w, 2);
    check(r2.factory_runs == 0 && elec_before > 0.0f && f.w.orbital_markets.at(f.home).inventory[k_crystal] == elec_before, "F1c",
          "no silicon on the shelf: the factory idles, nothing sold");
}

void rows_survey()
{
    std::printf("\nS survey satellite\n");
    {
        fixture f; build(f);
        stage_sat(f.w, f.a, {f.moon, orbital_node_kind::low_orbit});
        // BL-1801 (NR-1284): no comms satellite at the moon - it maps anyway.
        const auto r = step(f.w);
        const survey_state& s = f.w.bodies.at(f.moon).survey;
        check(r.survey_regions == quarter_count_this_tick(space_effects_params{}.survey_regions_per_quarter, 1)
                  && r.survey_regions > 0 && s.phase == survey_phase::scanning && s.regions_total == 8, "S1",
              fmt("out of coverage it maps anyway: hidden -> scanning, %d of %d regions", s.regions_done,
                  s.regions_total));
        int mapped = r.survey_regions;
        int t = 2;
        for (; t < 3 + 3 * 8 && mapped < 8; ++t)
            mapped += step(f.w, t).survey_regions;
        check(mapped == 8, "S1b", fmt("its quarters map the moon's 8 regions (%d)", mapped));
        // BL-1600: mapping alone never surveys a body - prospecting must follow.
        const survey_state& s3 = f.w.bodies.at(f.moon).survey;
        check(s3.phase == survey_phase::scanning && s3.regions_done == 8
                  && s3.ticks_remaining == k_survey_ticks_orbit_mapped
                  && !survey_body_surveyed_for(f.w, f.a, f.moon), "S1c",
              "the last region maps it whole; not surveyed until prospected");
        const auto r4 = step(f.w, t);
        check(r4.survey_regions == 0, "S1d", "a fully mapped body maps nothing more");
    }
}

void rows_reads()
{
    std::printf("\nN navigation / V observation / A activity fog\n");
    {
        fixture f; build(f);
        check(space_navigation_factor(f.w, f.a, f.home) == 1.0f, "N1", "no satellite: factor 1");
        stage_sat(f.w, f.a, {f.home, orbital_node_kind::high_orbit});
        check(space_navigation_factor(f.w, f.a, f.home) == 0.9f, "N1b", "an active Navigation satellite: 0.9 on its body");
        check(space_navigation_factor(f.w, f.b, f.home) == 1.0f && space_navigation_factor(f.w, f.a, f.moon) == 1.0f,
              "N1c", "1 for another nation, 1 on another body");
        stage_sat(f.w, f.a, {f.home, orbital_node_kind::low_orbit});
        check(space_navigation_factor(f.w, f.a, f.home) == 0.9f, "N1d", "two do not stack");
        fixture g; build(g);
        stage_sat(g.w, g.a, {g.home, orbital_node_kind::high_orbit},
                  space_asset_state::decaying);
        check(space_navigation_factor(g.w, g.a, g.home) == 1.0f, "N1e", "a decaying one: factor 1");
    }
    {
        fixture f; build(f);
        stage_sat(f.w, f.a, {f.moon, orbital_node_kind::low_orbit});
        // BL-1801 (NR-1284): no coverage gate - the fog lifts wherever the satellite is.
        check(space_observation_lifts_vision(f.w, f.a, f.moon), "V1", "out of coverage: the fog lifts over the moon");
        stage_sat(f.w, f.a, {f.moon, orbital_node_kind::high_orbit});
        check(space_observation_lifts_vision(f.w, f.a, f.moon), "V1b", "in coverage too");
        check(!space_observation_lifts_vision(f.w, f.b, f.moon) && !space_observation_lifts_vision(f.w, f.a, f.home),
              "V1c", "for its owner only, over its body only");
    }
    {
        fixture f; build(f);
        trade_route tr;
        tr.body_a = f.home;
        tr.body_b = f.moon;
        tr.corp = f.a;
        tr.last_tick = 0;
        f.w.trade_routes.push_back(tr);
        const int now = 10000;
        const auto vis = [&] { return body_activity_visibility(f.w, f.moon, now); };
        check(vis() == activity_vis::known_stale, "A1", "a cold route: known_stale");
        check(!space_comms_lifts_activity_fog(f.w, f.a), "A1b", "no satellite lifts nothing");
        stage_sat(f.w, f.a, {f.home, orbital_node_kind::high_orbit});
        check(vis() == activity_vis::visible && space_comms_lifts_activity_fog(f.w, f.a), "A1d",
              "a satellite, and no other technology: the market it trades with reads visible (world.cpp twin agrees)");
        check(body_activity_visibility(f.w, f.far, now) == activity_vis::unknown, "A1e",
              "a body it does not trade with stays unknown");
    }
}

void row_navigation_generated()
{
    std::printf("\nN2 navigation on a generated world\n");
    world w = make_hard_coded_world();
    recipe_registry reg;
    const logistics_nodes nodes = collect_logistics_nodes(w);
    std::vector<entity_id> mk;
    for (const auto& [mid, mc] : w.markets)
        if (mc.body == w.home_body && mc.centre_tile != null_entity)
            mk.push_back(mid);
    const std::size_t ri = static_cast<std::size_t>(resource_type::food_rations);
    entity_id nat = null_entity, other = null_entity, m1 = null_entity, m2 = null_entity;
    float before = 0.0f, other_before = 0.0f;
    for (const auto& [nid, nc] : w.nations)
    {
        (void)nc;
        for (std::size_t i = 0; i + 1 < mk.size() && m1 == null_entity; ++i)
        {
            const convoy_leg l = price_trade_leg(w, reg, nodes, nid, mk[i], mk[i + 1], ri, 10.0f);
            if (l.viable && l.cost > 0.0f)
            {
                nat = nid; m1 = mk[i]; m2 = mk[i + 1]; before = l.cost;
            }
        }
        if (nat != null_entity)
            break;
    }
    for (const auto& [nid, nc] : w.nations)
    {
        (void)nc;
        if (nid == nat || m1 == null_entity)
            continue;
        const convoy_leg l = price_trade_leg(w, reg, nodes, nid, m1, m2, ri, 10.0f);
        if (l.viable) { other = nid; other_before = l.cost; break; }
    }
    check(nat != null_entity, "N2", fmt("found a viable intra-body leg: %.4f credits", before));
    if (nat == null_entity)
        return;
    stage_sat(w, nat, {w.home_body, orbital_node_kind::high_orbit});
    const convoy_leg after = price_trade_leg(w, reg, nodes, nat, m1, m2, ri, 10.0f);
    check(after.viable && after.cost < before && after.cost >= 0.9f * before - 1e-4f, "N2b",
          fmt("with a Navigation satellite: %.4f -> %.4f (x%.4f)", before, after.cost, after.cost / before));
    if (other != null_entity)
    {
        const convoy_leg o = price_trade_leg(w, reg, nodes, other, m1, m2, ri, 10.0f);
        check(o.viable && o.cost == other_before, "N2c", fmt("another nation's leg unchanged: %.4f", o.cost));
    }
}

void programme(fixture& f)
{
    world& w = f.w;
    stage_sat(w, f.a, {f.moon, orbital_node_kind::low_orbit});
    stage_sat(w, f.a, {f.moon, orbital_node_kind::high_orbit});
    stage_station(w, f.a, {f.home, orbital_node_kind::low_orbit}, 3,
                  {station_module_kind::power, station_module_kind::habitation, station_module_kind::life_support,
                   station_module_kind::dock});
    stage_station(w, f.b, {f.moon, orbital_node_kind::l4}, 3,
                  {station_module_kind::power, station_module_kind::habitation, station_module_kind::life_support,
                   station_module_kind::microgravity_factory});
    for (int t = 1; t <= 6; ++t)
        step(w, t);
}

void rows_inert_and_determinism()
{
    std::printf("\nZ inert / D determinism\n");
    {
        fixture f; build(f);
        const std::uint64_t h0 = f.w.state_hash(0);
        const std::string b0 = to_bytes(f.w);
        const auto r = step(f.w);
        check(f.w.state_hash(0) == h0 && to_bytes(f.w) == b0 && r.stations_fed == 0, "Z1",
              "no space assets: the step changes nothing");
    }
    fixture x; build(x); programme(x);
    fixture y; build(y); programme(y);
    check(x.w.state_hash(0) == y.w.state_hash(0) && to_bytes(x.w) == to_bytes(y.w), "D1",
          fmt("two identical programmes: equal hash %016llx and stream",
              static_cast<unsigned long long>(x.w.state_hash(0))));
    const body_survey_knowledge* xk = survey_knowledge_of(x.w, x.a, x.moon);
    check(xk != nullptr && xk->regions_mapped == xk->regions_total && !x.w.orbital_sales.empty(), "D1b",
          "the programme did something (moon mapped, crystals sold in orbit)");
}

} // namespace

int main()
{
    std::printf("space_effects_harness — BL-1587 / BL-1586 / BL-1584\n");
    rows_market();
    rows_life_support();
    rows_factory();
    rows_survey();
    rows_reads();
    row_navigation_generated();
    rows_inert_and_determinism();
    std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
