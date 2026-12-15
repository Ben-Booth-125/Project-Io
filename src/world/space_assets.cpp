#include "space_assets.hpp"

#include "components.hpp"
#include "market_clearing.hpp" // market_for_tile (BL-1582: the home market)
#include "nation_tech.hpp"     // nation_has_mechanic (BL-1582: the launch gate)
#include "orbital_graph.hpp"   // orbital_path, orbital_slot_capacity (BL-1581)
#include "space_bombard.hpp"    // BL-1599: space_blockaded
#include "rocket_trade.hpp"     // BL-1922: a launch uses a whole rocket up
#include "space_tech_keys.hpp"
#include "world.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <vector>

// BL-1327, BL-1581, BL-1582 — see space_assets.hpp for the design. This is the arithmetic.

bool space_launch_legal_node(space_asset_class cls, orbital_node_kind k, bool home_body)
{
    const bool orbital = orbital_node_is_orbital(k);
    switch (cls)
    {
        case space_asset_class::satellite:      return orbital;
        case space_asset_class::station_core:   return orbital;
        case space_asset_class::station_module: return orbital; // its station's node (stations.cpp)
        case space_asset_class::rover:          return !orbital && !home_body;
        case space_asset_class::crewed_mission: return orbital || !home_body;
    }
    return false;
}

bool space_slot_legal(space_asset_class cls, space_slot slot)
{
    switch (cls)
    {
        case space_asset_class::satellite:      return slot == space_slot::orbit;
        case space_asset_class::rover:          return slot == space_slot::surface;
        case space_asset_class::crewed_mission: return slot == space_slot::orbit || slot == space_slot::surface;
        case space_asset_class::station_module: return slot == space_slot::orbit;
        case space_asset_class::station_core:   return slot == space_slot::orbit;
    }
    return false;
}

entity_id space_home_body_of(const world& w, entity_id nation)
{
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end())
        return null_entity;
    if (nit->second.capital_tile != null_entity)
    {
        const auto tit = w.tiles.find(nit->second.capital_tile);
        if (tit != w.tiles.end() && w.bodies.count(tit->second.body) != 0)
            return tit->second.body;
    }
    return w.bodies.count(w.home_body) != 0 ? w.home_body : null_entity;
}

int orbital_slots_held(const world& w, orbital_node n)
{
    int held = 0;
    for (const auto& [aid, a] : w.space_assets) // std::map: ascending
        if (space_class_holds_slot(a.cls) && a.state != space_asset_state::lost && a.node == n)
            ++held;
    return held;
}

entity_id space_launch_pad_of(const world& w, entity_id nation, entity_id body)
{
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end() || body == null_entity)
        return null_entity;
    std::vector<entity_id> ids(nit->second.state_assets.begin(), nit->second.state_assets.end());
    std::sort(ids.begin(), ids.end());
    for (const entity_id bid : ids)
    {
        const auto bit = w.buildings.find(bid);
        if (bit == w.buildings.end())
            continue;
        const building_component& b = bit->second;
        if (b.type != building_type::launchpad || b.ticks_remaining > 0 || b.decommissioned
            || b.state_idle || !(b.workforce_assigned > 0.0f))
            continue;
        const auto tit = w.tiles.find(b.tile);
        if (tit != w.tiles.end() && tit->second.body == body)
            return bid;
    }
    return null_entity;
}

bool space_has_staffed_pad(const world& w, entity_id nation, entity_id body)
{
    return space_launch_pad_of(w, nation, body) != null_entity;
}

float space_launch_boost(const space_asset_params& p, space_asset_class cls, double dv)
{
    const std::size_t ci = static_cast<std::size_t>(cls);
    if (ci >= space_asset_class_count || !std::isfinite(dv) || dv < 0.0)
        return std::numeric_limits<float>::infinity();
    const float c  = p.components_lot[ci];
    const float pr = p.propellant_per_dv[ci] * static_cast<float>(dv);
    const float n  = c + pr;
    if (!std::isfinite(c) || c < 0.0f || !std::isfinite(pr) || pr < 0.0f || !std::isfinite(n))
        return std::numeric_limits<float>::infinity();
    return n;
}

