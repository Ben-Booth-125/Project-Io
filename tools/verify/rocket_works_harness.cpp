// ---------------------------------------------------------------------------
// rocket_works_harness — BL-1922: the Rocket Works, the pads' rocket store, the boost
// methods, a rocket per launch, the top-up, and what technology does to a rocket.
//
// docs/economy/TRADE.md § Trade between bodies: rockets; SPACE_ASSETS.md § Boost;
// PRODUCTION.md (Launchpad, Rocket Works). Runs on the SHIPPED recipes, prices and dials
// (scripts/*.lua), on a two-body world small enough to reason about.
//
//   W  the recipe: its group, its key, its price, locked without Rocketry
//   P  a pad fills to its store and stops; what it wants, draws and is billed; who does
//      not bid (no Rocketry, no money, unstaffed, the settle, over the ceiling)
//   M  each boost method's basket and rate, at the intake; a locked method, a foreign pad
//      and an index past the table refused; a pad whose nation lacks the key
//   L  every launch class and a unit's raise: refused whole without a rocket, and taking
//      exactly one with it
//   T  the top-up: break even exactly, never more, nothing once the pads are full, nothing
//      for a profit, an idle works or another recipe; every reader of a works' net
//   E  live months: the works runs, loses, is topped up, is never counted a loser; once
//      the pads are full it is a loser like any other
//   S  the rocket's stats move with held technology
//
// Build: bash tools/verify/build_lua_harness.sh rocket_works_harness   (run from the repo root)
// ---------------------------------------------------------------------------

#include "harness_params.hpp"
#include "scripting/lua_state.hpp"
#include "space_fixture.hpp"
#include "world/budget_system.hpp"
#include "world/building_profit.hpp"
#include "world/campaign_settle.hpp"
#include "world/construction.hpp"
#include "world/early_space_tree_data.hpp"
#include "world/economy_system.hpp"
#include "world/hex_neighbors.hpp"
#include "world/market_clearing.hpp"
#include "world/nation_step.hpp"
#include "world/nation_tech.hpp"
#include "world/province.hpp"
#include "world/recipe_registry.hpp"
#include "world/rocket_trade.hpp"
#include "world/site_quote.hpp"
#include "world/space_assets.hpp"
#include "world/space_command.hpp"
#include "world/space_units.hpp"
#include "world/stations.hpp"
#include "world/world.hpp"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {

int g_pass = 0, g_fail = 0;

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

using rt = resource_type;
constexpr std::size_t ix(rt r) { return static_cast<std::size_t>(r); }
constexpr std::size_t RO = ix(rt::rockets), SC = ix(rt::spacecraft_components), PR = ix(rt::propellant);

bool near(float a, float b, float tol = 1.0e-3f) { return std::fabs(a - b) <= tol * std::max(1.0f, std::fabs(b)); }

constexpr int GW = 8, GH = 4;

struct fixture
{
    world     w;
    entity_id star = null_entity, home = null_entity, moon = null_entity;
    entity_id a = null_entity, b = null_entity; ///< a holds the keys; b holds none and is seated.
    entity_id tiles[GW * GH] = {};
    entity_id moon_tile = null_entity;
    entity_id market = null_entity;
    entity_id pad = null_entity, pad_b = null_entity;
    entity_id works = null_entity;
    entity_id t(int x, int y) const { return tiles[y * GW + x]; }
};

entity_id add_body(world& w, const char* name, body_type ty, entity_id parent, float au, float mass, int gw, int gh,
                   atmosphere_class atm)
{
    const entity_id id = w.create_entity();
    body_component bc;
    bc.name = name;
    bc.type = ty;
    bc.parent = parent;
    bc.orbital_radius_au = au;
    bc.mass_earths = mass;
    bc.grid_width = gw;
    bc.grid_height = gh;
    bc.atmosphere = atm;
    bc.survey.phase = survey_phase::surveyed;
    w.bodies.emplace(id, bc);
    return id;
}

entity_id grid_tile(world& w, entity_id body, int x, int y)
{
    const entity_id id = space_fixture::add_tile(w, body);
    tile_component& t = w.tiles.at(id);
    t.grid_x = x;
    t.grid_y = y;
    t.substrate = terrain_substrate::sedimentary;
    t.landform = terrain_landform::plains;
    t.habitability = 1.0f;
    t.road_edges = road_edges_on_every_side(1);
    return id;
}

entity_id add_building(world& w, entity_id nation, entity_id tile, building_type ty, float staff)
{
    const entity_id id = w.create_entity();
    building_component b{};
    b.tile = tile;
    b.type = ty;
    b.workforce_assigned = staff;
    b.ticks_remaining = 0;
    w.buildings.emplace(id, b);
    w.nations.at(nation).state_assets.push_back(id);
    return id;
}

int es_index(const char* id)
{
    for (int i = 0; i < io::es::node_count; ++i)
        if (std::strcmp(io::es::nodes[static_cast<std::size_t>(i)].id, id) == 0)
            return i;
    return -1;
}

