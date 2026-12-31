#include "site_quote.hpp"

#include "components.hpp"
#include "construction.hpp"
#include "economy_system.hpp"
#include "logistics.hpp"
#include "market_clearing.hpp"
#include "placement_rules.hpp" // is_offshore_rig: a rig bills through its own port
#include "recipe_registry.hpp"
#include "rocket_flights.hpp"  // rocket_supply_ahead: the price law counts it
#include "state_industry.hpp"  // capital_free_source
#include "world.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>

namespace
{
constexpr std::size_t power_r = static_cast<std::size_t>(resource_type::power);
}

site_quote_context make_site_quote_context(world& w, const recipe_registry& reg, const economy_report* report,
                                           bool next_month)
{
    site_quote_context cx;
    cx.reach   = make_input_reach(w, reg);
    cx.reach.standing_only = next_month;
    if (!next_month)
    {
        cx.pending = pending_plant_output(w, reg);
        for (const auto& [key, n] : rocket_supply_ahead(w))
            cx.pending[key] += n;
    }
    // This quarter's production: a plant that made nothing supplies nothing. Without
    // a quarter to read (the first frame of a campaign) producers count at nominal.
    if (report != nullptr && !report->buildings.empty())
        cx.reach.report = report;

    // POWER, as the tick's Pass 4c reads it (economy_system.cpp): per grid, the stock on its
    // markets' shelves against the ask of every running building on it. A building's ask is
    // the last month's reported need, else its need at the labour it last won.
    if (reg.grid_goods().grid(power_r) && !w.tiles.empty())
    {
        (void)tile_power_grid(w, w.tiles.begin()->first); // warms the memo copied next
        cx.grid_of_province = w.power_grid_of_province;
        const auto grid_of = [&](entity_id tile) -> std::uint32_t {
            const auto it = cx.grid_of_province.find(w.provinces.province_of(tile));
            return it != cx.grid_of_province.end() ? it->second : 0;
        };
        std::map<entity_id, float> reported;
        if (report != nullptr)
            for (const building_report& br : report->buildings)
                if (br.power_need > 0.0f)
                    reported.emplace(br.building, br.power_need);
        for (const auto& [id, b] : w.buildings) // per-building rows; summed below in id order
        {
            if (b.decommissioned || b.state_idle || b.ticks_remaining > 0)
                continue;
            float labour = 1.0f;
            if (report != nullptr)
                if (const auto lit = report->building_labour.find(id); lit != report->building_labour.end())
                    labour = lit->second;
            const auto  rit  = reported.find(id);
            float need = 0.0f;
            if (rit != reported.end())
                need = rit->second;
            else if (building_power_need(reg, b, labour) > 0.0f) // the owner walk only for one that draws
                need = building_power_need(w, reg, b, labour, owner_nation_of(w, id));
            if (need > 0.0f && grid_of(b.tile) != 0)
                cx.power_ask_of.emplace(id, need);
        }
        for (const auto& [id, need] : cx.power_ask_of)
            cx.power_asked[grid_of(w.buildings.at(id).tile)] += need;
        std::map<entity_id, float> shelves;
        for (const auto& [mid, m] : w.markets)
            if (m.centre_tile != null_entity && m.inventory[power_r] > 0.0f)
                shelves.emplace(mid, m.inventory[power_r]);
        for (const auto& [mid, stock] : shelves)
            if (const std::uint32_t g = grid_of(w.markets.at(mid).centre_tile); g != 0)
                cx.power_held[g] += stock;
    }
    return cx;
}

