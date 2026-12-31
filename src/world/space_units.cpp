#include "space_units.hpp"

#include "components.hpp"
#include "market_clearing.hpp" // market_for_tile
#include "nation_tech.hpp"     // nation_has_mechanic
#include "offworld_base.hpp"   // BL-1604: offworld_base_capital (the depot's local shelf)
#include "orbital_graph.hpp"
#include "orbital_market.hpp"  // a Dock buys its fuel off the orbital shelf first
#include "space_battle.hpp"  // BL-1597: an engaged unit's move is a withdrawal
#include "space_assets.hpp"    // space_home_body_of, k_space_quarters_to_loss_ceiling
#include "space_bombard.hpp"    // BL-1599: space_blockaded, prune_space_bombard_orders
#include "space_tech_keys.hpp"
#include "world.hpp"
#include "shq.hpp"             // BL-1868: a warship's ordnance comes off its nation's SHQ

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

// BL-1594 / BL-1595 — see space_units.hpp for the design. This is the arithmetic.

namespace {

using rt = resource_type;
constexpr uint8_t k_all_hulls = 0x1F;
constexpr uint8_t k_warships  = (1u << 3) | (1u << 4); // frigate, cruiser
constexpr uint8_t k_carriers  = (1u << 0) | (1u << 1); // hauler, lander
constexpr uint8_t k_tug_only  = (1u << 2);

/// BL-1838 (space hulls cost triple; Ben, 2026-12-04): every hull's and item's goods
/// are three times the first cut's, so a space unit costs three times as much and
/// draws three times the goods off the shelf. The tables below keep the first cut's
/// figures; this scale is the one place the cost is set.
constexpr float k_space_goods_scale = 3.0f;
constexpr space_good g(rt r, float q) { return {r, q * k_space_goods_scale}; }
constexpr space_good none() { return {rt::spacecraft_components, 0.0f}; }

/// THE HULL TABLE (first cut, in-band; see the report). Mass in mass units, hull
/// points, crew drawn from the astronaut pool, credits of upkeep a QUARTER (a tick,
/// a month, pays a third: evaluate_space_design, BL-1642). BL-1828: the build days,
/// anchored to land's muster rungs (90 / 135 / 180, MILITARY.md § The muster
/// interface) and sea's capital ship (360): the light hulls 90, the crewed Lander
/// 135, the Frigate 180, the Cruiser 360.
const std::array<space_hull_spec, space_hull_count> k_hulls{{
    {"Hauler",  10.0f,  20.0f, 1,  140.0f / 3.0f, true,  space_keys::hull_hauler,
     {g(rt::spacecraft_components, 10.0f), g(rt::alloys, 4.0f), none()}, 90},
    {"Lander",   8.0f,  15.0f, 2,  175.0f / 3.0f, true,  space_keys::hull_lander,
     {g(rt::spacecraft_components, 8.0f), g(rt::alloys, 4.0f), none()}, 135},
    {"Tug",      8.0f,  20.0f, 1,  140.0f / 3.0f, true,  space_keys::hull_tug,
     {g(rt::spacecraft_components, 8.0f), g(rt::machinery, 4.0f), none()}, 90},
    {"Frigate", 14.0f,  40.0f, 3,  315.0f / 3.0f, true,  space_keys::hull_frigate,
     {g(rt::spacecraft_components, 14.0f), g(rt::alloys, 8.0f), none()}, 180},
    {"Cruiser", 40.0f, 120.0f, 8,  350.0f, false, space_keys::hull_cruiser,
     {g(rt::spacecraft_components, 40.0f), g(rt::alloys, 30.0f), g(rt::computers, 10.0f)}, 360},
}};

/// THE ITEM CATALOGUE (first cut). An empty key means the item opens with the hull
/// (the bays: no research node names a bay).
const std::vector<space_item> k_items{
    //  id                       name                          slot                      hulls        key                               mass  ve    tank  cargo pax fp     arm   hp
    {"drive.chemical",        "Restartable chemical drive", space_unit_slot::drive,      k_all_hulls, space_keys::drive_chemical,        4.0f, 18.0f, 0.0f,  0.0f, 0, 0.0f,  0.0f,  0.0f,
     {g(rt::spacecraft_components, 4.0f), g(rt::machinery, 2.0f), none()}},
    {"drive.nuclear_thermal", "Nuclear thermal drive",      space_unit_slot::drive,      k_all_hulls, space_keys::drive_nuclear_thermal, 8.0f, 20.0f, 0.0f,  0.0f, 0, 0.0f,  0.0f,  0.0f,
     {g(rt::spacecraft_components, 8.0f), g(rt::computers, 3.0f), g(rt::machinery, 2.0f)}},
    {"tanks.standard",        "Storable-propellant tanks",  space_unit_slot::tanks,      k_all_hulls, space_keys::tanks_standard,        2.0f,  0.0f, 20.0f, 0.0f, 0, 0.0f,  0.0f,  0.0f,
     {g(rt::alloys, 3.0f), none(), none()}},
    {"tanks.extended",        "Extended tankage",           space_unit_slot::tanks,      k_all_hulls, space_keys::tanks_extended,        4.0f,  0.0f, 45.0f, 0.0f, 0, 0.0f,  0.0f,  0.0f,
     {g(rt::alloys, 6.0f), none(), none()}},
    {"armament.kinetic",      "Kinetic interceptors",       space_unit_slot::armament,   k_warships,  space_keys::armament_kinetic,      3.0f,  0.0f, 0.0f,  0.0f, 0, 10.0f, 0.0f,  0.0f,
     {g(rt::ordnance, 6.0f), g(rt::computers, 2.0f), none()}},
    {"armament.missile",      "Orbital missiles",           space_unit_slot::armament,   k_warships,  space_keys::armament_missile,      4.0f,  0.0f, 0.0f,  0.0f, 0, 18.0f, 0.0f,  0.0f,
     {g(rt::ordnance, 8.0f), g(rt::computers, 4.0f), none()}},
    {"armour.whipple",        "Whipple shielding",          space_unit_slot::armour,     k_warships,  space_keys::armour_whipple,        3.0f,  0.0f, 0.0f,  0.0f, 0, 0.0f,  8.0f,  10.0f,
     {g(rt::alloys, 4.0f), none(), none()}},
    {"armour.composite",      "Composite hull armour",      space_unit_slot::armour,     k_warships,  space_keys::armour_composite,      5.0f,  0.0f, 0.0f,  0.0f, 0, 0.0f,  15.0f, 20.0f,
     {g(rt::alloys, 6.0f), g(rt::machinery, 2.0f), none()}},
    {"bay.cargo",             "Cargo bay",                  space_unit_slot::bay,        k_carriers,  std::string_view{},                2.0f,  0.0f, 0.0f,  40.0f, 0, 0.0f, 0.0f,  0.0f,
     {g(rt::steel, 6.0f), none(), none()}},
    {"bay.passenger",         "Passenger bay",              space_unit_slot::bay,        k_carriers,  std::string_view{},                3.0f,  0.0f, 0.0f,  0.0f, 6, 0.0f,  0.0f,  0.0f,
     {g(rt::steel, 4.0f), g(rt::computers, 1.0f), none()}},
    {"arm.capture",           "Capture arm",                space_unit_slot::debris_arm, k_tug_only,  space_keys::debris_arm,            3.0f,  0.0f, 0.0f,  0.0f, 0, 0.0f,  0.0f,  0.0f,
     {g(rt::machinery, 4.0f), g(rt::computers, 1.0f), none()}},
};

bool hull_ok(space_hull h) { return static_cast<std::size_t>(h) < space_hull_count; }

bool node_ok(const world& w, orbital_node n)
{
    if (static_cast<std::size_t>(n.kind) >= static_cast<std::size_t>(orbital_node_kind_count))
        return false;
    const auto bit = w.bodies.find(n.body);
    return bit != w.bodies.end() && bit->second.type != body_type::star
        && orbital_node_valid(w, n); // BL-1822: a giant has no surface node
}

bool in_transit(const space_unit& u) { return u.state == space_unit_state::in_transit; }

/// Whether @p nation holds every key @p h and @p d need.
bool keys_held(const world& w, entity_id nation, space_hull h, const space_design& d)
{
    if (space_hull_retired(h) || !nation_has_mechanic(w, nation, k_hulls[static_cast<std::size_t>(h)].key))
        return false;
    for (std::size_t s = 0; s < space_unit_slot_count; ++s)
    {
        if (d[s] == k_no_space_item)
            continue;
        const space_item& it = k_items[d[s]];
        if (!it.key.empty() && !nation_has_mechanic(w, nation, it.key))
            return false;
    }
    return true;
}

/// The nation's home shelf: its capital tile's market, else the lowest-id market on
/// its home body. Null when neither resolves.
entity_id home_market_of(const world& w, entity_id nation)
{
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end())
        return null_entity;
    if (nit->second.capital_tile != null_entity)
    {
        const entity_id m = market_for_tile(w, nit->second.capital_tile);
        if (m != null_entity)
            return m;
    }
    const entity_id body = space_home_body_of(w, nation);
    for (const auto& [mid, m] : w.markets) // ascending
        if (m.body == body && body != null_entity)
            return mid;
    return null_entity;
}

