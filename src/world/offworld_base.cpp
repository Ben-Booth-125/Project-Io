#include "offworld_base.hpp"

#include "construction.hpp"    // construct_nation, construction_initial_workforce
#include "economy_system.hpp"  // k_labour_share: the heads a Launchpad's staffing takes
#include "logistics.hpp"       // lay_road_edge, road_edge_neighbour, invalidate_logistics_caches
#include "market_clearing.hpp" // maybe_spawn_market, market_for_tile
#include "nation_tech.hpp"     // nation_has_mechanic
#include "orbital_graph.hpp"   // orbital_path
#include "province.hpp"        // partition_body_if_unpartitioned, province_holder_for
#include "recipe_registry.hpp" // rockets(), price_band(), the Launchpad's construction basket
#include "space_assets.hpp"    // space_home_body_of, space_pad_boost, space_spend_boost
#include "space_bombard.hpp"   // space_blockaded
#include "space_tech_keys.hpp" // space_keys::base_founding
#include "space_units.hpp"     // space_quote_lot, space_take_lot, space_hull_retired
#include "stations.hpp"        // k_astronaut_pool_max
#include "survey_system.hpp"   // survey_tile_mapped
#include "world.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>

// See offworld_base.hpp for the rules. Docs: NATIONS.md § Off-world bases.

namespace {

/// Does a centre or a building stand on @p tile?
bool tile_occupied(const world& w, entity_id tile)
{
    for (const auto& [cid, t] : w.population_centre_tile)
        if (t == tile)
            return true;
    for (const auto& [bid, b] : w.buildings)
        if (b.tile == tile)
            return true;
    return false;
}

entity_id owner_of(const world& w, entity_id tile)
{
    const auto it = w.tile_to_nation.find(tile);
    return it != w.tile_to_nation.end() ? it->second : null_entity;
}

void set_province_holder(world& w, uint32_t pid, entity_id holder)
{
    const auto& v = w.provinces.provinces;
    const auto it = std::lower_bound(v.begin(), v.end(), pid,
                                     [](const province& p, uint32_t x) { return p.id < x; });
    if (it == v.end() || it->id != pid)
        return;
    const std::size_t i = static_cast<std::size_t>(it - v.begin());
    if (w.province_holder.size() < v.size())
        w.province_holder.resize(v.size(), null_entity);
    w.province_holder[i] = holder;
}

/// The ground half of a founding: is @p tile land @p nation may found a base on now? The
/// launch asks it of the chosen tile, and the landing asks it again.
offworld_base_result site_result(const world& w, entity_id nation, entity_id tile)
{
    const auto tit = w.tiles.find(tile);
    if (tile == null_entity || tit == w.tiles.end())
        return offworld_base_result::rejected_invalid;
    const tile_component& tc = tit->second;
    const auto bit = w.bodies.find(tc.body);
    if (bit == w.bodies.end() || bit->second.type == body_type::star || bit->second.grid_width <= 0
        || bit->second.grid_height <= 0 || tc.body == space_home_body_of(w, nation) || tc.body == w.home_body
        || is_water(tc.substrate))
        return offworld_base_result::rejected_invalid;
    if (!survey_tile_mapped(w, nation, tc.body, tc.grid_x, tc.grid_y))
        return offworld_base_result::rejected_unmapped;
    // BL-1798 (prospecting rework): a base stands only on a fully prospected province.
    if (!survey_tile_id_prospected(w, nation, tile))
        return offworld_base_result::rejected_unprospected;
    const uint32_t pid = w.provinces.province_of(tile);
    if (owner_of(w, tile) != null_entity || tile_occupied(w, tile)
        || (pid != 0 && province_holder_for(w, pid) != null_entity))
        return offworld_base_result::rejected_claimed;
    return offworld_base_result::ok;
}

/// Squared grid distance between two tiles of one body, columns wrapping.
long long tile_distance_sq(const world& w, const tile_component& a, const tile_component& b)
{
    const auto bit = w.bodies.find(a.body);
    const long long gw = bit != w.bodies.end() ? bit->second.grid_width : 0;
    long long dx = std::llabs(static_cast<long long>(a.grid_x) - b.grid_x);
    if (gw > 0 && gw - dx < dx)
        dx = gw - dx;
    const long long dy = static_cast<long long>(a.grid_y) - b.grid_y;
    return dx * dx + dy * dy;
}

/// The most populous of @p nation's live centres on @p body (any body when null) holding
/// more than @p above thousand; ties to the lower id. Null when none does.
entity_id most_populous_centre(const world& w, entity_id nation, entity_id body, int32_t above)
{
    entity_id best = null_entity;
    int32_t   best_pop = 0;
    for (const auto& [cid, tile] : w.population_centre_tile) // order-free: max people, ties lowest id
    {
        const auto pit = w.population_centres.find(cid);
        if (pit == w.population_centres.end() || pit->second.razed || pit->second.population <= above)
            continue;
        const auto tit = w.tiles.find(tile);
        if (tit == w.tiles.end() || (body != null_entity && tit->second.body != body)
            || owner_of(w, tile) != nation)
            continue;
        const int32_t pop = pit->second.population;
        if (best == null_entity || pop > best_pop || (pop == best_pop && cid < best))
        {
            best = cid;
            best_pop = pop;
        }
    }
    return best;
}

/// A Lander's goods by resource: a Launchpad's own construction basket, as a site draws it.
std::array<float, resource_count> launchpad_parts(const recipe_registry& reg)
{
    return reg.resource_build_cost_for(building_type::launchpad, resource_type::iron_ore, no_recipe);
}

/// Does @p nation hold a Launchpad on @p body in any state (the build door's cap, BL-1615)?
bool holds_pad_on(const world& w, entity_id nation, entity_id body)
{
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end())
        return false;
    for (const entity_id bid : nit->second.state_assets) // any-of: order is moot
    {
        const auto bit = w.buildings.find(bid);
        if (bit == w.buildings.end() || bit->second.type != building_type::launchpad)
            continue;
        const auto tit = w.tiles.find(bit->second.tile);
        if (tit != w.tiles.end() && tit->second.body == body)
            return true;
    }
    return false;
}

