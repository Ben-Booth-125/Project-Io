// ---------------------------------------------------------------------------
// base_harness — BL-1601 (off-world bases), BL-1924 (the Lander mission)
// ---------------------------------------------------------------------------
// docs/politics/NATIONS.md § Off-world bases; docs/generation/PROVINCES.md;
// docs/economy/POPULATION.md; docs/ui/DISCOVERY.md § Mapping, then prospecting.
// A hand-built fixture on the prospecting_harness / space_units_harness pattern:
// a star, a home planet (16x8, all Alpha's, two centres, a market and a staffed
// Launchpad holding rockets and boost, partitioned as generation partitions it), its
// airless moon (16x8, habitability 0, NO provinces: its tiles are made after the
// partition), and two nations; Alpha holds the far-space keys, Beta none. A base is
// founded by launching a Lander through the space command seam and handing its flight
// to `land_rocket_lander`, as the flight day does when it comes down. Rows:
//
//   M1  every refusal of the launch, its own reason, writing nothing (hash and stream).
//   M2  the launch: exact credits, goods, rocket, boost and heads; the flight it makes.
//   M3  the landing: a base, a completed running Launchpad the base's people can staff,
//       at the Round trip only setting, and the starter goods on the base's shelf.
//   M3b the pad still runs, and the base is fed, after four economy months.
//   M4  its province claimed on the way: the nearest province that still qualifies.
//   M5  no province left: lost with all aboard, nothing written.
//   M6  a Lander in flight holds a place under the base limit, and its province.
//   M7  a second base on a body with a pad: its Launchpad's parts land as goods.
//   M8  a nation gone on the way: nothing founded.
//   M9  save and reload with a Lander in flight; both worlds land it alike.
//   X1  the retired verbs and hulls refuse with their reason, writing nothing.
//   O1  an old stream (v121) with colonists aboard, carriers flying and building, and
//       their designs: people home, crews pooled, cargo back, the hulls gone.
//   O2  a v122 stream naming a colonist aboard a unit is refused whole.
//   F1  founding's own ground checks: each refusal writes nothing.
//   F2  a founding: a population centre with every colonist on the tile, the tile
//       and its whole province the nation's (province holder too), the moon
//       partitioned by its first prospect (BL-1798), a market founded there, a Track laid.
//   F3  a second founding in the held province is refused (claimed).
//   B1  a building is placed on base ground by the nation's ordinary build door,
//       and refused on moon ground outside the base's province.
//   L1  life support: a stocked shelf feeds the base — water and rations leave
//       the shelf, the treasury pays — and the base reads fed.
//   L2  starvation: an empty shelf shrinks the base a quarter at a time until it
//       is razed; a razed base buys nothing more.
//   D1  two fixtures driven identically end with equal hash and equal stream.
//   S1  save round-trip: equal hash, byte-identical, stores equal; the section is
//       the tail; the v87 prefix of a base-free world reads.
//   S2  tampered section reads are refused whole.
//   K0..K5 BL-1817 (base limit by tech): 2 bases in all; the third refused, writing
//       nothing; every nation alike; a raising node lifts it by 1; a razed base frees it.
//   G1  no base: the store stays empty and a world without one hashes as before.
//
// Build: node tools/verify/build_harness.js base_harness --run
// ---------------------------------------------------------------------------

#include "world/construction.hpp"
#include "world/economy_system.hpp"
#include "world/early_space_tree_data.hpp"
#include "world/market_clearing.hpp"
#include "world/nation_tech.hpp"
#include "world/offworld_base.hpp"
#include "world/province.hpp"
#include "world/recipe_registry.hpp"
#include "world/rocket_trade.hpp"
#include "world/space_assets.hpp"
#include "world/space_command.hpp"
#include "world/space_units.hpp"
#include "world/state_industry.hpp"
#include "world/survey_system.hpp"
#include "world/stance.hpp"
#include "world/world.hpp"
#include "world/world_save.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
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
    char buf[700];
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

constexpr std::size_t ri(resource_type r) { return static_cast<std::size_t>(r); }

constexpr int GW = 16, GH = 8;

struct fixture
{
    world     w;
    entity_id star = null_entity, home = null_entity, moon = null_entity;
    entity_id a = null_entity, b = null_entity;
    entity_id home_centre = null_entity, small_centre = null_entity, home_mkt = null_entity;
    entity_id pad = null_entity;
    entity_id moon_tile[GW * GH] = {};
};

entity_id add_body(world& w, const char* name, body_type t, entity_id parent, float au, int gw, int gh,
                   atmosphere_class atm)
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
    bc.atmosphere = atm;
    w.bodies.emplace(id, bc);
    return id;
}

entity_id add_tile(world& w, entity_id body, int x, int y, terrain_substrate sub, float hab)
{
    const entity_id id = w.create_entity();
    tile_component tc{};
    tc.body = body;
    tc.grid_x = x;
    tc.grid_y = y;
    tc.substrate = sub;
    tc.landform = terrain_landform::plains;
    tc.habitability = hab;
    tc.hazard_level = 0.0f;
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

space_design design_of(const char* bay)
{
    space_design d;
    d.fill(k_no_space_item);
    const auto& cat = space_item_catalogue();
    const std::pair<space_unit_slot, const char*> items[] = {
        {space_unit_slot::drive, "drive.chemical"}, {space_unit_slot::tanks, "tanks.extended"}, {space_unit_slot::bay, bay}};
    for (const auto& [slot, id] : items)
        for (std::size_t i = 0; i < cat.size(); ++i)
            if (std::strcmp(cat[i].id, id) == 0)
                d[static_cast<std::size_t>(slot)] = static_cast<uint8_t>(i);
    return d;
}

entity_id stage_unit(world& w, entity_id owner, space_hull hull, const space_design& design, orbital_node node,
                     space_unit_state state)
{
    const entity_id id = w.create_entity();
    const space_design_stats st = evaluate_space_design(hull, design);
    space_unit u;
    u.id = id;
    u.owner = owner;
    u.hull = hull;
    u.design = design;
    u.state = state;
    u.node = node;
    u.dest = node;
    u.hull_points = st.hull_points;
    u.crew = st.crew;
    w.space_units.emplace(id, u);
    return id;
}

/// A warship's design: the first item of each slot the Frigate has.
space_design frigate_design()
{
    space_design d;
    d.fill(k_no_space_item);
    const auto& cat = space_item_catalogue();
    for (std::size_t s = 0; s < space_unit_slot_count; ++s)
        for (std::size_t i = 0; i < cat.size() && d[s] == k_no_space_item; ++i)
            if (space_hull_has_slot(space_hull::frigate, static_cast<space_unit_slot>(s))
                && cat[i].slot == static_cast<space_unit_slot>(s))
                d[s] = static_cast<uint8_t>(i);
    return d;
}

recipe_registry make_reg()
{
    recipe_registry reg;
    building_economics ex;
    ex.base_rate = 10.0f;
    ex.build_cost = 100.0f;
    ex.build_duration_ticks = 1.0f;
    reg.set_economics(building_type::extraction_site, ex);
    building_economics hub;
    hub.build_cost = 50.0f; // instant: the subject is what it supplies, not its build
    reg.set_economics(building_type::inland_logistics_hub, hub);
    // BL-1924: a Launchpad at its authored basket (scripts/economy.lua); its time is long,
    // so a landed pad that stood by the ordinary build would still be building.
    building_economics lp;
    lp.build_cost = 500.0f;
    lp.build_duration_ticks = 12.0f;
    lp.resource_build_cost[ri(resource_type::steel)] = 50.0f;
    lp.resource_build_cost[ri(resource_type::refined_fuel)] = 20.0f;
    reg.set_economics(building_type::launchpad, lp);
    return reg;
}

void build(fixture& f)
{
    world& w = f.w;
    f.star = add_body(w, "Star", body_type::star, null_entity, 0.0f, 0, 0, atmosphere_class::none);
    f.home = add_body(w, "Home", body_type::planet, null_entity, 1.0f, GW, GH, atmosphere_class::moderate);
    f.moon = add_body(w, "Moon", body_type::moon, f.home, 0.0026f, GW, GH, atmosphere_class::none);
    w.star_body = f.star;
    w.home_body = f.home;
    w.bodies.at(f.home).survey.phase = survey_phase::surveyed;
    for (entity_id* n : {&f.a, &f.b})
    {
        *n = w.create_entity();
        nation_component nc;
        nc.name = (n == &f.a) ? "Alpha" : "Beta";
        nc.treasury = 100000.0f;
        w.nations.emplace(*n, nc);
    }
    w.player_entity = f.a;

    // The home planet: all Alpha's, one centre, one market, a staffed pad.
    entity_id home_tile = null_entity;
    for (int y = 0; y < GH; ++y)
        for (int x = 0; x < GW; ++x)
        {
            const entity_id t = add_tile(w, f.home, x, y, terrain_substrate::sedimentary, 1.0f);
            if (x == 2 && y == 2)
                home_tile = t;
            w.set_tile_nation(t, f.a);
            w.nations.at(f.a).tiles.push_back(t);
        }
    w.nations.at(f.a).capital_tile = home_tile;
    f.home_centre = w.create_entity();
    population_centre_component pc;
    pc.scale = 3;
    pc.population = 50;
    w.population_centres[f.home_centre] = pc;
    w.population_centre_tile[f.home_centre] = home_tile;
    { // a smaller centre on the same planet: never the one people leave from
        f.small_centre = w.create_entity();
        population_centre_component sc;
        sc.scale = 1;
        sc.population = 20;
        w.population_centres[f.small_centre] = sc;
        w.population_centre_tile[f.small_centre] = w.nations.at(f.a).tiles.at(6 * GW + 9);
    }
    f.home_mkt = w.create_entity();
    {
        market_component m{};
        m.body = f.home;
        m.centre_tile = home_tile;
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            m.base_price[r] = 10.0f;
            m.inventory[r] = 1000.0f;
        }
        m.price = m.base_price;
        w.markets.emplace(f.home_mkt, m);
    }
    {
        const entity_id pad = f.pad = w.create_entity();
        building_component bc{};
        bc.rockets = 2.5f;
        bc.boost = 1000.0f;
        bc.tile = home_tile;
        bc.type = building_type::launchpad;
        bc.workforce_assigned = 1.0f;
        bc.ticks_remaining = 0;
        w.buildings.emplace(pad, bc);
        w.nations.at(f.a).state_assets.push_back(pad);
    }
    // The partition as generation draws it — BEFORE the moon has tiles, so the
    // moon is a body with no provinces.
    build_province_partition(w, 0x1601u);
    seed_province_holders(w);

    // The moon: regolith, habitability 0; the last column is water (an ice sea
    // stand-in) for the water refusal; one iron deposit at (5, 3).
    for (int y = 0; y < GH; ++y)
        for (int x = 0; x < GW; ++x)
        {
            const entity_id t = add_tile(w, f.moon, x, y,
                                         x == GW - 1 ? terrain_substrate::ocean : terrain_substrate::regolith, 0.0f);
            f.moon_tile[y * GW + x] = t;
        }
    {
        tile_component& tc = w.tiles.at(f.moon_tile[3 * GW + 5]);
        tc.resource_deposit[ri(resource_type::iron_ore)] = 2.0f;
        tc.resource_remaining[ri(resource_type::iron_ore)] = 1.0e6f;
    }
    // The partition warmed every body's raster index while the moon had no tiles; the
    // index is a cache of the tiles, so a fixture adding tiles afterwards drops it.
    w.body_tile_index.clear();
    grant_far_space(w, f.a);
    w.nation_tech[f.b];
}

