// ---------------------------------------------------------------------------
// rocket_flight_harness - BL-1923 (trade between bodies by rocket), the proof
// ---------------------------------------------------------------------------
// docs/economy/TRADE.md § Trade between bodies: rockets; docs/military/SPACE_FLEETS.md
// § Space convoys, § Blockade; docs/economy/SUPPLY.md § A shipment. A hand-built world: a
// star, a home planet, its airless moon, a far planet; a market on each; nation A with a
// running Launchpad on the home planet and the moon; nation B, its enemy when a row says so.
// Every good is posted at 50 and stocked by the row that needs it. Rows:
//
//   L1  a MIXED LOAD under the weight cap, best margin per unit of weight first, each good
//       held to its shelf; a good of no haul weight never flies
//   L2  the treasury and the far market's room each bound the mix; cargo in flight counts
//   O1  an ORDER is loaded first and flies at a loss; its month is shared between rockets
//   O2  an order waits for boost it lacks; a full bank flies what it can lift
//   T1  the LAUNCH RULE on both sides of its threshold, the expected return counted
//   G1  RANGE: a pair one way allows and a round trip does not
//   B1  BOOST for both legs, off the pad at launch; short of it, the rocket waits
//   P1  the price of boost is the intake basket's at the pad's market
//   F1  a ROUND TRIP: cargo landed, the return leaves the same day with what pays, home with
//       the pad's rocket worn; F2 the same empty when nothing pays; F3 an order home first
//   W1  ONE WAY: the rocket less its wear is listed on the far market; no boost home
//   H1  interdiction, H2 escort, H3 blockade, H4 a far pad gone or idle, H5 no home pad
//   C1  CONSERVATION of goods, credits and rockets over launch, landing and wear (a loss: H1)
//   V1  SAVE and reload mid-flight: same hash then and after; a tampered order refused
//   V2  an OLD stream's Hauler cargo is dropped whole, its riding convoy landed; its trade
//       between bodies dropped with its points
//   D1  two runs byte-identical; D2 the live orbital angles change nothing
//   N1  trade points carry nothing between bodies: no leg, and the door refuses
//   N2  the trade pass launches and the day walk flies: the wiring
//   S1..S9  STATIONS: a trip to one on the pad's own body and back with crystals; the Dock's
//       month; an idle Dock; orders; a RELAY past one fuelling; a station lost in flight; save
//   N3  a Lander's flight meets the same hazards, is handed over and erased
//
// Build: bash tools/verify/build_lua_harness.sh rocket_flight_harness
// ---------------------------------------------------------------------------

#include "world/corp_command.hpp"
#include "world/digitisation_tree_data.hpp"
#include "world/early_space_tree_data.hpp"
#include "world/economy_system.hpp"
#include "world/nation_tech.hpp"
#include "world/orbital_graph.hpp"
#include "world/orbital_market.hpp"
#include "world/stations.hpp"
#include "world/recipe_registry.hpp"
#include "world/rocket_flights.hpp"
#include "world/space_assets.hpp"
#include "world/space_tech_keys.hpp"
#include "world/space_units.hpp"
#include "world/stance.hpp"
#include "world/supply_system.hpp"
#include "world/trade.hpp"
#include "world/war.hpp"
#include "world/world.hpp"
#include "world/world_save.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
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
    char buf[1000];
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

bool from_bytes(const std::string& b, world& w)
{
    std::istringstream is(b, std::ios::binary);
    return read_world_snapshot(w, is);
}

using rt = resource_type;
constexpr std::size_t ix(rt r) { return static_cast<std::size_t>(r); }
constexpr std::size_t PR = ix(rt::propellant);
constexpr std::size_t SC = ix(rt::spacecraft_components);
constexpr std::size_t RK = ix(rt::rockets);
constexpr std::size_t ORE = ix(rt::iron_ore);
constexpr std::size_t COPPER = ix(rt::copper_ore);
constexpr std::size_t SIL = ix(rt::silica);

struct fixture
{
    world     w;
    entity_id star = null_entity, home = null_entity, moon = null_entity, far = null_entity;
    entity_id a = null_entity, b = null_entity;
    entity_id home_tile = null_entity, moon_tile = null_entity, far_tile = null_entity;
    entity_id home_mkt = null_entity, moon_mkt = null_entity, far_mkt = null_entity;
    entity_id home_pad = null_entity, moon_pad = null_entity, far_pad = null_entity;
};

entity_id add_body(world& w, const char* name, body_type t, entity_id parent, float au, float mass,
                   atmosphere_class atm)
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
    bc.mass_earths = mass;
    bc.atmosphere = atm;
    w.bodies.emplace(id, bc);
    return id;
}

entity_id add_tile(world& w, entity_id body)
{
    const entity_id id = w.create_entity();
    tile_component tc{};
    tc.body = body;
    tc.grid_x = 0;
    tc.grid_y = 0;
    w.tiles.emplace(id, tc);
    return id;
}

entity_id add_market(world& w, entity_id body, entity_id centre)
{
    const entity_id id = w.create_entity();
    market_component m{};
    m.body = body;
    m.centre_tile = centre;
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        m.base_price[r] = 50.0f;
        m.price[r] = 0.0f;     // posted = base
        m.inventory[r] = 0.0f; // each row stocks what it needs
    }
    m.base_price[PR] = m.base_price[SC] = 0.5f; // one boost costs 0.5 to replace
    w.markets.emplace(id, m);
    return id;
}

entity_id add_pad(world& w, entity_id nation, entity_id tile, float staffed)
{
    const entity_id bid = w.create_entity();
    building_component b{};
    b.tile = tile;
    b.type = building_type::launchpad;
    b.workforce_assigned = staffed;
    b.ticks_remaining = 0;
    b.boost = 1000.0f; // banked, so a row is not also a boost check
    w.buildings.emplace(bid, b);
    w.nations.at(nation).state_assets.push_back(bid);
    return bid;
}

void grant_far_space(world& w, entity_id nation)
{
    nation_tech_state& st = w.nation_tech[nation];
    for (const io::es::effect& e : io::es::effects)
        if (e.kind == io::es::effect_kind::mechanic && e.node >= 0 && e.node < io::es::node_count)
            st.es_held.set(static_cast<std::size_t>(e.node));
    // BL-1922: these rows price the AUTHORED rocket, so no node that changes one is held
    // (rocket_works_harness proves the nodes move the stats).
    for (const io::es::effect& e : io::es::effects)
    {
        const std::string_view s = e.subject;
        if (e.kind == io::es::effect_kind::modifier && e.node >= 0 && e.node < io::es::node_count
            && (s == "rocket_payload" || s == "rocket_range" || s == "rocket_wear" || s == "flight_boost"))
            st.es_held.reset(static_cast<std::size_t>(e.node));
    }
}

void build(fixture& f)
{
    world& w = f.w;
    f.star = add_body(w, "Star", body_type::star, null_entity, 0.0f, 1.0f, atmosphere_class::none);
    f.home = add_body(w, "Home", body_type::planet, null_entity, 1.0f, 1.0f, atmosphere_class::moderate);
    f.moon = add_body(w, "Moon", body_type::moon, f.home, 0.0026f, 0.012f, atmosphere_class::none); // STAGED
    f.far  = add_body(w, "Far", body_type::planet, null_entity, 2.0f, 0.8f, atmosphere_class::thin);
    w.star_body = f.star;
    w.home_body = f.home;
    for (entity_id* n : {&f.a, &f.b})
    {
        *n = w.create_entity();
        nation_component nc;
        nc.name = (n == &f.a) ? "Alpha" : "Beta";
        w.nations.emplace(*n, nc);
    }
    f.home_tile = add_tile(w, f.home);
    f.moon_tile = add_tile(w, f.moon);
    f.far_tile  = add_tile(w, f.far);
    f.home_mkt = add_market(w, f.home, f.home_tile);
    f.moon_mkt = add_market(w, f.moon, f.moon_tile);
    f.far_mkt  = add_market(w, f.far, f.far_tile);
    for (entity_id n : {f.a, f.b})
    {
        w.nations.at(n).capital_tile = f.home_tile;
        w.nations.at(n).treasury = 5000000.0f;
        w.nations.at(n).astronauts = 60;
    }
    f.home_pad = add_pad(w, f.a, f.home_tile, 1.0f);
    f.moon_pad = add_pad(w, f.a, f.moon_tile, 1.0f);
    grant_far_space(w, f.a);
    w.nation_tech[f.b];
    for (entity_id n : {f.a, f.b})
    {
        auto& held = w.nation_tech[n].held;
        held.set();
        held.reset(static_cast<std::size_t>(io::dg::find_node("DG-NE-MK-Q2"))); // BL-1968: it cuts a flight's propellant
        for (int i = 0; i < io::dg::node_count; ++i)
        {
            const int ex = io::dg::nodes[static_cast<std::size_t>(i)].excludes;
            if (ex < 0 || !held.test(static_cast<std::size_t>(i)) || !held.test(static_cast<std::size_t>(ex)))
                continue;
            bool keyed = false;
            for (const std::string_view k : space_keys::near_space)
                keyed = keyed || node_has_mechanic(i, k);
            held.reset(static_cast<std::size_t>(keyed ? ex : i));
        }
    }
    w.tile_to_nation[f.home_tile] = f.a;
    w.tile_to_nation[f.moon_tile] = f.a;
    w.current_econ_tick = 1;
}

using sk = space_unit_slot;