/// Stand the base's Launchpad, complete and staffed, through the ordinary build door
/// (unpriced, as a founding build: its parts were aboard). On @p base_tile, else on the
/// nearest tile of the province the door admits, ties to the lower row, then column.
/// Null when the door admits none.
entity_id stand_base_pad(world& w, const recipe_registry& reg, entity_id nation, entity_id base_tile)
{
    const tile_component base = w.tiles.at(base_tile);
    std::vector<entity_id> tiles{base_tile};
    if (const province* pr = w.provinces.find(w.provinces.province_of(base_tile)))
    {
        for (const entity_id t : pr->tiles)
            if (t != base_tile && w.tiles.count(t) != 0)
                tiles.push_back(t);
        std::sort(tiles.begin() + 1, tiles.end(), [&](entity_id a, entity_id b) {
            const tile_component& ta = w.tiles.at(a);
            const tile_component& tb = w.tiles.at(b);
            const long long da = tile_distance_sq(w, base, ta), db = tile_distance_sq(w, base, tb);
            if (da != db) return da < db;
            if (ta.grid_y != tb.grid_y) return ta.grid_y < tb.grid_y;
            return ta.grid_x < tb.grid_x;
        });
    }
    for (const entity_id t : tiles)
    {
        entity_id pad = null_entity;
        if (construct_nation(w, reg, nation, t, building_type::launchpad, resource_type::iron_ore, no_recipe, pad,
                             /*founding=*/true) != construction_result::placed)
            continue;
        // It came down whole: the site's build ends today, as `advance_construction_to`
        // ends one. A Launchpad anchors no supply and the base's market already stands, so
        // a completion does nothing else for it.
        building_component& b = w.buildings.at(pad);
        if (b.ticks_remaining > 0)
            b.completion_day = std::clamp(w.construction_quarter_day, 1, k_construction_quarter_days);
        b.ticks_remaining       = 0;
        b.days_remaining        = 0;
        b.build_day_milli       = 0;
        b.build_rate_permille   = 0;
        b.build_paid_days       = 0;
        b.build_arrears_milli   = 0;
        b.build_credit_paid     = 0.0f;
        b.construction_progress = 0.0f;
        return pad;
    }
    return null_entity;
}

} // namespace

int offworld_base_count(const world& w, entity_id nation)
{
    if (nation == null_entity || w.offworld_bases.empty())
        return 0;
    int n = 0;
    for (const auto& [cid, b] : w.offworld_bases) // ascending centre id
    {
        (void)b;
        const entity_id tile = offworld_base_tile(w, cid);
        const auto pit = w.population_centres.find(cid);
        if (tile != null_entity && owner_of(w, tile) == nation && pit != w.population_centres.end()
            && !pit->second.razed)
            ++n;
    }
    return n;
}

