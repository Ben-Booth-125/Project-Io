#include "rocket_flights.hpp"

#include "economy_system.hpp" // economy_report, pad_intake_basket
#include "embargo.hpp"
#include "nation_tech.hpp"
#include "offworld_base.hpp" // BL-1929: what the bases on a shelf live on
#include "orbital_graph.hpp"
#include "orbital_market.hpp"
#include "recipe_registry.hpp"
#include "space_assets.hpp"  // space_pad_boost, space_spend_boost
#include "space_battle.hpp"  // open_space_battle
#include "space_bombard.hpp" // space_blockaded, space_market_blockaded
#include "space_convoy.hpp"  // space_node_hostile
#include "space_tech_keys.hpp"
#include "space_units.hpp"   // space_armed_units_at, space_market_on_body
#include "supply_system.hpp" // trade_room, dispatch_market_price
#include "war.hpp"           // at_war
#include "world.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

// BL-1923 - see rocket_flights.hpp for the design. This is the arithmetic.

namespace
{

/// Below this a quantity is dust: nothing is loaded for it (the trade pass's own floor).
constexpr float k_dust = 1.0e-4f;

orbital_node surface_of(entity_id body) { return {body, orbital_node_kind::surface}; }
orbital_node low_orbit_of(entity_id body) { return {body, orbital_node_kind::low_orbit}; }

/// The market @p pad stands in, on its own body; null for a pad that is gone.
entity_id pad_market(const world& w, entity_id pad)
{
    const auto bit = w.buildings.find(pad);
    if (bit == w.buildings.end())
        return null_entity;
    const auto tit = w.tiles.find(bit->second.tile);
    return tit == w.tiles.end() ? null_entity : space_market_on_body(w, bit->second.tile, tit->second.body);
}

/// The market at one end of a trip: a pad's, or the orbital market of a station's body.
entity_id end_market(const world& w, entity_id nation, entity_id end)
{
    if (!is_station_of(w, nation, end))
        return pad_market(w, end);
    const entity_id body = w.stations.at(end).node.body;
    return w.orbital_markets.count(body) != 0 ? body : null_entity;
}

/// The node one end of a trip stands at: a pad's surface, or the station's own.
orbital_node end_node(const world& w, entity_id nation, entity_id end)
{
    return is_station_of(w, nation, end) ? w.stations.at(end).node : surface_of(rocket_pad_body(w, nation, end));
}

/// The node @p f is making for, its stop aside.
orbital_node final_node(const world& w, const rocket_flight& f)
{
    if (f.phase == rocket_flight_phase::returning)
        return surface_of(f.from_body);
    if (f.to_station)
        if (const auto it = w.stations.find(f.to_pad); it != w.stations.end())
            return it->second.node;
    return surface_of(f.to_body);
}

/// Is @p f still to stop at its relay on this phase? A relay lost since is flown past: the
/// boost for the whole trip is aboard.
bool relay_ahead(const world& w, const rocket_flight& f)
{
    return f.relay != null_entity && !f.relayed && w.stations.count(f.relay) != 0;
}

/// The node @p f flies toward now: its relay, then the end of its phase.
orbital_node goal_node(const world& w, const rocket_flight& f)
{
    return relay_ahead(w, f) ? w.stations.at(f.relay).node : final_node(w, f);
}

double path_dv(const world& w, orbital_node a, orbital_node b)
{
    if (a == b)
        return 0.0;
    const orbital_path_result p = orbital_path(w, orbital_graph_params{}, a, b);
    return p.ok && std::isfinite(p.dv) ? p.dv : std::numeric_limits<double>::infinity();
}

/// THE WAY (rocket_flights.hpp): straight there when one fuelling covers it, else through the
/// nation's station with a working Dock that makes the trip shortest. Pure.
struct rocket_way
{
    bool      ok    = false;
    entity_id relay = null_entity;
    double    out = 0.0, back = 0.0;
};
rocket_way find_way(const world& w, entity_id nation, entity_id from, entity_id to, bool one_way, double range)
{
    const bool         station = is_station_of(w, nation, to);
    const orbital_node a = end_node(w, nation, from), b = end_node(w, nation, to);
    // The legs flown on one fuelling at the far end: a Dock refuels, a pad does not.
    const auto far_leg = [&](double in, double off) {
        return one_way ? in : station ? std::max(in, off) : in + off;
    };
    rocket_way way;
    way.out  = path_dv(w, a, b);
    way.back = one_way ? 0.0 : path_dv(w, b, a);
    way.ok   = far_leg(way.out, way.back) <= range;
    if (way.ok)
        return way;
    rocket_way best;
    for (const auto& [sid, st] : w.stations) // ascending: a tie keeps the lower id
    {
        if (st.owner != nation || sid == to || !(station_dock_left(w, sid) > k_dust))
            continue;
        const double up = path_dv(w, a, st.node), on = path_dv(w, st.node, b);
        const double off = one_way ? 0.0 : path_dv(w, b, st.node), down = one_way ? 0.0 : path_dv(w, st.node, a);
        if (!(up <= range) || !(far_leg(on, off) <= range) || !(down <= range))
            continue;
        if (!best.ok || up + on + off + down < best.out + best.back)
            best = {true, sid, up + on, off + down};
    }
    return best.ok ? best : way;
}

/// The days one hop takes, as a space unit's move counts them: whole days, at least one.
int32_t hop_days(const world& w, orbital_node a, orbital_node b)
{
    const orbital_path_result p = orbital_path(w, orbital_graph_params{}, a, b);
    if (!p.ok || !std::isfinite(p.days))
        return 1;
    const double d = std::min(std::ceil(p.days), static_cast<double>(k_rocket_hop_days_max));
    return std::max<int32_t>(1, static_cast<int32_t>(d));
}

/// What one load may draw on, and how it is chosen.
struct load_request
{
    entity_id nation = null_entity;
    entity_id from_pad = null_entity, to_pad = null_entity;
    entity_id from_market = null_entity, to_market = null_entity;
    float     purse = 0.0f;
    float     order_cap = 0.0f;  ///< The most weight the orders may load.
    float     total_cap = 0.0f;  ///< The most weight in all.
    /// The share of its source price a unit of the mix must earn (0 on the way home).
    float     margin = 0.0f;
};

/// THE LOAD (rocket_flights.hpp): the pair's orders, ascending id, then the mix by margin
/// per unit of weight. Pure.
rocket_load build_load(const world& w, const recipe_registry& reg, const load_request& q)
{
    rocket_load out;
    const market_component* sp = trade_market_at(w, q.from_market);
    const market_component* dp = trade_market_at(w, q.to_market);
    if (sp == nullptr || dp == nullptr || embargo_refuses(w, q.nation, q.to_market))
        return out;
    const market_component& src = *sp;
    const market_component& dst = *dp;
    const float res_mult = reg.price_band().reservation_mult;
    std::array<float, resource_count> aboard{};
    float purse = std::max(0.0f, q.purse);

    // Load up to @p want of good @p r within weight @p cap; the units loaded.
    const auto take = [&](std::size_t r, float want, float cap) -> float {
        const float unit  = rocket_cargo_weight(r, 1.0f);
        const float price = posted_price(src, r);
        if (!(unit > 0.0f) || !(price > 0.0f) || !std::isfinite(price) || !shelf_admits(src, r, res_mult, true))
            return 0.0f;
        const float qty = std::min({want, src.inventory[r] - aboard[r], (cap - out.weight) / unit, purse / price,
                                    k_rocket_qty_max - aboard[r]});
        if (!(qty > k_dust) || !std::isfinite(qty))
            return 0.0f;
        const float cost = qty * price;
        auto it = std::find_if(out.goods.begin(), out.goods.end(), [r](const rocket_cargo& c) {
            return static_cast<std::size_t>(c.resource) == r;
        });
        if (it == out.goods.end())
            it = out.goods.insert(out.goods.end(), rocket_cargo{static_cast<resource_type>(r), 0.0f, q.from_market, 0.0f});
        it->qty  += qty;
        it->cost += cost;
        aboard[r] += qty;
        out.weight += qty * unit;
        out.cost   += cost;
        out.value  += qty * dispatch_market_price(dst, r);
        purse = std::max(0.0f, purse - cost);
        return qty;
    };

    for (const auto& [id, o] : w.rocket_orders) // ascending id
    {
        if (o.nation != q.nation || o.from_pad != q.from_pad || o.to_pad != q.to_pad)
            continue;
        const float got = take(static_cast<std::size_t>(o.resource), o.qty - o.sent, q.order_cap);
        if (got > 0.0f)
            out.orders.emplace_back(id, got);
    }
    out.order_weight = out.weight;

    // What the nation's own bases there live on stays: the mix loads only what is over it.
    std::array<float, resource_count> kept{};
    if (!w.offworld_bases.empty())
        kept = offworld_life_support_at(w, q.nation, q.from_market);
    for (float& k : kept)
        k *= std::max(0.0f, reg.rockets().base_keep_months);
    struct offer { float score; std::size_t r; };
    std::vector<offer> offers;
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        const float unit = rocket_cargo_weight(r, 1.0f);
        const float pa   = posted_price(src, r);
        if (!(unit > 0.0f) || !(pa > 0.0f) || !(src.inventory[r] - aboard[r] > k_dust))
            continue;
        const float m = dispatch_market_price(dst, r) - pa;
        if (!(m > 0.0f && m > q.margin * pa && std::isfinite(m)))
            continue;
        if (src.inventory[r] - aboard[r] - kept[r] > k_dust)
            offers.push_back({m / unit, r});
        else
            out.kept_back = true;
    }
    std::sort(offers.begin(), offers.end(), [](const offer& a, const offer& b) {
        return a.score != b.score ? a.score > b.score : a.r < b.r;
    });
    for (const offer& o : offers)
    {
        if (!(q.total_cap - out.weight > 0.0f))
            break;
        const float room = trade_room(w, reg, q.to_market, o.r, posted_price(src, o.r), k_rocket_unload_months)
                         - aboard[o.r];
        take(o.r, std::min(room, src.inventory[o.r] - aboard[o.r] - kept[o.r]), q.total_cap);
    }
    return out;
}