space_design design_of(std::initializer_list<std::pair<sk, const char*>> items)
{
    space_design d;
    d.fill(k_no_space_item);
    const auto& cat = space_item_catalogue();
    for (const auto& [slot, id] : items)
        for (std::size_t i = 0; i < cat.size(); ++i)
            if (std::strcmp(cat[i].id, id) == 0)
                d[static_cast<std::size_t>(slot)] = static_cast<uint8_t>(i);
    return d;
}

space_design frigate_d()
{
    return design_of({{sk::drive, "drive.nuclear_thermal"}, {sk::tanks, "tanks.extended"},
                      {sk::armament, "armament.kinetic"}, {sk::armour, "armour.whipple"}});
}

/// Stage an idle frigate of @p nation at @p node (no raise: a fixture's warship).
entity_id stage_frigate(world& w, entity_id nation, orbital_node node)
{
    const space_design d = frigate_d();
    const space_design_stats st = evaluate_space_design(space_hull::frigate, d);
    space_unit u;
    u.id = w.create_entity();
    u.owner = nation;
    u.hull = space_hull::frigate;
    u.design = d;
    u.state = space_unit_state::idle;
    u.node = node;
    u.dest = node;
    u.propellant = st.tank;
    u.hull_points = st.hull_points;
    u.crew = st.crew;
    u.upkeep = st.upkeep;
    w.space_units.emplace(u.id, u);
    return u.id;
}

void stage_war(world& w, entity_id x, entity_id y)
{
    war_record r;
    r.declarer = x;
    r.defender = y;
    w.wars[{x, y}] = r;
    declare_hostile(w, x, y);
}

constexpr orbital_node_kind LOW = orbital_node_kind::low_orbit;

/// Good @p r: @p stock on @p from's shelf at @p cost, wanted (@p demand) at @p price on @p to.
void offer(world& w, entity_id from, entity_id to, std::size_t r, float stock, float cost, float price,
           float demand = 1000.0f)
{
    market_component& a = w.markets.at(from);
    market_component& b = w.markets.at(to);
    a.inventory[r]  = stock;
    a.base_price[r] = cost;
    b.base_price[r] = price;
    b.demand[r]     = demand;
}

void add(rocket_day_report& t, const rocket_day_report& d)
{
    t.landed += d.landed; t.home += d.home; t.landers += d.landers; t.lost += d.lost; t.stopped += d.stopped;
    t.battles += d.battles; t.waiting += d.waiting; t.cargo_lost += d.cargo_lost;
    t.losses.insert(t.losses.end(), d.losses.begin(), d.losses.end());
}

/// Fly until @p done says so, at most @p most days; the days' tally.
template <typename F>
rocket_day_report until(world& w, const recipe_registry& reg, int most, F done)
{
    rocket_day_report t;
    for (int i = 0; i < most && !done(t); ++i)
    {
        rocket_day_report d;
        run_rocket_day(w, reg, &d);
        add(t, d);
    }
    return t;
}
bool landed_one(const rocket_day_report& r) { return r.landed >= 1; }
bool home_one(const rocket_day_report& r) { return r.home >= 1; }

rocket_day_report days(world& w, const recipe_registry& reg, int n)
{
    return until(w, reg, n, [](const rocket_day_report&) { return false; });
}

/// The month's launches with a fresh report; the quotes flown.
std::vector<rocket_trip_quote> month(world& w, const recipe_registry& reg, economy_report* out = nullptr)
{
    economy_report report;
    std::map<entity_id, float> committed;
    std::vector<rocket_trip_quote> q;
    run_rocket_launches(w, reg, report, committed, &q);
    if (out != nullptr)
        *out = report;
    return q;
}

float aboard(const rocket_load& l, std::size_t r)
{
    for (const rocket_cargo& g : l.goods)
        if (ix(g.resource) == r)
            return g.qty;
    return 0.0f;
}

/// Units of @p r down at @p market, waiting for the clear.
float arrived(const world& w, entity_id market, std::size_t r)
{
    float n = 0.0f;
    for (const convoy_component& c : w.convoys)
        if (c.arrived && c.dest_market == market && ix(c.cargo_resource) == r)
            n += c.cargo_qty;
    for (const auto& [key, h] : w.rocket_holds) // down, and waiting to unload
        if (std::get<1>(key) == market && ix(std::get<2>(key)) == r)
            n += h.left;
    return n;
}

float flying(const world& w, std::size_t r)
{
    float n = 0.0f;
    for (const auto& [id, f] : w.rocket_flights)
        for (const rocket_cargo& g : f.cargo)
            if (ix(g.resource) == r)
                n += g.qty;
    return n;
}

bool near_to(double a, double b, double eps) { return std::fabs(a - b) <= eps; }

/// The fixture of most rows: rockets at home, ore at 50 wanted at 200 on the moon.
void ready(fixture& f, float rockets = 1.0f, float ore = 100.0f)
{
    build(f);
    f.w.buildings.at(f.home_pad).rockets = rockets;
    offer(f.w, f.home_mkt, f.moon_mkt, ORE, ore, 50.0f, 200.0f);
}

orbital_path_result surface_path(const world& w, entity_id a, entity_id b)
{
    return orbital_path(w, orbital_graph_params{}, {a, orbital_node_kind::surface}, {b, orbital_node_kind::surface});
}

/// The node halfway along the way to the moon.
orbital_node mid_node(const fixture& f)
{
    const orbital_path_result p = surface_path(f.w, f.home, f.moon);
    return p.nodes[p.nodes.size() / 2];
}

rocket_trip_quote quote(const fixture& f, const recipe_registry& reg)
{
    return quote_rocket_trip(f.w, reg, f.a, f.home_pad, f.moon_pad);
}

/// The only flight; a default one when there is not exactly one.
rocket_flight the_flight(const world& w)
{
    return w.rocket_flights.size() == 1 ? w.rocket_flights.begin()->second : rocket_flight{};
}

/// The scripted programme V1 and D1 run: trade both ways and an order, three days flown.
void programme(fixture& f, const recipe_registry& reg)
{
    ready(f, 3.0f, 300.0f);
    world& w = f.w;
    offer(w, f.moon_mkt, f.home_mkt, SIL, 60.0f, 50.0f, 150.0f);
    set_rocket_order(w, f.a, f.home_pad, f.moon_pad, rt::copper_ore, 12.0f);
    w.markets.at(f.home_mkt).inventory[COPPER] = 7.0f;
    month(w, reg);
    days(w, reg, 3);
}

// ---------------------------------------------------------------------------