int offworld_base_limit(const world& w, entity_id nation, const offworld_base_params& p)
{
    const float lim = nation_scalar(w, nation, modifier_subject::offworld_base_limit, effect_target{},
                                    static_cast<float>(p.base_limit_start));
    if (!std::isfinite(lim) || lim <= 0.0f)
        return 0;
    return static_cast<int>(std::lround(std::min(lim, 1.0e6f)));
}

bool offworld_base_under_limit(const world& w, entity_id nation, const offworld_base_params& p)
{
    return offworld_base_count(w, nation) + landers_in_flight(w, nation) < offworld_base_limit(w, nation, p);
}

int32_t lander_colonists(const offworld_base_params& p)
{
    const double need = static_cast<double>(construction_initial_workforce(building_type::launchpad))
                      / static_cast<double>(k_labour_share);
    // The share is a float: round its last bits away before rounding up to whole heads.
    const int32_t staff = static_cast<int32_t>(std::ceil(need - 1.0e-4));
    return std::clamp(std::max(staff, p.min_colonists), 1, k_rocket_colonists_max);
}

bool offworld_base_home_moon(const world& w, entity_id nation, entity_id body)
{
    const auto it = w.bodies.find(body);
    if (it == w.bodies.end() || it->second.type != body_type::moon || it->second.parent == null_entity)
        return false;
    const entity_id p = it->second.parent;
    return p == space_home_body_of(w, nation) || p == w.home_body;
}

bool offworld_base_body_open(const world& w, entity_id nation, entity_id body)
{
    return offworld_base_home_moon(w, nation, body) && nation_has_mechanic(w, nation, space_keys::base_founding);
}

int landers_in_flight(const world& w, entity_id nation)
{
    int n = 0;
    for (const auto& [id, f] : w.rocket_flights)
        n += f.kind == rocket_flight_kind::lander && f.nation == nation ? 1 : 0;
    return n;
}

