#include "trade.hpp"
#include "nation_tech.hpp" // BL-1966: nation_scalar

#include "embargo.hpp"         // BL-1418: embargo_refuses (ranking and dispatch skip a closed border)
#include "market_clearing.hpp" // market_for_tile, shelf_admits, posted_price
#include "rocket_flights.hpp"  // BL-1923: trade between bodies
#include "lp_bill.hpp"         // lp_trade_haul_mult
#include "supply_system.hpp"   // price_trade_leg, commit_trade_shipment, trade_room

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

namespace {

entity_id building_body_of(const world& w, const building_component& b)
{
    const auto tit = w.tiles.find(b.tile);
    return tit == w.tiles.end() ? null_entity : tit->second.body;
}

bool trade_building_active(const building_component& b)
{
    return is_trade_building(b.type) && b.ticks_remaining <= 0 && !b.decommissioned;
}

} // namespace

float building_trade_points(const recipe_registry& reg, const building_component& b,
                            float contention, bool upkeep_met)
{
    if (!trade_building_active(b) || !upkeep_met)
        return 0.0f;
    const trade_params& tp = reg.trade();
    // BL-1449: a bombed trade building makes its points at its condition (1.0 exactly
    // when whole, so an undamaged world is bit-identical).
    const float cond = (b.condition_permille >= 1000) ? 1.0f
                     : static_cast<float>(std::max(0, b.condition_permille)) / 1000.0f;
    if (b.type == building_type::port)
        return b.condition_permille >= 1000 ? tp.port_points : tp.port_points * cond;
    const float wt_scalar = std::clamp(b.workforce_target / 100.0f, 0.0f, 2.0f);
    float pts = tp.marketplace_points * b.workforce_assigned * contention * wt_scalar;
    if (b.condition_permille < 1000)
        pts *= cond;
    return (std::isfinite(pts) && pts > 0.0f) ? pts : 0.0f;
}

float building_trade_points(const world& w, const recipe_registry& reg, const building_component& b,
                            entity_id nation, float contention, bool upkeep_met)
{
    const float pts = building_trade_points(reg, b, contention, upkeep_met);
    return b.type == building_type::planetary_marketplace
        ? nation_scalar(w, nation, modifier_subject::marketplace_trade_points, effect_target{}, pts) : pts;
}

std::map<entity_id, float> market_trade_points(const world& w, const recipe_registry& reg,
                                               const economy_report* report, entity_id corp)
{
    std::map<entity_id, float> out;
    // A corporation's trade buildings, or a nation's STATE ones (its coastal
    // seat's port, Ben 2026-10-14): the state carries the trade machinery.
    const std::vector<entity_id>* assets = assets_of(w, corp);
    if (assets == nullptr)
        return out;
    for (const entity_id bid : *assets)
    {
        const auto bit = w.buildings.find(bid);
        if (bit == w.buildings.end() || !trade_building_active(bit->second) || bit->second.state_idle)
            continue;
        // BL-1530 (TRADE.md): a blockaded port makes no trade points.
        if (bit->second.type == building_type::port && w.closed_ports.count(bit->second.tile) != 0)
            continue;
        const entity_id mid = market_for_tile(w, bit->second.tile);
        if (mid == null_entity)
            continue; // no market under it: no shelf to trade from
        float contention = 1.0f;
        bool  met        = true;
        if (report != nullptr)
        {
            const entity_id body = building_body_of(w, bit->second);
            const auto cont = report->workforce_contention.find(std::make_pair(corp, body));
            if (cont != report->workforce_contention.end())
                contention = cont->second;
            met = report->upkeep_unmet.count(bid) == 0;
        }
        const float p = building_trade_points(w, reg, bit->second, corp, contention, met);
        if (p > 0.0f)
            out[mid] += p;
    }
    return out;
}

float corp_trade_points(const world& w, const recipe_registry& reg,
                        const economy_report& report, entity_id corp)
{
    float total = 0.0f;
    for (const auto& [mid, p] : market_trade_points(w, reg, &report, corp))
        total += p; // ascending market id: a fixed summation order
    return total;
}

