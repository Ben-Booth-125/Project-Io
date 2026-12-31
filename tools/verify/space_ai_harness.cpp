// ---------------------------------------------------------------------------
// space_ai_harness — BL-1589 (rival space AI), the headless proof
// ---------------------------------------------------------------------------
// docs/ai/AI_OPPONENT.md § 11, "Rival nations go to space as the player does"
// (Ben, 2026-11-10); docs/economy/SPACE_ASSETS.md § Launching, § Satellites,
// § Space stations. A hand-built fixture: a star and a home planet at 1.0 AU,
// three nations on it — two rivals and the player's — each staged to launch
// (space_fixture.hpp: every Digitisation node held, a staffed Launchpad, a
// stocked home shelf). Rows:
//
//   P1  LAUNCH: a keyed, funded rival's first pick is a comms satellite to its
//       home low orbit, applied through the seam: one satellite, the
//       treasury debited exactly the pick's quoted cost.
//   P2  ORDER: then a station core, then modules in the target layout's order.
//   P3  ONE A QUARTER: over twenty quarters no rival gains more than one asset
//       (satellite, core or module) in any quarter, and every acting pick
//       names exactly one asset gained.
//   P4  NEVER THE PLAYER: the player's nation, keyed, funded and padded, owns
//       nothing in space, its treasury and pool untouched, and no pick row
//       names it.
//   P5  NO KEYS: a rival holding no node takes no action (no_rocketry), and the
//       world hashes exactly as before the pass.
//   P6  NO PAD / RESERVE / CREW: each wall is reported and touches nothing.
//   P7  SETTLE: before the research age opens the pass does nothing.
//   P8  DETERMINISM: two fixtures driven identically end with equal state_hash
//       and byte-identical snapshots.
//   P9  THROUGH THE STEP: run_nation_step files the picks on economy_report.
//
// BL-1615 (rival space groundwork), on a second fixture: three nations owning
// roaded land on the home planet, no pads, no keys (score_nation_space_ground):
//   G1  PAD: a rival with Rocketry and money builds a Launchpad on its own
//       capital tile, paid, staffed; a pad still building counts (no second).
//   G2  PER NATION: a second nation builds its own pad on the same body; a
//       nation's second is refused launchpad_exists with the new wording.
//   G3  NEVER THE PLAYER: the player's nation is never built for.
//   G4  CENTRE: no centre while the pad builds; once it is complete, one
//       centre follows, staffed, and no second.
//   G5  A LAUNCH FOLLOWS: with its pad complete the rival's space pick launches
//       a comms satellite; a nation whose pad still builds meets no_launchpad.
//   G6  WALLS: no Rocketry, the settle, a treasury short of twice the capex -
//       each builds nothing and leaves the hash alone.
//   G7  DETERMINISM: two groundwork runs end byte-identical.
//   G8  SAVING (BL-1980): a rival holds its plants back for a Launchpad it can reach
//       in time, and only then; never the player's nation; through the step as well.
//   G9  PRICE AHEAD (BL-1981): a works is priced at what it and the plants to come will
//       leave, the build queue's orders included, and must clear the margin at that.
//
// BL-1637 (launch boost), on the first fixture (run_pad_intake):
//   B1  INTAKE: every keyed nation's staffed pad, the player's included, posts and
//       draws a tick's intake off its own market in the recipe ratio and banks it.
//   B2  SAME GOODS: a satellite to home low orbit spends the old lot's goods.
//   B3  FULL: a pad at its cap posts and draws nothing.
//   B4  SHORT: a short shelf is drawn as far as it goes, in ratio; the want is whole.
//   B5  CEILING: a good over the fair-price ceiling does not bid or draw.
//   B6  WALLS: no Rocketry, an unstaffed pad, the settle; an empty treasury.
//
// BL-1608 (rival far-space AI), on a third fixture: a gridded home planet and an
// airless moon, three nations holding every near and far key (choose_far_space_action):
//   F1  DESIGN: the pick is pure; one live design per researched class, every slot
//       the best item researched.
//   F2  a rival with money, pads and a mapped moon over sixteen quarters raises nothing,
//       designs no retired hull, and founds its one base by rover and Lander (BL-1927).
//   F4  NEVER THE PLAYER, one verb a nation a quarter.
//   F5  WALLS: no far key, no Rocketry, the reserve, nothing wanted at peace, the settle.
//   F6  WAR: Frigates raised to the war's count, a bombard order on the hostile's
//       building, a fleet away from the war's node ordered to it whole.
//   F7  BATTERY: a hostile Frigate in home orbit: one orbital defence battery built.
//   F8  NR-1206's dial defaults OFF.  F9  two runs byte-identical.
//
// BL-1927 (rivals trade and settle by rocket), on the far fixture with the shipped scripts:
//   R1  END TO END: nothing mapped -> survey satellite -> rover -> Lander -> a base with a
//       running pad, through run_rocket_day; one each; never the player's nation.
//   R2  WALLS: every stage at every wall (pad, rocket, boost, reserve to the credit, dial,
//       settle), range, key, one satellite and one rover, goods, the limit, the site.
//   R3  SEATS: no seat's nation acted for; a dropped human's is run as a rival's.
//   R4  ROCKET WORKS: built on break-even, logged, once, not where one supplies; its walls.
//   R5  BOOST METHOD: the cheapest held; twenty-four months of swinging prices do not flap it.
//   R6  ARRIVALS: one way or round trip, by each clause; the home pad; the same two years.
//   R7  FOOD AND WATER (BL-1929): ordered when short, for its own base only, cleared when
//       covered; three years fed against three unfed; whose hands; out of round-trip range.
//   R8  two runs byte-identical.
//
// Build: bash tools/verify/build_lua_harness.sh space_ai_harness   (run from the repo root)
// ---------------------------------------------------------------------------

#include "scripting/lua_state.hpp"
#include "world/building_profit.hpp"
#include "world/campaign_settle.hpp"
#include "world/market_clearing.hpp"
#include "world/rocket_flights.hpp"
#include "world/world_gen_config.hpp"
#include "world/corp_ai.hpp"
#include "world/placement_rules.hpp"
#include "world/economy_system.hpp"
#include "world/orbital_graph.hpp"
#include "world/nation_ai.hpp"
#include "world/nation_step.hpp"
#include "world/recipe_registry.hpp"
#include "world/space_assets.hpp"
#include "world/space_command.hpp"
#include "world/stations.hpp"
#include "world/world.hpp"
#include "world/world_save.hpp"
#include "world/early_space_tree_data.hpp" // BL-1608: the far-space keys
#include "world/nation_tech.hpp"
#include "world/offworld_base.hpp"
#include "world/province.hpp"
#include "world/space_battle.hpp"
#include "world/space_bombard.hpp"
#include "world/space_convoy.hpp"
#include "world/space_effects.hpp"
#include "world/space_units.hpp"
#include "world/stance.hpp"
#include "world/survey_system.hpp"
#include "space_fixture.hpp"

#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <sstream>
#include <string>
#include <vector>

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
    entity_id star = null_entity, home = null_entity;
    entity_id a = null_entity, b = null_entity, player = null_entity;
    entity_id market = null_entity;
};

entity_id add_body(world& w, const char* name, body_type t, entity_id parent, float au)
{
    const entity_id id = w.create_entity();
    body_component bc;
    bc.name = name;
    bc.type = t;
    bc.parent = parent;
    bc.orbital_radius_au = au;
    bc.orbital_angle_rad = 0.0f;
    bc.grid_width = 0;
    bc.grid_height = 0;
    bc.survey = {};
    w.bodies.emplace(id, bc);
    return id;
}

void build(fixture& f, bool keys = true)
{
    world& w = f.w;
    f.star = add_body(w, "Star", body_type::star, null_entity, 0.0f);
    f.home = add_body(w, "Home", body_type::planet, null_entity, 1.0f);
    w.star_body = f.star;
    w.home_body = f.home;
    const char* names[3] = {"Alpha", "Beta", "Seat"};
    entity_id* ids[3] = {&f.a, &f.b, &f.player};
    const entity_id tile = space_fixture::add_tile(w, f.home);
    for (int i = 0; i < 3; ++i)
    {
        *ids[i] = w.create_entity();
        nation_component nc;
        nc.name = names[i];
        nc.treasury = 2000000.0f;
        nc.astronauts = 20;
        w.nations.emplace(*ids[i], nc);
        if (keys)
            space_fixture::hold_every_node(w, *ids[i]);
        space_fixture::add_pad(w, *ids[i], tile, 10.0f);
    }
    w.player_entity = f.player;
    f.market = space_fixture::add_shelf(w, f.home);
    w.current_econ_tick = k_campaign_settle_ticks; // the research age is open
}

/// Assets (satellites, cores, modules) a nation owns, lost or not.
int assets_of_nation(const world& w, entity_id n)
{
    int c = 0;
    for (const auto& [id, a] : w.space_assets)
        if (a.owner == n)
            ++c;
    return c;
}

/// One quarter, in the nation step's order: the pad's intake (BL-1637, as the economy
/// step runs it before the nations act; the clear that bills it is not run here), the
/// pick, the assets, the stations.
std::vector<space_ai_pick> quarter(world& w, const recipe_registry& reg, int tick)
{
    for (int day = 0; day < k_econ_tick_days; ++day) // the month's days run before its close
        run_station_fitting_day(w);
    w.current_econ_tick = tick;
    {
        economy_report intake;
        run_pad_intake(w, reg.space_assets(), reg.price_band().reservation_mult, intake);
    }
    std::vector<space_ai_pick> picks;
    run_nation_space_ai(w, reg, &picks);
    run_space_asset_step(w, reg.space_assets(), tick);
    run_station_step(w, reg.stations(), tick);
    return picks;
}

const space_ai_pick* pick_for(const std::vector<space_ai_pick>& v, entity_id n)
{
    for (const space_ai_pick& p : v)
        if (p.nation == n)
            return &p;
    return nullptr;
}

// ---- BL-1615 the groundwork fixture --------------------------------------------
// The same star and home planet, three nations each owning three roaded land tiles
// in a row (capital first), no pads, no keys and no shelf: what a rival meets the
// quarter it first holds Rocketry.
struct ground
{
    world     w;
    entity_id star = null_entity, home = null_entity;
    entity_id a = null_entity, b = null_entity, player = null_entity;
    std::vector<entity_id> tiles_a, tiles_b, tiles_p;
};

void build_ground(ground& g)
{
    world& w = g.w;
    g.star = add_body(w, "Star", body_type::star, null_entity, 0.0f);
    g.home = add_body(w, "Home", body_type::planet, null_entity, 1.0f);
    w.star_body = g.star;
    w.home_body = g.home;
    const char* names[3] = {"Alpha", "Beta", "Seat"};
    entity_id* ids[3] = {&g.a, &g.b, &g.player};
    std::vector<entity_id>* tiles[3] = {&g.tiles_a, &g.tiles_b, &g.tiles_p};
    for (int i = 0; i < 3; ++i)
    {
        *ids[i] = w.create_entity();
        nation_component nc;
        nc.name = names[i];
        nc.treasury = 2000000.0f;
        for (int x = 0; x < 3; ++x)
        {
            const entity_id t = space_fixture::add_tile(w, g.home);
            tile_component& tc = w.tiles.at(t);
            tc.grid_x = x;
            tc.grid_y = 5 * i;
            tc.road_edges = 1; // a building needs a road
            tiles[i]->push_back(t);
            nc.tiles.push_back(t);
            w.tile_to_nation[t] = *ids[i];
        }
        nc.capital_tile = (*tiles[i])[0];
        w.nations.emplace(*ids[i], nc);
    }
    w.player_entity = g.player;
    w.current_econ_tick = k_campaign_settle_ticks;
}

/// Hold only the nodes carrying Rocketry's launch key.
void hold_dispatch_only(world& w, entity_id n)
{
    for (int i = 0; i < io::dg::node_count; ++i)
        if (node_has_mechanic(i, space_keys::dispatch))
            w.nation_tech[n].held.set(static_cast<std::size_t>(i));
}

/// The lowest-id building of @p type in @p n's assets, or null.
entity_id own_of_type(const world& w, entity_id n, building_type type)
{
    entity_id best = null_entity;
    for (const entity_id bid : w.nations.at(n).state_assets)
        if (const auto it = w.buildings.find(bid); it != w.buildings.end() && it->second.type == type
            && (best == null_entity || bid < best))
            best = bid;
    return best;
}

int count_of_type(const world& w, entity_id n, building_type type)
{
    int c = 0;
    for (const entity_id bid : w.nations.at(n).state_assets)
        if (const auto it = w.buildings.find(bid); it != w.buildings.end() && it->second.type == type)
            ++c;
    return c;
}

/// Complete a site by hand (the construction pass is not this harness's subject).
void finish(world& w, entity_id bid)
{
    building_component& b = w.buildings.at(bid);
    b.ticks_remaining = 0;
    b.days_remaining = 0;
}

/// The scripted programme (P8 runs it twice): twenty quarters.
void programme(fixture& f, const recipe_registry& reg)
{
    for (int q = 0; q < 20; ++q)
        quarter(f.w, reg, k_campaign_settle_ticks + q);
}

// ---- BL-1608 the far-space fixture --------------------------------------------------
// A star, a gridded home planet (6x2: two tiles each for Alpha, Beta and the Seat, the
// player's nation), and an airless moon (16x8 regolith, one iron deposit at (5, 3)).
// Every nation holds every Digitisation and Early Space key, a staffed pad on its own
// capital tile, a centre of 50 thousand there and two million credits; one home shelf
// holds every good. The moon is unpartitioned, as base_harness stages it.
constexpr int FW = 16, FH = 8;

struct far_fixture
{
    world     w;
    entity_id star = null_entity, home = null_entity, moon = null_entity;
    entity_id a = null_entity, b = null_entity, player = null_entity;
    entity_id market = null_entity;
    entity_id cap[3] = {};
    entity_id moon_tile[FW * FH] = {};
};

entity_id far_body(world& w, const char* name, body_type t, entity_id parent, float au, int gw, int gh)
{
    const entity_id id = add_body(w, name, t, parent, au);
    w.bodies.at(id).grid_width  = gw;
    w.bodies.at(id).grid_height = gh;
    w.bodies.at(id).atmosphere  = t == body_type::moon ? atmosphere_class::none : atmosphere_class::moderate;
    return id;
}

