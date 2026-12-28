// BL-1843 (LP cost model) - see lp_bill.hpp for the rule and its sources.
#include "lp_bill.hpp"
#include "shq.hpp" // the capital every unit's haul starts from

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
#include <tuple>
#include <cstdio>
#include <cstdlib>

namespace {

constexpr float k_inf = std::numeric_limits<float>::infinity();

/// Haul weights by resource index (RESOURCES.md § Haul weight). calibrated, BL-1843.
/// Bulk raws 1.0; grain and crude a little less; refined goods about half; products a
/// quarter or less; the value-dense goods (computers, PGM, spices) a tenth or less.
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
    set(resource_type::computers, 0.1f);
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
    set(resource_type::batteries, 0.2f);    // BL-1891: as consumer goods
    set(resource_type::solar_panels, 0.2f); // BL-1891
    set(resource_type::orbital_crystals, 0.1f); // BL-1893
    set(resource_type::superconductors, 0.2f); // BL-1893
    set(resource_type::helium_3, 0.1f); // BL-1893
    set(resource_type::nanomaterials, 0.1f); // BL-1893
    set(resource_type::quantum_processors, 0.1f); // BL-1893
    set(resource_type::fusion_cells, 0.1f); // BL-1893
    set(resource_type::antimatter, 0.1f); // BL-1894
    set(resource_type::rockets, 10.0f); // BL-1920: one whole rocket, its own dry weight
    set(resource_type::engines, 0.25f);     // BL-1867: as machinery
    set(resource_type::automobiles, 0.3f);  // BL-1867: as armoured vehicles
    // Never cargo
    set(resource_type::power, 0.0f);
    set(resource_type::intelligence, 0.0f); // BL-1892: a grid good, like power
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
/// its own tile when it is a road tile, then breadth first along roaded edges (any of the six),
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
            // The cardinal four, then the row's two road diagonals (BL-1862): only a
            // roaded edge is a step, so every side a road may cross is walked.
            for (int k = 0; k < 6; ++k)
            {
                const int dc = k < 4 ? k_card[k][0] : road_diagonal_dc(tc.grid_y);
                const int dr = k < 4 ? k_card[k][1] : road_diagonal_dr(k - 4);
                const int nr = tc.grid_y + dr;
                if (nr < 0 || nr >= gh)
                    continue;
                const int nc = ((tc.grid_x + dc) % gw + gw) % gw;
                const std::size_t ni = static_cast<std::size_t>(nr) * static_cast<std::size_t>(gw)
                                     + static_cast<std::size_t>(nc);
                if (ni >= grid.size())
                    continue;
                const entity_id nt = grid[ni];
                if (nt == null_entity)
                    continue;
                // ALONG THE ROAD: only a roaded edge is a step (the side read off the tile
                // being left, as every cardinal road walk prices it).
                const int side = hex_side_for_offset(dc, dr, (tc.grid_y & 1) != 0);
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

/// @p body's cut spec: each road cell's summed depot bonus (the step table's road cells, in
/// order) and the distinct positive bonuses present, ascending. Memoised per body.
const centre_route_cut& cut_for(world& w, lp_route_cache& c, entity_id body)
{
    auto it = c.cuts.find(body);
    if (it != c.cuts.end())
        return it->second;
    centre_route_cut cut;
    if (const std::shared_ptr<const centre_step_table> st = centre_steps_for(w, body); st != nullptr)
    {
        cut.road_bonus.assign(st->road_cells.size(), 0.0f);
        // Walked from the COVERED tiles, far fewer than the road's: each writes its own slot
        // and the levels are a sorted set, so the lookup map's order is never read.
        for (const auto& [t, bonus] : c.cover.road_bonus)
        {
            const auto tit = w.tiles.find(t);
            if (tit == w.tiles.end() || tit->second.body != body || !std::isfinite(bonus) || !(bonus > 0.0f))
                continue;
            const int x = tit->second.grid_x, y = tit->second.grid_y;
            if (x < 0 || x >= st->gw || y < 0 || y >= st->gh)
                continue;
            const int ri = st->road_index[static_cast<std::size_t>(y * st->gw + x)];
            if (ri < 0)
                continue;
            cut.road_bonus[static_cast<std::size_t>(ri)] = bonus;
            const auto at = std::lower_bound(cut.levels.begin(), cut.levels.end(), bonus);
            if (at == cut.levels.end() || *at != bonus)
                cut.levels.insert(at, bonus);
        }
    }
    return c.cuts.emplace(body, std::move(cut)).first->second;
}

const centre_route_field& field_for(world& w, lp_route_cache& c, entity_id centre_tile,
                              const std::vector<entity_id>& refused)
{
    const auto key = std::make_pair(centre_tile, refused);
    auto it = c.fields.find(key);
    if (it == c.fields.end())
    {
        // THE CUT SPEC the field is searched under: the body's road cover, and the hop's
        // factor off this cache's station levels (bound for the build only).
        centre_route_cut cut;
        if (const auto tit = w.tiles.find(centre_tile); tit != w.tiles.end())
            cut = cut_for(w, c, tit->second.body);
        const lp_cover_map& cover = c.cover;
        cut.hop_factor = [&cover](centre_leg_kind kind, entity_id from, entity_id to) {
            return lp_hop_factor(cover, kind, from, to);
        };
        // Repaired from the last field built for this key, whatever has moved since.
        auto& last = lp_route_shared_of(w).prior[key];
        last.first  = std::make_shared<const centre_route_field>(
            build_centre_route_field(w, centre_tile, c.pricing, refused, &cut, last.first.get()));
        last.second = w.current_econ_tick;
        it = c.fields.emplace(key, last.first).first;
    }
    return *it->second;
}

/// The cheaper CUT bill of the road route and the hub route read off @p f at @p tile.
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

/// One ROAD SIDE of a route (a run of road and off-road legs between the producing tile, a
/// hub and the centre): its distance and its one factor - 1 with any off-road step, else
/// 1 / (1 + the least bonus over every road tile on it). Writes the side's factor.
float road_side_transport(const lp_cover_map& cover, const std::vector<const centre_route_leg*>& side,
                          float& factor)
{
    float dist = 0.0f;
    bool off = false;
    float least = k_inf;
    for (const centre_route_leg* leg : side)
    {
        dist += std::max(0.0f, leg->distance);
        if (leg->kind == centre_leg_kind::off_road)
        {
            off = true;
            continue;
        }
        for (const entity_id t : leg->tiles)
        {
            const auto it = cover.road_bonus.find(t);
            least = std::min(least, (it != cover.road_bonus.end()) ? it->second : 0.0f);
        }
    }
    if (off || !std::isfinite(least) || !(least > 0.0f))
        factor = 1.0f; // an uncovered link anywhere on the side costs the whole side its cut
    else
        factor = 1.0f / (1.0f + least);
    return dist * factor;
}

} // namespace

float lp_haul_weight(resource_type r)
{
    const std::size_t i = static_cast<std::size_t>(r);
    return i < resource_count ? k_haul_weight[i] : 0.0f;
}

lp_cover_map build_lp_cover(world& w, const std::vector<entity_id>* exclude_holders)
{
    lp_cover_map out;
    const auto holder_of = [&w](entity_id tile) {
        const auto it = w.tile_to_nation.find(tile);
        return it != w.tile_to_nation.end() ? it->second : null_entity;
    };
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
        {
            ++out.station_levels[b.tile];
            continue;
        }
        const entity_id holder = holder_of(b.tile);
        if (holder != null_entity)
            out.depot_holders.push_back(holder);
        if (exclude_holders != nullptr && holder != null_entity
            && std::binary_search(exclude_holders->begin(), exclude_holders->end(), holder))
            continue; // an enemy's depot cuts nothing on this route (NR-1360)
        spread_depot(w, b.tile, out);
    }
    std::sort(out.depot_holders.begin(), out.depot_holders.end());
    out.depot_holders.erase(std::unique(out.depot_holders.begin(), out.depot_holders.end()),
                            out.depot_holders.end());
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
    lp_route_cache& v = lp_owner_view(w, c, owner); // NR-1360: no enemy depot's cut
    return field_for(w, v, centre_tile, lp_refused_hubs(w, v, owner, body));
}

