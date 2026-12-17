// market_found_harness — BL-1841 (markets found and close; MARKETS.md § Markets are
// founded and closed, § Market centres and seeding).
//
// ON THE APP'S OWN START WORLD (`build_app_start_world`, harness_params.hpp), per seed:
//
//   R1  every living MAJOR nation's capital tile holds a standing market at the
//       handoff, and it reads as a major's capital market; the generation folds
//       still conserve goods and route every folded tile to its absorber.
//
// On the FIRST seed only (the rows are about the verbs, not the seed):
//
//   R2  found_market applies on a Town-or-larger centre on the actor's own ground
//       for a RIVAL nation (not the seat); the new market wins its own centre
//       tile, is priced like a carve market, and the materials leave the shelves.
//       It is refused, mutating nothing (the state hash unchanged), on a village,
//       on foreign ground, on a tile already holding a market, and with short
//       shelves.
//   R3  close_market loses the shelf stock (every other shelf untouched), cancels
//       the trades to and from it (an unrelated trade survives), and re-routes
//       its tiles: each tile that cleared in it now clears in a standing market,
//       the catchment raster agreeing with the full scan, and every other tile
//       clears where it did. Refused, mutating nothing, on another nation's market
//       and on a major's capital market.
//   R4  the world with one founded and one closed market saves and loads to the
//       same state hash, the same carve pricing and the same market set, and
//       re-saves to the same bytes; a v111 stream (no carve pricing section) still
//       loads, with no carve pricing.
//
// Build:  bash tools/verify/build_lua_harness.sh market_found_harness
// Run:    ./build_gen/verify/market_found_harness.exe [--seeds a,b,c]
//         (default: every seed of docs/generation/seed_library.json; par_seeds.sh
//          shards it: bash tools/verify/par_seeds.sh market_found_harness)

#include "scripting/lua_state.hpp"
#include "harness_params.hpp"
#include "world/components.hpp"
#include "world/corp_command.hpp"
#include "world/market_clearing.hpp"
#include "world/market_found.hpp"
#include "world/space_convoy.hpp"
#include "world/war.hpp"
#include "world/world.hpp"
#include "world/world_save.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

int g_checks = 0;
int g_fail   = 0;

void check(bool ok, const char* id, const std::string& what)
{
    ++g_checks;
    std::printf("%s  %s  %s\n", ok ? "PASS" : "FAIL", id, what.c_str());
    if (!ok) ++g_fail;
    std::fflush(stdout);
}

std::vector<std::uint32_t> library_seeds(const char* path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string text = ss.str();
    std::vector<std::uint32_t> out;
    std::size_t pos = text.find("\"seeds\"");
    if (pos == std::string::npos) return out;
    const std::string key = "\"seed\"";
    while ((pos = text.find(key, pos)) != std::string::npos)
    {
        pos += key.size();
        std::size_t p = pos;
        while (p < text.size() && (text[p] == ' ' || text[p] == ':' || text[p] == '\t')) ++p;
        if (p < text.size() && text[p] >= '0' && text[p] <= '9')
            out.push_back(static_cast<std::uint32_t>(std::strtoul(text.c_str() + p, nullptr, 10)));
    }
    return out;
}

std::vector<std::uint32_t> parse_seed_list(const std::string& s)
{
    std::vector<std::uint32_t> out;
    std::stringstream ss(s);
    std::string tok;
    while (std::getline(ss, tok, ','))
        if (!tok.empty())
            out.push_back(static_cast<std::uint32_t>(std::strtoul(tok.c_str(), nullptr, 10)));
    return out;
}

std::string fmt(const char* f, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}

std::vector<entity_id> sorted_keys_nations(const world& w)
{
    std::vector<entity_id> v;
    for (const auto& [id, nc] : w.nations) { (void)nc; v.push_back(id); }
    std::sort(v.begin(), v.end());
    return v;
}

std::vector<entity_id> sorted_centres(const world& w)
{
    std::vector<entity_id> v;
    for (const auto& [id, pc] : w.population_centres) { (void)pc; v.push_back(id); }
    std::sort(v.begin(), v.end());
    return v;
}

std::vector<entity_id> sorted_markets(const world& w)
{
    std::vector<entity_id> v;
    for (const auto& [id, mc] : w.markets) { (void)mc; v.push_back(id); }
    std::sort(v.begin(), v.end());
    return v;
}