/// BL-1604 (ERAS.md § The propellant loop): the shelf a station's Dock is
/// stocked from - the market of its node's body when that body is not its owner's
/// home and the owner holds a base there (the market the base's tile routes to);
/// else the owner's home shelf. No base, the home shelf: unchanged.
entity_id depot_market_of(const world& w, const space_station& st)
{
    const entity_id body = st.node.body;
    if (!w.offworld_bases.empty() && body != space_home_body_of(w, st.owner))
    {
        const entity_id base_tile = offworld_base_capital(w, st.owner, body);
        if (base_tile != null_entity)
        {
            const entity_id m = market_for_tile(w, base_tile);
            if (m != null_entity)
                return m;
        }
    }
    return home_market_of(w, st.owner);
}

/// The market a building's tile clears against, else the lowest-id market on @p body.
entity_id market_on_body(const world& w, entity_id tile, entity_id body)
{
    if (tile != null_entity)
    {
        const entity_id m = market_for_tile(w, tile);
        if (m != null_entity)
            return m;
    }
    for (const auto& [mid, m] : w.markets)
        if (m.body == body)
            return mid;
    return null_entity;
}

/// Price a whole lot off @p market's shelf. `shelf_short` when any good cannot be
/// filled whole (or the ceiling refuses it); otherwise the credits.
struct lot_quote
{
    bool  shelf_ok = false;
    float credits  = 0.0f;
};

/// BL-1868 (MARKETS.md § The one held stock): what @p nation's live SHQ on @p market's body
/// hold of military good @p r - the stock a raise at that market may draw.
float shq_stock_on_body(const world& w, entity_id nation, entity_id market, std::size_t r)
{
    const auto mit = w.markets.find(market);
    if (mit == w.markets.end() || nation == null_entity)
        return 0.0f;
    const auto ct = w.tiles.find(mit->second.centre_tile);
    if (ct == w.tiles.end())
        return 0.0f;
    return shq_stock_at(w, nation, mit->second.centre_tile, r); // NR-1452: that world's own SHQ
}

/// @p shq_nation non-null: a HULL RAISE - its military goods (a warship's ordnance) come off
/// that nation's SHQ on the market's body at no price (the SHQ bought them); the rest off
/// the shelf as before. Null: every good off the shelf (the off-world base's lots).
lot_quote quote_lot(const world& w, const space_unit_params& p, entity_id market,
                    const std::array<float, resource_count>& lot, entity_id shq_nation = null_entity)
{
    lot_quote q;
    const auto mit = w.markets.find(market);
    if (mit == w.markets.end())
        return q;
    const market_component& m = mit->second;
    double credits = 0.0;
    for (std::size_t r = 0; r < resource_count; ++r) // ascending resource: a fixed order
    {
        const float need = lot[r];
        if (!(need > 0.0f))
            continue;
        if (shq_nation != null_entity && shq_good(r))
        {
            if (!(shq_stock_on_body(w, shq_nation, market, r) >= need))
                return q;
            continue;
        }
        const float price = posted_price(m, r);
        if (!shelf_admits(m, r, p.reservation_mult, true) || !(price > 0.0f) || !std::isfinite(price)
            || !(m.inventory[r] >= need))
            return q;
        credits += static_cast<double>(need) * static_cast<double>(price);
    }
    if (!std::isfinite(credits) || credits > static_cast<double>(std::numeric_limits<float>::max()))
        return q;
    q.shelf_ok = true;
    q.credits  = static_cast<float>(credits);
    return q;
}