/// PRODUCTION.md § Extraction methods (BL-1867): the haul weight of the inputs a site's
/// method draws per unit of output. 0 for a hand-dug site.
static float method_input_weight(const recipe_registry& reg, const building_component& b)
{
    const recipe* m = reg.extraction_method(b.recipe);
    float per_unit = 0.0f;
    if (m != nullptr)
        for (std::size_t r = 0; r < resource_count; ++r)
            per_unit += m->inputs[r] * lp_haul_weight(static_cast<resource_type>(r));
    return per_unit;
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
        const float units = extraction_full_units(reg, j, extraction_nominal(w, reg, j, 1.0f));
        return (std::isfinite(units) && units > 0.0f)
                   ? units * (lp_haul_weight(b.target_resource) + method_input_weight(reg, j)) : 0.0f;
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
    c.pricing       = (reg != nullptr) ? centre_hub_pricing_from(*reg) : centre_hub_pricing{};
    c.from_registry = reg != nullptr;
    c.cover         = build_lp_cover(w);
    c.ready         = true;
}

lp_route_cache& lp_owner_view(world& w, lp_route_cache& c, entity_id owner)
{
    if (c.is_view || owner == null_entity || c.cover.depot_holders.empty())
        return c;
    auto hit = c.hostile_holders.find(owner);
    if (hit == c.hostile_holders.end())
    {
        std::vector<entity_id> hostile;
        for (const entity_id h : c.cover.depot_holders) // ascending
            if (h != owner && at_war(w, h, owner))
                hostile.push_back(h);
        hit = c.hostile_holders.emplace(owner, std::move(hostile)).first;
    }
    if (hit->second.empty())
        return c;
    std::shared_ptr<lp_route_cache>& v = c.hostile_views[hit->second];
    if (v == nullptr)
    {
        v = std::make_shared<lp_route_cache>();
        v->pricing         = c.pricing;
        v->from_registry   = c.from_registry;
        v->cover           = build_lp_cover(w, &hit->second);
        v->is_view         = true;
        v->ready           = true;
        v->stamp_tick      = c.stamp_tick;
        v->stamp_catchment = c.stamp_catchment;
        v->stamp_hubs      = c.stamp_hubs;
    }
    return *v;
}