void load_rows(const recipe_registry& reg)
{
    const rocket_params& p = reg.rockets();
    const float dm = reg.dispatch_margin();
    const float wo = rocket_cargo_weight(ORE, 1.0f), wc = rocket_cargo_weight(COPPER, 1.0f),
                ws = rocket_cargo_weight(SIL, 1.0f);
    std::size_t GRID = resource_count;
    for (std::size_t r = 0; r < resource_count && GRID == resource_count; ++r)
        if (!(rocket_cargo_weight(r, 1.0f) > 0.0f))
            GRID = r;
    std::printf("payload %.1f dry %.1f range %.1f wear %.2f boost/dv/weight %.3f launch margin %.2f dispatch margin %.3f; "
                "weights ore %.2f copper %.2f silica %.2f; weightless good %zu\n",
                p.payload, p.dry, p.range_dv, p.wear, p.boost_per_dv_weight, p.launch_margin, dm, wo, wc, ws, GRID);

    { // L1 the mix
        fixture f;
        build(f);
        world& w = f.w;
        w.buildings.at(f.home_pad).rockets = 1.0f;
        // Copper best per weight but a short shelf; ore next, plenty; silica worse than
        // both; and a weightless good at a fortune.
        offer(w, f.home_mkt, f.moon_mkt, COPPER, 4.0f, 50.0f, 50.0f + 180.0f * wc);
        offer(w, f.home_mkt, f.moon_mkt, ORE, 1000.0f, 50.0f, 50.0f + 120.0f * wo);
        offer(w, f.home_mkt, f.moon_mkt, SIL, 1000.0f, 50.0f, 50.0f + 60.0f * ws);
        if (GRID < resource_count)
            offer(w, f.home_mkt, f.moon_mkt, GRID, 1000.0f, 1.0f, 100.0f);
        const rocket_trip_quote q = quote(f, reg);
        const float expect_ore = (p.payload - 4.0f * wc) / wo;
        check(q.flies() && near_to(aboard(q.load, COPPER), 4.0, 1e-3) && near_to(aboard(q.load, ORE), expect_ore, 1e-2)
                  && aboard(q.load, SIL) == 0.0f && q.load.goods.size() == 2 && q.load.goods[0].resource == rt::copper_ore
                  && near_to(q.load.weight, p.payload, 1e-2) && q.load.weight <= p.payload + 1e-3f,
              "L1a", fmt("%.2f copper (its whole shelf), then %.2f ore to %.2f weight of %.0f; silica, worst per weight, left",
                         aboard(q.load, COPPER), aboard(q.load, ORE), q.load.weight, p.payload));
        check(GRID < resource_count && aboard(q.load, GRID) == 0.0f, "L1b",
              "a good of no haul weight never flies, whatever it fetches");
        w.markets.at(f.home_mkt).inventory[ORE] = 10.0f;
        const rocket_trip_quote q2 = quote(f, reg);
        check(near_to(aboard(q2.load, ORE), 10.0, 1e-3) && aboard(q2.load, SIL) > 0.0f && q2.load.goods.size() == 3
                  && q2.load.weight <= p.payload + 1e-3f,
              "L1c", fmt("with ore short, %.2f silica fill the rest: %.2f weight", aboard(q2.load, SIL), q2.load.weight));
        // A margin under the same-body trade's floor is no trade.
        offer(w, f.home_mkt, f.moon_mkt, SIL, 1000.0f, 50.0f, 50.0f * (1.0f + 0.5f * dm));
        const bool under = aboard(quote(f, reg).load, SIL) == 0.0f;
        offer(w, f.home_mkt, f.moon_mkt, SIL, 1000.0f, 50.0f, 50.0f * (1.0f + 2.0f * dm));
        check(dm > 0.0f && under && aboard(quote(f, reg).load, SIL) > 0.0f, "L1d",
              "the mix takes only a margin the same-body trade would (dispatch margin), on both sides of it");
    }
    { // L2 the bounds
        fixture f;
        ready(f);
        world& w = f.w;
        w.nations.at(f.a).treasury = 500.0f;
        const rocket_trip_quote q = quote_rocket_trip(w, reg, f.a, f.home_pad, f.moon_pad, 100.0f);
        check(near_to(aboard(q.load, ORE), 8.0, 1e-3) && near_to(q.load.cost, 400.0, 0.1), "L2a",
              fmt("500 in the treasury, 100 of it agreed already: %.2f ore at 50", aboard(q.load, ORE)));
        w.nations.at(f.a).treasury = 5000000.0f;
        w.markets.at(f.moon_mkt).demand[ORE] = 1.0f / k_rocket_unload_months;
        const float month = trade_room(w, reg, f.moon_mkt, ORE, 50.0f);
        const float room  = trade_room(w, reg, f.moon_mkt, ORE, 50.0f, k_rocket_unload_months);
        check(near_to(room, month * k_rocket_unload_months, 1e-3), "L2b0",
              fmt("a load is sized to all the months it sells over: %.2f, where one month takes %.2f", room, month));
        const float a0 = aboard(quote(f, reg).load, ORE);
        rocket_flight other;
        other.nation = f.a; other.from_pad = f.home_pad; other.to_pad = f.moon_pad;
        other.from_body = f.home; other.to_body = f.moon;
        other.node = other.next = {f.home, LOW};
        other.cargo = {{rt::iron_ore, 5.0f, f.home_mkt, 250.0f}};
        w.rocket_flights.emplace(w.next_rocket_id++, other);
        const float a1 = aboard(quote(f, reg).load, ORE);
        check(room > 5.0f && room * wo < p.payload && near_to(a0, room, 1e-3) && near_to(a1, room - 5.0f, 1e-3), "L2b",
              fmt("the far market takes %.2f before its price falls to the cost; 5 already flying leaves %.2f", a0, a1));
        check(near_to(trade_room(w, reg, f.moon_mkt, ORE, 50.0f),
                      std::max(0.0f, month - 5.0f / k_rocket_unload_months), 1e-3), "L2b2",
              "a land trade there gives up only the month's share of what is flying");
    }
    { // O1 orders first, at a loss, shared over the month
        fixture f;
        ready(f, 1.0f, 100.0f);
        world& w = f.w;
        offer(w, f.home_mkt, f.moon_mkt, COPPER, 500.0f, 50.0f, 1.0f, 0.0f); // worthless there
        set_rocket_order(w, f.a, f.home_pad, f.moon_pad, rt::copper_ore, 6.0f);
        const uint32_t oid = w.rocket_orders.begin()->first;
        const rocket_trip_quote q = quote(f, reg);
        check(q.flies() && q.load.goods.size() == 2 && q.load.goods[0].resource == rt::copper_ore
                  && near_to(aboard(q.load, COPPER), 6.0, 1e-3)
                  && near_to(aboard(q.load, ORE), (p.payload - 6.0f * wc) / wo, 1e-2)
                  && near_to(q.load.order_weight, 6.0f * wc, 1e-3),
              "O1a", fmt("the order's 6 copper first, then %.2f ore of the mix", aboard(q.load, ORE)));
        w.markets.at(f.home_mkt).inventory[ORE] = 0.0f; // the order alone
        const rocket_trip_quote lone = quote(f, reg);
        check(lone.flies() && lone.trip_profit() < 0.0f, "O1b",
              fmt("the order alone flies at a loss of %.1f", -lone.trip_profit()));
        clear_rocket_order(w, f.a, oid);
        check(quote(f, reg).block == rocket_trip_block::nothing_to_carry, "O1c",
              "with the order cleared the same goods go nowhere");
        const float per = p.payload / wc;
        w.buildings.at(f.home_pad).rockets = 4.0f;
        set_rocket_order(w, f.a, f.home_pad, f.moon_pad, rt::copper_ore, per * 1.5f);
        const auto m1 = month(w, reg);
        const bool shared = m1.size() == 2 && near_to(aboard(m1[0].load, COPPER), per, 1e-2)
                         && near_to(aboard(m1[1].load, COPPER), per * 0.5f, 1e-2)
                         && near_to(w.rocket_orders.begin()->second.sent, per * 1.5f, 1e-2);
        const auto m2 = month(w, reg);
        check(shared && m2.size() == 2 && near_to(aboard(m2[0].load, COPPER), per, 1e-2), "O1d",
              fmt("an order of 1.5 loads: %zu rockets this month, then %zu the next", m1.size(), m2.size()));
    }
    { // O2 an order and the bank
        fixture f;
        ready(f, 1.0f, 0.0f);
        world& w = f.w;
        w.markets.at(f.home_mkt).inventory[COPPER] = 500.0f;
        set_rocket_order(w, f.a, f.home_pad, f.moon_pad, rt::copper_ore, 500.0f);
        const rocket_trip_quote full = quote(f, reg);
        w.buildings.at(f.home_pad).boost = full.boost() * 0.8f;
        const rocket_trip_quote shorted = quote(f, reg);
        // The same bank, but as full as it can be: the registry's cap brought down to it.
        recipe_registry small;
        space_asset_params sp = small.space_assets();
        sp.boost_cap = full.boost() * 0.8f;
        small.set_space_assets(sp);
        const rocket_trip_quote trimmed = quote(f, small);
        check(full.flies() && shorted.block == rocket_trip_block::boost_short && trimmed.flies()
                  && trimmed.boost() <= trimmed.boost_held && trimmed.load.weight < full.load.weight
                  && trimmed.boost() > 0.99f * trimmed.boost_held,
              "O2", fmt("short of %.1f boost the order waits; a bank that can hold no more flies %.1f of %.1f weight",
                        full.boost(), trimmed.load.weight, full.load.weight));
    }
}