/// What the NEXT return load of this pair would earn: the mix for one payload more than the
/// round trips already on their way out will take, less what those take.
float next_return_profit(const world& w, const recipe_registry& reg, const rocket_trip_quote& q, float purse)
{
    std::size_t ahead = 0;
    for (const auto& [id, f] : w.rocket_flights)
        if (f.kind == rocket_flight_kind::trade && !f.one_way && f.phase == rocket_flight_phase::outbound
            && f.nation == q.nation && f.from_pad == q.from_pad && f.to_pad == q.to_pad)
            ++ahead;
    load_request r;
    r.nation      = q.nation;
    r.from_pad    = q.to_pad;
    r.to_pad      = q.from_pad;
    r.from_market = q.to_market;
    r.to_market   = q.from_market;
    r.purse       = purse;
    const auto profit_of = [&](std::size_t loads) {
        r.order_cap = r.total_cap = std::min(q.payload, q.dock_limit) * static_cast<float>(loads);
        return loads == 0 ? 0.0f : build_load(w, reg, r).profit();
    };
    const float p = profit_of(ahead + 1) - profit_of(ahead);
    return std::isfinite(p) ? p : 0.0f;
}

} // namespace

std::vector<entity_id> launch_pads_of(const world& w, entity_id nation)
{
    std::vector<entity_id> out;
    for (const entity_id bid : w.nations.at(nation).state_assets)
        if (const auto bit = w.buildings.find(bid); bit != w.buildings.end() && rocket_pad_running(bit->second)
            && w.tiles.count(bit->second.tile) != 0)
            out.push_back(bid);
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

float rocket_return_load_profit(const world& w, const recipe_registry& reg, entity_id nation,
                                entity_id home_pad, entity_id far_pad)
{
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end() || rocket_pad_body(w, nation, home_pad) == null_entity
        || rocket_pad_body(w, nation, far_pad) == null_entity)
        return 0.0f;
    load_request r;
    r.nation      = nation;
    r.from_pad    = far_pad;
    r.to_pad      = home_pad;
    r.from_market = pad_market(w, far_pad);
    r.to_market   = pad_market(w, home_pad);
    r.purse       = std::max(0.0f, nit->second.treasury);
    r.order_cap = r.total_cap = rocket_stats_of(w, nation, reg.rockets()).payload;
    const float p = build_load(w, reg, r).profit();
    return std::isfinite(p) ? p : 0.0f;
}

