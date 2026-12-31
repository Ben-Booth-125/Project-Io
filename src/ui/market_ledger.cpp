#include "market_ledger.hpp"
#include "detail_level.hpp"
#include "rocket_panel.hpp" // BL-1925: the Rockets tab
#include "core/viewer.hpp" // BL-1899: the viewing nation (app-side)
#include "ui_scale.hpp" // BL-1495: px

#include "foldout_column.hpp" // shell fold-out column host (BL-122)
#include "format.hpp"         // fmt::abbreviate — the Revenue column's width budget
#include "icons.hpp"
#include "nav_pane.hpp"           // close_all_panels - the good-row door (BL-1852)
#include "plot_history.hpp"
#include "world/orbital_market.hpp" // trade_market_at
#include "presentation.hpp"
#include "chrome_type.hpp"    // BL-1781: section titles, table headers, figure cells (STYLE.md § 4)
#include "text_fit.hpp"

#include "world/market_clearing.hpp" // market_for_tile — the nation list, market names
#include "world/market_found.hpp"   // BL-1841: close_market_check, is_major_capital_market
#include "world/corp_command.hpp"   // max_trade_points — the form's and reserve's range
#include "world/supply_system.hpp"  // collect_logistics_nodes — the node set the ranking prices against
#include "world/trade.hpp"          // rank_trade_routes — read 3 is the trade pass's own ranking

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>  // std::snprintf
#include <cstdint>
#include <cstring> // std::strcmp — the Good column's order
#include <map>
#include <set>
#include <string>
#include <tuple>   // the automatic-trades route key
#include <vector>