entity_id far_tile(world& w, entity_id body, int x, int y, terrain_substrate sub, float hab)
{
    const entity_id id = w.create_entity();
    tile_component tc{};
    tc.body = body;
    tc.grid_x = x;
    tc.grid_y = y;
    tc.substrate = sub;
    tc.landform = terrain_landform::plains;
    tc.habitability = hab;
    w.tiles.emplace(id, tc);
    return id;
}

void grant_far_space(world& w, entity_id nation)
{
    nation_tech_state& st = w.nation_tech[nation];
    for (const io::es::effect& e : io::es::effects)
        if (e.kind == io::es::effect_kind::mechanic && e.node >= 0 && e.node < io::es::node_count)
            st.es_held.set(static_cast<std::size_t>(e.node));
}

uint8_t item(const char* id)
{
    const auto& cat = space_item_catalogue();
    for (std::size_t i = 0; i < cat.size(); ++i)
        if (std::strcmp(cat[i].id, id) == 0)
            return static_cast<uint8_t>(i);
    return k_no_space_item;
}

void build_far(far_fixture& f, float moon_mass = 0.0123f)
{
    world& w = f.w;
    f.star = add_body(w, "Star", body_type::star, null_entity, 0.0f);
    f.home = far_body(w, "Home", body_type::planet, null_entity, 1.0f, 6, 2);
    f.moon = far_body(w, "Moon", body_type::moon, f.home, 0.0026f, FW, FH);
    w.bodies.at(f.moon).mass_earths = moon_mass;
    w.star_body = f.star;
    w.home_body = f.home;
    w.bodies.at(f.home).survey.phase = survey_phase::surveyed;
    const char* names[3] = {"Alpha", "Beta", "Seat"};
    entity_id* ids[3] = {&f.a, &f.b, &f.player};
    for (int i = 0; i < 3; ++i)
    {
        *ids[i] = w.create_entity();
        nation_component nc;
        nc.name = names[i];
        nc.treasury = 2000000.0f;
        nc.astronauts = 40;
        w.nations.emplace(*ids[i], nc);
    }
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 6; ++x)
        {
            const entity_id t = far_tile(w, f.home, x, y, terrain_substrate::sedimentary, 1.0f);
            const int i = x / 2;
            w.set_tile_nation(t, *ids[i]);
            w.nations.at(*ids[i]).tiles.push_back(t);
            if (y == 0 && x % 2 == 0)
                f.cap[i] = t;
        }
    for (int i = 0; i < 3; ++i)
    {
        w.nations.at(*ids[i]).capital_tile = f.cap[i];
        const entity_id c = w.create_entity();
        population_centre_component pc;
        pc.scale = 3;
        pc.population = 50;
        w.population_centres[c] = pc;
        w.population_centre_tile[c] = f.cap[i];
        space_fixture::hold_every_node(w, *ids[i]);
        grant_far_space(w, *ids[i]);
        space_fixture::add_pad(w, *ids[i], f.cap[i], 10.0f);
    }
    w.player_entity = f.player;
    f.market = space_fixture::add_shelf(w, f.home);
    {
        market_component& m = w.markets.at(f.market);
        for (std::size_t r = 0; r < resource_count; ++r)
            if (m.base_price[r] <= 0.0f)
            {
                m.base_price[r] = m.price[r] = 10.0f;
                m.inventory[r] = space_fixture::k_shelf_stock;
            }
    }
    build_province_partition(w, 0x1608u);
    seed_province_holders(w);
    for (int y = 0; y < FH; ++y)
        for (int x = 0; x < FW; ++x)
            f.moon_tile[y * FW + x] = far_tile(w, f.moon, x, y, terrain_substrate::regolith, 0.0f);
    {
        tile_component& tc = w.tiles.at(f.moon_tile[3 * FW + 5]);
        tc.resource_deposit[static_cast<std::size_t>(resource_type::iron_ore)] = 2.0f;
        tc.resource_remaining[static_cast<std::size_t>(resource_type::iron_ore)] = 1.0e6f;
    }
    w.body_tile_index.clear();
    w.current_econ_tick = k_campaign_settle_ticks;
}

/// One quarter as the step runs it for space units: the far pick, the days (moves
/// land), the effects (a landed Lander prospects), the unit quarter (upkeep).
std::vector<far_space_pick> far_quarter(world& w, const recipe_registry& reg, int tick)
{
    w.current_econ_tick = tick;
    std::vector<far_space_pick> picks;
    run_nation_far_space_ai(w, reg, &picks);
    for (int d = 0; d < 90; ++d)
    {
        run_rocket_day(w, reg); // BL-1927: its Landers fly
        run_space_unit_day(w, reg.space_units(), reg.stations());
        run_space_battle_day(w, reg.space_units(), reg.stations(), reg.space_battles());
        run_space_strike_day(w, reg.space_battles());
    }
    run_space_asset_step(w, reg.space_assets(), tick); // BL-1927: its rover arrives
    run_space_effects(w, space_effects_params{}, reg.stations(), 0.0f, tick);
    run_space_unit_quarter(w, reg.space_units(), reg.stations(), tick);
    return picks;
}

const far_space_pick* far_for(const std::vector<far_space_pick>& v, entity_id n)
{
    for (const far_space_pick& p : v)
        if (p.nation == n)
            return &p;
    return nullptr;
}

int units_of(const world& w, entity_id n, space_hull h)
{
    int c = 0;
    for (const auto& [id, u] : w.space_units)
        if (u.owner == n && u.hull == h)
            ++c;
    return c;
}

// ---- BL-1927 rivals trade and settle by rocket -------------------------------------------
// The far fixture on the SHIPPED registry and base prices (scripts/*.lua): roaded home
// ground, a market centred on Alpha's capital, pads with two rockets and a full bank.
using base_prices = std::array<float, resource_count>;
constexpr std::size_t ix(resource_type r) { return static_cast<std::size_t>(r); }

void build_rivals(far_fixture& f, const recipe_registry& reg, const base_prices& base, float moon_mass = 0.0123f)
{
    build_far(f, moon_mass);
    world& w = f.w;
    for (auto& [tid, t] : w.tiles)
        if (t.body == f.home)
            t.road_edges = road_edges_on_every_side(1);
    market_component& m = w.markets.at(f.market);
    m.centre_tile = f.cap[0];
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        m.base_price[r] = m.price[r] = base[r] > 0.0f ? base[r] : 1.0f;
        m.inventory[r] = 50000.0f;
    }
    m.inventory[ix(resource_type::rockets)] = 0.0f;
    for (auto& [bid, b] : w.buildings)
        if (b.type == building_type::launchpad)
        {
            b.boost   = reg.space_assets().boost_cap;
            b.rockets = 2.0f;
        }
    for (auto& [nid, n] : w.nations)
        n.treasury = 5.0e7f;
    w.current_econ_tick = k_campaign_settle_ticks;
}

/// Only the Early Space nodes carrying one of @p keys.
void far_keys_only(world& w, entity_id n, std::initializer_list<std::string_view> keys)
{
    auto& held = w.nation_tech[n].es_held;
    held.reset();
    for (const io::es::effect& e : io::es::effects)
        for (const std::string_view k : keys)
            if (e.kind == io::es::effect_kind::mechanic && k == e.target)
                held.set(static_cast<std::size_t>(e.node));
}

entity_id pad_on(const world& w, entity_id n, entity_id body)
{
    for (const entity_id bid : w.nations.at(n).state_assets)
        if (const auto it = w.buildings.find(bid); it != w.buildings.end() && it->second.type == building_type::launchpad
            && w.tiles.at(it->second.tile).body == body)
            return bid;
    return null_entity;
}

/// One month of the two passes and everything they set going: the far pick, the pads'
/// settings, the flight days, the assets' step, mapping and prospecting.
std::vector<far_space_pick> rival_month(world& w, const recipe_registry& reg, int tick)
{
    w.current_econ_tick = tick;
    std::vector<far_space_pick> picks;
    run_nation_far_space_ai(w, reg, &picks);
    run_nation_pad_ai(w, reg);
    for (int d = 0; d < k_econ_tick_days; ++d)
        run_rocket_day(w, reg);
    run_space_asset_step(w, reg.space_assets(), tick);
    run_space_effects(w, space_effects_params{}, reg.stations(), 0.0f, tick);
    return picks;
}

