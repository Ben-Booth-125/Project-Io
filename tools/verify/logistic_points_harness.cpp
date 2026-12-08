// ---------------------------------------------------------------------------
// Headless Logistic Points harness (BL-1352, LP_ONE_SYSTEM; BL-1445 supply draw)
// No SDL / Lua / ImGui — builds over the world/* logic alone.
// ---------------------------------------------------------------------------
// LOGISTICS.md § Logistic Points is the authority, and § How a tile's points get
// to it holds the rule under test: "A unit's supply draws on the pool, and claims
// first" (Ben, 2026-10-28, overturning the 2026-10-16 march draw). Movement takes
// no points; once a quarter each unit requests its supplies' QUANTITY at the tile
// it stands on, routed on its own nation's sources like a building's request, and
// served ahead of every producer. The draw is priced in credits as it is granted.
//
//   L1  ONE SYSTEM: a city makes NO points (LOGISTICS.md, "Cities make none"),
//       a running hub does, and a nation's pool is exactly its sources' points.
//   L2  A covered unit: its request (heads x goods per head) is granted whole at
//       share 1000, recorded on the nation's row, and priced (rate x granted); its
//       march moves on no points and pays nothing.
//   L3  A short pool grants the request at a share (granted / need, per-mille),
//       never refused whole; the march moves regardless.
//   L4  WHERE AND WHOSE: no source grants nothing (and the unit still marches); a
//       unit past its roads (cover 0) is unfed while one on its hub is fed; an
//       invader is routed on its OWN sources and never draws its victim's pool; an
//       ownerless unit has no pool; a request of zero is fully granted.
//   L5  CONTENTION in ascending unit id, identically across two independent runs.
//   L6  SUPPLY CLAIMS FIRST: production's fraction falls by exactly the points the
//       supply took; a march adds no claim; the same scenario twice agrees.
//   L11 OFF THE ROAD (BL-1456): on the network a unit is paid at its own tile; off
//       it, at the closest tile its network reaches within 8 steps over crossable
//       land, ties to the lowest id; 8 off is served and 9 is not; another nation's
//       road does not count; a water gap is no step; two runs agree bit for bit.
//
// The process exits non-zero if any assertion FAILs.

#include "world/economy_system.hpp"
#include "world/logistic_points.hpp"
#include "world/logistics.hpp"
#include "world/recipe_registry.hpp"
#include "world/road_generation.hpp" // L10: every port lays lanes (Ben, 2026-10-25)
#include "world/river_generation.hpp" // hex_side_for_offset - L7 lays its roads by side
#include "world/stance.hpp"
#include "world/supply_system.hpp" // BL-1361: commit_trade_shipment, convoy_leg
#include "world/world.hpp"

#include <cmath>
#include <cstring>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace {

int g_pass = 0, g_fail = 0;

void check(bool ok, const char* what)
{
    std::printf("  %s  %s\n", ok ? "PASS" : "FAIL", what);
    ok ? ++g_pass : ++g_fail;
}

bool approx(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }

constexpr uint16_t ROW_INFANTRY = 0; // Levy Spear — unit_class::infantry (unit_roster.cpp)

/// A gw-wide single-row land body, mirroring unit_march_harness.cpp's own
/// make_row_body. No nation and no sources: every test says what ground belongs
/// to whom and what stands on it, because that is what it is testing.
entity_id make_row_body(world& w, int gw, terrain_landform lf = terrain_landform::plains)
{
    const entity_id body = w.create_entity();
    body_component bc{};
    bc.grid_width  = gw;
    bc.grid_height = 1;
    w.bodies[body] = bc;
    for (int c = 0; c < gw; ++c)
    {
        const entity_id t = w.create_entity();
        tile_component tc{};
        tc.body        = body;
        tc.grid_x      = c;
        tc.grid_y      = 0;
        tc.substrate = terrain_substrate::sedimentary; tc.cover = terrain_cover::grass; tc.cover_density = 150;
        tc.landform    = lf;
        w.tiles[t]     = tc;
    }
    return body;
}

entity_id tile_at(world& w, entity_id body, int c)
{
    return body_tile_grid(w, body)[static_cast<std::size_t>(c)];
}

/// A nation holding columns [from, to] of @p body's row.
entity_id add_nation(world& w, entity_id body, int from, int to, const char* name = "Fixture")
{
    const entity_id n = w.create_entity();
    nation_component nc{};
    nc.name = name;
    for (int c = from; c <= to; ++c)
    {
        const entity_id t = tile_at(w, body, c);
        nc.tiles.push_back(t);
        w.tile_to_nation[t] = n;
    }
    w.nations[n] = nc;
    return n;
}

/// A city on @p tile. It makes NO Logistic Points — that is L1's subject — and is
/// here so the harness can prove it rather than assume it.
void add_city(world& w, entity_id tile)
{
    w.population_centre_tile[w.create_entity()] = tile;
}

/// A complete, running building of @p type on @p tile.
entity_id add_building(world& w, entity_id tile, building_type type)
{
    const entity_id b = w.create_entity();
    building_component bc{};
    bc.type            = type;
    bc.tile            = tile;
    bc.ticks_remaining = 0;
    w.buildings[b]     = bc;
    return b;
}

/// A running inland logistics hub: a ROAD-network source of `lp_source_points[0]`.
entity_id add_hub(world& w, entity_id tile)
{
    return add_building(w, tile, building_type::inland_logistics_hub);
}

/// A producing extraction site asking for `lp_need_per_run x assigned x target/100`
/// points, owned by @p owner (so the resolver counts its claim).
entity_id add_consumer(world& w, entity_id tile, entity_id owner, float assigned, float target)
{
    const entity_id b = add_building(w, tile, building_type::extraction_site);
    building_component& bc = w.buildings.at(b);
    bc.workforce_assigned  = assigned;
    bc.workforce_target    = target;
    if (const auto cit = w.nations.find(owner); cit != w.nations.end())
        cit->second.state_assets.push_back(b);
    return b;
}

entity_id add_corp(world& w, const char* name, float balance = 10000.0f,
                   entity_id home_nation = null_entity)
{
    // BL-1407: no corporation. An actor homed in a nation IS that nation (its
    // marches draw its own pool); an unhomed one is a fresh nation.
    // Its capital is the nation's (the fold credits a firm's money to its home
    // treasury), so the actor can pay what the retired firm paid.
    if (home_nation != null_entity && w.nations.count(home_nation) != 0)
    {
        w.nations.at(home_nation).treasury += balance;
        return home_nation;
    }
    const entity_id c = w.create_entity();
    nation_component cc{};
    cc.name     = name;
    cc.treasury = balance;
    w.nations[c] = cc;
    return c;
}

entity_id add_unit(world& w, entity_id corp, entity_id tile, int count = 50,
                   uint16_t type = ROW_INFANTRY)
{
    const entity_id u = w.create_entity();
    unit_component uc{};
    uc.owner    = corp;
    uc.position = tile;
    uc.count    = count;
    uc.type     = type;
    w.units[u]  = uc;
    return u;
}

/// A RAW tile order, built by hand (every march goes to a tile since 2026-10-27),
/// so this file needs no province partition at all: what is under test here is
/// the points gate, not march_unit.
void order_along_row(world& w, entity_id unit, entity_id body, int from_col, int to_col)
{
    std::vector<entity_id> path;
    const int step = (to_col >= from_col) ? 1 : -1;
    for (int c = from_col; ; c += step)
    {
        path.push_back(tile_at(w, body, c));
        if (c == to_col) break;
    }
    movement_order mo;
    mo.dest       = path.back();
    mo.path       = path;
    mo.next_index = 1;
    mo.progress   = 0.0f;
    w.units.at(unit).order = mo;
}

/// A registry with infantry speed, the credit price and the supply rate set
/// explicitly — nothing defaults from economy.lua (this harness is Lua-free), so
/// every number in a test is named at the call site.
///
/// @p march_pts is the traversal cost the fixture's Era -1 infantry walks in one day
/// (BL-1445: days = 1 / march_pts). @p food_per_head is the unit's upkeep goods draw
/// per head per quarter - the QUANTITY its supply request asks of the pool (BL-1445,
/// Ben 2026-10-28: a unit's draw is its supplies' quantity).
recipe_registry make_registry(float march_pts, float credit_per_unit_dist, float food_per_head = 0.01f)
{
    recipe_registry reg;
    military_capability_params mp = reg.military();
    mp.march_days_per_cls[static_cast<std::size_t>(unit_class::infantry)] =
        march_pts > 0.0f ? 1.0f / march_pts : 0.0f;
    mp.active_lp_credit_per_unit_distance = credit_per_unit_dist;
    mp.upkeep.goods_per_head[static_cast<std::size_t>(resource_type::food_rations)] = food_per_head;
    reg.set_military(mp);
    return reg;
}

bool order_equal(const movement_order& a, const movement_order& b)
{
    return a.dest == b.dest
        && a.path == b.path && a.next_index == b.next_index
        && approx(a.progress, b.progress, 1e-6f);
}

/// The quarter's supply, in the game's own order (BL-1445): every unit's request is
/// gathered and the resolve serves it ahead of production, then its credit price is
/// charged (`charge_supply_draws`). Then ONE DAY of the march, which takes no points.
struct supply_tick_result
{
    lp_tick         lp;
    unit_march_tick march;
};
supply_tick_result supply_tick(world& w, const recipe_registry& reg)
{
    supply_tick_result out;
    out.lp    = preview_supply_bills(w, reg, collect_supply_claims(w, reg), /*charge=*/true); // BL-1843: the bill, charged
    out.march = run_unit_march(w, reg, /*day_tick=*/1);
    return out;
}

const lp_nation_row* nation_row(const lp_tick& t, entity_id nation)
{
    for (const lp_nation_row& r : t.nations)
        if (r.nation == nation)
            return &r;
    return nullptr;
}

const lp_supply_row* supply_row(const lp_tick& t, entity_id unit)
{
    for (const lp_supply_row& r : t.supplies)
        if (r.unit == unit)
            return &r;
    return nullptr;
}

int share_of(const lp_tick& t, entity_id unit)
{
    const auto it = t.supply_share.find(unit);
    return it != t.supply_share.end() ? it->second : -1;
}

float fraction_of(const lp_tick& t, entity_id building)
{
    const auto it = t.fraction.find(building);
    return it != t.fraction.end() ? it->second : -1.0f;
}

} // namespace

// ---------------------------------------------------------------------------
// L1 — one system: cities make no points, sources do
// ---------------------------------------------------------------------------

void l1_one_system()
{
    std::printf("\n-- L1  one system: a city makes no points, a hub does --\n");

    world w;
    const entity_id body   = make_row_body(w, 10);
    const entity_id nation = add_nation(w, body, 0, 9);
    add_city(w, tile_at(w, body, 2));
    add_city(w, tile_at(w, body, 7));

    const lp_tick city_only = resolve_logistic_points(w);
    check(city_only.sources.empty(), "two cities on a nation's ground are not sources");
    check(nation_row(city_only, nation) == nullptr
              || approx(nation_row(city_only, nation)->pool, 0.0f),
          "a nation with cities and no hub has a pool of zero");

    add_hub(w, tile_at(w, body, 2));
    const lp_tick with_hub = resolve_logistic_points(w);
    check(with_hub.sources.size() == 1, "one running hub is one source");
    const lp_nation_row* r = nation_row(with_hub, nation);
    check(r != nullptr && approx(r->pool, lp_source_points[0]),
          "the pool is exactly the hub's points, with nothing added by the cities");

    // Two independent resolves of an unchanged world agree: a rate, recomputed.
    const lp_tick again = resolve_logistic_points(w);
    const lp_nation_row* r2 = nation_row(again, nation);
    check(r != nullptr && r2 != nullptr && approx(r->pool, r2->pool),
          "two independent resolves of the same world agree on the pool");
}

// ---------------------------------------------------------------------------
// L2 — a covered unit's supply is granted whole, priced, and recorded; its march
// takes no points
// ---------------------------------------------------------------------------