namespace ui {

namespace {

/// Body display name, or a synthetic fallback.
std::string body_label(const world& w, entity_id body)
{
    const auto it = w.bodies.find(body);
    if (it != w.bodies.end())
        return it->second.name;
    return "Body #" + std::to_string(body);
}

/// Markets on a given body, sorted by ascending entity id (deterministic).
std::vector<entity_id> markets_on_body(const world& w, entity_id body)
{
    std::vector<entity_id> result;
    for (const auto& [mid, mc] : w.markets)
        if (mc.body == body)
            result.push_back(mid);
    std::sort(result.begin(), result.end());
    // The body's orbital market lists last, under the body's own id (orbital_market.hpp).
    if (w.orbital_markets.count(body) != 0)
        result.push_back(body);
    return result;
}

/// Is @p mid an orbital market (a body's id) rather than a ground one?
bool is_orbital_market(const world& w, entity_id mid)
{
    return w.markets.count(mid) == 0 && w.orbital_markets.count(mid) != 0;
}

} // namespace

// --- Market names (BL-1315) ----------------------------------------------------
// MARKETS.md § Market centres and seeding: a market is named for the population
// centre standing on its OWN centre tile (Ben, 2026-12-08: a founded or capital market
// is marked where it stands, and a neighbour's founding or closing never moves it);
// else for the LARGEST centre whose tile clears to it (`market_for_tile`) that no
// market names by its own tile, by scale, then headcount, then lowest id; a market
// with no named centre in its catchment reads
// "<body> market N", N by ascending market id among that body's unnamed markets,
// and never the bare body name.
//
// THE OLD RULE MATCHED THE WRONG TILE. It looked for a centre standing ON
// `market_component::centre_tile`, but generation sets that tile to
// `trade_flow_proxy_site(...)` (the richest site near the seeding centre) or a
// capital shell's `anchor_tile` (nearest land to the polity's region anchor),
// which is rarely a centre's own tile. The lookup missed and fell back to the
// body's name: on seed 0, 12 of Huhaidar's 26 markets read "Huhaidar".
//
// The scan is every centre once (`market_for_tile` is the catchment raster, O(1)
// a call), cached against the econ tick and the market and centre counts — a
// centre's scale and headcount move only on an econ tick, and a market emerging
// or a centre founded changes a count.
namespace {

struct market_name_cache
{
    const world* w           = nullptr;
    int          econ_tick   = -1;
    std::size_t  n_markets   = 0;
    std::size_t  n_centres   = 0;
    std::size_t  n_names     = 0;
    std::vector<std::pair<entity_id, entity_id>> market_to_centre; ///< sorted by market
    std::vector<std::pair<entity_id, std::string>> fallback;      ///< sorted by market
};

const market_name_cache& market_names(const world& w)
{
    static market_name_cache c;
    if (c.w == &w && c.econ_tick == w.current_econ_tick && c.n_markets == w.markets.size()
        && c.n_centres == w.population_centres.size() && c.n_names == w.population_centre_name.size())
        return c;
    c.w         = &w;
    c.econ_tick = w.current_econ_tick;
    c.n_markets = w.markets.size();
    c.n_centres = w.population_centres.size();
    c.n_names   = w.population_centre_name.size();
    c.market_to_centre.clear();
    c.fallback.clear();

    // FIRST each market's own centre tile: the named centre standing on it. Read in a
    // sorted map (tile -> lowest centre id), so the walk order never decides.
    std::map<entity_id, entity_id> named_on_tile;
    for (const auto& [cid, tile] : w.population_centre_tile)
    {
        const auto nit = w.population_centre_name.find(cid);
        if (nit == w.population_centre_name.end() || nit->second.empty())
            continue;
        if (w.population_centres.find(cid) == w.population_centres.end())
            continue;
        const auto [it, fresh] = named_on_tile.emplace(tile, cid);
        if (!fresh && cid < it->second)
            it->second = cid;
    }
    std::map<entity_id, entity_id> own; // market -> the centre on its centre tile
    std::set<entity_id> own_centres;
    for (const auto& [mid, mc] : w.markets)
        if (mc.centre_tile != null_entity)
            if (const auto it = named_on_tile.find(mc.centre_tile); it != named_on_tile.end())
            {
                own.emplace(mid, it->second);
                own_centres.insert(it->second);
            }

    // THEN, for a market with none on its tile, the best centre in its catchment that
    // no market names by its own tile. The comparison is a total order, so the result
    // does not depend on the unordered store's walk order.
    struct best { entity_id centre; int scale; int pop; };
    std::vector<std::pair<entity_id, best>> picks;
    const auto beats = [](const population_centre_component& pc, entity_id id, const best& b) {
        if (pc.scale != b.scale)      return pc.scale > b.scale;
        if (pc.population != b.pop)   return pc.population > b.pop;
        return id < b.centre;
    };
    for (const auto& [cid, pc] : w.population_centres)
    {
        const auto nit = w.population_centre_name.find(cid);
        if (nit == w.population_centre_name.end() || nit->second.empty())
            continue;
        if (own_centres.count(cid) != 0)
            continue;
        const auto tit = w.population_centre_tile.find(cid);
        if (tit == w.population_centre_tile.end())
            continue;
        const entity_id m = market_for_tile(w, tit->second);
        if (m == null_entity || own.count(m) != 0)
            continue;
        auto it = std::find_if(picks.begin(), picks.end(),
                               [m](const auto& p) { return p.first == m; });
        if (it == picks.end())
            picks.push_back({ m, { cid, pc.scale, pc.population } });
        else if (beats(pc, cid, it->second))
            it->second = { cid, pc.scale, pc.population };
    }
    for (const auto& [m, cid] : own)
        c.market_to_centre.push_back({ m, cid });
    for (const auto& [m, b] : picks)
        c.market_to_centre.push_back({ m, b.centre });
    std::sort(c.market_to_centre.begin(), c.market_to_centre.end());

    // "<body> market N" for the rest, N by ascending market id per body.
    std::vector<entity_id> unnamed;
    for (const auto& [mid, mc] : w.markets)
    {
        (void)mc;
        if (!std::binary_search(c.market_to_centre.begin(), c.market_to_centre.end(),
                                std::make_pair(mid, entity_id{0}),
                                [](const auto& a, const auto& b) { return a.first < b.first; }))
            unnamed.push_back(mid);
    }
    std::sort(unnamed.begin(), unnamed.end());
    std::vector<std::pair<entity_id, int>> per_body;
    for (const entity_id mid : unnamed)
    {
        const entity_id body = w.markets.at(mid).body;
        auto it = std::find_if(per_body.begin(), per_body.end(),
                               [body](const auto& p) { return p.first == body; });
        if (it == per_body.end())
        {
            per_body.push_back({ body, 0 });
            it = per_body.end() - 1;
        }
        ++it->second;
        c.fallback.push_back({ mid, body_label(w, body) + " market " + std::to_string(it->second) });
    }
    return c;
}

template <typename V>
auto find_by_first(const V& v, entity_id key)
{
    const auto it = std::lower_bound(v.begin(), v.end(), key,
                                     [](const auto& p, entity_id k) { return p.first < k; });
    return (it != v.end() && it->first == key) ? it : v.end();
}

} // namespace

entity_id market_naming_centre(const world& w, entity_id mid)
{
    const market_name_cache& c = market_names(w);
    const auto it = find_by_first(c.market_to_centre, mid);
    return it != c.market_to_centre.end() ? it->second : null_entity;
}

entity_id centre_named_market(const world& w, entity_id centre)
{
    const market_name_cache& c = market_names(w);
    for (const auto& [m, cid] : c.market_to_centre)
        if (cid == centre)
            return m;
    return null_entity;
}

std::string market_city_name(const world& w, entity_id mid)
{
    const auto mit = w.markets.find(mid);
    if (is_orbital_market(w, mid))
        return body_label(w, mid) + " orbital";
    if (mit == w.markets.end())
        return "Market #" + std::to_string(mid);
    const market_name_cache& c = market_names(w);
    const auto it = find_by_first(c.market_to_centre, mid);
    if (it != c.market_to_centre.end())
    {
        const auto nit = w.population_centre_name.find(it->second);
        if (nit != w.population_centre_name.end())
            return nit->second;
    }
    const auto fit = find_by_first(c.fallback, mid);
    if (fit != c.fallback.end())
        return fit->second;
    return body_label(w, mit->second.body) + " market"; // unreachable: every market is one or the other
}

namespace {

// --- The Trades tab (BL-687, rebuilt for trade by BL-1269) ---------------------
// "What am I moving out of and into this market, how much of my trade capacity is
// mine to steer, and what could I be moving?" — plus what actually cleared.
// `TRADE.md` owns the design (the Marketplace, trade points, capacity,
// manual and auto trade); `MARKETS.md` § The exchange record owns the history.
//
// TRADE IS THE ONLY WAY GOODS MOVE BETWEEN MARKETS (Ben, 2026-10-10). The order
// book this tab used to read — standing sell orders with a floor, and the notice
// for an order that closed itself — retired with corporation pools (BL-1265):
// production lands on the market's shelf and is sold at the clearing price, so
// there is nothing left for a sell order to hold back. What the player steers
// now is a TRADE: good R from market A to market B with P trade points.
//
// THE READS ARE NOT EQUALLY CHEAP AND ARE NOT ONE TABLE. The trade-points line is
// a read of one corporation record; read 1 is a filter on the player's own trades;
// read 2 is the automatic cargo in transit, past a gate; read 3 is a derivation with no store behind
// it at all. They get headed sections and distinct record types, because
// presenting them as one list would be claiming they cost the same to know.
//
// Every press composes a `corp_command` (`set_trade`, `clear_trade`,
// `set_trade_reserve`) and `app::render` applies it through `apply_corp_command`,
// the same call a rival's scorer makes under its AI_OPPONENT.md § 11 grant. A
// player and an AI cannot diverge, because there is nothing to diverge.

/// How many exchange rows the history section keeps. The ring holds up to 8192
/// world-wide; a column ~380 px wide is not a place to scroll thousands of rows,
/// and the newest are the ones a trading decision is taken against.
constexpr std::size_t k_history_rows = 120;

/// How many potential trades survive the ranking. Ranked, so the tail is by
/// construction the part nobody reads.
constexpr std::size_t k_potential_rows = 40;

std::vector<trade_row_record>       g_my_trades;
std::vector<trade_row_record>       g_market_trades;
std::vector<potential_trade_record> g_potential;
float                               g_potential_points = 0.0f; ///< The acting nation's trade points at this market.
std::map<entity_id, float>          g_potential_market_points; ///< ...and at every market: an import's gate is its source's.
std::vector<exchange_row_record>    g_exchanges;
trade_points_record                 g_points;
bool                                g_market_trades_open = false;
entity_id                           g_trades_market      = null_entity;

// The potential/history cache key (see `draw_trades_tab`). Namespace-scope rather
// than function-local so leaving the tab can INVALIDATE it: the leave path clears
// the record vectors so a stale frame cannot be read as this one's, and a key that
// still matched would then leave those vectors empty on return.
entity_id   g_cache_market  = null_entity;
int         g_cache_tick    = -1;
std::size_t g_cache_markets = 0;
std::size_t g_cache_assets  = 0;
entity_id   g_cache_player  = null_entity; // a seat change re-prices: the haul is the corp's

// The add-trade form's state. Namespace-scope, not function-local, so a potential
// trade's "+" press can PREFILL it (good, from here, to there) — read 3 answers
// "what could I be moving?", and its answer is one press from the form that
// moves it.
int       g_form_good         = -1;
entity_id g_form_from         = null_entity;
entity_id g_form_to           = null_entity;
float     g_form_points       = 1.0f;
bool      g_form_open_request = false; ///< Open the form's fold this frame (a prefill).

/// Drop every Trades record and the cache key with them. Called when the tab is
/// not the one on screen.
void clear_trade_records()
{
    g_my_trades.clear();
    g_market_trades.clear();
    g_potential.clear();
    g_potential_points = 0.0f;
    g_potential_market_points.clear();
    g_exchanges.clear();
    g_points             = trade_points_record{};
    g_market_trades_open = false;
    g_trades_market      = null_entity;
    g_cache_market       = null_entity;
    g_cache_tick         = -1;
    g_cache_markets      = 0;
    g_cache_assets       = 0;
    g_cache_player       = null_entity;
}

/// A corporation's display name; "Corp #n" when it has none.
std::string corp_display_name(const world& w, entity_id id)
{
    // BL-1407: every owner is a NATION.
    if (const auto nit = w.nations.find(id); nit != w.nations.end() && !nit->second.name.empty())
        return nit->second.name;
    return "Owner #" + std::to_string(id);
}

/// The name a corporation is drawn under IN A CELL — its first word.
///
/// MEASURED, not guessed. At the shipped column width the counterparty cell gets
/// roughly 110 px, and the full generated names ("Hexel Systems", "Bryur
/// Dynamics", "Corix Industries") elide to "Hexel Sys...", which is exactly the
/// defect the Goods table's name column was rebuilt to avoid: two firms whose
/// names share a prefix draw as one string. The distinguishing word is the first
/// one — the second is "Systems" / "Industries" / "Dynamics" over and over — so
/// the cell carries the head and the record and the hover carry the whole thing.
/// A single-word name is left alone and elides as before.
std::string short_corp_name(const std::string& full)
{
    const std::size_t sp = full.find(' ');
    return (sp == std::string::npos) ? full : full.substr(0, sp);
}

/// Height for a table of @p rows plus its header row — the budget a bounded
/// section gets. In LINE HEIGHTS, so it follows the font rather than a pixel
/// count authored against one.
float table_height(int rows)
{
    return ImGui::GetTextLineHeightWithSpacing() * static_cast<float>(rows + 1) + ui::px(6.0f);
}

/// One side of an exchange, as a label.
///
/// `null_entity` MEANS THE MARKET, not "unknown" (`MARKETS.md` § The exchange
/// record): production sold onto the shelf, a processor's input drawn off it and
/// a trade's landing all clear against the market as counterparty. Rendering that
/// as "unknown" would be wrong, and skipping those rows would leave the section
/// nearly empty.
std::string counterparty_label(const world& w, entity_id id, bool& is_market)
{
    is_market = (id == null_entity);
    if (is_market)
        return "Market";
    return corp_display_name(w, id);
}

/// READ 2's GATE: does the player own a building on this body?
///
/// Ben's choice, 2026-08-29, over "an order here", "either", and "any discovered
/// market" — taken for the order book and kept for the trades that replaced it.
/// Trades are world state, so this is a reading question rather than a disclosure
/// one — but *operates in* is a real predicate and it is ENFORCED here rather than
/// assumed: a player reads the trades of markets they operate in, not of the whole
/// system.
///
/// Grounded on the two things that exist — `corporation_component::assets` is the
/// live building list (construction pushes and erases it) and a building's tile
/// carries its body. No second notion of "operating".
bool player_operates_on_body(const world& w, entity_id body)
{
    // BL-1406: the player's buildings are its NATION's once folded (`assets_of`
    // reads a corporation's `assets` or a nation's `state_assets`).
    const std::vector<entity_id>* mine = assets_of(w, viewing_seat(w));
    if (mine == nullptr)
        return false;
    for (const entity_id bid : *mine)
    {
        const auto bit = w.buildings.find(bid);
        if (bit == w.buildings.end())
            continue;
        const auto tit = w.tiles.find(bit->second.tile);
        if (tit != w.tiles.end() && tit->second.body == body)
            return true;
    }
    return false;
}

/// The units of good @p r one trade point moves per tick (TRADE.md § Trade
/// capacity). 0 = trade moves none of it, and the good is not offered.
float trade_capacity(const recipe_registry& reg, std::size_t r)
{
    return (r < resource_count) ? reg.trade().capacity[r] : 0.0f;
}

/// Manual trades touching market @p mid (they leave it or land on it), in
/// `world::trades` order — PLACEMENT ORDER IS SEMANTIC (it is the order the
/// owner's reserve is spent in, `standing_trade`), so the list is never re-sorted
/// and what the player reads is the queue the trade pass walks. `mine_only`
/// filters to the player's corp.
std::vector<trade_row_record> collect_trades(const world& w, const recipe_registry& reg,
                                             entity_id mid, bool mine_only)
{
    const entity_id player = viewing_seat(w); // BL-1406: trades re-owned to the nation
    std::vector<trade_row_record> out;
    for (const standing_trade& t : w.trades)
    {
        if (t.from_market != mid && t.to_market != mid)
            continue;
        if (mine_only && t.owner != player && t.owner != viewing_seat(w))
            continue;
        trade_row_record r;
        r.trade_id    = t.id;
        r.corp        = t.owner;
        r.corp_name   = corp_display_name(w, t.owner);
        r.resource    = t.resource;
        r.name        = presentation_of(t.resource).name;
        r.from_market = t.from_market;
        r.from_name   = market_city_name(w, t.from_market);
        r.to_market   = t.to_market;
        r.to_name     = market_city_name(w, t.to_market);
        r.points      = t.points;
        r.units       = t.points * trade_capacity(reg, static_cast<std::size_t>(t.resource));
        r.mine        = (t.owner == player || t.owner == viewing_seat(w));
        out.push_back(std::move(r));
    }
    return out;
}

/// READ 2 — the automatic trades touching market @p mid (Ben, 2026-11-09;
/// ledgers/market.md § 2b), every owner's, largest cargo first.
///
/// AUTO TRADE IS STORED NOWHERE: `run_trades` chooses it afresh each tick, and only
/// the manual trades are world state. What it leaves behind is its shipments, and
/// every convoy is the shipment of a trade (`commit_trade_shipment` is the one place
/// they are made). So a row is the cargo in transit on one route, folded per owner,
/// source, destination and good; re-running the ranking here would be a second
/// answer to what the pass did.
///
/// A convoy does not say which half of the pass sent it, so a route with a manual
/// trade standing on it is read as manual and left out: an auto shipment on the same
/// route is the one thing this cannot show.
std::vector<trade_row_record> collect_automatic_trades(const world& w, entity_id mid)
{
    const entity_id player = viewing_seat(w);
    using route_key = std::tuple<entity_id, entity_id, entity_id, resource_type>;
    std::map<route_key, trade_row_record> routes; // ordered: the tie-break below
    for (const convoy_component& c : w.convoys)
    {
        if (c.arrived || c.corp == null_entity)
            continue;
        if (c.source_market != mid && c.dest_market != mid)
            continue;
        const bool manual = std::any_of(w.trades.begin(), w.trades.end(), [&c](const standing_trade& t) {
            return t.owner == c.corp && t.from_market == c.source_market && t.to_market == c.dest_market
                   && t.resource == c.cargo_resource;
        });
        if (manual)
            continue;
        trade_row_record& r = routes[route_key{c.source_market, c.dest_market, c.corp, c.cargo_resource}];
        if (r.convoys == 0)
        {
            r.corp        = c.corp;
            r.corp_name   = corp_display_name(w, c.corp);
            r.resource    = c.cargo_resource;
            r.name        = presentation_of(c.cargo_resource).name;
            r.from_market = c.source_market;
            r.from_name   = market_city_name(w, c.source_market);
            r.to_market   = c.dest_market;
            r.to_name     = market_city_name(w, c.dest_market);
            r.mine        = (c.corp == player || c.corp == viewing_seat(w));
        }
        r.units += c.cargo_qty;
        ++r.convoys;
    }
    std::vector<trade_row_record> out;
    out.reserve(routes.size());
    for (auto& [key, r] : routes)
        out.push_back(std::move(r));
    std::stable_sort(out.begin(), out.end(), [](const trade_row_record& x, const trade_row_record& y) {
        return x.units > y.units;
    });
    return out;
}

} // namespace

/// The player's trade-points read (TRADE.md § Auto and reserved trade).
trade_points_record collect_trade_points(const world& w)
{
    trade_points_record p;
    p.drawn = true;
    // BL-1406: the player's points are its ACTOR's — its nation's once folded —
    // read through the owner-generic accessors trade.hpp keeps for either owner.
    const entity_id actor = viewing_seat(w);
    if (assets_of(w, actor) == nullptr)
        return p;
    p.made         = trade_points_of(w, actor);
    p.reserve      = trade_reserve_of(w, actor);
    p.reserve_used = std::min(p.reserve, p.made);
    p.auto_points  = std::max(0.0f, p.made - p.reserve_used);
    for (const standing_trade& t : w.trades)
        if (t.owner == actor || t.owner == viewing_seat(w))
        {
            p.manual_asked += t.points;
            ++p.manual_count;
        }
    return p;
}

namespace {

/// READ 3 — the potential-trade derivation: the routes FROM and TO this market the
/// trade pass itself would rank, best margin per trade point first.
///
/// NOT A SECOND PRICING MODEL. Each row is a `trade_route_offer` out of
/// `rank_trade_routes` (trade.hpp) — the ranking auto trade spends by and the
/// scorer's trade candidate reads — so a row exists exactly when the pass would
/// consider the route: the source shelf holds the good under the fair-price
/// ceiling, the buy is the source's POSTED price, the haul is
/// `trade_haul_per_unit`'s, and the margin clears `dispatch_margin()` of the
/// source price. A route that will not price, or a good trade does not carry,
/// produces NO ROW. The ledger holds a non-const `world&` for this call: it warms
/// the A* cache and mutates no game state.
///
/// Cost control: the ranking is asked one destination at a time with
/// `reach = {here, there}` (one shared haul memo), so it never prices pairs that
/// do not leave this market's neighbourhood of the question; the gross-spread
/// test inside it comes before any path is priced. The rows from THIS market
/// are kept, re-sorted with the ranking's own order. Cached by the caller
/// against the econ tick.
///
/// THE RANKING ITSELF HAS NO OWNER CHECK AND MUST NOT GROW ONE HERE: the trade pass
/// and the scorer share it. The list is asked for every market, whatever points the
/// acting nation has there (Ben, 2026-11-09; ledgers/market.md § 2b). Points gate
/// TAKING a row: its `+` is disabled at a market that makes none, which also keeps
/// `trade_is_valid`'s source rule, so a live `+` is never an offer the verb refuses.
std::vector<potential_trade_record> derive_potential_trades(
    world& w, const recipe_registry& reg, entity_id here_mid)
{
    std::vector<potential_trade_record> out;

    const entity_id corp = viewing_seat(w); // BL-1406: the routes the NATION would rank
    if (assets_of(w, corp) == nullptr)
        return out;
    if (w.markets.find(here_mid) == w.markets.end())
        return out;

    const logistics_nodes nodes = collect_logistics_nodes(w);
    trade_haul_memo       memo;

    // Every route leaving this market, to any market a leg reaches (reach runs
    // from market centre to market centre — NR-1018), in the pass's own order.
    std::vector<trade_route_offer> offers;
    rank_trade_routes(w, reg, nodes, memo, corp, std::vector<entity_id>{here_mid}, offers);

    // AND EVERY ROUTE LANDING HERE (Ben, 2026-11-19: "Trades should show potential
    // imports and exports. Both from and to this market."). The same ranking read
    // from the other end, not a second model: every other market is a source, and
    // only the offers whose destination is this market are kept. One shared haul
    // memo, so a pair priced for an export is not priced again. Ascending ids
    // (`w.markets` is unordered) keep the walk deterministic.
    {
        std::vector<entity_id> others;
        others.reserve(w.markets.size());
        for (const auto& [mid, mk] : w.markets)
            if (mid != here_mid)
                others.push_back(mid);
        std::sort(others.begin(), others.end());
        std::vector<trade_route_offer> inbound;
        if (!others.empty())
            rank_trade_routes(w, reg, nodes, memo, corp, others, inbound);
        for (const trade_route_offer& o : inbound)
            if (o.b == here_mid)
                offers.push_back(o);
    }

    // RANKING IS PERMITTED HERE, and this is the one surface where that has been
    // ruled on explicitly (`CONCEPT.md` § Player identity, and Ben the same day:
    // "Market prices is a vital pillar of gameplay, but the strategy 'just build
    // the most profitable' is a red herring"). A potential trade is one input
    // among several — the player still weighs reach, stock, competition and what
    // the price does next. The ORDER is the trade pass's own: margin per point,
    // which the table heads Profit, ties by source, destination, good.
    std::sort(offers.begin(), offers.end(), [](const trade_route_offer& x, const trade_route_offer& y) {
        if (x.score != y.score) return x.score > y.score;
        if (x.a != y.a)         return x.a < y.a;
        if (x.b != y.b)         return x.b < y.b;
        return x.r < y.r;
    });
    if (offers.size() > k_potential_rows)
        offers.resize(k_potential_rows);

    for (const trade_route_offer& o : offers)
    {
        potential_trade_record rec;
        rec.resource         = static_cast<resource_type>(o.r);
        rec.name             = presentation_of(rec.resource).name;
        rec.import           = (o.b == here_mid);
        rec.source_market    = o.a;
        rec.dest_market      = o.b;
        rec.dest_name        = market_city_name(w, o.b);
        rec.other_name       = market_city_name(w, rec.import ? o.a : o.b);
        rec.haulage          = o.landed - posted_price(w.markets.at(o.a), o.r);
        rec.buy_price        = o.landed - rec.haulage;
        rec.margin           = o.margin_per_unit;
        rec.sell_price       = o.margin_per_unit + o.landed;
        rec.margin_per_point = o.score;
        out.push_back(rec);
    }
    return out;
}

/// The history half — `world::exchanges` filtered to one market, NEWEST FIRST.
///
/// Walked through `oldest_first`, never through `entries` directly: the raw ring's
/// vector order stops being chronological the moment it wraps at 8192 rows, and a
/// reader walking the vector would show history shuffled at the wrap point.
std::vector<exchange_row_record> derive_exchange_rows(const world& w, entity_id mid)
{
    std::vector<exchange_row_record> out;
    const std::size_t n = w.exchanges.size();
    for (std::size_t k = 0; k < n && out.size() < k_history_rows; ++k)
    {
        const exchange_record& e = w.exchanges.oldest_first(n - 1 - k); // newest first
        if (e.market != mid)
            continue;
        exchange_row_record r;
        r.tick       = e.tick;
        r.resource   = e.resource;
        r.name       = presentation_of(e.resource).name;
        r.quantity   = e.quantity;
        r.unit_price = e.unit_price;
        // REVENUE. There is no cost basis anywhere in the model, so this is the
        // only honest figure a sale yields; a "profit" column would be a number
        // the clearing loop never computed and a player would act on.
        r.revenue    = e.quantity * e.unit_price;
        // NR-1021: a row folds every corporation's exchange of a good on this
        // market in a tick; `side` says which end is the market, `parties` how
        // many corporations stand on the other.
        const std::string many = std::to_string(e.parties) + " nations";
        if (e.side == 0)
        {
            r.buyer  = counterparty_label(w, null_entity, r.buyer_is_market);
            r.seller = (e.parties > 1) ? many : counterparty_label(w, e.seller, r.seller_is_market);
            if (e.parties > 1) r.seller_is_market = false;
        }
        else
        {
            r.seller = counterparty_label(w, null_entity, r.seller_is_market);
            r.buyer  = (e.parties > 1) ? many : counterparty_label(w, e.buyer, r.buyer_is_market);
            if (e.parties > 1) r.buyer_is_market = false;
        }
        out.push_back(r);
    }
    return out;
}

/// The trade-points line and the reserve control (TRADE.md § Auto and reserved
/// trade): what the player's Marketplaces and Ports made, how much of it is held
/// back for manual trades, and the rest — auto.
/// Is a press of @p verb by @p corp already queued this frame? The queue drains
/// in app::render after the ledgers draw, so a second press before the first
/// has been answered is refused here rather than applied twice.
bool press_pending(const ui_state& state, corp_verb verb, entity_id corp)
{
    for (const corp_command& c : state.pending_order_commands)
        if (c.verb == verb && c.corp == corp)
            return true;
    return false;
}

void draw_trade_points(trade_points_record& p, ui_state& state, entity_id corp)
{
    // The notes below are sentences, and the column is ~380 px: they WRAP at the
    // column edge rather than clip (NR-709's family).
    ImGui::PushTextWrapPos(0.0f);
    if (!(p.made > 0.0f))
        ImGui::TextDisabled("No trade points yet: build a Marketplace or a Port.");
    else
        ImGui::Text("Made %.1f pts \xc2\xb7 manual %.1f \xc2\xb7 auto %.1f",
                    static_cast<double>(p.made), static_cast<double>(p.reserve_used),
                    static_cast<double>(p.auto_points));
    ImGui::PopTextWrapPos(); // the tooltip below sizes to its own lines
    if (ImGui::BeginItemTooltip())
    {
        ImGui::TextUnformatted("Trade points your Marketplaces and Ports made last tick.");
        ImGui::TextUnformatted("The reserve is spent on your manual trades, in order;");
        ImGui::TextUnformatted("the rest is auto: the best-margin routes your trade reaches.");
        ImGui::EndTooltip();
    }

    // The reserve control. The EDITED value is kept until it is sent or the
    // world's value changes underneath it (a load, a script, the press landing);
    // only then does the field re-sync. Re-syncing on focus loss would reset the
    // field on the very mouse-down that presses "Set reserve" and disable the
    // button before its release — the press could never fire.
    static float edit_reserve = 0.0f;
    static float seen_world   = -1.0f; // never a legal reserve: the first frame syncs
    static bool  dirty        = false;
    if (p.reserve != seen_world)
    {
        seen_world   = p.reserve;
        edit_reserve = p.reserve;
        dirty        = false;
    }
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.40f);
    if (ImGui::InputFloat("##reserve", &edit_reserve, 1.0f, 5.0f, "%.1f"))
        dirty = true;
    {
        // The step "+" is the group's last frame-height square (verify presses it).
        const ImVec2 mx = ImGui::GetItemRectMax();
        const ImVec2 mn = ImGui::GetItemRectMin();
        const float  fh = ImGui::GetFrameHeight();
        p.plus_x = mx.x - fh * 0.5f;
        p.plus_y = (mn.y + mx.y) * 0.5f;
    }
    // The seam's range: finite, >= 0, <= max_trade_points.
    if (!std::isfinite(edit_reserve) || edit_reserve < 0.0f)
        edit_reserve = 0.0f;
    if (edit_reserve > max_trade_points)
        edit_reserve = max_trade_points;
    ImGui::SameLine();
    const bool pending = press_pending(state, corp_verb::set_trade_reserve, corp);
    p.set_enabled = dirty && edit_reserve != p.reserve && !pending;
    ImGui::BeginDisabled(!p.set_enabled);
    if (ImGui::Button("Set reserve"))
    {
        corp_command cmd;
        cmd.corp     = corp;
        cmd.verb     = corp_verb::set_trade_reserve;
        cmd.quantity = edit_reserve;
        state.pending_order_commands.push_back(cmd);
    }
    {
        const ImVec2 mx = ImGui::GetItemRectMax();
        const ImVec2 mn = ImGui::GetItemRectMin();
        p.set_x = (mn.x + mx.x) * 0.5f;
        p.set_y = (mn.y + mx.y) * 0.5f;
        p.edit  = edit_reserve;
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Trade points held back for your manual trades.\n"
                          "0 = everything is auto.");