void rows_rocket_rivals(const recipe_registry& reg, const base_prices& base)
{
    std::printf("\n-- BL-1927 rivals trade and settle by rocket --\n");
    const nation_ai_params& p = reg.nation_ai();
    using fa = far_space_action;
    using fb = far_space_block;
    std::printf("dials: bases %d, pad switch margin %.2f, reserve share %.2f, upkeep months %d\n", p.far_space_bases_max,
                p.far_space_pad_switch_margin, p.space_reserve_share, p.space_reserve_upkeep_quarters);
    const auto home_pad = [&](far_fixture& f) -> building_component& { return f.w.buildings.at(pad_on(f.w, f.a, f.home)); };

    // ---- R1 from nothing mapped to a base, end to end ------------------------------------
    const auto programme_run = [&](far_fixture& f, std::vector<far_space_pick>* trail) {
        build_rivals(f, reg, base);
        for (const entity_id n : {f.a, f.b, f.player})
            far_keys_only(f.w, n, {space_keys::base_founding, space_keys::prospecting});
        for (int q = 0; q < 36; ++q)
        {
            for (auto& [bid, b] : f.w.buildings) // the works' rockets, staged
                if (b.type == building_type::launchpad && f.w.tiles.at(b.tile).body == f.home)
                    b.rockets = 2.0f;
            const auto picks = rival_month(f.w, reg, k_campaign_settle_ticks + q);
            if (trail)
                trail->insert(trail->end(), picks.begin(), picks.end());
        }
    };
    {
        far_fixture f;
        std::vector<far_space_pick> trail;
        programme_run(f, &trail);
        const world& w = f.w;
        std::vector<fa> acts;
        std::string     said;
        bool player_row = false, refused = false, surveyed = false, prospected = false;
        entity_id tile = null_entity;
        for (const far_space_pick& k : trail)
        {
            player_row = player_row || k.nation == f.player;
            if (k.nation != f.a)
                continue;
            surveyed   = surveyed || k.block == fb::surveying;
            prospected = prospected || k.block == fb::prospecting;
            if (k.action == fa::none)
                continue;
            refused = refused || k.block != fb::none;
            acts.push_back(k.action);
            said += " " + std::to_string(static_cast<int>(k.action));
            if (k.action == fa::launch_lander)
                tile = k.tile;
        }
        check(acts == std::vector<fa>{fa::launch_survey, fa::launch_rover, fa::launch_lander} && !refused
                  && surveyed && prospected, "R1",
              "thirty-six months: one survey, one rover, one Lander, none refused, the waits in between named:" + said);
        const entity_id pad = pad_on(w, f.a, f.moon);
        check(offworld_base_count(w, f.a) == 1 && offworld_base_capital(w, f.a, f.moon) == tile && tile != null_entity
                  && pad != null_entity && rocket_pad_running(w.buildings.at(pad)) && landers_in_flight(w, f.a) == 0,
              "R1", "the Lander came down where it was sent: a base of Alpha's, with its own running Launchpad");
        check(offworld_base_count(w, f.b) == 1 && offworld_base_capital(w, f.b, f.moon) != tile, "R1",
              "Beta founds its own, on other ground");
        const building_component& seat_pad = w.buildings.at(pad_on(w, f.player, f.home));
        bool clean = !player_row && offworld_base_count(w, f.player) == 0 && landers_in_flight(w, f.player) == 0
                  && w.nations.at(f.player).treasury == 5.0e7f && seat_pad.boost == reg.space_assets().boost_cap;
        for (const auto& [id, a] : w.space_assets)
            clean = clean && a.owner != f.player;
        check(clean, "R1", "the player's nation, keyed, padded and funded alike: no row, no launch, not a credit moved");

        far_fixture g;
        programme_run(g, nullptr);
        check(w.state_hash(0) == g.w.state_hash(0) && to_bytes(w) == to_bytes(g.w), "R8",
              "two runs of it end byte-identical");
    }

    // ---- R2 the walls --------------------------------------------------------------------
    // Alpha alone, with the base keys and no hull's, at one of three stages: nothing mapped,
    // mapped, prospected.
    const auto staged = [&](far_fixture& f, int stage, float mass = 0.0123f) {
        build_rivals(f, reg, base, mass);
        far_keys_only(f.w, f.a, {space_keys::base_founding, space_keys::prospecting});
        f.w.nation_tech.erase(f.b);
        if (stage >= 1)
            survey_map_regions(f.w, f.a, f.moon, 99);
        if (stage >= 2)
            survey_prospect_provinces(f.w, f.a, f.moon, 3);
    };
    const auto give_asset = [](far_fixture& f, space_asset_class cls, orbital_node_kind k,
                               space_asset_state state) {
        space_asset a;
        a.id    = f.w.create_entity();
        a.owner = f.a;
        a.cls   = cls;
        a.node  = {f.moon, k};
        a.dest  = {f.moon, space_slot_of(k)};
        a.state = state;
        f.w.space_assets.emplace(a.id, a);
    };
    // Each stage, unwalled, launches its own thing; what it costs is the reserve rows' figure.
    const fa wanted[3] = {fa::launch_survey, fa::launch_rover, fa::launch_lander};
    const char* names[3] = {"the survey satellite", "the rover", "the Lander"};
    float cost[3] = {};
    for (int s = 0; s < 3; ++s)
    {
        far_fixture f;
        staged(f, s);
        const std::uint64_t h0 = f.w.state_hash(0);
        const far_space_pick k = choose_far_space_action(f.w, reg, f.a, p);
        cost[s] = k.cost;
        check(k.action == wanted[s] && k.body == f.moon && (s < 2 ? k.cost == 0.0f : k.cost > 0.0f) && f.w.state_hash(0) == h0, "R2",
              fmt("stage %d wants %s (%.0f credits), and choosing writes nothing", s, names[s], k.cost));
    }
    // A wall: the pick meets it, the pass issues nothing and the world does not move.
    const auto wall = [&](far_fixture& f, fb want, const std::string& what, const nation_ai_params* alt = nullptr) {
        const far_space_pick k = choose_far_space_action(f.w, reg, f.a, alt ? *alt : p);
        bool still = true;
        if (alt == nullptr)
        {
            const std::string before = to_bytes(f.w);
            still = run_nation_far_space_ai(f.w, reg) == 0 && to_bytes(f.w) == before;
        }
        check(k.action == fa::none && k.block == want && still, "R2",
              what + fmt(" (block %d)", static_cast<int>(k.block)));
        return k;
    };
    for (int s = 0; s < 3; ++s)
    {
        {
            far_fixture f;
            staged(f, s);
            home_pad(f).workforce_assigned = 0.0f;
            wall(f, fb::no_pad, fmt("%s: no running pad", names[s]));
        }
        const fb quoted = s == 2 ? fb::lander_refused : fb::launch_refused;
        {
            far_fixture f;
            staged(f, s);
            home_pad(f).rockets = 0.9f;
            const far_space_pick k = wall(f, quoted, fmt("%s: no whole rocket", names[s]));
            check(s == 2 ? k.lander == offworld_base_result::rejected_no_rocket
                         : k.launch == space_launch_result::rejected_no_rocket, "R2", "  and it says so");
        }
        {
            far_fixture f;
            staged(f, s);
            home_pad(f).boost = 1.0f;
            const far_space_pick k = wall(f, quoted, fmt("%s: too little boost", names[s]));
            check(s == 2 ? k.lander == offworld_base_result::rejected_boost_short
                         : k.launch == space_launch_result::rejected_boost, "R2", "  and it says so");
        }
        {
            // The reserve keeps half the treasury and the upkeep months: a hair under twice
            // the cost and that upkeep is refused, a hair over launches and keeps it.
            const float up = s < 2 ? reg.space_assets().upkeep[static_cast<std::size_t>(s)] : 0.0f;
            const float need = (cost[s] + static_cast<float>(p.space_reserve_upkeep_quarters) * up)
                             / (1.0f - p.space_reserve_share);
            far_fixture f;
            staged(f, s);
            f.w.nations.at(f.a).treasury = need * 0.999f;
            wall(f, fb::reserve, fmt("%s: inside the reserve (treasury %.0f, cost %.0f)", names[s], need * 0.999f, cost[s]));
            far_fixture g;
            staged(g, s);
            g.w.nations.at(g.a).treasury = need * 1.001f;
            std::vector<far_space_pick> picks;
            run_nation_far_space_ai(g.w, reg, &picks);
            const far_space_pick* k = far_for(picks, g.a);
            const float left = g.w.nations.at(g.a).treasury;
            check(k != nullptr && k->action == wanted[s] && k->block == fb::none
                      && std::fabs(need * 1.001f - left - cost[s]) < 1.0f
                      && left >= p.space_reserve_share * need * 1.001f,
                  "R2", fmt("  and a hair past it launches, paying the quote and keeping the reserve (%.0f left)", left));
        }
        {
            far_fixture f;
            staged(f, s);
            nation_ai_params none = p;
            none.far_space_bases_max = 0;
            wall(f, fb::no_hull, fmt("%s: the bases dial at 0", names[s]), &none);
        }
        {
            far_fixture f;
            staged(f, s);
            f.w.current_econ_tick = k_campaign_settle_ticks - 1;
            const std::string before = to_bytes(f.w);
            check(run_nation_far_space_ai(f.w, reg) == 0 && run_nation_pad_ai(f.w, reg) == 0 && to_bytes(f.w) == before,
                  "R2", fmt("%s: nothing in the settle", names[s]));
        }
    }
    {
        // The lightest moon of this ladder past the range, and the one a step lighter.
        float heavy = 0.02f;
        const auto dv_to = [&](float m) {
            far_fixture g;
            build_far(g, m);
            return static_cast<float>(orbital_path(g.w, orbital_graph_params{}, {g.home, orbital_node_kind::surface},
                                                   {g.moon, orbital_node_kind::surface}).dv);
        };
        while (heavy < 1.0e6f && dv_to(heavy) <= reg.rockets().range_dv)
            heavy *= 1.5f;
        far_fixture f, g;
        staged(f, 1, heavy);
        staged(g, 1, heavy / 1.5f);
        wall(f, fb::no_target, fmt("a body past the rocket's range (%.1f of %.0f) is no target, however well mapped",
                                   dv_to(heavy), reg.rockets().range_dv));
        check(choose_far_space_action(g.w, reg, g.a, p).action == fa::launch_rover, "R2",
              fmt("  one just inside it (%.1f) is", dv_to(heavy / 1.5f)));
    }
    for (const space_asset_state st : {space_asset_state::in_transit, space_asset_state::active})
    {
        far_fixture f;
        staged(f, 0);
        give_asset(f, space_asset_class::satellite, orbital_node_kind::low_orbit, st);
        wall(f, fb::surveying, "its own survey satellite is waited for, not doubled");
        far_fixture g;
        staged(g, 1);
        give_asset(g, space_asset_class::rover, orbital_node_kind::surface, st);
        wall(g, fb::prospecting, "its own rover is waited for, not doubled");
    }
    {
        far_fixture f;
        staged(f, 1);
        give_asset(f, space_asset_class::rover, orbital_node_kind::surface,
                   space_asset_state::lost);
        check(choose_far_space_action(f.w, reg, f.a, p).action == fa::launch_rover, "R2", "a lost rover is replaced");
    }
    {
        far_fixture f;
        staged(f, 2);
        f.w.markets.at(f.market).inventory[ix(resource_type::water)] = 1.0f;
        const far_space_pick k = wall(f, fb::lander_refused, "the Lander: its goods not on the shelf");
        check(k.lander == offworld_base_result::rejected_goods_short, "R2", "  and it says so");
    }
    {
        // Under the dial its Landers in flight count, and its base does when it lands.
        far_fixture f;
        staged(f, 2);
        run_nation_far_space_ai(f.w, reg);
        wall(f, fb::no_hull, fmt("a Lander in flight (%d) fills the one place", landers_in_flight(f.w, f.a)));
        nation_ai_params two = p;
        two.far_space_bases_max = 2;
        wall(f, fb::no_target, "with room for a second, the body the first flies to is no target", &two);
        for (int d = 0; d < 400 && landers_in_flight(f.w, f.a) > 0; ++d)
            run_rocket_day(f.w, reg);
        check(offworld_base_count(f.w, f.a) == 1, "R2", "  it lands");
        wall(f, fb::no_hull, "and its base keeps the place filled");
    }
    {
        // The site: the most deposit on a province's free ground.
        far_fixture f;
        staged(f, 1);
        survey_prospect_provinces(f.w, f.a, f.moon, 99);
        const std::size_t sites = offworld_base_candidates(f.w, f.a, f.moon).size();
        const far_space_pick k = choose_far_space_action(f.w, reg, f.a, p);
        const uint32_t rich = f.w.provinces.province_of(f.moon_tile[3 * FW + 5]);
        check(k.action == fa::launch_lander && sites > 1 && rich != 0 && f.w.provinces.province_of(k.tile) == rich, "R2",
              fmt("of %zu sites it takes the province with the ore", sites));
    }

    // ---- R3 whose hands ------------------------------------------------------------------
    {
        far_fixture f;
        build_rivals(f, reg, base);
        world& w = f.w;
        for (const entity_id n : {f.a, f.b, f.player})
        {
            far_keys_only(w, n, {space_keys::base_founding, space_keys::boost_reusable});
            w.buildings.at(pad_on(w, n, f.home)).one_way_arrivals = true; // what a home pad never keeps
        }
        w.extra_seats.push_back(f.b);
        const auto rows_of = [&](entity_id n) {
            std::vector<far_space_pick>   fp;
            std::vector<pad_setting_pick> pp;
            run_nation_far_space_ai(w, reg, &fp);
            run_nation_pad_ai(w, reg, &pp);
            int c = 0;
            for (const far_space_pick& k : fp)   c += k.nation == n ? 1 : 0;
            for (const pad_setting_pick& k : pp) c += k.nation == n ? 1 : 0;
            return c;
        };
        const int seated_b = rows_of(f.b), seated_p = rows_of(f.player);
        const auto untouched = [&](entity_id n) {
            const building_component& b = w.buildings.at(pad_on(w, n, f.home));
            return b.one_way_arrivals && b.boost_method == 0 && b.rockets == 2.0f && w.nations.at(n).treasury == 5.0e7f;
        };
        check(seated_b == 0 && seated_p == 0 && untouched(f.b) && untouched(f.player) && !untouched(f.a), "R3",
              "neither seat is acted for - no launch, no pad setting - while the rival beside them is");
        w.rival_held_seats.push_back(f.b); // its human's connection is lost (BL-1880)
        const int held_b = rows_of(f.b);
        check(held_b > 0 && !untouched(f.b) && untouched(f.player), "R3",
              fmt("a dropped human's nation is run as a rival's (%d rows), the connected one's never", held_b));
    }

    // ---- R4 the Rocket Works -------------------------------------------------------------
    const std::uint16_t rid = reg.recipe_id("rockets");
    const auto works_of = [&](const world& w, entity_id n) {
        int c = 0;
        for (const entity_id bid : w.nations.at(n).state_assets)
            c += w.buildings.count(bid) != 0 && w.buildings.at(bid).type == building_type::processing_facility
                 && w.buildings.at(bid).recipe == rid ? 1 : 0;
        return c;
    };
    const int t0 = k_campaign_settle_ticks;
    {
        far_fixture f;
        build_rivals(f, reg, base);
        world& w = f.w;
        w.markets.at(f.market).price[ix(resource_type::rockets)] = 0.4f * base[ix(resource_type::rockets)];
        const std::size_t decisions = w.ai_decisions.entries.size();
        const space_ground_pick k = score_nation_space_ground(w, reg, f.a, t0);
        check(k.block == space_ground_block::none && k.type == building_type::processing_facility && k.recipe == rid
                  && works_of(w, f.a) == 1 && market_for_tile(w, k.tile) == f.market, "R4",
              fmt("a pad with room and no works supplying it: a Rocket Works, in its market (block %d, capex %.0f)",
                  static_cast<int>(k.block), k.cost));
        const building_profit est = k.tile != null_entity
            ? estimate_prospective_profit(w, reg, k.tile, building_type::processing_facility, resource_type::rockets, rid)
            : building_profit{};
        check(est.has_data && est.net() < 0.0f, "R4",
              fmt("it is built for the pad, not for profit: a month forecasts %.0f", est.net()));
        const bool logged = w.ai_decisions.entries.size() == decisions + 1
            && w.ai_decisions.entries.back().reason == corp_decision_reason::rocket_works
            && w.ai_decisions.entries.back().corp == f.a && w.ai_decisions.entries.back().winning_score == reg.rockets().pad_storage - 2.0f
            && !w.history_log.empty() && w.history_log.back().topic == history_topic::decision
            && w.history_log.back().event.find("no works supplies its Launchpad") != std::string::npos;
        check(logged, "R4", "the decision log carries it, its reason, and its score (the rockets the pad has room for)");
        bool twice = false;
        for (int t = 1; t < 12; ++t)
            twice = twice || score_nation_space_ground(w, reg, f.a, t0 + t).type == building_type::processing_facility;
        check(!twice && works_of(w, f.a) == 1, "R4", "never a second, over a year of evaluations");
        const space_ground_pick kb = score_nation_space_ground(w, reg, f.b, t0 + 1);
        check(kb.type != building_type::processing_facility && works_of(w, f.b) == 0, "R4",
              "Beta, whose pad stands in the same market, is supplied by it and builds none");
        // Idled, Alpha's works is still its own; but it supplies nobody.
        for (auto& [bid, b] : w.buildings)
            if (b.recipe == rid && b.type == building_type::processing_facility)
                b.decommissioned = true;
        check(score_nation_space_ground(w, reg, f.a, t0 + 2, false).type != building_type::processing_facility
                  && score_nation_space_ground(w, reg, f.b, t0 + 2, false).type == building_type::processing_facility,
              "R4", "idled, it is not replaced by its owner, and no longer supplies Beta");
    }
    const auto no_works = [&](const std::string& what, auto&& bend) {
        far_fixture f;
        build_rivals(f, reg, base);
        bend(f);
        const space_ground_pick k = score_nation_space_ground(f.w, reg, f.a, f.w.current_econ_tick);
        check(works_of(f.w, f.a) == 0 && k.type != building_type::processing_facility, "R4",
              "no works: " + what + fmt(" (block %d)", static_cast<int>(k.block)));
    };
    no_works("its pad is full", [&](far_fixture& f) { home_pad(f).rockets = reg.rockets().pad_storage; });
    no_works("its pad is not running", [&](far_fixture& f) { home_pad(f).workforce_assigned = 0.0f; });
    no_works("it holds no Rocketry", [&](far_fixture& f) { space_fixture::drop_key(f.w, f.a, space_keys::dispatch); });
    no_works("the settle", [&](far_fixture& f) { f.w.current_econ_tick = k_campaign_settle_ticks - 1; });
    no_works("a seat holds it", [&](far_fixture& f) { f.w.extra_seats.push_back(f.a); });
    {
        far_fixture f;
        build_rivals(f, reg, base);
        const float capex = score_nation_space_ground(f.w, reg, f.a, t0, false).cost;
        f.w.nations.at(f.a).treasury = 1.0f;
        const std::uint64_t h0 = f.w.state_hash(0);
        const space_ground_pick k = score_nation_space_ground(f.w, reg, f.a, t0);
        check(capex > 0.0f && k.block == space_ground_block::treasury && k.type == building_type::processing_facility
                  && f.w.state_hash(0) == h0, "R4", fmt("short of twice its capex (%.0f): treasury, nothing built", capex));
    }

    // ---- R5 the boost method -------------------------------------------------------------
    const auto method_after = [&](std::initializer_list<std::string_view> keys) {
        far_fixture f;
        build_rivals(f, reg, base);
        far_keys_only(f.w, f.a, keys);
        run_nation_pad_ai(f.w, reg);
        return static_cast<int>(home_pad(f).boost_method);
    };
    const int m_none = method_after({}), m_dense = method_after({space_keys::boost_dense}),
              m_prop = method_after({space_keys::boost_dense, space_keys::boost_propellant_only}),
              m_all = method_after({space_keys::boost_dense, space_keys::boost_propellant_only, space_keys::boost_reusable});
    check(m_none == 0 && m_dense == 1 && m_prop == 2 && m_all == 3, "R5",
          fmt("at base prices each method opened is the cheapest held, and is taken: %d %d %d %d", m_none, m_dense, m_prop, m_all));
    {
        // Two methods that tie when a component costs what propellant does, and prices that
        // swing a twentieth either way for two years.
        const auto flips = [&](float margin) {
            far_fixture f;
            build_rivals(f, reg, base);
            far_keys_only(f.w, f.a, {space_keys::boost_dense});
            nation_ai_params q = p;
            q.far_space_pad_switch_margin = margin;
            market_component& m = f.w.markets.at(f.market);
            int n = 0;
            for (int t = 0; t < 24; ++t)
            {
                m.price[ix(resource_type::spacecraft_components)] = 100.0f * (t % 2 == 0 ? 1.05f : 0.95f);
                m.price[ix(resource_type::propellant)]            = 100.0f * (t % 2 == 0 ? 0.95f : 1.05f);
                for (const pad_setting_pick& k : choose_pad_settings(f.w, reg, f.a, q))
                    if (!k.arrivals)
                    {
                        set_pad_boost_method(f.w, f.a, k.pad, k.value);
                        ++n;
                    }
            }
            return n;
        };
        const int held = flips(p.far_space_pad_switch_margin), loose = flips(0.0f);
        check(held <= 1 && loose >= 20, "R5",
              fmt("twenty-four months of swinging prices change the method %d times (%d with no margin)", held, loose));
    }

    // ---- R6 arrivals ----------------------------------------------------------------------
    // Alpha with a base on the moon, its pad running, its shelf bare and every price the
    // home market's: nothing to bring home.
    const auto based = [&](far_fixture& f, float mass = 0.0123f) {
        staged(f, 2, mass);
        const auto sites = offworld_base_candidates(f.w, f.a, f.moon);
        const offworld_base_op op = found_offworld_base(f.w, reg, f.a, sites.at(0).tile, 10);
        space_fixture::add_pad(f.w, f.a, sites.at(0).tile, 1.0f, 500.0f);
        market_component& m = f.w.markets.at(op.market);
        m.price = m.base_price = f.w.markets.at(f.market).base_price;
        m.inventory.fill(0.0f);
        return op.market;
    };
    constexpr std::size_t RO = ix(resource_type::rockets), AL = ix(resource_type::alloys);
    const auto moon_one_way = [&](far_fixture& f) {
        run_nation_pad_ai(f.w, reg);
        return f.w.buildings.at(pad_on(f.w, f.a, f.moon)).one_way_arrivals;
    };
    // Alloys a fifth of their price on the moon, a shelf of them, and a price at home to fly for.
    const auto paying_return = [&](far_fixture& f, entity_id mm) {
        f.w.markets.at(mm).inventory[AL] = 5000.0f;
        f.w.markets.at(mm).price[AL] = 0.2f * base[AL];
        market_component& h = f.w.markets.at(f.market);
        h.inventory[AL] = 0.0f;
        h.demand[AL]    = 5000.0f;
        h.price[AL]     = 60.0f * base[AL];
        return rocket_return_load_profit(f.w, reg, f.a, pad_on(f.w, f.a, f.home), pad_on(f.w, f.a, f.moon));
    };
    {
        far_fixture f;
        const entity_id mm = based(f);
        home_pad(f).one_way_arrivals = true;
        const bool bare = moon_one_way(f);
        const bool home_round = !home_pad(f).one_way_arrivals;
        check(bare && home_round, "R6", "nothing to bring home and rockets worth as much there: one way; the home pad, round trip");
        f.w.markets.at(mm).price[RO] = 0.5f * base[RO];
        check(!moon_one_way(f), "R6", "a market that pays half for a rocket: round trip only");
        f.w.markets.at(mm).price[RO] = base[RO];
        const bool again = moon_one_way(f);
        const float back = paying_return(f, mm);
        check(again && back > 0.0f && !moon_one_way(f), "R6", fmt("a return load that pays its boost (%.0f): round trip only", back));
    }
    {
        // A heavier moon, inside the range one way and past it both ways: a paying load cannot fly.
        float mass = 0.0f, out_dv = 0.0f;
        for (float m = 0.02f; m < 2.0f && mass == 0.0f; m *= 1.1f)
        {
            far_fixture g;
            build_far(g, m);
            const float dv = static_cast<float>(orbital_path(g.w, orbital_graph_params{}, {g.home, orbital_node_kind::surface},
                                                             {g.moon, orbital_node_kind::surface}).dv);
            const float back = static_cast<float>(orbital_path(g.w, orbital_graph_params{}, {g.moon, orbital_node_kind::surface},
                                                               {g.home, orbital_node_kind::surface}).dv);
            if (dv + back > reg.rockets().range_dv * 1.02f && dv < reg.rockets().range_dv * 0.98f)
            {
                mass   = m;
                out_dv = dv;
            }
        }
        far_fixture f;
        bool out = false;
        float back = 0.0f;
        if (mass > 0.0f)
        {
            back = paying_return(f, based(f, mass));
            out  = moon_one_way(f);
        }
        check(mass > 0.0f && back > 0.0f && out, "R6",
              fmt("the round trip out of range (%.1f out of %.0f one way): one way, though a load home would pay %.0f",
                  out_dv, reg.rockets().range_dv, back));
    }
    {
        const auto flips = [&](float margin) {
            far_fixture f;
            const entity_id mm = based(f);
            nation_ai_params q = p;
            q.far_space_pad_switch_margin = margin;
            int n = 0;
            for (int t = 0; t < 24; ++t)
            {
                f.w.markets.at(mm).price[RO] = base[RO] * (t % 2 == 0 ? 1.04f : 0.96f);
                for (const pad_setting_pick& k : choose_pad_settings(f.w, reg, f.a, q))
                    if (k.arrivals)
                    {
                        set_pad_arrivals(f.w, f.a, k.pad, k.value != 0);
                        ++n;
                    }
            }
            return n;
        };
        const int held = flips(p.far_space_pad_switch_margin), loose = flips(0.0f);
        check(held <= 1 && loose >= 20, "R6",
              fmt("twenty-four months of a swinging rocket price change the setting %d times (%d with no margin)", held, loose));
    }

    // ---- R7 food and water for its own base ------------------------------------------------
    constexpr std::size_t WA = ix(resource_type::water), FR = ix(resource_type::food_rations);
    const float load = rocket_stats{reg.rockets().payload}.payload;
    const auto supply = [&](world& w) {
        std::vector<base_supply_pick> k;
        run_nation_base_supply_ai(w, reg, &k);
        return k;
    };
    {
        far_fixture f;
        const entity_id mm = based(f); // a bare shelf
        world& w = f.w;
        const entity_id hp = pad_on(w, f.a, f.home), mp = pad_on(w, f.a, f.moon);
        const std::string before = to_bytes(w);
        const auto pure = choose_base_supply_orders(w, reg, f.a, p);
        check(pure.size() == 2 && to_bytes(w) == before, "R7", "the choice writes nothing");
        const auto k = supply(w);
        bool ours = w.rocket_orders.size() == 2;
        float weight = 0.0f, water = 0.0f, food = 0.0f;
        for (const auto& [id, o] : w.rocket_orders)
        {
            ours   = ours && o.nation == f.a && o.from_pad == hp && o.to_pad == mp;
            weight += rocket_cargo_weight(ix(o.resource), o.qty);
            (o.resource == resource_type::water ? water : food) += o.resource == resource_type::water
                || o.resource == resource_type::food_rations ? o.qty : -1.0e9f;
        }
        check(k.size() == 2 && ours && water > 0.0f && food > water && weight <= load * 1.0001f, "R7",
              fmt("a base with a bare shelf: water %.1f and rations %.1f a month, one rocket's load between them (%.1f of %.0f)",
                  water, food, weight, load));
        check(supply(w).empty() && w.rocket_orders.size() == 2, "R7", "asked again with nothing changed, it changes nothing");

        economy_report rep;
        std::map<entity_id, float> committed;
        const int flew = run_rocket_launches(w, reg, rep, committed);
        check(flew == 1 && w.rocket_flights.size() == 1, "R7", fmt("the order flies, though its trip loses (%d launch)", flew));
        const auto after = supply(w);
        check(w.rocket_orders.empty() && after.size() == 2 && after[0].qty == 0.0f, "R7", "with that cargo on its way, both orders are cleared");
        // The player's kinds of order are not its business.
        set_rocket_order(w, f.a, hp, mp, resource_type::alloys, 3.0f);
        w.markets.at(mm).inventory[WA] = w.markets.at(mm).inventory[FR] = 1000.0f;
        check(supply(w).empty() && w.rocket_orders.size() == 1, "R7", "a full shelf wants nothing, and an order for another good is left alone");
    }
    {
        // Three years of months: the orders, the launches, the flight days and the base's own step.
        const auto years = [&](bool ordered, int* rockets, int* unfed) {
            far_fixture f;
            const entity_id mm = based(f);
            world& w = f.w;
            w.markets.at(mm).inventory[WA] = w.markets.at(mm).inventory[FR] = 20.0f; // the Lander's own lot
            const entity_id cid = w.offworld_bases.begin()->first;
            for (int t = 0; t < 36; ++t)
            {
                w.current_econ_tick = k_campaign_settle_ticks + t;
                home_pad(f).rockets = 2.0f;
                home_pad(f).boost   = reg.space_assets().boost_cap;
                economy_report rep;
                std::map<entity_id, float> committed;
                *rockets += run_rocket_launches(w, reg, rep, committed);
                for (int d = 0; d < k_econ_tick_days; ++d)
                    run_rocket_day(w, reg);
                run_rocket_unloading(w); // the arrivals step: this month's share of each landed load
                for (const convoy_component& c : w.convoys) // what landed goes on the shelf: the trade pass's step
                    if (c.arrived && c.dest_market == mm)
                        w.markets.at(mm).inventory[ix(c.cargo_resource)] += c.cargo_qty;
                w.convoys.clear();
                for (const std::size_t r : {WA, FR}) // the clear's step: a month's rot
                    w.markets.at(mm).inventory[r] *= 1.0f - reg.shelf_spoilage()[r];
                if (ordered)
                    supply(w);
                offworld_base_quarter_report q;
                run_offworld_base_quarter(w, offworld_base_params{}, &q);
                *unfed += q.unfed;
            }
            return w.population_centres.at(cid).population;
        };
        int r1 = 0, u1 = 0, r0 = 0, u0 = 0;
        const int fed = years(true, &r1, &u1), starved = years(false, &r0, &u0);
        // A refill is four rockets about once a year. A landed load unloads over six months (Ben,
        // 2026-12-29), which moves the fourth refill inside the window: 14, where 12 flew before.
        check(fed == 10 && u1 == 0 && r1 >= 3 && r1 <= 15, "R7",
              fmt("three years on orders: %d of 10 thousand live, %d months unfed, %d rockets", fed, u1, r1));
        check(starved < fed && u0 > 0, "R7", fmt("the same three years without: %d of 10 thousand, %d months unfed", starved, u0));
    }
    {
        // What home can sell: one good missing must not fly a near-empty rocket month after month.
        far_fixture f;
        const entity_id mm = based(f);
        world& w = f.w;
        market_component& h = w.markets.at(f.market);
        market_component& m = w.markets.at(mm);
        m.inventory[WA] = 1000.0f; // water is well; rations are the short good
        const float food = h.inventory[FR];
        h.inventory[FR] = 0.0f;
        const bool none = supply(w).empty();
        h.inventory[FR] = 1.0f; // a trickle, far under a few months
        const bool trickle = supply(w).empty();
        h.inventory[FR] = std::max(food, 1000.0f);
        const bool back = supply(w).size() == 1 && w.rocket_orders.begin()->second.resource == resource_type::food_rations;
        check(none && trickle && back, "R7",
              fmt("rations short and home's shelf bare: no order %d, nor for a trickle %d; restocked, it orders %d", none, trickle, back));
    }
    {
        // Two pads at home: the one that can fly is the one that orders.
        far_fixture f;
        based(f);
        world& w = f.w;
        const entity_id first = pad_on(w, f.a, f.home);
        const entity_id tile  = w.buildings.at(first).tile;
        space_fixture::add_pad(w, f.a, tile, 1.0f, reg.space_assets().boost_cap);
        entity_id second = null_entity;
        for (const entity_id x : launch_pads_of(w, f.a))
            if (x != first && rocket_pad_body(w, f.a, x) == f.home)
                second = x;
        const auto from = [&]() {
            supply(w);
            return w.rocket_orders.size() == 2 && w.rocket_orders.begin()->second.from_pad
                                                       == w.rocket_orders.rbegin()->second.from_pad
                 ? w.rocket_orders.begin()->second.from_pad : null_entity;
        };
        for (const entity_id x : {first, second})
        {
            w.buildings.at(x).rockets = 2.0f;
            w.buildings.at(x).boost   = reg.space_assets().boost_cap;
        }
        const bool tie = from() == first;
        w.buildings.at(first).rockets = 0.0f;
        const bool moved = from() == second;
        check(second != null_entity && tie && moved, "R7",
              "of two home pads the first orders, and once it has no rocket both orders move to the other");
    }
    {
        // Its own sales are not hunger, and nobody else's hunger buys it a second rocket.
        far_fixture f;
        const entity_id mm = based(f);
        world& w = f.w;
        market_component& m = w.markets.at(mm);
        const float need = offworld_life_support_at(w, f.a, mm)[WA];
        m.inventory[WA] = m.inventory[FR] = 12.0f * need;
        const bool full = supply(w).empty();
        m.demand[WA] = 40.0f;
        const bool hungry = !supply(w).empty();
        for (const auto& k : std::map<uint32_t, rocket_order>(w.rocket_orders))
            w.rocket_orders.erase(k.first);
        rocket_flight fl;
        fl.nation = f.a;
        fl.from_pad = pad_on(w, f.a, f.moon);
        fl.to_pad   = pad_on(w, f.a, f.home);
        fl.from_body = f.moon;
        fl.to_body   = f.home;
        fl.cargo = {rocket_cargo{resource_type::water, 40.0f, mm, 0.0f}};
        w.rocket_flights.emplace(w.next_rocket_id++, fl);
        const bool sold = supply(w).empty();
        check(full && hungry && sold, "R7", "40 units asked there are provided for, unless they are what its own rocket took away");
        w.rocket_flights.clear();
        m.inventory[WA] = m.inventory[FR] = 0.0f;
        m.demand[WA] = m.demand[FR] = 500.0f;
        supply(w);
        float weight = 0.0f;
        for (const auto& [id, o] : w.rocket_orders)
            weight += rocket_cargo_weight(ix(o.resource), o.qty);
        check(weight > 0.0f && weight <= load * 1.0001f, "R7",
              fmt("a thousand units a month wanted by others: still one rocket a month (%.1f of %.0f)", weight, load));
    }
    {
        // The way home: dear water at home, a year of the base's own on its shelf, then more.
        far_fixture f;
        const entity_id mm = based(f);
        world& w = f.w;
        market_component& h = w.markets.at(f.market);
        h.inventory[WA] = 0.0f;
        h.demand[WA]    = 5000.0f;
        h.price[WA]     = 60.0f * base[WA];
        const auto back = [&](float shelf) {
            w.markets.at(mm).inventory[WA] = shelf;
            return rocket_return_load_profit(w, reg, f.a, pad_on(w, f.a, f.home), pad_on(w, f.a, f.moon));
        };
        const float year = offworld_life_support_at(w, f.a, mm)[WA] * reg.rockets().base_keep_months;
        check(year > 0.0f && back(year) == 0.0f && back(year + 10.0f) > 0.0f, "R7",
              fmt("a rocket going home leaves the base its year of water (%.0f units) and takes what is over it", year));
        building_component& mp = w.buildings.at(pad_on(w, f.a, f.moon));
        mp.rockets = 2.0f;
        mp.boost   = reg.space_assets().boost_cap;
        const auto why = [&](float shelf) {
            w.markets.at(mm).inventory[WA] = shelf;
            return quote_rocket_trip(w, reg, f.a, pad_on(w, f.a, f.moon), pad_on(w, f.a, f.home)).block;
        };
        check(why(year) == rocket_trip_block::feeds_base && why(0.0f) == rocket_trip_block::nothing_to_carry, "R7",
              "a trip held back by the base's year says so, and an empty shelf does not");
    }
    {
        // Whose hands: a seat's, a dropped seat's, the settle's, and a base that is another's.
        far_fixture f;
        based(f);
        world& w = f.w;
        w.extra_seats.push_back(f.a);
        const bool seated = supply(w).empty() && w.rocket_orders.empty();
        w.rival_held_seats.push_back(f.a);
        const bool held = supply(w).empty() && w.rocket_orders.empty();
        w.rival_held_seats.clear();
        w.extra_seats.clear();
        w.current_econ_tick = k_campaign_settle_ticks - 1;
        const bool settle = supply(w).empty();
        w.current_econ_tick = k_campaign_settle_ticks;
        const entity_id ground = offworld_base_tile(w, w.offworld_bases.begin()->first);
        w.tile_to_nation[ground] = f.b;
        const bool lost = supply(w).empty();
        w.tile_to_nation[ground] = f.a;
        check(seated && held && settle && lost && supply(w).size() == 2, "R7",
              "never for a seat, a dropped human's nation, in the settle, or for a base another nation holds");
    }
    {
        // Past the round trip's range, where a rocket fetches little: one way, or no supply could come.
        float mass = 0.0f;
        for (float m = 0.02f; m < 2.0f && mass == 0.0f; m *= 1.1f)
        {
            far_fixture g;
            build_far(g, m);
            const orbital_node a{g.home, orbital_node_kind::surface}, b{g.moon, orbital_node_kind::surface};
            const double out_dv = orbital_path(g.w, orbital_graph_params{}, a, b).dv;
            const double back   = orbital_path(g.w, orbital_graph_params{}, b, a).dv;
            if (out_dv + back > reg.rockets().range_dv * 1.02 && out_dv < reg.rockets().range_dv * 0.98)
                mass = m;
        }
        far_fixture f;
        const entity_id mm = based(f, mass);
        f.w.markets.at(mm).price[RO] = 0.5f * base[RO];
        f.w.extra_seats.push_back(f.a); // a human's nation, its human dropped
        f.w.rival_held_seats.push_back(f.a);
        const bool dropped = !moon_one_way(f);
        f.w.extra_seats.clear();
        f.w.rival_held_seats.clear();
        const bool one_way = dropped && moon_one_way(f);
        supply(f.w);
        economy_report rep;
        std::map<entity_id, float> committed;
        const int flew = run_rocket_launches(f.w, reg, rep, committed);
        for (auto& [cid, b] : f.w.offworld_bases)
            f.w.population_centres.at(cid).razed = true;
        check(mass > 0.0f && one_way && flew == 1 && !moon_one_way(f), "R7",
              "out of round-trip range its base's pad takes one-way trips and is supplied; with no base to feed, or on a dropped human's nation, it does not");
    }
}