lander_quote quote_lander(const world& w, const recipe_registry& reg, entity_id nation, entity_id pad,
                          entity_id tile, const offworld_base_params& p)
{
    lander_quote q;
    q.nation = nation;
    q.pad    = pad;
    q.tile   = tile;
    const auto nit = w.nations.find(nation);
    if (nation == null_entity || nit == w.nations.end() || nit->second.ended)
    {
        q.result = offworld_base_result::rejected_unknown_nation;
        return q;
    }
    q.result = offworld_base_result::ok;
    const auto refuse = [&q](offworld_base_result r) { // the first refusal is the reason
        if (q.result == offworld_base_result::ok)
            q.result = r;
    };
    q.treasury   = nit->second.treasury;
    q.bases      = offworld_base_count(w, nation);
    q.in_flight  = landers_in_flight(w, nation);
    q.base_limit = offworld_base_limit(w, nation, p);

    // ---- The nation, then the ground. ----
    if (!nation_has_mechanic(w, nation, space_keys::base_founding))
        refuse(offworld_base_result::rejected_tech_locked);
    if (!offworld_base_under_limit(w, nation, p)) // BL-1817
        refuse(offworld_base_result::rejected_base_limit);
    const offworld_base_result ground = site_result(w, nation, tile);
    if (ground != offworld_base_result::ok)
        refuse(ground);
    if (const auto tit = w.tiles.find(tile); tit != w.tiles.end())
    {
        q.to_body    = tit->second.body;
        if (ground == offworld_base_result::ok && !offworld_base_body_open(w, nation, q.to_body))
            refuse(offworld_base_result::rejected_tech_locked);
        q.province   = w.provinces.province_of(tile);
        q.stands_pad = !holds_pad_on(w, nation, q.to_body);
        for (const auto& [id, f] : w.rocket_flights) // any-of
            if (f.kind == rocket_flight_kind::lander && f.nation == nation
                && (f.tile == tile || (q.province != 0 && w.provinces.province_of(f.tile) == q.province)))
                refuse(offworld_base_result::rejected_in_flight);
    }

    // ---- The pad and the way there. ----
    q.from_body = rocket_pad_body(w, nation, pad);
    if (q.from_body == null_entity || !rocket_pad_running(w.buildings.at(pad)))
        refuse(offworld_base_result::rejected_no_pad);
    const rocket_params& rp = reg.rockets();
    const rocket_stats   rs = rocket_stats_of(w, nation, rp);
    q.range = rs.range_dv;
    bool routed = false;
    if (q.from_body != null_entity)
    {
        if (q.from_body == q.to_body)
            refuse(offworld_base_result::rejected_same_body);
        if (space_blockaded(w, nation, q.from_body))
            refuse(offworld_base_result::rejected_blockaded);
        if (q.to_body != null_entity && q.from_body != q.to_body)
        {
            const orbital_path_result path =
                orbital_path(w, orbital_graph_params{}, orbital_node{q.from_body, orbital_node_kind::surface},
                             orbital_node{q.to_body, orbital_node_kind::surface});
            routed = path.ok && std::isfinite(path.dv) && std::isfinite(path.days);
            if (routed)
            {
                q.dv    = static_cast<float>(path.dv);
                q.days  = static_cast<float>(path.days);
                q.boost = rocket_leg_boost(rp, rs, path.dv, p.lander_weight);
            }
        }
    }
    if (!routed)
        refuse(offworld_base_result::rejected_no_route);
    if (!(q.dv <= q.range))
        refuse(offworld_base_result::rejected_range);

    // ---- The people. ----
    q.colonists = lander_colonists(p);
    if (q.from_body != null_entity)
        q.colonist_centre = most_populous_centre(w, nation, q.from_body, q.colonists);
    if (q.colonist_centre == null_entity)
        refuse(offworld_base_result::rejected_no_people);

    // ---- The goods, off the pad's shelf. ----
    std::array<float, resource_count> lot = launchpad_parts(reg);
    for (const lander_good& g : p.starter)
        lot[static_cast<std::size_t>(g.resource)] += std::max(0.0f, g.qty);
    if (q.from_body != null_entity)
        q.market = space_market_on_body(w, w.buildings.at(pad).tile, q.from_body);
    const auto mit = w.markets.find(q.market);
    const bool shelf = q.market != null_entity && mit != w.markets.end();
    space_unit_params sup;
    sup.reservation_mult = reg.price_band().reservation_mult; // BL-1172: it governs every goods draw
    double goods_credits = 0.0;
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        if (!(lot[r] > 0.0f))
            continue;
        lander_quote_good g;
        g.resource = static_cast<resource_type>(r);
        g.need     = lot[r];
        if (shelf)
        {
            std::array<float, resource_count> one{};
            one[r]  = lot[r];
            float c = 0.0f;
            g.held  = mit->second.inventory[r];
            g.price = posted_price(mit->second, r);
            g.ok    = space_quote_lot(w, sup, q.market, one, &c);
            goods_credits += static_cast<double>(g.need) * static_cast<double>(g.price);
        }
        q.goods.push_back(g);
    }
    q.goods_credits = static_cast<float>(goods_credits);
    q.pad_credits   = std::max(0.0f, reg.live_build_credits(building_type::launchpad, resource_type::iron_ore, no_recipe));
    if (!shelf)
        refuse(offworld_base_result::rejected_no_market);
    else
    {
        float quoted = 0.0f;
        if (!space_quote_lot(w, sup, q.market, lot, &quoted))
            refuse(offworld_base_result::rejected_goods_short);
        else
            q.goods_credits = quoted;
    }
    q.credits = q.goods_credits + q.pad_credits;

    // ---- The rocket, the boost and the money. ----
    if (q.from_body != null_entity)
    {
        q.rockets_held = w.buildings.at(pad).rockets;
        q.boost_held   = space_pad_boost(w, pad);
    }
    if (!rocket_pad_has_rocket(w, pad))
        refuse(offworld_base_result::rejected_no_rocket);
    if (!std::isfinite(q.boost) || !(q.boost_held >= q.boost))
        refuse(offworld_base_result::rejected_boost_short);
    if (!std::isfinite(q.credits) || !(q.treasury >= q.credits))
        refuse(offworld_base_result::rejected_treasury);
    return q;
}

lander_launch launch_lander(world& w, const recipe_registry& reg, entity_id nation, entity_id pad,
                            entity_id tile, const offworld_base_params& p)
{
    lander_launch out;
    out.quote = quote_lander(w, reg, nation, pad, tile, p);
    const lander_quote& q = out.quote;
    if (!q.ok())
        return out;

    // Every check passed: write.
    std::array<float, resource_count> lot{};
    for (const lander_quote_good& g : q.goods)
        lot[static_cast<std::size_t>(g.resource)] = g.need;
    rocket_pad_take(w, pad);            // checked above, as the boost is
    space_spend_boost(w, pad, q.boost);
    space_take_lot(w, nation, q.market, lot, q.credits); // the goods, and the Launchpad's credits with them
    w.population_centres.at(q.colonist_centre).population -= q.colonists;

    rocket_flight f;
    f.nation    = nation;
    f.kind      = rocket_flight_kind::lander;
    f.phase     = rocket_flight_phase::outbound;
    f.one_way   = true;
    f.from_pad  = pad;
    f.from_body = q.from_body;
    f.to_body   = q.to_body;
    f.node = f.next = orbital_node{q.from_body, orbital_node_kind::surface};
    f.colonists = q.colonists;
    f.tile      = tile;
    for (const lander_good& g : p.starter) // the starter goods; the parts are the pad it stands
    {
        if (!(g.qty > 0.0f))
            continue;
        rocket_cargo c;
        c.resource   = g.resource;
        c.qty        = g.qty;
        c.src_market = q.market;
        for (const lander_quote_good& row : q.goods)
            if (row.resource == g.resource)
                c.cost = row.price * g.qty;
        f.cargo.push_back(c);
    }
    out.flight = w.next_rocket_id++;
    w.rocket_flights.emplace(out.flight, std::move(f));
    return out;
}