void l2_granted_draw()
{
    std::printf("\n-- L2  a unit on a covered tile: its supply granted whole, priced, recorded --\n");

    world w;
    const entity_id body   = make_row_body(w, 10);
    const entity_id nation = add_nation(w, body, 0, 9);
    add_hub(w, tile_at(w, body, 0));
    const entity_id corp = add_corp(w, "Mover", 1000.0f, nation);
    const entity_id unit = add_unit(w, corp, tile_at(w, body, 0), /*count=*/50); // on the hub's tile
    order_along_row(w, unit, body, 0, 3);

    const recipe_registry reg = make_registry(/*march_pts=*/2.0f, /*credit=*/0.1f, /*food=*/0.01f);
    const float balance_before = w.nations.at(corp).treasury;

    const supply_tick_result t = supply_tick(w, reg);

    const lp_supply_row* s = supply_row(t.lp, unit);
    std::printf("        need %.3f, cover %.3f, granted %.3f, share %d\n",
                s ? s->need : -1.0f, s ? s->cover : -1.0f, s ? s->granted : -1.0f, share_of(t.lp, unit));
    check(s != nullptr && approx(s->need, 0.5f), "the request is its supplies' quantity: 50 heads x 0.01 = 0.5");
    check(s != nullptr && approx(s->cover, 1.0f) && approx(s->granted, 0.5f) && share_of(t.lp, unit) == 1000,
          "on its nation's hub tile the cover is full: granted whole, share 1000");
    const lp_nation_row* r = nation_row(t.lp, nation);
    check(r != nullptr && approx(r->supply_claim, 0.5f) && approx(r->supply_granted, 0.5f),
          "the nation's row records the claim and the grant");
    const float paid = balance_before - w.nations.at(corp).treasury;
    check(approx(paid, 0.1f * 0.5f, 1e-3f),
          "credits debited = price x the points granted (0.05), and nothing for the march");
    check(w.units.at(unit).position == tile_at(w, body, 2),
          "the march moved two plains tiles in the day on no points at all");
}

// ---------------------------------------------------------------------------
// L3 — a pool that covers part of the request grants that share; the march is
// untouched
// ---------------------------------------------------------------------------

void l3_short_pool_grants_a_share()
{
    std::printf("\n-- L3  a short pool: the supply granted at a share; the march moves anyway --\n");

    world w;
    const entity_id body   = make_row_body(w, 10);
    const entity_id nation = add_nation(w, body, 0, 9);
    // A hub whose upkeep is unmet to the point of making almost nothing: a pool of 1.2
    // points against a request of 2.0 (200 heads x 0.01).
    const entity_id hub = add_hub(w, tile_at(w, body, 0));
    w.buildings.at(hub).supply_factor_permille = 10; // 1% of 120 = 1.2 points
    const entity_id corp = add_corp(w, "Short", 1000.0f, nation);
    const entity_id unit = add_unit(w, corp, tile_at(w, body, 0), /*count=*/200);
    order_along_row(w, unit, body, 0, 6);

    const recipe_registry reg = make_registry(/*march_pts=*/3.0f, /*credit=*/0.0f, /*food=*/0.01f);
    const supply_tick_result t = supply_tick(w, reg);

    const lp_supply_row* s = supply_row(t.lp, unit);
    std::printf("        need %.3f, granted %.3f, share %d\n",
                s ? s->need : -1.0f, s ? s->granted : -1.0f, share_of(t.lp, unit));
    check(s != nullptr && approx(s->need, 2.0f) && approx(s->granted, 1.2f, 1e-4f),
          "the request takes what the pool holds - 1.2 of 2.0, not refused whole");
    check(share_of(t.lp, unit) == 600, "the granted share is 600 per-mille");
    check(w.units.at(unit).position == tile_at(w, body, 3),
          "the march is not refused: three tiles on a pool already spent on supply");

    // A grant a float HAIR under the whole request reads as whole (cold review): a pool
    // of 1.2 against a request of 100 x 0.012 (1.2 in arithmetic, a few ulps over it in
    // float) must give 1000, not 999 for ever.
    {
        world h;
        const entity_id hb = make_row_body(h, 6);
        const entity_id hn = add_nation(h, hb, 0, 5);
        const entity_id hh = add_hub(h, tile_at(h, hb, 0));
        h.buildings.at(hh).supply_factor_permille = 10; // 1.2 points
        const entity_id hu = add_unit(h, hn, tile_at(h, hb, 0), /*count=*/100);
        const recipe_registry hr = make_registry(1.0f, 0.0f, /*food=*/0.012f);
        const lp_tick ht = preview_supply_bills(h, hr, collect_supply_claims(h, hr));
        const lp_supply_row* hs = supply_row(ht, hu);
        std::printf("        hair: need %.9f, granted %.9f, share %d\n",
                    hs ? hs->need : -1.0f, hs ? hs->granted : -1.0f, share_of(ht, hu));
        check(share_of(ht, hu) == 1000, "a grant within 1e-5 of the request reads 1000, not 999");
    }
}

// ---------------------------------------------------------------------------
// L4 — where the request is scored, and whose pool serves it
// ---------------------------------------------------------------------------

void l4_whose_pool()
{
    std::printf("\n-- L4  scored at the unit's tile, from its own nation's pool --\n");

    // (a) A nation with NO SOURCE grants nothing - and its unit still marches.
    {
        world w;
        const entity_id body   = make_row_body(w, 8);
        const entity_id nation = add_nation(w, body, 0, 7); // ground held, no source on it
        add_city(w, tile_at(w, body, 3));                   // and a city, which makes nothing
        const entity_id corp = add_corp(w, "Sourceless", 10000.0f, nation);
        const entity_id unit = add_unit(w, corp, tile_at(w, body, 1));
        order_along_row(w, unit, body, 1, 5);
        const recipe_registry reg = make_registry(1.0f, 0.1f);
        const supply_tick_result t = supply_tick(w, reg);
        check(share_of(t.lp, unit) == 0, "a nation with no source grants its unit's supply nothing");
        check(w.units.at(unit).position == tile_at(w, body, 2), "and the unit marches all the same");
    }

    // (b) PAST THE ROADS, UNFED. Its own nation's hub at column 0, no road: the hub's
    // points reach only its own tile (Ben, 2026-10-24: off the network a step is
    // impassable), so a unit out in the wilderness asks on a tile no source reaches.
    // BL-1456: "out in the wilderness" is MORE THAN 8 TILES from the network - a unit
    // 6 tiles off would draw at the hub (L11) - so the row is 24 wide and the unit 10
    // tiles from the hub either way round the wrap (10 east, 14 west).
    {
        world w;
        const entity_id body   = make_row_body(w, 24);
        const entity_id nation = add_nation(w, body, 0, 2); // columns 3..23 belong to nobody
        add_hub(w, tile_at(w, body, 0));
        const entity_id corp = add_corp(w, "Expedition", 10000.0f, nation);
        const entity_id far  = add_unit(w, corp, tile_at(w, body, 10)); // out in the wilderness
        const entity_id home = add_unit(w, corp, tile_at(w, body, 0)); // on the hub
        order_along_row(w, far, body, 10, 13);
        const recipe_registry reg = make_registry(/*march_pts=*/2.0f, /*credit=*/0.0f);
        const supply_tick_result t = supply_tick(w, reg);
        const lp_supply_row* s = supply_row(t.lp, far);
        check(s != nullptr && approx(s->cover, 0.0f) && share_of(t.lp, far) == 0,
              "a unit on a tile its network does not reach is granted nothing (cover 0, share 0)");
        check(share_of(t.lp, home) == 1000, "while one on its hub's tile is granted whole");
        check(w.units.at(far).position == tile_at(w, body, 12),
              "the far unit is not stranded: it marches two tiles, on no points");
    }

    // (c) AN INVADER DRAWS ITS OWN POOL, at its own network's cover. Two nations, a hub
    // each; the invader stands on the defender's hub tile. The defender's network covers
    // that tile, the attacker's does not: the attacker's unit is unfed, and the
    // defender's pool is untouched. BL-1456: the row is 30 wide, so the attacker's own
    // hub is 11 tiles from the invader (19 round the wrap) - past its 8, not one step
    // across the wrap, where it would draw at its own hub (L11).
    {
        world w;
        const entity_id body     = make_row_body(w, 30);
        const entity_id attacker = add_nation(w, body, 0, 5,  "Attacker");
        const entity_id defender = add_nation(w, body, 6, 11, "Defender");
        add_hub(w, tile_at(w, body, 0));  // attacker's
        add_hub(w, tile_at(w, body, 11)); // defender's
        const entity_id corp = add_corp(w, "Invader", 10000.0f, attacker);
        const entity_id unit = add_unit(w, corp, tile_at(w, body, 11)); // on defender's hub
        const recipe_registry reg = make_registry(/*march_pts=*/2.0f, /*credit=*/0.0f);
        const supply_tick_result t = supply_tick(w, reg);
        const lp_nation_row* ar = nation_row(t.lp, attacker);
        const lp_nation_row* dr = nation_row(t.lp, defender);
        check(share_of(t.lp, unit) == 0 && ar != nullptr && approx(ar->supply_granted, 0.0f),
              "the invader's request is routed on the ATTACKER's sources, which do not reach it");
        check(dr != nullptr && approx(dr->supply_granted, 0.0f) && approx(dr->supply_claim, 0.0f),
              "and the defender's pool is untouched - an invasion is not funded by its victim");
    }

    // (d) An OWNERLESS unit - no nation - has no pool.
    {
        world w;
        const entity_id body = make_row_body(w, 8);
        add_nation(w, body, 0, 7);
        add_hub(w, tile_at(w, body, 0));
        const entity_id unit = add_unit(w, /*corp=*/null_entity, tile_at(w, body, 0));
        const recipe_registry reg = make_registry(1.0f, 0.1f);
        const lp_tick t = preview_supply_bills(w, reg, collect_supply_claims(w, reg));
        check(share_of(t, unit) == 0, "a unit belonging to nobody has no pool to draw");
        check(t.nations.empty() || approx(t.nations.front().supply_granted, 0.0f),
              "and draws no one else's points");
    }

    // (e) A request of ZERO is fully granted - nothing asked, nothing short.
    {
        world w;
        const entity_id body   = make_row_body(w, 8);
        const entity_id nation = add_nation(w, body, 0, 7); // no source at all
        const entity_id unit   = add_unit(w, nation, tile_at(w, body, 3));
        const recipe_registry reg = make_registry(1.0f, 0.1f, /*food=*/0.0f);
        const lp_tick t = preview_supply_bills(w, reg, collect_supply_claims(w, reg));
        check(share_of(t, unit) == 1000, "a unit whose supplies need nothing has share 1000, even unreached");
    }
}

// ---------------------------------------------------------------------------
// L5 — contention resolves in ascending unit id, reproducibly
// ---------------------------------------------------------------------------

void l5_contention_order()
{
    std::printf("\n-- L5  contention: served in ascending unit id, twice alike --\n");

    // Two units of one nation on its hub's tile, each asking 1.0 against a pool of 1.2.
    const auto run = [](int* out_low, int* out_high) {
        world w;
        const entity_id body   = make_row_body(w, 10);
        const entity_id nation = add_nation(w, body, 0, 9);
        const entity_id hub    = add_hub(w, tile_at(w, body, 0));
        w.buildings.at(hub).supply_factor_permille = 10; // 1.2 points
        const entity_id lo = add_unit(w, nation, tile_at(w, body, 0), 100);
        const entity_id hi = add_unit(w, nation, tile_at(w, body, 0), 100);
        const recipe_registry reg = make_registry(/*march_pts=*/2.0f, /*credit=*/0.0f, 0.01f);
        const lp_tick t = preview_supply_bills(w, reg, collect_supply_claims(w, reg));
        *out_low  = share_of(t, lo);
        *out_high = share_of(t, hi);
        const lp_nation_row* r = nation_row(t, nation);
        return r != nullptr ? r->supply_granted : -1.0f;
    };

    int lo1 = 0, hi1 = 0, lo2 = 0, hi2 = 0;
    const float g1 = run(&lo1, &hi1);
    const float g2 = run(&lo2, &hi2);
    std::printf("        lower id share %d, higher id share %d, granted %.3f\n", lo1, hi1, g1);
    check(lo1 == 1000 && hi1 == 200, "the lower id is served whole (1000), the higher takes the 0.2 left (200)");
    check(approx(g1, 1.2f, 1e-4f), "and the pool is spent exactly");
    check(lo1 == lo2 && hi1 == hi2 && g1 == g2, "two independent runs of the same scenario resolve identically");
}