/// Draw a quoted lot: the goods leave the shelf (consumed — the market-direct
/// purchase, as the space programme's BL-742 fallback) and the treasury pays.
void take_lot(world& w, entity_id nation, entity_id market, const std::array<float, resource_count>& lot,
              float credits, bool from_shq = false)
{
    market_component& m = w.markets.at(market);
    const entity_id centre = m.centre_tile;
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        if (!(lot[r] > 0.0f))
            continue;
        if (from_shq && shq_good(r))
        {
            (void)shq_take(w, nullptr, nation, centre, r, lot[r], /*any_body=*/false); // quoted above
            continue;
        }
        m.inventory[r] = std::max(0.0f, m.inventory[r] - lot[r]);
    }
    w.nations.at(nation).treasury -= credits;
}

/// The working modules of @p kind at @p station. 0 for an unknown station.
int working_modules(const world& w, const station_params& stp, entity_id station, station_module_kind kind)
{
    if (w.stations.find(station) == w.stations.end())
        return 0;
    const station_budget b = evaluate_station_budget(w, stp, station, w.current_econ_tick);
    int n = 0;
    for (const entity_id e : b.working)
    {
        const auto ait = w.space_assets.find(e);
        if (ait != w.space_assets.end() && ait->second.module == static_cast<uint8_t>(kind))
            ++n;
    }
    return n;
}

/// The raise both verbs share once the site is resolved: quote the lot, check the
/// crew, then write. BL-1637: @p climb_boost is the climb's boost, spent off @p pad
/// (none at a shipyard: 0 and null). BL-1828: @p build_days > 0 queues the unit under
/// construction at @p site instead of placing it now.
space_unit_op raise_at(world& w, const space_unit_params& p, entity_id nation, space_hull h,
                       entity_id market, entity_id pad, float climb_boost, orbital_node node,
                       space_unit_state state, entity_id station, int32_t build_days = 0,
                       entity_id site = null_entity)
{
    space_unit_op op;
    const space_design* d = space_unit_design_of(w, nation, h);
    const space_design_stats st = evaluate_space_design(h, *d);
    if (market == null_entity)
    {
        op.result = space_unit_result::rejected_no_market;
        return op;
    }
    std::array<float, resource_count> lot = st.goods;
    const float prop = st.tank; // the tank aboard; the climb is the pad's boost
    lot[static_cast<std::size_t>(rt::propellant)] += prop;
    const lot_quote q = quote_lot(w, p, market, lot, nation); // BL-1868: ordnance off the SHQ
    if (!q.shelf_ok)
    {
        op.result = space_unit_result::rejected_shelf_short;
        return op;
    }
    if (climb_boost > 0.0f && !(space_pad_boost(w, pad) >= climb_boost))
    {
        op.result = space_unit_result::rejected_boost_short;
        return op;
    }
    // BL-1922 (TRADE.md § The rocket is a good): a raise at a pad uses one whole rocket up.
    if (pad != null_entity && !rocket_pad_has_rocket(w, pad))
    {
        op.result = space_unit_result::rejected_no_rocket;
        return op;
    }
    nation_component& nc = w.nations.at(nation);
    if (!(nc.treasury >= q.credits))
    {
        op.result = space_unit_result::rejected_insufficient_treasury;
        return op;
    }
    if (nc.astronauts < st.crew)
    {
        op.result = space_unit_result::rejected_no_crew;
        return op;
    }

    // Every check passed: write.
    take_lot(w, nation, market, lot, q.credits, /*from_shq=*/true);
    if (climb_boost > 0.0f)
        space_spend_boost(w, pad, climb_boost); // checked above
    if (pad != null_entity)
        rocket_pad_take(w, pad); // checked above; it does not come back
    nc.astronauts -= st.crew;
    space_unit u;
    u.id          = w.create_entity();
    u.owner       = nation;
    u.hull        = h;
    u.design      = *d;
    u.state       = state;
    u.node        = node;
    u.dest        = node;
    u.station     = station;
    u.propellant  = st.tank;
    u.hull_points = st.hull_points;
    u.crew        = st.crew;
    u.upkeep      = st.upkeep;
    if (build_days > 0)
    {
        space_raise_order o;
        o.unit       = u;
        o.site       = site;
        o.days_left  = build_days;
        o.days_total = build_days;
        w.space_raises.emplace(u.id, o);
        op.days = build_days;
    }
    else
        w.space_units.emplace(u.id, u);

    op.result           = space_unit_result::ok;
    op.unit             = u.id;
    op.credits          = q.credits;
    op.propellant       = prop;
    op.climb_boost      = climb_boost;
    op.pad              = pad;
    op.market           = market;
    return op;
}

/// The common gate of a raise: nation, hull, design, keys.
space_unit_result raise_gate(const world& w, entity_id nation, space_hull h)
{
    if (!hull_ok(h))
        return space_unit_result::rejected_invalid;
    if (w.nations.find(nation) == w.nations.end())
        return space_unit_result::rejected_unknown_nation;
    if (space_hull_retired(h))
        return space_unit_result::rejected_retired;
    const space_design* d = space_unit_design_of(w, nation, h);
    if (d == nullptr || !evaluate_space_design(h, *d).valid)
        return space_unit_result::rejected_no_design;
    if (!keys_held(w, nation, h, *d))
        return space_unit_result::rejected_tech_locked;
    return space_unit_result::ok;
}