void grant_far(world& w, entity_id n)
{
    for (const io::es::effect& e : io::es::effects)
        if (e.kind == io::es::effect_kind::mechanic)
            w.nation_tech[n].es_held.set(static_cast<std::size_t>(e.node));
}

void drop_far(world& w, entity_id n, std::string_view key)
{
    for (const io::es::effect& e : io::es::effects)
        if (e.kind == io::es::effect_kind::mechanic && key == e.target)
            w.nation_tech[n].es_held.reset(static_cast<std::size_t>(e.node));
}

/// Nation a with every near-space node, a centre, a market with every good, one staffed pad
/// holding boost and no rocket, and a Rocket Works; nation b (seated) with a pad and no key.
void build(fixture& f, const recipe_registry& reg, const std::array<float, resource_count>& base)
{
    world& w = f.w;
    f.star = add_body(w, "Star", body_type::star, null_entity, 0.0f, 1.0f, 0, 0, atmosphere_class::none);
    f.home = add_body(w, "Home", body_type::planet, null_entity, 1.0f, 1.0f, GW, GH, atmosphere_class::moderate);
    f.moon = add_body(w, "Moon", body_type::moon, f.home, 0.0026f, 0.0123f, 0, 0, atmosphere_class::none);
    w.star_body = f.star;
    w.home_body = f.home;
    for (entity_id* n : {&f.a, &f.b})
    {
        *n = w.create_entity();
        nation_component nc;
        nc.name = n == &f.a ? "Alpha" : "Seat";
        nc.treasury = 5.0e7f;
        nc.astronauts = 60;
        nc.qualification = 1.0f; // the works' qualified share is not this harness's subject
        w.nations.emplace(*n, nc);
    }
    w.player_entity = f.b;
    for (int y = 0; y < GH; ++y)
        for (int x = 0; x < GW; ++x)
        {
            const entity_id t = grid_tile(w, f.home, x, y);
            f.tiles[y * GW + x] = t;
            const entity_id n = y < 3 ? f.a : f.b;
            w.set_tile_nation(t, n);
            w.nations.at(n).tiles.push_back(t);
        }
    f.moon_tile = space_fixture::add_tile(w, f.moon);
    w.nations.at(f.a).capital_tile = f.t(1, 1);
    w.nations.at(f.b).capital_tile = f.t(1, 3);
    const entity_id c = w.create_entity();
    population_centre_component pc;
    pc.scale = 4;
    pc.population = 2000;
    w.population_centres[c] = pc;
    w.population_centre_tile[c] = f.t(3, 1); // the works' own province staffs it
    f.market = w.create_entity();
    market_component m{};
    m.body = f.home;
    m.centre_tile = f.t(1, 1);
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        m.base_price[r] = m.price[r] = base[r] > 0.0f ? base[r] : 1.0f;
        m.inventory[r] = 50000.0f;
    }
    w.markets.emplace(f.market, m);
    space_fixture::hold_every_node(w, f.a);
    f.pad = space_fixture::add_pad(w, f.a, f.t(2, 1), 1.0f, reg.space_assets().boost_cap);
    f.pad_b = space_fixture::add_pad(w, f.b, f.t(2, 3), 1.0f, reg.space_assets().boost_cap);
    w.buildings.at(f.pad).rockets = w.buildings.at(f.pad_b).rockets = 0.0f;
    f.works = add_building(w, f.a, f.t(3, 1), building_type::processing_facility, 0.55f);
    w.buildings.at(f.works).recipe = reg.recipe_id("rockets");
    add_building(w, f.a, f.t(1, 0), building_type::inland_logistics_hub, 0.5f);
    build_province_partition(w, 0x1922u);
    seed_province_holders(w);
    w.current_econ_tick = k_campaign_settle_ticks;
}

using rows = std::map<std::pair<entity_id, entity_id>, std::array<float, resource_count>>;
float row_of(const rows& m, entity_id n, entity_id mid, std::size_t r)
{
    const auto it = m.find({n, mid});
    return it == m.end() ? 0.0f : it->second[r];
}

/// A hand-made month: the works made @p out rockets.
economy_report month(const fixture& f, float out, std::uint16_t recipe)
{
    economy_report rep;
    building_report br;
    br.building = f.works;
    br.corp = f.a;
    br.body = f.home;
    br.type = building_type::processing_facility;
    br.recipe = recipe;
    br.active = out > 0.0f;
    br.idle = !br.active;
    br.output_quantity = out;
    rep.buildings.push_back(br);
    rep.budgets[f.a] = corp_budget{};
    return rep;
}

/// What a refused launch must not move.
struct purse { float treasury, boost, rockets; std::size_t assets, stations, units, raises; int32_t crew; };
purse take(const fixture& f)
{
    const building_component& b = f.w.buildings.at(f.pad);
    const nation_component& n = f.w.nations.at(f.a);
    return {n.treasury, b.boost, b.rockets, f.w.space_assets.size(), f.w.stations.size(), f.w.space_units.size(),
            f.w.space_raises.size(), n.astronauts};
}
bool same(const purse& x, const purse& y)
{
    return x.treasury == y.treasury && x.boost == y.boost && x.rockets == y.rockets && x.assets == y.assets
        && x.stations == y.stations && x.units == y.units && x.raises == y.raises && x.crew == y.crew;
}