namespace {

/// The pad a flight bound for @p pad on @p body uses now: @p pad itself while it is the
/// nation's, else the nation's lowest-id pad there (one rebuilt, or held after a war), else
/// @p pad still, and the flight waits.
entity_id standing_pad(const world& w, entity_id nation, entity_id pad, entity_id body)
{
    if (rocket_pad_body(w, nation, pad) == body)
        return pad;
    entity_id best = null_entity;
    if (const auto nit = w.nations.find(nation); nit != w.nations.end())
        for (const entity_id bid : nit->second.state_assets) // a pure minimum: the order cannot matter
        {
            const auto bit = w.buildings.find(bid);
            if (bit == w.buildings.end() || bit->second.type != building_type::launchpad
                || bit->second.ticks_remaining > 0 || (best != null_entity && bid > best))
                continue;
            if (rocket_pad_body(w, nation, bid) == body)
                best = bid;
        }
    return best != null_entity ? best : pad;
}

/// Put @p f on its way to @p to, the next node of its path.
void depart(const world& w, rocket_flight& f, orbital_node to)
{
    f.next     = to;
    f.hop_days = hop_days(w, f.node, to);
}

/// Goods set down at @p market: an arrived convoy, landed and sold at the next clear as
/// any delivery is.
void land_goods_at(world& w, entity_id nation, entity_id market, entity_id src_market, resource_type r, float qty)
{
    if (!(qty > 0.0f) || !std::isfinite(qty))
        return;
    convoy_component c;
    c.id             = w.allocate_convoy_id();
    c.source_market  = w.markets.count(src_market) != 0 ? src_market : market;
    c.dest_market    = market;
    c.mode           = convoy_mode::space;
    c.cargo_resource = r;
    c.cargo_qty      = qty;
    c.progress       = 1.0f;
    c.speed          = 0.0f;
    c.corp           = nation;
    c.arrived        = true;
    w.convoys.push_back(c);
}

/// What good @p r's shelf at @p market is short of one month's use: what its buyers asked for,
/// those the price turned away included, and what the bases there live on, less what is there.
float shelf_lacks(const world& w, entity_id market, std::size_t r)
{
    const market_component* m = trade_market_at(w, market);
    if (m == nullptr)
        return 0.0f;
    float use = std::max(0.0f, m->demand[r]) + std::max(0.0f, m->hauler_want[r]);
    if (!w.offworld_bases.empty() && w.markets.count(market) != 0)
        use += offworld_life_support_at(w, null_entity, market)[r];
    const float short_ = use - std::max(0.0f, m->inventory[r]);
    return std::isfinite(short_) ? std::max(0.0f, short_) : 0.0f;
}

/// Put a landed load into its hold (rocket_trade.hpp), to come out over the months.
void hold_goods_at(world& w, entity_id nation, entity_id market, entity_id src_market, resource_type r, float qty)
{
    if (!(qty > 0.0f) || !std::isfinite(qty) || trade_market_at(w, market) == nullptr)
        return;
    rocket_hold& h = w.rocket_holds[std::make_tuple(nation, market, r)];
    h.left      += qty;
    h.per_month  = h.left / static_cast<float>(k_rocket_unload_months);
    h.src_market = src_market;
}

/// The load home, bought on the spot at the far pad: off the shelf now, out of the treasury
/// now, and booked as a space charge on the next return.
std::vector<rocket_cargo> buy_return_load(world& w, const recipe_registry& reg, const rocket_flight& f)
{
    load_request r;
    r.nation      = f.nation;
    r.from_pad    = f.to_pad;
    r.to_pad      = f.from_pad;
    r.from_market = end_market(w, f.nation, f.to_pad);
    r.to_market   = rocket_pad_body(w, f.nation, f.from_pad) != null_entity ? pad_market(w, f.from_pad) : null_entity;
    r.purse       = purse_room_ungated_of(w, f.nation);
    r.order_cap = r.total_cap = rocket_stats_of(w, f.nation, reg.rockets()).payload;
    // The way home passes the same Docks: the load is what they have left this month.
    const bool relay = f.relay != null_entity && w.stations.count(f.relay) != 0;
    if (f.to_station)
        r.order_cap = r.total_cap = std::min(r.total_cap, station_dock_left(w, f.to_pad));
    if (relay)
        r.order_cap = r.total_cap = std::min(r.total_cap, station_dock_left(w, f.relay));
    rocket_load load = build_load(w, reg, r);
    if (load.goods.empty())
        return {};
    if (f.to_station)
        station_dock_pass(w, f.to_pad, load.weight);
    if (relay)
        station_dock_pass(w, f.relay, load.weight);
    market_component& src = *trade_market_at(w, r.from_market);
    nation_component& nc  = w.nations.at(f.nation);
    const float before = nc.treasury;
    for (const rocket_cargo& g : load.goods)
    {
        const std::size_t ri = static_cast<std::size_t>(g.resource);
        src.inventory[ri] = std::max(0.0f, src.inventory[ri] - g.qty);
        if (f.to_station)
            src.hauler_want[ri] += g.qty; // the orbital price reads it as the month's buying
        nc.treasury -= g.cost;
        src.traded_out_accum += g.cost; // TRADE.md § The trade value record
    }
    book_space_charge(nc, before);
    for (const auto& [id, units] : load.orders)
        w.rocket_orders.at(id).sent += units;
    return std::move(load.goods);
}

/// The body @p f is making for.
entity_id target_body(const rocket_flight& f)
{
    return f.phase == rocket_flight_phase::returning ? f.from_body : f.to_body;
}

entity_id target_pad(const rocket_flight& f)
{
    return f.phase == rocket_flight_phase::returning ? f.from_pad : f.to_pad;
}

/// May @p f come down today? Its pad stands, is the nation's, is running and serves a
/// market, and the body is blockaded neither for it nor for the nation whose ground the
/// market stands on (SPACE_FLEETS.md § Blockade). A Lander needs no pad.
bool may_land(const world& w, const rocket_flight& f)
{
    const entity_id body = target_body(f);
    if (f.kind == rocket_flight_kind::lander)
        return !space_blockaded(w, f.nation, body);
    if (f.to_station && f.phase == rocket_flight_phase::outbound)
        return is_station_of(w, f.nation, f.to_pad) && w.orbital_markets.count(body) != 0
            && station_dock_working(w, f.to_pad) && !space_blockaded(w, f.nation, body);
    const entity_id pad = target_pad(f);
    if (rocket_pad_body(w, f.nation, pad) != body || !rocket_pad_running(w.buildings.at(pad)))
        return false;
    const entity_id market = pad_market(w, pad);
    return market != null_entity && !space_blockaded(w, f.nation, body) && !space_market_blockaded(w, market);
}

} // namespace

