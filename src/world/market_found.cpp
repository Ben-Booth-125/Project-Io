// BL-1841 (markets found and close) — see market_found.hpp and MARKETS.md
// § Markets are founded and closed.

#include "market_found.hpp"
#include "recipe_registry.hpp" // convert_retired_converters

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <limits>

bool price_market_like_carve(const world& w, market_component& mc)
{
    const market_carve_pricing& cp = w.carve_pricing;
    if (cp.body == null_entity || mc.body != cp.body)
        return false;
    const auto bit = w.bodies.find(cp.body);
    if (bit == w.bodies.end())
        return false;
    const int gw = bit->second.grid_width, gh = bit->second.grid_height;

    mc.base_price = cp.base_price;
    mc.price      = mc.base_price; // start at the canonical base, as the carve does

    const auto cit = w.tiles.find(mc.centre_tile);
    const bool anchored = cit != w.tiles.end();
    for (const uint8_t g : cp.endemics)
    {
        const std::size_t ri = g;
        if (ri >= resource_count)
            continue;
        // Where it grows now. The walk is unordered, and the only consumer takes a
        // minimum over the set, which no order can reach (the carve's own reason).
        std::vector<std::pair<int, int>> sources;
        for (const auto& [tid, tc] : w.tiles)
            if (tc.body == cp.body && tc.resource_deposit[ri] > 0.0f)
                sources.emplace_back(tc.grid_x, tc.grid_y);
        if (sources.empty())
            continue; // the body carries none of it: nothing to price, as at the carve
        mc.base_price[ri] = carve_endemic_base_price(
            cp.endemic_source_price, cp.endemic_distance_gain, gw, gh, sources, anchored,
            anchored ? cit->second.grid_x : 0, anchored ? cit->second.grid_y : 0);
        mc.price[ri] = mc.base_price[ri];
    }
    return true;
}

void unprice_retired_goods(world& w)
{
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        if (!is_retired_good(r))
            continue;
        w.carve_pricing.base_price[r] = 0.0f;
        for (auto& [mid, mc] : w.markets)
        {
            (void)mid;
            mc.base_price[r] = 0.0f;
            mc.price[r]      = 0.0f;
        }
    }
}

int convert_retired_converters(world& w, const recipe_registry& reg)
{
    const std::uint16_t from = reg.recipe_id("steel_bessemer"), to = reg.recipe_id("steel");
    if (from == no_recipe || to == no_recipe)
        return 0;
    int n = 0;
    for (auto& [bid, b] : w.buildings) // each row alone: the walk order cannot matter
        if (b.type == building_type::processing_facility && b.recipe == from)
        {
            b.recipe = to;
            ++n;
        }
    for (world::queued_build& q : w.build_queue)
        if (q.type == building_type::processing_facility && q.recipe == from)
        {
            q.recipe = to;
            ++n;
        }
    return n;
}

void reprice_old_rockets(world& w)
{
    constexpr std::size_t r = static_cast<std::size_t>(resource_type::rockets);
    constexpr float k_old_base = 738.2072f, k_cut = 0.25f;
    if (!(w.carve_pricing.base_price[r] > 0.5f * k_old_base))
        return;
    w.carve_pricing.base_price[r] *= k_cut;
    for (auto& [mid, mc] : w.markets)
    {
        (void)mid;
        mc.base_price[r] *= k_cut;
        mc.price[r]      *= k_cut;
    }
}

void adopt_authored_prices(world& w, const std::array<float, resource_count>& authored)
{
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        const float was = w.carve_pricing.base_price[r], now = authored[r];
        if (is_retired_good(r) || !(was > 0.0f) || !(now > 0.0f) || was == now)
            continue;
        const float k = now / was;
        w.carve_pricing.base_price[r] = now;
        for (auto& [mid, mc] : w.markets)
        {
            (void)mid;
            mc.base_price[r] *= k;
            mc.price[r]      *= k;
        }
    }
}

bool is_major_capital_market(const world& w, entity_id market)
{
    const auto mit = w.markets.find(market);
    if (mit == w.markets.end() || mit->second.centre_tile == null_entity)
        return false;
    // An OR over the nations: no walk order can reach it.
    for (const auto& [nid, nc] : w.nations)
    {
        (void)nid;
        if (nc.is_major && !nc.ended && nc.capital_tile != null_entity
            && nc.capital_tile == mit->second.centre_tile)
            return true;
    }
    return false;
}