float* trade_reserve_of(world& w, entity_id owner)
{
    // BL-1407: every owner is a nation.
    if (const auto nit = w.nations.find(owner); nit != w.nations.end())
        return &nit->second.trade_reserve;
    return nullptr;
}

float trade_reserve_of(const world& w, entity_id owner)
{
    if (const auto nit = w.nations.find(owner); nit != w.nations.end())
        return nit->second.trade_reserve;
    return 0.0f;
}

float* trade_points_of(world& w, entity_id owner)
{
    if (const auto nit = w.nations.find(owner); nit != w.nations.end())
        return &nit->second.trade_points;
    return nullptr;
}

float trade_points_of(const world& w, entity_id owner)
{
    if (const auto nit = w.nations.find(owner); nit != w.nations.end())
        return nit->second.trade_points;
    return 0.0f;
}

std::vector<entity_id> corp_trade_markets(const world& w, entity_id corp)
{
    std::vector<entity_id> out;
    // BL-1402: any owner — a corporation's trade buildings or a nation's state ones.
    const std::vector<entity_id>* assets = assets_of(w, corp);
    if (assets == nullptr)
        return out;
    for (const entity_id bid : *assets)
    {
        const auto bit = w.buildings.find(bid);
        if (bit == w.buildings.end() || !trade_building_active(bit->second))
            continue;
        if (const entity_id mid = market_for_tile(w, bit->second.tile); mid != null_entity)
            out.push_back(mid);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

bool trade_crosses_bodies(const world& w, entity_id from_market, entity_id to_market)
{
    const auto a = w.markets.find(from_market), b = w.markets.find(to_market);
    return a != w.markets.end() && b != w.markets.end() && a->second.body != b->second.body;
}

bool trade_is_valid(const world& w, const recipe_registry& reg, const standing_trade& t)
{
    const std::size_t r = static_cast<std::size_t>(t.resource);
    if (r >= resource_count)
        return false;
    // BL-1402: the owner is a corporation or a nation (NATIONS.md § What a nation owns).
    if (assets_of(w, t.owner) == nullptr)
        return false;
    if (t.from_market == t.to_market)
        return false;
    if (w.markets.find(t.from_market) == w.markets.end() || w.markets.find(t.to_market) == w.markets.end())
        return false;
    // BL-1923 (TRADE.md § Trade between bodies: rockets): trade points move goods within one
    // body; between bodies the player sets a rocket order.
    if (trade_crosses_bodies(w, t.from_market, t.to_market))
        return false;
    if (reg.grid_goods().grid(r) || !(reg.trade().capacity[r] > 0.0f))
        return false;
    if (!(std::isfinite(t.points) && t.points > 0.0f))
        return false;
    // Ben, 2026-10-10 (NR-1018): a manual trade obeys auto's reach — it leaves
    // from a market where the owner holds a trade building.
    const std::vector<entity_id> src = corp_trade_markets(w, t.owner);
    return std::binary_search(src.begin(), src.end(), t.from_market);
}

lp_route_cache& trade_lp_routes(world& w, const recipe_registry& reg, trade_haul_memo& memo)
{
    if (memo.lp_routes == nullptr)
        memo.lp_routes = lp_tick_routes(w, &reg);
    return *memo.lp_routes;
}

float trade_haul_per_unit(world& w, const recipe_registry& reg, const logistics_nodes& nodes,
                          trade_haul_memo& memo, entity_id corp, entity_id a, entity_id b,
                          std::size_t ri)
{
    const market_component& ma = w.markets.at(a);
    const market_component& mb = w.markets.at(b);
    // BL-1843: a same-body haul is the Logistic Point bill - per unit of haul weight on the
    // centre-to-centre route (memoised), times this good's weight. The convoy route says
    // only whether the pair can be run. A trader at war has its enemies' hubs refused; at
    // peace no hub is refused.
    const float hw = lp_haul_weight(static_cast<resource_type>(ri));
    bool by_rail = false;
    const auto pair_rate = [&](entity_id owner) {
        if (!market_pair_routes(w, reg, nodes, a, b, owner, by_rail))
            return std::nanf("");
        const lp_haul_quote q = lp_quote_trade(w, trade_lp_routes(w, reg, memo), owner, a, b);
        return q.reachable && std::isfinite(q.per_weight) && q.per_weight >= 0.0f ? q.per_weight * lp_trade_haul_mult
                                                                                 : std::nanf("");
    };
    if (ma.body != mb.body)
        return std::nanf(""); // BL-1923: rockets carry that
    // BL-1505: a trader at war is not priced on the neutral road it cannot fly.
    if (const entity_id party = lane_party(w, corp); party != null_entity)
    {
        const auto key = std::make_tuple(party, a, b);
        auto it = memo.at_war.find(key);
        if (it == memo.at_war.end())
            it = memo.at_war.emplace(key, pair_rate(party)).first;
        return it->second * hw;
    }
    const auto key = std::make_pair(a, b);
    auto it = memo.intra.find(key);
    if (it == memo.intra.end())
    {
        // One rate for every trader at peace, kept on the tick's shared route cache.
        lp_route_cache& c = trade_lp_routes(w, reg, memo);
        const auto known = c.trade_pairs.find(key);
        const float rate = known != c.trade_pairs.end() ? known->second : pair_rate(null_entity);
        if (known == c.trade_pairs.end() && !by_rail)
            c.trade_pairs.emplace(key, rate);
        it = memo.intra.emplace(key, rate).first;
    }
    return it->second * hw;
}

void rank_trade_routes(world& w, const recipe_registry& reg, const logistics_nodes& nodes,
                       trade_haul_memo& memo, entity_id corp,
                       const std::vector<entity_id>& sources, std::vector<trade_route_offer>& out,
                       std::vector<std::tuple<entity_id, entity_id, std::size_t>>* no_route_at_war)
{
    out.clear();
    const trade_params& tp = reg.trade();
    const float res_mult = reg.price_band().reservation_mult;
    const float margin   = reg.dispatch_margin();
    // Ben, 2026-10-10 (NR-1018): reach runs from market centre to market
    // centre — every market a leg reaches from the source's centre is a
    // destination (the leg prices and gates it: overland or by Ports), on the
    // source's own body (BL-1923: rockets carry the rest). Ascending id.
    std::vector<entity_id> dests;
    dests.reserve(w.markets.size());
    for (const auto& [mid, mc] : w.markets)
    {
        (void)mc;
        dests.push_back(mid);
    }
    std::sort(dests.begin(), dests.end());
    for (const entity_id a : sources)
    {
        const market_component& ma = w.markets.at(a);
        for (std::size_t ri = 0; ri < resource_count; ++ri)
        {
            if (!(tp.capacity[ri] > 0.0f) || reg.grid_goods().grid(ri))
                continue;
            if (!(ma.inventory[ri] > 0.0f) || !shelf_admits(ma, ri, res_mult, /*off_buys=*/true))
                continue;
            const float price_a = posted_price(ma, ri);
            if (!(price_a > 0.0f))
                continue;
            for (const entity_id b : dests)
            {
                if (b == a || w.markets.at(b).body != ma.body)
                    continue;
                // BL-1418: a market whose nation embargoes this trader is no
                // destination at all — auto trade and the scorer's pins skip it.
                if (embargo_refuses(w, corp, b))
                    continue;
                const float price_b = dispatch_market_price(w.markets.at(b), ri);
                // A gross price that cannot clear the margin cannot clear it net.
                if (!(price_b - price_a > margin * price_a))
                    continue;
                const float haul = trade_haul_per_unit(w, reg, nodes, memo, corp, a, b, ri);
                if (!std::isfinite(haul))
                {
                    // BL-1505: a route a price would have sent, with no way there. The pass
                    // asks whether the front is why; an auto route never reaches its door.
                    if (no_route_at_war != nullptr && lane_party(w, corp) != null_entity)
                        no_route_at_war->emplace_back(a, b, ri);
                    continue;
                }
                const float m = price_b - price_a - haul;
                if (!(m > margin * price_a))
                    continue;
                out.push_back({m * tp.capacity[ri], a, b, ri, price_a + haul, m});
            }
        }
    }
    std::sort(out.begin(), out.end(), [](const trade_route_offer& x, const trade_route_offer& y) {
        if (x.score != y.score) return x.score > y.score;
        if (x.a != y.a)         return x.a < y.a;
        if (x.b != y.b)         return x.b < y.b;
        return x.r < y.r;
    });
}

trade_tick run_trades(world& w, const recipe_registry& reg, economy_report& report)
{
    trade_tick out;
    const trade_params& tp = reg.trade();

    // BL-1402 (NATIONS.md § What a nation owns): ONE owner list, every
    // corporation and every nation holding state industry, ascending id
    // (`economic_owner_ids`) — it replaced corporations-then-state-traders. The
    // shipping order below was already ascending id (`points` is an ordered
    // map), so the merge moves only the order `points_made` sums in.
    const std::vector<entity_id> owner_ids = economic_owner_ids(w);

    // Every owner's points this tick are stored whether or not it trades,
    // so a building lost or an upkeep unmet reads as zero, not as last tick's.
    // Ben, 2026-10-10 (NR-1018): each trade building makes its points for the
    // MARKET it stands in, and they are spent on trades leaving that market.
    std::map<entity_id, std::map<entity_id, float>> points; // owner -> market -> points
    for (const entity_id corp : owner_ids)
    {
        std::map<entity_id, float> pm = market_trade_points(w, reg, &report, corp);
        float p = 0.0f;
        for (const auto& [mid, v] : pm)
            p += v;
        if (float* tp_out = trade_points_of(w, corp); tp_out != nullptr)
            *tp_out = p;
        if (p > 0.0f)
        {
            points[corp] = std::move(pm);
            out.points_made += p;
            ++out.corps_trading;
        }
    }

    // BL-1222 (trade-flow lens): the PLAYER's shipments this pass. WRITE-ONLY.
    trade_flow_pass tf;
    // BL-1882: ONE WINDOW PER SEAT. World state every client holds alike, so it cannot
    // be the viewing client's: the first seat's pass is `tf` (its window the old
    // `player_trade_flow`), each seat past the first's is its own, read through
    // `seat_trade_flow`. `flow_of` names the pass a shipment by @p corp records into,
    // or null for an unseated trader.
    tf.corp = w.player_entity;
    std::map<entity_id, trade_flow_pass> extra_tf;
    for (const entity_id s : w.extra_seats)
        extra_tf[s].corp = s;
    const auto flow_of = [&](entity_id corp) -> trade_flow_pass* {
        if (corp == w.player_entity)
            return &tf;
        const auto it = extra_tf.find(corp);
        return it == extra_tf.end() ? nullptr : &it->second;
    };

    // Purchases each trader has committed this pass (billed at the clear):
    // the solvency gate weighs its balance less these (cold review).
    std::map<entity_id, float> committed;

    if (!points.empty())
    {
        const logistics_nodes nodes = collect_logistics_nodes(w);

        // Same-body haul per unit, memoised per (source, destination) market for
        // the pass (`trade_haul_memo`).
        trade_haul_memo haul_memo;

        // Ship up to `units` of good `ri` from `a` to `b` for `corp`. Returns
        // the units actually sent.
        auto ship = [&](entity_id corp, entity_id a, entity_id b, std::size_t ri, float units,
                        bool is_auto) -> float {
            if (!(units > 0.0f) || !std::isfinite(units))
                return 0.0f;
            // BL-1418 (RELATIONS.md § 3): the destination's nation embargoes this
            // trader, so nothing is bought. The player's refusal is named for the
            // Trade-flow lens (a better class this pass, e.g. sent, is kept).
            if (embargo_refuses(w, corp, b))
            {
                if (trade_flow_pass* f = flow_of(corp))
                    f->best.emplace(std::make_pair(b, static_cast<std::uint16_t>(ri)),
                                    trade_refusal::embargoed);
                ++out.refused_embargo;
                return 0.0f;
            }
            const convoy_leg leg = price_trade_leg(w, reg, nodes, corp, a, b, ri, units, &trade_lp_routes(w, reg, haul_memo));
            if (!leg.viable)
            {
                // BL-1505 (SUPPLY.md): refused with a surfaced reason. The player's is named
                // for the Trade-flow lens, as the embargo's is above.
                if (front_closes_lane(w, reg, nodes, corp, a, b))
                {
                    if (trade_flow_pass* f = flow_of(corp))
                        f->best.emplace(std::make_pair(b, static_cast<std::uint16_t>(ri)),
                                        trade_refusal::front_closed);
                    ++out.refused_front;
                }
                return 0.0f;
            }
            bool  refused_lp = false;
            float sent       = 0.0f;
            if (!commit_trade_shipment(w, reg, report, corp, a, b, ri, units, leg,
                                       &refused_lp, &sent, &committed[corp]))
            {
                if (refused_lp)
                    ++out.refused_no_lp;
                return 0.0f;
            }
            if (is_auto)
                ++out.auto_shipments;
            else
                ++out.manual_shipments;
            out.units_shipped += sent;
            // BL-1320 (TRADE.md § The trade value record): Traded out — the
            // units bought here x the source's POSTED price, the price
            // commit_trade_shipment bills the purchase at (`posted_price`;
            // `price` is rewritten only at the end of clear_markets, so it is
            // the same figure here as inside the commit). Every corporation's
            // trades count. Write-only: nothing in the sim reads it.
            {
                market_component& src_m = w.markets.at(a);
                const float v = sent * posted_price(src_m, ri);
                if (std::isfinite(v) && v > 0.0f)
                    src_m.traded_out_accum += v;
            }
            if (trade_flow_pass* f = flow_of(corp))
            {
                f->shipments.push_back({a, b, static_cast<std::uint16_t>(ri), sent,
                                        dispatch_market_price(w.markets.at(b), ri),
                                        leg.mode, leg.origin_tile,
                                        leg.port_a, leg.port_b, leg.station_a, leg.station_b});
                f->best[std::make_pair(b, static_cast<std::uint16_t>(ri))] = trade_refusal::sent;
            }
            return sent;
        };

        std::vector<trade_route_offer> cands;

        for (auto& [corp, mpts] : points)
        {
            float made = 0.0f;
            for (const auto& [mid, v] : mpts)
                made += v;
            // ONE reserve per owner (Ben, 2026-10-10): the points held back
            // from auto for its manual trades, clamped to what it makes.
            // BL-1402: a nation's reserve too (`trade_reserve_of`); 0 until a
            // nation sets one, so a state port runs auto alone as it did.
            float reserve_left = std::clamp(trade_reserve_of(std::as_const(w), corp), 0.0f, made);

            // --- MANUAL: the owner's trades, in placement order, spend the
            // reserve out of the points of the market each one leaves.
            for (std::size_t i = 0; i < w.trades.size() && reserve_left > 0.0f; ++i)
            {
                const standing_trade t = w.trades[i]; // a copy: shipping appends convoys, not trades
                if (t.owner != corp || !trade_is_valid(w, reg, t))
                    continue;
                const auto mit = mpts.find(t.from_market);
                if (mit == mpts.end() || !(mit->second > 0.0f))
                    continue; // its source made no points this tick
                const std::size_t ri = static_cast<std::size_t>(t.resource);
                const float pts  = std::min({t.points, reserve_left, mit->second});
                const float sent = ship(corp, t.from_market, t.to_market, ri, pts * tp.capacity[ri],
                                        /*is_auto=*/false);
                const float used = std::min(pts, sent / tp.capacity[ri]);
                reserve_left -= used;
                mit->second  -= used;
                out.points_spent += used;
            }

            // --- AUTO: what is left at each market, less the reserve manual
            // trades did not spend — held back from every market in proportion
            // to what it has left (ascending id), so a reserve stays reserved.
            float left_total = 0.0f;
            for (const auto& [mid, v] : mpts)
                left_total += std::max(0.0f, v);
            if (!(left_total > reserve_left))
                continue;
            const float keep = (left_total > 0.0f) ? (1.0f - reserve_left / left_total) : 0.0f;
            std::vector<entity_id> sources;
            for (auto& [mid, v] : mpts)
            {
                v = std::max(0.0f, v) * keep;
                if (v > 1e-6f)
                    sources.push_back(mid);
            }
            if (sources.empty())
                continue;
            std::vector<std::tuple<entity_id, entity_id, std::size_t>> no_route;
            rank_trade_routes(w, reg, nodes, haul_memo, corp, sources, cands, &no_route);
            // BL-1505 (SUPPLY.md): the auto route the front closed, surfaced as the door's
            // refusal is. Ranked, so in a fixed order; one test per market pair this pass.
            std::map<std::pair<entity_id, entity_id>, bool> closed_pair;
            for (const auto& [a, b, ri] : no_route)
            {
                const auto key = std::make_pair(a, b);
                auto cit = closed_pair.find(key);
                if (cit == closed_pair.end())
                    cit = closed_pair.emplace(key, front_closes_lane(w, reg, nodes, corp, a, b)).first;
                if (!cit->second)
                    continue;
                if (trade_flow_pass* f = flow_of(corp))
                    f->best.emplace(std::make_pair(b, static_cast<std::uint16_t>(ri)), trade_refusal::front_closed);
                ++out.refused_front;
            }
            for (const trade_route_offer& c : cands)
            {
                float& auto_pts = mpts.at(c.a);
                if (!(auto_pts > 1e-6f))
                    continue;
                const float cap   = tp.capacity[c.r];
                const float shelf = std::max(0.0f, w.markets.at(c.a).inventory[c.r]);
                const float room  = trade_room(w, reg, c.b, c.r, c.landed);
                const float units = std::min({shelf, room, auto_pts * cap});
                if (!(units > 1e-4f))
                    continue;
                const float sent = ship(corp, c.a, c.b, c.r, units, /*is_auto=*/true);
                const float used = std::min(auto_pts, sent / cap);
                auto_pts        -= used;
                out.points_spent += used;
            }
        }
    }

    // BL-1923 (TRADE.md § Trade between bodies: rockets): the month's launches, after every
    // same-body trade has taken its goods and credits. Its goods board at the far price of
    // the day, as any shipment is recorded.
    {
        std::vector<rocket_trip_quote> flown;
        out.rocket_launches = run_rocket_launches(w, reg, report, committed, &flown);
        for (const rocket_trip_quote& q : flown)
            // The record is the ground lens's: a load for an orbital market is none of its flows.
            if (trade_flow_pass* f = w.markets.count(q.to_market) != 0 ? flow_of(q.nation) : nullptr)
                for (const rocket_cargo& g : q.load.goods)
                {
                    const std::size_t ri = static_cast<std::size_t>(g.resource);
                    f->shipments.push_back({q.from_market, q.to_market, static_cast<std::uint16_t>(ri), g.qty,
                                            dispatch_market_price(w.markets.at(q.to_market), ri), convoy_mode::space,
                                            null_entity, null_entity, null_entity, null_entity, null_entity});
                    f->best[std::make_pair(q.to_market, static_cast<std::uint16_t>(ri))] = trade_refusal::sent;
                }
    }

    // What each market's anchor still admits once the pass is done — the
    // Logistic Points a further shipment leaving there could have used (BL-1361:
    // its nation's pots after the march, production and this pass). Each market
    // writes only its own field, so the (unordered) walk's order is immaterial.
    for (auto& [mid, mc] : w.markets)
        mc.trade_lp_spare = market_lp_left(report.logistic_points, mid);

    // BL-1222: roll the player's record into the lens's trailing window.
    w.player_trade_flow.push_back(std::move(tf));
    while (w.player_trade_flow.size() > world::trade_flow_window)
        w.player_trade_flow.erase(w.player_trade_flow.begin());
    // BL-1882: each seat past the first rolls its own window (seat order is the
    // map's, ascending id; each writes only its own).
    for (auto& [seat, pass] : extra_tf)
    {
        std::vector<trade_flow_pass>& win = w.seat_views[seat].trade_flow;
        win.push_back(std::move(pass));
        while (win.size() > world::trade_flow_window)
            win.erase(win.begin());
    }

    // BL-1843 fix round: the tick's shared route cache closes with the trade pass; until the
    // next funding gate, every caller prices on a cache of its own (lp_bill.hpp).
    lp_tick_routes_close(w);
    return out;
}