offworld_base_op found_offworld_base(world& w, const recipe_registry& reg, entity_id nation, entity_id tile,
                                     int32_t colonists)
{
    offworld_base_op op;
    const auto nit = w.nations.find(nation);
    if (nation == null_entity || nit == w.nations.end())
    {
        op.result = offworld_base_result::rejected_unknown_nation;
        return op;
    }
    if (colonists < 1 || colonists > k_rocket_colonists_max)
        return op; // rejected_invalid
    op.result = site_result(w, nation, tile);
    if (op.result != offworld_base_result::ok)
        return op;
    const tile_component tc   = w.tiles.at(tile);
    const entity_id      body = tc.body;
    const auto           bit  = w.bodies.find(body);

    // ---- Every check passed: write. --------------------------------------
    // 1. The partition, on a body with none.
    op.partitioned = partition_body_if_unpartitioned(w, body);
    const uint32_t pid = w.provinces.province_of(tile);

    // 2. The province's unowned tiles become the nation's, ascending.
    std::vector<entity_id> claim;
    if (const province* pr = w.provinces.find(pid))
    {
        for (const entity_id t : pr->tiles)
            if (owner_of(w, t) == null_entity)
                claim.push_back(t);
    }
    else
        claim.push_back(tile); // a tile no partition reaches: the base holds its own ground
    nation_component& nc = w.nations.at(nation);
    for (const entity_id t : claim)
    {
        w.set_tile_nation(t, nation);
        nc.tiles.push_back(t);
        if (const auto ct = w.tiles.find(t); ct != w.tiles.end())
            for (std::size_t r = 0; r < resource_count; ++r)
                nc.resource_abundance[r] += ct->second.resource_deposit[r];
    }
    if (pid != 0)
        set_province_holder(w, pid, nation);
    op.province = pid;
    op.tiles_claimed = static_cast<int32_t>(claim.size());

    // 3. The population centre, with every colonist aboard.
    const entity_id centre = w.create_entity();
    population_centre_component pcc;
    pcc.scale        = 1;
    pcc.population   = colonists;
    pcc.habitability = std::clamp(tc.habitability, 0.0f, 1.0f);
    w.population_centres[centre] = pcc;
    w.population_centre_tile[centre] = tile;
    int bases_here = 1;
    for (const auto& [cid, b] : w.offworld_bases)
    {
        const auto ctile = w.population_centre_tile.find(cid);
        if (ctile != w.population_centre_tile.end())
            if (const auto ct = w.tiles.find(ctile->second); ct != w.tiles.end() && ct->second.body == body)
                ++bases_here;
    }
    w.population_centre_name[centre] =
        bit->second.name + " Base" + (bases_here > 1 ? " " + std::to_string(bases_here) : std::string());
    op.centre = centre;
    op.colonists = colonists;

    // 4. The market: one founded on the tile when the body has none.
    const entity_id spawned = maybe_spawn_market(w, reg, body, tile);
    op.new_market = spawned != null_entity;
    op.market = market_for_tile(w, tile);

    // 5. A Track on the base's tile. A building needs a road and a road is laid
    // from a road (PRODUCTION.md § A building needs a road; LOGISTICS.md § 4), and
    // generation gives every market centre's tile at least a Track so no ground
    // begins with nowhere to build from; a base is held to the same rule. One
    // crossing to the cheapest neighbour of its own dry ground, ties to the lower
    // side; none when the base stands alone on its ground.
    {
        int   best_side = -1;
        float best_cost = 0.0f;
        for (int side = 0; side < 6; ++side)
        {
            if (!road_side_is_crossable(side, tc.grid_y))
                continue; // every side may (BL-1862); the one predicate stays asked
            const entity_id nb = road_edge_neighbour(w, tile, side);
            const auto nt = w.tiles.find(nb);
            if (nb == null_entity || nt == w.tiles.end() || is_water(nt->second.substrate)
                || owner_of(w, nb) != nation)
                continue;
            const float c = tile_traversal_cost(nt->second);
            if (best_side < 0 || c < best_cost)
            {
                best_side = side;
                best_cost = c;
            }
        }
        if (best_side >= 0 && lay_road_edge(w, tile, best_side, 1))
            op.road_laid = true;
    }
    invalidate_logistics_caches(w);

    offworld_base rec;
    rec.founded_tick = w.current_econ_tick;
    w.offworld_bases[centre] = rec;
    op.result = offworld_base_result::ok;
    return op;
}