namespace
{
/// BL-1922 - THE LATER BOOST METHODS (SPACE_ASSETS.md § Boost), method 1 first; method 0 is
/// the dials'. First cut, in-band. At base prices method 0 costs 29.8 credits a boost, these
/// 26.9, 22.8 and 18.1. Appended, never reordered: a saved pad holds the index.
constexpr boost_method k_later_boost_methods[] = {
    {"Dense propellants", space_keys::boost_dense,
     {{{resource_type::spacecraft_components, 0.25f}, {resource_type::propellant, 0.75f}}}, 3.0f},
    // Propellant alone: an off-world base that cracks its own ice needs nothing shipped in.
    {"Propellant only", space_keys::boost_propellant_only,
     {{{resource_type::propellant, 1.25f}, {}}}, 2.5f},
    {"Reusable stages", space_keys::boost_reusable,
     {{{resource_type::spacecraft_components, 0.10f}, {resource_type::propellant, 0.70f}}}, 4.0f},
};
static_assert(std::size(k_later_boost_methods) + 1 == k_boost_method_count
              && k_boost_method_count - 1 <= k_boost_method_max);
} // namespace

boost_method boost_method_at(const space_asset_params& p, uint8_t index)
{
    if (index > 0 && index < k_boost_method_count)
        return k_later_boost_methods[index - 1u];
    const float share = std::isfinite(p.boost_components_share)
        ? std::clamp(p.boost_components_share, 0.0f, 1.0f) : 0.0f;
    boost_method m;
    m.name    = "Expendable stages";
    m.goods   = {{{resource_type::spacecraft_components, share}, {resource_type::propellant, 1.0f - share}}};
    m.per_day = std::isfinite(p.boost_per_day) ? std::max(0.0f, p.boost_per_day) : 0.0f;
    return m;
}

bool boost_method_open(const world& w, entity_id nation, uint8_t index)
{
    return index == 0
        || (index < k_boost_method_count
            && nation_has_mechanic(w, nation, k_later_boost_methods[index - 1u].mechanic));
}

uint8_t pad_boost_method(const world& w, entity_id nation, const building_component& b)
{
    return boost_method_open(w, nation, b.boost_method) ? b.boost_method : uint8_t{0};
}

bool set_pad_boost_method(world& w, entity_id nation, entity_id pad, uint8_t index)
{
    if (rocket_pad_body(w, nation, pad) == null_entity || !boost_method_open(w, nation, index))
        return false;
    w.buildings.at(pad).boost_method = index;
    return true;
}

float space_pad_boost(const world& w, entity_id pad)
{
    const auto bit = w.buildings.find(pad);
    return bit == w.buildings.end() ? 0.0f : bit->second.boost;
}

bool space_spend_boost(world& w, entity_id pad, float need)
{
    const auto bit = w.buildings.find(pad);
    if (bit == w.buildings.end() || !std::isfinite(need) || need < 0.0f || !(bit->second.boost >= need))
        return false;
    bit->second.boost = std::max(0.0f, bit->second.boost - need);
    return true;
}

entity_id space_home_market(const world& w, entity_id nation)
{
    const entity_id home = space_home_body_of(w, nation);
    if (home == null_entity)
        return null_entity;
    const auto nit = w.nations.find(nation);
    if (nit != w.nations.end() && nit->second.capital_tile != null_entity
        && w.tiles.count(nit->second.capital_tile) != 0)
    {
        const entity_id m = market_for_tile(w, nit->second.capital_tile);
        const auto mit = w.markets.find(m);
        if (mit != w.markets.end() && mit->second.body == home)
            return m;
    }
    entity_id best = null_entity;
    for (const auto& [mid, mc] : w.markets)
        if (mc.body == home && (best == null_entity || mid < best))
            best = mid;
    return best;
}

namespace {

/// A body's distance from the star in AU: its own orbital radius if it orbits
/// the star, else its top-level ancestor's (a moon reads its planet's). The
/// walk is bounded, so a malformed parent cycle cannot hang the tick.
float heliocentric_au(const world& w, entity_id body)
{
    entity_id cur = body;
    for (int hop = 0; hop < 8; ++hop)
    {
        const auto bit = w.bodies.find(cur);
        if (bit == w.bodies.end())
            return 0.0f;
        const body_component& b = bit->second;
        if (b.parent == null_entity || w.bodies.count(b.parent) == 0)
            return std::isfinite(b.orbital_radius_au) ? b.orbital_radius_au : 0.0f;
        cur = b.parent;
    }
    return 0.0f;
}

/// The key a satellite role needs; empty for `none`.
std::string_view role_key(space_satellite_role r)
{
    switch (r)
    {
        case space_satellite_role::comms:       return space_keys::role_comms;
        case space_satellite_role::navigation:  return space_keys::role_navigation;
        case space_satellite_role::observation: return space_keys::role_observation;
        case space_satellite_role::survey:      return space_keys::role_survey;
        case space_satellite_role::none:        break;
    }
    return {};
}

bool role_in_range(space_satellite_role r)
{
    return static_cast<std::size_t>(r) < space_satellite_role_count;
}

/// The path's quarters, days over `days_per_quarter` rounded down, clamped in
/// float before the cast.
int32_t path_quarters(const space_asset_params& p, double days, int32_t cap)
{
    if (!(p.days_per_quarter > 0.0f) || !std::isfinite(days) || !(days > 0.0))
        return 0;
    const double q = std::floor(days / static_cast<double>(p.days_per_quarter));
    if (!std::isfinite(q) || q <= 0.0)
        return 0;
    return static_cast<int32_t>(std::min(q, static_cast<double>(cap)));
}

} // namespace