// ---------------------------------------------------------------------------
// L6 — supply claims first; a march claims nothing; nothing carries over
// ---------------------------------------------------------------------------

void l6_supply_claims_first()
{
    std::printf("\n-- L6  supply claims before production; a march claims nothing; no carry-over --\n");

    // One nation, one hub, one producing building asking for more points than the
    // pool holds, so production is already short and every point a unit's supply takes
    // is a point production does not get.
    const auto build = [](world& w, bool with_unit, bool marching, entity_id* out_consumer) {
        const entity_id body   = make_row_body(w, 10);
        const entity_id nation = add_nation(w, body, 0, 9);
        add_hub(w, tile_at(w, body, 0));
        const entity_id corp = add_corp(w, "Producer", 100000.0f, nation);
        // need = 10 x 30 x 1.0 = 300 points against a pool of 120: short either way.
        *out_consumer = add_consumer(w, tile_at(w, body, 0), corp, /*assigned=*/30.0f,
                                     /*target=*/100.0f);
        if (with_unit)
        {
            const entity_id unit = add_unit(w, nation, tile_at(w, body, 0), /*count=*/300); // asks 3.0
            if (marching)
                order_along_row(w, unit, body, 0, 6);
        }
    };

    const recipe_registry reg = make_registry(/*march_pts=*/12.0f, /*credit=*/0.0f, /*food=*/0.01f);

    world quiet;    entity_id quiet_consumer = null_entity;
    build(quiet, false, false, &quiet_consumer);
    const supply_tick_result tq = supply_tick(quiet, reg);

    world standing; entity_id standing_consumer = null_entity;
    build(standing, true, false, &standing_consumer);
    const supply_tick_result ts = supply_tick(standing, reg);

    world marching; entity_id marching_consumer = null_entity;
    build(marching, true, true, &marching_consumer);
    const supply_tick_result tm = supply_tick(marching, reg);

    const float f_quiet    = fraction_of(tq.lp, quiet_consumer);
    const float f_standing = fraction_of(ts.lp, standing_consumer);
    const float f_marching = fraction_of(tm.lp, marching_consumer);
    std::printf("        production fraction: no unit %.4f, a standing unit %.4f, a marching unit %.4f\n",
                f_quiet, f_standing, f_marching);

    check(approx(f_quiet, lp_source_points[0] / 300.0f, 1e-3f),
          "no unit: the fraction is the whole pool over the claim (120/300)");
    check(approx(f_standing, (lp_source_points[0] - 3.0f) / 300.0f, 1e-3f),
          "a unit's supply claims FIRST: production gets the pool less its 3 points (117/300)");
    check(approx(f_marching, f_standing, 1e-6f),
          "a march adds no claim: the marching unit's world grants production exactly the standing one's");

    // NO CARRY-OVER: a second, identically built world in the same process.
    world repeat; entity_id repeat_consumer = null_entity;
    build(repeat, true, true, &repeat_consumer);
    const supply_tick_result tr = supply_tick(repeat, reg);
    check(approx(fraction_of(tr.lp, repeat_consumer), f_marching, 1e-6f),
          "the identical scenario run again gives the identical grant: a rate, not a stock");
}

// L7 - BL-1360 (Ben, 2026-10-16; LOGISTICS.md § One pool): a better road carries
// points further, and rail is point to point.
//
// ROADS: one hub at column 0 of a long row, a road of one tier laid east along it.
// Track reaches 6 tiles at full strength, Road 8, Highway 10, and each fades to zero
// at DOUBLE its distance. The row is 60 wide so the wrap-around (columns wrap on the
// grid) is far off-road and cannot short-cut back to the far tiles.
//
// RAIL: track along the row, stations at columns 0, 15, 24 and 31. From the station
// at 0 the line delivers to the station tiles at 15 (full) and 24 (fading), not to
// the one at 31 (beyond 20 + 8), and NEVER to a track tile it merely passes. This
// asks the field directly with ONE seed: on a fixture every station is itself a
// source, so a coverage read would only ever see each station's own tile.
void l7_reach_by_tier_and_rail()
{
    std::printf("\n-- L7: road tier extends reach; rail delivers only where it connects (BL-1360)\n");
    const int east = hex_side_for_offset(1, 0, /*odd_row=*/false);

    struct tier_case { std::uint8_t tier; const char* name; int full; };
    const tier_case cases[] = { {1, "Track", 6}, {2, "Road", 8}, {3, "Highway", 10} };
    for (const tier_case& tc : cases)
    {
        world w;
        const entity_id body = make_row_body(w, 60);
        for (int c = 0; c < 2 * tc.full + 2; ++c)
            lay_road_edge(w, tile_at(w, body, c), east, tc.tier);
        const auto f = lp_distance_field(w, body, lp_network::road, {tile_at(w, body, 0)});
        const auto reach_at = [&](int c) {
            const auto it = f.find(tile_at(w, body, c));
            return it == f.end() ? 0.0f : lp_reach(lp_network::road, it->second);
        };
        char msg[160];
        // EXACTLY 1, not approx: the callers that ask "fully covered?" test >= 1.0f
        // (corp_ai, seed_logistics_sources).
        std::snprintf(msg, sizeof msg, "%s: full strength (exactly 1) at %d tiles", tc.name, tc.full);
        check(reach_at(tc.full) >= 1.0f, msg);
        // And the DISTANCE reads as inside full reach, which is what the ground card's
        // wording asks (lp_full_strength). The printed distance is the evidence: ten
        // 0.6 steps measured 5.9999995, under 6, so this row holds with or without
        // lp_full_eps - it pins the card and the figure to one predicate.
        {
            const auto it = f.find(tile_at(w, body, tc.full));
            std::snprintf(msg, sizeof msg, "%s: tile %d's distance reads as full strength",
                          tc.name, tc.full);
            check(it != f.end() && lp_full_strength(lp_network::road, it->second), msg);
            std::printf("        (%s: distance at %d tiles = %.9f)\n", tc.name, tc.full,
                        it != f.end() ? static_cast<double>(it->second) : -1.0);
        }
        std::snprintf(msg, sizeof msg, "%s: already fading one tile further (%d)", tc.name, tc.full + 1);
        check(reach_at(tc.full + 1) < 1.0f && reach_at(tc.full + 1) > 0.0f, msg);
        std::snprintf(msg, sizeof msg, "%s: half strength midway through the fade (%d tiles)",
                      tc.name, tc.full + tc.full / 2);
        check(approx(reach_at(tc.full + tc.full / 2), 0.5f, 1e-3f), msg);
        std::snprintf(msg, sizeof msg, "%s: nothing left at double (%d tiles)", tc.name, 2 * tc.full);
        check(approx(reach_at(2 * tc.full), 0.0f, 1e-3f), msg);
    }

    world w;
    const entity_id body   = make_row_body(w, 60);
    const entity_id nation = add_nation(w, body, 0, 59);
    for (int c = 0; c <= 40; ++c)
        w.rail_track[tile_at(w, body, c)] = nation;
    for (const int c : {0, 15, 24, 31})
        add_building(w, tile_at(w, body, c), building_type::railway_station);
    const auto f = lp_distance_field(w, body, lp_network::rail, {tile_at(w, body, 0)});
    const auto dist_at = [&](int c) {
        const auto it = f.find(tile_at(w, body, c));
        return it == f.end() ? -1.0f : it->second;
    };
    check(approx(dist_at(0), 0.0f), "rail: the station's own tile is served");
    check(approx(dist_at(15), 15.0f) && approx(lp_reach(lp_network::rail, 15.0f), 1.0f),
          "rail: a station 15 steps down the line is served at full strength");
    check(approx(dist_at(24), 24.0f) && approx(lp_reach(lp_network::rail, 24.0f), 0.5f, 1e-3f),
          "rail: a station 24 steps down the line is past the 20 and fading (half)");
    check(dist_at(31) < 0.0f, "rail: a station 31 steps away is beyond 20 + 8 and not served");
    check(dist_at(7) < 0.0f && dist_at(20) < 0.0f,
          "rail: track the line merely PASSES (7, 20) is never served");
    check(dist_at(45) < 0.0f, "rail: ground off the line is never served");

    // SEA (BL-1396, Ben 2026-10-21): a port stretches 50 water tiles at full strength,
    // gone at 100, and over water only - its points land on the coast they reach and go
    // no further inland. A port at column 0, sea 1-120, land 121-130, sea after.
    // Ben, 2026-10-25: a port's FIELD now rides the lanes (L10 below); this any-water walk
    // (lp_sea_walk) survives as the MEASURE of the fifty within which two ports are laned,
    // so these rows read the measure itself, unchanged in what they assert.
    {
        world ws;
        const entity_id bs = make_row_body(ws, 300);
        for (int col = 1; col <= 120; ++col)
            ws.tiles.at(tile_at(ws, bs, col)).substrate = terrain_substrate::coast;
        for (int col = 131; col <= 299; ++col)
            ws.tiles.at(tile_at(ws, bs, col)).substrate = terrain_substrate::coast;
        const auto f = lp_sea_walk(ws, bs, {tile_at(ws, bs, 0)});
        const auto reach_at = [&](int col) {
            const auto it = f.find(tile_at(ws, bs, col));
            return it == f.end() ? 0.0f : lp_reach(lp_network::sea, it->second);
        };
        check(reach_at(50) >= 1.0f, "sea measure: full strength 50 water tiles out");
        check(approx(reach_at(75), 0.5f, 1e-3f), "sea measure: half strength 75 out, midway through the fade");
        check(f.count(tile_at(ws, bs, 100)) == 1 && approx(f.at(tile_at(ws, bs, 100)), 100.0f)
                  && approx(reach_at(100), 0.0f, 1e-3f),
              "sea measure: the walk reaches 100 and nothing is left there, double the full reach");
        // A short strait: water 1-9, land 10-20 (coast at 10, inland behind it).
        world wc;
        const entity_id bc = make_row_body(wc, 300);
        for (int col = 1; col <= 9; ++col)
            wc.tiles.at(tile_at(wc, bc, col)).substrate = terrain_substrate::coast;
        for (int col = 21; col <= 299; ++col)
            wc.tiles.at(tile_at(wc, bc, col)).substrate = terrain_substrate::coast;
        const auto fc2 = lp_sea_walk(wc, bc, {tile_at(wc, bc, 0)});
        check(fc2.count(tile_at(wc, bc, 10)) == 1, "sea measure: the walk lands on the coast across the water");

        // Two dimensions, 5 x 5, all land but ONE sea tile. Odd-r hexes: on an even row,
        // (x-1, y-1) is a diagonal (NW) side a four-way walk never crosses.
        world wd;
        const entity_id bd = wd.create_entity();
        { body_component b{}; b.grid_width = 5; b.grid_height = 5; wd.bodies[bd] = b; }
        std::vector<entity_id> g2(25);
        for (int y = 0; y < 5; ++y)
            for (int x = 0; x < 5; ++x)
            {
                const entity_id t2 = wd.create_entity();
                tile_component tc{}; tc.body = bd; tc.grid_x = x; tc.grid_y = y;
                tc.substrate = terrain_substrate::sedimentary; tc.cover = terrain_cover::grass;
                wd.tiles[t2] = tc;
                g2[static_cast<std::size_t>(y * 5 + x)] = t2;
            }
        const auto at2 = [&](int x, int y) { return g2[static_cast<std::size_t>(y * 5 + x)]; };
        wd.tiles.at(at2(1, 1)).substrate = terrain_substrate::coast; // NW of (2,2), an even row
        const auto fd = lp_sea_walk(wd, bd, {at2(2, 2)});
        check(fd.count(at2(1, 1)) == 1,
              "sea measure: a port with sea only on a diagonal hex side still reaches it (all six sides)");
        // (1,2) sits beside that sea tile on the odd row, so it is a coast the points land
        // on; (3,2) and (2,3) are the port's own land neighbours, touching no sea.
        check(fd.count(at2(1, 2)) == 1, "sea measure: a coast beside the sea tile is landed on");
        check(fd.count(at2(3, 2)) == 0 && fd.count(at2(2, 3)) == 0,
              "sea measure: a port's own land neighbours that touch no sea are never reached - land to land is no sea step");
        check(fc2.count(tile_at(wc, bc, 11)) == 0 && fc2.count(tile_at(wc, bc, 15)) == 0,
              "sea measure: and goes no further inland - that ground is a hub's");
        // LAKES TOO (Ben, 2026-10-21, NR-1061): the same strait as a lake is crossed.
        world wl;
        const entity_id bl = make_row_body(wl, 300);
        for (int col = 1; col <= 9; ++col)
            wl.tiles.at(tile_at(wl, bl, col)).substrate = terrain_substrate::lake;
        for (int col = 21; col <= 299; ++col)
            wl.tiles.at(tile_at(wl, bl, col)).substrate = terrain_substrate::coast;
        const auto fl = lp_sea_walk(wl, bl, {tile_at(wl, bl, 0)});
        check(fl.count(tile_at(wl, bl, 10)) == 1, "sea measure: the walk crosses a lake and lands on its far shore");
    }

    // What the line does NOT carry, read off the same rail network the router uses
    // (LOGISTICS.md § 4c): an unfunded station, idle track, and a station on no line.
    {
        // An unfunded (state_idle) station at 15 drops off the line.
        world wi;
        const entity_id bi = make_row_body(wi, 60);
        const entity_id ni = add_nation(wi, bi, 0, 59);
        for (int c = 0; c <= 40; ++c)
            wi.rail_track[tile_at(wi, bi, c)] = ni;
        add_building(wi, tile_at(wi, bi, 0), building_type::railway_station);
        const entity_id s15 = add_building(wi, tile_at(wi, bi, 15), building_type::railway_station);
        wi.buildings.at(s15).state_idle = true;
        const auto fi = lp_distance_field(wi, bi, lp_network::rail, {tile_at(wi, bi, 0)});
        check(fi.count(tile_at(wi, bi, 15)) == 0, "rail: an unfunded station is not served");
    }
    {
        // Idle track (its owner unfunded) carries nothing: the station at 15 is stranded.
        world wt;
        const entity_id bt = make_row_body(wt, 60);
        const entity_id nt = add_nation(wt, bt, 0, 59);
        for (int c = 0; c <= 40; ++c)
            wt.rail_track[tile_at(wt, bt, c)] = nt;
        wt.rail_idle.insert(nt);
        add_building(wt, tile_at(wt, bt, 0), building_type::railway_station);
        add_building(wt, tile_at(wt, bt, 15), building_type::railway_station);
        const auto ft = lp_distance_field(wt, bt, lp_network::rail, {tile_at(wt, bt, 0)});
        check(ft.count(tile_at(wt, bt, 15)) == 0, "rail: idle track carries nothing");
        check(ft.count(tile_at(wt, bt, 0)) == 1, "rail: the station still serves its own tile");
    }
    {
        // A station touching no track is on no line: its own tile only.
        world wn;
        const entity_id bn = make_row_body(wn, 60);
        add_nation(wn, bn, 0, 59);
        add_building(wn, tile_at(wn, bn, 0), building_type::railway_station);
        const auto fn = lp_distance_field(wn, bn, lp_network::rail, {tile_at(wn, bn, 0)});
        check(fn.size() == 1 && fn.count(tile_at(wn, bn, 0)) == 1,
              "rail: a station on no line serves its own tile and nothing else");
    }
}