/// The move every order makes, over @p ids (ascending). Refused whole. With
/// @p commit false it is the check alone: the op says what the move would do and
/// nothing is written.
space_unit_op order_units(world& w, const std::vector<entity_id>& ids, orbital_node from, orbital_node to,
                          bool commit = true)
{
    space_unit_op op;
    if (!node_ok(w, to) || !node_ok(w, from))
    {
        op.result = space_unit_result::rejected_invalid;
        return op;
    }
    if (from == to)
    {
        op.result = space_unit_result::rejected_no_route;
        return op;
    }
    if (to.kind == orbital_node_kind::surface)
        for (const entity_id id : ids)
            if (w.space_units.at(id).hull != space_hull::lander)
            {
                op.result = space_unit_result::rejected_surface;
                return op;
            }
    const orbital_path_result path = orbital_path(w, orbital_graph_params{}, from, to);
    if (!path.ok || !std::isfinite(path.dv) || !std::isfinite(path.days))
    {
        op.result = space_unit_result::rejected_no_route;
        return op;
    }
    const float dv = static_cast<float>(path.dv);
    std::vector<float> burns;
    burns.reserve(ids.size());
    for (const entity_id id : ids)
    {
        const float burn = space_unit_burn_for(w.space_units.at(id), dv);
        if (!std::isfinite(burn) || burn > w.space_units.at(id).propellant)
        {
            op.result = space_unit_result::rejected_insufficient_dv;
            op.unit = id;
            op.dv = dv;
            return op;
        }
        burns.push_back(burn);
    }
    const int32_t days = std::max<int32_t>(
        1, static_cast<int32_t>(std::min(std::ceil(path.days), 1.0e6)));
    for (std::size_t i = 0; i < ids.size(); ++i)
    {
        if (!commit)
        {
            op.propellant += burns[i];
            continue;
        }
        space_unit& u = w.space_units.at(ids[i]);
        u.propellant     = std::max(0.0f, u.propellant - burns[i]);
        u.state          = space_unit_state::in_transit;
        u.station        = null_entity;
        u.node           = from;
        u.dest           = to;
        u.days_remaining = days;
        op.propellant   += burns[i];
    }
    op.result = space_unit_result::ok;
    op.unit   = ids.empty() ? null_entity : ids.front();
    op.dv     = dv;
    op.days   = days;
    return op;
}

/// BL-1597 (SPACE_FLEETS.md § Battles, "withdrawal is an order to move away"): a
/// move ordered for units engaged in an open battle is checked whole, then
/// RECORDED: they take one more day of fire and leave after it (the battle day
/// flies them). Every other move flies at once.
space_unit_op order_or_withdraw(world& w, const std::vector<entity_id>& ids, orbital_node from, orbital_node to)
{
    bool engaged = false;
    for (const entity_id id : ids)
        engaged = engaged || space_unit_engaged(w, id);
    if (!engaged)
        return order_units(w, ids, from, to);
    space_unit_op op = order_units(w, ids, from, to, /*commit=*/false);
    if (op.result != space_unit_result::ok)
        return op;
    record_space_withdrawal(w, ids, to);
    op.withdrawing = true;
    return op;
}

} // namespace

bool space_hull_has_slot(space_hull h, space_unit_slot s)
{
    switch (s)
    {
    case space_unit_slot::drive:
    case space_unit_slot::tanks:      return hull_ok(h);
    case space_unit_slot::armament:
    case space_unit_slot::armour:     return h == space_hull::frigate || h == space_hull::cruiser;
    case space_unit_slot::bay:        return h == space_hull::hauler || h == space_hull::lander;
    case space_unit_slot::debris_arm: return h == space_hull::tug;
    }
    return false;
}

const std::array<space_hull_spec, space_hull_count>& space_hull_table() { return k_hulls; }

const std::vector<space_item>& space_item_catalogue() { return k_items; }

space_design_stats evaluate_space_design(space_hull h, const space_design& d)
{
    space_design_stats st;
    if (!hull_ok(h))
        return st;
    const space_hull_spec& hs = k_hulls[static_cast<std::size_t>(h)];
    st.dry_mass    = hs.mass;
    st.hull_points = hs.hull_points;
    st.crew        = hs.crew;
    st.upkeep      = hs.upkeep / static_cast<float>(k_econ_ticks_per_quarter); // BL-1642: the table is per quarter; a tick is a month
    for (const space_good& gd : hs.goods)
        if (gd.qty > 0.0f)
            st.goods[static_cast<std::size_t>(gd.res)] += gd.qty;
    for (std::size_t s = 0; s < space_unit_slot_count; ++s)
    {
        const space_unit_slot slot = static_cast<space_unit_slot>(s);
        const bool has = space_hull_has_slot(h, slot);
        if (d[s] == k_no_space_item)
        {
            if (has)
                return st; // an empty slot the hull has: not a design
            continue;
        }
        if (!has || d[s] >= k_items.size())
            return st;
        const space_item& it = k_items[d[s]];
        if (it.slot != slot || (it.hull_mask & (1u << static_cast<unsigned>(h))) == 0)
            return st;
        st.dry_mass    += it.mass;
        st.exhaust     += it.exhaust;
        st.tank        += it.tank;
        st.cargo       += it.cargo;
        st.passengers  += it.passengers;
        st.firepower   += it.firepower;
        st.armour      += it.armour;
        st.hull_points += it.hull_points;
        for (const space_good& gd : it.goods)
            if (gd.qty > 0.0f)
                st.goods[static_cast<std::size_t>(gd.res)] += gd.qty;
    }
    st.valid = st.dry_mass > 0.0f && st.exhaust > 0.0f;
    if (st.valid)
        st.dv_capacity = st.exhaust * std::log((st.dry_mass + st.tank) / st.dry_mass);
    return st;
}

space_unit_result set_space_unit_design(world& w, entity_id nation, space_hull h, const space_design& d)
{
    if (!hull_ok(h))
        return space_unit_result::rejected_invalid;
    if (w.nations.find(nation) == w.nations.end())
        return space_unit_result::rejected_unknown_nation;
    if (space_hull_retired(h))
        return space_unit_result::rejected_retired;
    if (!evaluate_space_design(h, d).valid)
        return space_unit_result::rejected_invalid;
    if (!keys_held(w, nation, h, d))
        return space_unit_result::rejected_tech_locked;
    w.space_unit_designs[nation][static_cast<uint8_t>(h)] = d;
    return space_unit_result::ok;
}

bool space_design_name_ok(std::string_view name)
{
    if (name.size() > k_space_design_name_max)
        return false;
    for (const char ch : name)
    {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c < 0x20 || c == 0x7F)
            return false;
    }
    return true;
}