float space_heliocentric_au(const world& w, entity_id body)
{
    return heliocentric_au(w, body);
}

space_launch_quote quote_space_launch(const world& w, const space_asset_params& p,
                                      entity_id nation, space_asset_class cls,
                                      orbital_node node, space_satellite_role role,
                                      entity_id from_body)
{
    space_launch_quote q;
    // Untrusted-input discipline: the enum values are range-checked as values,
    // so a caller passing a cast integer is refused, not indexed out of bounds.
    if (static_cast<std::size_t>(cls) >= space_asset_class_count
        || static_cast<int>(node.kind) >= orbital_node_kind_count || !role_in_range(role)
        || (cls == space_asset_class::satellite) == (role == space_satellite_role::none))
    {
        q.result = space_launch_result::rejected_invalid;
        return q;
    }
    const auto nit = w.nations.find(nation);
    if (nation == null_entity || nit == w.nations.end())
    {
        q.result = space_launch_result::rejected_unknown_nation;
        return q;
    }
    // BL-1807: the launch rises from @p from_body's pad, the home body's when none is named.
    const entity_id home = from_body != null_entity ? from_body : space_home_body_of(w, nation);
    const auto bit = w.bodies.find(node.body);
    const auto hit = w.bodies.find(home);
    if (home == null_entity || node.body == null_entity || bit == w.bodies.end() || hit == w.bodies.end()
        || hit->second.type == body_type::star)
    {
        q.result = space_launch_result::rejected_unknown_body;
        return q;
    }
    const bool at_home = node.body == home;
    if (bit->second.type == body_type::star || !space_launch_legal_node(cls, node.kind, at_home)
        || !orbital_node_valid(w, node)) // BL-1822: a giant has no surface node
    {
        q.result = space_launch_result::rejected_illegal_destination;
        return q;
    }

    // The reach tier: only the travel-time floor reads it now.
    const bool surface = node.kind == orbital_node_kind::surface;
    float au = 0.0f;
    if (at_home)
        q.reach = space_reach::home_orbit;
    else if (bit->second.parent == home || (from_body != null_entity && hit->second.parent == node.body))
        // A moon of the launch body, or (BL-1807, from an off-world pad) the body it circles.
        q.reach = surface ? space_reach::moon_surface : space_reach::moon_orbit;
    else
    {
        q.reach = surface ? space_reach::far_surface : space_reach::far_orbit;
        au = std::fabs(heliocentric_au(w, node.body) - heliocentric_au(w, home));
    }

    // BL-1582: the gate. Rocketry for every class; the role's key for a
    // satellite; the core's key for a station core. (Module and upgrade keys:
    // stations.cpp, before it calls the launch.)
    if (!nation_has_mechanic(w, nation, space_keys::dispatch)
        || (cls == space_asset_class::satellite && !nation_has_mechanic(w, nation, role_key(role)))
        || (cls == space_asset_class::station_core && !nation_has_mechanic(w, nation, space_keys::station_core)))
    {
        q.result = space_launch_result::rejected_tech_locked;
        return q;
    }
    q.pad = space_launch_pad_of(w, nation, home);
    if (q.pad == null_entity)
    {
        q.result = space_launch_result::rejected_no_launchpad;
        return q;
    }
    q.boost_held   = space_pad_boost(w, q.pad);
    q.rocket_ready = rocket_pad_has_rocket(w, q.pad);
    // BL-1599 (SPACE_FLEETS.md § Blockade): no launch from a blockaded body reaches orbit.
    if (space_blockaded(w, nation, home))
    {
        q.result = space_launch_result::rejected_blockaded;
        return q;
    }
    // BL-1581: a slot-holding class needs a free slot at the node.
    if (space_class_holds_slot(cls) && orbital_slots_held(w, node) >= orbital_slot_capacity(w, node))
    {
        q.result = space_launch_result::rejected_no_slot;
        return q;
    }

    // The path from the home surface prices the thrust and times the trip.
    const orbital_path_result path =
        orbital_path(w, orbital_graph_params{}, orbital_node{home, orbital_node_kind::surface}, node);
    if (!path.ok || !std::isfinite(path.dv) || path.dv < 0.0 || !std::isfinite(path.days) || path.days < 0.0)
    {
        q.result = space_launch_result::rejected_no_route;
        return q;
    }
    q.dv   = path.dv;
    q.days = path.days;

    const std::size_t ci = static_cast<std::size_t>(cls);
    const std::size_t ri = static_cast<std::size_t>(q.reach);
    // Clamp in float before the cast: a huge separation (or a huge dial) must
    // never reach an out-of-range int conversion.
    const int32_t cap     = p.max_extra_quarters > 0 ? p.max_extra_quarters : 0;
    const float   extra_q = std::floor(p.far_quarters_per_au * au);
    const float   extra_c = (std::isfinite(extra_q) && extra_q > 0.0f) ? std::min(extra_q, static_cast<float>(cap)) : 0.0f;
    const int32_t floor_q = p.travel_quarters[ri] + static_cast<int32_t>(extra_c);
    q.travel_quarters = std::max(floor_q, path_quarters(p, path.days, cap + p.travel_quarters[ri]));

    q.credits = p.launch_cost[ci] + p.credits_per_dv * static_cast<float>(path.dv);
    q.boost   = space_launch_boost(p, cls, path.dv);
    if (!std::isfinite(q.credits) || q.credits < 0.0f || q.travel_quarters < 0
        || !std::isfinite(p.upkeep[ci]) || p.upkeep[ci] < 0.0f || !std::isfinite(q.boost))
    {
        q.result = space_launch_result::rejected_invalid;
        return q;
    }
    // BL-1637 (§ Boost): the goods are the pad's banked boost, bought already.
    if (!(q.boost_held >= q.boost))
    {
        q.result = space_launch_result::rejected_boost;
        return q;
    }
    // BL-1922 (TRADE.md § The rocket is a good): every launch uses one whole rocket up.
    if (!q.rocket_ready)
    {
        q.result = space_launch_result::rejected_no_rocket;
        return q;
    }
    q.cost = q.credits;
    if (!(nit->second.treasury >= q.cost))
    {
        q.result = space_launch_result::rejected_insufficient_treasury;
        return q;
    }
    q.result = space_launch_result::launched;
    return q;
}

