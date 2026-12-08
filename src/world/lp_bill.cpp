// BL-1843 (LP cost model) - see lp_bill.hpp for the rule and its sources.
#include "lp_bill.hpp"

#include "economy_system.hpp"  // extraction_nominal (the nominal haul weight)
#include "input_reach.hpp"     // judged_batches (the nominal haul weight)
#include "logistic_points.hpp" // lp_source_running, rig_supply_port_tile
#include "logistics.hpp"
#include "market_clearing.hpp"
#include "placement_rules.hpp"
#include "recipe_registry.hpp"
#include "river_generation.hpp" // hex_side_for_offset
#include "war.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace {

constexpr float k_inf = std::numeric_limits<float>::infinity();

/// Haul weights by resource index (RESOURCES.md § Haul weight). calibrated, BL-1843.
/// Bulk raws 1.0; grain and crude a little less; refined goods about half; products a
/// quarter or less; the value-dense goods (electronics, PGM, spices) a tenth or less.
constexpr std::array<float, resource_count> k_haul_weight = [] {
    std::array<float, resource_count> h{};
    for (float& v : h)
        v = 0.5f; // a good not named below: the refined-goods weight
    auto set = [&h](resource_type r, float v) { h[static_cast<std::size_t>(r)] = v; };
    // Tier 1 bulk
    set(resource_type::iron_ore, 1.0f);
    set(resource_type::coal, 1.0f);
    set(resource_type::petroleum, 0.8f);
    set(resource_type::silica, 1.0f);
    set(resource_type::copper_ore, 1.0f);
    set(resource_type::rare_earth_ore, 0.6f);
    set(resource_type::agricultural_produce, 0.8f);
    set(resource_type::water, 1.0f);
    set(resource_type::iron_nickel_ore, 1.0f);
    set(resource_type::platinum_group_metals, 0.05f);
    set(resource_type::regolith, 1.0f);
    set(resource_type::stone, 1.0f);
    set(resource_type::timber, 1.0f);
    set(resource_type::sand, 1.0f);
    set(resource_type::clay, 1.0f);
    set(resource_type::peat, 1.0f);
    // Mercantile
    set(resource_type::tobacco, 0.3f);
    set(resource_type::spices, 0.1f);
    set(resource_type::coffee, 0.3f);
    set(resource_type::furs, 0.2f);
    set(resource_type::hides, 0.5f);
    set(resource_type::fibre, 0.6f);
    // Tier 2 refined
    set(resource_type::steel, 0.5f);
    set(resource_type::refined_fuel, 0.5f);
    set(resource_type::food_rations, 0.4f);
    set(resource_type::charcoal, 0.6f);
    set(resource_type::iron_blooms, 0.5f);
    set(resource_type::trade_goods_misc, 0.2f);
    set(resource_type::propellant, 0.4f);
    set(resource_type::silicon, 0.3f);
    set(resource_type::refined_copper, 0.4f);
    set(resource_type::ree_alloy, 0.2f);
    set(resource_type::clean_water, 0.6f);
    set(resource_type::ceramics, 0.4f);
    set(resource_type::dressed_stone, 0.8f);
    set(resource_type::planks, 0.6f);
    set(resource_type::leather, 0.2f);
    set(resource_type::cloth, 0.2f);
    // Tier 3 products
    set(resource_type::machinery, 0.25f);
    set(resource_type::alloys, 0.2f);
    set(resource_type::electronics, 0.1f);
    set(resource_type::spacecraft_components, 0.1f);
    set(resource_type::consumer_goods, 0.2f);
    set(resource_type::medical_supplies, 0.1f);
    set(resource_type::ordnance, 0.3f);
    set(resource_type::tools, 0.2f);
    set(resource_type::rigging, 0.2f);
    set(resource_type::small_arms, 0.15f);
    set(resource_type::armoured_vehicles, 0.3f);
    set(resource_type::artillery_pieces, 0.3f);
    set(resource_type::guided_weapons, 0.1f);
    set(resource_type::drones, 0.1f);
    set(resource_type::airframes, 0.15f);
    set(resource_type::ship_hulls, 0.4f);
    // Never cargo
    set(resource_type::power, 0.0f);
    set(resource_type::construction_capacity, 0.0f);
    return h;
}();