const space_design_label* space_design_label_of(const world& w, entity_id nation, space_hull h)
{
    const auto nit = w.space_design_labels.find(nation);
    if (nit == w.space_design_labels.end())
        return nullptr;
    const auto lit = nit->second.find(static_cast<uint8_t>(h));
    return lit == nit->second.end() ? nullptr : &lit->second;
}

namespace {

/// BL-1819: the shared gate, then the edit, then the prune (a label back at its
/// default is erased, and a nation left with none loses its map).
template <class Edit>
space_unit_result edit_space_design_label(world& w, entity_id nation, space_hull h, Edit edit)
{
    if (!hull_ok(h))
        return space_unit_result::rejected_invalid;
    if (w.nations.find(nation) == w.nations.end())
        return space_unit_result::rejected_unknown_nation;
    if (space_unit_design_of(w, nation, h) == nullptr)
        return space_unit_result::rejected_no_design;
    auto& mine = w.space_design_labels[nation];
    space_design_label& l = mine[static_cast<uint8_t>(h)];
    edit(l);
    if (l == space_design_label{})
        mine.erase(static_cast<uint8_t>(h));
    if (mine.empty())
        w.space_design_labels.erase(nation);
    return space_unit_result::ok;
}

} // namespace

space_unit_result set_space_design_name(world& w, entity_id nation, space_hull h, std::string_view name)
{
    if (!space_design_name_ok(name))
        return space_unit_result::rejected_invalid;
    return edit_space_design_label(w, nation, h, [name](space_design_label& l) { l.name = std::string(name); });
}

space_unit_result set_space_design_obsolete(world& w, entity_id nation, space_hull h, bool obsolete)
{
    return edit_space_design_label(w, nation, h, [obsolete](space_design_label& l) { l.obsolete = obsolete; });
}

const space_design* space_unit_design_of(const world& w, entity_id nation, space_hull h)
{
    const auto nit = w.space_unit_designs.find(nation);
    if (nit == w.space_unit_designs.end())
        return nullptr;
    const auto dit = nit->second.find(static_cast<uint8_t>(h));
    return dit == nit->second.end() ? nullptr : &dit->second;
}

float space_climb_boost(const world& w, const space_unit_params& p, entity_id nation, entity_id body, float mass)
{
    if (!std::isfinite(mass))
        return std::numeric_limits<float>::infinity();
    if (!(mass > 0.0f))
        return 0.0f;
    const double climb = orbital_climb_dv(w, orbital_graph_params{}, body);
    const float  rate  = std::isfinite(p.launch_propellant_per_dv) ? std::max(0.0f, p.launch_propellant_per_dv) : 0.0f;
    const float  b     = static_cast<float>(climb * rate * mass * launch_propellant_scale(w, nation));
    return (std::isfinite(b) && b >= 0.0f) ? b : std::numeric_limits<float>::infinity();
}

entity_id space_staffed_pad_on(const world& w, entity_id nation, entity_id body)
{
    // BL-1637: ONE answer to "which pad operates here", the launch gate's and the
    // intake's - so an idled or occupied pad neither banks boost nor spends it on a
    // raise, a lift or a lane while a launch is refused there.
    return space_launch_pad_of(w, nation, body);
}

namespace {

space_unit_op raise_pad_impl(world& w, const space_unit_params& p, entity_id nation, space_hull h,
                             entity_id body, bool queue)
{
    space_unit_op op;
    op.result = raise_gate(w, nation, h);
    if (op.result != space_unit_result::ok)
        return op;
    if (!k_hulls[static_cast<std::size_t>(h)].surface_launch)
    {
        op.result = space_unit_result::rejected_not_launchable;
        return op;
    }
    const orbital_node low{body, orbital_node_kind::low_orbit};
    if (!node_ok(w, low))
    {
        op.result = space_unit_result::rejected_invalid;
        return op;
    }
    const entity_id pad = space_staffed_pad_on(w, nation, body);
    if (pad == null_entity)
    {
        op.result = space_unit_result::rejected_no_pad;
        return op;
    }
    // BL-1599 (SPACE_FLEETS.md § Blockade): no launch from a blockaded body reaches orbit.
    if (space_blockaded(w, nation, body))
    {
        op.result = space_unit_result::rejected_blockaded;
        return op;
    }
    const space_design_stats st = evaluate_space_design(h, *space_unit_design_of(w, nation, h));
    const float climb_boost = space_climb_boost(w, p, nation, body, st.dry_mass + st.tank);
    if (!std::isfinite(climb_boost))
    {
        op.result = space_unit_result::rejected_invalid;
        return op;
    }
    const entity_id market = market_on_body(w, w.buildings.at(pad).tile, body);
    return raise_at(w, p, nation, h, market, pad, climb_boost, low, space_unit_state::idle, null_entity,
                    queue ? space_hull_build_days(h) : 0, pad);
}

space_unit_op raise_yard_impl(world& w, const space_unit_params& p, const station_params& stp,
                              entity_id nation, space_hull h, entity_id station, bool queue)
{
    space_unit_op op;
    op.result = raise_gate(w, nation, h);
    if (op.result != space_unit_result::ok)
        return op;
    const auto sit = w.stations.find(station);
    if (sit == w.stations.end())
    {
        op.result = space_unit_result::rejected_unknown_station;
        return op;
    }
    if (sit->second.owner != nation)
    {
        op.result = space_unit_result::rejected_not_owner;
        return op;
    }
    if (working_modules(w, stp, station, station_module_kind::shipyard) == 0)
    {
        op.result = space_unit_result::rejected_no_shipyard;
        return op;
    }
    return raise_at(w, p, nation, h, home_market_of(w, nation), null_entity, 0.0f, sit->second.node,
                    space_unit_state::docked, station, queue ? space_hull_build_days(h) : 0, station);
}

} // namespace

int32_t space_hull_build_days(space_hull h)
{
    return hull_ok(h) ? std::max(1, k_hulls[static_cast<std::size_t>(h)].build_days) : 0;
}

space_unit_op raise_space_unit_at_pad(world& w, const space_unit_params& p, entity_id nation,
                                      space_hull h, entity_id body)
{
    return raise_pad_impl(w, p, nation, h, body, false);
}