entity_id mt(const fixture& f, int x, int y) { return f.moon_tile[y * GW + x]; }

/// Found a base of four thousand on @p tile by the landing's own founding step.
offworld_base_op found(fixture& f, entity_id nation, entity_id tile)
{
    return found_offworld_base(f.w, make_reg(), nation, tile, 4);
}

/// Map the moon whole and (BL-1798: a base stands only on a fully prospected province)
/// prospect every province of it - the first prospect partitions the moon.
void ready(fixture& f)
{
    survey_map_regions(f.w, f.a, f.moon, 99);
    survey_prospect_provinces(f.w, f.a, f.moon, 1 << 20);
}

/// The launch verb, through the seam.
space_command_outcome launch(fixture& f, entity_id nation, entity_id pad, entity_id tile)
{
    space_command c;
    c.nation = nation;
    c.verb = static_cast<uint8_t>(space_verb::launch_lander);
    c.subject = pad;
    c.target = tile;
    return apply_space_command(f.w, make_reg(), c);
}

/// What the flight day does when flight @p id comes down.
void land(world& w, uint32_t id)
{
    const rocket_flight fl = w.rocket_flights.at(id);
    land_rocket_lander(w, make_reg(), fl);
    w.rocket_flights.erase(id);
}

/// Everybody: the heads of every centre, and those aboard a flight.
long long people(const world& w)
{
    long long n = 0;
    for (const auto& [id, c] : w.population_centres)
        n += c.population;
    for (const auto& [id, fl] : w.rocket_flights)
        n += fl.colonists;
    return n;
}

/// The full programme: ready, found at (4, 3), stock the shelf, two quarters.
void programme(fixture& f)
{
    ready(f);
    found(f, f.a, mt(f, 4, 3));
    const entity_id m = market_for_tile(f.w, mt(f, 4, 3));
    f.w.markets.at(m).inventory[ri(resource_type::water)] = 10.0f;
    f.w.markets.at(m).inventory[ri(resource_type::food_rations)] = 10.0f;
    f.w.markets.at(m).base_price[ri(resource_type::water)] = 3.0f;
    f.w.markets.at(m).base_price[ri(resource_type::food_rations)] = 5.0f;
    for (int q = 1; q <= 3; ++q)
    {
        f.w.current_econ_tick = q;
        run_offworld_base_quarter(f.w, offworld_base_params{});
    }
}

bool unchanged(const fixture& f, const std::string& bytes, std::uint64_t h)
{
    return to_bytes(f.w) == bytes && f.w.state_hash(0) == h;
}

/// The Early Space node index of store id @p id, or -1.
int es_node_of(const char* id)
{
    for (int n = 0; n < io::es::node_count; ++n)
        if (std::strcmp(io::es::nodes[static_cast<std::size_t>(n)].id, id) == 0)
            return n;
    return -1;
}

/// Stage a base of @p nation on moon tile @p tile straight into the stores (a record,
/// a centre of one thousand, the tile the nation's).
entity_id stage_base(fixture& f, entity_id nation, entity_id tile)
{
    const entity_id cid = f.w.create_entity();
    population_centre_component pc;
    pc.population = 1;
    f.w.population_centres.emplace(cid, pc);
    f.w.population_centre_tile[cid] = tile;
    f.w.offworld_bases[cid] = offworld_base{};
    f.w.set_tile_nation(tile, nation);
    return cid;
}