std::vector<offworld_base_site> offworld_base_candidates(const world& w, entity_id nation, entity_id body)
{
    std::vector<offworld_base_site> out;
    if (nation == null_entity || !survey_knowledge_applies(w, body) || body == space_home_body_of(w, nation))
        return out;
    const body_survey_knowledge* k = survey_knowledge_of(w, nation, body);
    if (k == nullptr || k->provinces.empty())
        return out;
    std::set<entity_id> occupied;
    for (const auto& [cid, t] : w.population_centre_tile)
        occupied.insert(t);
    for (const auto& [bid, b] : w.buildings)
        occupied.insert(b.tile);
    for (const uint32_t pid : k->provinces) // ascending
    {
        const province* pr = w.provinces.find(pid);
        if (pr == nullptr || pr->body != body || province_holder_for(w, pid) != null_entity)
            continue;
        offworld_base_site best;
        for (const entity_id t : pr->tiles)
        {
            const auto tit = w.tiles.find(t);
            if (tit == w.tiles.end() || is_water(tit->second.substrate) || owner_of(w, t) != null_entity
                || occupied.count(t) != 0)
                continue;
            const tile_component& tc = tit->second;
            if (best.tile == null_entity || tc.habitability > best.hab
                || (tc.habitability == best.hab
                    && (tc.grid_y < best.row || (tc.grid_y == best.row && tc.grid_x < best.col))))
            {
                best.province = pid;
                best.tile     = t;
                best.col      = tc.grid_x;
                best.row      = tc.grid_y;
                best.hab      = tc.habitability;
            }
        }
        if (best.tile != null_entity)
            out.push_back(best);
    }
    return out;
}

entity_id offworld_base_tile(const world& w, entity_id centre)
{
    if (w.offworld_bases.count(centre) == 0)
        return null_entity;
    const auto it = w.population_centre_tile.find(centre);
    return it != w.population_centre_tile.end() ? it->second : null_entity;
}

bool offworld_base_fed(const world& w, entity_id centre)
{
    if (w.offworld_bases.empty())
        return false;
    const auto bit = w.offworld_bases.find(centre);
    if (bit == w.offworld_bases.end() || bit->second.unfed_quarters != 0)
        return false;
    const auto pit = w.population_centres.find(centre);
    return pit != w.population_centres.end() && !pit->second.razed && pit->second.population > 0;
}

entity_id offworld_base_capital(const world& w, entity_id nation, entity_id body)
{
    if (w.offworld_bases.empty() || nation == null_entity)
        return null_entity;
    for (const auto& [cid, b] : w.offworld_bases) // ascending centre id
    {
        const entity_id tile = offworld_base_tile(w, cid);
        const auto tit = w.tiles.find(tile);
        if (tit != w.tiles.end() && tit->second.body == body && owner_of(w, tile) == nation)
            return tile;
    }
    return null_entity;
}

float offworld_base_habitability(const world& w, entity_id centre, float own)
{
    return offworld_base_fed(w, centre) ? 1.0f : own;
}

std::array<float, resource_count> offworld_base_life_support(const world& w, entity_id centre,
                                                             const offworld_base_params& p)
{
    std::array<float, resource_count> lot{};
    const auto pit = w.population_centres.find(centre);
    const entity_id tile = offworld_base_tile(w, centre);
    if (w.offworld_bases.count(centre) == 0 || pit == w.population_centres.end() || tile == null_entity
        || pit->second.razed || pit->second.population <= 0)
        return lot;
    const auto tit = w.tiles.find(tile);
    const float hab = tit != w.tiles.end() ? std::clamp(tit->second.habitability, 0.0f, 1.0f) : 0.0f;
    const float short_by = 1.0f - hab;
    lot[static_cast<std::size_t>(resource_type::water)] =
        std::max(0.0f, p.water_per_k) * static_cast<float>(pit->second.population) * short_by;
    lot[static_cast<std::size_t>(resource_type::food_rations)] =
        std::max(0.0f, p.food_per_k) * static_cast<float>(pit->second.population) * short_by;
    return lot;
}

