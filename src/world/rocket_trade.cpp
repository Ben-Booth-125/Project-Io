#include "rocket_trade.hpp"

#include "lp_bill.hpp"
#include "modifier_set.hpp"
#include "nation_tech.hpp"
#include "recipe_registry.hpp"
#include "space_tech_keys.hpp"
#include "world.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
float folded(const world& w, entity_id nation, modifier_subject s, float base)
{
    const float v = nation_scalar(w, nation, s, effect_target{}, base);
    return std::isfinite(v) ? std::max(0.0f, v) : base;
}
} // namespace

rocket_stats rocket_stats_of(const world& w, entity_id nation, const rocket_params& p)
{
    rocket_stats s;
    s.payload  = folded(w, nation, modifier_subject::rocket_payload, p.payload);
    s.range_dv = folded(w, nation, modifier_subject::rocket_range, p.range_dv);
    s.wear     = std::clamp(folded(w, nation, modifier_subject::rocket_wear, p.wear), 0.0f, 1.0f);
    s.boost_per_dv_weight = folded(w, nation, modifier_subject::flight_boost, p.boost_per_dv_weight);
    return s;
}

float rocket_cargo_weight(std::size_t r, float qty)
{
    return r < resource_count && qty > 0.0f ? lp_haul_weight(static_cast<resource_type>(r)) * qty : 0.0f;
}

float rocket_leg_boost(const rocket_params& p, const rocket_stats& s, double dv, float cargo_weight)
{
    const double b = dv * (static_cast<double>(p.dry) + cargo_weight) * s.boost_per_dv_weight;
    if (!std::isfinite(b) || dv < 0.0 || cargo_weight < 0.0f || b > std::numeric_limits<float>::max())
        return std::numeric_limits<float>::infinity();
    return static_cast<float>(b);
}

bool rocket_pad_running(const building_component& b)
{
    return b.type == building_type::launchpad && b.ticks_remaining <= 0 && !b.decommissioned
        && !b.state_idle && b.workforce_assigned > 0.0f;
}

float rocket_pad_room(const building_component& b, const rocket_params& p)
{
    if (!rocket_pad_running(b) || !std::isfinite(p.pad_storage))
        return 0.0f;
    return std::max(0.0f, p.pad_storage - b.rockets);
}

bool nation_pads_want_rockets(const world& w, entity_id nation, entity_id body, const rocket_params& p)
{
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end() || !research_age_open(w) || !nation_has_mechanic(w, nation, space_keys::dispatch))
        return false;
    for (const entity_id id : nit->second.state_assets) // an any-test: the order cannot matter
        if (const auto bit = w.buildings.find(id); bit != w.buildings.end() && rocket_pad_room(bit->second, p) > 0.0f)
            if (const auto tit = w.tiles.find(bit->second.tile); tit != w.tiles.end() && tit->second.body == body)
                return true;
    return false;
}

float rocket_works_topup(const world& w, const rocket_params& p, entity_id nation, entity_id body, const recipe* rc,
                         float net, bool ran)
{
    if (rc == nullptr || !(rc->outputs[static_cast<std::size_t>(resource_type::rockets)] > 0.0f) || !ran
        || !(net < 0.0f) || !std::isfinite(net) || !nation_pads_want_rockets(w, nation, body, p))
        return 0.0f;
    return -net;
}

bool rocket_pad_has_rocket(const world& w, entity_id pad)
{
    const auto it = w.buildings.find(pad);
    return it != w.buildings.end() && it->second.rockets >= 1.0f;
}

bool rocket_pad_take(world& w, entity_id pad)
{
    if (!rocket_pad_has_rocket(w, pad))
        return false;
    w.buildings.at(pad).rockets -= 1.0f;
    return true;
}

entity_id rocket_pad_body(const world& w, entity_id nation, entity_id pad)
{
    const auto nit = w.nations.find(nation);
    const auto bit = w.buildings.find(pad);
    if (nit == w.nations.end() || bit == w.buildings.end() || bit->second.type != building_type::launchpad
        || bit->second.decommissioned)
        return null_entity;
    const auto& assets = nit->second.state_assets;
    if (std::find(assets.begin(), assets.end(), pad) == assets.end())
        return null_entity;
    const auto tit = w.tiles.find(bit->second.tile);
    return tit != w.tiles.end() ? tit->second.body : null_entity;
}

rocket_order_result set_rocket_order(world& w, entity_id nation, entity_id from, entity_id to,
                                     resource_type r, float qty)
{
    const std::size_t ri = static_cast<std::size_t>(r);
    if (ri >= resource_count || !std::isfinite(qty) || !(qty > 0.0f) || qty > k_rocket_qty_max
        || !(rocket_cargo_weight(ri, 1.0f) > 0.0f))
        return rocket_order_result::rejected_invalid;
    const entity_id a = rocket_pad_body(w, nation, from);
    const entity_id b = rocket_pad_body(w, nation, to);
    if (a == null_entity || b == null_entity || a == b)
        return rocket_order_result::rejected_pad;
    std::size_t held = 0;
    for (auto& [id, o] : w.rocket_orders) // ascending id
    {
        if (o.nation != nation)
            continue;
        ++held;
        if (o.from_pad == from && o.to_pad == to && o.resource == r)
        {
            o.qty = qty;
            return rocket_order_result::ok;
        }
    }
    if (held >= k_rocket_orders_per_nation)
        return rocket_order_result::rejected_limit;
    rocket_order o;
    o.id       = w.next_rocket_id++;
    o.nation   = nation;
    o.from_pad = from;
    o.to_pad   = to;
    o.resource = r;
    o.qty      = qty;
    w.rocket_orders.emplace(o.id, o);
    return rocket_order_result::ok;
}

rocket_order_result clear_rocket_order(world& w, entity_id nation, uint32_t id)
{
    const auto it = w.rocket_orders.find(id);
    if (it == w.rocket_orders.end() || it->second.nation != nation)
        return rocket_order_result::rejected_unknown;
    w.rocket_orders.erase(it);
    return rocket_order_result::ok;
}

bool set_pad_arrivals(world& w, entity_id nation, entity_id pad, bool one_way)
{
    if (rocket_pad_body(w, nation, pad) == null_entity)
        return false;
    w.buildings.at(pad).one_way_arrivals = one_way;
    return true;
}
