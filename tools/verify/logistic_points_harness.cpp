// ---------------------------------------------------------------------------
// Headless Logistic Points harness (BL-1352, LP_ONE_SYSTEM; BL-1445 supply draw)
// No SDL / Lua / ImGui — builds over the world/* logic alone.
// ---------------------------------------------------------------------------
// LOGISTICS.md § Logistic Points is the authority (BL-1843, Ben 2026-12-06): Logistic
// Points are a COST, not a capacity. § A unit pays its haul from the nearest road holds
// the unit rule under test: a unit pays the haul of its supplies, by weight, from its
// market centre by road to the nearest road of its nation within 6 tiles, then the
// off-road leg; a purse short of the bill pays a share (paid / billed); movement pays
// nothing. The pool rows below L1/L7/L10 still read the vestigial pool fields.
//
//   L1  ONE SYSTEM: a city makes NO points (LOGISTICS.md, "Cities make none"),
//       a running hub does, and a nation's pool is exactly its sources' points.
//   L2  A unit on its road is billed weight x the route's rate, paid whole (share
//       1000), recorded on the nation's row and debited; its march pays nothing.
//   L3  A purse short of the bill pays a share (paid / billed, per-mille), spent to
//       zero; the march moves regardless; a hair-short purse reads 1000.
//   L4  WHERE AND WHOSE: no road, a unit past 6, the invader (billed on its own
//       roads, its own purse), an ownerless unit, a zero bill.
//   L5  CONTENTION for a short purse in ascending unit id, identically twice.
//   L6  A march adds nothing to the bill; nothing carries over between ticks.
//   L7  Road-tier reach fields and rail lines (the vestigial pool fields; the rail
//       fade rows retired); the sea measure.
//   L8  THE SEEDING FOR THE BILL: every consumer has a haul route, islands bridged by
//       a port pair, a frontier no strand; the chain planner (still read by the
//       war-hub grant). Pool coverage of production retired.
//   L9  A TRADE PAYS ITS BILL: nothing trimmed for points; refused only by solvency.
//   L10 Every port lays lanes.
//   L11 OFF THE ROAD (BL-1843): a unit is paid from the nearest road tile of its
//       nation within 6 steps, the off-road leg priced; 6 off is fed and 7 is not;
//       another nation's road does not count; a water gap; two runs agree bit for bit.
//
// The process exits non-zero if any assertion FAILs.

#include "world/economy_system.hpp"
#include "world/logistic_points.hpp"
#include "world/logistics.hpp"
#include "world/lp_bill.hpp"      // BL-1843: the haul bill, its loading and haul weights
#include "world/market_clearing.hpp" // BL-1843: k_offroad_leg_per_tile, market_for_tile
#include "world/recipe_registry.hpp"
#include "world/road_generation.hpp" // L10: every port lays lanes (Ben, 2026-10-25)
#include "world/river_generation.hpp" // hex_side_for_offset - L7 lays its roads by side
#include "world/stance.hpp"
#include "world/supply_system.hpp" // BL-1361: commit_trade_shipment, convoy_leg
#include "world/world.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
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

/// BL-1843: a market whose centre stands on @p centre - what a unit's haul is billed from.
entity_id add_bill_market(world& w, entity_id body, entity_id centre)
{
    const entity_id m = w.create_entity();
    market_component mc{};
    mc.body        = body;
    mc.centre_tile = centre;
    w.markets[m]   = mc;
    return m;
}

void lay_row_road(world& w, entity_id body, int from, int to); // below, before L11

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
// L2 - BL-1843 (LP cost model; LOGISTICS.md § A unit pays its haul from the nearest road):
// a unit on a road of its nation's network pays its supply BILL whole - quantity x haul
// weight x the haul's rate, from its market centre - charged and recorded; its march pays
// nothing.
// ---------------------------------------------------------------------------

/// The haul weight of @p u's supplies, read independently of the bill pass: each good's
/// authored draw per head x heads x its haul weight (`lp_haul_weight`).
float supplies_weight(const recipe_registry& reg, int heads)
{
    float wsum = 0.0f;
    const unit_upkeep_params& up = reg.military().upkeep;
    for (std::size_t r = 0; r < resource_count; ++r)
        wsum += static_cast<float>(heads) * up.goods_per_head[r] * lp_haul_weight(static_cast<resource_type>(r));
    return wsum;
}

void l2_granted_draw()
{
    std::printf("\n-- L2  a unit on its road: its supply bill paid whole, charged, recorded; the march pays nothing --\n");

    world w;
    const entity_id body   = make_row_body(w, 10);
    const entity_id nation = add_nation(w, body, 0, 9);
    lay_row_road(w, body, 2, 3);                  // a road edge 2-3: column 2 is a road of its network
    add_bill_market(w, body, tile_at(w, body, 2)); // the market centre on the unit's tile
    const entity_id corp = add_corp(w, "Mover", 1.0f, nation); // a purse well over the bill, small enough
    const entity_id unit = add_unit(w, corp, tile_at(w, body, 2), /*count=*/50); // for float to see it move
    order_along_row(w, unit, body, 2, 0); // west, off the road

    const recipe_registry reg = make_registry(/*march_pts=*/2.0f, /*credit=*/0.1f, /*food=*/0.01f);
    const float balance_before = w.nations.at(corp).treasury;
    const float weight = supplies_weight(reg, 50);
    const float owed   = weight * lp_bill_loading; // on the centre: the loading alone

    const supply_tick_result t = supply_tick(w, reg);

    const lp_supply_row* s = supply_row(t.lp, unit);
    std::printf("        bill %.6f (owed %.6f), cover %.3f, paid %.6f, share %d\n",
                s ? s->need : -1.0f, owed, s ? s->cover : -1.0f, s ? s->granted : -1.0f, share_of(t.lp, unit));
    check(approx(weight, 0.5f * lp_haul_weight(resource_type::food_rations), 1e-6f) && weight > 0.0f,
          "the haul weight is its supplies' quantity (50 heads x 0.01 rations) x the rations' haul weight");
    check(s != nullptr && owed > 0.0f && approx(s->need, owed, 1e-6f),
          "the bill is that weight x the haul's rate - on its market centre, the loading alone");
    check(s != nullptr && approx(s->cover, 1.0f) && approx(s->granted, s->need, 1e-7f) && share_of(t.lp, unit) == 1000,
          "on a road of its nation's network, a purse that holds it pays the bill whole: share 1000");
    const lp_nation_row* r = nation_row(t.lp, nation);
    check(r != nullptr && s != nullptr && approx(r->supply_claim, s->need, 1e-7f) && approx(r->supply_granted, s->need, 1e-7f),
          "the nation's row records the bill and what it paid, in credits");
    const float paid = balance_before - w.nations.at(corp).treasury;
    check(s != nullptr && approx(paid, s->need, 1e-5f),
          "the treasury is debited exactly the bill (a sink), and nothing for the march");
    check(w.units.at(unit).position == tile_at(w, body, 0),
          "the march moved two plains tiles in the day and paid nothing for them");
}