// L8 - BL-1356 (LOGISTICS.md § How a tile's points get to it, the four mechanism
// rules, Ben 2026-10-20; the capital as anchor, 2026-10-21). Every fixture is a
// 60-wide unroaded row, so one step costs lp_offnet_step (3) and a hub's road field
// is full to 2 tiles and gone by 4. The nation's CAPITAL is where "connected back" is
// measured; a market is placed elsewhere on purpose, to prove it is not the anchor.
void set_capital(world& w, entity_id nation, entity_id tile)
{
    w.nations.at(nation).capital_tile = tile;
}

entity_id add_market(world& w, entity_id body, entity_id centre)
{
    const entity_id m = w.create_entity();
    market_component mc{};
    mc.body        = body;
    mc.centre_tile = centre;
    w.markets[m]   = mc;
    return m;
}

const lp_building_row* row_of(const lp_tick& t, entity_id building)
{
    for (const lp_building_row& r : t.buildings)
        if (r.building == building)
            return &r;
    return nullptr;
}

void l8_routed_requests()
{
    std::printf("\n-- L8: requests are routed (BL-1356)\n");

    // NO CAPITAL ON THIS BODY: nothing to be connected back to, so every source passes
    // the test there - the same isolated hub that supplies nothing below supplies here.
    {
        world w;
        const entity_id body   = make_row_body(w, 60);
        const entity_id nation = add_nation(w, body, 0, 59); // capital_tile left null
        const entity_id corp = add_corp(w, "Producer", 100000.0f, nation);
        add_hub(w, tile_at(w, body, 20));
        const entity_id c = add_consumer(w, tile_at(w, body, 21), corp, 10.0f, 100.0f);
        const lp_tick t = resolve_logistic_points(w);
        const lp_building_row* r = row_of(t, c);
        check(r != nullptr && approx(r->coverage, 1.0f),
              "no capital on the body: every source passes, so a lone hub supplies in full");
    }

    // ONLY CONNECTED SOURCES FEED THE POOL (Ben, 2026-10-21, NR-1057): a hub at the
    // capital and a second, isolated, far down the row - the pool is the first's alone.
    {
        world w;
        const entity_id body   = make_row_body(w, 60);
        const entity_id nation = add_nation(w, body, 0, 59);
        set_capital(w, nation, tile_at(w, body, 0));
        add_hub(w, tile_at(w, body, 0));
        add_hub(w, tile_at(w, body, 30)); // touches neither the capital nor the chain
        const lp_tick t = resolve_logistic_points(w);
        float pool = -1.0f;
        for (const lp_nation_row& n : t.nations)
            if (n.nation == nation)
                pool = n.pool;
        int linked = 0;
        for (const lp_source_row& s : t.sources)
            if (s.connected)
                ++linked;
        check(approx(pool, lp_source_points[0]) && linked == 1,
              "an isolated hub adds nothing to the pool: it is the connected hub's points alone");
    }

    // A LINK COUNTS EITHER WAY (Ben, 2026-10-21, NR-1058): a station's own field holds
    // only stations, so it can join the chain only because a CONNECTED road hub's reach
    // covers its tile - and then the line carries the chain to the station down it.
    for (const bool hub : {false, true})
    {
        world w;
        const entity_id body   = make_row_body(w, 60);
        const entity_id nation = add_nation(w, body, 0, 59);
        set_capital(w, nation, tile_at(w, body, 0));
        for (int col = 5; col <= 25; ++col)
            w.rail_track[tile_at(w, body, col)] = nation;
        add_building(w, tile_at(w, body, 5), building_type::railway_station);
        add_building(w, tile_at(w, body, 20), building_type::railway_station);
        if (hub)
            add_hub(w, tile_at(w, body, 3)); // touches the capital (9) and the station at 5 (6)
        const entity_id corp = add_corp(w, "Producer", 100000.0f, nation);
        const entity_id c = add_consumer(w, tile_at(w, body, 20), corp, 10.0f, 100.0f);
        const lp_tick t = resolve_logistic_points(w);
        const lp_building_row* r = row_of(t, c);
        check(r != nullptr && approx(r->coverage, hub ? 1.0f : 0.0f),
              hub ? "a connected road hub covering a station puts the line on the chain, and its far station supplies"
                  : "the same line with no connected source covering it supplies nothing");
    }

    // GENERATION LAYS THE CHAIN: a consumer 25 tiles from the capital, no hub anywhere.
    // One hub reaches 4 unroaded tiles, so covering it takes a chain laid outward.
    {
        world w;
        const entity_id body   = make_row_body(w, 60);
        const entity_id nation = add_nation(w, body, 0, 59);
        set_capital(w, nation, tile_at(w, body, 0));
        const entity_id corp = add_corp(w, "Producer", 100000.0f, nation);
        const entity_id c = add_consumer(w, tile_at(w, body, 25), corp, 10.0f, 100.0f);
        const lp_seed_report rep = seed_logistics_sources(w);
        const lp_tick t = resolve_logistic_points(w);
        const lp_building_row* r = row_of(t, c);
        check(r != nullptr && approx(r->coverage, 1.0f) && rep.unconnectable == 0,
              "generation lays a chain out from the capital to a far consumer and covers it");
        check(rep.hubs_placed >= 2,
              "and it took more than one hub (a chain, not a single isolated one)");
    }

    // THE SEA BRIDGE: the consumer's own nation holds an island across a five-tile strait
    // (columns 20-24 water, and 45-59 so the row's wrap is a wider sea). The road chain
    // reaches the home shore and can go no further; generation lands a home port on the
    // shore NEAREST the island by sea (column 19, 8 away - not the capital tile, 18 away
    // round the wrap) and an island port, then lays the road chain on to the consumer.
    {
        world w;
        const entity_id body   = make_row_body(w, 60);
        for (int col = 20; col <= 24; ++col)
            w.tiles.at(tile_at(w, body, col)).substrate = terrain_substrate::coast;
        for (int col = 45; col <= 59; ++col)
            w.tiles.at(tile_at(w, body, col)).substrate = terrain_substrate::coast;
        const entity_id nation = add_nation(w, body, 0, 59);
        set_capital(w, nation, tile_at(w, body, 0));
        const entity_id corp = add_corp(w, "Producer", 100000.0f, nation);
        const entity_id c = add_consumer(w, tile_at(w, body, 35), corp, 10.0f, 100.0f);
        const lp_seed_report rep = seed_logistics_sources(w);
        const lp_tick t = resolve_logistic_points(w);
        const lp_building_row* r = row_of(t, c);
        std::printf("        (bridge fixture: hubs %d, ports %d, bridged %d, unconnectable %d, cut off %d, coverage %.2f)\n",
                    rep.hubs_placed, rep.ports_placed, rep.islands_bridged, rep.unconnectable,
                    rep.unconnectable_cut_off, r ? static_cast<double>(r->coverage) : -1.0);
        check(r != nullptr && approx(r->coverage, 1.0f) && rep.unconnectable == 0,
              "generation bridges a strait by sea and covers a consumer cut off from the capital");
        check(rep.islands_bridged == 1 && rep.ports_placed == 2,
              "with one bridge: a home port and an island port");
        bool home_at_19 = false;
        for (const auto& [bid, bb] : w.buildings)
            if (bb.type == building_type::port && bb.tile == tile_at(w, body, 19))
                home_at_19 = true;
        check(home_at_19, "the home port stands on the shore nearest the island by sea (column 19)");
    }

    // ISLAND-HOPPING, IN EITHER ID ORDER (cold review): the far island I2 (155-169) is
    // beyond any port's reach of the capital's coast but within reach of I1 (80-94). Its
    // consumer is made FIRST (the lower id), so the first pass tries I2 before I1 exists
    // on the chain and fails; the second pass, after I1 is bridged, bridges I2 from it.
    {
        world w;
        // Two ports are laned only within fifty (Ben, 2026-10-25; BL-1396's reach of 100
        // set the old gaps at 60, which no lane now crosses). I1 sits 40 sea tiles off the
        // capital's coast (in reach), I2 another 40 beyond I1 (in reach of I1, 95 from the
        // capital's shore: no lane), and 170 tiles of sea round the wrap back to column 0.
        const entity_id body = make_row_body(w, 300);
        for (int col = 20; col <= 59; ++col)
            w.tiles.at(tile_at(w, body, col)).substrate = terrain_substrate::coast;
        for (int col = 75; col <= 114; ++col)
            w.tiles.at(tile_at(w, body, col)).substrate = terrain_substrate::coast;
        for (int col = 130; col <= 299; ++col)
            w.tiles.at(tile_at(w, body, col)).substrate = terrain_substrate::coast;
        const entity_id nation = add_nation(w, body, 0, 299);
        set_capital(w, nation, tile_at(w, body, 0));
        const entity_id corp = add_corp(w, "Producer", 100000.0f, nation);
        const entity_id far  = add_consumer(w, tile_at(w, body, 122), corp, 10.0f, 100.0f); // I2, first
        const entity_id near = add_consumer(w, tile_at(w, body, 67), corp, 10.0f, 100.0f);  // I1
        const lp_seed_report rep = seed_logistics_sources(w);
        const lp_tick t = resolve_logistic_points(w);
        const lp_building_row* rf = row_of(t, far);
        const lp_building_row* rn = row_of(t, near);
        check(rf != nullptr && rn != nullptr && approx(rf->coverage, 1.0f) && approx(rn->coverage, 1.0f)
                  && rep.islands_bridged == 2 && rep.unconnectable == 0,
              "island-hopping: the far island is bridged from the near one, whatever order the ids put them in");
    }

    // A SEA TOO WIDE: the island lies 120 tiles of water out (and 100 round the wrap) -
    // beyond a port's reach, which fades to nothing at 100 (BL-1396) - so no bridge is
    // placed and the consumer is counted as cut off, with no dead ports.
    {
        world w;
        const entity_id body = make_row_body(w, 260);
        for (int col = 20; col <= 139; ++col)
            w.tiles.at(tile_at(w, body, col)).substrate = terrain_substrate::coast;
        for (int col = 160; col <= 259; ++col)
            w.tiles.at(tile_at(w, body, col)).substrate = terrain_substrate::coast;
        const entity_id nation = add_nation(w, body, 0, 259);
        set_capital(w, nation, tile_at(w, body, 0));
        const entity_id corp = add_corp(w, "Producer", 100000.0f, nation);
        add_consumer(w, tile_at(w, body, 150), corp, 10.0f, 100.0f);
        const lp_seed_report rep = seed_logistics_sources(w);
        check(rep.unconnectable == 1 && rep.unconnectable_cut_off == 1 && rep.ports_placed == 0,
              "a sea wider than a port's reach: counted as cut off, and no port placed that would deliver nothing");
    }

    // THE PLANNER (BL-1395): the chain lp_plan_chain proposes for a far consumer, built
    // hub by hub, covers it - and it is the same chain generation lays (generation now
    // calls it). An unreachable target is planned as nothing, and a covered one as empty.
    {
        world w;
        const entity_id body   = make_row_body(w, 60);
        const entity_id nation = add_nation(w, body, 0, 59);
        set_capital(w, nation, tile_at(w, body, 0));
        const entity_id corp = add_corp(w, "Producer", 100000.0f, nation);
        const entity_id c = add_consumer(w, tile_at(w, body, 25), corp, 10.0f, 100.0f);
        const auto anywhere = [&](entity_id t) {
            return !is_water(w.tiles.at(t).substrate) && w.tile_to_nation.count(t) != 0;
        };
        lp_reach_memo memo;
        const lp_chain_plan plan = lp_plan_chain(w, memo, nation, body, tile_at(w, body, 25), anywhere);
        check(plan.reachable && plan.tiles.size() >= 2, "the planner proposes a chain of hubs to a far consumer");
        for (const entity_id t : plan.tiles)
            add_hub(w, t);
        const lp_tick t = resolve_logistic_points(w);
        const lp_building_row* r = row_of(t, c);
        check(r != nullptr && approx(r->coverage, 1.0f), "and building exactly that chain covers it");
        lp_reach_memo memo2;
        const lp_chain_plan again = lp_plan_chain(w, memo2, nation, body, tile_at(w, body, 25), anywhere);
        check(again.reachable && again.tiles.empty(), "a covered target plans no hub at all");
    }
    {
        world w;
        const entity_id body = make_row_body(w, 60);
        for (int col = 20; col <= 59; ++col)
            w.tiles.at(tile_at(w, body, col)).substrate = terrain_substrate::coast;
        const entity_id nation = add_nation(w, body, 0, 19);
        set_capital(w, nation, tile_at(w, body, 0));
        // A hub may not stand within four tiles of the capital: the chain cannot start.
        const auto far_only = [&](entity_id t) {
            return !is_water(w.tiles.at(t).substrate) && w.tiles.at(t).grid_x > 4;
        };
        lp_reach_memo memo;
        const lp_chain_plan plan = lp_plan_chain(w, memo, nation, body, tile_at(w, body, 15), far_only);
        check(!plan.reachable && plan.tiles.empty(),
              "a target no legal chain can reach is planned as nothing - no hub that would deliver nothing");
    }

    // THE CHAIN STOPS AT A FRONTIER: the consumer's own nation holds both ends of the row
    // but another nation holds the ground between (both ways round the wrap), so no hub
    // of its nation can carry the chain to it. Left uncovered and counted, not faked.
    {
        world w;
        const entity_id body = make_row_body(w, 60);
        const entity_id a = add_nation(w, body, 0, 29, "Home");
        const entity_id b = add_nation(w, body, 30, 39, "Between");
        for (int col = 40; col <= 49; ++col)
        {
            const entity_id t2 = tile_at(w, body, col);
            w.tile_to_nation[t2] = a;
            w.nations.at(a).tiles.push_back(t2);
        }
        for (int col = 50; col <= 59; ++col)
        {
            const entity_id t2 = tile_at(w, body, col);
            w.tile_to_nation[t2] = b;
            w.nations.at(b).tiles.push_back(t2);
        }
        set_capital(w, a, tile_at(w, body, 0));
        const entity_id corp = add_corp(w, "Producer", 100000.0f, a);
        const entity_id c = add_consumer(w, tile_at(w, body, 45), corp, 10.0f, 100.0f);
        const lp_seed_report rep = seed_logistics_sources(w);
        const lp_tick t = resolve_logistic_points(w);
        const lp_building_row* r = row_of(t, c);
        check(r != nullptr && approx(r->coverage, 0.0f) && rep.unconnectable == 1
                  && rep.unconnectable_cut_off == 1 && rep.ports_placed == 0,
              "a consumer the chain cannot reach across another nation's ground is left uncovered and counted");
    }

    // CONNECTED BACK (the chain to the capital, Ben 2026-10-20/21): a hub touching
    // neither the capital nor a connected source supplies nothing, though it reaches the
    // building; one that touches the capital does; and one touching a CONNECTED hub too.
    {
        world w;
        const entity_id body   = make_row_body(w, 60);
        const entity_id nation = add_nation(w, body, 0, 59);
        set_capital(w, nation, tile_at(w, body, 0));
        add_market(w, body, tile_at(w, body, 50)); // NOT the anchor
        const entity_id corp = add_corp(w, "Producer", 100000.0f, nation);
        add_hub(w, tile_at(w, body, 20));
        const entity_id far = add_consumer(w, tile_at(w, body, 21), corp, 10.0f, 100.0f);
        const lp_tick t = resolve_logistic_points(w);
        const lp_building_row* r = row_of(t, far);
        check(r != nullptr && approx(r->coverage, 0.0f) && approx(r->granted, 0.0f),
              "an isolated hub (no chain back to the capital) supplies nothing");
    }
    {
        world w;
        const entity_id body   = make_row_body(w, 60);
        const entity_id nation = add_nation(w, body, 0, 59);
        set_capital(w, nation, tile_at(w, body, 0));
        add_market(w, body, tile_at(w, body, 50)); // NOT the anchor
        const entity_id corp = add_corp(w, "Producer", 100000.0f, nation);
        add_hub(w, tile_at(w, body, 3)); // 9 from the capital: fading, but touching it
        const entity_id near = add_consumer(w, tile_at(w, body, 5), corp, 10.0f, 100.0f);
        const lp_tick t = resolve_logistic_points(w);
        const lp_building_row* r = row_of(t, near);
        check(r != nullptr && approx(r->coverage, 1.0f) && approx(r->fraction, 1.0f),
              "a hub whose reach touches the capital supplies the building it reaches, in full");
    }
    for (const bool link : {false, true})
    {
        // The hub at 6 is 18 from the capital (beyond its 12) but 9 from the hub at 3,
        // which touches the capital: with that link it is connected, without it isolated.
        world w;
        const entity_id body   = make_row_body(w, 60);
        const entity_id nation = add_nation(w, body, 0, 59);
        set_capital(w, nation, tile_at(w, body, 0));
        add_market(w, body, tile_at(w, body, 50)); // NOT the anchor
        const entity_id corp = add_corp(w, "Producer", 100000.0f, nation);
        if (link)
            add_hub(w, tile_at(w, body, 3));
        add_hub(w, tile_at(w, body, 6));
        const entity_id c = add_consumer(w, tile_at(w, body, 8), corp, 10.0f, 100.0f);
        const lp_tick t = resolve_logistic_points(w);
        const lp_building_row* r = row_of(t, c);
        check(r != nullptr && approx(r->coverage, link ? 1.0f : 0.0f),
              link ? "a hub touching a CONNECTED hub joins the chain and supplies in full"
                   : "the same hub with no link back to the capital supplies nothing");
    }

    // TOP-UP (rule A on the fade): each source carries reach x the request, and the
    // next tops up. Two hubs each at half strength cover the whole request; one does not.
    for (const bool both : {false, true})
    {
        world w;
        const entity_id body   = make_row_body(w, 60);
        const entity_id nation = add_nation(w, body, 0, 59);
        set_capital(w, nation, tile_at(w, body, 10));
        add_market(w, body, tile_at(w, body, 50)); // NOT the anchor
        const entity_id corp = add_corp(w, "Producer", 100000.0f, nation);
        add_hub(w, tile_at(w, body, 7)); // 9 away: half strength
        if (both)
            add_hub(w, tile_at(w, body, 13)); // 9 away the other side: half strength
        const entity_id c = add_consumer(w, tile_at(w, body, 10), corp, 10.0f, 100.0f);
        const lp_tick t = resolve_logistic_points(w);
        const lp_building_row* r = row_of(t, c);
        check(r != nullptr && approx(r->coverage, both ? 1.0f : 0.5f, 1e-3f),
              both ? "two half-strength sources top each other up to the whole request"
                   : "one half-strength source carries half the request");
    }

    // THE QUEUE: when the pool is short, the request inside the falloff is met whole
    // and the one beyond it gets what is left - not both the same thin share. The
    // far request's claim is its routed share (half its need), never more: distance
    // orders the queue and never raises the bill.
    {
        world w;
        const entity_id body   = make_row_body(w, 60);
        const entity_id nation = add_nation(w, body, 0, 59);
        set_capital(w, nation, tile_at(w, body, 10));
        add_market(w, body, tile_at(w, body, 50)); // NOT the anchor
        const entity_id corp = add_corp(w, "Producer", 100000.0f, nation);
        add_hub(w, tile_at(w, body, 10)); // pool lp_source_points[0] = 120
        const entity_id near = add_consumer(w, tile_at(w, body, 10), corp, 10.0f, 100.0f); // need 100, full
        const entity_id far  = add_consumer(w, tile_at(w, body, 13), corp, 10.0f, 100.0f); // need 100, half
        const lp_tick t = resolve_logistic_points(w);
        const lp_building_row* rn = row_of(t, near);
        const lp_building_row* rf = row_of(t, far);
        const float pool = lp_source_points[0];
        check(rn != nullptr && approx(rn->granted, 100.0f, 1e-2f),
              "a short pool meets the request inside the falloff whole (100 of 100)");
        check(rf != nullptr && approx(rf->granted, pool - 100.0f, 1e-2f),
              "and the request beyond it gets what is left (20), not a pro-rata share");
        float total = 0.0f;
        for (const lp_nation_row& n : t.nations)
            if (n.nation == nation)
                total = n.granted[0] + n.granted[1] + n.granted[2];
        check(approx(total, pool, 1e-2f), "the nation's ledger reports exactly what the queue handed out");
    }
}