entity_id owner_of(const world& w, entity_id tile)
{
    const auto it = w.tile_to_nation.find(tile);
    return it != w.tile_to_nation.end() ? it->second : null_entity;
}

bool market_on_tile(const world& w, entity_id tile)
{
    for (const auto& [mid, mc] : w.markets) { (void)mid; if (mc.centre_tile == tile) return true; }
    return false;
}

std::uint64_t hash_of(const world& w) { return w.state_hash(0); }

corp_command found_cmd(entity_id actor, entity_id centre)
{
    corp_command c;
    c.corp    = actor;
    c.verb    = corp_verb::found_market;
    c.subject = centre;
    return c;
}

corp_command close_cmd(entity_id actor, entity_id market)
{
    corp_command c;
    c.corp    = actor;
    c.verb    = corp_verb::close_market;
    c.subject = market;
    return c;
}

/// A refusal must be the named code and must mutate nothing.
void expect_refused(world& w, const recipe_registry& reg, const corp_command& c,
                    corp_command_result want, const char* id, const char* what)
{
    const std::uint64_t h0 = hash_of(w);
    const std::size_t m0 = w.markets.size(), t0 = w.trades.size();
    const corp_command_result r = apply_corp_command(w, reg, c);
    check(r == want && hash_of(w) == h0 && w.markets.size() == m0 && w.trades.size() == t0, id,
          fmt("%s: result %d (want %d), state hash %s", what, static_cast<int>(r), static_cast<int>(want),
              hash_of(w) == h0 ? "unchanged" : "MOVED"));
}

/// Stage @p nation's shelves and purse so the founding's goods are there to buy.
void stage_founding_funds(world& w, entity_id nation)
{
    const std::array<float, resource_count> g = found_market_goods();
    const std::vector<entity_id> mids = corp_markets(w, nation);
    if (mids.empty()) return;
    market_component& m = w.markets.at(mids.front());
    for (std::size_t r = 0; r < resource_count; ++r)
        if (g[r] > 0.0f)
        {
            const float have = corp_shelf_stock(w, nation, r);
            if (have < g[r] + 1.0f) m.inventory[r] += g[r] + 1.0f - have;
        }
    w.nations.at(nation).treasury += 100000.0f;
}

/// Every tile of @p body routed, raster order.
std::vector<entity_id> route_all(world& w, entity_id body, bool scan)
{
    std::vector<entity_id> out;
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end()) return out;
    std::vector<std::pair<int, entity_id>> tiles;
    for (const auto& [tid, tc] : w.tiles)
        if (tc.body == body)
            tiles.emplace_back(tc.grid_y * bit->second.grid_width + tc.grid_x, tid);
    std::sort(tiles.begin(), tiles.end());
    if (!scan)
    {
        for (const auto& [idx, tid] : tiles)
        {
            (void)idx;
            out.push_back(market_for_tile(w, tid));
        }
        return out;
    }
    // The independent path, built ONCE: the serial reference field (what
    // market_for_tile_scan reads one tile off), with its fallback for an unreached cell.
    int gw = 0, gh = 0;
    const std::vector<entity_id> field = market_catchment_field_reference(w, body, gw, gh);
    entity_id lowest = null_entity;
    for (const auto& [mid, mc] : w.markets)
        if (mc.body == body && (lowest == null_entity || mid < lowest)) lowest = mid;
    for (const auto& [idx, tid] : tiles)
    {
        (void)tid;
        const entity_id r = (idx >= 0 && static_cast<std::size_t>(idx) < field.size()) ? field[static_cast<std::size_t>(idx)]
                                                                                       : null_entity;
        out.push_back(r != null_entity ? r : lowest);
    }
    return out;
}