void rule_rows(const recipe_registry& reg)
{
    const rocket_params& p = reg.rockets();
    const float ws = rocket_cargo_weight(SIL, 1.0f);
    { // T1 the launch rule
        fixture f;
        ready(f, 1.0f, 100.0f);
        world& w = f.w;
        const rocket_trip_quote q0 = quote(f, reg);
        const auto at_price = [&](float rocket) {
            w.markets.at(f.home_mkt).base_price[RK] = rocket;
            return quote(f, reg);
        };
        // The rocket price at which @p gain = (boost + wear) x (1 + margin) exactly.
        const auto edge = [&](float gain) {
            return (gain / (1.0f + p.launch_margin) - q0.boost() * q0.boost_price) / p.wear;
        };
        const float e0 = edge(q0.load.profit());
        const rocket_trip_quote lo = at_price(e0 * 0.999f), hi = at_price(e0 * 1.001f);
        check(q0.return_profit == 0.0f && lo.flies() && hi.block == rocket_trip_block::does_not_pay
                  && near_to(hi.load.profit(), lo.load.profit(), 1e-3),
              "T1a", fmt("a load earning %.0f launches with a rocket at %.0f and stays at %.0f", lo.load.profit(),
                         e0 * 0.999f, e0 * 1.001f));
        offer(w, f.moon_mkt, f.home_mkt, SIL, 1000.0f, 50.0f, 150.0f);
        const rocket_trip_quote with = at_price(e0 * 1.001f);
        const float r  = with.return_profit;
        const float e1 = edge(q0.load.profit() + r);
        const rocket_trip_quote lo1 = at_price(e1 * 0.999f), hi1 = at_price(e1 * 1.001f);
        check(near_to(r, p.payload / ws * 100.0f, 1.0) && with.flies() && lo1.flies()
                  && hi1.block == rocket_trip_block::does_not_pay,
              "T1b", fmt("a return load worth %.0f moves the threshold to %.0f", r, e1));
        w.buildings.at(f.moon_pad).one_way_arrivals = true;
        const rocket_trip_quote one = at_price(e1 * 0.999f);
        check(one.return_profit == 0.0f && one.block == rocket_trip_block::does_not_pay, "T1c",
              "one way there is no return to count, and the same trip stays");
    }
    { // G1 range
        fixture f;
        build(f);
        world& w = f.w;
        const double out = surface_path(w, f.home, f.far).dv, back = surface_path(w, f.far, f.home).dv;
        f.far_pad = add_pad(w, f.a, f.far_tile, 1.0f);
        w.buildings.at(f.home_pad).rockets = 1.0f;
        offer(w, f.home_mkt, f.far_mkt, ORE, 100.0f, 50.0f, 2000.0f, 1.0e6f);
        const rocket_trip_quote round = quote_rocket_trip(w, reg, f.a, f.home_pad, f.far_pad);
        w.buildings.at(f.far_pad).one_way_arrivals = true;
        const rocket_trip_quote one = quote_rocket_trip(w, reg, f.a, f.home_pad, f.far_pad);
        check(out <= p.range_dv && out + back > p.range_dv && round.block == rocket_trip_block::out_of_range
                  && one.flies() && one.dv_back == 0.0f,
              "G1", fmt("%.1f out, %.1f back, range %.1f: refused as a round trip, flown one way (%s)", out, back,
                        p.range_dv, rocket_trip_block_text(one.block)));
    }
    { // B1, P1 boost
        fixture f;
        ready(f, 2.0f, 1000.0f);
        world& w = f.w;
        offer(w, f.moon_mkt, f.home_mkt, SIL, 1000.0f, 50.0f, 150.0f); // so it comes back laden
        const rocket_trip_quote q = quote(f, reg);
        const double out  = surface_path(w, f.home, f.moon).dv * (p.dry + p.payload) * p.boost_per_dv_weight;
        const double back = surface_path(w, f.moon, f.home).dv * (p.dry + p.payload) * p.boost_per_dv_weight;
        const float b0 = w.buildings.at(f.home_pad).boost, m0 = w.buildings.at(f.moon_pad).boost;
        economy_report rep;
        const uint32_t id = launch_rocket_trip(w, reg, rep, q);
        check(id != 0 && near_to(q.boost_out, out, 1e-2) && near_to(q.boost_back, back, 1e-2)
                  && near_to(b0 - w.buildings.at(f.home_pad).boost, out + back, 1e-2),
              "B1a", fmt("%.2f out and %.2f back at a full payload, both off the leaving pad", out, back));
        w.buildings.at(f.home_pad).boost = static_cast<float>(back * 1.05); // the way home, and no more
        const rocket_trip_quote s = quote(f, reg);
        const std::uint64_t h = w.state_hash(0);
        check(s.block == rocket_trip_block::boost_short && launch_rocket_trip(w, reg, rep, s) == 0 && w.state_hash(0) == h,
              "B1b", "a bank that covers only the way home does not launch, and a refused launch writes nothing");
        until(w, reg, 60, home_one);
        check(w.buildings.at(f.moon_pad).boost == m0 && w.rocket_flights.empty(), "B1c",
              "the far pad spends no boost on the way home");
        const std::array<float, resource_count> basket = pad_intake_basket(reg.space_assets());
        w.markets.at(f.home_mkt).base_price[PR] = 64.0f;
        w.markets.at(f.home_mkt).base_price[SC] = 310.0f;
        check(near_to(rocket_boost_price(w, reg, f.home_pad), basket[PR] * 64.0 + basket[SC] * 310.0, 1e-2)
                  && rocket_boost_price(w, reg, f.home_pad) > 0.0f,
              "P1", fmt("one boost at the pad costs %.1f to replace", rocket_boost_price(w, reg, f.home_pad)));
        // A pad on another method is priced by what THAT method burns.
        w.buildings.at(f.home_pad).boost_method = 2;
        const std::array<float, resource_count> other = pad_intake_basket(reg.space_assets(), 2);
        check(pad_boost_method(w, f.a, w.buildings.at(f.home_pad)) == 2 && other[SC] == 0.0f
                  && near_to(rocket_boost_price(w, reg, f.home_pad), other[PR] * 64.0, 1e-2),
              "P2", fmt("on propellant alone one boost costs %.1f", rocket_boost_price(w, reg, f.home_pad)));
    }
    { // O3 an order to one pad before a paying mix to another
        fixture f;
        ready(f, 1.0f, 1000.0f); // ore pays to the moon
        world& w = f.w;
        f.far_pad = add_pad(w, f.a, f.far_tile, 1.0f); // a later id than the moon's
        w.buildings.at(f.far_pad).one_way_arrivals = true;
        offer(w, f.home_mkt, f.far_mkt, COPPER, 50.0f, 50.0f, 10.0f); // sells at a loss there
        set_rocket_order(w, f.a, f.home_pad, f.far_pad, rt::copper_ore, 10.0f);
        world dry = w;
        const auto q = month(w, reg);
        check(q.size() == 1 && q[0].to_pad == f.far_pad && near_to(aboard(q[0].load, COPPER), 10.0, 1e-3), "O3a",
              "one rocket, an order to the far pad and a paying load to the moon: the order flies");
        dry.buildings.at(f.home_pad).rockets = 2.0f;
        dry.buildings.at(f.home_pad).boost = 1.0f; // the order waits; so does everything else there
        dry.buildings.at(f.moon_pad).one_way_arrivals = true;
        const auto none = month(dry, reg);
        const bool waits = none.empty() && quote_rocket_trip(dry, reg, f.a, f.home_pad, f.far_pad).block == rocket_trip_block::boost_short;
        dry.buildings.at(f.home_pad).boost = q[0].boost() * 0.95f;
        const bool mix_could = quote_rocket_trip(dry, reg, f.a, f.home_pad, f.moon_pad).flies();
        check(waits && mix_could && month(dry, reg).empty(), "O3b",
              "while that order waits for boost, a load to the moon the bank could lift does not take it");
    }
    { // U1 the purse
        fixture f;
        ready(f, 1.0f, 1000.0f);
        world& w = f.w;
        w.nations.at(f.a).treasury = 1000.0f;
        w.state_ledger[f.a].committed = 700.0f;
        const float ledger = quote(f, reg).load.cost;
        economy_report rep;
        rep.pad_spend[f.a] = 200.0f;
        std::map<entity_id, float> committed;
        std::vector<rocket_trip_quote> q;
        set_rocket_order(w, f.a, f.home_pad, f.moon_pad, rt::iron_ore, 100.0f);
        run_rocket_launches(w, reg, rep, committed, &q);
        check(near_to(ledger, 300.0, 1e-2) && q.size() == 1 && near_to(q[0].load.cost, 100.0, 1e-2), "U1",
              fmt("of 1000, 700 is owed to the nation's works: %.0f of cargo; the pads drew 200: %.0f", ledger,
                  q.empty() ? -1.0f : q[0].load.cost));
    }
    { // G2 a second pad on one body, as a war hands over
        fixture f;
        ready(f, 0.0f, 1000.0f);
        world& w = f.w;
        const entity_id second = add_pad(w, f.a, f.home_tile, 1.0f);
        w.buildings.at(second).rockets = 1.0f;
        const auto q = month(w, reg);
        check(q.size() == 1 && q[0].from_pad == second, "G2", "a second pad on the home body launches too");
    }
}