void rows_mission()
{
    std::printf("\nM the Lander mission\n");
    const recipe_registry reg = make_reg();
    using R = offworld_base_result;

    // M1: each refusal on its own world, one thing wrong with it.
    {
        struct wrong { const char* name; R want; std::function<void(fixture&)> spoil; };
        lander_quote good;
        {
            fixture f; build(f); ready(f);
            good = quote_lander(f.w, reg, f.a, f.pad, mt(f, 4, 3));
        }
        const std::vector<wrong> cases = {
            {"no key", R::rejected_tech_locked, [](fixture& f) { f.w.nation_tech[f.a].es_held.reset(); }},
            {"unmapped", R::rejected_unmapped, [](fixture& f) { f.w.survey_knowledge.erase({f.a, f.moon}); }},
            {"unprospected", R::rejected_unprospected,
             [](fixture& f) { f.w.survey_knowledge.erase({f.a, f.moon}); survey_map_regions(f.w, f.a, f.moon, 99); }},
            {"held", R::rejected_claimed, [](fixture& f) { f.w.set_tile_nation(mt(f, 4, 3), f.b); }},
            {"pad unstaffed", R::rejected_no_pad, [](fixture& f) { f.w.buildings.at(f.pad).workforce_assigned = 0.0f; }},
            {"pad idle", R::rejected_no_pad, [](fixture& f) { f.w.buildings.at(f.pad).state_idle = true; }},
            {"pad building", R::rejected_no_pad, [](fixture& f) { f.w.buildings.at(f.pad).ticks_remaining = 1; }},
            {"pad another's", R::rejected_no_pad,
             [](fixture& f) { f.w.nations.at(f.a).state_assets.clear(); f.w.nations.at(f.b).state_assets = {f.pad}; }},
            {"blockaded", R::rejected_blockaded,
             [](fixture& f) {
                 stage_unit(f.w, f.b, space_hull::frigate, frigate_design(), {f.home, orbital_node_kind::low_orbit},
                            space_unit_state::idle);
                 declare_hostile(f.w, f.b, f.a);
             }},
            {"people", R::rejected_no_people, // ten would leave none: a centre keeps at least one
             [](fixture& f) { f.w.population_centres.at(f.home_centre).population = 10;
                              f.w.population_centres.at(f.small_centre).population = 10; }},
            {"no market", R::rejected_no_market, [](fixture& f) { f.w.markets.clear(); }},
            {"goods", R::rejected_goods_short,
             [](fixture& f) { f.w.markets.at(f.home_mkt).inventory[ri(resource_type::steel)] = 49.0f; }},
            {"starter goods", R::rejected_goods_short,
             [](fixture& f) { f.w.markets.at(f.home_mkt).inventory[ri(resource_type::water)] = 19.0f; }},
            {"part rocket", R::rejected_no_rocket, [](fixture& f) { f.w.buildings.at(f.pad).rockets = 0.9f; }},
            {"boost", R::rejected_boost_short,
             [=](fixture& f) { f.w.buildings.at(f.pad).boost = good.boost * 0.99f; }},
            {"treasury", R::rejected_treasury,
             [=](fixture& f) { f.w.nations.at(f.a).treasury = good.credits - 1.0f; }},
            {"nation gone", R::rejected_unknown_nation, [](fixture& f) { f.w.nations.at(f.a).ended = true; }},
        };
        bool all = good.ok();
        std::string why = all ? "" : fmt(" unspoiled(%d)", static_cast<int>(good.result));
        for (const wrong& c : cases)
        {
            fixture f; build(f); ready(f);
            c.spoil(f);
            const std::string b0 = to_bytes(f.w);
            const std::uint64_t h0 = f.w.state_hash(0);
            // The verb itself: the seam turns an ended nation away before it.
            const lander_launch l = launch_lander(f.w, reg, f.a, f.pad, mt(f, 4, 3));
            const bool ok = l.quote.result == c.want && l.flight == 0 && unchanged(f, b0, h0);
            all = all && ok;
            if (!ok) why += fmt(" %s(%d)", c.name, static_cast<int>(l.quote.result));
        }
        // Water, the home body, a ghost pad and another nation's pad, at the seam.
        fixture f; build(f); ready(f);
        const std::string b0 = to_bytes(f.w);
        const std::uint64_t h0 = f.w.state_hash(0);
        const auto is = [&](const space_command_outcome& o, R r, const char* what) {
            const bool ok = o.result == space_command_result::rejected_refused && o.base == r && unchanged(f, b0, h0);
            all = all && ok;
            if (!ok) why += std::string(" ") + what;
        };
        is(launch(f, f.a, f.pad, mt(f, GW - 1, 3)), R::rejected_invalid, "water");
        is(launch(f, f.a, f.pad, f.w.nations.at(f.a).capital_tile), R::rejected_invalid, "home");
        const auto turned_away = [&](const space_command_outcome& o, space_command_result r, const char* what) {
            const bool ok = o.result == r && unchanged(f, b0, h0);
            all = all && ok;
            if (!ok) why += std::string(" ") + what;
        };
        turned_away(launch(f, f.a, 0x00FFFFFFu, mt(f, 4, 3)), space_command_result::rejected_invalid, "ghost-pad");
        turned_away(launch(f, f.a, f.pad, 0x00FFFFFFu), space_command_result::rejected_invalid, "ghost-tile");
        turned_away(launch(f, f.b, f.pad, mt(f, 4, 3)), space_command_result::rejected_not_owner, "other-nation");
        check(all, "M1", fmt("%zu refusals, each its own reason, then water, the home body, a ghost pad and another "
                             "nation's pad: nothing written", cases.size())
                             + (why.empty() ? std::string() : " FAILED:" + why));
        // Out of range: a far moon of home's, against a rocket of short range.
        recipe_registry shorter = make_reg();
        rocket_params weak = shorter.rockets();
        weak.range_dv = 10.0f;
        shorter.set_rockets(weak);
        fixture g; build(g); ready(g);
        const entity_id far = add_body(g.w, "Far", body_type::moon, g.home, 400.0f, GW, GH, atmosphere_class::none);
        const entity_id ft = add_tile(g.w, far, 1, 1, terrain_substrate::regolith, 0.0f);
        g.w.body_tile_index.clear();
        survey_map_regions(g.w, g.a, far, 99);
        survey_prospect_provinces(g.w, g.a, far, 1 << 20);
        const lander_quote q = quote_lander(g.w, shorter, g.a, g.pad, ft);
        check(q.result == R::rejected_range && q.dv > q.range && q.range > 0.0f, "M1b",
              fmt("a moon at 400 AU: refused (%d), delta-v %.1f against a range of %.1f", static_cast<int>(q.result),
                  static_cast<double>(q.dv), static_cast<double>(q.range)));
        // Another world waits for a later age (Ben, 2026-12-28): a planet and another world's moon,
        // mapped and prospected, are refused as technology.
        fixture h; build(h); ready(h);
        const entity_id next = add_body(h.w, "Next", body_type::planet, null_entity, 1.5f, GW, GH, atmosphere_class::none);
        const entity_id gt = add_tile(h.w, next, 1, 1, terrain_substrate::regolith, 0.0f);
        h.w.body_tile_index.clear();
        survey_map_regions(h.w, h.a, next, 99);
        survey_prospect_provinces(h.w, h.a, next, 1 << 20);
        const lander_quote n = quote_lander(h.w, reg, h.a, h.pad, gt);
        const entity_id their = add_body(h.w, "Theirs", body_type::moon, next, 0.0026f, GW, GH, atmosphere_class::none);
        const entity_id tt = add_tile(h.w, their, 1, 1, terrain_substrate::regolith, 0.0f);
        h.w.body_tile_index.clear();
        survey_map_regions(h.w, h.a, their, 99);
        survey_prospect_provinces(h.w, h.a, their, 1 << 20);
        const lander_quote o = quote_lander(h.w, reg, h.a, h.pad, tt);
        check(n.result == R::rejected_tech_locked && o.result == R::rejected_tech_locked
                  && offworld_base_body_open(h.w, h.a, h.moon), "M1c",
              fmt("the home moon is open; another planet (%d) and its moon (%d) wait for a later age",
                  static_cast<int>(n.result), static_cast<int>(o.result)));
    }

    // M2: the launch, to the unit.
    fixture f; build(f); ready(f);
    const entity_id tile = mt(f, 4, 3);
    const lander_quote q = quote_lander(f.w, reg, f.a, f.pad, tile);
    const long long heads = people(f.w);
    const float t0 = f.w.nations.at(f.a).treasury;
    const auto shelf0 = f.w.markets.at(f.home_mkt).inventory;
    const auto o = launch(f, f.a, f.pad, tile);
    const building_component& pad = f.w.buildings.at(f.pad);
    std::array<float, resource_count> want{};
    want[ri(resource_type::steel)] = 50.0f;
    want[ri(resource_type::refined_fuel)] = 20.0f;
    want[ri(resource_type::water)] = 20.0f;
    want[ri(resource_type::food_rations)] = 20.0f;
    want[ri(resource_type::machinery)] = 10.0f;
    want[ri(resource_type::propellant)] = 10.0f;
    bool goods_exact = true;
    for (std::size_t r = 0; r < resource_count; ++r)
        goods_exact = goods_exact && f.w.markets.at(f.home_mkt).inventory[r] == shelf0[r] - want[r];
    const rocket_params& rp = reg.rockets();
    const float want_boost = rocket_leg_boost(rp, rocket_stats_of(f.w, f.a, rp), q.dv, offworld_base_params{}.lander_weight);
    const float pad_credits = reg.live_build_credits(building_type::launchpad, resource_type::iron_ore, no_recipe);
    const float credits = 130.0f * 10.0f + pad_credits;
    const float paid = t0 - f.w.nations.at(f.a).treasury;
    check(o.result == space_command_result::applied && o.base == R::ok && goods_exact && pad_credits > 0.0f
              && std::fabs(paid - credits) < 0.05f && std::fabs(q.credits - credits) < 0.05f
              && pad.rockets == 1.5f && std::fabs(pad.boost - (1000.0f - want_boost)) < 1e-3f && want_boost > 0.0f
              && f.w.population_centres.at(f.home_centre).population == 40
              && f.w.population_centres.at(f.small_centre).population == 20 && people(f.w) == heads,
          "M2", fmt("paid %.1f credits (130 goods at 10, and the Launchpad's %.1f), one rocket (2.5 -> %.1f), %.1f boost; "
                    "ten thousand off the larger centre (50 -> %d), everybody accounted for",
                    static_cast<double>(paid), static_cast<double>(pad_credits), static_cast<double>(pad.rockets),
                    static_cast<double>(want_boost), f.w.population_centres.at(f.home_centre).population));
    if (f.w.rocket_flights.size() != 1)
    {
        check(false, "M2b", "one flight stands");
        return;
    }
    const uint32_t fid = f.w.rocket_flights.begin()->first;
    {
        const rocket_flight& fl = f.w.rocket_flights.at(fid);
        float aboard = 0.0f;
        for (const rocket_cargo& c : fl.cargo)
            aboard += c.qty;
        check(fl.kind == rocket_flight_kind::lander && fl.one_way && fl.to_pad == null_entity && fl.from_pad == f.pad
                  && fl.from_body == f.home && fl.to_body == f.moon && fl.tile == tile && fl.colonists == 10
                  && fl.hop_days == 0 && fl.node.body == f.home && fl.node.kind == orbital_node_kind::surface
                  && fl.cargo.size() == 4 && aboard == 60.0f
                  && offworld_base_params{}.lander_weight > rp.payload,
              "M2b", fmt("the flight: one way, no pad ahead, ten thousand and %.0f units of starter goods aboard, for the "
                         "chosen tile; its weight %.0f is over a cargo rocket's %.0f", static_cast<double>(aboard),
                         static_cast<double>(offworld_base_params{}.lander_weight), static_cast<double>(rp.payload)));
    }
    const fixture in_flight = f; // M4 on start from here

    // M3: the landing.
    land(f.w, fid);
    entity_id centre = null_entity, moon_pad = null_entity;
    for (const auto& [cid, b] : f.w.offworld_bases)
        centre = cid;
    for (const entity_id b : f.w.nations.at(f.a).state_assets)
        if (b != f.pad)
            moon_pad = b;
    const entity_id mkt = market_for_tile(f.w, tile);
    const bool stands = centre != null_entity && moon_pad != null_entity && f.w.buildings.count(moon_pad) == 1;
    check(stands && f.w.population_centres.at(centre).population == 10 && offworld_base_tile(f.w, centre) == tile
              && people(f.w) == heads,
          "M3", "the Lander founds a base of ten thousand on the chosen tile; nobody is lost");
    if (!stands)
        return;
    {
        const building_component& mp = f.w.buildings.at(moon_pad);
        population_centre_component fewer = f.w.population_centres.at(centre);
        const float supply = centre_labour_units(fewer);
        fewer.population -= 1;
        check(rocket_pad_running(mp) && !mp.one_way_arrivals && mp.tile == tile && mp.days_remaining == 0
                  && mp.build_paid_days == 0 && rocket_pad_body(f.w, f.a, moon_pad) == f.moon
                  && mp.workforce_assigned == construction_initial_workforce(building_type::launchpad)
                  && supply >= mp.workforce_assigned && centre_labour_units(fewer) < mp.workforce_assigned,
              "M3a", fmt("its Launchpad stands built and running on the base's tile, Round trip only; its %.2f staff come "
                         "out of the base's %.2f labour, and nine thousand would not cover them",
                         static_cast<double>(mp.workforce_assigned), static_cast<double>(supply)));
        const auto& inv = f.w.markets.at(mkt).inventory;
        check(f.w.markets.at(mkt).body == f.moon && inv[ri(resource_type::water)] == 20.0f
                  && inv[ri(resource_type::food_rations)] == 20.0f && inv[ri(resource_type::machinery)] == 10.0f
                  && inv[ri(resource_type::propellant)] == 10.0f && inv[ri(resource_type::steel)] == 0.0f,
              "M3c", "the starter goods are on the base's shelf; the Launchpad's parts are not (they are the pad)");
    }
    {
        // The new pad launches no Lander to its own body: a second base is the home pad's.
        const std::vector<offworld_base_site> open = offworld_base_candidates(f.w, f.a, f.moon);
        const lander_quote s = open.empty() ? lander_quote{} : quote_lander(f.w, reg, f.a, moon_pad, open.front().tile);
        check(s.result == R::rejected_same_body, "M3d",
              fmt("the base's own pad is refused for a site on its own body (%d)", static_cast<int>(s.result)));
    }
    {
        // Four months of the economy: the pad runs on, and the base is fed off its starter goods.
        fixture e = f;
        e.w.nations.at(e.a).treasury = 1.0e6f;
        bool ran = true, fed = true;
        for (int m = 1; m <= 4; ++m)
        {
            e.w.current_econ_tick = m;
            run_economy_step(e.w, reg);
            offworld_base_quarter_report br;
            run_offworld_base_quarter(e.w, offworld_base_params{}, &br);
            ran = ran && rocket_pad_running(e.w.buildings.at(moon_pad));
            fed = fed && br.fed == 1;
        }
        check(ran && fed && e.w.population_centres.at(centre).population >= 10, "M3b",
              fmt("four economy months on: the pad still runs and the base is fed off its own starter goods (%d thousand)",
                  e.w.population_centres.at(centre).population));
    }

    {
        // M3e: the month walked a day at a time, as the app walks it, and in one call, as a
        // catch-up does, leave one world: the pad's completion day is the day it came down.
        fixture a = in_flight, b = in_flight;
        (void)advance_quarter_to(a.w, reg, k_construction_quarter_days, 0);
        for (int d = 1; d <= k_construction_quarter_days; ++d)
            (void)advance_quarter_to(b.w, reg, d, 0);
        int day = 0;
        for (const entity_id id : a.w.nations.at(a.a).state_assets)
            if (id != a.pad)
                day = a.w.buildings.at(id).completion_day;
        check(a.w.offworld_bases.size() == 1 && day > 1 && a.w.state_hash(0) == b.w.state_hash(0), "M3e",
              fmt("down on day %d of the month: one call and thirty leave the same world", day));
    }

    // M4: the province taken on the way.
    const auto hold = [](fixture& x, uint32_t pid) {
        for (const entity_id t : x.w.provinces.find(pid)->tiles)
            x.w.set_tile_nation(t, x.b);
        for (std::size_t i = 0; i < x.w.provinces.provinces.size(); ++i)
            if (x.w.provinces.provinces[i].id == pid)
                x.w.province_holder.at(i) = x.b;
    };
    {
        fixture x = in_flight;
        const uint32_t lost_pid = x.w.provinces.province_of(tile);
        hold(x, lost_pid);
        // The nearest candidate by hand: columns wrap, ties to the lower province id.
        long long best = -1;
        entity_id best_tile = null_entity;
        uint32_t  best_pid = 0;
        const std::vector<offworld_base_site> sites = offworld_base_candidates(x.w, x.a, x.moon);
        for (const offworld_base_site& s : sites)
        {
            const int dx0 = std::abs(x.w.tiles.at(s.tile).grid_x - 4), dx = std::min(dx0, GW - dx0);
            const int dy = x.w.tiles.at(s.tile).grid_y - 3;
            const long long d = dx * dx + dy * dy;
            if (best < 0 || d < best || (d == best && s.province < best_pid))
            {
                best = d;
                best_tile = s.tile;
                best_pid = s.province;
            }
        }
        land(x.w, fid);
        const entity_id c = x.w.offworld_bases.empty() ? null_entity : x.w.offworld_bases.begin()->first;
        check(sites.size() > 1 && c != null_entity && offworld_base_tile(x.w, c) == best_tile && best_pid != lost_pid
                  && province_holder_for(x.w, lost_pid) == x.b && province_holder_for(x.w, best_pid) == x.a
                  && people(x.w) == heads && x.w.nations.at(x.a).state_assets.size() == 2,
              "M4", fmt("claimed by Beta on the way: the base stands in the nearest of %zu provinces that still qualify, "
                        "pad and all", sites.size()));
        const auto& rep = x.w.lander_reports; // BL-1926
        check(rep.size() == 1 && rep[0].fate == lander_fate::landed && rep[0].diverted && rep[0].tile == best_tile
                  && rep[0].centre == c,
              "M4b", "the landing is reported with the base it founded, and as diverted");
    }
    // M5: every province taken.
    {
        fixture x = in_flight;
        std::vector<uint32_t> pids;
        for (const province& p : x.w.provinces.provinces)
            if (p.body == x.moon)
                pids.push_back(p.id);
        for (const uint32_t pid : pids)
            hold(x, pid);
        const std::string b0 = to_bytes(x.w);
        const rocket_flight fl = x.w.rocket_flights.at(fid);
        land_rocket_lander(x.w, reg, fl);
        const bool same = to_bytes(x.w) == b0;
        x.w.rocket_flights.erase(fid);
        check(same && x.w.offworld_bases.empty() && people(x.w) == heads - 10, "M5",
              "no province left: nothing is written, and the ten thousand aboard are lost with the flight");
        const auto& rep = x.w.lander_reports; // BL-1926: the player's notice
        check(rep.size() == 1 && rep[0].fate == lander_fate::no_ground && rep[0].nation == x.a && rep[0].body == x.moon
                  && rep[0].colonists == 10 && rep[0].centre == null_entity,
              "M5b", "its end is reported once, as no ground left, and the report is not in the saved bytes");
    }
    // M6: a flight holds a place under the limit, and its province.
    {
        fixture x = in_flight;
        auto& held = x.w.nation_tech[x.a].es_held;
        for (const char* id : {"ES-PR-IP-Q", "ES-NE-IC-M", "ES-ST-SF-B"})
            if (es_node_of(id) >= 0)
                held.reset(static_cast<std::size_t>(es_node_of(id)));
        const uint32_t pid = x.w.provinces.province_of(tile);
        entity_id other = null_entity;
        for (const offworld_base_site& s : offworld_base_candidates(x.w, x.a, x.moon))
            if (s.province != pid && other == null_entity)
                other = s.tile;
        const std::string b0 = to_bytes(x.w);
        const std::uint64_t h0 = x.w.state_hash(0);
        const auto again = launch(x, x.a, x.pad, tile);
        const bool same = unchanged(x, b0, h0);
        const bool open = quote_lander(x.w, reg, x.a, x.pad, other).result == R::ok;
        entity_id spare = null_entity; // ground for a staged base, off both provinces
        for (const offworld_base_site& s : offworld_base_candidates(x.w, x.a, x.moon))
            if (s.province != pid && s.tile != other)
                spare = s.tile;
        stage_base(x, x.a, spare);
        const std::string b1 = to_bytes(x.w);
        const std::uint64_t h1 = x.w.state_hash(0);
        const auto third = launch(x, x.a, x.pad, other);
        check(again.base == R::rejected_in_flight && same && open && offworld_base_limit(x.w, x.a) == 2
                  && offworld_base_count(x.w, x.a) == 1 && landers_in_flight(x.w, x.a) == 1
                  && landers_in_flight(x.w, x.b) == 0 && third.base == R::rejected_base_limit && unchanged(x, b1, h1),
              "M6", fmt("a second Lander to the same province is refused (%d); another province is open (%d); one base and "
                        "one Lander in flight fill a limit of two (%d)", static_cast<int>(again.base), open ? 1 : 0,
                        static_cast<int>(third.base)));
    }
    // M7: a second base beside the first.
    {
        fixture x = f;
        entity_id other = null_entity;
        for (const offworld_base_site& s : offworld_base_candidates(x.w, x.a, x.moon))
            if (other == null_entity)
                other = s.tile;
        const bool told = !quote_lander(x.w, reg, x.a, x.pad, other).stands_pad && q.stands_pad;
        const auto o2 = launch(x, x.a, x.pad, other);
        const std::size_t assets = x.w.nations.at(x.a).state_assets.size();
        if (o2.result == space_command_result::applied)
            land(x.w, x.w.rocket_flights.begin()->first);
        const auto& inv = x.w.markets.at(market_for_tile(x.w, other)).inventory;
        check(told && o2.result == space_command_result::applied && x.w.offworld_bases.size() == 2
                  && x.w.nations.at(x.a).state_assets.size() == assets && inv[ri(resource_type::steel)] == 50.0f
                  && inv[ri(resource_type::refined_fuel)] == 20.0f && people(x.w) == heads,
              "M7", "a second base on the body stands no second Launchpad: its 50 steel and 20 refined fuel are on the shelf");
    }
    // M8: the nation gone.
    {
        fixture x = in_flight;
        x.w.nations.at(x.a).ended = true;
        const std::string b0 = to_bytes(x.w);
        land_rocket_lander(x.w, reg, x.w.rocket_flights.at(fid));
        check(to_bytes(x.w) == b0 && x.w.offworld_bases.empty(), "M8", "its nation ended on the way: nothing is founded");
    }
    // M9: saved in flight.
    {
        fixture x = in_flight;
        const std::string b = to_bytes(x.w);
        world w2;
        const bool read = from_bytes(b, w2);
        const bool alike = read && w2.state_hash(0) == x.w.state_hash(0) && to_bytes(w2) == b
                        && w2.rocket_flights.size() == 1 && w2.rocket_flights.begin()->second.colonists == 10;
        if (read)
        {
            land(x.w, fid);
            land(w2, fid);
        }
        check(alike && w2.offworld_bases.size() == 1 && to_bytes(w2) == to_bytes(x.w)
                  && w2.state_hash(0) == x.w.state_hash(0),
              "M9", "saved and reloaded in flight: equal hash and stream, and both worlds land it alike");
    }
}