const char* rocket_trip_block_text(rocket_trip_block b)
{
    switch (b)
    {
    case rocket_trip_block::none:             return "";
    case rocket_trip_block::no_pads:          return "Needs a Launchpad of yours on another body, or a station";
    case rocket_trip_block::no_rocketry:      return "Needs Rocketry";
    case rocket_trip_block::unstaffed:        return "The leaving pad is not running";
    case rocket_trip_block::far_unstaffed:    return "The receiving pad is not running";
    case rocket_trip_block::no_market:        return "A pad stands in no market";
    case rocket_trip_block::embargoed:        return "The far market is closed to you by an embargo";
    case rocket_trip_block::blockaded:        return "A blockade closes the way";
    case rocket_trip_block::out_of_range:     return "Out of range";
    case rocket_trip_block::no_rocket:        return "No whole rocket at the pad";
    case rocket_trip_block::boost_short:      return "Not enough boost at the pad";
    case rocket_trip_block::nothing_to_carry: return "Nothing there is worth carrying";
    case rocket_trip_block::does_not_pay:     return "The trip would not pay";
    case rocket_trip_block::feeds_base:       return "What it could carry feeds your own base";
    case rocket_trip_block::dock_idle:        return "The station has no working Dock";
    case rocket_trip_block::dock_full:        return "The station's Dock has passed all it can this month";
    }
    return "";
}