// ---------------------------------------------------------------------------
// L3 - a purse short of the bill pays a SHARE (paid / billed); the march is untouched
// ---------------------------------------------------------------------------

void l3_short_pool_grants_a_share()
{
    std::printf("\n-- L3  a short purse: the bill paid at a share; the march moves anyway --\n");

    world w;
    const entity_id body   = make_row_body(w, 12);
    const entity_id nation = add_nation(w, body, 0, 11);
    lay_row_road(w, body, 8, 9);
    add_bill_market(w, body, tile_at(w, body, 8));
    const entity_id corp = add_corp(w, "Short", 1000.0f, nation);
    const entity_id unit = add_unit(w, corp, tile_at(w, body, 8), /*count=*/200);
    order_along_row(w, unit, body, 8, 2);

    const recipe_registry reg = make_registry(/*march_pts=*/3.0f, /*credit=*/0.0f, /*food=*/0.01f);
    // The bill, read on a preview with the whole purse (nothing charged).
    const lp_tick whole = preview_supply_bills(w, reg, collect_supply_claims(w, reg));
    const lp_supply_row* ws = supply_row(whole, unit);
    const float bill = ws != nullptr ? ws->need : 0.0f;
    w.nations.at(nation).treasury = 0.6f * bill; // a purse holding 60% of it
    const supply_tick_result t = supply_tick(w, reg);

    const lp_supply_row* s = supply_row(t.lp, unit);
    std::printf("        bill %.6f, paid %.6f, share %d\n",
                s ? s->need : -1.0f, s ? s->granted : -1.0f, share_of(t.lp, unit));
    check(s != nullptr && bill > 0.0f && approx(s->need, bill, 1e-7f) && approx(s->granted, 0.6f * bill, 1e-6f * std::max(1.0f, bill)),
          "a purse short of the bill pays what it holds - 0.6 of it, not refused whole");
    check(share_of(t.lp, unit) == 600, "the paid share is 600 per-mille: the 40% unpaid is a shortage");
    check(w.nations.at(nation).treasury >= 0.0f && w.nations.at(nation).treasury < 1e-6f * std::max(1.0f, bill),
          "and the purse is spent to nothing, never into debt");
    check(w.units.at(unit).position == tile_at(w, body, 5),
          "the march is not refused: three tiles on a purse already spent on supply");

    // A payment a float HAIR under the whole bill reads as whole (cold review): a purse one
    // ulp short of the bill must give 1000, not 999 for ever.
    {
        world h;
        const entity_id hb = make_row_body(h, 6);
        const entity_id hn = add_nation(h, hb, 0, 5);
        lay_row_road(h, hb, 0, 1);
        add_bill_market(h, hb, tile_at(h, hb, 0));
        const entity_id hu = add_unit(h, hn, tile_at(h, hb, 0), /*count=*/100);
        const recipe_registry hr = make_registry(1.0f, 0.0f, /*food=*/0.012f);
        const lp_tick hw = preview_supply_bills(h, hr, collect_supply_claims(h, hr));
        const lp_supply_row* hws = supply_row(hw, hu);
        const float hbill = hws != nullptr ? hws->need : 0.0f;
        h.nations.at(hn).treasury = std::nextafter(hbill, 0.0f);
        const lp_tick ht = preview_supply_bills(h, hr, collect_supply_claims(h, hr));
        const lp_supply_row* hs = supply_row(ht, hu);
        std::printf("        hair: bill %.9f, paid %.9f, share %d\n",
                    hs ? hs->need : -1.0f, hs ? hs->granted : -1.0f, share_of(ht, hu));
        check(hbill > 0.0f && hs != nullptr && hs->granted < hs->need && share_of(ht, hu) == 1000,
              "a payment within 1e-5 of the bill reads 1000, not 999");
    }
}

// ---------------------------------------------------------------------------
// L4 - where the bill is read, and whose purse pays it
// ---------------------------------------------------------------------------