std::array<float, resource_count> offworld_life_support_at(const world& w, entity_id nation, entity_id market,
                                                           const offworld_base_params& p)
{
    std::array<float, resource_count> need{};
    for (const auto& [cid, b] : w.offworld_bases) // ascending centre id
    {
        const entity_id tile = offworld_base_tile(w, cid);
        if (tile == null_entity || (nation != null_entity && owner_of(w, tile) != nation)
            || market_for_tile(w, tile) != market)
            continue;
        const std::array<float, resource_count> lot = offworld_base_life_support(w, cid, p);
        for (std::size_t r = 0; r < resource_count; ++r)
            need[r] += lot[r];
    }
    return need;
}

void run_offworld_base_quarter(world& w, const offworld_base_params& p, offworld_base_quarter_report* out)
{
    if (w.offworld_bases.empty())
        return;

    offworld_base_quarter_report r;
    space_unit_params sp;
    sp.reservation_mult = p.reservation_mult;
    for (auto& [cid, base] : w.offworld_bases) // ascending centre id
    {
        const auto pit = w.population_centres.find(cid);
        const entity_id tile = offworld_base_tile(w, cid);
        if (pit == w.population_centres.end() || tile == null_entity)
            continue;
        population_centre_component& pc = pit->second;
        if (pc.razed || pc.population <= 0)
            continue;
        const entity_id owner = owner_of(w, tile);
        const std::array<float, resource_count> lot = offworld_base_life_support(w, cid, p);
        const bool needs = lot[static_cast<std::size_t>(resource_type::water)] > 0.0f
                        || lot[static_cast<std::size_t>(resource_type::food_rations)] > 0.0f;

        bool fed = !needs;
        if (needs && owner != null_entity && w.nations.count(owner) != 0)
        {
            const entity_id market = market_for_tile(w, tile);
            float credits = 0.0f;
            if (market != null_entity && space_quote_lot(w, sp, market, lot, &credits)
                && w.nations.at(owner).treasury >= credits)
            {
                space_take_lot(w, owner, market, lot, credits);
                fed = true;
                r.water_bought += lot[static_cast<std::size_t>(resource_type::water)];
                r.food_bought  += lot[static_cast<std::size_t>(resource_type::food_rations)];
                r.spent        += credits;
            }
        }
        if (fed)
        {
            base.unfed_quarters = 0;
            ++r.fed;
            continue;
        }
        ++r.unfed;
        base.unfed_quarters = std::min(base.unfed_quarters + 1, k_offworld_unfed_max);
        // BL-1642 (the tick is a month): the loss is CARRIED. Each unfed month adds the
        // month's share of the people, s = 1 - 0.75^(1/3), to the base's carry in
        // milli-heads - at least a third of a head, the quarter tick's one-head floor
        // spread over its three months - and whole heads leave as the carry reaches
        // them. Feeding does not clear the carry, so a base fed one month in three
        // still loses at the calendar rate; no pattern dodges it.
        const double  s_month = std::clamp(static_cast<double>(p.shrink_share), 0.0, 1.0);
        const int64_t add     = std::max<int64_t>(k_offworld_loss_floor_milli,
                                    std::llround(static_cast<double>(pc.population) * s_month * 1000.0));
        const int64_t carried = static_cast<int64_t>(std::clamp(base.loss_carry_milli, 0,
                                                                k_offworld_loss_carry_max - 1)) + add;
        base.loss_carry_milli = static_cast<int32_t>(carried % k_offworld_loss_carry_max);
        const int64_t heads   = carried / k_offworld_loss_carry_max;
        if (heads <= 0)
            continue;
        const int lost = static_cast<int>(std::min<int64_t>(pc.population, heads));
        pc.population -= lost;
        r.heads_lost += lost;
        if (pc.population <= 0)
        {
            // The razed settlement tier (POPULATION.md § Growth, decline and razing):
            // the entity, its tile and its ground stay; no labour, no demand.
            pc.population = 0;
            pc.scale = 1;
            pc.razed = true;
            pc.growth_accumulator = 0;
            ++r.razed;
        }
    }
    if (out != nullptr)
        *out = r;
}

// BL-1924 (see the header, THE LANDING). Lost with all aboard = nothing written: the
// people and the goods left their ground at the launch, and the flight day erases `f`.
void note_lander_report(world& w, const lander_report& r)
{
    if (w.lander_reports.size() >= k_lander_reports_max)
        w.lander_reports.erase(w.lander_reports.begin());
    w.lander_reports.push_back(r);
}