void rows_far_space(const recipe_registry& reg)
{
    std::printf("\n-- BL-1608 the far-space pick --\n");
    const nation_ai_params& p = reg.nation_ai();
    std::printf("dials: bases %d, warships %d per hostile (max %d), keep base home %d\n",
                p.far_space_bases_max, p.far_space_warships_per_hostile,
                p.far_space_warships_max, p.far_space_keep_base_home);

    // ---- F1..F4 a rival at peace, sixteen quarters ------------------------------------------
    {
        far_fixture f;
        build_far(f);
        world& w = f.w;
        survey_map_regions(w, f.a, f.moon, 99); // Alpha's Survey satellite mapped the moon

        const unsigned long long h0 = w.state_hash(0);
        const far_space_pick pre = choose_far_space_action(w, reg, f.a, p);
        check(pre.action == far_space_action::design && pre.hull == static_cast<uint8_t>(space_hull::tug)
                  && w.state_hash(0) == h0,
              "F1", "the pick is pure, and a keyed rival's first far-space pick designs its first hull still built (Tug)");

        std::vector<int> actions_a;
        bool player_row = false, one_verb = true, player_untouched = true;
        bool raised_any = false;
        for (int q = 0; q < 16; ++q)
        {
            const std::size_t units0 = w.space_units.size();
            const std::vector<far_space_pick> picks = far_quarter(w, reg, k_campaign_settle_ticks + q);
            player_row |= far_for(picks, f.player) != nullptr;
            const far_space_pick* k = far_for(picks, f.a);
            if (k != nullptr)
            {
                actions_a.push_back(static_cast<int>(k->action));
                if (k->action != far_space_action::none && k->block != far_space_block::none)
                    std::printf("    q%d Alpha action %d refused (result %d)\n", q, static_cast<int>(k->action),
                                static_cast<int>(k->result));
            }
            int raised = 0;
            for (const far_space_pick& fp : picks)
                if (fp.action == far_space_action::raise_warship
                    && fp.block == far_space_block::none)
                    ++raised;
            one_verb = one_verb && w.space_units.size() <= units0 + static_cast<std::size_t>(raised)
                    && picks.size() == 2;
            raised_any = raised_any || !w.space_units.empty() || !w.space_raises.empty();
        }
        std::string trail;
        for (const int a : actions_a)
            trail += std::to_string(a) + " ";
        std::printf("    Alpha's actions by quarter: %s\n", trail.c_str());

        int designs = 0;
        bool designs_valid = true;
        if (const auto it = w.space_unit_designs.find(f.a); it != w.space_unit_designs.end())
            for (const auto& [h, d] : it->second)
            {
                ++designs;
                designs_valid = designs_valid && evaluate_space_design(static_cast<space_hull>(h), d).valid;
            }
        check(designs == static_cast<int>(space_hulls_buildable) && designs_valid, "F1",
              fmt("one live design per researched class, each valid: %d designs", designs));
        const space_design* frigate = space_unit_design_of(w, f.a, space_hull::frigate);
        check(frigate != nullptr && (*frigate)[0] == item("drive.nuclear_thermal") && (*frigate)[1] == item("tanks.extended"),
              "F1", "each slot takes the best researched item: nuclear-thermal drive, extended tanks");
        // BL-1927: the moon was mapped for it, so the base step sends a rover, then a Lander.
        check(!raised_any && offworld_base_count(w, f.a) == p.far_space_bases_max && w.rocket_flights.empty()
                  && space_unit_design_of(w, f.a, space_hull::hauler) == nullptr
                  && space_unit_design_of(w, f.a, space_hull::lander) == nullptr, "F2",
              "at peace it raises nothing, founds its one base by Lander and designs neither retired hull");
        player_untouched = w.space_unit_designs.count(f.player) == 0
                        && std::fabs(w.nations.at(f.player).treasury - 2000000.0f) < 1.0f;
        std::printf("    the player's treasury: %.1f\n", w.nations.at(f.player).treasury);
        for (const auto& [id, u] : w.space_units)
            player_untouched = player_untouched && u.owner != f.player;
        check(!player_row && player_untouched && one_verb, "F4",
              "the player's nation, keyed, padded and funded, has no row, no design, no unit; one verb a nation a quarter");
    }

    // ---- F5 walls ------------------------------------------------------------------------
    {
        far_fixture nk;
        build_far(nk);
        nk.w.nation_tech[nk.a].es_held.reset();
        const far_space_pick k0 = choose_far_space_action(nk.w, reg, nk.a, p);
        far_fixture nr;
        build_far(nr);
        space_fixture::drop_key(nr.w, nr.a, space_keys::dispatch);
        const far_space_pick k1 = choose_far_space_action(nr.w, reg, nr.a, p);
        check(k0.block == far_space_block::no_hull && k1.block == far_space_block::no_rocketry, "F5",
              fmt("no far key: no_hull (%d); no Rocketry: no_rocketry (%d)", static_cast<int>(k0.block),
                  static_cast<int>(k1.block)));

        far_fixture rs;
        build_far(rs);
        survey_map_regions(rs.w, rs.a, rs.moon, 99);
        for (int q = 0; q < 5; ++q) // the five designs: free
            (void)far_quarter(rs.w, reg, k_campaign_settle_ticks + q);
        rs.w.nations.at(rs.a).treasury = 100.0f;
        declare_hostile(rs.w, rs.b, rs.a); // a war is the reason to raise one
        const std::string before = to_bytes(rs.w);
        std::vector<far_space_pick> picks;
        rs.w.current_econ_tick = k_campaign_settle_ticks + 5;
        run_nation_far_space_ai(rs.w, reg, &picks);
        const far_space_pick* k = far_for(picks, rs.a);
        check(k != nullptr && k->action == far_space_action::none && k->block == far_space_block::reserve
                  && std::none_of(rs.w.space_raises.begin(), rs.w.space_raises.end(),
                                  [&](const auto& o) { return o.second.unit.owner == rs.a; })
                  && units_of(rs.w, rs.a, space_hull::frigate) == 0,
              "F5", fmt("a raise the reserve forbids is refused cleanly (block %d), no Frigate",
                        k ? static_cast<int>(k->block) : -1));

        far_fixture nt;
        build_far(nt); // at peace, its designs made
        for (const io::es::effect& e : io::es::effects) // BL-1927: and no base to want
            if (e.kind == io::es::effect_kind::mechanic && space_keys::base_founding == e.target)
                nt.w.nation_tech[nt.a].es_held.reset(static_cast<std::size_t>(e.node));
        for (int q = 0; q < 5; ++q)
            (void)far_quarter(nt.w, reg, k_campaign_settle_ticks + q);
        const unsigned long long h = nt.w.state_hash(0);
        std::vector<far_space_pick> picks2;
        run_nation_far_space_ai(nt.w, reg, &picks2);
        const far_space_pick* k2 = far_for(picks2, nt.a);
        check(k2 != nullptr && k2->action == far_space_action::none && k2->block == far_space_block::nothing_wanted && nt.w.state_hash(0) == h, "F5",
              "at peace nothing is wanted, and the world hashes as before");

        far_fixture st;
        build_far(st);
        st.w.current_econ_tick = k_campaign_settle_ticks - 1;
        std::vector<far_space_pick> picks3;
        check(run_nation_far_space_ai(st.w, reg, &picks3) == 0 && picks3.empty(), "F5",
              "in the settle the pass does nothing");
    }

    // ---- F6 war: raise, bombard, fleet ---------------------------------------------------
    {
        far_fixture f;
        build_far(f);
        world& w = f.w;
        // Beta's extraction site on its own capital tile: a building a strike wears.
        const entity_id site = w.create_entity();
        {
            building_component b{};
            b.tile = f.cap[1];
            b.type = building_type::extraction_site;
            b.ticks_remaining = 0;
            b.condition_permille = 1000;
            w.buildings.emplace(site, b);
            w.nations.at(f.b).state_assets.push_back(site);
        }
        w.nation_tech[f.b].es_held.reset(); // Beta fields nothing: the subject is Alpha's war, not a battle
        for (int q = 0; q < 5; ++q)
            (void)far_quarter(w, reg, k_campaign_settle_ticks + q);
        const far_space_pick calm = choose_far_space_action(w, reg, f.a, p);
        check(calm.action != far_space_action::raise_warship && units_of(w, f.a, space_hull::frigate) == 0, "F6",
              "at peace no warship is raised");
        declare_hostile(w, f.b, f.a);
        std::map<int, int> seen;
        for (int q = 5; q < 9; ++q)
        {
            const std::vector<far_space_pick> picks = far_quarter(w, reg, k_campaign_settle_ticks + q);
            if (const far_space_pick* k = far_for(picks, f.a); k && k->block == far_space_block::none)
                seen.emplace(static_cast<int>(k->action), q);
        }
        const int frigates = units_of(w, f.a, space_hull::frigate);
        bool order_on_site = false;
        for (const auto& [uid, o] : w.space_bombard_orders)
            if (w.space_units.at(uid).owner == f.a && o.kind == space_bombard_target::building && o.target == site)
                order_on_site = true;
        check(seen.count(static_cast<int>(far_space_action::raise_warship)) && frigates == p.far_space_warships_per_hostile,
              "F6", fmt("at war Alpha raises Frigates to its count: %d", frigates));
        // The order drops itself once the building is worn past striking (space_bombard.hpp).
        check((order_on_site || seen.count(static_cast<int>(far_space_action::bombard)) != 0)
                  && w.buildings.at(site).condition_permille < 1000, "F6",
              fmt("a missile Frigate in the hostile's low orbit bombards its building (condition %d)",
                  w.buildings.at(site).condition_permille));
        check(units_of(w, f.player, space_hull::frigate) == 0, "F6", "the player's nation raises nothing");

        // FLEET: stage Alpha's frigates at the moon's low orbit; the war's node is home low orbit.
        for (auto& [uid, u] : w.space_units)
            if (u.owner == f.a && u.hull == space_hull::frigate)
            {
                u.state = space_unit_state::idle;
                u.node = u.dest = {f.moon, orbital_node_kind::low_orbit};
                u.propellant = evaluate_space_design(u.hull, u.design).tank;
            }
        for (auto it = w.space_bombard_orders.begin(); it != w.space_bombard_orders.end();)
            it = w.space_units.at(it->first).owner == f.a ? w.space_bombard_orders.erase(it) : std::next(it);
        const far_space_pick fm = choose_far_space_action(w, reg, f.a, p);
        check(fm.action == far_space_action::fleet_move && fm.fleet && fm.count == frigates
                  && fm.to == orbital_node{f.home, orbital_node_kind::low_orbit},
              "F6", fmt("the fleet away from the war's node is ordered to it whole (%d units)", fm.count));
        std::vector<far_space_pick> picks;
        w.current_econ_tick = k_campaign_settle_ticks + 9;
        run_nation_far_space_ai(w, reg, &picks);
        int going = 0;
        for (const auto& [uid, u] : w.space_units)
            if (u.owner == f.a && u.hull == space_hull::frigate && u.state == space_unit_state::in_transit
                && u.dest == orbital_node{f.home, orbital_node_kind::low_orbit})
                ++going;
        check(going == frigates, "F6", fmt("applied: %d Frigates in transit home", going));
    }

    // ---- F7 the battery ------------------------------------------------------------------
    {
        recipe_registry greg;
        ground g;
        build_ground(g);
        world& w = g.w;
        space_fixture::hold_every_node(w, g.a);
        grant_far_space(w, g.a);
        // Alpha's pad, built: the battery is the call, not the pad.
        const entity_id pad = space_fixture::add_pad(w, g.a, g.tiles_a[1], 10.0f);
        (void)pad;
        const space_ground_pick calm = score_nation_space_ground(w, greg, g.a, k_campaign_settle_ticks, false);
        declare_hostile(w, g.b, g.a);
        const space_ground_pick no_ship = score_nation_space_ground(w, greg, g.a, k_campaign_settle_ticks, false);
        // A Beta Frigate in the home low orbit.
        const entity_id fid = w.create_entity();
        {
            space_unit u;
            u.id = fid;
            u.owner = g.b;
            u.hull = space_hull::frigate;
            u.design.fill(k_no_space_item);
            u.design[0] = item("drive.chemical");
            u.design[1] = item("tanks.standard");
            u.design[2] = item("armament.missile");
            u.design[3] = item("armour.whipple");
            u.state = space_unit_state::idle;
            u.node = u.dest = {g.home, orbital_node_kind::low_orbit};
            u.hull_points = evaluate_space_design(u.hull, u.design).hull_points;
            w.space_units.emplace(fid, u);
        }
        const space_ground_pick held = score_nation_space_ground(w, greg, g.a, k_campaign_settle_ticks);
        check(calm.type != building_type::orbital_defence_battery && no_ship.type != building_type::orbital_defence_battery
                  && held.type == building_type::orbital_defence_battery && held.block == space_ground_block::none
                  && count_of_type(w, g.a, building_type::orbital_defence_battery) == 1,
              "F7", fmt("a hostile Frigate holding home orbit: Alpha builds an orbital defence battery (block %d)",
                        static_cast<int>(held.block)));
        const space_ground_pick again = score_nation_space_ground(w, greg, g.a, k_campaign_settle_ticks + 1, false);
        check(again.type != building_type::orbital_defence_battery && count_of_type(w, g.player, building_type::orbital_defence_battery) == 0,
              "F7", "one battery on the body is enough; the player's nation is never built for");
    }

    // ---- F8 the keep-home dial -----------------------------------------------------------
    check(nation_ai_params{}.far_space_keep_base_home == 1, "F8",
          "NR-1206 is granted (Ben, 2026-11-10): the keep-base-home dial defaults ON");

    // ---- F9 determinism ------------------------------------------------------------------
    {
        far_fixture f1, f2;
        build_far(f1);
        build_far(f2);
        for (far_fixture* f : {&f1, &f2})
        {
            survey_map_regions(f->w, f->a, f->moon, 99);
            survey_map_regions(f->w, f->b, f->moon, 99);
            declare_hostile(f->w, f->b, f->a);
            for (int q = 0; q < 24; ++q)
                (void)far_quarter(f->w, reg, k_campaign_settle_ticks + q);
        }
        check(f1.w.state_hash(0) == f2.w.state_hash(0) && to_bytes(f1.w) == to_bytes(f2.w) && !f1.w.space_units.empty(),
              "F9", fmt("two far-space runs end byte-identical (%zu units, %zu bases)", f1.w.space_units.size(),
                        f1.w.offworld_bases.size()));
    }
}

} // namespace