// ---------------------------------------------------------------------------
// R1
// ---------------------------------------------------------------------------
void row_r1(std::uint32_t seed, const app_start_world& s)
{
    const world& w = s.w;
    int majors = 0, held = 0;
    std::string missing;
    for (const entity_id nid : sorted_keys_nations(w))
    {
        const nation_component& nc = w.nations.at(nid);
        if (!nc.is_major || nc.ended) continue;
        ++majors;
        bool ok = false;
        for (const entity_id mid : sorted_markets(w))
            if (w.markets.at(mid).centre_tile == nc.capital_tile && is_major_capital_market(w, mid))
            {
                ok = true;
                break;
            }
        if (ok) ++held;
        else missing += fmt(" %u", nid);
    }
    check(majors > 0 && held == majors, "R1",
          fmt("seed %u: %d of %d majors' capital tiles hold a market%s%s", seed, held, majors,
              missing.empty() ? "" : "; missing:", missing.c_str()));
    check(std::abs(s.report.market_fold_goods_after - s.report.market_fold_goods_before)
              <= 1e-3 * std::max(1.0, std::abs(s.report.market_fold_goods_before)),
          "R1",
          fmt("seed %u: the generation folds conserve goods (%.3f -> %.3f)", seed,
              s.report.market_fold_goods_before, s.report.market_fold_goods_after));
    // A READING, not a gate: the folds run before any nation is a major, so BL-1841's
    // guard cannot fire there and this count is the folds' own, unmoved by this item.
    std::printf("      seed %u: fold catchment check, tiles moved %lld, misrouted %lld (reading)\n", seed,
                static_cast<long long>(s.report.market_fold_tiles_moved),
                static_cast<long long>(s.report.market_fold_misrouted));
    std::printf("      seed %u: %zu markets at the handoff, %zu fold records\n", seed, w.markets.size(),
                w.folded_markets.size());
}

// ---------------------------------------------------------------------------
// R1 in play: a ceded capital's successor holds a market (NR-1355, Ben, 2026-12-07)
void row_cession(app_start_world& s)
{
    world& w = s.w;
    std::vector<entity_id> majors;
    for (const auto& [nid, nc] : w.nations)
        if (nc.is_major && !nc.ended && nc.capital_tile != null_entity) majors.push_back(nid);
    std::sort(majors.begin(), majors.end());
    for (const entity_id a : majors)
    {
        const entity_id old_cap = w.nations.at(a).capital_tile;
        const uint32_t prov = w.provinces.province_of(old_cap);
        if (prov == 0) continue;
        bool second = false; // a land province besides the capital's to move to
        for (const entity_id t : w.nations.at(a).tiles)
            if (const uint32_t q = w.provinces.province_of(t); q != 0 && q != prov) { second = true; break; }
        if (!second) continue;
        entity_id b = null_entity;
        for (const entity_id n : majors) if (n != a) { b = n; break; }
        if (b == null_entity) return;
        entity_id old_mkt = null_entity;
        for (const entity_id mid : sorted_markets(w))
            if (w.markets.at(mid).centre_tile == old_cap) { old_mkt = mid; break; }
        cede_provinces(w, a, b, { prov });
        const nation_component& na = w.nations.at(a);
        if (na.ended || na.capital_tile == old_cap)
        {
            check(false, "R1", fmt("cession fixture: nation %u's capital did not move", a));
            return;
        }
        bool held = false;
        for (const auto& [mid, mc] : w.markets) if (mc.centre_tile == na.capital_tile) held = true;
        check(held, "R1", fmt("nation %u cedes its capital province %u: the new capital holds a market", a, prov));
        check(old_mkt != null_entity && w.markets.count(old_mkt) != 0 && !is_major_capital_market(w, old_mkt), "R1",
              fmt("the old capital's market %u stands, no longer a capital market", old_mkt));
        return;
    }
    check(false, "R1", "cession fixture: no major has a second province to move its capital to");
}