space_unit_op raise_space_unit_at_shipyard(world& w, const space_unit_params& p,
                                           const station_params& stp, entity_id nation,
                                           space_hull h, entity_id station)
{
    return raise_yard_impl(w, p, stp, nation, h, station, false);
}

space_unit_op order_space_raise_at_pad(world& w, const space_unit_params& p, entity_id nation,
                                       space_hull h, entity_id body)
{
    return raise_pad_impl(w, p, nation, h, body, true);
}

space_unit_op order_space_raise_at_shipyard(world& w, const space_unit_params& p,
                                            const station_params& stp, entity_id nation,
                                            space_hull h, entity_id station)
{
    return raise_yard_impl(w, p, stp, nation, h, station, true);
}

float space_unit_dv_remaining(const space_unit& u)
{
    const space_design_stats st = evaluate_space_design(u.hull, u.design);
    if (!st.valid)
        return 0.0f;
    const float dry = st.dry_mass + std::max(0.0f, u.cargo);
    return st.exhaust * std::log((dry + std::max(0.0f, u.propellant)) / dry);
}

float space_unit_burn_for(const space_unit& u, float dv)
{
    const space_design_stats st = evaluate_space_design(u.hull, u.design);
    if (!st.valid || !std::isfinite(dv) || dv < 0.0f)
        return std::numeric_limits<float>::infinity();
    const double wet = static_cast<double>(st.dry_mass) + std::max(0.0f, u.cargo) + std::max(0.0f, u.propellant);
    return static_cast<float>(wet * (1.0 - std::exp(-static_cast<double>(dv) / st.exhaust)));
}

space_unit_op order_space_unit(world& w, const space_unit_params& p, entity_id nation,
                               entity_id unit, orbital_node to)
{
    (void)p;
    space_unit_op op;
    const auto uit = w.space_units.find(unit);
    if (uit == w.space_units.end())
    {
        op.result = space_unit_result::rejected_unknown_unit;
        return op;
    }
    if (uit->second.owner != nation)
    {
        op.result = space_unit_result::rejected_not_owner;
        return op;
    }
    if (in_transit(uit->second))
    {
        op.result = space_unit_result::rejected_busy;
        return op;
    }
    return order_or_withdraw(w, {unit}, uit->second.node, to);
}

space_unit_op order_space_fleet(world& w, const space_unit_params& p, entity_id nation,
                                orbital_node from, orbital_node to)
{
    (void)p;
    space_unit_op op;
    if (w.nations.find(nation) == w.nations.end())
    {
        op.result = space_unit_result::rejected_unknown_nation;
        return op;
    }
    std::vector<entity_id> ids;
    for (const auto& [id, u] : w.space_units) // ascending
        if (u.owner == nation && u.node == from && !in_transit(u))
            ids.push_back(id);
    if (ids.empty())
    {
        op.result = space_unit_result::rejected_unknown_unit;
        return op;
    }
    return order_or_withdraw(w, ids, from, to);
}

space_unit_op depart_space_units(world& w, const std::vector<entity_id>& ids, orbital_node from,
                                 orbital_node to)
{
    for (const entity_id id : ids)
    {
        const auto uit = w.space_units.find(id);
        if (uit == w.space_units.end() || in_transit(uit->second) || uit->second.node != from)
        {
            space_unit_op op;
            op.result = space_unit_result::rejected_unknown_unit;
            op.unit = id;
            return op;
        }
    }
    return order_units(w, ids, from, to);
}

int space_station_berths(const world& w, const space_unit_params& p, const station_params& stp,
                         entity_id station)
{
    return working_modules(w, stp, station, station_module_kind::dock) * std::max(0, p.berths_per_dock);
}

int space_station_docked(const world& w, entity_id station)
{
    int n = 0;
    for (const auto& [id, u] : w.space_units)
        if (u.state == space_unit_state::docked && u.station == station)
            ++n;
    return n;
}

space_unit_result dock_space_unit(world& w, const space_unit_params& p, const station_params& stp,
                                  entity_id nation, entity_id unit, entity_id station)
{
    const auto uit = w.space_units.find(unit);
    if (uit == w.space_units.end())
        return space_unit_result::rejected_unknown_unit;
    space_unit& u = uit->second;
    if (u.owner != nation)
        return space_unit_result::rejected_not_owner;
    if (u.state != space_unit_state::idle)
        return space_unit_result::rejected_busy;
    const auto sit = w.stations.find(station);
    if (sit == w.stations.end())
        return space_unit_result::rejected_unknown_station;
    // Own stations only: relations expose no cheap "ally" (see the header).
    if (sit->second.owner != nation)
        return space_unit_result::rejected_not_owner;
    if (sit->second.node != u.node)
        return space_unit_result::rejected_wrong_node;
    if (space_station_docked(w, station) >= space_station_berths(w, p, stp, station))
        return space_unit_result::rejected_no_dock;
    u.state   = space_unit_state::docked;
    u.station = station;
    return space_unit_result::ok;
}

space_unit_result undock_space_unit(world& w, entity_id nation, entity_id unit)
{
    const auto uit = w.space_units.find(unit);
    if (uit == w.space_units.end())
        return space_unit_result::rejected_unknown_unit;
    space_unit& u = uit->second;
    if (u.owner != nation)
        return space_unit_result::rejected_not_owner;
    if (u.state != space_unit_state::docked)
        return space_unit_result::rejected_busy;
    u.state   = space_unit_state::idle;
    u.station = null_entity;
    return space_unit_result::ok;
}