void l4_whose_pool()
{
    std::printf("\n-- L4  billed from the unit's own road, paid by its own nation --\n");

    // (a) A nation with NO ROAD bills nothing - its unit is past its roads - and the unit
    // still marches. A market centre stands, so the missing road is the only cause.
    {
        world w;
        const entity_id body   = make_row_body(w, 8);
        const entity_id nation = add_nation(w, body, 0, 7); // ground held, no road on it
        add_city(w, tile_at(w, body, 3));                   // and a city, which is no road
        add_hub(w, tile_at(w, body, 3));                    // nor is a depot standing off the road
        add_bill_market(w, body, tile_at(w, body, 3));
        const entity_id corp = add_corp(w, "Roadless", 10000.0f, nation);
        const entity_id unit = add_unit(w, corp, tile_at(w, body, 1));
        order_along_row(w, unit, body, 1, 5);
        const recipe_registry reg = make_registry(1.0f, 0.1f);
        const supply_tick_result t = supply_tick(w, reg);
        const lp_supply_row* s = supply_row(t.lp, unit);
        check(share_of(t.lp, unit) == 0 && s != nullptr && s->paid_tile == null_entity && approx(s->cover, 0.0f),
              "a nation with no road feeds its unit nothing: past its roads, share 0");
        check(w.units.at(unit).position == tile_at(w, body, 2), "and the unit marches all the same");
    }

    // (b) PAST THE ROADS, UNFED. Its own nation's road 0-1 and its centre at 0; a unit 10
    // tiles out (east; 14 round the wrap) is more than 6 from it, one on the road is not.
    {
        world w;
        const entity_id body   = make_row_body(w, 24);
        const entity_id nation = add_nation(w, body, 0, 2); // columns 3..23 belong to nobody
        lay_row_road(w, body, 0, 1);
        add_bill_market(w, body, tile_at(w, body, 0));
        const entity_id corp = add_corp(w, "Expedition", 10000.0f, nation);
        const entity_id far  = add_unit(w, corp, tile_at(w, body, 10)); // out in the wilderness
        const entity_id home = add_unit(w, corp, tile_at(w, body, 0));  // on its road
        order_along_row(w, far, body, 10, 13);
        const recipe_registry reg = make_registry(/*march_pts=*/2.0f, /*credit=*/0.0f);
        const supply_tick_result t = supply_tick(w, reg);
        const lp_supply_row* s = supply_row(t.lp, far);
        check(s != nullptr && approx(s->cover, 0.0f) && share_of(t.lp, far) == 0,
              "a unit more than 6 tiles from any road of its network is fed nothing (cover 0, share 0)");
        check(share_of(t.lp, home) == 1000, "while one on its road is fed whole");
        check(w.units.at(far).position == tile_at(w, body, 12),
              "the far unit is not stranded: it marches two tiles, and pays nothing for them");
    }

    // (c) AN INVADER IS FED FROM ITS OWN ROADS. Two nations, a road and a centre each; the
    // invader stands on the defender's road (no war: the tile is not its to occupy). The
    // defender's road is no road of the attacker's, and the attacker's own is 10 tiles off
    // (19 round the wrap): the attacker's unit is unfed, and the defender pays nothing.
    {
        world w;
        const entity_id body     = make_row_body(w, 30);
        const entity_id attacker = add_nation(w, body, 0, 5,  "Attacker");
        const entity_id defender = add_nation(w, body, 6, 11, "Defender");
        lay_row_road(w, body, 0, 1);   // attacker's
        lay_row_road(w, body, 10, 11); // defender's
        add_bill_market(w, body, tile_at(w, body, 0));
        add_bill_market(w, body, tile_at(w, body, 11));
        const entity_id corp = add_corp(w, "Invader", 10000.0f, attacker);
        const entity_id unit = add_unit(w, corp, tile_at(w, body, 11)); // on the defender's road
        const recipe_registry reg = make_registry(/*march_pts=*/2.0f, /*credit=*/0.0f);
        const supply_tick_result t = supply_tick(w, reg);
        const lp_nation_row* ar = nation_row(t.lp, attacker);
        const lp_nation_row* dr = nation_row(t.lp, defender);
        check(share_of(t.lp, unit) == 0 && ar != nullptr && approx(ar->supply_granted, 0.0f),
              "the invader is fed only from the ATTACKER's roads, which do not reach it");
        check(dr == nullptr || (approx(dr->supply_granted, 0.0f) && approx(dr->supply_claim, 0.0f)),
              "and the defender's treasury pays nothing - an invasion is not funded by its victim");
    }

    // (d) An OWNERLESS unit - no nation - has no purse.
    {
        world w;
        const entity_id body = make_row_body(w, 8);
        add_nation(w, body, 0, 7);
        lay_row_road(w, body, 0, 1);
        add_bill_market(w, body, tile_at(w, body, 0));
        const entity_id unit = add_unit(w, /*corp=*/null_entity, tile_at(w, body, 0));
        const recipe_registry reg = make_registry(1.0f, 0.1f);
        const lp_tick t = preview_supply_bills(w, reg, collect_supply_claims(w, reg));
        check(share_of(t, unit) == 0, "a unit belonging to nobody has no purse to pay its bill");
        check(t.nations.empty() || approx(t.nations.front().supply_granted, 0.0f),
              "and no one else's purse pays it");
    }

    // (e) A bill of ZERO is paid whole - nothing hauled, nothing short.
    {
        world w;
        const entity_id body   = make_row_body(w, 8);
        const entity_id nation = add_nation(w, body, 0, 7); // no road at all
        const entity_id unit   = add_unit(w, nation, tile_at(w, body, 3));
        const recipe_registry reg = make_registry(1.0f, 0.1f, /*food=*/0.0f);
        const lp_tick t = preview_supply_bills(w, reg, collect_supply_claims(w, reg));
        check(share_of(t, unit) == 1000, "a unit whose supplies weigh nothing has share 1000, even unreached");
    }
}

// ---------------------------------------------------------------------------
// L5 - contention for a short purse resolves in ascending unit id, reproducibly
// ---------------------------------------------------------------------------

void l5_contention_order()
{
    std::printf("\n-- L5  contention: a short purse pays in ascending unit id, twice alike --\n");

    // Two units of one nation on its road (the centre), each billed b; the purse holds 1.2 b.
    const auto run = [](int* out_low, int* out_high, float* out_bill) {
        world w;
        const entity_id body   = make_row_body(w, 10);
        const entity_id nation = add_nation(w, body, 0, 9);
        lay_row_road(w, body, 0, 1);
        add_bill_market(w, body, tile_at(w, body, 0));
        const entity_id lo = add_unit(w, nation, tile_at(w, body, 0), 100);
        const entity_id hi = add_unit(w, nation, tile_at(w, body, 0), 100);
        const recipe_registry reg = make_registry(/*march_pts=*/2.0f, /*credit=*/0.0f, 0.01f);
        const lp_tick whole = preview_supply_bills(w, reg, collect_supply_claims(w, reg));
        const lp_supply_row* s = supply_row(whole, lo);
        const float b = s != nullptr ? s->need : 0.0f;
        w.nations.at(nation).treasury = 1.2f * b;
        const lp_tick t = preview_supply_bills(w, reg, collect_supply_claims(w, reg));
        *out_low  = share_of(t, lo);
        *out_high = share_of(t, hi);
        *out_bill = b;
        const lp_nation_row* r = nation_row(t, nation);
        return r != nullptr ? r->supply_granted : -1.0f;
    };

    int lo1 = 0, hi1 = 0, lo2 = 0, hi2 = 0;
    float b1 = 0.0f, b2 = 0.0f;
    const float g1 = run(&lo1, &hi1, &b1);
    const float g2 = run(&lo2, &hi2, &b2);
    std::printf("        lower id share %d, higher id share %d, paid %.6f of a purse of %.6f\n", lo1, hi1, g1, 1.2f * b1);
    check(b1 > 0.0f && lo1 == 1000 && hi1 == 200, "the lower id is paid whole (1000), the higher the 0.2 left (200)");
    check(approx(g1, 1.2f * b1, 1e-6f * std::max(1.0f, b1)), "and the purse is spent exactly");
    check(lo1 == lo2 && hi1 == hi2 && g1 == g2 && b1 == b2, "two independent runs of the same scenario resolve identically");
}