void invalidate_market_indexes(world& w)
{
    // The per-body indexes restamp on the count and the entity cursor; reset them
    // outright anyway so no read can see a market set that has just changed.
    w.body_market_index.clear();
    w.body_folded_index.clear();
    w.body_market_sig.clear();
    w.body_route_index.clear();
    w.body_market_index_count = std::numeric_limits<std::size_t>::max();
}

entity_id open_market_at(world& w, entity_id tile, float premium)
{
    const auto tit = w.tiles.find(tile);
    if (tit == w.tiles.end())
        return null_entity;
    market_component mc;
    mc.body        = tit->second.body;
    mc.centre_tile = tile;
    if (!price_market_like_carve(w, mc))
        return null_entity;
    if (premium != 1.0f)
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            mc.base_price[r] *= premium;
            mc.price[r]       = mc.base_price[r];
        }

    // A fold's record centred on this very tile would tie the new centre on every
    // tile (same centre, same cost, same pull) and win each tie by its absorber's
    // lower id. The new centre replaces it: drop the record, so the ground it
    // routed is contested by the new market on equal terms with every other.
    for (auto it = w.folded_markets.begin(); it != w.folded_markets.end();)
        it = (it->second.centre_tile == tile) ? w.folded_markets.erase(it) : std::next(it);

    const entity_id mid = w.create_entity();
    w.markets[mid] = mc;
    invalidate_market_indexes(w);
    return mid;
}

major_capital_markets_report ensure_major_capital_markets(world& w)
{
    major_capital_markets_report r;
    std::vector<entity_id> majors;
    for (const auto& [nid, nc] : w.nations)
        if (nc.is_major && !nc.ended && w.tiles.count(nc.capital_tile) != 0)
            majors.push_back(nid);
    std::sort(majors.begin(), majors.end());
    for (const entity_id nid : majors)
    {
        ++r.majors;
        const entity_id cap = w.nations.at(nid).capital_tile;
        bool held = false;
        for (const auto& [mid, mc] : w.markets) // an OR: order-free
        {
            (void)mid;
            if (mc.centre_tile == cap) { held = true; break; }
        }
        if (held)
        {
            ++r.already_held;
            continue;
        }
        const entity_id mid = open_market_at(w, cap, k_capital_market_price_premium);
        if (mid == null_entity)
        {
            ++r.unpriced;
            continue;
        }
        ++r.opened;
        r.opened_ids.push_back(mid);
    }
    return r;
}

void print_major_capital_markets(const major_capital_markets_report& r)
{
    std::printf("[capital markets] %d major(s): %d capital(s) already held a market, %d opened%s\n",
                r.majors, r.already_held, r.opened,
                r.unpriced > 0 ? " (SOME UNPRICED: no carve pricing recorded)" : "");
    std::fflush(stdout);
}

std::array<float, resource_count> found_market_goods()
{
    // EXPENSIVE IN MATERIALS, AND NOTHING CLEVERER (Ben, 2026-10-16; MARKETS.md
    // § Markets are founded and closed: "the cost is the whole constraint"). In
    // band, chosen here: a market centre is a market hall, warehouses and the
    // roads into them, so the basket is the building materials a Planetary
    // Marketplace is costed in (timber and stone, obtainable in every band) with
    // steel for the warehouses. Sized so the goods alone, at the authored base
    // prices (steel 5.37, timber 0.50, stone 0.33), come to ~300 credits - about
    // a Marketplace's whole credit price (289.67) - and so that every unit is
    // bought off the founder's own shelves: a founding draws the stock down where
    // it is founded, which is the visible cost the ruling asks for. No credit fee
    // on top: the money leaves through the purchase.
    std::array<float, resource_count> g{};
    g[static_cast<std::size_t>(resource_type::steel)]  = 40.0f;
    g[static_cast<std::size_t>(resource_type::timber)] = 80.0f;
    g[static_cast<std::size_t>(resource_type::stone)]  = 120.0f;
    return g;
}