// L9 - A SHIPMENT DRAWS POINTS AGAIN (BL-1361; LOGISTICS.md § How a tile's points get
// to it, "A shipment draws points again", Ben 2026-10-16): by cargo quantity, one
// point a unit, at the anchor it leaves (its source market's centre), from what the
// march and production LEFT in that ground's nation's pool; the cover there caps the
// share; never refused whole while any is admitted; nobody's ground admits nothing.
void l9_shipment_draws()
{
    std::printf("\n--- L9 a shipment draws what production left, by cargo ---\n");
    const float pool = lp_source_points[0]; // one hub: 120

    // The resolver's answer: pool 120, production claims 100, 20 left for trade.
    {
        world w;
        const entity_id body   = make_row_body(w, 60);
        const entity_id nation = add_nation(w, body, 0, 39); // 40..59 is nobody's
        set_capital(w, nation, tile_at(w, body, 10));
        const entity_id m_near = add_market(w, body, tile_at(w, body, 10)); // full cover
        const entity_id m_fade = add_market(w, body, tile_at(w, body, 13)); // half (L8)
        const entity_id m_none = add_market(w, body, tile_at(w, body, 50)); // nobody's ground
        const entity_id corp = add_corp(w, "Trader", 100000.0f, nation);
        add_hub(w, tile_at(w, body, 10));
        add_consumer(w, tile_at(w, body, 10), corp, 10.0f, 100.0f); // need 100, full
        lp_tick t = resolve_logistic_points(w);
        const float left = pool - 100.0f;
        check(t.resolved, "the resolve marks its tick resolved");
        check(approx(lp_trade_left(t, m_near), left, 1e-3f),
              "what production left (120 - 100 = 20) is what the anchor still admits");
        check(approx(lp_trade_admit(w, t, corp, m_near, 50.0f), left, 1e-3f),
              "a 50-unit cargo is TRIMMED to the 20 the anchor admits, not refused whole");
        check(approx(lp_trade_admit(w, t, corp, m_near, 8.0f), 8.0f, 1e-3f),
              "a cargo inside what is left is admitted whole: one point a unit");
        check(approx(lp_trade_admit(w, t, corp, m_fade, 10.0f), 5.0f, 1e-2f),
              "at a half-cover anchor a 10-unit cargo carries half: the fade caps the share");
        check(lp_trade_admit(w, t, corp, m_none, 10.0f) == 0.0f,
              "an anchor on nobody's ground draws on no pool and admits nothing");
        check(approx(lp_trade_admit(w, t, corp, m_fade, 0.8f), 0.4f, 1e-4f),
              "a sub-unit cargo at a half-cover anchor carries its covered half, not nothing");
        lp_trade_draw(w, t, corp, m_near, 19.5f);
        check(approx(lp_trade_left(t, m_near), 0.5f, 1e-3f), "a drawn shipment comes off the pot");
        check(lp_trade_admit(w, t, corp, m_near, 50.0f) == 0.0f,
              "an anchor's last crumb (0.5) does not make a convoy of a larger cargo");
        check(approx(lp_trade_admit(w, t, corp, m_near, 0.4f), 0.4f, 1e-4f),
              "but a cargo smaller than one unit still goes while the pot holds it");
        float drawn = -1.0f;
        for (const lp_nation_row& n : t.nations)
            if (n.nation == nation)
                drawn = n.trade_drawn;
        check(approx(drawn, 19.5f, 1e-3f), "the nation's row records what shipments drew");
    }

    // Under a SHARE RULE each class keeps what it did not spend: state 1/2, champion
    // 1/2 of 120 (the nation's one firm is its champion); the champion's consumer needs
    // 100, takes its 60 and 40 spilled from the state's half, so the 20 left is the
    // STATE's, and the champion's shipment admits none.
    {
        world w;
        const entity_id body   = make_row_body(w, 60);
        const entity_id nation = add_nation(w, body, 0, 59);
        set_capital(w, nation, tile_at(w, body, 10));
        auto& rule = w.nations.at(nation).lp_shares;
        rule.set   = true;
        rule.share = {0.5f, 0.5f, 0.0f};
        const entity_id m    = add_market(w, body, tile_at(w, body, 10));
        const entity_id firm = add_corp(w, "Firm", 100000.0f, nation);
        add_hub(w, tile_at(w, body, 10));
        add_consumer(w, tile_at(w, body, 10), firm, 10.0f, 100.0f);
        const lp_tick t = resolve_logistic_points(w);
        check(lp_trade_admit(w, t, firm, m, 10.0f) == 0.0f,
              "a share rule: the champion spent its pot (and the spill), so its shipment admits none");
        check(approx(lp_trade_admit(w, t, nation, m, 50.0f), pool - 100.0f, 1e-3f),
              "the state's unspent 20 stays the state's to ship");
    }

    // SUPPLY, PRODUCTION, TRADE: a supply claim of 50 and a consumer of 50 against 120
    // leave a shipment 20.
    {
        world w;
        const entity_id body   = make_row_body(w, 60);
        const entity_id nation = add_nation(w, body, 0, 59);
        set_capital(w, nation, tile_at(w, body, 10));
        const entity_id m    = add_market(w, body, tile_at(w, body, 10));
        const entity_id corp = add_corp(w, "Trader", 100000.0f, nation);
        add_hub(w, tile_at(w, body, 10));
        add_consumer(w, tile_at(w, body, 10), corp, 5.0f, 100.0f); // need 50
        // BL-1843 (LP cost model): a unit's supply no longer claims on the pool - it pays a
        // bill (`bill_unit_supplies`) - so production alone draws it here (row rewritten).
        const lp_tick t = resolve_logistic_points(w);
        check(approx(lp_trade_admit(w, t, corp, m, 100.0f), pool - 50.0f, 1e-3f),
              "production draws the pool and a shipment draws what it left (70); no unit claims on it (BL-1843)");
    }

    // Through the one place a shipment is committed: trimmed, drawn, then refused with
    // the refusal named and nothing mutated.
    {
        world w;
        const entity_id body   = make_row_body(w, 60);
        const entity_id nation = add_nation(w, body, 0, 59);
        set_capital(w, nation, tile_at(w, body, 10));
        const entity_id a = add_market(w, body, tile_at(w, body, 10));
        const entity_id b = add_market(w, body, tile_at(w, body, 30));
        for (const entity_id m : {a, b})
        {
            market_component& mc = w.markets.at(m);
            mc.base_price[0] = 1.0f;
            mc.price         = mc.base_price;
        }
        w.markets.at(a).inventory[0] = 100.0f;
        const entity_id corp = add_corp(w, "Trader", 100000.0f, nation);
        add_hub(w, tile_at(w, body, 10));
        add_consumer(w, tile_at(w, body, 10), corp, 10.0f, 100.0f); // leaves 20
        recipe_registry reg;
        convoy_leg leg;
        leg.viable = true;
        leg.mode   = convoy_mode::land;
        leg.cost   = 5.0f;
        economy_report rep; // unresolved: the commit resolves it
        bool  refused = false;
        float sent    = 0.0f;
        const bool ok = commit_trade_shipment(w, reg, rep, corp, a, b, 0, 50.0f, leg, &refused, &sent);
        check(ok && approx(sent, pool - 100.0f, 1e-3f) && !refused,
              "a 50-unit trade sends the 20 the anchor admits");
        check(w.convoys.size() == 1 && approx(w.convoys.front().cargo_qty, sent, 1e-4f),
              "and the convoy carries exactly that");
        check(approx(w.nations.at(corp).treasury, 100000.0f - 5.0f * (sent / 50.0f), 1e-2f),
              "a trimmed cargo pays its share of the haul and no more");
        const float shelf = w.markets.at(a).inventory[0];
        const float bal   = w.nations.at(corp).treasury;
        refused = false;
        const bool again = commit_trade_shipment(w, reg, rep, corp, a, b, 0, 10.0f, leg, &refused, &sent);
        check(!again && refused, "with the pot spent the next shipment is refused, for want of points");
        check(w.convoys.size() == 1 && w.markets.at(a).inventory[0] == shelf
                  && w.nations.at(corp).treasury == bal,
              "and the refusal mutates nothing");
    }
}