space_launch_quote launch_space_asset(world& w, const space_asset_params& p,
                                      entity_id nation, space_asset_class cls,
                                      orbital_node node, space_satellite_role role,
                                      entity_id from_body)
{
    const int econ_tick = w.current_econ_tick; // the tick about to run (header)
    space_launch_quote q = quote_space_launch(w, p, nation, cls, node, role, from_body);
    if (q.result != space_launch_result::launched)
        return q; // rejected whole: nothing above wrote to `w`

    // Every check has passed; only now does the world move.
    space_asset a;
    a.id    = w.create_entity();
    a.owner = nation;
    a.cls   = cls;
    a.node  = node;
    a.dest  = {node.body, space_slot_of(node.kind)};
    a.role  = role;
    a.state = space_asset_state::in_transit;
    a.launch_tick  = econ_tick;
    a.arrival_tick = econ_tick + q.travel_quarters;
    a.upkeep       = p.upkeep[static_cast<std::size_t>(cls)];
    a.unpaid_quarters = 0;
    a.launch_cost     = q.cost;
    // BL-1614: the transit leaves the home surface at the launch tick. A travel-0
    // launch arrives in this same quarter's step, which clears it again.
    a.transit_from = {from_body != null_entity ? from_body : space_home_body_of(w, nation),
                      orbital_node_kind::surface}; // BL-1807: the launch body's surface
    a.depart_tick  = econ_tick;

    space_spend_boost(w, q.pad, q.boost); // the quote proved the pad holds it
    rocket_pad_take(w, q.pad);            // and a whole rocket, which does not come back
    w.nations.at(nation).treasury -= q.cost;
    w.space_assets.emplace(a.id, a);
    q.asset = a.id;
    return q;
}

