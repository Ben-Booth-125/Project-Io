// ---------------------------------------------------------------------------
// lp_pool_harness — BL-1309 (logistics one pool), the headless proof
// ---------------------------------------------------------------------------
// docs/economy/LOGISTICS.md § Logistic Points, "One pool, made by buildings,
// consumed by production" (Ben, 2026-10-14). On the SHIPPED start (the
// harness_params.hpp app mirror, which seeds the sources at the fold), per seed:
//
//   M   COVERAGE (BL-1843: the seeding lays for the bill): hubs and depots placed, nodes
//       per network, ports for rigs and islands, consumers routed / with NO haul route /
//       wading / under a depot's cut, the nominal bill; asserts the seeding left no
//       consumer without a haul route (NR-1349) and names each one the gate finds without
//       one against the step that took it - then the 12-tick settle's last tick: the bill
//       planned and charged, buildings idled.
// On the FIRST seed only, the mechanics:
//   L1  MADE ONLY BY THE THREE SOURCES: every source row is a hub, station or
//       port; each nation's pool equals the points of the running sources on its
//       ground, exactly (no city, no other building adds any); a road or rail
//       field never enters water.
//   L2  FADE: lp_reach is 1 to the threshold, linear across the fade, 0 beyond;
//       every consumer's coverage is its ROUTED cover (BL-1356) - its host's
//       sources each on its own field, qualifying when it is connected to the
//       nation's capital (the chain), nearest first and topped up (recomputed
//       independently).
//   L3  NOTHING IS RATIONED (rewritten to LOGISTICS.md § Logistic Points, Ben 2026-12-06,
//       BL-1843: "a building that can pay its bill produces in full"; it asserted the
//       retired "production proportional to points"): one economy step on two copies
//       (every second hub idled on one); every extraction site that paid its bill in
//       both produces the SAME output, and the idled depots can only raise its bill.
//   L4  THE HOST NATION'S POOL, ONE CLASS (BL-1405): every consumer draws on the
//       nation of its ground and counts under `state` - the one class - whoever
//       owns it; a source owned by a foreigner adds to the ground's nation. On the
//       folded world every consumer is its ground nation's (reported).
//   L5  ONE QUEUE: the pool short, every claim on a nation is ONE queue (BL-1356,
//       Ben 2026-10-20: distance orders the queue). The retired share rule
//       (BL-1405), set directly on the nation, changes NOTHING: every building's
//       grant and the shipment pot equal the no-rule tick exactly.
//   L6  THE SEAM: set_logistics_shares RETIRED (BL-1405) - through
//       agent_protocol::service_line as the seat, every command (formerly valid
//       ones and the clear included) is refused with state_hash unchanged and no
//       rule set; a rival champion (in-process) is refused rejected_invalid.
//   L7  THE SAVE: the retired field still travels (old saves load) - v51
//       round-trips a rule with an equal state_hash; a v49 stream (v51 less its
//       share-rule and space-asset sections) reads with no rule; a bad share
//       refuses.
//
// Build: bash tools/verify/build_lua_harness.sh lp_pool_harness
// Run:   build_gen/verify/lp_pool_harness.exe [--seeds a,b,...] [seed ...]   (default 0)

#include "harness_params.hpp"
#include "scripting/lua_state.hpp"
#include "world/campaign_settle.hpp"
#include "world/corp_command.hpp"
#include "world/economy_system.hpp"
#include "world/logistic_points.hpp"
#include "world/logistics.hpp"
#include "world/spawn_seat.hpp"
#include "world/world.hpp"
#include "world/world_save.hpp"

#include "../../src/core/agent_protocol.cpp"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

int g_fail = 0;
int g_pass = 0;

void check(bool ok, const char* row, const std::string& what)
{
    std::printf("  [%s] %s %s\n", ok ? "PASS" : "FAIL", row, what.c_str());
    if (ok) ++g_pass; else ++g_fail;
}

std::string fmt(const char* f, ...)
{
    char buf[800];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}

std::string serve(world& w, const recipe_registry& reg, const agent_protocol::session& s,
                  const std::string& line)
{
    std::string out;
    agent_protocol::service_line(line, w, reg, w.current_econ_tick, s, out);
    return out;
}

bool result_is(const std::string& out, const char* r)
{
    return out.find(std::string("result=") + r + " ") != std::string::npos
        || out.find(std::string("result=") + r + "\n") != std::string::npos;
}

std::string to_bytes(const world& w)
{
    std::ostringstream os(std::ios::binary);
    write_world_snapshot(w, os);
    return os.str();
}

/// BL-1465: @p w as a v52-shaped stream (the verification-only pre-edge writer) - the
/// base an older-than-v53 stream is sliced from.
std::string to_bytes_pre_road_edges(const world& w)
{
    std::ostringstream os(std::ios::binary);
    write_world_snapshot_pre_road_edges(w, os);
    return os.str();
}

bool from_bytes(const std::string& b, world& w)
{
    std::istringstream is(b, std::ios::binary);
    return read_world_snapshot(w, is);
}

bool approx(float a, float b, float tol = 1e-4f)
{
    return std::fabs(a - b) <= tol * std::max(1.0f, std::max(std::fabs(a), std::fabs(b)));
}

entity_id ground(const world& w, entity_id tile)
{
    const auto it = w.tile_to_nation.find(tile);
    return it != w.tile_to_nation.end() ? it->second : null_entity;
}