void flight_rows(const recipe_registry& reg)
{
    const rocket_params& p = reg.rockets();
    { // F1, F3 the round trip
        fixture f;
        ready(f, 1.0f, 1000.0f);
        world& w = f.w;
        offer(w, f.moon_mkt, f.home_mkt, SIL, 20.0f, 50.0f, 150.0f);
        offer(w, f.moon_mkt, f.home_mkt, COPPER, 500.0f, 50.0f, 40.0f); // sells for less at home
        const auto flown = month(w, reg);
        const orbital_path_result path = surface_path(w, f.home, f.moon);
        std::vector<orbital_node> stood;
        int day = 0;
        float paid = 0.0f;
        bool marked_before = false;
        for (bool down = false; day < 60 && !down; ++day)
        {
            if (!w.rocket_flights.empty())
            {
                const orbital_node n = w.rocket_flights.begin()->second.node;
                if (stood.empty() || !(stood.back() == n))
                    stood.push_back(n);
            }
            const float t0 = w.nations.at(f.a).treasury;
            marked_before = marked_before || !w.nation_deeds.empty();
            down = days(w, reg, 1).landed == 1;
            paid = t0 - w.nations.at(f.a).treasury;
        }
        bool walked = stood.size() + 1 == path.nodes.size(); // the last is where it comes down
        for (std::size_t i = 0; walked && i < stood.size(); ++i)
            walked = stood[i] == path.nodes[i];
        check(flown.size() == 1 && walked && day + 1 >= static_cast<int>(path.days)
                  && day <= static_cast<int>(std::ceil(path.days)) + static_cast<int>(path.nodes.size()),
              "F1a", fmt("down on day %d (the path's %.1f days) by every one of the cheapest path's %zu nodes", day, path.days,
                         path.nodes.size()));
        const rocket_flight back = the_flight(w);
        const float ore = flown.empty() ? -1.0f : aboard(flown[0].load, ORE);
        check(!marked_before && w.nation_deeds.count(f.a) == 1 && w.nation_deeds.at(f.a).has(deed_mark::rocket_delivered)
                  && w.nation_deeds.size() == 1,
              "F1d", "the landing marks the delivery for its owner alone, and nothing did in flight (BL-1968)");
        check(near_to(arrived(w, f.moon_mkt, ORE), ore, 1e-4) && back.phase == rocket_flight_phase::returning
                  && back.hop_days > 0 && back.cargo.size() == 1 && back.cargo[0].resource == rt::silica
                  && near_to(back.cargo[0].qty, 20.0, 1e-3) && near_to(paid, 1000.0, 0.5)
                  && near_to(w.nations.at(f.a).space_unbooked, 1000.0, 0.5) && w.markets.at(f.moon_mkt).inventory[SIL] == 0.0f,
              "F1b", fmt("%.1f ore down; the same day it leaves with 20 silica bought for %.0f, the copper that loses left behind",
                         arrived(w, f.moon_mkt, ORE), paid));
        // The shelf holds more than a month's use, so the load drips: a sixth a month.
        w.markets.at(f.moon_mkt).inventory[ORE] = 1.0e6f;
        credit_arrived_convoys(w, 1);
        const float first = w.landed(f.a, f.moon_mkt, ORE);
        for (int i = 0; i < 5; ++i)
            credit_arrived_convoys(w, 2 + i);
        check(near_to(first, ore / 6.0f, 1e-3) && near_to(w.landed(f.a, f.moon_mkt, ORE), ore, 1e-3) && w.convoys.empty()
                  && w.rocket_holds.empty(), "F1c",
              fmt("a sixth reaches the shelf the first month (%.2f of %.2f), all of it by the sixth", first, ore));
        { // A bare shelf takes a month's use at once.
            w.landed_this_tick.clear();
            w.markets.at(f.moon_mkt).inventory[ORE] = 0.0f;
            w.markets.at(f.moon_mkt).demand[ORE]    = 10.0f;
            w.markets.at(f.moon_mkt).hauler_want[ORE] = 0.0f;
            w.rocket_holds[{f.a, f.moon_mkt, static_cast<rt>(ORE)}] = {12.0f, 2.0f, null_entity};
            credit_arrived_convoys(w, 9);
            check(near_to(w.landed(f.a, f.moon_mkt, ORE), 10.0, 1e-3), "F1c2", "a bare shelf is given its month's use at once");
            w.rocket_holds.clear();
        }
        w.landed_this_tick.clear();
        until(w, reg, 60, home_one);
        check(w.rocket_flights.empty() && near_to(w.buildings.at(f.home_pad).rockets, 1.0f - p.wear, 1e-5)
                  && near_to(arrived(w, f.home_mkt, SIL), 20.0, 1e-3) && w.buildings.at(f.moon_pad).rockets == 0.0f,
              "F1d", fmt("home: the pad holds %.2f of the rocket, and the silica are down", w.buildings.at(f.home_pad).rockets));
        w.buildings.at(f.home_pad).rockets = 1.0f; // the next load home: an order first
        set_rocket_order(w, f.a, f.moon_pad, f.home_pad, rt::copper_ore, 3.0f);
        w.convoys.clear();
        w.markets.at(f.moon_mkt).inventory[SIL] = 20.0f;
        month(w, reg);
        until(w, reg, 60, landed_one);
        const rocket_flight g = the_flight(w);
        check(g.cargo.size() == 2 && g.cargo[0].resource == rt::copper_ore && near_to(g.cargo[0].qty, 3.0, 1e-4)
                  && g.cargo[1].resource == rt::silica && near_to(w.rocket_orders.begin()->second.sent, 3.0, 1e-4),
              "F3", "an order from the far pad home is loaded first on the way back, at a loss");
    }
    { // F2 home empty
        fixture f;
        ready(f, 1.0f, 1000.0f);
        world& w = f.w;
        offer(w, f.moon_mkt, f.home_mkt, COPPER, 500.0f, 50.0f, 50.0f); // sells for the same at home
        month(w, reg);
        until(w, reg, 60, landed_one);
        const rocket_flight back = the_flight(w);
        const bool empty = back.cargo.empty() && back.phase == rocket_flight_phase::returning && back.hop_days > 0;
        until(w, reg, 60, home_one);
        check(empty && near_to(w.buildings.at(f.home_pad).rockets, 1.0f - p.wear, 1e-5), "F2",
              "nothing sells for more at home: it flies back empty");
    }
    { // W1 one way
        fixture f;
        ready(f, 1.0f, 1000.0f);
        world& w = f.w;
        w.buildings.at(f.moon_pad).one_way_arrivals = true;
        const float b0 = w.buildings.at(f.home_pad).boost;
        const auto q = month(w, reg);
        const double out = surface_path(w, f.home, f.moon).dv * (p.dry + p.payload) * p.boost_per_dv_weight;
        const bool spent = q.size() == 1 && near_to(b0 - w.buildings.at(f.home_pad).boost, out, 1e-2) && q[0].boost_back == 0.0f;
        until(w, reg, 60, landed_one);
        const float listed = arrived(w, f.moon_mkt, RK);
        credit_arrived_convoys(w, 1);
        check(spent && near_to(listed, 1.0f - p.wear, 1e-5) && w.rocket_flights.empty() && w.buildings.at(f.moon_pad).rockets == 0.0f
                  && near_to(w.landed(f.a, f.moon_mkt, RK), 1.0f - p.wear, 1e-5),
              "W1", fmt("no boost for a way back; %.2f of the rocket is landed on the far market as a good", listed));
    }
}

void hazard_rows(const recipe_registry& reg)
{
    const rocket_params& p = reg.rockets();
    { // H1 interdiction
        fixture f;
        ready(f, 1.0f, 1000.0f);
        world& w = f.w;
        const entity_id raider = stage_frigate(w, f.b, mid_node(f));
        const auto q = month(w, reg);
        stage_war(w, f.b, f.a);
        const rocket_day_report r = days(w, reg, 60);
        check(q.size() == 1 && r.lost == 1 && near_to(r.cargo_lost, aboard(q[0].load, ORE), 1e-3) && w.rocket_flights.empty()
                  && w.convoys.empty() && w.buildings.at(f.home_pad).rockets == 0.0f && w.space_units.count(raider) == 1,
              "H1a", fmt("alone, it is lost to a warring armed unit at a node, with %.1f cargo; nothing lands", r.cargo_lost));
        check(r.losses.size() == 1 && r.losses[0].nation == f.a && r.losses[0].from_body == f.home
                  && r.losses[0].to_body == f.moon && r.losses[0].node == mid_node(f)
                  && near_to(r.losses[0].cargo, r.cargo_lost, 1e-3),
              "H1c", "the day reports the loss: whose, from where, to where, at which node, with what aboard");
        fixture g;
        ready(g, 1.0f, 1000.0f);
        stage_frigate(g.w, g.b, mid_node(g));
        month(g.w, reg);
        const rocket_day_report s = days(g.w, reg, 60);
        check(s.lost == 0 && s.home == 1, "H1b", "at peace the same unit lets it by");
    }
    { // H2 escort
        fixture f;
        ready(f, 1.0f, 1000.0f);
        world& w = f.w;
        const orbital_node mid = mid_node(f);
        const entity_id raider = stage_frigate(w, f.b, mid);
        stage_frigate(w, f.a, mid);
        stage_war(w, f.b, f.a);
        month(w, reg);
        const rocket_day_report r = days(w, reg, 30);
        const rocket_flight at = the_flight(w);
        const bool held = at.nation == f.a && at.node == mid && at.hop_days == 0;
        w.space_units.erase(raider);
        w.space_battles.clear();
        const rocket_day_report after = until(w, reg, 60, landed_one);
        check(held && r.lost == 0 && r.stopped > 1 && r.battles == 1 && after.landed == 1, "H2",
              fmt("escorted: %d battle opened, %d days' wait at the node, then on when the foe is gone", r.battles, r.stopped));
    }
    { // H3 blockade
        fixture f;
        ready(f, 2.0f, 1000.0f);
        world& w = f.w;
        economy_report rep;
        launch_rocket_trip(w, reg, rep, quote(f, reg));
        const entity_id blocker = stage_frigate(w, f.b, {f.moon, LOW});
        const bool peace = quote(f, reg).flies();
        stage_war(w, f.b, f.a);
        const rocket_trip_quote there = quote(f, reg);
        const rocket_trip_quote from  = quote_rocket_trip(w, reg, f.a, f.moon_pad, f.home_pad);
        check(peace && there.block == rocket_trip_block::blockaded && from.block == rocket_trip_block::blockaded
                  && month(w, reg).empty(),
              "H3a", "a blockaded body takes no launch to it or from it");
        // Blockaded for the ground's holder, its owner at peace: the moon's ground is B's,
        // a third nation blockades B, and A's rocket waits in low orbit.
        w.space_units.erase(blocker);
        w.wars.clear();
        w.corp_hostile_pairs.clear();
        const entity_id c = w.create_entity();
        nation_component nc;
        nc.name = "Gamma";
        w.nations.emplace(c, nc);
        w.tile_to_nation[f.moon_tile] = f.b;
        const entity_id ship = stage_frigate(w, c, {f.moon, LOW});
        stage_war(w, c, f.b);
        const rocket_day_report r = days(w, reg, 40);
        const rocket_flight at = the_flight(w);
        const bool waits = at.nation == f.a && at.node == orbital_node{f.moon, LOW} && r.landed == 0 && r.lost == 0 && r.waiting > 0;
        w.space_units.erase(ship);
        const rocket_day_report after = until(w, reg, 10, landed_one);
        check(waits && after.landed == 1, "H3b",
              fmt("over a blockaded body it waits in low orbit (%d days), and comes down when it lifts", r.waiting));
    }
    { // H4 no far pad, H5 no home pad
        fixture f;
        ready(f, 1.0f, 1000.0f);
        world& w = f.w;
        month(w, reg);
        w.buildings.at(f.moon_pad).workforce_assigned = 0.0f;
        const rocket_day_report r = days(w, reg, 40);
        const bool waits = r.waiting > 0 && r.landed == 0 && the_flight(w).node == orbital_node{f.moon, LOW};
        const building_component pad = w.buildings.at(f.moon_pad);
        w.buildings.erase(f.moon_pad);
        const bool gone = days(w, reg, 10).landed == 0 && w.rocket_flights.size() == 1;
        w.buildings.emplace(f.moon_pad, pad);
        w.buildings.at(f.moon_pad).workforce_assigned = 1.0f;
        const rocket_day_report after = until(w, reg, 10, landed_one);
        check(waits && gone && after.landed == 1, "H4", "an idle far pad, then none: it waits in low orbit, and lands once one runs");
        const building_component home = w.buildings.at(f.home_pad);
        w.buildings.erase(f.home_pad);
        const rocket_day_report h = days(w, reg, 40);
        const bool over = h.home == 0 && the_flight(w).node == orbital_node{f.home, LOW};
        w.buildings.emplace(f.home_pad, home);
        const rocket_day_report back = until(w, reg, 10, home_one);
        check(over && back.home == 1 && near_to(w.buildings.at(f.home_pad).rockets, 1.0f - p.wear, 1e-5), "H5",
              "its home pad gone, it waits in orbit over home");
    }
    { // T9 what the Rockets tab lists, with two pads on one body
        fixture f;
        ready(f, 1.0f, 1000.0f);
        world& w = f.w;
        const entity_id second = w.create_entity();
        building_component b2 = w.buildings.at(f.home_pad);
        b2.workforce_assigned = 0.0f; // built, and not running
        w.buildings.emplace(second, b2);
        w.nations.at(f.a).state_assets.push_back(second);
        const auto listed = [&] {
            const std::vector<entity_id> pads = rocket_trade_pads(w, f.a);
            return std::count(pads.begin(), pads.end(), second) == 1;
        };
        const bool before = listed();
        set_rocket_order(w, f.a, second, f.moon_pad, rt::silica, 5.0f);
        check(!before && listed(), "T9", "an idle second pad is listed while a standing order names it");
    }
    { // H6 a pad rebuilt under a new id
        fixture f;
        ready(f, 1.0f, 1000.0f);
        world& w = f.w;
        set_rocket_order(w, f.a, f.moon_pad, f.home_pad, rt::silica, 5.0f);
        month(w, reg);
        const building_component was = w.buildings.at(f.moon_pad);
        auto& assets = w.nations.at(f.a).state_assets;
        assets.erase(std::remove(assets.begin(), assets.end(), f.moon_pad), assets.end());
        w.buildings.erase(f.moon_pad);
        const bool waits = days(w, reg, 40).landed == 0;
        const entity_id rebuilt = w.create_entity();
        w.buildings.emplace(rebuilt, was);
        assets.push_back(rebuilt);
        const rocket_day_report r = until(w, reg, 10, landed_one);
        check(waits && r.landed == 1 && the_flight(w).to_pad == rebuilt, "H6a",
              "its far pad demolished and built again, it lands at the new one");
        month(w, reg);
        check(w.rocket_orders.empty(), "H6b", "an order from the pad that is gone ends with the month");
    }
    { // N3 a Lander
        fixture f;
        build(f);
        world& w = f.w;
        rocket_flight l;
        l.nation = f.a;
        l.kind = rocket_flight_kind::lander;
        l.one_way = true;
        l.from_pad = f.home_pad;
        l.from_body = f.home;
        l.to_body = f.moon;
        l.node = l.next = {f.home, LOW};
        l.colonists = 4;
        l.tile = f.moon_tile;
        w.rocket_flights.emplace(w.next_rocket_id++, l);
        world w2 = w;
        const uint32_t lid = w.rocket_flights.begin()->first;
        // BL-1926: the days left count down to the day it lands, one a day.
        const int due = rocket_flight_days_left(w, w.rocket_flights.at(lid));
        int flown = 0;
        bool steady = due > 1;
        {
            world w3 = w;
            while (!w3.rocket_flights.empty() && flown < 60)
            {
                steady = steady && rocket_flight_days_left(w3, w3.rocket_flights.at(lid)) == due - flown;
                days(w3, reg, 1);
                ++flown;
            }
        }
        check(steady && flown == due, "N4", fmt("a Lander due in %d days lands on that day (%d)", due, flown));
        const rocket_day_report r = days(w, reg, 60);
        stage_frigate(w2, f.b, {f.moon, LOW});
        stage_war(w2, f.b, f.a);
        const rocket_day_report r2 = days(w2, reg, 60);
        check(r.landers == 1 && w.rocket_flights.empty() && r2.landers == 0 && r2.lost == 1 && w2.rocket_flights.empty(), "N3",
              "a Lander comes down once and its flight ends; over a hostile fleet it is lost like any other");
        check(w2.lander_reports.size() == 1 && w2.lander_reports[0].fate == lander_fate::shot_down
                  && w2.lander_reports[0].flight == lid && w2.lander_reports[0].colonists == 4
                  && w.lander_reports.size() == 1 && w.lander_reports[0].flight == lid,
              "N5", "each Lander's end is reported once, under its flight's id");
    }
}