namespace
{
/// BL-1843: the bill per unit of haul weight on @p tile's route to its market centre, for a
/// building of @p type / @p target; < 0 with no haul route.
float bill_per_weight(world& w, const recipe_registry& reg, site_quote_context& cx, entity_id tile,
                      building_type type, resource_type target)
{
    const auto tit = w.tiles.find(tile);
    if (tit == w.tiles.end())
        return -1.0f;
    lp_route_cache_prepare(w, &reg, cx.routes);
    const auto nit = w.tile_to_nation.find(tile);
    const entity_id owner = (nit != w.tile_to_nation.end()) ? nit->second : null_entity;
    const bool rig = placement_rules::is_offshore_rig(tit->second.substrate, type, target);
    const lp_haul_quote q = lp_quote_tile(w, cx.routes, owner, market_for_tile(w, tile), tile, rig);
    return (q.reachable && std::isfinite(q.per_weight)) ? q.per_weight : -1.0f;
}

float market_price_now(const market_component& m, std::size_t r)
{
    return m.price[r] > 0.0f ? m.price[r] : m.base_price[r];
}

/// The good's forecast price over its posted price, once `added_supply` a quarter
/// joins the market and the plants under construction have joined it too. The
/// market's own law (`price_target`), so the forecast is the number clearing aims at.
/// Demand counts the want the ceiling silenced: those buyers bid again as the price
/// falls, so a good priced high because nobody makes it does not read as worthless.
/// A pooled good (power) prices against a grid this market is only part of, so it
/// keeps its post. `self` says the plants under construction already hold this one.
float price_share_after_supply(const recipe_registry& reg, const site_quote_context& cx, const market_component& m,
                               entity_id mid, std::size_t r, float added_supply, entity_id self)
{
    const float posted = market_price_now(m, r);
    if (!(posted > 0.0f) || !(m.base_price[r] > 0.0f) || grid_good_crosses_markets(r))
        return 1.0f;
    const price_band_params& band = reg.price_band();
    float pending = 0.0f;
    if (const auto it = cx.pending.find(std::make_pair(mid, r)); it != cx.pending.end())
        pending = it->second;
    if (self != null_entity)
        pending = std::max(0.0f, pending - added_supply);
    const float supply = pricing_supply(m, r, band.shelf_supply_ticks) + pending + added_supply;
    const float demand = std::max(0.0f, m.demand[r]) + std::max(0.0f, m.hauler_want[r]);
    return price_target(m.base_price[r], supply, demand, band.floor_mult, band.ceil_mult) / posted;
}

/// Does the plant's own want leave the good under the buyer's reservation? The real
/// law: its want also lets more of the shelf count as supply (`pricing_supply`).
/// With the fair-price ceiling off (`reservation_mult` 0, BL-1875) there is no
/// reservation to stay under, so every bid is admitted, as `shelf_admits` reads it.
bool own_bid_admitted(const recipe_registry& reg, const market_component& m, std::size_t r, float want)
{
    const price_band_params& band = reg.price_band();
    if (band.reservation_mult <= 0.0f)
        return true;
    if (!(m.base_price[r] > 0.0f) || grid_good_crosses_markets(r))
        return true;
    const float demand = std::max(0.0f, m.demand[r]) + want;
    const float sells  = band.shelf_supply_ticks * (demand + std::max(0.0f, m.hauler_want[r]));
    const float supply = std::max(0.0f, m.supply[r]) + std::min(std::max(0.0f, m.inventory[r]), sells);
    return price_target(m.base_price[r], supply, demand, band.floor_mult, band.ceil_mult)
           <= band.reservation_mult * m.base_price[r];
}

/// The SUPPLY half of "obtainable is local evidence" (construction.md § What the quote
/// asks, Ben 2026-11-09): the spare supply in reach (`reachable_supply`, the asker's own
/// output and draw taken out) counts only what is LEFT OVER after the plant's own
/// market's demand for the good, because the plant draws from its own shelf and spare
/// that local buyers already take never reaches that shelf. A pooled good (power) is
/// priced and drawn across a grid, not one shelf, so it keeps the reach reading.
/// Writes the cheapest landed unit when there is spare to land.
bool supply_left_over_locally(world& w, const recipe_registry& reg, site_quote_context& cx,
                              const market_component& m, entity_id mid, std::size_t r, float want,
                              entity_id self, float* out_landed)
{
    if (!(want > 0.0f))
        return true;
    const reachable_spare s = reachable_supply(w, reg, cx.reach, mid, r, self);
    if (out_landed) *out_landed = s.landed;
    if (!(s.landed >= 0.0f))
        return false;
    const float local_demand = grid_good_crosses_markets(r) ? 0.0f : std::max(0.0f, m.demand[r]);
    return s.spare - local_demand >= want * reg.t_idle();
}

/// The market as it would read without the plant @p self's last quarter: exactly what
/// its report row says it listed and filed, by the recipe THE ROW ran, since a Switch
/// writes the building at once and the market still holds the old recipe's trade. Its
/// goods already on the shelf stay: they are stock. Nothing to take out without a row.
/// Processing only: the lever is the one caller.
std::optional<market_component> market_without_plant(const recipe_registry& reg, const site_quote_context& cx,
                                                     const market_component& m, entity_id self,
                                                     const building_component& b)
{
    if (b.type != building_type::processing_facility)
        return std::nullopt;
    if (cx.reach.report == nullptr)
        return std::nullopt;
    const auto& rows = cx.reach.report->buildings;
    const auto row = std::find_if(rows.begin(), rows.end(),
                                  [&](const building_report& br) { return br.building == self; });
    if (row == rows.end())
        return std::nullopt;

    market_component out = m;
    const auto take = [](float& v, float amount) { v = std::max(0.0f, v - amount); };
    const recipe* ran = reg.get_recipe(row->recipe);
    float output_units = 0.0f;
    if (ran != nullptr)
        for (std::size_t r = 0; r < resource_count; ++r)
            output_units += ran->outputs[r];
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        if (output_units > 0.0f && ran->outputs[r] > 0.0f)
            take(out.supply[r], row->output_quantity * ran->outputs[r] / output_units);
        take(out.demand[r], row->wanted[r]);
        take(out.hauler_want[r], row->suppressed[r]);
    }
    return out;
}
} // namespace