void rows_retired()
{
    std::printf("\nX the retired verbs and hulls\n");
    fixture f; build(f); ready(f);
    const entity_id u = stage_unit(f.w, f.a, space_hull::lander, design_of("bay.passenger"),
                                   {f.home, orbital_node_kind::low_orbit}, space_unit_state::idle);
    f.w.nations.at(f.a).astronauts = 100;
    const std::string b0 = to_bytes(f.w);
    const std::uint64_t h0 = f.w.state_hash(0);
    bool all = true;
    std::string why;
    const auto expect = [&](bool r, const char* what) { all = all && r; if (!r) { why += " "; why += what; } };
    for (const space_verb v : {space_verb::found_base, space_verb::embark_colonists})
    {
        space_command c;
        c.nation = f.a;
        c.verb = static_cast<uint8_t>(v);
        c.subject = v == space_verb::found_base ? mt(f, 4, 3) : u;
        c.slot = 2;
        const auto o = apply_space_command(f.w, make_reg(), c);
        expect(o.result == space_command_result::rejected_refused && o.base == offworld_base_result::rejected_retired,
               v == space_verb::found_base ? "found_base" : "embark_colonists");
    }
    for (const space_hull h : {space_hull::hauler, space_hull::lander})
    {
        expect(set_space_unit_design(f.w, f.a, h, design_of("bay.cargo")) == space_unit_result::rejected_retired, "design");
        // A design standing in the store (only an old stream could hold one) raises nothing.
        f.w.space_unit_designs[f.a][static_cast<uint8_t>(h)] = design_of("bay.cargo");
        expect(space_raise_ready(f.w, f.a, h) == space_unit_result::rejected_retired, "ready");
        expect(order_space_raise_at_pad(f.w, space_unit_params{}, f.a, h, f.home).result
                   == space_unit_result::rejected_retired, "raise");
        expect(f.w.space_raises.empty(), "raised");
        f.w.space_unit_designs.erase(f.a);
    }
    expect(unchanged(f, b0, h0), "wrote");
    int buildable = 0;
    for (std::size_t h = 0; h < space_hull_count; ++h)
        buildable += space_hull_retired(static_cast<space_hull>(h)) ? 0 : 1;
    expect(buildable == static_cast<int>(space_hulls_buildable) && !space_hull_retired(space_hull::frigate), "count");
    check(all, "X1", "Found base, Embark colonists, and designing or raising a Hauler or a Lander: refused as retired, "
                     "nothing written" + (why.empty() ? std::string() : " FAILED:" + why));
}