void book_rows(const recipe_registry& reg)
{
    const rocket_params& p = reg.rockets();
    fixture f;
    ready(f, 3.5f, 1000.0f);
    world& w = f.w;
    offer(w, f.moon_mkt, f.home_mkt, SIL, 60.0f, 50.0f, 150.0f);
    offer(w, f.home_mkt, f.moon_mkt, COPPER, 9.0f, 50.0f, 400.0f);
    const auto goods = [&](std::size_t r) {
        double n = flying(w, r);
        for (const auto& [id, m] : w.markets)
            n += m.inventory[r];
        for (const convoy_component& c : w.convoys)
            n += ix(c.cargo_resource) == r ? c.cargo_qty : 0.0;
        for (const auto& [key, h] : w.rocket_holds)
            n += ix(std::get<2>(key)) == r ? h.left : 0.0;
        return n;
    };
    const double ore0 = goods(ORE), cu0 = goods(COPPER), si0 = goods(SIL);
    const double t0 = w.nations.at(f.a).treasury;
    economy_report rep;
    const auto q = month(w, reg, &rep);
    double billed = 0.0, cost = 0.0;
    bool wants = true;
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        billed += rep.purchases[{f.a, f.home_mkt}][r] * 50.0;
        wants = wants && rep.wants[{f.a, f.home_mkt}][r] == rep.purchases[{f.a, f.home_mkt}][r];
    }
    for (const auto& x : q)
        cost += x.load.cost;
    check(q.size() == 3 && cost > 0.0 && near_to(goods(ORE), ore0, 1e-2) && near_to(goods(COPPER), cu0, 1e-3) && near_to(billed, cost, 0.1)
              && wants && w.nations.at(f.a).treasury == static_cast<float>(t0) && near_to(w.buildings.at(f.home_pad).rockets, 0.5, 1e-5),
          "C1a", fmt("%zu launched, %.1f billed for what is aboard, the half rocket kept; every good accounted for", q.size(), billed));
    const rocket_day_report r = days(w, reg, 80);
    const double spent = t0 - w.nations.at(f.a).treasury, taken = si0 - w.markets.at(f.moon_mkt).inventory[SIL];
    check(r.landed == 3 && r.home == 3 && near_to(goods(ORE), ore0, 1e-2) && near_to(goods(COPPER), cu0, 1e-3)
              && near_to(goods(SIL), si0, 1e-3) && taken > 0.0 && near_to(spent, taken * 50.0, 1.0)
              && near_to(w.nations.at(f.a).space_unbooked, spent, 1.0),
          "C1b", fmt("landed and home: %.1f ore, %.1f copper, %.1f silica as at the start; the %.0f spent on the way back is booked",
                     goods(ORE), goods(COPPER), goods(SIL), spent));
    check(near_to(w.buildings.at(f.home_pad).rockets, 0.5 + 3.0 * (1.0 - p.wear), 1e-4), "C1c",
          fmt("rockets: 3.5 less three flights' wear = %.2f", w.buildings.at(f.home_pad).rockets));
}