int main()
{
    const recipe_registry reg;
    const nation_ai_params& p = reg.nation_ai();
    std::printf("space_ai_harness — BL-1589 (rival space AI)\n");
    std::printf("dials: reserve %.2f of treasury + %d quarters of space upkeep; key relief %.2f\n",
                p.space_reserve_share, p.space_reserve_upkeep_quarters, p.research_space_key_relief);

    // ---- P1 / P2 / P3 / P4 ----------------------------------------------------
    {
        fixture f;
        build(f);
        world& w = f.w;
        const float ta0 = w.nations.at(f.a).treasury;
        const float tp0 = w.nations.at(f.player).treasury;
        const int32_t pp0 = w.nations.at(f.player).astronauts;

        const space_ai_pick pre = choose_space_action(w, reg, f.a, p);
        std::vector<space_ai_pick> q0 = quarter(w, reg, k_campaign_settle_ticks);
        const space_ai_pick* a0 = pick_for(q0, f.a);
        bool comms = false;
        for (const auto& [id, a] : w.space_assets)
            if (a.owner == f.a && a.cls == space_asset_class::satellite
                && a.node.body == f.home && a.node.kind == orbital_node_kind::low_orbit)
                comms = true;
        const float sat_upkeep = reg.space_assets().upkeep[0];
        check(a0 != nullptr && a0->action == space_ai_action::comms_satellite
                  && a0->result == space_command_result::applied && comms
                  && assets_of_nation(w, f.a) == 1,
              "P1", "a keyed, funded rival's first pick is a comms satellite to home low orbit, applied");
        // The quarter's step paid the satellite's first upkeep (travel 0: active now).
        check(a0 != nullptr && pre.cost == 0.0f && pre.cost == a0->cost
                  && std::fabs(w.nations.at(f.a).treasury - (ta0 - a0->cost - sat_upkeep)) < 1.0f,
              "P1", fmt("treasury debited the quote %.0f (+ upkeep %.0f): %.0f -> %.0f",
                        a0 ? a0->cost : 0.0f, sat_upkeep, ta0, w.nations.at(f.a).treasury));

        std::vector<space_ai_pick> q1 = quarter(w, reg, k_campaign_settle_ticks + 1);
        const space_ai_pick* a1 = pick_for(q1, f.a);
        check(a1 != nullptr && a1->action == space_ai_action::station_core
                  && a1->result == space_command_result::applied && w.stations.size() >= 1,
              "P2", "the second quarter founds a station core");

        std::vector<uint8_t> fitted;
        bool one_a_quarter = true, acted_means_one = true;
        int prev_a = assets_of_nation(w, f.a), prev_b = assets_of_nation(w, f.b);
        bool player_row = pick_for(q0, f.player) || pick_for(q1, f.player);
        for (int q = 2; q < 20; ++q)
        {
            std::vector<space_ai_pick> qq = quarter(w, reg, k_campaign_settle_ticks + q);
            player_row |= pick_for(qq, f.player) != nullptr;
            const int na = assets_of_nation(w, f.a), nb = assets_of_nation(w, f.b);
            const space_ai_pick* pa = pick_for(qq, f.a);
            const space_ai_pick* pb = pick_for(qq, f.b);
            one_a_quarter &= (na - prev_a) <= 1 && (nb - prev_b) <= 1;
            if (pa && pa->action != space_ai_action::none)
                acted_means_one &= (na - prev_a) == 1;
            if (pb && pb->action != space_ai_action::none)
                acted_means_one &= (nb - prev_b) == 1;
            if (pa && pa->action == space_ai_action::station_module)
                fitted.push_back(pa->module);
            prev_a = na;
            prev_b = nb;
        }
        // The first four fits follow the target's head: power, habitation, life support, a Dock.
        const bool order_ok = fitted.size() >= 4
            && fitted[0] == static_cast<uint8_t>(station_module_kind::power)
            && fitted[1] == static_cast<uint8_t>(station_module_kind::habitation)
            && fitted[2] == static_cast<uint8_t>(station_module_kind::life_support)
            && fitted[3] == static_cast<uint8_t>(station_module_kind::dock);
        check(order_ok, "P2", fmt("modules follow the target layout (%zu fitted; first %d %d %d %d)",
                                   fitted.size(), fitted.size() > 0 ? fitted[0] : -1,
                                   fitted.size() > 1 ? fitted[1] : -1, fitted.size() > 2 ? fitted[2] : -1,
                                   fitted.size() > 3 ? fitted[3] : -1));
        check(one_a_quarter && acted_means_one, "P3",
              "no rival gains more than one asset in a quarter; an acting pick gains exactly one");
        // Station budget: every fitted module works (the cover check held).
        int stopped = 0, working = 0;
        for (const auto& [sid, st] : w.stations)
        {
            const station_budget bud = evaluate_station_budget(w, reg.stations(), sid, w.current_econ_tick);
            stopped += static_cast<int>(bud.stopped.size());
            working += static_cast<int>(bud.working.size());
        }
        check(stopped == 0 && working > 0, "P2",
              fmt("the cover check holds: %d modules working, %d stopped by a shortfall", working, stopped));
        check(assets_of_nation(w, f.player) == 0 && w.nations.at(f.player).treasury == tp0
                  && w.nations.at(f.player).astronauts == pp0 && !player_row,
              "P4", "the player's nation owns nothing in space, its treasury and pool untouched, no pick row");
        std::printf("    rival A ended with %d assets, treasury %.0f, pool %d\n", assets_of_nation(w, f.a),
                    w.nations.at(f.a).treasury, w.nations.at(f.a).astronauts);
    }

    // ---- P5 no keys -------------------------------------------------------------
    {
        fixture f;
        build(f, /*keys=*/false);
        const std::uint64_t h0 = f.w.state_hash(0);
        std::vector<space_ai_pick> picks;
        const int issued = run_nation_space_ai(f.w, reg, &picks);
        bool all_blocked = !picks.empty();
        for (const space_ai_pick& k : picks)
            all_blocked &= k.action == space_ai_action::none && k.block == space_ai_block::no_rocketry;
        check(issued == 0 && all_blocked && f.w.space_assets.empty() && f.w.state_hash(0) == h0,
              "P5", "with no keys nothing happens: no_rocketry, no asset, hash unchanged");
    }

    // ---- P6 the walls -------------------------------------------------------------
    {
        // No pad: the rival's pad goes unstaffed.
        fixture f;
        build(f);
        for (auto& [bid, b] : f.w.buildings)
            b.workforce_assigned = 0.0f;
        const std::uint64_t h0 = f.w.state_hash(0);
        const space_ai_pick k = choose_space_action(f.w, reg, f.a, p);
        run_nation_space_ai(f.w, reg);
        check(k.block == space_ai_block::no_launchpad && f.w.space_assets.empty() && f.w.state_hash(0) == h0,
              "P6", "no staffed pad: no_launchpad, nothing touched");
    }
    {
        // Reserve: a treasury that covers the quote but not the quote plus its share.
        fixture f;
        build(f);
        const space_ai_pick full = choose_space_action(f.w, reg, f.a, p);
        f.w.nations.at(f.a).treasury = full.cost * 1.5f;
        const std::uint64_t h0 = f.w.state_hash(0);
        const float t0 = f.w.nations.at(f.a).treasury;
        std::vector<space_ai_pick> picks;
        run_nation_space_ai(f.w, reg, &picks);
        const space_ai_pick* k = pick_for(picks, f.a);
        check(k && k->action == space_ai_action::none && k->block == space_ai_block::reserve
                  && f.w.nations.at(f.a).treasury == t0 && assets_of_nation(f.w, f.a) == 0,
              "P6", fmt("inside the reserve: reserve, nothing spent (treasury %.0f, quote %.0f)", t0, full.cost));
        (void)h0;
    }
    {
        // Crew: the comms satellite goes, then an empty pool founds nothing.
        fixture f;
        build(f);
        f.w.nations.at(f.a).astronauts = 0;
        quarter(f.w, reg, k_campaign_settle_ticks);
        const std::uint64_t h0 = f.w.state_hash(0);
        const std::size_t n0 = f.w.space_assets.size();
        const space_ai_pick k = choose_space_action(f.w, reg, f.a, p);
        check(k.action == space_ai_action::none && k.block == space_ai_block::crew_short
                  && f.w.state_hash(0) == h0 && f.w.space_assets.size() == n0,
              "P6", "an empty astronaut pool founds no station: crew_short, nothing touched");
    }
    // BL-1801 (NR-1284): signal delay is retired, so no pending order blocks a pick.

    // ---- P7 settle ------------------------------------------------------------------
    {
        fixture f;
        build(f);
        f.w.current_econ_tick = k_campaign_settle_ticks - 1;
        const std::uint64_t h0 = f.w.state_hash(0);
        std::vector<space_ai_pick> picks;
        const int issued = run_nation_space_ai(f.w, reg, &picks);
        check(issued == 0 && picks.empty() && f.w.state_hash(0) == h0, "P7",
              "in the settle the pass does nothing at all");
    }

    // ---- P8 determinism -----------------------------------------------------------------
    {
        fixture f1, f2;
        build(f1);
        build(f2);
        programme(f1, reg);
        programme(f2, reg);
        const std::uint64_t h1 = f1.w.state_hash(0), h2 = f2.w.state_hash(0);
        check(h1 == h2 && to_bytes(f1.w) == to_bytes(f2.w) && !f1.w.space_assets.empty(), "P8",
              fmt("two runs end equal: hash %016llX, %zu assets, snapshots byte-identical",
                  static_cast<unsigned long long>(h1), f1.w.space_assets.size()));
    }

    // ---- P9 through the step -----------------------------------------------------------
    {
        // BL-1642 (the tick is a month): the pick is one a QUARTER, on the quarter's last
        // month (is_quarter_tick), so the row steps the first such month past the settle.
        int qt = k_campaign_settle_ticks;
        while (!is_quarter_tick(qt))
            ++qt;
        fixture f;
        build(f);
        const int keep_tick = f.w.current_econ_tick;
        if (keep_tick < qt)
            f.w.current_econ_tick = qt;
        economy_report rep;
        run_nation_step(f.w, reg, rep, qt);
        const space_ai_pick* k = pick_for(rep.space_picks, f.a);
        check(k != nullptr && k->action == space_ai_action::comms_satellite && pick_for(rep.space_picks, f.player) == nullptr
                  && rep.space_assets.launched >= 1,
              "P9", fmt("run_nation_step files the picks (%zu rows) and the launch reaches the asset step (%d launched)",
                        rep.space_picks.size(), rep.space_assets.launched));
        // P9b: the pick is MONTHLY (Ben, 2026-11-14: national policy every month; it was one
        // a quarter, BL-1642) - a month that is not the quarter's last files it too, and
        // still never for the player.
        fixture g;
        build(g);
        if (g.w.current_econ_tick < qt + 1)
            g.w.current_econ_tick = qt + 1;
        economy_report rg;
        run_nation_step(g.w, reg, rg, qt + 1);
        const space_ai_pick* kg = pick_for(rg.space_picks, g.a);
        check(!is_quarter_tick(qt + 1) && kg != nullptr && kg->action == space_ai_action::comms_satellite
                  && pick_for(rg.space_picks, g.player) == nullptr,
              "P9b", fmt("a month that is not the quarter's last takes the space pick too: monthly, as ruled"
                         " (%zu rows)", rg.space_picks.size()));
    }

    // ---- G1..G7 BL-1615 the groundwork: pads and centres --------------------------------
    // A registry with the two buildings priced and timed as scripts/economy.lua
    // authors them (500 / 4 quarters; 300 / 3 quarters): the default one prices
    // every build at zero and builds it instantly.
    recipe_registry greg;
    {
        building_economics e = greg.economics(building_type::launchpad);
        e.build_cost = 500.0f;
        e.build_duration_ticks = 4.0f;
        greg.set_economics(building_type::launchpad, e);
        building_economics c = greg.economics(building_type::astronaut_training_centre);
        c.build_cost = 300.0f;
        c.build_duration_ticks = 3.0f;
        greg.set_economics(building_type::astronaut_training_centre, c);
    }
    {
        ground g;
        build_ground(g);
        world& w = g.w;
        const int tick = k_campaign_settle_ticks;

        // G6 first, on the fresh fixture: nothing is held yet.
        {
            const std::uint64_t h0 = w.state_hash(0);
            const space_ground_pick k = score_nation_space_ground(w, greg, g.a, tick);
            check(k.block == space_ground_block::no_rocketry && w.state_hash(0) == h0 && w.buildings.empty(),
                  "G6", "no Rocketry: no_rocketry, nothing built, hash unchanged");
        }
        hold_dispatch_only(w, g.a);
        hold_dispatch_only(w, g.b);
        hold_dispatch_only(w, g.player);
        {
            const std::uint64_t h0 = w.state_hash(0);
            const space_ground_pick k = score_nation_space_ground(w, greg, g.a, k_campaign_settle_ticks - 1);
            check(k.block == space_ground_block::not_scored && w.state_hash(0) == h0,
                  "G6", "in the settle the pass does nothing, Rocketry or not");
        }
        {
            const float keep = w.nations.at(g.a).treasury;
            w.nations.at(g.a).treasury = 10.0f;
            const std::uint64_t h0 = w.state_hash(0);
            const space_ground_pick k = score_nation_space_ground(w, greg, g.a, tick);
            check(k.block == space_ground_block::treasury && k.type == building_type::launchpad
                      && w.state_hash(0) == h0 && w.buildings.empty(),
                  "G6", fmt("a treasury short of twice the capex (%.0f) builds nothing: treasury", k.cost));
            w.nations.at(g.a).treasury = keep;
        }

        // G1: a rival with Rocketry and money builds its pad, on its own ground, nearest its capital.
        const float ta0 = w.nations.at(g.a).treasury;
        const space_ground_pick a1 = score_nation_space_ground(w, greg, g.a, tick);
        const entity_id pad_a = own_of_type(w, g.a, building_type::launchpad);
        check(a1.block == space_ground_block::none && a1.type == building_type::launchpad
                  && pad_a != null_entity && w.buildings.at(pad_a).tile == g.tiles_a[0]
                  && w.nations.at(g.a).treasury < ta0,
              "G1", fmt("a rival with Rocketry builds a Launchpad on its own capital tile (capex %.0f; treasury %.0f -> %.0f)",
                        a1.cost, ta0, w.nations.at(g.a).treasury));
        check(w.buildings.at(pad_a).workforce_assigned > 0.0f, "G1",
              fmt("the pad is staffed at placement (workforce %.2f), so it counts once complete",
                  w.buildings.at(pad_a).workforce_assigned));
        {
            const space_ground_pick again = score_nation_space_ground(w, greg, g.a, tick + 1);
            check(again.block == space_ground_block::nothing_wanted
                      && count_of_type(w, g.a, building_type::launchpad) == 1,
                  "G1", "a pad building counts: the next evaluation wants nothing (one pad)");
        }

        // G2: a second nation builds its own pad on the same body; a nation's second is refused.
        const space_ground_pick b1 = score_nation_space_ground(w, greg, g.b, tick);
        const entity_id pad_b = own_of_type(w, g.b, building_type::launchpad);
        check(b1.block == space_ground_block::none && pad_b != null_entity && pad_b != pad_a
                  && w.tiles.at(w.buildings.at(pad_b).tile).body == w.tiles.at(w.buildings.at(pad_a).tile).body,
              "G2", "a second nation builds its own Launchpad on the same body");
        {
            const placement_rules::placement_result second =
                placement_rules::can_place_in_world(w, g.tiles_a[1], building_type::launchpad,
                                                    resource_type::iron_ore, -1.0f, g.a);
            const placement_rules::placement_result third =
                placement_rules::can_place_in_world(w, g.tiles_p[1], building_type::launchpad,
                                                    resource_type::iron_ore, -1.0f, g.player);
            check(second.reason == placement_rules::placement_reason::launchpad_exists
                      && std::string(second.message())
                             == "Your nation already has a launchpad on this body"
                      && third.ok(),
                  "G2", fmt("one pad per nation per body: A's second refused (\"%s\"); the player's first admitted",
                            second.message()));
        }

        // G3: the player's nation is never built for, keyed and funded as it is.
        {
            const std::uint64_t h0 = w.state_hash(0);
            const space_ground_pick k = score_nation_space_ground(w, greg, g.player, tick);
            check(k.block == space_ground_block::not_scored && w.state_hash(0) == h0
                      && own_of_type(w, g.player, building_type::launchpad) == null_entity,
                  "G3", "the player's nation is never built for: not_scored, hash unchanged");
        }

        // G4: no centre while the pad still builds; the pad complete, the centre follows. Rocketry
        // opens both (Ben, 2026-12-28), so a pad with no training key no longer happens.
        {
            const space_ground_pick k = score_nation_space_ground(w, greg, g.a, tick + 2);
            check(k.block == space_ground_block::nothing_wanted
                      && own_of_type(w, g.a, building_type::astronaut_training_centre) == null_entity,
                  "G4", "a pad still building: no centre");
        }
        finish(w, pad_a);
        space_fixture::hold_every_node(w, g.a);
        {
            // The pad is complete, so one-site-per-tile does not hold the capital tile.
            const space_ground_pick k = score_nation_space_ground(w, greg, g.a, tick + 3);
            const entity_id c = own_of_type(w, g.a, building_type::astronaut_training_centre);
            check(k.block == space_ground_block::none && k.type == building_type::astronaut_training_centre
                      && c != null_entity && w.buildings.at(c).workforce_assigned > 0.0f,
                  "G4", fmt("the key held: an Astronaut Training Centre follows (capex %.0f), staffed", k.cost));
            const space_ground_pick k2 = score_nation_space_ground(w, greg, g.a, tick + 4);
            check(k2.block == space_ground_block::nothing_wanted
                      && count_of_type(w, g.a, building_type::astronaut_training_centre) == 1,
                  "G4", "one centre: the next evaluation wants nothing");
        }

        // G5: the completed pad lets the space pick launch: a comms satellite within 4 quarters.
        {
            // BL-1922: the pad buys the rocket its launch uses up, off this shelf.
            market_component& shelf = w.markets.at(space_fixture::add_shelf(w, g.home));
            constexpr std::size_t ro = static_cast<std::size_t>(resource_type::rockets);
            shelf.base_price[ro] = shelf.price[ro] = 2000.0f;
            shelf.inventory[ro] = 8.0f;
            const space_ai_pick pre = choose_space_action(w, greg, g.a, p);
            std::printf("    rival A before: action %d block %d cost %.0f\n", static_cast<int>(pre.action),
                        static_cast<int>(pre.block), pre.cost);
            int launched_q = -1;
            for (int q = 0; q < 4 && launched_q < 0; ++q)
            {
                const std::vector<space_ai_pick> picks = quarter(w, greg, tick + 5 + q);
                const space_ai_pick* k = pick_for(picks, g.a);
                if (k && k->action == space_ai_action::comms_satellite && k->result == space_command_result::applied)
                    launched_q = q;
            }
            check(launched_q >= 0 && assets_of_nation(w, g.a) >= 1 && assets_of_nation(w, g.player) == 0,
                  "G5", fmt("with its own pad complete, rival A launches a comms satellite (quarter %d after)",
                            launched_q));
            const space_ai_pick kb = choose_space_action(w, greg, g.b, p);
            check(kb.block == space_ai_block::no_launchpad, "G5",
                  "rival B's pad still building: no_launchpad, as the launch gate reads it");
        }
    }

    // ---- G8 BL-1980 a rival saves for its Launchpad ---------------------------------------
    {
        ground g;
        build_ground(g);
        world& w = g.w;
        hold_dispatch_only(w, g.a);
        hold_dispatch_only(w, g.player);
        const int tick = k_campaign_settle_ticks;
        corp_ai_params sp;
        const auto earn = [&](entity_id n, double net, int months) {
            std::vector<quarterly_return>& r = w.nations.at(n).returns;
            r.clear();
            for (int i = 0; i < months; ++i)
            {
                quarterly_return q{};
                q.net = net;
                r.push_back(q);
            }
        };
        w.nations.at(g.a).treasury = 100.0f;
        const space_ground_pick k = score_nation_space_ground(w, greg, g.a, tick);
        const float target = 2.0f * k.cost;
        const float gap    = target - 100.0f;
        const double inside = 1.01 * gap / sp.launchpad_saving_months, outside = 0.99 * gap / sp.launchpad_saving_months;
        const auto saves = [&](const corp_ai_params& q) { return launchpad_saving(w, g.a, k, q); };
        check(k.block == space_ground_block::treasury && k.type == building_type::launchpad && k.cost > 0.0f, "G8",
              fmt("the pad waits on the treasury alone (capex %.0f)", k.cost));
        check(saves(sp) == 0.0f, "G8", "no return filed yet: no saving");
        earn(g.a, inside, 12);
        check(saves(sp) == target, "G8", fmt("its surplus reaches the sum in time: plants must leave %.0f", target));
        earn(g.a, outside, 12);
        check(saves(sp) == 0.0f, "G8", "a surplus just too small to reach it in time: it goes on building");
        earn(g.a, -5.0, 12);
        check(saves(sp) == 0.0f, "G8", "a nation losing money does not save");
        earn(g.a, -1.0e6, 12);
        for (int i = 0; i < 12; ++i) { quarterly_return q{}; q.net = inside; w.nations.at(g.a).returns.push_back(q); }
        check(saves(sp) == target, "G8", "only the last year's returns are read");
        corp_ai_params off = sp;
        off.launchpad_saving_months = 0;
        check(saves(off) == 0.0f, "G8", "the dial at 0 turns it off");
        earn(g.player, inside, 12);
        w.nations.at(g.player).treasury = 100.0f;
        check(launchpad_saving(w, g.player, score_nation_space_ground(w, greg, g.player, tick), sp) == 0.0f, "G8",
              "the player's nation never saves");
        space_ground_pick other = k;
        other.type = building_type::processing_facility;
        space_ground_pick unsited = k;
        unsited.block = space_ground_block::no_site;
        check(launchpad_saving(w, g.a, other, sp) == 0.0f && launchpad_saving(w, g.a, unsited, sp) == 0.0f, "G8",
              "nothing but a Launchpad is saved for, and never one with nowhere to stand");
    }
    // Through the step: the same world, with one thing worth building. The dial off, it is built;
    // saving, a mine or a works waits; a generator its grid is short of does not. With the sum in hand the pad goes up first, so nothing is saved for.
    {
        enum class work { mine, works, generator };
        const int limit = corp_ai_params{}.launchpad_saving_months;
        // @p queued >= 0 stages G9: a works with upkeep in a small market, that many of the same
        // works waiting in its own build queue (the player's, @p own false), and @p margin to clear.
        const auto run = [&](float treasury, int months, work what = work::mine, int queued = -1, float margin = 0.0f, bool own = true) {
            ground g;
            build_ground(g);
            world& w = g.w;
            hold_dispatch_only(w, g.a);
            constexpr std::size_t fe = static_cast<std::size_t>(resource_type::iron_ore);
            recipe_registry mreg = greg;
            building_economics e = mreg.economics(building_type::extraction_site);
            e.base_rate = 10.0f;
            e.maintenance = 0.0f;
            e.base_wage = 0.0f;
            e.build_cost = 100.0f;
            e.build_duration_ticks = 2.0f;
            mreg.set_economics(building_type::extraction_site, e);
            market_component& shelf = w.markets.at(space_fixture::add_shelf(w, g.home));
            shelf.base_price[fe] = shelf.price[fe] = 40.0f;
            shelf.demand[fe] = 1000.0f;
            if (what == work::mine)
                for (const entity_id t : g.tiles_a)
                {
                    w.tiles.at(t).resource_deposit[fe]   = 1.0f;
                    w.tiles.at(t).resource_remaining[fe] = 100000.0f;
                }
            nation_component& nc = w.nations.at(g.a);
            if (what != work::mine)
            {
                const std::size_t out = static_cast<std::size_t>(what == work::works ? resource_type::steel
                                                                                     : resource_type::power);
                building_economics pe = e;
                pe.base_rate = 2.0f;
                if (queued >= 0)
                    pe.maintenance = 25.0f;
                mreg.set_economics(building_type::processing_facility, pe);
                recipe r;
                r.name  = "test_works";
                r.group = "Test Works";
                r.outputs[out] = 3.0f;
                mreg.add_recipe(r);
                shelf.base_price[out] = shelf.price[out] = 40.0f;
                shelf.demand[out] = queued >= 0 ? 20.0f : 1000.0f;
                for (int i = 0; i < queued; ++i)
                {
                    world::queued_build o;
                    o.nation = own ? g.a : g.player;
                    o.tile   = g.tiles_a[1];
                    o.type   = building_type::processing_facility;
                    o.target = resource_type::steel;
                    o.recipe = mreg.recipe_id("test_works");
                    w.build_queue.push_back(o);
                }
                shelf.centre_tile = g.tiles_a[1]; // the plant stands at the market, so nothing is hauled
                if (what == work::generator)
                {
                    // A staffed site that draws power, on a grid with no generator: the grid is short.
                    grid_goods_params gg;
                    gg.is_grid[out] = true;
                    mreg.set_grid_goods(gg);
                    building_upkeep_params up;
                    up.goods[static_cast<std::size_t>(building_type::extraction_site)]
                            [static_cast<std::size_t>(era_band::any)][out] = 1.0f;
                    mreg.set_building_upkeep(up);
                    province pv;
                    pv.body  = g.home;
                    pv.tiles = g.tiles_a;
                    pv.id    = static_cast<std::uint32_t>(g.tiles_a.front());
                    w.provinces.provinces = {pv};
                    for (const entity_id t : g.tiles_a)
                    {
                        w.provinces.tile_province[t] = pv.id;
                        w.tiles.at(t).road_edges = road_edges_on_every_side(1);
                    }
                }
                // A plant is offered beside a nation's own site; on a grid, the site is what draws.
                const entity_id bid = w.create_entity();
                building_component b{};
                b.tile = g.tiles_a[1];
                b.type = building_type::extraction_site;
                b.target_resource = resource_type::iron_ore;
                b.workforce_assigned = 0.5f;
                b.workforce_target = 100;
                w.buildings[bid] = b;
                nc.state_assets.push_back(bid);
            }
            nc.treasury = treasury;
            for (int i = 0; i < 12; ++i)
            {
                quarterly_return q{};
                q.net = 200.0;
                nc.returns.push_back(q);
            }
            corp_ai_params q;
            q.launchpad_saving_months = months;
            if (queued >= 0)
                q.new_works_min_margin = margin;
            economy_report rep;
            run_corp_strategic_step(w, mreg, rep, k_campaign_settle_ticks, q);
            struct { int first, second, works; } n{
                count_of_type(w, g.a, building_type::extraction_site), count_of_type(w, g.a, building_type::launchpad),
                count_of_type(w, g.a, building_type::processing_facility)};
            return n;
        };
        const auto off = run(900.0f, 0), on = run(900.0f, limit), rich = run(50000.0f, limit);
        const auto w_off = run(900.0f, 0, work::works), w_on = run(900.0f, limit, work::works);
        const auto g_off = run(900.0f, 0, work::generator), g_on = run(900.0f, limit, work::generator);
        check(off.first > 0 && off.second == 0, "G8", fmt("the dial off: the mine is built, no pad (%d mines)", off.first));
        check(on.first == 0 && on.second == 0, "G8", fmt("saving: the mine waits (%d mines)", on.first));
        check(rich.first > 0 && rich.second == 1, "G8", fmt("the sum in hand: the pad goes up and the mine with it (%d mines, %d pad)", rich.first, rich.second));
        check(w_off.works > 0 && w_on.works == 0 && w_on.second == 0, "G8",
              fmt("a works waits as a mine does (%d with the dial off, %d saving)", w_off.works, w_on.works));
        check(g_off.works > 0 && g_on.works > 0 && g_on.second == 0, "G8",
              fmt("a generator its grid is short of does not wait (%d with the dial off, %d saving)", g_off.works, g_on.works));

        const float ask = 0.35f;
        const auto alone = run(900.0f, 0, work::works, 0, ask), behind = run(900.0f, 0, work::works, 100, ask),
                   lax   = run(900.0f, 0, work::works, 100, 0.0f),
                   unseen = run(900.0f, 0, work::works, 100, ask, false);
        check(alone.works > 0, "G9", fmt("nothing else to come: the works is built (%d)", alone.works));
        check(behind.works == 0, "G9", fmt("its own build queue will floor its price: it is not (%d)", behind.works));
        check(unseen.works == alone.works, "G9", fmt("the player's waiting orders are private: it is built as with none (%d)", unseen.works));
        check(lax.works > 0, "G9", fmt("it is the margin that stops it: with none asked it is built (%d)", lax.works));
    }

    // ---- G7 determinism of the groundwork ---------------------------------------------------
    {
        ground g1, g2;
        build_ground(g1);
        build_ground(g2);
        for (ground* g : {&g1, &g2})
        {
            space_fixture::hold_every_node(g->w, g->a);
            space_fixture::hold_every_node(g->w, g->b);
            for (int t = 0; t < 3; ++t)
            {
                (void)score_nation_space_ground(g->w, greg, g->a, k_campaign_settle_ticks + t);
                (void)score_nation_space_ground(g->w, greg, g->b, k_campaign_settle_ticks + t);
                for (auto& [bid, b] : g->w.buildings)
                    if (b.type == building_type::launchpad)
                        finish(g->w, bid);
            }
        }
        check(g1.w.state_hash(0) == g2.w.state_hash(0) && to_bytes(g1.w) == to_bytes(g2.w)
                  && g1.w.buildings.size() == 4,
              "G7", fmt("two groundwork runs end equal: %zu buildings, snapshots byte-identical",
                        g1.w.buildings.size()));
    }

    // ---- B1..B6 BL-1637 the pad's intake: a staffed pad banks boost (SPACE_ASSETS.md § Boost) --
    {
        const space_asset_params& sp = reg.space_assets();
        const float res_mult = 2.0f; // the authored fair-price ceiling (economy.lua price_band)
        const std::size_t ci = static_cast<std::size_t>(resource_type::spacecraft_components);
        const std::size_t pi = static_cast<std::size_t>(resource_type::propellant);
        const auto row_of = [](const std::map<std::pair<entity_id, entity_id>, std::array<float, resource_count>>& m,
                               entity_id n, entity_id mid, std::size_t r) {
            const auto it = m.find(std::make_pair(n, mid));
            return it == m.end() ? 0.0f : it->second[r];
        };
        const auto pad_of = [](const world& w, entity_id n) {
            for (const entity_id bid : w.nations.at(n).state_assets)
                if (w.buildings.count(bid) != 0 && w.buildings.at(bid).type == building_type::launchpad)
                    return bid;
            return null_entity;
        };
        const auto empty_pads = [](world& w) {
            for (auto& [bid, b] : w.buildings)
                if (b.type == building_type::launchpad)
                    b.boost = 0.0f;
        };
        const float intake = sp.boost_per_day * static_cast<float>(k_econ_tick_days);
        const float want_c = intake * sp.boost_goods_scale * sp.boost_components_share;
        const float want_p = intake * sp.boost_goods_scale - want_c;

        fixture f;
        build(f);
        world& w = f.w;
        empty_pads(w);
        const float c0 = w.markets.at(f.market).inventory[ci], p0 = w.markets.at(f.market).inventory[pi];
        economy_report rep;
        run_pad_intake(w, sp, res_mult, rep);
        bool all = true;
        for (const entity_id n : {f.a, f.b, f.player})
            all = all && std::fabs(row_of(rep.wants, n, f.market, ci) - want_c) < 1.0e-3f
                && std::fabs(row_of(rep.wants, n, f.market, pi) - want_p) < 1.0e-3f
                && std::fabs(row_of(rep.purchases, n, f.market, ci) - want_c) < 1.0e-3f
                && std::fabs(row_of(rep.purchases, n, f.market, pi) - want_p) < 1.0e-3f
                && std::fabs(w.buildings.at(pad_of(w, n)).boost - intake) < 1.0e-3f;
        check(all && rep.hauler_wants.empty()
                  && std::fabs((c0 - w.markets.at(f.market).inventory[ci]) - 3.0f * want_c) < 1.0e-2f
                  && std::fabs((p0 - w.markets.at(f.market).inventory[pi]) - 3.0f * want_p) < 1.0e-2f,
              "B1", fmt("every padded nation, the player's included, posts and draws %.1f components + %.1f propellant "
                        "off its own market and banks %.1f boost", want_c, want_p, intake));

        // R4: a satellite to home low orbit spends its lot's worth of boost, and the
        // intake buys that boost in the lot's ratio (a quarter of the goods, 2026-12-24).
        const space_launch_quote sat = quote_space_launch(w, sp, f.a, space_asset_class::satellite,
                                                          orbital_node{f.home, orbital_node_kind::low_orbit});
        const float sat_c = sat.boost * sp.boost_components_share;
        check(std::fabs(sat_c - sp.components_lot[0]) < 0.5f && std::fabs((sat.boost - sat_c)
                  - sp.propellant_per_dv[0] * static_cast<float>(sat.dv)) < 0.5f,
              "B2", fmt("a satellite to home low orbit spends %.1f boost: %.1f components + %.1f propellant at the intake's "
                        "ratio, the old lot's %.0f + %.1f", sat.boost, sat_c, sat.boost - sat_c,
                        sp.components_lot[0], sp.propellant_per_dv[0] * static_cast<float>(sat.dv)));

        // A full pad stops drawing: no want, no draw.
        for (auto& [bid, b] : w.buildings)
            if (b.type == building_type::launchpad)
                b.boost = sp.boost_cap;
        const unsigned long long h_full = w.state_hash(0);
        economy_report rf;
        run_pad_intake(w, sp, res_mult, rf);
        check(rf.wants.empty() && rf.purchases.empty() && w.state_hash(0) == h_full, "B3",
              "a full pad posts nothing and draws nothing; the world is not touched");

        // A short shelf: drawn as far as it goes, in ratio; the want stays whole.
        empty_pads(w);
        w.markets.at(f.market).inventory[ci] = want_c * 0.5f; // half a pad's components, shared by three
        economy_report rs;
        run_pad_intake(w, sp, res_mult, rs);
        const entity_id pa = pad_of(w, f.a);
        const float da_c = row_of(rs.purchases, f.a, f.market, ci), da_p = row_of(rs.purchases, f.a, f.market, pi);
        check(std::fabs(row_of(rs.wants, f.a, f.market, ci) - want_c) < 1.0e-3f && da_c > 0.0f && da_c < want_c
                  && std::fabs(da_p / da_c - want_p / want_c) < 1.0e-3f
                  && std::fabs(w.buildings.at(pa).boost * sp.boost_goods_scale - (da_c + da_p)) < 1.0e-3f
                  && w.markets.at(f.market).inventory[ci] >= 0.0f,
              "B4", fmt("a short shelf is drawn as far as it goes, the goods in ratio (%.2f + %.2f); the want stays whole",
                        da_c, da_p));
        w.markets.at(f.market).inventory[ci] = c0;

        // Over the fair-price ceiling the components neither bid nor draw, so nothing is banked.
        empty_pads(w);
        w.markets.at(f.market).price[ci] = space_fixture::k_components_price * 2.5f;
        economy_report rc;
        run_pad_intake(w, sp, res_mult, rc);
        check(row_of(rc.wants, f.a, f.market, ci) == 0.0f && std::fabs(row_of(rc.hauler_wants, f.a, f.market, ci) - want_c) < 1.0e-3f
                  && row_of(rc.purchases, f.a, f.market, pi) == 0.0f && w.buildings.at(pa).boost == 0.0f,
              "B5", "a good over the ceiling does not bid (its want goes to the hauler-only register), and the pad banks nothing");
        w.markets.at(f.market).price[ci] = space_fixture::k_components_price;

        // Walls: no keys, an unstaffed pad, the settle - no want, no draw. A bare treasury draws nothing.
        fixture nk;
        build(nk, /*keys=*/false);
        empty_pads(nk.w);
        economy_report r_nk;
        run_pad_intake(nk.w, sp, res_mult, r_nk);
        fixture us;
        build(us);
        empty_pads(us.w);
        for (auto& [bid, b] : us.w.buildings)
            if (b.type == building_type::launchpad)
                b.workforce_assigned = 0.0f;
        economy_report r_us;
        run_pad_intake(us.w, sp, res_mult, r_us);
        fixture st;
        build(st);
        empty_pads(st.w);
        st.w.current_econ_tick = k_campaign_settle_ticks - 1;
        economy_report r_st;
        run_pad_intake(st.w, sp, res_mult, r_st);
        fixture po;
        build(po);
        empty_pads(po.w);
        po.w.nations.at(po.a).treasury = 0.0f;
        economy_report r_po;
        run_pad_intake(po.w, sp, res_mult, r_po);
        check(r_nk.wants.empty() && r_us.wants.empty() && r_st.wants.empty()
                  && r_nk.purchases.empty() && r_us.purchases.empty() && r_st.purchases.empty()
                  && std::fabs(row_of(r_po.wants, po.a, po.market, ci) - want_c) < 1.0e-3f && row_of(r_po.purchases, po.a, po.market, ci) == 0.0f
                  && po.w.buildings.at(pad_of(po.w, po.a)).boost == 0.0f,
              "B6", "no Rocketry, an unstaffed pad, the settle: no want, no draw; an empty treasury posts its want and draws nothing");

        // The treasury bound sees the tick's other draws (cold review): a nation whose
        // construction already booked most of its treasury banks only what is left.
        fixture tb;
        build(tb);
        empty_pads(tb.w);
        const market_component& tm = tb.w.markets.at(tb.market);
        const float bill = want_c * posted_price(tm, ci) + want_p * posted_price(tm, pi);
        tb.w.nations.at(tb.a).treasury = 1.5f * bill;
        economy_report r_tb;
        r_tb.purchases[std::make_pair(tb.a, tb.market)][ci] = bill / posted_price(tm, ci); // a bill's worth booked
        run_pad_intake(tb.w, sp, res_mult, r_tb);
        const float banked = tb.w.buildings.at(pad_of(tb.w, tb.a)).boost;
        check(std::fabs(banked - 0.5f * intake) < 1.0e-2f, "B7",
              fmt("a treasury of 1.5 bills with one bill already booked this tick banks half an intake (%.2f of %.1f)",
                  banked, intake));
    }

    rows_far_space(reg); // BL-1608
    {
        lua_state lua; // BL-1927: the shipped recipes, dials and base prices
        lua.load("scripts/recipes.lua");
        lua.load("scripts/economy.lua");
        lua.load("scripts/world_gen.lua");
        recipe_registry lreg;
        lreg.load_from_lua(lua);
        lreg.set_era(era_band::industrial);
        world_gen_config gen;
        gen.load_from_lua(lua);
        rows_rocket_rivals(lreg, gen.kepler_base_price);
    }

    std::printf("\nspace_ai_harness: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