space_design frigate()
{
    space_design d;
    d.fill(k_no_space_item);
    const auto& cat = space_item_catalogue();
    for (const char* id : {"drive.nuclear_thermal", "tanks.extended", "armament.kinetic", "armour.whipple"})
        for (std::size_t i = 0; i < cat.size(); ++i)
            if (std::strcmp(cat[i].id, id) == 0)
                d[static_cast<std::size_t>(cat[i].slot)] = static_cast<uint8_t>(i);
    return d;
}

} // namespace

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::printf("rocket_works_harness — BL-1922\n");
    lua_state lua;
    lua.load("scripts/recipes.lua");
    lua.load("scripts/economy.lua");
    lua.load("scripts/world_gen.lua");
    recipe_registry reg;
    reg.load_from_lua(lua);
    reg.set_era(era_band::industrial);
    world_gen_config gen;
    gen.load_from_lua(lua);
    const std::array<float, resource_count>& base = gen.kepler_base_price;
    const rocket_params&      rp = reg.rockets();
    const space_asset_params& sp = reg.space_assets();
    const float               rm = reg.price_band().reservation_mult;
    const std::uint16_t       rid = reg.recipe_id("rockets");
    const recipe*             rc = reg.get_recipe(rid);

    // ---- W the recipe -------------------------------------------------------
    std::printf("--- W the Rocket Works ---\n");
    check(rc != nullptr, "W1", "scripts/recipes.lua authors the rockets recipe");
    if (rc == nullptr)
        return 1;
    {
        float out = 0.0f;
        for (const float o : rc->outputs)
            out += o;
        check(rc->group == "Rocket Works" && rc->mechanic == space_keys::dispatch && rc->outputs[RO] > 0.0f
                  && out == rc->outputs[RO] && rc->inputs[SC] > 0.0f && rc->inputs[ix(rt::alloys)] > 0.0f
                  && rc->inputs[ix(rt::machinery)] > 0.0f && rc->inputs[ix(rt::computers)] > 0.0f,
              "W2", "group Rocket Works, Rocketry's key, rockets alone out of components, alloys, machinery and computers");
        check(base[RO] >= 1500.0f && base[RO] <= 2500.0f, "W3", fmt("a rocket's base price %.0f is 1,500 to 2,500", base[RO]));
        fixture f;
        build(f, reg, base);
        entity_id mine = null_entity, theirs = null_entity;
        const construction_result ok = construct_nation(f.w, reg, f.a, f.t(5, 1), building_type::processing_facility,
                                                        rt::rockets, rid, mine);
        const construction_result no = construct_nation(f.w, reg, f.b, f.t(5, 3), building_type::processing_facility,
                                                        rt::rockets, rid, theirs);
        check(ok == construction_result::placed && mine != null_entity && no != construction_result::placed
                  && theirs == null_entity && recipe_mechanic_held_at_tile(f.w, *rc, f.t(5, 1))
                  && !recipe_mechanic_held_at_tile(f.w, *rc, f.t(5, 3)),
              "W4", fmt("the build door: open to the nation holding Rocketry (%d), refused the one without (%d)",
                        static_cast<int>(ok), static_cast<int>(no)));
    }

    // ---- P the pads' store --------------------------------------------------
    std::printf("--- P a pad stores and bids ---\n");
    {
        fixture f;
        build(f, reg, base);
        world& w = f.w;
        building_component& pad = w.buildings.at(f.pad);
        market_component& mkt = w.markets.at(f.market);
        pad.rockets = 1.5f;
        mkt.inventory[RO] = 100.0f;
        economy_report rep;
        run_pad_intake(w, sp, rm, rep, rp);
        const float want = rp.pad_storage - 1.5f;
        check(row_of(rep.wants, f.a, f.market, RO) == want && row_of(rep.purchases, f.a, f.market, RO) == want
                  && pad.rockets == rp.pad_storage && near(100.0f - mkt.inventory[RO], want),
              "P1", fmt("a pad holding 1.5 wants, draws and is billed %.1f, and holds %.1f", want, pad.rockets));
        economy_report full;
        const float shelf1 = mkt.inventory[RO];
        run_pad_intake(w, sp, rm, full, rp);
        check(full.wants.empty() && full.purchases.empty() && pad.rockets == rp.pad_storage && mkt.inventory[RO] == shelf1,
              "P2", "a full pad wants nothing and draws nothing");

        pad.rockets = 0.0f;
        mkt.inventory[RO] = 0.7f;
        economy_report sh;
        run_pad_intake(w, sp, rm, sh, rp);
        check(near(pad.rockets, 0.7f) && row_of(sh.wants, f.a, f.market, RO) == rp.pad_storage
                  && mkt.inventory[RO] >= 0.0f && near(row_of(sh.purchases, f.a, f.market, RO), 0.7f),
              "P3", fmt("a shelf of 0.7 gives 0.7 (a part rocket); the whole %.0f stays wanted", rp.pad_storage));
        mkt.inventory[RO] = 100.0f;

        pad.rockets = 0.0f;
        const float price = posted_price(mkt, RO);
        w.nations.at(f.a).treasury = 1.5f * price;
        economy_report part;
        run_pad_intake(w, sp, rm, part, rp);
        check(near(pad.rockets, 1.5f) && near(row_of(part.wants, f.a, f.market, RO), 1.5f)
                  && row_of(part.purchases, f.a, f.market, RO) * price <= w.nations.at(f.a).treasury * 1.0001f,
              "P4", fmt("a treasury of 1.5 rockets bids for and buys %.2f, never more than it can pay", pad.rockets));

        pad.rockets = 0.0f;
        w.nations.at(f.a).treasury = 0.0f;
        economy_report poor;
        run_pad_intake(w, sp, rm, poor, rp);
        check(row_of(poor.wants, f.a, f.market, RO) == 0.0f && row_of(poor.hauler_wants, f.a, f.market, RO) == 0.0f
                  && row_of(poor.purchases, f.a, f.market, RO) == 0.0f && pad.rockets == 0.0f,
              "P5", "a nation with no money does not bid");

        // What this month's other buying already took is not spent twice.
        w.nations.at(f.a).treasury = 1.0e6f;
        economy_report busy;
        busy.purchases[{f.a, f.market}][SC] = (1.0e6f - 2.0f * price) / posted_price(mkt, SC);
        run_pad_intake(w, sp, rm, busy, rp);
        check(near(pad.rockets, 2.0f, 0.01f), "P6",
              fmt("with all but two rockets' credits already spent this month it buys %.2f", pad.rockets));

        check(w.buildings.at(f.pad_b).rockets == 0.0f && row_of(rep.wants, f.b, f.market, RO) == 0.0f, "P7",
              "a nation without Rocketry never bids");

        const auto quiet = [&](const char* what, const std::function<void(fixture&)>& change) {
            fixture g;
            build(g, reg, base);
            change(g);
            economy_report r;
            run_pad_intake(g.w, sp, 2.0f, r, rp); // a fair-price ceiling of twice base (the shipped one is off)
            check(row_of(r.wants, g.a, g.market, RO) == 0.0f && row_of(r.purchases, g.a, g.market, RO) == 0.0f
                      && g.w.buildings.at(g.pad).rockets == 0.0f,
                  "P8", std::string("no bid and no draw: ") + what);
        };
        quiet("an unstaffed pad", [](fixture& g) { g.w.buildings.at(g.pad).workforce_assigned = 0.0f; });
        quiet("a pad still building", [](fixture& g) { g.w.buildings.at(g.pad).ticks_remaining = 2; });
        quiet("before the research age", [](fixture& g) { g.w.current_econ_tick = k_campaign_settle_ticks - 1; });
        quiet("a price over the fair-price ceiling",
              [&](fixture& g) { g.w.markets.at(g.market).price[RO] = 2.5f * base[RO]; });
        // Boost and rockets are two stores: a bare propellant shelf does not stop the rockets.
        fixture h;
        build(h, reg, base);
        h.w.buildings.at(h.pad).boost = 0.0f;
        h.w.markets.at(h.market).inventory[PR] = 0.0f;
        economy_report r;
        run_pad_intake(h.w, sp, rm, r, rp);
        check(h.w.buildings.at(h.pad).boost == 0.0f && h.w.buildings.at(h.pad).rockets == rp.pad_storage, "P9",
              "a pad that can bank no boost still fills with rockets");
    }

    // ---- M boost methods ----------------------------------------------------
    std::printf("--- M boost methods ---\n");
    {
        struct expect { float comp, prop, per_day; const char* key; };
        const expect want[] = {{sp.boost_components_share, 1.0f - sp.boost_components_share, 2.5f, ""},
                               {0.25f, 0.75f, 3.0f, "space_boost_dense"},
                               {0.0f, 1.25f, 2.5f, "space_boost_propellant_only"},
                               {0.10f, 0.70f, 4.0f, "space_boost_reusable"}};
        check(std::size(want) == k_boost_method_count, "M0", fmt("%d methods", static_cast<int>(k_boost_method_count)));
        const float cost0 = want[0].comp * base[SC] + want[0].prop * base[PR];
        for (uint8_t m = 0; m < k_boost_method_count; ++m)
        {
            fixture f;
            build(f, reg, base);
            grant_far(f.w, f.a);
            const bool set = set_pad_boost_method(f.w, f.a, f.pad, m);
            building_component& pad = f.w.buildings.at(f.pad);
            pad.boost = 0.0f;
            pad.rockets = rp.pad_storage;
            economy_report r;
            run_pad_intake(f.w, sp, rm, r, rp);
            const float boost = want[m].per_day * static_cast<float>(k_econ_tick_days);
            const float cost  = want[m].comp * base[SC] + want[m].prop * base[PR];
            check(set && near(pad.boost, boost) && near(row_of(r.purchases, f.a, f.market, SC), boost * want[m].comp)
                      && near(row_of(r.purchases, f.a, f.market, PR), boost * want[m].prop)
                      && near(row_of(r.wants, f.a, f.market, PR), boost * want[m].prop)
                      && boost_method_at(sp, m).mechanic == want[m].key && (m == 0 || cost < cost0),
                  "M1", fmt("method %d (%s): a month banks %.0f boost from %.1f components + %.1f propellant, %.1f credits a boost",
                            m, std::string(boost_method_at(sp, m).name).c_str(), pad.boost,
                            row_of(r.purchases, f.a, f.market, SC), row_of(r.purchases, f.a, f.market, PR), cost));
        }
        fixture f;
        build(f, reg, base);
        const auto order = [&](entity_id nation, entity_id pad, uint32_t target) {
            space_command c;
            c.nation = nation;
            c.verb = static_cast<uint8_t>(space_verb::set_boost_method);
            c.subject = pad;
            c.target = target;
            return apply_space_command(f.w, reg, c).result;
        };
        const auto method = [&] { return static_cast<int>(f.w.buildings.at(f.pad).boost_method); };
        for (uint32_t m = 1; m < k_boost_method_count; ++m)
        {
            const bool held_back = order(f.a, f.pad, m) == space_command_result::rejected_refused && method() == 0;
            grant_far(f.w, f.a);
            drop_far(f.w, f.a, boost_method_at(sp, static_cast<uint8_t>(m)).mechanic);
            const bool others = order(f.a, f.pad, m) == space_command_result::rejected_refused && method() == 0;
            grant_far(f.w, f.a);
            const bool opened = order(f.a, f.pad, m) == space_command_result::applied && method() == static_cast<int>(m);
            const bool back = order(f.a, f.pad, 0) == space_command_result::applied && method() == 0;
            f.w.nation_tech[f.a].es_held.reset();
            check(held_back && others && opened && back, "M2",
                  fmt("the order for method %u: refused without its own key, taken with it, and back to 0", m));
        }
        grant_far(f.w, f.a);
        check(order(f.a, f.pad, k_boost_method_count) == space_command_result::rejected_invalid
                  && order(f.a, f.pad, 256u) == space_command_result::rejected_invalid && method() == 0,
              "M3", "an index past the table is invalid (256 too, which a narrowing cast would read as 0)");
        check(!set_pad_boost_method(f.w, f.a, f.pad_b, 1) && !set_pad_boost_method(f.w, f.a, f.works, 1)
                  && order(f.a, f.pad_b, 1) != space_command_result::applied && f.w.buildings.at(f.pad_b).boost_method == 0
                  && order(f.a, f.works, 1) != space_command_result::applied
                  && f.w.buildings.at(f.works).boost_method == 0,
              "M4", "another nation's pad, and a building that is no pad, are refused");
        order(f.a, f.pad, 3);
        f.w.nation_tech[f.a].es_held.reset();
        f.w.buildings.at(f.pad).boost = 0.0f;
        economy_report r;
        run_pad_intake(f.w, sp, rm, r, rp);
        check(method() == 3 && pad_boost_method(f.w, f.a, f.w.buildings.at(f.pad)) == 0
                  && near(f.w.buildings.at(f.pad).boost, 2.5f * k_econ_tick_days),
              "M5", "a pad set to a method its holder has no key for runs method 0");
    }

    // ---- L a rocket per launch ----------------------------------------------
    std::printf("--- L every launch uses one rocket up ---\n");
    {
        const station_params&   stp = reg.stations();
        const space_unit_params up{};
        // Each tries its launch; true when it went. @p no_rocket: refused for want of a rocket.
        using launch = std::function<bool(fixture&, bool& no_rocket)>;
        const auto asset = [&](space_asset_class c, bool to_moon, orbital_node_kind k, space_satellite_role role) -> launch {
            return [&sp, c, to_moon, k, role](fixture& f, bool& no_rocket) {
                const orbital_node n{to_moon ? f.moon : f.home, k};
                const space_launch_quote q = launch_space_asset(f.w, sp, f.a, c, n, role);
                no_rocket = q.result == space_launch_result::rejected_no_rocket && !q.rocket_ready;
                return q.result == space_launch_result::launched && q.rocket_ready;
            };
        };
        const auto station = [](const station_op& o, bool& no_rocket) {
            no_rocket = o.result == station_result::rejected_launch && o.launch == space_launch_result::rejected_no_rocket;
            return o.result == station_result::ok;
        };
        const auto unit = [](const space_unit_op& o, bool& no_rocket) {
            no_rocket = o.result == space_unit_result::rejected_no_rocket;
            return o.result == space_unit_result::ok;
        };
        const std::vector<std::pair<std::string, launch>> classes = {
            {"satellite", asset(space_asset_class::satellite, false, orbital_node_kind::low_orbit, space_satellite_role::comms)},
            {"rover", asset(space_asset_class::rover, true, orbital_node_kind::surface, space_satellite_role::none)},
            {"crewed mission", asset(space_asset_class::crewed_mission, false, orbital_node_kind::low_orbit, space_satellite_role::none)},
            {"station core", [&](fixture& f, bool& n) {
                 return station(found_station(f.w, sp, stp, f.a, {f.home, orbital_node_kind::high_orbit}), n); }},
            {"station module", [&](fixture& f, bool& n) {
                 if (f.w.stations.empty())
                     return false;
                 return station(fit_station_module(f.w, sp, stp, f.a, f.w.stations.begin()->first, 0, station_module_kind::power), n); }},
            {"unit raised at a pad", [&](fixture& f, bool& n) {
                 return unit(raise_space_unit_at_pad(f.w, up, f.a, space_hull::frigate, f.home), n); }},
            {"unit ordered at a pad", [&](fixture& f, bool& n) {
                 return unit(order_space_raise_at_pad(f.w, up, f.a, space_hull::frigate, f.home), n); }},
        };
        for (const auto& [name, go] : classes)
        {
            fixture f;
            build(f, reg, base);
            grant_far(f.w, f.a);
            building_component& pad = f.w.buildings.at(f.pad);
            pad.boost = space_fixture::k_pad_boost;
            (void)set_space_unit_design(f.w, f.a, space_hull::frigate, frigate());
            if (name == "station module")
            {
                pad.rockets = 1.0f;
                (void)found_station(f.w, sp, stp, f.a, {f.home, orbital_node_kind::high_orbit});
            }
            pad.rockets = 0.99f;
            const purse p0 = take(f);
            bool no_rocket = false, ignore = false;
            const bool went0 = go(f, no_rocket);
            const bool whole = !went0 && no_rocket && same(p0, take(f));
            pad.rockets = 2.25f;
            const bool went = go(f, ignore);
            check(whole && went && pad.rockets == 1.25f && pad.boost < p0.boost, "L1",
                  fmt("%s: refused whole at 0.99 rockets (for the rocket %d); at 2.25 it goes (%d) and leaves %.2f",
                      name.c_str(), no_rocket ? 1 : 0, went ? 1 : 0, pad.rockets));
        }
    }

    // ---- T the top-up -------------------------------------------------------
    std::printf("--- T the top-up ---\n");
    {
        fixture f;
        build(f, reg, base);
        world& w = f.w;
        building_component& pad = w.buildings.at(f.pad);
        w.markets.at(f.market).price[RO] = 0.4f * base[RO]; // a works at this price loses
        const auto untopped = [](const building_profit& b) { return b.net() - b.topup; };

        economy_report rep = month(f, 0.5f, rid);
        const building_profit fast = estimate_building_profit(w, reg, rep, f.works);
        const building_profit read = estimate_building_reading(w, reg, rep, f.works);
        check(untopped(fast) < -1.0f && std::fabs(fast.net()) < 0.01f && near(fast.topup, -untopped(fast))
                  && untopped(read) < untopped(fast) && std::fabs(read.net()) < 0.01f,
              "T1", fmt("a works losing %.1f (%.1f with its maintenance goods) is topped up to a net of %.3f",
                        -untopped(fast), -untopped(read), read.net()));

        const std::uint64_t h0 = w.state_hash(0);
        book_rocket_topups(w, reg, rep);
        const float booked = rep.rocket_topups.count(f.works) ? rep.rocket_topups.at(f.works) : 0.0f;
        check(booked > 1.0f && near(booked, read.topup) && rep.budgets.at(f.a).rocket_topup == booked
                  && rep.budgets.at(f.a).net() == 0.0f && w.state_hash(0) == h0,
              "T2", fmt("the month books %.1f to the works and the same to its nation; no credit moves", booked));
        pad.rockets = rp.pad_storage; // the pads fill after the booking
        check(std::fabs(estimate_building_reading(w, reg, rep, f.works).net()) < 0.01f, "T3",
              "the booked month reads the same after the pads fill");
        economy_report next = month(f, 0.5f, rid);
        check(estimate_building_profit(w, reg, next, f.works).topup == 0.0f, "T4", "pads full: the live reading is the loss");
        book_rocket_topups(w, reg, next);
        check(next.rocket_topups.empty() && next.budgets.at(f.a).rocket_topup == 0.0f
                  && estimate_building_reading(w, reg, next, f.works).net() < -1.0f,
              "T4b", "with every pad full the nation pays nothing and the loss stands");
        pad.rockets = rp.pad_storage - 0.01f;
        check(std::fabs(estimate_building_profit(w, reg, month(f, 0.5f, rid), f.works).net()) < 0.01f, "T5",
              "a hundredth of a rocket of room is room");
        pad.rockets = 0.0f;

        w.markets.at(f.market).price[RO] = 2.0f * base[RO];
        const building_profit rich = estimate_building_profit(w, reg, month(f, 0.5f, rid), f.works);
        check(rich.net() > 1.0f && rich.topup == 0.0f, "T6", fmt("a works earning %.1f gets nothing", rich.net()));
        w.markets.at(f.market).price[RO] = 0.4f * base[RO];
        check(estimate_building_reading(w, reg, month(f, 0.0f, rid), f.works).topup == 0.0f, "T7",
              "a works that made nothing gets nothing");
        check(rocket_works_topup(w, rp, f.a, f.home, reg.get_recipe(reg.recipe_id("spacecraft_components")), -50.0f, true) == 0.0f
                  && rocket_works_topup(w, rp, f.b, f.home, rc, -50.0f, true) == 0.0f
                  && rocket_works_topup(w, rp, f.a, f.home, rc, -50.0f, true) == 50.0f
                  && rocket_works_topup(w, rp, f.a, f.star, rc, -50.0f, true) == 0.0f,
              "T8", "another recipe, and a nation without Rocketry, get nothing; a loss of 50 is paid 50");

        // The forecasts, beside a world whose only difference is full pads.
        fixture g;
        build(g, reg, base);
        g.w.markets.at(g.market).price[RO] = 0.4f * base[RO];
        g.w.buildings.at(g.pad).rockets = rp.pad_storage;
        const auto forecast = [&](fixture& x) {
            return estimate_prospective_profit(x.w, reg, x.t(5, 1), building_type::processing_facility, rt::rockets, rid);
        };
        const building_profit fa = forecast(f), fg = forecast(g);
        check(std::fabs(fa.net()) < 0.01f && fa.topup > 1.0f && fg.net() < -1.0f && fg.topup == 0.0f, "T9",
              fmt("the build forecast reads break even (%.3f) with room and %.1f with none", fa.net(), fg.net()));
        const auto quote = [&](fixture& x) {
            // The grid's power, so the quote is not starved by it: the fixture's plants are not the subject.
            site_quote_context cx = make_site_quote_context(x.w, reg, nullptr);
            for (auto& [grid, held] : cx.power_held)
                held = 1.0e6f;
            return quote_site(x.w, reg, cx, x.t(5, 1), building_type::processing_facility, rt::rockets, rid, 1.0f);
        };
        const site_quote qa = quote(f), qg = quote(g);
        check(!qa.starved && !qg.starved && std::fabs(qa.profit.net()) < 0.01f && qa.profit.topup > 1.0f
                  && qg.profit.net() < -1.0f && qg.profit.topup == 0.0f,
              "T10", fmt("the site quote reads %.3f with room, %.1f with none (starved %d of %d)", qa.profit.net(),
                         qg.profit.net(), qa.starved ? 1 : 0, static_cast<int>(qa.short_of)));

        const auto dial = [&](fixture& x) {
            market_component& m = x.w.markets.at(x.market);
            m.supply[RO] = 20.0f; // glutted: the forecast price is the floor
            m.demand[RO] = 0.0f;
            return solve_workforce_target(x.w, reg, x.w.buildings.at(x.works), 1.0f);
        };
        const int da = dial(f), dg = dial(g);
        check(da == workforce_target_max && dg == 0, "T11",
              fmt("the workforce dial staffs a topped-up works %d%%, and one with full pads %d%%", da, dg));
    }

    // ---- E live months ------------------------------------------------------
    std::printf("--- E live months ---\n");
    {
        fixture f;
        build(f, reg, base);
        world& w = f.w;
        const auto step = [&](int t, float pad_rockets) {
            w.current_econ_tick = k_campaign_settle_ticks + t;
            w.current_day_tick = (k_campaign_settle_ticks + t) * k_econ_tick_days;
            w.buildings.at(f.pad).rockets = pad_rockets;
            w.buildings.at(f.works).workforce_target = workforce_target_max; // the dial is T11's subject
            market_component& m = w.markets.at(f.market);
            m.inventory.fill(50000.0f);
            m.inventory[RO] = 0.0f; // nothing to buy: the pad's room is what this row sets
            m.price = m.base_price;
            m.price[RO] = 0.4f * base[RO];
            economy_report rep = run_economy_step(w, reg);
            const auto flows = clear_markets(w, reg, rep);
            w.markets.at(f.market).price[RO] = 0.4f * base[RO];
            apply_budget(w, reg, flows, rep.workforce_contention, &rep.budgets, &rep.buildings, &rep.building_labour);
            run_nation_step(w, reg, rep, w.current_econ_tick);
            return rep;
        };
        const auto out_of = [&](const economy_report& rep) {
            for (const building_report& b : rep.buildings)
                if (b.building == f.works)
                    return b.output_quantity;
            return -1.0f;
        };
        bool topped = true, ran = true;
        float made = 0.0f, paid = 0.0f;
        int streak = 0;
        for (int t = 1; t <= 4; ++t)
        {
            const economy_report rep = step(t, 0.0f);
            const building_profit p = estimate_building_reading(w, reg, rep, f.works);
            made = out_of(rep);
            paid = p.topup;
            streak = std::max(streak, static_cast<int>(w.buildings.at(f.works).loss_streak));
            ran = ran && made > 0.0f;
            topped = topped && p.topup > 0.0f && std::fabs(p.net()) < 0.01f
                  && rep.budgets.at(f.a).rocket_topup == p.topup;
        }
        check(ran && topped && streak == 0, "E1",
              fmt("four losing months with room: it ran (%.3f rockets), was paid %.1f, read zero, and counted %d months of loss",
                  made, paid, streak));
        bool bare = true;
        for (int t = 5; t <= 7; ++t)
        {
            const economy_report rep = step(t, rp.pad_storage);
            bare = bare && out_of(rep) > 0.0f && rep.rocket_topups.empty() && rep.budgets.at(f.a).rocket_topup == 0.0f
                && estimate_building_reading(w, reg, rep, f.works).net() < -1.0f;
        }
        check(bare && w.buildings.at(f.works).loss_streak == 3, "E2",
              fmt("three more with the pads full: no top-up, and %d months of loss counted",
                  static_cast<int>(w.buildings.at(f.works).loss_streak)));
    }

    // ---- S technology -------------------------------------------------------
    std::printf("--- S what technology does to a rocket ---\n");
    {
        fixture f;
        build(f, reg, base);
        world& w = f.w;
        const rocket_stats s0 = rocket_stats_of(w, f.a, rp);
        check(s0.payload == rp.payload && s0.range_dv == rp.range_dv && s0.wear == rp.wear
                  && s0.boost_per_dv_weight == rp.boost_per_dv_weight,
              "S1", fmt("no far node held: payload %.0f, range %.0f, wear %.2f", s0.payload, s0.range_dv, s0.wear));
        struct row { const char* id; float payload, range, wear, boost; };
        const row table[] = {
            {"ES-NE-IC-T1", 1, 1, 1, 0.99f}, {"ES-NE-IC-T2", 1, 1, 1, 0.99f}, {"ES-NE-IC-T3", 1, 1, 1, 0.99f},
            {"ES-NE-IC-T4", 1, 1, 1, 0.99f}, {"ES-NE-IC-T5", 1, 1, 1, 0.99f}, {"ES-NE-IC-T6", 1, 1, 1, 0.99f},
            {"ES-NE-IC-A1", 1, 1.05f, 1, 1}, {"ES-NE-IC-A2", 1, 1.05f, 1, 1}, {"ES-NE-IC-A", 1.5f, 1, 1, 1},
            {"ES-NE-IC-B1", 1, 1.1f, 1, 1},  {"ES-NE-IC-B2", 1, 1, 0.8f, 1},  {"ES-NE-IC-B", 1, 1, 0.5f, 1},
            {"ES-NE-IC-C1", 1, 1, 1, 0.95f}, {"ES-NE-IC-C2", 1, 1.1f, 1, 1},  {"ES-NE-IC-M", 1, 1, 1, 0.97f},
            {"ES-NE-IC-Q", 1, 1, 1, 0.95f},
        };
        row all{"", 1, 1, 1, 1};
        std::string bad;
        // A ratio, so a wear or a boost (well under 1) is held to the same tolerance.
        const auto at = [](float got, float start, float mult) { return near(got / start, mult, 1.0e-4f); };
        for (const row& r : table)
        {
            const int i = es_index(r.id);
            auto& held = w.nation_tech[f.a].es_held;
            held.reset();
            if (i >= 0)
                held.set(static_cast<std::size_t>(i));
            const rocket_stats s = rocket_stats_of(w, f.a, rp);
            if (i < 0 || !at(s.payload, rp.payload, r.payload) || !at(s.range_dv, rp.range_dv, r.range)
                || !at(s.wear, rp.wear, r.wear) || !at(s.boost_per_dv_weight, rp.boost_per_dv_weight, r.boost))
                bad += std::string(" ") + r.id;
            all.payload *= r.payload;
            all.range *= r.range;
            all.wear *= r.wear;
            all.boost *= r.boost;
        }
        check(bad.empty(), "S2", "each Interplanetary Convoys node moves its own stat alone" + bad);
        w.nation_tech[f.a].es_held.set();
        const rocket_stats s = rocket_stats_of(w, f.a, rp);
        check(at(s.payload, rp.payload, all.payload) && at(s.range_dv, rp.range_dv, all.range)
                  && at(s.wear, rp.wear, all.wear) && at(s.boost_per_dv_weight, rp.boost_per_dv_weight, all.boost)
                  && s.range_dv >= 61.0f,
              "S3", fmt("the whole tree: payload %.0f, range %.1f (a near planet and back is about 61), wear %.3f, boost x%.3f",
                        s.payload, s.range_dv, s.wear, s.boost_per_dv_weight / rp.boost_per_dv_weight));
        check(rocket_stats_of(w, f.b, rp).range_dv == rp.range_dv, "S4", "another nation's rockets do not move");
    }

    std::printf("\nrocket_works_harness: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