/// BL-1356, recomputed INDEPENDENTLY of lp_route_to (LOGISTICS.md § How a tile's
/// points get to it, the four mechanism rules): each of the nation's sources on the
/// body is read on its OWN field; it qualifies when it reaches the tile and is
/// CONNECTED to its nation's capital - the chain, grown here as a breadth-first
/// search from the capital over "this source's reach touches that anchor" - and the
/// qualifying reaches are taken nearest first (distance / full reach, then building
/// id) and summed to at most 1. `full` and `norm` are the nearest's, the queue key.
struct routed { float cover = 0.0f; bool full = false; float norm = 0.0f; };
struct src_rec { entity_id building; entity_id tile; lp_network net; entity_id nation; };
/// The nation's capital on @p body, or null (Ben, 2026-10-21: the chain's anchor).
entity_id anchor_of(world& w, entity_id nation, entity_id body)
{
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end() || nit->second.capital_tile == null_entity)
        return null_entity;
    const auto ct = w.tiles.find(nit->second.capital_tile);
    return (ct != w.tiles.end() && ct->second.body == body) ? nit->second.capital_tile : null_entity;
}

/// The sources CONNECTED to @p anchor, grown INDEPENDENTLY of the resolver: a source
/// joins when its own reach touches the anchor or a joined source's tile, or a joined
/// source's reach touches ITS tile (either direction, NR-1058), repeated until no
/// source joins. Each source's field is its own single-seed lp_distance_field.
std::set<entity_id> chain_independently(world& w, const std::vector<src_rec>& srcs, entity_id nation,
                                        entity_id body, entity_id anchor,
                                        std::map<entity_id, std::unordered_map<entity_id, float>>& cache)
{
    std::set<entity_id> linked;
    std::vector<const src_rec*> mine, joined;
    for (const src_rec& s : srcs)
        if (s.nation == nation && w.tiles.at(s.tile).body == body)
        {
            mine.push_back(&s);
            if (!cache.count(s.building))
                cache[s.building] = lp_distance_field(w, body, s.net, {s.tile});
        }
    std::vector<entity_id> anchors{anchor};
    const auto reach_at = [&](const src_rec* s, entity_id t) {
        const auto& f = cache[s->building];
        const auto it = f.find(t);
        return it != f.end() && lp_reach(s->net, it->second) > 0.0f;
    };
    for (bool grew = true; grew;)
    {
        grew = false;
        for (const src_rec* s : mine)
        {
            if (linked.count(s->building)) continue;
            bool joins = false;
            for (const entity_id a : anchors) if (reach_at(s, a)) { joins = true; break; }
            if (!joins)
                for (const src_rec* j : joined) if (reach_at(j, s->tile)) { joins = true; break; }
            if (!joins) continue;
            linked.insert(s->building);
            anchors.push_back(s->tile);
            joined.push_back(s);
            grew = true;
        }
    }
    return linked;
}

routed route_independently(world& w, const std::vector<src_rec>& srcs, entity_id nation, entity_id tile,
                           std::map<entity_id, std::unordered_map<entity_id, float>>& cache)
{
    routed out;
    const entity_id body = w.tiles.at(tile).body;
    // The anchor is the nation's CAPITAL (Ben, 2026-10-21), when it stands on this body.
    const entity_id centre = anchor_of(w, nation, body);
    std::vector<const src_rec*> mine;
    for (const src_rec& s : srcs)
        if (s.nation == nation && w.tiles.at(s.tile).body == body)
        {
            mine.push_back(&s);
            if (!cache.count(s.building))
                cache[s.building] = lp_distance_field(w, body, s.net, {s.tile});
        }
    const std::set<entity_id> linked = (centre != null_entity)
        ? chain_independently(w, srcs, nation, body, centre, cache) : std::set<entity_id>{};
    struct c { float norm; entity_id b; float r; };
    std::vector<c> cs;
    for (const src_rec* sp : mine)
    {
        const src_rec& s = *sp;
        const auto& f = cache[s.building];
        const auto it = f.find(tile);
        if (it == f.end() || !(lp_reach(s.net, it->second) > 0.0f))
            continue;
        if (centre != null_entity && !linked.count(s.building))
            continue;
        cs.push_back({it->second / lp_full_reach[static_cast<std::size_t>(s.net)], s.building,
                      lp_reach(s.net, it->second)});
    }
    if (cs.empty())
        return out;
    std::sort(cs.begin(), cs.end(), [](const c& a, const c& b) { return a.norm != b.norm ? a.norm < b.norm : a.b < b.b; });
    float sum = 0.0f;
    for (const c& k : cs) { sum += k.r; if (sum >= 1.0f) break; }
    out.cover = std::min(1.0f, sum);
    out.full  = cs.front().r >= 1.0f;
    out.norm  = cs.front().norm;
    return out;
}

std::vector<src_rec> sources_of(const lp_tick& t)
{
    std::vector<src_rec> v;
    for (const lp_source_row& s : t.sources)
        if (s.nation != null_entity)
            v.push_back({s.building, s.tile, s.network, s.nation});
    return v;
}

/// The queue property, checked over @p rows already in queue order: once a request
/// is granted short of its claim, no request after it is granted anything.
bool queue_holds(const std::vector<const lp_building_row*>& rows)
{
    bool short_seen = false;
    for (const lp_building_row* r : rows)
    {
        const float claim = r->need * r->coverage;
        if (short_seen && r->granted > 1e-3f)
            return false;
        if (r->granted + 1e-3f < claim)
            short_seen = true;
    }
    return true;
}