std::vector<entity_id> rocket_trade_pads(const world& w, entity_id nation)
{
    if (w.nations.count(nation) == 0)
        return {};
    std::vector<entity_id> out = launch_pads_of(w, nation);
    std::map<entity_id, entity_id> by_body; // the bodies with none running
    std::set<entity_id> served;
    for (const entity_id pad : out)
        served.insert(rocket_pad_body(w, nation, pad));
    std::vector<entity_id> assets = w.nations.at(nation).state_assets;
    std::sort(assets.begin(), assets.end());
    for (const entity_id id : assets)
        if (const entity_id body = rocket_pad_body(w, nation, id); body != null_entity && served.count(body) == 0)
            by_body.emplace(body, id); // a lower id already stands
    for (const auto& [body, pad] : by_body)
        out.push_back(pad);
    // A pad a standing order names is listed whatever its state, so the order can be read and cleared.
    for (const auto& [id, o] : w.rocket_orders)
        if (o.nation == nation)
            for (const entity_id pad : {o.from_pad, o.to_pad})
                if (rocket_pad_body(w, nation, pad) != null_entity)
                    out.push_back(pad); // a station is listed below
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

std::vector<entity_id> rocket_trade_stations(const world& w, entity_id nation)
{
    std::vector<entity_id> out;
    for (const auto& [sid, st] : w.stations) // ascending
        if (st.owner == nation && w.orbital_markets.count(st.node.body) != 0)
            out.push_back(sid);
    return out;
}

namespace
{
/// Days along the cheapest path from @p a to @p b, hop by hop; -1 where none runs.
int32_t path_days(const world& w, orbital_node a, orbital_node b)
{
    if (a == b)
        return 0;
    const orbital_path_result p = orbital_path(w, orbital_graph_params{}, a, b);
    if (!p.ok || p.nodes.size() < 2)
        return -1;
    int32_t days = 0;
    for (std::size_t i = 0; i + 1 < p.nodes.size(); ++i)
        days = std::min(k_rocket_hop_days_max, days + hop_days(w, p.nodes[i], p.nodes[i + 1]));
    return days;
}
} // namespace

int32_t rocket_trip_days(const world& w, entity_id from, entity_id to)
{
    return path_days(w, surface_of(from), surface_of(to));
}

namespace
{
/// Days from @p a to @p b, by way of @p relay when it still stands.
int32_t days_by(const world& w, orbital_node a, entity_id relay, orbital_node b)
{
    const auto it = w.stations.find(relay);
    if (relay == null_entity || it == w.stations.end())
        return path_days(w, a, b);
    const int32_t x = path_days(w, a, it->second.node), y = path_days(w, it->second.node, b);
    return x < 0 || y < 0 ? -1 : x + y;
}
} // namespace

int32_t rocket_trip_days(const world& w, const rocket_trip_quote& q, bool back)
{
    const orbital_node a = end_node(w, q.nation, q.from_pad), b = end_node(w, q.nation, q.to_pad);
    return back ? days_by(w, b, q.relay, a) : days_by(w, a, q.relay, b);
}

int32_t rocket_flight_days_total(const world& w, const rocket_flight& f)
{
    rocket_flight out = f;
    out.phase = rocket_flight_phase::outbound;
    const orbital_node far = final_node(w, out), home = surface_of(f.from_body);
    return f.phase == rocket_flight_phase::returning ? days_by(w, far, f.relay, home) : days_by(w, home, f.relay, far);
}

rocket_flight_wait rocket_flight_waiting(const world& w, const rocket_flight& f)
{
    if (f.hop_days > 0)
        return rocket_flight_wait::none;
    if (space_node_hostile(w, f.nation, f.node))
        return rocket_flight_wait::battle;
    const entity_id body = target_body(f);
    if (!may_land(w, f))
    {
        if (f.to_station && f.phase == rocket_flight_phase::outbound)
        {
            if (!station_dock_working(w, f.to_pad))
                return rocket_flight_wait::dock_idle;
        }
        else if (f.kind == rocket_flight_kind::trade)
        {
            const entity_id pad = target_pad(f);
            if (rocket_pad_body(w, f.nation, pad) != body)
                return rocket_flight_wait::pad_gone;
            if (!rocket_pad_running(w.buildings.at(pad)))
                return rocket_flight_wait::pad_unstaffed;
            if (pad_market(w, pad) == null_entity)
                return rocket_flight_wait::pad_no_market;
        }
        return rocket_flight_wait::blockade;
    }
    return path_days(w, f.node, goal_node(w, f)) < 0 ? rocket_flight_wait::no_path : rocket_flight_wait::none;
}

const char* rocket_flight_wait_text(rocket_flight_wait r)
{
    switch (r)
    {
    case rocket_flight_wait::none:          return "";
    case rocket_flight_wait::battle:        return "Its escort is fighting";
    case rocket_flight_wait::blockade:      return "A blockade keeps it from landing";
    case rocket_flight_wait::pad_gone:      return "The Launchpad it is bound for is gone or mothballed";
    case rocket_flight_wait::pad_unstaffed: return "The Launchpad it is bound for is not running";
    case rocket_flight_wait::pad_no_market: return "The Launchpad it is bound for stands in no market";
    case rocket_flight_wait::no_path:       return "No way on from here";
    case rocket_flight_wait::dock_idle:     return "The station it is bound for has no working Dock";
    }
    return "";
}

float rocket_boost_price(const world& w, const recipe_registry& reg, entity_id pad)
{
    const auto bit = w.buildings.find(pad);
    return bit == w.buildings.end()
        ? 0.0f
        : rocket_boost_method_price(w, reg, pad, pad_boost_method(w, owner_nation_of(w, pad), bit->second));
}

float rocket_boost_method_price(const world& w, const recipe_registry& reg, entity_id pad, uint8_t method)
{
    const auto mit = w.markets.find(pad_market(w, pad));
    if (mit == w.markets.end())
        return 0.0f;
    const std::array<float, resource_count> basket = pad_intake_basket(reg.space_assets(), method);
    double price = 0.0;
    for (std::size_t r = 0; r < resource_count; ++r)
        if (basket[r] > 0.0f)
            price += static_cast<double>(basket[r]) * posted_price(mit->second, r);
    return std::isfinite(price) ? static_cast<float>(std::max(0.0, price)) : 0.0f;
}

rocket_trip_quote quote_rocket_trip(const world& w, const recipe_registry& reg, entity_id nation,
                                    entity_id from_pad, entity_id to_pad, float committed)
{
    rocket_trip_quote q;
    q.nation    = nation;
    q.from_pad  = from_pad;
    q.to_pad    = to_pad;
    q.from_body = rocket_pad_body(w, nation, from_pad);
    q.to_body   = rocket_end_body(w, nation, to_pad);
    q.to_station = is_station_of(w, nation, to_pad);
    const auto no = [&q](rocket_trip_block b) -> rocket_trip_quote& {
        q.block = b;
        return q;
    };
    if (q.from_body == null_entity || q.to_body == null_entity || (q.from_body == q.to_body && !q.to_station))
        return no(rocket_trip_block::no_pads);

    // The figures a surface shows even for a trip that cannot fly today.
    const rocket_params& p = reg.rockets();
    const rocket_stats   s = rocket_stats_of(w, nation, p);
    const building_component& from = w.buildings.at(from_pad);
    q.one_way    = !q.to_station && w.buildings.at(to_pad).one_way_arrivals;
    q.payload    = s.payload;
    q.range      = s.range_dv;
    q.wear       = s.wear;
    q.boost_held = space_pad_boost(w, from_pad);
    q.from_market = pad_market(w, from_pad);
    q.to_market   = end_market(w, nation, to_pad);
    const rocket_way way = find_way(w, nation, from_pad, to_pad, q.one_way, s.range_dv);
    if (!std::isfinite(way.out) || !std::isfinite(way.back) || !(way.out > 0.0))
        return no(rocket_trip_block::out_of_range);
    q.relay   = way.relay;
    q.dv_out  = static_cast<float>(way.out);
    q.dv_back = static_cast<float>(way.back);
    // What the Docks on the way pass: a month's most, and what is left of this one's.
    float dock_left = std::numeric_limits<float>::infinity();
    q.dock_limit    = dock_left;
    for (const entity_id sid : {q.relay, q.to_station ? to_pad : null_entity})
        if (sid != null_entity)
        {
            dock_left    = std::min(dock_left, station_dock_left(w, sid));
            q.dock_limit = std::min(q.dock_limit, station_dock_limit(w.stations.at(sid).level));
        }
    if (!q.one_way)
        q.boost_back = rocket_leg_boost(p, s, way.back, std::min(s.payload, q.dock_limit));

    if (!nation_has_mechanic(w, nation, space_keys::dispatch))
        return no(rocket_trip_block::no_rocketry);
    if (!rocket_pad_running(from))
        return no(rocket_trip_block::unstaffed);
    if (q.to_station ? !station_dock_working(w, to_pad) : !rocket_pad_running(w.buildings.at(to_pad)))
        return no(q.to_station ? rocket_trip_block::dock_idle : rocket_trip_block::far_unstaffed);
    if (q.from_market == null_entity || q.to_market == null_entity)
        return no(rocket_trip_block::no_market);
    q.boost_price  = rocket_boost_price(w, reg, from_pad);
    q.rocket_price = posted_price(w.markets.at(q.from_market), static_cast<std::size_t>(resource_type::rockets));
    if (embargo_refuses(w, nation, q.to_market))
        return no(rocket_trip_block::embargoed);
    if (space_trade_blockaded(w, nation, q.from_market, q.to_station ? q.from_market : q.to_market)
        || space_blockaded(w, nation, q.to_body))
        return no(rocket_trip_block::blockaded);
    if (!way.ok)
        return no(rocket_trip_block::out_of_range);
    if (!(dock_left > k_dust))
        return no(rocket_trip_block::dock_full);

    // The weight the bank can lift, the way home already set aside. A ten-thousandth is held
    // back, so a load trimmed to it never asks a float more than the bank holds.
    const double per_weight = way.out * s.boost_per_dv_weight;
    double lift = s.payload;
    if (per_weight > 0.0)
        lift = std::min(lift, (static_cast<double>(q.boost_held) * 0.9999 - q.boost_back) / per_weight - p.dry);
    const float cap = std::isfinite(lift) ? std::min(dock_left, static_cast<float>(std::max(0.0, lift))) : 0.0f;

    load_request r;
    r.nation      = nation;
    r.from_pad    = from_pad;
    r.to_pad      = to_pad;
    r.from_market = q.from_market;
    r.to_market   = q.to_market;
    r.purse       = std::max(0.0f, purse_room_ungated_of(w, nation) - std::max(0.0f, committed));
    r.order_cap   = std::min(s.payload, dock_left);
    r.total_cap   = cap;
    r.margin      = reg.dispatch_margin();
    q.load        = build_load(w, reg, r);
    if (q.load.order_weight > cap)
    {
        // An order waits for the boost it needs, unless the bank is as full as it can be.
        if (q.boost_held < reg.space_assets().boost_cap)
        {
            q.boost_out = rocket_leg_boost(p, s, way.out, q.load.weight);
            return no(rocket_trip_block::boost_short);
        }
        r.order_cap = cap;
        q.load      = build_load(w, reg, r);
    }
    q.boost_out = rocket_leg_boost(p, s, way.out, q.load.weight);
    if (!q.one_way)
        q.return_profit = next_return_profit(w, reg, q, std::max(0.0f, r.purse - q.load.cost));

    if (!rocket_pad_has_rocket(w, from_pad))
        return no(rocket_trip_block::no_rocket);
    // A station is worth a trip for what comes down from it alone.
    if (q.load.goods.empty() && !(q.to_station && q.return_profit > 0.0f && cap > 0.0f))
        return no(!(cap > 0.0f)      ? rocket_trip_block::boost_short
                  : q.load.kept_back ? rocket_trip_block::feeds_base
                                     : rocket_trip_block::nothing_to_carry);
    if (!(q.boost() <= q.boost_held))
        return no(rocket_trip_block::boost_short);
    if (q.load.orders.empty()
        && !(q.load.profit() + q.return_profit >= q.trip_cost() * (1.0f + std::max(0.0f, p.launch_margin))))
        return no(rocket_trip_block::does_not_pay);
    q.block = rocket_trip_block::none;
    return q;
}

uint32_t launch_rocket_trip(world& w, const recipe_registry& reg, economy_report& report,
                            const rocket_trip_quote& q, float* io_committed)
{
    (void)reg;
    // The world the quote read: refused whole when it has moved.
    const auto mit = w.markets.find(q.from_market);
    const auto nit = w.nations.find(q.nation);
    if (!q.flies() || mit == w.markets.end() || nit == w.nations.end() || trade_market_at(w, q.to_market) == nullptr
        || !rocket_pad_has_rocket(w, q.from_pad) || !(space_pad_boost(w, q.from_pad) >= q.boost())
        || w.rocket_flights.size() >= k_rocket_flights_max)
        return 0;
    for (const rocket_cargo& g : q.load.goods)
        if (!(mit->second.inventory[static_cast<std::size_t>(g.resource)] >= g.qty))
            return 0;
    for (const auto& [id, units] : q.load.orders)
        if (w.rocket_orders.count(id) == 0)
            return 0;
    if ((q.relay != null_entity && !is_station_of(w, q.nation, q.relay))
        || (q.to_station && !is_station_of(w, q.nation, q.to_pad)))
        return 0;
    const orbital_node first = q.relay != null_entity ? w.stations.at(q.relay).node : end_node(w, q.nation, q.to_pad);
    const orbital_path_result path = orbital_path(w, orbital_graph_params{}, surface_of(q.from_body), first);
    if (!path.ok || path.nodes.size() < 2)
        return 0;

    // Every check passed: write.
    rocket_pad_take(w, q.from_pad);
    space_spend_boost(w, q.from_pad, q.boost());
    auto& bought = report.purchases[std::make_pair(q.nation, q.from_market)];
    auto& wanted = report.wants[std::make_pair(q.nation, q.from_market)];
    auto& traded = report.trade_purchases[std::make_pair(q.nation, q.from_market)];
    for (const rocket_cargo& g : q.load.goods)
    {
        const std::size_t ri = static_cast<std::size_t>(g.resource);
        mit->second.inventory[ri] = std::max(0.0f, mit->second.inventory[ri] - g.qty);
        bought[ri] += g.qty; // billed at the posted price by the clear
        traded[ri] += g.qty; // and named as a trade's purchase in the return
        wanted[ri] += g.qty; // and read by the price as any bid is
        mit->second.traded_out_accum += g.cost; // TRADE.md § The trade value record
    }
    if (io_committed != nullptr)
        *io_committed += q.load.cost;
    for (const auto& [id, units] : q.load.orders)
        w.rocket_orders.at(id).sent += units;

    rocket_flight f;
    f.nation    = q.nation;
    f.kind      = rocket_flight_kind::trade;
    f.phase     = rocket_flight_phase::outbound;
    f.one_way   = q.one_way;
    f.from_pad  = q.from_pad;
    f.to_pad    = q.to_pad;
    f.from_body = q.from_body;
    f.to_body   = q.to_body;
    f.node      = surface_of(q.from_body);
    f.cargo     = q.load.goods;
    f.to_station = q.to_station;
    f.relay      = q.relay;
    station_dock_pass(w, q.relay, q.load.weight);
    if (q.to_station)
        station_dock_pass(w, q.to_pad, q.load.weight);
    depart(w, f, path.nodes[1]); // it lifts off now
    const uint32_t id = w.next_rocket_id++;
    w.rocket_flights.emplace(id, std::move(f));
    return id;
}

int run_rocket_launches(world& w, const recipe_registry& reg, economy_report& report,
                        std::map<entity_id, float>& committed, std::vector<rocket_trip_quote>* launched)
{
    w.station_dock_used.clear(); // a new month at every Dock
    for (auto it = w.rocket_orders.begin(); it != w.rocket_orders.end();) // ascending
    {
        // An order between pads the nation no longer holds can never fly again.
        if (rocket_pad_body(w, it->second.nation, it->second.from_pad) == null_entity
            || rocket_end_body(w, it->second.nation, it->second.to_pad) == null_entity)
        {
            it = w.rocket_orders.erase(it);
            continue;
        }
        it->second.sent = 0.0f; // a new month
        ++it;
    }
    std::vector<entity_id> nations;
    for (const auto& [nid, nc] : w.nations)
        if (!nc.ended)
            nations.push_back(nid);
    std::sort(nations.begin(), nations.end());
    int n = 0;
    for (const entity_id nid : nations)
    {
        const std::vector<entity_id> pads = launch_pads_of(w, nid);
        std::vector<entity_id> ends = pads;
        for (const entity_id sid : rocket_trade_stations(w, nid))
            ends.push_back(sid);
        if (pads.empty() || ends.size() < 2)
            continue;
        // What the month has already agreed to: the trades before this, and what the pads drew.
        float& agreed = committed[nid];
        if (const auto sit = report.pad_spend.find(nid); sit != report.pad_spend.end())
            agreed += sit->second;
        // BL-1868: and what its SHQs bought this month (run_shq_intake), billed by the same clear.
        if (const auto sit = report.shq_spend.find(nid); sit != report.shq_spend.end())
            agreed += sit->second;
        // STANDING ORDERS FIRST, over every pair, then the paying mix. A pad whose order waits
        // for boost launches nothing else this month, so the bank fills for it.
        std::set<entity_id> held;
        for (const bool orders : {true, false})
            for (const entity_id from : pads)
                for (const entity_id to : ends)
                {
                    // Each launch takes a whole rocket, so the pad's count bounds the loop.
                    while (from != to && held.count(from) == 0 && rocket_pad_has_rocket(w, from))
                    {
                        const rocket_trip_quote q = quote_rocket_trip(w, reg, nid, from, to, agreed);
                        if (orders && q.load.orders.empty())
                            break;
                        if (orders && q.block == rocket_trip_block::boost_short)
                            held.insert(from);
                        if (launch_rocket_trip(w, reg, report, q, &agreed) == 0)
                            break;
                        ++n;
                        if (launched != nullptr)
                            launched->push_back(q);
                    }
                }
    }
    return n;
}

entity_id rocket_flight_market(const world& w, const rocket_flight& f)
{
    if (f.to_station && f.phase == rocket_flight_phase::outbound)
        return end_market(w, f.nation, f.to_pad);
    if (f.kind == rocket_flight_kind::lander || rocket_pad_body(w, f.nation, target_pad(f)) != target_body(f))
        return null_entity;
    return pad_market(w, target_pad(f));
}

float rocket_cargo_bound_for(const world& w, entity_id dest, std::size_t r)
{
    float n = 0.0f;
    for (const auto& [id, f] : w.rocket_flights) // ascending
        for (const rocket_cargo& g : f.cargo)
            if (static_cast<std::size_t>(g.resource) == r && rocket_flight_market(w, f) == dest)
                n += g.qty;
    for (const auto& [key, held] : w.rocket_holds) // ascending
        if (std::get<1>(key) == dest && static_cast<std::size_t>(std::get<2>(key)) == r)
            n += held.left;
    return n;
}

void run_rocket_unloading(world& w)
{
    if (w.rocket_holds.empty())
        return;
    // What each shelf still lacks this month, shared by its holds in key order.
    std::map<std::pair<entity_id, std::size_t>, float> lacks;
    for (auto it = w.rocket_holds.begin(); it != w.rocket_holds.end();)
    {
        const auto [nation, market, good] = it->first;
        rocket_hold&      held = it->second;
        const std::size_t r    = static_cast<std::size_t>(good);
        if (trade_market_at(w, market) == nullptr || w.nations.count(nation) == 0)
        {
            it = w.rocket_holds.erase(it);
            continue;
        }
        const auto [lit, fresh] = lacks.try_emplace({market, r}, 0.0f);
        if (fresh)
            lit->second = shelf_lacks(w, market, r);
        float part = std::min(held.left, std::max(held.per_month, lit->second));
        if (held.left - part <= k_dust)
            part = held.left;
        lit->second = std::max(0.0f, lit->second - part);
        if (w.markets.count(market) != 0)
            land_goods_at(w, nation, market, held.src_market, good, part);
        else
            (void)orbital_sell(w, nation, market, good, part);
        held.left -= part;
        held.src_market = null_entity; // the lane is recorded once a load, by its first part
        it = held.left > 0.0f ? std::next(it) : w.rocket_holds.erase(it);
    }
}

std::map<std::pair<entity_id, std::size_t>, float> rocket_supply_ahead(const world& w)
{
    std::map<std::pair<entity_id, std::size_t>, float> out;
    constexpr float k_window = static_cast<float>(k_rocket_unload_months * 30); // days
    for (const auto& [id, f] : w.rocket_flights) // ascending
    {
        if (f.cargo.empty())
            continue;
        const entity_id market = rocket_flight_market(w, f);
        const int       days   = market == null_entity ? -1 : rocket_flight_days_left(w, f);
        const float     near_  = days < 0 ? 0.0f : 1.0f - static_cast<float>(days) / k_window;
        if (!(near_ > 0.0f))
            continue;
        for (const rocket_cargo& g : f.cargo)
            out[{market, static_cast<std::size_t>(g.resource)}] += g.qty * near_;
    }
    // Weighed cargo to a month's unloading, by the rule that will unload it.
    for (auto& [key, n] : out)
        n = std::min(n, std::max(n / static_cast<float>(k_rocket_unload_months), shelf_lacks(w, key.first, key.second)));
    return out;
}

int rocket_flight_days_left(const world& w, const rocket_flight& f)
{
    const orbital_node goal = final_node(w, f);
    const orbital_node at   = f.hop_days > 0 ? f.next : f.node;
    const entity_id    via  = relay_ahead(w, f) ? f.relay : null_entity;
    const int days = std::max(0, f.hop_days);
    if (at == goal && via == null_entity)
        return days;
    const int32_t rest = days_by(w, at, via, goal);
    if (rest < 0)
        return -1;
    return days + rest + (f.hop_days <= 0 ? 1 : 0); // and the day it departs
}

void run_rocket_day(world& w, const recipe_registry& reg, rocket_day_report* out)
{
    rocket_day_report r;
    std::vector<uint32_t> ids;
    ids.reserve(w.rocket_flights.size());
    for (const auto& [id, f] : w.rocket_flights) // ascending
        ids.push_back(id);

    for (const uint32_t id : ids)
    {
        const auto it = w.rocket_flights.find(id);
        if (it == w.rocket_flights.end())
            continue;
        rocket_flight& f = it->second;
        if (w.nations.count(f.nation) == 0)
        {
            w.rocket_flights.erase(it); // nobody's
            continue;
        }
        if (f.kind == rocket_flight_kind::trade)
        {
            f.from_pad = standing_pad(w, f.nation, f.from_pad, f.from_body);
            if (!f.to_station)
                f.to_pad = standing_pad(w, f.nation, f.to_pad, f.to_body);
            else if (f.phase == rocket_flight_phase::outbound && !is_station_of(w, f.nation, f.to_pad))
            {
                // The station is gone: it turns for home with its cargo, by the stop it has passed.
                f.phase   = rocket_flight_phase::returning;
                f.relayed = !f.relayed;
            }
        }
        if (f.hop_days > 0)
        {
            if (--f.hop_days > 0)
                continue; // between nodes: nobody meets it there
            f.node = f.next;
        }

        // 1. INTERDICTION at the node it stands at (SPACE_FLEETS.md § Space convoys).
        if (space_node_hostile(w, f.nation, f.node))
        {
            if (space_armed_units_at(w, f.nation, f.node).empty())
            {
                ++r.lost; // the rocket and its cargo
                rocket_loss gone{f.nation, f.kind, f.phase, f.from_body, f.to_body, f.node, 0.0f, f.colonists};
                for (const rocket_cargo& g : f.cargo)
                    gone.cargo += g.qty;
                r.cargo_lost += gone.cargo;
                r.losses.push_back(gone); // BL-1925: reported, never stored
                if (f.kind == rocket_flight_kind::lander) // BL-1926
                {
                    lander_report lr;
                    lr.flight    = id;
                    lr.fate      = lander_fate::shot_down;
                    lr.nation    = f.nation;
                    lr.body      = f.to_body;
                    lr.colonists = f.colonists;
                    note_lander_report(w, lr);
                }
                w.rocket_flights.erase(it);
                continue;
            }
            // ESCORTED: the meeting opens the battle with every nation at war with the owner
            // armed here, ascending, and the flight waits until it is decided.
            std::vector<entity_id> foes;
            for (const auto& [uid, u] : w.space_units) // ascending
                if (u.owner != f.nation && u.node == f.node && u.state != space_unit_state::in_transit
                    && space_unit_firepower(u) > 0.0f && at_war(w, f.nation, u.owner))
                    foes.push_back(u.owner);
            std::sort(foes.begin(), foes.end());
            foes.erase(std::unique(foes.begin(), foes.end()), foes.end());
            for (const entity_id foe : foes)
            {
                bool opened = false;
                (void)open_space_battle(w, f.nation, foe, f.node, &opened);
                r.battles += opened ? 1 : 0;
            }
            ++r.stopped;
            continue;
        }

        // It has reached its stop: refuelled, it flies on today.
        if (relay_ahead(w, f) && f.node == w.stations.at(f.relay).node)
            f.relayed = true;

        // 2. DOWN: it lands, or it holds off in low orbit; at a station, beside it.
        if (!relay_ahead(w, f) && f.node == final_node(w, f))
        {
            if (!may_land(w, f))
            {
                if (f.node.kind == orbital_node_kind::surface)
                    f.node = low_orbit_of(target_body(f));
                f.next = f.node;
                ++r.waiting;
                continue;
            }
            if (f.kind == rocket_flight_kind::lander)
            {
                const rocket_flight down = f; // the founding may touch any store
                land_rocket_lander(w, reg, down);
                if (!w.lander_reports.empty() && w.lander_reports.back().flight == 0) // BL-1926
                    w.lander_reports.back().flight = id; // the landing does not know its id
                w.rocket_flights.erase(id);
                ++r.landers;
                continue;
            }
            const bool docked = f.to_station && f.phase == rocket_flight_phase::outbound;
            const entity_id market = docked ? f.to_body : pad_market(w, target_pad(f));
            // BL-1968: cargo set down on another body, the first time and every time.
            if (f.phase == rocket_flight_phase::outbound && f.from_body != f.to_body
                && std::any_of(f.cargo.begin(), f.cargo.end(), [](const rocket_cargo& g) { return g.qty > 0.0f; }))
                mark_deed(w, f.nation, deed_mark::rocket_delivered);
            for (const rocket_cargo& g : f.cargo)
                hold_goods_at(w, f.nation, market, g.src_market, g.resource, g.qty);
            f.cargo.clear();
            const float left = 1.0f - rocket_stats_of(w, f.nation, reg.rockets()).wear;
            if (f.phase == rocket_flight_phase::returning)
            {
                building_component& pad = w.buildings.at(f.from_pad);
                pad.rockets = std::min(k_pad_rockets_max, pad.rockets + left);
                w.rocket_flights.erase(it);
                ++r.home;
                continue;
            }
            ++r.landed;
            if (f.one_way)
            {
                land_goods_at(w, f.nation, market, pad_market(w, f.from_pad), resource_type::rockets, left);
                w.rocket_flights.erase(it);
                continue;
            }
            // THE RETURN LEAVES AT ONCE, with what pays, or empty. Its boost is aboard.
            f.cargo = buy_return_load(w, reg, f);
            f.phase   = rocket_flight_phase::returning;
            f.relayed = false;
        }

        // 3. THE NEXT HOP of the cheapest path from where it stands.
        const orbital_node goal = goal_node(w, f);
        const orbital_path_result path = orbital_path(w, orbital_graph_params{}, f.node, goal);
        if (!path.ok || path.nodes.size() < 2
            || (path.nodes[1] == goal && !relay_ahead(w, f) && !may_land(w, f)))
        {
            f.next = f.node;
            ++r.waiting;
            continue;
        }
        depart(w, f, path.nodes[1]);
    }
    if (out != nullptr)
        *out = std::move(r);
}