bool is_road_tile(const tile_component& tc)
{
    return max_road_tier(tc) != 0;
}

/// A running building of @p type counts as a level (lp_bill.hpp: complete, not
/// decommissioned, not state-idle; a port also not closed).
bool running_level(const world& w, const building_component& b)
{
    if (!lp_source_running(b))
        return false;
    if (b.type == building_type::port && w.closed_ports.count(b.tile) != 0)
        return false;
    return true;
}

/// The road tiles one depot level on @p from covers (lp_bill.hpp `lp_depot_cover_tiles`):
/// its own tile when it is a road tile, then breadth first along roaded 4-cardinal edges,
/// each tile once, each layer ascending.
std::vector<entity_id> depot_cover_tiles(world& w, entity_id from)
{
    std::vector<entity_id> out;
    const auto fit = w.tiles.find(from);
    if (fit == w.tiles.end())
        return out;
    const entity_id body = fit->second.body;
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end())
        return out;
    const int gw = bit->second.grid_width, gh = bit->second.grid_height;
    if (gw <= 0 || gh <= 0)
        return out;
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    static const int k_card[4][2] = {{0, -1}, {+1, 0}, {0, +1}, {-1, 0}};

    std::vector<entity_id> layer{from}, seen{from};
    if (is_road_tile(fit->second))
        out.push_back(from);
    for (int step = 1; step <= lp_depot_cover_steps && !layer.empty(); ++step)
    {
        std::vector<entity_id> next;
        for (const entity_id t : layer)
        {
            const tile_component& tc = w.tiles.at(t);
            for (int k = 0; k < 4; ++k)
            {
                const int nr = tc.grid_y + k_card[k][1];
                if (nr < 0 || nr >= gh)
                    continue;
                const int nc = ((tc.grid_x + k_card[k][0]) % gw + gw) % gw;
                const std::size_t ni = static_cast<std::size_t>(nr) * static_cast<std::size_t>(gw)
                                     + static_cast<std::size_t>(nc);
                if (ni >= grid.size())
                    continue;
                const entity_id nt = grid[ni];
                if (nt == null_entity)
                    continue;
                // ALONG THE ROAD: only a roaded edge is a step (the side read off the tile
                // being left, as every cardinal road walk prices it).
                const int side = hex_side_for_offset(k_card[k][0], k_card[k][1], (tc.grid_y & 1) != 0);
                if (side < 0 || road_tier_on_side(tc, side) == 0)
                    continue;
                if (std::find(seen.begin(), seen.end(), nt) != seen.end())
                    continue;
                seen.push_back(nt);
                next.push_back(nt);
            }
        }
        std::sort(next.begin(), next.end());
        out.insert(out.end(), next.begin(), next.end());
        layer = std::move(next);
    }
    return out;
}

/// Spread one depot level's bonus from @p from over the road tiles it covers.
void spread_depot(world& w, entity_id from, lp_cover_map& out)
{
    for (const entity_id t : depot_cover_tiles(w, from))
        out.road_bonus[t] += lp_depot_bonus_per_level;
}

centre_route_field& field_for(world& w, lp_route_cache& c, entity_id centre_tile,
                              const std::vector<entity_id>& refused)
{
    const auto key = std::make_pair(centre_tile, refused);
    auto it = c.fields.find(key);
    if (it == c.fields.end())
        it = c.fields.emplace(key, build_centre_route_field(w, centre_tile, c.pricing, refused)).first;
    return it->second;
}