/// The bytes of @p x's stream between its off-world base section and its rockets section.
std::size_t tail_after_bases(const world& x)
{
    return world_save_space_firsts_section_bytes(x) + world_save_transit_origin_section_bytes(x)
         + world_save_launch_boost_section_bytes(x) + world_save_province_names_section_bytes(x)
         + world_save_unit_stocks_section_bytes(x) + world_save_army_group_section_bytes(x)
         + world_save_class_sized_section_bytes(x) + world_save_sub_unit_section_bytes(x)
         + world_save_build_queue_section_bytes(x) + world_save_space_books_section_bytes(x)
         + world_save_province_prospects_section_bytes(x) + world_save_design_labels_section_bytes(x)
         + world_save_space_raises_section_bytes(x) + world_save_migration_carry_section_bytes(x)
         + world_save_carve_pricing_section_bytes(x) + world_save_seats_section_bytes(x)
         + world_save_rival_held_section_bytes(x) + world_save_qualification_score_section_bytes(x) /* BL-1885 (v121) */;
}

void rows_old_stream()
{
    std::printf("\nO an old stream\n");
    fixture f; build(f);
    world& w = f.w;
    w.nations.at(f.a).astronauts = 5;
    const orbital_node lo{f.home, orbital_node_kind::low_orbit};
    const entity_id passenger = stage_unit(w, f.a, space_hull::lander, design_of("bay.passenger"), lo, space_unit_state::idle);
    const entity_id carrier = stage_unit(w, f.a, space_hull::lander, design_of("bay.cargo"),
                                         {f.moon, orbital_node_kind::surface}, space_unit_state::landed);
    w.space_units.at(carrier).cargo = 20.0f;
    space_haul h;
    h.owner = f.a;
    h.phase = space_haul_phase::held;
    h.cargo_res = resource_type::machinery;
    h.src_market = f.home_mkt;
    h.target = h.home = w.space_units.at(carrier).node;
    w.space_hauls.emplace(carrier, h);
    const entity_id warship = stage_unit(w, f.a, space_hull::frigate, frigate_design(), lo, space_unit_state::idle);
    w.space_unit_designs[f.a][static_cast<uint8_t>(space_hull::hauler)] = design_of("bay.cargo");
    w.space_unit_designs[f.a][static_cast<uint8_t>(space_hull::lander)] = design_of("bay.passenger");
    w.space_unit_designs[f.a][static_cast<uint8_t>(space_hull::frigate)] = frigate_design();
    space_raise_order ro;
    ro.unit = w.space_units.at(passenger);
    ro.unit.id = w.create_entity();
    ro.site = f.pad;
    ro.days_left = 10;
    ro.days_total = 30;
    w.space_raises.emplace(ro.unit.id, ro);
    const int32_t crew = w.space_units.at(passenger).crew + w.space_units.at(carrier).crew + ro.unit.crew;
    const float machinery = w.markets.at(f.home_mkt).inventory[ri(resource_type::machinery)];

    // Today's writer names nobody aboard a unit, so the passengers are put into the v121
    // bytes by hand: the colonist count closes the base section.
    std::ostringstream os(std::ios::binary);
    write_world_snapshot_pre_rockets(w, os);
    std::string old = os.str();
    const std::size_t at = old.size() - tail_after_bases(w) - 4;
    uint32_t zero = 1;
    std::memcpy(&zero, &old[at], 4);
    const uint32_t row[3] = {1u, passenger, 6u};
    old.replace(at, 4, std::string(reinterpret_cast<const char*>(row), sizeof row));

    world r;
    const bool read = zero == 0 && from_bytes(old, r);
    check(read && r.population_centres.at(f.home_centre).population == 56
              && r.population_centres.at(f.small_centre).population == 20,
          "O1", fmt("the six thousand aboard go home to the largest centre (%d -> %d)",
                    w.population_centres.at(f.home_centre).population,
                    read ? r.population_centres.at(f.home_centre).population : -1));
    if (read)
    {
        const auto dit = r.space_unit_designs.find(f.a);
        check(crew > 0 && r.nations.at(f.a).astronauts == 5 + crew && r.space_raises.empty() && r.space_units.size() == 1
                  && r.space_units.count(warship) == 1 && r.space_hauls.empty()
                  && r.markets.at(f.home_mkt).inventory[ri(resource_type::machinery)] == machinery + 20.0f
                  && dit != r.space_unit_designs.end() && dit->second.size() == 1
                  && dit->second.count(static_cast<uint8_t>(space_hull::frigate)) == 1,
              "O1b", fmt("their %d crew rejoin the pool (5 -> %d), the cargo is back on its shelf, the carriers and their "
                         "designs and raise order are gone; the Frigate and its design stay", crew,
                         r.nations.at(f.a).astronauts));
        const std::string again = to_bytes(r);
        world r2;
        check(from_bytes(again, r2) && to_bytes(r2) == again && r2.state_hash(0) == r.state_hash(0), "O1c",
              "the converted world saves as a v122 stream and reads back byte-identical");
    }
    // O2: the same row in today's stream.
    std::string now = to_bytes(w);
    const std::size_t at2 = now.size() - world_save_rockets_section_bytes(w) - tail_after_bases(w) - 4;
    now.replace(at2, 4, std::string(reinterpret_cast<const char*>(row), sizeof row));
    world bad, good;
    check(!from_bytes(now, bad) && from_bytes(to_bytes(w), good), "O2",
          "a v122 stream naming colonists aboard a unit is refused whole; the same stream without them reads");
}