lp_route_shared& lp_route_shared_of(world& w)
{
    if (w.lp_route_slot.p == nullptr)
        w.lp_route_slot.p = std::make_shared<lp_route_shared>();
    return *w.lp_route_slot.p;
}

namespace {

/// What the routes read beyond the roads, folded in ascending order (std::map / std::set):
/// the wars standing (the refused hubs), the idle track and the closed ports (the hubs).
std::uint64_t hubs_digest(const world& w)
{
    std::uint64_t h = 1469598103934665603ull;
    const auto mix = [&h](std::uint64_t v) { h = (h ^ v) * 1099511628211ull; };
    mix(static_cast<std::uint64_t>(w.wars.size()));
    for (const auto& [key, rec] : w.wars)
    {
        (void)rec;
        mix(static_cast<std::uint64_t>(key.first));
        mix(static_cast<std::uint64_t>(key.second));
    }
    mix(0xA11CEull ^ static_cast<std::uint64_t>(w.rail_idle.size()));
    for (const entity_id n : w.rail_idle)
        mix(static_cast<std::uint64_t>(n));
    mix(0xB0Bull ^ static_cast<std::uint64_t>(w.closed_ports.size()));
    for (const entity_id t : w.closed_ports)
        mix(static_cast<std::uint64_t>(t));
    mix(0x7AC4ull ^ static_cast<std::uint64_t>(w.rail_track.size()));
    // THE NODES: every depot, station and port and whether it runs (a level), folded by a
    // SUM of per-building hashes, so the walk's order over the store is never read.
    std::uint64_t nodes = 0;
    for (const auto& [bid, b] : w.buildings)
    {
        if (b.type != building_type::inland_logistics_hub && b.type != building_type::railway_station
            && b.type != building_type::port)
            continue;
        std::uint64_t x = (static_cast<std::uint64_t>(bid) << 2)
                        ^ static_cast<std::uint64_t>(running_level(w, b) ? 1u : 2u)
                        ^ (static_cast<std::uint64_t>(b.tile) << 32);
        x ^= x >> 33; x *= 0xff51afd7ed558ccdull; x ^= x >> 33; x *= 0xc4ceb9fe1a85ec53ull; x ^= x >> 33;
        nodes += x;
    }
    mix(nodes);
    return h;
}

} // namespace