void save_rows(const recipe_registry& reg)
{
    { // V1
        fixture f;
        programme(f, reg);
        world& w = f.w;
        const std::string b = to_bytes(w);
        world r;
        const bool ok = from_bytes(b, r);
        float sent = 0.0f;
        for (const auto& [id, o] : w.rocket_orders)
            sent += o.sent;
        const std::size_t flights = w.rocket_flights.size();
        const bool then = ok && flights > 0 && r.state_hash(0) == w.state_hash(0) && to_bytes(r) == b;
        const std::uint64_t h0 = w.state_hash(0);
        w.rocket_orders.begin()->second.sent = 1.0f;
        const bool hashed = w.state_hash(0) != h0;
        w.rocket_orders.begin()->second.sent = sent;
        days(w, reg, 25);
        days(r, reg, 25);
        check(then && hashed && near_to(sent, 7.0, 1e-3) && r.state_hash(0) == w.state_hash(0) && to_bytes(r) == to_bytes(w), "V1a",
              fmt("saved mid-flight (%zu flights, an order %.0f units through its month): equal then, and after 25 days more",
                  flights, sent));
        // Tamper with the order's units flown, which follow its quantity (12 then 7 here).
        const float pair[2] = {12.0f, sent}, nan = std::numeric_limits<float>::quiet_NaN();
        const std::size_t at = b.rfind(std::string(reinterpret_cast<const char*>(pair), 8));
        std::string bad = b;
        world t;
        if (at != std::string::npos)
            std::memcpy(&bad[at + 4], &nan, 4);
        check(at != std::string::npos && !from_bytes(bad, t), "V1b", "an order's units flown that are no number refuse the stream");
    }
    { // V2 an old stream
        fixture f;
        ready(f, 0.0f);
        world& w = f.w;
        const entity_id u = stage_frigate(w, f.a, {f.home, LOW}), u2 = stage_frigate(w, f.a, {f.moon, LOW});
        for (const entity_id id : {u, u2})
        {
            space_unit& x = w.space_units.at(id);
            x.hull = space_hull::hauler;
            x.design = design_of({{sk::drive, "drive.chemical"}, {sk::tanks, "tanks.extended"}, {sk::bay, "bay.cargo"}});
            const space_design_stats st = evaluate_space_design(x.hull, x.design);
            x.hull_points = st.hull_points;
            x.propellant = st.tank;
            x.crew = st.crew;
            x.cargo = 8.0f;
        }
        convoy_component c;
        c.id = w.allocate_convoy_id();
        c.source_market = f.home_mkt;
        c.dest_market = f.moon_mkt;
        c.mode = convoy_mode::space;
        c.cargo_resource = rt::iron_ore;
        c.cargo_qty = 8.0f;
        c.corp = f.a;
        w.convoys.push_back(c);
        space_haul h;
        h.owner = f.a;
        h.phase = space_haul_phase::outbound;
        h.src_market = f.home_mkt;
        h.convoy = c.id;
        h.dest_market = f.moon_mkt;
        h.target = {f.moon, LOW};
        h.home = {f.home, LOW};
        w.space_hauls[u] = h;
        space_haul k;
        k.owner = f.a;
        k.src_market = f.home_mkt;
        k.target = k.home = {f.moon, LOW};
        w.space_hauls[u2] = k;
        standing_trade t;
        t.id = w.next_trade_id++;
        t.owner = f.a;
        t.resource = rt::iron_ore;
        t.from_market = f.home_mkt;
        t.to_market = f.moon_mkt;
        t.points = 3.0f;
        w.trades.push_back(t);
        w.nations.at(f.a).trade_reserve = 5.0f;
        std::ostringstream os(std::ios::binary);
        write_world_snapshot_pre_rockets(w, os);
        world r;
        const bool ok = from_bytes(os.str(), r);
        check(ok && r.space_hauls.empty() && r.space_units.empty() && r.convoys.size() == 1 && r.convoys[0].arrived
                  && near_to(r.markets.at(f.home_mkt).inventory[ORE], w.markets.at(f.home_mkt).inventory[ORE] + 8.0, 1e-3),
              "V2a", ok ? "both retired Haulers are gone (BL-1924); the riding convoy is down at its market and the hand-loaded 8 ore "
                           "is back on the shelf it was bought from" : "the old stream did not read");
        if (ok)
            credit_arrived_convoys(r, 1);
        check(ok && near_to(r.landed(f.a, f.moon_mkt, ORE), 8.0, 1e-5), "V2b", "and its 8 ore land there at the next tick");
        check(ok && r.trades.empty() && near_to(r.nations.at(f.a).trade_reserve, 2.0, 1e-5), "V2c",
              fmt("the trade between bodies is dropped and its 3 points leave the reserve of 5 (%.1f left)",
                  ok ? r.nations.at(f.a).trade_reserve : -1.0f));
        w.trades.clear();
        const std::string staged = to_bytes(w);
        w.space_hauls.clear();
        check(world_save_space_convoy_section_bytes(w) == 4 && to_bytes(w) == staged, "V2d",
              "today's stream carries no Hauler cargo, whatever is staged in the store");
    }
    { // D1
        fixture x, y;
        programme(x, reg);
        programme(y, reg);
        int apart = x.w.state_hash(0) == y.w.state_hash(0) ? 0 : 1; // the days they differ on
        for (int d = 0; d < 9; ++d)
        {
            days(x.w, reg, 1);
            days(y.w, reg, 1);
            apart += x.w.state_hash(0) == y.w.state_hash(0) ? 0 : 1;
        }
        check(apart == 0 && !x.w.rocket_flights.empty() && x.w.state_hash(0) == y.w.state_hash(0) && to_bytes(x.w) == to_bytes(y.w), "D1",
              fmt("two runs: hash %016llx, identical stream", static_cast<unsigned long long>(x.w.state_hash(0))));
    }
    { // D2 (BL-354) the drawn orbits drift with the frame rate; the trade reads the tick's
        fixture x, y;
        for (fixture* f : {&x, &y})
        {
            build(*f);
            f->far_pad = add_pad(f->w, f->a, f->far_tile, 1.0f);
            f->w.buildings.at(f->far_pad).one_way_arrivals = true;
            f->w.buildings.at(f->home_pad).rockets = 1.0f;
            f->w.bodies.at(f->home).orbital_angular_velocity_rad_per_day = 0.017f;
            f->w.bodies.at(f->far).orbital_angular_velocity_rad_per_day = 0.006f;
            f->w.current_day_tick = 270;
            offer(f->w, f->home_mkt, f->far_mkt, ORE, 100.0f, 50.0f, 2000.0f, 1.0e6f);
        }
        for (auto& [id, b] : y.w.bodies)
            b.orbital_angle_rad = 5.777f + 0.13f * static_cast<float>(id);
        const auto qx = month(x.w, reg), qy = month(y.w, reg);
        const auto flown = [&](world& w) {
            int n = 0;
            while (n < 2000 && days(w, reg, 1).landed == 0)
                ++n;
            return n;
        };
        const int dx = flown(x.w), dy = flown(y.w);
        check(qx.size() == 1 && qy.size() == 1 && qx[0].dv_out == qy[0].dv_out && qx[0].boost() == qy[0].boost()
                  && dx == dy && dx < 2000
                  && near_to(x.w.buildings.at(x.home_pad).boost, y.w.buildings.at(y.home_pad).boost, 0.0),
              "D2", fmt("a trip costs %.1f boost and takes %d days whatever the live orbital angles read", qx.empty() ? -1.0f : qx[0].boost(), dx));
    }
}

void seam_rows(const recipe_registry& reg)
{
    const rocket_params& p = reg.rockets();
    { // N1 trade points carry nothing between bodies
        fixture f;
        ready(f, 0.0f, 1000.0f);
        world& w = f.w;
        const convoy_leg leg = price_trade_leg(w, reg, logistics_nodes{}, f.a, f.home_mkt, f.moon_mkt, ORE, 1.0f);
        corp_command cmd;
        cmd.verb = corp_verb::set_trade;
        cmd.corp = f.a;
        cmd.as_nation = f.a;
        cmd.target = rt::iron_ore;
        cmd.subject = f.home_mkt;
        cmd.counterparty = f.moon_mkt;
        cmd.quantity = 1.0f;
        const corp_command_result res = apply_corp_command(w, reg, cmd);
        check(!leg.viable && trade_crosses_bodies(w, f.home_mkt, f.moon_mkt) && res == corp_command_result::rejected_placement
                  && w.trades.empty(),
              "N1", fmt("no leg, and the door refuses a trade there (%d) and keeps nothing", static_cast<int>(res)));
    }
    { // N2 the wiring
        fixture f;
        ready(f, 1.0f, 1000.0f);
        world& w = f.w;
        economy_report rep;
        const trade_tick t = run_trades(w, reg, rep);
        const bool away = w.rocket_flights.size() == 1;
        advance_quarter_to(w, reg, 60, 0); // no unit, no army: the walk's skip still flies it
        check(t.rocket_launches == 1 && away && w.rocket_flights.empty()
                  && near_to(arrived(w, f.moon_mkt, ORE), p.payload / rocket_cargo_weight(ORE, 1.0f), 1e-2)
                  && near_to(w.buildings.at(f.home_pad).rockets, 1.0f - p.wear, 1e-5),
              "N2", fmt("the trade pass launched %d; the day walk landed it and brought the rocket home", t.rocket_launches));
    }
}

} // namespace

/// A station of Alpha at @p node with Power, Habitation, Life support and a Dock, in place, and
/// its body's market open.
entity_id stage_station(fixture& f, const recipe_registry& reg, orbital_node node)
{
    world& w = f.w;
    const space_asset_params sp{};
    const station_params     stp{};
    w.buildings.at(f.home_pad).rockets = 10.0f; // each part goes up on one
    const station_op s = found_station(w, sp, stp, f.a, node);
    if (s.result != station_result::ok)
        return null_entity;
    fit_station_module(w, sp, stp, f.a, s.station, 0, station_module_kind::power);
    fit_station_module(w, sp, stp, f.a, s.station, 1, station_module_kind::habitation);
    fit_station_module(w, sp, stp, f.a, s.station, 2, station_module_kind::life_support);
    fit_station_module(w, sp, stp, f.a, s.station, 3, station_module_kind::dock);
    for (int i = 0; i < 12; ++i) // months, until every part is in place
    {
        for (int day = 0; day < k_econ_tick_days; ++day)
            run_station_fitting_day(w);
        run_space_asset_step(w, sp, w.current_econ_tick);
        run_station_step(w, stp, w.current_econ_tick);
        ++w.current_econ_tick;
    }
    run_orbital_markets(w, reg);
    return s.station;
}