/// The cheaper CUT bill of the road walk and the hub route read off @p f at @p tile.
lp_haul_quote cheaper_of(world& w, const lp_route_cache& c, const centre_route_field& f,
                         entity_id tile)
{
    const centre_route road = centre_route_from_field(w, f, tile, centre_route_pick::road);
    const centre_route hub  = centre_route_from_field(w, f, tile, centre_route_pick::hub);
    lp_haul_quote qr = lp_quote_route(c, road);
    lp_haul_quote qh = lp_quote_route(c, hub);
    qr.wades = qr.reachable && lp_route_wades(w, road);
    qh.wades = qh.reachable && lp_route_wades(w, hub);
    if (!qh.reachable)
        return qr;
    if (!qr.reachable)
        return qh;
    return (qh.per_weight < qr.per_weight) ? qh : qr; // a tie stays on the road
}

} // namespace

float lp_haul_weight(resource_type r)
{
    const std::size_t i = static_cast<std::size_t>(r);
    return i < resource_count ? k_haul_weight[i] : 0.0f;
}

lp_cover_map build_lp_cover(world& w)
{
    lp_cover_map out;
    std::vector<entity_id> ids;
    ids.reserve(w.buildings.size());
    for (const auto& kv : w.buildings)
        if (kv.second.type == building_type::inland_logistics_hub
            || kv.second.type == building_type::railway_station)
            ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end()); // ascending building id: the sums' order is fixed
    for (const entity_id id : ids)
    {
        const building_component& b = w.buildings.at(id);
        if (!running_level(w, b))
            continue;
        if (b.type == building_type::railway_station)
            ++out.station_levels[b.tile];
        else
            spread_depot(w, b.tile, out);
    }
    return out;
}

float lp_road_tile_factor(const lp_cover_map& c, entity_id tile)
{
    const auto it = c.road_bonus.find(tile);
    const float sum = (it != c.road_bonus.end()) ? it->second : 0.0f;
    return 1.0f / (1.0f + sum);
}

std::vector<entity_id> lp_depot_cover_tiles(world& w, entity_id tile)
{
    return depot_cover_tiles(w, tile);
}

bool lp_route_wades(const world& w, const centre_route& r)
{
    for (const centre_route_leg& leg : r.legs)
    {
        if (leg.kind != centre_leg_kind::off_road)
            continue;
        for (const entity_id t : leg.tiles)
            if (const auto it = w.tiles.find(t); it != w.tiles.end() && is_water(it->second.substrate))
                return true;
    }
    return false;
}

const centre_route_field& lp_route_field(world& w, lp_route_cache& c, entity_id owner,
                                         entity_id centre_tile)
{
    entity_id body = null_entity;
    if (const auto it = w.tiles.find(centre_tile); it != w.tiles.end())
        body = it->second.body;
    return field_for(w, c, centre_tile, lp_refused_hubs(w, c, owner, body));
}

float lp_nominal_haul_weight(const world& w, const recipe_registry& reg, const building_component& b)
{
    if (b.type == building_type::extraction_site)
    {
        // Judged as `judged_batches` judges a processor: an unstaffed site at the staffing a
        // placed one is authored with.
        building_component j = b;
        if (!(j.workforce_assigned > 0.0f))
        {
            j.workforce_assigned = 0.5f;
            j.workforce_target   = 100;
        }
        const float units = extraction_nominal(w, reg, j, 1.0f);
        return (std::isfinite(units) && units > 0.0f) ? units * lp_haul_weight(b.target_resource) : 0.0f;
    }
    if (b.type != building_type::processing_facility)
        return 0.0f;
    const recipe* rc = reg.get_recipe(b.recipe);
    if (rc == nullptr)
        return 0.0f;
    const float batches = judged_batches(reg, b);
    float weight = 0.0f;
    for (std::size_t r = 0; r < resource_count; ++r)
        weight += batches * (rc->outputs[r] + rc->inputs[r]) * lp_haul_weight(static_cast<resource_type>(r));
    return (std::isfinite(weight) && weight > 0.0f) ? weight : 0.0f;
}

void lp_route_cache_prepare(world& w, const recipe_registry* reg, lp_route_cache& c)
{
    if (c.ready)
        return;
    c.pricing = (reg != nullptr) ? centre_hub_pricing_from(*reg) : centre_hub_pricing{};
    c.cover   = build_lp_cover(w);
    c.ready   = true;
}