satellite_order retask_satellite(world& w, entity_id nation, entity_id asset, space_satellite_role role)
{
    satellite_order r;
    if (!role_in_range(role) || role == space_satellite_role::none)
        return r; // rejected_invalid
    if (w.nations.count(nation) == 0)
    {
        r.result = satellite_order_result::rejected_unknown_nation;
        return r;
    }
    const auto ait = w.space_assets.find(asset);
    if (ait == w.space_assets.end())
    {
        r.result = satellite_order_result::rejected_unknown_asset;
        return r;
    }
    space_asset& a = ait->second;
    if (a.owner != nation)
    {
        r.result = satellite_order_result::rejected_not_owner;
        return r;
    }
    if (a.cls != space_asset_class::satellite)
        return r; // rejected_invalid
    if (a.state == space_asset_state::lost || a.role == role)
    {
        r.result = satellite_order_result::rejected_state;
        return r;
    }
    if (!nation_has_mechanic(w, nation, role_key(role)))
    {
        r.result = satellite_order_result::rejected_tech_locked;
        return r;
    }
    a.role = role;
    r.result = satellite_order_result::ok;
    return r;
}

satellite_order quote_move_satellite(const world& w, const space_asset_params& p, entity_id nation,
                                     entity_id asset, orbital_node to, space_launch_quote* detail)
{
    (void)p; // BL-1787: no move is priced
    satellite_order r;
    space_launch_quote q;
    const auto finish = [&]() {
        if (detail != nullptr)
            *detail = q;
        return r;
    };
    if (static_cast<int>(to.kind) >= orbital_node_kind_count)
        return finish(); // rejected_invalid
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end())
    {
        r.result = satellite_order_result::rejected_unknown_nation;
        return finish();
    }
    const auto ait = w.space_assets.find(asset);
    if (ait == w.space_assets.end())
    {
        r.result = satellite_order_result::rejected_unknown_asset;
        return finish();
    }
    const space_asset& a = ait->second;
    if (a.owner != nation)
    {
        r.result = satellite_order_result::rejected_not_owner;
        return finish();
    }
    if (a.cls != space_asset_class::satellite)
        return finish(); // rejected_invalid
    // BL-1787: a satellite holds the orbit it is launched to (Ben, 2026-12-02).
    r.result = satellite_order_result::rejected_fixed_orbit;
    return finish();
}

satellite_order move_satellite(world& w, const space_asset_params& p, entity_id nation,
                               entity_id asset, orbital_node to)
{
    // BL-1787: the quote refuses every move; nothing is drawn, debited or moved.
    return quote_move_satellite(w, p, nation, asset, to, nullptr);
}

void run_space_asset_step(world& w, const space_asset_params& p, int econ_tick,
                          space_asset_step_report* out)
{
    space_asset_step_report r;
    const int32_t loss_at =
        std::clamp(p.quarters_to_loss, int32_t{1}, k_space_quarters_to_loss_ceiling);
    for (auto& [id, a] : w.space_assets) // std::map: ascending id
    {
        if (a.launch_tick == econ_tick)
        {
            ++r.launched;
            r.launch_spent += a.launch_cost;
        }
        if (a.state == space_asset_state::lost)
            continue;
        if (a.state == space_asset_state::in_transit)
        {
            if (econ_tick < a.arrival_tick)
                continue; // still travelling; no upkeep in transit
            a.state = space_asset_state::active;
            a.transit_from = {}; // BL-1614: arrived — no transit to draw
            a.depart_tick  = 0;
            ++r.arrived;
        }

        // In place: pay the quarter whole, or pay nothing.
        const auto nit = w.nations.find(a.owner);
        const bool can_pay = nit != w.nations.end() && std::isfinite(a.upkeep) && a.upkeep >= 0.0f
                          && nit->second.treasury >= a.upkeep;
        if (can_pay)
        {
            // BL-1539's leak, the same shape as garrison pay: a standing cost paid after
            // the return is written, booked on the next return as its `upkeep`, inside its
            // net (Ben, 2026-11-07). The exact difference, so the nets still telescope.
            const float before = nit->second.treasury;
            nit->second.treasury -= a.upkeep;
            book_space_charge(nit->second, before); // BL-1802: upkeep, and its space part
            r.upkeep_paid += a.upkeep;
            a.unpaid_quarters = 0;
            a.state = space_asset_state::active;
            ++r.paid;
        }
        else
        {
            ++r.unpaid;
            // The bound is tested BEFORE the count moves, so the count never
            // passes loss_at (<= the ceiling) and can never overflow.
            if (a.unpaid_quarters >= loss_at - 1)
            {
                a.unpaid_quarters = loss_at;
                a.state = space_asset_state::lost;
                ++r.lost;
            }
            else
            {
                ++a.unpaid_quarters;
                a.state = space_asset_state::decaying;
            }
        }
    }
    if (out != nullptr)
        *out = r;
}