space_unit_op refuel_space_unit(world& w, const space_unit_params& p, const station_params& stp,
                                entity_id nation, entity_id unit)
{
    space_unit_op op;
    const auto uit = w.space_units.find(unit);
    if (uit == w.space_units.end())
    {
        op.result = space_unit_result::rejected_unknown_unit;
        return op;
    }
    space_unit& u = uit->second;
    op.unit = unit;
    if (u.owner != nation)
    {
        op.result = space_unit_result::rejected_not_owner;
        return op;
    }
    const space_design_stats st = evaluate_space_design(u.hull, u.design);
    const float need = std::max(0.0f, st.tank - u.propellant);

    if (u.state == space_unit_state::docked)
    {
        // BL-1812: a full tank is its own answer, not an empty depot.
        if (!(need > 0.0f))
        {
            op.result = space_unit_result::rejected_tank_full;
            return op;
        }
        // From the depot's stock: as much as it holds, free (the stock is paid for).
        const auto dit = w.station_depot_stock.find(u.station);
        const float stock = dit == w.station_depot_stock.end() ? 0.0f : dit->second;
        if (working_modules(w, stp, u.station, station_module_kind::dock) == 0 || !(stock > 0.0f))
        {
            op.result = space_unit_result::rejected_no_fuel;
            return op;
        }
        const float take = std::min(need, stock);
        u.propellant = std::min(st.tank, u.propellant + take);
        dit->second = stock - take;
        if (!(dit->second > 0.0f))
            w.station_depot_stock.erase(dit);
        op.result     = space_unit_result::ok;
        op.propellant = take;
        return op;
    }

    if (u.state != space_unit_state::idle)
    {
        op.result = space_unit_result::rejected_busy;
        return op;
    }
    if (u.node.kind != orbital_node_kind::low_orbit)
    {
        op.result = space_unit_result::rejected_wrong_node;
        return op;
    }
    const entity_id pad = space_staffed_pad_on(w, nation, u.node.body);
    if (pad == null_entity)
    {
        op.result = space_unit_result::rejected_no_pad;
        return op;
    }
    // BL-1599: the propellant climbs through the pad - a launch a blockade stops.
    if (space_blockaded(w, nation, u.node.body))
    {
        op.result = space_unit_result::rejected_blockaded;
        return op;
    }
    if (!(need > 0.0f))
    {
        op.result = space_unit_result::rejected_tank_full; // BL-1812
        return op;
    }
    const entity_id market = market_on_body(w, w.buildings.at(pad).tile, u.node.body);
    if (market == null_entity)
    {
        op.result = space_unit_result::rejected_no_market;
        return op;
    }
    std::array<float, resource_count> lot{};
    lot[static_cast<std::size_t>(rt::propellant)] = need;
    const lot_quote q = quote_lot(w, p, market, lot);
    if (!q.shelf_ok)
    {
        op.result = space_unit_result::rejected_shelf_short;
        return op;
    }
    if (!(w.nations.at(nation).treasury >= q.credits))
    {
        op.result = space_unit_result::rejected_insufficient_treasury;
        return op;
    }
    take_lot(w, nation, market, lot, q.credits);
    u.propellant = st.tank;
    op.result     = space_unit_result::ok;
    op.credits    = q.credits;
    op.propellant = need;
    op.market     = market;
    return op;
}

std::vector<entity_id> space_armed_units_at(const world& w, entity_id nation, orbital_node node)
{
    std::vector<entity_id> out;
    for (const auto& [id, u] : w.space_units)
        if (u.owner == nation && u.node == node && !in_transit(u) && space_unit_firepower(u) > 0.0f)
            out.push_back(id);
    return out;
}

bool space_quote_lot(const world& w, const space_unit_params& p, entity_id market,
                     const std::array<float, resource_count>& lot, float* credits, entity_id shq_nation)
{
    const lot_quote q = quote_lot(w, p, market, lot, shq_nation);
    if (credits != nullptr)
        *credits = q.credits;
    return q.shelf_ok;
}

void space_take_lot(world& w, entity_id nation, entity_id market,
                    const std::array<float, resource_count>& lot, float credits)
{
    take_lot(w, nation, market, lot, credits);
}

entity_id space_market_on_body(const world& w, entity_id tile, entity_id body)
{
    return market_on_body(w, tile, body);
}

space_unit_result space_raise_ready(const world& w, entity_id nation, space_hull h)
{
    return raise_gate(w, nation, h);
}

float space_unit_firepower(const space_unit& u) { return evaluate_space_design(u.hull, u.design).firepower; }
float space_unit_armour(const space_unit& u) { return evaluate_space_design(u.hull, u.design).armour; }
float space_unit_max_hull_points(const space_unit& u) { return evaluate_space_design(u.hull, u.design).hull_points; }

namespace {

/// BL-1828: the raise queue's day, ascending unit id (see the header comment).
void run_space_raise_day(world& w, space_unit_day_report& r)
{
    for (auto it = w.space_raises.begin(); it != w.space_raises.end();)
    {
        space_raise_order& o = it->second;
        const space_unit&  u = o.unit;
        bool site_ok = false;
        if (u.state == space_unit_state::docked)
        {
            const auto sit = w.stations.find(o.site);
            site_ok = sit != w.stations.end() && sit->second.owner == u.owner;
        }
        else
        {
            const auto bit = w.buildings.find(o.site);
            site_ok = bit != w.buildings.end() && !bit->second.decommissioned;
        }
        const auto nit = w.nations.find(u.owner);
        if (!site_ok || nit == w.nations.end())
        {
            // Dropped with its site; its crew go back to the pool (the goods were spent).
            if (nit != w.nations.end())
                nit->second.astronauts = std::min(k_astronaut_pool_max, nit->second.astronauts + std::max(0, u.crew));
            ++r.dropped;
            it = w.space_raises.erase(it);
            continue;
        }
        if (o.days_left > 0)
            --o.days_left;
        if (o.days_left > 0
            || (u.state != space_unit_state::docked && space_blockaded(w, u.owner, u.node.body)))
        {
            ++it;
            continue; // still building, or built and waiting for the orbit to open
        }
        w.space_units.emplace(it->first, u);
        ++r.joined;
        it = w.space_raises.erase(it);
    }
}

} // namespace