void land_rocket_lander(world& w, const recipe_registry& reg, const rocket_flight& f)
{
    const auto nit = w.nations.find(f.nation);
    if (f.kind != rocket_flight_kind::lander || nit == w.nations.end() || nit->second.ended)
        return;
    entity_id tile = f.tile;
    const auto tit = w.tiles.find(tile);
    if (tit == w.tiles.end() || tit->second.body != f.to_body
        || site_result(w, f.nation, tile) != offworld_base_result::ok)
    {
        // The ground was taken on the way: the nearest province that still qualifies, by
        // its candidate site, ties to the lower province id (the list ascends by it).
        entity_id best   = null_entity;
        long long best_d = 0;
        for (const offworld_base_site& s : offworld_base_candidates(w, f.nation, f.to_body))
        {
            const long long d = tit != w.tiles.end() ? tile_distance_sq(w, tit->second, w.tiles.at(s.tile)) : 0;
            if (best == null_entity || d < best_d)
            {
                best   = s.tile;
                best_d = d;
            }
        }
        tile = best;
    }
    const offworld_base_op op = found_offworld_base(w, reg, f.nation, tile, f.colonists);
    lander_report lr; // BL-1926: the player's notice
    lr.fate      = op.result == offworld_base_result::ok ? lander_fate::landed : lander_fate::no_ground;
    lr.nation    = f.nation;
    lr.body      = f.to_body;
    lr.colonists = f.colonists;
    if (lr.fate == lander_fate::landed)
    {
        lr.tile     = tile;
        lr.centre   = op.centre;
        lr.diverted = tile != f.tile;
    }
    note_lander_report(w, lr);
    if (op.result != offworld_base_result::ok)
        return;
    const auto shelf = w.markets.find(op.market);
    const auto put = [&](std::size_t r, float qty) {
        if (shelf != w.markets.end() && qty > 0.0f)
            shelf->second.inventory[r] += qty;
    };
    for (const rocket_cargo& c : f.cargo)
        put(static_cast<std::size_t>(c.resource), c.qty);
    // The base's record stands, so the province already reads its ground as fed ground does
    // and the build door asks what it would ask tomorrow.
    if (stand_base_pad(w, reg, f.nation, op.centre != null_entity ? tile : null_entity) == null_entity)
    {
        const std::array<float, resource_count>& parts = launchpad_parts(reg);
        for (std::size_t r = 0; r < resource_count; ++r)
            put(r, parts[r]);
    }
}

void retire_carrier_hulls(world& w, const std::map<entity_id, int32_t>& colonists)
{
    const auto to_pool = [&w](entity_id nation, int32_t crew) {
        if (const auto nit = w.nations.find(nation); nit != w.nations.end() && crew > 0)
            nit->second.astronauts = std::min(k_astronaut_pool_max, nit->second.astronauts + crew);
    };
    for (auto it = w.space_units.begin(); it != w.space_units.end();) // ascending unit id
    {
        const entity_id   uid = it->first;
        const space_unit& u   = it->second;
        if (!space_hull_retired(u.hull))
        {
            ++it;
            continue;
        }
        if (const auto cit = colonists.find(uid); cit != colonists.end() && cit->second > 0)
        {
            entity_id home = most_populous_centre(w, u.owner, space_home_body_of(w, u.owner), 0);
            if (home == null_entity) // no centre left on the home body: any of the nation's
                home = most_populous_centre(w, u.owner, null_entity, 0);
            if (home != null_entity)
                w.population_centres.at(home).population += cit->second;
        }
        to_pool(u.owner, u.crew);
        w.space_bombard_orders.erase(uid);
        it = w.space_units.erase(it);
    }
    for (auto it = w.space_raises.begin(); it != w.space_raises.end();) // ascending unit id
    {
        if (!space_hull_retired(it->second.unit.hull))
        {
            ++it;
            continue;
        }
        to_pool(it->second.unit.owner, it->second.unit.crew);
        it = w.space_raises.erase(it);
    }
    const auto drop_hulls = [](auto& store) {
        for (auto it = store.begin(); it != store.end();)
        {
            for (std::size_t h = 0; h < space_hull_count; ++h)
                if (space_hull_retired(static_cast<space_hull>(h)))
                    it->second.erase(static_cast<uint8_t>(h));
            it = it->second.empty() ? store.erase(it) : std::next(it);
        }
    };
    drop_hulls(w.space_unit_designs);
    drop_hulls(w.space_design_labels);
}