const lp_nation_row* nation_row(const lp_tick& t, entity_id n)
{
    for (const lp_nation_row& r : t.nations)
        if (r.nation == n) return &r;
    return nullptr;
}

/// Idle every second running hub (ascending id) — the shortage fixture.
void idle_alternate_hubs(world& w, entity_id only_nation = null_entity, bool all_but_one = false)
{
    std::vector<entity_id> ids;
    for (const auto& [bid, b] : w.buildings)
        if (b.type == building_type::inland_logistics_hub && lp_source_running(b)
            && (only_nation == null_entity || ground(w, b.tile) == only_nation))
            ids.push_back(bid);
    std::sort(ids.begin(), ids.end());
    for (std::size_t i = 0; i < ids.size(); ++i)
        if (all_but_one ? i > 0 : (i % 2 == 1))
            w.buildings.at(ids[i]).decommissioned = true;
    if (only_nation != null_entity && all_but_one)
        for (const auto& [bid, b] : w.buildings)
            if ((b.type == building_type::railway_station || b.type == building_type::port)
                && ground(w, b.tile) == only_nation)
                w.buildings.at(bid).decommissioned = true;
    invalidate_logistics_caches(w);
}

void mechanics(app_start_world& out, std::uint32_t seed)
{
    world& w = out.w;
    const recipe_registry& reg = out.reg;
    const lp_tick t = resolve_logistic_points(w);

    // ---- L1 -----------------------------------------------------------------
    std::printf("--- L1 made only by the three sources ---\n");
    {
        bool types_ok = true;
        for (const lp_source_row& s : t.sources)
        {
            const building_type ty = w.buildings.at(s.building).type;
            lp_network n;
            types_ok = types_ok && lp_source_network(ty, n) && n == s.network;
        }
        // BL-1356 (Ben, 2026-10-21, NR-1057): only a source CONNECTED to its nation's
        // capital adds to the pool - the chain grown independently here.
        const std::vector<src_rec> l1_srcs = sources_of(t);
        std::map<entity_id, std::unordered_map<entity_id, float>> l1_cache;
        std::map<std::pair<entity_id, entity_id>, std::set<entity_id>> l1_chain;
        std::map<entity_id, float> expect;
        int l1_off_chain = 0;
        for (const auto& [bid, b] : w.buildings)
        {
            lp_network n;
            if (!lp_source_network(b.type, n) || !lp_source_running(b)) continue;
            const entity_id g = ground(w, b.tile);
            if (g == null_entity) continue;
            const entity_id body = w.tiles.at(b.tile).body;
            const entity_id anc = anchor_of(w, g, body);
            if (anc != null_entity)
            {
                const auto key = std::make_pair(g, body);
                if (!l1_chain.count(key))
                    l1_chain[key] = chain_independently(w, l1_srcs, g, body, anc, l1_cache);
                if (!l1_chain[key].count(bid)) { ++l1_off_chain; continue; }
            }
            expect[g] += lp_source_points[static_cast<std::size_t>(n)] * building_supply_scalar(b);
        }
        bool pools_ok = true;
        for (const lp_nation_row& r : t.nations)
        {
            const float e = expect.count(r.nation) ? expect[r.nation] : 0.0f;
            if (!approx(r.pool, e)) { pools_ok = false; std::printf("    nation %u pool %.3f expected %.3f\n", r.nation, r.pool, e); }
        }
        for (const auto& [n, e] : expect)
            if (nation_row(t, n) == nullptr) pools_ok = false;
        check(types_ok && !t.sources.empty(), "L1", fmt("%zu sources, every one a hub, station or port on its own network", t.sources.size()));
        check(pools_ok, "L1", fmt("every nation's pool (%zu) is exactly its ground's CONNECTED running sources' points (%d off the chain add nothing); cities add none", t.nations.size(), l1_off_chain));
        bool dry = true;
        for (const lp_source_row& s : t.sources)
        {
            if (s.network == lp_network::sea) continue;
            const auto f = lp_distance_field(w, w.tiles.at(s.tile).body, s.network, {s.tile});
            // A BRIDGE IS A ROAD (Ben, 2026-10-17; 2967c7cf): a road field may reach a
            // water tile only along a road laid onto it; a rail field never does.
            for (const auto& [tile, d] : f)
            {
                const tile_component& tc = w.tiles.at(tile);
                if (!is_water(tc.substrate)) continue;
                if (s.network != lp_network::road || max_road_tier(tc) == 0) dry = false;
            }
        }
        check(dry, "L1", "no road or rail field enters water except along a road laid over it (a bridge)");
        // Upkeep: a source supplied at half makes half its points, never zero.
        if (!t.sources.empty() && t.sources.front().nation != null_entity)
        {
            world c = w;
            const lp_source_row& s0 = t.sources.front();
            const float before = nation_row(resolve_logistic_points(c), s0.nation)->pool;
            c.buildings.at(s0.building).supply_factor_permille = 500;
            const float after = nation_row(resolve_logistic_points(c), s0.nation)->pool;
            const float full = lp_source_points[static_cast<std::size_t>(s0.network)] * building_supply_scalar(w.buildings.at(s0.building));
            check(approx(before - after, full - 0.5f * lp_source_points[static_cast<std::size_t>(s0.network)]) && after > 0.0f,
                  "L1", fmt("a source at half its upkeep makes half its points (pool %.1f -> %.1f)", before, after));
        }
    }

    // ---- L2 -----------------------------------------------------------------
    std::printf("--- L2 fade with distance ---\n");
    {
        bool curve = true;
        for (std::size_t n = 0; n < lp_network_count; ++n)
        {
            const lp_network ln = static_cast<lp_network>(n);
            const float F = lp_full_reach[n], L = lp_fade_length[n];
            curve = curve && lp_reach(ln, 0.0f) == 1.0f && lp_reach(ln, F) == 1.0f
                 && approx(lp_reach(ln, F + 0.5f * L), 0.5f) && approx(lp_reach(ln, F + 0.25f * L), 0.75f)
                 && lp_reach(ln, F + L) == 0.0f && lp_reach(ln, F + L + 5.0f) == 0.0f;
        }
        check(curve, "L2", "reach is 1 to the threshold, linear across the fade, 0 beyond (all three networks)");
        // Independent coverage, ROUTED (BL-1356): per consumer, its host's sources each
        // on its own field, qualifying only when it is connected to the nation's capital
        // (the chain), nearest first and topped up (route_independently, not lp_route_to).
        const std::vector<src_rec> srcs = sources_of(t);
        std::map<entity_id, std::unordered_map<entity_id, float>> cache;
        int bad = 0, partial = 0, checked = 0, topped = 0, covered = 0;
        for (const lp_building_row& r : t.buildings)
        {
            if (r.nation == null_entity) continue;
            const entity_id tile = w.buildings.at(r.building).tile;
            const routed rt = route_independently(w, srcs, r.nation, tile, cache);
            ++checked;
            if (r.coverage > 0.0f && r.coverage < 1.0f) ++partial;
            if (rt.cover >= 1.0f && !rt.full) ++topped;
            if (rt.cover > 0.0f) ++covered;
            if (!approx(rt.cover, r.coverage)) ++bad;
        }
        // Non-vacuity (cold review): agreement alone would pass if routing blocked every
        // consumer, so at least one must actually be covered.
        check(bad == 0 && checked > 0 && covered > 0, "L2", fmt("%d consumers' coverage equals their routed cover - qualifying sources nearest first, topped up (%d covered, %d in the fade, %d topped up to full)", checked, covered, partial, topped));
    }

    // ---- L3 -----------------------------------------------------------------
    std::printf("--- L3 nothing is rationed (BL-1843) ---\n");
    {
        world a = w, b = w;
        idle_alternate_hubs(b);
        const economy_report ra = run_economy_step(a, reg, /*spectating=*/true);
        const economy_report rb = run_economy_step(b, reg, /*spectating=*/true);
        std::map<entity_id, float> oa, ob;
        for (const building_report& r : ra.buildings) if (r.type == building_type::extraction_site) oa[r.building] = r.output_quantity;
        for (const building_report& r : rb.buildings) if (r.type == building_type::extraction_site) ob[r.building] = r.output_quantity;
        std::map<entity_id, const lp_building_row*> la, lb;
        for (const lp_building_row& r : ra.logistic_points.buildings) la[r.building] = &r;
        for (const lp_building_row& r : rb.logistic_points.buildings) lb[r.building] = &r;
        int compared = 0, mism = 0, rose = 0, fell = 0;
        for (const auto& [bid, qa] : oa)
        {
            const auto ia = la.find(bid), ib = lb.find(bid);
            if (ia == la.end() || ib == lb.end()) continue;
            if (!(ia->second->fraction > 0.0f) || !(ib->second->fraction > 0.0f)) continue; // paid in both
            const float qb = ob.count(bid) ? ob[bid] : 0.0f;
            ++compared;
            if (!approx(qb, qa, 1e-5f))
            {
                ++mism;
                if (mism <= 5) std::printf("    site %u: out %.4f -> %.4f with its bill paid in both\n", bid, qa, qb);
            }
            if (ib->second->need > ia->second->need * (1.0f + 1e-5f)) ++rose;
            if (ib->second->need < ia->second->need * (1.0f - 1e-5f)) ++fell;
        }
        check(compared > 0 && mism == 0 && fell == 0, "L3",
              fmt("%d sites paid their bill in both runs: the same output in each (%d off); idling every second depot "
                  "raised %d bills and lowered %d",
                  compared, mism, rose, fell));
    }

    // ---- L4 -----------------------------------------------------------------
    std::printf("--- L4 the host nation's pool ---\n");
    {
        int wrong = 0, foreign = 0, not_state = 0, unfolded = 0, on_ground = 0;
        for (const lp_building_row& r : t.buildings)
        {
            const entity_id g = ground(w, w.buildings.at(r.building).tile);
            if (r.nation != g) ++wrong;
            if (g == null_entity) continue;
            ++on_ground;
            if (r.cls != lp_class::state) ++not_state;
            if (r.owner != g) ++unfolded; // BL-1402 fold: should be none
            const entity_id home = owner_home_nation(w, r.owner);
            if (home != null_entity && home != g) ++foreign;
        }
        int fsrc = 0;
        for (const lp_source_row& s : t.sources)
        {
            const building_owner o = building_owner_of(w, s.building);
            const entity_id home = owner_home_nation(w, o.id);
            if (s.nation != null_entity && home != null_entity && home != s.nation) ++fsrc;
        }
        check(wrong == 0, "L4", fmt("every one of %zu consumers draws on the nation of its ground", t.buildings.size()));
        check(not_state == 0, "L4", fmt("BL-1405 one class: every one of %d consumers on a nation's ground counts under 'state' (%d foreign-owned among them)",
                                        on_ground, foreign));
        std::printf("    fold: %d of %d consumers on a nation's ground are owned by someone other than that nation\n", unfolded, on_ground);
        std::printf("    %d sources stand on a nation's ground owned by a foreigner (added to the ground's pool: L1)\n", fsrc);
    }

    // ---- L5 -----------------------------------------------------------------
    std::printf("--- L5 shares ---\n");
    (void)seat_player_corporation(w, seed, out.land.search.winner_score);
    const entity_id P  = w.player_entity;
    const entity_id pn = player_nation(w);
    {
        // The fixture: the major whose ground carries the largest claim (BL-1405: one
        // class, so "claims in the most classes" no longer separates nations);
        // its consumers run at full (need x4 at most) and its sources are idled
        // one by one (descending id) until its pool is short of its claims.
        world c = w;
        entity_id ln = null_entity;
        float best = -1.0f;
        for (const lp_nation_row& r : t.nations)
        {
            if (!is_major_nation(c, r.nation)) continue;
            const float k = r.claim[0] + r.claim[1] + r.claim[2];
            if (k > best) { best = k; ln = r.nation; }
        }
        // Short the pool by dimming its sources' upkeep supply (points follow the
        // upkeep goods received): every source of the nation at the factor that
        // leaves the pool half its claims.
        {
            const lp_tick t0 = resolve_logistic_points(c);
            const lp_nation_row* r0 = nation_row(t0, ln);
            const float claims = r0 ? r0->claim[0] + r0->claim[1] + r0->claim[2] : 0.0f;
            const float pool   = r0 ? r0->pool : 0.0f;
            const int permille = (pool > 0.0f) ? std::max(1, static_cast<int>(1000.0f * 0.5f * claims / pool)) : 1000;
            for (auto& [bid, bb] : c.buildings)
            {
                lp_network n;
                if (lp_source_network(bb.type, n) && ground(c, bb.tile) == ln)
                    bb.supply_factor_permille = std::min(1000, permille);
            }
        }
        std::printf("    fixture: nation %u, claims %.1f\n", ln, best);
        const entity_id lp_n = ln;
        const lp_tick mech = resolve_logistic_points(c);
        const lp_nation_row* mr = nation_row(mech, lp_n);
        // BL-1356 (Ben, 2026-10-20): with no rule the classes are ONE queue - inside the
        // falloff first, then nearest - not a shared fraction. The queue is rebuilt here
        // from the independent routing, so the check does not read the resolver's order.
        const std::vector<src_rec> srcs = sources_of(mech);
        std::map<entity_id, std::unordered_map<entity_id, float>> cache;
        struct qrow { bool full; float norm; entity_id b; const lp_building_row* row; };
        std::vector<qrow> q;
        for (const lp_building_row& b : mech.buildings)
        {
            if (b.nation != lp_n || !(b.need > 0.0f)) continue;
            const routed rt = route_independently(c, srcs, lp_n, c.buildings.at(b.building).tile, cache);
            q.push_back({rt.full, rt.norm, b.building, &b});
        }
        std::sort(q.begin(), q.end(), [](const qrow& a, const qrow& b) {
            if (a.full != b.full) return a.full;
            if (a.norm != b.norm) return a.norm < b.norm;
            return a.b < b.b;
        });
        std::vector<const lp_building_row*> in_order;
        float handed = 0.0f, claims_all = 0.0f;
        for (const qrow& x : q) { in_order.push_back(x.row); handed += x.row->granted; claims_all += x.row->need * x.row->coverage; }
        const float avail = mr ? std::max(0.0f, mr->pool - mr->supply_granted) : 0.0f;
        const bool totals = mr != nullptr && approx(handed, std::min(avail, claims_all), 1e-2f)
                         && approx(handed, mr->granted[0] + mr->granted[1] + mr->granted[2], 1e-2f);
        check(totals && queue_holds(in_order), "L5",
              fmt("no rule: nation %u is ONE queue - %zu requests, %.1f handed of pool %.1f against claims %.1f; nobody later is served while an earlier request is short",
                  lp_n, in_order.size(), handed, mr ? mr->pool : 0.f, claims_all));
        // BL-1405: the retired rule, set directly (the verb is L6's subject and refuses
        // it), is IGNORED - the ruled tick equals the mechanical one exactly.
        c.nations.at(lp_n).lp_shares.set = true;
        c.nations.at(lp_n).lp_shares.share = {0.6f, 0.3f, 0.1f};
        const lp_tick ruled = resolve_logistic_points(c);
        const lp_nation_row* r = nation_row(ruled, lp_n);
        bool same = r != nullptr && mr != nullptr && !r->rule_set
                 && ruled.buildings.size() == mech.buildings.size()
                 && r->left == mr->left && r->granted == mr->granted && r->claim == mr->claim
                 && r->pool < r->claim[0] + r->claim[1] + r->claim[2];
        int differ = 0;
        for (std::size_t i = 0; same && i < ruled.buildings.size(); ++i)
        {
            const lp_building_row& a = ruled.buildings[i];
            const lp_building_row& m = mech.buildings[i];
            if (a.building != m.building || a.granted != m.granted || a.fraction != m.fraction || a.cls != m.cls)
                ++differ;
        }
        same = same && differ == 0;
        check(same, "L5", fmt("a retired share rule 0.6/0.3/0.1 on the short nation changes nothing: rule_set false, %d of %zu grants differ, pot equal",
                              differ, ruled.buildings.size()));
    }

    // ---- L6 -----------------------------------------------------------------
    std::printf("--- L6 the seam ---\n");
    if (pn != null_entity && P == pn) // BL-1407: the seat IS its nation
    {
        agent_protocol::session ps;
        ps.actor = P;
        const unsigned V = static_cast<unsigned>(corp_verb::set_logistics_shares);
        const auto P_ = [&](const std::string& rest) { return fmt("COMMAND corp=%u verb=%u ", static_cast<unsigned>(P), V) + rest; };
        entity_id other_n = null_entity;
        {
            std::vector<entity_id> nids;
            for (const auto& [nid, nc] : w.nations) nids.push_back(nid);
            std::sort(nids.begin(), nids.end());
            for (const entity_id n : nids) if (n != pn) { other_n = n; break; }
        }
        // BL-1405: the verb retired. Every row is refused and nothing moves - the
        // formerly valid set and clear included.
        struct rej { std::string line; const char* want; const char* what; };
        std::vector<rej> rows = {
            {P_(fmt("nation=%u quantity=0.5 floor_price=0.25", pn)), "rejected_invalid", "a formerly valid rule (retired)"},
            {P_(fmt("nation=%u quantity=1 floor_price=0", pn)), "rejected_invalid", "all to the state (retired)"},
            {P_("quantity=0.5 floor_price=0.3"), "rejected_invalid", "no nation (a corporation's book)"},
            {P_(fmt("nation=%u quantity=0.7 floor_price=0.5", pn)), "rejected_invalid", "shares summing past 1"},
            {P_(fmt("nation=%u quantity=-0.1 floor_price=0.3", pn)), "rejected_invalid", "a negative share"},
            {P_(fmt("nation=%u quantity=1.5 floor_price=0", pn)), "rejected_invalid", "a share past 1"},
            {P_(fmt("nation=%u quantity=nan floor_price=0.3", pn)), "rejected_invalid", "a NaN share"},
            {P_(fmt("nation=%u quantity=inf floor_price=0", pn)), "rejected_invalid", "an infinite share"},
            {P_(fmt("nation=%u quantity=1e300 floor_price=0", pn)), "rejected_invalid", "a share past float"},
            {P_(fmt("nation=%u quantity=0.5 floor_price=0.3 order=2", pn)), "rejected_invalid", "an order past clear"},
            {P_(fmt("nation=%u quantity=0.5 order=1", pn)), "rejected_invalid", "a clear carrying a share"},
            {P_(fmt("nation=%u order=1", pn)), "rejected_invalid", "a clear (retired)"},
            {P_("nation=abc quantity=0.5"), "rejected_invalid", "a malformed nation id"},
        };
        if (other_n != null_entity)
            rows.push_back({P_(fmt("nation=%u quantity=0.5 floor_price=0.3", other_n)), "rejected_not_owner", "another nation's shares (actor gate)"});
        bool all_rej = true;
        for (const rej& r : rows)
        {
            const std::uint64_t h0 = w.state_hash(0);
            const std::string o = serve(w, reg, ps, r.line);
            const bool ok = result_is(o, r.want) && w.state_hash(0) == h0 && !w.nations.at(pn).lp_shares.set;
            if (!ok) { all_rej = false; std::printf("    REJECT ROW FAILED: %s -> %s", r.what, o.c_str()); }
        }
        check(all_rej, "L6", fmt("%zu share commands, formerly valid ones and the clear among them, all refused, state_hash unchanged (BL-1405: retired)", rows.size()));
        // The seat's nation acting as itself, in-process: refused too.
        {
            corp_command cmd;
            cmd.corp = pn; cmd.as_nation = pn; cmd.verb = corp_verb::set_logistics_shares;
            cmd.quantity = 0.5f; cmd.floor_price = 0.25f;
            const std::uint64_t h1 = w.state_hash(0);
            const corp_command_result r = apply_corp_command(w, reg, cmd);
            check(r == corp_command_result::rejected_invalid && w.state_hash(0) == h1 && !w.nations.at(pn).lp_shares.set, "L6",
                  "the player's nation acting as itself is refused whole (BL-1405: retired), nothing mutated");
        }
        // A rival champion, in-process: refused.
        entity_id rn = null_entity;
        {
            std::vector<entity_id> nids;
            for (const auto& [nid, nc] : w.nations) nids.push_back(nid);
            std::sort(nids.begin(), nids.end());
            for (const entity_id n : nids)
                if (n != pn && is_major_nation(w, n)) { rn = n; break; }
        }
        if (rn != null_entity)
        {
            corp_command cmd;
            cmd.corp = rn; cmd.as_nation = rn; cmd.verb = corp_verb::set_logistics_shares; // BL-1407: a rival nation acting as itself
            cmd.quantity = 0.5f; cmd.floor_price = 0.5f;
            const std::uint64_t h1 = w.state_hash(0);
            const corp_command_result r = apply_corp_command(w, reg, cmd);
            check(r == corp_command_result::rejected_invalid && w.state_hash(0) == h1 && !w.nations.at(rn).lp_shares.set, "L6",
                  "a rival nation's share command is refused whole (BL-1405: retired), nothing mutated");
        }
    }
    else
        check(false, "L6", "the seat is a nation (w.player_entity == player_nation)");

    // ---- L7 -----------------------------------------------------------------
    std::printf("--- L7 the save ---\n");
    {
        world c = w;
        c.nations.at(pn).lp_shares.set = true;
        c.nations.at(pn).lp_shares.share = {0.2f, 0.5f, 0.3f};
        const std::string b51 = to_bytes(c);
        world r;
        const bool rt = from_bytes(b51, r);
        check(rt && r.state_hash(0) == c.state_hash(0) && r.nations.at(pn).lp_shares.set
                  && r.nations.at(pn).lp_shares.share == c.nations.at(pn).lp_shares.share,
              "L7", "v51 round-trips the share rule with an equal state_hash");
        // v49: a v52-SHAPED stream less its trailing sections. BL-1465: since v53 (the
        // tile record became road edges, BL-1340) and v56 (no corporation store, BL-1407)
        // the current stream is no longer a strict superset of v49, so slicing it - however
        // many later sections were subtracted - relabels a v69 body as v49. The base is the
        // verification-only pre-edge writer (save_roundtrip's P20b/P20c do the same), which
        // writes at v52 and ends after the tax section: so v49 = that stream less the share
        // rules (u32 count + 1 x (id + 3 floats)), BL-1327's v51 space count (4 bytes, no
        // assets here) and BL-1335's v52 tax section. No v54+ section is in that stream.
        const std::string pre_edge = to_bytes_pre_road_edges(c);
        const std::size_t lp_bytes = 4 + 4 + 12;
        const std::size_t v52_tail = 4 + world_save_tax_section_bytes(c); // v51 space + v52 tax
        // The share record (id, 0.2, 0.5, 0.3) located by its bytes must sit exactly where
        // the arithmetic puts it - one occurrence, ending v52_tail before the stream's end.
        std::string rec(16, '\0');
        {
            const std::uint32_t id32 = static_cast<std::uint32_t>(pn);
            std::memcpy(&rec[0], &id32, 4);
            for (int k = 0; k < 3; ++k)
                std::memcpy(&rec[4 + 4 * k], &c.nations.at(pn).lp_shares.share[k], 4);
        }
        const std::size_t at_pre = pre_edge.find(rec);
        const bool placed = at_pre != std::string::npos && pre_edge.rfind(rec) == at_pre
                         && at_pre + 16 + v52_tail == pre_edge.size();
        check(placed, "L7", fmt("the pre-edge stream's share record sits where the tail arithmetic puts it (at %zu, size %zu, tail %zu)",
                                at_pre, pre_edge.size(), v52_tail));
        std::string b49 = pre_edge.substr(0, pre_edge.size() - lp_bytes - v52_tail);
        const std::uint32_t v49 = k_world_save_version_pre_lp;
        std::memcpy(&b49[4], &v49, 4);
        world r49;
        const bool ok49 = from_bytes(b49, r49);
        check(ok49 && !r49.nations.at(pn).lp_shares.set, "L7", "a v49 stream reads, every nation on the mechanical default");
        // A bad share in the CURRENT stream refuses it whole. BL-1465: the share record is
        // addressed by its bytes (one occurrence), not by a tail offset that every later
        // trailing section moves - the old offset landed in a later section, so the stream
        // was refused for a reason other than the share.
        const std::size_t at = b51.find(rec);
        check(at != std::string::npos && b51.rfind(rec) == at, "L7", "the v69 stream holds the share record exactly once");
        std::string bad = b51;
        const float f = 0.9f;
        if (at != std::string::npos)
            std::memcpy(&bad[at + 12], &f, 4); // other := 0.9: the sum is 1.6
        world rb;
        rb.current_econ_tick = 77;
        const bool okb = at != std::string::npos && from_bytes(bad, rb);
        check(!okb && rb.current_econ_tick == 77, "L7", "a share rule not summing to 1 refuses the stream whole");
    }
}