void rows_stations(const recipe_registry& reg)
{
    std::printf("\nS stations\n");
    constexpr std::size_t CR = ix(rt::orbital_crystals);
    const rocket_params p = reg.rockets();
    {
        fixture f; build(f);
        world& w = f.w;
        const entity_id st = stage_station(f, reg, {f.home, LOW});
        w.buildings.at(f.home_pad).rockets = 3.0f;
        w.buildings.at(f.home_pad).boost   = 1000.0f;
        const bool open = st != null_entity && station_dock_working(w, st) && w.orbital_markets.count(f.home) == 1;
        check(open && station_dock_left(w, st) == 40.0f, "S1", "a working Dock passes 40 a month, and the orbit has its market");
        if (!open)
            return;
        // Crystals in orbit, cheap there and dear on the ground; food wanted up there.
        market_component& o = w.orbital_markets.at(f.home);
        o.inventory[CR] = 200.0f;
        o.price[CR]     = 5.0f;
        w.markets.at(f.home_mkt).base_price[CR] = 200.0f;
        w.markets.at(f.home_mkt).demand[CR]     = 1000.0f;
        const rocket_trip_quote q = quote_rocket_trip(w, reg, f.a, f.home_pad, st);
        check(q.flies() && q.to_station && !q.one_way && q.relay == null_entity && q.load.goods.empty() && q.return_profit > 0.0f,
              "S2", fmt("a rocket flies up empty for what comes down (%s, %.0f back)", rocket_trip_block_text(q.block),
                        q.return_profit));
        const auto flown = month(w, reg);
        const float held0 = o.inventory[CR];
        const float cash0 = w.nations.at(f.a).treasury;
        const rocket_day_report r = until(w, reg, 60, landed_one);
        const float down = flying(w, CR);
        check(!flown.empty() && r.landed >= 1 && down > 0.0f && near_to(o.inventory[CR] + down, held0, 1e-2)
                  && w.nations.at(f.a).treasury < cash0, "S2b",
              fmt("it loads %.2f crystals off the orbital shelf and pays for them", down));
        until(w, reg, 60, home_one);
        check(arrived(w, f.home_mkt, CR) > 0.0f, "S2c", "and lands them at the home market");
        check(station_dock_left(w, st) < 40.0f, "S3", fmt("what it carried counts against the Dock's month: %.1f left", station_dock_left(w, st)));
        w.station_dock_used[st] = 40.0f;
        check(quote_rocket_trip(w, reg, f.a, f.home_pad, st).block == rocket_trip_block::dock_full, "S3b", "a Dock that has passed its month is full");
        w.station_dock_used.clear();
        const uint32_t held = static_cast<uint32_t>(w.rocket_orders.size());
        const auto bad  = set_rocket_order(w, f.a, f.home_pad, st, rt::iron_ore, 5.0f);
        const auto back = set_rocket_order(w, f.a, st, f.home_pad, rt::silicon, 5.0f);
        const auto good = set_rocket_order(w, f.a, f.home_pad, st, rt::food_rations, 5.0f);
        check(bad != rocket_order_result::ok && back != rocket_order_result::ok && good == rocket_order_result::ok
                  && w.rocket_orders.size() == held + 1, "S4", "an order to a station takes only what orbit trades, and leaves from a pad");
        w.markets.at(f.home_mkt).inventory[ix(rt::food_rations)] = 100.0f;
        w.buildings.at(f.home_pad).rockets = 1.0f;
        const float owed0 = w.orbital_sales.count(f.a) ? w.orbital_sales.at(f.a) : 0.0f;
        const std::string why = rocket_trip_block_text(quote_rocket_trip(w, reg, f.a, f.home_pad, st).block);
        month(w, reg);
        const std::string bytes = to_bytes(w);
        world z;
        const bool read = from_bytes(bytes, z);
        check(read && w.rocket_flights.size() == 1 && the_flight(w).to_station && to_bytes(z) == bytes && z.state_hash(0) == w.state_hash(0), "S5",
              fmt("a flight to a station saves and reads back (read %d, %zu flight(s), \"%s\")", read ? 1 : 0, w.rocket_flights.size(), why.c_str()));
        until(w, reg, 60, landed_one);
        until(z, reg, 60, landed_one);
        for (int i = 0; i < 6; ++i) { run_rocket_unloading(w); run_rocket_unloading(z); }
        check(near_to(w.orbital_markets.at(f.home).inventory[ix(rt::food_rations)], 5.0, 1e-3)
                  && w.orbital_sales.count(f.a) == 1 && w.orbital_sales.at(f.a) > owed0 && z.state_hash(0) == w.state_hash(0), "S4b",
              "the ordered food is on the orbital shelf, its credits owed; the reload matches");
    }
    { // PA: the price eases while a load is still flying, and more as it nears.
        fixture f; build(f);
        world& w = f.w;
        w.buildings.at(f.home_pad).rockets = 1.0f;
        w.markets.at(f.home_mkt).inventory[ix(rt::food_rations)] = 100.0f;
        const entity_id st = stage_station(f, reg, {f.moon, LOW});
        set_rocket_order(w, f.a, f.home_pad, st, rt::food_rations, 5.0f);
        const bool none = rocket_supply_ahead(w).empty();
        month(w, reg);
        const std::pair<entity_id, std::size_t> key{f.moon, ix(rt::food_rations)};
        const auto a0 = rocket_supply_ahead(w);
        const float far_off = a0.count(key) ? a0.at(key) : 0.0f;
        days(w, reg, 2);
        const auto a1 = rocket_supply_ahead(w);
        const float nearer = a1.count(key) ? a1.at(key) : 0.0f;
        until(w, reg, 60, landed_one);
        check(none && far_off > 0.0f && nearer > far_off && nearer <= 5.0f / 6.0f + 1e-4f && rocket_supply_ahead(w).empty()
                  && near_to(rocket_cargo_bound_for(w, f.moon, ix(rt::food_rations)), 5.0, 1e-3), "PA",
              fmt("5 food flying counts %.3f a month, then %.3f nearer; landed, all 5 still count as on their way", far_off, nearer));
    }
    { // The Dock stops, then the station is lost, while a flight is out.
        fixture f; build(f);
        world& w = f.w;
        const entity_id st = stage_station(f, reg, {f.moon, LOW});
        w.buildings.at(f.home_pad).rockets = 1.0f;
        w.markets.at(f.home_mkt).inventory[ix(rt::food_rations)] = 100.0f;
        set_rocket_order(w, f.a, f.home_pad, st, rt::food_rations, 5.0f);
        month(w, reg);
        const bool out = w.rocket_flights.size() == 1;
        for (auto& [id, a] : w.space_assets)
            if (a.module == static_cast<uint8_t>(station_module_kind::dock))
                a.state = space_asset_state::in_transit; // the Dock stops working
        days(w, reg, 40);
        check(out && quote_rocket_trip(w, reg, f.a, f.home_pad, st).block == rocket_trip_block::dock_idle
                  && rocket_flight_waiting(w, the_flight(w)) == rocket_flight_wait::dock_idle, "S6",
              "an idle Dock takes no new trip, and a rocket bound for it waits beside it");
        const entity_id core = w.stations.at(st).core;
        w.stations.erase(st);
        w.space_assets.erase(core);
        const rocket_day_report r = until(w, reg, 60, home_one);
        check(r.home >= 1 && near_to(arrived(w, f.home_mkt, ix(rt::food_rations)), 5.0, 1e-3), "S7",
              "its station gone, it comes home with its cargo");
    }
    { // The relay.
        fixture f; build(f);
        world& w = f.w;
        f.far_pad = add_pad(w, f.a, f.far_tile, 1.0f);
        w.buildings.at(f.home_pad).rockets = 1.0f;
        w.buildings.at(f.home_pad).boost   = 1.0e6f;
        offer(w, f.home_mkt, f.far_mkt, ORE, 100.0f, 50.0f, 2000.0f, 1.0e6f);
        const auto before = quote_rocket_trip(w, reg, f.a, f.home_pad, f.far_pad);
        w.bodies.at(f.far).orbital_radius_au = 1.4f; // near enough to the star to power the Dock
        const entity_id st = stage_station(f, reg, {f.far, LOW});
        const rocket_trip_quote q = quote_rocket_trip(w, reg, f.a, f.home_pad, f.far_pad);
        check(before.block == rocket_trip_block::out_of_range && q.flies() && q.relay == st && q.dv_out + q.dv_back > p.range_dv, "S8",
              fmt("a round trip past one fuelling (%.1f of %.1f) flies by a station on the way (%s)", q.dv_out + q.dv_back,
                  p.range_dv, rocket_trip_block_text(q.block)));
        month(w, reg);
        check(station_dock_left(w, st) < 40.0f, "S8b", "its cargo counts against that Dock");
        const int said = rocket_flight_days_left(w, the_flight(w));
        rocket_day_report t;
        int n = 0;
        bool passed = false;
        for (; n < 2000 && t.landed == 0; ++n)
        {
            rocket_day_report d;
            run_rocket_day(w, reg, &d);
            add(t, d);
            passed = passed || the_flight(w).relayed;
        }
        check(passed && t.landed == 1 && arrived(w, f.far_mkt, ORE) > 0.0f && std::abs(n - said) <= 1, "S8c",
              fmt("it passes the station and lands: %d days, %d quoted", n, said));
        const rocket_day_report h = until(w, reg, 2000, home_one);
        check(h.home == 1 && w.rocket_flights.empty(), "S8d", "and comes home by the same way");
    }
    { // S9 the PLAYER's loaded rocket to a station, through the trade pass and its flow record
        fixture f; build(f);
        world& w = f.w;
        const entity_id st = stage_station(f, reg, {f.home, LOW});
        w.player_entity = f.a;
        w.buildings.at(f.home_pad).rockets = 3.0f;
        w.buildings.at(f.home_pad).boost   = 1000.0f;
        w.markets.at(f.home_mkt).inventory[ix(rt::food_rations)] = 100.0f;
        const auto set = set_rocket_order(w, f.a, f.home_pad, st, rt::food_rations, 5.0f);
        economy_report rep;
        const trade_tick t = run_trades(w, reg, rep);
        check(set == rocket_order_result::ok && t.rocket_launches == 1 && !w.player_trade_flow.empty()
                  && w.player_trade_flow.back().shipments.empty(), "S9",
              "the ground's flow record holds no shipment to an orbital market");
    }
}

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const recipe_registry reg;
    std::printf("rocket_flight_harness - BL-1923\n");
    load_rows(reg);
    rule_rows(reg);
    flight_rows(reg);
    hazard_rows(reg);
    book_rows(reg);
    save_rows(reg);
    seam_rows(reg);
    rows_stations(reg);
    std::printf("\nrocket_flight_harness: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