const std::vector<entity_id>& lp_refused_hubs(world& w, lp_route_cache& c, entity_id owner,
                                              entity_id body)
{
    const auto key = std::make_pair(owner, body);
    auto it = c.refused.find(key);
    if (it != c.refused.end())
        return it->second;
    std::vector<entity_id> out;
    if (owner != null_entity && body != null_entity)
    {
        std::vector<entity_id> hubs;
        if (!w.rail_track.empty())
        {
            const world::rail_network& net = body_rail_network(w, body);
            hubs.insert(hubs.end(), net.stations.begin(), net.stations.end());
        }
        const std::vector<entity_id>& ports = body_active_port_tiles(w, body);
        hubs.insert(hubs.end(), ports.begin(), ports.end());
        for (const entity_id t : hubs)
        {
            const auto hn = w.tile_to_nation.find(t);
            if (hn != w.tile_to_nation.end() && hn->second != owner && at_war(w, hn->second, owner))
                out.push_back(t);
        }
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
    }
    return c.refused.emplace(key, std::move(out)).first->second;
}

lp_haul_quote lp_quote_route(const lp_route_cache& c, const centre_route& r)
{
    return lp_quote_route(c.cover, r);
}

lp_haul_quote lp_quote_route(const lp_cover_map& cover, const centre_route& r)
{
    lp_haul_quote q;
    if (!r.reachable)
        return q;
    q.reachable = true;
    q.distance  = r.distance;
    q.via_hub   = r.via_hub;
    q.hub_kind  = r.hub_kind;
    float weakest = 0.0f; // the least-cut road leg's factor (1 with no road leg)
    bool  any_road = false;
    for (const centre_route_leg& leg : r.legs)
    {
        const float haul = std::max(0.0f, leg.distance - leg.transfer);
        float factor = 1.0f;
        switch (leg.kind)
        {
            case centre_leg_kind::road:
            {
                // THE WEAKEST LINK: the least-covered road tile on this leg sets its cut.
                float least = k_inf;
                for (const entity_id t : leg.tiles)
                {
                    const auto it = cover.road_bonus.find(t);
                    least = std::min(least, (it != cover.road_bonus.end()) ? it->second : 0.0f);
                }
                if (!std::isfinite(least))
                    least = 0.0f;
                factor = 1.0f / (1.0f + least);
                weakest  = std::max(weakest, factor);
                any_road = true;
                break;
            }
            case centre_leg_kind::off_road:
                factor = 1.0f; // an uncovered link
                break;
            case centre_leg_kind::rail:
            {
                const auto a = cover.station_levels.find(leg.hub_from);
                const auto b = cover.station_levels.find(leg.hub_to);
                const int la = (a != cover.station_levels.end()) ? a->second : 0;
                const int lb = (b != cover.station_levels.end()) ? b->second : 0;
                factor = 1.0f / (1.0f + lp_station_bonus_per_level * static_cast<float>(std::min(la, lb)));
                break;
            }
            case centre_leg_kind::sea:
                factor = 1.0f / (1.0f + lp_port_bonus);
                break;
        }
        q.transport += haul * factor;
        q.transfer  += leg.transfer;
    }
    q.weakest_road_factor = any_road ? weakest : 1.0f;
    q.per_weight = lp_bill_loading + lp_bill_rate * (q.transport + q.transfer);
    return q;
}