void rows_found()
{
    std::printf("\nF founding\n");
    {
        fixture f; build(f);
        bool all = true;
        std::string why;
        const auto expect = [&](bool r, const char* what) { all = all && r; if (!r) { why += " "; why += what; } };
        // The left half of the moon mapped (region 0: columns 0..7), nothing prospected:
        // BL-1798, a base stands only on a fully prospected province.
        survey_map_regions(f.w, f.a, f.moon, 1);
        std::string b0 = to_bytes(f.w);
        std::uint64_t h0 = f.w.state_hash(0);
        using R = offworld_base_result;
        expect(found(f, f.a, mt(f, 4, 3)).result == R::rejected_unprospected, "unprospected");
        expect(found(f, f.a, mt(f, 12, 3)).result == R::rejected_unmapped, "unmapped");
        expect(unchanged(f, b0, h0), "unprospected-wrote");
        ready(f);
        b0 = to_bytes(f.w);
        h0 = f.w.state_hash(0);
        expect(found(f, f.a, mt(f, GW - 1, 3)).result == R::rejected_invalid, "water");
        expect(found(f, f.a, f.w.nations.at(f.a).capital_tile).result == R::rejected_invalid, "home");
        expect(found(f, f.a, 0x00FFFFFFu).result == R::rejected_invalid, "ghost-tile");
        expect(found_offworld_base(f.w, make_reg(), f.a, mt(f, 4, 3), 0).result == R::rejected_invalid, "nobody");
        expect(found(f, 0x00FFFFFFu, mt(f, 4, 3)).result == R::rejected_unknown_nation, "ghost-nation");
        {
            f.w.set_tile_nation(mt(f, 2, 2), f.b);
            const std::string bb = to_bytes(f.w);
            const std::uint64_t hb = f.w.state_hash(0);
            expect(found(f, f.a, mt(f, 2, 2)).result == R::rejected_claimed, "held");
            expect(unchanged(f, bb, hb), "held-wrote");
            f.w.tile_to_nation.erase(mt(f, 2, 2));
            ++f.w.catchment_generation;
        }
        expect(unchanged(f, b0, h0), "wrote");
        check(all, "F1", "refused, nothing written: unprospected (BL-1798), unmapped, water, the home body, an "
                         "unknown tile, nobody aboard, an unknown nation, another nation's tile"
                         + (why.empty() ? std::string() : " FAILED:" + why));
    }

    fixture f; build(f);
    const std::size_t provinces_before = f.w.provinces.provinces.size(); // the moon unpartitioned
    ready(f); // BL-1798: its first prospect partitions it
    const std::size_t markets_before = f.w.markets.size();
    const entity_id home_holder = province_holder_for(f.w, f.w.provinces.province_of(f.w.nations.at(f.a).capital_tile));
    const entity_id tile = mt(f, 4, 3);
    const auto o = found(f, f.a, tile);
    const entity_id centre = o.centre;
    const uint32_t pid = f.w.provinces.province_of(tile);
    const province* pr = f.w.provinces.find(pid);
    int owned = 0;
    if (pr)
        for (const entity_id t : pr->tiles)
            owned += f.w.tile_controller(t) == f.a ? 1 : 0;
    const entity_id m = market_for_tile(f.w, tile);
    const bool market_ok = m != null_entity && f.w.markets.at(m).body == f.moon && f.w.markets.at(m).centre_tile == tile;
    const auto nm = f.w.population_centre_name.find(centre);
    check(o.result == offworld_base_result::ok && centre != null_entity
              && f.w.population_centres.at(centre).population == 4 && f.w.population_centre_tile.at(centre) == tile
              && f.w.offworld_bases.count(centre) == 1 && nm != f.w.population_centre_name.end() && nm->second == "Moon Base",
          "F2a", fmt("founded: centre %u with 4 (thousand) on the tile, named '%s'", centre,
                     nm != f.w.population_centre_name.end() ? nm->second.c_str() : "?"));
    check(pr != nullptr && pr->body == f.moon && f.w.provinces.provinces.size() > provinces_before
              && province_holder_for(f.w, pid) == f.a && owned == static_cast<int>(pr->tiles.size()) && owned > 1
              && province_holder_for(f.w, f.w.provinces.province_of(f.w.nations.at(f.a).capital_tile)) == home_holder,
          "F2b", fmt("the moon partitioned by its first prospect (%zu -> %zu provinces); province %u (%zu tiles) all Alpha's, "
                     "held by Alpha; the home world's holders unmoved",
                     provinces_before, f.w.provinces.provinces.size(), pid, pr ? pr->tiles.size() : 0));
    {
        bool ascending = true;
        for (std::size_t i = 1; i < f.w.provinces.provinces.size(); ++i)
            ascending = ascending && f.w.provinces.provinces[i - 1].id < f.w.provinces.provinces[i].id;
        bool all_moon = true;
        for (int y = 0; y < GH; ++y)
            for (int x = 0; x < GW; ++x)
                all_moon = all_moon && f.w.provinces.province_of(mt(f, x, y)) != 0;
        check(ascending && all_moon && f.w.province_holder.size() == f.w.provinces.provinces.size(), "F2c",
              "the splice keeps ascending ids, every moon tile has a province, the holders stay aligned");
    }
    check(market_ok && f.w.markets.size() == markets_before + 1 && tile_has_road(f.w.tiles.at(tile)), "F2d",
          fmt("a market founded on the base tile (the body had none: %d, %zu -> %zu); a Track laid on it (edges %u)", market_ok ? 1 : 0, markets_before, f.w.markets.size(), static_cast<unsigned>(f.w.tiles.at(tile).road_edges)));
    check(found(f, f.a, mt(f, 5, 3)).result == offworld_base_result::rejected_claimed
              || f.w.provinces.province_of(mt(f, 5, 3)) != pid,
          "F3", "a second founding in the held province is refused (claimed)");

    // B1: the ordinary build door on base ground.
    std::printf("\nB building on base ground\n");
    const recipe_registry reg = make_reg();
    entity_id built = null_entity;
    const entity_id ore = mt(f, 5, 3);
    const bool ore_in = f.w.tile_controller(ore) == f.a;
    // The founding's Track runs east to the ore tile (every neighbour costs the same,
    // so the lower side wins): the road a building needs is already there.
    const bool ore_road = tile_has_road(f.w.tiles.at(ore));
    const construction_result r = ore_in ? construct_nation(f.w, reg, f.a, ore, building_type::extraction_site,
                                                            resource_type::iron_ore, no_recipe, built)
                                         : construction_result::invalid_tile;
    check(ore_in && r == construction_result::placed && built != null_entity && f.w.buildings.at(built).tile == ore,
          "B1", fmt("an iron mine placed on base ground by construct_nation (road on it %d, build %d)",
                    ore_road ? 1 : 0, static_cast<int>(r)));
    entity_id outside = null_entity;
    for (int y = 0; y < GH && outside == null_entity; ++y)
        for (int x = 0; x < GW - 1 && outside == null_entity; ++x)
            if (f.w.tile_controller(mt(f, x, y)) == null_entity)
                outside = mt(f, x, y);
    entity_id built2 = null_entity;
    const construction_result r2 = construct_nation(f.w, reg, f.a, outside, building_type::extraction_site,
                                                    resource_type::iron_ore, no_recipe, built2);
    check(outside != null_entity && r2 != construction_result::placed, "B1b",
          fmt("refused on moon ground outside the base's province (%d)", static_cast<int>(r2)));
}