    ImGui::PushTextWrapPos(0.0f);
    if (p.reserve > p.made && p.made > 0.0f)
        ImGui::TextDisabled("Reserve %.1f is above what you make; %.1f is used.",
                            static_cast<double>(p.reserve), static_cast<double>(p.reserve_used));
    if (p.manual_asked > p.reserve_used + 1e-4f)
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative),
                           "Manual trades ask %.1f pts; the reserve covers %.1f.",
                           static_cast<double>(p.manual_asked),
                           static_cast<double>(p.reserve_used));
    ImGui::PopTextWrapPos();
}

/// The add-trade form: good, from market, to market, points — issued as
/// `set_trade` (order 0 adds). Folded behind a tree node so it does not take a
/// fifth of the column from the reads.
void draw_add_trade_form(const world& w, const recipe_registry& reg, ui_state& state,
                         entity_id corp, entity_id here_mid)
{
    // Every market, ascending id — a trade may leave or land on any of them; the
    // trade pass, not the form, decides whether the leg can run.
    std::vector<entity_id> all_markets;
    for (const auto& [mid, mc] : w.markets)
    {
        (void)mc;
        all_markets.push_back(mid);
    }
    std::sort(all_markets.begin(), all_markets.end());
    const auto known = [&](entity_id m) {
        return std::find(all_markets.begin(), all_markets.end(), m) != all_markets.end();
    };

    // Default: from the market the ledger is on, to the first other market.
    if (!known(g_form_from))
        g_form_from = here_mid;
    if (!known(g_form_to) || g_form_to == g_form_from)
    {
        g_form_to = null_entity;
        for (const entity_id m : all_markets)
            if (m != g_form_from) { g_form_to = m; break; }
    }
    const market_component& from_mc = w.markets.at(g_form_from);
    const auto offered = [&](std::size_t r) {
        return from_mc.base_price[r] > 0.0f && trade_capacity(reg, r) > 0.0f && state.goods_known.test(r);
    };
    if (g_form_good < 0 || !offered(static_cast<std::size_t>(g_form_good)))
    {
        g_form_good = -1;
        for (std::size_t r = 0; r < resource_count; ++r)
            if (offered(r)) { g_form_good = static_cast<int>(r); break; }
    }

    const float field_w = ImGui::GetContentRegionAvail().x * 0.60f;

    const char* good_preview = (g_form_good >= 0)
        ? presentation_of(static_cast<resource_type>(g_form_good)).name : "-";
    ImGui::SetNextItemWidth(field_w);
    if (ImGui::BeginCombo("Good", good_preview))
    {
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            if (!offered(r))
                continue;
            const bool sel = (g_form_good == static_cast<int>(r));
            if (ImGui::Selectable(presentation_of(static_cast<resource_type>(r)).name, sel))
                g_form_good = static_cast<int>(r);
        }
        ImGui::EndCombo();
    }

    const auto market_combo = [&](const char* label, entity_id& pick, entity_id exclude) {
        const std::string preview = (pick != null_entity) ? market_city_name(w, pick) : "-";
        ImGui::SetNextItemWidth(field_w);
        if (ImGui::BeginCombo(label, preview.c_str()))
        {
            for (const entity_id m : all_markets)
            {
                if (m == exclude)
                    continue;
                ImGui::PushID(static_cast<int>(m));
                const bool sel = (m == pick);
                if (ImGui::Selectable(market_city_name(w, m).c_str(), sel))
                    pick = m;
                if (sel)
                    ImGui::SetItemDefaultFocus();
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
    };
    market_combo("From", g_form_from, null_entity);
    market_combo("To",   g_form_to,   g_form_from);

    ImGui::SetNextItemWidth(field_w);
    ImGui::InputFloat("Points", &g_form_points, 0.5f, 1.0f, "%.1f");
    // Bounded to the seam's own range (finite, > 0, <= max_trade_points), so the
    // preview below never prints inf or NaN and the press is never one the seam
    // refuses for its size.
    if (!std::isfinite(g_form_points) || g_form_points < 0.0f)
        g_form_points = 0.0f;
    if (g_form_points > max_trade_points)
        g_form_points = max_trade_points;
    if (g_form_good >= 0)
        ImGui::TextDisabled("Ships up to %.1f units a tick.",
                            static_cast<double>(g_form_points
                                * trade_capacity(reg, static_cast<std::size_t>(g_form_good))));

    // One Add per answer: while a set_trade press is queued and not yet applied,
    // a second press would add the same trade twice.
    const bool can_add = g_form_good >= 0 && g_form_to != null_entity
                      && g_form_to != g_form_from && g_form_points > 0.0f
                      && !press_pending(state, corp_verb::set_trade, corp);
    ImGui::BeginDisabled(!can_add);
    if (ImGui::Button("Add trade"))
    {
        corp_command cmd;
        cmd.corp         = corp;
        cmd.verb         = corp_verb::set_trade;
        cmd.target       = static_cast<resource_type>(g_form_good);
        cmd.subject      = g_form_from;
        cmd.counterparty = g_form_to;
        cmd.quantity     = g_form_points;
        cmd.order        = 0; // 0 adds a trade
        state.pending_order_commands.push_back(cmd);
    }
    ImGui::EndDisabled();
}

/// One manual-trade table — the row shape reads 1 and 2 share.
///
/// @param show_owner Read 2 names the owner; read 1 is the player's own list and
///                   would print the same name on every row.
/// @param removable  Read 1 only. You cannot clear a rival's trade, and a press
///                   that could not succeed has no business being drawn.
/// @param automatic  Read 2's rows hold no points: the last column is the cargo
///                   in transit on the route.
void draw_trade_table(const char* table_id, const std::vector<trade_row_record>& rows,
                      bool show_owner, bool removable, ui_state& state, entity_id corp,
                      bool automatic = false)
{
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit;
    const int n_cols = 3 + (show_owner ? 1 : 0) + (removable ? 1 : 0);
    if (!ImGui::BeginTable(table_id, n_cols, flags))
        return;

    // FIXED SIBLINGS SIZED AGAINST THE LIVE FONT AND TO THE WIDEST STRING EACH CAN
    // HOLD; the names take what is left. Budget against `shell_column_width`
    // (~380 px at 1280, 384 px at 1920), never against a pixel count authored at
    // a guessed font size — NR-709 is the failure this avoids. No item glyph, for
    // the measured reason the old order table gave: two names share the row.
    const float pad   = ImGui::GetStyle().CellPadding.x * 2.0f;
    const float w_pts = ImGui::CalcTextSize(automatic ? "0000.0" : "000.0").x + pad;
    const float w_rm  = ImGui::CalcTextSize("x").x + ImGui::GetStyle().FramePadding.x * 2.0f + pad;

    ImGui::TableSetupColumn("Good",  ImGuiTableColumnFlags_WidthStretch, 1.0f);
    if (show_owner)
        ImGui::TableSetupColumn("Holder", ImGuiTableColumnFlags_WidthStretch, 0.8f);
    ImGui::TableSetupColumn("Route", ImGuiTableColumnFlags_WidthStretch, 1.6f);
    ImGui::TableSetupColumn(automatic ? "Units" : "Pts", ImGuiTableColumnFlags_WidthFixed, w_pts);
    if (removable)
        ImGui::TableSetupColumn("##x", ImGuiTableColumnFlags_WidthFixed, w_rm);
    chrome::headers_row();

    int automatic_row = 0;
    for (const trade_row_record& r : rows)
    {
        // PushID on the TRADE ID, not the loop index: the id is what clear_trade
        // names, and it is stable across the erase a press causes. An automatic
        // row has no id and no press.
        ImGui::PushID(automatic ? automatic_row++ : static_cast<int>(r.trade_id));
        ImGui::TableNextRow();

        const resource_presentation& rp = presentation_of(r.resource);
        int col = 0;
        ImGui::TableSetColumnIndex(col++);
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(rp.colour));
        ui::fit_text(ui::text_box::table_cell, "market.trades.good", r.name,
                     ImGui::GetContentRegionAvail().x);
        ImGui::PopStyleColor();

        if (show_owner)
        {
            ImGui::TableSetColumnIndex(col++);
            // The player's own row is tinted so read 2 does not bury it.
            if (r.mine)
                ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(120, 200, 255, 255));
            const std::string shown = short_corp_name(r.corp_name);
            ui::fit_text(ui::text_box::table_cell, "market.trades.holder", shown.c_str(),
                         ImGui::GetContentRegionAvail().x);
            if (r.mine)
                ImGui::PopStyleColor();
            if (ImGui::BeginItemTooltip())
            {
                ImGui::TextUnformatted(r.corp_name.c_str());
                ImGui::EndTooltip();
            }
        }

        // The route by city, source first — the direction the goods move.
        ImGui::TableSetColumnIndex(col++);
        const std::string route = r.from_name + " > " + r.to_name;
        ui::fit_text(ui::text_box::table_cell, "market.trades.route", route.c_str(),
                     ImGui::GetContentRegionAvail().x);
        if (ImGui::BeginItemTooltip())
        {
            ImGui::Text("%s from %s to %s", r.name, r.from_name.c_str(), r.to_name.c_str());
            ImGui::Separator();
            if (automatic)
            {
                ImGui::Text("In transit    %.1f units", static_cast<double>(r.units));
                ImGui::Text("Convoys       %d", r.convoys);
            }
            else
            {
                ImGui::Text("Trade points  %.1f", static_cast<double>(r.points));
                ImGui::Text("Ships up to   %.1f units a tick", static_cast<double>(r.units));
            }
            ImGui::EndTooltip();
        }

        ImGui::TableSetColumnIndex(col++);
        {
            const chrome::figure_font fig; // BL-1781: a numeric column
            ImGui::Text("%.1f", static_cast<double>(automatic ? r.units : r.points));
        }
        if (ImGui::BeginItemTooltip())
        {
            if (automatic)
                ImGui::Text("%.1f units in transit on %d convoys", static_cast<double>(r.units), r.convoys);
            else
                ImGui::Text("%.1f units a tick", static_cast<double>(r.units));
            ImGui::EndTooltip();
        }

        if (removable)
        {
            ImGui::TableSetColumnIndex(col);
            if (ImGui::SmallButton("x"))
            {
                corp_command cmd;
                cmd.corp  = corp;
                cmd.verb  = corp_verb::clear_trade;
                cmd.order = r.trade_id;
                state.pending_order_commands.push_back(cmd);
            }
            ImGui::SetItemTooltip("Remove this trade.");
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
}

/// READ 3's hover: the arithmetic behind a row, and why it cannot be taken when it
/// cannot. Every cell of the row carries it.
void potential_row_tooltip(const potential_trade_record& r, const std::string& no_take_reason)
{
    if (!ImGui::BeginItemTooltip())
        return;
    ImGui::Text("%s %s %s", r.name, r.import ? "from" : "to", r.other_name.c_str());
    ImGui::Separator();
    ImGui::Text(r.import ? "Buy there     %.2f" : "Buy here      %.2f", static_cast<double>(r.buy_price));
    ImGui::Text(r.import ? "Sell here     %.2f" : "Sell there    %.2f", static_cast<double>(r.sell_price));
    ImGui::Text("Haulage /unit %.2f", static_cast<double>(r.haulage));
    ImGui::Text("Margin /unit  %.2f", static_cast<double>(r.margin));
    ImGui::Text("Profit /point %.2f", static_cast<double>(r.margin_per_point));
    if (!no_take_reason.empty())
    {
        ImGui::Separator();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 22.0f);
        ImGui::TextUnformatted(no_take_reason.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::EndTooltip();
}

/// READ 3's table. Highest profit first: PROFIT IS THE RANKING'S OWN FIGURE, margin
/// per trade point, so the column a player reads is the key the rows sort by. The
/// terms behind it sit under a hover rather than in columns the width cannot hold.
/// Each row's "+" prefills the add-trade form (good, source, destination), and is
/// disabled when its entry in @p no_take is non-empty: points gate taking a row, not
/// listing it (Ben, 2026-11-09; ledgers/market.md § 2b), and the points that bind it
/// are the route's SOURCE's — this market for an export, the far end for an import.
/// Exports and imports share one list and one order; the Dir column says which end
/// this market is (Ben, 2026-11-19).
void draw_potential_table(const std::vector<potential_trade_record>& rows,
                          const std::vector<std::string>& no_take)
{
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit;
    if (!ImGui::BeginTable("##potential", 5, flags))
        return;

    const float pad    = ImGui::GetStyle().CellPadding.x * 2.0f;
    const float w_marg = std::max(ImGui::CalcTextSize("+0000.00").x, ImGui::CalcTextSize("Profit").x) + pad;
    const float w_use  = ImGui::CalcTextSize("+").x + ImGui::GetStyle().FramePadding.x * 2.0f + pad;

    const float w_dir  = std::max(ImGui::CalcTextSize("Out").x, ImGui::CalcTextSize("Dir").x) + pad;

    ImGui::TableSetupColumn("Good",    ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn("Dir",     ImGuiTableColumnFlags_WidthFixed, w_dir);
    ImGui::TableSetupColumn("With",    ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn("Profit",  ImGuiTableColumnFlags_WidthFixed, w_marg);
    ImGui::TableSetupColumn("##use",   ImGuiTableColumnFlags_WidthFixed, w_use);
    chrome::headers_row();

    static const std::string k_none;
    int id = 0;
    for (std::size_t k = 0; k < rows.size(); ++k)
    {
        const potential_trade_record& r = rows[k];
        const std::string& no_take_reason = (k < no_take.size()) ? no_take[k] : k_none;
        ImGui::PushID(id++);
        ImGui::TableNextRow();

        const resource_presentation& rp = presentation_of(r.resource);
        ImGui::TableSetColumnIndex(0);
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(rp.colour));
        ui::fit_text(ui::text_box::table_cell, "market.trades.potential_good", r.name,
                     ImGui::GetContentRegionAvail().x);
        ImGui::PopStyleColor();
        potential_row_tooltip(r, no_take_reason);

        ImGui::TableSetColumnIndex(1);
        ImGui::TextDisabled("%s", r.import ? "In" : "Out");
        potential_row_tooltip(r, no_take_reason);

        ImGui::TableSetColumnIndex(2);
        ui::fit_text(ui::text_box::table_cell, "market.trades.potential_to", r.other_name.c_str(),
                     ImGui::GetContentRegionAvail().x);
        potential_row_tooltip(r, no_take_reason);

        ImGui::TableSetColumnIndex(3);
        {
            const chrome::figure_font fig; // BL-1781: a numeric column
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(IM_COL32(90, 200, 140, 255)),
                               "+%.2f", static_cast<double>(r.margin_per_point));
        }
        // The row is a ranking; the hover is the arithmetic behind it, so nothing
        // is asserted that cannot be checked.
        potential_row_tooltip(r, no_take_reason);

        ImGui::TableSetColumnIndex(4);
        ImGui::BeginDisabled(!no_take_reason.empty());
        if (ImGui::SmallButton("+"))
        {
            g_form_good         = static_cast<int>(r.resource);
            g_form_from         = r.source_market;
            g_form_to           = r.dest_market;
            g_form_open_request = true;
        }
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("%s", no_take_reason.empty() ? "Fill the trade form with this route."
                                                           : no_take_reason.c_str());
        ImGui::PopID();
    }
    ImGui::EndTable();
}

/// The history half's table.
///
/// THE COLUMN IS HEADED "Revenue" AND THAT IS NOT A SHORTENING OF SOMETHING ELSE.
/// `stockpile_component` is `quantities[]` and nothing else, so nothing in the
/// model knows what a unit cost to acquire and no margin is derivable from a sale.
/// `quantity * unit_price` is the honest figure and it is what this prints.
void draw_history_table(const std::vector<exchange_row_record>& rows)
{
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit;
    if (!ImGui::BeginTable("##exchanges", 4, flags))
        return;

    const float pad   = ImGui::GetStyle().CellPadding.x * 2.0f;
    const float w_qtr = ImGui::CalcTextSize("q000").x + pad;
    // ABBREVIATED, so the column is 5 characters wide instead of however many
    // digits a quarter's turnover happens to have. `fmt::abbreviate` is the
    // shell's own compact form ("1.2k", "3.4M"), and the exact figure is in the
    // row's hover — which is where a number a player wants to the credit belongs
    // on a 380 px column anyway.
    // Sized to the HEADER where the header is the longer string. "Revenue" is a
    // word this column is not allowed to shorten — it is the honest name for what
    // the figure is — so the column takes the width the word needs.
    const float w_rev = std::max(ImGui::CalcTextSize("000.0k").x,
                                 ImGui::CalcTextSize("Revenue").x) + pad;

    // "mo", never "tick" — an econ tick IS a calendar month (BL-1642) and the display
    // word is the calendar one.
    ImGui::TableSetupColumn("mo",     ImGuiTableColumnFlags_WidthFixed, w_qtr);
    ImGui::TableSetupColumn("Good",    ImGuiTableColumnFlags_WidthStretch, 0.9f);
    // The widest stretch, because it carries the counterparty. Even so it only
    // fits by dropping the redundant half of the pair; the full pair, labelled
    // seller and buyer, is in the hover.
    ImGui::TableSetupColumn("With",    ImGuiTableColumnFlags_WidthStretch, 1.6f);
    ImGui::TableSetupColumn("Revenue", ImGuiTableColumnFlags_WidthFixed, w_rev);
    chrome::headers_row();

    int id = 0;
    for (const exchange_row_record& r : rows)
    {
        ImGui::PushID(id++);
        ImGui::TableNextRow();

        ImGui::TableSetColumnIndex(0);
        ImGui::TextDisabled("q%d", r.tick);

        const resource_presentation& rp = presentation_of(r.resource);
        ImGui::TableSetColumnIndex(1);
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(rp.colour));
        ui::fit_text(ui::text_box::table_cell, "market.trades.hist_good", r.name,
                     ImGui::GetContentRegionAvail().x);
        ImGui::PopStyleColor();

        // BOTH SIDES, AND AN ABSENT SIDE READS "Market". It is the market itself,
        // not an unknown party: three of the four clearing paths trade against the
        // market as counterparty of last resort and they carry the volume, so a
        // row that read "unknown" would be wrong and one that was skipped would
        // empty the section.
        // THE INFORMATIVE HALF OF THE PAIR, not both halves squeezed to nothing.
        // The market is one side of most rows — it is the counterparty of last
        // resort on three of the four clearing paths — so "Market > CalorVec..."
        // spends the cell on the constant and elides the name that varies.
        // Naming the OTHER side, with the direction the goods moved, puts the
        // whole cell behind the part that differs between rows. A corp-to-corp
        // exchange (the matched order-book path) still shows both, since neither
        // side is redundant there.
        //
        // Direction is from the GOOD's point of view: it left the seller and
        // reached the buyer.
        ImGui::TableSetColumnIndex(2);
        std::string with;
        if (r.seller_is_market && !r.buyer_is_market)
            with = "to " + short_corp_name(r.buyer);
        else if (r.buyer_is_market && !r.seller_is_market)
            with = "from " + short_corp_name(r.seller);
        else
            with = short_corp_name(r.seller) + " > " + short_corp_name(r.buyer);
        ui::fit_text(ui::text_box::table_cell, "market.trades.between", with.c_str(),
                     ImGui::GetContentRegionAvail().x);
        if (ImGui::BeginItemTooltip())
        {
            ImGui::Text("Seller %s", r.seller.c_str());
            ImGui::Text("Buyer  %s", r.buyer.c_str());
            ImGui::EndTooltip();
        }

        ImGui::TableSetColumnIndex(3);
        {
            const chrome::figure_font fig; // BL-1781: a numeric column
            ImGui::TextUnformatted(ui::fmt::abbreviate(static_cast<double>(r.revenue)).c_str());
        }

        if (ImGui::BeginItemTooltip())
        {
            ImGui::Text("%s, mo %d", r.name, r.tick);
            ImGui::Separator();
            ImGui::Text("Seller   %s", r.seller.c_str());
            ImGui::Text("Buyer    %s", r.buyer.c_str());
            ImGui::Text("Quantity %.1f", static_cast<double>(r.quantity));
            ImGui::Text("Unit     %.2f", static_cast<double>(r.unit_price));
            ImGui::Text("Revenue  %.0f", static_cast<double>(r.revenue));
            ImGui::TextDisabled("Revenue, not margin: no cost basis exists.");
            ImGui::EndTooltip();
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
}

/// The Trades tab. Headed sections in one scroller, and the heads are the point:
/// the reads cost different things to know and the surface says so.
void draw_trades_tab(world& w, const recipe_registry& reg, ui_state& state,
                     entity_id body, entity_id mid)
{
    const entity_id corp = viewing_seat(w);
    g_trades_market = mid;

    // The trade-points line and reads 1 and 2 are cheap filters and refresh every
    // frame — a press must be reflected the frame after it applies.
    g_points             = collect_trade_points(w);
    g_my_trades          = collect_trades(w, reg, mid, true);
    g_market_trades_open = player_operates_on_body(w, body);
    g_market_trades      = g_market_trades_open ? collect_automatic_trades(w, mid)
                                               : std::vector<trade_row_record>{};

    // READ 3 AND THE HISTORY ARE CACHED AGAINST THE ECON TICK, and that is a
    // performance requirement rather than a nicety. Pricing a leg runs a
    // terrain-weighted A* on a cache miss; doing that per frame over every market
    // is the shape of the AppHangB1 stall that narrowed
    // `invalidate_logistics_caches` in the first place. Prices and the exchange
    // ring move on the clearing tick, so a per-tick refresh is the actual update
    // rate of the data.
    //
    // The estate is part of the key because a BUILD OR A DEMOLITION can open or
    // shut a lane outright (a Port gates a sea one), and
    // both are presses — they land between econ ticks, so a key of tick alone would
    // leave the derivation stale for the rest of the quarter.
    const std::vector<entity_id>* owned = assets_of(w, viewing_seat(w)); // BL-1406
    const std::size_t assets = (owned != nullptr) ? owned->size() : 0;

    // THE GATE ON TAKING A READ 3 ROW, read every frame rather than with the cache:
    // a building going idle or being staffed is a press between econ ticks, and it
    // changes whether this market can source anything. Null report: each building at
    // its own assignment, the same structural read the scorer takes.
    {
        g_potential_market_points = market_trade_points(w, reg, nullptr, viewing_seat(w));
        const auto it = g_potential_market_points.find(mid);
        g_potential_points = (it != g_potential_market_points.end()) ? it->second : 0.0f;
    }
    // Empty when a row can be taken. The sentence is the one place the rule is said.
    const std::string no_take_reason =
        (g_potential_points > 0.0f)
            ? std::string{}
            : "You make no trade points in " + market_city_name(w, mid)
                  + ", so no trade can leave it. A trade leaves a market where you hold a working "
                    "Marketplace or Port.";

    if (g_cache_market != mid || g_cache_tick != w.current_econ_tick
        || g_cache_markets != w.markets.size() || g_cache_assets != assets
        || g_cache_player != corp)
    {
        g_cache_player  = corp;
        g_cache_market  = mid;
        g_cache_tick    = w.current_econ_tick;
        g_cache_markets = w.markets.size();
        g_cache_assets  = assets;
        g_potential     = derive_potential_trades(w, reg, mid);
        g_exchanges     = derive_exchange_rows(w, mid);
    }

    // Named child so `verify.scroll_panel("market_trades", ...)` reaches the REAL
    // scroller rather than the window, which has no scrollable extent (NR-719).
    // A NAME OF ITS OWN, not the Goods child's: a tab strip's two views are two
    // different scrollers and only one is on screen.
    if (ImGui::BeginChild("##trades_scroll", {0.0f, 0.0f}, false))
    {
        ui::foldout_scroll_child("##trades_scroll");

        // EACH LONG SECTION IS BOUNDED AND SCROLLS INSIDE ITSELF, so every HEAD
        // stays on screen on a 380 px column and the depth is one scroll inside
        // the section that has it.
        constexpr int k_mine_cap = 5;
        constexpr int k_book_cap = 5;
        constexpr int k_pot_cap  = 7; // the headline read gets the most
        constexpr int k_hist_cap = 6;

        // --- Trade points: made, reserved, auto -------------------------------
        chrome::section("Trade points");
        draw_trade_points(g_points, state, corp);

        // --- READ 1: my trades ---------------------------------------------------
        chrome::section("My trades");
        if (g_my_trades.empty())
        {
            ImGui::TextDisabled("No trade of yours leaves or lands here.");
        }
        else if (static_cast<int>(g_my_trades.size()) <= k_mine_cap)
        {
            draw_trade_table("##mine", g_my_trades, false, true, state, corp);
        }
        else
        {
            ImGui::BeginChild("##mine_box", {0.0f, table_height(k_mine_cap)}, false);
            draw_trade_table("##mine", g_my_trades, false, true, state, corp);
            ImGui::EndChild();
        }
        if (g_points.manual_count > static_cast<int>(g_my_trades.size()))
            ImGui::TextDisabled("%d more of yours elsewhere.",
                                g_points.manual_count - static_cast<int>(g_my_trades.size()));

        if (g_form_open_request)
        {
            ImGui::SetNextItemOpen(true);
            g_form_open_request = false;
        }
        if (ImGui::TreeNode("Add a trade"))
        {
            draw_add_trade_form(w, reg, state, corp, mid);
            ImGui::TreePop();
        }
        // The seam's answer to the last trade press — a refusal mutates nothing,
        // so the player is told why (2026-08-14 standing convention).
        if (!state.trade_message.empty())
        {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::neutral), "%s",
                               state.trade_message.c_str());
            ImGui::PopTextWrapPos();
        }

        // --- READ 2: the automatic trades here ----------------------------------
        chrome::section("Automatic Trades");
        if (!g_market_trades_open)
        {
            // THE GATE, STATED. A shut gate and an empty list are different
            // answers and the surface must not collapse them.
            ImGui::TextDisabled("You hold no building on %s.", body_label(w, body).c_str());
            ImGui::TextDisabled("Trades are readable where you operate.");
        }
        else if (g_market_trades.empty())
        {
            ImGui::TextDisabled("No automatic trade is in transit here.");
        }
        else
        {
            ImGui::BeginChild("##all_box", {0.0f, table_height(k_book_cap)}, false);
            draw_trade_table("##all", g_market_trades, true, false, state, corp, true);
            ImGui::EndChild();
            ImGui::TextDisabled("%d in transit, mine included.",
                                static_cast<int>(g_market_trades.size()));
        }

        // --- READ 3: potential trades -----------------------------------------
        chrome::section("Potential trades");
        if (g_potential.empty())
        {
            ImGui::TextDisabled("No route to or from here clears its haulage.");
        }
        else
        {
            ImGui::TextDisabled("Routes out of and into here, highest profit per trade point first.");
            // The gate on each row is its SOURCE's points: this market's for an
            // export (the sentence below, said once), the far end's for an import.
            std::vector<std::string> no_take;
            no_take.reserve(g_potential.size());
            for (const potential_trade_record& r : g_potential)
            {
                if (!r.import)
                {
                    no_take.push_back(no_take_reason);
                    continue;
                }
                const auto pit = g_potential_market_points.find(r.source_market);
                const bool has = pit != g_potential_market_points.end() && pit->second > 0.0f;
                no_take.push_back(has ? std::string{}
                                      : "You make no trade points in " + r.other_name
                                            + ", so no trade can leave it. A trade leaves a market where you "
                                              "hold a working Marketplace or Port.");
            }
            ImGui::BeginChild("##pot_box", {0.0f, table_height(k_pot_cap)}, false);
            draw_potential_table(g_potential, no_take);
            ImGui::EndChild();
        }
        // No points and an empty list are different answers (§ 2b): the line says
        // what is missing above whatever the list shows.
        if (!no_take_reason.empty())
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("%s", no_take_reason.c_str());
            ImGui::PopStyleColor();
        }

        // --- The history half --------------------------------------------------
        chrome::section("Recent exchanges");
        if (g_exchanges.empty())
        {
            ImGui::TextDisabled("Nothing has cleared here yet.");
        }
        else
        {
            ImGui::TextDisabled("Revenue, not margin: no cost basis exists.");
            ImGui::BeginChild("##hist_box", {0.0f, table_height(k_hist_cap)}, false);
            draw_history_table(g_exchanges);
            ImGui::EndChild();
        }
    }
    ImGui::EndChild();
}