// L10 -- EVERY PORT LAYS LANES, AND A PORT'S POINTS RIDE THEM (Ben, 2026-10-25;
// LOGISTICS.md § 4b "Every port lays lanes", § One pool "Points ride the lanes"). A
// standing port is joined by a sea lane to every other standing port within fifty water
// tiles (the any-water measure, lp_sea_walk), and its field is the lane network: laned
// water, landing only on a port's tile.
namespace l10 {

/// A 300-wide row: P1 land at 0, sea 1-39, P2 land at 40, sea 41-99, P3 land at 100,
/// sea 101-299 (round the wrap back to P1). P1-P2 are 40 apart (laned); P2-P3 60 (not);
/// P1-P3 199 round the wrap (not). @p p4: also a land tile at 70 (sea either side).
struct row_world
{
    world w;
    entity_id body = null_entity, p1 = null_entity, p2 = null_entity, p3 = null_entity;
};

void make(row_world& r, bool land_at_70)
{
    r.body = make_row_body(r.w, 300);
    for (int col = 0; col < 300; ++col)
        if (col != 0 && col != 40 && col != 100 && !(land_at_70 && col == 70))
            r.w.tiles.at(tile_at(r.w, r.body, col)).substrate = terrain_substrate::coast;
    r.p1 = add_building(r.w, tile_at(r.w, r.body, 0), building_type::port);
    r.p2 = add_building(r.w, tile_at(r.w, r.body, 40), building_type::port);
    r.p3 = add_building(r.w, tile_at(r.w, r.body, 100), building_type::port);
}

bool laned(world& w, entity_id body, int from, int to)
{
    for (int c = from; c <= to; ++c)
        if (w.tiles.at(tile_at(w, body, c)).lane_level == 0)
            return false;
    return true;
}

bool unlaned(world& w, entity_id body, int from, int to)
{
    for (int c = from; c <= to; ++c)
        if (w.tiles.at(tile_at(w, body, c)).lane_level != 0)
            return false;
    return true;
}

std::vector<std::uint8_t> lanes_of(world& w, entity_id body)
{
    std::vector<std::uint8_t> out;
    for (const entity_id t : body_tile_grid(w, body))
        out.push_back(w.tiles.at(t).lane_level);
    return out;
}

} // namespace l10