// R2 - R4
// ---------------------------------------------------------------------------
void rows_verbs(app_start_world& s)
{
    world& w = s.w;
    const recipe_registry& reg = s.reg;
    check(w.carve_pricing.body != null_entity && w.carve_pricing.body == w.home_body, "R2",
          fmt("the carve pricing is recorded on the home body (%zu endemic goods)", w.carve_pricing.endemics.size()));

    const std::vector<entity_id> nations = sorted_keys_nations(w);
    // THE SEAT: the lowest-id major, so "a rival" is any other nation.
    entity_id seat = null_entity;
    for (const entity_id n : nations)
        if (w.nations.at(n).is_major && !w.nations.at(n).ended) { seat = n; break; }
    if (w.player_entity == null_entity || w.nations.count(w.player_entity) == 0)
        w.player_entity = seat;
    seat = w.player_entity;

    // Candidates: centres on the carve body, ascending.
    entity_id town = null_entity, town_owner = null_entity;
    entity_id village = null_entity, village_owner = null_entity;
    for (const entity_id c : sorted_centres(w))
    {
        const auto tit = w.population_centre_tile.find(c);
        if (tit == w.population_centre_tile.end()) continue;
        const auto tc = w.tiles.find(tit->second);
        if (tc == w.tiles.end() || tc->second.body != w.carve_pricing.body) continue;
        const entity_id own = owner_of(w, tit->second);
        if (own == null_entity || own == seat || w.nations.at(own).ended) continue; // a RIVAL's ground
        const int sc = w.population_centres.at(c).scale;
        if (sc >= 2 && town == null_entity && !market_on_tile(w, tit->second)
            && !corp_markets(w, own).empty())
        {
            town = c;
            town_owner = own;
        }
        if (sc < 2 && village == null_entity)
        {
            village = c;
            village_owner = own;
        }
    }
    check(town != null_entity && village != null_entity, "R2",
          fmt("fixture: a rival's town %u (nation %u) and a village %u (nation %u)", town, town_owner, village,
              village_owner));
    if (town == null_entity || village == null_entity) return;
    const entity_id town_tile = w.population_centre_tile.at(town);

    // Refusals first, each mutating nothing.
    expect_refused(w, reg, found_cmd(village_owner, village), corp_command_result::rejected_placement, "R2",
                   "found on a village");
    {
        entity_id other = null_entity;
        for (const entity_id n : nations)
            if (n != town_owner && !w.nations.at(n).ended) { other = n; break; }
        expect_refused(w, reg, found_cmd(other, town), corp_command_result::rejected_placement, "R2",
                       "found on foreign ground");
        // NR-1356 (Ben, 2026-12-07): ground the actor only OCCUPIES is not its own.
        const entity_id held_before = w.tile_to_nation.at(town_tile);
        w.tile_to_nation[town_tile]       = other;
        w.tile_rightful_owner[town_tile]  = town_owner;
        expect_refused(w, reg, found_cmd(other, town), corp_command_result::rejected_placement, "R2",
                       "found on ground it only occupies");
        w.tile_rightful_owner.erase(town_tile);
        w.tile_to_nation[town_tile] = held_before;
    }
    {
        // Short shelves: every unit of steel the founder could buy taken off for the row.
        std::map<entity_id, float> kept;
        const std::size_t si = static_cast<std::size_t>(resource_type::steel);
        for (const entity_id mid : corp_markets(w, town_owner))
        {
            kept[mid] = w.markets.at(mid).inventory[si];
            w.markets.at(mid).inventory[si] = 0.0f;
        }
        expect_refused(w, reg, found_cmd(town_owner, town), corp_command_result::rejected_funds, "R2",
                       "found with no steel on the founder's shelves");
        for (const auto& [mid, v] : kept)
            w.markets.at(mid).inventory[si] = v;
    }

    // The founding.
    stage_founding_funds(w, town_owner);
    const std::array<float, resource_count> goods = found_market_goods();
    std::array<float, resource_count> shelf_before{};
    for (std::size_t r = 0; r < resource_count; ++r)
        shelf_before[r] = corp_shelf_stock(w, town_owner, r);
    const float purse_before = w.nations.at(town_owner).treasury;
    entity_id founded = null_entity;
    const corp_command_result rf = apply_corp_command(w, reg, found_cmd(town_owner, town), &founded);
    check(rf == corp_command_result::applied && w.markets.count(founded) != 0, "R2",
          fmt("a rival nation (%u, the seat is %u) founds a market on its town %u: result %d, market %u",
              town_owner, seat, town, static_cast<int>(rf), founded));
    if (rf != corp_command_result::applied) return;
    {
        const market_component& m = w.markets.at(founded);
        bool template_ok = true, endemic_ok = true;
        const market_carve_pricing& cp = w.carve_pricing;
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            const bool endemic = std::find(cp.endemics.begin(), cp.endemics.end(), static_cast<uint8_t>(r))
                              != cp.endemics.end();
            if (!endemic && m.base_price[r] != cp.base_price[r]) template_ok = false;
            if (endemic && m.base_price[r] != cp.base_price[r]
                && !(m.base_price[r] >= cp.endemic_source_price * 0.999f
                     && m.base_price[r] <= cp.endemic_source_price * (1.0f + cp.endemic_distance_gain) * 1.001f))
                endemic_ok = false;
        }
        check(m.centre_tile == town_tile && template_ok && endemic_ok && m.price == m.base_price, "R2",
              "the founded market is centred on the town and priced like a carve market (template, endemic field)");
        check(market_for_tile(w, town_tile) == founded && market_for_tile_scan(w, town_tile) == founded, "R2",
              "the founded market wins its own centre tile (catchment re-indexed, raster and scan agree)");
        bool drawn = true;
        for (std::size_t r = 0; r < resource_count; ++r)
            if (goods[r] > 0.0f && !(corp_shelf_stock(w, town_owner, r) <= shelf_before[r] - goods[r] + 1e-2f))
                drawn = false;
        check(drawn && w.nations.at(town_owner).treasury < purse_before, "R2",
              fmt("the materials were bought off the founder's shelves (purse %.1f -> %.1f)",
                  static_cast<double>(purse_before), static_cast<double>(w.nations.at(town_owner).treasury)));
    }
    expect_refused(w, reg, found_cmd(town_owner, town), corp_command_result::rejected_state, "R2",
                   "found again where a market now stands");

    // ---------------- R3 ----------------
    const entity_id body = w.carve_pricing.body;
    // The market to close: the lowest-id market close_market_check admits for its own
    // centre's nation, other than the one just founded, holding stock.
    entity_id victim = null_entity, victim_owner = null_entity;
    for (const entity_id mid : sorted_markets(w))
    {
        if (mid == founded || w.markets.at(mid).body != body) continue;
        const entity_id own = owner_of(w, w.markets.at(mid).centre_tile);
        if (own == null_entity || close_market_check(w, own, mid) != corp_command_result::applied) continue;
        double stock = 0.0;
        for (const float v : w.markets.at(mid).inventory) stock += v;
        if (stock <= 0.0) continue;
        victim = mid;
        victim_owner = own;
        break;
    }
    entity_id capital_mkt = null_entity, capital_owner = null_entity;
    for (const entity_id mid : sorted_markets(w))
        if (is_major_capital_market(w, mid))
        {
            capital_mkt = mid;
            capital_owner = owner_of(w, w.markets.at(mid).centre_tile);
            break;
        }
    check(victim != null_entity && capital_mkt != null_entity, "R3",
          fmt("fixture: market %u (nation %u) to close, major capital market %u (nation %u)", victim, victim_owner,
              capital_mkt, capital_owner));
    if (victim == null_entity || capital_mkt == null_entity) return;

    {
        entity_id stranger = null_entity;
        for (const entity_id n : nations)
            if (n != victim_owner && !w.nations.at(n).ended) { stranger = n; break; }
        expect_refused(w, reg, close_cmd(stranger, victim), corp_command_result::rejected_not_owner, "R3",
                       "close another nation's market");
    }
    expect_refused(w, reg, close_cmd(capital_owner, capital_mkt), corp_command_result::rejected_state, "R3",
                   "close a major's capital market");
    {
        // NR-1356 (Ben, 2026-12-07): an occupier closes nothing on ground it only occupies.
        entity_id occupier = null_entity;
        for (const entity_id n : nations)
            if (n != victim_owner && !w.nations.at(n).ended) { occupier = n; break; }
        const entity_id ct = w.markets.at(victim).centre_tile;
        w.tile_to_nation[ct]      = occupier;
        w.tile_rightful_owner[ct] = victim_owner;
        expect_refused(w, reg, close_cmd(occupier, victim), corp_command_result::rejected_not_owner, "R3",
                       "an occupier closes a market on ground it occupies");
        w.tile_rightful_owner.erase(ct);
        w.tile_to_nation[ct] = victim_owner;
    }
    {
        // NR-1357 (Ben, 2026-12-07): a market with cargo down from another body - a rocket's
        // landing (BL-1923), waiting for the clear to sell it - stays open.
        convoy_component c;
        c.id             = w.allocate_convoy_id();
        c.source_market  = victim;
        c.dest_market    = victim;
        c.mode           = convoy_mode::space;
        c.cargo_resource = resource_type::steel;
        c.cargo_qty      = 1.0f;
        c.corp           = victim_owner;
        c.arrived        = true;
        w.convoys.push_back(c);
        expect_refused(w, reg, close_cmd(victim_owner, victim), corp_command_result::rejected_state, "R3",
                       "close a market a rocket's cargo waits at");
        w.convoys.pop_back();
    }

    // Trades staged on the victim, and one that does not touch it.
    entity_id other_mkt = null_entity;
    for (const entity_id mid : sorted_markets(w))
        if (mid != victim && w.markets.at(mid).body == body) { other_mkt = mid; break; }
    entity_id third_mkt = null_entity;
    for (const entity_id mid : sorted_markets(w))
        if (mid != victim && mid != other_mkt && w.markets.at(mid).body == body) { third_mkt = mid; break; }
    auto stage_trade = [&](entity_id from, entity_id to) {
        standing_trade t;
        t.owner       = victim_owner;
        t.resource    = resource_type::steel;
        t.from_market = from;
        t.to_market   = to;
        t.points      = 1.0f;
        t.id          = w.allocate_trade_id();
        w.trades.push_back(t);
        return t.id;
    };
    stage_trade(victim, other_mkt);
    stage_trade(other_mkt, victim);
    const uint32_t keep_id = stage_trade(other_mkt, third_mkt);

    std::map<entity_id, std::array<float, resource_count>> inv_before;
    for (const entity_id mid : sorted_markets(w))
        inv_before[mid] = w.markets.at(mid).inventory;
    const std::vector<entity_id> route_before = route_all(w, body, false);

    const corp_command_result rc = apply_corp_command(w, reg, close_cmd(victim_owner, victim));
    check(rc == corp_command_result::applied && w.markets.count(victim) == 0, "R3",
          fmt("nation %u closes its market %u: result %d", victim_owner, victim, static_cast<int>(rc)));
    {
        bool others_same = true;
        for (const auto& [mid, inv] : inv_before)
            if (mid != victim && (w.markets.count(mid) == 0 || w.markets.at(mid).inventory != inv))
                others_same = false;
        double lost = 0.0;
        for (const float v : inv_before.at(victim)) lost += v;
        check(others_same && lost > 0.0, "R3",
              fmt("its shelf stock (%.1f units) is lost; no other shelf moved", lost));
        bool none_left = true, kept = false;
        for (const standing_trade& t : w.trades)
        {
            if (t.from_market == victim || t.to_market == victim) none_left = false;
            if (t.id == keep_id) kept = true;
        }
        check(none_left && kept, "R3", "every trade to or from it is cancelled; an unrelated trade survives");
        bool no_record = w.folded_markets.count(victim) == 0;
        for (const auto& [fid, fm] : w.folded_markets)
        {
            (void)fid;
            if (fm.into == victim) no_record = false;
        }
        check(no_record, "R3", "no routing record names the closed market");
        const std::vector<entity_id> after = route_all(w, body, false);
        const std::vector<entity_id> scan  = route_all(w, body, true);
        int moved = 0, bad = 0, disagree = 0, unchanged_bad = 0;
        for (std::size_t i = 0; i < after.size() && i < route_before.size(); ++i)
        {
            if (after[i] != scan[i]) ++disagree;
            if (route_before[i] == victim)
            {
                ++moved;
                if (after[i] == null_entity || w.markets.count(after[i]) == 0) ++bad;
            }
            else if (after[i] != route_before[i])
                ++unchanged_bad;
        }
        check(moved > 0 && bad == 0 && disagree == 0 && unchanged_bad == 0, "R3",
              fmt("its %d tiles re-route to standing markets (%d not); %d other tiles moved; raster vs scan "
                  "disagree on %d",
                  moved, bad, unchanged_bad, disagree));
    }

    // ---------------- R4 ----------------
    {
        const std::uint64_t h = hash_of(w);
        std::ostringstream os(std::ios::binary);
        write_world_snapshot(w, os);
        const std::string bytes = os.str();
        auto back = std::make_unique<world>();
        std::istringstream is(bytes, std::ios::binary);
        const bool ok = read_world_snapshot(*back, is, &reg.military(), nullptr);
        bool same = ok && hash_of(*back) == h && back->carve_pricing == w.carve_pricing
                 && back->markets.size() == w.markets.size() && back->markets.count(founded) != 0
                 && back->markets.count(victim) == 0 && back->folded_markets == w.folded_markets;
        std::ostringstream os2(std::ios::binary);
        if (ok) write_world_snapshot(*back, os2);
        check(same && os2.str() == bytes, "R4",
              fmt("save round trip with a founded and a closed market: load %s, state hash %s, re-save %s",
                  ok ? "ok" : "REFUSED", ok && hash_of(*back) == h ? "equal" : "DIFFERS",
                  os2.str() == bytes ? "byte-identical" : "DIFFERS"));
        check(world_save_carve_pricing_section_bytes(w)
                  == 4 + 4 + 4 * resource_count + 4 + w.carve_pricing.endemics.size() + 8,
              "R4", "the v112 section measures what it writes");
        std::ostringstream o111(std::ios::binary);
        write_world_snapshot_pre_carve_pricing(w, o111);
        auto old = std::make_unique<world>();
        std::istringstream i111(o111.str(), std::ios::binary);
        const bool ok111 = read_world_snapshot(*old, i111, &reg.military(), nullptr);
        check(ok111 && old->carve_pricing.body == null_entity
                  && o111.str().size() + (world_save_carve_pricing_section_bytes(w) + world_save_era_goods_bytes(w) /* BL-1891 (v113) */ + world_save_seats_section_bytes(w) /* BL-1899 (v117) */ + (world_save_rival_held_section_bytes(w) + world_save_qualification_score_section_bytes(w) /* BL-1885 (v121) */ + world_save_rockets_section_bytes(w) /* BL-1920 (v122) */) /* BL-1880 (v119) */) == bytes.size(),
              "R4", "a v111 stream loads, with no carve pricing (it founds no market)");
        if (ok111)
        {
            entity_id c2 = null_entity;
            for (const entity_id c : sorted_centres(*old))
            {
                const entity_id t = old->population_centre_tile.count(c) ? old->population_centre_tile.at(c) : null_entity;
                if (t != null_entity && old->population_centres.at(c).scale >= 2 && owner_of(*old, t) != null_entity
                    && !market_on_tile(*old, t))
                {
                    c2 = c;
                    break;
                }
            }
            if (c2 != null_entity)
                expect_refused(*old, reg, found_cmd(owner_of(*old, old->population_centre_tile.at(c2)), c2),
                               corp_command_result::rejected_state, "R4", "found on a v111 world (no carve pricing)");
        }
    }
}

} // namespace