std::shared_ptr<lp_route_cache> lp_tick_routes(world& w, const recipe_registry* reg, bool fresh)
{
    lp_route_shared& sh = lp_route_shared_of(w);
    const std::uint64_t hubs = hubs_digest(w);
    const bool from_registry = reg != nullptr;
    if (fresh)
    {
        sh.open = true; // the funding gate opens the tick's span
        for (auto it = sh.prior.begin(); it != sh.prior.end();)
            it = it->second.second + 2 < w.current_econ_tick ? sh.prior.erase(it) : std::next(it);
    }
    if (!fresh && sh.open && sh.tick != nullptr && sh.tick->ready && sh.tick->stamp_tick == w.current_econ_tick
        && sh.tick->stamp_catchment == w.catchment_generation
        && sh.tick->stamp_hubs == hubs && sh.tick->from_registry == from_registry)
        return sh.tick;
    auto c = std::make_shared<lp_route_cache>();
    lp_route_cache_prepare(w, reg, *c);
    c->stamp_tick      = w.current_econ_tick;
    c->stamp_catchment = w.catchment_generation;
    c->stamp_hubs      = hubs;
    // OUTSIDE THE TICK'S SPAN NOTHING IS KEPT: a caller between ticks gets a cache of its
    // own, built from the world as it stands - exactly what a freshly loaded save would
    // build - so a kept cache can never make a continued world answer otherwise.
    if (sh.open)
        sh.tick = c;
    return c;
}

void lp_tick_routes_close(world& w)
{
    if (w.lp_route_slot.p == nullptr)
        return;
    w.lp_route_slot.p->open = false;
    w.lp_route_slot.p->tick.reset();
}

float lp_hop_factor(const lp_cover_map& c, centre_leg_kind kind, entity_id hub_from, entity_id hub_to)
{
    switch (kind)
    {
        case centre_leg_kind::rail:
        {
            const auto a = c.station_levels.find(hub_from);
            const auto b = c.station_levels.find(hub_to);
            const int la = (a != c.station_levels.end()) ? a->second : 0;
            const int lb = (b != c.station_levels.end()) ? b->second : 0;
            return 1.0f / (1.0f + lp_station_bonus_per_level * static_cast<float>(std::min(la, lb)));
        }
        case centre_leg_kind::sea:
            return 1.0f / (1.0f + lp_port_bonus);
        default:
            return 1.0f;
    }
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
    // THE WEAKEST LINK IS PER ROUTE (LOGISTICS.md § Depots cover roads): the road and
    // off-road legs between two hub ends - the producing tile, a hub, the centre - are ONE
    // side and take ONE factor, its least-covered road tile's, or 1 with any off-road step.
    // An all-road route is one side; a hub route has two, cut separately, and its hop takes
    // the hub's cut. The transfer is handling and is never cut.
    float weakest = 0.0f; // the least-cut road side's factor (1 with no road side)
    bool  any_side = false;
    std::vector<const centre_route_leg*> side;
    const auto close_side = [&]() {
        if (side.empty())
            return;
        float factor = 1.0f;
        q.transport += road_side_transport(cover, side, factor);
        weakest  = std::max(weakest, factor);
        any_side = true;
        side.clear();
    };
    for (const centre_route_leg& leg : r.legs)
    {
        if (leg.kind == centre_leg_kind::road || leg.kind == centre_leg_kind::off_road)
        {
            side.push_back(&leg);
            continue;
        }
        close_side();
        const float haul = std::max(0.0f, leg.distance - leg.transfer);
        q.transport += haul * lp_hop_factor(cover, leg.kind, leg.hub_from, leg.hub_to);
        q.transfer  += leg.transfer;
    }
    close_side();
    q.weakest_road_factor = any_side ? weakest : 1.0f;
    q.per_weight = lp_bill_loading + lp_bill_rate * (q.transport + q.transfer);
    return q;
}