void l10_port_lanes()
{
    std::printf("\n--- L10 every port lays lanes; a port's points ride them ---\n");
    using namespace l10;

    // 1. Pairs within fifty are laned; beyond fifty are not.
    row_world a;
    make(a, false);
    const port_lane_stats st = lay_all_port_lanes(a.w);
    std::printf("        (row: ports %d, pairs %d, laid %d, unreachable %d, tiles added %d)\n",
                st.ports, st.pairs, st.laid, st.unreachable, st.tiles_added);
    check(laned(a.w, a.body, 1, 39) && st.laid == 1 && st.pairs == 1,
          "two ports 40 water tiles apart are joined by a sea lane over every tile between");
    check(unlaned(a.w, a.body, 41, 99) && unlaned(a.w, a.body, 101, 299),
          "ports 60 apart, and 199 round the wrap, are beyond fifty: no lane");

    // 2. A port's field lies on lanes only, and lands only on a port's tile.
    {
        const auto f = lp_distance_field(a.w, a.body, lp_network::sea, {tile_at(a.w, a.body, 0)});
        bool on_lanes = true;
        for (const auto& [t, d] : f)
        {
            (void)d;
            const tile_component& tc = a.w.tiles.at(t);
            const bool port_tile = t == tile_at(a.w, a.body, 0) || t == tile_at(a.w, a.body, 40)
                                || t == tile_at(a.w, a.body, 100);
            if (is_water(tc.substrate) ? tc.lane_level == 0 : !port_tile)
                on_lanes = false;
        }
        const auto it2 = f.find(tile_at(a.w, a.body, 40));
        check(on_lanes && !f.empty(), "a port's field lies on laned water and port tiles only");
        check(it2 != f.end() && approx(it2->second, 40.0f) && lp_reach(lp_network::sea, it2->second) >= 1.0f,
              "the port reaches the other port along the lane, at full strength (40)");
        check(f.count(tile_at(a.w, a.body, 299)) == 0 && f.count(tile_at(a.w, a.body, 100)) == 0,
              "open water no lane crosses, and the port beyond fifty, are not in its field");
        const auto f2 = lp_distance_field(a.w, a.body, lp_network::sea, {tile_at(a.w, a.body, 40)});
        check(f2.count(tile_at(a.w, a.body, 41)) == 0 && f2.count(tile_at(a.w, a.body, 0)) == 1,
              "from P2 too: the lane west to P1, nothing on the unlaned sea east");
    }

    // 3. A port COMPLETED IN PLAY lays its lanes (advance_construction_to, completion day).
    row_world b;
    make(b, true);
    lay_all_port_lanes(b.w);
    const entity_id p4 = add_building(b.w, tile_at(b.w, b.body, 70), building_type::port);
    {
        building_component& pb = b.w.buildings.at(p4);
        pb.ticks_remaining     = 1;
        pb.days_remaining      = 10;
        pb.build_rate_permille = 1000;
        pb.build_paid_days     = 10;
        b.w.construction_quarter_day = 0;
    }
    check(unlaned(b.w, b.body, 41, 69) && unlaned(b.w, b.body, 71, 99),
          "a port under construction lays no lane");
    b.w.lp_sea_fields[tile_at(b.w, b.body, 40)] = {}; // a cached port field, stale after a lane
    const recipe_registry reg = make_registry(1.0f, 0.1f);
    advance_construction_to(b.w, reg, 10);
    check(b.w.buildings.at(p4).ticks_remaining == 0, "the port completes on day 10");
    check(laned(b.w, b.body, 41, 69) && laned(b.w, b.body, 71, 99),
          "on completion it is laned to both ports within fifty (P2 30 west, P3 30 east)");
    {
        const auto f = lp_distance_field(b.w, b.body, lp_network::sea, {tile_at(b.w, b.body, 40)});
        const auto i4 = f.find(tile_at(b.w, b.body, 70));
        check(i4 != f.end() && approx(i4->second, 30.0f) && f.count(tile_at(b.w, b.body, 100)) == 0,
              "P2's field reaches the new port along its lane (30); a landing ends the walk, so P3 "
              "is the new port's to reach (the chain joins them)");
        check(b.w.lp_sea_fields.empty(), "and the cached port fields went stale with the lane");
    }

    // 4. Every lane, and the in-play completion, repeat run to run.
    {
        row_world a2;
        make(a2, false);
        lay_all_port_lanes(a2.w);
        row_world b2;
        make(b2, true);
        lay_all_port_lanes(b2.w);
        const entity_id q4 = add_building(b2.w, tile_at(b2.w, b2.body, 70), building_type::port);
        building_component& qb = b2.w.buildings.at(q4);
        qb.ticks_remaining = 1; qb.days_remaining = 10; qb.build_rate_permille = 1000; qb.build_paid_days = 10;
        b2.w.construction_quarter_day = 0;
        advance_construction_to(b2.w, reg, 10);
        check(lanes_of(a.w, a.body) == lanes_of(a2.w, a2.body) && lanes_of(b.w, b.body) == lanes_of(b2.w, b2.body),
              "the same lanes, tile for tile, run to run");
    }

    // 5. A two-dimensional sea: two ports about 17 tiles apart across open water, with a
    //    current-priced cardinal walk. Laned, and the field on lanes only.
    {
        world w;
        const entity_id bd = w.create_entity();
        { body_component bc{}; bc.grid_width = 40; bc.grid_height = 20; w.bodies[bd] = bc; }
        std::vector<entity_id> g(800);
        for (int y = 0; y < 20; ++y)
            for (int x = 0; x < 40; ++x)
            {
                const entity_id t = w.create_entity();
                tile_component tc{}; tc.body = bd; tc.grid_x = x; tc.grid_y = y;
                const bool land = x < 3 || x > 36;
                tc.substrate = land ? terrain_substrate::sedimentary : terrain_substrate::ocean;
                tc.cover = terrain_cover::grass;
                w.tiles[t] = tc;
                g[static_cast<std::size_t>(y * 40 + x)] = t;
            }
        // P1 on the west shore at (2, 4); P2 on a one-tile islet at (14, 14).
        w.tiles.at(g[14 * 40 + 14]).substrate = terrain_substrate::sedimentary;
        const entity_id q1 = add_building(w, g[4 * 40 + 2], building_type::port);
        const entity_id q2 = add_building(w, g[14 * 40 + 14], building_type::port);
        (void)q1; (void)q2;
        port_lane_trace tr;
        const port_lane_stats s2 = lay_all_port_lanes(w, &tr);
        bool path_sea = !tr.lanes.empty();
        for (const auto& ln : tr.lanes)
            for (const int idx : ln.path)
                if (!is_sea(w.tiles.at(g[static_cast<std::size_t>(idx)]).substrate))
                    path_sea = false;
        check(s2.laid == 1 && path_sea, "2-D: the pair is laned, over the sea only");
        const auto f = lp_distance_field(w, bd, lp_network::sea, {g[4 * 40 + 2]});
        bool on_lanes = true;
        for (const auto& [t, d] : f)
        {
            (void)d;
            const tile_component& tc = w.tiles.at(t);
            if (is_water(tc.substrate) ? tc.lane_level == 0 : (t != g[4 * 40 + 2] && t != g[14 * 40 + 14]))
                on_lanes = false;
        }
        check(on_lanes && f.count(g[14 * 40 + 14]) == 1,
              "2-D: the field reaches the islet's port along the lane, and lies on lanes only");
    }

    // 6. The routed flow is painted on the LANE TILES between two ports of one chain: the
    //    capital on P1's tile, a consumer on P2's tile across 30 tiles of laned water.
    {
        world w;
        const entity_id body = make_row_body(w, 120);
        for (int col = 11; col <= 40; ++col)
            w.tiles.at(tile_at(w, body, col)).substrate = terrain_substrate::coast;
        for (int col = 62; col <= 119; ++col)
            w.tiles.at(tile_at(w, body, col)).substrate = terrain_substrate::coast;
        const entity_id nation = add_nation(w, body, 0, 119);
        set_capital(w, nation, tile_at(w, body, 10));
        add_building(w, tile_at(w, body, 10), building_type::port);
        add_building(w, tile_at(w, body, 41), building_type::port);
        const entity_id corp = add_corp(w, "Producer", 100000.0f, nation);
        const entity_id c = add_consumer(w, tile_at(w, body, 41), corp, 10.0f, 100.0f);
        lay_all_port_lanes(w);
        const lp_tick t = resolve_logistic_points(w);
        const lp_building_row* r = row_of(t, c);
        check(r != nullptr && approx(r->coverage, 1.0f), "a consumer on a laned port's tile is covered through the chain");
        lp_reach_memo memo;
        const auto flow = lp_route_flow(w, memo, t, nation, body);
        bool painted = true;
        for (int col = 11; col <= 40; ++col)
        {
            const auto it = flow.find(tile_at(w, body, col));
            if (it == flow.end() || !(it->second.requested > 0.0f))
                painted = false;
        }
        check(painted, "its routed flow lies on every lane tile between the two ports (field_walk_back over the lane)");
    }

    // 7. LAKES (Ben, 2026-10-25, NR-1061): two ports on one lake, 30 lake tiles apart, no
    //    sea anywhere. They are laned over the lake, and each one's field covers the other.
    //    A third lake, 60 lake tiles off the second port, is beyond fifty: no lane.
    {
        world w;
        const entity_id body = make_row_body(w, 200);
        for (int col = 1; col <= 30; ++col)
            w.tiles.at(tile_at(w, body, col)).substrate = terrain_substrate::lake;
        for (int col = 32; col <= 91; ++col)
            w.tiles.at(tile_at(w, body, col)).substrate = terrain_substrate::lake;
        add_building(w, tile_at(w, body, 0), building_type::port);
        add_building(w, tile_at(w, body, 31), building_type::port);
        add_building(w, tile_at(w, body, 92), building_type::port);
        const port_lane_stats ls = lay_all_port_lanes(w);
        std::printf("        (lake: pairs %d, laid %d, over a lake %d, unreachable %d)\n",
                    ls.pairs, ls.laid, ls.lake_laid, ls.unreachable);
        check(laned(w, body, 1, 30) && ls.lake_laid == 1 && ls.laid == 1,
              "two lake ports 30 apart are laned over the lake");
        check(unlaned(w, body, 32, 91), "a lake port 61 water tiles off is beyond fifty: no lane");
        const auto f = lp_distance_field(w, body, lp_network::sea, {tile_at(w, body, 0)});
        const auto it = f.find(tile_at(w, body, 31));
        check(it != f.end() && approx(it->second, 31.0f) && lp_reach(lp_network::sea, it->second) >= 1.0f,
              "a lake port's field rides the lake lane and covers the other lake port at full strength");
        check(f.count(tile_at(w, body, 92)) == 0, "and not the lake port beyond fifty");
    }
}

// ---------------------------------------------------------------------------
// L11 - BL-1456 (Ben, 2026-10-29; LOGISTICS.md § A unit draws off the road, up to 8
// tiles from it). A unit's request is PAID AT THE CLOSEST ROAD of its own nation's
// network - its own tile on the network, else the nearest tile the network reaches
// within 8 steps over crossable land, ties to the lowest tile id - and served by THAT
// tile's cover. More than 8 steps from any, it draws nothing.
//
// Every fixture is a 40-wide single row: in a row the only crossable sides are E and
// W, so steps are column differences (the wrap is 40 round, far past every bound).
// Tiles are created in column order, so a lower column is a lower tile id.
// ---------------------------------------------------------------------------

namespace {

/// Lay a tier-1 road east along @p body's row from column @p from to @p to.
void lay_row_road(world& w, entity_id body, int from, int to)
{
    const int east = hex_side_for_offset(1, 0, /*odd_row=*/false);
    for (int c = from; c < to; ++c)
        lay_road_edge(w, tile_at(w, body, c), east, 1);
}

int column_of(world& w, entity_id tile)
{
    const auto it = w.tiles.find(tile);
    return it == w.tiles.end() ? -1 : it->second.grid_x;
}

} // namespace