void warm_site_bill(world& w, const recipe_registry& reg, site_quote_context& cx, entity_id tile,
                    building_type type, resource_type target)
{
    (void)bill_per_weight(w, reg, cx, tile, type, target);
}

/// The share of its run the grid under @p tile would power next month, under the tick's two
/// thresholds: 1 for a building that draws none. Its own ask joins the grid's; a plant
/// already running has its standing ask taken out first, so it is not counted twice.
static float power_run_here(const world& w, const recipe_registry& reg, const site_quote_context& cx,
                            entity_id tile, building_type type, std::uint16_t recipe_id, float lp_cover,
                            entity_id self, const building_component* running)
{
    building_component b{};
    if (running != nullptr)
        b = *running;
    else
    {
        b.workforce_assigned = construction_initial_workforce(type);
        b.workforce_target   = default_workforce_target(type);
    }
    b.tile                  = tile;
    b.type                  = type;
    b.recipe                = recipe_id;
    b.output_share_permille = 1000; // the quote is a whole month's
    const auto  own  = w.tile_to_nation.find(tile);
    const float need = building_power_need(w, reg, b, std::clamp(lp_cover, 0.0f, 1.0f),
                                           own != w.tile_to_nation.end() ? own->second : null_entity);
    if (!(need > 0.0f))
        return 1.0f;
    const auto git = cx.grid_of_province.find(w.provinces.province_of(tile));
    if (git == cx.grid_of_province.end() || git->second == 0)
        return 0.0f; // a dark province: no wire, no power
    const auto mit = w.markets.find(market_for_tile(w, tile));
    if (mit == w.markets.end()
        || !shelf_admits(mit->second, power_r, reg.price_band().reservation_mult, /*off_buys=*/true))
        return 0.0f;
    const auto at = [](const auto& map, auto key) {
        const auto it = map.find(key);
        return it != map.end() ? it->second : 0.0f;
    };
    const float held  = at(cx.power_held, git->second);
    const float asked = std::max(0.0f, at(cx.power_asked, git->second) - at(cx.power_ask_of, self)) + need;
    const float fill  = held >= asked ? 1.0f : held / asked;
    return fill >= reg.t_full() ? 1.0f : (fill >= reg.t_idle() ? fill : 0.0f);
}