void rows_life_support()
{
    std::printf("\nL life support\n");
    fixture f; build(f);
    ready(f);
    const entity_id tile = mt(f, 4, 3);
    const auto o = found(f, f.a, tile);
    const entity_id centre = o.centre;
    const entity_id m = market_for_tile(f.w, tile);
    market_component& mk = f.w.markets.at(m);
    mk.inventory[ri(resource_type::water)] = 10.0f;
    mk.inventory[ri(resource_type::food_rations)] = 10.0f;
    mk.base_price[ri(resource_type::water)] = 3.0f;
    mk.base_price[ri(resource_type::food_rations)] = 5.0f;
    mk.price[ri(resource_type::water)] = 3.0f;
    mk.price[ri(resource_type::food_rations)] = 5.0f;
    const float t0 = f.w.nations.at(f.a).treasury;
    offworld_base_quarter_report r;
    run_offworld_base_quarter(f.w, offworld_base_params{}, &r);
    const float paid = t0 - f.w.nations.at(f.a).treasury;
    // BL-1642: a month's lot is a third of the quarter's 4 - 4/3 of each off a shelf of 10.
    const float month_left = 10.0f - 4.0f / 3.0f;
    check(r.fed == 1 && r.unfed == 0 && std::fabs(mk.inventory[ri(resource_type::water)] - month_left) < 1e-4f
              && std::fabs(mk.inventory[ri(resource_type::food_rations)] - month_left) < 1e-4f && paid > 0.0f
              && f.w.population_centres.at(centre).population == 4 && offworld_base_fed(f.w, centre),
          "L1", fmt("fed, a month: 4/3 water and 4/3 rations off the base's shelf (4 thousand at habitability 0), %.1f paid; reads fed", paid));

    // BL-1642 (the tick is a month): the loss is CARRIED month to month, so a base of
    // four thousand loses one a QUARTER - three, two, one, none at months 3, 6, 9 and 12,
    // the quarter tick's calendar rate - and month 13 (razed) buys nothing.
    // Short even for one thousand's month (1/3): the whole lot or nothing.
    mk.inventory[ri(resource_type::water)] = 0.1f;
    int pops[13] = {};
    bool razed = false, razed_early = false;
    for (int q = 0; q < 13; ++q)
    {
        run_offworld_base_quarter(f.w, offworld_base_params{}, &r);
        pops[q] = f.w.population_centres.at(centre).population;
        if (q < 11 && f.w.population_centres.at(centre).razed)
            razed_early = true;
        if (q == 11)
            razed = f.w.population_centres.at(centre).razed;
    }
    check(pops[1] == 4 && pops[2] == 3 && pops[5] == 2 && pops[8] == 1 && pops[11] == 0 && razed && !razed_early
              && !offworld_base_fed(f.w, centre)
              && f.w.offworld_bases.at(centre).unfed_quarters == 12 && mk.inventory[ri(resource_type::water)] == 0.1f
              && std::fabs(mk.inventory[ri(resource_type::food_rations)] - month_left) < 1e-4f,
          "L2", fmt("starving, monthly: %d %d %d %d (months 3/6/9/12) - razed at month 12, the quarter tick's rate; "
                    "nothing bought from a short shelf; a razed base buys nothing (%d)",
                    pops[2], pops[5], pops[8], pops[11], pops[12]));

    // L2b (BL-1642): no pattern dodges the carry. Fed one month in three (unfed, unfed,
    // fed), a base of four still loses: the carry outlives the fed month, so after nine
    // months - six of them unfed - it has lost two.
    {
        fixture h; build(h);
        ready(h);
        const entity_id ht = mt(h, 4, 3);
        const auto ho = found(h, h.a, ht);
        const entity_id hc = ho.centre;
        market_component& hm = h.w.markets.at(market_for_tile(h.w, ht));
        hm.base_price[ri(resource_type::water)] = 3.0f;
        hm.base_price[ri(resource_type::food_rations)] = 5.0f;
        hm.price[ri(resource_type::water)] = 3.0f;
        hm.price[ri(resource_type::food_rations)] = 5.0f;
        int fed_months = 0;
        for (int q = 0; q < 9; ++q)
        {
            const bool feed = (q % 3) == 2;
            hm.inventory[ri(resource_type::water)]        = feed ? 100.0f : 0.5f;
            hm.inventory[ri(resource_type::food_rations)] = feed ? 100.0f : 0.5f;
            offworld_base_quarter_report hr;
            run_offworld_base_quarter(h.w, offworld_base_params{}, &hr);
            fed_months += hr.fed;
        }
        const int pop = h.w.population_centres.at(hc).population;
        check(fed_months == 3 && pop == 2, "L2b",
              fmt("unfed, unfed, fed x3: %d fed months, population %d of 4 (the carry outlives a fed month)",
                  fed_months, pop));
    }
}

void rows_determinism_and_save()
{
    std::printf("\nD determinism / S save\n");
    fixture x; build(x); programme(x);
    fixture y; build(y); programme(y);
    check(!x.w.offworld_bases.empty() && x.w.state_hash(0) == y.w.state_hash(0) && to_bytes(x.w) == to_bytes(y.w),
          "D1", fmt("two identical programmes: equal hash %016llx and stream",
                    static_cast<unsigned long long>(x.w.state_hash(0))));

    const std::string b = to_bytes(x.w);
    world w2;
    const bool ok = from_bytes(b, w2);
    bool same = ok && w2.offworld_bases.size() == x.w.offworld_bases.size();
    if (same)
        for (const auto& [cid, rec] : x.w.offworld_bases)
            same = same && w2.offworld_bases.count(cid) == 1 && w2.offworld_bases.at(cid).founded_tick == rec.founded_tick
                && w2.offworld_bases.at(cid).unfed_quarters == rec.unfed_quarters;
    check(same && w2.state_hash(0) == x.w.state_hash(0) && to_bytes(w2) == b
              && w2.provinces.provinces.size() == x.w.provinces.provinces.size(),
          "S1", fmt("round-trip: %zu base; equal hash; byte-identical; the spliced partition reloads",
                    x.w.offworld_bases.size()));

    const std::size_t sec = world_save_offworld_base_section_bytes(x.w);
    std::ostringstream o87(std::ios::binary);
    write_world_snapshot_pre_offworld_bases(x.w, o87);
    check(o87.str().size() + world_save_space_tail_bytes_after(k_world_save_version_research_books, x.w) /* the space merge: a v89 stream carries no space section */ + world_save_era_goods_bytes(x.w) /* BL-1891 (v113) */ == b.size() && sec == 8 + 16, "S1b", // BL-1642: v95's base record is 16 bytes // BL-1606 (v91) follows
          fmt("v89 (no space section) %zu, section %zu, today %zu", o87.str().size(), sec, b.size()));
    {
        fixture e; build(e);
        std::ostringstream oe(std::ios::binary);
        write_world_snapshot_pre_offworld_bases(e.w, oe);
        world we;
        check(from_bytes(oe.str(), we) && we.offworld_bases.empty()
                  && world_save_offworld_base_section_bytes(e.w) == 8, // the space merge: v89 drops every space section, so not the space world's hash
              "S1c", "a base-free world's v89 stream reads, with no base");
    }

    // Tampers. Section: u32 n, (centre, i32 founded, i32 unfed, i32 carry), u32 0 (colonists aboard: none from v122).
    const std::size_t s0 = b.size() - sec - (world_save_space_firsts_section_bytes(x.w) + world_save_transit_origin_section_bytes(x.w) + world_save_launch_boost_section_bytes(x.w) + world_save_province_names_section_bytes(x.w) /* BL-1708 (v98) */ + world_save_unit_stocks_section_bytes(x.w) /* BL-1678 (v100) */ + (world_save_army_group_section_bytes(x.w) + (world_save_class_sized_section_bytes(x.w) + world_save_sub_unit_section_bytes(x.w) /* BL-1749 (v103) */) /* BL-1748 (v102) */) /* BL-1737 (v101) */ + (world_save_build_queue_section_bytes(x.w) + world_save_space_books_section_bytes(x.w) /* BL-1802 (v107) */ + world_save_province_prospects_section_bytes(x.w) /* BL-1798 (v108) */ + world_save_design_labels_section_bytes(x.w) /* BL-1819 (v109) */ + (world_save_space_raises_section_bytes(x.w) + (world_save_migration_carry_section_bytes(x.w) + (world_save_carve_pricing_section_bytes(x.w) + (world_save_seats_section_bytes(x.w) + (world_save_rival_held_section_bytes(x.w) + world_save_qualification_score_section_bytes(x.w) /* BL-1885 (v121) */ + world_save_rockets_section_bytes(x.w) /* BL-1920 (v122) */) /* BL-1880 (v119) */) /* BL-1899 (v117) */) /* BL-1841 (v112) */) /* BL-1840 (v111) */) /* BL-1828 (v110) */) /* the build queue (v105) */); // BL-1606 (v91) follows
    const std::size_t base0 = s0 + 4;
    const std::size_t col0 = s0 + 4 + 16 + 4;
    const auto refused = [&](std::string bad) {
        world wb;
        wb.player_entity = 12345;
        return !from_bytes(bad, wb) && wb.player_entity == 12345;
    };
    const auto put_u32 = [](std::string& s, std::size_t at, uint32_t v) { std::memcpy(&s[at], &v, 4); };
    bool all = true;
    std::string why;
    const auto expect = [&](bool r, const char* what) { all = all && r; if (!r) { why += " "; why += what; } };
    { std::string bad = b; put_u32(bad, base0, 0x00FFFFFFu); expect(refused(bad), "ghost-centre"); }
    { std::string bad = b; put_u32(bad, base0, x.home_centre); expect(refused(bad), "home-centre"); }
    { std::string bad = b; put_u32(bad, base0 + 4, static_cast<uint32_t>(-1)); expect(refused(bad), "founded<0"); }
    { std::string bad = b; put_u32(bad, base0 + 8, static_cast<uint32_t>(-1)); expect(refused(bad), "unfed<0"); }
    { std::string bad = b; put_u32(bad, base0 + 12, 1000u); expect(refused(bad), "carry>=1000"); }
    { std::string bad = b; put_u32(bad, base0 + 12, static_cast<uint32_t>(-1)); expect(refused(bad), "carry<0"); }
    { std::string bad = b; put_u32(bad, col0 - 4, 1); expect(refused(bad), "colonists aboard (v122)"); }
    { std::string bad = b; put_u32(bad, s0, 5); expect(refused(bad), "count"); }
    expect(refused(b.substr(0, b.size() - 1)), "truncated");
    check(all, "S2", "tampered sections refused whole (ghost centre, a home-world centre, negative founded/unfed, "
                     "a colonist count, a bad count, truncation)"
                         + (why.empty() ? std::string() : " FAILED:" + why));
}

