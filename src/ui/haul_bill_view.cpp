#include "haul_bill_view.hpp"

#include "world/lp_bill.hpp"           // build_lp_cover, lp_quote_tile - the bill's own reads
#include "world/market_clearing.hpp"   // market_for_tile - the centre a tile hauls to

#include <cmath>
#include <cstdio>
#include <map>
#include <tuple>

namespace ui
{
namespace
{

/// What the cover and a route can move on: a building completing or idling (the day
/// tick, the economy tick, the count), ground changing hands, track laid, or a road laid
/// (the logistics generation).
struct haul_stamp
{
    int           day_tick  = -1;
    int           econ_tick = -1;
    std::size_t   buildings = 0;
    std::size_t   ground    = 0;
    std::size_t   track     = 0;
    std::uint64_t logi_gen  = ~0ull;
    bool operator==(const haul_stamp&) const = default;
};

haul_stamp make_stamp(const world& w)
{
    return { w.current_day_tick, w.current_econ_tick, w.buildings.size(), w.tile_to_nation.size(),
             w.rail_track.size(), w.logistics_cache_generation };
}

struct haul_cache
{
    haul_stamp     stamp;
    bool           have_cover = false;
    lp_cover_map   cover;
    lp_route_cache routes;
    const recipe_registry* reg = nullptr;
    std::map<std::tuple<entity_id, entity_id, bool>, haul_route_view> at;
};

haul_cache& cache_for(world& w)
{
    static haul_cache c;
    const haul_stamp now = make_stamp(w);
    if (!(now == c.stamp))
    {
        c.stamp      = now;
        c.have_cover = false;
        c.cover      = lp_cover_map{};
        c.routes     = lp_route_cache{};
        c.reg        = nullptr;
        c.at.clear();
    }
    return c;
}

} // namespace

const lp_cover_map& haul_cover(world& w)
{
    haul_cache& c = cache_for(w);
    if (!c.have_cover)
    {
        c.cover      = build_lp_cover(w);
        c.have_cover = true;
    }
    return c.cover;
}

float haul_road_bonus(world& w, entity_id tile)
{
    const lp_cover_map& c = haul_cover(w);
    const auto it = c.road_bonus.find(tile);
    return it != c.road_bonus.end() ? it->second : 0.0f;
}

int haul_station_levels(world& w, entity_id tile)
{
    const lp_cover_map& c = haul_cover(w);
    const auto it = c.station_levels.find(tile);
    return it != c.station_levels.end() ? it->second : 0;
}

haul_route_view haul_route_for(world& w, const recipe_registry* reg, entity_id owner, entity_id tile,
                               bool rig)
{
    haul_cache& c = cache_for(w);
    // The registry's hub pricing is what the economy bills at; a cache prepared without it
    // (or with another) is rebuilt rather than mixing two pricings in one stamp.
    if (c.routes.ready && c.reg != reg)
    {
        c.routes = lp_route_cache{};
        c.at.clear();
    }
    const auto key = std::make_tuple(owner, tile, rig);
    if (const auto it = c.at.find(key); it != c.at.end())
        return it->second;
    lp_route_cache_prepare(w, reg, c.routes);
    c.reg = reg;

    haul_route_view v;
    v.market = market_for_tile(w, tile);
    const lp_haul_quote q = lp_quote_tile(w, c.routes, owner, v.market, tile, rig);
    v.reachable  = q.reachable;
    v.no_port    = q.no_port;
    v.distance   = q.distance;
    v.weakest    = q.weakest_road_factor;
    v.per_weight = q.per_weight;
    v.mode       = !q.via_hub ? 0 : (q.hub_kind == centre_leg_kind::rail ? 1 : 2);
    if (const auto mit = w.markets.find(v.market); mit != w.markets.end())
        v.at_centre = q.reachable && !rig && mit->second.centre_tile == tile;
    c.at.emplace(key, v);
    return v;
}

const char* haul_mode_word(int mode)
{
    return mode == 1 ? "rail" : mode == 2 ? "port" : "road";
}

std::string haul_route_text(const haul_route_view& r)
{
    char buf[128];
    if (!r.reachable)
        std::snprintf(buf, sizeof buf, "%s", r.no_port ? "No own port in reach: no haul route"
                                                       : "No haul route to its market");
    else if (r.at_centre)
        std::snprintf(buf, sizeof buf, "At its market centre: loading only");
    else
        std::snprintf(buf, sizeof buf, "By %s, distance %.0f; weakest link leaves %.0f%%",
                      haul_mode_word(r.mode), static_cast<double>(r.distance),
                      static_cast<double>(std::lround(r.weakest * 100.0f)));
    return buf;
}

} // namespace ui