lp_haul_quote lp_quote_tile(world& w, lp_route_cache& c, entity_id owner, entity_id market,
                            entity_id tile, bool rig)
{
    lp_haul_quote q;
    const auto mit = w.markets.find(market);
    if (mit == w.markets.end() || mit->second.centre_tile == null_entity)
        return q;
    const entity_id centre = mit->second.centre_tile;
    entity_id from = tile;
    float sea_haul = 0.0f, sea_transfer = 0.0f;
    if (rig)
    {
        int steps = -1;
        from = rig_supply_port_tile(w, owner, tile, &steps);
        if (from == null_entity || steps < 0)
        {
            q.no_port = true;
            return q;
        }
        // The sea leg rig -> port: its water steps priced as the hub sea leg prices a
        // path (the rig tile's traversal per step x the sea rate), one port's handling.
        const auto tit = w.tiles.find(tile);
        const float per_step = (tit != w.tiles.end()) ? tile_traversal_cost(tit->second) : 1.0f;
        sea_haul     = static_cast<float>(steps) * per_step * c.pricing.sea_per_cost;
        sea_transfer = 0.5f * c.pricing.port_transfer;
    }
    if (from == centre)
    {
        q.reachable = true;
    }
    else
    {
        const auto fit = w.tiles.find(from);
        const auto cit = w.tiles.find(centre);
        if (fit == w.tiles.end() || cit == w.tiles.end() || fit->second.body != cit->second.body)
            return q;
        const std::vector<entity_id>& refused = lp_refused_hubs(w, c, owner, cit->second.body);
        const centre_route_field& f = field_for(w, c, centre, refused);
        q = cheaper_of(w, c, f, from);
        if (!q.reachable)
            return q;
    }
    if (rig)
    {
        q.distance  += sea_haul + sea_transfer;
        q.transport += sea_haul / (1.0f + lp_port_bonus);
        q.transfer  += sea_transfer;
        q.per_weight = lp_bill_loading + lp_bill_rate * (q.transport + q.transfer);
    }
    else if (from == centre)
    {
        q.per_weight = lp_bill_loading;
    }
    return q;
}

lp_haul_quote lp_quote_trade(world& w, lp_route_cache& c, entity_id owner, entity_id src_market,
                             entity_id dest_market)
{
    lp_haul_quote q;
    const auto a = w.markets.find(src_market);
    const auto b = w.markets.find(dest_market);
    if (a == w.markets.end() || b == w.markets.end() || a->second.centre_tile == null_entity
        || b->second.centre_tile == null_entity)
        return q;
    // The source centre stands as the producing tile, the destination's centre as its market.
    return lp_quote_tile(w, c, owner, dest_market, a->second.centre_tile, /*rig=*/false);
}

lp_bill_status lp_bill_status_of(const lp_building_row& r)
{
    if (!(r.coverage > 0.0f))
        return lp_bill_status::no_route;
    if (!(r.fraction > 0.0f))
        return lp_bill_status::unpaid;
    return lp_bill_status::paid;
}

const lp_building_row* lp_bill_row(const lp_tick& t, entity_id building)
{
    const auto it = std::lower_bound(t.buildings.begin(), t.buildings.end(), building,
                                     [](const lp_building_row& r, entity_id id) { return r.building < id; });
    return (it != t.buildings.end() && it->building == building) ? &*it : nullptr;
}

lp_unit_quote lp_quote_unit(world& w, lp_route_cache& c, entity_id nation, entity_id unit_tile)
{
    lp_unit_quote out;
    const auto ut = w.tiles.find(unit_tile);
    if (nation == null_entity || ut == w.tiles.end())
        return out;
    out.road_tile = unit_supply_draw_tile(w, nation, unit_tile, lp_offroad_draw_steps, &out.steps);
    if (out.road_tile == null_entity)
        return out; // past its roads: no haul, a shortage
    out.market = market_for_tile(w, out.road_tile);
    out.quote  = lp_quote_tile(w, c, nation, out.market, out.road_tile, /*rig=*/false);
    if (!out.quote.reachable || out.steps <= 0)
        return out;
    // The off-road leg, road tile -> unit: an uncovered link at the § 3b rate.
    const float leg = static_cast<float>(out.steps) * k_offroad_leg_per_tile * tile_traversal_cost(ut->second);
    out.quote.distance  += leg;
    out.quote.transport += leg;
    out.quote.per_weight = lp_bill_loading + lp_bill_rate * (out.quote.transport + out.quote.transfer);
    return out;
}

void lp_cover_add_depot(world& w, lp_cover_map& cover, entity_id tile)
{
    spread_depot(w, tile, cover);
}