static site_quote quote_site_run(world& w, const recipe_registry& reg, site_quote_context& cx,
                                 entity_id tile, building_type type, resource_type target,
                                 std::uint16_t recipe_id, float lp_cover, entity_id self,
                                 const building_component* running)
{
    site_quote q;
    const entity_id mid = market_for_tile(w, tile);
    const auto mit = (mid != null_entity) ? w.markets.find(mid) : w.markets.end();
    const recipe* rc = (type == building_type::processing_facility) ? reg.get_recipe(recipe_id) : nullptr;
    if (mit == w.markets.end() || (type == building_type::processing_facility && rc == nullptr))
    {
        q.profit = estimate_prospective_profit(w, reg, tile, type, target, recipe_id, running, nullptr, lp_cover);
        return q;
    }
    const std::optional<market_component> netted =
        running != nullptr ? market_without_plant(reg, cx, mit->second, self, *running) : std::nullopt;
    const market_component& m = netted.has_value() ? *netted : mit->second;
    // `self` tells the forecast a plant under construction is already in the pending
    // pool. A running plant is not in it, so it must not be taken back out of it.
    const entity_id pending_self = running != nullptr ? null_entity : self;

    if (rc != nullptr)
    {
        building_component bc{};
        bc.tile               = tile;
        bc.type               = type;
        bc.recipe             = recipe_id;
        bc.workforce_assigned = construction_initial_workforce(type);
        bc.workforce_target   = default_workforce_target(type);
        if (running != nullptr)
        {
            bc.workforce_assigned     = running->workforce_assigned;
            bc.workforce_target       = running->workforce_target;
            bc.supply_factor_permille = running->supply_factor_permille;
            bc.condition_permille     = running->condition_permille;
        }
        float batches = judged_batches(reg, bc) * std::clamp(lp_cover, 0.0f, 1.0f);
        if (running != nullptr)
            batches *= building_supply_scalar(bc);

        // Can it run? Measured against what ordered plants went on to earn (the
        // build_payback_census holdout, 2026-11-06, 549 processors): stock or supply, with
        // the plant's own bid staying under the buyer's reservation, called 58 idle and
        // 7 of those ran. The scorer's stricter test for a new plant, spare supply alone,
        // called 131 idle and 95 ran, because a plant bids goods away from other buyers.
        // That test decides whether a rival builds; this one says what a plant would do.
        // Obtainable is LOCAL evidence (Ben, 2026-11-09): the plant's own shelf holds the
        // good, or reach spare is left over after its own market's demand. Same census,
        // 16 library seeds, 734 processors: called idle 88 -> 116 (46 -> 56 ran), called
        // running but never ran 53 -> 35; consumer goods right about paying 35 -> 44 of 55.
        std::array<float, resource_count> cost{};
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            cost[r] = market_price_now(m, r);
            if (rc->inputs[r] <= 0.0f)
                continue;
            const float want = rc->inputs[r] * batches;
            float landed = -1.0f;
            bool have = supply_left_over_locally(w, reg, cx, m, mid, r, want, self, &landed);
            if (!have)
            {
                // The shelf: the stock clause alone, so reach cannot stand in for it.
                const input_access access = input_obtainable(w, reg, cx.reach, mid, nullptr, r, want, self,
                                                             /*allow_supply=*/false);
                have   = access.obtainable;
                landed = access.unit_cost;
            }
            const bool supplied = have
                               && shelf_admits(m, r, reg.price_band().reservation_mult, /*off_buys=*/true)
                               && own_bid_admitted(reg, m, r, want);
            if (supplied)
                cost[r] = landed;
            else if (!q.starved)
            {
                q.starved  = true;
                q.short_of = static_cast<resource_type>(r);
            }
        }
        q.profit = estimate_prospective_profit(w, reg, tile, type, target, recipe_id, running, &cost, lp_cover);
        q.input_unit = cost; // BL-1857: what each input was priced at
        if (q.starved)
        {
            // It would stand idle: upkeep and nothing else.
            q.profit.revenue    = 0.0f;
            q.profit.input_cost = 0.0f;
            q.profit.power_qty  = 0.0f; // idle draws no power
            q.profit.power_cost = 0.0f;
            q.price_share       = 0.0f;
            return q;
        }
        // Weighted over the outputs by what each brings in at the post.
        float after = 0.0f, before = 0.0f;
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            if (rc->outputs[r] <= 0.0f)
                continue;
            const float v = rc->outputs[r] * market_price_now(m, r);
            after  += v * price_share_after_supply(reg, cx, m, mid, r, rc->outputs[r] * batches, pending_self);
            before += v;
        }
        q.price_share = before > 0.0f ? after / before : 1.0f;
        q.profit.revenue *= q.price_share;
        // BL-1843: the expected bill on the quoted run's cargo.
        if (const float pw = bill_per_weight(w, reg, cx, tile, type, target); pw >= 0.0f)
        {
            float weight = 0.0f;
            for (std::size_t r = 0; r < resource_count; ++r)
                weight += batches * (rc->outputs[r] + rc->inputs[r]) * lp_haul_weight(static_cast<resource_type>(r));
            q.profit.haul = weight * pw;
        }
        return q;
    }

    q.profit = estimate_prospective_profit(w, reg, tile, type, target, recipe_id, running, nullptr, lp_cover);
    if (type == building_type::extraction_site)
    {
        const std::size_t r = static_cast<std::size_t>(target);
        const float p = market_price_now(m, r);
        const float rate = p > 0.0f ? q.profit.revenue / p : 0.0f;
        q.price_share = price_share_after_supply(reg, cx, m, mid, r, rate, pending_self);
        q.profit.revenue *= q.price_share;
        // BL-1843: the expected bill on the quoted output (the rate the taper leaves).
        if (const float pw = bill_per_weight(w, reg, cx, tile, type, target); pw >= 0.0f)
        {
            float weight = rate * lp_haul_weight(target);
            // PRODUCTION.md § Extraction methods (BL-1867): and its method's inputs.
            std::uint16_t mid_recipe = recipe_id;
            for (const entity_id s : placement_rules::stack_members(w, tile, type, target))
                if (const auto sb = w.buildings.find(s); reg.extraction_method(mid_recipe) == nullptr
                                                         && sb != w.buildings.end())
                    mid_recipe = sb->second.recipe;
            if (const recipe* me = reg.extraction_method(mid_recipe); me != nullptr)
                for (std::size_t i = 0; i < resource_count; ++i)
                    weight += me->inputs[i] * q.profit.method_units * lp_haul_weight(static_cast<resource_type>(i));
            q.profit.haul = weight * pw;
        }
    }
    return q;
}