void l11_offroad_draw()
{
    std::printf("\n-- L11  BL-1456: a unit draws off the road, up to 8 tiles from it --\n");
    const recipe_registry reg = make_registry(/*march_pts=*/1.0f, /*credit=*/0.0f, /*food=*/0.01f);

    // (a) ON THE ROAD: scored at its own tile. A hub at column 4, a road 4..10; one unit
    // on the hub, one on the road's far end.
    {
        world w;
        const entity_id body   = make_row_body(w, 40);
        const entity_id nation = add_nation(w, body, 0, 39);
        add_hub(w, tile_at(w, body, 4));
        lay_row_road(w, body, 4, 10);
        const entity_id on_hub  = add_unit(w, nation, tile_at(w, body, 4));
        const entity_id on_road = add_unit(w, nation, tile_at(w, body, 10));
        const lp_tick t = preview_supply_bills(w, reg, collect_supply_claims(w, reg));
        const lp_supply_row* a = supply_row(t, on_hub);
        const lp_supply_row* b = supply_row(t, on_road);
        check(a && a->paid_tile == a->tile && a->draw_steps == 0 && share_of(t, on_hub) == 1000,
              "on the hub's tile: paid at its own tile, 0 steps, share 1000");
        check(b && b->paid_tile == b->tile && b->draw_steps == 0 && share_of(t, on_road) == 1000,
              "on the road 6 steps out: paid at its own tile, 0 steps, full cover");
        lp_reach_memo memo;
        int steps = -2;
        check(unit_supply_draw_tile(w, memo, nation, tile_at(w, body, 10), lp_offroad_draw_steps, &steps)
                  == tile_at(w, body, 10) && steps == 0,
              "unit_supply_draw_tile answers the same on its own");
    }

    // (b) THREE OFF: the closest road, ties to the lowest id. Two roads of one nation:
    // hub A at 4 with road 4..10, hub B at 22 with road 16..22 (each end 6 road steps
    // from its hub, so both are reached at full strength). A unit at 13 is 3 steps
    // from both column 10 and column 16 - the tie goes to 10, the lower id; a unit at 14
    // is 2 from 16 and 4 from 10, so the nearer wins whatever its id.
    {
        world w;
        const entity_id body   = make_row_body(w, 40);
        const entity_id nation = add_nation(w, body, 0, 39);
        add_hub(w, tile_at(w, body, 4));
        add_hub(w, tile_at(w, body, 22));
        lay_row_road(w, body, 4, 10);
        lay_row_road(w, body, 16, 22);
        const entity_id tie  = add_unit(w, nation, tile_at(w, body, 13));
        const entity_id near = add_unit(w, nation, tile_at(w, body, 14));
        const lp_tick t = preview_supply_bills(w, reg, collect_supply_claims(w, reg));
        const lp_supply_row* a = supply_row(t, tie);
        const lp_supply_row* b = supply_row(t, near);
        std::printf("        tie: paid col %d at %d steps, cover %.3f, share %d; near: paid col %d at %d steps\n",
                    a ? column_of(w, a->paid_tile) : -1, a ? a->draw_steps : -9, a ? a->cover : -1.0f,
                    share_of(t, tie), b ? column_of(w, b->paid_tile) : -1, b ? b->draw_steps : -9);
        check(a && a->paid_tile == tile_at(w, body, 10) && a->draw_steps == 3,
              "3 tiles off, equidistant from columns 10 and 16: paid at 10, the lower tile id");
        check(a && approx(a->cover, 1.0f) && share_of(t, tie) == 1000,
              "and served by column 10's own cover (6 road steps from its hub: full), whole");
        check(b && b->paid_tile == tile_at(w, body, 16) && b->draw_steps == 2,
              "2 from column 16 and 4 from column 10: paid at the nearer, 16, though its id is higher");
        check(a && approx(a->need, 0.5f), "the request is still its supplies' quantity (50 x 0.01), charged there");
    }

    // (c) EXACTLY 8 IS SERVED, 9 DRAWS NOTHING. Hub at 0, road 0..2.
    {
        world w;
        const entity_id body   = make_row_body(w, 40);
        const entity_id nation = add_nation(w, body, 0, 39);
        add_hub(w, tile_at(w, body, 0));
        lay_row_road(w, body, 0, 2);
        const entity_id eight = add_unit(w, nation, tile_at(w, body, 10));
        const entity_id nine  = add_unit(w, nation, tile_at(w, body, 11));
        const lp_tick t = preview_supply_bills(w, reg, collect_supply_claims(w, reg));
        const lp_supply_row* a = supply_row(t, eight);
        const lp_supply_row* b = supply_row(t, nine);
        std::printf("        8 off: paid col %d, share %d; 9 off: paid %s, cover %.3f, share %d\n",
                    a ? column_of(w, a->paid_tile) : -1, share_of(t, eight),
                    (b && b->paid_tile == null_entity) ? "none" : "SOME", b ? b->cover : -1.0f,
                    share_of(t, nine));
        check(a && a->paid_tile == tile_at(w, body, 2) && a->draw_steps == 8 && share_of(t, eight) == 1000,
              "exactly 8 tiles off: served, at the road's end (column 2), whole");
        check(b && b->paid_tile == null_entity && b->draw_steps == -1 && approx(b->cover, 0.0f)
                  && share_of(t, nine) == 0,
              "9 tiles off: no paid tile, cover 0, share 0 - past its roads");
        const lp_nation_row* r = nation_row(t, nation);
        check(r && approx(r->supply_claim, 1.0f) && approx(r->supply_granted, 0.5f),
              "the nation's row: both asked (1.0), only the one within 8 was granted (0.5)");
        lp_reach_memo memo;
        int steps = -2;
        check(unit_supply_draw_tile(w, memo, nation, tile_at(w, body, 11), 32, &steps)
                  == tile_at(w, body, 2) && steps == 9,
              "a wider bound (the lens's display search) finds the same road at 9 steps");
    }

    // (d) ANOTHER NATION'S ROAD DOES NOT COUNT. A holds 0..19 with a lone hub at 0 (no
    // road); B holds 20..39 with a hub at 25 and a road 22..28. A unit of A at 19 is 3
    // steps from B's road and 19 from its own hub: it draws nothing. B's unit at 18, 4
    // off, draws at B's road.
    {
        world w;
        const entity_id body = make_row_body(w, 40);
        const entity_id a_n  = add_nation(w, body, 0, 19, "A");
        const entity_id b_n  = add_nation(w, body, 20, 39, "B");
        add_hub(w, tile_at(w, body, 0));
        add_hub(w, tile_at(w, body, 25));
        lay_row_road(w, body, 22, 28);
        const entity_id ua = add_unit(w, a_n, tile_at(w, body, 19));
        const entity_id ub = add_unit(w, b_n, tile_at(w, body, 18));
        const lp_tick t = preview_supply_bills(w, reg, collect_supply_claims(w, reg));
        const lp_supply_row* a = supply_row(t, ua);
        const lp_supply_row* b = supply_row(t, ub);
        check(a && a->paid_tile == null_entity && share_of(t, ua) == 0,
              "3 tiles from another nation's road, 19 from its own hub: draws nothing");
        check(b && b->paid_tile == tile_at(w, body, 22) && b->draw_steps == 4,
              "while that road's own nation's unit, 4 off, is paid there");
        const lp_nation_row* br = nation_row(t, b_n);
        check(br && approx(br->supply_claim, 0.5f), "and B's pool carries only B's request");
    }

    // (e) A WATER GAP IS NOT CROSSABLE LAND. Hub at 0, road 0..3, a unit at 8 (5 off).
    // With columns 5 and 6 water it has no land path within 8 (round the wrap is 32).
    {
        const auto paid = [&](bool water) {
            world w;
            const entity_id body   = make_row_body(w, 40);
            const entity_id nation = add_nation(w, body, 0, 39);
            add_hub(w, tile_at(w, body, 0));
            lay_row_road(w, body, 0, 3);
            if (water)
                for (int c = 5; c <= 6; ++c)
                    w.tiles.at(tile_at(w, body, c)).substrate = terrain_substrate::coast;
            const entity_id u = add_unit(w, nation, tile_at(w, body, 8));
            const lp_tick t = preview_supply_bills(w, reg, collect_supply_claims(w, reg));
            const lp_supply_row* s = supply_row(t, u);
            return s ? column_of(w, s->paid_tile) : -2;
        };
        const int dry = paid(false), wet = paid(true);
        std::printf("        dry: paid col %d; across water: paid col %d\n", dry, wet);
        check(dry == 3, "over dry land, 5 off: paid at the road's end (column 3)");
        check(wet == -1, "with a water gap between: no land path within 8, nothing paid");
    }

    // (f) TWO RUNS, BYTE-IDENTICAL. A scenario mixing every case above, resolved in two
    // independently built worlds; every supply row compared field by field, bitwise.
    {
        const auto run = []() {
            const recipe_registry r = make_registry(1.0f, 0.0f, 0.01f);
            world w;
            const entity_id body = make_row_body(w, 40);
            const entity_id a_n  = add_nation(w, body, 0, 19, "A");
            const entity_id b_n  = add_nation(w, body, 20, 39, "B");
            const entity_id hub  = add_hub(w, tile_at(w, body, 4));
            w.buildings.at(hub).supply_factor_permille = 20; // 2.4 points: a short pool
            add_hub(w, tile_at(w, body, 30));
            lay_row_road(w, body, 4, 10);
            lay_row_road(w, body, 24, 30);
            for (int c : {4, 7, 13, 18, 19, 21, 27, 35})
                add_unit(w, c < 20 ? a_n : b_n, tile_at(w, body, c), 100);
            return preview_supply_bills(w, r, collect_supply_claims(w, r)).supplies;
        };
        const std::vector<lp_supply_row> x = run(), y = run();
        bool same = x.size() == y.size() && !x.empty();
        for (std::size_t i = 0; same && i < x.size(); ++i)
            same = x[i].unit == y[i].unit && x[i].nation == y[i].nation && x[i].tile == y[i].tile
                && x[i].paid_tile == y[i].paid_tile && x[i].draw_steps == y[i].draw_steps
                && std::memcmp(&x[i].need, &y[i].need, sizeof(float)) == 0
                && std::memcmp(&x[i].cover, &y[i].cover, sizeof(float)) == 0
                && std::memcmp(&x[i].granted, &y[i].granted, sizeof(float)) == 0
                && x[i].share_permille == y[i].share_permille;
        int paid = 0;
        for (const lp_supply_row& s : x)
            if (s.paid_tile != null_entity)
                ++paid;
        std::printf("        %zu rows, %d paid somewhere\n", x.size(), paid);
        check(same, "two independent runs resolve every supply row bit for bit alike");
    }

    // (g) THE LENS'S SHORTCUT IS ROUTING'S ANSWER. `lp_reached_tiles` (the set the lens
    // builds once per miss) holds a tile exactly when `lp_route_to` says reached, and
    // the predicate form of the search, fed that set, pays every unit tile at the same
    // road and step count as the routed form. A short-pool, two-nation row with an
    // unconnected hub (B's at 30, off its capital's chain) so "reached" is not trivial.
    {
        world w;
        const entity_id body = make_row_body(w, 40);
        const entity_id a_n  = add_nation(w, body, 0, 19, "A");
        const entity_id b_n  = add_nation(w, body, 20, 39, "B");
        w.nations.at(a_n).capital_tile = tile_at(w, body, 4);
        w.nations.at(b_n).capital_tile = tile_at(w, body, 22);
        add_hub(w, tile_at(w, body, 4));
        add_hub(w, tile_at(w, body, 22));
        add_hub(w, tile_at(w, body, 36)); // B's, not tied to B's capital
        lay_row_road(w, body, 4, 12);
        lay_row_road(w, body, 22, 26);
        lay_row_road(w, body, 33, 38);
        int set_agree = 0, set_total = 0, walk_agree = 0, walk_total = 0;
        for (const entity_id n : {a_n, b_n})
        {
            lp_reach_memo memo;
            const std::unordered_set<entity_id> reach = lp_reached_tiles(w, memo, n, body);
            for (int c = 0; c < 40; ++c)
            {
                const entity_id t = tile_at(w, body, c);
                ++set_total;
                if ((reach.count(t) != 0) == lp_route_to(w, memo, n, body, t).reached)
                    ++set_agree;
                int s1 = -9, s2 = -9;
                const entity_id p1 = unit_supply_draw_tile(w, memo, n, t, 32, &s1);
                const entity_id p2 = unit_supply_draw_tile(
                    w, [&](entity_id x) { return reach.count(x) != 0; }, t, 32, &s2);
                ++walk_total;
                if (p1 == p2 && s1 == s2)
                    ++walk_agree;
            }
        }
        std::printf("        reached set agrees on %d/%d tiles; the two searches on %d/%d\n",
                    set_agree, set_total, walk_agree, walk_total);
        check(set_agree == set_total, "lp_reached_tiles holds a tile exactly when lp_route_to says reached");
        check(walk_agree == walk_total, "the predicate search over that set pays every tile as the routed one does");
    }
}

int main()
{
    std::printf("=== logistic_points_harness (BL-1352, LP_ONE_SYSTEM) ===\n");

    l1_one_system();
    l2_granted_draw();
    l3_short_pool_grants_a_share();
    l4_whose_pool();
    l5_contention_order();
    l6_supply_claims_first();
    l7_reach_by_tier_and_rail();
    l8_routed_requests();
    l9_shipment_draws();
    l10_port_lanes();
    l11_offroad_draw();

    std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