/// R1: the ordinary systems run on the base's body. A logistics hub on the base tile
/// (the nation's capital there: its source runs free and anchors the chain), then a
/// mine on base ground; four economy steps: the mine completes, staffs off the base's
/// people, draws the hub's points and extracts ore that clears at the moon market.
/// R1b: the same mine with no hub is dark (no Logistic Points), as at home.
void rows_economy()
{
    std::printf("\nR the economy step on base ground\n");
    const recipe_registry reg = make_reg();
    float out_with = 0.0f, out_without = 0.0f;
    bool  free_src = false, anchored = false, done = false;
    int   ceiling = -1;
    entity_id m = null_entity, ore_market = null_entity;
    for (const bool with_hub : {true, false})
    {
        fixture f; build(f);
        ready(f);
        const entity_id tile = mt(f, 4, 3);
        found(f, f.a, tile);
        entity_id hub = null_entity, mine = null_entity;
        construction_result rh = construction_result::placed;
        if (with_hub)
            rh = construct_nation(f.w, reg, f.a, tile, building_type::inland_logistics_hub, resource_type::iron_ore,
                                  no_recipe, hub);
        const construction_result rm = construct_nation(f.w, reg, f.a, mt(f, 5, 3), building_type::extraction_site,
                                                        resource_type::iron_ore, no_recipe, mine);
        if (rh != construction_result::placed || rm != construction_result::placed)
        {
            std::printf("    build refused: hub %d mine %d\n", static_cast<int>(rh), static_cast<int>(rm));
            continue;
        }
        float output = 0.0f;
        for (int q = 0; q < 4; ++q)
        {
            f.w.current_econ_tick = q + 1;
            const economy_report rep = run_economy_step(f.w, reg);
            for (const building_report& br : rep.buildings)
                if (br.building == mine)
                    output += br.output_quantity;
        }
        if (with_hub)
        {
            out_with = output;
            free_src = capital_free_source(f.w, hub);
            anchored = offworld_base_capital(f.w, f.a, f.moon) == tile;
            done = f.w.buildings.at(mine).ticks_remaining == 0;
            ceiling = province_building_ceiling(f.w, f.w.provinces.province_of(tile));
            m = market_for_tile(f.w, tile);
            ore_market = market_for_tile(f.w, mt(f, 5, 3));
        }
        else
            out_without = output;
    }
    check(done && out_with > 0.0f && free_src && anchored && m != null_entity && ore_market == m && ceiling > 2, "R1",
          fmt("a hub on the base (its free source: %d; the chain's anchor: %d), a mine beside it: completed and "
              "extracted %.2f ore over four steps, routed to the moon market; the fed base's province sustains %d",
              free_src ? 1 : 0, anchored ? 1 : 0, out_with, ceiling));
    check(out_without == 0.0f, "R1b",
          fmt("with no hub the same mine extracts %.2f: a base makes no points of its own, as no city does", out_without));
}

void rows_limit()
{
    // BL-1817 (BASE_LIMIT_BY_TECH; NATIONS.md § Off-world bases, Ben 2026-12-03): 2
    // bases in all, +1 per held node carrying the offworld_base_limit modifier.
    std::printf("\nK the base limit\n");
    const char* raising[] = {"ES-PR-IP-Q", "ES-NE-IC-M", "ES-ST-SF-B"};
    int raise_nodes[3];
    bool nodes_found = true;
    for (int i = 0; i < 3; ++i)
    {
        raise_nodes[i] = es_node_of(raising[i]);
        nodes_found = nodes_found && raise_nodes[i] >= 0
                   && early_space_node_scalar_at(raise_nodes[i], modifier_subject::offworld_base_limit,
                                                 effect_target{}, 2.0f) == 3.0f;
    }
    int carriers = 0; // every node carrying the modifier
    for (int n = 0; n < io::es::node_count; ++n)
        carriers += early_space_node_scalar_at(n, modifier_subject::offworld_base_limit, effect_target{}, 2.0f) != 2.0f ? 1 : 0;
    check(nodes_found && carriers == 3, "K0",
          fmt("the store's raising nodes: Refuelled Off-World, Transfer Network, Orbital Defence Battery each +1 "
              "(%d nodes carry the modifier)", carriers));

    fixture f; build(f);
    ready(f);
    auto& held = f.w.nation_tech[f.a].es_held;
    for (const int n : raise_nodes)
        if (n >= 0)
            held.reset(static_cast<std::size_t>(n)); // grant_far_space holds every mechanic node
    // Two bases of Alpha's, staged on moon tiles outside the target's province.
    const entity_id target = mt(f, 4, 3);
    const uint32_t target_pid = f.w.provinces.province_of(target);
    std::vector<entity_id> spare;
    for (int y = 0; y < GH && spare.size() < 3; ++y)
        for (int x = 0; x < GW - 1 && spare.size() < 3; ++x)
        {
            const entity_id t = mt(f, x, y);
            const uint32_t pid = f.w.provinces.province_of(t);
            bool fresh = pid != target_pid && !is_water(f.w.tiles.at(t).substrate);
            for (const entity_id s : spare)
                fresh = fresh && f.w.provinces.province_of(s) != pid;
            if (fresh)
                spare.push_back(t);
        }
    if (spare.size() < 3)
    {
        check(false, "K1", "the fixture's moon has three spare provinces");
        return;
    }
    const entity_id b1 = stage_base(f, f.a, spare[0]);
    stage_base(f, f.a, spare[1]);
    const int lim0 = offworld_base_limit(f.w, f.a);
    const std::string b0 = to_bytes(f.w);
    const std::uint64_t h0 = f.w.state_hash(0);
    const auto third = launch(f, f.a, f.pad, target);
    check(lim0 == 2 && offworld_base_count(f.w, f.a) == 2 && !offworld_base_under_limit(f.w, f.a)
              && third.base == offworld_base_result::rejected_base_limit && unchanged(f, b0, h0), "K1",
          fmt("no raising node: limit %d, %d held; the third Lander is refused (rejected_base_limit) and writes nothing",
              lim0, offworld_base_count(f.w, f.a)));
    check(offworld_base_limit(f.w, f.b) == 2 && offworld_base_count(f.w, f.b) == 0, "K2",
          "the limit is every nation's: Beta's is 2 too, with none held");

    held.set(static_cast<std::size_t>(raise_nodes[0]));
    const int lim1 = offworld_base_limit(f.w, f.a);
    const auto raised = launch(f, f.a, f.pad, target);
    if (!f.w.rocket_flights.empty())
        land(f.w, f.w.rocket_flights.begin()->first);
    check(lim1 == 3 && raised.result == space_command_result::applied && offworld_base_count(f.w, f.a) == 3, "K3",
          fmt("Refuelled Off-World held: limit %d, and the same Lander now lands a base (%d held)",
              lim1, offworld_base_count(f.w, f.a)));
    check(!offworld_base_under_limit(f.w, f.a), "K3b", "at 3 of 3 the limit binds again");

    held.set(static_cast<std::size_t>(raise_nodes[1]));
    held.set(static_cast<std::size_t>(raise_nodes[2]));
    check(offworld_base_limit(f.w, f.a) == 5, "K4",
          fmt("all three raising nodes held: limit %d (2 + 3)", offworld_base_limit(f.w, f.a)));

    held.reset(static_cast<std::size_t>(raise_nodes[1]));
    held.reset(static_cast<std::size_t>(raise_nodes[2]));
    f.w.population_centres.at(b1).razed = true;
    check(offworld_base_count(f.w, f.a) == 2 && offworld_base_under_limit(f.w, f.a), "K5",
          "a razed base frees its place: 2 held of 3");
}

void rows_guard()
{
    std::printf("\nG the empty-store guard\n");
    fixture f; build(f);
    const std::uint64_t h0 = f.w.state_hash(0);
    const std::string b0 = to_bytes(f.w);
    run_offworld_base_quarter(f.w, offworld_base_params{});
    check(f.w.offworld_bases.empty() && f.w.state_hash(0) == h0 && to_bytes(f.w) == b0,
          "G1", "no base: the quarter does nothing at all");
}

} // namespace

int main()
{
    std::printf("base_harness — BL-1601 (off-world bases), BL-1924 (the Lander mission)\n");
    rows_mission();
    rows_retired();
    rows_old_stream();
    rows_found();
    rows_life_support();
    rows_determinism_and_save();
    rows_guard();
    rows_limit();
    rows_economy();
    std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