// --- The market's top section (BL-1317; ledgers/market.md § 2) --------------
// Below the Body/Market combos, above the tab strip, about 2/7 of the column's
// height, split left and right (Ben, 2026-10-13, superseding BL-688's chip row):
//
//   LEFT 3/5 — "Which nations operate in this market?" One row per nation, a
//   `nation_colour` swatch and the nation's FULL NAME, scrolling inside the
//   section. The initials chips asked the player to decode an identity a list can
//   simply state. Still no flags: `nation_colour` is a palette entry and is all
//   that exists (ICONS.md § 2b). A name that overruns elides with its tooltip
//   (the generation-side name cap is BL-1318's).
//
//   RIGHT 2/5 — "How much moves through it?" Three stacked metrics, each a
//   LABEL AND ITS FIGURE ON ONE LINE (Ben, 2026-10-13: label-over-figure overran
//   the section at 1280x720), VALUES per quarter (a ton of ore and a ton of
//   computers do not add). Each figure is read from a record or shown as "—"
//   with the reason:
//
//   * Sold here — the exchange record (MARKETS.md § The exchange record): the
//     newest quarter's SALE rows on this market (`side == 0`, a landing sold to
//     the shelf at the clearing price), quantity x unit price summed over goods.
//   * Traded in / Traded out — the market's trade value record (BL-1320; TRADE.md
//     § The trade value record): every corporation's trade cargo landed here
//     (x the last resolved price) and bought here for dispatch (x the posted
//     price), published by the clear that writes the same quarter's exchange
//     rows. Not saved, so a loaded game shows "—" until its first quarter
//     completes, rather than a false zero.