void run_seed(lua_state& lua, std::uint32_t seed, bool mech)
{
    std::printf("\n=== seed %u ===\n", static_cast<unsigned>(seed));
    world_params params = arc_params(world_arc::shipped);
    params.seed = seed;
    app_start_world out;
    build_app_start_world(lua, params, out);
    const lp_seed_report& s = out.land.lp;
    // BL-1843 (LP cost model): the seeding lays for the BILL (LOGISTICS.md § What generation
    // must provide). The reading is haul routes, not pool cover.
    std::printf("COVERAGE seed %u: hubs placed %d (%d depots for the bill, cutting %.2f cr/tick for %.2f cr/tick "
                "running); nodes road %d rail %d sea %d; ports %d (%d for rigs, %d islands bridged); "
                "consumers %d: routed %d, NO ROUTE %d, nobody's ground %d, wading %d, under a cut %d; "
                "nominal bill %.2f cr/tick; seeding stranded %d (still wading %d)\n",
                static_cast<unsigned>(seed), s.hubs_placed, s.depots_for_bill, static_cast<double>(s.depot_cut),
                static_cast<double>(s.depot_cost), s.sources_by_net[0], s.sources_by_net[1], s.sources_by_net[2],
                s.ports_placed, s.rig_ports_placed, s.islands_bridged, s.consumers, s.routed, s.no_route,
                s.nobodys_ground, s.wading, s.cut_routes, static_cast<double>(s.bill_total), s.stranded,
                s.stranded_wading);
    // BL-1636 (LP seeding coverage gap), carried to the bill: "after seeding" is read on the
    // seeding's OWN world. `s.no_route` is the gate's read, taken after the kit's logistics
    // cap and the opening cut have removed nodes the seeding stood (both ruled: the cap's
    // lost cover is "counted and reported, never re-added", Ben 2026-11-03; the cut leaves a
    // poor chest smaller, Ben 2026-10-29) - so it cannot say what the seeding did.
    // NR-1349 (Ben, 2026-12-06): "No consumer is stranded by geography" - the seeding's own
    // count of consumers it left with no haul route must be zero.
    check(s.consumers > 0 && s.no_route_at_seeding.empty() && s.stranded == 0, "M",
          fmt("seed %u: every consumer on a nation's ground has a haul route after seeding (%zu without on its "
              "own world, %d counted stranded)",
              seed, s.no_route_at_seeding.size(), s.stranded));
    {
        int kit_uncovered = 0;
        for (const opening_kit_major& m : out.land.kit.per_major)
            kit_uncovered += m.uncovered;
        check(s.no_route == s.no_route_by_seeding + s.no_route_by_kit_cap + s.no_route_by_cut + s.no_route_by_gate
                  && s.no_route_by_seeding == 0 && s.no_route_by_kit_cap <= kit_uncovered,
              "M",
              fmt("seed %u: every consumer with no haul route at the gate (%d) is named against the ruled step "
                  "that took it - kit cap %d (the kit reports %d), reserve/cut/prune %d, funding gate %d - "
                  "and none against the seeding",
                  seed, s.no_route, s.no_route_by_kit_cap, kit_uncovered, s.no_route_by_cut, s.no_route_by_gate));
    }
    for (const entity_id id : s.no_route_ids)
    {
        const building_component& bc = out.w.buildings.at(id);
        const tile_component& tc = out.w.tiles.at(bc.tile);
        const auto tn = out.w.tile_to_nation.find(bc.tile);
        const entity_id nation = tn != out.w.tile_to_nation.end() ? tn->second : null_entity;
        std::printf("    NO HAUL ROUTE: building %u type %d nation %u (major %d) tile %u (%d,%d) water %d\n",
                    id, static_cast<int>(bc.type), nation, is_major_nation(out.w, nation) ? 1 : 0, bc.tile,
                    tc.grid_x, tc.grid_y, is_water(tc.substrate) ? 1 : 0);
    }

    if (mech)
        mechanics(out, seed);

    // The settle (twelve spectating ticks, as the fold runs it), report-only.
    world c = out.w;
    float need = 0.0f, granted = 0.0f, lost_reach = 0.0f;
    int consumers = 0, short_n = 0, starved = 0, unreached = 0;
    for (int k = 0; k < 12; ++k)
    {
        const settle_tick_result r = run_settle_tick(c, out.reg, k, 0, /*spectating=*/true);
        if (k == 11)
            for (const lp_building_row& b : r.report.logistic_points.buildings)
            {
                ++consumers;
                need += b.need;
                granted += b.granted;
                if (b.fraction < 0.999f) ++short_n;
                if (b.fraction <= 0.0f) ++starved;
                lost_reach += b.need * (1.0f - b.coverage);
                if (b.coverage < 1.0f) ++unreached;
            }
    }
    // BL-1843: the rows are the bill's - need the planned bill, granted what was charged,
    // coverage 1 with a haul route, fraction 1 paid / 0 idled.
    std::printf("SETTLE seed %u tick 12: %d consumers, bill planned %.1f, charged %.1f (%.1f%%), %d short of full, %d idled; "
                "%d with no haul route (%.1f of planned bill on them), %.1f planned and not charged\n",
                static_cast<unsigned>(seed), consumers, need, granted, need > 0.0f ? 100.0 * granted / need : 0.0,
                short_n, starved, unreached, lost_reach, need - lost_reach - granted);
}

} // namespace

int main(int argc, char** argv)
{
    std::vector<std::uint32_t> seeds;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--seeds") == 0 && i + 1 < argc)
        {
            std::string list = argv[++i];
            std::size_t p = 0;
            while (p < list.size())
            {
                const std::size_t q = list.find(',', p);
                seeds.push_back(static_cast<std::uint32_t>(std::strtoul(list.substr(p, q - p).c_str(), nullptr, 10)));
                if (q == std::string::npos) break;
                p = q + 1;
            }
            continue;
        }
        seeds.push_back(static_cast<std::uint32_t>(std::strtoul(argv[i], nullptr, 10)));
    }
    if (seeds.empty())
        seeds.push_back(0);
    lua_state lua;
    for (std::size_t i = 0; i < seeds.size(); ++i)
        run_seed(lua, seeds[i], /*mech=*/i == 0);
    std::printf("\nlp_pool_harness: %d pass, %d fail -- %s\n", g_pass, g_fail, g_fail == 0 ? "ALL PASS" : "FAILURES");
    return g_fail == 0 ? 0 : 1;
}