namespace {

lp_haul_quote quote_tile_uncached(world& w, lp_route_cache& cache, entity_id owner, entity_id market,
                                  entity_id tile, bool rig)
{
    // NR-1360: an enemy's depot cuts nothing on this owner's route - its view of the cache.
    lp_route_cache& c = lp_owner_view(w, cache, owner);
    lp_haul_quote q;
    const auto mit = w.markets.find(market);
    if (mit == w.markets.end())
        return q;
    if (mit->second.centre_tile == null_entity)
    {
        // AN UNANCHORED MARKET (BL-1843 fix round): no centre, so nothing to haul to and no
        // bill. Its buildings run; they never idle for want of a route.
        q.reachable  = true;
        q.unanchored = true;
        q.per_weight = 0.0f;
        return q;
    }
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

} // namespace

lp_haul_quote lp_quote_tile(world& w, lp_route_cache& c, entity_id owner, entity_id market,
                            entity_id tile, bool rig)
{
    // One quote per (owner, market, tile, rig) for the cache's span: the gate, the bill
    // pass and a funded raise each ask, and the answer is a function of the cache alone.
    const auto key = std::make_tuple(owner, market, tile, rig);
    if (const auto it = c.quotes.find(key); it != c.quotes.end())
        return it->second;
    const lp_haul_quote q = quote_tile_uncached(w, c, owner, market, tile, rig);
    c.quotes.emplace(key, q);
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

float lp_building_haul_weight(const world& w, const recipe_registry& reg, const building_component& b,
                              entity_id owner, float labour, float* out_units)
{
    float weight = 0.0f, units = 0.0f;
    if (b.type == building_type::extraction_site)
    {
        // Every member of a stack yields in full (placement_rules::stack_output_scalar is 1
        // at every rank), so the rank is not read.
        units  = extraction_full_units(reg, b, extraction_nominal(w, reg, b, labour, owner));
        weight = units * (lp_haul_weight(b.target_resource) + method_input_weight(reg, b));
    }
    else if (b.type == building_type::processing_facility)
    {
        if (const recipe* rcp = reg.get_recipe(b.recipe); rcp != nullptr)
        {
            // run_processing's full-run batch count (economy_system.cpp processing_batches_full).
            const float wt_scalar = std::clamp(b.workforce_target / 100.0f, 0.0f, 2.0f);
            const float batches   = reg.economics(building_type::processing_facility).base_rate
                                  * (b.workforce_assigned * labour) * wt_scalar * building_supply_scalar(b)
                                  * processing_throughput(w, owner, *rcp);
            for (std::size_t r = 0; r < resource_count; ++r)
            {
                const float hw = lp_haul_weight(static_cast<resource_type>(r));
                units  += batches * rcp->outputs[r];
                weight += batches * (rcp->outputs[r] + rcp->inputs[r]) * hw;
            }
        }
    }
    if (out_units != nullptr)
        *out_units = units;
    return weight;
}

float lp_gate_bill(world& w, const recipe_registry& reg, lp_route_cache& c, const building_component& b,
                   entity_id owner)
{
    if ((b.type != building_type::extraction_site && b.type != building_type::processing_facility)
        || b.ticks_remaining > 0 || b.decommissioned)
        return 0.0f;
    const auto tit = w.tiles.find(b.tile);
    if (tit == w.tiles.end())
        return 0.0f;
    // At a full labour grant, for the share of the quarter it stands complete - the most
    // the bill pass can size it at (its labour grant is <= 1).
    const float weight = lp_building_haul_weight(w, reg, b, owner, building_output_share(b), nullptr);
    if (!(weight > 0.0f) || !std::isfinite(weight))
        return 0.0f;
    const bool rig = placement_rules::is_offshore_rig(tit->second.substrate, b.type, b.target_resource);
    const lp_haul_quote q = lp_quote_tile(w, c, owner, market_for_tile(w, b.tile), b.tile, rig);
    const float bill = lp_bill_for(q, weight);
    return (q.reachable && std::isfinite(bill) && bill > 0.0f) ? bill : 0.0f;
}

lp_bill_status lp_bill_status_of(const lp_building_row& r)
{
    if (!(r.coverage > 0.0f))
        return lp_bill_status::no_route;
    if (!(r.fraction > 0.0f))
        return (r.need > 0.0f) ? lp_bill_status::unpaid : lp_bill_status::bad_bill;
    return lp_bill_status::paid;
}

float lp_bill_shortfall(const lp_building_row& r)
{
    if (!(r.fraction > 0.0f))
        return 0.0f;
    const float s = r.need - r.granted;
    return (s > 1e-6f * std::max(1.0f, r.need)) ? s : 0.0f;
}

const lp_building_row* lp_bill_row(const lp_tick& t, entity_id building)
{
    const auto it = std::lower_bound(t.buildings.begin(), t.buildings.end(), building,
                                     [](const lp_building_row& r, entity_id id) { return r.building < id; });
    return (it != t.buildings.end() && it->building == building) ? &*it : nullptr;
}

namespace {
lp_unit_quote quote_unit_uncached(world& w, lp_route_cache& cache, entity_id nation, entity_id unit_tile);
} // namespace

lp_unit_quote lp_quote_unit(world& w, lp_route_cache& cache, entity_id nation, entity_id unit_tile)
{
    // One answer per (nation, unit tile) for the cache's span: the gate's preview, the refill
    // plan, the bill pass and the war-hub scorer each ask (BL-1851 review: the per-tick path).
    const auto key = std::make_pair(nation, unit_tile);
    if (const auto it = cache.unit_quotes.find(key); it != cache.unit_quotes.end())
        return it->second;
    lp_unit_quote q = quote_unit_uncached(w, cache, nation, unit_tile);
    cache.unit_quotes.emplace(key, q);
    return q;
}

namespace {
/// BL-1868 (MARKETS.md § The one held stock): THE HAUL FROM ONE SOURCE TILE - a market's
/// centre, or a capital SHQ's tile (NR-1445) - to a unit whose nearest road is @p road_tile
/// (@p steps off it, @p leg its off-road distance): the per-market half of
/// `quote_unit_uncached`, shared with `lp_quote_unit_market` and `lp_quote_unit_tile` so a
/// unit's nearest SHQ is chosen by the very bill it pays. Unreachable across bodies or with no
/// route. On the road it is `lp_quote_tile`'s non-rig answer, computed from the source tile.
lp_haul_quote quote_unit_from_tile(world& w, lp_route_cache& c, entity_id nation, entity_id unit_tile,
                                   entity_id road_tile, int steps, float leg, entity_id source,
                                   centre_route* route_out)
{
    const auto rt = w.tiles.find(road_tile);
    const auto ct = w.tiles.find(source);
    if (rt == w.tiles.end() || ct == w.tiles.end() || ct->second.body != rt->second.body)
        return lp_haul_quote{};
    lp_haul_quote best;
    centre_route best_route;
    if (steps <= 0)
    {
        // On its road: the road tile's own quote (the route is the road tile's).
        if (road_tile == source)
        {
            best.reachable  = true;
            best.per_weight = lp_bill_loading;
        }
        else
        {
            const centre_route_field& f = lp_route_field(w, c, nation, source);
            best = cheaper_of(w, c, f, road_tile);
            if (best.reachable)
                best_route = centre_route_from_field(w, f, road_tile,
                                                     best.via_hub ? centre_route_pick::hub : centre_route_pick::road);
        }
    }
    else
    {
        // BL-1843 fix round: THE OFF-ROAD LEG road tile -> unit is an uncovered link, so the
        // route's side it joins (the whole of a road route; a hub route's tile side) takes
        // factor 1 - the per-route weakest link - and that side is then cheapest at its
        // shortest walk (level 0). The leg is the § 3b rate on the unit's ground.
        const centre_route_field& f = lp_route_field(w, c, nation, source);
        const auto priced = [&](centre_route_pick pick, centre_route& route_out) {
            centre_route r = centre_route_from_field(w, f, road_tile, pick, /*uncut_tile_side=*/true);
            if (!r.reachable)
                return lp_haul_quote{};
            centre_route_leg off;
            off.kind     = centre_leg_kind::off_road;
            off.tiles    = {unit_tile, road_tile};
            off.distance = leg;
            r.legs.insert(r.legs.begin(), off); // haul order: the unit's end first
            r.distance += leg;
            lp_haul_quote q = lp_quote_route(c, r);
            q.wades = lp_route_wades(w, r);
            route_out = std::move(r);
            return q;
        };
        centre_route rr, rh;
        const lp_haul_quote qr = priced(centre_route_pick::road, rr);
        const lp_haul_quote qh = priced(centre_route_pick::hub, rh);
        const bool hub = qh.reachable && (!qr.reachable || qh.per_weight < qr.per_weight);
        best       = hub ? qh : qr;
        best_route = hub ? std::move(rh) : std::move(rr);
    }
    if (route_out != nullptr)
        *route_out = std::move(best_route);
    return best;
}
} // namespace

namespace {
lp_unit_quote quote_unit_uncached(world& w, lp_route_cache& cache, entity_id nation, entity_id unit_tile)
{
    lp_unit_quote out;
    const auto ut = w.tiles.find(unit_tile);
    if (nation == null_entity || ut == w.tiles.end())
        return out;
    out.road_tile = unit_supply_draw_tile(w, nation, unit_tile, lp_offroad_draw_steps, &out.steps);
    if (out.road_tile == null_entity)
        return out; // past its roads: no haul, a shortage
    const auto rt = w.tiles.find(out.road_tile);
    if (rt == w.tiles.end())
        return out;
    // NR-1360: an enemy's depot cuts nothing on this nation's routes - its view of the cache.
    lp_route_cache& c = lp_owner_view(w, cache, nation);
    // FROM THE SHQ (Ben, 2026-12-19; MARKETS.md § The one held stock): every supply is hauled
    // from the tile of the nation's stockpile on that world - its capital's, or on another
    // world its base's (Ben, 2026-12-21, NR-1452) - and no other centre is a source. With none
    // on that world, the nation's own market centres below are.
    if (const entity_id cap = shq_site_on(w, nation, rt->second.body); cap != null_entity)
    {
        const float off = out.steps > 0
            ? static_cast<float>(out.steps) * k_offroad_leg_per_tile * tile_traversal_cost(ut->second)
            : 0.0f;
        out.market = shq_site_market(w, cap);
        centre_route route;
        out.quote = quote_unit_from_tile(w, c, nation, unit_tile, out.road_tile, out.steps, off, cap, &route);
        if (out.quote.reachable)
            out.route = std::move(route);
        return out;
    }
    const auto holder = [&w](entity_id tile) {
        const auto it = w.tile_to_nation.find(tile);
        return it != w.tile_to_nation.end() ? it->second : null_entity;
    };
    // THE NATION'S OWN MARKETS (Ben, 2026-12-08, NR-1366: an enemy's market never feeds an
    // army): the market the road tile clears in when its centre is the nation's, else every
    // market on the body whose centre tile the nation holds, ascending id; the least bill wins.
    const entity_id catchment = market_for_tile(w, out.road_tile);
    if (const auto cm = w.markets.find(catchment); cm != w.markets.end() && cm->second.centre_tile == null_entity)
    {
        // An unanchored market: no centre, nothing to haul from, no bill (as any haul to it).
        out.market = catchment;
        out.quote  = lp_quote_tile(w, c, nation, catchment, out.road_tile, /*rig=*/false);
        return out;
    }
    // FIRST the market the road tile clears in, when its centre is the nation's (its nearest);
    // THEN, when that is another nation's or no route reaches it, every market on the body whose
    // centre tile the nation holds, ascending id, the least bill winning.
    std::vector<entity_id> first, rest;
    if (const auto cm = w.markets.find(catchment); cm != w.markets.end() && holder(cm->second.centre_tile) == nation)
        first.push_back(catchment);
    {
        std::vector<entity_id> ids;
        for (const auto& [mid, m] : w.markets)
            if (mid != catchment && m.body == rt->second.body && m.centre_tile != null_entity
                && holder(m.centre_tile) == nation)
                ids.push_back(mid);
        std::sort(ids.begin(), ids.end());
        rest = std::move(ids);
    }
    const float leg = out.steps > 0
        ? static_cast<float>(out.steps) * k_offroad_leg_per_tile * tile_traversal_cost(ut->second)
        : 0.0f;
    bool have = false;
    const auto try_market = [&](entity_id market) {
        centre_route best_route;
        const auto mk = w.markets.find(market);
        if (mk == w.markets.end())
            return;
        const lp_haul_quote best = quote_unit_from_tile(w, c, nation, unit_tile, out.road_tile, out.steps,
                                                        leg, mk->second.centre_tile, &best_route);
        if (!best.reachable || !std::isfinite(best.per_weight))
            return;
        if (!have || best.per_weight < out.quote.per_weight) // a tie keeps the lower market id
        {
            out.quote  = best;
            out.market = market;
            out.route  = std::move(best_route);
            have       = true;
        }
    };
    for (const entity_id m : first)
        try_market(m);
    if (!have)
        for (const entity_id m : rest)
            try_market(m);
    if (!have && out.market == null_entity)
        out.market = !first.empty() ? first.front() : !rest.empty() ? rest.front() : null_entity;
    return out;
}
} // namespace

lp_haul_quote lp_quote_unit_market(world& w, lp_route_cache& cache, entity_id nation, entity_id unit_tile,
                                   entity_id market)
{
    const auto key = std::make_tuple(nation, unit_tile, market);
    if (const auto it = cache.unit_market_quotes.find(key); it != cache.unit_market_quotes.end())
        return it->second;
    lp_haul_quote q;
    const lp_unit_quote uq = lp_quote_unit(w, cache, nation, unit_tile); // the road tile and its steps
    const auto ut = w.tiles.find(unit_tile);
    const auto mit = w.markets.find(market);
    if (uq.road_tile != null_entity && ut != w.tiles.end() && mit != w.markets.end()
        && mit->second.centre_tile != null_entity)
    {
        const float leg = uq.steps > 0
            ? static_cast<float>(uq.steps) * k_offroad_leg_per_tile * tile_traversal_cost(ut->second)
            : 0.0f;
        lp_route_cache& c = lp_owner_view(w, cache, nation);
        q = quote_unit_from_tile(w, c, nation, unit_tile, uq.road_tile, uq.steps, leg, mit->second.centre_tile,
                                 nullptr);
    }
    cache.unit_market_quotes.emplace(key, q);
    return q;
}

lp_haul_quote lp_quote_unit_tile(world& w, lp_route_cache& cache, entity_id nation, entity_id unit_tile,
                                 entity_id source_tile)
{
    // Memoised beside the market quotes: a tile id and a market id come from the one entity
    // counter, so the two kinds of key never meet.
    const auto key = std::make_tuple(nation, unit_tile, source_tile);
    if (const auto it = cache.unit_market_quotes.find(key); it != cache.unit_market_quotes.end())
        return it->second;
    lp_haul_quote q;
    const lp_unit_quote uq = lp_quote_unit(w, cache, nation, unit_tile); // the road tile and its steps
    const auto ut = w.tiles.find(unit_tile);
    if (uq.road_tile != null_entity && ut != w.tiles.end() && w.tiles.count(source_tile) != 0)
    {
        const float leg = uq.steps > 0
            ? static_cast<float>(uq.steps) * k_offroad_leg_per_tile * tile_traversal_cost(ut->second)
            : 0.0f;
        lp_route_cache& c = lp_owner_view(w, cache, nation);
        q = quote_unit_from_tile(w, c, nation, unit_tile, uq.road_tile, uq.steps, leg, source_tile, nullptr);
    }
    cache.unit_market_quotes.emplace(key, q);
    return q;
}

void lp_cover_add_depot(world& w, lp_cover_map& cover, entity_id tile)
{
    spread_depot(w, tile, cover);
}