/// The nations operating in `mid`, by ascending entity id (deterministic).
///
/// DERIVED, because no store answers it. "Activity in a market" is grounded on
/// the two things that do exist: a building sits on a tile, and `market_for_tile`
/// resolves that tile's catchment market (the same routing `clear_markets` uses,
/// so a nation appears here exactly when its ground actually clears here). The
/// tile's owning nation comes from `tile_to_nation`. No invention, and nothing
/// that could disagree with where the goods really go.
std::vector<entity_id> nations_in_market(const world& w, entity_id mid)
{
    std::vector<entity_id> out;
    if (is_orbital_market(w, mid)) // the nations with a station round the body
    {
        for (const auto& [sid, st] : w.stations)
            if (st.node.body == mid && std::find(out.begin(), out.end(), st.owner) == out.end())
                out.push_back(st.owner);
        std::sort(out.begin(), out.end());
        return out;
    }
    for (const auto& [bid, b] : w.buildings)
    {
        (void)bid;
        // `w.buildings` is keyed by BUILDING id; the tile is a field on the
        // component. Reading the key as a tile silently matched nothing, and the
        // row rendered "No national presence." on every market.
        const entity_id tile = b.tile;
        if (tile == null_entity || market_for_tile(w, tile) != mid)
            continue;
        const auto nit = w.tile_to_nation.find(tile);
        if (nit == w.tile_to_nation.end() || nit->second == null_entity)
            continue;
        if (std::find(out.begin(), out.end(), nit->second) == out.end())
            out.push_back(nit->second);
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<nation_row_record> g_nation_rows;
market_top_record              g_market_top;

/// Sold here: the newest quarter's sale rows on @p mid in the exchange record.
/// `known` is false only when the record holds no quarter at all yet.
void sold_here(const world& w, entity_id mid, market_top_record& rec)
{
    const std::size_t n = w.exchanges.size();
    if (n == 0)
        return;
    const int quarter = w.exchanges.oldest_first(n - 1).tick;
    rec.sold_known = true;
    rec.quarter    = quarter;
    for (std::size_t k = 0; k < n; ++k)
    {
        const exchange_record& e = w.exchanges.oldest_first(n - 1 - k); // newest first
        if (e.tick != quarter)
            break; // chronological ring: an older tick ends the newest quarter
        if (e.market == mid && e.side == 0)
            rec.sold_here += e.quantity * e.unit_price;
    }
}

/// One metric: its label and its figure on ONE line (market.md § 2). The figure
/// is right-aligned to the column's edge when it fits beside the label; `slot`
/// records both baselines and whether the figure fitted, for the verify read.
void draw_metric(int slot, const char* label, bool known, float value, const char* why)
{
    g_market_top.metric_label_y[slot] = ImGui::GetCursorScreenPos().y;
    chrome::label(label); // BL-1781: a field label (STYLE.md § 4)
    ImGui::SameLine(0.0f, ImGui::GetStyle().ItemSpacing.x * 0.5f);
    g_market_top.metric_figure_y[slot] = ImGui::GetCursorScreenPos().y;
    ImGui::PushFont(font_figure()); // BL-1781: the figure face, measured as it draws
    const std::string figure = known ? fmt::credits(value) : std::string{"\xE2\x80\x94"};
    const float avail = ImGui::GetContentRegionAvail().x;
    const float fig_w = ImGui::CalcTextSize(figure.c_str()).x;
    g_market_top.metric_figure_avail[slot] = avail;
    g_market_top.metric_figure_w[slot]     = fig_w;
    if (fig_w <= avail)
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - fig_w));
    ImGui::TextUnformatted(figure.c_str()); // an em dash when there is no figure
    ImGui::PopFont();
    if (!known)
    {
        if (ImGui::BeginItemTooltip())
        {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 22.0f);
            ImGui::TextUnformatted(why);
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }
}

void draw_market_top_section(const world& w, entity_id mid, float top_h)
{
    g_nation_rows.clear();
    g_market_top        = market_top_record{};
    g_market_top.drawn  = true;
    g_market_top.market = mid;
    g_market_top.top_h  = top_h;
    sold_here(w, mid, g_market_top);
    if (const auto mit = w.markets.find(mid); mit != w.markets.end())
    {
        g_market_top.traded_known = mit->second.trade_value_known;
        g_market_top.traded_in    = mit->second.traded_in_last;
        g_market_top.traded_out   = mit->second.traded_out_last;
    }

    const float full_w = ImGui::GetContentRegionAvail().x;
    const float left_w = std::floor(full_w * 0.6f);

    // LEFT 3/5 — the nations, by full name, scrolling inside the section.
    if (ImGui::BeginChild("##market_nations", {left_w, top_h}, false))
    {
        const std::vector<entity_id> nations = nations_in_market(w, mid);
        if (nations.empty())
            ImGui::TextDisabled("No national presence.");
        const float sw = ImGui::GetFontSize() * 0.8f;
        for (const entity_id nid : nations)
        {
            nation_row_record rec;
            rec.nation = nid;
            const auto nit = w.nations.find(nid);
            rec.name = (nit != w.nations.end() && !nit->second.name.empty())
                     ? nit->second.name : std::string{"Unknown nation"};

            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const float  dy = (ImGui::GetTextLineHeight() - sw) * 0.5f;
            ImGui::GetWindowDrawList()->AddRectFilled({p0.x, p0.y + dy}, {p0.x + sw, p0.y + dy + sw},
                                                      palette::nation_colour(nid), 2.0f);
            ImGui::Dummy({sw, ImGui::GetTextLineHeight()});
            ImGui::SameLine();
            const float name_w = ImGui::GetContentRegionAvail().x;
            rec.name_avail = name_w;
            rec.elided = fit_text(text_box::table_cell, "market.nation_row", rec.name.c_str(), name_w);
            g_nation_rows.push_back(std::move(rec));
        }
    }
    ImGui::EndChild();

    ImGui::SameLine();

    // RIGHT 2/5 — the metrics, stacked, each label and figure on one line.
    if (ImGui::BeginChild("##market_metrics", {0.0f, top_h}, false))
    {
        // The exchange and trade records are the ground's: an orbital market reads its stations.
        if (is_orbital_market(w, mid))
        {
            int stations = 0;
            for (const auto& [sid, st] : w.stations)
                stations += st.node.body == mid ? 1 : 0;
            ImGui::Text("%d station%s", stations, stations == 1 ? "" : "s");
            ImGui::EndChild();
            return;
        }
        draw_metric(0, "Sold", g_market_top.sold_known, g_market_top.sold_here,
                    "Nothing has cleared yet: the exchange record holds no month.");
        ImGui::Spacing();
        // BL-1320: the trade value record, last completed quarter. Not saved,
        // so before a quarter completes there is no figure, not a zero.
        static constexpr const char* k_no_quarter = "No month completed yet";
        draw_metric(1, "In", g_market_top.traded_known, g_market_top.traded_in,
                    k_no_quarter);
        ImGui::Spacing();
        draw_metric(2, "Out", g_market_top.traded_known, g_market_top.traded_out,
                    k_no_quarter);
    }
    ImGui::EndChild();
}

// --- Close market (BL-1841; MARKETS.md § Closing a market) --------------------
// "Can I close this market, and what does it cost me?" Drawn on a market centred
// on the player's ground (held or rightfully owned); a rival's market draws none.
// Never hidden there: the press dims and its hover card names the refusal, in
// `close_market_check`'s order. Closing is destructive, so the press expands in
// place (DRILL_THROUGH.md) into what is lost and a Confirm / Cancel pair; the
// press is a TOGGLE while the confirm is open (re-pressing it folds the confirm).
// Confirm issues `corp_verb::close_market` through `pending_order_commands`.

entity_id g_close_confirm = null_entity; ///< The market whose confirm is open, or none.

void draw_close_market_row(const world& w, ui_state& s, entity_id mid)
{
    const auto mit = w.markets.find(mid);
    if (mit == w.markets.end())
        return;
    const entity_id nation = viewing_seat(w); // BL-1407: the seat IS the nation
    const entity_id centre = mit->second.centre_tile;
    const auto      held   = w.tile_to_nation.find(centre);
    const bool      ours   = w.tile_legal_owner(centre) == nation
                          || (held != w.tile_to_nation.end() && held->second == nation);
    if (centre == null_entity || !ours)
    {
        if (g_close_confirm == mid) g_close_confirm = null_entity;
        return;
    }

    std::string why;
    const corp_command_result r = close_market_check(w, nation, mid);
    if (s.spectating)
        why = "Spectating: you hold no seat.";
    else if (r == corp_command_result::rejected_not_owner)
        why = "Occupied ground: you close only markets on your own rightful ground.";
    else if (r == corp_command_result::rejected_state)
    {
        bool other = false;
        for (const auto& [id, mc] : w.markets)
            other = other || (id != mid && mc.body == mit->second.body);
        if (is_major_capital_market(w, mid))
            why = "A major nation's capital market is never closed.";
        else if (!other)
            why = "The last market on this body: its ground would have nowhere to clear.";
        else
            why = "Cargo from another body waits here: it stays open until that is sold.";
    }
    else if (r != corp_command_result::applied)
        why = "This market is gone.";
    bool pending = false;
    for (const corp_command& c : s.pending_order_commands)
        pending = pending || (c.verb == corp_verb::close_market && c.subject == mid);
    const bool enabled = why.empty() && !pending;
    if (!enabled && g_close_confirm == mid)
        g_close_confirm = null_entity;
    if (g_close_confirm != null_entity && g_close_confirm != mid)
        g_close_confirm = null_entity; // the confirm belongs to the market it was opened on

    const bool open = (g_close_confirm == mid);
    ImGui::BeginDisabled(!enabled);
    if (open)
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    if (ImGui::Button("Close market") && enabled)
        g_close_confirm = open ? null_entity : mid; // the toggle rule
    if (open)
        ImGui::PopStyleColor();
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 22.0f);
        ImGui::TextUnformatted(why.empty()
            ? "Close this market. Its shelf stock is lost, every trade to or from it is cancelled, "
              "and its ground joins the nearest remaining markets."
            : why.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    if (g_close_confirm != mid)
        return;

    // THE CONFIRM, expanded in place: what is lost, read off the world now.
    double stock = 0.0;
    for (std::size_t g = 0; g < resource_count; ++g)
        stock += static_cast<double>(mit->second.inventory[g]);
    int trades = 0;
    for (const standing_trade& t : w.trades)
        trades += (t.from_market == mid || t.to_market == mid) ? 1 : 0;
    int convoys = 0;
    for (const convoy_component& c : w.convoys)
        convoys += (c.dest_market == mid) ? 1 : 0;
    char line[256];
    std::snprintf(line, sizeof line, "Close %s? %s units of stock lost, %d trade%s cancelled",
                  market_city_name(w, mid).c_str(), fmt::abbreviate(stock).c_str(), trades,
                  trades == 1 ? "" : "s");
    std::string text = line;
    if (convoys > 0)
    {
        std::snprintf(line, sizeof line, ", %d convoy%s bound here lost", convoys, convoys == 1 ? "" : "s");
        text += line;
    }
    text += ".";
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative), "%s", text.c_str());
    ImGui::PopTextWrapPos();
    if (ImGui::Button("Confirm"))
    {
        corp_command cmd;
        cmd.corp    = viewing_seat(w); // re-pointed to the nation by app::player_command
        cmd.verb    = corp_verb::close_market;
        cmd.subject = mid;
        s.pending_order_commands.push_back(cmd);
        g_close_confirm = null_entity;
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel"))
        g_close_confirm = null_entity;
}

// --- The Goods table (BL-686) -------------------------------------------------
// "What is each good worth here, and which way is it moving?" ONE ROW PER TRADED
// GOOD: item glyph, name, price, body average price, price vs base, and an
// 8-quarter graph flattened INTO the row rather than stacked under it.
//
// WHAT IT REPLACES. The old view gave each good a name line plus a 44 px chart —
// ~72 px of column, so 3.5 goods at 1280x720 and 9 at 1920x1080 against a roster
// of ~42. It also had no direction ("now 0.63" says nothing about which way it is
// going), and nothing had ever seen past the fourth good (NR-719: the scroll hook
// aimed at the window while the list sat in a child scroller). Fixed in
// foldout_column/verify_api; the child here is named so the request can reach it.
//
// THE AXIS IS `price / base_price`. 1.0 is the good's own base, and it is exactly
// what the `v.Base` column reports, so the number and the picture cannot disagree.
//
// EACH ROW SCALES TO ITS OWN RANGE, THE 1.0 LINE KEPT IN VIEW (Ben, 2026-12-10,
// overturning the shared axis of 2026-08-29). The shared, p75-zoomed span left most
// rows a near-flat line hugging the midline or clipped at the cell edge: a graph
// a row's own movement could not be read off. Each row's window min and max,
// widened to include 1.0 and padded by max(0.05, 10% of the span), is the scale
// now (`row_graph_range`). Comparing goods' magnitudes is the `v.Base` and `2 yr`
// columns' job, which carry the exact figures; the graph carries each good's
// SHAPE and where it sits against its base. DIRECTION is carried by colour — the
// line takes the rising or falling tint from its net movement across the window —
// and by the 1.0 line, which every row still draws.
//
// THE WINDOW IS 8 QUARTERS, NOT SIX MONTHS (Ben, 2026-08-29, once the arithmetic
// was put to him): a short window is too few points to read a direction from. The
// ruling is the calendar span. `record_histories` samples once per econ tick, and a
// tick is a month (BL-1642), so 8 quarters is 24 samples - 24 of the 192 retained.