void run_space_unit_day(world& w, const space_unit_params& p, const station_params& stp,
                        space_unit_day_report* out)
{
    if (w.space_units.empty() && w.space_raises.empty())
        return;
    space_unit_day_report r;
    if (w.space_units.empty())
    {
        run_space_raise_day(w, r);
        if (out != nullptr)
            *out = r;
        return;
    }
    // A station's docks are evaluated once a day, ascending station id.
    std::map<entity_id, bool> dock_works;
    for (auto& [id, u] : w.space_units) // ascending
    {
        if (u.state == space_unit_state::in_transit)
        {
            if (--u.days_remaining > 0)
                continue;
            u.days_remaining = 0;
            r.arrivals.emplace_back(id, u.node); // BL-1598: the node it left
            u.node  = u.dest;
            u.state = (u.node.kind == orbital_node_kind::surface) ? space_unit_state::landed
                                                                   : space_unit_state::idle;
            ++r.arrived;
            continue;
        }
        if (u.state != space_unit_state::docked)
            continue;
        auto [it, fresh] = dock_works.emplace(u.station, false);
        if (fresh)
            it->second = working_modules(w, stp, u.station, station_module_kind::dock) > 0;
        if (!it->second)
        {
            u.state   = space_unit_state::idle;
            u.station = null_entity;
            continue;
        }
        const float max_hp = space_unit_max_hull_points(u);
        const float add = std::min(std::max(0.0f, p.repair_per_day), std::max(0.0f, max_hp - u.hull_points));
        u.hull_points = std::min(max_hp, u.hull_points + add);
        r.repaired += add;
    }
    run_space_raise_day(w, r); // BL-1828: after the day's flying, so a hull joins at rest
    if (out != nullptr)
        *out = r;
}

void run_space_unit_quarter(world& w, const space_unit_params& p, const station_params& stp,
                            int econ_tick, space_unit_quarter_report* out)
{
    (void)econ_tick;
    space_unit_quarter_report r;
    if (w.space_units.empty() && w.station_depot_stock.empty() && w.stations.empty())
    {
        if (out != nullptr)
            *out = r;
        return;
    }

    // 1. Upkeep, ascending unit id; a unit lost here is erased, its crew with it.
    const int32_t to_loss = std::clamp(p.quarters_to_loss, 1, k_space_quarters_to_loss_ceiling);
    for (auto it = w.space_units.begin(); it != w.space_units.end();)
    {
        space_unit& u = it->second;
        const auto nit = w.nations.find(u.owner);
        if (nit != w.nations.end() && nit->second.treasury >= u.upkeep)
        {
            // BL-1802: a standing cost paid after the return is written, booked on the
            // next one as its `upkeep` (FINANCE.md § The monthly return), as a space
            // asset's upkeep is.
            const float before = nit->second.treasury;
            nit->second.treasury -= u.upkeep;
            book_space_charge(nit->second, before);
            u.unpaid_quarters = 0;
            r.upkeep_paid += u.upkeep;
            ++r.paid;
            ++it;
            continue;
        }
        ++r.unpaid;
        if (++u.unpaid_quarters >= to_loss)
        {
            ++r.lost;
            r.crew_lost += u.crew;
            it = w.space_units.erase(it);
            continue;
        }
        ++it;
    }

    prune_space_bombard_orders(w); // BL-1599: a lost unit takes its standing bombard order with it

    // 2. Depot stock: a station gone takes its stock with it.
    for (auto it = w.station_depot_stock.begin(); it != w.station_depot_stock.end();)
        it = (w.stations.count(it->first) == 0) ? w.station_depot_stock.erase(it) : std::next(it);

    // 3. The fill, ascending station id: up to the cap, off the depot's shelf (the
    // owner's home shelf, or its base's below - BL-1604, `depot_market_of`), as far
    // as the shelf (under the ceiling) and the treasury allow. The Dock is the depot (Ben,
    // 2026-12-28), and it stocks fuel only for a nation that has space units to fuel.
    std::set<entity_id> flyers;
    for (const auto& [uid, u] : w.space_units)
        flyers.insert(u.owner);
    const std::size_t pr = static_cast<std::size_t>(rt::propellant);
    for (const auto& [sid, st] : w.stations)
    {
        if (flyers.count(st.owner) == 0)
            continue;
        const int depots = working_modules(w, stp, sid, station_module_kind::dock);
        if (depots == 0)
            continue;
        const float cap = std::min(k_space_depot_stock_max,
                                   static_cast<float>(depots) * std::max(0.0f, p.depot_stock_per_depot));
        const auto dit = w.station_depot_stock.find(sid);
        const float have = dit == w.station_depot_stock.end() ? 0.0f : dit->second;
        float want = cap - have;
        if (!(want > 0.0f))
            continue;
        // What the orbital market there holds first (SPACE_ASSETS.md § The orbital market).
        if (const auto oit = w.orbital_markets.find(st.node.body); oit != w.orbital_markets.end())
        {
            const float part = std::min(want, std::max(0.0f, oit->second.inventory[pr]));
            const float paid = part > 0.0f ? orbital_buy(w, st.owner, st.node.body, rt::propellant, part, p.reservation_mult)
                                           : -1.0f;
            const float unmet = paid >= 0.0f ? want - part : want;
            oit->second.hauler_want[pr] += part > 0.0f ? want - part : want; // the rest is wanted there too
            if (paid >= 0.0f)
            {
                w.station_depot_stock[sid] = have + part;
                r.depot_bought += part;
                r.depot_spent  += paid;
            }
            want = unmet;
            if (!(want > 0.0f))
                continue;
        }
        const float held = cap - want;
        const entity_id market = depot_market_of(w, st);
        const auto mit = w.markets.find(market);
        const auto nit = w.nations.find(st.owner);
        if (mit == w.markets.end() || nit == w.nations.end())
            continue;
        market_component& m = mit->second;
        const float price = posted_price(m, pr);
        if (!shelf_admits(m, pr, p.reservation_mult, true) || !(price > 0.0f) || !std::isfinite(price))
            continue;
        want = std::min(want, std::max(0.0f, m.inventory[pr]));
        want = std::min(want, std::max(0.0f, nit->second.treasury) / price);
        if (!(want > 0.0f))
            continue;
        const float credits = want * price;
        m.inventory[pr] = std::max(0.0f, m.inventory[pr] - want);
        // BL-1802: the fill is the depot's running supply, bought after the return is
        // written - booked on the next one inside `upkeep`, with its space part.
        const float before = nit->second.treasury;
        nit->second.treasury -= credits;
        book_space_charge(nit->second, before);
        w.station_depot_stock[sid] = held + want;
        r.depot_bought += want;
        r.depot_spent  += credits;
    }
    if (out != nullptr)
        *out = r;
}