// ---------------------------------------------------------------------------
// L6 - a march adds nothing to the bill; nothing carries over
// ---------------------------------------------------------------------------
// BL-1843 RETIRED the old L6 subject ("a unit's supply claims FIRST on the pool, before
// production's fraction"): the pool rations nothing, so there is no queue for a supply claim
// to jump (LOGISTICS.md: "Guns and butter compete in credits"). What stays of it is the
// march's half: movement pays nothing (§ A unit pays its haul, "Movement pays nothing").

void l6_supply_claims_first()
{
    std::printf("\n-- L6  a march adds nothing to the bill; no carry-over --\n");

    const auto build = [](world& w, bool marching, entity_id* out_unit) {
        const entity_id body   = make_row_body(w, 10);
        const entity_id nation = add_nation(w, body, 0, 9);
        lay_row_road(w, body, 0, 1);
        add_bill_market(w, body, tile_at(w, body, 0));
        (void)add_corp(w, "Producer", 100000.0f, nation);
        *out_unit = add_unit(w, nation, tile_at(w, body, 0), /*count=*/300);
        if (marching)
            order_along_row(w, *out_unit, body, 0, 6);
    };
    const recipe_registry reg = make_registry(/*march_pts=*/12.0f, /*credit=*/0.0f, /*food=*/0.01f);
    const auto bill_of = [](const lp_tick& t, entity_id u, float* paid) {
        const lp_supply_row* s = supply_row(t, u);
        *paid = s != nullptr ? s->granted : -1.0f;
        return s != nullptr ? s->need : -1.0f;
    };

    world standing; entity_id us = null_entity;
    build(standing, false, &us);
    const float t0 = standing.nations.begin()->second.treasury;
    const supply_tick_result ts = supply_tick(standing, reg);
    world marching; entity_id um = null_entity;
    build(marching, true, &um);
    const supply_tick_result tm = supply_tick(marching, reg);
    float ps = 0.0f, pm = 0.0f;
    const float bs = bill_of(ts.lp, us, &ps), bm = bill_of(tm.lp, um, &pm);
    float spent_s = 0.0f, spent_m = 0.0f;
    for (const auto& [nid, nc] : standing.nations) spent_s += t0 - nc.treasury;
    for (const auto& [nid, nc] : marching.nations) spent_m += t0 - nc.treasury;
    std::printf("        bill standing %.6f, marching %.6f; spent %.6f vs %.6f; the marcher at column %d\n",
                bs, bm, spent_s, spent_m, marching.tiles.at(marching.units.at(um).position).grid_x);
    check(bs > 0.0f && std::memcmp(&bs, &bm, sizeof bs) == 0 && std::memcmp(&ps, &pm, sizeof ps) == 0
              && approx(spent_s, spent_m, 1e-6f) && marching.tiles.at(marching.units.at(um).position).grid_x != 0,
          "a march adds nothing: the marching unit's world bills and pays exactly the standing one's, and it moved");

    // NO CARRY-OVER: a second, identically built world in the same process.
    world repeat; entity_id ur = null_entity;
    build(repeat, true, &ur);
    const supply_tick_result tr = supply_tick(repeat, reg);
    float pr = 0.0f;
    const float br = bill_of(tr.lp, ur, &pr);
    check(std::memcmp(&br, &bm, sizeof br) == 0 && std::memcmp(&pr, &pm, sizeof pr) == 0,
          "the identical scenario run again bills the identical amount: a rate, not a stock");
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
    // Retired (BL-1843, LOGISTICS.md § Rail: a hub at each end): rail has no reach and no fade -
    // the 24-step "fading" and 31-step "beyond 20 + 8" rows; the rail route is lp_bill_fixture B5/B6.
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

    // Retired (BL-1843): "no capital on the body, a lone hub supplies in full" - pool coverage
    // of production is gone (LOGISTICS.md § Logistic Points: nothing is rationed).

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

    // Retired (BL-1843): "a connected road hub puts the line on the chain" and its no-hub twin -
    // the chain to the capital is replaced (LOGISTICS.md § Logistic Points); a station is a hub
    // at each end of a rail leg (§ Rail: a hub at each end), lp_bill_fixture B5/B6.

    // BL-1843 (LP cost model): THE SEEDING LAYS FOR THE BILL (LOGISTICS.md § What generation
    // must provide). The pool chain to every consumer is retired: a far consumer with a
    // market at the capital is given its capital's depot and NO chain (no registry here, so
    // no depot for the bill either), and it has a haul route - nothing is stranded.
    {
        world w;
        const entity_id body   = make_row_body(w, 60);
        const entity_id nation = add_nation(w, body, 0, 59);
        set_capital(w, nation, tile_at(w, body, 0));
        add_market(w, body, tile_at(w, body, 0));
        const entity_id corp = add_corp(w, "Producer", 100000.0f, nation);
        (void)add_consumer(w, tile_at(w, body, 25), corp, 10.0f, 100.0f);
        const lp_seed_report rep = seed_logistics_sources(w);
        check(rep.stranded == 0 && rep.stranded_wading == 0 && rep.routed == 1 && rep.no_route == 0,
              "the seeding leaves a far consumer with a haul route to its centre (nothing stranded)");
        check(rep.hubs_placed == 1 && rep.depots_for_bill == 0,
              "and lays only the capital's depot: no pool chain out to the consumer");
    }

    // THE SEA BRIDGE, FOR THE BILL (NR-1349: "No consumer is stranded by geography"): the
    // consumer's own nation holds an island across a five-tile strait (columns 20-24 water,
    // and 45-59 so the row's wrap is a wider sea), its market centre at the capital. Its
    // route wades the strait on foot; the seeding lands a home port on the shore NEAREST the
    // island by sea (column 19, not the capital round the wrap) and an island port, and the
    // route goes by sea.
    {
        world w;
        const entity_id body   = make_row_body(w, 60);
        for (int col = 20; col <= 24; ++col)
            w.tiles.at(tile_at(w, body, col)).substrate = terrain_substrate::coast;
        for (int col = 45; col <= 59; ++col)
            w.tiles.at(tile_at(w, body, col)).substrate = terrain_substrate::coast;
        const entity_id nation = add_nation(w, body, 0, 59);
        set_capital(w, nation, tile_at(w, body, 0));
        add_market(w, body, tile_at(w, body, 0));
        const entity_id corp = add_corp(w, "Producer", 100000.0f, nation);
        (void)add_consumer(w, tile_at(w, body, 35), corp, 10.0f, 100.0f);
        const lp_seed_report rep = seed_logistics_sources(w);
        std::printf("        (bridge fixture: hubs %d, ports %d, bridged %d, stranded %d, still wading %d)\n",
                    rep.hubs_placed, rep.ports_placed, rep.islands_bridged, rep.stranded, rep.stranded_wading);
        check(rep.stranded == 0 && rep.stranded_wading == 0 && rep.islands_bridged == 1 && rep.ports_placed == 2,
              "the seeding bridges a strait the haul would wade with a port pair, and the route goes by sea");
        bool home_at_19 = false;
        for (const auto& [bid, bb] : w.buildings)
            if (bb.type == building_type::port && bb.tile == tile_at(w, body, 19))
                home_at_19 = true;
        check(home_at_19, "the home port stands on the shore nearest the island by sea (column 19)");
    }

    // TWO ISLANDS, IN EITHER ID ORDER: the far island's consumer is made first. The bill's
    // sea leg prices any crossing the water joins, so each island is bridged to the
    // capital's shore directly - no stepping stone, no second pass. The capital (and its
    // market) stands at column 5, inland: the home ground's west shore (column 0, the sea
    // round the row's wrap) is the far island's only direct water to home, and a capital's
    // depot standing on it would leave that shore no tile to take a port (with the capital on
    // column 0 the far island stays wading - reported, BL-1843 harness rows).
    {
        world w;
        const entity_id body = make_row_body(w, 300);
        for (int col = 20; col <= 59; ++col)
            w.tiles.at(tile_at(w, body, col)).substrate = terrain_substrate::coast;
        for (int col = 75; col <= 114; ++col)
            w.tiles.at(tile_at(w, body, col)).substrate = terrain_substrate::coast;
        for (int col = 130; col <= 299; ++col)
            w.tiles.at(tile_at(w, body, col)).substrate = terrain_substrate::coast;
        const entity_id nation = add_nation(w, body, 0, 299);
        set_capital(w, nation, tile_at(w, body, 5));
        add_market(w, body, tile_at(w, body, 5));
        const entity_id corp = add_corp(w, "Producer", 100000.0f, nation);
        (void)add_consumer(w, tile_at(w, body, 122), corp, 10.0f, 100.0f); // the far island, first
        (void)add_consumer(w, tile_at(w, body, 67), corp, 10.0f, 100.0f);  // the near one
        const lp_seed_report rep = seed_logistics_sources(w);
        std::printf("        (two islands: hubs %d, ports %d, bridged %d, routed %d, no route %d, stranded %d, still wading %d; ports at",
                    rep.hubs_placed, rep.ports_placed, rep.islands_bridged, rep.routed, rep.no_route,
                    rep.stranded, rep.stranded_wading);
        for (const auto& [bid, bb] : w.buildings)
            if (bb.type == building_type::port)
                std::printf(" %d", w.tiles.at(bb.tile).grid_x);
        std::printf(")\n");
        check(rep.islands_bridged == 2 && rep.stranded == 0 && rep.stranded_wading == 0,
              "two islands are each bridged, whatever order the ids put them in, and neither wades");
    }

    // A WIDE SEA IS STILL BRIDGED: the island lies 120 tiles of water out. The bill's sea leg
    // has no range, so the port pair stands and nothing wades.
    {
        world w;
        const entity_id body = make_row_body(w, 260);
        for (int col = 20; col <= 139; ++col)
            w.tiles.at(tile_at(w, body, col)).substrate = terrain_substrate::coast;
        for (int col = 160; col <= 259; ++col)
            w.tiles.at(tile_at(w, body, col)).substrate = terrain_substrate::coast;
        const entity_id nation = add_nation(w, body, 0, 259);
        set_capital(w, nation, tile_at(w, body, 0));
        add_market(w, body, tile_at(w, body, 0));
        const entity_id corp = add_corp(w, "Producer", 100000.0f, nation);
        add_consumer(w, tile_at(w, body, 150), corp, 10.0f, 100.0f);
        const lp_seed_report rep = seed_logistics_sources(w);
        check(rep.islands_bridged == 1 && rep.ports_placed == 2 && rep.stranded == 0 && rep.stranded_wading == 0,
              "a sea wider than the old port reach is bridged all the same: the bill prices the crossing");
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

    // A FRONTIER IS NO STRAND (BL-1843): the consumer's own nation holds both ends of the row
    // and another nation the ground between. The bill's route walks any nation's dry ground
    // off-road, so the consumer has a haul route over land - routed, no port laid.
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
        add_market(w, body, tile_at(w, body, 0));
        const entity_id corp = add_corp(w, "Producer", 100000.0f, a);
        (void)add_consumer(w, tile_at(w, body, 45), corp, 10.0f, 100.0f);
        const lp_seed_report rep = seed_logistics_sources(w);
        check(rep.stranded == 0 && rep.stranded_wading == 0 && rep.ports_placed == 0,
              "a consumer past another nation's ground has a haul route over land: nothing stranded, no port");
    }

    // CONNECTED BACK (the chain to the capital, Ben 2026-10-20/21) is retired by BL-1843: the
    // three "supplies" rows (isolated hub, a hub touching the capital, a hub touching a
    // connected hub) read pool coverage of production, which no longer exists - a building
    // pays its bill and produces whole (LOGISTICS.md § Logistic Points). Retired below.
    // Also retired with it: TOP-UP ("two half-strength sources top each other up") and THE
    // QUEUE ("a short pool meets the request inside the falloff whole", "the request beyond
    // it gets what is left", "the nation's ledger reports what the queue handed out") - the
    // pool and its queue are gone; a short PURSE is the share rule (L3, L5).
}