/// How many trailing samples the row graph draws: 8 quarters of monthly samples.
constexpr std::size_t k_graph_quarters = 8 * static_cast<std::size_t>(k_econ_ticks_per_quarter);

/// Mean `price[r]` across every market on `body` — the one new derivation the
/// Goods table needs (`body_average_price`). A walk the surface does itself.
float body_average_price(const world& w, entity_id body, std::size_t r)
{
    float sum = 0.0f;
    int   n   = 0;
    for (const auto& [mid, mc] : w.markets)
    {
        (void)mid;
        if (mc.body != body || mc.base_price[r] <= 0.0f)
            continue;
        sum += mc.price[r];
        ++n;
    }
    return (n > 0) ? sum / static_cast<float>(n) : 0.0f;
}

/// One row's vertical span (Ben, 2026-12-10; ledgers/market.md § 2): the window's
/// min and max of `price / base`, widened to include the 1.0 base line, padded by
/// max(0.05, 10% of the span). The table and the row's hover card both draw on it.
void row_graph_range(const std::vector<float>& price_series, float base, float& lo, float& hi)
{
    lo = 1.0f;
    hi = 1.0f;
    if (base > 0.0f)
    {
        const std::size_t n = std::min(k_graph_quarters, price_series.size());
        for (std::size_t i = price_series.size() - n; i < price_series.size(); ++i)
        {
            lo = std::min(lo, price_series[i] / base);
            hi = std::max(hi, price_series[i] / base);
        }
    }
    const float pad = std::max(0.05f, (hi - lo) * 0.1f);
    lo -= pad;
    hi += pad;
}

/// The row's inline graph: the trailing `k_graph_quarters` samples of
/// `price / base` drawn against a 1.0 baseline, on the span the caller hands in
/// (`row_graph_range`: the row's own, the 1.0 line kept in view).
///
/// Hand-drawn rather than `draw_plot` so the 1.0 line, the direction tint and the
/// newest-sample dot are drawn the same way on every row.
void draw_row_graph(const std::vector<float>& price_series, float base,
                    ImVec2 size, float lo, float hi)
{
    ImDrawList*  dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);

    const ImU32 frame_col = style::rule; // BL-1781: chrome token (STYLE.md § 3)
    const ImU32 base_col  = IM_COL32(120, 126, 142, 200);

    // The 1.0 reference — the good's own base price. Every row draws it, always
    // inside its span, so where a good sits against its base reads at a glance.
    const auto y_of = [&](float ratio) {
        const float t = (ratio - lo) / (hi - lo);
        const float c = (t < 0.0f) ? 0.0f : (t > 1.0f ? 1.0f : t);
        return p0.y + size.y * (1.0f - c);
    };
    dl->AddLine({p0.x, y_of(1.0f)}, {p0.x + size.x, y_of(1.0f)}, base_col, 1.0f);

    if (base <= 0.0f || price_series.size() < 2)
    {
        dl->AddRect(p0, {p0.x + size.x, p0.y + size.y}, frame_col, 2.0f);
        return;
    }

    const std::size_t n     = std::min(k_graph_quarters, price_series.size());
    const std::size_t first = price_series.size() - n;

    // Direction over the window, which is what the colour reports.
    const float r_first = price_series[first] / base;
    const float r_last  = price_series.back() / base;
    const ImU32 line_col =
        (r_last > r_first * 1.005f) ? IM_COL32(90, 200, 140, 255) :  // rising
        (r_last < r_first * 0.995f) ? IM_COL32(225, 120, 110, 255) : // falling
                                      IM_COL32(150, 158, 178, 255);  // flat

    ImVec2 prev{};
    for (std::size_t i = 0; i < n; ++i)
    {
        const float t = (n == 1) ? 0.0f : static_cast<float>(i) / static_cast<float>(n - 1);
        const ImVec2 pt{p0.x + size.x * t, y_of(price_series[first + i] / base)};
        if (i > 0)
            dl->AddLine(prev, pt, line_col, 1.6f);
        prev = pt;
    }
    // The newest sample gets a dot: on an 8-point line the "which end is now"
    // question is otherwise a guess.
    dl->AddCircleFilled(prev, 2.0f, line_col);
    dl->AddRect(p0, {p0.x + size.x, p0.y + size.y}, frame_col, 2.0f);
}

/// The row's item glyph (ICONS.md § 2b): the good's own silhouette, sized off the
/// font so it follows the UI scale, on the name's line.
void draw_item_glyph(resource_type res, float box)
{
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::Dummy({box, box});
    icons::item(ImGui::GetWindowDrawList(), {p0.x + box * 0.5f, p0.y + box * 0.5f}, box * 0.5f, res);
}

/// The item-glyph contact sheet (BL-1518), drawn over the whole window while the
/// verify seam asks for it. No player reaches this: it is the capture Ben reads the
/// set from, every good at the row's size and at the radii the UI scale can reach.
std::vector<item_glyph_census_record> g_item_census;

void draw_item_glyph_sheet()
{
    g_item_census.clear();
    ImDrawList*  dl   = ImGui::GetForegroundDrawList();
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    dl->AddRectFilled({0.0f, 0.0f}, size, IM_COL32(26, 28, 36, 255));

    constexpr int   cols    = 5;
    constexpr float sizes[] = {4.0f, 5.0f, 6.0f, 8.0f, 16.0f};
    const float     cell_w  = size.x / static_cast<float>(cols);
    const float     cell_h  = size.y / 11.0f;
    int n = 0;
    for (std::size_t i = 0; i < resource_count; ++i)
    {
        const resource_type res = static_cast<resource_type>(i);
        const float x = cell_w * static_cast<float>(n % cols) + 8.0f;
        const float y = cell_h * static_cast<float>(n / cols) + ui::px(4.0f);
        ++n;

        float gx = x;
        for (const float r : sizes)
        {
            icons::item(dl, {gx + r, y + ui::px(18.0f)}, r, res);
            gx += r * 2.0f + ui::px(8.0f);
        }
        dl->AddText({x, y + ui::px(38.0f)}, palette::readable_on_chrome(presentation_of(res).colour),
                    presentation_of(res).name);

        // A fingerprint of the SHAPE alone, drawn off to one side at a fixed size
        // and relative to its centre, so the check can say no two goods share one
        // without a colour or a position in it.
        const ImVec2 probe{size.x * 0.5f, size.y * 0.5f};
        const int    v0 = dl->VtxBuffer.Size;
        dl->PushClipRect({0.0f, 0.0f}, {1.0f, 1.0f}, false); // off screen: geometry only
        icons::item(dl, probe, 32.0f, res);
        dl->PopClipRect();
        std::uint64_t hash = 14695981039346656037ull;
        for (int k = v0; k < dl->VtxBuffer.Size; ++k)
        {
            const int px = static_cast<int>(std::lround((dl->VtxBuffer[k].pos.x - probe.x) * 8.0f));
            const int py = static_cast<int>(std::lround((dl->VtxBuffer[k].pos.y - probe.y) * 8.0f));
            hash = (hash ^ static_cast<std::uint32_t>(px)) * 1099511628211ull;
            hash = (hash ^ static_cast<std::uint32_t>(py)) * 1099511628211ull;
        }
        item_glyph_census_record rec;
        rec.resource = res;
        rec.name     = presentation_of(res).name;
        rec.vertices = dl->VtxBuffer.Size - v0;
        rec.shape    = hash;
        g_item_census.push_back(rec);
    }
}

/// The Goods table's sort keys (`ui_state::market_goods_sort_col`), carried as each
/// column's user id. Zero is the roster order, the table's rest.
enum goods_sort_key : int
{
    goods_sort_roster = 0,
    goods_sort_name,
    goods_sort_shelf,
    goods_sort_price,
    goods_sort_body,
    goods_sort_vs_base,
    goods_sort_change,
    goods_sort_supply, // last month's supply flow (Ben, 2026-12-10)
    goods_sort_demand, // last month's demand flow
};

/// The Shelf bar's fill (Ben, 2026-12-10; ledgers/market.md § 2): the shelf against
/// one month of demand, 0..1. With no demand a stocked shelf reads full and an empty
/// one empty — there is no month to measure it against.
float shelf_cover(float shelf, float demand)
{
    if (demand > 0.0f)
        return std::clamp(shelf / demand, 0.0f, 1.0f);
    return (shelf > 0.0f) ? 1.0f : 0.0f;
}

/// The Shelf column: a thin vertical fill bar, the exact figure and its basis on
/// hover. The bar fills from the bottom, so a column of rows reads as a level.
void draw_shelf_bar(float shelf, float demand, ImVec2 size)
{
    ImDrawList*  dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    const ImVec2 p1{p0.x + size.x, p0.y + size.y};
    dl->AddRectFilled(p0, p1, style::well_alt);
    const float fill = shelf_cover(shelf, demand);
    if (fill > 0.0f)
        dl->AddRectFilled({p0.x, p1.y - size.y * fill}, p1, style::cyan);
    dl->AddRect(p0, p1, style::rule);
    if (ImGui::IsItemHovered())
    {
        ImGui::BeginTooltip();
        ImGui::PushFont(font_figure());
        ImGui::Text("Shelf %.1f", static_cast<double>(shelf));
        ImGui::PopFont();
        if (demand > 0.0f)
            ImGui::TextDisabled("%s months of demand, at %s a month. The bar is full at one month.",
                                fmt::sig3(static_cast<double>(shelf / demand)).c_str(),
                                fmt::sig3(static_cast<double>(demand)).c_str());
        else
            ImGui::TextDisabled("No demand here last month: the bar is full while any is held.");
        ImGui::EndTooltip();
    }
}

/// What the 2 yr column sorts by: the good's move across the window the graph
/// draws, last sample over first. No window is no move.
float goods_window_change(const std::vector<float>& ser)
{
    const std::size_t n = std::min(k_graph_quarters, ser.size());
    if (n < 2)
        return 0.0f;
    const float first = ser[ser.size() - n];
    return (first > 0.0f) ? ser.back() / first - 1.0f : 0.0f;
}

/// A shelf figure: abbreviated like every large count on this column, but a shelf
/// holding less than ten shows its decimal, so a nearly bare shelf does not print
/// the same "0" as an empty one.
std::string shelf_figure(float units)
{
    if (units > 0.0f && units < 10.0f)
    {
        char buf[16];
        std::snprintf(buf, sizeof buf, "%.1f", static_cast<double>(units));
        return buf;
    }
    return fmt::abbreviate(static_cast<double>(units));
}

/// The Goods table's headings as drawn, for the check's presses and fit.
std::vector<goods_header_record> g_goods_headers;

/// The Goods table's drawn rows, refreshed every frame the table draws. See
/// `goods_row_record` in the header for why the check reads what was DRAWN.
std::vector<goods_row_record> g_goods_rows;
entity_id                     g_goods_market = null_entity;

// BL-1239: the market the Production section's door last aimed the ledger at
// lives in `ui_state::market_ledger_aimed_market` (it was a file static here),
// so the door can read it back: the aimed good highlights only on THAT market,
// and the Production row toggles the ledger shut only when it is that market.