corp_command_result found_market_check(const world& w, entity_id nation, entity_id centre)
{
    const auto pit = w.population_centres.find(centre);
    const auto tit = w.population_centre_tile.find(centre);
    if (pit == w.population_centres.end() || tit == w.population_centre_tile.end())
        return corp_command_result::rejected_invalid;
    const entity_id tile = tit->second;
    const auto tc = w.tiles.find(tile);
    if (tc == w.tiles.end())
        return corp_command_result::rejected_invalid;
    // The carve's body: a market off it would have no carve to be priced like
    // (every other body's markets emerge, MARKETS.md § Spontaneous market emergence).
    if (w.carve_pricing.body != null_entity && tc->second.body != w.carve_pricing.body)
        return corp_command_result::rejected_placement;
    if (pit->second.scale < 2)
        return corp_command_result::rejected_placement; // a Town or larger (scale 2+)
    // ITS OWN GROUND IS ITS RIGHTFUL GROUND (Ben, 2026-12-07, NR-1356): an occupier
    // founds nothing on ground it only holds for the war.
    if (w.tile_legal_owner(tile) != nation)
        return corp_command_result::rejected_placement; // on its own ground
    for (const auto& [mid, mc] : w.markets) // an OR: order-free
    {
        (void)mid;
        if (mc.centre_tile == tile)
            return corp_command_result::rejected_state; // a standing market is centred here
    }
    if (w.carve_pricing.body == null_entity)
        return corp_command_result::rejected_state; // nothing to price it like
    return corp_command_result::applied;
}

corp_command_result close_market_check(const world& w, entity_id nation, entity_id market)
{
    const auto mit = w.markets.find(market);
    if (mit == w.markets.end())
        return corp_command_result::rejected_invalid;
    // ONLY ITS OWN MARKETS, BY RIGHTFUL OWNERSHIP (Ben, 2026-12-07, NR-1356): an
    // occupier cannot close a market on ground it only holds for the war.
    if (w.tile_legal_owner(mit->second.centre_tile) != nation)
        return corp_command_result::rejected_not_owner; // only its own markets
    if (is_major_capital_market(w, market))
        return corp_command_result::rejected_state; // a major's capital market never closes
    bool other = false;
    for (const auto& [mid, mc] : w.markets) // an OR: order-free
        if (mid != market && mc.body == mit->second.body) { other = true; break; }
    if (!other)
        return corp_command_result::rejected_state; // the body's tiles would route nowhere
    // A rocket in flight names its pads, and lands on the market they stand in that day
    // (rocket_flights.hpp), so it keeps no market open. Cargo already down does.
    for (const convoy_component& c : w.convoys)
        if (c.mode == convoy_mode::space && (c.source_market == market || c.dest_market == market))
            return corp_command_result::rejected_state;
    return corp_command_result::applied;
}

market_close_tally close_market(world& w, entity_id market)
{
    market_close_tally t;
    const auto mit = w.markets.find(market);
    if (mit == w.markets.end())
        return t;

    // THE SHELF STOCK IS LOST (Ben, 2026-12-06, NR-1323): not moved to a neighbour.
    for (std::size_t r = 0; r < resource_count; ++r)
        t.stock_lost += static_cast<double>(mit->second.inventory[r]);

    // EVERY TRADE SET TO OR FROM IT IS CANCELLED. Manual trades are erased by id,
    // in place, so every surviving trade keeps its handle and its spending order.
    // Auto trade is not stored: it ranks the standing markets afresh each tick, so
    // a market that is gone is never ranked again.
    const std::size_t trades_before = w.trades.size();
    w.trades.erase(std::remove_if(w.trades.begin(), w.trades.end(),
                                  [&](const standing_trade& x) {
                                      return x.from_market == market || x.to_market == market;
                                  }),
                   w.trades.end());
    t.trades_cancelled = static_cast<int>(trades_before - w.trades.size());

    // Cargo in flight TO it has no shelf to land on, and is lost with the shelf
    // (the arrival skips a destination that is gone; dropping it now says so on
    // the day). Cargo already sent FROM it was bought and hauled, and lands where
    // it was bound. Space convoys never reach here (`close_market_check`).
    const std::size_t convoys_before = w.convoys.size();
    w.convoys.erase(std::remove_if(w.convoys.begin(), w.convoys.end(),
                                   [&](const convoy_component& c) { return c.dest_market == market; }),
                    w.convoys.end());
    t.convoys_lost = static_cast<int>(convoys_before - w.convoys.size());

    // NO ROUTING RECORD, AND NONE LEFT POINTING AT IT. A record whose absorber is
    // this market would name a dead id; re-pointing it at some neighbour would
    // hand that neighbour ground it never won. Dropping it puts the whole of the
    // closed catchment — its own centre's and every centre it had absorbed — back
    // on the ordinary attraction, which is the ruling: "its tiles join the nearest
    // remaining markets".
    for (auto it = w.folded_markets.begin(); it != w.folded_markets.end();)
    {
        if (it->second.into == market)
        {
            it = w.folded_markets.erase(it);
            ++t.records_dropped;
        }
        else
            ++it;
    }

    w.markets.erase(mit);
    invalidate_market_indexes(w);
    return t;
}