site_quote quote_site(world& w, const recipe_registry& reg, site_quote_context& cx,
                      entity_id tile, building_type type, resource_type target,
                      std::uint16_t recipe_id, float lp_cover, entity_id self,
                      const building_component* running)
{
    // Can its grid power it (PRODUCTION.md § Power is an input; Ben, 2026-12-15)? The tick's
    // rule: 1 at `t_full`, the fill itself down to `t_idle`, nothing under that. The run scales
    // exactly as the Logistic Point cover scales it: output, inputs and power, not the opex.
    const float power_run = power_run_here(w, reg, cx, tile, type, recipe_id, lp_cover, self, running);
    site_quote q = quote_site_run(w, reg, cx, tile, type, target, recipe_id,
                                  power_run > 0.0f ? lp_cover * power_run : lp_cover, self, running);
    if (!(power_run > 0.0f) && !q.starved && q.profit.has_data)
    {
        q.starved           = true;
        q.short_of          = resource_type::power;
        q.profit.revenue    = 0.0f; // it would stand idle: upkeep and nothing else
        q.profit.input_cost = 0.0f;
        q.profit.power_qty  = 0.0f;
        q.profit.power_cost = 0.0f;
        q.profit.haul       = 0.0f;
        q.price_share       = 0.0f;
    }
    // The maintenance goods (FINANCE.md § Upkeep is credits AND goods): drawn whether or not
    // the plant runs, so a starved quote carries them too. The capital's free source draws none.
    if (q.profit.has_data && !(running != nullptr && capital_free_source(w, self)))
        charge_upkeep_goods(q.profit, w, reg, tile, type);
    return q;
}