void draw_goods_tab(const world& w, ui_state& s, entity_id body,
                    entity_id mid, const market_component& mc,
                    const market_plot_history& history, float legacy_extra_h)
{
    const auto hist_it = history.find(mid);

    g_goods_rows.clear();
    g_goods_headers.clear();
    g_goods_market = mid;

    // BL-1239: an aimed good this market does not trade has no row below, so
    // nothing would ever consume the one-shot scroll and the request would
    // stand indefinitely. Spend it here instead.
    if (s.market_ledger_aim_scroll && mid == s.market_ledger_aimed_market)
    {
        const int aim = s.market_ledger_aim_resource;
        if (aim < 0 || aim >= static_cast<int>(resource_count) ||
            mc.base_price[static_cast<std::size_t>(aim)] <= 0.0f)
            s.market_ledger_aim_scroll = false;
    }

    // ROW HEIGHT (Ben, 2026-10-13, closing the 2026-08-29 8/10/12-row comparison;
    // ledgers/market.md § 2): 0.4 x what a ten-rows-to-the-view row took BEFORE the
    // top section existed, at the same window, floored at one frame height so the
    // name and price stay legible. The old view's height is this view's plus what
    // the top section took beyond the one chip row it replaced
    // (`legacy_extra_h`), so the row is a function of the window and nothing else.
    const float avail_h   = ImGui::GetContentRegionAvail().y;
    const float legacy_h  = avail_h + legacy_extra_h;
    const float legacy_row = (legacy_h > 0.0f) ? legacy_h / 10.0f : ImGui::GetFrameHeight();
    const float row_h     = std::max(ImGui::GetFrameHeight(), 0.4f * legacy_row);
    g_market_top.legacy_row_h = legacy_row;
    g_market_top.goods_row_h  = row_h;

    // NO SHARED VERTICAL SPAN (Ben, 2026-12-10): each row's graph scales to its own
    // window, the 1.0 line kept in view (`row_graph_range`). The shared, p75-zoomed
    // span this replaced left most rows a flat line or clipped at the cell edge.

    // SCROLLS INSIDE ITS OWN TABLE, HEADINGS FROZEN: sorting is one of the things this
    // table is for, and a heading that scrolled off with the rows could not be pressed
    // from anywhere but the top. `verify.scroll_panel("market", …)` reaches this
    // scroller by name (NR-719), claimed just inside BeginTable.
    constexpr ImGuiTableFlags flags =
        ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_ScrollY
        | ImGuiTableFlags_Sortable | ImGuiTableFlags_SortTristate
        | ImGuiTableFlags_NoSavedSettings;

    // `body_average_price` is the column the design nominated as first to drop IF
    // the row will not fit — measured, not assumed (see `market_goods_show_body`).
    // Both layouts are built so the pictures can decide.
    const bool show_body = s.market_goods_show_body;
    // THE GOOD IS NAMED ON HOVER (Ben, 2026-12-10): no name column, the glyph's hover
    // names it, and the width a name column held goes to the 2 yr graph.
    const int  n_cols    = show_body ? 8 : 7;

    // TIGHT CELLS, FROM THE FONT: at eight columns the default padding is 64 px of a
    // ~300 px table, more than the name column's whole width again.
    const float em = ImGui::GetFontSize();
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {std::floor(em * 0.15f), ImGui::GetStyle().CellPadding.y});
    const bool goods_table_open = ImGui::BeginTable("##goods", n_cols, flags);
    ImGui::PopStyleVar();
    if (goods_table_open)
    {
        ui::foldout_scroll_child("##goods_scroll");

        // The rows this market trades, and each row's sort figures, ahead of the
        // columns: the fixed columns are sized off these figures.
        struct goods_row
        {
            std::size_t r        = 0;
            float       shelf    = 0.0f;
            float       body_avg = 0.0f;
            float       vs_base  = 0.0f;
            float       change   = 0.0f;
            float       supply   = 0.0f; ///< `mc.supply[r]`, last month's flow.
            float       demand   = 0.0f; ///< `mc.demand[r]`, last month's flow.
            // Every figure to three significant figures, 1000 and above
            // abbreviated (Ben, 2026-12-10; `fmt::sig3`).
            std::string price_text, body_text, vbase_text, supply_text, demand_text;
        };
        std::vector<goods_row> rows;
        rows.reserve(resource_count);
        float fig_price = 0.0f, fig_body = 0.0f, fig_vbase = 0.0f, fig_supply = 0.0f, fig_demand = 0.0f;
        ImGui::PushFont(font_figure()); // BL-1781: the figures are measured in the face they draw in
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            if (mc.base_price[r] <= 0.0f)
                continue; // good not traded at this market
            if (!s.goods_known.test(r))
                continue; // Ben, 2026-12-13: a good the player has not unlocked is not listed
            goods_row row;
            row.r        = r;
            row.shelf    = mc.inventory[r];
            row.body_avg = body_average_price(w, body, r);
            row.vs_base  = mc.price[r] / mc.base_price[r];
            row.supply   = mc.supply[r];
            row.demand   = mc.demand[r];
            if (hist_it != history.end())
                row.change = goods_window_change(hist_it->second[r].price);
            row.price_text  = fmt::sig3(static_cast<double>(mc.price[r]));
            row.body_text   = fmt::sig3(static_cast<double>(row.body_avg));
            row.vbase_text  = fmt::sig3(static_cast<double>(row.vs_base)) + "x";
            row.supply_text = fmt::sig3(static_cast<double>(row.supply));
            row.demand_text = fmt::sig3(static_cast<double>(row.demand));

            fig_price  = std::max(fig_price, ImGui::CalcTextSize(row.price_text.c_str()).x);
            fig_body   = std::max(fig_body, ImGui::CalcTextSize(row.body_text.c_str()).x);
            fig_vbase  = std::max(fig_vbase, ImGui::CalcTextSize(row.vbase_text.c_str()).x);
            fig_supply = std::max(fig_supply, ImGui::CalcTextSize(row.supply_text.c_str()).x);
            fig_demand = std::max(fig_demand, ImGui::CalcTextSize(row.demand_text.c_str()).x);
            rows.push_back(std::move(row));
        }
        ImGui::PopFont();

        // EVERY COLUMN COMES FROM THE LIVE FONT, AND THE 2 YR GRAPH TAKES WHAT IS LEFT. The
        // column host is ~380 px at 1280 and 384 px at 1920 (`shell_column_width`), so
        // what the UI scale moves is the font. Each fixed column is the wider of its
        // heading and its widest figure as they measure now, the sort arrow reserved
        // only on the sorted column, the one place it draws (the site ledger's idiom:
        // ImGui's own header reserves it on every column, which at this width costs a
        // name's worth of pixels for arrows nobody sees).
        // NR-709 is the failure this avoids: a stretch name column behind fixed
        // siblings that ate it entirely.
        const float arrow_w = std::floor(em * 0.65f + ImGui::GetStyle().FramePadding.x);
        const auto  head_w  = [&](const char* label, int uid) {
            // BL-1781: a heading is set in the label face, in capitals (STYLE.md § 5).
            ImGui::PushFont(font_label());
            const float tw = ImGui::CalcTextSize(chrome::caps(label).c_str()).x;
            ImGui::PopFont();
            return tw + (uid == s.market_goods_sort_col ? arrow_w : 0.0f);
        };
        const auto  fixed   = [&](const char* label, int uid, float fig) {
            return std::ceil(std::max(head_w(label, uid), fig)) + 1.0f;
        };

        constexpr ImGuiTableColumnFlags num =
            ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_PreferSortDescending;
        // THE SHELF IS A THIN BAR LEFT OF THE GOOD (Ben, 2026-12-10): the shelf against
        // one month of demand, the figure on hover. It draws no heading label - a
        // label would be wider than the bar - but its heading still presses to sort.
        const float bar_w = std::max(ui::px(4.0f), std::floor(em * 0.35f));
        ImGui::TableSetupColumn("Shelf", num, bar_w, goods_sort_shelf);
        // The glyph's heading draws no label and sorts by name.
        ImGui::TableSetupColumn("##g", ImGuiTableColumnFlags_WidthFixed, em, goods_sort_name);
        ImGui::TableSetupColumn("Price", num, fixed("Price", goods_sort_price, fig_price), goods_sort_price);
        if (show_body)
            ImGui::TableSetupColumn("Body", num, fixed("Body", goods_sort_body, fig_body), goods_sort_body);
        ImGui::TableSetupColumn("v.Base", num, fixed("v.Base", goods_sort_vs_base, fig_vbase), goods_sort_vs_base);
        ImGui::TableSetupColumn("Supply", num, fixed("Supply", goods_sort_supply, fig_supply), goods_sort_supply);
        ImGui::TableSetupColumn("Demand", num, fixed("Demand", goods_sort_demand, fig_demand), goods_sort_demand);
        // The graph takes what is left, never less than its heading.
        ImGui::TableSetupColumn("2 yr", ImGuiTableColumnFlags_WidthStretch | ImGuiTableColumnFlags_PreferSortDescending,
                                1.0f, goods_sort_change);
        ImGui::TableSetupScrollFreeze(0, 1);

        // The headings by hand: ImGui's header item keeps the press, the hover and the
        // sorted column's arrow, the label is drawn whole beside it, and each one's press
        // point and fit are published for the check.
        ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
        ImGui::PushFont(font_label()); // BL-1781: headings in the label face, capitals, mute
        for (int ci = 0; ci < n_cols; ++ci)
        {
            if (!ImGui::TableSetColumnIndex(ci))
                continue;
            const char*  name = ImGui::TableGetColumnName(ci);
            const float  have = ImGui::GetContentRegionAvail().x;
            const ImVec2 at   = ImGui::GetCursorScreenPos();
            char id[24];
            std::snprintf(id, sizeof id, "##goods_hdr%d", ci);
            ImGui::TableHeader(id);
            // The Shelf bar (column 0) and the glyph (column 1) draw no label.
            const bool labelled = (ci > 1);
            if (labelled)
                ImGui::GetWindowDrawList()->AddText(at, style::mute, chrome::caps(name).c_str());
            else if (ci == 0 && ImGui::IsItemHovered())
                ImGui::SetTooltip("Shelf: stock against one month of demand. Press to sort.");
            else if (ci == 1 && ImGui::IsItemHovered())
                ImGui::SetTooltip("Good: press to sort by name.");
            const ImVec2 rmin = ImGui::GetItemRectMin();
            const ImVec2 rmax = ImGui::GetItemRectMax();
            goods_header_record h;
            h.name = name;
            h.x    = (rmin.x + rmax.x) * 0.5f;
            h.y    = (rmin.y + rmax.y) * 0.5f;
            // An unlabelled heading needs nothing beside it.
            h.need = (ci <= 1) ? 0.0f
                   : head_w(name, (ImGui::TableGetColumnFlags(ci) & ImGuiTableColumnFlags_IsSorted) ? s.market_goods_sort_col : -1);
            h.have = have;
            g_goods_headers.push_back(std::move(h));
        }
        ImGui::PopFont();

        if (ImGuiTableSortSpecs* specs = ImGui::TableGetSortSpecs(); specs && specs->SpecsDirty)
        {
            s.market_goods_sort_col  = (specs->SpecsCount > 0)
                ? static_cast<int>(specs->Specs[0].ColumnUserID) : static_cast<int>(goods_sort_roster);
            s.market_goods_sort_desc = specs->SpecsCount > 0
                && specs->Specs[0].SortDirection == ImGuiSortDirection_Descending;
            specs->SpecsDirty = false;
        }

        // Sorted every frame against the live figures, every tie broken by the roster
        // order, so a row moves when its figure does and two equal rows never swap.
        const int  sort_col = s.market_goods_sort_col;
        const bool desc     = s.market_goods_sort_desc;
        if (sort_col != goods_sort_roster)
        {
            const auto key = [&](const goods_row& row) -> float {
                switch (sort_col)
                {
                    case goods_sort_shelf:   return row.shelf;
                    case goods_sort_price:   return mc.price[row.r];
                    case goods_sort_body:    return row.body_avg;
                    case goods_sort_vs_base: return row.vs_base;
                    case goods_sort_change:  return row.change;
                    case goods_sort_supply:  return row.supply;
                    case goods_sort_demand:  return row.demand;
                    default:                 return 0.0f;
                }
            };
            std::sort(rows.begin(), rows.end(), [&](const goods_row& x, const goods_row& y) {
                if (sort_col == goods_sort_name)
                {
                    const int c = std::strcmp(presentation_of(static_cast<resource_type>(x.r)).name,
                                              presentation_of(static_cast<resource_type>(y.r)).name);
                    if (c != 0)
                        return desc ? c > 0 : c < 0;
                }
                else if (const float kx = key(x), ky = key(y); kx != ky)
                    return desc ? kx > ky : kx < ky;
                return x.r < y.r;
            });
        }

        for (const goods_row& row : rows)
        {
            const std::size_t r = row.r;
            ImGui::PushID(static_cast<int>(r));
            ImGui::TableNextRow(ImGuiTableRowFlags_None, row_h);

            const resource_presentation& rp =
                presentation_of(static_cast<resource_type>(r));

            ImGui::TableSetColumnIndex(0);
            // BL-1239: the good a Production-section door aimed at — the
            // row is washed and, once, scrolled into view, which is what
            // "aimed at that good" means in a view listing every good.
            if (mid == s.market_ledger_aimed_market &&
                s.market_ledger_aim_resource == static_cast<int>(r))
            {
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, // BL-1781: selected-row tint (STYLE.md § 5)
                                       style::alpha(style::amber, style::row_select_tint));
                if (s.market_ledger_aim_scroll)
                {
                    ImGui::SetScrollHereY(0.5f);
                    s.market_ledger_aim_scroll = false;
                }
            }
            // THE SHELF (ledgers/market.md § 2): what this market holds of the good,
            // as a bar against one month of demand, the figure on hover.
            draw_shelf_bar(row.shelf, row.demand,
                           {ImGui::GetContentRegionAvail().x, std::max(em * 0.45f, row_h - em * 0.22f)});

            ImGui::TableSetColumnIndex(1);
            draw_item_glyph(static_cast<resource_type>(r), em);
            // The good's name lives here, on hover (Ben, 2026-12-10).
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", rp.name);

            int col = 2;
            ImGui::PushFont(font_figure()); // BL-1781: Price..Demand are figure columns
            ImGui::TableSetColumnIndex(col++);
            ImGui::TextUnformatted(row.price_text.c_str());

            if (show_body)
            {
                ImGui::TableSetColumnIndex(col++);
                ImGui::TextDisabled("%s", row.body_text.c_str());
            }

            ImGui::TableSetColumnIndex(col++);
            // The number carries direction too, in the same tints the graph
            // uses, so colour means one thing across the whole row.
            const ImU32 vb_col =
                (row.vs_base > 1.005f) ? IM_COL32(90, 200, 140, 255) :
                (row.vs_base < 0.995f) ? IM_COL32(225, 120, 110, 255) :
                                         IM_COL32(150, 158, 178, 255);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(vb_col), "%s", row.vbase_text.c_str());

            // SUPPLY AND DEMAND (Ben, 2026-12-10): last month's flow through this
            // market. A zero is dimmed, so the eye finds what actually moves.
            ImGui::TableSetColumnIndex(col++);
            if (row.supply > 0.0f)
                ImGui::TextUnformatted(row.supply_text.c_str());
            else
                ImGui::TextDisabled("%s", row.supply_text.c_str());
            ImGui::TableSetColumnIndex(col++);
            if (row.demand > 0.0f)
                ImGui::TextUnformatted(row.demand_text.c_str());
            else
                ImGui::TextDisabled("%s", row.demand_text.c_str());
            ImGui::PopFont();

            ImGui::TableSetColumnIndex(col);
            const float gw = ImGui::GetContentRegionAvail().x;
            const float gh = std::max(em * 0.45f, row_h - em * 0.22f);
            int samples = 0;
            if (hist_it != history.end())
            {
                const std::vector<float>& ser = hist_it->second[r].price;
                samples = static_cast<int>(std::min(k_graph_quarters, ser.size()));
                float lo = 0.0f, hi = 0.0f;
                row_graph_range(ser, mc.base_price[r], lo, hi);
                draw_row_graph(ser, mc.base_price[r], {gw, gh}, lo, hi);
            }
            else
                ImGui::TextDisabled("-");

            goods_row_record rec;
            rec.resource    = static_cast<resource_type>(r);
            rec.name        = rp.name;
            rec.shelf       = row.shelf;
            rec.price       = mc.price[r];
            rec.base_price  = mc.base_price[r];
            rec.body_avg    = row.body_avg;
            rec.vs_base     = row.vs_base;
            rec.change      = row.change;
            rec.supply      = row.supply;
            rec.demand      = row.demand;
            rec.samples     = samples;
            rec.name_avail  = 0.0f; // no name column: the glyph's hover names the good
            rec.name_needed = 0.0f;
            g_goods_rows.push_back(rec);

            ImGui::PopID();
        }
        if (rows.empty())
        {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(n_cols - 1);
            ImGui::TextDisabled("No tradeable goods at this market.");
        }
        ImGui::EndTable();
    }
}

} // namespace