int main(int argc, char** argv)
{
    std::vector<std::uint32_t> seeds;
    bool from_args = false;
    for (int i = 1; i < argc; ++i)
    {
        if (!std::strcmp(argv[i], "--seeds") && i + 1 < argc) { seeds = parse_seed_list(argv[++i]); from_args = true; }
        else { std::fprintf(stderr, "usage: market_found_harness [--seeds a,b]\n"); return 2; }
    }
    if (!from_args)
        seeds = library_seeds("docs/generation/seed_library.json");
    if (seeds.empty())
    {
        std::printf("FATAL  no seeds (run from the repo root)\n");
        return 1;
    }
    std::printf("market_found_harness — BL-1841 (markets found and close)\n");
    for (std::size_t k = 0; k < seeds.size(); ++k)
    {
        const std::uint32_t seed = seeds[k];
        const auto t0 = std::chrono::steady_clock::now();
        lua_state lua;
        world_params p;
        p.seed = seed;
        auto start = std::make_unique<app_start_world>();
        try
        {
            build_app_start_world(lua, p, *start);
        }
        catch (const std::exception& e)
        {
            check(false, "R1", fmt("seed %u: world build threw: %s", seed, e.what()));
            continue;
        }
        std::printf("=== seed %u (built in %.0f s) ===\n", seed,
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        row_r1(seed, *start);
        if (k == 0)
            rows_verbs(*start);
        if (k == 1)
            row_cession(*start);
    }
    std::printf("SUMMARY  %d check(s), %d failure(s) -- %s\n", g_checks, g_fail, g_fail == 0 ? "ALL PASS" : "FAILURES");
    return g_fail == 0 ? 0 : 1;
}