// L9 - A TRADE PAYS ITS BILL; NOTHING IS TRIMMED FOR POINTS (BL-1843; LOGISTICS.md § Logistic
// Points: "a cost, not a capacity"; § Rail: "Trades pay the same bill, the market centre standing
// as the producing tile"). The pot a shipment drew from what production left (BL-1361) is
// retired with the pool: its rows - the anchor's pot, the trimmed cargo, the half-cover share,
// the sub-unit crumb, the share rule's state and champion pots, and "supply, production, trade"
// - are gone. What a shipment must still do: send the cargo the shelf holds, whole; pay the
// leg's priced haul (its `cost` IS the bill, `price_trade_leg`) out of the trader's purse now;
// and be refused - mutating nothing - only by the solvency gate, never "for want of points".
void l9_shipment_draws()
{
    std::printf("\n--- L9 a trade pays its haul bill and is never trimmed for points (BL-1843) ---\n");
    const auto scene = [](world& w, entity_id& body, entity_id& a, entity_id& b, entity_id& corp, float purse) {
        body = make_row_body(w, 60);
        const entity_id nation = add_nation(w, body, 0, 59);
        set_capital(w, nation, tile_at(w, body, 10));
        a = add_market(w, body, tile_at(w, body, 10));
        b = add_market(w, body, tile_at(w, body, 30));
        for (const entity_id m : {a, b})
        {
            market_component& mc = w.markets.at(m);
            mc.base_price[0] = 1.0f;
            mc.price         = mc.base_price;
        }
        w.markets.at(a).inventory[0] = 100.0f;
        corp = add_corp(w, "Trader", purse, nation);
        add_hub(w, tile_at(w, body, 10));
        add_consumer(w, tile_at(w, body, 10), corp, 10.0f, 100.0f); // a producer the old pot served first
    };
    convoy_leg leg;
    leg.viable = true;
    leg.mode   = convoy_mode::land;
    leg.cost   = 5.0f;
    {
        world w;
        entity_id body, a, b, corp;
        scene(w, body, a, b, corp, 100000.0f);
        recipe_registry reg;
        economy_report rep;
        bool  refused = false;
        float sent    = 0.0f;
        const bool ok = commit_trade_shipment(w, reg, rep, corp, a, b, 0, 50.0f, leg, &refused, &sent);
        check(ok && approx(sent, 50.0f, 1e-4f) && !refused,
              "a 50-unit trade sends all 50: no pot trims it (the old anchor admitted 20)");
        check(w.convoys.size() == 1 && approx(w.convoys.front().cargo_qty, 50.0f, 1e-4f)
                  && approx(w.convoys.front().cost_paid, leg.cost, 1e-5f),
              "and the convoy carries exactly that, its haul the leg's whole priced bill");
        check(approx(w.nations.at(corp).treasury, 100000.0f - leg.cost, 1e-2f),
              "the purse pays the haul bill now (the purchase at the clear)");
        refused = false;
        const bool again = commit_trade_shipment(w, reg, rep, corp, a, b, 0, 10.0f, leg, &refused, &sent);
        check(again && !refused && approx(sent, 10.0f, 1e-4f) && w.convoys.size() == 2,
              "a second shipment goes too: there is no pot to spend, so none is refused for want of points");
    }
    {
        // The one refusal left: a purse short of the haul plus the purchase (5 + 50 x 1).
        world w;
        entity_id body, a, b, corp;
        scene(w, body, a, b, corp, 54.0f);
        recipe_registry reg;
        economy_report rep;
        bool  refused = false;
        float sent    = -1.0f;
        const float shelf = w.markets.at(a).inventory[0];
        const bool ok = commit_trade_shipment(w, reg, rep, corp, a, b, 0, 50.0f, leg, &refused, &sent);
        check(!ok && !refused && w.convoys.empty() && w.markets.at(a).inventory[0] == shelf
                  && w.nations.at(corp).treasury == 54.0f && rep.purchases.empty(),
              "a purse short of the haul and the purchase ships nothing, and the refusal mutates nothing");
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
    // BL-1843 (LP cost model; LOGISTICS.md § A unit pays its haul from the nearest road, Ben
    // 2026-12-06): "A unit may stand up to 6 tiles from a road of its nation's network ...
    // The 6 replaces the 8-tile off-road draw." Its supplies pay the whole walk - the centre
    // to the nearest road tile, then the off-road leg at the § 3b rate.
    std::printf("\n-- L11  a unit is hauled to off the road, up to 6 tiles from it --\n");
    const recipe_registry reg = make_registry(/*march_pts=*/1.0f, /*credit=*/0.0f, /*food=*/0.01f);

    // (a) ON THE ROAD: hauled to its own tile. A road 4..10, the market centre at 4; one unit
    // on the centre, one on the road's far end.
    {
        world w;
        const entity_id body   = make_row_body(w, 40);
        const entity_id nation = add_nation(w, body, 0, 39);
        w.nations.at(nation).treasury = 1.0f; // a purse that holds its bills
        add_hub(w, tile_at(w, body, 4));
        lay_row_road(w, body, 4, 10);
        add_bill_market(w, body, tile_at(w, body, 4));
        const entity_id on_hub  = add_unit(w, nation, tile_at(w, body, 4));
        const entity_id on_road = add_unit(w, nation, tile_at(w, body, 10));
        const lp_tick t = preview_supply_bills(w, reg, collect_supply_claims(w, reg));
        const lp_supply_row* a = supply_row(t, on_hub);
        const lp_supply_row* b = supply_row(t, on_road);
        check(a && a->paid_tile == a->tile && a->draw_steps == 0 && share_of(t, on_hub) == 1000,
              "on the centre's road tile: hauled to its own tile, 0 steps, share 1000");
        check(b && b->paid_tile == b->tile && b->draw_steps == 0 && share_of(t, on_road) == 1000,
              "on the road 6 steps out: hauled to its own tile, 0 steps, paid whole");
        check(a && b && b->need > a->need,
              "the road's far end pays the longer haul: its bill is the larger");
        lp_reach_memo memo;
        int steps = -2;
        check(unit_supply_draw_tile(w, memo, nation, tile_at(w, body, 10), lp_offroad_draw_steps, &steps)
                  == tile_at(w, body, 10) && steps == 0,
              "unit_supply_draw_tile answers the same on its own");
    }

    // (b) THREE OFF: the closest road, ties to the lowest id. Two roads of one nation, 4..10
    // and 16..22, the centre at 4. A unit at 13 is 3 steps from both column 10 and column 16 -
    // the tie goes to 10, the lower id; a unit at 14 is 2 from 16 and 4 from 10, so the nearer
    // wins whatever its id. A third unit stands ON column 10, so the off-road leg's price can
    // be read: the same route, plus three steps at the § 3b rate.
    {
        world w;
        const entity_id body   = make_row_body(w, 40);
        const entity_id nation = add_nation(w, body, 0, 39);
        w.nations.at(nation).treasury = 1.0f; // a purse that holds its bills
        lay_row_road(w, body, 4, 10); // no depot on either: every road tile uncut (factor 1)
        lay_row_road(w, body, 16, 22);
        add_bill_market(w, body, tile_at(w, body, 4));
        const entity_id tie  = add_unit(w, nation, tile_at(w, body, 13));
        const entity_id near = add_unit(w, nation, tile_at(w, body, 14));
        const entity_id on10 = add_unit(w, nation, tile_at(w, body, 10));
        const lp_tick t = preview_supply_bills(w, reg, collect_supply_claims(w, reg));
        const lp_supply_row* a = supply_row(t, tie);
        const lp_supply_row* b = supply_row(t, near);
        const lp_supply_row* o = supply_row(t, on10);
        std::printf("        tie: paid col %d at %d steps, cover %.3f, share %d; near: paid col %d at %d steps\n",
                    a ? column_of(w, a->paid_tile) : -1, a ? a->draw_steps : -9, a ? a->cover : -1.0f,
                    share_of(t, tie), b ? column_of(w, b->paid_tile) : -1, b ? b->draw_steps : -9);
        check(a && a->paid_tile == tile_at(w, body, 10) && a->draw_steps == 3,
              "3 tiles off, equidistant from columns 10 and 16: hauled to 10, the lower tile id");
        check(a && approx(a->cover, 1.0f) && share_of(t, tie) == 1000,
              "and fed whole there: within 6 of its road, a haul route, the bill paid");
        check(b && b->paid_tile == tile_at(w, body, 16) && b->draw_steps == 2,
              "2 from column 16 and 4 from column 10: hauled to the nearer, 16, though its id is higher");
        // The off-road leg: the unit at 13 and the one on 10 share the route from the centre to
        // column 10 (no depot covers it, so factor 1 either way); the leg adds three steps of
        // plains at k_offroad_leg_per_tile each, billed at the rate on its haul weight.
        const float weight = supplies_weight(reg, 50);
        const float leg    = 3.0f * k_offroad_leg_per_tile * tile_traversal_cost(w.tiles.at(tile_at(w, body, 13)));
        const float extra  = (a && o) ? a->need - o->need : -1.0f;
        std::printf("        off-road leg: bill %.6f vs %.6f on the road, extra %.6f, owed %.6f\n",
                    a ? a->need : -1.0f, o ? o->need : -1.0f, extra, weight * lp_bill_rate * leg);
        check(a && o && weight > 0.0f && approx(extra, weight * lp_bill_rate * leg, 1e-5f),
              "the off-road leg is billed on top: three steps at the § 3b rate, uncut (an uncovered link)");
    }

    // (c) EXACTLY 6 IS FED, 7 IS NOT. A road 0..2, the centre at 0.
    {
        world w;
        const entity_id body   = make_row_body(w, 40);
        const entity_id nation = add_nation(w, body, 0, 39);
        w.nations.at(nation).treasury = 1.0f; // a purse that holds its bills
        add_hub(w, tile_at(w, body, 0));
        lay_row_road(w, body, 0, 2);
        add_bill_market(w, body, tile_at(w, body, 0));
        const entity_id six   = add_unit(w, nation, tile_at(w, body, 8));
        const entity_id seven = add_unit(w, nation, tile_at(w, body, 9));
        const lp_tick t = preview_supply_bills(w, reg, collect_supply_claims(w, reg));
        const lp_supply_row* a = supply_row(t, six);
        const lp_supply_row* b = supply_row(t, seven);
        std::printf("        6 off: paid col %d, share %d; 7 off: paid %s, cover %.3f, share %d\n",
                    a ? column_of(w, a->paid_tile) : -1, share_of(t, six),
                    (b && b->paid_tile == null_entity) ? "none" : "SOME", b ? b->cover : -1.0f,
                    share_of(t, seven));
        check(a && a->paid_tile == tile_at(w, body, 2) && a->draw_steps == 6 && share_of(t, six) == 1000,
              "exactly 6 tiles off: fed, hauled to the road's end (column 2), whole");
        check(b && b->paid_tile == null_entity && b->draw_steps == -1 && approx(b->cover, 0.0f)
                  && share_of(t, seven) == 0,
              "7 tiles off: no road tile, cover 0, share 0 - past its roads");
        const lp_nation_row* r = nation_row(t, nation);
        check(r && a && a->need > 0.0f && approx(r->supply_claim, a->need, 1e-7f) && approx(r->supply_granted, a->need, 1e-7f),
              "the nation's row: only the one within 6 is billed, and paid");
        lp_reach_memo memo;
        int steps = -2;
        check(unit_supply_draw_tile(w, memo, nation, tile_at(w, body, 9), 32, &steps)
                  == tile_at(w, body, 2) && steps == 7,
              "a wider bound (the lens's display search) finds the same road at 7 steps");
    }

    // (d) ANOTHER NATION'S ROAD DOES NOT COUNT. A holds 0..19 with a road 0..1; B holds 20..39
    // with a road 22..28 and its centre at 25. A unit of A at 19 is 3 steps from B's road and
    // 18 from its own: it is fed nothing. B's unit at 18, 4 off, is hauled to B's road.
    {
        world w;
        const entity_id body = make_row_body(w, 40);
        const entity_id a_n  = add_nation(w, body, 0, 19, "A");
        const entity_id b_n  = add_nation(w, body, 20, 39, "B");
        w.nations.at(a_n).treasury = 1.0f; // purses that hold their bills
        w.nations.at(b_n).treasury = 1.0f;
        lay_row_road(w, body, 0, 1);
        lay_row_road(w, body, 22, 28);
        add_bill_market(w, body, tile_at(w, body, 0));
        add_bill_market(w, body, tile_at(w, body, 25));
        const entity_id ua = add_unit(w, a_n, tile_at(w, body, 19));
        const entity_id ub = add_unit(w, b_n, tile_at(w, body, 18));
        const lp_tick t = preview_supply_bills(w, reg, collect_supply_claims(w, reg));
        const lp_supply_row* a = supply_row(t, ua);
        const lp_supply_row* b = supply_row(t, ub);
        check(a && a->paid_tile == null_entity && share_of(t, ua) == 0,
              "3 tiles from another nation's road, 18 from its own: fed nothing");
        check(b && b->paid_tile == tile_at(w, body, 22) && b->draw_steps == 4 && share_of(t, ub) == 1000,
              "while that road's own nation's unit, 4 off, is hauled to it and fed");
        const lp_nation_row* br = nation_row(t, b_n);
        const lp_nation_row* ar = nation_row(t, a_n);
        check(br && b && b->need > 0.0f && approx(br->supply_claim, b->need, 1e-7f)
                  && (ar == nullptr || approx(ar->supply_claim, 0.0f)),
              "and B's treasury carries only B's bill; A owes nothing for a unit it cannot reach");
    }

    // (e) A WATER GAP IS NOT CROSSABLE LAND. Road 0..3, a unit at 8 (5 off). With columns 5
    // and 6 water it has no land path within 6 (round the wrap is 32).
    {
        const auto paid = [&](bool water) {
            world w;
            const entity_id body   = make_row_body(w, 40);
            const entity_id nation = add_nation(w, body, 0, 39);
            w.nations.at(nation).treasury = 1.0f; // a purse that holds its bills
            add_hub(w, tile_at(w, body, 0));
            lay_row_road(w, body, 0, 3);
            add_bill_market(w, body, tile_at(w, body, 0));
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
        check(dry == 3, "over dry land, 5 off: hauled to the road's end (column 3)");
        check(wet == -1, "with a water gap between: no land path within 6, nothing fed");
    }

    // (f) TWO RUNS, BYTE-IDENTICAL. A scenario mixing every case above - A's purse short of
    // its bills, so shares fall in ascending unit id - resolved in two independently built
    // worlds; every supply row compared field by field, bitwise.
    {
        const auto run = []() {
            const recipe_registry r = make_registry(1.0f, 0.0f, 0.01f);
            world w;
            const entity_id body = make_row_body(w, 40);
            const entity_id a_n  = add_nation(w, body, 0, 19, "A");
            const entity_id b_n  = add_nation(w, body, 20, 39, "B");
            w.nations.at(a_n).treasury = 0.004f; // short of A's bills
            w.nations.at(b_n).treasury = 1000.0f;
            lay_row_road(w, body, 4, 10);
            lay_row_road(w, body, 24, 30);
            add_bill_market(w, body, tile_at(w, body, 4));
            add_bill_market(w, body, tile_at(w, body, 30));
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
        int paid = 0, partial = 0;
        for (const lp_supply_row& s : x)
        {
            if (s.paid_tile != null_entity)
                ++paid;
            if (s.share_permille > 0 && s.share_permille < 1000)
                ++partial;
        }
        std::printf("        %zu rows, %d hauled somewhere, %d paid in part\n", x.size(), paid, partial);
        check(same, "two independent runs resolve every supply row bit for bit alike");
    }

    // (g) THE LENS'S SHORTCUT IS THE BILL'S ANSWER. The Logistics lens finds a unit's road
    // with the predicate form of the search, fed "a road tile its nation holds"
    // (body_surface_canvas.cpp); the bill finds it with `lp_unit_road_tile`. On a two-nation
    // row with three roads, both pay every tile at the same road and step count.
    // (The old (g)'s first row, "lp_reached_tiles holds a tile exactly when lp_route_to says
    // reached", is RETIRED: the pool's reach is no longer what a unit's draw reads, BL-1843.)
    {
        world w;
        const entity_id body = make_row_body(w, 40);
        const entity_id a_n  = add_nation(w, body, 0, 19, "A");
        const entity_id b_n  = add_nation(w, body, 20, 39, "B");
        lay_row_road(w, body, 4, 12);
        lay_row_road(w, body, 22, 26);
        lay_row_road(w, body, 33, 38);
        int walk_agree = 0, walk_total = 0;
        for (const entity_id n : {a_n, b_n})
        {
            lp_reach_memo memo;
            const std::function<bool(entity_id)> lens_road = [&](entity_id x) {
                const auto nit = w.tile_to_nation.find(x);
                return nit != w.tile_to_nation.end() && nit->second == n && tile_has_road(w.tiles.at(x));
            };
            for (int c = 0; c < 40; ++c)
            {
                const entity_id t = tile_at(w, body, c);
                int s1 = -9, s2 = -9;
                const entity_id p1 = unit_supply_draw_tile(w, memo, n, t, 32, &s1);
                const entity_id p2 = unit_supply_draw_tile(w, lens_road, t, 32, &s2);
                ++walk_total;
                if (p1 == p2 && s1 == s2)
                    ++walk_agree;
            }
        }
        std::printf("        the two searches agree on %d/%d tiles\n", walk_agree, walk_total);
        check(walk_agree == walk_total, "the lens's road search pays every tile as the bill's does");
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