void draw_market_good_row_card(const world& w, entity_id market, resource_type good,
                               const market_plot_history* history)
{
    const auto mit = w.markets.find(market);
    const auto oit = w.orbital_markets.find(market); // an orbital market goes by its body's id
    const std::size_t r = static_cast<std::size_t>(good);
    const market_component* at = mit != w.markets.end()          ? &mit->second
                               : oit != w.orbital_markets.end() ? &oit->second
                                                                : nullptr;
    if (at == nullptr || at->base_price[r] <= 0.0f)
    {
        ImGui::TextDisabled("Not traded at this market.");
        return;
    }
    const market_component& mc = *at;
    const float em      = ImGui::GetFontSize();
    const float vs_base = mc.price[r] / mc.base_price[r];
    const auto body = w.bodies.find(market);
    ImGui::TextUnformatted(mit == w.markets.end() && body != w.bodies.end() ? (body->second.name + " orbital market").c_str()
                                                                            : market_city_name(w, market).c_str());
    // The Goods table's columns, in its order (ledgers/market.md § 2): the Shelf bar,
    // glyph, Good, Price, Body, v.Base, Supply, Demand, 2 yr.
    constexpr int k_card_cols = 9;
    if (!ImGui::BeginTable("##good_row_card", k_card_cols, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoSavedSettings))
        return;
    for (const char* h : {"", "", "Good", "Price", "Body", "v.Base", "Supply", "Demand", "2 yr"})
        ImGui::TableSetupColumn(h);
    ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
    ImGui::PushFont(font_label());
    for (int ci = 2; ci < k_card_cols; ++ci)
    {
        ImGui::TableSetColumnIndex(ci);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(style::mute), "%s",
                           chrome::caps(ImGui::TableGetColumnName(ci)).c_str());
    }
    ImGui::PopFont();
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    draw_shelf_bar(mc.inventory[r], mc.demand[r], {std::max(ui::px(4.0f), std::floor(em * 0.35f)), em});
    ImGui::TableSetColumnIndex(1);
    draw_item_glyph(good, em);
    ImGui::TableSetColumnIndex(2);
    const resource_presentation& rp = presentation_of(good);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::readable_on_chrome(rp.colour)), "%s", rp.name);
    ImGui::PushFont(font_figure());
    ImGui::TableSetColumnIndex(3);
    ImGui::TextUnformatted(fmt::sig3(static_cast<double>(mc.price[r])).c_str());
    ImGui::TableSetColumnIndex(4);
    ImGui::TextDisabled("%s", fmt::sig3(static_cast<double>(body_average_price(w, mc.body, r))).c_str());
    ImGui::TableSetColumnIndex(5);
    const ImU32 vb_col = (vs_base > 1.005f) ? IM_COL32(90, 200, 140, 255)
                       : (vs_base < 0.995f) ? IM_COL32(225, 120, 110, 255)
                                            : IM_COL32(150, 158, 178, 255);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(vb_col), "%sx", fmt::sig3(static_cast<double>(vs_base)).c_str());
    for (const float flow : {mc.supply[r], mc.demand[r]})
    {
        ImGui::TableNextColumn();
        if (flow > 0.0f)
            ImGui::TextUnformatted(fmt::sig3(static_cast<double>(flow)).c_str());
        else
            ImGui::TextDisabled("%s", fmt::sig3(static_cast<double>(flow)).c_str());
    }
    ImGui::PopFont();
    ImGui::TableSetColumnIndex(8);
    const std::vector<float>* ser = nullptr;
    if (history != nullptr)
        if (const auto hit = history->find(market); hit != history->end())
            ser = &hit->second[r].price;
    if (ser != nullptr && ser->size() >= 2)
    {
        // The row's own scale, as the table draws it.
        float lo = 0.0f, hi = 0.0f;
        row_graph_range(*ser, mc.base_price[r], lo, hi);
        draw_row_graph(*ser, mc.base_price[r], {em * 3.2f, em * 0.9f}, lo, hi);
    }
    else
        ImGui::TextDisabled("-");
    ImGui::EndTable();
    // A card is not hoverable, so the Shelf bar's figure and basis are printed here.
    if (mc.demand[r] > 0.0f)
        ImGui::TextDisabled("Shelf %s, %s months of demand.", shelf_figure(mc.inventory[r]).c_str(),
                            fmt::sig3(static_cast<double>(mc.inventory[r] / mc.demand[r])).c_str());
    else
        ImGui::TextDisabled("Shelf %s, no demand last month.", shelf_figure(mc.inventory[r]).c_str());
}

void open_market_ledger_at_good(ui_state& s, entity_id market, resource_type good)
{
    const int gi = static_cast<int>(good);
    if (s.show_market_ledger && s.market_ledger_view == 0 && s.market_ledger_aimed_market == market
        && s.market_ledger_aim_resource == gi)
    {
        s.show_market_ledger = false; // the toggle rule: the door already stands open here
        return;
    }
    close_all_panels(s);
    s.show_market_ledger         = true;
    s.market_ledger_view         = 0;
    s.market_ledger_aim_market   = market;
    s.market_ledger_aim_resource = gi;
    s.market_ledger_aim_scroll   = true;
}

const std::vector<goods_row_record>&   goods_rows()   { return g_goods_rows; }
entity_id                              goods_market() { return g_goods_market; }
const std::vector<nation_row_record>&  nation_rows()  { return g_nation_rows; }
const market_top_record&               market_top()   { return g_market_top; }
const std::vector<item_glyph_census_record>& item_glyph_census() { return g_item_census; }
const std::vector<goods_header_record>& goods_headers() { return g_goods_headers; }

const std::vector<trade_row_record>&       my_trades()          { return g_my_trades; }
const std::vector<trade_row_record>&       market_trades()      { return g_market_trades; }
bool                                       market_trades_open() { return g_market_trades_open; }
const std::vector<potential_trade_record>& potential_trades()   { return g_potential; }
float                                      potential_trade_points() { return g_potential_points; }
const std::vector<exchange_row_record>&    exchange_rows()      { return g_exchanges; }
const trade_points_record&                 trade_points_read()  { return g_points; }
entity_id                                  trades_market()      { return g_trades_market; }

void draw_market_ledger(world& w, const recipe_registry& reg, ui_state& s,
                        const market_plot_history& history, bool& open)
{
    // BL-1925: the Rockets tab publishes only what this frame draws, and its canvas
    // takeover does not outlive the tab.
    s.rocket.trade = {};
    if ((!open || s.market_ledger_view != 2) && s.expanded.surface == detail_surface::rocket_trip)
        ui::fold(s);

    // Every path that does not draw the Trades tab drops its records, so a
    // closed, collapsed or empty ledger never reads as this frame's Trades tab.
    if (!open)
    {
        clear_trade_records();
        return;
    }

    if (s.verify_item_glyph_sheet)
        draw_item_glyph_sheet();

    // Re-hosted into the shell fold-out column (BL-122); closed via the nav rail.
    if (!ui::foldout_begin("Market Ledger"))
    {
        clear_trade_records();
        ui::foldout_end();
        return;
    }
    // The column's whole content height, measured before anything is drawn —
    // the top section's 2/7 is a share of this (BL-1317).
    const float column_h = ImGui::GetContentRegionAvail().y;

    if (w.markets.empty() && w.orbital_markets.empty())
    {
        clear_trade_records();
        ImGui::TextDisabled("No markets.");
        ui::foldout_end();
        return;
    }

    // --- Body selector ---
    // Collect distinct bodies that have at least one market.
    std::vector<entity_id> bodies;
    for (const auto& [mid, mc] : w.markets)
    {
        if (std::find(bodies.begin(), bodies.end(), mc.body) == bodies.end())
            bodies.push_back(mc.body);
    }
    for (const auto& [bid, mc] : w.orbital_markets) // a body may have a market in orbit and none on its ground
        if (std::find(bodies.begin(), bodies.end(), bid) == bodies.end())
            bodies.push_back(bid);
    std::sort(bodies.begin(), bodies.end());

    static entity_id selected_body        = null_entity;
    static entity_id last_seen_selection  = null_entity;

    // Selecting a market elsewhere (canvas click / Selection element) routes
    // here (BL-159): when the player's current selection is a market that
    // differs from the one we last picked up, jump the body/market selectors
    // to it. `last_seen_selection` guards this so the player can still browse
    // away with the combos afterward without being yanked back every frame.
    entity_id pending_focus_market = null_entity;
    // An explicit aim (the market Selection card's Trades door) wins even when
    // the selection itself has not changed since the ledger last looked.
    if (s.market_ledger_focus != null_entity)
    {
        const auto fit = w.markets.find(s.market_ledger_focus);
        if (fit != w.markets.end())
        {
            selected_body        = fit->second.body;
            pending_focus_market = s.market_ledger_focus;
        }
        else if (w.orbital_markets.count(s.market_ledger_focus) != 0) // named by its body
        {
            selected_body        = s.market_ledger_focus;
            pending_focus_market = s.market_ledger_focus;
        }
        last_seen_selection   = s.selected_entity;
        s.market_ledger_focus = null_entity; // consume the request
    }
    else if (s.selected_entity != last_seen_selection)
    {
        last_seen_selection = s.selected_entity;
        const auto fit = w.markets.find(s.selected_entity);
        if (fit != w.markets.end())
        {
            selected_body        = fit->second.body;
            pending_focus_market = s.selected_entity;
        }
    }

    // BL-1239: the tile element's Production section aims the ledger through a
    // one-shot field rather than a selection, so the tile stays selected behind
    // the door. Consumed here, the same jump the selection route makes.
    if (s.market_ledger_aim_market != null_entity)
    {
        const auto fit = w.markets.find(s.market_ledger_aim_market);
        if (fit != w.markets.end())
        {
            selected_body        = fit->second.body;
            pending_focus_market = s.market_ledger_aim_market;
            s.market_ledger_aimed_market = s.market_ledger_aim_market;
        }
        else if (w.orbital_markets.count(s.market_ledger_aim_market) != 0) // named by its body
        {
            selected_body                = s.market_ledger_aim_market;
            pending_focus_market         = s.market_ledger_aim_market;
            s.market_ledger_aimed_market = s.market_ledger_aim_market;
        }
        s.market_ledger_aim_market = null_entity;
    }

    if (selected_body == null_entity || w.bodies.find(selected_body) == w.bodies.end())
        selected_body = (w.home_body != null_entity && w.bodies.count(w.home_body))
                        ? w.home_body : bodies.front();

    const std::string body_preview = body_label(w, selected_body);
    if (ImGui::BeginCombo("Body", body_preview.c_str()))
    {
        for (entity_id bid : bodies)
        {
            const bool sel = (bid == selected_body);
            if (ImGui::Selectable(body_label(w, bid).c_str(), sel))
                selected_body = bid;
            if (sel)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }

    ImGui::Separator();

    const std::vector<entity_id> body_markets = markets_on_body(w, selected_body);
    if (body_markets.empty())
    {
        clear_trade_records();
        ImGui::TextDisabled("No markets on this body.");
        ui::foldout_end();
        return;
    }

    // --- Market / city selector (cascades from the body) ---
    static entity_id selected_market = null_entity;
    if (pending_focus_market != null_entity &&
        std::find(body_markets.begin(), body_markets.end(), pending_focus_market) != body_markets.end())
    {
        selected_market = pending_focus_market;
    }
    pending_focus_market = null_entity;
    if (selected_market == null_entity ||
        std::find(body_markets.begin(), body_markets.end(), selected_market) == body_markets.end())
        selected_market = body_markets.front();

    // Under its body's name in the combo above, the orbital market is just "Orbital".
    const auto market_row = [&w](entity_id mid) {
        return is_orbital_market(w, mid) ? std::string{"Orbital"} : market_city_name(w, mid);
    };
    const std::string mkt_preview = market_row(selected_market);
    if (ImGui::BeginCombo("Market", mkt_preview.c_str()))
    {
        // Orbital heads the list, over the cities; the first city is still what opens.
        std::vector<entity_id> rows = body_markets;
        if (is_orbital_market(w, rows.back()))
            std::rotate(rows.begin(), rows.end() - 1, rows.end());
        for (entity_id mid : rows)
        {
            const bool sel = (mid == selected_market);
            if (ImGui::Selectable(market_row(mid).c_str(), sel))
                selected_market = mid;
            if (sel)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }

    ImGui::Separator();

    const market_component* shown = trade_market_at(w, selected_market);
    if (shown == nullptr)
    {
        clear_trade_records();
        ui::foldout_end();
        return;
    }
    const market_component& mc = *shown;
    const bool orbital = is_orbital_market(w, selected_market);

    // --- The market's top section (BL-1317) ---------------------------------
    // BELOW the selectors, ABOVE the tab strip: it qualifies the market the
    // combos just chose, before the tabs ask a question about it.
    //
    // AS TALL AS ITS CONTENT, NO TALLER (Ben, 2026-11-19: "the market ledger also
    // reserves too much space for information about the markets, the 'Goods' and
    // 'Trades' tabs should be higher up"). It was a fixed 2/7 of the column, most of
    // it empty under three metric lines. Now: the taller of the three metric lines
    // and the nations list, the list showing at most four rows and scrolling inside
    // the section past that. The Goods rows are unmoved by this - they size off the
    // window through `legacy_extra_h` below - so the tabs simply gain the room.
    const float line_h    = ImGui::GetTextLineHeightWithSpacing();
    const float spacing_y = ImGui::GetStyle().ItemSpacing.y;
    const float metrics_h = 3.0f * line_h + 2.0f * spacing_y; // three lines, two Spacing()s
    const int   n_nations = static_cast<int>(nations_in_market(w, selected_market).size());
    const float nations_h = static_cast<float>(std::clamp(n_nations, 1, 4)) * line_h;
    const float top_h     = std::ceil(std::max(metrics_h, nations_h));
    draw_market_top_section(w, selected_market, top_h);
    g_market_top.column_h = column_h;
    ImGui::Separator();
    // BL-1841: the Close market press, on a market centred on the player's ground.
    // What it takes is added to the legacy height below, so the Goods rows keep the
    // height the window gives them whether the press is drawn or not.
    float close_h = 0.0f;
    {
        const float before = ImGui::GetCursorPosY();
        draw_close_market_row(w, s, selected_market);
        if (ImGui::GetCursorPosY() > before)
            ImGui::Separator();
        close_h = ImGui::GetCursorPosY() - before;
    }
    // What the section took beyond the one chip row it replaced (a chip was
    // font + 4 px high); the Goods rows are sized against the view as it was.
    const float legacy_extra_h = top_h - (ImGui::GetFontSize() + ui::px(4.0f)) + close_h;

    // --- View tabs -----------------------------------------------------------
    // GOODS (the reworked Prices view, BL-686) and TRADES. Convoys has LEFT for
    // its own rail slot (BL-689): it was never a market question, and the
    // flattening needed the column's full height.
    //
    // THE SECOND TAB IS "Trades", NOT "Sell Orders" (Ben, 2026-08-29). The word
    // carries the widening it was renamed for: a sell order is one direction and
    // one actor, a trade is a position either way round held by anyone in the
    // market — plus, now that the clearing tick retains a per-exchange record,
    // one that has already happened.
    ui::nav_button("Goods",  0, s.market_ledger_view, &open);
    // Trade points move goods by road and sea; only rockets reach an orbital market, so it
    // has no Trades tab and opens on Goods.
    if (!orbital)
    {
        ImGui::SameLine();
        ui::nav_button("Trades", 1, s.market_ledger_view, &open);
    }
    else if (s.market_ledger_view == 1)
        s.market_ledger_view = 0;
    // BL-1925 (market.md § Rockets): trade between the player's own Launchpads. It reads
    // the whole nation, not the market picked above.
    ImGui::SameLine();
    ui::nav_button("Rockets", 2, s.market_ledger_view, &open);
    {
        const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
        s.rocket.trade.tab.label  = "Rockets";
        s.rocket.trade.tab.x      = (mn.x + mx.x) * 0.5f;
        s.rocket.trade.tab.y      = (mn.y + mx.y) * 0.5f;
        s.rocket.trade.tab.active = s.market_ledger_view == 2;
    }
    if (s.market_ledger_view < 0 || s.market_ledger_view > 2) // from a verify hook
        s.market_ledger_view = 0;
    ImGui::Separator();
    ImGui::Spacing();

    // The trade press's answer belongs to the market and tab it was given on.
    static entity_id msg_market = null_entity;
    static int       msg_view   = -1;
    if (msg_market != selected_market || msg_view != s.market_ledger_view)
    {
        msg_market = selected_market;
        msg_view   = s.market_ledger_view;
        s.trade_message.clear();
    }

    if (s.market_ledger_view == 1)
    {
        draw_trades_tab(w, reg, s, selected_body, selected_market);
        ui::foldout_end();
        return;
    }
    // The Trades tab was not on screen; its records must not read as this frame's.
    clear_trade_records();

    if (s.market_ledger_view == 2)
    {
        draw_rocket_trade_tab(w, reg, s);
        ui::foldout_end();
        return;
    }

    draw_goods_tab(w, s, selected_body, selected_market, mc, history, legacy_extra_h);

    ui::foldout_end();
}

} // namespace ui
